# 全量功能清单（决策版）

> 用途：把 PC 端 `reference/pc/` 的全部能力拆成**可独立决策的最小功能项**，由你按编号挑选先做哪些。
> 粒度：一个开关/按钮/独立算法一项；详情链接到各专题文档。清单覆盖 PC 菜单 5 页、HUD、卡牌窗、仅 INI 的隐藏能力、未启用代码，以及安卓端尚未具备的基础能力。
> 详细实现（签名、字段、算法、参数）见同目录 [README.md](README.md) 索引中的 01–05 文档。

## 图例

- **平台依赖**：`托管` = 只需 il2cpp 托管调用/字段读取；`实例` = 还需拿到某个托管对象实例；`Hook` = PC 用 MinHook 挂游戏方法；`输入` = 依赖 Win32 `SendInput`/键盘消息。
- **安卓现状**：`已有` / `部分` / `无` / `受阻`（Android 16 XOM 或缺少入口）。
- **工作量**：`S` ≤0.5 天、`M` 1–2 天、`L` 3–5 天、`XL` 需先探索（不一定能成）。
- **选择**：`☐` 留给你勾选/回复编号；`前置` 列写必须先完成的基础项或功能项。

---

## 0. 基础能力（BASE）—— 不是用户功能，但决定后续功能好不好写

| 选择 | 编号 | 能力 | 说明 | 现状 | 工作量 |
| --- | --- | --- | --- | --- | --- |
| ☐ | BASE-01 | 精确方法签名查找 | 按 `名字+参数个数+返回类型+参数类型+静态性+非泛型` 唯一匹配；安卓现有 `get_method(cls,name,paramCount)` 遇同名重载可能选错（如 `Player` 重名类、同名方法多态） | 部分（按名+参数数） | S |
| ☐ | BASE-02 | 属性 getter/setter 封装 | `class_get_properties`（槽 40/153/154/155）或按 `get_X/set_X` 方法名查；`ConfigId`、`IsHarvested`、`State` 等属性都依赖 | 部分（部分地方按 `get_` 猜） | S |
| ☐ | BASE-03 | 静态字段/枚举读取封装 | 封装 `g_t[90] field_static_get_value`：读 `GameplayTag`、枚举常量（`BackPackType`、`PlantType`、`InteractionButtonPhase`）、值类型静态字段（`ExcelDatabase` 需减 16 偏移） | 已有散装用法 | S |
| ☐ | BASE-04 | TryInvoke/受控读取封装 | 统一检查 `exc`/null/返回值，失败只记日志并返回错误码，不抛 C++ 崩溃；对应 PC `TryInvokeObject/TryInvokeValue` | 部分（散落判断 exc） | S |
| ☐ | BASE-05 | 值类型/装箱读取辅助 | `unbox` 后按 `sizeof(T)` 拷贝；值类型实例方法的 `this` 传 unbox 后数据指针；boxed struct 属性读取 | 部分（已有 unbox 用法） | S |
| ☐ | BASE-06 | List / RepeatedField / Dictionary 访问封装 | List 用 `get_Count/get_Item`；Dictionary 用 `get_Count/GetEnumerator/MoveNext/get_Current/get_Key`（PC 自动进食需要）；也可验证原始布局后直接读 | 部分（List 读原始布局） | M |
| ☐ | BASE-07 | 分帧预算调度器 | 每 tick 只做 1–3ms/限量实体，把重活分摊到多帧，避免安卓主线程卡顿 | 无（探针线程大循环） | S |
| ☐ | BASE-08 | 目标观察/变化确认层 | 记录操作前状态，后续读 `IsActive/ConfigId/Count/果实数/已浇水/已收获` 判断是否变化；无法归因时记 UNKNOWN；冷却/去重 | 无 | M |
| ☐ | BASE-09 | 原生状态/JNI 桥扩展方式 | Java 功能模块 ↔ `FeatureHost` ↔ `Overlay.nativeXxx` ↔ `wrapper.c` 新导出；现有模式见 `docs/OVERLAY.md` §4 | 已有模板 | S |
| ☐ | BASE-10 | 按模块故障隔离 | 绑定失败只禁用该功能并显示原因，不影响已有 8 项；可选重试/重新绑定 | 无 | M |

> 说明：BASE-01/02/03/04 是很多后续功能的共同前置，工作量都很小；不选它们也可以单独写新功能，但会出现重复代码或重载误选风险。

---

## 1. 通用页（GEN）

