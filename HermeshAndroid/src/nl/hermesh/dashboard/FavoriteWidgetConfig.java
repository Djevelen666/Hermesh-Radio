package nl.hermesh.dashboard;

import android.app.Activity;
import android.appwidget.AppWidgetManager;
import android.content.ClipData;
import android.content.Intent;
import android.graphics.drawable.GradientDrawable;
import android.os.Bundle;
import android.view.Gravity;
import android.view.DragEvent;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import org.json.JSONArray;
import org.json.JSONObject;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;

public final class FavoriteWidgetConfig extends Activity {
    private int BACKGROUND,CARD,TEXT,MUTED,ACCENT,BORDER,SELECTED;
    private WidgetStyle widgetStyle;
    private int widgetId=AppWidgetManager.INVALID_APPWIDGET_ID;
    private LinearLayout choices,preview;
    private TextView message,count;
    private final TextView[] columnChoices=new TextView[3];
    private TextView columnHint;
    private Button save;
    private int columns=2;
    private final LinkedHashSet<String> selected=new LinkedHashSet<>();
    private final LinkedHashMap<String,Option> options=new LinkedHashMap<>();
    private int generation;

    private static final class Option {
        final String key,title,detail,icon,section;
        LinearLayout row; TextView check;
        Option(String key,String title,String detail,String icon,String section) {
            this.key=key;this.title=title;this.detail=detail;this.icon=icon;this.section=section;
        }
    }
    private int dp(int value) { return Math.round(value*getResources().getDisplayMetrics().density); }
    private GradientDrawable shape(int color,int border) {
        GradientDrawable result=new GradientDrawable();result.setColor(color);
        result.setCornerRadius(dp(widgetStyle.radius));result.setStroke(dp(1),border);return result;
    }
    private TextView text(String value,int size,int color) {
        TextView view=new TextView(this);view.setText(value);view.setTextSize(size);view.setTextColor(color);return view;
    }
    private LinearLayout column() {
        LinearLayout view=new LinearLayout(this);view.setOrientation(LinearLayout.VERTICAL);return view;
    }
    private void addGap(LinearLayout parent,int height) {
        parent.addView(new View(this),new LinearLayout.LayoutParams(1,dp(height)));
    }
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        setResult(RESULT_CANCELED);
        widgetId=getIntent().getIntExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,AppWidgetManager.INVALID_APPWIDGET_ID);
        if(widgetId==AppWidgetManager.INVALID_APPWIDGET_ID || !FavoriteSwitchWidget.owns(this,widgetId)) {finish();return;}
        widgetStyle=WidgetStyle.load(this);
        BACKGROUND=widgetStyle.background|0xFF000000;
        CARD=widgetStyle.card;TEXT=widgetStyle.text;MUTED=widgetStyle.muted;
        ACCENT=widgetStyle.accent;BORDER=widgetStyle.border;SELECTED=widgetStyle.selectedCard;
        columns=FavoriteWidgetPrefs.columns(this,widgetId);
        for(String key:FavoriteWidgetPrefs.selected(this,widgetId)) if(!key.isEmpty()) selected.add(key);

        LinearLayout root=column();root.setBackgroundColor(BACKGROUND);root.setPadding(dp(18),dp(18),dp(18),dp(14));
        LinearLayout heading=new LinearLayout(this);heading.setGravity(Gravity.CENTER_VERTICAL);
        TextView title=text("Jouw widget",25,TEXT);title.setTypeface(null,1);
        heading.addView(title,new LinearLayout.LayoutParams(0,-2,1));
        TextView retry=text("↻",27,MUTED);retry.setGravity(Gravity.CENTER);
        retry.setContentDescription("Opties opnieuw laden");retry.setOnClickListener(v->load());
        heading.addView(retry,new LinearLayout.LayoutParams(dp(48),dp(48)));
        root.addView(heading);
        TextView intro=text("Kies maximaal 24 kaarten. Houd een gekozen kaart ingedrukt om hem te verslepen. Vergroot de widget voor meer kaarten tegelijk.",13,MUTED);
        root.addView(intro);addGap(root,4);

        ScrollView scroll=new ScrollView(this);scroll.setFillViewport(false);scroll.setVerticalScrollBarEnabled(false);
        LinearLayout content=column();scroll.addView(content);root.addView(scroll,new LinearLayout.LayoutParams(-1,0,1));
        addGap(content,16);
        LinearLayout previewCard=column();previewCard.setPadding(dp(14),dp(12),dp(14),dp(14));
        previewCard.setBackground(shape(CARD,BORDER));
        TextView previewTitle=text("GEKOZEN KAARTEN",12,ACCENT);previewTitle.setTypeface(null,1);previewCard.addView(previewTitle);
        addGap(previewCard,10);preview=column();previewCard.addView(preview);
        content.addView(previewCard);addGap(content,18);

        LinearLayout widthCard=column();widthCard.setPadding(dp(14),dp(12),dp(14),dp(14));
        widthCard.setBackground(shape(CARD,BORDER));
        TextView widthTitle=text("KAARTEN NAAST ELKAAR",12,ACCENT);
        widthTitle.setTypeface(null,1);widthCard.addView(widthTitle);addGap(widthCard,10);
        LinearLayout widthChoices=new LinearLayout(this);
        for(int value=2;value<=4;value++) {
            final int choice=value;
            TextView button=text(value+" per rij",14,TEXT);
            button.setGravity(Gravity.CENTER);button.setContentDescription(value+" kaarten naast elkaar");
            button.setOnClickListener(v->setColumns(choice));
            LinearLayout.LayoutParams params=new LinearLayout.LayoutParams(0,dp(44),1);
            params.setMargins(dp(2),0,dp(2),0);widthChoices.addView(button,params);
            columnChoices[value-2]=button;
        }
        widthCard.addView(widthChoices);
        columnHint=text("",12,MUTED);columnHint.setPadding(0,dp(8),0,0);
        widthCard.addView(columnHint);content.addView(widthCard);addGap(content,18);
        setColumns(columns);

        choices=column();content.addView(choices);
        message=text("Opties laden…",13,MUTED);message.setPadding(0,dp(10),0,dp(8));content.addView(message);

        LinearLayout footer=column();footer.setPadding(0,dp(12),0,0);
        count=text("",13,MUTED);count.setGravity(Gravity.CENTER);footer.addView(count);
        addGap(footer,8);
        save=new Button(this);save.setText("Widget opslaan");save.setAllCaps(false);
        save.setTextColor(widgetStyle.onAccent);save.setTextSize(16);save.setBackground(shape(ACCENT,ACCENT));
        save.setEnabled(false);footer.addView(save,new LinearLayout.LayoutParams(-1,dp(52)));
        save.setOnClickListener(v->save());
        TextView open=text("Open Hermesh",13,MUTED);open.setGravity(Gravity.CENTER);
        open.setPadding(0,dp(13),0,dp(5));open.setOnClickListener(v->startActivity(new Intent(this,MainActivity.class)));
        footer.addView(open);root.addView(footer);
        setContentView(root);updateSelection();
    }
    @Override protected void onResume() {super.onResume();if(choices!=null) load();}
    private void save() {
        if(selected.isEmpty() || selected.size()>FavoriteWidgetPrefs.MAX_ITEMS) return;
        JSONArray ids=new JSONArray();for(String key:selected) ids.put(key);
        FavoriteWidgetPrefs.save(this,widgetId,ids,columns);
        FavoriteSwitchWidget.clearFeedback(widgetId);
        FavoriteSwitchWidget.refresh(this,widgetId);
        setResult(RESULT_OK,new Intent().putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,widgetId));
        finish();
    }
    private void setColumns(int value) {
        columns=Math.max(2,Math.min(4,value));
        for(int i=0;i<columnChoices.length;i++) {
            TextView button=columnChoices[i];
            if(button==null) continue;
            boolean active=i+2==columns;
            button.setBackground(shape(active?ACCENT:SELECTED,active?ACCENT:BORDER));
            button.setTextColor(active?widgetStyle.onAccent:TEXT);
            button.setSelected(active);
        }
        if(columnHint!=null) columnHint.setText(columns==2?
            "Past ook op een smalle widget.":"Vergroot de widget op je startscherm als de kaarten te smal worden.");
    }
    private void updateSelection() {
        if(preview==null) return;
        preview.removeAllViews();
        if(selected.isEmpty()) {
            TextView empty=text("Nog niets gekozen. Tik op een kaart hieronder.",13,MUTED);
            preview.addView(empty);
        } else {
            ArrayList<String> keys=new ArrayList<>(selected);
            for(int start=0;start<keys.size();start+=2) {
                LinearLayout row=new LinearLayout(this);
                for(int index=start;index<Math.min(start+2,keys.size());index++) {
                    String key=keys.get(index);Option option=options.get(key);
                    LinearLayout chip=new LinearLayout(this);chip.setGravity(Gravity.CENTER_VERTICAL);
                    chip.setPadding(dp(8),0,dp(3),0);chip.setBackground(shape(SELECTED,BORDER));
                    TextView label=text("⠿  "+(option==null?"?":option.icon)+"  "+(option==null?"Niet gevonden":option.title),12,TEXT);
                    label.setSingleLine(true);label.setEllipsize(android.text.TextUtils.TruncateAt.END);
                    chip.addView(label,new LinearLayout.LayoutParams(0,-2,1));
                    TextView remove=text("×",22,MUTED);remove.setGravity(Gravity.CENTER);
                    remove.setContentDescription("Verwijder "+(option==null?"niet gevonden kaart":option.title));
                    remove.setOnClickListener(v->{selected.remove(key);updateSelection();});
                    chip.addView(remove,new LinearLayout.LayoutParams(dp(34),dp(44)));
                    chip.setContentDescription("Versleep "+(option==null?"niet gevonden kaart":option.title));
                    chip.setOnLongClickListener(v->v.startDragAndDrop(
                        ClipData.newPlainText("widgetkaart",key),new View.DragShadowBuilder(v),key,0));
                    chip.setOnDragListener((v,event)->{
                        switch(event.getAction()) {
                            case DragEvent.ACTION_DRAG_STARTED: return event.getLocalState() instanceof String;
                            case DragEvent.ACTION_DRAG_ENTERED:
                                v.setBackground(shape(SELECTED,ACCENT));return true;
                            case DragEvent.ACTION_DRAG_EXITED:
                            case DragEvent.ACTION_DRAG_ENDED:
                                v.setBackground(shape(SELECTED,BORDER));return true;
                            case DragEvent.ACTION_DROP:
                                Object source=event.getLocalState();
                                if(source instanceof String) moveSelected((String)source,key);
                                return true;
                            default:return true;
                        }
                    });
                    LinearLayout.LayoutParams params=new LinearLayout.LayoutParams(0,dp(46),1);
                    params.setMargins(dp(2),dp(2),dp(2),dp(2));row.addView(chip,params);
                }
                if(start+1>=keys.size()) row.addView(new View(this),new LinearLayout.LayoutParams(0,dp(46),1));
                preview.addView(row);
            }
        }
        for(Option option:options.values()) if(option.row!=null) {
            boolean checked=selected.contains(option.key);
            option.row.setBackground(shape(checked?SELECTED:CARD,checked?ACCENT:BORDER));
            option.check.setText(checked?"✓":"+");option.check.setTextColor(checked?ACCENT:MUTED);
        }
        int size=selected.size();
        count.setText(size+" / "+FavoriteWidgetPrefs.MAX_ITEMS+" kaarten gekozen");
        save.setEnabled(size>0 && size<=FavoriteWidgetPrefs.MAX_ITEMS);
        save.setAlpha(save.isEnabled()?1f:.5f);
    }
    private void moveSelected(String from,String to) {
        ArrayList<String> order=new ArrayList<>(selected);
        int source=order.indexOf(from),target=order.indexOf(to);
        if(source<0 || target<0 || source==target) return;
        order.remove(source);
        order.add(target,from);
        selected.clear();selected.addAll(order);updateSelection();
    }
    private void addSection(String name,String icon) {
        ArrayList<Option> entries=new ArrayList<>();
        for(Option option:options.values()) if(name.equals(option.section)) entries.add(option);
        LinearLayout header=new LinearLayout(this);header.setGravity(Gravity.CENTER_VERTICAL);
        TextView title=text(icon+"  "+name,17,TEXT);title.setTypeface(null,1);
        header.addView(title,new LinearLayout.LayoutParams(0,-2,1));
        TextView amount=text(String.valueOf(entries.size()),12,MUTED);header.addView(amount);
        choices.addView(header);addGap(choices,8);
        if(entries.isEmpty()) {
            TextView empty=text("Geen apparaten beschikbaar",12,MUTED);
            empty.setPadding(dp(12),dp(6),0,dp(12));choices.addView(empty);
        }
        for(Option option:entries) addOption(option);
        addGap(choices,18);
    }
    private void addOption(Option option) {
        LinearLayout row=new LinearLayout(this);row.setGravity(Gravity.CENTER_VERTICAL);row.setPadding(dp(12),dp(10),dp(12),dp(10));
        TextView icon=text(option.icon,20,ACCENT);icon.setGravity(Gravity.CENTER);
        row.addView(icon,new LinearLayout.LayoutParams(dp(36),dp(40)));
        LinearLayout labels=column();TextView name=text(option.title,15,TEXT);name.setTypeface(null,1);
        name.setSingleLine(true);name.setEllipsize(android.text.TextUtils.TruncateAt.END);
        TextView detail=text(option.detail,12,MUTED);detail.setSingleLine(true);
        detail.setEllipsize(android.text.TextUtils.TruncateAt.END);
        labels.addView(name);labels.addView(detail);
        LinearLayout.LayoutParams labelParams=new LinearLayout.LayoutParams(0,-2,1);
        labelParams.setMargins(dp(7),0,dp(8),0);row.addView(labels,labelParams);
        TextView check=text("+",19,MUTED);check.setGravity(Gravity.CENTER);
        row.addView(check,new LinearLayout.LayoutParams(dp(30),dp(34)));
        option.row=row;option.check=check;
        row.setContentDescription(option.title+". "+option.detail);
        row.setOnClickListener(v->{
            if(selected.contains(option.key)) selected.remove(option.key);
            else if(selected.size()<FavoriteWidgetPrefs.MAX_ITEMS) selected.add(option.key);
            else {message.setText("Er passen maximaal 24 kaarten in één widget.");return;}
            message.setText("Tik op een kaart om hem toe te voegen. Tik boven op × om hem weg te halen.");
            updateSelection();
        });
        LinearLayout.LayoutParams params=new LinearLayout.LayoutParams(-1,-2);params.bottomMargin=dp(8);
        choices.addView(row,params);
    }
    private static String nodeName(JSONObject node) {
        String name=node.optString("name","");return name.isEmpty()?"Node "+node.optLong("nodeId"):name;
    }
    private static String sensorName(JSONObject node) {
        JSONObject names=node.optJSONObject("sensorNames");
        String name=names==null?"":names.optString("56","");
        return name.isEmpty()?"AHT10 · "+nodeName(node):name;
    }
    private static String ioName(JSONObject node,int slot) {
        JSONArray names=node.optJSONArray("names");String name=names==null?"":names.optString(slot,"");
        if(!name.isEmpty()) return name;
        return slot<4?"Input "+(slot+1):"Output "+FavoriteWidgetPrefs.displayNumber(slot);
    }
    private void load() {
        final int request=++generation;
        message.setText("Apparaten ophalen…");save.setEnabled(false);
        HermeshWidgetApi.WORK.execute(()->{
            try {
                String cookie=HermeshWidgetApi.session(this);
                JSONArray nodes=HermeshWidgetApi.nodes(this,cookie);
                JSONObject shutters;boolean shutterFailed=false;
                try {shutters=HermeshWidgetApi.shutters(this,cookie);}
                catch(Exception ignored) {shutters=new JSONObject();shutterFailed=true;}
                final boolean missingShutters=shutterFailed;
                LinkedHashMap<String,Option> found=new LinkedHashMap<>();
                for(int i=0;i<nodes.length();i++) {
                    JSONObject node=nodes.optJSONObject(i);
                    if(node==null || !node.optBoolean("paired") || node.optBoolean("revoked")) continue;
                    long id=node.optLong("nodeId");String owner=nodeName(node);
                    int enabled=node.optInt("ioEnabledMask");
                    for(int slot=4;slot<8;slot++) if((enabled&(1<<slot))!=0) {
                        String key="io-"+id+"-"+slot;
                        found.put(key,new Option(key,ioName(node,slot),owner+" · schakelaar","⏻","Uitgangen"));
                    }
                    JSONArray addresses=node.optJSONArray("i2cAddresses");boolean aht=false;
                    if(addresses!=null) for(int j=0;j<addresses.length();j++) if(addresses.optInt(j)==0x38) aht=true;
                    if((node.optBoolean("i2cEnabled") && aht) || !node.isNull("temperatureC")) {
                        String key="climate-"+id;
                        found.put(key,new Option(key,sensorName(node),owner+" · temperatuur en luchtvochtigheid","°","Klimaat"));
                    }
                    for(int slot=0;slot<4;slot++) if((enabled&(1<<slot))!=0) {
                        String key="input-"+id+"-"+slot;
                        found.put(key,new Option(key,ioName(node,slot),owner+" · analoge waarde","▤","Ingangen"));
                    }
                }
                JSONArray devices=shutters.optJSONArray("devices");
                if(devices!=null) for(int i=0;i<devices.length();i++) {
                    JSONObject shutter=devices.optJSONObject(i);if(shutter==null) continue;
                    String url=shutter.optString("url","");if(url.isEmpty()) continue;
                    String key="shutter:"+url;
                    found.put(key,new Option(key,shutter.optString("label","Rolluik"),
                        shutter.optBoolean("available")?"Connexoon io · open / stop / sluit":"Connexoon io · Somfy meldt offline",
                        "↕","Rolluiken"));
                }
                runOnUiThread(()->{
                    if(isFinishing() || request!=generation) return;
                    options.clear();options.putAll(found);choices.removeAllViews();
                    addSection("Uitgangen","⏻");addSection("Rolluiken","↕");
                    addSection("Klimaat","°");addSection("Ingangen","▤");
                    message.setText(missingShutters?"Connexoon kon niet worden opgehaald. Tik rechtsboven op ↻ om opnieuw te proberen.":
                        "Tik op een kaart om hem toe te voegen. Tik boven op × om hem weg te halen.");
                    updateSelection();
                });
            } catch(Exception error) {
                runOnUiThread(()->{
                    if(isFinishing() || request!=generation) return;
                    message.setText(error instanceof HermeshWidgetApi.LoginRequired?
                        "Open Hermesh en meld je aan om apparaten te kiezen.":
                        "Gateway niet bereikbaar. Tik rechtsboven op ↻ om opnieuw te laden.");
                    updateSelection();
                });
            }
        });
    }
}
