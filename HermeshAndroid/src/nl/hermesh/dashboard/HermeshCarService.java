package nl.hermesh.dashboard;

import android.content.Intent;
import android.os.Handler;
import android.os.Looper;
import androidx.annotation.NonNull;
import androidx.car.app.CarAppService;
import androidx.car.app.CarContext;
import androidx.car.app.Screen;
import androidx.car.app.Session;
import androidx.car.app.SessionInfo;
import androidx.car.app.model.Action;
import androidx.car.app.model.ItemList;
import androidx.car.app.model.ListTemplate;
import androidx.car.app.model.MessageTemplate;
import androidx.car.app.model.Row;
import androidx.car.app.model.Template;
import androidx.car.app.validation.HostValidator;
import org.json.JSONArray;
import org.json.JSONObject;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Een kleine, afzonderlijke Android Auto-weergave voor de bestaande Hermesh-app. */
public final class HermeshCarService extends CarAppService {
    private static final ExecutorService NETWORK = Executors.newSingleThreadExecutor();
    private static final Handler MAIN = new Handler(Looper.getMainLooper());

    @NonNull @Override public HostValidator createHostValidator() {
        return new HostValidator.Builder(this)
            .addAllowedHosts(androidx.car.app.R.array.hosts_allowlist_sample).build();
    }

    @NonNull @Override public Session onCreateSession(@NonNull SessionInfo sessionInfo) {
        return new Session() {
            @NonNull @Override public Screen onCreateScreen(@NonNull Intent intent) {
                return new ThermostatsScreen(getCarContext());
            }
        };
    }

    private static String degrees(int tenths) {
        return String.format(Locale.forLanguageTag("nl-NL"), "%.1f °C", tenths / 10.0);
    }

    private static final class ThermostatsScreen extends Screen {
        private JSONArray thermostats;
        private JSONArray nodes;
        private String error;
        private boolean loading = true;

        ThermostatsScreen(CarContext context) {
            super(context);
            refresh();
        }

        private void refresh() {
            NETWORK.execute(() -> {
                JSONArray newThermostats = null;
                JSONArray newNodes = null;
                String newError = null;
                try {
                    String cookie = HermeshWidgetApi.session(getCarContext());
                    newThermostats = HermeshWidgetApi.thermostats(getCarContext(), cookie);
                    newNodes = HermeshWidgetApi.nodes(getCarContext(), cookie);
                } catch (HermeshWidgetApi.LoginRequired e) {
                    newError = "Open Hermesh op je telefoon en meld je aan";
                } catch (Exception e) {
                    newError = "Gateway niet bereikbaar";
                }
                final JSONArray result = newThermostats;
                final JSONArray nodeResult = newNodes;
                final String message = newError;
                MAIN.post(() -> {
                    thermostats = result;
                    nodes = nodeResult;
                    error = message;
                    loading = false;
                    invalidate();
                });
            });
        }

        @NonNull @Override public Template onGetTemplate() {
            ItemList.Builder list = new ItemList.Builder();
            if (loading) {
                list.addItem(new Row.Builder().setTitle("Thermostaten laden…").build());
            } else if (error != null) {
                list.addItem(new Row.Builder().setTitle(error).build());
            } else if (thermostats == null || thermostats.length() == 0) {
                list.addItem(new Row.Builder().setTitle("Geen thermostaten ingesteld").build());
            } else {
                for (int i = 0; i < thermostats.length(); i++) {
                    JSONObject t = thermostats.optJSONObject(i);
                    if (t == null) continue;
                    int id = t.optInt("id", -1);
                    JSONObject sensor = HermeshWidgetApi.findNode(nodes, t.optLong("sensor", -1));
                    String current = sensor == null || sensor.isNull("temperatureC")
                        ? "Geen actuele meting"
                        : "Huidig " + degrees((int) Math.round(sensor.optDouble("temperatureC") * 10));
                    String status = t.optBoolean("enabled")
                        ? "Doel " + degrees(t.optInt("target10")) + " · " + current
                        : "Uitgeschakeld";
                    Row.Builder row = new Row.Builder()
                        .setTitle(t.optString("name", "Thermostaat"))
                        .addText(status);
                    if (id > 0) row.setOnClickListener(() -> getScreenManager().push(
                        new ThermostatScreen(getCarContext(), id)));
                    list.addItem(row.build());
                }
            }
            return new ListTemplate.Builder().setTitle("Hermesh · thermostaten")
                .setHeaderAction(Action.APP_ICON).setSingleList(list.build()).build();
        }
    }

    private static final class ThermostatScreen extends Screen {
        private final int id;
        private JSONObject thermostat;
        private JSONObject sensor;
        private String error;
        private boolean busy = true;

        ThermostatScreen(CarContext context, int id) {
            super(context);
            this.id = id;
            refresh(0);
        }

        private void refresh(int step) {
            busy = true;
            invalidate();
            NETWORK.execute(() -> {
                JSONObject latest = null;
                JSONObject latestSensor = null;
                String message = null;
                try {
                    String cookie = HermeshWidgetApi.session(getCarContext());
                    latest = HermeshWidgetApi.find(HermeshWidgetApi.thermostats(getCarContext(), cookie), id, "id");
                    if (latest == null) throw new IllegalStateException("Thermostaat ontbreekt");
                    if (step != 0 && latest.optBoolean("enabled")) {
                        int target = latest.optInt("target10");
                        int next = step > 0 ? (int) (Math.floor(target / 5.0) + 1) * 5
                            : (int) (Math.ceil(target / 5.0) - 1) * 5;
                        next = Math.max(50, Math.min(350, next));
                        if (next != target) {
                            HermeshWidgetApi.setTarget(getCarContext(), cookie, id, next);
                            latest.put("target10", next);
                        }
                    }
                    latestSensor = HermeshWidgetApi.findNode(
                        HermeshWidgetApi.nodes(getCarContext(), cookie), latest.optLong("sensor", -1));
                } catch (HermeshWidgetApi.LoginRequired e) {
                    message = "Meld je aan in Hermesh op je telefoon";
                } catch (Exception e) {
                    message = "Gateway of thermostaat niet bereikbaar";
                }
                final JSONObject result = latest;
                final JSONObject node = latestSensor;
                final String resultError = message;
                MAIN.post(() -> {
                    thermostat = result;
                    sensor = node;
                    error = resultError;
                    busy = false;
                    invalidate();
                });
            });
        }

        @NonNull @Override public Template onGetTemplate() {
            String title = thermostat == null ? "Thermostaat" : thermostat.optString("name", "Thermostaat");
            String message;
            if (busy) message = "Thermostaat laden…";
            else if (error != null) message = error;
            else {
                String current = sensor == null || sensor.isNull("temperatureC")
                    ? "Geen actuele meting"
                    : "Huidig " + degrees((int) Math.round(sensor.optDouble("temperatureC") * 10));
                message = "Ingesteld " + degrees(thermostat.optInt("target10")) + "\n" + current;
                if (!thermostat.optBoolean("enabled")) message += "\nUitgeschakeld";
            }
            MessageTemplate.Builder template = new MessageTemplate.Builder(message)
                .setTitle(title).setHeaderAction(Action.BACK);
            if (!busy && error == null && thermostat != null && thermostat.optBoolean("enabled")) {
                template.addAction(new Action.Builder().setTitle("− 0,5 °C")
                    .setOnClickListener(() -> refresh(-1)).build());
                template.addAction(new Action.Builder().setTitle("+ 0,5 °C")
                    .setOnClickListener(() -> refresh(1)).build());
            }
            return template.build();
        }
    }
}