| 选择 | 编号 | 功能点 | 具体行为/参数 | 实现依赖 | 平台依赖 | 安卓现状 | 前置 | 工作量 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| ☐ | GEN-01 | 一键脱离卡死 | 按钮；调用 `CsGameplayUtilitiesCommonUtil.UnstuckScene()`；本地 1s 去重；结果：请求已提交/被拒/失败/冷却；玩家 guid+serial 绑定，2s 过期 | 静态无参 bool 方法 | 托管 | 无 | 无 | S |
| ☐ | GEN-02 | 解除帧率上限 | 开关；写 `Application.targetFrameRate = -1`、`QualitySettings.vSyncCount = 0`；捕获原值，关闭/崩溃恢复；持续读回纠偏 | 两个静态 int 属性 get/set | 托管 | 无 | 无 | S |
| ☐ | GEN-03 | FPS 指示器 | 左上角 HUD 显示实时 FPS（解锁时附「已解锁」）；开关持久化 | 悬浮窗 HUD 文本 | 托管 | 无（安卓无 HUD） | BASE-09 | S |
| ☐ | GEN-04 | 时间倍率范围 0–10x | PC 滑块 0–10；安卓现为 0.25–5.0 | 现有 Time 绑定 | 托管 | 部分（范围不同） | 无 | S |
| ☐ | GEN-05 | 时间倍率：恢复原始倍率 | 首次应用时捕获游戏原倍率；「恢复」按钮还原为 original（未捕获则 1.0） | `Time.timeScale` get | 托管 | 无 | 无 | S |
| ☐ | GEN-06 | 时间倍率：暂停/正常快捷 | 「暂停」= SetScale(0)；「正常速度」= SetScale(1) 并同步记忆目标值；应用不受玩家实体限制 | 现有 action=100 | 托管 | 部分（已有暂停/恢复，缺 0/1 语义对齐按需） | 无 | S |
| ☐ | GEN-07 | 坐标传送 | 输入 X/Y/Z → `Locomotion.TryResolveAndSetPosition`；合法性校验；目标持久化 | 已有 | 托管 | 已有 | — | — |
| ☐ | GEN-08 | 保存当前位置 | 把当前坐标存入会话（绑定 guid+serial）；玩家切换/无效时清空 | 现有 GetPosition | 托管 | 无 | 无 | S |
| ☐ | GEN-09 | 返回保存位置 | 一键传送回 GEN-08 保存点；无保存点时禁用/提示 | 已有传送 | 托管 | 无 | GEN-08 | S |
| ☐ | GEN-10 | 无视负荷上限（4 个客户端检查） | ①种植 `Shovel.CheckLoadLimitForPlanting` 恒 true ②装饰 `MiniPlanetDIYEditHandler.IsDecorationLoadLimitReached` 恒 false ③格子占用 `TryGetEntityOnTerrainPlaneByCell` 恒 false ④`CanPlaceConfigIdOn` 恒 true；服务端仍可能拒绝 | MinHook 4 处方法 | Hook | 受阻 | — | M（不可移植） |
| ☐ | GEN-11 | 菜单热键（Insert 改键/冲突检测） | PC 键盘热键，捕获键+冲突校验+持久化 | WndProc | 输入 | 不适用（手机无此概念） | — | — |
| ☐ | GEN-12 | 中/EN 语言切换（菜单） | PC 右上角切换并持久化；安卓目前中文 | UI 文案表 | 托管 | 无（可选） | — | S |
| ☐ | GEN-13 | 运行态「重新连接」 | 运行时初始化失败后显示按钮，重置失败状态重试 IL2CPP 绑定 | 运行时状态机 | 托管 | 无（安卓 init 失败不会重试） | BASE-10 | S |

---

## 2. 透视（ESP / CARD）

### 2.1 实体透视

| 选择 | 编号 | 功能点 | 具体行为/参数 | 实现依赖 | 平台依赖 | 安卓现状 | 前置 | 工作量 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| ☐ | ESP-01 | 基础 ESP：实体枚举/缓存/分类 | 场景实体列表、guid+serial 缓存、球面变换+相机矩阵投影、标签绘制、总开关 | 已有 | 托管 | 已有 | — | — |
| ☐ | ESP-02 | 现有 7 类目标 | 玩家 P / NPC N / 鱼 F / 赶海 B / 昆虫 I / 掉落 D / 采集物 G（安卓 G 只保留「可采集 gadget+采集标签」） | 已有 | 托管 | 已有 | — | — |
| ☐ | ESP-03 | 新增「树木」类别 | PC 第 6 类；`EntityTagTags.organism_plant_tree` 静态标签 + config 回退判定；已知树按 guid+serial 固定，不因砍伐后重分类成掉落物 | `GetConfigId`、`HasTag`、`B153BE934122BE77.B0C1769E23BB48C5`、静态标签 g_t[90] | 托管 | 无 | BASE-01/02/03 | M |
| ☐ | ESP-04 | 新增「未浇水花苞」类别 | `GetFlowerInfoByGuid` 的 `IsWateredToday` + `Farming.GetPlantInfoOnCrop` 的 `PlantType==FlowerBud` + `CanCropBenefitFromWatering`；仅需水的显示 | 4 个方法 + `PlantType.FlowerBud` 枚举 + 值类型字段 `AA0255504229C733` | 托管 | 无 | BASE-03/05 | L |
| ☐ | ESP-05 | 拆分「其他互动物」与「采集物」 | PC 的 Gadget（bit4）和 Collectable（bit2）是两类；安卓现在合并为 G。拆开后独立开关 | 现有 `IsGadget` + 采集标签 | 托管 | 部分（合并） | BASE-01 | S |
| ☐ | ESP-06 | 资源子标签 | 标签追加 `[Flower]/[Ore]/[Crop]/[Crop (growing)]/[Fish]/[Beach creature]/[Insect]/[Dew]/[Material]/[Drop]/[Unwatered bud]`，与采集判定共用 `CollectInspect` | 19 个类型标签、8 个动作标签、槽位判定、`IsBioBeachCatchable`、`HasSlot`、`IsDropItem`、黑名单等 | 托管 | 无（仅大类） | BASE-03/06，部分功能 | M/L |
| ☐ | ESP-07 | 树木果实数量显示 | `Trees.GetFruitCount`；ESP 文本加 `[果实 N / 无果实 / 果实未知]`，颜色按果实数（>0 橙、=0 灰、未知蓝） | `Trees.GetFruitCount` | 托管 | 无 | ESP-03 | S |
| ☐ | ESP-08 | 树木砍伐耗尽隐藏 | `Trees.GetDropCount`（新树 3、砍完 0；-1 未知不算耗尽），每 250ms 刷新，=0 时隐藏该树 | `Trees.GetDropCount` | 托管 | 无 | ESP-03 | S |
| ☐ | ESP-09 | 花已收获隐藏 | `FlowerEntityInfo.IsHarvested`，4Hz 刷新，已收获不显示 | `GetFlowerInfoByGuid` | 托管 | 无 | BASE-02 | S |
| ☐ | ESP-10 | 作物生长中隐藏 | 活体标签 `organism_plant_crop_growingcrop`（或 dyingcrop）为 `Crop (growing)`，不显示（或按需显示标签） | `HasTag` + 静态标签 | 托管 | 无 | BASE-03 | S |
| ☐ | ESP-11 | 花苞需水才显示 | 同 ESP-04 的可浇水状态（只显示 NeedsWater 的花苞） | 同 ESP-04 | 托管 | 无 | ESP-04 | —（已含） |
| ☐ | ESP-12 | 名称/距离开关 | 已有 | 已有 | 托管 | 已有 | — | — |
| ☐ | ESP-13 | 显示距离上限扩展到 1000m | PC 25–1000m；安卓 UI 25–300m / native 夹取 500 | 改常量/滑块 | 托管 | 部分 | 无 | S |
| ☐ | ESP-14 | 标记高度偏移 -2..3m | 投影前 `world.y += anchorHeight`；滑块持久化 | 投影代码已有 | 托管 | 无 | 无 | S |
| ☐ | ESP-15 | 分类优先级与缓存稳定性优化 | 已知树优先；读失败删除缓存而非误分类；实体列表 1.5s 刷新（最多 8192）；缓存 5s 过期；类切换清空 | 现有 esp_update2 可改造 | 托管 | 部分（安卓已有缓存模型） | 无 | M |
| ☐ | ESP-16 | ESP 性能预算模型 | 分类 20Hz、每批≤128、预算 3ms；输出最近 512 取前 256；`truncated` 标记；更新率/耗时统计 | 扫描代码 | 托管 | 部分（安卓 30 tick 重建/80 快路径） | BASE-07 | M |
| ☐ | ESP-17 | 样式与配色对齐 PC | 8 类配色、圆点+描边、深色圆角底、聚合文本、屏幕边缘夹取/裁剪 | `EspView` | 托管 | 部分（已有样式） | 无 | S |

