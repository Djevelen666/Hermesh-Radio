package nl.hermesh.dashboard;

import android.appwidget.AppWidgetManager;
import android.content.Context;
import android.content.SharedPreferences;
import android.os.Bundle;
import android.webkit.WebView;
import org.json.JSONArray;
import org.json.JSONObject;

final class FavoriteWidgetPrefs {
    static final String PREFS="favorite_widgets";
    static final String ORDER="dashboard_favorites";
    static final String SELECTED="selected_";
    static final String PAGE="page_";
    static final String COLUMNS="columns_";
    static final String SLOW="shutter_slow";
    static final String UNIT="temperature_unit";
    static final String APPEARANCE="appearance";
    static final int MAX_ITEMS=24;

    static JSONArray array(Context context,String key) {
        try { return new JSONArray(context.getSharedPreferences(PREFS,0).getString(key,"[]")); }
        catch(Exception ignored) { return new JSONArray(); }
    }
    static void capture(Context context,WebView web) {
        if(web==null || web.getUrl()==null || !web.getUrl().startsWith(GatewayLocator.saved(context)+"/")) return;
        web.evaluateJavascript("localStorage.getItem('hermeshDeviceDashboardV1')",value -> {
            try {
                String stored=new JSONArray("["+value+"]").getString(0);
                JSONArray order=new JSONObject(stored).optJSONArray("favorites");
                if(order==null) return;
                JSONArray outputs=new JSONArray();
                for(int i=0;i<order.length();i++) {
                    String id=order.optString(i,"");
                    if(id.matches("io-[0-9]+-[4-7]")) outputs.put(id);
                }
                context.getSharedPreferences(PREFS,0).edit().putString(ORDER,outputs.toString()).apply();
            } catch(Exception ignored) { }
        });
        web.evaluateJavascript("localStorage.getItem('hermeshShutterSlowV1')",value -> {
            try {
                String stored=new JSONArray("["+value+"]").getString(0);
                JSONObject speeds=new JSONObject(stored);
                context.getSharedPreferences(PREFS,0).edit().putString(SLOW,speeds.toString()).apply();
            } catch(Exception ignored) { }
        });
        web.evaluateJavascript("localStorage.getItem('hermeshDeviceAppearanceV1')",value -> {
            try {
                String stored=new JSONArray("["+value+"]").getString(0);
                JSONObject appearance=new JSONObject(stored);
                String unit=appearance.optString("tempUnit","C");
                SharedPreferences preferences=context.getSharedPreferences(PREFS,0);
                boolean changed=!stored.equals(preferences.getString(APPEARANCE,""));
                preferences.edit().putString(UNIT,"F".equals(unit)?"F":"C")
                    .putString(APPEARANCE,stored).apply();
                if(changed) FavoriteSwitchWidget.refreshAll(context);
            } catch(Exception ignored) { }
        });
    }
    static JSONObject appearance(Context context) {
        try { return new JSONObject(context.getSharedPreferences(PREFS,0).getString(APPEARANCE,"{}")); }
        catch(Exception ignored) { return new JSONObject(); }
    }
    static String[] selected(Context context,int widgetId) {
        JSONArray arr=array(context,SELECTED+widgetId);
        String[] result=new String[Math.min(MAX_ITEMS,arr.length())];
        for(int i=0;i<result.length;i++) result[i]=arr.optString(i,"");
        return result;
    }
    static int displayNumber(int slot) {
        return slot==4?1:slot==6?2:slot==7?3:4;
    }
    static boolean shutterSlow(Context context,String url) {
        try { return new JSONObject(context.getSharedPreferences(PREFS,0).getString(SLOW,"{}"))
            .optBoolean(url,false); }
        catch(Exception ignored) { return false; }
    }
    static String temperatureUnit(Context context) {
        return context.getSharedPreferences(PREFS,0).getString(UNIT,"C");
    }
    static int columns(Context context,int widgetId) {
        SharedPreferences preferences=context.getSharedPreferences(PREFS,0);
        if(!preferences.contains(COLUMNS+widgetId)) {
            // Keep the former resize-based layout for existing widgets until the user chooses a width.
            Bundle options=AppWidgetManager.getInstance(context).getAppWidgetOptions(widgetId);
            int width=options==null?260:options.getInt(AppWidgetManager.OPTION_APPWIDGET_MIN_WIDTH,260);
            return Math.max(2,Math.min(4,(Math.max(1,width)-20)/120));
        }
        int value=preferences.getInt(COLUMNS+widgetId,2);
        return Math.max(2,Math.min(4,value));
    }
    static void save(Context context,int widgetId,JSONArray ids,int columns) {
        context.getSharedPreferences(PREFS,0).edit().putString(SELECTED+widgetId,ids.toString())
            .putInt(COLUMNS+widgetId,Math.max(2,Math.min(4,columns)))
            .putInt(PAGE+widgetId,0).apply();
    }
    static int page(Context context,int widgetId) {
        return context.getSharedPreferences(PREFS,0).getInt(PAGE+widgetId,0);
    }
    static void page(Context context,int widgetId,int value) {
        context.getSharedPreferences(PREFS,0).edit().putInt(PAGE+widgetId,Math.max(0,value)).apply();
    }
    static void remove(Context context,int widgetId) {
        context.getSharedPreferences(PREFS,0).edit().remove(SELECTED+widgetId)
            .remove(PAGE+widgetId).remove(COLUMNS+widgetId).apply();
    }
    private FavoriteWidgetPrefs() {}
}
