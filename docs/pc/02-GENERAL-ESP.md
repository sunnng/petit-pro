# 2. 通用页 · 实体透视 · 卡牌透视

## 2.1 通用页（`DrawGeneral`）

### 2.1.1 一键脱离卡死（Unstuck）

| 项 | 内容 |
| --- | --- |
| 位置 | 通用页 → 快捷操作卡片（通用页第一张卡） |
| 操作 | 主按钮「一键脱离卡死」；下方根据状态显示提示（接口未就绪 / 角色加载后可用 / 队列满 / 请求已提交 / 游戏拒绝 / 调用失败 / 冷却 / 状态变化取消） |
| 前置条件 | `runtimeReady && unstuckReady(玩家实体有效) && 心跳存活(<2s) && now>=unstuckNext && 1s 点击冷却` |

**绑定**

- `miHoYo.HYG.LuaBridge.CsGameplayUtilitiesCommonUtil.UnstuckScene()` — 静态，`System.Boolean ()`，无参。返回 true 仅代表**请求被接受**，不代表已完成。
- 延迟解析（第一次 `UpdateUnstuck`）：`metadata::Class` + `metadata::Method`。

**流程**

1. 按钮 → `Push(Command{action=Unstuck, playerGuid, playerSerial})`；若队列满提示。
2. `TickImpl` 对 `Unstuck` 单独处理：要求 `s.unstuckReady && 心跳未超时未过期(<=2000ms) && command.playerGuid/serial == 当前玩家`，否则结果 `Cancelled`。
3. `UnstuckAction::Run(now, invoke)`：本地 1000ms 去重（`next=now+1000`），调 `UnstuckScene()`：
   - 托管调用返回 false/异常 → `Failed`
   - 返回 accepted=false → `Rejected`（常见：游戏冷却中或当前状态不允许）
   - accepted=true → `Requested`
   - `now < next` → `Cooldown`
4. 执行后立即 `break`，本批剩余命令不处理（脱困可能切场景/重载）。

**移植提示（安卓）**

- 纯静态无参调用，最易移植；需要 `class_get_type`/字段/常量池？不需要，只需按类名+方法名+0 参 `bool` 返回匹配。
- 安卓端已有 `fc_scan` 按锚点找类/方法（`g_t[45] get_method(cls,name,paramCount)`）。
- 可作为**通用页第一个落地功能**；无需任何 hook/SendInput。

### 2.1.2 解除帧率上限（FPS Unlock）

| 项 | 内容 |
| --- | --- |
| UI | 性能卡片：开关「解除帧率上限」（`s.fpsRequested || restoreFpsPreference`）；「显示 FPS 指示器」开关；提示"关闭后恢复游戏原有帧率设置" |
| 生效条件 | `runtimeReady && fpsAvailable && alive(心跳<2s)`；`fpsAvailable` = 4 个绑定全解析成功，可选功能失败不影响其它功能 |
| 持久化 | `unlock_fps`（下次启动在运行时就绪后自动 `Push(UnlockFps)`）、`show_fps_indicator` |

**绑定（UnityEngine.CoreModule）**

- `UnityEngine.Application.targetFrameRate` — 静态 int 属性（get/set）
- `UnityEngine.QualitySettings.vSyncCount` — 静态 int 属性（get/set）
- 校验：getter 无参返回 `System.Int32` 且静态；setter 单参 `System.Int32` 返回 `System.Void` 且静态。

**`FpsUnlocker` 状态机**

```cpp
Update(read, setTarget, setVSync):
  cur = read();                             // {target, vsync}
  if (requested && !captured) { original = cur; captured = true; }
  if (!captured) return cur;
  desired = requested ? {-1, 0} : original; // 关闭时恢复原始值
  if (cur.vsync != desired.vsync)  setVSync(desired.vsync);
  if (cur.target != desired.target) setTarget(desired.target);
  if (changed) cur = read();                // 读回校验
  if (cur 不匹配 desired) throw "readback mismatch; retrying on main thread";
  if (!requested) captured = false;
  return cur;
```

- 每 50ms `UpdateFps` 执行一次；**持续纠偏**（游戏改回帧率会再次写入）。
- `requested` 由命令队列的 `UnlockFps`/`RestoreFps` 设置（2s 过期）；`restoreFpsPreference` 在下次运行时启动时执行一次。
- HUD 显示 ImGui `io.Framerate`（`.1f FPS`），`fpsUnlockActive` 时追加「已解锁」。

**移植提示（安卓）**