### 2.2 卡牌 ESP（桌面卡牌玩法）

| 选择 | 编号 | 功能点 | 具体行为/参数 | 实现依赖 | 平台依赖 | 安卓现状 | 前置 | 工作量 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| ☐ | CARD-01 | 卡牌 ESP 开关与统计 UI | 透视页开关「显示对手已知手牌」，显示同步次数/含对手新增牌事件数/就绪状态 | 功能卡片 | 托管 | 无 | BASE-09 | S |
| ☐ | CARD-02 | 获取牌局同步数据 | PC Hook `TuTuTabletopGameplayData.ApplyFromPlaySync(TutuCardPlaySyncNotify)`，读 TableGuid/Round/Turn/Phase/SelfHand/EventList/HandBriefList/ChatStep 等 | `TutuTabletopGameplayData` 实例 + 每局通知 | Hook | 受阻（需找实例做轮询差分替代） | — | XL |
| ☐ | CARD-03 | 手牌跟踪器 `CardTracker` | 事件去重（≤512 条）、重置条件（table/local/round 回退/超 60s/非安全动作无抽牌）、打出移除、新增追加、按对手总牌数校正、去重/排序 | 纯算法（无平台依赖） | 托管 | 无 | 无（可离线单测） | M |
| ☐ | CARD-04 | 卡牌解码器 `CardDecoder` | 读 `TutuCardBitShift/FaceKind/Suit/ActionKind/WildKind` 枚举；位域取 Face/Suit/Number/Action/Wild；四花色配色；中文名映射 | 枚举静态字段 + 纯算法 | 托管 | 无 | 无（可离线单测） | M |
| ☐ | CARD-05 | 右侧手牌浮窗 | 右上角叠加窗：对手编号、总牌数/未知数、UID、彩色牌面列表；空态/过期(60s)处理 | 安卓悬浮窗 View | 托管 | 无 | CARD-03/04 | M |

---

## 3. 自动化（AUT）

### 3.1 页面与框架

| 选择 | 编号 | 功能点 | 具体行为/参数 | 实现依赖 | 平台依赖 | 安卓现状 | 前置 | 工作量 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| ☐ | AUT-01 | 自动化总开关 + 模式切换 | 总开关；模式下拉：范围自动化(1–200m) / 近距离互动(1–60m)；切模式保留开关与目标 | 新 UI + 原生状态 | 托管 | 无（仅有自动拾取开关） | BASE-09 | S |
| ☐ | AUT-02 | 作用范围滑块 | 近距 1–60m；范围 1–200m；持久化 | 滑块 | 托管 | 无 | AUT-01 | S |
| ☐ | AUT-03 | 操作间隔滑块 | 0–3000ms；0=最快（范围模式每 tick 最多派 4 个，否则 1 个）；斧头最小 600ms、浇水最小 750ms | 滑块 + 原生 | 托管 | 无 | AUT-01 | S |
| ☐ | AUT-04 | 自动化热键与 HUD 状态 | PC：F6 切换总开关；左上角显示「自动化: 开启/关闭 [热键]」 | WndProc + ImGui HUD | 输入 | 不适用（手机可改成快捷开关/面板状态） | — | — |
| ☐ | AUT-05 | 页面/面板状态显示 | 运行中/已关闭/等待世界/等待交互/冷却/当前目标等状态胶囊与摘要 | 功能卡片状态 | 托管 | 部分（卡片有摘要） | — | S |

### 3.2 目标类型（采集/互动）

