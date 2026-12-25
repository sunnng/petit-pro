package naiwa.ui;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Shader;
import android.view.View;

/** Floating ball: mint gradient medallion with a small frog face and active-feature badge. */
public class BallView extends View {
    private int activeCount = 0;
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint line = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint badgePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF arcRect = new RectF();
    private LinearGradient faceGrad;

    public BallView(Context c) {
        super(c);
        line.setStyle(Paint.Style.STROKE);
        line.setStrokeCap(Paint.Cap.ROUND);
        textPaint.setTextAlign(Paint.Align.CENTER);
        textPaint.setFakeBoldText(true);
        setFocusable(false);
    }

    public void setActiveCount(int n) {
        if (activeCount != n) {
            activeCount = n;
            invalidate();
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        float w = getWidth();
        float h = getHeight();
        float cx = w / 2f;
        float cy = h / 2f;
        float d = UiKit.dp(getContext(), 1f);
        float R = Math.min(w, h) / 2f - 6f * d;

        // Soft mint halo behind the medallion
        fill.setShader(null);
        fill.setStyle(Paint.Style.FILL);
        fill.setColor(0x1F63E6A6);
        canvas.drawCircle(cx, cy, R + 3f * d, fill);

        // Main gradient disc
        if (faceGrad == null) {
            faceGrad = new LinearGradient(cx - R, cy - R, cx + R, cy + R,
                    new int[]{0xFF86F2BE, 0xFF2EC58C, 0xFF0F8A62},
                    new float[]{0f, 0.55f, 1f}, Shader.TileMode.CLAMP);
        }
        fill.setShader(faceGrad);
        canvas.drawCircle(cx, cy, R, fill);
        fill.setShader(null);

        // Rim highlight
        line.setColor(0x59FFFFFF);
        line.setStrokeWidth(1.2f * d);
        canvas.drawCircle(cx, cy, R - 0.8f * d, line);

        // Frog eye bumps
        float eyeDx = R * 0.37f;
        float eyeY = cy - R * 0.20f;
        float socketR = R * 0.30f;
        fill.setColor(0xFFB9F8D8);
        canvas.drawCircle(cx - eyeDx, eyeY, socketR, fill);
        canvas.drawCircle(cx + eyeDx, eyeY, socketR, fill);
        line.setColor(0x3D0B3B2E);
        line.setStrokeWidth(0.9f * d);
        canvas.drawCircle(cx - eyeDx, eyeY, socketR, line);
        canvas.drawCircle(cx + eyeDx, eyeY, socketR, line);

        // Whites
        fill.setColor(0xFFFFFFFF);
        canvas.drawCircle(cx - eyeDx, eyeY, socketR * 0.70f, fill);
        canvas.drawCircle(cx + eyeDx, eyeY, socketR * 0.70f, fill);

        // Pupils + glints
        fill.setColor(0xFF0B3B2E);
        float pr = socketR * 0.38f;
        canvas.drawCircle(cx - eyeDx + pr * 0.12f, eyeY + socketR * 0.06f, pr, fill);
        canvas.drawCircle(cx + eyeDx + pr * 0.12f, eyeY + socketR * 0.06f, pr, fill);
        fill.setColor(0xD9FFFFFF);
        canvas.drawCircle(cx - eyeDx - pr * 0.28f, eyeY - pr * 0.30f, pr * 0.30f, fill);
        canvas.drawCircle(cx + eyeDx - pr * 0.28f, eyeY - pr * 0.30f, pr * 0.30f, fill);

        // Blush
        fill.setColor(0x40FF9A8A);
        canvas.drawCircle(cx - R * 0.55f, cy + R * 0.28f, R * 0.13f, fill);
        canvas.drawCircle(cx + R * 0.55f, cy + R * 0.28f, R * 0.13f, fill);

        // Smile
        line.setColor(0xFF0B3B2E);
        line.setStrokeWidth(R * 0.085f);
        arcRect.set(cx - R * 0.40f, cy + R * 0.02f, cx + R * 0.40f, cy + R * 0.56f);
        canvas.drawArc(arcRect, 20f, 140f, false, line);

        // Active-feature badge
        if (activeCount > 0) {
            float br = 9.2f * d;
            float bx = cx + R * 0.84f;
            float by = cy - R * 0.84f;
            badgePaint.setStyle(Paint.Style.FILL);
            badgePaint.setColor(0xFF12201C);
            canvas.drawCircle(bx, by, br + 1.6f * d, badgePaint);
            badgePaint.setColor(0xFFFF9F45);
            canvas.drawCircle(bx, by, br, badgePaint);

            textPaint.setColor(0xFFFFFFFF);
            textPaint.setTextSize(6.6f * d * 1.55f);
            String s = activeCount > 9 ? "9+" : String.valueOf(activeCount);
            Paint.FontMetrics fm = textPaint.getFontMetrics();
            float baseline = by - (fm.ascent + fm.descent) / 2f;
            canvas.drawText(s, bx, baseline, textPaint);
        }
    }
}
