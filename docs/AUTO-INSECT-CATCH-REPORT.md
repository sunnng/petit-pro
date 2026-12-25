# 自动捕虫功能开发与闪退修复报告

| 项目 | 内容 |
|---|---|
| 项目 | Petit Pro（星布谷地安卓直装辅助） |
| 主题 | 自动捕虫功能：原实现、闪退根因、主线程调度修复、防错机制 |
| 文档日期 | 2026-12-24 |
| 代码基线 | `src/native/wrapper.c` 245,558 bytes（2026-12-22 17:09） |
| 构建产物 | `dist/petit-pro.apk`（588,149,718 bytes，SHA-256 `f53f40733ca5584084a3a4fc22e8efc4f087362c27f2fd268aa7f48e5114dfb8`） |
| 当前状态 | 根因已定位，修复与静态守卫已合入，原生/Java 编译与 APK 签名通过；**最终修复版本尚未恢复真机实测** |

---

## 1. 摘要

自动捕虫已实现「自动切捕虫网 → 自动靠近昆虫 → 调用游戏捕获方法」的完整链路。真机开启后发现：角色传送到昆虫旁约 2～3 秒，游戏发生原生 SIGSEGV 闪退，故障地址固定为 `0x20`，崩溃栈固定落在 `libmain.so` 的 `hunt_creature_tick`。

根因不是实体参数、方法重载或传送坐标，而是**线程约束**：

- `nativePump` 运行在 Android UI 线程；
- 该游戏的 Unity 引擎主循环运行在独立的 `UnityMain` 线程；
- `InsectNet.GasSendCatchByNetReq` 内部构造 `GameplayEventData` 并枚举 `GameplayTag`，使用 `Unity.Collections.Allocator.Temp`；
- Unity 只允许主线程（或带显式 `ManagedTempMemScope` 的 job worker）使用该分配器；
- 在 UI 线程调用时，分配失败返回空指针，托管代码继续使用该空指针，最终在 libil2cpp 内部崩溃并表现为 `SIGSEGV / fault addr 0x20`。

修复采用**主线程任务队列 + Unity `PlayerLoop` 原生回调注入**：UI 线程只投递捕获任务，Unity 主线程上的 `updateFunction` 回调取出任务并调用原已验证的捕获方法。同时修复了另一个并发操作缺陷：

- 旧逻辑只给单个目标 GUID 设冷却，两个昆虫同时在范围内时，角色会每约 16ms 在目标间来回传送，打断上一条交互或回包；
- 新实现增加全局动作锁与事件队列，一次只执行一个捕获动作，发送后留在原地等待结果。

按 Shift Left 原则，新增了 [check-guards.ps1](../scripts/check-guards.ps1) 静态守卫并接入原生构建，新增 [AGENTS.md](../AGENTS.md) 沉淀线程约束与状态机规则，同时更新了 [README.md](../README.md)。

---

## 2. 背景与功能目标

### 2.1 目标

在官方安卓客户端上提供「自动捕虫」功能：

1. 用户开启后，自动搜索 ESP 缓存中搜索范围内的昆虫实体；
2. 自动取得并手持捕虫网，不要求用户手动切工具；
3. 目标不在近身范围时自动移动到目标附近；
4. 到达后调用游戏自身的捕虫入口完成捕获；
5. 不误选失效、仅客户端显示或不可交互的实体；
6. 失败时只记录节流日志，不刷请求、不崩溃。

### 2.2 初始实现结构

| 层次 | 位置 | 说明 |
|---|---|---|
| UI 卡片 | [HuntFeature.java](../src/java/naiwa/features/HuntFeature.java) | 自动钓鱼/自动捕虫/自动赶海共用同一卡片类，`kind=1` 为捕虫 |
| 注册 | [Builtins.java](../src/java/naiwa/feature/Builtins.java) | 注册 `autoinsect`，分类「自动化」，默认范围 15m，滑块 2～60m |
| 开关下发 | [Overlay.java](../src/java/naiwa/Overlay.java) | `nativeSetHuntKind(1, on, dist)` |
| 持久化 | SharedPreferences | `hunt_autoinsect_on`、`hunt_autoinsect_dist` |
| 原生绑定 | [wrapper.c](../src/native/wrapper.c) | `hunt_init()` 绑定捕获、切网、校验相关托管方法 |
| 主逻辑 | [wrapper.c](../src/native/wrapper.c) | `hunt_tick()` → `hunt_creature_tick(HUNT_INSECT, ...)` |

