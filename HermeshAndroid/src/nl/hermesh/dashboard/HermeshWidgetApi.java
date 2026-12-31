package nl.hermesh.dashboard;

import android.content.Context;
import android.webkit.CookieManager;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URLEncoder;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

final class HermeshWidgetApi {
    static final ExecutorService WORK = Executors.newSingleThreadExecutor();
    static final class LoginRequired extends IOException {}

    static String origin(Context context) { return GatewayLocator.saved(context); }
    static String session(Context context) throws LoginRequired {
        String origin = origin(context);
        if (origin == null) throw new LoginRequired();
        String cookies;
        try { cookies = CookieManager.getInstance().getCookie(origin + "/"); }
        catch (RuntimeException e) { throw new LoginRequired(); }
        if (cookies != null) {
            for (String part : cookies.split(";")) {
                String cookie = part.trim();
                if (cookie.matches("__Host-Hermesh=[0-9a-f]{64}")) return cookie;
            }
        }
        throw new LoginRequired();
    }

    private static String request(Context context, String cookie, String path, String form) throws IOException {
        if (cookie == null) throw new LoginRequired();
        String origin = origin(context);
        if (origin == null) throw new IOException("Gatewayadres onbekend");
        HttpURLConnection c;
        try { c = GatewayLocator.openPinned(context, origin, path); }
        catch (Exception error) { throw new IOException("Gatewaycertificaat ongeldig", error); }
        c.setInstanceFollowRedirects(false);
        c.setConnectTimeout(2500);
        c.setReadTimeout(2500);
        c.setUseCaches(false);
        c.setRequestProperty("Cookie", cookie);
        c.setRequestProperty("Cache-Control", "no-store");
        try {
            if (form != null) {
                c.setRequestMethod("POST");
                c.setRequestProperty("Origin", origin);
                c.setRequestProperty("X-Hermesh-Request", "1");
                c.setRequestProperty("Content-Type", "application/x-www-form-urlencoded");
                c.setDoOutput(true);
                byte[] bytes = form.getBytes(StandardCharsets.UTF_8);
                c.setFixedLengthStreamingMode(bytes.length);
                try (OutputStream out = c.getOutputStream()) { out.write(bytes); }
            }
            int status = c.getResponseCode();
            if (status == 401 || status == 403 || status == 303) throw new LoginRequired();
            if (status < 200 || status >= 300) throw new IOException("Gateway HTTP " + status);
            try (InputStream in = c.getInputStream(); ByteArrayOutputStream out = new ByteArrayOutputStream()) {
                byte[] buffer = new byte[4096];
                int count;
                while ((count = in.read(buffer)) != -1) {
                    if (out.size() + count > 2_000_000) throw new IOException("Antwoord te groot");
                    out.write(buffer, 0, count);
                }
                return new String(out.toByteArray(), StandardCharsets.UTF_8);
            }
        } finally { c.disconnect(); }
    }

    static JSONArray thermostats(Context context, String cookie) throws IOException, JSONException {
        return new JSONObject(request(context, cookie, "/api/thermostats", null)).getJSONArray("items");
    }
    static JSONArray nodes(Context context, String cookie) throws IOException, JSONException {
        return new JSONArray(request(context, cookie, "/api/nodes", null));
    }
    static JSONObject shutters(Context context,String cookie) throws IOException,JSONException {
        return new JSONObject(request(context,cookie,"/api/connexoon/devices",null));
    }
    static void shutterCommand(Context context,String cookie,String url,String action,boolean slow)
        throws IOException,JSONException {
        if(url==null || url.isEmpty() || url.length()>=128 ||
            !("open".equals(action) || "stop".equals(action) || "close".equals(action)))
            throw new IOException("Ongeldige rolluikopdracht");
        String form="url="+URLEncoder.encode(url,"UTF-8")+"&action="+action+
            (slow && !"stop".equals(action)?"&slow=1":"");
        JSONObject response=new JSONObject(request(context,cookie,"/api/connexoon/command",form));
        if(!response.optBoolean("queued")) throw new IOException("Opdracht niet verzonden");
    }
    static int setOutput(Context context,String cookie,long node,int index,boolean on) throws IOException,JSONException {
        if(node<=0 || index<0 || index>3) throw new IOException("Ongeldige uitgang");
        JSONObject response=new JSONObject(request(context,cookie,"/api/node/output",
            "nodeId="+node+"&index="+index+"&state="+(on?1:0)));
        int sequence=response.optInt("sequence",0);
        if(!response.optBoolean("ok") || sequence==0) throw new IOException("Opdracht niet verzonden");
        return sequence;
    }
    static JSONObject dailyReport(Context context, String cookie) throws IOException, JSONException {
        return new JSONObject(request(context, cookie, "/api/reports/daily?summary=1", null));
    }
    static JSONObject thermostatInfo(Context context, String cookie) throws IOException, JSONException {
        return new JSONObject(request(context,cookie,"/api/thermostats",null));
    }
    static JSONArray thermostatModeEvents(Context context,String cookie,int id) throws IOException, JSONException {
        if(id<1 || id>4) throw new IOException("Ongeldige thermostaat");
        return new JSONObject(request(context,cookie,"/api/thermostat/modes?id="+id,null)).getJSONArray("events");
    }
    static JSONObject find(JSONArray items, int id, String key) {
        for (int i = 0; i < items.length(); i++) {
            JSONObject item = items.optJSONObject(i);
            if (item != null && item.optLong(key, -1) == id) return item;
        }
        return null;
    }
    static JSONObject findNode(JSONArray items, long id) {
        for (int i = 0; i < items.length(); i++) {
            JSONObject item = items.optJSONObject(i);
            if (item != null && item.optLong("nodeId", -1) == id) return item;
        }
        return null;
    }
    static void setTarget(Context context, String cookie, int id, int target10) throws IOException {
        if (id < 1 || id > 4 || target10 < 50 || target10 > 350) throw new IOException("Ongeldige instelling");
        request(context, cookie, "/api/thermostat/target", "id=" + id + "&target10=" + target10);
    }
    private HermeshWidgetApi() {}
}
