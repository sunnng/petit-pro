# 4. 杂项页 · 外观页（建造镜头 / 重力与飞行 / 本地装扮 / UID）

## 4.1 杂项页 · 建设镜头无限拉远（Unlimited Build Zoom）

| 项 | 内容 |
| --- | --- |
| UI | 杂项页「建设镜头」卡片：开关「无限拉远」；状态提示（等待镜头接口初始化 / 建设镜头接口不可用）；说明"建设与地形编辑时继续用滚轮拉远；关闭后恢复原有范围"；提示"极远距离可能超出场景渲染范围" |
| 持久化 | `unlimited_build_zoom` |
| 初始化 | 懒：`UpdateBuildZoom()` 在 `unlimitedBuildZoom && buildZoomState==0` 时调用 `InitBuildZoom()` → 成功 `state=1`，失败 `state=2`（本会话禁用，记录日志） |

### 4.1.1 涉及的类/方法/字段（全部 MinHook）

| 类 | 成员 | 用途 |
| --- | --- | --- |
| `miHoYo.HYG.HYGCamera.HYGCameraRoomEditControl`（索引 0）、`HYGCameraTerrainEditControl`（索引 1） | 属性 `MaxCameraDistanceToFocusPoint`（float getter） | 返回被放宽的上限 |
| 同上 | `PullCamera(float input)`、`UpdateData()`、`OnStateDisable()` | 滚轮/更新/退出时临时补丁上限 |
| 同上 | 实例字段 `_camDistanceToFocusPoint`(float)、`_curCalCamDistanceToFocusPoint`(float)；Room 还有 `_maxCameraDistanceToFocusPoint`(float) | 读当前距离、临时改最大距离 |
| `miHoYo.HYG.HYGCamera.HYGCameraSphericalControl` | `UpdateZoom(float)`、`PreUpdateData()`、`OnStateDisable()` | 球形建造镜头 |
| 同上 | 实例字段 `_targetLen`(float)、`_currLen`(float)、`zoomRange`(Vector2，上限字段=zoomRange+4)、`_lastTargetLen`(float)、`_zoomVelocity`(float) | 距离/上限/速度 |
| `miHoYo.HYG.WorldEdit.Runtime.RuntimeWorldEditor` | `Tick()`、`DisableEditHandlers()` | 判断是否处于编辑模式 |
| 同上 | 字段 `<IsInEditMode>k__BackingField`(bool)、`_isExitingEditMode`(bool) | 编辑中 = editing && !exiting，每次 Tick 前后采样并记录 `heartbeat` |

共 13 个 hook：Room/Terrain 各 4（MaxCameraDistanceToFocusPoint/PullCamera/UpdateData/OnStateDisable），Spherical 3（UpdateZoom/PreUpdateData/OnStateDisable），WorldEditor 2（Tick/DisableEditHandlers... 实际代码为 4+4+3+2=13 个方法数组）。

### 4.1.2 算法

- `BuildZoomAllowed() = unlimitedBuildZoom && buildZoomState==1 && 非 InBuildZoomRestore 线程标志`。
- `BuildingZoomLimit(native, distance)`（`build_zoom.hpp`）：
  ```
  若未启用 / native<=0 / distance 非法 → 返回 native
  grown = min(1e6, distance + max(100, distance))      // 随当前距离自适应增长，避免 FLT_MAX 破坏相机插值
  返回 max(native, grown)                                // native>=1e6 时不变
  ```
- `BuildingZoomEditorActive(editing, stamp, now) = editing && stamp && now-stamp<500ms`：球形镜头需要新鲜的编辑器编辑态（最多 500ms 前采样）。
- **旧版 Room/Terrain**：
  - `Max` hook：先调原方法拿 native，允许时读当前 distance → 返回 `max(native, BuildingZoomLimit(native,distance))`；记录 owner。
  - `Pull` hook：调用原 `PullCamera` 前若允许，临时把 `_maxCameraDistanceToFocusPoint` 改为放宽值（`BuildZoomPatchLimit`，需 `patched>saved`），`__finally` 中恢复（仅当字段仍等于 patched 才恢复，保留游戏自己改的值）；`UpdateData` 在非允许时调用 `RestoreBuildZoom` 把 distance/smoothed clamp 回 native；`OnStateDisable` 先恢复再调原方法。
  - `RestoreBuildZoom`：对 `_camDistanceToFocusPoint` 与 `_curCalCamDistanceToFocusPoint` 用 `min(value, native)` 恢复。
