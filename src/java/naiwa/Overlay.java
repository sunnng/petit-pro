package naiwa;

import android.animation.ValueAnimator;
import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.text.Editable;
import android.text.InputType;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.util.DisplayMetrics;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.WindowManager;
import android.view.animation.AccelerateInterpolator;
import android.view.animation.DecelerateInterpolator;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.util.ArrayList;
import java.util.Collections;
import java.util.Locale;

import naiwa.feature.Builtins;
import naiwa.feature.Feature;
import naiwa.feature.FeatureHost;
import naiwa.feature.FeatureRegistry;
import naiwa.features.EspFeature;
import naiwa.ui.BallView;
import naiwa.ui.ChevronView;
import naiwa.ui.ToggleView;
import naiwa.ui.UiKit;

/**
 * Floating window shell for Petit Pro.
 *
 * Two overlay windows (plus the ESP canvas):
 *   - BallView: collapsed state, draggable, snaps to the nearest side, badge = active features.
 *   - panel:    expanded feature list (search, category chips, expandable feature cards).
 *
 * Features live in naiwa.features.* and register in naiwa.feature.FeatureRegistry; this class
 * only renders the list and forwards host services / native bridge calls.
 */
public class Overlay implements FeatureHost {
    private static final String TAG = "NaiwaJava";
    private static final String PREFS = "naiwa_prefs";

    private static final Overlay HOST = new Overlay();

    // ---- JNI bridge (signatures must match src/native/wrapper.c) ----
    public static native void nativeAction(int action, float value);

    public static native void nativeAction3(int action, float a, float b, float c);

    public static native String nativeStatus();

    public static native String nativeGetPos();

    public static native String nativeGetEsp();

    public static native void nativeSetEspMask(int mask);

    public static native void nativeSetEspDist(float d);

    public static native void nativeSetAuto(int on, float dist, int delay);

    public static native void nativeSetAutoDrop(int on, int intervalMs);

    public static native void nativeSetHuntKind(int kind, int on, float dist);

    public static native void nativeSetAutoOp(int on, int mask, float dist, int autoTool);

    public static native String nativeGetAutoOpStatus();

    public static native void nativePump();

    // ---- shell state ----
    private static Context ctx;
    private static WindowManager wm;
    private static SharedPreferences sp;
    private static Handler uiHandler;
    private static Runnable pollRunnable;

    private static int screenW = 1080;
    private static int screenH = 2400;
    private static int panelWidth;
    private static int listHeight;
    private static boolean uiReady = false;
    private static boolean featuresAttached = false;

    private static LinearLayout panel;
    private static WindowManager.LayoutParams panelLp;
    private static boolean panelOpen = false;
    private static LinearLayout featureList;
    private static ScrollView featureScroll;
    private static LinearLayout chipRow;
    private static final ArrayList<TextView> chipViews = new ArrayList<TextView>();
    private static final ArrayList<String> chipCats = new ArrayList<String>();
    private static final ArrayList<Card> cards = new ArrayList<Card>();
    private static EditText searchBox;
    private static TextView clearBtn;
    private static TextView activePill;
    private static TextView statusTv;
    private static String searchQuery = "";
    private static String activeCategory = "\u5168\u90e8";

    private static BallView ballView;
    private static WindowManager.LayoutParams ballLp;
    private static ValueAnimator snapAnim;

    private static EspView espView;

    // =====================================================================
    // Entry point called from JNI_OnLoad probe thread
    // =====================================================================

    public static void show() {
        Log.i(TAG, "show() called");
        new Handler(Looper.getMainLooper()).post(new Runnable() {
            public void run() {
                showOnUi();
            }
        });
    }

    /**
     * Runtime extension hook: register a feature after startup.
     * Before startup, registering in Builtins.registerAll() is enough.
     */
    public static boolean registerFeature(final Feature f) {
        if (f == null) return false;
        if (!FeatureRegistry.register(f)) return false;
        try {
            if (featuresAttached && ctx != null) f.onAttach(HOST);
        } catch (Throwable t) {
            Log.e(TAG, "feature onAttach failed: " + f.id(), t);
        }
        if (uiReady && uiHandler != null) {
            uiHandler.post(new Runnable() {
                public void run() {
                    rebuildCategoryChips();
                    rebuildFeatureList();
                    refreshAllHeaders();
                }
            });
        }
        return true;
    }

    public static void refreshFeatureList() {
        if (!uiReady || uiHandler == null) return;
        uiHandler.post(new Runnable() {
            public void run() {
                rebuildCategoryChips();
                rebuildFeatureList();
                refreshAllHeaders();
            }
        });
    }

    // =====================================================================
    // FeatureHost implementation
    // =====================================================================

    @Override
    public Context context() {
        return ctx;
    }

    @Override
    public SharedPreferences prefs() {
        return sp;
    }

    @Override
    public int dp(float dp) {
        return UiKit.dp(ctx, dp);
    }

    @Override
    public void action(int action, float value) {
        nativeAction(action, value);
    }

    @Override
    public void action3(int action, float a, float b, float c) {
        nativeAction3(action, a, b, c);
    }

    @Override
    public String getPos() {
        return nativeGetPos();
    }

    @Override
    public void setEspMask(int mask) {
        nativeSetEspMask(mask);
    }

    @Override
    public void setEspDist(float dist) {
        nativeSetEspDist(dist);
    }

    @Override
    public void setAuto(int on, float dist, int delay) {
        nativeSetAuto(on, dist, delay);
    }

    @Override
    public void setAutoDrop(int on, int intervalMs) {
        nativeSetAutoDrop(on, intervalMs);
    }

    @Override
    public void setHuntKind(int kind, int on, float dist) {
        nativeSetHuntKind(kind, on, dist);
    }

    @Override
    public void setAutoOp(int on, int mask, float dist, int autoTool) {
        nativeSetAutoOp(on, mask, dist, autoTool);
    }

    @Override
    public String getAutoOpStatus() {
        return nativeGetAutoOpStatus();
    }

    @Override
    public void setPanelFocusable(boolean focusable) {
        makeEditable(focusable);
    }

    @Override
    public void hideKeyboard() {
        hideKeyboardInternal();
    }

