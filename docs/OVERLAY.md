# Petit Pro 悬浮窗（功能列表）架构与扩展指南

> 对应代码：`src/java/naiwa/Overlay.java`、`src/java/naiwa/feature/*`、`src/java/naiwa/features/*`、`src/java/naiwa/ui/*`。
> 构建产物：`dist/petit-pro.apk`（`classes5.dex` 由全部 Java 源文件经 ECJ + d8 生成）。

## 1. 形态与交互

悬浮窗分两个状态，共用一个应用级悬浮窗权限（`SYSTEM_ALERT_WINDOW`）：

| 状态 | 视图 | 说明 |
|---|---|---|
| 收起 | `BallView`（64dp 圆形悬浮球） | 渐变薄荷底 + 手绘青蛙脸；右上角橙色徽标 = 当前运行中的功能数。可拖动，松手吸附左右边缘，位置写入 `naiwa_prefs`（`ball_x` / `ball_y`）。已注册系统手势排除区域，贴边时不被返回手势抢触摸。点按打开功能列表。 |
| 展开 | 功能列表面板（宽 392dp，横屏自适应高度） | 深色不透明渐变圆角面板。顶部：Logo、标题「星谷助手」、运行中数量胶囊、实时状态（`nativeStatus()`，如「未进入世界 / 位置 x, y, z」）、最小化按钮（拖动标题区可移动面板，位置存 `panel_x` / `panel_y`）。第二行：搜索框 + 横向分类芯片。第三行：可滚动的功能卡片列表。 |

面板细节：

- **搜索**：按 `id / title / category / keywords` 实时过滤（不区分大小写），输入框右侧 `×` 一键清空。输入时临时让悬浮窗可获焦并弹出输入法，完成/返回键恢复不可获焦；`IME_FLAG_NO_EXTRACT_UI` 关闭横屏全屏提取编辑框，输入时仍能看到面板。
- **分类芯片**：`全部` + 由注册表自动生成的有序分类（当前为 视觉 / 角色 / 世界 / 自动化）。分类与搜索可叠加。
- **功能卡片**：左侧彩色字形方块 + 标题 + 状态胶囊（运行中 / 已关闭 / 2.00x / 就绪…）+ 一行摘要 + 开关（可开关类功能）+ 展开箭头。点击卡片标题行展开/收起设置区（首次展开时懒构建）。
- **展开体**：由各功能模块自行构建（滑块、芯片、按钮、输入框等），滚动由外层 `ScrollView` 统一处理。
- **最小化**：面板淡出收回，悬浮球回到上次位置；再次点球恢复。
- **持久化**：`SharedPreferences("naiwa_prefs")`，沿用旧键名（`esp_on / mask / dist / names / dists / fly / auto_on / auto_dist / auto_delay`），新增 `ball_x / ball_y / panel_x / panel_y`；树木位迁移使用 `mask_tree_added` / `mask_tree_added_v2`（迁移时把补位后的 `mask` 一并写回，避免重启后丢树木位）。

## 2. 内置功能列表

