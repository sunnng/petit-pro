# 3. 自动化页 · 采集 · 自动丢物 · 烹饪 · 钓鱼 · 对话

> 自动化是 PC 端最复杂的模块（`collect.hpp`/`collect_runtime.inl`/`pickup_runtime.inl`/`collection_assist_runtime.inl`/`collect_feedback.inl`/`auto_drop*`/`auto_cook*`/`fishing*`/`dialogue*`）。
> 核心原则：**只调用游戏自己的交互/网络/工具方法**，不伪造包、不伪造奖励；每次动作只算"已调用"，结果通过实体变化/回包/状态读回观察，不保证成功。

## 3.1 页面与两种模式

自动化页（`DrawCollectionPage`）卡片：

| 卡片 | 内容 |
| --- | --- |
| 自动化 | 总开关（两只模式共用一个开关，切换模式会同步状态）；模式下拉：`范围自动化` / `近距离互动`；作用范围滑块；操作间隔 0–3000ms（0=最快，范围模式每 tick 最多派发 4 个，否则 1 个）；提示「设为 0 使用最快采集速度」 |
| 自动化热键 | 显示左上角状态与热键开关（只控制 HUD 显示，热键仍有效）；绑定/清除热键（默认 F6）；提示"切换本页总开关，保留当前模式和项目" |
| 自动化项目 | 分组复选：植物 `Flower/Crop/Water`、动物 `Fish/Beach/Insect`、其他 `Material/Dew`；范围模式额外有「共用工具项目」`Tree`（树与矿共用）；贝壳/珊瑚/雪堆/土堆无独立筛选；各目标的提示（鱼需要空闲鱼竿且关闭钓鱼辅助；树需要镐斧或自动切工具；花先靠近确认；浇水需要浇水壶/自动切工具，批量最多 16 株/2.5m） |
| 自动化辅助 | 自动切换所需工具（仅范围模式）；体力耗尽自动食用（需先把食物放入快捷栏）；自动丢备用背包（开关、间隔 0.5–60s、热键）；状态（背包读取、体力、工具不可用提示） |
| 底部提示 | 钓鱼辅助开启时自动化暂停；否则"隐藏奶蛙辅助菜单后开始执行" |

**两种模式的差异**

| | 范围自动化（mode=0，`farPickupEnabled`） | 近距离互动（mode=1，`collection.enabled`） |
| --- | --- | --- |
| 半径 | 1–200m（`FarPickupInRange`，`AreaAutomationMaxRadius=200`） | 1–60m（`CollectInRange`，`NearbyAutomationMaxRadius=60`） |
| 目标 | 9 类全部（Flower/Crop/Dew/Material/Tree/Beach/Insect/Fish/Water） | 仅前 5 类（Flower/Crop/Dew/Material/Tree，`CollectNearKindCount=5`） |
| 移动 | 目标超出动作距离时自动传送靠近（斧头/花/水/掉落物） | 不移动；要求游戏 `CanInteractFrom` 已可交互 |
| 动作 | 直连网络/游戏攻击方法/按钮交互，可远距离 | `Interaction.SimulateButtonPress` 近身按钮，摇树用 `ShakeTreeCall` |
| 工具 | 可自动切换 | 只能手持对应工具/直接按钮 |
| 观察 | 独立 pending 队列（最多 128），扫描不阻塞 | 一次只做一个动作，按下→等 50ms→抬起→观察 5s |
| 默认掩码 | `areaMask = Material|Tree|Flower = 0x29`；`areaRadius=30` | `nearby.mask = 低5位全开 = 0x1F`；`nearby.radius=5` |
| 默认间隔 | 共享 `collection_interval=750ms` | 同左 |

**通用暂停/前置条件**（两种模式都检查，部分取最新值）

- `menuVisible`（自动化要求隐藏菜单）、`autoReelEnabled`（钓鱼辅助开启则暂停）、鼠标左键被按住（手动操作）、`assistPaused`（自动进食等待/体力为 0）、`AutoDropRelocating()`、`AutoCookBusy()`、正在按下/观察（`collectPress.Active() || pendingCollect.active`）。
- 范围模式还要求 `CollectBusy(player)==false`（未知也算 busy）、`NetHandler.PreCheck()==false`。
- `CollectForeground()` 目前**恒返回 true**（注释：采集是进程内托管调用，不需要前台焦点）；自动丢物/对话/飞行仍要求前台。

**物品/动作标签**

`CollectKind`（uint 位）：

| 位 | 枚举 | 页面名 | 说明 |
| --- | --- | --- | --- |
| 0 | Flower | 花朵 | 花/花丛，`pickflower` |
| 1 | Crop | 作物 | `harvest` / `harvest_king` |
| 2 | Dew | 露水 | `pick_dew` |
| 3 | Material | 资源与掉落物 | 自然材料/掉落物，`pick` |
| 4 | Tree | 砍树/挖矿（镐斧） | `cut` 或 `mine` |
| 5 | Beach | 赶海生物 | 钳子 |
| 6 | Insect | 昆虫 | 捕虫网 |
| 7 | Fish | 鱼类（实验性） | 空闲鱼竿 + 直接抓 |
| 8 | Water | 自动浇水（花苞） | 浇水壶 |

动作标签（`InteractionTags` 静态 `GameplayTag` 字段，`CollectTagField` 校验静态+类型，`CollectReadTags` 一次读取并校验两两不重复）：

```
interaction_avatar_tool_pickflower
interaction_avatar_tool_harvest
interaction_avatar_tool_harvest_king
interaction_avatar_tool_pick_dew
interaction_avatar_tool_pick
interaction_avatar_tool_shake
interaction_avatar_tool_cut
interaction_avatar_tool_mine
```

Slot 位映射：动作 0..5 → bit0..5；`CollectSlotBit(action) = 1<<(action<6?action:action+2)`，因此 `cut=bit8`、`mine=bit9`；互动 slot 读的是 `Interaction.HasSlot(entity, tag)`（树按 `CollectInspectAction` 只测 cut/mine，其他测 0..4 与 7）。

## 3.2 资源事实模型（`CollectInspect`，ESP 与采集共用）

### 3.2.1 绑定

| 类 | 成员 | 签名/说明 |
| --- | --- | --- |
| `Entities` | `GetCurrentSceneEntityManager` | 同 ESP |
| `EntityManager` | `DontUseThis_GetAllEntity` | 同 ESP |
| `EntityQueryExtension` | `GetRealPosition`, `IsPlayer`, `IsNpc`, `IsDropItem`, `HasTag` | `HasTag(Entity, GameplayTag)` 静态 bool |
| `Entity` | `IsValid`, `IsActive`, `ConfigId`（uint 属性）, `IsCreatedByServer`（可选，bool 属性） | `ConfigId` 用于 configHasTag 回退 |
| `QuickFarmingModule`（`miHoYo.HYG`） | `IsPickupBlacklisted(Entity)`、`IsHarvesting()`、`IsToolSwitching()` | 采集黑名单/忙碌状态 |
| `GameplayUtilities`（`miHoYo.HYG.Entities`） | `IsInFurnitureEditMode()` | 家具编辑模式 busy |
| `Interaction` | `GetCurrentInteractTag(Entity)`、`SimulateButtonPhase(Entity, tag, InteractionButtonPhase)`、`SimulateButtonPress(Entity, Entity, tag, Action<bool,int>, bool)`、`HasSlot(Entity, tag)`、`GetBestSlotByTag(Entity, Entity, tag)`、`CanInteractFrom(Entity, Vector3, Entity, tag)` | 按钮交互；`InteractionButtonPhase` 静态字面量 `Down`/`ShortUp`（实测 0/1）通过字段 flags&0x40 + `field_static_get_value` 读取 |
| `GameplayTag` | `IsValid` | 校验标签有效 |
| `NetHandler` | `instance`（静态属性）、`PreCheck()`（实例 bool，true=阻止发包） | 网络实例 |
| `NetHandleExtension` | `Request_PickUpEntityReq(NetHandler, ulong picker, bool isNpc, ulong target, Action<Proto.PickUpEntityRsp>)` | 拾取请求 |
| `CsUIUtil` | `GetFlowerInfoByGuid(ulong)` → `Proto.FlowerEntityInfo` | 花状态 |
| `Proto.FlowerEntityInfo` | `IsHarvested`（bool 属性） | 花是否已采 |
| `EntityTagTags` | 见下表 19 个静态字段 | 类型/资源标签 |
| `B153BE934122BE77`（混淆类） | `B0C1769E23BB48C5(uint configId, GameplayTag tag)` → bool | config 标签回退（树/生物用） |
| `Trees` | `GetFruitCount(Entity)`, `GetDropCount(Entity)` | 果实/剩余砍伐 |
| `ShakeTree` | `IsAllowShakeTree()`, `ShakeTreeCall(Entity player, Entity target)` | 摇树 |
| `Axe` | `AttackTreeToServer(Entity, Entity)`, `AttackMineToServer(Entity, Entity)` | 斧头攻击（自带请求+回调） |
| `InsectNet` | `GasSendCatchByNetReq(Entity player, Entity target)` | 捕虫 |
| `SeaHunting` | `SendSeaHuntingSucceededMsg(Entity player, Entity target)` | 赶海 |
| `Creature` | `IsBioBeachCatchable(Entity)`, `IsInOmniGallery()` | 赶海可抓/图鉴展示 |
| `Tool` | `GetCurrentHodingToolEntity(Entity)` → Entity（注意拼写 Hoding）, `GetCurrentHodingToolMakeGuid(Entity)` → ulong | 当前手持工具 |
| `Farming` | `GetPlantInfoOnCrop(Entity)` → `B0E4323EBDFFA5C0`（PlantInfo 值类型/类）, `CanCropBenefitFromWatering(Entity)` → bool, `CallWaterToTargets(Entity player, List<ulong> targets, ulong heldItemGuid)` | 花苞状态/浇水 |
| `B0E4323EBDFFA5C0` | 字段 `AA0255504229C733` 类型 `miHoYo.HYG.PlantType`（4 字节实例字段） | PlantType |
| `miHoYo.HYG.PlantType` | 静态枚举 `FlowerBud` | 花苞类型 |
| `CsPacketModuleUtil` | `GetItemGuidList(int BackPackType)` → `List<ulong>`、`GetItemsByBackPackType(Proto.BackPackType)`、`DropItem(...)`、`EatFood(...)` 等 | 背包/网络工具 |
| `Tool` | `GetCurrentHoldingItemGuid(Entity)`（注意与 `GetCurrentHodingToolEntity` 拼写不同） | 浇水手持物 GUID |