- 也是纯静态属性 get/set，无 hook。注意安卓上 `Application.targetFrameRate` 实际受系统刷新率/温控/Unity 内部 vsync 影响，效果需真机验证；恢复依赖保存 original，进程内保存即可。
- 用 `SharedPreferences` 存 `unlock_fps`。

### 2.1.3 时间缩放（Time Scale）

| 项 | 内容 |
| --- | --- |
| UI | 时间卡片：0..10 滑块（`%.2f x`），应用 / 暂停(0) / 正常速度(1) / 恢复(original)；无开关 |
| 持久化 | `time_scale`（0..10，仅滑块目标值；**不自动应用**，需点击应用） |
| 命令 | `SetScale{scale}`、`RestoreScale`（不受玩家实体校验限制，登录界面/加载界面也能用）；`ValidScale = isfinite && 0<=v<=10`；命令 2s 过期 |
| 读回 | 每 150ms `Time.timeScale` getter 读入 `s.scale`；`scaleChanged = |scale-original|>1e-4` |

**绑定**

- `UnityEngine.Time.timeScale` — 静态 float 属性（get/set），校验 setter 参数 `System.Single`。

**逻辑**

- 首次 SetScale/RestoreScale 时捕获 `originalScale = 当前读取值`（`scaleCaptured` 进程内一次）。
- 应用：`timeSet(value)` → 读回 `s.scale` → 状态 "Time scale applied"。
- 恢复：恢复为捕获的 `originalScale`（若未捕获过则 1.0）。
- 暂停按钮即 `SetScale(0)`；正常速度 `SetScale(1)` 同时把 prefs 目标值改回 1。
- 无开关；`RuntimeTick` 中 150ms 的常规采样一直在读当前倍率。

**移植提示（安卓）**

- 安卓已有（action=100，范围 0.25–5.0）——若要与 PC 对齐可把范围放宽到 0..10 并加「恢复原始倍率」按钮。
- PC 端对倍率不做任何上限保护（由游戏自己承担）；注意多人/联机场景不要使用。

### 2.1.4 坐标传送（Teleport / Save / Return）

| 项 | 内容 |
| --- | --- |
| UI | 显示当前位置 `x / y / z`（`%.2f`）；`InputFloat3` 目标坐标；按钮：读取当前位置、保存位置、返回保存位置（仅 `hasSaved` 可用）、传送到目标位置（主按钮，`ValidPosition(target)` 才可用） |
| 持久化 | `target_x/y/z`（每次有效编辑即写，范围 ±1e6） |
| 禁用条件 | `!runtimeReady || !playerReady || !alive`；`playerReady` 还要位置有效 |
| 会话状态 | `saved{ x,y,z }` + `hasSaved` + `savedGuid/serial`；玩家/序列号变化或 `!playerReady` 时 `hasSaved=false` |

**绑定**

- 玩家实体：`Player.GetEntityControlledByLocalPlayer()` → `miHoYo.HYG.Entities.Entity`（16B 值类型），**静态**。
- 位置：`EntityQueryExtension.GetPosition(Entity)` → `UnityEngine.Vector3`，静态。
- 传送：`Locomotion.TryResolveAndSetPosition(Entity, Vector3, bool, bool, E70E8CA3FE7F4B93&)` → `System.Boolean`，静态（`E70E8CA3FE7F4B93` 是 120 字节放置结果结构体，第 5 参为输出）。
  - 调用：`bool a=false, b=false; alignas(16) uint8_t result[120]{}; args={entity.data(), &target, &a, &b, result}`。
  - 使用游戏自身放置校验（`a/b=false`），返回 accepted；之后**重新读取位置**再更新 `s.position`，位置无效时提示"waiting for valid player position"。
- `Entity.IsValid` 属性（bool，实例）用于 `playerReady` 最终校验。
- `ValidPosition`：x/y/z 有限且在 ±1e6 内；**0,0,0 是合法世界坐标**；读取失败返回 NaN 永不当目标。

**命令与结果**

- `SavePosition`：把当前 `s.position` 存到 `s.saved` 并绑定当前 guid/serial。
- `ReturnPosition` / `Teleport`：目标分别是 `s.saved` / command.position；都走 `TryResolveAndSetPosition`；`Log` 输出 accepted、target、actual。
- 玩家实体切换/失效 → 命令丢弃（`"Player changed or is unavailable; command discarded"`）。

**移植提示（安卓）**

- 安卓已有传送（action=101，调用同一 `TryResolveAndSetPosition`，placement 128 字节清零）。
- 待补：**保存当前位置 / 返回保存位置**（只是客户端保存一个 Vec3，在 `hasSaved` 时再调一次传送）；会话内按 `guid+serial` 绑定即可；关闭/切图后清空。
- 位置读取需 `Entity.IsValid` 校验，避免在加载中读取残留实体。

