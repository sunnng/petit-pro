# 5. 手机端参考：功能对照矩阵、可移植性分级与落地路线

> 安卓现状依据：`README.md`（§2/§3/§5）、`src/java/naiwa/feature/Builtins.java`、`src/native/wrapper.c`、`docs/OVERLAY.md`。
> 结论先行：**纯托管调用类**（静态方法/静态属性/玩家实体 + 背包列表）最容易移植；**依赖 MinHook 或 SendInput 的**（秒钓、回包观察、自动烹饪回包、负荷上限、重力/建造/UID hook、对话按键）在 Android 16 XOM 下不可直接移植，需要换思路或暂缓。

## 5.1 功能对照矩阵

图例：✅ 已实现；🟡 部分实现/待验证；❌ 未实现；⛔ 被平台限制阻断。

| 模块 | PC 功能 | 安卓现状 | 差距/说明 | 可移植性 |
| --- | --- | --- | --- | --- |
| 通用 | 一键脱离卡死 | ❌ | `CsGameplayUtilitiesCommonUtil.UnstuckScene()` 静态无参 bool | ★★★ 极易 |
| 通用 | 解除帧率上限 + FPS 指示 | ❌ | `Application.targetFrameRate` / `QualitySettings.vSyncCount` 静态属性 | ★★★ 易 |
| 通用 | 时间倍率 | ✅ 0.25–5x | PC 0–10x + 恢复原始倍率（捕获 original） | ★★★ 易（扩展） |
| 通用 | 坐标传送 | ✅ | 缺「保存位置 / 返回保存位置」（会话内 Vec3 + guid/serial 绑定） | ★★★ 极易 |
| 通用 | 菜单热键 | ➖ | 悬浮窗无此概念 | — |
| 通用 | 无视负荷上限 | ❌ | 4 处客户端检查 hook；服务端仍可能校验 | ⛔ Hook/暂缓 |
| 透视 | ESP 7 类（P/N/F/B/I/D/G）+ 名字/距离/范围 | ✅ 25–300m | 已有球面变换+相机矩阵+标签绘制 | — |
| 透视 | ESP 树木 / 未浇水花苞（bit5/6）+ 果实/砍伐状态 | ❌ | 需 `Trees.GetFruitCount/GetDropCount`、静态树标签、花信息、PlantType、CanCropBenefitFromWatering | ★★ 中（需静态标签/字段读取） |
| 透视 | ESP 资源子标签（Flower/Ore/Crop/Dew/Material/Drop/Insect/Fish/Beach creature） | 🟡 仅大类 | 与采集共用 `CollectInspect` 规则 | ★★ 中 |
| 透视 | 标记高度偏移 -2..3m、范围至 1000m | ❌ | 投影前 y 加偏移；距离范围放宽 | ★★★ 易 |
| 透视 | 卡牌 ESP（对手已知手牌） | ❌ | 需读 `TutuTabletopGameplayData`；PC 靠 hook `ApplyFromPlaySync` 拿事件 | ⛔/★★（需找实例/差分） |
| 自动化 | 自动拾取（掉落/采集物） | ✅ | 最近 D/G，冷却 1.2s，~160ms | — |
| 自动化 | 自动钓鱼/捕虫/赶海（靠近直达） | 🟡 已实现待世界内实测 | 与 PC **不同路线**：PC 用范围自动化 + 工具验证；安卓用传送靠近 + OnTouch/PlayAttack/CatchByNet/SeaHunting 成功消息 | — |
| 自动化 | 自动丢备用背包 | 🟡 原生有 `do_autodrop()` | 无 UI/独立开关/间隔/热键；固定约 3s；无换位/回包等待/跳过玩家丢物（需对齐 PC）；当前挂在 `g_auto_on` 下 | ★★★ 易补齐 |
| 自动化 | 范围自动化（1–200m，9 类目标，队列/冷却/观察） | ❌ | 安卓仅拾取 D/G；扫描/优先级/冷却/观察框架可复用 | ★★ 中 |
| 自动化 | 近距离互动（1–60m，按钮交互 harvest/pick_dew 等） | ❌ | 安卓 README 记录 `SimulateButtonPress/Phase` 单独调用无效；需复核 PC 的按下-50ms-释放-观察流程与参数 | ★★ 中（待复核） |
| 自动化 | 花（PlayAttack op12）/ 作物 / 露水 | ❌ | PC 花路线自己标"效果未验证"；安卓 `Request_HarvestPlantReq` 服务端不认 | ★ 低 |
| 自动化 | 树/矿（Axe.AttackTreeToServer/AttackMineToServer + 站点/朝向） | ❌ | 可用托管方法，但回包 hook 不可用→只能靠实体/掉落变化观察 | ★★ 中高 |
| 自动化 | 浇水（批量 16 株/2.5m，CallWaterToTargets） | ❌（已禁用） | 安卓一进 `CallWaterToTargets` 空指针崩（0x20）；PC 完整前置（工具/私有 List/benefit）需逐项复现 | ★ 低（有崩溃风险） |
| 自动化 | 自动切换所需工具 | ❌ | `GetItemCfgIdsByTag`/`GetFirstToolMakeIdByConfigId`/`EquipToolByMakeGuid` 静态；手持工具判定安卓已有（hunt） | ★★★ 易 |
| 自动化 | 体力耗尽自动进食 | ❌ | `Cook.TryGetStamina/CanUseItem`、快捷栏 Dictionary、`EatFood` | ★★ 中（Dictionary 解析） |
| 杂项 | 自动烹饪 | ❌ | 大量托管 API + 2 个回包/发包 hook；安卓无 hook 时只能靠库存变化确认 | ★★/⛔ |
| 杂项 | 自动对话/跳过对话 | ❌ | PC 是 SendInput 空格；安卓无按键注入，需找托管推进入口或暂缓 | ⛔/★ |
| 杂项 | 零重力 | ❌ | 需 hook `IsGravityEnabled` 等 4 个方法；安卓飞行用每帧重写坐标代替 | ⛔ |
| 杂项 | 飞行步进（Space +1 / Ctrl -1） | ✅ 悬停 ±1m | 安卓是每帧保持 y；可加 configurable step | — |
| 杂项 | 建造镜头无限拉远 | ❌ | 13 处 hook + 私有字段临时改写 | ⛔/★（字段写探测） |
| 外观 | 本地装扮（PutOnCloth/TakeOffCloth/EquipStyle + 恢复） | ❌ | 全托管调用，无 hook；安卓需验证 `field_static_get_value`/`class_get_type`/List 布局 | ★★ 中 |
| 外观 | 装扮目录（Excel 扫描/已拥有套装兜底/搜索/分类） | ❌ | 全托管 + flatbuffer 字段读；分帧扫描 | ★★ 中 |
| 外观 | 装扮套组（4 槽保存/套用） | ❌ | 纯本地持久化 + 组合 PutOnCloth/EquipStyle | ★★ 中 |
| 外观 | 自定义右下角 UID | ❌ | Hook `UIDOverlayController.Update`；无 hook 需拿实例轮询 | ⛔/★ |
| （隐藏） | 自动收杆 / 秒钓（INI 键，无 UI） | 🟡 OnTouch 收杆 + 直接抓 | PC 秒钓靠 5 个 MinHook + 固定 RVA；不可移植 | ⛔（安卓已有替代） |
| （隐藏） | 默认 256 点 ESP 截断/缓存/20Hz 分类 | 部分 | 安卓有 1024 缓存与 30 tick 重建；可按 PC 预算模型优化 | ★★★ |

