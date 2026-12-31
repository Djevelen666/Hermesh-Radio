package nl.hermesh.dashboard;

import android.app.Activity;
import android.appwidget.AppWidgetManager;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Canvas;
import android.net.http.SslError;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.webkit.CookieManager;
import android.webkit.SslErrorHandler;
import android.webkit.ValueCallback;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import android.content.Intent;
import org.json.JSONObject;
import java.util.Locale;

public final class ThermostatControlActivity extends Activity {
    private final Handler handler = new Handler(Looper.getMainLooper());
    private WebView web;
    private String gatewayOrigin;
    private Dial dial;
    private TextView title, status;
    private LinearLayout controls;
    private Button retry, open;
    private int widgetId, thermostatId, shortcut, target10 = -1, request;
    private int pendingTarget = -1;
    private static final long STEP_DELAY_MS = 500;
    private final Runnable sendPendingTarget = new Runnable() {
        @Override public void run() {
            int chosen = pendingTarget;
            if (chosen >= 50 && chosen != target10 && ready && !busy) runRequest(4, chosen);
            else { pendingTarget = -1; if (dial != null) dial.invalidate(); }
        }
    };
    private String current = "";
    private boolean ready, busy, started;
    private long deadline;

    private int dp(int n) { return Math.round(n * getResources().getDisplayMetrics().density); }
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        widgetId = getIntent().getIntExtra(AppWidgetManager.EXTRA_APPWIDGET_ID, -1);
        shortcut = getIntent().getIntExtra("step", 0);
        thermostatId = getSharedPreferences(ThermostatWidget.PREFS, MODE_PRIVATE)
            .getInt(ThermostatWidget.KEY + widgetId, -1);
        if (!ThermostatWidget.owns(this, widgetId) || thermostatId < 1 || thermostatId > 4 ||
            (shortcut != -1 && shortcut != 0 && shortcut != 1 && shortcut != 3)) {
            finish(); return;
        }
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER_HORIZONTAL);
        root.setPadding(dp(18), dp(14), dp(18), dp(14));
        root.setBackgroundColor(Color.rgb(23, 38, 51));
        title = new TextView(this);
        title.setTextColor(Color.WHITE); title.setTextSize(20); title.setGravity(Gravity.CENTER);
        title.setText("Thermostaat");
        root.addView(title, -1, -2);
        dial = new Dial();
        root.addView(dial, dp(240), dp(240));
        controls = new LinearLayout(this);
        controls.setGravity(Gravity.CENTER);
        Button minus = new Button(this); minus.setText("\u2212");
        Button plus = new Button(this); plus.setText("+");
        minus.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { queueStep(-1); }
        });
        plus.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { queueStep(1); }
        });
        controls.addView(minus); controls.addView(plus);
        root.addView(controls);
        status = new TextView(this);
        status.setTextColor(Color.rgb(175, 201, 216)); status.setGravity(Gravity.CENTER);
        status.setText("Verbinden met gateway\u2026");
        root.addView(status, -1, -2);
        retry = new Button(this); retry.setText("Opnieuw proberen");
        retry.setOnClickListener(new View.OnClickListener() {
          @Override public void onClick(View v) {
            if (ready) {
                dial.setVisibility(View.VISIBLE); controls.setVisibility(View.VISIBLE); runRequest(0, 0);
            } else loadPage();
          }
        });
        root.addView(retry);
        open = new Button(this); open.setText("Open Hermesh");
        open.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                startActivity(new Intent(ThermostatControlActivity.this, MainActivity.class)); finish();
            }
        });
        root.addView(open);
        web = new WebView(this);
        web.setAlpha(0f);
        root.addView(web, 1, 1);
        WebSettings settings = web.getSettings();
        settings.setJavaScriptEnabled(true);
        settings.setAllowFileAccess(false); settings.setAllowContentAccess(false);
        settings.setMixedContentMode(WebSettings.MIXED_CONTENT_NEVER_ALLOW);
        settings.setCacheMode(WebSettings.LOAD_NO_CACHE);
        CookieManager.getInstance().setAcceptCookie(true);
        web.setWebViewClient(new WebViewClient() {
            @Override public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest req) { return true; }
            @Override public void onPageFinished(WebView view, String url) {
                if (!started && gatewayOrigin != null && (gatewayOrigin + "/login").equals(url)) {
                    started = true; ready = true;
                    runRequest(shortcut == 0 || shortcut == 3 ? 0 : shortcut, 0);
                }
            }
            @Override public void onReceivedError(WebView view, WebResourceRequest req, WebResourceError error) {
                if (req.isForMainFrame()) fail("Gateway niet bereikbaar. Controleer wifi.");
            }
            @Override public void onReceivedSslError(WebView view, SslErrorHandler h, SslError error) {
                if (GatewayLocator.pinnedSslMismatch(ThermostatControlActivity.this, error, gatewayOrigin)) {
                    h.proceed(); return;
                }
                h.cancel(); fail("Het gatewaycertificaat kon niet worden gecontroleerd.");
            }
        });
        setContentView(root);
        getWindow().setLayout(Math.min(dp(320), getResources().getDisplayMetrics().widthPixels - dp(24)), -2);
        if (shortcut != 0) { dial.setVisibility(View.GONE); controls.setVisibility(View.GONE); }
        retry.setVisibility(View.GONE); open.setVisibility(View.GONE);
        loadPage();
    }

    private void loadPage() {
        handler.removeCallbacks(sendPendingTarget); pendingTarget = -1;
        ready = false; started = false; busy = false; request++;
        retry.setVisibility(View.GONE); open.setVisibility(View.GONE);
        status.setText("Verbinden met gateway\u2026");
        gatewayOrigin = HermeshWidgetApi.origin(this);
        if (gatewayOrigin == null) { fail("Open Hermesh om de gateway te zoeken."); return; }
        web.loadUrl(gatewayOrigin + "/login");
    }

    private void queueStep(int direction) {
        if (!ready || busy || target10 < 50) return;
        int base = pendingTarget >= 50 ? pendingTarget : target10;
        pendingTarget = Math.max(50, Math.min(350, direction > 0 ? (base / 5 + 1) * 5 : ((base + 4) / 5 - 1) * 5));
        dial.invalidate();
        status.setText("Temperatuur aanpassen\u2026");
        handler.removeCallbacks(sendPendingTarget);
        handler.postDelayed(sendPendingTarget, STEP_DELAY_MS);
    }

    // The WebView supplies its existing Secure/HttpOnly session and the browser Origin.
    // Only validated numeric values are inserted into this fixed script.
    private void runRequest(int operation, int desired) {
        if (busy || !ready || isFinishing()) return;
        busy = true;
        final int serial = ++request;
        deadline = android.os.SystemClock.elapsedRealtime() + 15000;
        status.setText(operation == 0 ? "Ophalen\u2026" : "Instelling versturen\u2026");
        retry.setVisibility(View.GONE); open.setVisibility(View.GONE);
        String script = "(function(){window.__hmWidgetResult=null;" +
            "(async function(){try{" +
            "async function get(p,o){const r=await fetch(p,Object.assign({cache:'no-store',credentials:'same-origin',redirect:'error'},o||{}));" +
            "if(!r.ok){const e=new Error('HTTP '+r.status);e.code=r.status;throw e;}return await r.json();}" +
            "const a=await get('/api/thermostats');const t=a.items.find(x=>x.id===" + thermostatId + ");" +
            "if(!t)throw new Error('Thermostaat niet gevonden');" +
            "const op=" + operation + ";let n=t.target10;" +
            "if(op===1)n=Math.floor(n/5)*5+5;else if(op===-1)n=Math.ceil(n/5)*5-5;else if(op===4)n=" + desired + ";" +
            "n=Math.max(50,Math.min(350,n));" +
            "if(op!==0 && n!==t.target10){await get('/api/thermostat/target',{method:'POST',headers:{'X-Hermesh-Request':'1','Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams({id:t.id,target10:n})});t.target10=n;}" +
            "let temp=null;try{const nodes=await get('/api/nodes');const s=nodes.find(x=>x.nodeId===t.sensor);if(s)temp=s.temperatureC;}catch(_){}" +
            "window.__hmWidgetResult={ok:true,name:t.name,target:t.target10,temp:temp,enabled:t.enabled};" +
            "}catch(e){window.__hmWidgetResult={ok:false,code:e.code||0};}})();})();";
        web.evaluateJavascript(script, null);
        poll(serial);
    }

    private void poll(final int serial) {
        handler.postDelayed(new Runnable() {
          @Override public void run() {
            if (serial != request || isFinishing() || web == null) return;
            if (android.os.SystemClock.elapsedRealtime() > deadline) {
                fail("Geen antwoord van de gateway."); return;
            }
            web.evaluateJavascript("window.__hmWidgetResult || null", new ValueCallback<String>() {
              @Override public void onReceiveValue(String value) {
                if (serial != request || isFinishing()) return;
                try {
                    if (value == null || "null".equals(value)) { poll(serial); return; }
                    JSONObject result = new JSONObject(value);
                    if (!result.optBoolean("ok")) {
                        int code = result.optInt("code");
                        fail(code == 401 ? "Meld je aan in Hermesh." :
                             code == 403 ? "Gateway weigert de opdracht. Open Hermesh en controleer je toegang." :
                             "De opdracht is niet bevestigd. Controleer Hermesh.");
                        return;
                    }
                    busy = false; target10 = result.getInt("target"); pendingTarget = -1;
                    title.setText(result.optString("name", "Thermostaat"));
                    double temp = result.isNull("temp") ? Double.NaN : result.optDouble("temp");
                    current = Double.isNaN(temp) ? "Geen recente meting" : "Huidig " + number(temp) + " \u00b0C";
                    String line = current + (result.optBoolean("enabled") ? "" : " \u00b7 uit");
                    if (getSharedPreferences(ThermostatWidget.PREFS, MODE_PRIVATE)
                            .getInt(ThermostatWidget.KEY + widgetId, -1) == thermostatId)
                        ThermostatWidget.publish(ThermostatControlActivity.this, widgetId, title.getText().toString(), target10, line);
                    dial.invalidate(); status.setText(line);
                    if (shortcut != 0) {
                        Toast.makeText(ThermostatControlActivity.this, "Thermostaat gesynchroniseerd", Toast.LENGTH_SHORT).show();
                        finish();
                    }
                } catch (Exception e) { fail("Antwoord van gateway kon niet worden gelezen."); }
              }
            });
          }
        }, 200);
    }

    private void fail(String text) {
        busy = false; request++; pendingTarget = -1; handler.removeCallbacks(sendPendingTarget);
        status.setText(text); retry.setVisibility(View.VISIBLE); open.setVisibility(View.VISIBLE);
        dial.setVisibility(View.GONE); controls.setVisibility(View.GONE);
    }
    private static String number(double c) {
        return String.format(Locale.forLanguageTag("nl-NL"), "%.1f", Math.round(c * 2) / 2.0);
    }
    @Override protected void onDestroy() {
        request++; handler.removeCallbacksAndMessages(null);
        if (web != null) {
            ((LinearLayout)web.getParent()).removeView(web);
            web.destroy(); web = null;
        }
        super.onDestroy();
    }

    private final class Dial extends View {
        private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        private int preview = -1;
        private boolean dragging;
        private float rotationAngle, lastTouchAngle;
        Dial() { super(ThermostatControlActivity.this); setContentDescription("Draai om de temperatuur aan te passen"); }
        @Override protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            float size = Math.min(getWidth(), getHeight());
            canvas.save();
            canvas.translate((getWidth() - size) / 2, (getHeight() - size) / 2);
            canvas.scale(size / 240f, size / 240f);
            int value = dragging ? preview : pendingTarget >= 50 ? pendingTarget : target10;
            ThermostatDial.draw(canvas, value);
            p.setColor(Color.WHITE); p.setTextAlign(Paint.Align.CENTER); p.setTextSize(35);
            canvas.drawText(value >= 50 ? number(value / 10.0) + "\u00b0" : "\u2014", 120, 119, p);
            p.setColor(0xFFAFC9D8); p.setTextSize(11);
            canvas.drawText(current, 120, 143, p);
            canvas.restore();
        }
        @Override public boolean onTouchEvent(MotionEvent e) {
            if (!ready || busy || target10 < 50) return false;
            float size = Math.min(getWidth(), getHeight());
            float x = e.getX() - getWidth() / 2f, y = e.getY() - getHeight() / 2f;
            float radius = (float)Math.hypot(x, y) / (size / 2);
            float touchAngle = (float)Math.toDegrees(Math.atan2(x, -y));
            if (e.getAction() == MotionEvent.ACTION_DOWN) {
                if (radius < .62f || radius > 1.08f) return false;
                handler.removeCallbacks(sendPendingTarget); pendingTarget = -1;
                dragging = true;
                rotationAngle = Math.max(-135, Math.min(135, touchAngle));
                lastTouchAngle = touchAngle;
            } else if (!dragging) return false;
            if (e.getAction() == MotionEvent.ACTION_CANCEL) { dragging = false; invalidate(); return true; }
            if (e.getAction() != MotionEvent.ACTION_DOWN) {
                float delta = touchAngle - lastTouchAngle;
                if (delta > 180) delta -= 360;
                if (delta < -180) delta += 360;
                rotationAngle = Math.max(-135, Math.min(135, rotationAngle + delta));
                lastTouchAngle = touchAngle;
            }
            preview = Math.max(50, Math.min(350, Math.round((50 + (rotationAngle + 135) * 300 / 270) / 5) * 5));
            invalidate();
            if (e.getAction() == MotionEvent.ACTION_UP) {
                int chosen = preview; dragging = false; performClick(); invalidate();
                if (chosen != target10) runRequest(4, chosen);
            }
            return true;
        }
        @Override public boolean performClick() { super.performClick(); return true; }
    }
}