| 选择 | 编号 | 功能点 | PC 行为/路由 | 关键依赖 | 平台依赖 | 安卓现状 | 前置 | 工作量 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| ☐ | AUT-06 | 资源与掉落物（Material） | `Request_PickUpEntityReq(handler,picker,false,target,null)`；>3m 掉落物先传送到旁边再捡；玩家丢弃物走按钮交互 | NetHandler.instance/PreCheck；已绑定 | 托管 | 部分（安卓已有最近 D/G 直发；缺冷却/范围/优先级/观察/远距靠近） | BASE-08 | M |
| ☐ | AUT-07 | 鱼类（范围自动抓） | 空闲鱼竿 + `Request_PlayAttackReq(..., op=1,index=0,enabled=false,npc=false,null)`；需手持空闲鱼竿 | `EDCFF9A3...` 鱼竿判定、`Tool.GetCurrentHodingToolEntity/MakeGuid`、PlayAttackReq | 托管 | 部分（HuntFeature 已用「靠近+直抓」，未接范围模式/工具判定） | BASE-01 | M |
| ☐ | AUT-08 | 赶海生物（Beach） | 手持钳子 + `IsBioBeachCatchable` + `SeaHunting.SendSeaHuntingSucceededMsg` | 已有（hunt 绑定验证过） | 托管 | 部分（HuntFeature 已实现靠近直抓） | 无 | M（接入框架） |
| ☐ | AUT-09 | 昆虫（Insect） | 手持捕虫网 + `HasSlot(insectnet)` + `InsectNet.GasSendCatchByNetReq` | 已有（hunt 绑定验证过） | 托管 | 部分（HuntFeature 已实现靠近直抓） | 无 | M（接入框架） |
| ☐ | AUT-10 | 花朵（Flower） | 靠近 ≤2.5m + 朝向；`Request_PlayAttackReq(..., operation=12, index=0, enabled=true,...)`（PC 注释：效果未验证） | 花身份标签、`FlowerInfo.IsHarvested`、`SetEntityRotationByGuid` | 托管 | 无（历史 `Request_HarvestPlantReq` 被服务端忽略） | BASE-01 | L |
| ☐ | AUT-11 | 作物（Crop） | 近距：`SimulateButtonPress(tag=harvest/harvest_king)` + 50ms 后 `SimulateButtonPhase(ShortUp)`；需已成熟（排除 growing/dying） | 按钮交互、18 个标签、slots | 托管 | 无（安卓此前单独调用无效，需复核） | AUT-14 | M/L |
| ☐ | AUT-12 | 露水（Dew） | 按钮交互 `pick_dew`（slot bit3） | 同上 | 托管 | 无 | AUT-14 | M |
| ☐ | AUT-13 | 花朵/作物/露水：近距自动选择 | slot 0..5 优先级选动作（Flower→Crop→Crop→Dew→Material→Tree）；`CanInteractFrom` + `GetBestSlotByTag` 校验 | 近距模式框架 | 托管 | 无 | AUT-14 | M |
| ☐ | AUT-14 | 近距离按钮交互框架 | 按下 → 至少 50ms 后释放（ShortUp）→ 观察 5s（失效/ConfigId 变/果实降/手动输入中断）；暂停/切场景强制释放；`InteractionButtonPhase.Down/ShortUp` 读静态字面量 | `SimulateButtonPress/Phase`、`InteractionButtonPhase` 枚举、`collectionManualInputEpoch` 等价物 | 托管 | 无（历史上单独调用无效） | BASE-02/03/08 | L |
| ☐ | AUT-15 | 树木 / 矿石（Axe） | `Axe.AttackTreeToServer/AttackMineToServer`；站位搜索（`SearchSlotsByTag`→最多 16 槽×33 落点）、转向 `SetEntityRotationByGuid`、朝向校验 `TryGetForward`(10°)、≤3m、距离/冷却 | 9+ 个托管方法；PC 回包 hook 不可用 | 托管(+Hook 观察) | 无 | BASE-08 | L/XL |
| ☐ | AUT-16 | 自动浇水（批量 16 株/2.5m） | 手持浇水壶 + `GetCurrentHoldingItemGuid`；私有 List（`GetItemGuidList(Normal)`→`GetRange(0,0)`→`Add`）；`Farming.CallWaterToTargets`；需水判定（FlowerBud + IsWateredToday + CanCropBenefitFromWatering） | 10+ 托管方法/静态枚举 | 托管 | 受阻（安卓调用即空指针崩，已禁用） | BASE-04 | L（先排查崩溃） |
| ☐ | AUT-17 | 范围自动化：扫描与目标队列 | 1–200m；实体列表 1.5s 刷新；每 tick ≤128 实体/2ms；guid+serial 目标缓存；设置变更/250ms/斧后重扫；生成代号清理旧目标 | 采集扫描代码 | 托管 | 无 | BASE-07/08 | L |
| ☐ | AUT-18 | 范围自动化：优先级与冷却 | 排序：掉落物 > 当前 focus > 未尝试 > (drop=0/Tree=2/其他=1) > 距离；冷却 2s（水 30s），移动类允许距离改善≥max(1m,25%) 且 ≥500ms 提前重试；先占冷却再调用 | 纯逻辑 + 冷却表 | 托管 | 无 | AUT-17 | M |
| ☐ | AUT-19 | 范围自动化：观察队列 | pending 最多 128；每 tick 最多 32/1ms；变化判定（失效/ConfigId/果实/浇水/收获）；超时 1.5s（树/水 5s）；水未确认退避 30s；不宣称成功 | 实体状态读取 | 托管 | 无 | BASE-08 | M |
| ☐ | AUT-20 | 范围自动化：掉落物靠近 | 散落果实/玩家丢弃物 distance>3m 时同 tick 内传送（目标+0.8x）再拾取；每 guid 5s 最多一次；放置被拒冷却 1.5s | `TryResolveAndSetPosition` 已有 | 托管 | 无 | AUT-06 | S |
| ☐ | AUT-21 | 范围自动化：玩家丢弃物走游戏交互 | 松散掉落物若 `CanInteractFrom + GetBestSlotByTag(pick)` 可用 → 走 `SimulateButtonPress`（分组拾取/回调），不走裸请求 | 按钮交互 | 托管 | 无 | AUT-14 | M |
| ☐ | AUT-22 | 范围自动化：暂停/忙碌门控 | 面板展开、手动触摸、钓鱼辅助、换位、烹饪、按键进行中、自动进食等待时暂停；`CollectBusy`（GetCurrentInteractTag/IsHarvesting/IsToolSwitching/IsInFurnitureEditMode，未知=忙，卡死 >5s 忽略 stale tag）；8s fail-open | 多项托管调用 | 托管 | 无 | BASE-02/08 | M |