## 5.2 可移植性分级与理由

### A 级：纯托管、无实例/hook 依赖（建议立刻做）

| 功能 | 关键调用 | 安卓注意 |
| --- | --- | --- |
| 一键脱困 | `CsGameplayUtilitiesCommonUtil.UnstuckScene()` static bool | 按类名+0 参+bool 返回匹配；需要在玩家实体有效时调用；本地 1s 防抖 |
| FPS 解锁 | `Application.targetFrameRate`、`QualitySettings.vSyncCount` | 静态属性 get/set；记录原值并读回校验；安卓上实际效果受系统刷新率/温控影响 |
| 传送保存/返回 | 复用 `Locomotion.TryResolveAndSetPosition`；`EntityQueryExtension.GetPosition` | 仅本地保存 Vec3（guid/serial 绑定）；不跨会话持久化 |
| 时间倍率对齐 | `Time.timeScale` | 滑块 0–10、恢复原始值（捕获首次 original）；登录/加载界面也能用（不受 playerReady 限制） |
| 自动丢物 UI | 现有 `do_autodrop()` + `DropItem` | 暴露独立卡片/开关/间隔/热键；按 PC 对齐：仅联机、三来源去重、按数量降序、跳过锁定/已装备、等背包变化再下一个、可换位重试；开关不持久化 |
| ESP 范围/高度/距离 | 现有投影 + `anchorHeight` 加在 y 上；`nativeSetEspDist` 上限 300→1000 | 简单改动 |