- **球形镜头**：
  - `UpdateZoom`/`PreUpdateData` 都走 `RunBuildSphere`（同一线程重入保护 `InBuildZoomPatch`）：允许且编辑器新鲜时，临时把 `zoomRange.y`（上限字段）改成放宽值；调原方法；`__finally` 恢复；不允许时 `RestoreBuildSphere`（`_targetLen`、`_currLen`、`editor._lastTargetLen` clamp 到 native，`_zoomVelocity=0`）。
  - 临时补丁期间若回调导致相机状态切换，`RestoreBuildSphere` 用 `temporaryNative` 的真实上限恢复。
- 任意访问异常（AccessViolation/IllegalInstruction/Breakpoint/IntDivideByZero，`OutfitIsFatal`）→ `BuildZoomFault`：关闭开关并置 state=2。
- 初始化时通过 `metadata::InstanceOffset` 校验所有字段偏移和类型（非 0），并用 `FixedNativeMethod` + 校验地址位于 `GameAssembly.dll` 可执行区域，然后 `MH_CreateHook`/`MH_EnableHook`；任一失败则回滚全部 hook。

### 4.1.3 安卓移植建议

- **完全依赖 hook 私有字段**，XOM 下不可行。
- 可探索的替代（未验证）：不 hook，直接找 `HYGCameraSphericalControl`/Room 实例（相机上的组件；安卓已有 `Camera.main` 和 `GetComponentsInChildren` 抛异常的记录），周期性写 `zoomRange.y` 或 `_maxCameraDistanceToFocusPoint` 字段（纯字段写入不需要 hook），并在退出编辑时恢复。风险：拿不到实例、字段被每帧重置、Unity 原生/IL2CPP 只读保护。
- 优先级：低（纯体验向）。

---

## 4.2 杂项页 · 零重力与飞行

| 项 | 内容 |
| --- | --- |
| UI | 「移动辅助」卡片：零重力开关（暂停本地角色下落）、飞行开关（空格 Y+1，Ctrl Y-1，每按一次移动一次）；提示"飞行时暂停下落；隐藏菜单并保持游戏在前台后使用"；`!miscReady` 提示未就绪 |
| 持久化 | `zero_gravity`、`flight_enabled` |

### 4.2.1 绑定与 Hook（`HygCharacterMovement`，全局命名空间）

| 方法/字段 | 签名 | Hook 行为 |
| --- | --- | --- |
| `IsGravityEnabled` | 实例 `bool ()` | 命中本地玩家抑制条件时返回 `false`，否则调原方法 |
| `StepGravityIntegral` | 实例 `void (float delta)` | 抑制时直接 return（not calling original） |
| `StepGroundSnap` | 实例 `void (float delta)` | 抑制时直接 return |
| `PerformAirMovement` | 实例 `void (float delta)` | 先 `ClearFallVelocity()` 清累积下落速度（在 original 消费为位移之前），再调原方法（保留水平移动/碰撞） |
| `ClearFallVelocity` | 实例 `void ()` | 直接 `ResolveNativeMethod` 取原生地址并调用（不 hook） |
| 字段 `_entityGuid` | `System.UInt64`，实例偏移 | 判断该 movement 是否属于本地玩家 |
| `CsUIUtil.SetEntityPositionByGuid` | `static void (ulong guid, float x, float y, float z)` | 飞行步进的位置设置 |

**抑制条件**（`TrySuppressGravity(movement)`）：

```
miscReady && (zeroGravityEnabled || flightEnabled) && movement != null &&
miscApi.localGuid != 0 && 心跳新鲜(<=1000ms) &&
movement._entityGuid == miscApi.localGuid
```

- `localGuid` 来自 `Snapshot.playerGuid`（玩家就绪时），心跳来自 `Snapshot.heartbeat`（每 150ms 更新）。
- 4 个 hook 都安装后 `miscReady=true`；安装失败回滚全部 hook。任一 hook 访问异常 → `miscReady=false`、`localGuid=0`（关闭功能）。
- 钩子内部用 `__try/__except`（access violation）包裹字段读取和 `ClearFallVelocity` 调用。