### 3.2.2 类型标签（`EntityTagTags`，19 个，顺序与代码一一对应）

```
furniture
specialitem
organism_plant_lowplant_flower
organism_plant_lowplant_flowerplant
organism_plant_crop
organism_plant_crop_growingcrop          // 当前生长状态（live tag）
organism_plant_crop_dyingcrop            // 当前枯萎状态（live tag）
sourcematerial
ingredients
organism_plant_lowplant_mushroom
organism_plant_lowplant_wildvegetable
sourcematerial_twig
organism_plant_lowplant_grass
organism_animal_landcreature_insect
organism_animal_fish
organism_animal_sealife_ctidalcreaturecategory
sourcematerial_fruit
ingredients_ingredients_vegetarian_ingredients_fruit
food_food_variety_food_variety_fruit
```

树身份标签：`EntityTagTags.organism_plant_tree`（单独由 `TreeEnsureTags` 读）。
生物工具/交互标签：`chandheldtool_handheldtool_tool_pliers`、`chandheldtool_handheldtool_tool_insectnet`、`chandheldtool_handheldtool_tool_fishingrod`、`chandheldtool_handheldtool_tool_axe`、`chandheldtool_handheldtool_tool_wateringpot`、`interaction_avatar_tool_catch_reachpliers`、`interaction_avatar_tool_catch_insectnet`、`organism_animal_sealife`。

### 3.2.3 `CollectFacts` 字段与判定

```cpp
struct CollectFacts {
  bool valid, active, player, npc, blacklisted, furniture, specialItem;
  bool flower, crop, immatureCrop, naturalMaterial, drop, fruit, farmingBlacklist;
  bool tree, shakeAllowed; int fruitCount; int dropCount; bool canMine;
  bool flowerStateKnown, flowerHarvested;
  FlowerWaterState water;
  bool beach, insect, fish, creatureCatchable;
  bool clientOnly;
};
```

读取顺序（任何一次 `TryInvoke*` 失败都令 `valid=false`，绝不把失败当"允许"）：

1. `IsValid`（`TryCollectEntityValid`：`IsValid && IsActive`；guid=0 视为 true 但后续会被跳过）。
2. `IsCreatedByServer`（可选绑定）：读到 false → `clientOnly=true` 直接排除（展示箱/水族箱里的客户端模型）；读不到不排除。
3. `CollectReadTags/TreeEnsureTags` + `Entity.ConfigId`。
4. **黑名单**：`QuickFarmingModule.IsPickupBlacklisted(entity)` → `farmingBlacklist`/`blacklisted`；`furniture`/`specialItem` 标签；`IsDropItem` → `drop`；树标签；`GetDropCount`；果实：`sourcematerial_fruit` / 水果食材 / 水果食物任一；动作 slot 0..4/7（树只读 cut/mine）。
5. `canMine = slot bit9`。
6. `flower = 标签 flower 或 flowerplant 或 slot bit0`。
7. `crop = cropTag || (!flower && (slots & 6))`（花可能同时暴露 pickflower+harvest，不能仅凭 harvest 当作物）。
8. **黑名单判定**：`farmingBlacklist && !FruitPickupOverride && !canMine && !(tree && cutSlot)`；其中 `FruitPickupOverride = valid && active && fruit && slot bit4 && !player && !npc && !furniture && !specialItem && !tree && !flower && !crop && !beach && !insect && !fish`（QuickFarming 的私有黑名单并非全局禁止，但只对"有正常拾取 slot 的散落果实"放行）。
9. 若 `furniture || specialItem || (blacklisted && !fruit && !canMine)` → 提前返回（无效/排除）。
10. `immatureCrop = crop && (live HasTag(growingcrop) || live HasTag(dyingcrop))`。
11. `naturalMaterial = fruit || sourcematerial || ingredients || mushroom || wildvegetable || twig || grass`。
12. 树：`fruitCount = Trees.GetFruitCount`；`shakeAllowed = TreeHasFruit(true,fruitCount) && TreeCanShake()`（`ShakeTree.IsAllowShakeTree()`）。
13. `flowerStateKnown/flowerHarvested`：仅当花且非树/作物/排除时，`CsUIUtil.GetFlowerInfoByGuid(guid)` → `FlowerEntityInfo.IsHarvested`。
14. 水状态：`InspectWaterFlower`（mask 打开 Water 且 `WaterFlowerIdentity`）→ `ReadFlowerWater`：
    - `GetFlowerInfoByGuid(guid)` 的 `IsWateredToday` + `IsHarvested`
    - `Farming.GetPlantInfoOnCrop(entity)` → PlantType == `FlowerBud` 或 harvested
    - `known=true; bud=type==FlowerBud||harvested`
    - `NeedsWater() = known&&bud&&!watered`；若需水且绑定可用：`CanCropBenefitFromWatering(entity)` → `benefit`；`CanWater()=NeedsWater()&&benefit`
    - 注意：`WaterFlowerIdentity` 允许 `blacklisted` 但排除 `clientOnly`；黑名单里的不可采花苞仍可能可浇水。

**自动化允许判定 `CollectAllowed(action, facts, mask)`**

```
无效/不活跃/玩家/NPC/黑名单/家具/特殊物品/客户端模型 → false
mask 不含该类 → false
Flower: f.flower
Crop:   f.crop && !f.immatureCrop
Dew:    true（专用 pick_dew）
Material: !f.canMine && (f.naturalMaterial || f.drop)
Tree:   f.tree && f.dropCount != 0   // -1（读失败）仍允许，游戏会自行拒绝
其他 → false
```

**近距动作选择 `CollectSelect`**：按 slot bit0..5 顺序找第一个 `CollectAllowed(CollectActionAt(i))`；`CollectActionAt = {Flower, Crop, Crop, Dew, Material, Tree}`。
**范围动作选择 `FarPickupKind`**（优先顺序）：

1. `WaterFlowerAllowed`（mask Water + 身份 + CanWater）→ `Water`
2. 生物（beach/insect/fish 任一）→ `FarCreatureKind`
3. 树/矿（`f.tree || f.canMine`）→ 仅当 `FarAxeAllowed` 时 `Tree`，否则 None（**矿石绝不回落到拾取**）
4. 未收获的花（`f.flowerStateKnown && !harvested && CollectAllowed(Flower)`）→ `Flower`
5. 作物（`!tree && !flower && CollectAllowed(Crop) && slots&6`）→ `Crop`
6. 露水（`!tree && !flower && !crop && CollectAllowed(Dew) && slots&(1<<3)`）→ `Dew`
7. 材料（`mask&Material && (!dropsOnly||drop) && FarPickupAllowed`）→ `Material`
8. 否则 None

`FarPickupAllowed = (f.drop || slot bit4) && !tree&&!canMine&&!flower&&!crop&&!beach&&!insect&&!fish && CollectAllowed(Material)`。
`dropsOnly` 用于"玩家丢弃物"的特殊分支（自动丢物期间跳过玩家丢下的物品）。

## 3.3 近距离互动模式（`CollectTick`）

### 3.3.1 扫描与候选

