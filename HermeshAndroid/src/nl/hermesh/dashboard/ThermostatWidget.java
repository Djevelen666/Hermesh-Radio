package nl.hermesh.dashboard;

import android.app.PendingIntent;
import android.appwidget.AppWidgetManager;
import android.appwidget.AppWidgetProvider;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Bundle;
import android.util.TypedValue;
import android.view.View;
import android.widget.RemoteViews;
import org.json.JSONArray;
import org.json.JSONObject;
import java.util.Locale;

public final class ThermostatWidget extends AppWidgetProvider {
    private static final String ACTION = "nl.hermesh.dashboard.THERMOSTAT_WIDGET";
    static final String PREFS = "thermostat_widgets";
    static final String KEY = "thermostat_";

    static boolean owns(Context context, int id) {
        AppWidgetManager manager = AppWidgetManager.getInstance(context);
        for (int candidate : manager.getAppWidgetIds(new ComponentName(context, ThermostatWidget.class)))
            if (candidate == id) return true;
        return false;
    }

    static void refresh(Context context, int id) {
        Intent intent = new Intent(context, ThermostatWidget.class).setAction(ACTION)
            .setData(Uri.parse("hermesh-widget://refresh/" + id))
            .putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID, id).putExtra("step", 0);
        context.sendBroadcast(intent);
    }

    private static PendingIntent action(Context context, int id, int step) {
        Intent intent = new Intent(context, ThermostatControlActivity.class)
            .setData(Uri.parse("hermesh-widget://control/" + id + "/" + step))
            .putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID, id).putExtra("step", step);
        return PendingIntent.getActivity(context, id, intent,
            PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
    }

    private static RemoteViews base(Context context, int id) {
        RemoteViews views = new RemoteViews(context.getPackageName(), R.layout.thermostat_widget);
        Intent open = new Intent(context, MainActivity.class)
            .setFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP);
        views.setOnClickPendingIntent(R.id.widget_title, PendingIntent.getActivity(context, id, open,
            PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE));
        Intent config = new Intent(context, ThermostatWidgetConfig.class)
            .setAction(AppWidgetManager.ACTION_APPWIDGET_CONFIGURE)
            .setData(Uri.parse("hermesh-widget://config/" + id))
            .putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID, id);
        views.setOnClickPendingIntent(R.id.widget_config, PendingIntent.getActivity(context, id, config,
            PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE));
        views.setOnClickPendingIntent(R.id.widget_refresh, action(context, id, 3));
        return views;
    }

    private static String temperature(double c) {
        return number(c) + " \u00b0C";
    }

    private static String number(double c) {
        return String.format(Locale.forLanguageTag("nl-NL"), "%.1f", Math.round(c * 2) / 2.0);
    }

    private static void show(Context context, int id, String title, int target10, String current, boolean controls) {
        RemoteViews views = base(context, id);
        views.setTextViewText(R.id.widget_title, title);
        views.setImageViewBitmap(R.id.widget_dial, ThermostatDial.render(target10));
        views.setTextViewText(R.id.widget_target, target10 >= 50 ? number(target10 / 10.0) : "\u2014");
        views.setViewVisibility(R.id.widget_unit, target10 >= 50 ? View.VISIBLE : View.GONE);
        views.setTextViewText(R.id.widget_current, current);
        Bundle options = AppWidgetManager.getInstance(context).getAppWidgetOptions(id);
        int width = options.getInt(AppWidgetManager.OPTION_APPWIDGET_MIN_WIDTH, 180);
        int height = options.getInt(AppWidgetManager.OPTION_APPWIDGET_MIN_HEIGHT, 210);
        int diameter = Math.max(75, Math.min(300, Math.min(width - 24, height - 108)));
        views.setTextViewTextSize(R.id.widget_target, TypedValue.COMPLEX_UNIT_SP, Math.max(16, Math.min(44, diameter * .20f)));
        views.setTextViewTextSize(R.id.widget_unit, TypedValue.COMPLEX_UNIT_SP, Math.max(9, Math.min(17, diameter * .075f)));
        views.setTextViewTextSize(R.id.widget_current, TypedValue.COMPLEX_UNIT_SP, Math.max(9, Math.min(16, diameter * .075f)));
        views.setTextColor(R.id.widget_minus, controls ? 0xFFFFFFFF : 0xFF8095A1);
        views.setTextColor(R.id.widget_plus, controls ? 0xFFFFFFFF : 0xFF8095A1);
        if (controls) {
            views.setOnClickPendingIntent(R.id.widget_dial_area, action(context, id, 0));
            views.setOnClickPendingIntent(R.id.widget_minus, action(context, id, -1));
            views.setOnClickPendingIntent(R.id.widget_plus, action(context, id, 1));
        }
        AppWidgetManager.getInstance(context).updateAppWidget(id, views);
    }

    static void publish(Context context, int id, String title, int target10, String current) {
        if (owns(context, id)) show(context, id, title, target10, current, true);
    }

    private static void update(Context context, int[] ids, int step, String cookie) {
        SharedPreferences prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        try {
            JSONArray thermostats = HermeshWidgetApi.thermostats(context, cookie);
            if (step != 0 && ids.length == 1) {
                int selected = prefs.getInt(KEY + ids[0], -1);
                JSONObject t = HermeshWidgetApi.find(thermostats, selected, "id");
                if (t == null) throw new IllegalStateException("Thermostaat niet gevonden");
                int target = t.getInt("target10");
                int next = step > 0 ? (int)(Math.floor(target / 5.0) + 1) * 5
                                    : (int)(Math.ceil(target / 5.0) - 1) * 5;
                next = Math.max(50, Math.min(350, next));
                if (next != target) {
                    HermeshWidgetApi.setTarget(context, cookie, selected, next);
                    t.put("target10", next);
                }
            }
            JSONArray nodes = HermeshWidgetApi.nodes(context, cookie);
            for (int id : ids) {
                if (!owns(context, id)) continue;
                JSONObject t = HermeshWidgetApi.find(thermostats, prefs.getInt(KEY + id, -1), "id");
                if (t == null) {
                    show(context, id, "Hermesh Thermostaat", -1, "Kies een thermostaat via ⚙", false);
                    continue;
                }
                JSONObject sensor = HermeshWidgetApi.findNode(nodes, t.optLong("sensor", -1));
                String current = sensor == null || sensor.isNull("temperatureC")
                    ? "Geen recente meting" : "Huidig " + temperature(sensor.optDouble("temperatureC"));
                if (!t.optBoolean("enabled")) current += " · uit";
                show(context, id, t.optString("name", "Thermostaat"),
                    t.getInt("target10"), current, true);
            }
        } catch (Exception e) {
            String message = e instanceof HermeshWidgetApi.LoginRequired
                ? "Open Hermesh en meld je aan"
                : step == 0 ? "Gateway niet bereikbaar · tik ↻" : "Controleer instelling in Hermesh";
            for (int id : ids) if (owns(context, id))
                show(context, id, "Hermesh Thermostaat", -1, message, false);
        }
    }

    private void enqueue(Context context, int[] ids, int step) {
        Context app = context.getApplicationContext();
        String session = null;
        try { session = HermeshWidgetApi.session(app); } catch (HermeshWidgetApi.LoginRequired ignored) {}
        final String cookie = session;
        PendingResult result = goAsync();
        HermeshWidgetApi.WORK.execute(new Runnable() {
            @Override public void run() {
                try { update(app, ids, step, cookie); } finally { result.finish(); }
            }
        });
    }

    @Override public void onReceive(Context context, Intent intent) {
        if (ACTION.equals(intent.getAction())) {
            int id = intent.getIntExtra(AppWidgetManager.EXTRA_APPWIDGET_ID, AppWidgetManager.INVALID_APPWIDGET_ID);
            int step = intent.getIntExtra("step", 0);
            if ((step == -1 || step == 0 || step == 1) && owns(context, id))
                enqueue(context, new int[] { id }, step);
            return;
        }
        super.onReceive(context, intent);
    }

    @Override public void onUpdate(Context context, AppWidgetManager manager, int[] ids) {
        if (ids.length > 0) enqueue(context, ids, 0);
    }

    @Override public void onDeleted(Context context, int[] ids) {
        SharedPreferences.Editor editor = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit();
        for (int id : ids) editor.remove(KEY + id);
        editor.apply();
    }

    @Override public void onAppWidgetOptionsChanged(Context context, AppWidgetManager manager, int id, Bundle options) {
        refresh(context, id);
    }
}