### 4.2.2 飞行输入

- `graphics.cpp::WindowProc` 的 `WM_KEYDOWN`：
  - `FlightKeyStep(key, repeated, enabled, menuOpen, foreground, capturing)`：
    - 必须 `flightEnabled && miscReady && !menuVisible && 前台 && 未在捕获热键 && !repeated`；
    - `0x20` Space → +1；`0x11/0xA2/0xA3` Ctrl/LCtrl/RCtrl → -1；其他 0。
  - 若 step 非 0 且 `state.Read()` 的玩家就绪且心跳 <1s → `Push(Command{action=FlyStep, scale=step, playerGuid, playerSerial})`。
  - 若飞行开启且满足 UI/焦点条件 → 吞掉 Space/Ctrl 的 keydown（不触发正常跳跃/下蹲）。
- `TickImpl` 消费 `FlyStep`：
  - 条件：`flightEnabled && miscReady && !menuVisible && GetForegroundWindow()==gameWindow && heartbeat-issued<=250ms && scale==±1 && 玩家 guid/serial 匹配`；
  - `cursor = s.position`（本批命令游标，连续按多次可累加）；
  - `target.y += step`；校验 `ValidPosition`（有限、abs<=1e6）；
  - `CsUIUtil.SetEntityPositionByGuid(guid, x, y, z)`；`cursor=target`；状态 "Flight step sent"。
  - `SetEntityPositionByGuid` 绕开 `Locomotion` 摆放校验；配合重力抑制实现悬停。

### 4.2.3 安卓现状与移植建议

- 安卓已有 **飞行悬停**（`FlightFeature`：`nativeAction(201/202)` 上升/下降 1m，`SetEntityPositionByGuid`，主循环每帧把 y 按回悬停高度，`203` 关闭）。这与 PC 的"抑制重力 + 飞行步进"效果类似但实现不同：
  - 安卓是每帧重写坐标，PC 是在移动模拟里清下落速度/关重力；如果游戏有垂直速度累积或动画，安卓方案可能有抖动/被回弹，可考虑改用 PC 的字段/方法思路（若能在安卓调用 `HygCharacterMovement` 方法但无法 hook `IsGravityEnabled`，可每帧调用 `ClearFallVelocity()`——它是普通实例方法，但需要拿到 movement 实例：可能在玩家实体/Avatar 的组件字段里）。
  - PC 的**零重力**开关未在安卓暴露；若找到 movement 实例，可每帧调 `ClearFallVelocity()` 近似实现，但 `StepGravityIntegral` 无法跳过（只能清结果）。
- 低风险项：给安卓飞行加"零重力"提示/状态；飞行步进长度可改成可配置。

---

## 4.3 外观页 · 本地装扮（Local Outfit）

> 仅修改本地角色显示，不保存到账号；切场景、服务器外观同步或重新登录后可能恢复；不要游戏内保存外观；出故障会停止功能以保护进程。

### 4.3.1 UI 结构

1. **本地装扮卡片**
   - 按钮「读取装扮列表 / 重新读取列表」：需要 `runtimeReady && playerReady && alive && !faulted && (!initialized || catalogAvailable)`；目录加载中禁用。
   - 进度/状态：`读取本地装扮配置 loaded / total`；列表可用后显示「搜索名称或 ID」输入框、分类单选（全部/服装/发型/瞳型）、列表子窗（最多显示前 300 条，显示 `名称 (id)`，已穿着标注 `(已穿着)`，选中行高亮，行高 20，`matches.size()<=7` 时高度自适应否则 220）。
   - 「已选：...」；主按钮「穿上所选装扮」、次按钮「恢复原始装扮」（需 `originalCaptured`）。
   - 手动输入装扮 ID（仅数字，回调过滤非数字，最多 10 位），「应用 ID」按钮；`有效: 1..4294967295`，否则提示。
   - 「查询名称」按钮 + 结果显示 `ID %u：%s` 或 `未找到 ID %u 的名称`。
   - 状态行：未初始化/等待运行时/不可用/faulted/已应用（不会保存到账号）/游戏当前穿着数量与 ID 列表/发型/瞳型/已记录原始装扮/进入世界后可用等。
