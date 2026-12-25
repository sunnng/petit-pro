# 1. 总体架构（PC 端实现 → 手机端映射）

## 1.1 源码地图

| 文件 | 作用 |
| --- | --- |
| `launcher.cpp` | `GMStart.exe`：挂起方式启动游戏、在目标进程准备 ntdll、远程 `LoadLibraryW("奶蛙辅助.dll")`、等 `ready` 事件后恢复主线程 |
| `main.cpp` | `DllMain` 起 `Worker` 线程：进程单例互斥、TLS 槽、装图形钩子、找 `UnityWndClass` 窗口、挂 `WH_GETMESSAGE` 派发 `RuntimeTick()`、独立泵送钓鱼鼠标/对话空格输入、VEH 崩溃日志 |
| `graphics.cpp` | Hook DXGI（Present/Present1/Resize/Resize1/CreateSwapChain…）与 D3D12 命令队列/屏障；创建 ImGui DX11/DX12 上下文；子类化 WndProc 处理热键、飞行按键、IME、菜单输入；每帧调用 `DrawPanel()` |
| `panel.cpp` | `DrawEsp()`（背景 DrawList 绘制标签）、`DrawCardEsp()`（右侧手牌窗）；`#include "menu_pages.inl"` |
| `menu_pages.inl` | 5 个页面全部 UI、热键绑定、INI 读写触发、HUD（FPS/自动化状态）、`DrawPanel()` 主入口 |
| `menu_ui.hpp` / `menu_preferences.hpp` | 主题/配色/字体/中英切换；INI 结构体、读写与临时文件原子替换 |
| `runtime.cpp` | Unity 主线程心跳：IL2CPP `Init()`、`TickImpl()`（各模块更新 + 命令消费）、SEH 保护、光标显示/锁定 |
| `esp_runtime.inl` | ESP 实体枚举、分类、缓存、投影、快照 |
| `tree_runtime.inl` / `watering_runtime.inl` / `creature_runtime.inl` | 树查询、花苞/浇水状态、生物分类与工具判定（被 ESP 与采集共用） |
| `collect_runtime.inl` / `pickup_runtime.inl` / `collection_assist_runtime.inl` / `collect_feedback.inl` | 近距离互动采集（按键序列+观察）、范围自动化（扫描/派发/观察/斧头管线/浇水/生物/回包挂钩）、自动切工具+自动进食、斧头/赶海/摇树回调挂钩 |
| `fishing_runtime.inl` / `fishing_instant_runtime.inl` | 自动收杆（读鱼竿状态 + SendInput 左键按住/松开）；秒钓（5 处 MinHook + 固定 RVA 的 bool 输出辅助函数） |
| `auto_drop_runtime.inl` | 联机备用背包自动丢下、回包等待、失败换位重试 |
| `auto_cook_runtime.inl` | 自动烹饪：菜谱/库存读取、配料槽位匹配、开始/等待/确认/结束会话、回包与发包挂钩 |
| `loadlimit_runtime.inl` | 忽视种植/装饰/蓝图负荷上限（4 个检查方法 MinHook，懒安装） |
| `misc_runtime.inl` | 零重力/飞行：4 个 `HygCharacterMovement` 方法挂钩 + `ClearFallVelocity` + `CsUIUtil.SetEntityPositionByGuid` 步进 |
| `build_zoom_runtime.inl` | 建造/地形/球形镜头 13 处 hook，临时放宽最大距离字段并恢复 |
| `outfit_runtime.inl` | 本地装扮：`Dressup.PutOnCloth/TakeOffCloth/EquipStyle`、Excel 配置表全量扫描、套组、恢复原套装 |
| `uid_display_runtime.inl` | 右下角 UID 文本替换：Hook `UIDOverlayController.Update/OnDestroy` |
| `card_probe_runtime.inl` | 卡牌 ESP：Hook `TuTuTabletopGameplayData.ApplyFromPlaySync` 读手牌/事件并跟踪解码 |
| `dialogue_runtime.inl` / `dialogue_ui_runtime.inl` | 自动/快速对话：扫描 `MonoTMPTypewriter` 判断对话页打开，然后 SendInput 发空格 |
| `unstuck_runtime.inl` | 一键脱困：`CsGameplayUtilitiesCommonUtil.UnstuckScene()` |
| `fixed_rva.hpp` / `fixed_rva_profile.hpp` | 离线生成的 `GameAssembly.dll` 大小/时间戳/SHA-256、API RVA 表、方法 token→RVA 表、`boolOutput` 辅助函数 RVA（2.3MB） |
| `il2cpp_table.hpp` | Android API 表 236 槽中已知的 53 个槽位说明（见下） |
| `dynamic_binding.hpp` / `metadata_lookup.hpp` / `managed_read.hpp` | 唯一匹配封装、按签名匹配方法/属性/实例字段、不抛 C++ 异常的受控读取 |
| `common.hpp` | `Vec3`/`ValidPosition`、`Action`/`Command`/`Snapshot`、`SharedState`、各模块共享原子量、TLS 线程标志、`#define Log(...)` 关闭日志 |
| `obfuscate.hpp` / `display_text.hpp` | 编译期字符串异或（`OBFS`）、UTF-16→UTF-8 规范化 |