    @Override
    public void showKeyboard(View v) {
        showKeyboardInternal(v);
    }

    @Override
    public void notifyFeatureChanged(Feature f) {
        refreshAllHeaders();
    }

    @Override
    public void toast(String msg) {
        try {
            Toast.makeText(ctx, msg, Toast.LENGTH_SHORT).show();
        } catch (Throwable ignored) {
        }
    }

    private static int px(float dp) {
        return HOST.dp(dp);
    }

    private static int clamp(int v, int lo, int hi) {
        return UiKit.clamp(v, lo, hi);
    }

    // =====================================================================
    // Startup
    // =====================================================================

    private static Context getContext() {
        try {
            Class<?> at = Class.forName("android.app.ActivityThread");
            Object app = at.getMethod("currentApplication").invoke(null);
            if (app instanceof Context) return (Context) app;
        } catch (Throwable t) {
            Log.e(TAG, "getContext failed", t);
        }
        return null;
    }

    private static void showOnUi() {
        try {
            if (ctx == null) ctx = getContext();
            if (ctx == null) {
                Log.e(TAG, "no context");
                return;
            }
            if (sp == null) sp = ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
            if (wm == null) wm = (WindowManager) ctx.getSystemService(Context.WINDOW_SERVICE);
            if (uiHandler == null) uiHandler = new Handler(Looper.getMainLooper());
            if (wm == null) {
                Log.e(TAG, "no window manager");
                return;
            }

            DisplayMetrics dm = new DisplayMetrics();
            wm.getDefaultDisplay().getRealMetrics(dm);
            screenW = dm.widthPixels;
            screenH = dm.heightPixels;

            Builtins.registerAll();
            if (!featuresAttached) {
                featuresAttached = true;
                FeatureRegistry.attachAll(HOST);
            }

            if (!uiReady) {
                // Window order: ESP canvas at the bottom, then ball (collapsed) / panel (expanded).
                addEspOverlay();
                attachBall();
                attachPanel();
                uiReady = true;
            }

            refreshAllHeaders();
            startPolling();
            Log.i(TAG, "overlay ready: screen=" + screenW + "x" + screenH
                    + " density=" + dm.density + " features=" + FeatureRegistry.size());
        } catch (Throwable t) {
            Log.e(TAG, "showOnUi failed", t);
        }
    }

    // =====================================================================
    // ESP canvas
    // =====================================================================

    private static String kindZh(String kind) {
        if ("P".equals(kind)) return "\u73a9\u5bb6";
        if ("N".equals(kind)) return "NPC";
        if ("F".equals(kind)) return "\u9c7c\u7c7b";
        if ("B".equals(kind)) return "\u8d76\u6d77";
        if ("I".equals(kind)) return "\u6606\u866b";
        if ("D".equals(kind)) return "\u6389\u843d\u7269";
        if ("G".equals(kind)) return "\u91c7\u96c6\u7269";
        if ("T".equals(kind)) return "\u6811\u6728";
        return kind;
    }

    private static int kindColor(String kind, int fruit) {
        if ("P".equals(kind)) return 0xFFFF5C68;
        if ("N".equals(kind)) return 0xFF5CE68A;
        if ("D".equals(kind)) return 0xFF4FC3FF;
        if ("F".equals(kind)) return 0xFF4FE8E0;
        if ("B".equals(kind)) return 0xFFFFA64D;
        if ("I".equals(kind)) return 0xFFFF6BE0;
        if ("G".equals(kind)) return 0xFFFFE066;
        if ("T".equals(kind)) {
            if (fruit > 0) return 0xFFFAB441;
            if (fruit == 0) return 0xFF96A0A5;
            return 0xFF78B9E6;
        }
        return 0xFFF2F7F5;
    }

    private static int kindBit(String kind) {
        if ("P".equals(kind)) return 1;
        if ("N".equals(kind)) return 2;
        if ("F".equals(kind)) return 4;
        if ("B".equals(kind)) return 8;
        if ("I".equals(kind)) return 16;
        if ("D".equals(kind)) return 32;
        if ("G".equals(kind)) return 64;
        if ("T".equals(kind)) return 128;
        return 0;
    }

    private static String treeFruitZh(int fruit) {
        if (fruit > 0) return "\u679c\u5b9e " + fruit;
        if (fruit == 0) return "\u65e0\u679c\u5b9e";
        return "\u679c\u5b9e\u672a\u77e5";
    }

    static class EspView extends View {
        private final Paint bgPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint ringPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint dotPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private float density = 3f;
        private float scaledDensity = 3f;

        EspView(Context c) {
            super(c);
            DisplayMetrics dm = c.getResources().getDisplayMetrics();
            density = dm.density;
            scaledDensity = dm.scaledDensity;
            bgPaint.setStyle(Paint.Style.FILL);
            ringPaint.setStyle(Paint.Style.STROKE);
            dotPaint.setStyle(Paint.Style.FILL);
            textPaint.setStyle(Paint.Style.FILL);
            textPaint.setTypeface(Typeface.DEFAULT_BOLD);
            textPaint.setTextAlign(Paint.Align.LEFT);
        }

