package nl.hermesh.dashboard;

import android.content.Context;
import android.content.res.Configuration;
import android.graphics.Color;
import org.json.JSONObject;

final class WidgetStyle {
    final boolean light,outline,compact;
    final int background,card,selectedCard,border,text,muted,accent,onAccent,success,action;
    final int radius,fillResource,borderResource;

    private WidgetStyle(boolean light,boolean outline,boolean compact,int background,int card,int border,
                        int text,int muted,int accent,int success,int action,int radius,
                        int fillResource,int borderResource) {
        this.light=light;this.outline=outline;this.compact=compact;this.background=background;this.card=card;
        this.selectedCard=blend(card,accent,light?0.10f:0.20f);
        this.border=border;this.text=text;this.muted=muted;this.accent=accent;
        this.onAccent=luminance(accent)>0.57f?0xFF172334:0xFFFFFFFF;
        this.success=success;this.action=action;this.radius=radius;
        this.fillResource=fillResource;this.borderResource=borderResource;
    }
    static WidgetStyle load(Context context) {
        JSONObject values=FavoriteWidgetPrefs.appearance(context);
        String theme=values.optString("theme","dark");
        boolean light="light".equals(theme) || ("system".equals(theme) &&
            (context.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK)
                !=Configuration.UI_MODE_NIGHT_YES);
        String accentName=values.optString("accent","blue");
        int accent=accent(accentName,light);
        int action=action(accentName,light);
        int opacity=100-Math.max(0,Math.min(90,values.optInt("transparency",0)));
        int buttonOpacity=100-Math.max(0,Math.min(80,values.optInt("buttonTransparency",0)));
        int panel=light?0xFFFFFFFF:0xFF192936;
        int card=light?0xFFF1F5F9:0xFF203544;
        String backgroundName=values.optString("background","solid");
        if("gradient".equals(backgroundName) || "glow".equals(backgroundName) || "aurora".equals(backgroundName))
            panel=blend(panel,accent,0.10f);
        int border=light?0xFFCBD5E1:0xFF304554;
        boolean outline="outline".equals(values.optString("cardStyle","filled"));
        if(outline) border=blend(border,accent,0.55f);
        String corners=values.optString("corners","soft");
        int fillResource="round".equals(corners)?R.drawable.widget_fill_round:
            "square".equals(corners)?R.drawable.widget_fill_square:R.drawable.widget_fill_soft;
        int borderResource="round".equals(corners)?R.drawable.widget_border_round:
            "square".equals(corners)?R.drawable.widget_border_square:R.drawable.widget_border_soft;
        int radius="round".equals(corners)?22:"square".equals(corners)?2:12;
        return new WidgetStyle(light,outline,"compact".equals(values.optString("density")),opacity(panel,opacity),
            opacity(card,outline?Math.min(opacity,18):opacity),border,
            light?0xFF172334:0xFFE8EEF2,light?0xFF475569:0xFFAABAC7,
            accent,light?0xFF166534:0xFF86D6AA,opacity(action,buttonOpacity),
            radius,fillResource,borderResource);
    }
    static int opacity(int color,int percent) {
        return (Math.max(0,Math.min(100,percent))*255/100<<24)|(color&0x00FFFFFF);
    }
    private static int blend(int base,int tint,float amount) {
        int r=Math.round(Color.red(base)*(1-amount)+Color.red(tint)*amount);
        int g=Math.round(Color.green(base)*(1-amount)+Color.green(tint)*amount);
        int b=Math.round(Color.blue(base)*(1-amount)+Color.blue(tint)*amount);
        return Color.argb(Color.alpha(base),r,g,b);
    }
    private static float luminance(int color) {
        return (Color.red(color)*0.2126f+Color.green(color)*0.7152f+Color.blue(color)*0.0722f)/255f;
    }
    private static int accent(String name,boolean light) {
        switch(name) {
            case "teal":return light?0xFF0F766E:0xFF5EEAD4;
            case "cyan":return light?0xFF0E7490:0xFF67E8F9;
            case "indigo":return light?0xFF4338CA:0xFFA5B4FC;
            case "violet":return light?0xFF6D28D9:0xFFC4B5FD;
            case "magenta":return light?0xFFA21CAF:0xFFF0ABFC;
            case "rose":return light?0xFFBE123C:0xFFFDA4AF;
            case "red":return light?0xFFB91C1C:0xFFFCA5A5;
            case "orange":return light?0xFF9A3412:0xFFFDBA74;
            case "amber":return light?0xFF92400E:0xFFFCD34D;
            case "green":return light?0xFF166534:0xFF86EFAC;
            case "slate":return light?0xFF475569:0xFFCBD5E1;
            default:return light?0xFF1D4ED8:0xFF93C5FD;
        }
    }
    private static int action(String name,boolean light) {
        switch(name) {
            case "teal":return 0xFF0F766E;
            case "cyan":return 0xFF0E7490;
            case "indigo":return 0xFF4338CA;
            case "violet":return 0xFF6D28D9;
            case "magenta":return 0xFFA21CAF;
            case "rose":return 0xFFBE123C;
            case "red":return 0xFFB91C1C;
            case "orange":return light?0xFF9A3412:0xFFC2410C;
            case "amber":return 0xFF92400E;
            case "green":return 0xFF15803D;
            case "slate":return 0xFF475569;
            default:return light?0xFF1D4ED8:0xFF2459A6;
        }
    }
}