## 1.2 运行链

```
GMStart.exe
  └─ CreateProcess(game, SUSPENDED) → 远程 LoadLibraryW(奶蛙辅助.dll) → 等 ready 事件 → ResumeThread
      └─ DllMain → CreateThread(Worker)
          ├─ 进程单例互斥；TlsAlloc 线程标志
          ├─ InstallGraphicsHooks()：DXGI/D3D12 hook，创建 ImGui（DX11 或 DX12）
          ├─ 每轮：找 Unity 窗口 → SetWindowsHookExW(WH_GETMESSAGE) 挂到窗口线程
          ├─ PostMessage(WM_APP+0x641, TickMessage)   ← 频率：ESP 开启 8ms，否则 50ms
          ├─ PumpFishingInput() / PumpDialogueInput()  ← Worker 线程，SendInput 按住/松开与发空格
          └─ 每 10s 打印状态
游戏窗口线程收到 TickMessage（MessageHook 把消息改成 WM_NULL）
  └─ RuntimeTick()：SEH 包裹的 TickImpl()
      ├─ 初始化（失败每 1.5s 重试一次）：Init() 校验固定 RVA + 找所有类/方法/属性 → InitTrees/Esp/Fishing/Collect/LoadLimit/UidDisplay/Misc
      ├─ 菜单可见性变化 → UnityEngine.Cursor.lockState/visible 恢复/显示
      ├─ 每 50ms：UpdateFps、UpdateFishing、UpdateCollect（含 UpdateCollectionAssist / FarPickupTick）、UpdateLoadLimit
      ├─ 每 tick：UpdateEsp（~125Hz 派发，内部按 20Hz 分批分类、相机矩阵每 tick 投影）
      ├─ 每 150ms（或有命令时）：读 timeScale；消费 SetScale/RestoreScale；读玩家 Entity/位置；
      │        UpdateMiscIdentity、UpdateAutoDrop、UpdateAutoCook、UpdateDialogue、UpdateBuildZoom、UpdateCardProbe、TrackOutfits
      └─ 消费其余命令（2s 过期，校验 playerGuid/serial）：FlyStep、SavePosition、ApplyOutfit、RestoreOutfit、ReturnPosition、Teleport、Unstuck
渲染线程（DXGI Present hook）
  └─ ImGui 渲染 DrawPanel()：DrawEsp()/DrawCardEsp() 背景绘制 + HUD + 菜单窗口（5 页）
```

要点：

- **所有托管调用都在 Unity 窗口线程**（`RuntimeTick`）；渲染线程只读快照（`Snapshot`/`EspSnapshot`/`FishingSnapshot`/`CollectSnapshot`/`FarPickupSnapshot`/`Outfits`/`autoCook`/`autoDropStatus` 等）。
- 唯一例外：`PumpFishingInput`/`PumpDialogueInput` 在 Worker 线程跑，因为要在游戏卡顿或失焦时也能**松开鼠标/空格**；它们只发 Win32 `SendInput`，不碰托管内存。
- `ThreadScope`/TLS 标志（`InRender/InPresent/InRuntime/InUidDisplay/InOutfit/InDialogue/InBuildZoomRestore/InBuildZoomPatch/InDialogueUi`）防止游戏回调重入自己的 hook。
- 日志在 `common.hpp` 中编译期关闭（`#define Log(...) ((void)0)`），连同 `OBFS` 字符串避免明文进入内存；调试时打开即可得到大量 `[模块]` 前缀日志。
- 关键防崩原则：**托管对象引用不跨 tick/线程保留**，只保留值类型拷贝（`Entity` 16 字节、`Vector3`、枚举）和原生标识（`guid/serial`、`MakeGUID`、`item GUID`）；每次调用前重新读取状态（`TryInvoke*` 捕获托管异常，SEH 捕获访问异常）。