### 2.1.5 菜单热键（Menu hotkey）

- 默认 `Insert`（VK 0x2D），可修改；捕获在下一次 `WM_KEYUP` 取 `wp`（ESC 取消），与自动化/自动丢热键冲突检测，冲突显示「该按键已被其他功能使用」。
- WndProc 在 `WM_KEYUP` 且 `wp == menuHotkey` 时 `menuVisible = !menuVisible`（只在游戏窗口过程里，且 `allowed`：前台、未在捕获、无 IME、非输入框焦点、无 Ctrl/Alt/Shift/Win）。
- 保存 `menu_hotkey`；**改成新热键后旧热键立即失效**（捕获时 `menuHotkeyCapturing` 吞掉所有键）。
- 安卓不适用按键绑定；保持悬浮球点击/面板最小化。

### 2.1.6 无视负荷上限（Ignore load limit）

| 项 | 内容 |
| --- | --- |
| UI | 开关「启用绕过」；显示 `已挂钩检查 N`、`已放行 M`；失败提示「挂载失败，详见日志」；未开启显示「开启后生效」 |
| 持久化 | `ignore_load_limit`：INI 结构默认 `true`，但运行时原子量 `ignoreLoadLimit` 默认 `false`，且 `LoadPreferences()` 里**没有**把 `preferences.ignoreLoadLimit` 赋给原子量（参考源码中实际是每次启动默认关闭，直到用户手动切换一次。移植时建议修正为启动即按持久化值生效） |
| 说明 | 只绕过**客户端**检查；服务端若仍校验可能拒绝请求；种植回包观察器被 `#if 0` 关闭 |

**注释里的原始目标方法（`loadlimit_runtime.inl` 顶部）**

```
Shovel.CheckLoadLimitForPlanting(uint32, Vector3, bool)              -> bool
Shovel.DoShovelRuleCheck(...)                                       -> ShovelRuleCheckResult (LoadLimitFailure)
MiniPlanetDIYEditHandler.IsDecorationLoadLimitReached(...)          -> bool
BlueprintAreaSelectTool.CheckBlueprintLoadLimit(List<...>)          -> bool
```

**实际解析并在开关打开时安装的 4 个钩子（MinHook，懒安装）**

| 方法 | 所在类 | 参数 | 钩子返回值 | 语义 |
| --- | --- | --- | --- | --- |
| `CheckLoadLimitForPlanting` | `Shovel`（先查 `miHoYo.HYG.Entities.GameplayUtilities.Shovel`，否则 `""` 命名空间下 `Shovel`） | `(UInt32, Vector3, Boolean)` → bool | 恒 `true` | true=该位置可种植（游戏在 false 时阻止） |
| `IsDecorationLoadLimitReached` | `MiniPlanetDIYEditHandler` | `(UInt32, UInt32)` → bool | 恒 `false` | false=未达上限/允许 |
| `TryGetEntityOnTerrainPlaneByCell` | `Shovel`（只按名字+2 参数匹配，避开类型名比较） | 2 参 | 恒 `false` | false=该格无实体占用 |
| `CanPlaceConfigIdOn` | `Shovel`（名字+7 参数） | 7 参 | 恒 `true` | 允许放置 |

- 查找做了 null-safe + SEH（有些混淆类命名空间指针为 null，直接 `strcmp` 会崩）。
- `ShovelRuleCheckResult` 枚举静态字段读出 `Suc`（默认 0）和 `LoadLimitFailure`（默认 4）；代码里预留了 `LoadLimitRule6Hook/Rule7Hook` 把 `LoadLimitFailure` 改写成 `Suc`，但**当前没有安装**（对应 `DoShovelRuleCheck` 的重载因泛型/可空类型签名风险未解析）。`ShovelRule6/7` 类型方法是 6/7 参数通用签名。
- 蓝图检查 `CheckBlueprintLoadLimit(List<...>)` **未解析**（泛型 List 签名无法安全匹配）。
- 开关：`UpdateLoadLimit` 每 50ms 检查 `wanted != enabled`，逐个 `MH_EnableHook`/`MH_DisableHook`；安装后记录 `hookCount` 与 `rewrites`（rewrites 仅在 Rule6/7 中递增，实际为 0），状态栏显示 `Bypass active; results forced: N`。
- 失败处理：解析异常 → `faulted=true, available=false, error`；hook 安装失败则逐个跳过、统计实际安装数。

**移植提示（安卓）**

