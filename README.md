# Petit Planet（星布谷地）安卓直装包 · 逆向与移植说明

> 把 Windows 端的 *星布谷地 / Petit Planet* 辅助（`奶蛙辅助.dll` + `GMStart.exe`，ImGui DX11/12、MinHook、IL2CPP）移植到**官方安卓客户端**，走的是「**重打包 APK、无需 root**」的路线：替换应用自带的 native 加载器、注入自己的 `.so` + 辅助 dex、重新签名，直接安装。
>
> 本文记录**全部已实现功能的做法**以及**没搞定功能尝试过哪些路**，留给后来者继续。

---

## 0. 生产布局与快速开始（后加，优先阅读）

仓库已整理为参数化、可移植的生产布局，原先的 `android_emu/port/`、`pp_tools/`、`iris-src/` 是原开发机快照。对应关系：`android/port/wrapper.c` → `src/native/wrapper.c`，`android/port/java/naiwa/Overlay.java` → `src/java/naiwa/Overlay.java`，素材 → `src/assets/`，`AndroidManifest_perm.xml` → `config/android/`，`pp_tools/` → `tools/`（全部改为命令行参数，PowerShell 脚本参数化），`pc-reference/` → `reference/pc/`。

```
petit-pro/
├─ src/native/wrapper.c · src/java/naiwa/Overlay.java · src/assets/   源码与素材
├─ config/env.defaults.ps1 · env.local.example.ps1 · android/          配置与 Manifest
├─ scripts/    doctor / build-native / build-java / package / build / deploy / logs / new-keystore
├─ tools/      repack_apk.py 等全部参数化工具
├─ reference/pc/   PC 端 Iris 源码（只读参照）
├─ vendor/     外部依赖落地：apk/ ndk/ sdk/ tools/ecj.jar（gitignore）
├─ build/      中间产物（gitignore）   └─ dist/  最终 APK（gitignore）
├─ docs/ENVIRONMENT.md   环境准备清单（16 项自检 + 逐项放置位置 + 速查）
└─ docs/OVERLAY.md       悬浮窗（功能列表）架构、扩展新功能的步骤与真机验证记录
```

```powershell
# 按 docs/ENVIRONMENT.md 把依赖放进 vendor/（或写 config/env.local.ps1 覆盖路径）后：
pwsh scripts/doctor.ps1        # 环境自检，目标 16 PASS / 0 FAIL
pwsh scripts/build.ps1         # native → ECJ/d8 → repack → zipalign → apksigner → dist\petit-pro.apk
pwsh scripts/deploy.ps1        # 安装 + appops 授权 + 启动 + 抓 Naiwa 日志（首次/签名变化加 -Uninstall）
pwsh scripts/logs.ps1 -Follow  # 跟踪日志
```

**悬浮窗（功能列表）现状**：`src/java/naiwa/Overlay.java` 已重构为「可拖动悬浮球 ↔ 可搜索/分类的展开式功能列表」；每个功能是 `naiwa.features.*` 下的独立模块，注册在 `naiwa.feature.Builtins`（或运行时 `Overlay.registerFeature()` 动态注册）。内置 9 项：实体透视（含类别芯片/距离滑块/名字距离开关）、飞行悬停、时间倍率（预设/应用/暂停/恢复）、坐标传送（X/Y/Z 输入与校验）、自动拾取（范围滑块）、自动作业（砍树/采花/收作物 + 自动切换工具 + 实时状态）、自动钓鱼（靠近鱼直接抓 + 咬钩自动收杆）、自动捕虫（未持网自动从背包切换捕虫网 + 靠近后直接抓）、自动赶海（靠近后直接抓）。架构、扩展示例与真机验证记录见 `docs/OVERLAY.md`；`build-java.ps1` 已改为编译 `src/java/` 下全部 `.java`。Android 16 某些 OEM 上 `adb shell appops set ... SYSTEM_ALERT_WINDOW allow` 会被拒，`deploy.ps1` 已自动回退 `su -c` 并校验结果。

下文第 1–6 节保留原始实现记录，文中出现的旧路径按上面的对应关系理解；旧 `deploy.ps1` 已由 `scripts/` 流水线取代。

---

## 1. 总体架构

```
APK (com.miHoYo.Planet)
├─ lib/arm64-v8a/libmain.so        ← 我们的 wrapper（原 libmain 改名为 libmain_orig.so，JNI_OnLoad 里 dlopen 它再转发）
├─ lib/arm64-v8a/libmain_orig.so   ← 原版加载器
├─ classes5.dex                    ← 我们编译的 naiwa.Overlay（悬浮窗 UI + ESP 绘制）
└─ assets/naiwa_frog.png / naiwa_island.png  ← 悬浮球 / 旧版炫彩弹窗图标
```

**无 root 的运行机制**：

1. `libmain.so` 被系统加载 → `JNI_OnLoad` 里 `dlopen(libmain_orig.so)`（把原加载器加载回来，让 `libil2cpp.so` 正常初始化），然后启动一个**探针线程**：`dlopen("libil2cpp.so")` → 调 `il2cpp_get_api_table(void* out)` 拿到 236 槽的 API 表（只用到其中 53 个）。
2. 等 `il2cpp` 初始化（`sleep(10)`），用 API 表做**纯运行时**的类/方法/字段查找（`global-metadata.dat` 是 `MHY\x01` 加密的，没法静态 dump）。
3. 通过 JNI 调 `naiwa.Overlay.show()` 弹出应用级**系统悬浮窗**（`SYSTEM_ALERT_WINDOW`），UI 用 Java 写；绘制用 `View.onDraw`。
4. 「探针线程」负责每帧读实体/相机/投影；「Java 主线程」通过 `nativePump()` 回调（每 16ms）执行**必须在 Unity 主线程**的调用（网络请求、托管方法调用）。