- 每 **50ms** 一次（`collectNext`），刷新实体列表每 **1500ms**（`RefreshCollect`，`DontUseThis_GetAllEntity`，最多 8192），本轮批量最多 **64** 个实体，预算 **3ms**。
- 跳过：guid 0 / 本地玩家 / 冷却未到（`CollectCooldown`：每 guid+serial 记录 until；全局 `next=now+min(interval,3000)`；`Attempt` 成功（accepted）5s、失败 3s；`Defer` 1s）/ 无效实体。
- 位置有效且 `distance <= settings.radius` → `CollectClassify`：
  - `CollectInspect`；排除/无效/玩家/NPC/客户端/黑名单/家具/特殊；
  - 树：若 `!TreeHasFruit(true,fruitCount) || !shakeAllowed` → `EmptyTree` 跳过（**近距摇树只对结果实的树**）；
  - `CollectSelect(facts, slots, mask)` 选动作；无匹配但全类别可匹配 → `Disabled`；否则按资源/动作缺失归类（仅用于诊断统计）。
- 候选保留 7s，同 guid 覆盖；排序按距离；取最近 **8** 个，逐个再次 `CollectClassify`（执行前重查身份/位置/动作/黑名单）。

### 3.3.2 执行与观察

1. 重新 `CollectClassify`；读玩家位置与目标位置；不在范围 → `Range` 跳过并 `Defer(1s)`。
2. `Interaction.GetPosition(player)` → interaction origin；`CanInteractFrom(player, origin, target, tag)` 必须 true，否则 `Reach`。
3. `Interaction.GetBestSlotByTag(player,target,tag)` 必须 >=0，否则 `Slot`。
4. 再检查一次最新 settings（enabled/mask/radius/菜单/钓鱼/鼠标）。
5. 读名称（`GetDisplayName`，用于日志/状态，拾取后实体可能消失）。
6. 树：重读 `fruitCount` 并确认 `TreeHasFruit && TreeCanShake`，否则移除。
7. **先占冷却**：`Attempt(guid,serial,now,interval,false)`（哪怕随后抛异常也不会连发）。
8. 派发（`DispatchCollection`）：
   - 树：`ShakeTree.shakeCall(player, target)`；`++shakeCalls`
   - 其他：设置 `collectPressTarget/tag`，`collectPress.Begin(now)`，调 `Interaction.SimulateButtonPress(player, target, tag, nullptr, false)`；`collectPress` 在后续心跳至少 **50ms** 后调 `SimulateButtonPhase(target, tag, phaseUp)` 释放（若目标已被拾取导致失败 → 清空序列，不重放）。
9. 成功后记录 `pendingCollect{active, entity, kind, config, fruit, issued, inputEpoch}`，状态 "Game action called; result unconfirmed"。
10. 观察（`CollectObservePending`，最长 **5s**）：
    - 实体失效/不活跃 → 世界变化；
    - `ConfigId` 变化 → 世界变化；
    - 树 `fruitCount` 下降 → 世界变化；
    - `collectionManualInputEpoch != inputEpoch` → 用户手动输入 → `Interrupted`（不归因于自动）；
    - 5s 仍无变化 → `Unconfirmed`（目标冷却 3s 后再试）。
    - 无论结果都 `collectCooldown.Attempt(..., accepted=true)` → 5s。
11. 同一 tick 最多一次按钮动作，然后必须等观察结束/释放完成。

### 3.3.3 释放保护

- `ClearCollect`/场景或玩家改变：如果 `collectPress.Active()`，先发 `SimulateButtonPhase(..., ShortUp)` 释放，再清状态。否则游戏的交互按钮会一直处于按下状态，阻塞后续所有采集。
- `CollectPressSequence::Finish(force)`：通过 `Due`（>=50ms 或 force）后释放；`force` = 未启用/未选目标/菜单打开/非前台/钓鱼辅助/自动丢物换位/自动烹饪忙碌；释放后不重放。

## 3.4 范围自动化（`FarPickupTick`）

### 3.4.1 初始化/会话

- 启用条件：`farPickupEnabled`（总开关+mode=0）；`collectApi.ready && pickupRequest` 不可用则自动关闭并提示。
- 每个场景/玩家/序列号变化都会 `StopFarPickup` 丢弃目标、清空斧头管线；`rangeCooldown` 在场景/玩家变化时清空。
- 每 tick 维护 `farRun`：`scene/player/serial/radius/mask/scanning/scan/generation/targets/pending`。

### 3.4.2 持续扫描（不阻塞派发）

- 触发重扫：`!generation || settingsChanged || (scan 已结束 && 距上次扫描>=250ms) || dropsDue（斧头砍击后 100–150ms 刷新掉落）`。
- `BeginRangeScan`：复制当前 `collectEntities`（1500ms 刷新的实体列表），`++generation`，`scanning=true`。
- `ScanRangeSlice`：每 tick 最多 **128** 个，预算 **2ms**；对每个实体：
  - 有效、非本地、不被自动丢物跳过、位置有效、在 `farRun.radius` 内、冷却就绪；
  - `CollectInspect`；`InspectRangeCreature`（分类生物）、`FarFlowerState`（读花收获状态）、`InspectWaterFlower`（读水状态）；
  - `FarPickupKind` 选动作；若 None 且 `autoCollectTools` 开 → `CreatureToolCandidate`（只做身份规划，不授权捕捉）；
  - None → 统计过滤原因（excluded/emptyTrees/emptyFlowers/noSlot/unsupported），最多 8 条详细日志；
  - 加入 `farRun.targets[guid]`（记录 kind/drop/distance/position/seen=generation）；guid 已存在但 serial 不同 → 计新目标。
- 扫完后清掉 `seen != generation` 的目标；`scanning=false`，记录 `scanFinished`。

### 3.4.3 队列排序（`RangeWorkBefore` / `rank`）

优先级从高到低：
1. **drop**：`item.drop && !plantFocused && (!focused || (!axeSettleUntil && distance<=3))` —— 先清附近掉落物（给下一次砍伐/挖矿腾空间）；
2. **focus**：当前植物 focus（水/花）或斧头 focus（2.5s 内）；
3. **未尝试过**优先于已尝试（防被反复失败的目标饿死）；
4. **kinds 优先级**：`Material && drop → 0`，`Tree → 2`，其他 → 1；
5. 距离近优先。

启用自动切工具时：`(t.kind==assistHeld) == (assistToolBatch<8)` 作为工具优先级：手持同类且批次<8 → 1，否则 3（避免频繁切工具）。

### 3.4.4 派发（每 tick 最多 1 个，interval=0 时最多 4 个）

每轮预算 2ms，最多检查 32 个目标；跳过：

- 树且斧头管线未就绪（`RangeAxePipeline.Ready`）；
- 自动切工具开、可切换类且 `(pending!=None && pending!=kind)` 或 `(kind!=held && Cooling(kind))`；
- 目标已不在冷却/缓存；
- 派发前再次 `CollectInspect`（刷新 creature/flower/water 状态）并重新 `FarPickupKind`；**动作必须与扫描时一致**，否则跳过并冷却；
- 自动切工具：若可切换类，`EnsureAssistTool`；切完必须再次 `CollectInspect` 且 `FarPickupKind` 仍相同，才允许捕捉；
- 花/水：`PreparePlantPosition`（见 3.4.6）；
- 树：必须手持斧类工具且斧头回包观察可用（`axeReplies[].ready`），`PrepareAxePosition`（见 3.4.5）；
- 生物：`ReadCreatureTool` 必须手持对应工具且（鱼）鱼竿 Idle；
- `NetHandler.instance` + `PreCheck()` false；
- 进入动作前最终检查（enabled/menu/fishing/foreground/mask/press 未激活）。

### 3.4.5 各类型派发路由