- 安卓端 XOM 无法 MinHook，但这里并非必须挂钩：可尝试在**调用方之前**直接改内存/结果字段（不可行），或改用纯托管方式（这些检查是实例/静态方法，通常由游戏内部 `Shovel`/DIY 流程调用，无法绕过调用方）——**不可直接移植**，除非找到玩家可调用的、能覆盖负荷限制的托管入口，或利用游戏配置对象（例如修改上限字段，类似建造镜头临时改字段的思路，但需找到实例）。
- 建议标为**低优先级/暂缓**，并在安卓文档中注明原因。

---

## 2.2 实体透视（ESP，`EspTick` / `DrawEsp`）

### 2.2.1 设置与 UI

| 项 | 内容 |
| --- | --- |
| 页 | 透视页 → 「显示目标」「标记样式」「卡牌 ESP」三张卡 |
| 类别（`EspKind` 位） | bit0 `Player` 其他玩家、bit1 `Npc` NPC、bit2 `Collectable` 采集物、bit3 `Drop` 掉落物、bit4 `Gadget` 其他互动物、bit5 `Tree` 树木、bit6 `WaterBud` 未浇水花苞、bit7 `Fish` 鱼类；`EspAll=0xFF` |
| UI 类别列表 | 2 列复选：`其他玩家 / NPC / 采集物 / 掉落物 / 其他互动物 / 树木 / 未浇水花苞 / 鱼类` + 「全部隐藏」按钮（`mask=0`） |
| 标记样式 | 显示名称 / 显示距离 两个复选；显示范围滑块 **25–1000m**（`%.0f m`）；标记高度滑块 **-2–3m**（`%.2f m`，相对目标的世界高度偏移，默认 0） |
| 限制 | `EspSettings` 默认 `maxDistance=300, names=true, distances=true, anchorHeight=0`；`Configure` 强行 clamp（mask&=0xFF；NaN→默认；距离 25..1000；高度 -2..3） |
| 持久化 | `esp_mask / esp_distance / esp_height / esp_names / esp_distances` |
| 可用性提示 | `mask!=0 && !esp.Read().available` → 「透视暂不可用，请查看日志」 |

### 2.2.2 绑定清单

| 类 | 成员 | 签名 | 用途 |
| --- | --- | --- | --- |
| `Entities`（全局命名空间） | `GetCurrentSceneEntityManager` | static `EntityManager ()` | 当前场景实体管理器 |
| `miHoYo.HYG.Entities.EntityManager` | `DontUseThis_GetAllEntity` | 实例 `List<Entity> ()` | 场景全部实体（只读快照，不要修改列表） |
| `System.Collections.Generic.List<Entity>` | `Count` / `Item` | `int Count` / `Entity get_Item(int)` | 动态按 `list` 对象类缓存 getter，不硬编码类型名 |
| `Camera`（全局命名空间） | `GetMainCamera` | static `UnityEngine.Camera ()` | 主相机（失败回退 `UnityEngine.Camera.main` 属性） |
| `UnityEngine.Camera` | `rect` | 实例 `UnityEngine.Rect ()` | 相机视口（x,y,width,height） |
| `UnityEngine.Camera` | `worldToCameraMatrix` | 实例 `Matrix4x4 ()` | 视图矩阵（列主序 `m[row+col*4]`） |
| `UnityEngine.Camera` | `projectionMatrix` | 实例 `Matrix4x4 ()` | 投影矩阵 |
| `miHoYo.HYG.Entities.EntityQueryExtension` | `GetRealPosition` | static `Vector3 (Entity)` | 实体世界坐标 |
| `SphereLandCharacter`（全局命名空间） | `GetSpherePosition` | static `Vector3 (Unity.Mathematics.float3)` | 星球曲面世界变形（先变形，再乘线性矩阵） |
| `EntityQueryExtension` | `IsPlayer` | static `bool (Entity, bool)` | 第二参传 `false` |
| `EntityQueryExtension` | `IsNpc` / `IsDropItem` / `IsGadget` | static `bool (Entity)` | 分类 |
| `EntityQueryExtension` | `GetDisplayName` | static `string (Entity)` | 显示名（UTF-16 → UTF-8，每实体 5s 刷新） |
| `miHoYo.HYG.Entities.Entity` | `IsValid` / `IsActive` | 实例 `bool ()` | 有效性/活跃性（已知树允许 `IsActive=false`） |
| `System.String` | `_stringLength`@0x10 / `_firstChar`@0x14 | 直接读内存 | 字符串读取 |
| `Unity.Mathematics.float3` | `x,y,z`（值类型布局：字段偏移 16+0/4/8） | — | 校验 12 字节与字段布局 |
| `UnityEngine.Matrix4x4` | `m00..m33`（偏移 16+i*4） | — | 校验 64 字节与 16 个字段 |