### 源码布局

| 文件 | 作用 |
|---|---|
| `android_emu/port/wrapper.c` | 全部 native 逻辑（~3000 行）：il2cpp 表、类扫描、ESP、飞行、传送、时间倍率、自动拾取/丢弃、实验性代码 |
| `android_emu/port/java/naiwa/Overlay.java` | 悬浮窗：面板/页签/滑块/输入框/ESP View/设置持久化 |
| `android_emu/port/deploy.ps1` | 一键构建：编 C → 编 Java（ECJ+d8）→ repack → zipalign → apksigner → adb install → 启动 |
| `pp_tools/repack_apk.py` | 重打包：替换 `libmain.so`、加 `libmain_orig.so` / `classes5.dex` / 资源、换 `AndroidManifest` |
| `pp_tools/axml_add_perm.py` | 二进制 AXML 编辑：往 Manifest 里加 `SYSTEM_ALERT_WINDOW` |
| `pp_tools/gen_test_p12.py` / `gen_adbkey.ps1` | 测试签名证书 / 生成有效 adbkey |
| `iris-src/PetitPlanet-Iris-1.0.4/` | PC 端源码，作为方法名、签名、逻辑的参照 |

### 环境（本次用的）

- NDK r28c `aarch64-linux-android29-clang`（Zig 没有 android libc，编不了）
- Java：JRE 21 + **ECJ**（`ecj.jar`）编译，`d8`（build-tools 34）打 dex；d8 必须吃进**所有** class（含 `Overlay$N.class`），否则 `NoClassDefFoundError`
- `zipalign -f -p 4` → `apksigner sign`（`resources.arsc` 需要 4 字节对齐且不压缩，否则 Android R+ 装不上）
- 装完必须 `adb shell appops set com.miHoYo.Planet SYSTEM_ALERT_WINDOW allow`（重装会把 appop 重置回 ignore）

### 调试经验（踩过的坑）

- 所有 il2cpp 调用都要先 `il2cpp_thread_attach(domain)`；**Java 主线程没 attach 就 invoke 会 SIGSEGV（空指针 0x20/0x50）**。
- 读 boxed 返回值要用 `il2cpp_object_unbox`；**值类型实例方法**（如 `BEntityCfg.get_type`）的 `this` 要传 **unbox 后的数据指针**，传装箱对象会抛异常。
- 32 位字段/64 位字段的 `memcpy` 要按类型大小；
- API 表**槽位编号**要和 PC 版 `il2cpp_table.hpp` 对照，别乱用未验证的槽位（曾用 149 槽当 `method_get_flags`，探针线程直接崩）。
- 后台线程大量做 il2cpp 反射/扫描可能把探针线程弄崩，重型扫描尽量放启动期一次或主线程。
- 游戏 `Time.set_timeScale` 之类没有跨线程限制；但 UI/场景/网络类必须在主线程。

---

## 2. 功能：怎么做的（已实现）

### 2.1 ESP（实体透视，只有标签没有方框）

- 实体列表：`Entities.GetCurrentSceneEntityManager()` → `EntityManager.DontUseThis_GetAllEntity()` → `List<Entity>`（`get_Count`/`get_Item`），`Entity` 是 16 字节值类型 `{guid:uint64, serial:uint32, pad}`。
- 位置：`EntityQueryExtension.GetRealPosition(entity)` 拿世界坐标；玩家位置 `Player.GetEntityControlledByLocalPlayer()` → `EntityQueryExtension.GetPosition`。
- 分类（按实体标签 `EntityQueryExtension.HasTag`）：
  - `P` 玩家（`IsPlayer`）、`N` NPC（`IsNpc`）、`D` 掉落（`IsDropItem`）
  - `F` 鱼：`organism_animal_fish`
  - `B` 赶海：`...ctidalcreaturecategory` 或 `organism_animal_sealife` + `Creature.IsBioBeachCatchable`
  - `I` 昆虫：`organism_animal_landcreature_insect` + `Interaction.HasSlot(entity, interaction_avatar_tool_catch_insectnet)`
  - `G` 采集物：`IsGadget` + 12 个采集标签（排除 `furniture`/`specialitem`）
- 显示名字：`EntityQueryExtension.GetDisplayName` → UTF-16 → UTF-8。
- 投影：`Camera.GetMainCamera` → `UnityEngine.Camera.get_worldToCameraMatrix` / `get_projectionMatrix`；先过 `SphereLandCharacter.GetSpherePosition(float3)`（星球曲面变形），再乘矩阵。**矩阵/坐标必须立刻 `memcpy` 到本地数组**，不能留着 boxed 指针跨 invoke（GC 会让画面闪）。
- 缓存与性能：
  - 实体缓存 `g_ec[1024]`，每 30 个「重档 tick」重建（靠 guid 匹配旧缓存，初始 922/922 匹配）
  - 近处 80 个实体走「每 tick 刷新」快路径；其余按 60/批轮询分类
  - 主循环**轻/重两档**：每 16ms 读相机 + 对缓存做投影（≈60Hz，跟手），每 4 个 tick 才做一次重活（刷新坐标 + 分类）
  - 输出 `g_esp_pts` 最多 96 个最近的实体：`vx vy kind dist star shiny guid name`