## 1.3 IL2CPP 访问层

### 固定 RVA 校验（PC 特有，安卓不适用）

`fixed_rva::Resolver::initialize(base, SizeOfImage, TimeDateStamp)` + `FileMatches()`（SHA-256 对比 `fixed_rva_profile.hpp`）通过后才使用 API 表与方法 token→RVA 表；**任何不匹配直接拒绝调用**（防游戏更新后误调用崩溃）。

- `table.find("il2cpp_xxx")` → API 地址（`fixed_rva_profile.hpp::Apis`）
- `table.method(token)` → 原生方法地址（`FixedNativeMethod`/`ResolveNativeMethod`，用于 MinHook 以及调用游戏内部节点函数的 `boolOutput`）
- `Init()` 还会对 `il2cpp_runtime_invoke` / `il2cpp_object_unbox` 前 5/8 字节做机器码指纹校验。

### 元数据 API（两端通用）

`runtime.cpp` 中 `Api` 结构体绑定了约 35 个 il2cpp API：domain/assemblies/image、class 枚举与名字/命名空间、instance_size、fields/field name/offset/type、field_static_get_value（部分模块单独 `Bind`）、methods/method name/token/param_count/param/return_type/type_name/flags/generic、properties/getter/setter、`il2cpp_runtime_invoke`、`il2cpp_object_unbox`、`il2cpp_value_size`、`il2cpp_object_get_class`、`il2cpp_thread_current`、`il2cpp_class_get_type`、`il2cpp_string_length/chars/new_utf16`（UI 相关模块）。

安卓端 `src/native/wrapper.c` 直接用 `il2cpp_get_api_table(out)` 拿 236 槽表（`g_t[slot]`），槽位定义与 `reference/pc/src/il2cpp_table.hpp` 对照；**PC 端多出来的能力**（`field_get_flags/field_get_type/field_static_get_value/class_get_type` 等）在安卓需确认对应槽位可用（部分模块已用 `g_t[81]` 等）。

### 匹配规则

- `FindClass(image, ns, name, anchor?)`：按命名空间+类名扫描；同名类冲突时要求存在锚点方法（如 `Player` 用 `GetEntityControlledByLocalPlayer`，另有嵌套计时器也叫 `Player`）。
- `Method(cls, name, returnType, {paramTypes})`：名称、参数个数、非泛型、返回类型、参数类型全部精确匹配；要求唯一。
- `Property(cls, name, set?)`：从属性表取 getter/setter；`Field(cls, name)` 返回 `offset - 16`（IL2CPP 值类型字段偏移含 16 字节对象头）。
- `InstanceField(cls, name, type, width)`：校验字段类型与对象大小边界后返回实例内偏移。
- `Invoke(method, obj, args)`：检查异常输出，有托管异常抛 C++ 异常；`TryInvokeObject/TryInvokeValue`（`managed_read.hpp`）走不抛异常的 `ManagedReadError{ Missing, Exception, Null }`，失败只记日志。
- 值类型实例方法：`this` 必须是 `il2cpp_object_unbox()` 后的数据指针（例如 `BEntityCfg.get_type`）。
- `GameplayTag` 是 4 字节值类型，静态字段经 `il2cpp_field_static_get_value` 读；`Entity` 是 16 字节值类型（`_guid`@0、`_serial`@8）；`Unity.Mathematics.float3` 12 字节；`Matrix4x4` 64 字节（`m[row+col*4]`）。
- 托管 `System.String` 布局固定：`_stringLength`@0x10、`_firstChar`@0x14（UTF-16），`EspString`/`OutfitString` 直接 `memcpy` 后转 UTF-8（对孤立代理与不可打印字符有处理）。
- 受控列表读取：多数 List 通过 `get_Count`/`get_Item(i)` 属性调用；`outfit_runtime.inl` 对 `List<uint>` 直接按 IL2CPP 布局读（items@0x10、size@0x18、数组 length@0x18、data@0x20）。