| kind | 调用 | 说明 |
| --- | --- | --- |
| Material（非掉落物/普通材料） | `NetHandleExtension.Request_PickUpEntityReq(handler, pickerGuid, isNpc=false, targetGuid, nullptr)` | 需要 `NetHandler.instance`；不需要 UI 可达门；给 `pickerGuid` 传本地玩家 guid |
| Material（玩家丢弃物/散落果实的 dropInteraction） | `Interaction.SimulateButtonPress(player,target,pickTag=actions[4],null,false)` + 50ms 后 `SimulateButtonPhase(ShortUp)` | `CanUseDropInteraction` = `GetPosition(player)` 有效 + `CanInteractFrom` + `GetBestSlotByTag>=0`；走游戏正常拾取能力（含分组/回调），不是裸网络请求 |
| 远距离掉落物（`looseDrop && distance>3 && teleport`） | 先 `Locomotion.TryResolveAndSetPosition(player, target+0.8x)`（同一 tick 内）再拾取 | 每 GUID 最多 5s 一次；服务端常拒绝超距拾取；被拒 → 1.5s 冷却 |
| Flower | `NetHandleExtension.Request_PlayAttackReq(handler, picker, tool=0, target, operation=12, index=0, enabled=true, npc=false, null)` | `MakeFlowerPickArgs`；要求 `FlowerEntityInfo` 已知且未收获；PC 注释：与 `SendPickSubEntityReqTaskNode` 的 operation 12 一致；**游戏效果未验证** |
| Crop | `Interaction.SimulateButtonPress` tag=`actions[1]`（harvest）或 `actions[2]`（harvest_king，优先 slot bit1 否则 bit2）+ 释放 | 走游戏自身收获；不使用 `Farming.CallHarvestToTarget`（null 回包会崩） |
| Dew | 同上，tag=`actions[3]`（pick_dew） | 专用 pick_dew |
| Tree / Ore | `Axe.AttackTreeToServer(player,target)` / `Axe.AttackMineToServer(player,target)` | 游戏自带请求+回调；斧头位置/朝向先准备好（见下）；砍击后 150ms 刷新掉落 |
| Beach | `SeaHunting.SendSeaHuntingSucceededMsg(player,target)` | 需手持钳子（tag pliers）且 `Creature.IsBioBeachCatchable=true`；不要求普通 slot |
| Insect | `InsectNet.GasSendCatchByNetReq(player,target)` | 需手持捕虫网（tag insectnet）+ `HasSlot(target, insectnet tag)` |
| Fish | `Request_PlayAttackReq(handler, picker, toolMake, target, operation=Attack_Type 1, index=0, enabled=false, npc=false, null)` | 需手持鱼竿且鱼竿 Idle；PC 注释：`RealGetFish` 的请求载荷（`MakeRangeFishArgs`），不改鱼竿状态、不伪造回包 |
| Water | `Farming.CallWaterToTargets(player, List<ulong>, heldItemGuid)` | 批量最多 16 株、每株 2.5m 内；需手持浇水壶（tag wateringpot）且 `Tool.GetCurrentHoldingItemGuid` 非 0；List 构造见下 |

**斧头位置/朝向准备（`PrepareAxePosition`）**

- 目标 tag：`cut`（树）/`mine`（矿）。
- 当前 slot：已知 focus 用缓存 slot，否则 `Interaction.GetBestSlotByTag`。
- `GetPosition(player)`（交互原点）、`GetRealPosition(player/target)`；`distance`。
- `Interaction.CanInteractAtPositionAutoForward(player, origin, target, tag, slot)` 校验当前位置能否出手；`AxeReachReady(distance, allowed) = allowed && 0<=distance<=3`。
- 不在 3m 内或无法站定：`SearchSlotsByTag(player,target,tag,planning=true)` → `List<InteractInfo>`，校验 `InteractInfo.SlotId`（实例偏移 16，Int32）与 `Score`（偏移 20，float），按 Score 升序，最多 16 个候选：
  - `Interaction.GetBestInteractionPosition(player,target,tag,slot)` → anchor；`GetBestInteractionRadius(...)` → nativeRadius；
  - 候选落点 = anchor + `AxeStandOffsets(dx,dz,radius)`：nativeRadius（0.75..2.5 之间才用）+ {1.25,1.75,2.25} 半径 × 8 个方向（0°, ±45°, ±90°, ±135°, 180°），共最多 33 次检查；
  - 每个落点：距离目标 <=3m、`AxeFacingRotation` 有效、`CanInteractAtPositionAutoForward(player, destination, target, tag, slot)` 允许、`TryResolveAndSetPosition` accepted；
  - 成功：记录 `axeFocus=target guid, serial, slot, axeSettleUntil=now+250, axeFocusUntil=now+2500, axeInputEpoch`，调 `CsUIUtil.SetEntityRotationByGuid(guid,qx,qy,qz,qw)`（四元数由 `atan2(dx,dz)/2` 生成，前倾角 0），等位置/姿态同步。
- 已在范围内：`EntityQueryExtension.TryGetForward(entity, out Vector3)` 读朝向，`AxeFacingAligned(dx,dz,forward) = dot >= 0.98480775`（10°）；不对 → `FaceAxeTarget` 转身并返回 Waiting；已放置但仍不对 → `post-move-facing` 拒绝。
- 出刀前必须：`RangeAxePipeline.Begin({playerGuid,targetGuid,playerSerial,targetSerial,mine}, now)` 成功；`rangeNextAction = now + max(interval,600)`；目标冷却 `Reserve(200ms 成功/30s 拒绝/10s 超时)`；**不做 pendingCollect 观察**，改由回包管线 `AdvanceAxePipeline`：
  - 回调 hook `<AttackTreeToServer>b__0` / `<AttackMineToServer>b__0`（闭包类 `<>c__DisplayClass5_0`/`<>c__DisplayClass6_0`，字段 `owner`/`target` 为 Entity，`Proto.MapPlayAttackRsp.retcode_` int）把 retcode 匹配回请求（同 owner/target/serial/mine，2s 内有效）；
  - 成功 retcode==0；连续 3 次失败 → 30s 全局暂停，否则 1s；成功后 focus 2.5s、刷新掉落。
  - 没有回包 → 10s 冷却；`Take` 在已回包或等待满 2s 超时后取走结果。

**浇水批量（`NativeWaterFlowers`）**

1. 读手持浇水壶：`Tool.GetCurrentHodingToolEntity` + tag wateringpot + make guid；`Tool.GetCurrentHoldingItemGuid(player)` → `itemGuid`（必须非 0，且和下发前一致）。
2. `CsPacketModuleUtil.GetItemGuidList(Normal BackPackType=1)` 拿一个 `List<ulong>` 原型。
3. `list.GetRange(0,0)` 复制出**私有**列表（不能直接用游戏背包的临时列表），校验 `list != prototype && objectClass(list)==cls`；逐个 `Add(targetGuid)`。
4. `Farming.CallWaterToTargets(player, list, itemGuid)`；成功后为批内每个目标 `Reserve(30s)` 并加入 `pending`（观察 `IsWateredToday`），无论调用是否抛异常都观察（可能已发出）。
5. `AddNearbyWaterTargets` 收集当前玩家 2.5m 内、`WaterBatch::Limit=16`、未在 pending 的其他可浇水目标（最多 128 个候选）。

**花/水/掉落物靠近（`PreparePlantPosition`）**

- 花和水都要求 `PlantInReach(distance) = distance<=2.5m`；不在 2.5m：
  - 已 focus 过此目标或 teleport 不可用 → 放弃；
  - 以目标为圆心、沿玩家→目标方向旋转 8 个方向、半径 1.5m 的落点，逐个 `TryResolveAndSetPosition`；成功则 `FaceAxeTarget`、记录 `plantFocus/plantSettleUntil=now+250/plantInputEpoch`，返回 Waiting；
  - 全失败 → Rejected（`5s` 目标冷却）。
- 已在 2.5m：读 `TryGetForward`，若不在 10° 内 → 转身并 Waiting；否则 Ready。
- 花在派发前还要再次 `FarFlowerState` 确认未收获且 `PlantInReach`；水要确认手持物 GUID 未变、`ReadFlowerWater().CanWater()`。

**观察（`ObserveRangeTargets`）**

- 每 tick 最多 32 个，预算 1ms；`pending` 最多 128（超限丢弃最旧并记 unconfirmed）。
- 变化条件：
  - 实体失效/不活跃/ConfigId 变化 → changed；
  - Water：`ReadFlowerWater.watered` 为真 → changed；超时 `5000ms` 仍未确认 → 冷却 30s；
  - Flower：`FarFlowerState.flowerHarvested` 为真 → changed；
  - 其他：超时 `1500ms` 未变 → unconfirmed；Tree/Water 用 `5000ms`。
- 日志 `[PICKUP-RESULT]` 明确 `cause UNKNOWN / inventory UNVERIFIED`；不宣称成功。

### 3.4.6 冷却、busy 与暂停

- `RangePickupCooldown`：
  - `Ready(guid,serial,now,distance)`：新 guid/serial 立即 ready；未到 `until` 时，如果该条目是 `approach`（移动类）且距上次已 >=500ms、当前距离比记录距离改善 `>= max(1m, 25%)`，允许提前重试（"在靠近途中持续允许"）。
  - `Reserve(guid,serial,now,delay=2000,distance,approach)`：先登记再调用；清理 60s 以上条目。
- `CollectBusy(player)`：
  - `Interaction.GetCurrentInteractTag(player)` 读取失败 → busy；
  - `GameplayTag.IsValid` 读取失败 → busy；
  - tag 有效：同一 tag 持续 >5s 视为陈旧忽略（场景切换可能卡住），否则 busy；
  - `QuickFarmingModule.IsHarvesting` / `IsToolSwitching` / `GameplayUtilities.IsInFurnitureEditMode` → busy；
  - 未知一律 busy。范围模式 busy 持续 8s 会 fail-open 忽略 2s；按下序列超过 3s 会强制释放。
- 范围模式 **不做** `CanInteractFrom` 远端可达检查（这是"范围"与"近距"的核心差别）；但走按钮交互的 Crop/Dew/掉落物仍会做 `CanUseDropInteraction`/近距位置准备。