初始流程：

```text
nativePump (每帧)
  └─ hunt_tick
       ├─ hunt_local_player          读取本地玩家 Entity
       ├─ hunt_creature_tick         选择最近昆虫 / 校验工具 / 靠近
       ├─ hunt_auto_equip_net        未持网时切网
       ├─ hunt_move_step             移动到目标附近
       └─ GasSendCatchByNetReq       直接调用游戏捕获方法
```

已实现的辅助能力：

- **目标分类**：ESP 扫描时以 `organism_animal_landcreature_insect` 标签与 `HasSlot(target, interaction_avatar_tool_catch_insectnet)` 归类为 `I`；捕虫逻辑只处理 `kind == 'I'` 的缓存实体。
- **自动切网**：`GetItemCfgIdsByTag` 查背包中 `insectnet` 标签的配置列表，逐个 `GetFirstToolMakeIdByConfigId` → `EquipToolByMakeGuid`，直到被接受；未持网时不移动、不发捕获请求。
- **工具校验**：读取 `GetCurrentHodingToolEntity` 与 `GetCurrentHodingToolMakeGuid`；先用 `HasTag` 判断捕虫网标签，再以 `Entity.get_ConfigId` 与配置标签判断兜底。
- **靠近**：到达半径 2.8m，落点为目标朝玩家方向偏移 1.15m；优先 `Locomotion.TryResolveAndSetPosition`，失败回退 `CsUIUtil.SetEntityPositionByGuid`；每次 350ms 同步等待，最多 3 次。
- **有效性过滤**：核对 `Entity.get_IsActive` 与 `Entity.get_IsCreatedByServer`，跳过已失效或展示箱/水族箱客户端模型。

---

## 3. 故障现象与复现

### 3.1 现象

进入世界并开启自动捕虫后：

1. 日志出现 `huntinsect: approach target=... dist=... route=Locomotion`；
2. 约 2.4～2.9 秒后游戏进程退出；
3. 系统 tombstone 显示：

```text
Fatal signal 11 (SIGSEGV), code 1 (SEGV_MAPERR), fault addr 0x20
#09 libmain.so (hunt_creature_tick+960)
#10 libmain.so (Java_naiwa_Overlay_nativePump+17276)
```

连续多次复现均落在同一个 `hunt_creature_tick+960` 偏移。

### 3.2 关键伴随日志

在崩溃前同一主线程出现过明确的 Unity 报错与调用栈：

```text
E Unity : Allocator.Temp allocations are only allowed on the main thread
          or job worker thread with an explicit ManagedTempMemScope.
E Unity : Unity.Collections.AllocatorManager:Try(Block&)
E Unity : Unity.Collections.AllocatorManager:Try(Block&)
E Unity : Unity.Collections.Array:Resize(...)
E Unity : miHoYo.HYG.GameplayTags.InferredTagEnumerator:.ctor(UInt32, Boolean)
E Unity : B96B36463DD656F2:FD6853482B48B85F(GameplayTag)
E Unity : AEC47C79E1D20635:A7F74733D7CBD6D0(GameplayEventData)
E Unity : B96210979EF014CB:F3296F56B594D445(GameplayEventData, Boolean)
E Unity : B96210979EF014CB:A7F74733D7CBD6D0(GameplayEventData)
E Unity : miHoYo.HYG.Entities.InsectNet:GasSendCatchByNetReq(Entity, Entity)
```

随后出现：

```text
E CRASHSHOT: CrashshotSignalHandler signal=11
F libc    : Fatal signal 11 ... fault addr 0x20
```