- 绘制：`EspView.onDraw` 解析上述数据，只画**标签**（截图同款：深色圆角底 + 彩色圆点 + `[分类] [Kind] 名字 距离m`），**不画方框**；分类勾选（mask）与最大距离滑块（25~300m）、总开关、显隐名/距离，全部用 `SharedPreferences("naiwa_prefs")` 持久化。
- 调试发现：相机矩阵**不能**跨帧保留 boxed 指针（曾导致闪框/错位）；球面坐标必须每 tick 用当前球面参数重算。

### 2.2 飞行（悬停）

- `CsUIUtil.SetEntityPositionByGuid(guid, x, y, z)` 直接设坐标（PC 的 `ApplyFlightStep` 就用它），绕开 `Locomotion` 的摆放校验（`TryResolveAndSetPosition` 在空中会被拒）。
- 上升/下降：y ±1m；勾「飞行」后，**主循环每帧把 y 按回悬停高度**（用当前 x/z + 保存的 y 调 SetEntityPositionByGuid）→ 不掉；取消勾选发 action 203 停悬停，重力接管自然下落。

### 2.3 传送 & 时间倍率

- 传送：`Locomotion.TryResolveAndSetPosition(Entity, Vector3, bool, bool, E70E8CA3FE7F4B93&)`，第五个参数给 120 字节清零的 placement 缓冲，两个 bool 都 false。
- 时间倍率：`Time.set_timeScale(float)`；滑块 0.25x~5.0x + 应用/暂停/正常速度。

### 2.4 自动拾取（掉落物 D + 采集物 G）✅

**入口**：`miHoYo.HYG.Network.NetHandleExtension.Request_PickUpEntityReq(NetHandler, ulong pickerGuid, bool isNpc, ulong targetGuid, Action<Proto.PickUpEntityRsp> callback)`（5 参数重载）。

- `NetHandler` 实例：`NetHandler.get_instance()`（静态方法）；handler 缓存
- 参数顺序（PC `pickup_runtime.inl` 验证过）：`(handler, playerGuid, isNpc=false, targetGuid, NULL)`
- `isNpc` 传 `false`，`pickerGuid` 是本地玩家 `Entity.guid`
- 每 ~160ms 在主线程跑一次 `auto_collect_tick`：
  - 在 ESP 缓存里找**最近的 D/G**（`g_auto_dist` 内），按 guid 冷却 1.2s
  - 直接发请求，成功即拾取；(无回调、无 UI 状态依赖)
- 实测：**掉落物、花（采集物）都能被捡起来**。
- 试过对 **B 赶海 / I 昆虫 / F 鱼**发同一个请求：无反应（已回退，只对 D/G 发）。

### 2.5 自动丢东西 ✅（只对备用背包）

**入口**：`miHoYo.HYG.LuaBridge.CsPacketModuleUtil.DropItem(Proto.Item item, uint entityType, uint count, PlaceFailureReason& reason)`（返回 bool）。

- 背包列表：`CsPacketModuleUtil.GetItemsByBackPackType(BackPackType)` → `List<Proto.Item>`（`get_Count` / `get_Item(int)`）
- 背包枚举 `Proto.BackPackType`：`None=0, Normal=1, Clothes=2, Special=3, Temporary=4, Virtual=5, ToolsBar=6, Momentary=7, UgcGrid=8, Furniture=9, Biota=10, Hidden=11, Cookware=12, Planting=13, Consume=14, Other=15`
- **只扫 `Temporary(4)` 和 `Momentary(7)`** 两个备用背包
- 物品读取：`Proto.Item` 的 `GUID`/`Count`/`ConFigID` 属性 getter；**锁定**用字段 `isLock` 的偏移直接读 1 字节，**已装备**用 `get_IsTakeOn` 跳过
- `entityType`：`miHoYo.HYG.ExcelData.BEntityCfg.GetLootConfig(config)` 返回的 **BEntityCfg 是值类型**，必须 `unbox` 后当 `this` 调 `get_type`（这里踩过坑：直接传装箱对象 → 每次抛异常 → type=0 → 全被跳过）
- 主线程 `nativePump` 每约 3 秒丢一个（最多前 6 个候选，accepted 即停）

### 2.6 自动钓鱼 / 自动捕虫 / 自动赶海（靠近目标后直接抓）✅ 已实现，绑定已在真机初始化

三项功能共用 `src/native/wrapper.c` 的「Auto hunting」区和 `src/java/naiwa/features/HuntFeature.java`（同一套卡片类，`Builtins` 注册三个实例：`autofish` / `autoinsect` / `autobeach`）。Java 通过 `Overlay.nativeSetHuntKind(kind, on, dist)` 下发开关与「搜索/接近范围」；`nativePump()` 在主线程每帧调用 `hunt_tick()`，线程与 ESP 缓存（`g_ec`）共用已有的探针线程数据。**目标不在近身范围内时，先自动移动到目标旁边，到达后再直接抓；已经在范围内则立即抓。**

