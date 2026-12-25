package naiwa.ui;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.widget.SeekBar;
import android.widget.TextView;

/** Shared visual language for the overlay: colors, shapes and tiny widget factories. */
public final class UiKit {
    private UiKit() { }

    public static final int TEXT         = 0xFFF2F7F5;
    public static final int TEXT_DIM     = 0xFF9DB3AC;
    public static final int TEXT_FAINT   = 0xFF70867F;
    public static final int TEXT_ON_ACCENT = 0xFF0C231B;
    public static final int ACCENT       = 0xFF63E6A6;
    public static final int ACCENT_BLUE  = 0xFF5FC8FF;
    public static final int ACCENT_AMBER = 0xFFFFC966;
    public static final int ACCENT_VIOLET = 0xFFB79CFF;
    public static final int ACCENT_CORAL = 0xFFFF9384;

    public static int dp(Context c, float v) {
        return Math.round(v * c.getResources().getDisplayMetrics().density);
    }

    public static int sp(Context c, float v) {
        return Math.round(v * c.getResources().getDisplayMetrics().scaledDensity);
    }

    public static GradientDrawable rr(int fill, float radiusPx) {
        GradientDrawable g = new GradientDrawable();
        g.setShape(GradientDrawable.RECTANGLE);
        g.setColor(fill);
        g.setCornerRadius(radiusPx);
        return g;
    }

    public static GradientDrawable rrStroke(int fill, int strokeColor, float strokeW, float radiusPx) {
        GradientDrawable g = rr(fill, radiusPx);
        g.setStroke(Math.max(1, Math.round(strokeW)), strokeColor);
        return g;
    }

    public static GradientDrawable grad(int[] colors, GradientDrawable.Orientation o, float radiusPx) {
        GradientDrawable g = new GradientDrawable(o, colors);
        g.setShape(GradientDrawable.RECTANGLE);
        g.setCornerRadius(radiusPx);
        return g;
    }

    public static GradientDrawable grad(int top, int bottom, float radiusPx) {
        return grad(new int[]{top, bottom}, GradientDrawable.Orientation.TOP_BOTTOM, radiusPx);
    }

    public static GradientDrawable gradLR(int left, int right, float radiusPx) {
        return grad(new int[]{left, right}, GradientDrawable.Orientation.LEFT_RIGHT, radiusPx);
    }

    public static Drawable ripple(Drawable content, int rippleColor) {
        return new RippleDrawable(ColorStateList.valueOf(rippleColor), content, null);
    }

    public static int withAlpha(int color, int alpha) {
        return (color & 0x00FFFFFF) | ((alpha & 0xFF) << 24);
    }

    public static int blend(int c1, int c2, float t) {
        if (t < 0f) t = 0f;
        if (t > 1f) t = 1f;
        int a = Math.round(((c1 >>> 24) & 0xFF) * (1f - t) + ((c2 >>> 24) & 0xFF) * t);
        int r = Math.round(((c1 >>> 16) & 0xFF) * (1f - t) + ((c2 >>> 16) & 0xFF) * t);
        int g = Math.round(((c1 >>> 8) & 0xFF) * (1f - t) + ((c2 >>> 8) & 0xFF) * t);
        int b = Math.round((c1 & 0xFF) * (1f - t) + (c2 & 0xFF) * t);
        return (a << 24) | (r << 16) | (g << 8) | b;
    }

    public static TextView text(Context c, CharSequence s, float spSize, int color) {
        TextView tv = new TextView(c);
        tv.setText(s);
        tv.setTextSize(TypedValue.COMPLEX_UNIT_SP, spSize);
        tv.setTextColor(color);
        tv.setIncludeFontPadding(false);
        return tv;
    }

    /** Rounded filled/ghost button implemented as a TextView (no default button chrome). */
    public static TextView button(Context c, String label, int fillColor, int textColor,
                                  float radiusPx, float heightPx, int rippleColor,
                                  View.OnClickListener l) {
        TextView tv = text(c, label, 13f, textColor);
        tv.setGravity(Gravity.CENTER);
        tv.setSingleLine(true);
        tv.setBackground(ripple(rr(fillColor, radiusPx), rippleColor));
        tv.setClickable(true);
        tv.setFocusable(false);
        tv.setMinHeight(Math.round(heightPx));
        tv.setMinWidth(0);
        tv.setMinimumWidth(0);
        tv.setPadding(dp(c, 10f), 0, dp(c, 10f), 0);
        tv.setOnClickListener(l);
        return tv;
    }

    /** Selected / unselected pill chip look, shared by category chips and feature chips. */
    public static void styleChip(Context c, TextView tv, boolean selected, int accent, float radiusPx) {
        int fill = selected ? accent : 0x12FFFFFF;
        int stroke = selected ? accent : 0x22FFFFFF;
        int color = selected ? TEXT_ON_ACCENT : 0xFFD3E0DC;
        tv.setBackground(ripple(rrStroke(fill, stroke, dp(c, 1f), radiusPx), selected ? 0x55000000 : 0x33FFFFFF));
        tv.setTextColor(color);
    }

    public static void styleSeekBar(SeekBar sb, int accent) {
        sb.setSplitTrack(false);
        sb.setProgressTintList(ColorStateList.valueOf(accent));
        sb.setThumbTintList(ColorStateList.valueOf(accent));
        sb.setProgressBackgroundTintList(ColorStateList.valueOf(0x26FFFFFF));
    }

    public static int clamp(int v, int lo, int hi) {
        if (hi < lo) return lo;
        return v < lo ? lo : (v > hi ? hi : v);
    }
}