### 3.3 符号定位

用相同的 `-O2` 参数加 `-g` 重新编译原生库，对旧生产库崩溃 PC `0x17110` 做 `llvm-addr2line -i`：

```text
hunt_call        wrapper.c:2157
hunt_creature_tick wrapper.c:2737
```

旧代码行 2737 为：

```c
void *ret = hunt_call(method, NULL, a, &exc);
```

其中 `method` 即 `InsectNet.GasSendCatchByNetReq`，`a = { playerData, targetData }`。确认崩溃发生在该托管方法内部，而不是调用前的距离计算、缓存扫描或切网。

### 3.4 签名与代理参数核对

排除“绑定错重载”的验证：

- `huntnet` 日志显示 `GasSendCatchByNetReq` 为 `static`（方法 flags `0x96`，含 `0x10`）；
- 精确签名匹配成功：返回 `System.Void`，参数为两个 `miHoYo.HYG.Entities.Entity`；
- `SeaHunting.SendSeaHuntingSucceededMsg` 签名相同，均为静态两参数方法。

因此崩溃与参数个数、重载选择、`this` 指针无关。

---

## 4. 根因分析

### 4.1 线程模型

该游戏（Unity 2022.3.43f1、IL2CPP、arm64-v8a）在本机真机上的线程归属如下：

| 执行体 | 证据 | 说明 |
|---|---|---|
| `nativePump` / Java 回调 | `Naiwa` 日志 `11254 11254` | Android UI 线程，TID 等于 PID |
| 游戏脚本帧循环 | `Unity` 日志 `11254 11303`（`GameObject.Update` 等） | 独立的 `UnityMain` 线程 |
| 进程线程列表 | `/proc/<pid>/task/*/comm` 中存在 `UnityMain` | 引擎主循环不是 Java UI 线程 |

在有自动切网等辅助逻辑时，UI 线程上的普通查询、`EquipToolByMakeGuid`、`Request_PlayAttackReq` 等能正常返回；但这不代表所有托管方法都能在 UI 线程执行。

### 4.2 失败链路

```text
Android UI 线程 (nativePump)
  └─ hunt_creature_tick
       └─ il2cpp_runtime_invoke(InsectNet.GasSendCatchByNetReq, player, target)
            └─ 构造 GameplayEventData / 枚举 GameplayTag
                 └─ InferredTagEnumerator.ctor
                      └─ Unity.Collections.Array.Resize
                           └─ AllocatorManager.Try(Allocator.Temp)
                                ├─ 检查当前线程不是 Unity 主线程 / 无 ManagedTempMemScope
                                ├─ 记录 E Unity 错误并返回失败（空指针）
                                └─ 上层未处理空结果，继续访问字段
                                     └─ SIGSEGV，fault addr 0x20
```

### 4.3 根因归纳

| 层级 | 原因 |
|---|---|
| 直接原因 | 在非 Unity 主线程调用 `GasSendCatchByNetReq`，触发 `Allocator.Temp` 线程限制 |
| 结构性原因 | 捕虫逻辑直接复用 UI 线程的 `nativePump` 调度，缺少“主线程限定调用”的任务调度层 |
| 未提前发现的原因 | 旧绑定只验证了方法存在与参数个数，没有把线程归属纳入设计和验证；UI 上能开关持久化、日志能输出 `approach`，容易误判为“只差进世界实测” |

### 4.4 次生缺陷：多目标间来回传送

旧代码在每次捕获请求后只执行：

```c
hunt_reserve(e->guid, now, 1600);
```

冷却按目标 GUID 记录。当两个昆虫同时在范围内时：

```text
t+0ms   选中 985 → 传送 → 发 985 请求 → 仅 985 进入冷却
t+16ms  985 因冷却被跳过 → 选中 989 → 传送到 989 → 发 989 请求
t+32ms  989 进入冷却 → 再次选中 985（其冷却若已过/或另一目标）
```

