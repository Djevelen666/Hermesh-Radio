package nl.hermesh.dashboard;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.Shader;

final class ThermostatDial {
    private static float x(float angle, float radius) {
        return 120f + (float)Math.sin(Math.toRadians(angle)) * radius;
    }
    private static float y(float angle, float radius) {
        return 120f - (float)Math.cos(Math.toRadians(angle)) * radius;
    }

    static Bitmap render(int target10) {
        Bitmap bitmap = Bitmap.createBitmap(360, 360, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(bitmap);
        canvas.scale(1.5f, 1.5f);
        draw(canvas, target10);
        return bitmap;
    }

    static void draw(Canvas canvas, int target10) {
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setShader(new RadialGradient(91, 69, 145,
            0xFF35566B, 0xFF1D3445, Shader.TileMode.CLAMP));
        canvas.drawCircle(120, 120, 94, p);
        p.setShader(null);
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(1);
        p.setColor(0xFF416073);
        canvas.drawCircle(120, 120, 94, p);
        boolean valid = target10 >= 50 && target10 <= 350;
        float selected = valid ? -135 + 270f * (target10 - 50) / 300f : -136;
        for (int i = 0; i <= 90; i++) {
            float angle = -135 + i * 3;
            boolean active = valid && angle <= selected;
            p.setColor(active ? 0xFF60A5FA : 0xFF597181);
            p.setStrokeWidth(active ? 1.7f : 1f);
            float inner = i % 5 == 0 ? 102 : 105;
            canvas.drawLine(x(angle, inner), y(angle, inner), x(angle, 113), y(angle, 113), p);
        }
        if (valid) {
            p.setStyle(Paint.Style.FILL);
            p.setColor(0xFF60A5FA);
            canvas.drawCircle(x(selected, 108), y(selected, 108), 4, p);
        }
    }
    private ThermostatDial() {}
}