### 3.4.7 故障处理

- 所有 `UpdateCollect` 由 SEH 包裹；出现访问异常 → `RecordCollectFault`（30s 窗口计数），2s 后重试；30s 内累计 10 次 → `CollectPersistentDisable`：关闭 `autoCollectTools/autoEatFood/farPickup/collection`，标记 `available=false`（用户再次打开采集时清除持久故障状态，可重试）。
- 单个 `TryInvoke*` 失败多按"跳过/冷却"处理，不把失败当成空/允许。

## 3.5 自动切换工具与自动进食（`collection_assist_runtime.inl`）

### 3.5.1 自动切换工具

| 项 | 内容 |
| --- | --- |
| 开关 | `switch_tools`（仅范围模式 UI 可用；使用背包中已有工具） |
| 适用 | Beach/Insect/Fish/Tree/Water（斧头、钳子、网、鱼竿、浇水壶） |
| UI 状态 | `toolStatus` + 「部分辅助暂不可用」提示 |

**绑定**

- `Avatar.IsControlDisabled()` / `Avatar.IsButtonCtrlDisabled()`（静态 bool）——两者都为 false 才允许操作（游戏 UI/演出期间禁止）。
- `CsPacketModuleUtil.GetItemCfgIdsByTag(uint tag)` → `List<uint>`：按工具 tag 找已拥有配置 id。
- `Tool.GetFirstToolMakeIdByConfigId(ulong playerGuid, uint configId)` → ulong：玩家背包里该配置的 MakeGUID。
- `Tool.EquipToolByMakeGuid(ulong playerGuid, ulong makeGuid)` → void：装备。

**流程 `EnsureAssistTool`**

1. 开关开、绑定可用、kind 可切换、creature tags 就绪。
2. `ReadAssistHeld`：`GetCurrentHodingToolEntity` → 无工具视为 None；有效实体读 ConfigId，遍历 Beach/Insect/Fish/Tree/Water 的 tag 判断手持类型；匹配多个 → 失败；`GetCurrentHodingToolMakeGuid` 必须非 0。
3. 鱼竿忙（`AssistRodIdle` 失败）不做任何切换。
4. 已手持同类且 make 非 0 → true。
5. `CollectionToolSwitch`：每类有 5s 失败/切换后退；同一时间只允许一个 pending；`Begin(kind,make,now)`；装备后 `Observe(held,make,busy,now)` 在 3s 内观察到手持匹配才清除 pending；否则超时。
6. `CollectBusy` 或 `AssistControlsAllowed` 失败 → 不操作。
7. `FindOwnedAssistTool`：按工具 tag 拿配置列表；每类有轮转游标，每 tick 最多扫 64 个（大皮肤池分页）；`configHasTag` 校验后 `GetFirstToolMakeIdByConfigId`；找到 make 即返回。
8. 再校验一次上下文（开关/范围/菜单/钓鱼/前台/鼠标/玩家 guid+serial/未 busy/控制未被禁）。
9. `EquipToolByMakeGuid`；本次 tick **绝不**在同 tick 捕捉；日志 `[AUTO-TOOL] kind=... config=... make=... call=...; actual held item must confirm`。
10. 工具批次：手持类型变化时 `assistToolBatch=0`；每次生物/水成功后 `++`；前 8 次优先当前手持类，减少来回切换。

### 3.5.2 自动进食

| 项 | 内容 |
| --- | --- |
| 开关 | `eatFood`（"体力耗尽时自动食用"；需先在游戏食物快捷栏放食物） |
| 状态 | 当前体力 `stamina`、食物 slot/config/count、`eatAttempts`、`eatStatus` |

**绑定**

- `Cook.TryGetStamina(out uint)`（静态 bool）
- `Cook.CanUseItem()`（静态 bool）
- `CsCookModuleUtil.GetAllFoodQuickBarSlotData()` → `Dictionary<uint, ulong>`
- `CsCookModuleUtil.TryGetFoodQuickBarSlotGuid(uint slot, out ulong guid)`
- `CsPacketModuleUtil.GetItemByGUIDForLua(ulong)` → `Proto.Item`
- `CsPacketModuleUtil.EatFood(Proto.Item)`（静态 void）
- `Proto.Item` 属性：`GUID`、`MakeGUID`、`ConFigID`、`Count`

**流程（`UpdateCollectionAssist`）**

1. 每 tick（范围/近距都会调用，50ms）更新 `toolAvailable/eatAvailable`、读取玩家/场景；玩家/场景变化重置切换器和进食状态。
2. 读当前手持工具；`busy=CollectBusy`；`controlsAllowed`；`pending` 工具切换状态。
3. 自动进食仅在 `autoEatFood && assistApi.food`：
   - 读体力 `staminaKnown/stamina`；读前台/鼠标/手动 Z/Ctrl/Alt/Shift 修饰键状态。
   - 阻断条件（显示在状态里）：读不到体力 / 体力 >0 / 菜单打开 / 非前台 / 鼠标按住（含 `fishingMouseHeld`）或 Z/修饰键 / 控制禁用 / 手持未知 / 鱼竿非 Idle / busy / 正在按键/观察 / 正在切工具 / `CanUseItem()` 失败。
   - `AutoEatCycle::Step`：只有体力为 0 且 allowed 时才发起；最多 **3 次**；每次后 `retryAt=now+4000`；体力连续 >0 500ms 才重置 attempts；不把 `EatFood` 返回当消耗成功。
   - 食物选择：最多每 500ms 扫一次快捷栏字典（`get_Count`/`GetEnumerator`/`MoveNext`/`get_Current`，手动解析 `Key` 与 `Proto.GuidCountPair` 类值），逐个 `TryGetFoodQuickBarSlotGuid` + `GetItemByGUIDForLua`，校验 GUID/Make/Config/Count 非 0；选中第一个有库存的槽。
   - 调用前再次验证上下文（开关/菜单/前台/鼠标/Z/修饰键/玩家/场景/busy/控制/手持/鱼竿 Idle/无按键/无工具切换/CanUseItem/体力仍 0）、再解析一次同一槽并核对 GUID/Make/Config；`EatFood(item)`（**传引用对象本身，不是 `&item`**）；记录 `pauseUntil=now+1500`、`eatCalls++`；日志 `consumption UNCONFIRMED`。
   - 后台观察：体力 0→正值且此前 attempts>0 → 记录 `source manual/automatic UNKNOWN`。
   - `assistPaused = !controlsAllowed || (staminaKnown && stamina==0) || now<pauseUntil`：这会让采集暂停（见 `assistPaused`）。
4. 当自动工具/自动进食都关闭时清空状态并直接返回。

## 3.6 自动丢备用背包（`auto_drop_runtime.inl` + `auto_drop.hpp`）

### 3.6.1 UI 与持久化

- 自动化页辅助卡片：开关「联机自动丢下备用背包」；间隔滑块 **0.5–60.0s**（写入 `auto_drop_interval_ms`）；自动丢下热键（绑定/清除）；状态文本（读取中、等待背包更新、换位、被拒绝原因、最近背包统计）。
- 开关本身**不持久化**（`autoDropEnabled` 进程内、每次启动关）；间隔/热键持久化。
- 说明：按每组数量从多到少丢整组；跳过锁定/装备中；首次丢下前也等一个间隔，让采集物积累；空间不足自动短距离换位后继续；开启时自动采集跳过玩家丢下的物品。

### 3.6.2 绑定

| 类 | 成员 |
| --- | --- |
| `Player`（按 `IsInMultiplayerMode` 锚点） | `IsInMultiplayerMode()` 静态 bool |
| `CsPacketModuleUtil` | `GeTemporaryBagItems()` → `HYGProtoTool.ProtoList<Proto.Item>`；`GetItemsByBackPackType(Proto.BackPackType)` → `List<Proto.Item>`；`DropItem(Proto.Item, uint entityType, uint count, out PlaceFailureReason)` → bool |
| `Pick`（按 `IsEntityDroppedByPlayer` 锚点） | `IsEntityDroppedByPlayer(ulong guid)` 静态 bool |
| `Proto.Item` | `GUID`/`Count`/`ConFigID`/`IsTakeOn` 属性；`isLock` 字段（bool，直接读偏移）；`isLock || IsTakeOn` 视为锁定 |
| `Proto.BackPackType` | 枚举 `Temporary`、`Momentary`（值不硬编码，读枚举） |
| `BEntityCfg` | `GetLootConfig(uint config)` → `BEntityCfg`（值类型，`unbox` 后作为 `this` 调 `type`），`type` uint 属性、`__invalid` bool 属性 |
| `PlaceFailureReason` | 枚举 `None`、`FailToFindAnyValidPlacementPoints`、`OverlapWithAvatar`、`OverlapWithOtherGridEntity`（可换位重试的原因） |