真机日志确实出现 `huntinsect: approach target=985` 后约 17ms 即 `huntinsect: approach target=989`，以及两个目标每隔约 1.6 秒交替的现象。即使请求本身有效，交互/捕获动画与回包也可能被下一次传送和下一只目标上的请求打断，导致：

- 客户端交互状态被重置；
- 服务端回包归属不明确；
- 实际捕获无法稳定完成。

### 4.5 已尝试但未采纳的替代路径

| 试验路径 | 真机观察 | 未采纳原因 |
|---|---|---|
| 直接调用 `NetHandleExtension.Request_CatchInsectReq(handler, playerGuid, targetGuid, null)` | 进程不崩溃；但连续 20 次请求后两只昆虫均未消失 | 裸网络包缺少上下文、参数语义或前置状态，不能确认服务端接受，不能当作修复 |
| `Interaction.SimulateButtonPress(player, target, catch_insectnet tag, null, false)` + 120ms 后 `SimulateButtonPhase(..., ShortUp)` | 无 `Allocator.Temp` 报错、不崩溃；但约 20 轮按键后目标仍在原地 | 与仓库既有结论一致：低层按钮模拟单独调用无效或条件不完整，弃用 |
| 将 `GasSendCatchByNetReq` 留在 UI 线程直接调用 | 100% 复现 SIGSEGV | 根因未消除 |
| 改到 Unity 主线程执行同一个已验证方法 | 设计上与 PC 端已验证路径一致 | 采用；最终版本待真机确认 |

---

## 5. 修复设计

### 5.1 总体结构

```text
┌─────────────────────────────────────────────┐
│ Android UI 线程（nativePump）                │
│  hunt_tick                                  │
│   ├─ hunt_init：精确绑定捕获方法             │
│   ├─ hunt_main_ensure：检查心跳/必要时安装   │
│   └─ hunt_creature_tick                     │
│        ├─ 全局动作锁/待处理标记检查           │
│        ├─ 选目标、校验、切网、靠近            │
│        └─ hunt_main_post ──┐                 │
└────────────────────────────┼─────────────────┘
                             │ 互斥锁队列
┌────────────────────────────▼─────────────────┐
│ UnityMain 线程（PlayerLoop updateFunction）  │
│  hunt_unity_main_tick                        │
│   ├─ 刷新 g_hunt_main_last_ms（心跳）        │
│   ├─ 出队 HuntMainTask                       │
│   ├─ 复核开关与目标有效性                     │
│   ├─ GasSendCatchByNetReq / 赶海捕获方法     │
│   └─ 写结果日志、清 pending                  │
└──────────────────────────────────────────────┘
```

### 5.2 关键实现

| 函数 | 位置 | 职责 |
|---|---|---|
| `hunt_unity_main_tick` | [wrapper.c:2221](../src/native/wrapper.c) | Unity 主线程原始 `void(void)` 回调：刷新心跳、消费队列、执行捕获 |
| `hunt_main_post` | [wrapper.c:2260](../src/native/wrapper.c) | UI 线程入队；复制 16 字节 `Entity` 值，不跨帧保存托管对象指针 |
| `hunt_main_install` | [wrapper.c:2280](../src/native/wrapper.c) | 通过 `PlayerLoop` 安装 `updateFunction` |
| `hunt_main_ensure` | [wrapper.c:2399](../src/native/wrapper.c) | 心跳门控与丢失后重装 |
| `hunt_creature_tick` | [wrapper.c:2863](../src/native/wrapper.c) | 目标选择、全局动作锁、切网、靠近、投递任务 |
| `hunt_tick` | [wrapper.c:2971](../src/native/wrapper.c) | 原生泵入口，调用 `hunt_main_ensure` 与各功能 tick |

#### 5.2.1 主线程任务数据结构

```c
typedef struct {
    int kind;                       // HUNT_INSECT / HUNT_BEACH
    unsigned char player[16];       // 玩家 Entity 值拷贝
    unsigned char target[16];       // 目标 Entity 值拷贝
    unsigned long long target_guid; // 日志与冷却绑定
} HuntMainTask;
```