**绑定（Android 运行时实测存在，日志 `hunt: init ...`）**

| 功能 | 绑定 | 说明 |
|---|---|---|
| 移动 | `Locomotion.TryResolveAndSetPosition(Entity, Vector3, bool, bool, placement&)` | 主传送路径；返回 accepted 才认为到达流程继续 |
| 移动 | `CsUIUtil.SetEntityPositionByGuid(guid, x, y, z)` | 主传送被拒或不可用时的回退；飞行功能已验证 |
| 钓鱼 | `EDCFF9A3AC2EA124.E3799273031C388E(Entity, out FishingRod, bool)` | 与 PC `TryLocalFishingRod` 相同；返回本地玩家的鱼竿实例 |
| 钓鱼 | `FishingRod.get_State()` → `System.Enum.ToString()` | 解析 `Idle/Throw/Wait/Touch/Eat/Struggle/Lose/Success/GetEmpty/Perform` |
| 钓鱼 | `FishingRod.OnTouch()` | 已抛竿后 `Eat/Struggle` 阶段的自动收杆；无参、无输入注入 |
| 钓鱼 | `NetHandleExtension.Request_PlayAttackReq/9` | 鱼竿 `Idle` 时直接抓鱼：`(handler, picker, toolMake, target, Attack_Type=1, index=0, enabled=false, npc=false, null)` |
| 钓鱼 | `NetHandler.get_instance()` | 上面请求需要的 handler |
| 捕虫 | `InsectNet.GasSendCatchByNetReq(Entity player, Entity target)` | 到达昆虫旁后调用游戏自带捕虫请求（精确匹配静态、2 个 `Entity` 参数）；**必须由 `hunt_unity_main_tick` 在 Unity 主线程执行** |
| 捕虫切网 | `CsPacketModuleUtil.GetItemCfgIdsByTag` → `Tool.GetFirstToolMakeIdByConfigId` → `Tool.EquipToolByMakeGuid` | 未手持捕虫网时按 `insectnet` 标签查背包并自动装备（复用自动作业的切工具链，失败逐个 config 尝试下一个） |
| 赶海 | `SeaHunting.SendSeaHuntingSucceededMsg(Entity player, Entity target)` | 到达赶海生物旁后经同一主线程队列调用游戏自带赶海请求（精确匹配静态、2 个 `Entity` 参数） |
| 赶海 | `Creature.IsBioBeachCatchable(Entity)` | 移动前与发送前确认目标可赶海 |
| 目标过滤 | `Entity.get_IsActive()` / `Entity.get_IsCreatedByServer()` | 排除已失效或展示箱/水族箱里的客户端模型，避免传送到假目标 |
| 工具 | `Tool.GetCurrentHodingToolEntity(Entity)` / `GetCurrentHodingToolMakeGuid(Entity)` | 读取当前手持工具与 MakeGUID |
| 标签 | `chandheldtool_handheldtool_tool_insectnet` / `..._tool_pliers` / `..._tool_fishingrod` | 实测取值 `0x12` / `0xa` / `0x9`；先 `HasTag`，失败再 `Entity.get_ConfigId` + `B0C1769E23BB48C5` 兜底 |

**执行逻辑**

- 目标选择：遍历 `g_ec` 中搜索范围内最近的同类目标（昆虫 `I`、赶海 `B`、鱼 `F`），跳过冷却中的 GUID；鱼与赶海/昆虫都会核对 `IsActive`/`IsCreatedByServer`。默认范围：鱼 18m、昆虫/赶海 15m；滑块 2–60m。
- 靠近：`hunt_move_step()` 每帧计算与目标的实时距离；超出到达半径（昆虫/赶海 2.8m、鱼 3.6m）时，以目标为圆心、朝玩家当前方向偏移放置落点（昆虫/赶海 1.15m，鱼 2.6m + 抬高 0.5m），先 `TryResolveAndSetPosition`，被拒再回退 `SetEntityPositionByGuid`。每次传送后等 350ms 让位置同步；最多 3 次尝试，仍超距则给该目标 2.5s 冷却并换下一个，日志 `approach stalled`。
- 自动持网（捕虫新增）：`hunt_held_tool_match` 判定当前未持捕虫网时，按 2.5s 节流调用 `hunt_auto_equip_net()`：懒初始化 AutoOps 的切工具绑定（即使自动作业未开启也生效），`GetItemCfgIdsByTag(insectnet tag)` 取背包中该标签的 config 列表，逐个 `GetFirstToolMakeIdByConfigId(playerGuid, cfg)` → `EquipToolByMakeGuid(playerGuid, make)`，直到某次调用被接受；随后等待下一帧或后续 tick 读回手持物为捕虫网，再进入靠近/捕获。没有持有捕虫网、绑定缺失或调用失败只写节流日志 `huntinsect: net not held ... autoEquip=0` / `huntinsect: auto-equip ...`，不移动、不发抓虫包；不会覆盖自动作业卡片的状态文案。
- **Unity 主线程调度（崩溃修复，见 §2.6.1）**：`nativePump` 在 Android UI 线程运行，而本游戏 Unity 主循环在独立 `UnityMain` 线程；`hunt_unity_main_tick` 作为原始 `updateFunction` 通过 `PlayerLoop.GetCurrentPlayerLoop/SetPlayerLoop` 注入主循环（只读元数据校验 `PlayerLoopSystem` 偏移必须为 `0/8/16/24/32`，不符即失败退出）。捕虫/赶海到达 2.8m 后只 `hunt_main_post()` 入队，由主线程回调再次校验目标/开关并调用；回调每帧刷新心跳 `g_hunt_main_last_ms`，`hunt_main_ensure` 在心跳超过 2s 时重装。回调不可用或心跳过期时只写 `dispatcher not ready; capture skipped`，绝不回退 UI 线程直调。
- 一次只做一个采集动作：`g_hunt_main_pending || now < g_hunt_action_until` 直接返回；入队后设 `g_hunt_action_until = now + 2200` 并留在原地等待回包，禁止因按目标冷却切到另一只目标（旧实现两虫同屏时每 16ms 传送切换，打断交互/捕获）。
- 直接抓：
  - 捕虫：到达 2.8m 内且手持捕虫网 → 入队 → Unity 主线程 `InsectNet.GasSendCatchByNetReq(player, target)`。
  - 赶海：到达 2.8m 内、手持钳子且 `IsBioBeachCatchable=true` → 入队 → Unity 主线程 `SeaHunting.SendSeaHuntingSucceededMsg(player, target)`。
  - 鱼：鱼竿 `Idle` 且手持鱼竿 → 靠近到 3.6m 内 → 调 9 参数 `Request_PlayAttackReq`（operation=1、index=0、enabled=false、npc=false、回调 null），与 PC `MakeRangeFishArgs`/`RealGetFish` 的请求载荷一致。已经抛竿进入 `Eat/Struggle` 时自动切回 `OnTouch` 收杆：`Eat` 等 100ms 首次触发，`Eat/Struggle` 期间每 100ms 一次，离开即停；其它鱼竿状态不靠近、不发包。
  - 鱼保持原直接请求路径；捕虫/赶海由全局动作锁串行，结果以游戏回包为准；不会在同一 tick 重复发请求。