### 3.3 自动化辅助

| 选择 | 编号 | 功能点 | 具体行为/参数 | 实现依赖 | 平台依赖 | 安卓现状 | 前置 | 工作量 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| ☐ | AUT-23 | 自动切换所需工具 | 可切换：树/矿(斧)、赶海(钳)、昆虫(网)、鱼(竿)、浇水(壶)。手持匹配判定；无则按 tag 查已拥有配置 `GetItemCfgIdsByTag`→`GetFirstToolMakeIdByConfigId`→`EquipToolByMakeGuid`；等待手持确认(3s)、每类 5s 退避；操作前后检查 `Avatar.IsControlDisabled/IsButtonCtrlDisabled` 与上下文；切工具当帧绝不捕捉 | 6 个托管静态方法 + 工具标签（斧/水壶需新增） | 托管 | 无（已具备手持工具读取） | BASE-01/03 | M |
| ☐ | AUT-24 | 自动进食（体力耗尽） | `Cook.TryGetStamina` + `CanUseItem`；读食物快捷栏 `GetAllFoodQuickBarSlotData`/`TryGetFoodQuickBarSlotGuid` → `GetItemByGUIDForLua` → `EatFood(Proto.Item)`；最多 3 次、间隔 4s、恢复后 500ms 重置；体力 0 时暂停采集；阻断条件（面板/非前台/按键/控制禁用/鱼竿忙/busy/切工具中） | Dictionary 迭代 + Proto.Item 属性 + Proto.GUID/Make/Config/Count | 托管 | 无 | BASE-06 | M |
| ☐ | AUT-25 | 自动进食状态显示 | 显示当前体力、尝试次数、等待恢复/被阻断原因；消耗不确认（UNCONFIRMED） | 状态快照 | 托管 | 无 | AUT-24 | S |
| ☐ | AUT-26 | 自动丢备用背包：独立卡片 | 独立功能卡片开关（不持久化，默认关）；仅联机生效；世界/玩家变化/退出联机停止；菜单展开/非前台/控制禁用暂停；与采集/烹饪互斥 | 已有 `do_autodrop` 需拆出独立开关 | 托管 | 部分（原生有，挂在自动拾取下，无 UI） | BASE-09 | M |
| ☐ | AUT-27 | 自动丢：间隔与热键 | 间隔 0.5–60s（持久化，默认 0.5s）；首次丢下前也等满间隔；热键（PC 用，安卓可不要） | 持久化 | 托管 | 无 | AUT-26 | S |
| ☐ | AUT-28 | 自动丢：三来源读取与排序 | 队列 `GeTemporaryBagItems` + `Temporary` + `Momentary` 背包；按 GUID 去重（config/count/locked 必须一致）；每个来源读完校验 Count 未变；过滤 guid/config/count=0 与锁定/装备中；按 count 降序、guid 升序 | `DropItem`/属性读取（安卓已有部分） | 托管 | 部分（原生已有 `Temporary/Momentary`，可能未含队列/去重/校验） | 无 | M |
| ☐ | AUT-29 | 自动丢：掉落配置与提交 | `BEntityCfg.GetLootConfig(config)`（值类型 unbox 后取 `type`、`__invalid`）；`DropItem(item,entityType,count,out reason)`；先占 pending/间隔再调用 | 安卓已有 unbox 读取 | 托管 | 部分（原生已能读 type） | 无 | S |
| ☐ | AUT-30 | 自动丢：等待背包更新（不重发） | 提交后等背包中该 GUID 消失或数量下降；5s 未变更只提示不重发；accepted=false 时清 pending；非可恢复原因拒绝则停止 | 背包差分 | 托管 | 无 | AUT-28 | M |
| ☐ | AUT-31 | 自动丢：空间不足短距离换位 | 拒绝原因为 `FailToFindAnyValidPlacementPoints/OverlapWithAvatar/OverlapWithOtherGridEntity` 时，围绕原点 16 个候选（8 方向 2.5m 再 4m）、500ms/步、3s 超时；accepted 后等到达（水平≤0.75m且|dy|≤2m） | `PlaceFailureReason` 枚举 + 传送 | 托管 | 无 | AUT-29 | M |
| ☐ | AUT-32 | 自动丢：采集跳过玩家丢下物 | 自动丢开启时：世界采样新鲜前不捡；联机 `Pick.IsEntityDroppedByPlayer(guid)` 为真或读失败则跳过 | `Pick.IsEntityDroppedByPlayer` | 托管 | 无 | AUT-26 | S |
| ☐ | AUT-33 | 自动丢：状态显示 | 最近读取 N 组/可丢/锁定/零数量；等待背包更新/换位中/下次丢下倒计时；最近背包文本 | 状态快照 | 托管 | 无 | AUT-28 | S |