| 顺序 | id | 分类 | 标题 | 交互 | 原生/持久化 |
|---|---|---|---|---|---|
| 1 | `esp` | 视觉 | 实体透视 | 总开关；8 个类别芯片（玩家/NPC/鱼类/赶海/昆虫/掉落物/采集物/树木）；最远距离滑块 25–300m；显示名字/显示距离开关。树木显示果实数量（`[果实 N]/[无果实]/[果实未知]`，按果实数着色），砍伐耗尽（`Trees.GetDropCount==0`）自动隐藏；已收获的花与生长中/枯萎的作物（4Hz 刷新）暂存但隐藏 | `nativeSetEspMask` / `nativeSetEspDist`；prefs `esp_on mask dist names dists`（新增 bit7=树木，旧安装首次启动自动补开并持久化；`mask_tree_added_v2` 修复只写标记未写 mask 的旧迁移）；`EspView` 每帧绘制标签（深色胶囊 + 类别色圆点 + 类别 · 名字 · 距离） |
| 2 | `fly` | 角色 | 飞行悬停 | 总开关；展开后 `▲ 上升 1m` / `▼ 下降 1m`；关闭时发 `action=203` | prefs `fly`；`nativeAction(201/202, 0)` |
| 3 | `time` | 世界 | 时间倍率 | 无开关（展示当前倍率）；滑块 0.25x–5.00x；预设 0.5x/1x/2x/3x/5x；应用 / 暂停 / 恢复 1.00x | `nativeAction(100, v)`；`applied==0` 表示暂停 |
| 4 | `tp` | 角色 | 坐标传送 | X/Y/Z 输入框（可读当前、可手动输入）；读取当前 / 传送到目标；非法输入拦截提示 | `nativeGetPos` / `nativeAction3(101, x, y, z)`；输入内容在模块内暂存，重建卡片不丢 |
| 5 | `pickup` | 自动化 | 自动拾取 | 总开关；拾取范围滑块 5–300m | `nativeSetAuto(on, dist, delay)`；prefs `auto_on auto_dist auto_delay` |
| 6 | `autoop` | 自动化 | 自动作业 | 总开关；作业类别芯片（树木/花朵/作物，mask bit0/1/2）；自动切换所需工具；作业范围 2–60m；实时状态文本（搜索/靠近/面向/已发送/需斧头等） | `nativeSetAutoOp(on, mask, dist, autoTool)` / `nativeGetAutoOpStatus()`；prefs `autoop_on autoop_mask autoop_dist autoop_tool`；主线程 `autoop_tick()`，详见 §6.2 |

> `auto_delay` 仍会从 prefs 读取并原样传给原生 `nativeSetAuto`，但新界面不再暴露误导性的「轮询间隔」滑块（该值在原生侧用于按键相位，而非拾取节流）。
> 原实现中残留的炫彩弹窗代码已随重写移除；炫彩/星级此前已确认不可用（见 README §3.1）。

> `Builtins` 实际注册 9 项：上表 6 项 + 自动钓鱼（`autofish`）/自动捕虫（`autoinsect`）/自动赶海（`autobeach`）三个 `HuntFeature`。

## 3. 代码结构

```
src/java/naiwa/
├─ Overlay.java                 悬浮窗外壳：JNI 声明、FeatureHost 实现、球/面板/ESP 三个 Window、卡片渲染器、搜索/分类/状态轮询
├─ feature/
│  ├─ Feature.java              功能模块抽象基类（id/title/glyph/category/keywords/accent/hasToggle/isEnabled/setEnabled/isActive/badge/subtitle/buildBody/onAttach/onDetach）
│  ├─ FeatureHost.java          模块 ↔ 外壳桥（context/prefs/dp/原生 action/getPos/setEsp*/setAuto/焦点与输入法/notifyFeatureChanged/toast）
│  ├─ FeatureRegistry.java      有序注册表（register/unregister/find/all/orderedCategories/attachAll）
│  └─ Builtins.java             内置功能注册入口（显示顺序即注册顺序）
├─ features/
│  ├─ EspFeature.java · FlightFeature.java · TimeScaleFeature.java · TeleportFeature.java · AutoPickupFeature.java
└─ ui/
   ├─ UiKit.java                配色、圆角/渐变/Ripple、按钮/芯片/SeekBar 统一风格
   ├─ BallView.java             手绘悬浮球（Canvas 青蛙脸 + 运行数徽标）
   ├─ ToggleView.java           自绘胶囊开关（颜色+滑块动画）
   └─ ChevronView.java          自绘展开箭头
```