- 缺工具、缺绑定、无目标、到达失败都有节流日志：`huntfish/huntinsect/huntbeach: approach ...`、`direct attack ...`、`call ...`、`need held ...`、`approach stalled ...`。

**验证边界**：原生编译、Java 编译、装机启动、悬浮窗卡片与开关/滑块、`nativeSetHuntKind`、`hunt: init` 全部绑定地址已在本机真机验证（含 `playAttack=0x5f8a804530 active=0x5f8a7bde90 created=0x5f8a7be010 tagsRod=0x9`）；由于重装后游戏停在米哈游登录页（未登录账号无法进入世界），传送靠近与直接抓的实际游戏内效果需登录后实测。日志中没有 `huntfish: stage=` 或 `hunt*: approach` 时先确认已进入世界并手持对应工具。

#### 2.6.1 自动捕虫闪退根因与修复（Shift Left）

- **现象**：进入世界并开启自动捕虫，传送靠近昆虫后约 2.5–3s 游戏 SIGSEGV，fault addr `0x20`，栈 `#09 libmain.so (hunt_creature_tick+960)`，对应原代码 `hunt_call(g_hunt_catchNet, NULL, ...)`。
- **根因**：不是参数/签名错误（日志 `huntnet` 已确认 `GasSendCatchByNetReq` 是精确静态签名）。崩溃前主线程日志有 `E Unity: Allocator.Temp allocations are only allowed on the main thread or job worker thread with an explicit ManagedTempMemScope`，栈为 `InsectNet.GasSendCatchByNetReq → GameplayEventData → GameplayTag → InferredTagEnumerator → Unity.Collections.Array.Resize → AllocatorManager.Try`。`GasSendCatchByNetReq` 内部走 `Unity.Collections.Allocator.Temp`；`nativePump` 所在 Android UI 线程（`tid==pid`）不是本游戏 Unity 引擎主线程（独立 `UnityMain` 线程，日志 tid 不同），分配失败返回空指针后托管代码继续解引用 → 原生 SIGSEGV。
- **修复**：主线程限定调用统一走 PlayerLoop `updateFunction` 调度器（`hunt_main_post` → `hunt_unity_main_tick`），并用全局动作锁保证发请求后留在原地等待回包；不再用 `Request_CatchInsectReq` 裸包或 `SimulateButtonPress` 试验路径替代。详细线程约束与状态机见仓库根 `AGENTS.md`。
- **前置拦截**：`scripts/check-guards.ps1` 静态检查（构建 `build-native.ps1` 自动执行）：主线程限制方法只能在 `hunt_unity_main_tick` 里调用、`hunt_creature_tick` 只能 `hunt_main_post`、必须保留心跳门控和全局动作锁、安装器必须读元数据偏移。验证恢复后按 `huntmain: ... ok=1` / `huntinsect: queued on Unity main` 日志验证并补真机结果。

### 2.7 其它已完成的小功能

- 四个页面（通用/透视/自动化/外观）各自**可滚动**，控件不挤；时间倍率按钮文字完整显示
- 透视总开关、总开关与设置持久化（SharedPreferences）
- 悬浮球最小化/恢复动画

---

## 3. 没搞定的功能 & 试过哪些办法

### 3.1 炫彩 & 星级 ESP（最终删掉了）

试过：

