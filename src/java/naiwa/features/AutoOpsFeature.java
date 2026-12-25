package naiwa.features;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Typeface;
import android.view.Gravity;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.TextView;

import java.util.Locale;

import naiwa.feature.Feature;
import naiwa.feature.FeatureHost;
import naiwa.ui.UiKit;

/**
 * Auto operations: target selection comes from the ESP cache, tool check/swap
 * and positioning run on the native main-thread pump.  Classes of work:
 * trees (Axe.AttackTreeToServer), flowers (PlayAttack op 12) and mature crops
 * (Interaction.SimulateButtonPress + ShortUp).
 */
public class AutoOpsFeature extends Feature {
    public static final int MASK_TREE = 1;
    public static final int MASK_FLOWER = 2;
    public static final int MASK_CROP = 4;
    public static final int MASK_ALL = MASK_TREE | MASK_FLOWER | MASK_CROP;

    private boolean enabled = false;
    private int mask = MASK_ALL;
    private float dist = 20f;
    private boolean autoTool = true;

    private TextView statusTv;
    private String lastStatus = "";

    @Override
    public String id() {
        return "autoop";
    }

    @Override
    public String title() {
        return "自动作业";
    }

    @Override
    public String glyph() {
        return "作";
    }

    @Override
    public String category() {
        return "自动化";
    }

    @Override
    public String keywords() {
        return "auto op ops work chop tree flower crop harvest collect 自动 作业 砍树 采花 收花 收获 作物 采集 工具切换 斧头";
    }

    @Override
    public int accent() {
        return UiKit.ACCENT;
    }

    @Override
    public boolean isEnabled() {
        return enabled;
    }

    @Override
    public void onAttach(FeatureHost host) {
        SharedPreferences sp = host.prefs();
        enabled = sp.getBoolean("autoop_on", false);
        mask = sp.getInt("autoop_mask", MASK_ALL) & MASK_ALL;
        dist = sp.getFloat("autoop_dist", 20f);
        if (dist < 2f) dist = 2f;
        if (dist > 60f) dist = 60f;
        autoTool = sp.getBoolean("autoop_tool", true);
        host.setAutoOp(enabled ? 1 : 0, mask, dist, autoTool ? 1 : 0);
    }

    @Override
    public void setEnabled(boolean enabled, FeatureHost host) {
        this.enabled = enabled;
        host.prefs().edit().putBoolean("autoop_on", enabled).apply();
        host.setAutoOp(enabled ? 1 : 0, mask, dist, autoTool ? 1 : 0);
        host.notifyFeatureChanged(this);
    }

    @Override
    public String badge(FeatureHost host) {
        return enabled ? "运行中" : "已关闭";
    }

    private int classCount() {
        int n = 0;
        if ((mask & MASK_TREE) != 0) n++;
        if ((mask & MASK_FLOWER) != 0) n++;
        if ((mask & MASK_CROP) != 0) n++;
        return n;
    }

    @Override
    public String subtitle(FeatureHost host) {
        if (enabled) {
            return String.format(Locale.US, "运行中 · %d 类 · %.0fm · 自动工具 %s",
                    classCount(), dist, autoTool ? "开" : "关");
        }
        return String.format(Locale.US, "已关闭 · 砍树/采花/收作物 · 范围 %.0fm", dist);
    }