`src/native/wrapper.c` 保持原有 JNI 导出签名 `nativeAction / nativeAction3 / nativeStatus / nativeGetPos / nativeGetEsp / nativeSetEspMask / nativeSetEspDist / nativeSetAuto / nativePump`，新增 `nativeSetAutoOp / nativeGetAutoOpStatus`；`JNI_OnLoad` 仍查找 `naiwa.Overlay.show()V`。ESP 绘制在 `Overlay$EspView`，原生行格式为 `vx vy kind dist star shiny guid fruit name`（`fruit` 仅树木有意义，-1=未知）。树木/花/作物绑定使用 BASE-01/02/03（`find_method_exact`、`get_prop`、`static_tag`）并只读、失败降级为可见。

## 4. 扩展一个新功能（功能列表加一项）

1. 在 `src/java/naiwa/features/` 新建类继承 `naiwa.feature.Feature`。
2. 实现元数据与 `buildBody`；在 `onAttach` 里读取 prefs 并把初始值推给原生；在 `setEnabled` 里持久化并调用 `host.notifyFeatureChanged(this)`。
3. 在 `Builtins.registerAll()` 里 `add(new YourFeature());`；或在任意时机调用 `naiwa.Overlay.registerFeature(new YourFeature())` 运行时注册（会自动 `onAttach` 并刷新列表/分类芯片）。
4. `pwsh scripts/build.ps1 -SkipNative`（ECJ 编译全部 `.java` → d8 → 重打包 → 对齐 → 签名）。

示例（可直接编译；只演示接口，不含额外原生能力）：

```java
package naiwa.features;

import android.content.Context;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.TextView;

import naiwa.feature.Feature;
import naiwa.feature.FeatureHost;
import naiwa.ui.UiKit;

public class QuickNoteFeature extends Feature {
    private boolean enabled = false;

    @Override public String id() { return "note"; }                 // 唯一 id，也是 prefs 键前缀
    @Override public String title() { return "\u5feb\u6377\u5907\u5fd8"; } // 快捷备忘
    @Override public String glyph() { return "\u8bb0"; }
    @Override public String category() { return "\u5de5\u5177"; }      // 自动生成「工具」分类芯片
    @Override public String keywords() { return "note memo \u5907\u5fd8 \u7b14\u8bb0"; }
    @Override public int accent() { return UiKit.ACCENT_AMBER; }

    @Override public boolean isEnabled() { return enabled; }

    @Override public void onAttach(FeatureHost host) {
        enabled = host.prefs().getBoolean("note_on", false);
    }

    @Override public void setEnabled(boolean on, FeatureHost host) {
        enabled = on;
        host.prefs().edit().putBoolean("note_on", on).apply();
        host.notifyFeatureChanged(this);       // 刷新摘要/徽标/球角标
    }

    @Override public String subtitle(FeatureHost host) {
        return enabled ? "\u5df2\u5f00\u542f \u00b7 \u5c55\u5f00\u67e5\u770b\u8bbe\u7f6e" : "\u5df2\u5173\u95ed";
    }

    @Override public void buildBody(final FeatureHost host, LinearLayout body) {
        Context c = host.context();
        TextView tip = UiKit.text(c, "\u8fd9\u91cc\u653e\u4efb\u610f\u8bbe\u7f6e\u63a7\u4ef6", 12f, UiKit.TEXT_DIM);
        body.addView(tip);
        TextView btn = UiKit.button(c, "\u6267\u884c", accent(), UiKit.TEXT_ON_ACCENT,
                host.dp(10f), host.dp(40f), 0x55000000, new View.OnClickListener() {
                    public void onClick(View v) {
                        host.toast("\u5df2\u6267\u884c");
                        host.notifyFeatureChanged(QuickNoteFeature.this);
                    }
                });
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, host.dp(40f));
        lp.topMargin = host.dp(8f);
        body.addView(btn, lp);
    }
}
```

约定：