### 3.4 自动烹饪（Cook）

| 选择 | 编号 | 功能点 | 具体行为/参数 | 实现依赖 | 平台依赖 | 安卓现状 | 前置 | 工作量 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| ☐ | COOK-01 | 已解锁菜谱读取与刷新 UI | `GetAllLearnedCookRecipe` → 去重/仅已学 → `GetCookRecipeDataById` → `Cfg.cookrecipename`；按钮刷新/2s 缓存；下拉选择 | 菜谱类 + 值类型 Cfg 读取 | 托管 | 无 | BASE-02/05 | M |
| ☐ | COOK-02 | 目标份数设置 | 1–9999 输入；进度 `已完成/目标`；持久化 | UI | 托管 | 无 | COOK-01 | S |
| ☐ | COOK-03 | 配料槽位匹配算法 | 读 `Normal`+`Biota` 背包与 `GetItemLockStateByBagShowType(item,Cooking)`；`IngredientInfosReadOnly` 非调料 `minSize` 槽位；`CheckIngredientCompatibility`；增广路二分匹配（≤32 槽/≤32 份/≤4096 stack）；`CookUse{guid,count,before}`；不足即停 | 8+ 托管方法 + 纯算法 | 托管 | 无 | BASE-06 | L |
| ☐ | COOK-04 | 烹饪上下文与厨具 | `GetCurInteractingCookwareGuid` → `Entities.GetEntity` 校验；回退 `Cook.GetCookTableEntity`；玩家距灶台 ≤5m；`GetCookwareConfigId`；方式不符时 `Request_CookwareSwitchReq` 并等待 | 实体/网络 API | 托管 | 无 | BASE-01 | L |
| ☐ | COOK-05 | 开始烹饪 | 构造 `List<ulong>`（`GetItemGuidList`→`GetRange(0,0)`→`Add` 展开 GUID）；`NetHandler.PreCheck` 通过；`Cook.StartCookFood(player,stove,list,recipe,false)`；先占 pending 防重复 | 6+ 托管方法 | 托管 | 无 | COOK-03/04 | L |
| ☐ | COOK-06 | 烹饪结果确认 | PC：Hook `NetHandler.CheckRectCode` 读 `CookFinishRsp`（Retcode/ResultFood.Count/ExtraInfo.ItemGuid）与 `PackAndSend` 读请求；匹配 stove/recipe/uses；成功后再等库存消耗确认（`CookIngredientsConsumed`），150ms 后下一份 | MinHook 2 处 | Hook | 受阻（可降级为仅库存变化确认，XL/不可靠） | COOK-05 | XL |
| ☐ | COOK-07 | 烹饪会话结束与关页 | `CookSessionEnd` 状态机：Stop → 等结果 → 等会话未知 → sessionActive 时 `Cook.StopCooking()`；不活跃后 `EventCenter.Broadcast(LuaCloseCookStartPage)`（先 `ExistListener`）；目标达成/原料不足/拒绝/世界变化停止 | EventCenter/EventID/CsCookManagerUtil | 托管 | 无 | COOK-06 | L |
| ☐ | COOK-08 | 烹饪状态/错误显示 | 等待游戏流启动/等待结果/等待库存同步/结束会话中/目标达成/拒绝码/原料不足等 | UI 状态 | 托管 | 无 | COOK-01 | S |

### 3.5 钓鱼与对话（PC 端部分仅 INI/代码）

| 选择 | 编号 | 功能点 | 具体行为/参数 | 实现依赖 | 平台依赖 | 安卓现状 | 前置 | 工作量 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| ☐ | FISH-01 | 鱼竿状态机读取 | `E3799273031C388E` 取本地鱼竿；`State` 枚举 → `Enum.ToString` → `Idle/Throw/Wait/Touch/Eat/Struggle/Lose/Success/GetEmpty/Perform` | 已有（HuntFeature） | 托管 | 已有 | — | — |
| ☐ | FISH-02 | 自动收杆（读状态 + OnTouch/鼠标按住） | PC 在 `Eat` 延迟 0–500ms 后按住左键直到离开 `Eat/Struggle`（30s 超时），Worker 线程用 SendInput；安卓已有 `OnTouch()` 替代 | 已有 | 输入（PC）/托管（安卓） | 已有（OnTouch） | — | — |
| ☐ | FISH-03 | 直接抓鱼（空闲鱼竿） | `Request_PlayAttackReq(handle, picker, toolMake, target, op=1, index=0, enabled=false, npc=false, null)` | 已有 | 托管 | 已有（HuntFeature） | — | — |
| ☐ | FISH-04 | 秒钓（节点输出改写 + DragTask 接管） | Hook `FishingPrivateUtilAutoGetFishPureNode.OnEvaluated` 写 `autoGenResult=true`；`FishingDragTask.OnTick` 直接触发 `SuccessReturnFalse`；观察 `RealGetFish`/回包；5 处 hook + 固定 RVA bool 输出 + 音效 RTPC 重置 | MinHook/固定 RVA | Hook | 受阻（XOM） | — | XL（不可移植） |
| ☐ | DLG-01 | 自动对话（每 500ms 空格） | 对话页打开时周期按空格（含选项），面板/失焦/输入框聚焦时暂停 | 对话页探测 + 输入注入 | 输入 | 受阻/需找托管推进方法 | — | XL |
| ☐ | DLG-02 | 跳过/快速对话（每 250ms 空格） | 同 DLG-01，频率更快；Skip 优先于 Auto | 同上 | 输入 | 受阻 | — | XL |
| ☐ | DLG-03 | 对话页检测与输入焦点排除 | `FindObjectsOfType(MonoTMPTypewriter)` → `_text` 向上 24 层找 `DialogPage/UiDialogPage(Clone)` 且 active；检查 EventSystem 选中 InputField/TMP_InputField 聚焦 | `FindObjectsOfType`（安卓抛异常） | 托管 | 受阻 | — | XL |