### B 级：托管调用可行，但需要字段/集合解析或状态观察（第二阶段）

| 功能 | 关键调用 | 主要工作与风险 |
| --- | --- | --- |
| 自动切工具 | `Avatar.IsControlDisabled/IsButtonCtrlDisabled`、`CsPacketModuleUtil.GetItemCfgIdsByTag`、`Tool.GetFirstToolMakeIdByConfigId/EquipToolByMakeGuid`、`Tool.GetCurrentHodingToolEntity/MakeGuid` | 复用 hunt 的工具标签判定；`List<uint>` 的 Count/Item 用 getter 调用更稳（不依赖布局）；切完等下一帧确认手持 item 再继续；每类 5s 退避 |
| 自动进食 | `Cook.TryGetStamina(out uint)`、`Cook.CanUseItem()`、`CsCookModuleUtil.GetAllFoodQuickBarSlotData()`、`TryGetFoodQuickBarSlotGuid`、`CsPacketModuleUtil.GetItemByGUIDForLua`、`EatFood(Proto.Item)` | 难点是 Dictionary 迭代（`get_Count/GetEnumerator/MoveNext/get_Current/get_Key`）与 `Proto.Item` 字段读取；注意 `EatFood` 参数传对象本身；最多 3 次/4s 重试；体力 0 时采集暂停 |
| ESP 树木/花苞/资源标签 | `Trees.GetFruitCount/GetDropCount`、`EntityTagTags` 静态标签（g_t[90] 已有）、`CsUIUtil.GetFlowerInfoByGuid`、`FlowerEntityInfo.IsWateredToday/IsHarvested`、`Farming.GetPlantInfoOnCrop/CanCropBenefitFromWatering`、`PlantType.FlowerBud` | 静态 `GameplayTag` 字段读取用 `g_t[90] field_static_get_value`；`PlantInfo` 值类型字段偏移读取；按 PC 的 `CollectInspect` 顺序写；注意 `IsCreatedByServer` 过滤 |
| 本地装扮（手动 ID 优先） | `Dressup.PutOnCloth/TakeOffCloth/GetAllClothIdList/EquipStyle/GetPlayerEquipedAppearanceID/GetAppearanceAttribType`、`Avatar.IsClothOn` | `GetAllClothIdList` 可用 `get_Count/get_Item` 替代原始 List 布局（更稳，慢一点）；捕获原始、确认、恢复；仅本地；失败停止功能 |
| 装扮目录 | `ExcelDataManager._database`（g_t[90]）、`ExcelDatabase.OutfitsCfgTable`、`BOutfitsCfgTable.RowsLength/Rows/RowsByKey`、`CsAppearanceManagerUtil.GetSuitDataList` | 需 `il2cpp_class_get_type`（g_t[61]）与 `GetTable(Type)` 回退；`BOutfitsCfg` 值类型属性以 unbox 后 `this` 调用；扫描分帧并缓存；先探测字段布局（`__p` 偏移、类型）再全量 |
| 范围自动化框架（材料/掉落物） | `Request_PickUpEntityReq`（安卓已验证） | 加扫描队列/优先级/冷却/观察（实体失效、ConfigId 变化、数量下降）；注意"先占冷却再调用"；掉落物超过 3m 先传送 (`TryResolveAndSetPosition`) 再拾取；单次多目标观察 |
| 树/矿石 | `Axe.AttackTreeToServer` / `AttackMineToServer`；`Interaction.GetBestInteractionPosition/GetBestInteractionRadius/CanInteractAtPositionAutoForward/SearchSlotsByTag`；`CsUIUtil.SetEntityRotationByGuid`；`EntityQueryExtension.TryGetForward` | 无回包 hook：动作后 1–2s 内观察 `GetDropCount` 下降/实体失效；失败冷却要保守（10–30s），否则会卡住队列；站位搜索最多 33 次（PC 的 `AxeStandOffsets` 33 次/预算） |
| 作物/露水/花（近距或范围） | `Interaction.SimulateButtonPress(player,target,tag,null,false)` → ≥50ms → `SimulateButtonPhase(target,tag,ShortUp)`；`SimulateButtonPress` 的 tag 取 `InteractionTags`；花走 `Request_PlayAttackReq(..., operation=12, index=0, enabled=true, npc=false, null)` | 安卓此前单独调用无效：重点核对 ①按钮阶段枚举 `Down/ShortUp` 字面量是否按静态字段读取，②按下后必须等 ≥50ms 再释放，③`InteractionButtonPhase` 类型/参数是否匹配，④按钮调用前需 `GetBestSlotByTag>=0`；先单点真机验证再扩展 |