2. **装扮套组卡片**：4 个槽位 `outfit_preset1..4`，格式 `"id,id,id|hair|eyes"`；空槽显示「保存当前到套组 N」按钮（需 `worn` 非空），有值显示「套组 N」+ 套用/覆盖/清除三个按钮；提示"套用会把该套组的服装 + 发型 + 瞳型一起换上"。
3. **UID 显示卡片**：见 4.4。

### 4.3.2 绑定

| 类 | 成员 | 说明 |
| --- | --- | --- |
| `Dressup`（全局命名空间，按 `PutOnCloth` 锚点） | `PutOnCloth(Entity, uint id, bool save, bool perform)` 静态 void | 穿衣服；调用时 `save=false, perform=false` |
| 同上 | `TakeOffCloth(Entity, uint id, bool save, bool perform)` 静态 void | 脱衣服 |
| 同上 | `GetAllClothIdList(Entity)` 静态 `List<uint>` | 当前穿着列表（最多 64 项，走原始 List 布局读） |
| 同上 | `EquipStyle(Entity, uint styleId, bool perform)` 静态 void | 应用发型/瞳型（`perform=false`） |
| 同上 | `GetPlayerEquipedAppearanceID(Proto.AppearanceAttribType)` 静态 uint | 当前装备的发型/瞳型 id |
| 同上 | `GetAppearanceAttribType(uint styleId)` 静态 `Proto.AppearanceAttribType` | styleId → 属性类型 |
| `Avatar`（按 `IsClothOn` 锚点） | `IsClothOn(Entity, uint id)` 静态 bool（可选） | 确认穿上 |
| `Proto.AppearanceAttribType`（Assembly-Common，枚举） | `HairStyle`、`EyesStyle` 静态字段 | 属性值读枚举（回退默认 4/5） |
| `ExcelDataManager`（`miHoYo.HYG.ExcelData`，Assembly-Common，按 `_database` 字段锚点） | 静态字段 `_database`（`ExcelDatabase` 值类型，经 `field_static_get_value` 拷出 ≤64 字节）；可选 `EnsureFullLoaded()` 静态 void；`GetTable(Type)` 静态 `IExcelDataTable (Type)` | 配置表入口/回退路径 |
| `ExcelDatabase`（值类型） | 字段 `__p`（`Google.FlatBuffers.Table`，偏移 = 字段偏移-16）；属性 `OutfitsCfgTable` → `BOutfitsCfgTable` | flatbuffer 表 |
| `BOutfitsCfgTable` | `RowsLength` int 属性；`Rows(int)` → `BOutfitsCfg`；`RowsByKey(uint)` → `BOutfitsCfg`（可选） | 扫描/按 id 查名 |
| `BOutfitsCfg`（按 `GetMainKey` 锚点） | `id` uint、`name` string、`setid` uint（可选）、`idCfg` → `BIdCfg`（可选） | 条目；name 像内部键时用 `BIdCfg.name` 本地化 |
| `BIdCfg`（按 `GetMainKey` 锚点） | `name` string 属性 | 备选显示名 |
| `CsAppearanceManagerUtil`（`miHoYo.HYG`，按 `GetSuitDataList`） | `GetSuitDataList()` 静态 `List<SuitItemData>` | 兜底目录：玩家已拥有套装 |
| `SuitItemData`（按 `outfitIds` 字段锚点） | 字段 `outfitIds`（`List<uint>`，实例偏移）、`suitId`（uint，实例偏移） | 读取套装内衣服 id |
| `System.Type.GetTypeFromHandle(RuntimeTypeHandle)` / `RuntimeTypeHandle.value` | 通过 `il2cpp_class_get_type(BOutfitsCfgTable)` 构造运行时 Type 调 `GetTable` | Excel 表回退获取 |

- 值类型读取注意：`ExcelDatabase` 用 `il2cpp_field_static_get_value` 读出来是**去掉对象头**的布局（`__p` 偏移需要减 16）；`RuntimeTypeHandle` 的 `value` 同理减 16。
- `OutfitReadList` 直接按 IL2CPP 布局读取 `List<uint>`：`items@0x10`、`size@0x18`；数组 `length@0x18`、`data@0x20`；并做可读性/容量校验（`OutfitReadable` + `VirtualQuery`）。