队列容量 4，由 `g_hunt_main_lock` 保护；`g_hunt_main_pending` 用 `volatile` 提示 UI 线程。实际业务上通过全局动作锁保证队内通常最多 1 个任务。

#### 5.2.2 PlayerLoop 注入

1. 在 `UnityEngine.CoreModule` 按命名空间精确扫描 `UnityEngine.LowLevel.PlayerLoop` 与 `PlayerLoopSystem`；
2. 从元数据读取 `PlayerLoopSystem` 字段偏移并要求严格等于：

   | 字段 | 结构内偏移 |
   |---|---|
   | `type` | 0 |
   | `subSystemList` | 8 |
   | `updateDelegate` | 16 |
   | `updateFunction` | 24 |
   | `loopConditionFunction` | 32 |

3. 读 `GetCurrentPlayerLoop()` 返回的根结构；
4. 取根 `subSystemList` 长度 `n`，长度合法性限制 1～256；
5. 若已有回调指针，直接视为已安装；否则：
   - `Array.CreateInstance(typeof(PlayerLoopSystem), n + 1)` 创建新数组；
   - `Array.Copy` 复制旧元素；
   - 在第 `n` 项写入 `updateFunction = &hunt_unity_main_tick`，其余字段置空，`type` 复用原首元素或类型对象；
   - 将根结构 `subSystemList` 指向新数组；
   - `PlayerLoop.SetPlayerLoop(root)` 安装。
6. 任何类/方法/偏移/数组操作失败都只写节流日志并返回 0，不猜测内存布局、不继续调用不安全的捕获方法。

#### 5.2.3 心跳与降级

- 回调每次执行写入 `g_hunt_main_last_ms = now_ms()` 并置 `g_hunt_main_ready = 1`；
- UI 线程仅在 `g_hunt_main_last_ms` 距当前不超过 2000ms 时才允许投递；
- 心跳过期时 `hunt_main_ensure()` 以 3 秒节流尝试扫描/重装 PlayerLoop；
- 调度器不可用时捕获分支写 `Unity main-thread dispatcher not ready; capture skipped`，**不会回退到 UI 线程直接调用**。

#### 5.2.4 全局动作锁

`hunt_creature_tick` 入口增加：

```c
if (g_hunt_main_pending || now < g_hunt_action_until) return;
```

任务入队成功后：

```c
g_hunt_action_until = now + 2200;
hunt_reserve(e->guid, now, 2200);
```

作用：

- 发请求后留在原地至少 2.2 秒，等待游戏动画和回包；
- 同一时间只处理一只目标，不因其他目标无冷却而切走；
- 目标 GUID 冷却仍保留，作为目标级别的额外退避。

#### 5.2.5 方法绑定加固

`gasSendCatchByNetReq` 与 `SendSeaHuntingSucceededMsg` 均改为 `find_method_exact`：

- `is_static = 1`
- 返回类型 `System.Void`
- 参数类型为两个 `miHoYo.HYG.Entities.Entity`

不再使用只检查名称与参数个数的 `gm()`，避免未来版本出现同名重载时误绑定。

#### 5.2.6 主线程回调中的二次校验

回调执行前再次检查：

- `g_hunt_on[kind]` 仍开启；
- 捕获方法指针非空；
- `hunt_entity_is_world_target(t.target)` 为真；
- 不满足时只写日志 `ok=0`，不重放旧请求。

### 5.3 预期日志

```text
hunt: init tryRod=... net=0x... beach=0x... ... tagsNet=0x12 ...
huntmain: PlayerLoop updateFunction installed cb=0x... entries=N->N+1
huntinsect: approach target=985 dist=... dest=(...) attempt=1 route=Locomotion
huntinsect: queued on Unity main target=985 dist=1.2 tool=...
huntmain: insect target=985 player=... ok=1 exc=0x0 ret=0x0 count=1
```

说明：