### C 级：需要拿到托管"实例"但不需要 hook（可探测，中高风险）

| 功能 | PC 依赖的实例 | 安卓可尝试 |
| --- | --- | --- |
| 卡牌 ESP | `TuTuTabletopGameplayData`（PC 在 `ApplyFromPlaySync` hook 里拿 `sync`，但 `sync` 本身是 proto 对象；可读状态还需找 data 实例） | 在已有实体/玩家/Avatar 字段里搜持有者；或找静态单例；拿到实例后轮询 `EventList/HandBriefList/CurrentStep` 做内容去重（注意 `CardEvent.index` 在轮询下不稳定，需自己维护去重键与轮数/回合） |
| UID 显示 | `UIDOverlayController` | 找场景/UI 管理器静态字段或 `TextEx` 引用；轮询写 `text`，恢复调 `RefreshUid()` |
| 自动对话 | `MonoTMPTypewriter`（PC 用 `FindObjectsOfType`；安卓该 API 抛异常） | 如果已有场景根对象遍历（README 记录 roots 可用但 `GetComponentsInChildren(Type)` 抛异常），可先排查为何抛异常（Type 获取/组件参数）；找到 writer 后还需要"推进对话"的托管入口，而非空格 |
| 自动烹饪 | `CsCookModuleUtil`/`Cook` 多为静态方法，但 `NetHandler` 实例已有；回包 hook 不可用 | 可先做半自动：读菜谱/库存、匹配配料、调 `StartCookFood`，然后仅靠背包数量确认（风险：与其他消耗混淆；无回包时不要重复提交，超时保守停止）；需先真机验证 `StartCookFood` 本身可调用 |
| 建造镜头 | 相机编辑控制器实例 | 拿到 `HYGCameraSphericalControl`/Room/Terrain 实例后，周期性写 `zoomRange.y`/`_maxCameraDistanceToFocusPoint` 字段；退出编辑恢复。纯字段写入无需 hook |

### D 级：平台阻断（Android 16 XOM / 无注入）

| 功能 | 阻断原因 | 结论 |
| --- | --- | --- |
| 秒钓（`OnEvaluated` 输出改写 + `FishingDragTask.OnTick` 接管） | 需要 inline hook / 固定 RVA 辅助函数 | 不移植；保留安卓现有"状态轮询 + OnTouch + PlayAttackReq 直接抓" |
| 斧头/摇树/赶海回包观察（retcode） | hook 托管回调闭包 | 用实体/库存变化观察替代，保守冷却 |
| 自动烹饪回包/发包观察 | hook `NetHandler.CheckRectCode/PackAndSend` | 同上，库存变化确认 |
| 无视负荷上限 | 4 处检查方法 hook | 不移植 |
| 零重力精确抑制 | 4 个 `HygCharacterMovement` 方法 hook | 用每帧 `ClearFallVelocity()`（若拿到 movement 实例）或继续每帧重写坐标 |
| 自动收杆按住左键 / 对话发空格 | Windows `SendInput` | 用游戏自己的托管方法（`FishingRod.OnTouch()`、交互按钮 API）；对话需另找入口 |
| 建造镜头（完整版） | 13 个方法 hook + 字段临时改写 | 降级为字段写探测（见 C 级） |
| UID（完整版） | Update/OnDestroy hook | 降级为实例轮询（见 C 级） |

