package naiwa.feature;

import naiwa.features.AutoPickupFeature;
import naiwa.features.AutoOpsFeature;
import naiwa.features.EspFeature;
import naiwa.features.FlightFeature;
import naiwa.features.HuntFeature;
import naiwa.features.TeleportFeature;
import naiwa.features.TimeScaleFeature;
import naiwa.ui.UiKit;

/**
 * The built-in feature list, in display order.
 * Register a new module here (one line) or at runtime via naiwa.Overlay.registerFeature().
 */
public final class Builtins {
    private Builtins() { }

    private static boolean registered = false;

    public static synchronized void registerAll() {
        if (registered) return;
        registered = true;
        add(new EspFeature());
        add(new FlightFeature());
        add(new TimeScaleFeature());
        add(new TeleportFeature());
        add(new AutoPickupFeature());
        add(new AutoOpsFeature());
        add(new HuntFeature(
                0, "autofish", "\u81ea\u52a8\u9493\u9c7c", "\u9493",
                "auto fish fishing reel \u81ea\u52a8 \u9493\u9c7c \u6536\u6746 \u54ac\u94a9 \u9c7c\u7aff",
                "自动靠近并直接抓鱼：手持鱼竿且鱼竿空闲时，自动传送到范围内最近的鱼旁，\n"
                        + "到达后调用 Request_PlayAttackReq 直接抓鱼；已抛竿咬钩（Eat/Struggle）时自动收杆。\n"
                        + "未持鱼竿或未找到鱼时不动作；日志 huntfish: approach / direct attack 可查。",
                UiKit.ACCENT_BLUE, 18f));
        add(new HuntFeature(
                1, "autoinsect", "\u81ea\u52a8\u6355\u866b", "\u6355",
                "auto insect bug net catch \u81ea\u52a8 \u6355\u866b \u866b\u5b50 \u6355\u866b\u7f51",
                "全自动捕虫：未手持捕虫网时，自动从背包查找并切换捕虫网；手持后自动接近范围内\n"
                        + "最近的昆虫（Locomotion 传送，失败回退 SetEntityPositionByGuid），到达 2.8m 内\n"
                        + "调用 InsectNet.GasSendCatchByNetReq 直接抓。未持有捕虫网时不移动；每只冷却 1.6 秒。",
                UiKit.ACCENT_VIOLET, 15f));
        add(new HuntFeature(
                2, "autobeach", "\u81ea\u52a8\u8d76\u6d77", "\u8d76",
                "auto beach sea hunting pliers catch \u81ea\u52a8 \u8d76\u6d77 \u6f5e \u6f5e\u8fb9 \u94b3\u5b50",
                "自动靠近赶海：手持钳子时，自动接近范围内最近的可赶海生物，到达后调用\n"
                        + "SeaHunting.SendSeaHuntingSucceededMsg 直接抓；发送前校验 IsBioBeachCatchable。\n"
                        + "未持钳子时不移动；每只冷却 1.6 秒。",
                UiKit.ACCENT_AMBER, 15f));
    }

    private static void add(Feature f) {
        if (FeatureRegistry.find(f.id()) == null) FeatureRegistry.register(f);
    }
}