---

## 4. 杂项（MISC）

| 选择 | 编号 | 功能点 | 具体行为/参数 | 实现依赖 | 平台依赖 | 安卓现状 | 前置 | 工作量 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| ☐ | MISC-01 | 建造镜头无限拉远 | 开关；Room/Terrain/Spherical 三类编辑相机 + RuntimeWorldEditor 编辑态 13 处 hook；上限 `max(native, min(1e6, dist+max(100,dist)))`；退出/关闭恢复；字段 `zoomRange`/`_maxCameraDistanceToFocusPoint` 等 | MinHook + 私有字段 | Hook | 受阻（可降级：拿实例轮询写字段，XL） | — | XL |
| ☐ | MISC-02 | 零重力 | 开关；Hook `HygCharacterMovement.IsGravityEnabled/StepGravityIntegral/StepGroundSnap/PerformAirMovement`，命中本地玩家时抑制重力并 `ClearFallVelocity` | MinHook 4 处 | Hook | 受阻（可尝试每帧调 `ClearFallVelocity` 近似，需 movement 实例） | — | M（近似）/XL（精确） |
| ☐ | MISC-03 | 飞行悬停 | 开关；上升/下降 1m；PC 为按键步进 + 重力抑制，安卓为每帧 y 保持 + SetEntityPositionByGuid | 已有 | 托管（安卓） | 已有 | — | — |
| ☐ | MISC-04 | 飞行：可调步长/速度 | PC 固定 1m/次；可作为安卓增强（0.25–5m 可调） | 改现有飞行 | 托管 | 无（可选） | 无 | S |

---

## 5. 外观（APR）

| 选择 | 编号 | 功能点 | 具体行为/参数 | 实现依赖 | 平台依赖 | 安卓现状 | 前置 | 工作量 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| ☐ | APR-01 | 本地装扮基础绑定 | `Dressup.PutOnCloth/TakeOffCloth/GetAllClothIdList/EquipStyle/GetPlayerEquipedAppearanceID/GetAppearanceAttribType` + 可选 `Avatar.IsClothOn`；严格签名校验；fault 即停 | 7 个托管方法 + 枚举 HairStyle/EyesStyle | 托管 | 无 | BASE-01/02 | M |
| ☐ | APR-02 | 手动输入 ID 并应用装扮 | 数字输入（1..4294967295）；`PutOnCloth(entity,id,false,false)` + `EquipStyle(entity,id,false)`；确认（worn 含 id 或 IsClothOn）；提示仅本地 | 同上 | 托管 | 无 | APR-01 | M |
| ☐ | APR-03 | 恢复原始装扮 | 首次应用时捕获 `GetAllClothIdList` + 发型/瞳型；恢复 = 脱掉非原始 + 穿回全部原始 + EquipStyle 原始；读回校验；仅会话内 | 同上 | 托管 | 无 | APR-02 | M |
| ☐ | APR-04 | 装扮状态跟踪 | 1s 刷新穿着/样式；游戏不再报告已应用装扮为穿着时提示失效；玩家切换重置；场景重载保留原套装 | 同上 | 托管 | 无 | APR-01 | S |
| ☐ | APR-05 | 装扮目录：Excel 表解析 | `ExcelDataManager._database`（静态值类型）→ `__p` → `ExcelDatabase.OutfitsCfgTable`；回退 `class_get_type`+`GetTable(Type)`；`RowsLength/Rows/RowsByKey`；`BOutfitsCfg.id/name/setid/idCfg`；内部名走 `BIdCfg.name` | 静态字段/值类型/flatbuffer 字段 | 托管 | 无 | BASE-03/05，槽 61 验证 | L |
| ☐ | APR-06 | 装扮目录：全量扫描与分类 | 最多 20000 行、每 tick 1ms 预算、5 次重试、进度显示；`GetAppearanceAttribType` 分类（服装/发型/瞳型/其他）；按名称+id 排序；版本号发布 | 分帧调度 | 托管 | 无 | APR-05，BASE-07 | M |
| ☐ | APR-07 | 装扮目录：已拥有套装兜底 | Excel 不可用时 `CsAppearanceManagerUtil.GetSuitDataList` → `SuitItemData.outfitIds/suitId`，去重排序（名称空显示 `ID n`） | List/SuitItemData 字段读取 | 托管 | 无 | APR-01 | M |
| ☐ | APR-08 | 装扮搜索与分类筛选 UI | 搜索名称或数字 ID（ASCII 不区分大小写）；单选 全部/服装/发型/瞳型；列表最多显示 300 项；已穿着标注；选中高亮；行高 20/最多 7 行滚动 | 可搜索列表控件 | 托管 | 无 | APR-06/07，BASE-09 | M |
| ☐ | APR-09 | 按 ID 查询装扮名称 | 手动 ID 旁「查询名称」→ `RowsByKey(id)` → 显示 `ID x：名称` / 未找到 | 同 APR-05 | 托管 | 无 | APR-05 | S |
| ☐ | APR-10 | 装扮套组（4 槽） | 保存当前为 `"id,id|hair|eyes"`；套用（PutOnCloth 全部 + EquipStyle 发型/瞳型）；覆盖；清除；持久化 `outfit_preset1..4` | 本地存储 + APR-01 | 托管 | 无 | APR-02 | M |
| ☐ | APR-11 | 装扮目录缓存 | 扫描结果落到应用私有文件/SharedPreferences，下次秒开、后台刷新（PC 无，安卓可加） | 本地文件 | 托管 | 无（可选） | APR-06 | S |
| ☐ | UID-01 | 自定义 UID UI | 数字输入（1–20 位，UI 提示 1–10 位）；预览 `UID: digits`；应用/恢复原始显示；状态提示；持久化 uid_enabled/uid_value/uid_draft | 功能卡片 | 托管 | 无 | BASE-09 | S |
| ☐ | UID-02 | 自定义 UID 生效 | Hook `UIDOverlayController.Update`（`_uidText` TextEx.text get/set）、`OnDestroy`；恢复调用 `RefreshUid()`；字符串 API 往返校验；失败重试 1s；fault 即停 | MinHook + string 原生 API | Hook | 受阻（可降级：拿实例轮询写 text，XL） | — | XL |