    @Override
    public void buildBody(final FeatureHost host, LinearLayout body) {
        final Context c = host.context();
        final int accent = accent();

        TextView classTitle = UiKit.text(c, "作业类别", 11f, UiKit.TEXT_FAINT);
        classTitle.setLetterSpacing(0.06f);
        body.addView(classTitle);

        final String[] labels = {"树木", "花朵", "作物"};
        final int[] bits = {MASK_TREE, MASK_FLOWER, MASK_CROP};
        final TextView[] chips = new TextView[3];
        LinearLayout row = new LinearLayout(c);
        row.setOrientation(LinearLayout.HORIZONTAL);
        for (int i = 0; i < labels.length; i++) {
            final int idx = i;
            final TextView chip = UiKit.text(c, labels[i], 12.5f, UiKit.TEXT);
            chip.setGravity(Gravity.CENTER);
            chip.setClickable(true);
            chip.setSingleLine(true);
            chip.setOnClickListener(new View.OnClickListener() {
                public void onClick(View v) {
                    mask ^= bits[idx];
                    styleChip(c, chip, (mask & bits[idx]) != 0, accent);
                    host.prefs().edit().putInt("autoop_mask", mask).apply();
                    host.setAutoOp(enabled ? 1 : 0, mask, dist, autoTool ? 1 : 0);
                    host.notifyFeatureChanged(AutoOpsFeature.this);
                }
            });
            styleChip(c, chip, (mask & bits[idx]) != 0, accent);
            chips[i] = chip;
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, host.dp(36f), 1f);
            lp.leftMargin = i == 0 ? 0 : host.dp(3f);
            lp.rightMargin = i == 2 ? 0 : host.dp(3f);
            lp.topMargin = host.dp(6f);
            row.addView(chip, lp);
        }
        body.addView(row, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        final TextView toolChip = UiKit.text(c, "自动切换所需工具", 12.5f, UiKit.TEXT);
        toolChip.setGravity(Gravity.CENTER);
        toolChip.setClickable(true);
        toolChip.setSingleLine(true);
        styleChip(c, toolChip, autoTool, accent);
        toolChip.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                autoTool = !autoTool;
                styleChip(c, toolChip, autoTool, accent);
                host.prefs().edit().putBoolean("autoop_tool", autoTool).apply();
                host.setAutoOp(enabled ? 1 : 0, mask, dist, autoTool ? 1 : 0);
                host.notifyFeatureChanged(AutoOpsFeature.this);
            }
        });
        LinearLayout.LayoutParams tlp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, host.dp(36f));
        tlp.topMargin = host.dp(6f);
        body.addView(toolChip, tlp);

        LinearLayout head = new LinearLayout(c);
        head.setOrientation(LinearLayout.HORIZONTAL);
        head.setGravity(Gravity.CENTER_VERTICAL);
        TextView label = UiKit.text(c, "作业范围", 12.5f, UiKit.TEXT_DIM);
        final TextView valueTv = UiKit.text(c, String.format(Locale.US, "%.0f m", dist), 13f, accent);
        valueTv.setTypeface(Typeface.DEFAULT_BOLD);
        LinearLayout.LayoutParams hlp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        hlp.topMargin = host.dp(10f);
        head.addView(label, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        head.addView(valueTv);
        body.addView(head, hlp);

        SeekBar bar = new SeekBar(c);
        bar.setMax(58);
        bar.setProgress((int) Math.max(0f, Math.min(58f, dist - 2f)));
        UiKit.styleSeekBar(bar, accent);
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            public void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser) {
                if (!fromUser) return;
                dist = 2f + progress;
                valueTv.setText(String.format(Locale.US, "%.0f m", dist));
                host.setAutoOp(enabled ? 1 : 0, mask, dist, autoTool ? 1 : 0);
                host.prefs().edit().putFloat("autoop_dist", dist).apply();
                host.notifyFeatureChanged(AutoOpsFeature.this);
            }

            public void onStartTrackingTouch(SeekBar seekBar) { }

            public void onStopTrackingTouch(SeekBar seekBar) { }
        });
        body.addView(bar, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        TextView statusLabel = UiKit.text(c, "状态", 11f, UiKit.TEXT_FAINT);
        statusLabel.setLetterSpacing(0.06f);
        LinearLayout.LayoutParams slp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        slp.topMargin = host.dp(8f);
        body.addView(statusLabel, slp);

        statusTv = UiKit.text(c, lastStatus, 12f, accent);
        statusTv.setSingleLine(true);
        statusTv.setEllipsize(android.text.TextUtils.TruncateAt.END);
        LinearLayout.LayoutParams slp2 = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        slp2.topMargin = host.dp(2f);
        body.addView(statusTv, slp2);

        TextView hint = UiKit.text(c,
                "从实体透视缓存里找最近目标：树木识别为李树等树木后传送到 1.8m 内并转身，手持斧头时调用\n"
                        + "Axe.AttackTreeToServer；花朵用 Request_PlayAttackReq operation 12；成熟作物用\n"
                        + "Interaction.SimulateButtonPress(harvest) + ShortUp。所有操作只算已调用，结果以实体/状态变化为准。\n"
                        + "砍树需要背包里已有斧头；未持有时自动跳过树木几秒，不阻塞花朵与作物。",
                11f, UiKit.TEXT_FAINT);
        hint.setLineSpacing(host.dp(3f), 1f);
        LinearLayout.LayoutParams hintLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        hintLp.topMargin = host.dp(10f);
        body.addView(hint, hintLp);
    }

    @Override
    public void onUiTick(FeatureHost host) {
        if (statusTv == null) return;
        try {
            String s = host.getAutoOpStatus();
            if (s != null && s.length() > 0 && !s.equals(lastStatus)) {
                lastStatus = s;
                statusTv.setText(s);
            }
        } catch (Throwable ignored) {
        }
    }

    private static void styleChip(Context c, TextView tv, boolean on, int accent) {
        UiKit.styleChip(c, tv, on, accent, UiKit.dp(c, 10f));
    }
}