- 懒初始化：首次启用且玩家就绪、菜单隐藏、前台时 `InitAutoDrop`；任一必填绑定/枚举缺失 → 停止并提示。
- `dropApi` 还会读 `GeTemporaryBagItems`、`Temporary`、`Momentary` 三个来源，并去重。

### 3.6.3 流程（`AutoDropTick`，500ms 周期）

1. 关闭 → 清 pending/换位/间隔；自动烹饪忙碌 → 暂停。
2. 玩家未就绪 → 清 `dropHeartbeat`。
3. 非联机：若之前在联机则 Stop；否则"等待联机"。
4. 读当前场景管理器；玩家/场景变化 → Stop（"世界/角色变化"）。
5. 菜单可见 / 非前台 / `!AssistControlsAllowed` → 暂停状态。
6. 若 `dropRelocation.active` → `AutoDropMove`：
   - `Arrived`：水平距离 <=0.75m 且 |dy|<=2m → 恢复（`dropNext=now+500`）；
   - 等待 750ms 后开始候选：最多 16 个，8 方向 2.5m（前 8）与 4m（后 8），间隔 500ms；
   - 3s 内未到 → 放弃本次移动，500ms 后再试；
   - `TryResolveAndSetPosition` accepted → `Sent`，等到达；调用异常 → Stop。
7. 读备用背包（`ReadTemporaryDropBag`）：
   - 三个来源逐个读（`GeTemporaryBagItems` 原型 + 两个背包类型），每个来源读完后校验 `Count` 未变（防换列表/共享 scratch list）；
   - 每项读 GUID/Count/ConfigId/IsTakeOn/isLock；GUID 重复必须 config/count/locked 完全一致，否则失败；
   - 返回全部 stack（含 locked）。
8. `DropPending.Observe`：
   - 若 pending：GUID 消失，或 config 相同且 count 减少 → `Changed`；否则 5s 内继续等待（`WaitingDelayed`，**不重发**，背包更新可能延迟）；超过 5s 继续等（不会自己停）。
9. 排序 `SortedDropStacks`：过滤 `guid/config/count` 非 0 且非 locked，按 `count` 降序、guid 升序。
10. 统计断点：`inventory` 文本（总组数/可丢/锁定/零数量/无效 id），每 10s 日志。
11. 空 → 清换位/间隔，显示原因。
12. 间隔 `DropInterval`：首次调用 `Ready` 只 arm 并返回 false（等满一个间隔再丢）；之后按 `now-since >= clamp(interval)`；显示剩余秒数。
13. 取第一组，重新读来源列表 + item，确认 guid/config/count 未变、未 locked。
14. 通过 `BEntityCfg.GetLootConfig(config)` 取 `type`（`__invalid` 必须 false、type 非 0）；没有有效掉落配置 → Stop（不猜 type）。
15. `DropItem(item, &entityType, &count, &reason)`：
    - 调用前 `dropInterval.Sent` + `dropPending.Begin`（即使失败也不重放）；
    - `called=false` → Stop；
    - `accepted=false`：清 pending；若 reason 属于可换位原因 → `dropRelocation.Begin(currentPos)`；否则 Stop；
    - accepted=true → 等待背包变化。
16. 自动采集跳过玩家丢下物：`SkipAutoDropPickup(guid)`：
    - 自动丢物开启但 `dropHeartbeat` 超过 1s（尚未采样）→ **true（先不捡）**；
    - 非联机 → false；
    - 联机 → `Pick.IsEntityDroppedByPlayer(guid)` 为 true 或读取失败 → true（跳过）。
17. 与烹饪互斥：`AutoCookBusy()` 时暂停丢下/采集。

### 3.6.4 安卓现状

`src/native/wrapper.c` 已有 `do_autodrop()`（`Temporary/Momentary` + `DropItem` + loot type unbox），在 `nativePump` 里由 `g_auto_on` 每 180 次调用一次（约 3s），**没有独立 UI/开关/间隔/换位/回包等待**；移动端功能列表未暴露该功能。移植建议见 05。

## 3.7 自动烹饪（`auto_cook_runtime.inl` + `auto_cook.hpp`）

### 3.7.1 UI

- 杂项页「自动烹饪」卡片：
  - 「刷新已解锁菜谱」按钮（打开游戏烹饪界面后点；选择菜品与数量，自动配料及匹配烹饪方式）；
  - 菜谱下拉（已解锁菜谱，`CookOption{id,name}`）、目标数量（份，1–9999）、「自动烹饪至目标数量」开关（未就绪/未选菜谱/有 pending 时禁用）；
  - 进度 `已完成 N / 目标 M`、`status`、`catalogStatus`、说明（隐藏菜单后执行；确认结果和库存更新后继续；动画与结果界面正常显示；未收到回包时继续等待不重复提交；达到目标或原料不足停止）。
- 配置：`cook_recipe / cook_target / cook_ware / cook_ingredient_1 / cook_ingredient_2`（后三个在自动选料后基本不用，保留兼容）。

### 3.7.2 绑定

| 类 | 成员 |
| --- | --- |
| `CsCookModuleUtil` | `GetAllLearnedCookRecipe()` → `List<Proto.CookRecipe>`；`GetCookRecipeDataById(uint)` → `Proto.CookRecipe`；`GetCookwareCfgIdByRecipeId(uint)` → uint；`GetCurInteractingCookwareGuid()` → ulong |
| `Proto.CookRecipe` | `Id`(uint)、`IsLearned`(bool)、`Cfg`(`BCookRecipeCfg`) 属性 |
| `BCookRecipeCfg`（值类型） | `cookrecipename`(string)、`IngredientInfosReadOnly`（IReadOnlyList/List/IList/IEnumerable<IngredientInfo>，按顺序尝试） |
| `IngredientInfo` | 字段 `minSize`(uint, 实例偏移)、`isCondiment`(bool)；`isCondiment` 跳过，其余每个槽位需要 `max(1,minSize)` 份 |
| `CsPacketModuleUtil` | `GetItemByGUID(ulong)` → `Proto.Item`；`CheckIngredientCompatibility(Proto.Item, IngredientInfo)` → bool；`GetItemsByBackPackType(Normal/Biota)`；`GetItemLockStateByBagShowType(Proto.Item, BagShowType.Cooking)` → bool；`GetItemGuidList(int)` → `List<ulong>` |
| `Proto.Item` | `GUID/Count/ConFigID/IsTakeOn` |
| `Cook` | `GetCookwareConfigId(ulong stoveGuid)` → uint；`StartCookFood(ulong player, ulong stove, List<ulong> guids, uint recipeId, bool freeMode=false)`；`StopCooking()`；`GetCookTableEntity()` → Entity |
| `Entities` | `GetCurrentSceneEntityManager()`；`GetEntity(ulong)` → Entity（校验灶台实体） |
| `CsCookManagerUtil` | `IsCookingSessionActive` 静态 bool 属性 |
| `NetHandleExtension` | `Request_CookwareSwitchReq(NetHandler, ulong stoveGuid, uint wareConfigId, Action<Proto.CookwareSwitchRsp>)` → bool |
| `NetHandler` | `instance` 静态属性；`PreCheck()` 实例 bool（true=阻止发送）；`CheckRectCode(uint, IMessage)`（**Hook** 读回包）；`PackAndSend(IProtoMessage, bool, uint)`（**Hook** 读发送） |
| `Proto.CookFinishReq` | `NormalGuidCountList`(RepeatedField<GuidCountPair{Guid,Count}>), `StoveGuid`, `RecipeId`, `IsFreeMode` |
| `Proto.CookFinishRsp` | `Req`, `Retcode`(int), `ResultFood`(RewardItemData{Count}), `ExtraInfo`(CookExtraInfo{ItemGuid}) |
| `EventCenter`（`miHoYo.HYG`） | `Broadcast(int)`、`ExistListener(int)`；`EventID.LuaCloseCookStartPage`（int）用于关闭烹饪页 |

### 3.7.3 配料分配算法

- `ReadCookBag`：读 `Normal` + `Biota` 两个背包；每项读 GUID/ConfigId/Count/IsTakeOn，并用 `GetItemLockStateByBagShowType(item, Cooking)` 判断锁定；`locked || equipped` 不得使用；`MergeCookStack` 防同一 GUID 跨来源重复（config/count/locked 必须一致）。
- `GetItemGuidList` 的原型只用于拿 `List<ulong>` 的类和方法；`GetRange(0,0)` 生成一个**私有**列表，再 `Add(guid)`（不可复用游戏临时列表）。
- `PrepareCookRecipe(recipeId, bag, out ware, out uses)`：
  1. `GetCookRecipeDataById` → 校验 `IsLearned`；取 `Cfg`（值类型必须 `unbox`）。
  2. `GetCookwareCfgIdByRecipeId(recipeId)` → 所需 ware（非 0）。
  3. `IngredientInfosReadOnly` → `List<IngredientInfo>`：
     - 每个 `isCondiment` 跳过；
     - `slots` 中追加 `max(1,minSize)` 个相同候选列表（候选 = 所有 `CheckIngredientCompatibility(item, info)==true` 的背包 stack 下标）；总槽位 <=32，单槽最小数量 <=32。
  4. `AllocateCookRecipe(bag, slots)`：二分图匹配/增广路（每个 stack 按未锁定数量 `min(count, slots.size())` 展开成多个单位；逐个槽位找可用单位并允许重排），返回 `CookUse{guid,count,before}`；不足则空。
  5. `ExpandCookUses`：把 `CookUse.count` 展开为 GUID 列表（每个最多 32 个，总数 <=32）。
