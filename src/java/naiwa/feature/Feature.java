package naiwa.feature;

import android.widget.LinearLayout;

import java.util.Locale;

/**
 * One entry of the feature list.
 *
 * To add a feature: subclass this in naiwa.features, implement the metadata and
 * buildBody(), then register an instance in Builtins.registerAll() (or call
 * naiwa.Overlay.registerFeature() at runtime). The overlay shell renders the
 * card, switch, search, category filter and persistence-free chrome automatically.
 */
public abstract class Feature {
    private boolean expanded;

    /** Stable unique id, e.g. "esp". Also used as the order key in the registry. */
    public abstract String id();

    /** Card title shown in the feature list. */
    public abstract String title();

    /** One or two characters shown in the colored glyph tile. */
    public abstract String glyph();

    /** Category chip this feature belongs to. */
    public String category() {
        return "通用";
    }

    /** Extra search terms (space separated, lower-case). */
    public String keywords() {
        return "";
    }

    /** Accent color used for the glyph tile, badge, expanded card stroke and body controls. */
    public int accent() {
        return 0xFF63E6A6;
    }

    /** Whether the card header shows an on/off switch. */
    public boolean hasToggle() {
        return true;
    }

    /** Current enabled state (for features with a switch). */
    public boolean isEnabled() {
        return false;
    }

    /** Called when the header switch is flipped. Persist here, notify native, call host.notifyFeatureChanged(this). */
    public void setEnabled(boolean enabled, FeatureHost host) {
    }

    /** True when the feature should be highlighted as running (accent stroke + badge). */
    public boolean isActive(FeatureHost host) {
        return hasToggle() && isEnabled();
    }

    /** Short status pill next to the title, e.g. "运行中" / "已关闭" / "2.00x". */
    public String badge(FeatureHost host) {
        if (!hasToggle()) return "";
        return isEnabled() ? "运行中" : "已关闭";
    }

    /** One-line summary under the title; refreshed whenever notifyFeatureChanged fires. */
    public abstract String subtitle(FeatureHost host);

    /** Build the expandable settings panel. Use UiKit widgets; body is cached by the shell. */
    public abstract void buildBody(FeatureHost host, LinearLayout body);

    /** Called once before the overlay is shown; load prefs and push initial values to native here. */
    public void onAttach(FeatureHost host) {
    }

    /** Called periodically on the UI thread while the overlay is alive (for live status text). */
    public void onUiTick(FeatureHost host) {
    }

    /** Called when unregistering a feature at runtime. */
    public void onDetach(FeatureHost host) {
    }

    public boolean isExpanded() {
        return expanded;
    }

    public void setExpanded(boolean expanded) {
        this.expanded = expanded;
    }

    /** Matches search query against id, title, category and keywords. */
    public boolean matches(String query) {
        if (query == null) return true;
        String q = query.trim().toLowerCase(Locale.ROOT);
        if (q.length() == 0) return true;
        String hay = (id() + " " + title() + " " + category() + " " + keywords()).toLowerCase(Locale.ROOT);
        return hay.contains(q);
    }
}
