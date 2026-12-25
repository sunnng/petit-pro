package naiwa.features;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Typeface;
import android.view.Gravity;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.TextView;

import naiwa.feature.Feature;
import naiwa.feature.FeatureHost;
import naiwa.ui.UiKit;

/** Hover flight: toggle keeps the player pinned at the saved height, buttons step +-1 m. */
public class FlightFeature extends Feature {
    private boolean enabled = false;

    @Override
    public String id() {
        return "fly";
    }

    @Override
    public String title() {
        return "\u98de\u884c\u60ac\u505c";
    }

    @Override
    public String glyph() {
        return "\u98de";
    }

    @Override
    public String category() {
        return "\u89d2\u8272";
    }

    @Override
    public String keywords() {
        return "fly flight hover \u98de\u884c \u60ac\u505c \u4e0a\u5347 \u4e0b\u964d \u5347\u7a7a";
    }

    @Override
    public int accent() {
        return UiKit.ACCENT_BLUE;
    }

    @Override
    public boolean isEnabled() {
        return enabled;
    }

    @Override
    public void onAttach(FeatureHost host) {
        SharedPreferences sp = host.prefs();
        enabled = sp.getBoolean("fly", false);
    }

    @Override
    public void setEnabled(boolean enabled, FeatureHost host) {
        this.enabled = enabled;
        host.prefs().edit().putBoolean("fly", enabled).apply();
        if (!enabled) host.action(203, 0f);
        host.notifyFeatureChanged(this);
    }

    @Override
    public String badge(FeatureHost host) {
        return enabled ? "\u60ac\u505c\u4e2d" : "\u5df2\u5173\u95ed";
    }

    @Override
    public String subtitle(FeatureHost host) {
        if (!enabled) return "\u5df2\u5173\u95ed \u00b7 \u5f00\u542f\u540e\u53ef\u5782\u76f4\u5347\u964d\u5e76\u60ac\u505c";
        return "\u60ac\u505c\u4e2d \u00b7 \u6bcf\u70b9\u4e00\u6b21\u4e0a\u5347/\u4e0b\u964d 1m";
    }

    @Override
    public void buildBody(final FeatureHost host, LinearLayout body) {
        final Context c = host.context();
        final int accent = accent();

        LinearLayout row = new LinearLayout(c);
        row.setOrientation(LinearLayout.HORIZONTAL);

        TextView up = UiKit.button(c, "\u25b2  \u4e0a\u5347 1m", UiKit.withAlpha(accent, 0x24), accent,
                host.dp(12f), host.dp(42f), 0x33FFFFFF, new View.OnClickListener() {
                    public void onClick(View v) {
                        if (!enabled) {
                            host.toast("\u8bf7\u5148\u5f00\u542f\u98de\u884c\u60ac\u505c");
                            return;
                        }
                        host.action(201, 0f);
                    }
                });
        TextView down = UiKit.button(c, "\u25bc  \u4e0b\u964d 1m", UiKit.withAlpha(accent, 0x24), accent,
                host.dp(12f), host.dp(42f), 0x33FFFFFF, new View.OnClickListener() {
                    public void onClick(View v) {
                        if (!enabled) {
                            host.toast("\u8bf7\u5148\u5f00\u542f\u98de\u884c\u60ac\u505c");
                            return;
                        }
                        host.action(202, 0f);
                    }
                });
        LinearLayout.LayoutParams l1 = new LinearLayout.LayoutParams(0, host.dp(42f), 1f);
        l1.rightMargin = host.dp(4f);
        LinearLayout.LayoutParams l2 = new LinearLayout.LayoutParams(0, host.dp(42f), 1f);
        l2.leftMargin = host.dp(4f);
        row.addView(up, l1);
        row.addView(down, l2);
        body.addView(row, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        TextView hint = UiKit.text(c,
                "\u5f00\u542f\u540e\u89d2\u8272\u4f1a\u9501\u5728\u5f53\u524d\u60ac\u505c\u9ad8\u5ea6\uff0c\u53ef\u4ee5\u81ea\u7531\u79fb\u52a8\uff1b\n\u5173\u95ed\u540e\u7531\u91cd\u529b\u81ea\u7136\u4e0b\u843d\u3002",
                11f, UiKit.TEXT_FAINT);
        hint.setLineSpacing(host.dp(3f), 1f);
        hint.setGravity(Gravity.START);
        LinearLayout.LayoutParams hlp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        hlp.topMargin = host.dp(10f);
        body.addView(hint, hlp);
    }
}