### 固定 RVA 之外的动态解析

`metadata_lookup.hpp` 用 `api.classGetType` + `GetTypeFromHandle` 或 `System.Type.GetType("全名, 程序集")` 处理混淆/嵌套类（见各模块）。

## 1.4 主线程命令与共享快照

`common.hpp`：

```cpp
enum class Action { SetScale, RestoreScale, Teleport, SavePosition, ReturnPosition, Retry,
                    UnlockFps, RestoreFps, ApplyOutfit, RestoreOutfit, FlyStep, Unstuck };
struct Command { Action action; float scale; Vec3 position; uint64_t playerGuid; uint32_t playerSerial;
                 ULONGLONG issued; uint32_t outfitId; };
```

- `SharedState::Push` 队列上限 **16**，`TickImpl` 每 tick `Drain()`；`issued` 超时 **2000ms** 丢弃；除全局动作（SetScale/UnlockFps/Retry）外都要校验 `command.playerGuid/serial == 当前玩家`，玩家变化或位置无效即丢弃。
- `FlyStep` 命令更严格：`heartbeat - issued <= 250ms` 才执行。
- `Unstuck` 绑定实体身份（不需要有效位置），执行后 `break` 不再处理本批剩余命令，因为恢复可能切场景。
- `Snapshot` 包含：`runtimeReady/playerReady/hasSaved/scaleChanged`、`unstuck*`、`fps*`、`scale/originalScale`、`position/saved`、`playerGuid/playerSerial`、`heartbeat`、`status/error`。
- 各功能独立快照：`SharedEsp`、`SharedFishing`、`SharedCollect`、`SharedFarPickup`、`SharedCollectionAssist`、`SharedOutfits`、`SharedLoadLimit`、`SharedUidDisplay`、`SharedDialogueSpace`、`autoCook`、`autoDropStatus`、`cardEspSnapshot`。
- UI 线程/渲染线程的按钮大多只做两件事：改 `std::atomic` 开关/直接 `state.Push(Command)`；复杂数据（装扮列表、菜谱、esp 点）通过快照单向回传。

## 1.5 输入与热键（WndProc 子类化）

`graphics.cpp::WindowProc` 在游戏窗口消息上处理：

- **菜单热键**（默认 `VK_INSERT=0x2D`，可改，保存 `menu_hotkey`）：按下时记录 armed，**抬起时**才切换 `menuVisible`；失焦/IME 组合/输入框激活/修饰键按下时不触发。
- **功能热键**（`automationHotkey` 默认 `VK_F6`；`autoDropHotkey` 默认 0）：`ToggleHotkey` 同一套按下+抬起配对逻辑，冲突校验（不能与菜单热键/另一个功能热键/修饰键/ESC 相同）；热键捕获在 `WM_KEYUP` 取按键码，ESC 取消。
- **飞行按键**：`WM_KEYDOWN` 非重复时 Space→+1、Ctrl/LCtrl/RCtrl→-1；若 `flightEnabled && miscReady && 菜单隐藏 && 前台 && 未捕获 && 不是菜单热键`，吞掉按键（不再产生跳跃/下蹲），并 `Push(FlyStep)`。
- **对话空格**：`SendInput` 注入的键盘事件带 `dwExtraInfo == DialogueSpaceInputTag(0x495249534449414C)`，WndProc 识别后放行（菜单打开或非前台时丢弃），不触发飞行/热键。
- **手动输入纪元**：菜单隐藏时收到 keydown/mouse down 就 `++collectionManualInputEpoch`，用于把"自动化发出后目标变化"归因于用户手动操作（`Interrupted`），避免误判自动成功。
- 菜单可见时鼠标/键盘消息交给 `ImGui_ImplWin32_WndProcHandler` 并吞掉；Win32 ImGui 无中文 IME，代码手动用 `ImmGetCompositionStringW(GCS_RESULTSTR)` 把结果塞进 `AddInputCharactersUTF8`。
- 菜单可见时通过 `Cursor(show)` 保存并设置 `UnityEngine.Cursor.lockState=0, visible=true`，菜单关闭时恢复原值。