        @Override
        protected void onDraw(Canvas canvas) {
            Feature f = FeatureRegistry.find("esp");
            if (!(f instanceof EspFeature)) return;
            EspFeature esp = (EspFeature) f;
            if (!esp.isEnabled()) return;

            String data;
            try {
                data = nativeGetEsp();
            } catch (Throwable t) {
                return;
            }
            if (data == null || data.length() == 0) return;

            float w = getWidth();
            float h = getHeight();
            float d = density;
            float textPx = 12f * scaledDensity;
            textPaint.setTextSize(textPx);
            float padH = 9f * d;
            float padV = 6f * d;
            float dotR = 3.4f * d;
            float gap = 6f * d;
            float margin = 4f * d;
            Paint.FontMetrics fm = textPaint.getFontMetrics();
            float bh = textPx + padV * 2f;
            float baselineOffset = bh / 2f - (fm.ascent + fm.descent) / 2f;

            String[] lines = data.split("\n");
            for (int i = 0; i < lines.length; i++) {
                String line = lines[i].trim();
                if (line.length() == 0) continue;
                String[] p = line.split(" ", 9);
                if (p.length < 9) continue;
                try {
                    String kind = p[2];
                    if ((esp.mask() & kindBit(kind)) == 0) continue;
                    float x = Float.parseFloat(p[0]) * w;
                    float y = (1f - Float.parseFloat(p[1])) * h;
                    float dist = Float.parseFloat(p[3]);
                    int fruit = Integer.parseInt(p[7]);
                    String name = esp.showNames() ? p[8].trim() : "";
                    if (name.length() == 0) name = "";
                    String label = kindZh(kind);
                    if ("T".equals(kind)) label = label + "  [" + treeFruitZh(fruit) + "]";
                    if (name.length() > 0) label = label + "  \u00b7  " + name;
                    if (esp.showDists()) label = label + "  " + Math.round(dist) + "m";

                    float tw = textPaint.measureText(label);
                    float bw = padH * 2f + dotR * 2f + gap + tw;
                    float lx = x + 8f * d;
                    float ly = y - bh - 5f * d;
                    if (lx + bw > w - margin) lx = x - bw - 8f * d;
                    if (lx < margin) lx = margin;
                    if (ly < margin) ly = y + 10f * d;
                    if (ly + bh > h - margin) ly = h - bh - margin;

                    int accent = kindColor(kind, fruit);
                    float radius = bh / 2f;
                    bgPaint.setColor(0xD90B1412);
                    canvas.drawRoundRect(lx, ly, lx + bw, ly + bh, radius, radius, bgPaint);
                    ringPaint.setColor(UiKit.withAlpha(accent, 0x88));
                    ringPaint.setStrokeWidth(1.1f * d);
                    canvas.drawRoundRect(lx, ly, lx + bw, ly + bh, radius, radius, ringPaint);
                    dotPaint.setColor(accent);
                    canvas.drawCircle(lx + padH + dotR, ly + bh / 2f, dotR, dotPaint);
                    textPaint.setColor(0xFFF2F7F5);
                    canvas.drawText(label, lx + padH + dotR * 2f + gap, ly + baselineOffset, textPaint);
                } catch (Throwable ignored) {
                }
            }
        }
    }