`InitEsp` 内部对所有方法做 `EspSignature`（静态性、参数个数、返回类型、参数类型、非泛型）校验，任一不符 → 整个 ESP `available=false`。

### 2.2.3 每 tick 数据流

1. `RuntimeTick` 一直调用 `UpdateEsp`（主线程）。`settings.mask==0` 时清缓存、状态 "ESP disabled" 返回。
2. 依赖本帧 `local`（150ms 采样的玩家快照：`playerReady/playerGuid/playerSerial/position`）；未就绪清缓存。
3. 取 `EntityManager`；`manager` 指针、玩家 guid/serial 或 mask 变化 → 清空缓存。
4. 取相机与 `rect`、view、projection（任一读失败 → "Waiting for readable camera"）。
5. **实体列表刷新**：每 1500ms 调 `DontUseThis_GetAllEntity()`，`Count` 上限 1,000,000 校验后取前 8192 个 `Entity` 拷贝到 `espEntities`。
6. **分类（20Hz，分批）**：`now>=espNextClassification` 时处理最多 128 个实体（循环游标 `espCursor`），每次处理预算 **3ms**；处理完置下次 50ms 后。
   - 跳过 `guid==0` 或 `guid==本地玩家`。
   - 位置读取：`IsValid && (IsActive || knownTree) && GetRealPosition` → `ValidPosition`。
   - 距离 > `maxDistance` → 从缓存删掉。
   - 分类优先级（已知树优先：缓存中同 `guid+serial` 且 `kind==Tree` 时直接定为 Tree，避免树被砍后重分类成掉落物）：
     1. `IsPlayer(entity,false)` → Player
     2. `IsNpc` → Npc
     3. `TreeIs(entity)`（`TreeEnsureTags` 一次读 `EntityTagTags.organism_plant_tree` 静态字段；先 `HasTag(entity, treeTag)`，再 `Entity.get_ConfigId` + `B153BE934122BE77.B0C1769E23BB48C5(configId, tag)`）→ Tree
     4. `IsDropItem` → Drop
     5. `CollectEspResource`（采集/资源分类，见下）→ 成功则 `waterBud ? WaterBud : (label=="Fish" ? Fish : Collectable)`
     6. `IsGadget` → Gadget
   - 任一分类查询失败 → 视为本次无效，删除缓存条目（避免误分类）。
   - 不在 `mask` 里的类别不缓存。
   - 写入 `espCache[guid]`：`entity(16B), serial, kind, position, seen=now, resource, visibility.Classify(traits)`；`5s` 刷新一次名称（`GetDisplayName`）。
   - 树：`RefreshEspTreeState` 每 250ms 读 `Trees.GetFruitCount`（缓存 `fruitCount`，-1 表示未知）与 `Trees.GetDropCount`（剩余砍伐次数：新树 3，砍完 0；`TreeChopVisibility.remaining` 为 -1 时视为未知、仍显示）。
7. 清理缓存：`now-seen>5000` 或类别被关闭 → 删除；其余按与本地玩家距离排序。
8. **投影与输出**：最多取最近 **512** 个，最多输出 **256** 个点（否则 `truncated=true`；`entityCount>8192` 也标记截断）：
   - 再读一次位置（`TryEspPosition`，允许树 `IsActive=false`），刷新距离并过滤 `>maxDistance`。
   - `visibility.Due(now)`（250ms）时刷新可见性：
     - `waterBud`：`ReadFlowerWater(entity)`，`NeedsWater()` 才可见；
     - `flower`：`CsUIUtil.GetFlowerInfoByGuid(guid)` → `FlowerEntityInfo.IsHarvested`，已收获则隐藏；
     - `crop`：`HasTag(entity, organism_plant_crop_growingcrop)`（活体标签），生长中则隐藏（`immatureCrop` 时不显示）。
     - `Visible()`：`waterBud ? water.NeedsWater() : !(flower&&harvested) && !(crop&&growing)`。
   - 树：`chopping.Visible()` 为 false（确认剩余砍伐为 0）则隐藏；**果实耗尽与砍伐耗尽独立**。
   - 投影：`world = pos; world.y += anchorHeight;` → `SphereLandCharacter.GetSpherePosition(world)`（非线性球面变形，**只做一次**）→ `view * projection`：
     ```cpp
     camera[row]  = Σ view[row + col*4] * world4[col]
     clip[row]    = Σ projection[row + col*4] * camera[col]
     depth = -camera[2]                 // 必须 > 0.01
     if depth/finite 失败 || clip[3] <= 1e-6 丢弃
     vx = clip[0]/clip[3]*0.5 + 0.5;  vy = clip[1]/clip[3]*0.5 + 0.5
     ```
   - `EspProject`: 要求 vx,vy ∈ [0,1]；`x = rect.x + vx*rect.w`，`y = 1 - (rect.y + vy*rect.h)`；屏幕归一化后仍须在 [0,1]。
   - 输出 `EspPoint{kind, x, y, distance, guid, name, fruitCount, resource}`；按类别计数 `counts[]`。
