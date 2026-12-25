package naiwa.features;

import android.content.Context;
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

/** Time scale slider 0.25x - 5.0x with presets, apply, pause and reset. */
public class TimeScaleFeature extends Feature {
    private static final float MIN = 0.25f;
    private static final float MAX = 5.0f;
    private static final float[] PRESETS = {0.5f, 1.0f, 2.0f, 3.0f, 5.0f};

    private float sliderVal = 1.0f;
    private float applied = 1.0f;

    private TextView valueTv;
    private SeekBar bar;
    private TextView[] presetChips;

    @Override
    public String id() {
        return "time";
    }

    @Override
    public String title() {
        return "\u65f6\u95f4\u500d\u7387";
    }

    @Override
    public String glyph() {
        return "\u65f6";
    }

    @Override
    public String category() {
        return "\u4e16\u754c";
    }

    @Override
    public String keywords() {
        return "time scale speed \u65f6\u95f4 \u500d\u901f \u500d\u7387 \u6682\u505c \u51cf\u901f \u52a0\u901f";
    }

    @Override
    public int accent() {
        return UiKit.ACCENT_AMBER;
    }

    @Override
    public boolean hasToggle() {
        return false;
    }

    @Override
    public boolean isEnabled() {
        return applied != 1.0f;
    }

    @Override
    public boolean isActive(FeatureHost host) {
        return Math.abs(applied - 1.0f) > 0.0001f;
    }

    @Override
    public void onAttach(FeatureHost host) {
        sliderVal = 1.0f;
        applied = 1.0f;
    }

    @Override
    public String badge(FeatureHost host) {
        if (applied <= 0.0001f) return "\u5df2\u6682\u505c";
        return String.format(Locale.US, "%.2fx", applied);
    }

    @Override
    public String subtitle(FeatureHost host) {
        if (applied <= 0.0001f) return "\u5f53\u524d\u5df2\u6682\u505c \u00b7 \u70b9\u300c\u6062\u590d 1.00x\u300d\u7ee7\u7eed";
        if (Math.abs(applied - 1.0f) > 0.0001f) {
            return String.format(Locale.US, "\u5f53\u524d %.2fx \u00b7 \u62d6\u52a8\u6ed1\u5757\u540e\u70b9\u5e94\u7528", applied);
        }
        return "\u5f53\u524d 1.00x \u00b7 \u8c03\u6574\u6e38\u620f\u5185\u65f6\u95f4\u6d41\u901f";
    }

    private static int progressOf(float v) {
        float t = (v - MIN) / (MAX - MIN);
        if (t < 0f) t = 0f;
        if (t > 1f) t = 1f;
        return Math.round(t * 1000f);
    }

    private static float valueOf(int progress) {
        return MIN + progress * ((MAX - MIN) / 1000f);
    }

