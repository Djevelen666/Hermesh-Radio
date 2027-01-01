package nl.hermesh.dashboard;

import android.app.PendingIntent;
import android.appwidget.AppWidgetManager;
import android.appwidget.AppWidgetProvider;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.util.TypedValue;
import android.view.View;
import android.widget.RemoteViews;
import org.json.JSONArray;
import org.json.JSONObject;
import java.util.Locale;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class FavoriteSwitchWidget extends AppWidgetProvider {
    private static final String ACTION="nl.hermesh.dashboard.FAVORITE_SWITCH_WIDGET";
    private static final ExecutorService WORK=Executors.newCachedThreadPool();
    private static final ConcurrentHashMap<String,String> feedback=new ConcurrentHashMap<>();
    private static volatile JSONArray lastNodes=new JSONArray();
    private static volatile JSONObject lastShutters=new JSONObject();

    static boolean owns(Context context,int id) {
        for(int candidate:AppWidgetManager.getInstance(context).getAppWidgetIds(new ComponentName(context,FavoriteSwitchWidget.class)))
            if(candidate==id) return true;
        return false;
    }
    static void refresh(Context context,int id) {
        Intent intent=new Intent(context,FavoriteSwitchWidget.class).setAction(ACTION)
            .setData(Uri.parse("hermesh-widget://cards/refresh/"+id))
            .putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,id).putExtra("slot",-1);
        context.sendBroadcast(intent);
    }
    static void refreshAll(Context context) {
        int[] ids=AppWidgetManager.getInstance(context).getAppWidgetIds(
            new ComponentName(context,FavoriteSwitchWidget.class));
        for(int id:ids) refresh(context,id);
    }
    private static PendingIntent action(Context context,int id,int slot,String command) {
        Intent intent=new Intent(context,FavoriteSwitchWidget.class).setAction(ACTION)
            .setData(Uri.parse("hermesh-widget://cards/"+id+"/"+slot+"/"+command))
            .putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,id).putExtra("slot",slot)
            .putExtra("command",command);
        return PendingIntent.getBroadcast(context,id,intent,
            PendingIntent.FLAG_UPDATE_CURRENT|PendingIntent.FLAG_IMMUTABLE);
    }
    private static PendingIntent openApp(Context context,int id) {
        Intent open=new Intent(context,MainActivity.class).setFlags(Intent.FLAG_ACTIVITY_NEW_TASK|Intent.FLAG_ACTIVITY_CLEAR_TOP);
        return PendingIntent.getActivity(context,id,open,
            PendingIntent.FLAG_UPDATE_CURRENT|PendingIntent.FLAG_IMMUTABLE);
    }
    private static String key(int id,int slot) { return id+":"+slot; }
    static void clearFeedback(int id) {
        for(int slot=0;slot<FavoriteWidgetPrefs.MAX_ITEMS;slot++) feedback.remove(key(id,slot));
    }
    private static int[] grid(Context context,int id) {
        Bundle options=AppWidgetManager.getInstance(context).getAppWidgetOptions(id);
        int height=options.getInt(AppWidgetManager.OPTION_APPWIDGET_MIN_HEIGHT,210);
        if(height<=0) height=210;
        int columns=FavoriteWidgetPrefs.columns(context,id);
        int rows=Math.max(2,Math.min(6,(height-60)/(WidgetStyle.load(context).compact?64:72)));
        return new int[]{rows,columns};
    }
    private static JSONObject node(JSONArray nodes,String item) {
        try {
            if(item.startsWith("climate-")) return HermeshWidgetApi.findNode(nodes,Long.parseLong(item.substring(8)));
            String[] parts=item.split("-");
            if(parts.length==3 && ("io".equals(parts[0]) || "input".equals(parts[0])))
                return HermeshWidgetApi.findNode(nodes,Long.parseLong(parts[1]));
        } catch(NumberFormatException ignored) { }
        return null;
    }
    private static int ioSlot(String item) {
        try {return Integer.parseInt(item.substring(item.lastIndexOf('-')+1));}
        catch(Exception ignored) {return -1;}
    }
    private static JSONObject shutter(JSONObject data,String url) {
        JSONArray devices=data.optJSONArray("devices");
        if(devices!=null) for(int i=0;i<devices.length();i++) {
            JSONObject item=devices.optJSONObject(i);
            if(item!=null && url.equals(item.optString("url"))) return item;
        }
        return null;
    }
    private static String ioName(JSONObject node,int slot) {
        if(node==null) return slot<4?"Input "+(slot+1):"Output "+FavoriteWidgetPrefs.displayNumber(slot);
        JSONArray names=node.optJSONArray("names");
        String name=names==null?"":names.optString(slot,"");
        return name.isEmpty()?slot<4?"Input "+(slot+1):"Output "+FavoriteWidgetPrefs.displayNumber(slot):name;
    }
    private static String oneDecimal(double value) {
        return String.format(Locale.forLanguageTag("nl-NL"),"%.1f",value);
    }
    private static void outputCell(Context context,RemoteViews cell,int widgetId,int slot,String item,JSONArray nodes,WidgetStyle style) {
        JSONObject n=node(nodes,item);int io=ioSlot(item),index=io-4;
        boolean available=n!=null && index>=0 && index<4 && n.optBoolean("online") &&
            !n.optBoolean("revoked") && ((n.optInt("ioEnabledMask")&(1<<io))!=0);
        boolean known=n!=null && index>=0 && index<4 && (n.optInt("outputKnownMask")&(1<<index))!=0;
        boolean on=known && (n.optInt("outputStateMask")&(1<<index))!=0;
        boolean pulse=n!=null && index>=0 && index<4 && (n.optInt("momentaryMask")&(1<<index))!=0;
        String status=feedback.get(key(widgetId,slot));
        cell.setTextViewText(R.id.favorite_name,io>=4 && io<8?ioName(n,io):"Output");
        cell.setTextViewText(R.id.favorite_state,!available?"Offline":pulse?"Puls":!known?"—":on?"AAN":"UIT");
        cell.setTextViewText(R.id.favorite_status,status!=null?status:!available?"Niet bereikbaar":pulse?"Tik voor puls":on?"Tik voor uit":"Tik voor aan");
        cell.setTextColor(R.id.favorite_state,!available?style.muted:on?style.success:style.text);
        if(available && !"Schakelt…".equals(status))
            cell.setOnClickPendingIntent(R.id.favorite_cell,action(context,widgetId,slot,"toggle"));
    }
    private static void inputCell(Context context,RemoteViews cell,int widgetId,int slot,String item,JSONArray nodes,WidgetStyle style) {
        JSONObject n=node(nodes,item);int input=ioSlot(item);
        boolean enabled=n!=null && input>=0 && input<4 && (n.optInt("ioEnabledMask")&(1<<input))!=0;
        boolean online=enabled && n.optBoolean("online") && !n.optBoolean("revoked");
        JSONArray values=n==null?null:n.optJSONArray("analog");
        int value=values==null || input<0 || input>=4?65535:values.optInt(input,65535);
        cell.setTextViewText(R.id.favorite_name,input>=0 && input<4?ioName(n,input):"Input");
        cell.setTextViewText(R.id.favorite_state,online && value!=65535?String.valueOf(value):"—");
        cell.setTextViewText(R.id.favorite_status,!enabled?"Uitgeschakeld":!online?"Node offline":value==65535?"Geen meting":"Analoge waarde · ADC");
        cell.setTextColor(R.id.favorite_state,online && value!=65535?style.accent:style.muted);
        cell.setOnClickPendingIntent(R.id.favorite_cell,openApp(context,widgetId));
    }
    private static void climateCell(Context context,RemoteViews cell,int widgetId,String item,JSONArray nodes,WidgetStyle style) {
        JSONObject n=node(nodes,item);
        boolean fresh=n!=null && n.optBoolean("online") && !n.isNull("temperatureC") && !n.isNull("humidity");
        String unit=FavoriteWidgetPrefs.temperatureUnit(context);
        double temperature=fresh?n.optDouble("temperatureC"):0;
        if("F".equals(unit)) temperature=temperature*9/5+32;
        JSONObject names=n==null?null:n.optJSONObject("sensorNames");
        String sensorName=names==null?"":names.optString("56","");
        cell.setTextViewText(R.id.favorite_name,n==null?"Klimaat":sensorName.isEmpty()?n.optString("name","AHT10"):sensorName);
        cell.setTextViewText(R.id.favorite_state,fresh?oneDecimal(temperature)+" °"+unit:"— °"+unit);
        cell.setTextViewText(R.id.favorite_status,fresh?"Vocht "+oneDecimal(n.optDouble("humidity"))+" %":"Geen recente meting");
        cell.setTextColor(R.id.favorite_state,fresh?style.accent:style.muted);
        cell.setOnClickPendingIntent(R.id.favorite_cell,openApp(context,widgetId));
    }
    private static void shutterCell(Context context,RemoteViews cell,int widgetId,int slot,String item,JSONObject shutters,WidgetStyle style) {
        String url=item.substring(8);
        JSONObject device=shutter(shutters,url);
        boolean ready=shutters.optBoolean("ready") && device!=null;
        boolean slow=ready && device.optBoolean("canSlow") && FavoriteWidgetPrefs.shutterSlow(context,url);
        int closure=device==null?-1:device.optInt("closure",-1);
        String status=feedback.get(key(widgetId,slot));
        cell.setTextViewText(R.id.favorite_name,device==null?"Rolluik":device.optString("label","Rolluik"));
        cell.setTextViewText(R.id.favorite_state,status!=null?status:closure>=0 && closure<=100?
            closure+"% dicht"+(slow?" · stil":""):"Stand onbekend");
        cell.setTextColor(R.id.favorite_state,ready?style.accent:style.muted);
        if(!ready) {
            cell.setTextViewText(R.id.favorite_status,"Connexoon niet actueel");
            cell.setOnClickPendingIntent(R.id.favorite_cell,openApp(context,widgetId));
            return;
        }
        cell.setViewVisibility(R.id.favorite_status,View.GONE);
        cell.setViewVisibility(R.id.favorite_shutter_controls,View.VISIBLE);
        if(device.optBoolean("canOpen"))
            cell.setOnClickPendingIntent(R.id.favorite_open,action(context,widgetId,slot,"open"));
        if(device.optBoolean("canStop"))
            cell.setOnClickPendingIntent(R.id.favorite_stop,action(context,widgetId,slot,"stop"));
        if(device.optBoolean("canClose"))
            cell.setOnClickPendingIntent(R.id.favorite_close,action(context,widgetId,slot,"close"));
    }
    private static void styleSurface(RemoteViews view,int fill,int border,WidgetStyle style,int color) {
        view.setImageViewResource(fill,style.fillResource);
        view.setImageViewResource(border,style.borderResource);
        view.setInt(fill,"setColorFilter",color|0xFF000000);
        view.setInt(fill,"setImageAlpha",(color>>>24)&0xFF);
        view.setInt(border,"setColorFilter",style.border);
    }
    private static void show(Context context,int id,JSONArray nodes,JSONObject shutters) {
        if(!owns(context,id)) return;
        WidgetStyle style=WidgetStyle.load(context);
        RemoteViews view=new RemoteViews(context.getPackageName(),R.layout.favorite_widget);
        styleSurface(view,R.id.favorite_background_fill,R.id.favorite_background_border,style,style.background);
        view.setTextColor(R.id.favorite_title,style.text);
        view.setTextColor(R.id.favorite_refresh,style.accent);
        view.setTextColor(R.id.favorite_config,style.accent);
        view.setOnClickPendingIntent(R.id.favorite_title,openApp(context,id));
        view.setOnClickPendingIntent(R.id.favorite_refresh,action(context,id,-1,"refresh"));
        Intent config=new Intent(context,FavoriteWidgetConfig.class)
            .setAction(AppWidgetManager.ACTION_APPWIDGET_CONFIGURE)
            .setData(Uri.parse("hermesh-widget://cards/config/"+id))
            .putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,id);
        view.setOnClickPendingIntent(R.id.favorite_config,PendingIntent.getActivity(context,id,config,
            PendingIntent.FLAG_UPDATE_CURRENT|PendingIntent.FLAG_IMMUTABLE));
        view.removeAllViews(R.id.favorite_rows);
        String[] selected=FavoriteWidgetPrefs.selected(context,id);
        int[] grid=grid(context,id);
        int columns=grid[1],capacity=grid[0]*columns;
        int pages=Math.max(1,(selected.length+capacity-1)/capacity);
        int page=Math.max(0,Math.min(FavoriteWidgetPrefs.page(context,id),pages-1));
        if(page!=FavoriteWidgetPrefs.page(context,id)) FavoriteWidgetPrefs.page(context,id,page);
        int first=page*capacity;
        int visible=Math.min(capacity,Math.max(0,selected.length-first));
        int rows=Math.max(2,(visible+columns-1)/columns);
        int pagerVisibility=pages>1?View.VISIBLE:View.GONE;
        view.setViewVisibility(R.id.favorite_page_prev,pagerVisibility);
        view.setViewVisibility(R.id.favorite_page_count,pagerVisibility);
        view.setViewVisibility(R.id.favorite_page_next,pagerVisibility);
        if(pages>1) {
            view.setTextViewText(R.id.favorite_page_count,(page+1)+"/"+pages);
            view.setTextColor(R.id.favorite_page_count,style.muted);
            view.setTextColor(R.id.favorite_page_prev,page>0?style.accent:style.muted);
            view.setTextColor(R.id.favorite_page_next,page<pages-1?style.accent:style.muted);
            if(page>0) view.setOnClickPendingIntent(R.id.favorite_page_prev,action(context,id,-1,"page-prev"));
            if(page<pages-1) view.setOnClickPendingIntent(R.id.favorite_page_next,action(context,id,-1,"page-next"));
        }
        for(int row=0;row<rows;row++) {
            RemoteViews rowView=new RemoteViews(context.getPackageName(),R.layout.favorite_widget_row);
            for(int col=0;col<columns;col++) {
                int slot=first+row*columns+col;
                RemoteViews cell=new RemoteViews(context.getPackageName(),R.layout.favorite_widget_cell);
                styleSurface(cell,R.id.favorite_cell_fill,R.id.favorite_cell_border,style,style.card);
                int padding=Math.round(context.getResources().getDisplayMetrics().density*(style.compact?4:6));
                if(columns==3) padding=Math.min(padding,Math.round(context.getResources().getDisplayMetrics().density*3));
                if(columns==4) padding=Math.min(padding,Math.round(context.getResources().getDisplayMetrics().density*2));
                cell.setViewPadding(R.id.favorite_cell_content,padding,padding,padding,padding);
                if(columns>2) {
                    cell.setTextViewTextSize(R.id.favorite_name,TypedValue.COMPLEX_UNIT_SP,columns==3?10:9);
                    cell.setTextViewTextSize(R.id.favorite_state,TypedValue.COMPLEX_UNIT_SP,columns==3?15:12);
                    cell.setTextViewTextSize(R.id.favorite_status,TypedValue.COMPLEX_UNIT_SP,columns==3?9:8);
                    cell.setTextViewTextSize(R.id.favorite_open,TypedValue.COMPLEX_UNIT_SP,columns==3?16:13);
                    cell.setTextViewTextSize(R.id.favorite_close,TypedValue.COMPLEX_UNIT_SP,columns==3?16:13);
                }
                cell.setTextColor(R.id.favorite_name,style.text);
                cell.setTextColor(R.id.favorite_state,style.text);
                cell.setTextColor(R.id.favorite_status,style.muted);
                cell.setTextColor(R.id.favorite_open,style.accent);
                cell.setTextColor(R.id.favorite_stop,style.accent);
                cell.setTextColor(R.id.favorite_close,style.accent);
                if(slot<selected.length) {
                    String item=selected[slot];
                    if(item.startsWith("io-")) outputCell(context,cell,id,slot,item,nodes,style);
                    else if(item.startsWith("input-")) inputCell(context,cell,id,slot,item,nodes,style);
                    else if(item.startsWith("climate-")) climateCell(context,cell,id,item,nodes,style);
                    else if(item.startsWith("shutter:")) shutterCell(context,cell,id,slot,item,shutters,style);
                    else {
                        cell.setTextViewText(R.id.favorite_name,"Onbekende kaart");
                        cell.setTextViewText(R.id.favorite_state,"—");
                        cell.setTextViewText(R.id.favorite_status,"Kies opnieuw via ⚙");
                    }
                } else {
                    cell.setViewVisibility(R.id.favorite_cell,View.INVISIBLE);
                }
                rowView.addView(R.id.favorite_row,cell);
            }
            view.addView(R.id.favorite_rows,rowView);
        }
        AppWidgetManager.getInstance(context).updateAppWidget(id,view);
    }
    private static void update(Context context,int[] ids) {
        JSONArray nodes=new JSONArray();JSONObject shutters=new JSONObject();
        try {
            String cookie=HermeshWidgetApi.session(context);
            try {nodes=HermeshWidgetApi.nodes(context,cookie);}
            catch(Exception ignored) { }
            try {shutters=HermeshWidgetApi.shutters(context,cookie);}
            catch(Exception ignored) { }
        } catch(Exception ignored) { }
        lastNodes=nodes;lastShutters=shutters;
        for(int id:ids) show(context,id,nodes,shutters);
    }
    private static void changePage(Context context,int id,int direction) {
        String[] selected=FavoriteWidgetPrefs.selected(context,id);
        int[] grid=grid(context,id);
        int capacity=grid[0]*grid[1];
        int pages=Math.max(1,(selected.length+capacity-1)/capacity);
        int page=Math.max(0,Math.min(FavoriteWidgetPrefs.page(context,id)+direction,pages-1));
        FavoriteWidgetPrefs.page(context,id,page);
        show(context,id,lastNodes,lastShutters);
        if(lastNodes.length()==0 && !lastShutters.has("ready")) update(context,new int[]{id});
    }
    private static void tapOutput(Context context,int id,int slot,String item) {
        String feedbackKey=key(id,slot);
        if("Schakelt…".equals(feedback.get(feedbackKey))) return;
        feedback.put(feedbackKey,"Schakelt…");show(context,id,lastNodes,lastShutters);
        try {
            String cookie=HermeshWidgetApi.session(context);
            JSONArray nodes=HermeshWidgetApi.nodes(context,cookie);lastNodes=nodes;
            JSONObject n=node(nodes,item);int index=ioSlot(item)-4;
            if(n==null || index<0 || index>3 || !n.optBoolean("online") || n.optBoolean("revoked") ||
                (n.optInt("ioEnabledMask")&(1<<(index+4)))==0 ||
                (n.optInt("outputPendingMask")&(1<<index))!=0) throw new IllegalStateException("Uitgang niet beschikbaar");
            boolean pulse=(n.optInt("momentaryMask")&(1<<index))!=0;
            boolean on=(n.optInt("outputStateMask")&(1<<index))!=0;
            int seq=HermeshWidgetApi.setOutput(context,cookie,n.getLong("nodeId"),index,pulse || !on);
            show(context,id,nodes,lastShutters);
            WORK.execute(()->monitorOutput(context,id,slot,item,index,seq,cookie));
        } catch(Exception error) {
            feedback.put(feedbackKey,"Niet bevestigd");show(context,id,lastNodes,lastShutters);
        }
    }
    private static void tapShutter(Context context,int id,int slot,String item,String command) {
        String feedbackKey=key(id,slot);
        if("Versturen…".equals(feedback.get(feedbackKey))) return;
        feedback.put(feedbackKey,"Versturen…");show(context,id,lastNodes,lastShutters);
        try {
            String cookie=HermeshWidgetApi.session(context);
            JSONObject shutters=HermeshWidgetApi.shutters(context,cookie);lastShutters=shutters;
            String url=item.substring(8);JSONObject device=shutter(shutters,url);
            if(!shutters.optBoolean("ready") || device==null ||
                !device.optBoolean("can"+Character.toUpperCase(command.charAt(0))+command.substring(1)))
                throw new IllegalStateException("Rolluik niet beschikbaar");
            boolean slow=device.optBoolean("canSlow") && FavoriteWidgetPrefs.shutterSlow(context,url);
            HermeshWidgetApi.shutterCommand(context,cookie,url,command,slow);
            feedback.put(feedbackKey,"Verstuurd");show(context,id,lastNodes,shutters);
            WORK.execute(()->{
                try {Thread.sleep(9000);} catch(InterruptedException ignored) {Thread.currentThread().interrupt();}
                feedback.remove(feedbackKey);refresh(context,id);
            });
        } catch(Exception error) {
            feedback.put(feedbackKey,"Niet verzonden");show(context,id,lastNodes,lastShutters);
        }
    }
    private static void monitorOutput(Context context,int id,int slot,String item,int index,int seq,String cookie) {
        String feedbackKey=key(id,slot);
        try {
            long until=System.currentTimeMillis()+8000;
            while(System.currentTimeMillis()<until) {
                Thread.sleep(700);
                JSONArray nodes=HermeshWidgetApi.nodes(context,cookie);lastNodes=nodes;
                JSONObject latest=node(nodes,item);
                if(latest==null) continue;
                JSONArray sequences=latest.optJSONArray("outputSequence");
                if(sequences==null || sequences.optInt(index)!=seq) break;
                if((latest.optInt("outputConfirmedMask")&(1<<index))!=0) {
                    feedback.put(feedbackKey,"Bevestigd");show(context,id,nodes,lastShutters);return;
                }
                if((latest.optInt("outputFailedMask")&(1<<index))!=0) break;
            }
            feedback.put(feedbackKey,"Niet bevestigd");show(context,id,lastNodes,lastShutters);
        } catch(Exception error) {
            feedback.put(feedbackKey,"Niet bevestigd");show(context,id,lastNodes,lastShutters);
        }
    }
    @Override public void onReceive(Context context,Intent intent) {
        if(ACTION.equals(intent.getAction())) {
            int id=intent.getIntExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,AppWidgetManager.INVALID_APPWIDGET_ID);
            int slot=intent.getIntExtra("slot",-1);
            String command=intent.getStringExtra("command");
            if(!owns(context,id)) return;
            Context app=context.getApplicationContext();
            PendingResult result=goAsync();
            WORK.execute(()->{try {
                if(slot<0) {
                    if("page-next".equals(command)) changePage(app,id,1);
                    else if("page-prev".equals(command)) changePage(app,id,-1);
                    else update(app,new int[]{id});
                }
                else {
                    String[] selected=FavoriteWidgetPrefs.selected(app,id);
                    if(slot<selected.length) {
                        String item=selected[slot];
                        if("toggle".equals(command) && item.startsWith("io-")) tapOutput(app,id,slot,item);
                        else if(("open".equals(command) || "stop".equals(command) || "close".equals(command)) &&
                            item.startsWith("shutter:")) tapShutter(app,id,slot,item,command);
                    }
                }
            } finally {result.finish();}});
            return;
        }
        super.onReceive(context,intent);
    }
    @Override public void onUpdate(Context context,AppWidgetManager manager,int[] ids) {
        if(ids.length==0) return;
        Context app=context.getApplicationContext();PendingResult result=goAsync();
        WORK.execute(()->{try {update(app,ids);} finally {result.finish();}});
    }
    @Override public void onDeleted(Context context,int[] ids) {
        for(int id:ids) {FavoriteWidgetPrefs.remove(context,id);clearFeedback(id);}
    }
    @Override public void onAppWidgetOptionsChanged(Context context,AppWidgetManager manager,int id,android.os.Bundle options) {
        refresh(context,id);
    }
}