- 星级：实体 `HasTag(crare/crare_rare/crare_epic/crare_legendary)` → 全是 0
- 星级：`Entity.get_ConfigId` + `B153BE934122BE77.B0C1769E23BB48C5(configId, tag)`（PC 的 configHasTag）→ 4 个 crare 标签全是 false
- 全量扫 `EntityTagTags` 的字段名：真正的品质标签是 `ingredients_ingredients_rank_ingredients_golden` / `..._purple`（只有这两个子标签）
  - 对照实物（用户提供的两条鱼）：**红鲑 = golden = 2 星**；**主刺盖鱼 = purple = 3 星**（游戏里截图对过）
  - 按这套写过（purple→3★ golden→2★ 其它→1★，对 D/F 都算），但用户反馈显示仍不正常，最终放弃
- 炫彩：`Creature.GetCreatureColorVariantId(entity)` 一律返回 0
- 炫彩真正字段在 `Fish` 组件上：`_appliedColorVariantId`、`_appliedColor`、`_appliedSizeScale`、`configId`、`_entity`  
  但 `Fish` 是 MonoBehaviour（GalleryFishTankMono 下的嵌套/Mono），**拿不到实例**（见 3.4 的实例困境）
- 做过一个炫彩弹窗（Dynamic Island 风格+彩虹蛙图）与 ESP 彩虹字，最后**按用户要求全删**（只保留标签）

### 3.2 浇水 ❌（禁用）

PC 做法：`Farming.CallWaterToTargets(player, List<ulong> targets, ulong heldItemGuid)`，私有 list = `CsPacketModuleUtil.GetItemGuidList(1)` 拿原型 → `GetRange(0,0)` 复制 → `Add(targetGuid)`。

安卓实际：每一步都成功（`Tool.GetCurrentHoldingItemGuid` 有值、proto/list/add 都对、签名也校验过：`(Entity, List<UInt64>, UInt64)`），**一进 `CallWaterToTargets` 内部就空指针崩**（SIGSEGV，地址 0x20），加了 `0 &&` 停用。

### 3.3 植物采集（花/作物）❌

- 低层 `Interaction` 四件套全无效：`TriggerInteraction(player,target,tag)`、`TryInteract(player,target,tag,slot)`（返回 false）、`SimulateButtonPress` + `SimulateButtonPhase(Down/ShortUp)`、`SimulateButtonPhase` 单独
- `InteractionManager` 的按钮回调链（`ButtonPressed/1`、`OnButtonCallBack/1`、`TryProcessHarvest/9`…）**拿不到实例**（见 3.4）
- `Farming.CallHarvestToTarget(ulong, ulong, Action<GameplayEventData>)`：传 null 回调 → **进世界就崩**（PC 注释也警告过 null 回包会崩）
- 网络层 `Request_HarvestPlantReq(handler, Proto.HarvestPlantReq, Action<...>)`：字段已确认 `sceneId_/isFromNpc_/npcGuid_/targetGuid_`，`Interaction.GetSceneIndex()` 返回 0（无异常），PreCheck=1，请求发出无异常但**服务端无反应**
- `Request_PlayerInteractReq` 是社交交互（NpcChat/拍照/送花…），跟种植无关，排除
- 尝试过 `InteractionManager` 的 XLua 桥、对象池、静态字段、字段类型扫描，均失败（见下）

> 注：**花能被自动拾取**（走 2.4 的 `Request_PickUpEntityReq`），但那是“拾取”，不是“收获/采集”语义的作物收获。

### 3.4 通用的「拿不到实例」困境（多个功能都卡在这）

- `Object.FindObjectsOfType(Type)` → `ExecutionEngineException`（主线程 attach 后依旧）
- `Resources.FindObjectsOfTypeAll(Type)` → 返回 null
- 全类扫描：**没有任何字段** 声明类型是 `InteractionManager`；`InteractionManager` 也没有静态字段
- `InternalGlobals.objectTranslatorPool`（XLua）→ ObjectTranslatorPool → ObjectTranslator → `objects`（ObjectPool，`Slot[]`，Slot={int next; object obj}）→ 全量枚举 1406 个对象，**没有 InteractionManager / FishingRod / FishingRodObj / FishingDragTask**
- 场景遍历：`SceneManager.get_sceneCount` / `GetSceneAt` / `GetRootGameObjects` 都能调（世界内 roots 到 18 个），但 `GetComponentsInChildren(FishingRodObj 的 Type)` **全部抛异常**（`comps=null, exc≠0`）——说明这些类不是 `UnityEngine.Component`，不是挂场景组件的
- `Entities.GetEntityData(player)` 返回 null（两个单参重载 `GetEntityData(Entity)` / `GetEntityData(UInt64)` 都试过；已按 param 类型精确选 Entity 版本）

### 3.5 钓鱼 ❌（所有办法都试了）

PC 端做法（`fishing_runtime.inl` / `fishing_instant_runtime.inl`）：
- 自动收杆：读 `FishStage`（Idle/Throw/Wait/Touch/Eat/Struggle/Lose/Success/GetEmpty/Perform），`Eat` 后等 100ms 用 **Windows 鼠标 SendInput** 按住，离开 Eat/Struggle 松开（`FishingController` / `FishingMouseGuard`）
- Instant 钓鱼：**MinHook** 按固定 RVA 挂 `FishingDragTask.OnTick` / `OnEvaluated` / `SuccessReturnFalse` / `TaskEventHandler_OnSuccess`，改判定 + 接管 `MapPlayAttackRsp` 回包