**Android 对照**：没有按键消息；悬浮窗触摸/输入框自己处理焦点。现有安卓实现用 `Overlay.show()` + 悬浮窗 View，功能热键概念不适用（可做成快捷开关/悬浮球长按）。

## 1.6 菜单、HUD 与配置持久化

- 窗口：无标题栏、可拖动、可缩放；尺寸/位置记忆；最小 580×500、最大视口-32/-24；背景深色 0x15120A、主强调色金黄 `#FCDB5C`、卡片子窗口 0x1E1808；标题「奶蛙辅助」+ 青蛙贴图 + 中文/EN 切换 + 关闭按钮；底部状态栏（连接指示灯 + 已连接/等待游戏/保存失败 + Reconnect 按钮 + 热键提示）。
- 左上角 HUD：`%.1f FPS`（解锁时附「已解锁」）、自动化状态 `自动化: 开启/关闭 [F6]`。
- 字体：从 `%WINDIR%\Fonts` 依次合并 msyh/YuGothR/meiryo/malgun/simsun/segoeui/arial（覆盖中日韩）；`io.Fonts->TexDesiredWidth=4096`。
- INI：`%LOCALAPPDATA%\ཁྱོད་ཀྱི་སྲུང་སྐྱོབ\menu-settings.ini`，首行 `[ཁྱོད་ཀྱི་སྲུང་སྐྱོབ v1]`，`key=value`；读取校验文件 ≤16KB、数值范围；写入先写 `.tmp` 再 `MoveFileExW(REPLACE_EXISTING|WRITE_THROUGH)`，失败 1.5s 后重试并显示「保存失败，正在重试」。
- 所有配置项（`MenuPreferences::Fields`）：

| 键 | 默认 | 范围 | 说明 |
| --- | --- | --- | --- |
| `language_english` | false | | 中/英 |
| `menu_hotkey` | 0x2D | 1..255 | 菜单热键 VK |
| `automation_hotkey` | 0x75 (F6) | 0..254 | 自动化热键（0=禁用） |
| `auto_drop_hotkey` | 0 | 0..254 | 自动丢物热键 |
| `auto_drop_interval_ms` | 500 | 500..60000 | 自动丢物间隔 |
| `preset_hair` / `preset_eyes` | 0 | u32 | 套组发型/瞳型手填纠正（当前代码已自动跟踪，字段保留） |
| `ignore_load_limit` | true | | 无视负荷上限 |
| `unlock_fps` | false | | 解除帧率上限 |
| `show_fps_indicator` | true | | HUD FPS |
| `show_automation_indicator` | true | | HUD 自动化状态 |
| `menu_width/menu_height` | 700/650 | 320..16384 / 300.. | 窗口尺寸 |
| `time_scale` | 0 | 0..10 | 时间倍率目标值 |
| `target_x/y/z` | 0 | ±1e6 | 传送目标 |
| `esp_mask` | 0 | 0..0xFF | ESP 类别位掩码 |
| `esp_distance` | 300 | 25..1000 | ESP 显示距离 |
| `esp_height` | 0 | -2..3 | 标记高度偏移 |
| `esp_names` / `esp_distances` | true/true | | 名称/距离 |
| `collection_enabled` | false | | 自动化总开关 |
| `collection_mode` | 0 | 0..1 | 0=范围自动化 1=近距离互动 |
| `collection_interval` | 750 | 0..3000 | 操作间隔 ms |
| `nearby_radius` | 5 | 1..60 | 近距半径 |
| `nearby_mask` | 0x1F | 0..0x1FF | 近距目标位掩码（实际仅低 5 位） |
| `area_radius` | 30 | 1..200 | 范围半径 |
| `area_mask` | 0x29 (Material\|Tree\|Flower) | 0..0x1FF | 范围目标位掩码 |
| `switch_tools` | false | | 自动切换所需工具 |
| `eat_food` | false | | 体力耗尽自动进食 |
| `fishing_enabled` | false | | 自动收杆（无 UI） |
| `instant_catch` | true | | 秒钓（无 UI） |
| `zero_gravity` | false | | 零重力 |
| `flight_enabled` | false | | 飞行 |
| `auto_dialogue` | false | | 自动对话（500ms 空格） |
| `skip_dialogue` | false | | 快速对话（250ms 空格） |
| `unlimited_build_zoom` | false | | 建造镜头无限拉远 |
| `card_esp_enabled` | false | | 卡牌 ESP |
| `cook_ingredient_1/2` | 0 | u32 | 旧字段（当前自动选料，保留） |
| `cook_ware` | 0 | u32 | 目标厨具（菜谱自动给，空=不切） |
| `cook_target` | 1 | 1..9999 | 烹饪目标份数 |
| `cook_recipe` | 0 | u32 | 选中的菜谱 id |
| `bite_delay` | 100 | 0..500 | 收杆延迟 ms（无 UI） |
| `uid_enabled` | false | | 自定义 UID |
| `outfit_id` | 0 | u32 | 已选装扮 id |
| `uid_draft` / `uid_value` | `"100000001"` | 1..20 位数字 | UID 草稿/值 |
| `outfit_manual` | 空 | ≤10 位数字 | 手输装扮 ID |
| `outfit_preset1..4` | 空 | `id,id\|hair\|eyes` ≤512 字符 | 4 个装扮套组 |