### 4.3.3 目录扫描（`UpdateOutfitCatalog`）

- **按需加载**：渲染线程只调用 `outfits.RequestCatalog()` 设标志；Unity 线程 `UpdateOutfitCatalog` 消费，所有托管调用在主线程。
- 首次使用该功能时 `EnsureOutfits()` → `InitOutfits(game)`：
  - 先初始化衣着绑定（`PutOnCloth/TakeOffCloth/GetAllClothIdList`，以及可选 `IsClothOn`、样式绑定）；失败置 `ready=false, error`，`applied` 等状态发布。
  - 再独立解析目录绑定（ExcelDataManager 链路）；失败保留 `catalogError`，但不影响手输 ID 应用。
  - 最后解析 owned-suit 兜底来源（失败不影响）。
- 请求读取时重置扫描状态（清 entries/seen/attempts 等）；每 tick 最多约 **1ms** 扫描：
  - `EnsureFullLoaded()`（如有）；`AcquireOutfitTable`：先读 `_database` → `__p` 可读 → `OutfitsCfgTable`；失败走 `GetTypeFromHandle` + `GetTable`；再失败 2s 后重试，累计 5 次 → 尝试 owned-suit 兜底 → 否则暂停（`OutfitFailCatalog`，30s 后允许重试）。
  - 读 `RowsLength`（>0，上限取 `min(length, 20000)`）；`Rows(i)` 取 `BOutfitsCfg`（boxed → unbox），读 `id`（非 0）、显示名 `name`（若 `OutfitNameLooksInternal(name)`：空 / 无空格且只含 ASCII 字母数字下划线且（有 `_` 或含数字）→ 再用 `idCfg.name`）；`setid` 可选；去重 id。
  - 进度 `SetCatalog(true, loading=true, ..., scanned, total)`；扫描完成后（`scanned==total`）：
    - 若跳过 >512 且 entries 为空 → 兜底/暂停；
    - 若 entries 为空 → 兜底/暂停；
    - 若 `GetAppearanceAttribType` 可用且条目 <=4000：逐个分类：`attrib == HairStyle(4) || attrib==2` → kind=1 发型；`attrib == EyesStyle(5) || attrib==3` → kind=2 瞳型；`attrib 1..8` → kind=3 其他；否则 kind=0 服装。
    - 按名称、id 排序；发布目录（版本号自增；渲染线程只在版本变化时拷贝）。
  - **owned-suit 兜底**：`CsAppearanceManagerUtil.GetSuitDataList()` → 遍历 `SuitItemData` 的 `outfitIds`（List 读原始布局，最多 1024 套），去重、按 id 排序，`name=""` → 显示 `ID n`。
- 名称查询（手动输入 id）：`UpdateOutfitNameLookup` 消费请求 → `BOutfitsCfgTable.RowsByKey(id)` → 读显示名。

### 4.3.4 应用与恢复（`ApplyOutfitCore` / `RestoreOutfitCore` / `ApplyOutfitSetCore`）

- 会话状态 `outfitPlayer{guid, serial, captured, applied, appliedId, original[], worn[], originalHairStyle, originalEyesStyle, liveHair, liveEyes, stylesCaptured, message, nextRefresh}`：
  - 玩家 guid 变化 → 重置全部（原套装、应用状态、样式）；
  - serial 变化（场景重载同一玩家）→ 只更新 serial，保留原始快照。