- `CookProgress`：
  - `Begin(now, stove, uses)`：无 pending、target>0、completed<target、stove/uses 有效；
  - `Accept(table, uses, item, count)`：stove 匹配、uses 集合完全一致（`CookUsesMatch`）、item/count 有效、count<=9999、item 未出现过（`seenRewards`）；记录 reward；
  - `Confirm(bag)`：reward>0 且 `CookIngredientsConsumed(uses,bag)`（每个 stack 当前数量 <= before-count）→ `completed += reward`、清 pending；**库存确认与 native 会话结束是两个独立里程碑**。
  - 日志 `[AUTO-COOK] confirmed N/M`。

### 3.7.4 运行流程（`AutoCookTick`，约 150ms 节拍 + 每 500ms 兜底）

1. 每 2s 或用户刷新时：`RefreshCookCatalog` 读所有已学菜谱（去重、按名字排序）→ `view.recipes`，`catalogStatus`。
2. 无 enabled/refresh/pending/停止中 → 直接返回。
3. 玩家未就绪/读场景失败 → 停止/等待。
4. 首次启用时懒 `InitAutoCook`（失败会 Stop）。
5. 场景/玩家变化 → 停止并清空进度。
6. **结束状态机（`UpdateCookEnd`）优先于一切**：
   - `CookSessionEnd.Next(pending, sessionKnown, sessionActive)`：
     - 无 pending 时，若 session 未知 → WaitForSession；若 session 不活跃 → 若已请求关闭 → Complete，否则 → RequestClose（先校验 `GetCurInteractingCookwareGuid` 仍等于本次 stove；广播 `LuaCloseCookStartPage` 前先 `ExistListener`，无监听则不广播；广播前 `closeRequested=true` 防重入）；
     - session 活跃 → 若已请求 Finish → WaitForSession，否则 → RequestFinish（校验 `Cook.GetCookTableEntity()` 的 guid 等于本次 stove，`StopCooking()` 前 `requested=true`）。
   - 状态都写入 `CookStatus` 文本与日志；超过 15s 再打印一次诊断。
7. 读背包 → 读已学菜谱（缓存 2s）→ 处理回包/发包：
   - 从 hook 队列取 `cookReplies/cookDispatches`；只接受 recipe/stove/uses 完全匹配当前 pending 的回包；
   - 任一匹配回包 `code != 0` → 清 pending、`StopAutoCook("游戏拒绝烹饪 / 错误码")`；
   - code==0 → `CookProgress.Accept(...)`；
   - 收到 `PackAndSend` 匹配 pending 的请求 → `cookRequestObserved=true`（显示"游戏已进入发送流程，等待烹饪结果"）；
   - `Confirm` → completed、150ms 后再开始下一份。
8. 没有 pending 时：
   - 目标完成 → `StopAutoCook("已达到目标数量")` + 结束状态机；
   - 等待 150ms 节拍；
   - 读当前交互厨具 `GetCurInteractingCookwareGuid` + `Entities.GetEntity` 校验实体有效；`GetCookTableEntity` 也作为回退（若 module guid 为 0 且 table 有效）；`ResolveCookStove`：module 有值但无效 → 0（不替换），否则 table；
   - `IsCookingSessionActive` 读取（可能失败）；有效 stove 为空 → "请重新进入烹饪界面"；
   - `cookStove` 已记录且变化 → 停止；
   - 读灶台位置（`EntityQueryExtension.GetPosition`），玩家距灶台 `<=5m`（3D 距离平方<=25）否则提示"请靠近灶台"；
   - 选中菜谱必须在 `view.recipes` 中；`GetCookwareConfigId(stove)` 读当前厨具；若为 0 → 等待"厨具就绪"；
   - 菜单可见或非前台 → 只做只读诊断，不改变状态；
   - 若当前 ware != 目标 ware：`Request_CookwareSwitchReq(net, stove, targetWare, nullptr)`，返回 true 只代表 wrapper 执行，等待下一次读到目标 ware；`cookSwitchSent` 防重复；
   - `PrepareCookRecipe` → uses 空则停止（"原料不足"）；`NetHandler.instance` + `PreCheck` 通过（blocked 则等待）；
   - `CookGuidList(uses)` → 私有 List<ulong>；`CookProgress.Begin`；`cookEnd.Started()`；`cookRequestObserved=false`；
   - `StartCookFood(playerGuid, stove, ingredientList, recipe, false)`：void 返回不代表发送成功；失败 Stop 且保留等待（避免重复消耗）；
   - 状态"等待游戏烹饪流程启动"。
9. hook 的回包/发包队列各上限 32；`CheckRectCode`/`PackAndSend` 内部任何 SEH 异常 → 关闭自动烹饪。
10. 不会修改游戏动画/结果界面；不重复提交未回包的请求；无法读取菜谱/原料/会话时停止而不是猜。

### 3.7.5 安卓现状

未实现。依赖发包/回包 hook 的部分在安卓 XOM 下不可行；可以改为：
- 轮询 `CookProgress` 相关托管状态（`IsCookingSessionActive`、背包数量、`Proto.CookFinish` 结果无法直接读）；
- 或调用 `StartCookFood` 后**只通过库存变化**确认成功（类似 PC 的 `Confirm`），但无法区分"别的操作消耗"；
- 需要找 `Cook` 模块实例/静态入口，以及 `CsCookModuleUtil`/`NetHandler` 的访问方式（安卓端已有网络类扫描 `scan_net`）。
- 作为高价值但高复杂度功能，建议排在"工具切换/自动进食/范围采集"之后。

## 3.8 钓鱼辅助与秒钓（PC）

> 注意：当前 `menu_pages.inl` **没有钓鱼页**，也没有钓鱼开关控件；`fishing_enabled / instant_catch / bite_delay` 只从 INI 读取后直接生效。上游 README 的"钓鱼页"是旧版本/不同分支。安卓端已有自己的 `HuntFeature` 自动钓鱼（见 05），与 PC 逻辑不同。

### 3.8.1 读鱼竿状态

- `EDCFF9A3AC2EA124.E3799273031C388E(Entity player, out FishingRod rod, bool option=false)` → static bool；`FishingRod` 类在 `miHoYo.HYG.Entities`；只接受本地玩家实体。
- `FishingRod.State` 实例属性 → `miHoYo.HYG.Entities.FishingState` 枚举；转字符串：
  `boxed = get_State(rod); System.Enum.ToString(boxed)` → `System.String`；解析 `Idle/Throw/Wait/Touch/Eat/Struggle/Lose/Success/GetEmpty/Perform`，未知 → `Unknown`。
- 安卓端此前在 `wrapper.c`/README 中观察到的同名枚举值为 `HideAll=0, Twinkle=1, Enlarge=2, Normal=4, Struggle=8`（与 PC 使用的状态字符串 `Idle/Throw/...` 不是一回事，可能来自另一个枚举或另一套状态；PC 一律按 `Enum.ToString()` 的字符串解析，**不硬编码数值**，安卓移植时也应优先按字符串/状态匹配）。

### 3.8.2 自动收杆（非秒钓）

- `FishingController::Step(stage, now, player, serial, rod, allowed, delayMs)`：
  - 玩家/序列号/鱼竿变化 → 重置 used/holding/timing/timeout；
  - `Idle/Throw/Wait` → used/timeout 清零（新一次抛竿）；
  - 不允许/无玩家/无鱼竿/Unknown → 不按；
  - **Eat** 开始计时，达到 `biteDelayMs`（默认 100，0..500）后置 `wantHold=true`（`generation++`），一次咬钩只按一次（`used_`）；
  - 按住保持：离开 `Eat/Struggle` 或 30s 超时 → 释放；`Struggle` 期间持续按住；
  - `TimedOut()` 用于提示。
- `FishingMouseGuard::Drive`：在 **Worker 线程**每循环调用（不是 Unity 线程）：
  - 必须有新鲜状态（`observed` 在 300ms 内）、`autoReelEnabled && !fishingInstantMode`、可用、菜单隐藏、游戏窗口前台（同根窗口）；
  - 若当前已按住而条件失效/代次变化/30s 超时 → 立即 `SendInput(MOUSEEVENTF_LEFTUP)`；
  - 若需要按住、代次未用过、用户没有手动按住左键 → `SendInput(MOUSEEVENTF_LEFTDOWN)`；手动按住时跳过本次（`Manual`），避免影响用户；
  - 结果状态 `Holding/Released/Manual/PressFailed/ReleaseFailed` 只记日志。