> 安卓端 `SharedPreferences("naiwa_prefs")` 的键名体系（`esp_on/mask/dist/names/dists/fly/auto_on/auto_dist/auto_delay/ball_x/...`）与 PC INI 不同，移植新功能时建议按安卓现有命名风格新增键，不要照搬 INI 键名。

## 1.7 PC 与安卓 runtime 结构对照

| 能力 | PC | Android（现状） |
| --- | --- | --- |
| 进入游戏进程 | 重打包外挂注入：`GMStart.exe` 远程 LoadLibrary | 重打包 APK：`libmain.so` 替身 `dlopen(libmain_orig.so)` 后转发 `JNI_OnLoad` |
| il2cpp API | 固定 RVA 表 + SHA-256 校验（`fixed_rva_profile.hpp`） | `dlopen("libil2cpp.so")` → `il2cpp_get_api_table(out)` 取 236 槽（只约 53 槽已知） |
| 元数据 | 运行时 il2cpp API 枚举类/方法/属性/字段（`global-metadata.dat` 加密） | 同左，但只有 53 槽，需要自己写按名/按签名查找（`fc_scan`/`get_method`/`field_offset` 等） |
| 主线程执行 | `WH_GETMESSAGE` 注入 `TickMessage` → `RuntimeTick()` | Java 主线程 `Choreographer`/`nativePump()` 回调；`il2cpp_thread_attach(domain)` 后调托管方法 |
| 采集/坐标读取 | `RuntimeTick` 每 tick 读快照 | 探针线程 `probe_thread` 循环（每 4 tick 一重档）读实体/相机/投影，`usleep(16ms)` |
| UI | ImGui DX11/12 + WndProc | `SYSTEM_ALERT_WINDOW` 悬浮窗：Java View + Canvas（`Overlay.java` / `BallView` / `EspView`） |
| 按键/鼠标注入 | `SendInput`（钓鱼按住左键、对话空格） | 无；改用游戏自己的托管方法（`FishingRod.OnTouch()`、`SimulateButtonPress` 等） |
| Hook 游戏方法 | MinHook（14+ 处） | **不可用**：Android 16 XOM 使 `mprotect(RWX)` 失败（errno 13）；只能调用托管方法/属性 |
| 像素级 ESP 投影 | 每 tick 用 `SphereLandCharacter.GetSpherePosition` + 相机矩阵，在 ImGui 背景层画 | 探针线程算归一化坐标，`EspView` 按屏幕尺寸绘制标签（已验证球面变换+相机矩阵） |
| 失败隔离 | 每模块 SEH + `faulted`/重试/退出本次会话；持久故障计数 | 需自己用 `TryInvoke` 判 `exc`；目前无统一托管异常隔离层，崩溃即整进程 |

> 安卓端不存在的 PC 能力（无法直接照搬）：任何 `WM_*` 热键捕获、DXGI 画面叠加、`SendInput` 键盘/鼠标控制、MinHook 拦截。对应替代方案见 [05-MOBILE-PORT-GUIDE.md](05-MOBILE-PORT-GUIDE.md)。