    private static void addEspOverlay() {
        if (espView != null) return;
        try {
            espView = new EspView(ctx);
            WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
                    WindowManager.LayoutParams.MATCH_PARENT,
                    WindowManager.LayoutParams.MATCH_PARENT,
                    WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
                    WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                            | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
                            | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
                            | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
                    PixelFormat.TRANSLUCENT);
            lp.gravity = Gravity.TOP | Gravity.START;
            wm.addView(espView, lp);
            Log.i(TAG, "esp overlay added");
        } catch (Throwable t) {
            Log.e(TAG, "esp overlay failed", t);
        }
    }

    // =====================================================================
    // Floating ball
    // =====================================================================

    private static void attachBall() {
        if (ballView != null) return;
        try {
            final int ballSize = px(64f);
            ballView = new BallView(ctx);
            ballLp = new WindowManager.LayoutParams(
                    ballSize, ballSize,
                    WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
                    WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                            | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN,
                    PixelFormat.TRANSLUCENT);
            ballLp.gravity = Gravity.TOP | Gravity.START;

            int edge = px(6f);
            int minY = px(8f);
            int maxY = Math.max(minY, screenH - ballSize - px(8f));
            int defX = screenW - ballSize - edge;
            int defY = (int) (screenH * 0.58f);
            ballLp.x = clamp(sp.getInt("ball_x", defX), edge, Math.max(edge, screenW - ballSize - edge));
            ballLp.y = clamp(sp.getInt("ball_y", defY), minY, maxY);

            ballView.setOnTouchListener(new View.OnTouchListener() {
                private final int slop = ViewConfiguration.get(ctx).getScaledTouchSlop();
                private float downRawX, downRawY;
                private int startX, startY;
                private boolean dragging;

                public boolean onTouch(View v, MotionEvent e) {
                    switch (e.getActionMasked()) {
                        case MotionEvent.ACTION_DOWN:
                            if (snapAnim != null) {
                                snapAnim.cancel();
                                snapAnim = null;
                            }
                            downRawX = e.getRawX();
                            downRawY = e.getRawY();
                            startX = ballLp.x;
                            startY = ballLp.y;
                            dragging = false;
                            ballView.animate().cancel();
                            ballView.animate().scaleX(0.93f).scaleY(0.93f).setDuration(90).start();
                            return true;
                        case MotionEvent.ACTION_MOVE: {
                            float dx = e.getRawX() - downRawX;
                            float dy = e.getRawY() - downRawY;
                            if (!dragging && (Math.abs(dx) > slop || Math.abs(dy) > slop)) dragging = true;
                            if (dragging) {
                                ballLp.x = clamp(startX + (int) dx, -px(4f), screenW - ballSize + px(4f));
                                ballLp.y = clamp(startY + (int) dy, px(8f), screenH - ballSize - px(8f));
                                try {
                                    wm.updateViewLayout(ballView, ballLp);
                                } catch (Throwable ignored) {
                                }
                            }
                            return true;
                        }
                        case MotionEvent.ACTION_UP:
                            ballView.animate().scaleX(1f).scaleY(1f).setDuration(120).start();
                            if (dragging) {
                                snapBallToEdge();
                            } else {
                                openPanel();
                            }
                            return true;
                        case MotionEvent.ACTION_CANCEL:
                            ballView.animate().scaleX(1f).scaleY(1f).setDuration(120).start();
                            if (dragging) snapBallToEdge();
                            return true;
                    }
                    return false;
                }
            });

            ballView.setAlpha(0f);
            ballView.setScaleX(0.6f);
            ballView.setScaleY(0.6f);
            wm.addView(ballView, ballLp);
            // Keep taps near the screen edge from being stolen by the system back gesture.
            ballView.setSystemGestureExclusionRects(
                    Collections.singletonList(new Rect(0, 0, ballSize, ballSize)));
            ballView.animate().alpha(1f).scaleX(1f).scaleY(1f).setDuration(240)
                    .setInterpolator(new DecelerateInterpolator()).start();
        } catch (Throwable t) {
            Log.e(TAG, "attachBall failed", t);
        }
    }

    private static void snapBallToEdge() {
        if (ballView == null || ballLp == null) return;
        final int ballSize = px(64f);
        final int edge = px(6f);
        final int targetX = (ballLp.x + ballSize / 2 < screenW / 2)
                ? edge : screenW - ballSize - edge;
        final int targetY = clamp(ballLp.y, px(8f), Math.max(px(8f), screenH - ballSize - px(8f)));
        final int fromX = ballLp.x;
        final int fromY = ballLp.y;
        snapAnim = ValueAnimator.ofFloat(0f, 1f);
        snapAnim.setDuration(220);
        snapAnim.setInterpolator(new DecelerateInterpolator());
        snapAnim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            public void onAnimationUpdate(ValueAnimator a) {
                float t = (Float) a.getAnimatedValue();
                ballLp.x = Math.round(fromX + (targetX - fromX) * t);
                ballLp.y = Math.round(fromY + (targetY - fromY) * t);
                try {
                    if (ballView != null) wm.updateViewLayout(ballView, ballLp);
                } catch (Throwable ignored) {
                }
            }
        });
        snapAnim.start();
        sp.edit().putInt("ball_x", targetX).putInt("ball_y", targetY).apply();
    }

    // =====================================================================
    // Panel construction
    // =====================================================================

    private static void attachPanel() {
        if (panel != null) return;
        try {
            panelWidth = Math.min(px(392f), screenW - px(16f));
            int overhead = px(106f);
            listHeight = Math.min(px(280f), Math.max(px(120f), screenH - px(10f) - overhead));

            panel = new LinearLayout(ctx);
            panel.setOrientation(LinearLayout.VERTICAL);
            panel.setPadding(px(14f), px(11f), px(14f), px(11f));
            GradientDrawable bg = UiKit.grad(0xFF1B2824, 0xFF0C1412, px(24f));
            bg.setStroke(px(1f), 0x33FFFFFF);
            panel.setBackground(bg);
            panel.setElevation(px(10f));

            // ---------------- header ----------------
            LinearLayout header = new LinearLayout(ctx);
            header.setOrientation(LinearLayout.HORIZONTAL);
            header.setGravity(Gravity.CENTER_VERTICAL);

            LinearLayout titleWrap = new LinearLayout(ctx);
            titleWrap.setOrientation(LinearLayout.HORIZONTAL);
            titleWrap.setGravity(Gravity.CENTER_VERTICAL);

            TextView logo = UiKit.text(ctx, "\u86d9", 16f, 0xFF08241A);
            logo.setTypeface(Typeface.DEFAULT_BOLD);
            logo.setGravity(Gravity.CENTER);
            logo.setBackground(UiKit.grad(0xFF8CF2C3, 0xFF1FA971, px(11f)));
            titleWrap.addView(logo, new LinearLayout.LayoutParams(px(34f), px(34f)));

            LinearLayout titleCol = new LinearLayout(ctx);
            titleCol.setOrientation(LinearLayout.VERTICAL);
            LinearLayout titleRow = new LinearLayout(ctx);
            titleRow.setOrientation(LinearLayout.HORIZONTAL);
            titleRow.setGravity(Gravity.CENTER_VERTICAL);

            TextView title = UiKit.text(ctx, "\u661f\u8c37\u52a9\u624b", 16f, UiKit.TEXT);
            title.setTypeface(Typeface.DEFAULT_BOLD);
            titleRow.addView(title, new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT));

            activePill = UiKit.text(ctx, "\u672a\u542f\u7528", 10f, UiKit.TEXT_FAINT);
            activePill.setGravity(Gravity.CENTER);
            LinearLayout.LayoutParams aplp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            aplp.leftMargin = px(8f);
            titleRow.addView(activePill, aplp);
            titleCol.addView(titleRow, new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT));

            statusTv = UiKit.text(ctx, "\u72b6\u6001\u8bfb\u53d6\u4e2d\u2026", 10.5f, UiKit.TEXT_FAINT);
            statusTv.setSingleLine(true);
            statusTv.setEllipsize(TextUtils.TruncateAt.END);
            LinearLayout.LayoutParams stlp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            stlp.topMargin = px(2f);
            titleCol.addView(statusTv, stlp);

            LinearLayout.LayoutParams twlp = new LinearLayout.LayoutParams(0,
                    LinearLayout.LayoutParams.WRAP_CONTENT, 1f);
            twlp.leftMargin = px(9f);
            twlp.rightMargin = px(6f);
            titleWrap.addView(titleCol, twlp);
            header.addView(titleWrap, new LinearLayout.LayoutParams(0,
                    LinearLayout.LayoutParams.WRAP_CONTENT, 1f));

            TextView minBtn = UiKit.text(ctx, "\u2014", 16f, UiKit.TEXT_DIM);
            minBtn.setGravity(Gravity.CENTER);
            minBtn.setBackground(UiKit.ripple(UiKit.rr(0x14FFFFFF, px(16f)), 0x33FFFFFF));
            minBtn.setClickable(true);
            minBtn.setFocusable(false);
            minBtn.setOnClickListener(new View.OnClickListener() {
                public void onClick(View v) {
                    closePanel();
                }
            });
            header.addView(minBtn, new LinearLayout.LayoutParams(px(32f), px(32f)));

            titleWrap.setBackground(UiKit.rr(0x00000000, px(10f)));
            titleWrap.setOnTouchListener(PANEL_DRAG);
            panel.addView(header, new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

            // ---------------- search + category chips ----------------
            LinearLayout searchRow = new LinearLayout(ctx);
            searchRow.setOrientation(LinearLayout.HORIZONTAL);
            searchRow.setGravity(Gravity.CENTER_VERTICAL);

            LinearLayout searchWrap = new LinearLayout(ctx);
            searchWrap.setOrientation(LinearLayout.HORIZONTAL);
            searchWrap.setGravity(Gravity.CENTER_VERTICAL);
            searchWrap.setBackground(UiKit.rrStroke(0x12FFFFFF, 0x20FFFFFF, px(1f), px(12f)));
            searchWrap.setPadding(px(10f), 0, px(4f), 0);

            searchBox = new EditText(ctx);
            searchBox.setBackground(null);
            searchBox.setPadding(0, 0, 0, 0);
            searchBox.setHint("\u641c\u7d22\u529f\u80fd\u2026");
            searchBox.setHintTextColor(0x70FFFFFF);
            searchBox.setTextColor(UiKit.TEXT);
            searchBox.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12.5f);
            searchBox.setSingleLine(true);
            searchBox.setInputType(InputType.TYPE_CLASS_TEXT);
            searchBox.setImeOptions(EditorInfo.IME_ACTION_DONE | EditorInfo.IME_FLAG_NO_EXTRACT_UI);
            searchBox.setIncludeFontPadding(false);
            searchBox.setSelectAllOnFocus(false);
            searchBox.setOnFocusChangeListener(new View.OnFocusChangeListener() {
                public void onFocusChange(View v, boolean hasFocus) {
                    if (hasFocus) {
                        makeEditable(true);
                        showKeyboardInternal(v);
                    }
                }
            });
            searchBox.setOnClickListener(new View.OnClickListener() {
                public void onClick(View v) {
                    makeEditable(true);
                    v.requestFocus();
                    showKeyboardInternal(v);
                }
            });
            searchBox.setOnEditorActionListener(new TextView.OnEditorActionListener() {
                public boolean onEditorAction(TextView v, int actionId, android.view.KeyEvent event) {
                    if (actionId == EditorInfo.IME_ACTION_DONE
                            || actionId == EditorInfo.IME_ACTION_SEARCH
                            || actionId == EditorInfo.IME_ACTION_UNSPECIFIED) {
                        hideKeyboardInternal();
                        v.clearFocus();
                        makeEditable(false);
                        return true;
                    }
                    return false;
                }
            });
            searchBox.setOnKeyListener(new View.OnKeyListener() {
                public boolean onKey(View v, int keyCode, KeyEvent event) {
                    if (keyCode == KeyEvent.KEYCODE_BACK && event.getAction() == KeyEvent.ACTION_UP) {
                        hideKeyboardInternal();
                        v.clearFocus();
                        makeEditable(false);
                        return true;
                    }
                    return false;
                }
            });
            searchBox.addTextChangedListener(new TextWatcher() {
                public void beforeTextChanged(CharSequence s, int start, int count, int after) { }

                public void onTextChanged(CharSequence s, int start, int before, int count) { }

                public void afterTextChanged(Editable s) {
                    searchQuery = s == null ? "" : s.toString();
                    updateClearButton();
                    rebuildFeatureList();
                }
            });

            clearBtn = UiKit.text(ctx, "\u00d7", 18f, UiKit.TEXT_FAINT);
            clearBtn.setGravity(Gravity.CENTER);
            clearBtn.setClickable(true);
            clearBtn.setFocusable(false);
            clearBtn.setOnClickListener(new View.OnClickListener() {
                public void onClick(View v) {
                    searchBox.setText("");
                }
            });
            searchWrap.addView(searchBox, new LinearLayout.LayoutParams(0,
                    LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
            searchWrap.addView(clearBtn, new LinearLayout.LayoutParams(px(24f), px(30f)));

            LinearLayout.LayoutParams swlp = new LinearLayout.LayoutParams(0,
                    px(36f), 0.36f);
            searchRow.addView(searchWrap, swlp);

            HorizontalScrollView chipScroll = new HorizontalScrollView(ctx);
            chipScroll.setHorizontalScrollBarEnabled(false);
            chipScroll.setOverScrollMode(View.OVER_SCROLL_NEVER);
            chipScroll.setFillViewport(true);
            chipRow = new LinearLayout(ctx);
            chipRow.setOrientation(LinearLayout.HORIZONTAL);
            chipRow.setGravity(Gravity.CENTER_VERTICAL);
            chipScroll.addView(chipRow, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT));
            LinearLayout.LayoutParams cslp = new LinearLayout.LayoutParams(0,
                    px(36f), 0.64f);
            cslp.leftMargin = px(8f);
            searchRow.addView(chipScroll, cslp);

            LinearLayout.LayoutParams srLp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            srLp.topMargin = px(8f);
            panel.addView(searchRow, srLp);

            // ---------------- feature list ----------------
            featureScroll = new ScrollView(ctx);
            featureScroll.setVerticalScrollBarEnabled(false);
            featureScroll.setOverScrollMode(View.OVER_SCROLL_NEVER);
            featureScroll.setClipToPadding(false);
            featureList = new LinearLayout(ctx);
            featureList.setOrientation(LinearLayout.VERTICAL);
            featureScroll.addView(featureList, new FrameLayout.LayoutParams(
                    FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.WRAP_CONTENT));
            LinearLayout.LayoutParams flLp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, listHeight);
            flLp.topMargin = px(8f);
            panel.addView(featureScroll, flLp);

            // ---------------- window params ----------------
            final int panelHeightEstimate = listHeight + overhead;
            panelLp = new WindowManager.LayoutParams(
                    panelWidth, WindowManager.LayoutParams.WRAP_CONTENT,
                    WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
                    WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                            | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN,
                    PixelFormat.TRANSLUCENT);
            panelLp.gravity = Gravity.TOP | Gravity.START;
            int maxX = Math.max(px(4f), screenW - panelWidth - px(4f));
            int maxY = Math.max(px(2f), screenH - panelHeightEstimate - px(2f));
            panelLp.x = clamp(sp.getInt("panel_x", (screenW - panelWidth) / 2), px(4f), maxX);
            panelLp.y = clamp(sp.getInt("panel_y", px(4f)), px(2f), maxY);

            panel.setVisibility(View.GONE);
            wm.addView(panel, panelLp);
            Log.i(TAG, "panel added: w=" + panelWidth + " listH=" + listHeight);
        } catch (Throwable t) {
            Log.e(TAG, "attachPanel failed", t);
        }
    }

    private static final View.OnTouchListener PANEL_DRAG = new View.OnTouchListener() {
        private float downRawX, downRawY;
        private int startX, startY;
        private boolean dragging;

        public boolean onTouch(View v, MotionEvent e) {
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    downRawX = e.getRawX();
                    downRawY = e.getRawY();
                    startX = panelLp.x;
                    startY = panelLp.y;
                    dragging = false;
                    return true;
                case MotionEvent.ACTION_MOVE: {
                    float dx = e.getRawX() - downRawX;
                    float dy = e.getRawY() - downRawY;
                    if (!dragging && (Math.abs(dx) > px(4f) || Math.abs(dy) > px(4f))) dragging = true;
                    if (dragging) {
                        int panelHeightEstimate = listHeight + px(106f);
                        panelLp.x = clamp(startX + (int) dx, px(4f),
                                Math.max(px(4f), screenW - panelWidth - px(4f)));
                        panelLp.y = clamp(startY + (int) dy, px(2f),
                                Math.max(px(2f), screenH - panelHeightEstimate - px(2f)));
                        try {
                            wm.updateViewLayout(panel, panelLp);
                        } catch (Throwable ignored) {
                        }
                    }
                    return true;
                }
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_CANCEL:
                    if (dragging && sp != null) {
                        sp.edit().putInt("panel_x", panelLp.x).putInt("panel_y", panelLp.y).apply();
                    }
                    dragging = false;
                    return true;
            }
            return false;
        }
    };

    // =====================================================================
    // Panel open / close + focus / keyboard
    // =====================================================================

    private static void openPanel() {
        if (panel == null || panelOpen) return;
        panelOpen = true;
        try {
            Log.i(TAG, "panel open");
            if (searchBox != null) {
                if (searchBox.getText().length() > 0) searchBox.setText("");
                else {
                    searchQuery = "";
                    updateClearButton();
                }
            }
            rebuildCategoryChips();
            rebuildFeatureList();
            refreshAllHeaders();
            updateStatus();

            int panelHeightEstimate = listHeight + px(106f);
            panelLp.x = clamp(panelLp.x, px(4f), Math.max(px(4f), screenW - panelWidth - px(4f)));
            panelLp.y = clamp(panelLp.y, px(2f), Math.max(px(2f), screenH - panelHeightEstimate - px(2f)));
            try {
                wm.updateViewLayout(panel, panelLp);
            } catch (Throwable ignored) {
            }

            panel.animate().cancel();
            panel.setVisibility(View.VISIBLE);
            panel.setAlpha(0f);
            panel.setScaleX(0.94f);
            panel.setScaleY(0.94f);
            panel.setTranslationY(px(10f));
            panel.animate().alpha(1f).scaleX(1f).scaleY(1f).translationY(0f)
                    .setDuration(210).setInterpolator(new DecelerateInterpolator()).start();

            if (ballView != null) {
                ballView.animate().cancel();
                ballView.animate().alpha(0f).scaleX(0.6f).scaleY(0.6f).setDuration(120)
                        .withEndAction(new Runnable() {
                            public void run() {
                                if (panelOpen && ballView != null) ballView.setVisibility(View.INVISIBLE);
                            }
                        }).start();
            }
        } catch (Throwable t) {
            Log.e(TAG, "openPanel failed", t);
        }
    }

    private static void closePanel() {
        if (panel == null || !panelOpen) return;
        panelOpen = false;
        try {
            Log.i(TAG, "panel close");
            makeEditable(false);
            if (searchBox != null) searchBox.clearFocus();
            panel.animate().cancel();
            panel.animate().alpha(0f).scaleX(0.95f).scaleY(0.95f).translationY(px(8f))
                    .setDuration(150).setInterpolator(new AccelerateInterpolator())
                    .withEndAction(new Runnable() {
                        public void run() {
                            if (panelOpen) return;
                            panel.setVisibility(View.GONE);
                            panel.setAlpha(1f);
                            panel.setScaleX(1f);
                            panel.setScaleY(1f);
                            panel.setTranslationY(0f);
                        }
                    }).start();

            if (ballView != null) {
                ballView.animate().cancel();
                ballView.setVisibility(View.VISIBLE);
                ballView.setAlpha(0f);
                ballView.setScaleX(0.6f);
                ballView.setScaleY(0.6f);
                ballView.animate().alpha(1f).scaleX(1f).scaleY(1f).setDuration(210)
                        .setInterpolator(new DecelerateInterpolator()).start();
            }
        } catch (Throwable t) {
            Log.e(TAG, "closePanel failed", t);
        }
    }

    private static void makeEditable(boolean editable) {
        if (panel == null || wm == null || panelLp == null) return;
        try {
            if (editable) {
                panelLp.flags &= ~WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE;
                panelLp.softInputMode = WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE
                        | WindowManager.LayoutParams.SOFT_INPUT_ADJUST_PAN;
            } else {
                panelLp.flags |= WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE;
                hideKeyboardInternal();
            }
            wm.updateViewLayout(panel, panelLp);
        } catch (Throwable t) {
            Log.e(TAG, "makeEditable failed", t);
        }
    }

    private static void hideKeyboardInternal() {
        try {
            InputMethodManager imm = (InputMethodManager) ctx.getSystemService(Context.INPUT_METHOD_SERVICE);
            if (imm != null && panel != null) imm.hideSoftInputFromWindow(panel.getWindowToken(), 0);
        } catch (Throwable ignored) {
        }
    }

    private static void showKeyboardInternal(final View v) {
        try {
            if (uiHandler != null) {
                uiHandler.postDelayed(new Runnable() {
                    public void run() {
                        try {
                            InputMethodManager imm = (InputMethodManager) ctx.getSystemService(Context.INPUT_METHOD_SERVICE);
                            if (imm != null) imm.showSoftInput(v, InputMethodManager.SHOW_IMPLICIT);
                        } catch (Throwable ignored) {
                        }
                    }
                }, 80);
            }
        } catch (Throwable ignored) {
        }
    }

    private static void updateClearButton() {
        if (clearBtn == null) return;
        boolean has = searchBox != null && searchBox.getText().length() > 0;
        clearBtn.setAlpha(has ? 1f : 0f);
        clearBtn.setClickable(has);
    }

    // =====================================================================
    // Category chips + feature cards
    // =====================================================================

    private static void rebuildCategoryChips() {
        if (chipRow == null) return;
        chipRow.removeAllViews();
        chipViews.clear();
        chipCats.clear();
        chipCats.add("\u5168\u90e8");
        String[] cats = FeatureRegistry.orderedCategories();
        for (String cat : cats) {
            if (!chipCats.contains(cat)) chipCats.add(cat);
        }
        if (!chipCats.contains(activeCategory)) activeCategory = "\u5168\u90e8";
        for (int i = 0; i < chipCats.size(); i++) {
            final String cat = chipCats.get(i);
            final TextView chip = UiKit.text(ctx, cat, 11f, UiKit.TEXT);
            chip.setGravity(Gravity.CENTER);
            chip.setSingleLine(true);
            chip.setClickable(true);
            chip.setFocusable(false);
            chip.setPadding(px(9f), 0, px(9f), 0);
            styleCategoryChip(chip, cat.equals(activeCategory));
            chip.setOnClickListener(new View.OnClickListener() {
                public void onClick(View v) {
                    if (activeCategory.equals(cat)) return;
                    activeCategory = cat;
                    for (int k = 0; k < chipViews.size(); k++) {
                        styleCategoryChip(chipViews.get(k), chipCats.get(k).equals(activeCategory));
                    }
                    rebuildFeatureList();
                    if (featureScroll != null) featureScroll.scrollTo(0, 0);
                }
            });
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.WRAP_CONTENT, px(30f));
            if (i > 0) lp.leftMargin = px(5f);
            chipRow.addView(chip, lp);
            chipViews.add(chip);
        }
    }

    private static void styleCategoryChip(TextView tv, boolean selected) {
        UiKit.styleChip(ctx, tv, selected, UiKit.ACCENT, px(15f));
    }

    private static void rebuildFeatureList() {
        if (featureList == null) return;
        featureList.removeAllViews();
        cards.clear();

        String q = searchQuery == null ? "" : searchQuery.trim();
        Feature[] all = FeatureRegistry.all();
        int shown = 0;
        for (int i = 0; i < all.length; i++) {
            Feature f = all[i];
            if (!"\u5168\u90e8".equals(activeCategory) && !activeCategory.equals(f.category())) continue;
            if (!f.matches(q)) continue;
            shown++;
            Card card = buildCard(f);
            cards.add(card);
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            lp.bottomMargin = px(7f);
            featureList.addView(card.root, lp);
        }

        if (shown == 0) {
            LinearLayout empty = new LinearLayout(ctx);
            empty.setOrientation(LinearLayout.VERTICAL);
            empty.setGravity(Gravity.CENTER);
            empty.setPadding(px(12f), px(24f), px(12f), px(24f));
            TextView t1 = UiKit.text(ctx, "\u6ca1\u6709\u5339\u914d\u7684\u529f\u80fd", 14f, UiKit.TEXT);
            t1.setGravity(Gravity.CENTER);
            TextView t2 = UiKit.text(ctx, "\u6362\u4e2a\u5173\u952e\u8bcd\uff0c\u6216\u628a\u5206\u7c7b\u5207\u56de\u300c\u5168\u90e8\u300d", 11.5f, UiKit.TEXT_FAINT);
            t2.setGravity(Gravity.CENTER);
            LinearLayout.LayoutParams l2 = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            l2.topMargin = px(8f);
            empty.addView(t1);
            empty.addView(t2, l2);
            featureList.addView(empty, new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, listHeight - px(12f)));
        }
    }

    private static final class Card {
        Feature f;
        View root;
        TextView badgeTv;
        TextView subtitleTv;
        ToggleView toggle;
        ChevronView chevron;
        LinearLayout body;
        boolean bodyBuilt;
    }

    private static Card buildCard(final Feature f) {
        final Card card = new Card();
        card.f = f;
        final int accent = f.accent();

        LinearLayout root = new LinearLayout(ctx);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(px(11f), px(9f), px(11f), px(9f));
        card.root = root;

        final LinearLayout header = new LinearLayout(ctx);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);

        TextView glyph = UiKit.text(ctx, f.glyph(), 15f, accent);
        glyph.setTypeface(Typeface.DEFAULT_BOLD);
        glyph.setGravity(Gravity.CENTER);
        glyph.setBackground(UiKit.rrStroke(UiKit.withAlpha(accent, 0x26),
                UiKit.withAlpha(accent, 0x55), px(1f), px(11f)));
        header.addView(glyph, new LinearLayout.LayoutParams(px(36f), px(36f)));

        LinearLayout titleCol = new LinearLayout(ctx);
        titleCol.setOrientation(LinearLayout.VERTICAL);
        LinearLayout titleRow = new LinearLayout(ctx);
        titleRow.setOrientation(LinearLayout.HORIZONTAL);
        titleRow.setGravity(Gravity.CENTER_VERTICAL);

        TextView titleTv = UiKit.text(ctx, f.title(), 14.5f, UiKit.TEXT);
        titleTv.setTypeface(Typeface.DEFAULT_BOLD);
        titleRow.addView(titleTv, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        card.badgeTv = UiKit.text(ctx, "", 10f, UiKit.TEXT_FAINT);
        card.badgeTv.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        blp.leftMargin = px(7f);
        titleRow.addView(card.badgeTv, blp);
        titleCol.addView(titleRow, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        card.subtitleTv = UiKit.text(ctx, "", 10.5f, UiKit.TEXT_DIM);
        card.subtitleTv.setSingleLine(true);
        card.subtitleTv.setEllipsize(TextUtils.TruncateAt.END);
        LinearLayout.LayoutParams stlp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        stlp.topMargin = px(2f);
        titleCol.addView(card.subtitleTv, stlp);

        LinearLayout.LayoutParams tclp = new LinearLayout.LayoutParams(0,
                LinearLayout.LayoutParams.WRAP_CONTENT, 1f);
        tclp.leftMargin = px(9f);
        header.addView(titleCol, tclp);

        if (f.hasToggle()) {
            ToggleView tg = new ToggleView(ctx, f.isEnabled(), accent);
            tg.setOnCheckedChangeListener(new ToggleView.OnCheckedChangeListener() {
                public void onCheckedChanged(ToggleView v, boolean checked) {
                    f.setEnabled(checked, HOST);
                    refreshAllHeaders();
                }
            });
            card.toggle = tg;
            LinearLayout.LayoutParams glp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            glp.leftMargin = px(6f);
            header.addView(tg, glp);
        }
        ChevronView chev = new ChevronView(ctx, UiKit.TEXT_FAINT);
        card.chevron = chev;
        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        clp.leftMargin = px(4f);
        header.addView(chev, clp);

        root.addView(header, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        LinearLayout body = new LinearLayout(ctx);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setVisibility(View.GONE);
        card.body = body;
        LinearLayout.LayoutParams blp2 = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        blp2.topMargin = px(8f);
        root.addView(body, blp2);

        header.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                if (panelLp != null && (panelLp.flags & WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE) == 0) {
                    makeEditable(false);
                }
                toggleExpand(card);
            }
        });

        if (f.isExpanded()) {
            f.buildBody(HOST, body);
            card.bodyBuilt = true;
            body.setVisibility(View.VISIBLE);
            chev.setRotation(180f);
        }

        refreshCardHeader(card);
        return card;
    }

    private static void toggleExpand(final Card card) {
        Feature f = card.f;
        boolean expand = !f.isExpanded();
        f.setExpanded(expand);
        Log.i(TAG, "card " + f.id() + " " + (expand ? "expand" : "collapse"));
        if (expand) {
            if (!card.bodyBuilt) {
                try {
                    f.buildBody(HOST, card.body);
                    card.bodyBuilt = true;
                } catch (Throwable t) {
                    Log.e(TAG, "buildBody failed: " + f.id(), t);
                    return;
                }
            }
            card.body.setVisibility(View.VISIBLE);
            card.body.setAlpha(0f);
            card.body.setTranslationY(-px(5f));
            card.body.animate().alpha(1f).translationY(0f).setDuration(180).start();
            card.chevron.animate().rotation(180f).setDuration(170).start();
            refreshCardHeader(card);
            if (featureScroll != null) {
                featureScroll.post(new Runnable() {
                    public void run() {
                        int top = card.root.getTop();
                        featureScroll.smoothScrollTo(0, Math.max(0, top - px(4f)));
                    }
                });
            }
        } else {
            card.body.setVisibility(View.GONE);
            card.chevron.animate().rotation(0f).setDuration(150).start();
            refreshCardHeader(card);
        }
    }

    private static void refreshCardHeader(Card card) {
        if (card == null || card.root == null || card.f == null) return;
        Feature f = card.f;
        boolean active = f.isActive(HOST);
        boolean expanded = f.isExpanded();
        int accent = f.accent();

        int fill = active ? 0x1CFFFFFF : 0x12FFFFFF;
        int stroke;
        if (expanded) stroke = active ? UiKit.withAlpha(accent, 0xA0) : 0x40FFFFFF;
        else stroke = active ? UiKit.withAlpha(accent, 0x60) : 0x1CFFFFFF;
        card.root.setBackground(UiKit.rrStroke(fill, stroke, px(1f), px(16f)));

        String badge = f.badge(HOST);
        if (badge == null || badge.length() == 0) {
            card.badgeTv.setVisibility(View.GONE);
        } else {
            card.badgeTv.setVisibility(View.VISIBLE);
            card.badgeTv.setText(badge);
            card.badgeTv.setBackground(UiKit.rr(active
                    ? UiKit.withAlpha(accent, 0x26) : 0x14FFFFFF, px(8f)));
            card.badgeTv.setTextColor(active ? accent : UiKit.TEXT_FAINT);
            card.badgeTv.setPadding(px(6f), px(2f), px(6f), px(2f));
        }
        card.subtitleTv.setText(f.subtitle(HOST));
        if (card.toggle != null) card.toggle.setChecked(f.isEnabled(), true, false);
    }

    private static int activeCount() {
        Feature[] all = FeatureRegistry.all();
        int n = 0;
        for (int i = 0; i < all.length; i++) {
            try {
                if (all[i].isActive(HOST)) n++;
            } catch (Throwable ignored) {
            }
        }
        return n;
    }

    private static void refreshAllHeaders() {
        if (panel == null) return;
        for (int i = 0; i < cards.size(); i++) refreshCardHeader(cards.get(i));
        int active = activeCount();
        if (activePill != null) {
            if (active > 0) {
                activePill.setText(String.format(Locale.US, "%d \u9879\u8fd0\u884c\u4e2d", active));
                activePill.setBackground(UiKit.rr(UiKit.withAlpha(UiKit.ACCENT, 0x26), px(8f)));
                activePill.setTextColor(UiKit.ACCENT);
            } else {
                activePill.setText("\u672a\u542f\u7528");
                activePill.setBackground(UiKit.rr(0x14FFFFFF, px(8f)));
                activePill.setTextColor(UiKit.TEXT_FAINT);
            }
            activePill.setPadding(px(7f), px(2f), px(7f), px(2f));
        }
        if (ballView != null) ballView.setActiveCount(active);
    }

    private static void updateStatus() {
        if (statusTv == null) return;
        try {
            String s = nativeStatus();
            if (s != null && s.length() > 0) statusTv.setText(s);
        } catch (Throwable ignored) {
        }
    }

    private static void tickFeatures() {
        Feature[] all = FeatureRegistry.all();
        for (int i = 0; i < all.length; i++) {
            try {
                all[i].onUiTick(HOST);
            } catch (Throwable ignored) {
            }
        }
    }

    // =====================================================================
    // UI-thread pump
    // =====================================================================

    private static void startPolling() {
        if (uiHandler == null) return;
        if (pollRunnable == null) {
            pollRunnable = new Runnable() {
                private int tick = 0;

                public void run() {
                    int n = tick++;
                    if ((n % 30) == 0) updateStatus();
                    if ((n % 10) == 0) tickFeatures();
                    try {
                        nativePump();
                    } catch (Throwable ignored) {
                    }
                    try {
                        if (espView != null) espView.invalidate();
                    } catch (Throwable ignored) {
                    }
                    if (uiHandler != null) uiHandler.postDelayed(this, 16);
                }
            };
        }
        uiHandler.removeCallbacks(pollRunnable);
        uiHandler.postDelayed(pollRunnable, 300);
    }
}