- 玩家抛竿/收杆动作都不模拟，只按住左键；收杆成功/失败由游戏结算。

### 3.8.3 秒钓（Instant，默认开启）

5 个 MinHook + 固定 RVA 辅助：

| 挂点 | 作用 |
| --- | --- |
| `FishingPrivateUtilAutoGetFishPureNode.OnEvaluated()` | 原方法执行后，若本地/前台/菜单隐藏/主线程/玩家/owner 有效且鱼竿处于 Eat/Struggle，把节点 `autoGenResult`（`OutDataPort<bool>`）输出写 true（调用固定 RVA 的 `boolOutput` 辅助函数）；再校验一次后才写 |
| `EDCFF9A3AC2EA124.F7D45C9A874E7EF3(Entity fisher, Entity fish)`（`RealGetFish`） | 仅观察：本地玩家发起抓鱼时计数/日志，不改逻辑 |
| `F3A1FC3D850A1EDA.A895CE0F4B03E859(Proto.MapPlayAttackRsp)` | 仅观察：抓鱼回包 `retcode`，统计 accepted/rejected |
| `FishingDragTask.OnTick()` | 本地、非 remote、active、`_activeSuccess` 已初始化、鱼竿匹配本地鱼竿、鱼有效、阶段 Eat/Struggle → 用 `InstantDragClaims` 去重后直接调用 `SuccessReturnFalse(null)`（成功事件），跳过原 tick；Arm 收杆清理；失败则本次会话禁用秒钓 |
| `FishingDragTask.AuthorityOnActivate()` | 清空该 task 的 claims（防止旧任务重复命中） |

- 节点判定还要求 `E2E0DC26AA5D84E7()`（static bool）与 owner/玩家一致；`FishingDragTask` 字段：`_activeSuccess` bool、`fish` Entity、`_fishingRod` ptr；remote 状态读自 `EC1BAA223ADBAB47.E7FE496FC0CBE81D` bool。
- 音效清理（可选）：成功后 Arm `InstantReelCleanup`（8s 内）；当本地鱼竿释放/结束（Idle/Success/Perform/Lose/GetEmpty 或无鱼竿）时调 `CsAudioManagerUtil.SetRTPC(0x40507D13, 0.0, 0, null)` 重置收杆音效 RTPC；新抛竿（Throw/Wait/Touch）或玩家/鱼竿变化取消。
- 不直接调 `RealGetFish`、不改鱼竿状态、不伪造回包；只把游戏自己的判定结果改成 true / 触发成功事件。

### 3.8.4 安卓现状与建议

- 安卓 README 3.5 记录：曾判定钓鱼"所有路走尽"（hook 被 XOM 挡死、`FindObjectsOfType` 不可用），但后续已在 `wrapper.c` 的 `hunt_*` 实现**自动钓鱼**：读鱼竿状态 → `FishingRod.OnTouch()` 自动收杆；鱼竿 Idle 时 `Request_PlayAttackReq` 直接抓。功能列表已暴露 `autofish`。
- 与 PC 秒钓的差异：安卓**没有**节点输出改写/`FishingDragTask` 接管，只是"读状态 + 调 OnTouch"，因此咬钩后仍需要 OnTouch 的判定/动画；不能像 PC 那样一跳成功。
- 建议：保持安卓现有方案；若要接近秒钓，只能找 `FishingDragTask`/节点的可达实例（非 hook），安卓侧已探到 `FishingDragTask._fishingRod` 等字段但拿不到实例，需继续找持有者（`FishingRodObj._rod`、`A51AE58B6516EBA6`/`ADC13602E48E5B4F` 混淆持有类）或用 XLua 对象池，风险高。

## 3.9 对话辅助（`dialogue*`）

| 项 | 内容 |
| --- | --- |
| UI | 杂项页「对话辅助」：自动对话开关（每 0.5s 空格，包括选项）、跳过对话/快速推进开关（每 0.25s 空格）；提示菜单/失焦暂停；等待初始化/接口不可用提示 |
| 持久化 | `auto_dialogue`、`skip_dialogue` |
| 实现 | **纯键盘注入**：不读对话文本、不改对话数据、不挂钩呈现列表 |

**检测对话页是否打开（每 50ms）**

- `Type.GetType("miHoYo.HYG.UI.MonoTMPTypewriter, Assembly-CSharp")` → `UnityEngine.Object.FindObjectsOfType(Type, includeInactive=true)` → `Object[]`；最多 512。
- 每个 `MonoTMPTypewriter`：
  - 字段 `_text`（`TMPro.TextMeshProUGUI`）或 writer 本身，沿 `Transform.parent` 向上最多 24 层；
  - 每层读 `UnityEngine.Object.name`，小写后匹配 `dialogpage` / `dialogpage(clone)` / `uidialogpage` / `uidialogpage(clone)`；
  - 找到后读该 Transform 的 `GameObject.activeInHierarchy`，必须 true。
- 排除文本输入焦点：`EventSystem.current.currentSelectedGameObject` 的 Transform 向上查 `UnityEngine.UI.InputField` 或 `TMPro.TMP_InputField` 组件，若 `isFocused` 则视为有输入焦点（不按空格）。

**按键节拍（`DialogueSpaceRepeater`）**

- `DialogueMode = Off / Auto / Skip`：`SelectDialogueMode(auto, skip, authorized(dialogueState==1), menu, foreground)`；Skip 优先。
- 页面打开且模式非 Off：间隔 500ms（Auto）/ 250ms（Skip）；模式切换重置计时；每次生成递增 `sequence`。
- `SharedDialogueSpace`：请求 `{observed, sequence, ready, manualEpoch}` 给 `main.cpp::PumpDialogueInput`（Worker 线程）：
  - 新鲜（<=250ms）、`allowed`（游戏窗口前台、`dialogueState==1`、开关开、菜单隐藏、无捕获、无鼠标/修饰键、手动输入纪元匹配）；
  - 未按住时空格按下（`SendInput` keyboard scancode，`dwExtraInfo=0x495249534449414C`），60ms 内保持，之后释放；一次请求只消费一次（`consumed_=sequence`）；
  - 用户手动按住空格 → `Manual` 不注入；失败重试限制状态。
- `graphics.cpp::WindowProc` 识别注入标记，只把 keydown 交给游戏（菜单打开/非前台则丢弃），避免触发飞行/热键。
- 关闭对话页/模式 Off → 立即释放，停止连按。
- 故障（SEH）→ `dialogueState=2`，关闭两项开关并停止。

**安卓现状**：无。安卓没有 SendInput，需换方案：
- 找对话 UI 的托管按钮/推进方法（如 `MonoTMPTypewriter` 的完成/继续、`DialogPage` 的按钮回调），通过实体/场景组件拿实例（安卓 `FindObjectsOfType` 抛异常，需用现有实体/管理器引用）；
- 或模拟触摸（需要 root/无障碍），不在当前重打包方案内；
- 建议标为**高难度/暂缓**，除非能找到可靠托管入口。

## 3.10 采集/自动化安卓移植小结

按可移植性排序（详见 05）：

1. **近距离互动**：需要 `Interaction.SimulateButtonPress` + `SimulateButtonPhase`（安卓 README 记录四个低层交互"全无效"，需复核参数/时机；PC 的关键是按下后 50ms 再释放 + 观察，而不是单独调用）。
2. **范围自动化（材料/掉落）**：安卓已能 `Request_PickUpEntityReq`；可扩展冷却/观察/队列。
3. **树/矿**：`Axe.AttackTreeToServer/AttackMineToServer` + `GetBestInteractionPosition/CanInteractAtPositionAutoForward` + 朝向/位置准备；安卓未验证，回包 hook 不可用 → 只能靠实体/掉落变化观察，不建议做复杂朝向/站点搜索（无回包）。
4. **花/作物/露水**：需要按钮交互或 operation 12 请求（PC 自己都标注"游戏效果未验证"）；安卓历史上 `Request_HarvestPlantReq` 服务器不认，优先级低。
5. **浇水**：`CallWaterToTargets` 在安卓会崩（README 3.2 记录），PC 的完整前置（工具/List 原型/GetRange/benefit 校验）都做过仍崩，需重新排查是否 `List` 类型/回调/静态初始化问题；优先级低。
6. **生物捕捉（鱼/虫/赶海）**：安卓已实现且绑定验证过（HuntFeature）。
7. **自动切工具/自动进食**：纯托管调用，无 hook；优先移植（尤其是自动工具能显著提升范围采集体验）。
8. **自动丢物**：安卓已有原生实现，补 UI/间隔/换位/回包等待即可。
9. **自动烹饪/对话/卡牌**：依赖 hook 或找不到实例，暂缓。