- `ok=1` / `exc=0x0` 只表示托管调用未抛异常；
- 是否真正捕获以目标从世界消失、游戏回包或背包变化为准；
- 若 `PlayerLoop` 类/方法缺失或偏移不符，会出现 `huntmain: ... missing/mismatch` 并跳过捕获，不应出现崩溃。

---

## 6. Shift Left 防错机制

### 6.1 为什么需要前置拦截

本次故障暴露了两个流程问题：

1. **线程归属没有成为架构约束**：所有托管调用默认在 `nativePump` 执行，UI 线程与 UnityMain 分离这一事实只存在于调试试错中；
2. **验证口径偏乐观**：编译、绑定存在、悬浮窗开关与日志 `approach` 都通过，但不足以证明功能可用，也不足以证明不会触发主线程专属 API。

因此防错机制按优先顺序落地为：

1. 架构隔离：主线程限定调用统一经队列和 PlayerLoop 回调；
2. 状态机约束：全局动作锁防止多目标互相打断；
3. 自动化静态检查：每次原生构建自动执行；
4. 文档沉淀：`AGENTS.md` 记录硬约束，`README.md` 记录现象、根因、验证边界。

### 6.2 自动静态守卫

脚本：[scripts/check-guards.ps1](../scripts/check-guards.ps1)
接入：[scripts/build-native.ps1](../scripts/build-native.ps1) 在编译前自动执行。

当前规则：

| 规则 | 拦截的错误 |
|---|---|
| 仅 `hunt_unity_main_tick` 内可出现 `hunt_call(method, ...)` | 防止把捕获方法重新直接放到 UI 线程 |
| 源码中禁止出现 `hunt_call(g_hunt_catchNet/g_hunt_catchBeach, ...)` | 防止绕过主线程队列直调主线程限定方法 |
| `hunt_creature_tick` 必须包含 `hunt_main_post(...)` 且不得包含 `hunt_call(method...)` | 强制捕获走队列 |
| `hunt_creature_tick` 必须保留 `g_hunt_main_pending || now < g_hunt_action_until` 与 `g_hunt_action_until = now + 2200` | 防止删除全局动作锁导致多目标抖动 |
| 必须保留 `now - g_hunt_main_last_ms > 2000` 心跳门控 | 防止调度器失效时误以为可用 |
| 回调必须刷新 `g_hunt_main_ready = 1` 并二次校验目标 | 保证心跳与失效目标保护 |
| 安装器必须包含 `compact_field_offset`、`Array.CreateInstance`、`SetPlayerLoop` | 防止退化为硬编码偏移或不完整安装 |

### 6.3 文档沉淀

- [AGENTS.md](../AGENTS.md)：线程模型、主线程限定 API、调度器结构、采集状态机、诊断顺序、真机按钮坐标注意事项。
- [README.md](../README.md)：§2.6 与 §2.6.1 记录原实现、自动切网、根因、修复、日志与验证边界。

---

## 7. 验证情况

### 7.1 已完成

| 验证项 | 结果 | 证据 |
|---|---|---|
| 旧版本崩溃复现 | 通过 | 多次在同一 `hunt_creature_tick+960` 崩溃，`fault addr 0x20` |
| 崩溃前 Unity 错误采集 | 通过 | `Allocator.Temp ...` + `GameplayTag` / `GameplayEventData` / `GasSendCatchByNetReq` 栈 |
| `GasSendCatchByNetReq` 精确签名 | 通过 | `static=1`、`System.Void`、`Entity, Entity` |
| 自动捕虫 UI 开关与滑块 | 通过（旧构建） | 自动化页显示「自动捕虫 · 运行中 · 范围 15m」；`setHuntKind kind=1 on=1 dist=15.0` |
| 自动切网绑定初始化 | 通过（旧构建） | `autoop: init ... equip=... firstMake=... cfgIds=...`；`huntinsect: auto-equip net ok=1 tag=0x12` |
| 静态守卫脚本 | 通过 | `[ OK ] architecture guards passed ...` |
| 原生编译 | 通过 | `libmain.so` 115,152 bytes，SHA-256 `16ddb34f0ae79e5bf368cc9c09d607898bdcaff91f01810b3eac4ab0583b45e8` |
| 最终 APK 重打包与签名 | 通过 | 588,149,718 bytes，SHA-256 `f53f40733ca5584084a3a4fc22e8efc4f087362c27f2fd268aa7f48e5114dfb8` |