- 模块只通过 `FeatureHost` 访问原生与外壳：不要在模块里持有 `WindowManager`/静态 `Context`（避免泄漏与多窗口状态错乱）；`host.context()` 仅在构建/交互时用。
- 所有方法都在 Android 主线程被调用（`Overlay.show()` post 到主 Looper；卡片点击也在主线程）。
- 需要原生能力但没有现成 JNI 方法时：在 `Overlay` 增加 `public static native ...`、在 `wrapper.c` 增加对应 `Java_naiwa_Overlay_...`，然后通过 `FeatureHost` 暴露给模块；同时保持既有 `nativeGetEsp():String` 的 9 字段文本格式 `vx vy kind dist star shiny guid fruit name`（`EspView` 依赖它）。
- 模块可通过覆写 `isActive`/`badge`/`subtitle` 自定义高亮与状态胶囊；`hasToggle()` 返回 `false` 时不显示开关，适合动作型/参数型功能。
- 搜索 `matches(query)` 默认匹配 `id + title + category + keywords`；新模块记得写 `keywords`（中英文均可）。
- 布局请用 `host.dp()` 换算，不要写死像素；横屏真机高度只有约 360dp，列表可视区约 244dp、卡片折叠高约 61dp，展开体可超出并滚动。

## 5. 构建 / 部署备注

- `scripts/build-java.ps1` 已改为递归收集 `src/java/**/*.java` 全部源文件交给 ECJ，再整体打 jar 给 d8（不能只编译 `Overlay.java`）。
- `scripts/deploy.ps1` 的 appops 授权已加兼容：Android 16 某些 OEM 上 `adb shell appops set ... SYSTEM_ALERT_WINDOW allow` 会报 `SecurityException: uid 2000 does not have MANAGE_APP_OPS_MODES`，脚本自动回退为 `adb shell su -c 'appops set ... allow'`，并 `appops get` 校验必须为 `allow`，否则直接报错退出。
- 本机（OnePlus PLQ110 / Android 16 / 2378×1080 横屏 / density 480）实测：`scripts/build.ps1 -SkipNative` 正常产出 `dist/petit-pro.apk`；通过 `su -c 'pm install -r -d'` 可在不清数据的情况下覆盖安装同签名新包。
- 首次从官方/异签名包切换时必须 `deploy.ps1 -Uninstall`（或手工卸载），会清应用数据；本机已执行并重新安装了新签名包，游戏需重新登录。

## 6. 真机验证记录（2026-12-22）

| 项目 | 结果 |
|---|---|
| 构建（ECJ 全量 + d8 + repack + zipalign + apksigner verify） | 通过，`classes5.dex` 约 69.7 KB，签名 v3 校验通过 |
| 安装 / appops 授权 / 启动 / `JNI_OnLoad` → `show()` → `esp overlay added` → `panel added` → `overlay ready` | 通过（首次 `-Uninstall` 重装后需 `su` 补授权） |
| 悬浮球显示、手绘青蛙脸、运行数角标（初始 1；开启飞行后 2；时间倍率 2x 时 3） | 通过 |
| 拖动悬浮球并吸附左边缘；`ball_x=12, ball_y=204` 持久化；点球打开面板（v2 已加手势排除区域） | 通过（v2 实测贴边点击可开） |
| 面板：不透明深色渐变、五个分类芯片同屏、搜索框、卡片列表、标题拖动区、最小化按钮 | 通过 |
| 卡片展开/收起（ESP / 时间倍率 / 坐标传送）与列表滚动 | 通过 |
| ESP 类别芯片切换：关闭「玩家」后摘要从 7 类变 6 类，`mask=126` 持久化 | 通过 |
| 分类筛选：切到「角色」只剩飞行悬停、坐标传送 | 通过 |
| 搜索：输入 `fly` 只剩飞行悬停，`×` 清空恢复完整列表；键盘弹出与完成收起 | 通过（v2 输入法为横屏全屏提取样式；v3 已加 `IME_FLAG_NO_EXTRACT_UI` 优化，构建安装后待复测） |
| 飞行开关：切换后高亮蓝、徽标「悬停中」、`fly=true` 持久化 | 通过 |
| 时间倍率：点 `2x` 预设 → 原生日志 `action 100 value=2.00` / `set_timeScale(2.00) exc=0x0`；恢复 1.00x → `set_timeScale(1.00)` | 通过 |
| 坐标传送：X 输入 12.5、Y -3.25、Z 7 后点传送 → 原生日志 `Java->native action=101 xyz=(12.5,-3.2,7.0)`、`teleport target=(... ) accepted=0`（登录页无玩家实体，原生按预期拒绝）；缺字段时不发请求 | 通过 |
| 自动拾取范围滑块 / 开关（`setAuto` 原生日志） | 代码与原接口沿用；v2 界面显示正常，未在登录页触发拾取 |
| 进入世界后的 ESP 实际绘制、飞行悬停、传送落地、自动拾取 | 未在本轮重新验证：签名冲突重装清空了游戏登录态，设备当前停在登录页；原生逻辑未改动 |

