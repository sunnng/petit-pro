package naiwa.ui;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.view.View;

/** Small vector-drawn downward chevron; rotate by 180 degrees when expanded. */
public class ChevronView extends View {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final int color;

    public ChevronView(Context c, int color) {
        super(c);
        this.color = color;
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeCap(Paint.Cap.ROUND);
        paint.setStrokeJoin(Paint.Join.ROUND);
        paint.setColor(color);
        setFocusable(false);
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        int s = UiKit.dp(getContext(), 20f);
        setMeasuredDimension(resolveSize(s, widthMeasureSpec), resolveSize(s, heightMeasureSpec));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float w = getWidth();
        float h = getHeight();
        paint.setStrokeWidth(w * 0.09f);
        path.reset();
        path.moveTo(w * 0.28f, h * 0.37f);
        path.lineTo(w * 0.50f, h * 0.60f);
        path.lineTo(w * 0.72f, h * 0.37f);
        canvas.drawPath(path, paint);
    }
}