- `ApplyOutfitCore(entity, id)`：
  1. 校验 `EnsureOutfits`、未 faulted、`ValidOutfitId(id)`。
  2. 首次捕获原始：`GetAllClothIdList(entity)`（非空才成功）→ `original`、`captured=true`；失败提示恢复不可用。
  3. 首次捕获样式：`GetPlayerEquipedAppearanceID(HairStyle/EyesStyle)` → `originalHairStyle/EyesStyle`、`stylesCaptured=true`。
  4. 调 `PutOnCloth(entity, id, save=false, perform=false)`；**同时**调 `EquipStyle(entity, id, perform=false)`（发型/瞳型不是衣服，只有 `EquipStyle` 能应用；对普通衣服是安全的多余调用）。
  5. 跟踪：`GetAppearanceAttribType(id)` → 写入 `liveHair/liveEyes`（游戏自己的 equipped 记录不会跟随本地 `EquipStyle` 更新，所以以我们跟踪的为准）。
  6. 读穿着列表 `GetAllClothIdList`；确认 `OutfitConfirmed = worn 包含 id || IsClothOn(entity,id)`；`applied=confirmed`、`appliedId`；消息：
     - 已应用 → "Local outfit applied"
     - 调用了但未确认 → "Call completed but the game did not confirm the outfit"
     - 调用失败 → "PutOnCloth call failed"
  7. `nextRefresh=now+1000`。
- `RestoreOutfitCore(entity)`：
  - 需 `captured`；读当前穿着 `current`；`BuildOutfitRestorePlan(original, current)`：
    - `takeOff` = 当前穿着中不在 original 的 id（去重，非 0）；
    - `putOn` = original 中全部合法 id（去重）；
  - 对 `takeOff` 逐个 `TakeOffCloth(entity,id,false,false)`；对 `putOn` 逐个 `PutOnCloth`；对 original 的发型/瞳型调 `EquipStyle`；
  - 重新读 `after`，验证：original 全部在 after 中，且 after 没有 original 之外的 id；消息区分已恢复/未完全确认/读不回/无差异；`applied=false, appliedId=0`。
- `ApplyOutfitSetCore(entity, csv)`：解析 `"clothesCsv|hair|eyes"`；衣服逐个 `PutOnCloth(false,false)`；发型/瞳型 `EquipStyle(false)`；更新 `liveHair/liveEyes`、`worn`；消息 `Applied N item(s) from a saved outfit set`。
- `TrackOutfits(s, entity)` 每 150ms 调用、1s 刷新节拍：
  - 先消费 `RequestSetApply`（套组）；
  - 读当前样式 `GetPlayerEquipedAppearanceID`（只用于首次种子；之后保留 live 值，避免覆盖本地 EquipStyle）；
  - 读 `worn`：若 `applied && worn 不再包含 appliedId` → `applied=false`，提示"游戏不再报告该装扮为穿着"；发布快照。
- 故障：SEH 异常 → `OutfitFault()`：`faulted=true, ready=false`，本次会话停止；UI 显示故障提示。

### 4.3.5 安卓移植建议

- 这条链路**没有 hook**，全是托管调用 + 字段/列表读取 + 主线程轮询，**理论上最适合移植**：
  1. 安卓已有 `fc_scan`/`get_method`/`invoke`/`unbox` 基础设施；需要按签名精确匹配（PC 的 `OutfitSignature` 很严格，安卓必须按参数类型/返回类型/静态性校验，否则同名重载会选错）。
  2. 需要 `il2cpp_field_static_get_value`、`il2cpp_class_get_type` 槽位（PC `il2cpp_table.hpp` 有对应槽号，安卓 API 表同源需验证）；`List<uint>` 布局 0x10/0x18/0x18/0x20 需在 arm64 上实测（IL2CPP 版本/ABI 可能不同：先小步验证 size 和 item 读取正确再用于扫描）。
  3. 目录扫描耗时要分帧（每帧预算 1ms / 每次 pump 少量行），避免 Android 主线程卡顿；可缓存结果到 `SharedPreferences` 或应用私有文件，下次直接展示（名称/ID 列表是静态配置）。
  4. 手动 ID 应用可以先做（不依赖目录），用于真机验证 `PutOnCloth` / `EquipStyle` / 恢复逻辑；再做目录/搜索/套组 UI。
  5. 风险：`PutOnCloth` 可能有服务器校验/被同步覆盖（PC 已提示仅本地、切场景可能恢复）；按 PC 做法不改 `save/perform` 两个 bool。

---

## 4.4 外观页 · UID 显示（自定义右下角 UID）