9. 快照记录 `updateHz`（每秒更新率）、`sampleMs`、`fastProjection=true`、`status`；失败 1.5s 后重试；SEH 故障则 `faulted=true` 本次会话禁用 ESP（但保留 UI 设置）。

**`CollectEspResource`（ESP 采集物标签，与自动化共用 `CollectInspect`）**

按顺序判断，首个命中：

| 条件 | traits | label |
| --- | --- | --- |
| `WaterFlowerIdentity(f) && ReadFlowerWater(entity).NeedsWater()` | flower+waterBud | `Unwatered bud` |
| `f.valid && f.active && !ResourceExcluded(f) && !f.tree`： | | |
| ├ `f.flower` | flower | `Flower` |
| ├ `f.canMine`（slot bit9 `mine`） | | `Ore` |
| ├ `f.crop` | crop | `Crop (growing)` / `Crop` |
| ├ 生物分类（鱼 / 赶海可抓 / 昆虫有网 slot） | | `Fish` / `Beach creature` / `Insect` |
| ├ `slots & (1<<3)`（pick_dew） | | `Dew` |
| ├ `f.naturalMaterial` | | `Material` |
| └ `f.drop` | | `Drop` |

- `CollectInspect` 细节见 [03-AUTOMATION.md](03-AUTOMATION.md) 的 3.2；这里 ESP 版额外做：`CollectEspCreatureLabel` 与自动化捕捉门槛完全一致（鱼不需要 slot；赶海要求 `IsBioBeachCatchable`；昆虫要求 `HasSlot(insectnet)`）。
- 资源分类缓存 `resourceCache[guid]` 1 秒；最多 8192，超限清空。
- 注意 `EspResourceVisibility::Classify` 在 traits 变化时清空状态（例如同一 GUID 的实体类型变化）。

### 2.2.4 绘制（`DrawEsp`）

- 仅当 `mask!=0 && available && cameraReady && now-updated<=500ms`；视口 <40×40 跳过。
- 再次过滤：类别被关闭 / 距离越界 / 坐标非有限或越界。
- 位置：`viewport.Pos + p.x*viewport.Size`（ImGui 背景 DrawList，在桌面全屏底层绘制）。
- 标记：实心圆 r=4 + 黑色描边圆 r=5（1.5px）。
- 颜色：`Player #50D2FF`、`Npc #FFC85A`、`Collectable #64F087`、`Drop #DC96FF`、`Gadget #C8CDD7`、`Tree #FAB441`（`fruitCount>0` 橙 `#FAB441`，`==0` 灰 `#96A0A5`，`<0` 未知 蓝 `#78B9E6`）、`WaterBud #50DCF0`、`Fish #FFD700`。
- 文本：`[类别中文/英文]` + 树 `[果实 N/无果实/果实未知]` + `[resource]`（非空时）+ 名称（`names` 开关）+ ` N m`（`distances` 开关）。
- 标签底：`AddRectFilled(alpha 190, 圆角 3)`，位置 `clamp(at.x+9, 屏幕左右内边距6)`、`top = clamp(at.y - h/2, 3, H-h-3)`；按可用宽度裁剪；`PushClipRect` 文本裁剪。
- 语言：中文 `玩家/NPC/采集物/掉落物/互动物/树木/未浇水花苞/鱼类`；英文 `EspName()` 返回 `Player/NPC/Collectable/Drop/Gadget/Tree/Unwatered bud/Fish`。

### 2.2.5 安卓移植对照（ESP）

安卓现有 `esp_update2()` + `EspView` 已有大部分：实体列表/缓存、7 类（无 Tree/WaterBud）、球面变换+相机矩阵、标签绘制、mask/距离/名字/距离开关。PC 里**未移植**的细节：