## 5.3 安卓端基础能力与 PC 绑定速查

**安卓 API 表槽位与 PC `il2cpp_table.hpp` 对齐（已用槽位 + 待验证槽位）**

| 槽 | API | 状态/用途 |
| --- | --- | --- |
| 37 / 81 / 82 / 84 / 85 / 90 | `class_get_fields` / `field_get_flags` / `field_get_name` / `field_get_offset` / `field_get_type` / `field_static_get_value` | **wrapper 已用**（`g_t[37,81,82,84,85,90]`）：字段枚举、静态 `GameplayTag`/枚举常量、偏移读取 |
| 43 / 45 / 46 / 139 / 145 / 146 / 201 | 方法枚举 / `class_get_method_from_name` / 类名 / 方法名 / 参数数 / 参数类型 / 类型名 | **wrapper 已用**；精确签名匹配还需要 137（返回类型）、149（方法 flags）、142（is_generic）、150（token） |
| 137 / 142 / 149 / 150 | 返回类型 / is_generic / 方法 flags / 方法 token | 取自 PC `il2cpp_table.hpp` 的校验表，**安卓需先小步验证**（曾把 149 当 `method_get_flags` 用错导致探针线程崩溃，说明该槽位必须按同一张表核对） |
| 40 / 153 / 154 / 155 | 属性枚举 / getter / setter / 属性名 | 跟随 PC 表，**安卓未在原 wrapper 中使用**；读 `ConfigId`、`IsHarvested` 等属性时可用（也可用 `get_<Prop>` 方法名替代） |
| 61 / 62 | `il2cpp_class_get_type` / `class_get_type_token` | 跟随 PC 表，**安卓待验证**；`GetTable(Type)` / `Type.GetTypeFromHandle` 回退路径用 |
| 33 / 42 / 48 / 51 / 54 / 157 / 161 / 170 / 185 / 24 / 71 / 73 / 210 / 213 / 214 | `class_from_name`、`class_get_field_from_name`、类命名空间、instance_size、value_size、object_get_class、object_unbox、runtime_invoke、thread_attach、assembly_get_image、domain_get、domain_get_assemblies、image_get_name、image_get_class_count、image_get_class | **wrapper 已用** / 基础调用 |
| 176 / 177 / 180 | `string_length` / `string_chars` / `string_new_utf16` | 跟随 PC 表，安卓待验证；UID/字符串构造用（若用 `String.Concat`/`ToString` 也可不直接用原生字符串 API） |

> 注意：`README.md` 说 236 槽只确认了 53 个；上表"待验证"槽位来自 PC `il2cpp_table.hpp` 的结构化校验表（同版本游戏/同 ABI 应同序），安卓使用前务必检查 `g_t[slot]` 非空并用只读小探针验证（先调 getter 看返回值、比对类型名）。不要猜槽位。

**方法匹配模板（建议在安卓 wrapper 中补一个 `find_method_exact(cls, name, retType, paramTypes...)`）**

PC 的做法是遍历 `class_get_methods`，对每个方法比较：
`method_name == name && param_count == N && !is_generic && type_name(return_type) == ret && 每个 type_name(param(i)) == paramTypes[i] && (flags & 0x10) == isStatic`，要求唯一匹配。安卓现有 `get_method(cls, name, paramCount)` 只按名字+参数个数，遇到同名重载可能选错（如 `Player` 类、`SetRigidBody` 等）。移植 PC 功能时如果签名不匹配，优先补精确匹配而不是猜索引。

**调用规范（两端一致）**