### 7.2 尚未完成（因暂停真机调试）

| 验证项 | 现状 | 通过标准 |
|---|---|---|
| 最终 APK 装机启动 | 未执行 | 进程正常启动，悬浮窗显示，`hunt: init` 地址非空 |
| PlayerLoop 注入 | 未执行 | 日志出现 `huntmain: PlayerLoop updateFunction installed ...` |
| 主线程心跳 | 未执行 | 心跳持续刷新，`hunt_main_ensure` 不反复重装 |
| 自动捕虫主线程执行 | 未执行 | `huntinsect: queued on Unity main` → `huntmain: insect ... ok=1 exc=0x0` |
| 无闪退 / 无分配器错误 | 未执行 | 不再出现 `Allocator.Temp allocations...` 与 SIGSEGV |
| 实际捕获结果 | 未执行 | 昆虫实体消失、游戏反馈/背包变化符合预期 |
| 多目标不抖动 | 未执行 | 两次不同目标的 `approach/queued` 间隔至少约 2.2 秒，或目标消失后换目标 |
| 调度器失效降级 | 未执行 | 只出现 `dispatcher not ready; capture skipped`，进程存活 |

### 7.3 恢复真机调试后的建议步骤

1. 安装最终 `dist/petit-pro.apk`，授予 `SYSTEM_ALERT_WINDOW`；
2. 启动游戏并等待标题页加载完成，截图确认按钮位置后再点「开始游戏 / 进入游戏」，避免盲点旧坐标；
3. 清空日志后开启自动捕虫，观察：

```powershell
pwsh scripts/logs.ps1 -Follow
# 关注关键字：
# hunt: init
# huntmain: PlayerLoop updateFunction installed
# huntinsect: queued on Unity main
# huntmain: insect ... ok=1
# 反例：
# huntmain: PlayerLoop classes missing
# huntmain: PlayerLoopSystem layout mismatch
# Allocator.Temp allocations are only allowed
```

4. 找到两只相邻昆虫，确认不再出现 16ms 级目标切换；
5. 若捕获未生效但无异常，先核对游戏反馈及 `ok=1` 是否出现，再考虑游戏是否要求交互朝向、距离或网络状态，不要直接回退 UI 线程调用。

---

## 8. 风险与后续

| 风险 | 影响 | 当前缓解 | 后续 |
|---|---|---|---|
| `PlayerLoop` / `PlayerLoopSystem` 在裁剪后的 CoreModule 中不可用 | 无法安装调度器，自动捕虫不执行 | 安装失败仅节流日志并跳过捕获，不崩溃 | 真机确认；必要时改用 Unity 主线程 `UnitySynchronizationContext` 或其它官方帧回调入口 |
| `GetCurrentPlayerLoop` / `SetPlayerLoop` 从 Android UI 线程调用未经真机验证 | 安装阶段可能失败 | 失败/异常会记录并降级 | 真机观察 `huntmain` 日志；若安装阶段崩溃，需要改为在 Unity 主线程以更早阶段安装 |
| 数组头长度 `+0x18`、数据起点 `+0x20` 依赖当前 IL2CPP arm64 ABI | ABI 变化时元素写错 | `PlayerLoopSystem` 字段偏移由元数据校验；数组布局只针对当前已验证的 arm64 IL2CPP | 游戏大版本更新后重跑真机安装验证；必要时补数组布局元数据检查 |
| 其它未确认的主线程限定 API | 未来接入功能仍可能触发同类崩溃 | `AGENTS.md` 与守卫模板明确：`GameplayEventData` / `Allocator.Temp` 路径必须走主线程调度器 | 新增托管调用前先做小步线程探测，不要默认 `nativePump` 线程安全 |
| 服务端权威与游戏规则限制 | 请求无异常不代表服务端接受 | 日志区分 `ok=1` 与真实结果，不在代码中宣称成功 | 真机以实体消失/回包/背包为准；不用于在线联机或违反用户协议场景 |
| 自动切网依赖背包中确实持有捕虫网 | 没有网时功能不工作 | 自动切网失败写节流日志，不移动、不发包 | 保持与现有 AutoOps 切工具链兼容 |

