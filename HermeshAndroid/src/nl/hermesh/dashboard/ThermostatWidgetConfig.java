package nl.hermesh.dashboard;

import android.app.Activity;
import android.appwidget.AppWidgetManager;
import android.content.Intent;
import android.graphics.Color;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.Spinner;
import android.widget.TextView;
import org.json.JSONArray;
import org.json.JSONObject;
import java.util.ArrayList;

public final class ThermostatWidgetConfig extends Activity {
    private int widgetId = AppWidgetManager.INVALID_APPWIDGET_ID;
    private final ArrayList<Integer> ids = new ArrayList<>();
    private Spinner choices;
    private TextView message;
    private Button save;
    private ProgressBar progress;
    private int generation;

    private int dp(int n) { return Math.round(n * getResources().getDisplayMetrics().density); }
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        setResult(RESULT_CANCELED);
        widgetId = getIntent().getIntExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,
            AppWidgetManager.INVALID_APPWIDGET_ID);
        if (widgetId == AppWidgetManager.INVALID_APPWIDGET_ID || !ThermostatWidget.owns(this, widgetId)) {
            finish(); return;
        }
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER_VERTICAL);
        root.setPadding(dp(24), dp(24), dp(24), dp(24));
        root.setBackgroundColor(Color.rgb(23, 38, 51));
        TextView title = new TextView(this);
        title.setText("Thermostaatwidget");
        title.setTextSize(26); title.setTextColor(Color.WHITE);
        root.addView(title);
        message = new TextView(this);
        message.setTextColor(Color.rgb(175, 201, 216));
        message.setPadding(0, dp(12), 0, dp(12));
        root.addView(message);
        progress = new ProgressBar(this);
        root.addView(progress);
        choices = new Spinner(this);
        root.addView(choices);
        save = new Button(this); save.setText("Widget plaatsen"); save.setEnabled(false);
        save.setOnClickListener(new View.OnClickListener() {
          @Override public void onClick(View v) {
            int position = choices.getSelectedItemPosition();
            if (position < 0 || position >= ids.size() || !ThermostatWidget.owns(ThermostatWidgetConfig.this, widgetId)) return;
            getSharedPreferences(ThermostatWidget.PREFS, MODE_PRIVATE).edit()
                .putInt(ThermostatWidget.KEY + widgetId, ids.get(position)).apply();
            ThermostatWidget.refresh(ThermostatWidgetConfig.this, widgetId);
            setResult(RESULT_OK, new Intent().putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID, widgetId));
            finish();
          }
        });
        root.addView(save);
        Button open = new Button(this); open.setText("Open Hermesh");
        open.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { startActivity(new Intent(ThermostatWidgetConfig.this, MainActivity.class)); }
        });
        root.addView(open);
        Button retry = new Button(this); retry.setText("Opnieuw zoeken");
        retry.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { load(); }
        });
        root.addView(retry);
        setContentView(root);
    }

    @Override protected void onResume() {
        super.onResume();
        if (choices != null) load();
    }
    private void load() {
        final int request = ++generation;
        save.setEnabled(false); progress.setVisibility(android.view.View.VISIBLE);
        message.setText("Thermostaten ophalen…");
        String session = null;
        try { session = HermeshWidgetApi.session(this); } catch (HermeshWidgetApi.LoginRequired ignored) {}
        final String cookie = session;
        HermeshWidgetApi.WORK.execute(new Runnable() {
          @Override public void run() {
            try {
                JSONArray items = HermeshWidgetApi.thermostats(ThermostatWidgetConfig.this, cookie);
                ArrayList<String> names = new ArrayList<>();
                ArrayList<Integer> found = new ArrayList<>();
                for (int i = 0; i < items.length(); i++) {
                    JSONObject t = items.optJSONObject(i);
                    if (t != null) {
                        found.add(t.optInt("id"));
                        names.add(t.optString("name", "Thermostaat"));
                    }
                }
                runOnUiThread(new Runnable() {
                  @Override public void run() {
                    if (isFinishing() || request != generation) return;
                    ids.clear(); ids.addAll(found);
                    choices.setAdapter(new ArrayAdapter<String>(ThermostatWidgetConfig.this, android.R.layout.simple_spinner_dropdown_item, names));
                    int old = getSharedPreferences(ThermostatWidget.PREFS, MODE_PRIVATE)
                        .getInt(ThermostatWidget.KEY + widgetId, -1);
                    if (ids.contains(old)) choices.setSelection(ids.indexOf(old));
                    progress.setVisibility(android.view.View.GONE);
                    message.setText(ids.isEmpty() ? "Maak eerst een thermostaat aan in Hermesh." : "Kies een thermostaat.");
                    save.setEnabled(!ids.isEmpty());
                  }
                });
            } catch (Exception e) {
                runOnUiThread(new Runnable() {
                  @Override public void run() {
                    if (isFinishing() || request != generation) return;
                    ids.clear(); choices.setAdapter(null);
                    progress.setVisibility(android.view.View.GONE);
                    message.setText(e instanceof HermeshWidgetApi.LoginRequired
                        ? "Open Hermesh en meld je aan bij de gateway."
                        : "Gateway niet bereikbaar. Controleer wifi en certificaat.");
                  }
                });
            }
          }
        });
    }
}