1. 必须在主线程调用前 `il2cpp_thread_attach(domain)`（安卓 `nativePump` 已 attach，但探针线程/其它线程若调用需另行 attach）。
2. 调 `il2cpp_runtime_invoke(method, obj, args, &exc)` 后必须检查 `exc != NULL`；有异常不要继续解释返回值。
3. 读值类型返回值：`unbox(result)` 后 `memcpy` 出 `sizeof(T)` 字节。
4. 调值类型实例方法：`this` 传 `unbox(boxed)` 后的数据指针（不是装箱对象）；例如 `BEntityCfg.get_type`、`BOutfitsCfg.get_id`（若属性在值类型上）。
5. 引用类型参数传对象指针；`out` 参数传栈上地址（如 `TryGetStamina(&stamina)`）；`bool` 用 1 字节/`bool` 对齐注意。
6. 不把托管对象指针跨帧保存（GC 会移动/回收）；只保存值拷贝和标识（guid/serial/makeGuid/itemGuid）。
7. 重型扫描分帧（PC 每 tick 预算 1–3ms）；安卓探针线程每 16ms 一轮，重活放主线程 `nativePump` 分多次做，避免卡 UI/触发 ANR。
8. 每个功能独立失败：绑定失败只禁用该功能，不要影响已有功能；涉及新功能先只读探测日志，再开写操作。

**安卓已有原生函数速查**

- `Overlay.nativeAction(action, value)`：100 时间倍率；201/202 飞行升/降；203 关闭悬停（以 `wrapper.c` 实际为准）。
- `nativeAction3(101, x, y, z)`：传送（`Locomotion.TryResolveAndSetPosition`，placement 128 字节清零）。
- `nativeSetEspMask(mask)` / `nativeSetEspDist(d)`：ESP 7 类（bit0 P、bit1 N、bit2 F、bit3 B、bit4 I、bit5 D、bit6 G；见 `EspFeature`），距离 25–500 夹取；与 PC 的 8 类位序不同，新增 Tree/WaterBud 时建议新增独立位（如 bit7/bit8），不要改旧位。
- `nativeSetAuto(on, dist, delay)`：自动拾取 + 触发现有 `do_autodrop`（约 3s）；`delay` 用于按键相位。扩展时建议把自动丢物拆成独立 JNI（`nativeSetAutoDrop(on, intervalMs)`）并在 `nativePump` 中独立调度。
- `nativeSetHuntKind(kind, on, dist)`：0 钓鱼 / 1 捕虫 / 2 赶海；默认 18/15/15m，范围 2–60m。
- `nativeGetEsp()` 文本行：`vx vy kind dist star shiny guid name`；`nativeStatus()`、`nativeGetPos()`。

## 5.4 推荐落地顺序（按收益/成本）

**第一批（纯托管小功能，1–2 天量级）**

1. 一键脱困（通用页）—— 单静态调用。
2. FPS 解锁 + FPS 指示（通用页）—— 静态属性 get/set + 原值恢复。
3. 传送：保存位置/返回保存位置（会话内）。
4. 时间倍率范围对齐 0–10 + 恢复原始倍率。
5. 自动丢物独立卡片：复用现有 `do_autodrop` 并补齐 PC 规则（仅联机、按数量降序、跳过锁定/已装备、间隔 0.5–60s、等待背包更新、可选换位重试）；开关不持久化。

**第二批（高收益采集自动化）**

6. 自动切换工具 + 自动进食（辅助卡片开关，配合现有 HuntFeature/范围采集）。
7. ESP 补齐：树木/未浇水花苞类别、果实/砍伐/收获状态、资源子标签、高度偏移、距离 1000m。
8. 范围自动化骨架：扫描（分帧）+ 目标缓存（guid+serial）+ 冷却 + 优先级 + 观察；先接已验证的 `Request_PickUpEntityReq`（材料/掉落物，含 >3m 先传送靠近）和现有 Hunt 路线（鱼/虫/赶海）。再逐步接入按钮交互（作物/露水）与斧头（树/矿）。

**第三批（特色功能）**