---

## 9. 结论

1. **闪退根因已明确**：`GasSendCatchByNetReq` 使用 `Allocator.Temp`，而调用发生在 Android UI 线程，不是该游戏 Unity 引擎主循环线程。
2. **修复方向正确**：保留原已验证的捕获方法，将调用迁移到 Unity 主线程；不在 UI 线程直调，也不依赖未验证的裸网络包或无效的低层按键模拟。
3. **同时修复次生缺陷**：以全局动作锁替代单纯按目标冷却，避免多只昆虫同屏时角色在目标间反复传送打断交互。
4. **防错机制已建立**：架构队列 + 静态守卫 + 文档规则三者结合，同类错误再次出现会在构建期或代码评审期被拦截。
5. **验证状态如实记录**：最终修复版本已完成编译与签名，因按要求暂停真机调试，尚未完成世界内自动捕虫最终确认；第 7.2 节为恢复调试后的验收清单。

---

## 附录 A：主要产物

| 文件 | 说明 |
|---|---|
| [src/native/wrapper.c](../src/native/wrapper.c) | 主线程调度器、自动切网、采集状态机、静态守卫目标 |
| [src/java/naiwa/features/HuntFeature.java](../src/java/naiwa/features/HuntFeature.java) | 自动捕虫 UI 卡片、范围滑块、状态持久化 |
| [src/java/naiwa/feature/Builtins.java](../src/java/naiwa/feature/Builtins.java) | `autoinsect` 注册与提示文案 |
| [scripts/check-guards.ps1](../scripts/check-guards.ps1) | Shift Left 静态守卫 |
| [scripts/build-native.ps1](../scripts/build-native.ps1) | 原生构建入口，已接入守卫 |
| [AGENTS.md](../AGENTS.md) | 线程模型、调度器、状态机硬约束 |
| [README.md](../README.md) | 功能说明与 §2.6.1 故障复盘 |
| [dist/petit-pro.apk](../dist/petit-pro.apk) | 待真机验证的修复构建产物 |

## 附录 B：关键日志速查

| 日志前缀 | 含义 |
|---|---|
| `setHuntKind kind=1 on=1 dist=15.0` | 自动捕虫开关与范围已下发 |
| `hunt: init ... net=... beach=...` | 捕获方法绑定完成，非空即找到精确签名 |
| `hunt: init ... reqCatchInsect=...`（旧诊断构建） | 裸请求试验绑定，仅历史版本出现；最终代码已移除 |
| `huntinsect: net not held ... autoEquip=...` | 未手持捕虫网，已尝试或节流切网 |
| `huntinsect: auto-equip net ok=1 tag=0x12` | 切网托管调用返回，需后续读回手持状态确认 |
| `huntinsect: approach target=...` | 发起靠近传送 |
| `huntinsect: queued on Unity main target=...` | 已进入主线程任务队列 |
| `huntmain: PlayerLoop updateFunction installed ...` | PlayerLoop 回调安装成功 |
| `huntmain: insect target=... ok=1 exc=0x0 ... count=N` | Unity 主线程完成托管调用且无异常 |
| `huntmain: ... missing / mismatch / failed` | 安装器校验失败或降级，不会继续调用捕获 |
| `huntinsect: Unity main-thread dispatcher not ready; capture skipped` | 心跳过期/未安装时跳过捕获 |
| `Allocator.Temp allocations are only allowed...` | 线程归属错误标志；若再次出现说明有 UI 线程直调主线程限定 API |
