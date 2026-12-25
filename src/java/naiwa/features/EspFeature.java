package naiwa.features;

import android.content.Context;
import android.content.SharedPreferences;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.TextView;

import java.util.Locale;

import naiwa.feature.Feature;
import naiwa.feature.FeatureHost;
import naiwa.ui.UiKit;

/** ESP entity labels: category mask, max distance, name/distance switches. */
public class EspFeature extends Feature {
    public static final int MASK_ALL = 0xFF;
    private static final int MASK_P = 1, MASK_N = 2, MASK_F = 4, MASK_B = 8,
            MASK_I = 16, MASK_D = 32, MASK_G = 64, MASK_T = 128;
    private static final String[] LABELS = {
            "\u73a9\u5bb6", "NPC", "\u9c7c\u7c7b", "\u8d76\u6d77",
            "\u6606\u866b", "\u6389\u843d\u7269", "\u91c7\u96c6\u7269", "\u6811\u6728"
    };
    private static final int[] BITS = {MASK_P, MASK_N, MASK_F, MASK_B, MASK_I, MASK_D, MASK_G, MASK_T};

    private boolean enabled = true;
    private int mask = MASK_ALL;
    private float maxDist = 120f;
    private boolean showNames = true;
    private boolean showDists = true;

    @Override
    public String id() {
        return "esp";
    }

    @Override
    public String title() {
        return "\u5b9e\u4f53\u900f\u89c6";
    }

    @Override
    public String glyph() {
        return "\u89c6";
    }

    @Override
    public String category() {
        return "\u89c6\u89c9";
    }

    @Override
    public String keywords() {
        return "esp xray \u900f\u89c6 \u6807\u8bb0 \u5b9e\u4f53 \u73a9\u5bb6 npc \u9c7c \u6606\u866b \u6389\u843d \u91c7\u96c6 \u6811\u6728 \u679c\u5b9e \u82b1 \u4f5c\u7269 \u8ddd\u79bb";
    }

    @Override
    public int accent() {
        return UiKit.ACCENT;
    }

    public int mask() {
        return mask;
    }

    public float maxDist() {
        return maxDist;
    }

    public boolean showNames() {
        return showNames;
    }

    public boolean showDists() {
        return showDists;
    }

    @Override
    public boolean isEnabled() {
        return enabled;
    }

    @Override
    public void onAttach(FeatureHost host) {
        SharedPreferences sp = host.prefs();
        enabled = sp.getBoolean("esp_on", true);
        mask = sp.getInt("mask", MASK_ALL) & MASK_ALL;
        // One-time migration: existing installs did not have the tree bit (0x80).
        // v2 also repairs installs that ran the first migration without persisting
        // the updated mask (flag was true but the tree bit was still absent).
        if (!sp.getBoolean("mask_tree_added_v2", false)) {
            mask |= MASK_T;
            sp.edit().putInt("mask", mask)
                    .putBoolean("mask_tree_added", true)
                    .putBoolean("mask_tree_added_v2", true)
                    .apply();
        }
        maxDist = sp.getFloat("dist", 120f);
        if (maxDist < 25f) maxDist = 25f;
        if (maxDist > 300f) maxDist = 300f;
        showNames = sp.getBoolean("names", true);
        showDists = sp.getBoolean("dists", true);
        host.setEspMask(mask);
        host.setEspDist(maxDist);
    }

    @Override
    public void setEnabled(boolean enabled, FeatureHost host) {
        this.enabled = enabled;
        host.prefs().edit().putBoolean("esp_on", enabled).apply();
        host.notifyFeatureChanged(this);
    }

    @Override
    public String badge(FeatureHost host) {
        return enabled ? "\u8fd0\u884c\u4e2d" : "\u5df2\u5173\u95ed";
    }

    @Override
    public String subtitle(FeatureHost host) {
        if (!enabled) return "\u5df2\u5173\u95ed \u00b7 \u6253\u5f00\u540e\u5728\u5b9e\u4f53\u4e0a\u663e\u793a\u6807\u7b7e";
        return String.format(Locale.US, "\u8fd0\u884c\u4e2d \u00b7 %d \u7c7b \u00b7 %.0fm \u5185\u663e\u793a\u6807\u7b7e", countMask(mask), maxDist);
    }

    private static int countMask(int m) {
        int n = 0;
        for (int b : BITS) if ((m & b) != 0) n++;
        return n;
    }