9. 本地装扮：先手动 ID 应用/恢复 → 再目录扫描（分帧、缓存）→ 搜索/分类/套组。
10. 卡牌 ESP（先花时间探测实例可达性；逻辑直接用 `CardTracker/CardDecoder` 重写）。
11. 自动烹饪（无 hook 版：库存确认 + 保守超时；先只做"读菜谱/选料/开始"的探测）。
12. UID/建造镜头/对话：先做实例探测，有实例再谈。

**明确不建议投入**

- 秒钓接管、负荷上限 hook、重力 hook、PC 式按键注入对话、自动收杆鼠标按住（都有平台级阻断或已有替代）。

## 5.5 安卓端踩坑与实现注意事项（结合 PC 经验）

1. **先占冷却/先记 pending 再调用**：所有采集/请求在真正调用前写入冷却/进行中状态；否则异常或重复 tick 会连发请求。
2. **一次只做一个按钮动作**：`SimulateButtonPress` 后必须 `SimulateButtonPhase(ShortUp)` 释放（至少 50ms 后；暂停/场景切换要强制释放），否则交互状态会卡死后续所有采集（PC 有专门 `ClearCollect` 释放逻辑与 3s/8s 兜底）。
3. **不把读失败当"允许/不存在"**：读 `IsValid/IsActive/ConfigId/HasTag/黑名单` 失败都应跳过目标或视为 busy；`CollectBusy` 读取失败一律当作忙。
4. **实体值拷贝 + guid/serial 绑定**：`Entity` 16 字节（guid@0、serial@8）；对象可能被回收；场景/玩家变化立即清空目标缓存与冷却。
5. **服务端权威**：客户端只做请求/调用，结果以实体变化/回包为准；PC 对每个动作日志都写 `UNVERIFIED/UNCONFIRMED`；安卓同样不要假设成功。
6. **冷却参数参考**：拾取请求 2s（水 30s，靠近类允许"距离缩短 >max(1m,25%) 且 >=500ms"提前重试）；斧头 200ms 成功/30s 拒绝/10s 超时；工具切换 5s 退避；观察超时 1.5s（树/水 5s）；自动进食 4s×3 次；自动丢物 500ms 节拍。
7. **暂停条件**：悬浮窗面板展开（对应 PC `menuVisible`）时不要执行任何自动化；手动触摸/点击时暂停当前自动化（PC 用 `collectionManualInputEpoch` 识别手动输入并避免抢占）。
8. **不要在主线程上做长循环扫描**：PC 每个 tick 有 1–3ms 预算/批量上限；安卓实体数量 ~900+，必须分帧。
9. **`FindObjectsOfType`/`GetComponentsInChildren(Type)` 在安卓不可用/抛异常**（README 3.4）：需要实例的功能（UID、卡牌、对话、镜头）先做"能否拿到实例"的可行性探测，不要先写功能。
10. **XOM**：不要尝试 `mprotect(PROT_EXEC|PROT_WRITE)` 写代码段（Android 16 errno 13）；只能走托管调用、字段读写、JNI/UI 层。
11. **`il2cpp_field_static_get_value` 的布局**：值类型静态字段读出来是去对象头的紧凑布局（PC 中 `ExcelDatabase.__p`、`RuntimeTypeHandle.value` 都要 `offset-16`）；安卓 arm64 上先用简单静态枚举（如 `BackPackType.Temporary`）验证。
12. **`List<T>`/`Dictionary<K,V>` 原始布局**：PC 的 List 偏移为 items@0x10、size@0x18、数组 length@0x18、data@0x20；但安卓优先用 `get_Count/get_Item` 或 `get_Count/GetEnumerator` 属性调用，除非像目录扫描那样性能敏感且已验证布局。
13. **共享 UI 状态**：安卓悬浮窗（Java）与原生（C）通过 JNI 调用交互；新增原生状态/开关变量用 `volatile` 或加锁，UI 线程与探针线程（`probe_thread`）读取 `g_ec` 时注意现有 `g_esp_lock` 的用法（不要绕过锁直接读共享数组）。
14. **保持已有键/位兼容**：新增 ESP 类别位、SharedPreferences 键、JNI 函数时不要改变旧含义；`Overlay.java` 的功能卡片接口见 `docs/OVERLAY.md` §4。