1. 新增 bit5 **树木**、bit6 **未浇水花苞** 两个类别（分类逻辑 `collect_runtime.inl`/`tree_runtime.inl`/`watering_runtime.inl`）。
2. 树木：`Trees.GetFruitCount`（显示果实数量/颜色）、`Trees.GetDropCount`（=0 隐藏）、`EntityTagTags.organism_plant_tree` 静态标签（值类型 4 字节，需 `field_static_get_value` 槽位）。
3. 花/作物可见性：`FlowerEntityInfo.IsHarvested`、`HasTag(organism_plant_crop_growingcrop)`；花苞：`GetFlowerInfoByGuid` (IsWateredToday/IsHarvested) + `Farming.GetPlantInfoOnCrop` + `PlantType.FlowerBud` + `CanCropBenefitFromWatering`（`ReadFlowerWater`）。
4. 距离范围 25–300 → 25–1000、标记高度 -2..3 偏移（投影前加 y）。
5. 分类优先级与缓存键 `guid+serial`；已知树不因砍伐后被重分类；`IsCreatedByServer` 排除客户端展示模型（安卓已做）。
6. 展示样式：PC 颜色方案、资源标签（Flower/Ore/Crop/Fish/Beach creature/Insect/Dew/Material/Drop）、树果实标识。

---

## 2.3 卡牌透视（Card ESP，`card_probe_runtime.inl` + `card_esp.hpp` + `panel.cpp::DrawCardEsp`）

> 仅影响"桌上卡牌"玩法：显示**对手已知手牌**与未知张数，不保证开局手牌全同步；未收到的牌保持未知；需在开局前开启；开关 `card_esp_enabled` 持久化；`cardEspEpoch` 在每次切换时自增以重置跟踪器。

### 2.3.1 UI

- 透视页第三张卡「卡牌 ESP」：开关「显示对手已知手牌」+ 说明「请在开局前开启；右侧显示已同步牌面和未知张数」「未收到的牌保持未知；不能保证开局手牌全部同步」；开启后显示 `同步次数：N；含对手新增牌ID的事件：M`、就绪/接口不可用提示。
- 右侧叠加窗（`DrawCardEsp`，`cardProbeEnabled && cardProbeState==1`，数据时间在 60s 内才显示）：
  - 位置：视口右上 `(WorkPos.x+WorkSize.x-18, WorkPos.y+65)`，宽约束 280..360，最大高度 70% 视口；背景 alpha .88；菜单关闭时 `NoInputs`。
  - 每个对手胜者一行 Card：标题「对手 N」，`X 张手牌 · Y 张未知`，`UID x`（若有），按颜色逐张列出已解码牌名；空时"尚未收到具体牌面"。
  - 中文映射：ColorChange→变色、PenaltyWheel→惩罚转盘、StarTide→星潮、Red/Yellow/Blue/Green→红/黄/蓝/绿、Skip→跳过、Reverse→反转、Draw→加牌。

### 2.3.2 绑定（Hook + 读取）

- 挂点：`miHoYo.HYG.Entities.TuTuTabletopGameplayData.ApplyFromPlaySync(Proto.TutuCardPlaySyncNotify)` — 实例 void；`FixedNativeMethod` 取地址 + MinHook；hook 在调用原方法**之前**读快照（防事件列表被复用），读失败则 `cardProbeState=2` 停止探测、清空显示。
- 懒初始化：`UpdateCardProbe(s)` 在 `playerReady && cardProbeEnabled` 后只尝试一次；`playerGuid` 变化清空 `cardTracker` 和显示；玩家未就绪时不初始化。
- `Player.GetLocalPlayerUid()`（静态 `uint`，类按锚点 `GetLocalPlayerUid` 区分同名 `Player`）。
- `Proto.TutuCardPlaySyncNotify` 属性：
  `TableGuid(ulong)`, `Round(uint)`, `TurnRoundId(uint)`, `Phase(Proto.TabletopGameDeskPhase)`,
  `SelfHandCardList(RepeatedField<uint>)`, `EventList(RepeatedField<TutuCardPlayEvent>)`,
  `OperatorUid(uint)`, `AffectedUid(uint)`, `DeltaDrawCount(uint)`, `PlayedCardId(uint)`,
  `ActionKind(TutuCardPlayActionKind)`, `TopCardId(uint)`, `DrawPileCount(uint)`,
  `HandBriefList(RepeatedField<TutuCardHandBriefInfo{Uid, HandCardNum}>)`,
  `TurnTaskList(RepeatedField<TutuCardPlayEvent>)`, `CurrentStep(Proto.TutuCardTurnStepInfo)`。
