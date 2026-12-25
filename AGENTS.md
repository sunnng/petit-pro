# Petit Pro 防错守则（原生 / IL2CPP）

本文件记录会直接影响真机稳定性的约束。改 `src/native/wrapper.c` 前先读；构建后仍须过 `scripts/check-guards.ps1`。

## 线程模型：UI 线程 ≠ Unity 主线程

- `nativePump`（`Java_naiwa_Overlay_nativePump`）运行在 **Android UI 线程**（`tid == pid`）。探针线程、后台线程更不能调用 Unity 场景/事件 API。
- 本游戏引擎在独立的 **`UnityMain`** 线程跑 Unity 主循环。用真机日志确认：`Unity` 标签日志的 tid 与 `Naiwa` 泵线程不同。
- 普通只读查询、`Request_PlayAttackReq`、`EquipToolByMakeGuid` 等可在 `nativePump` 调用；但**只要托管方法内部经过 `GameplayEventData` / `GameplayTag` 枚举 / `Unity.Collections.Allocator.Temp`，就必须在 Unity 主线程执行**。在 UI 线程调用会先出现 `Allocator.Temp allocations are only allowed on the main thread...` 的 `E Unity` 日志，随后在 `hunt_creature_tick` 对应调用处 SIGSEGV（fault addr 0x20）。

### 已有主线程调度器（必须复用）

- `hunt_main_post(kind, player, target, guid)` 入队（互斥锁）；只由 `hunt_unity_main_tick` 在 Unity 主线程消费并调用捕获方法。
- `hunt_unity_main_tick` 是原始 `void(void)` 回调，通过 `hunt_main_install` 的 `PlayerLoop` 注入获得帧回调：
  - `GetCurrentPlayerLoop` → 读取元数据偏移（必须与 `0/8/16/24/32` 完全一致，不符就失败退出，禁止硬猜偏移）。
  - 追加一个 `updateFunction = &hunt_unity_main_tick` 的顶层子系统（`Array.CreateInstance(Type, n+1)` + `Array.Copy`，新数组数据从 `+0x20` 起、元素 40 字节）。
  - `SetPlayerLoop` 安装。`hunt_main_ensure` 以心跳 `g_hunt_main_last_ms` 做 2 秒新鲜度检查并在丢失时重装。
- 新增任何“主线程限定”托管调用：先在 `HuntMainTask` 加字段/种类，再在 `hunt_unity_main_tick` 里调用；**禁止**在 `hunt_creature_tick` 或 `nativePump` 路径直接调。
- 已确认走队列：`InsectNet.GasSendCatchByNetReq(Entity, Entity)`、`SeaHunting.SendSeaHuntingSucceededMsg(Entity, Entity)`。`hunt_init` 只用 `find_method_exact` 绑定它们（静态、`System.Void`、两个 `miHoYo.HYG.Entities.Entity`），禁止用按名字+参数个数的 `gm()` 绑定事件/静态方法。

## 采集动作状态机

- **一次只做一个采集动作**：`g_hunt_main_pending || now < g_hunt_action_until` 直接 return，禁止在发包后同一轮/下一 tick 因“按目标冷却”切到另一只目标。历史上两个昆虫同时在范围内会每 16ms 互相切换传送，并打断上一只的交互/回包；入队后必须 `g_hunt_action_until = now + 2200` 并留在原地等待响应。
- 主线程回调执行前再次校验 `g_hunt_on[kind]` 与 `hunt_entity_is_world_target(t.target)`；实体失效/场景切换只跳过并写日志，不重放旧请求。
- 切网失败（未持网/没有捕虫网/调用被拒）只写节流日志 `huntinsect: net not held ...` / `auto-equip`，不移动、不发捕获请求。
- 主线程没有心跳（`g_hunt_main_ready=0` 或 `g_hunt_main_last_ms` 超过 2 秒）时，捕获分支持续跳过并写 `dispatcher not ready; capture skipped`，**绝不回退为 UI 线程直调**。

## 排查与验证速查

- 构建：`pwsh scripts/build-native.ps1`（自动跑 `scripts/check-guards.ps1`）→ `pwsh scripts/build.ps1 -SkipNative` 或全量 `scripts/build.ps1`。
- 崩溃诊断优先级：先看崩溃前主线程 `E Unity` 栈（它会直接点名触发方法与线程限制），再看 `CRASH`/tombstone 的 `libmain.so (hunt_...+偏移)`；用带 `-g -O2` 的副本 + `llvm-addr2line` 对齐 PC。
- 正常日志序列（自动捕虫）：`hunt: init ... net=0x...` → `huntmain: PlayerLoop updateFunction installed ...` → `huntinsect: approach ...` → `huntinsect: queued on Unity main target=...` → `huntmain: insect target=... ok=1 exc=0x0 ... count=N`。`ok=1` 仅代表托管调用无异常，实际捕获以游戏内实体消失/回包为准。
- 设备可能停在 SDK 登录页；重装后需等标题加载出「进入游戏」再点，坐标随分辨率变化，先截图确认，不要盲点旧坐标。
