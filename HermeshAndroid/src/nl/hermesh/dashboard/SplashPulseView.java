package nl.hermesh.dashboard;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.Shader;
import android.view.View;
import android.view.animation.LinearInterpolator;

/** Subtiele gloed en radiogolven over het bestaande Hermesh-opstartbeeld. */
public final class SplashPulseView extends View {
    private static final float[] POINT_X = {177f, 408f, 416f};
    private static final float[] POINT_Y = {405f, 317f, 570f};
    private final Paint glow = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint wave = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint pointGlow = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint pointCore = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final ValueAnimator animator = ValueAnimator.ofFloat(0f, 1f);
    private float phase;

    public SplashPulseView(Context context) {
        super(context);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        wave.setStyle(Paint.Style.STROKE);
        animator.setDuration(4400);
        animator.setInterpolator(new LinearInterpolator());
        animator.setRepeatCount(ValueAnimator.INFINITE);
        animator.addUpdateListener(value -> {
            phase = (Float)value.getAnimatedValue();
            invalidate();
        });
    }

    public void start() {
        if (ValueAnimator.areAnimatorsEnabled() && !animator.isStarted()) animator.start();
        else invalidate();
    }

    public void stop() {
        animator.cancel();
    }

    @Override protected void onDetachedFromWindow() {
        stop();
        super.onDetachedFromWindow();
    }

    @Override protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (getWidth() == 0 || getHeight() == 0) return;

        // De bestaande afbeelding is 600 x 900 en wordt met FIT_CENTER getoond.
        float scale = Math.min(getWidth() / 600f, getHeight() / 900f);
        float centerX = getWidth() / 2f;
        float centerY = getHeight() / 2f - 4f * scale;
        // De logo-gloed houdt zijn oorspronkelijke tempo; alleen de ringen vertragen.
        float breath = .5f + .5f * (float)Math.sin(4f * Math.PI * phase);

        glow.setShader(new RadialGradient(centerX, centerY - 13f * scale,
            112f * scale,
            new int[]{Color.argb((int)(24 + 22 * breath), 0, 224, 214), Color.TRANSPARENT},
            null, Shader.TileMode.CLAMP));
        canvas.drawCircle(centerX, centerY - 13f * scale, 112f * scale, glow);
        glow.setShader(null);

        wave.setStrokeWidth(Math.max(1f, 1.5f * scale));
        for (int i = 0; i < 2; i++) {
            float outward = (phase + i * .5f) % 1f;
            float fade = 1f - outward;
            wave.setColor(Color.argb((int)(85 * fade * fade), 21, 221, 212));
            canvas.drawCircle(centerX, centerY, (128f + outward * 108f) * scale, wave);
        }

        // De drie lichtpunten horen bij de achtergrondafbeelding (600 x 900).
        // Licht een punt op zodra de rand van een van de twee ringen het passeert.
        for (int point = 0; point < POINT_X.length; point++) {
            float dx = POINT_X[point] - 300f;
            float dy = POINT_Y[point] - 446f;
            float distance = (float)Math.hypot(dx, dy);
            float hit = 0f;
            for (int ring = 0; ring < 2; ring++) {
                float outward = (phase + ring * .5f) % 1f;
                float radius = 128f + outward * 108f;
                hit = Math.max(hit, Math.max(0f, 1f - Math.abs(radius - distance) / 12f));
            }
            if (hit <= 0f) continue;
            hit = hit * hit * (3f - 2f * hit);
            float x = centerX + dx * scale;
            float y = centerY + dy * scale;
            pointGlow.setColor(Color.argb((int)(65f * hit), 21, 221, 212));
            canvas.drawCircle(x, y, 17f * scale, pointGlow);
            pointGlow.setColor(Color.argb((int)(115f * hit), 128, 255, 246));
            canvas.drawCircle(x, y, 8f * scale, pointGlow);
            pointCore.setColor(Color.argb((int)(220f * hit), 235, 255, 252));
            canvas.drawCircle(x, y, (3f + 1.5f * hit) * scale, pointCore);
        }
    }
}