- `Proto.TutuCardPlayEvent`：`OperatorUid/actor`, `AffectedUid`, `PlayedCardId(played)`, `DeltaDrawCount(delta)`, `ActionKind(action)`, `AddedCardIdList(RepeatedField<uint>)`。
- `TutuCardTurnStepInfo`：`StepIndex(uint)`, `StepCount(uint)`, `StepType(Proto.TutuCardTurnStepType)`, `Payload(TutuCardPlayEvent)`。
- 枚举用 `DropEnum` 通用读（按字段名、类型全名匹配，`static_get` 取 int）从 `Proto` 命名空间读：
  `TutuCardBitShift`, `TutuCardFaceKind`, `TutuCardSuit`, `TutuCardActionKind`, `TutuCardWildKind`, `TutuCardPlayActionKind`, `TabletopGameDeskPhase`。
  - 安全动作集合（不视为 reset）：`None, PlayCard, DrawCard, TakeStackedDraw, SkipHit, GameStart, WildColorChoice, ColorChanged`。
  - 阶段：只认 `Dealing`、`Playing` 为 active。
  - 要求所有扩展字段绑定非空，否则 `InitCardProbe` 失败。

### 2.3.3 `CardTracker` 算法

输入 `CardSample{table, time, local, round, turn, hands[{uid,total,known[]}], events[], active}`；`hands` 是当前快照（来自 `HandBriefList`，`known` 为空），`events` 是当前事件列表 + step payload。

1. 非 active 或快照中没有 `local` 的手牌 → 若 `table` 相同则整个 tracker 重置；返回。
2. `table` 变化、`local` 变化、`round` 倒退、或 `time > lastTime+60000` → 整体重置。
3. `round`/`turn` 变化 → 清空 `seen` 去重集。
4. 对每个事件构造 key `index:action:actor:affected:played:added...`（`index` 为该事件在列表中的下标，step 用 `StepIndex`）；`seen` 里已有则跳过；`seen>=512` → 清空所有手牌已知列表并跳过（防内存膨胀）。
5. `reset = (!delta && action 不在安全集合)` → 清空所有手牌。
6. `played != 0`：在 actor 的已知手牌中移除该牌（若有），`removals[actor]++`。
7. `affected` 的 `added` 中非 0 的牌 id 追加到该玩家已知列表（每手最多 256 张）。
8. 用快照 `hands` 重建：对每个非本地 uid：
   - 继承旧 known；
   - 若 `old.total > new.total && old.total-new.total > removals[uid]` → 清空 known（数量下降超过可解释的打出数，说明有未知变化）；
   - 若 `known.size()>new.total` → 清空；
   - 排序 known。
9. 输出 `rows`：每个对手 `{number 1.., uid, total, unknown = total-known.size(), cards[]}`；`CardDecoder.Decode(id)` 生成 `{id, rgb, text}`。
10. `CardDecoder`：
    - 用枚举 `TutuCardBitShift` 得到各字段移位（`Face/Suit/Number/Action/Wild`），按"下一个更大移位"计算位宽后取位段。
    - `Face==Number && Number<=9` → 数字；`Face==ColoredAction` → 动作名；`Face==Wild` → Wild 名。
    - 花色颜色：`Red→#FF7070`、`Yellow→#FFDE66`、`Blue→#70B8FF`、`Green→#7BDF99`；默认 `#BBBBBB` + `ID n`。
    - 文本：非 Wild 为 `"<Suit> <body>"`，Wild 为 `<body>`；解码不完整回退 `ID n`。

### 2.3.4 安卓移植建议

- **依赖 MinHook**（挂 `ApplyFromPlaySync`）。安卓 XOM 无法直接挂钩，但有两条替代路线：
  1. **轮询托管状态**：如果 `TuTuTabletopGameplayData` 可以通过静态字段/已有实体组件拿到实例（`FindObjectsOfType` 在安卓已确认抛异常，需利用 `Entities`/玩家数据里持有的引用或 `Player` 相关字段），可每帧读 `Round/TurnRoundId/EventList/HandBriefList/CurrentStep` 做增量差分（按事件内容去重而非下标）。难点是找实例。
  2. **纯网络层**：拦截/读取 `TutuCardPlaySyncNotify` 需要 hook `NetHandler.CheckRectCode`/`PackAndSend`（同样 XOM），不可行；除非找到可调用的已注册回调字段。
- 结论：功能价值高但安卓入口未解决，建议在安卓侧先**探测实例可达性**（扫描 `Player`/`Entities`/静态单例是否持有 `TuTuTabletopGameplayData`，或用 `InternalGlobals`/XLua 对象池查找），找到后再按上述 `CardTracker` 逻辑实现；`CardTracker`/`CardDecoder` 本身是纯逻辑，可直接用 Java/C 重写，与平台无关。