---

## 6. 其他/已废弃/未启用（HID）

| 选择 | 编号 | 项 | 说明 | 处理建议 |
| --- | --- | --- | --- | --- |
| ☐ | HID-01 | `preset_hair` / `preset_eyes` | 旧字段：手填套组发型/瞳型，已被自动跟踪取代，代码只读写配置不参与逻辑 | 不移植 |
| ☐ | HID-02 | 种植回包观察器 | `loadlimit_runtime.inl` 中 `#if 0`，因混淆宿主类泛型签名匹配会崩而禁用 | 不移植 |
| ☐ | HID-03 | 烹饪旧配料字段 `cook_ingredient_1/2` | 旧版手选配料，当前自动匹配，配置兼容保留 | 不移植 |
| ☐ | HID-04 | `ingredient1/2`、`ware` 固定输入 | 当前由菜谱自动推导 ware；若想支持"强制指定厨具"可另做（L） | 暂缓 |
| ☐ | HID-05 | 运行日志查看/导出 | PC 写 `ཉིན་དེབ.log`（编译期关闭）；安卓已有 logcat/状态标签 | 可选 |
| ☐ | HID-06 | 菜单窗口尺寸/位置记忆 | PC INI 记忆宽高；安卓已有悬浮球/面板位置记忆 | 已有 |

---

## 7. 安卓已经完成、无需再做的能力（对照用）

- 实体透视基础：实体列表/缓存/投影/标签绘制、7 类目标（玩家/NPC/鱼/赶海/昆虫/掉落/采集物）、范围/类别/名称/距离开关、持久化。
- 传送（坐标输入+调用 `Locomotion.TryResolveAndSetPosition`）。
- 时间倍率（0.25–5x，应用/暂停/恢复 1x）。
- 飞行悬停（上升/下降 1m + 每帧保持 y）。
- 自动拾取（最近 D/G、guid 冷却 1.2s、`Request_PickUpEntityReq`，约 160ms 周期）。
- 自动钓鱼（`OnTouch` 收杆 + 空闲鱼竿 `PlayAttackReq` 直抓）。
- 自动捕虫（靠近 + `InsectNet.GasSendCatchByNetReq`）。
- 自动赶海（靠近 + `SeaHunting.SendSeaHuntingSucceededMsg`）。
- 自动丢备用背包原生逻辑 `do_autodrop()`（未接 UI/间隔/换位/确认，见 AUT-26–33）。
- 悬浮球/功能列表/搜索/分类/功能卡片框架与持久化（BASE-09 现成）。

---

## 8. 按「决策成本」分组的速览（不预设优先级）

**独立小项（无前置，S 级，随时可做）**
GEN-01 脱困 · GEN-02 FPS 解锁 · GEN-03 FPS 指示 · GEN-04 时间范围 · GEN-05 恢复原倍率 · GEN-08 保存位置 · GEN-09 返回保存位置 · ESP-13 距离上限 · ESP-14 标记高度 · ESP-17 样式 · AUT-05 状态显示 · AUT-27 自动丢间隔 · AUT-33 自动丢状态 · UID-01 UID UI · MISC-04 飞行步长

**依赖基础项（BASE-01/02/03 等，但基础项本身 S 级）**
ESP-03/04/05/06/07/08/09/10 · AUT-06/07/08/09/11/12/13 · AUT-23/24/25 · COOK-01/02 · APR-01…10 · DLG-03

**中等工程（需要框架/分帧/集合解析）**
AUT-14 近距按钮框架 · AUT-17/18/19 范围自动化框架 · AUT-26–32 自动丢补齐 · ESP-15/16 性能模型 · APR-05/06/07 · COOK-03/04/05

**大工程 / 需要先探索（XL，可能做不成）**
CARD-02 牌局数据实例 · AUT-15 斧头完整版 · AUT-16 浇水（先查崩溃） · COOK-06/07 烹饪回包/会话 · DLG-01/02 对话推进 · MISC-01 建造镜头 · UID-02 实例轮询

**平台阻断（不建议作为首批；已有替代或需完全换路）**
GEN-10 负荷上限 · FISH-04 秒钓 · DLG-01/02 PC 式空格注入 · MISC-02 零重力精确抑制

---

> 回复你勾选的编号即可（例如：`GEN-01 GEN-02 GEN-08 GEN-09 ESP-13 ESP-14`，或 `BASE-01~04 + AUT-23`），我会按你的选择出详细实施方案并开始改代码。