> 后续复测：登录进入世界后打开面板，确认 ESP 标签随实体出现并跟随视角、`nativeGetPos()` 返回坐标、「读取当前」可回填坐标。v3 的输入法优化（`IME_FLAG_NO_EXTRACT_UI`、返回键收起输入）已编译进 `dist/petit-pro.apk`；安装后设备断连，尚未重新截图确认。

### 6.1 第二轮真机验证：ESP-03/07/08/09/10（2026-12-22 14:34–15:15，PLQ110 / Android 16 / 2378×1080）

设备已登录并进入世界（露卡之心·营地/树林）。覆盖安装同签名新包后游戏数据与登录态保留；`scripts/build.ps1` 全量构建通过，产物 `dist/petit-pro.apk` sha256 `4203fb37ce83ec2e18dc1cb50619a0ec9a31926e98125ad3242f92f389306d12`（`libmain.so` 92,248 B，`classes.dex` 75,728 B）。

| 项目 | 结果 |
|---|---|
| 安装（`deploy.ps1 -NoStart`）/ `su` 回退授予 `SYSTEM_ALERT_WINDOW` / 启动 | 通过；`overlay ready: screen=2378x1080 density=3.0 features=8` |
| 旧安装迁移（prefs 预置 `mask=126, esp_on=true`，无迁移标记） | 通过；首次启动后 prefs 落盘 `mask=254`、`mask_tree_added=true`、`mask_tree_added_v2=true`；面板摘要「运行中 · 7 类 · 120m」（玩家关 + 其余 7 类含树木），树木芯片高亮 |
| 冷重启后树木位保持 | 通过；`am force-stop` 冷启后 prefs 仍为 `mask=254`，面板「7 类」、树木芯片高亮，场内继续绘制「树木 [果实 N] · 李树」标签 |
| `esp aux` 绑定日志 | 通过；延迟到分类洪峰后输出 `esp aux: trees=? fruit=0x5f8a58a6a0 drop=0x5f8a58a620 treeTag=0x17 flowerInfo=0x5f8a7c7ff0 flowerCls=0x5f83617630 harvested=0x5f8a7cf240`（首次在 `esp_aux_bind` 内立即打印会被 logd chatty 丢弃，现已改为 1.5s 后由 ESP tick 补打） |
| ESP-03 树木分类 | 通过；10 棵李树全部识别为 `kind=T`；`树木 [果实 1] 李树 6m`、`[果实 2] 李树 1m` 等标签正常绘制；关掉其余类别后只余树木标签（`mask=128` 已写回） |
| ESP-07 果实数量 | 通过；`esp-tree` 实测 `fruit=0/1/2`（guid 273/277/285=2、317/301/297/293=1、257/253/249=0）；标签 `[果实 2]`/`[果实 1]` 橙色 `#FAB441`、`[无果实]` 灰色 `#96A0A5`；未知态 `[果实未知]` 蓝色 `#78B9E6` 的前端分支存在但真机未遇到读取失败 |
| ESP-08 砍伐耗尽隐藏 | 绑定与读数通过：`drop=0x...620` 非空，每棵树 `chops=3`；**未触发隐藏**：当前存档未持有斧头（工具轮只有钓竿/捕虫网，其余槽为空），无法实际砍到 `GetDropCount()==0`，该分支待有斧头的存档复测 |
| ESP-09 花已收获隐藏 | 通过；`esp-plant` 分类 23 株花（`flower=1 crop=0 kind=G`），随后 `esp-flower: guid=461/465/469 harvested=1 hidden=1` 三株已收获花被隐藏；未收获花继续显示为 `采集物 · 白雏菊花苞/白雏菊株`；另一次冷启后三株恢复 `harvested=0`（未见错误隐藏） |
| ESP-10 作物生长中隐藏 | **未触发**：露卡之心当前场景未发现作物实体（`ent:` 采集物仅黄杂草株/白雏菊类/芒草扫把，`esp-plant` 无 `crop=1`）；`GetFlowerInfoByGuid` 与 `IsHarvested` 已绑定，`growingcrop`/`dyingcrop` 标签休眠逻辑待农田/种植场景复测 |

