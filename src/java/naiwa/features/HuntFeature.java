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
 * Shared card for the three native hunting helpers:
 * kind 0 = auto reel, kind 1 = insect net, kind 2 = sea-hunting (pliers).
 */
public class HuntFeature extends Feature {
    private final int kind;
    private final String id;
    private final String title;
    private final String glyph;
    private final String keywords;
    private final String hint;
    private final int accent;
    private final float defaultDist;

    private boolean enabled = false;
    private float dist;

    public HuntFeature(int kind, String id, String title, String glyph, String keywords,
                       String hint, int accent, float defaultDist) {
        this.kind = kind;
        this.id = id;
        this.title = title;
        this.glyph = glyph;
        this.keywords = keywords;
        this.hint = hint;
        this.accent = accent;
        this.defaultDist = defaultDist;
        this.dist = defaultDist;
    }

    @Override
    public String id() {
        return id;
    }

    @Override
    public String title() {
        return title;
    }

    @Override
    public String glyph() {
        return glyph;
    }

    @Override
    public String category() {
        return "\u81ea\u52a8\u5316";
    }

    @Override
    public String keywords() {
        return keywords;
    }

    @Override
    public int accent() {
        return accent;
    }

    @Override
    public boolean isEnabled() {
        return enabled;
    }

    @Override
    public void onAttach(FeatureHost host) {
        SharedPreferences sp = host.prefs();
        enabled = sp.getBoolean("hunt_" + id + "_on", false);
        dist = sp.getFloat("hunt_" + id + "_dist", defaultDist);
        if (dist < 2f) dist = 2f;
        if (dist > 60f) dist = 60f;
        host.setHuntKind(kind, enabled ? 1 : 0, dist);
    }

    @Override
    public void setEnabled(boolean enabled, FeatureHost host) {
        this.enabled = enabled;
        host.prefs().edit().putBoolean("hunt_" + id + "_on", enabled).apply();
        host.setHuntKind(kind, enabled ? 1 : 0, dist);
        host.notifyFeatureChanged(this);
    }

    @Override
    public String badge(FeatureHost host) {
        return enabled ? "\u8fd0\u884c\u4e2d" : "\u5df2\u5173\u95ed";
    }

    @Override
    public String subtitle(FeatureHost host) {
        if (kind == 0) {
            return enabled
                    ? String.format(Locale.US, "\u8fd0\u884c\u4e2d \u00b7 \u8303\u56f4 %.0fm \u00b7 \u9760\u8fd1\u76f4\u63a5\u6293 / \u6536\u6746", dist)
                    : "\u5df2\u5173\u95ed \u00b7 \u9700\u624b\u6301\u9c7c\u7aff\uff0c\u81ea\u52a8\u9760\u8fd1\u76ee\u6807\u9c7c";
        }
        return String.format(Locale.US, "%s \u00b7 \u8303\u56f4 %.0fm \u00b7 %s",
                enabled ? "\u8fd0\u884c\u4e2d" : "\u5df2\u5173\u95ed", dist,
                kind == 1 ? "\u81ea\u52a8\u5207\u7f51 + \u9760\u8fd1\u6355\u866b" : "\u81ea\u52a8\u9760\u8fd1\u8d76\u6d77");
    }

    @Override
    public void buildBody(final FeatureHost host, LinearLayout body) {
        final Context c = host.context();
        final int accentColor = accent();

        LinearLayout head = new LinearLayout(c);
        head.setOrientation(LinearLayout.HORIZONTAL);
        head.setGravity(Gravity.CENTER_VERTICAL);
        TextView label = UiKit.text(c, "\u641c\u7d22 / \u63a5\u8fd1\u8303\u56f4", 12.5f, UiKit.TEXT_DIM);
        final TextView valueTv = UiKit.text(c, String.format(Locale.US, "%.0f m", dist), 13f, accentColor);
        valueTv.setTypeface(Typeface.DEFAULT_BOLD);
        head.addView(label, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        head.addView(valueTv);
        body.addView(head, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        SeekBar bar = new SeekBar(c);
        bar.setMax(58);
        bar.setProgress((int) Math.max(0f, Math.min(58f, dist - 2f)));
        UiKit.styleSeekBar(bar, accentColor);
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            public void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser) {
                if (!fromUser) return;
                dist = 2f + progress;
                valueTv.setText(String.format(Locale.US, "%.0f m", dist));
                host.setHuntKind(kind, enabled ? 1 : 0, dist);
                host.prefs().edit().putFloat("hunt_" + id + "_dist", dist).apply();
                host.notifyFeatureChanged(HuntFeature.this);
            }

            public void onStartTrackingTouch(SeekBar seekBar) { }

            public void onStopTrackingTouch(SeekBar seekBar) { }
        });
        body.addView(bar, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        TextView tip = UiKit.text(c, hint, 11f, UiKit.TEXT_FAINT);
        tip.setLineSpacing(host.dp(3f), 1f);
        LinearLayout.LayoutParams hlp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        hlp.topMargin = host.dp(10f);
        body.addView(tip, hlp);
    }
}