安卓上试过：
1. 把 `Request_PickUpEntityReq` 用到鱼 F 上 → 无反应
2. `Interaction` 系（见 3.3）→ 无反应
3. 类扫描找到：`FishingRod`（字段 `_state:FishingState`、`_owner:Entity`、`_obj:FishingRodObj`、`_yupiao` 等；方法 `get_State/0`、`ThrowUpdate`、`WaitUpdate`、`PerformUpdate`、`TouchUpdate`、`OnTouch`…）、`FishingRodObj._rod`、`FishingDragTask._fishingRod`、`FishingDragTaskNode._task`、`FishingState` 枚举：
   - `HideAll=0, Twinkle=1, Enlarge=2, Normal=4, Struggle=8`
   -（另有两个混淆类 `A51AE58B6516EBA6.BB2BA87C3261B005`、`ADC13602E48E5B4F.A578DDF35F0DD00D` 持有 `FishingRod`）
4. 全类方法返回类型扫描：只有 `FishingRod.get_State` 和 `A3B9B66761015832.B07322D424DBF12C` 返回 `FishingState`，**没有静态状态查询**
5. `FishingPrivateUtil` 不是类（只是一堆 `FishingPrivateUtil*Node` 独立类），静态查询不存在
6. XLua 对象池没有钓鱼对象
7. 场景遍历（根对象 18 个）找不到 `FishingRodObj`（不是 Component，`GetComponentsInChildren` 抛异常）
8. **hook 路线**：`FishingDragTask.OnTick` 的 MethodInfo 首个 8 字节 = `methodPointer`（0x7078fa7e54，在匿名可执行段，`dladdr` 查不到）；`mprotect(page,0x1000,RWX)` 失败 **errno=13 EACCES**（Android 16 AOT 代码 execute-only / XOM），**没法写跳转字节**，inline hook 走不通
9. 曾想改 `Il2CppMethod` 里的 `invoker_method` / `methodPointer`（这两个在可写数据区），但游戏里直接调用不走它们，收益有限，未继续

**结论**：钓鱼目前没有可行入口；钩子路线被 XOM 挡死，托管入口全试完。

---

## 4. 已确认的底层事实（给后来者）

- 全局元数据加密（`MHY\x01`），所有查找必须运行时做；`il2cpp_class_from_name(img,"", "Player")` 因有 2 个同名 `Player` 返回 null → 用**锚点方法扫描**（如 `GetEntityControlledByLocalPlayer` 选到 22263 号那个）
- 重要类/方法名（已确认存在）：
  - `Entities.GetCurrentSceneEntityManager / GetPlayerEntity / GetEntityData / GetEntity`
  - `EntityQueryExtension.GetRealPosition / GetPosition / GetDisplayName / HasTag / IsPlayer / IsNpc / IsDropItem / IsGadget`
  - `SphereLandCharacter.GetSpherePosition`
  - `Camera.GetMainCamera`、`UnityEngine.Camera.get_worldToCameraMatrix / get_projectionMatrix`
  - `Locomotion.TryResolveAndSetPosition`、`CsUIUtil.SetEntityPositionByGuid`
  - `Time.set_timeScale`
  - `NetHandleExtension.Request_PickUpEntityReq / Request_HarvestPlantReq / Request_PlayerInteractReq / Request_ItemDropToMapReq / Request_MakeByRecipeReq / Request_CookRecipeTryReq / Request_CookwareSwitchReq / Request_CatchInsectReq / Request_InteractEntityStart / Request_InteractEntityStop / Request_PlayPlantItemToScenReq / Request_NpcPlantCropReq / Request_LikeRecipeReq / Request_CookAccelerateStartReq / Request_CookAccelerateEndReq / Request_CookFinishBatchReq / Request_CookRecipeCollectReq / Request_GadgetInteractReq / Request_SceneInteractiveActionStartReq / Request_SceneInteractiveActionRespondReq / Request_SceneInteractiveActionStopReq / Request_SceneCreatureTankInteractReq / Request_NpcSpecialInteractionReq / Request_ReportFishPointAreaReq`
  - `CsPacketModuleUtil.GetItemsByBackPackType / DropItem / GetItemGuidList / GeTemporaryBagItems / GetItemsByBackPackType`
  - `Farming.CallWaterToTargets / CallHarvestToTarget / CanCropBenefitFromWatering / GetPlantInfoOnCrop / IsHarvesting / IsToolSwitching`
  - `BEntityCfg.GetLootConfig(config)` → 值类型；`type` 属性用 unbox 后的 this
  - `Interaction.HasSlot / GetBestSlotByTag / CanInteractFrom / TriggerInteraction / TryInteract / SimulateButtonPress / SimulateButtonPhase / GetCurrentInteractTag / GetCurrentInteractTarget / GetCurrentInteractSlotId`
  - `InteractionButtonPhase.Down=0 / ShortUp=1`；交互动作标签 8 个：`interaction_avatar_tool_pickflower/harvest/harvest_king/pick_dew/pick/shake/cut/mine`
  - `InteractionManager`：`ButtonPressed/1, OnButtonCallBack/1, TryProcessHarvest/9, ButtonTick/0, QueryButtonSlot/1, GetButtonSlotByTag/1, FetchButtonGUID/0, GetAllTargets/0, ShowButton/3, get_IsShowButton`…
  - `Fish` 组件字段：`_appliedColorVariantId / _appliedColor / _appliedSizeScale / configId / _entity`
  - `FishingState` 枚举、`FishingDragTask` 方法表（`OnInput/1, OnTick/0, AuthorityOnTick/0, TryActivate/0, SuccessReturnFalse/1, …`）