> 真机过程中发现并修复：`EspFeature.onAttach` 初次迁移只写了 `mask_tree_added=true` 而未把补位后的 `mask` 写回 prefs，导致冷重启后树木位丢失；已改为同时写回 `mask` 并使用 `mask_tree_added_v2` 修复已跑过旧迁移的安装。另加 `esp-plant`/`esp-flower`/`esp-crop` 状态变化日志（仅状态变化打印，不刷屏）。

### 6.2 第三轮真机验证：自动作业 autoop v1（2026-12-22 15:53–16:05，PLQ110 / Android 16）

设备已进入世界（露卡之心·营地/花田）。最终安装包含 `AutoOpsFeature` 与原生 `autoop_*` 模块；`overlay ready: ... features=9`。

| 项目 | 结果 |
|---|---|
| 构建 / 安装 / 启动 | 通过。`libmain.so` 107,208 B、`classes.dex` 81,872 B；最终产物 `dist/petit-pro.apk` sha256 `4d00ee4737531e0be053f652c47879274fd268fce320a4ba0bd840f39f562617`（相对测试中间版仅调整卡片提示文案；测试后已验证最终包启动 `overlay ready ... features=9`、默认 `autoop_on=false / mask=7 / autoTool=1`） |
| 悬浮窗新卡片「自动作业」 | 通过。自动化分类下显示「已关闭 · 砍树/采花/收作物 · 范围 20m」；展开后三枚类别芯片（树木/花朵/作物）、「自动切换所需工具」、作业范围滑块、实时「状态」文本均正常；标题栏运行数由 1 变为 2 |
| 配置下发与持久化 | 通过。`setAutoOp on=1 mask=7 dist=20.0 autoTool=1`；点树木/作物/自动工具后依次落盘 `autoop_mask=2`、`autoop_tool=false`，关闭后 `autoop_on=false`；禁用后不再产生 autoop 动作日志；面板实时状态从「自动作业启动中/搜索中」更新为「搜索中 · 树0 花0 作物0」 |
| 绑定初始化 | 通过。`autoop: init attackTree=0x5f8a51ecc0 attackMine=0x5f8a51ed00 equip=0x5f8a588060 firstMake=0x5f8a587260 cfgIds=0x5f8a815130 setRot=0x5f8a7c76e0 axeTag=0x6 simPress=0x5f8a4dfaa0 simPhase=0x5f8a4dfae0 phases=0/1 cutTag=0x37dca385 harvestTag=0x70157a96 kingTag=0x70157a97 playAttack=0x5f8a80c6d0` |
| 自动选目标 / 靠近 / 面向 | 通过。按 ESP 缓存最近的花朵优先；`Locomotion.TryResolveAndSetPosition` 接受后等待位置同步（日志 `move ... route=Locomotion`），部分位置回退 `CsUIUtil.SetEntityPositionByGuid`（`route=SetPosFallback`）；到达 2.5m 内后调 `CsUIUtil.SetEntityRotationByGuid` 转身并等 ~320ms 再派发 |
| ESP-09/自动采花（Return op12） | **通过**。`Request_PlayAttackReq(handler, player, tool=0, target, operation=12, index=0, enabled=true, npc=false, null)` 实测生效：20 秒内对 11 株未收获花发送并全部确认 `esp-flower: harvested=1 hidden=1`（guid 449/457/453/445/441/437/433/513/425/429/509），ESP 随即隐藏已采花；共 14 次调用含 3 次超时重发，无托管异常（`exc=0x0`） |
| 自动切换工具（斧头） | 绑定与查询路径验证：`GetItemCfgIdsByTag(axeTag=0x6)` 返回 `configs=1`，但 `GetFirstToolMakeIdByConfigId` 无可用 make（当前存档未持有斧头），日志 `autoop: tool none owned label=斧头 tag=0x6 configs=1`；`EquipToolByMakeGuid` 实际装备路径因无斧头未触发 |
| 自动砍树（ESP-03 缓存 → Axe.AttackTreeToServer） | 目标选择、缺工具门控与跳过逻辑通过：识别最近树木并进入 `tree needs axe held=1 make=236 tag=0x6 autoTool=1 target=273`；无斧头时 4s 后跳过树木、改做花朵，不阻塞其他类别（修复点）。**实际砍击未触发**：本存档无斧头，`AttackTreeToServer` 调用分支待有斧头存档复测 |
| 自动收作物 | **未触发**：当前场景无 `crop=1` 实体；`harvest`/`harvest_king` 标签和 `SimulateButtonPress` + 60ms 后 `SimulateButtonPhase(ShortUp)` 路径已编译并入调度，待农田/种植场景复测 |

