package naiwa.ui;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.MotionEvent;
import android.view.View;
import android.view.animation.DecelerateInterpolator;

/** Custom pill switch with animated track color + knob travel. */
public class ToggleView extends View {
    public interface OnCheckedChangeListener {
        void onCheckedChanged(ToggleView v, boolean checked);
    }

    private final Paint trackPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint knobPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint dotPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final int onColor;
    private boolean checked;
    private float pos;
    private boolean pressed;
    private OnCheckedChangeListener listener;
    private ValueAnimator anim;

    public ToggleView(Context c, boolean checked, int onColor) {
        super(c);
        this.onColor = onColor;
        this.checked = checked;
        this.pos = checked ? 1f : 0f;
        knobPaint.setColor(0xFFF8FCFA);
        setClickable(true);
        setFocusable(false);
    }

    public void setOnCheckedChangeListener(OnCheckedChangeListener l) {
        this.listener = l;
    }

    public boolean isChecked() {
        return checked;
    }

    /** Programmatic update; does not notify by default. */
    public void setChecked(boolean checked, boolean animate, boolean notify) {
        if (this.checked == checked) {
            if (notify && listener != null) listener.onCheckedChanged(this, checked);
            return;
        }
        this.checked = checked;
        if (anim != null) {
            anim.cancel();
            anim = null;
        }
        if (!animate) {
            pos = checked ? 1f : 0f;
            invalidate();
        } else {
            anim = ValueAnimator.ofFloat(pos, checked ? 1f : 0f);
            anim.setDuration(190);
            anim.setInterpolator(new DecelerateInterpolator());
            anim.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
                public void onAnimationUpdate(ValueAnimator a) {
                    pos = (Float) a.getAnimatedValue();
                    invalidate();
                }
            });
            anim.start();
        }
        if (notify && listener != null) listener.onCheckedChanged(this, checked);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int w = UiKit.dp(getContext(), 48f);
        int h = UiKit.dp(getContext(), 28f);
        setMeasuredDimension(resolveSize(w, widthMeasureSpec), resolveSize(h, heightMeasureSpec));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float w = getWidth();
        float h = getHeight();
        float r = h / 2f;
        trackPaint.setColor(UiKit.blend(0x33FFFFFF, onColor, pos));
        if (pressed) trackPaint.setAlpha(Math.min(255, trackPaint.getAlpha() + 25));
        canvas.drawRoundRect(0f, 0f, w, h, r, r, trackPaint);

        float pad = r * 0.28f;
        float knobR = r - pad;
        float cx = r + (w - 2f * r) * pos;
        canvas.drawCircle(cx, r, knobR, knobPaint);
        if (pos > 0.05f) {
            dotPaint.setColor(onColor);
            dotPaint.setAlpha(Math.round(255f * pos));
            canvas.drawCircle(cx, r, knobR * 0.34f, dotPaint);
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                pressed = true;
                invalidate();
                return true;
            case MotionEvent.ACTION_UP:
                pressed = false;
                invalidate();
                if (isEnabled()) {
                    setChecked(!checked, true, true);
                    performClick();
                }
                return true;
            case MotionEvent.ACTION_CANCEL:
                pressed = false;
                invalidate();
                return true;
        }
        return super.onTouchEvent(e);
    }

    @Override
    public boolean performClick() {
        return super.performClick();
    }
}