- `System.Type.GetType("全名, 程序集", ...)` 可用（`Assembly-CSharp`、`Assembly-Common`），`System.Activator.CreateInstance(Type)` 可造 protobuf 对象（`Proto.HarvestPlantReq` 就是这么建的）
- 网络请求方法都可传 `null` 回调（`Request_PickUpEntityReq`、`Request_HarvestPlantReq` 验证；`Farming.CallHarvestToTarget` 不行，会崩）
- `Proto.HarvestPlantReq` 字段：`sceneId_`(uint32) `isFromNpc_`(bool) `npcGuid_`(uint64) `targetGuid_`(uint64)
- `Proto.PlayerInteractionType` 是社交交互枚举（NpcChat/SendFlower/ShowOff…）
- `Entity` 值类型：guid@0x0（8 字节）、serial@0x8（4 字节），共 16 字节
- API 表 236 槽只有 53 个名字已知；**没有** type_get_object / object_new / method_get_pointer 之类（所以 `Type.GetType`+`Activator` 或读 MethodInfo 内存字段是必需的）

---

## 5. 目前能用的 / 不能用的 一览

| 功能 | 状态 |
|---|---|
| ESP 标签（分类/距离/名字/总开关/持久化） | ✅ |
| 球面变换 + 相机投影 | ✅ |
| 飞行（悬停） | ✅ |
| 时间倍率 | ✅ |
| 传送 | ✅ |
| 自动拾取（掉落 D + 采集 G，`Request_PickUpEntityReq`） | ✅ |
| 自动作业（`autoop`：砍树/采花/收作物 + 自动切换工具 + 实时状态） | 🟡 已实现并真机验证：自动采花 `Request_PlayAttackReq op12` 11 株全部收获确认；砍树（缺斧头）与收作物（场景无作物）待实机触发 |
| 自动钓鱼（靠近鱼 → `Request_PlayAttackReq` 直接抓；已抛竿 `Eat/Struggle` → `FishingRod.OnTouch` 收杆） | ✅ 已实现；真机进世界待实测 |
| 自动捕虫（自动切捕虫网 + 传送到昆虫旁 → Unity 主线程 `InsectNet.GasSendCatchByNetReq`） | 🛠 修复 UI 线程直调导致的原生闪退；静态守卫与编译通过，待恢复真机验证主线程调度与新 APK |
| 自动赶海（传送到生物旁 → `SeaHunting.SendSeaHuntingSucceededMsg`） | ✅ 已实现；真机进世界待实测 |
| 自动丢东西（备用背包 Temporary/Momentary → `DropItem`） | ✅ |
| 四页面滚动、设置持久化 | ✅ |
| 星级/炫彩 ESP | ❌ 已删（理由见 3.1） |
| 浇水 | ❌ 禁用（`CallWaterToTargets` 崩溃） |
| 花/作物收获 | ❌（低层交互无效、`HarvestPlantReq` 服务器不认） |
| 钓鱼 | ❌（所有路走尽，见 3.5） |
| 自动做饭 | ❌ 未做（接口签名已确认：`Request_MakeByRecipeReq`、`Request_CookRecipeTryReq` 等） |

---

## 6. 给后来者的建议

1. **主线程**是命门：任何 `runtime_invoke` 的网络/场景/UI 类调用，先在 Java 主线程 attach il2cpp 再调；后台线程只做读数据类调用。
2. 找实例最可靠的还是**运行期路径**：`Entities.GetCurrentSceneEntityManager`/`NetHandler.get_instance` 这类单例 API；别指望 `FindObjectsOfType`（ExecutionEngineException）。
3. 想要**强校验类**的字段（如 `Fish._appliedColorVariantId`）不是 Component 时，`GetComponentsInChildren` 会抛异常；可以试从实体对象（场景对象/`Fish` 的 `_entity`）反向查，或从工具/手持物链路找。
4. Hook 路线在 Android 16（XOM）上不可行；除非改走 **Xposed/LSPatch 式**注入或 **ptrace**，否则需要游戏本身的可写函数指针。
5. 若继续做自动做饭，先看 `Request_MakeByRecipeReq/2`、`Request_CookRecipeTryReq/5`、`Request_CookwareSwitchReq/4` 的 Proto 参数类型，再构造消息（`Activator.CreateInstance` 方式已验证可用）。
6. 新增的钓鱼/捕虫/赶海日志统一带 `hunt` 前缀；`huntfish:` 行可以确认鱼竿状态机和 `OnTouch` 是否真正推进了玩法，`huntinsect:/huntbeach:` 行可以确认手持工具、目标和调用异常。若 `Eat` 阶段需要长按而不是点按，可把 `hunt_fish_tick()` 中 100ms 的调用间隔改为游戏实际需要的节奏，或在 Java 侧增加无障碍手势长按作为备选。

> 本仓库内容仅用于单机/自建账号的学习与研究，请勿用于任何在线联机场景或违反游戏用户协议的行为。祝火焰继续燃烧 🔥