**autoop v1 实现摘要（`src/native/wrapper.c` + `src/java/naiwa/features/AutoOpsFeature.java`）**

- 调度：`nativePump()` 每帧调用 `autoop_tick(now)`；内部 60ms 节拍、目标 GUID 冷却 1.6–1.8s、全局动作间隔 150ms；所有托管调用都在 Android 主线程执行。
- 目标：直接复用 ESP 的 `g_ec` 缓存：树木 `kind='T' && chop_remaining != 0`；花 `kind='G' && trait_flower && !flower_harvested`；作物 `kind='G' && trait_crop && 非 growingcrop/dyingcrop`；每次动作前刷新 `FlowerEntityInfo.IsHarvested` 或作物 live tag，失败或状态不符则跳过。
- 位置/姿态：距目标 > 2.8m（树）或 2.45m（花/作物）时，优先按玩家方向 1.8m/1.5m 传送到目标旁，失败顺时针旋转 8 个方向重试；到达后调用 `CsUIUtil.SetEntityRotationByGuid` 面向目标并等待约 320ms。
- 动作：树 `Axe.AttackTreeToServer(player, target)`（要求手持斧头并存在 `cut` 槽位）；花 `Request_PlayAttackReq(..., operation=12, ...)`；作物 `Interaction.SimulateButtonPress(player, target, harvest/harvest_king, null, false)` 后 60ms `SimulateButtonPhase(target, tag, ShortUp)`。
- 日志：统一 `autoop:` / `autoop-tool:` 前缀，包含绑定初始化、move/face、动作调用与 `exc`、缺少工具/槽位、无目标计数；所有动作只记录 `result UNCONFIRMED`，以实体/状态变化确认为准。
- UI：`AutoOpsFeature` 使用 `nativeSetAutoOp` / `nativeGetAutoOpStatus`；`Overlay` 每 10 个 poll tick 调一次各功能 `onUiTick()` 更新展开卡片的实时状态；不发送任何伪造回包。