| 项 | 内容 |
| --- | --- |
| UI | 「UID 显示」卡片：开关「自定义右下角 UID」；「显示内容」输入框（仅数字，最多 20 字符缓冲，提示支持 1~10 位数字、保留前导零）；预览 `UID: <digits>`（强调色）；「应用」/「恢复原始显示」按钮；状态提示（等待 UID 界面刷新/已应用/请输入 1~10 位数字/仅修改本地显示） |
| 持久化 | `uid_enabled`、`uid_value`、`uid_draft`（`ValidDisplayUid` 实际允许 1..20 位数字，UI 提示 1~10 位） |
| 可用性 | `uidDisplay.Status().available`（Hook 安装成功） |

### 4.4.1 绑定与 Hook

- 类 `miHoYo.HYG.UI.UIDOverlayController`：
  - 字段 `_uidText`（`miHoYo.HYG.UI.TextEx`，实例偏移，直接读引用）；
  - `Update()`（实例 void）— **Hook**：先调原方法，再执行 `GuardUidDisplay(controller)`；
  - `OnDestroy()` — **Hook**：主线程时从 `uidRecords` 移除该 controller；
  - `RefreshUid()`（实例 void）— 用于恢复（重新按当前账号/语言生成）。
- 类 `miHoYo.HYG.UI.TextEx`：`text` 属性 get/set（string）。
- 原生字符串 API（固定 RVA 表）：`il2cpp_string_length`、`il2cpp_string_chars`、`il2cpp_string_new_utf16`；初始化前做一次 UTF-16 往返校验（`u"UID: 00123"`）。
- Hook 在 `InitUidDisplay`（`Init()` 时一并解析）安装；失败置 `available=false`，游戏原始刷新照常工作。

### 4.4.2 逻辑（`DriveUidDisplay` + `ApplyUidDisplay`）

- 每个 `Update` 后（主线程、类型/线程守卫 `InUidDisplay`）：
  1. 读设置（enabled, digits）；若未启用且没有记录 → 直接返回（不创建记录）。
  2. 读 `_uidText` 引用并校验类（`TextEx`），无则状态"Waiting for the bottom-right UID text"。
  3. 以 controller 指针为 key 在 `uidRecords` 里建记录（最多 64 个，超出提示上限）。
  4. 若 `observed < record.retryAt` 跳过（失败 1s 重试）。
  5. `enabled` 时读当前文本（get text → string 长度<=512、chars）：
     - 合法且等于 `"UID: " + digits` → `Idle`（已应用状态 `current==desired`）；
     - 不等 → `restorePending=true`（setter 可能修改后失败，必须先记责任）；调用 setter（`new_utf16(desired)` → `text=value`）→ 再读回校验等于 desired → `Applied`（`writes++`、`applied=true`、"Custom UID label applied"）；失败 → `retryAt=now+1000`、`Failed`。
  6. `!enabled` 且 `restorePending`：调用 `RefreshUid(controller)`（用当前账号/语言重新生成，不缓存旧 UID）→ 成功 `Restored`（`restores++`、`applied=false`）；失败 1s 重试。
  7. 未启用且无 restorePending → 删除该记录。
- 任何访问异常（SEH）→ `uidApi.faulted=true`，`available=false`，状态"UID display fault; stopped. Original game refresh remains active"。
- UI 的 `Request(enabled,digits)`：启用时要求 `ValidDisplayUid(digits)`；成功写入设置并同步草稿到 `preferences.uid`。

### 4.4.3 安卓移植建议

- 需要 **Hook `UIDOverlayController.Update`**（XOM 不可行）或找到 controller 实例做轮询：
  - 安卓 `FindObjectsOfType` 抛异常；`UIDOverlayController` 若是挂载在 Canvas 的 MonoBehaviour，拿不到实例。可探索：`Player`/UI 管理器静态字段是否持有；或 `TextEx` 通过场景根对象遍历（安卓现有 `SceneManager.GetRootGameObjects` 可用但 `GetComponentsInChildren(Type)` 抛异常，说明类型参数/对象不是组件？README 3.4 记录过）。
  - 若拿到实例：轮询 `_uidText.text` 字段/属性定期写 `UID: digits` 即可（不需要 hook；游戏自己刷新时下一次轮询再覆盖），恢复时尝试调 `RefreshUid()`。
- 价值：纯娱乐/截图向，优先级低；可作为"托管实例可达性探测"的练手目标。