    @Override
    public void buildBody(final FeatureHost host, LinearLayout body) {
        final Context c = host.context();
        final int accent = accent();

        LinearLayout head = new LinearLayout(c);
        head.setOrientation(LinearLayout.HORIZONTAL);
        head.setGravity(Gravity.CENTER_VERTICAL);
        TextView label = UiKit.text(c, "\u76ee\u6807\u500d\u7387", 12.5f, UiKit.TEXT_DIM);
        valueTv = UiKit.text(c, String.format(Locale.US, "%.2fx", sliderVal), 13f, accent);
        valueTv.setTypeface(Typeface.DEFAULT_BOLD);
        head.addView(label, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        head.addView(valueTv);
        body.addView(head, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        bar = new SeekBar(c);
        bar.setMax(1000);
        bar.setProgress(progressOf(sliderVal));
        UiKit.styleSeekBar(bar, accent);
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            public void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser) {
                if (!fromUser) return;
                sliderVal = valueOf(progress);
                if (valueTv != null) valueTv.setText(String.format(Locale.US, "%.2fx", sliderVal));
                refreshPresetStyles(c, accent);
            }

            public void onStartTrackingTouch(SeekBar seekBar) { }

            public void onStopTrackingTouch(SeekBar seekBar) { }
        });
        body.addView(bar, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        LinearLayout presetRow = new LinearLayout(c);
        presetRow.setOrientation(LinearLayout.HORIZONTAL);
        presetChips = new TextView[PRESETS.length];
        for (int i = 0; i < PRESETS.length; i++) {
            final float preset = PRESETS[i];
            final TextView chip = UiKit.text(c, trimPreset(preset), 12f, UiKit.TEXT);
            chip.setGravity(Gravity.CENTER);
            chip.setClickable(true);
            chip.setSingleLine(true);
            chip.setOnClickListener(new View.OnClickListener() {
                public void onClick(View v) {
                    sliderVal = preset;
                    if (bar != null) bar.setProgress(progressOf(preset));
                    if (valueTv != null) valueTv.setText(String.format(Locale.US, "%.2fx", sliderVal));
                    refreshPresetStyles(c, accent);
                    apply(host, preset);
                }
            });
            presetChips[i] = chip;
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, host.dp(34f), 1f);
            lp.topMargin = host.dp(6f);
            lp.leftMargin = i == 0 ? 0 : host.dp(3f);
            lp.rightMargin = i == PRESETS.length - 1 ? 0 : host.dp(3f);
            presetRow.addView(chip, lp);
        }
        body.addView(presetRow, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        refreshPresetStyles(c, accent);

        LinearLayout actRow = new LinearLayout(c);
        actRow.setOrientation(LinearLayout.HORIZONTAL);
        TextView applyBtn = UiKit.button(c, "\u5e94\u7528", accent, UiKit.TEXT_ON_ACCENT, host.dp(12f), host.dp(42f), 0x55000000, new View.OnClickListener() {
            public void onClick(View v) {
                apply(host, sliderVal);
            }
        });
        TextView pauseBtn = UiKit.button(c, "\u6682\u505c", 0x14FFFFFF, UiKit.TEXT, host.dp(12f), host.dp(42f), 0x33FFFFFF, new View.OnClickListener() {
            public void onClick(View v) {
                if (host != null) {
                    host.action(100, 0f);
                    applied = 0f;
                    host.notifyFeatureChanged(TimeScaleFeature.this);
                }
            }
        });
        TextView normalBtn = UiKit.button(c, "\u6062\u590d 1.00x", 0x14FFFFFF, UiKit.TEXT, host.dp(12f), host.dp(42f), 0x33FFFFFF, new View.OnClickListener() {
            public void onClick(View v) {
                sliderVal = 1.0f;
                if (bar != null) bar.setProgress(progressOf(1.0f));
                if (valueTv != null) valueTv.setText("1.00x");
                refreshPresetStyles(c, accent);
                apply(host, 1.0f);
            }
        });
        LinearLayout.LayoutParams a1 = new LinearLayout.LayoutParams(0, host.dp(42f), 1.15f);
        a1.topMargin = host.dp(10f);
        a1.rightMargin = host.dp(3f);
        LinearLayout.LayoutParams a2 = new LinearLayout.LayoutParams(0, host.dp(42f), 0.9f);
        a2.topMargin = host.dp(10f);
        a2.rightMargin = host.dp(3f);
        a2.leftMargin = host.dp(3f);
        LinearLayout.LayoutParams a3 = new LinearLayout.LayoutParams(0, host.dp(42f), 1.15f);
        a3.topMargin = host.dp(10f);
        a3.leftMargin = host.dp(3f);
        actRow.addView(applyBtn, a1);
        actRow.addView(pauseBtn, a2);
        actRow.addView(normalBtn, a3);
        body.addView(actRow, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        TextView hint = UiKit.text(c,
                "\u5f71\u54cd\u6e38\u620f\u5185\u65f6\u95f4\u6d41\u901f\uff1b\u91cd\u65b0\u8fdb\u5165\u6e38\u620f\u4f1a\u6062\u590d\u4e3a 1.00x\u3002",
                11f, UiKit.TEXT_FAINT);
        hint.setLineSpacing(host.dp(3f), 1f);
        LinearLayout.LayoutParams hlp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        hlp.topMargin = host.dp(10f);
        body.addView(hint, hlp);
    }

    private void apply(FeatureHost host, float value) {
        float v = value;
        if (v < MIN) v = MIN;
        if (v > MAX) v = MAX;
        host.action(100, v);
        applied = v;
        if (host != null) host.notifyFeatureChanged(this);
    }

    private static String trimPreset(float v) {
        if (Math.abs(v - Math.round(v)) < 0.001f) return String.format(Locale.US, "%.0fx", v);
        return String.format(Locale.US, "%.1fx", v);
    }

    private void refreshPresetStyles(Context c, int accent) {
        if (presetChips == null) return;
        for (int i = 0; i < presetChips.length; i++) {
            if (presetChips[i] == null) continue;
            boolean sel = Math.abs(sliderVal - PRESETS[i]) < 0.02f;
            UiKit.styleChip(c, presetChips[i], sel, accent, UiKit.dp(c, 9f));
        }
    }
}