    @Override
    public void buildBody(final FeatureHost host, LinearLayout body) {
        final Context c = host.context();
        final int accent = accent();
        final int dp = host.dp(1f);

        body.addView(section(c, "\u663e\u793a\u7c7b\u522b"));

        final TextView[] chips = new TextView[LABELS.length];
        LinearLayout row1 = new LinearLayout(c);
        row1.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout row2 = new LinearLayout(c);
        row2.setOrientation(LinearLayout.HORIZONTAL);
        for (int i = 0; i < LABELS.length; i++) {
            final int idx = i;
            final TextView chip = UiKit.text(c, LABELS[i], 12.5f, UiKit.TEXT);
            chip.setGravity(android.view.Gravity.CENTER);
            chip.setClickable(true);
            chip.setSingleLine(true);
            chip.setOnClickListener(new View.OnClickListener() {
                public void onClick(View v) {
                    mask ^= BITS[idx];
                    host.prefs().edit().putInt("mask", mask).apply();
                    host.setEspMask(mask);
                    styleChip(c, chip, (mask & BITS[idx]) != 0, accent);
                    host.notifyFeatureChanged(EspFeature.this);
                }
            });
            styleChip(c, chip, (mask & BITS[idx]) != 0, accent);
            chips[i] = chip;
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, host.dp(36f), 1f);
            lp.leftMargin = (i == 0 || i == 4) ? 0 : host.dp(3f);
            lp.rightMargin = host.dp(3f);
            lp.topMargin = host.dp(4f);
            if (i < 4) row1.addView(chip, lp);
            else row2.addView(chip, lp);
        }
        body.addView(row1, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        body.addView(row2, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        // ---- max distance ----
        LinearLayout distHeader = new LinearLayout(c);
        distHeader.setOrientation(LinearLayout.HORIZONTAL);
        distHeader.setGravity(android.view.Gravity.CENTER_VERTICAL);
        TextView distTitle = UiKit.text(c, "\u6700\u8fdc\u663e\u793a\u8ddd\u79bb", 12.5f, UiKit.TEXT_DIM);
        final TextView distValue = UiKit.text(c, String.format(Locale.US, "%.0f m", maxDist), 12.5f, accent);
        distValue.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        LinearLayout.LayoutParams dhLp = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f);
        dhLp.topMargin = host.dp(10f);
        distHeader.addView(distTitle, dhLp);
        distHeader.addView(distValue);
        body.addView(distHeader);

        SeekBar distBar = new SeekBar(c);
        distBar.setMax(275);
        distBar.setProgress((int) Math.max(0f, Math.min(275f, maxDist - 25f)));
        UiKit.styleSeekBar(distBar, accent);
        distBar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            public void onProgressChanged(SeekBar bar, int progress, boolean fromUser) {
                if (!fromUser) return;
                maxDist = 25f + progress;
                distValue.setText(String.format(Locale.US, "%.0f m", maxDist));
                host.setEspDist(maxDist);
                host.prefs().edit().putFloat("dist", maxDist).apply();
                host.notifyFeatureChanged(EspFeature.this);
            }

            public void onStartTrackingTouch(SeekBar bar) { }

            public void onStopTrackingTouch(SeekBar bar) { }
        });
        body.addView(distBar, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        // ---- name / distance label toggles ----
        LinearLayout optRow = new LinearLayout(c);
        optRow.setOrientation(LinearLayout.HORIZONTAL);
        final TextView nameChip = UiKit.text(c, "\u663e\u793a\u540d\u5b57", 12.5f, UiKit.TEXT);
        final TextView distChip = UiKit.text(c, "\u663e\u793a\u8ddd\u79bb", 12.5f, UiKit.TEXT);
        for (TextView chip : new TextView[]{nameChip, distChip}) {
            chip.setGravity(android.view.Gravity.CENTER);
            chip.setClickable(true);
            chip.setSingleLine(true);
        }
        styleChip(c, nameChip, showNames, accent);
        styleChip(c, distChip, showDists, accent);
        nameChip.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                showNames = !showNames;
                host.prefs().edit().putBoolean("names", showNames).apply();
                styleChip(c, nameChip, showNames, accent);
            }
        });
        distChip.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                showDists = !showDists;
                host.prefs().edit().putBoolean("dists", showDists).apply();
                styleChip(c, distChip, showDists, accent);
            }
        });
        LinearLayout.LayoutParams olp1 = new LinearLayout.LayoutParams(0, host.dp(36f), 1f);
        olp1.topMargin = host.dp(8f);
        olp1.rightMargin = host.dp(4f);
        LinearLayout.LayoutParams olp2 = new LinearLayout.LayoutParams(0, host.dp(36f), 1f);
        olp2.topMargin = host.dp(8f);
        olp2.leftMargin = host.dp(4f);
        optRow.addView(nameChip, olp1);
        optRow.addView(distChip, olp2);
        body.addView(optRow, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        TextView hint = UiKit.text(c,
                "\u6807\u7b7e\u6309\u7c7b\u522b\u7740\u8272\uff0c\u53ea\u7ed8\u5236\u6700\u8fd1\u4e14\u5728\u8ddd\u79bb\u8303\u56f4\u5185\u7684\u5b9e\u4f53\u3002\n\u8ddd\u79bb\u8d8a\u8fdc\u6807\u7b7e\u8d8a\u5c0f\u8d8a\u6de1\u3002",
                11f, UiKit.TEXT_FAINT);
        hint.setLineSpacing(host.dp(3f), 1f);
        LinearLayout.LayoutParams hlp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        hlp.topMargin = host.dp(10f);
        body.addView(hint, hlp);
    }

    private static void styleChip(Context c, TextView tv, boolean on, int accent) {
        UiKit.styleChip(c, tv, on, accent, UiKit.dp(c, 10f));
    }

    private static TextView section(Context c, String s) {
        TextView tv = UiKit.text(c, s, 11f, UiKit.TEXT_FAINT);
        tv.setLetterSpacing(0.06f);
        return tv;
    }
}
