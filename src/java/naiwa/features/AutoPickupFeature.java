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

/** Auto pickup of nearby drops (D) and collectibles (G) through the native pickup request. */
public class AutoPickupFeature extends Feature {
    private boolean enabled = false;
    private float dist = 15f;
    private int delay = 200;

    @Override
    public String id() {
        return "pickup";
    }

    @Override
    public String title() {
        return "\u81ea\u52a8\u62fe\u53d6";
    }

    @Override
    public String glyph() {
        return "\u62fe";
    }

    @Override
    public String category() {
        return "\u81ea\u52a8\u5316";
    }

    @Override
    public String keywords() {
        return "auto pickup collect \u81ea\u52a8 \u62fe\u53d6 \u6370\u53d6 \u6389\u843d\u7269 \u91c7\u96c6\u7269 \u6389\u843d \u91c7\u96c6";
    }

    @Override
    public int accent() {
        return UiKit.ACCENT_CORAL;
    }

    @Override
    public boolean isEnabled() {
        return enabled;
    }

    @Override
    public void onAttach(FeatureHost host) {
        SharedPreferences sp = host.prefs();
        enabled = sp.getBoolean("auto_on", false);
        dist = sp.getFloat("auto_dist", 15f);
        if (dist < 5f) dist = 5f;
        if (dist > 300f) dist = 300f;
        delay = sp.getInt("auto_delay", 200);
        host.setAuto(enabled ? 1 : 0, dist, delay);
    }

    @Override
    public void setEnabled(boolean enabled, FeatureHost host) {
        this.enabled = enabled;
        host.prefs().edit().putBoolean("auto_on", enabled).apply();
        host.setAuto(enabled ? 1 : 0, dist, delay);
        host.notifyFeatureChanged(this);
    }

    @Override
    public String badge(FeatureHost host) {
        return enabled ? "\u8fd0\u884c\u4e2d" : "\u5df2\u5173\u95ed";
    }

    @Override
    public String subtitle(FeatureHost host) {
        if (enabled) {
            return String.format(Locale.US, "\u8fd0\u884c\u4e2d \u00b7 \u62fe\u53d6\u8303\u56f4 %.0fm \u00b7 \u6389\u843d\u7269/\u91c7\u96c6\u7269", dist);
        }
        return String.format(Locale.US, "\u5df2\u5173\u95ed \u00b7 \u8303\u56f4 %.0fm \u00b7 \u81ea\u52a8\u62fe\u53d6\u9644\u8fd1\u6389\u843d\u4e0e\u91c7\u96c6\u7269", dist);
    }

    @Override
    public void buildBody(final FeatureHost host, LinearLayout body) {
        final Context c = host.context();
        final int accent = accent();

        LinearLayout head = new LinearLayout(c);
        head.setOrientation(LinearLayout.HORIZONTAL);
        head.setGravity(Gravity.CENTER_VERTICAL);
        TextView label = UiKit.text(c, "\u62fe\u53d6\u8303\u56f4", 12.5f, UiKit.TEXT_DIM);
        final TextView valueTv = UiKit.text(c, String.format(Locale.US, "%.0f m", dist), 13f, accent);
        valueTv.setTypeface(Typeface.DEFAULT_BOLD);
        head.addView(label, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        head.addView(valueTv);
        body.addView(head, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        SeekBar bar = new SeekBar(c);
        bar.setMax(295);
        bar.setProgress((int) Math.max(0f, Math.min(295f, dist - 5f)));
        UiKit.styleSeekBar(bar, accent);
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            public void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser) {
                if (!fromUser) return;
                dist = 5f + progress;
                valueTv.setText(String.format(Locale.US, "%.0f m", dist));
                host.setAuto(enabled ? 1 : 0, dist, delay);
                host.prefs().edit().putFloat("auto_dist", dist).apply();
                host.notifyFeatureChanged(AutoPickupFeature.this);
            }

            public void onStartTrackingTouch(SeekBar seekBar) { }

            public void onStopTrackingTouch(SeekBar seekBar) { }
        });
        body.addView(bar, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        TextView hint = UiKit.text(c,
                "\u81ea\u52a8\u62fe\u53d6\u9644\u8fd1\u7684\u6389\u843d\u7269 (D) \u4e0e\u91c7\u96c6\u7269 (G)\u3002\n\u5bf9\u9c7c\u7c7b\u3001\u6606\u866b\u3001\u8d76\u6d77\u751f\u7269\u65e0\u6548\u3002",
                11f, UiKit.TEXT_FAINT);
        hint.setLineSpacing(host.dp(3f), 1f);
        LinearLayout.LayoutParams hlp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        hlp.topMargin = host.dp(10f);
        body.addView(hint, hlp);
    }
}
