package nl.hermesh.dashboard;

import android.Manifest;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.job.JobInfo;
import android.app.job.JobParameters;
import android.app.job.JobScheduler;
import android.app.job.JobService;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.util.Log;
import java.util.concurrent.Future;
import java.util.Date;
import org.json.JSONObject;
import org.json.JSONArray;

public final class DailyReportJob extends JobService {
    private static final String CHANNEL = "hermesh_daily_report";
    private static final String WOOD_CHANNEL = "hermesh_wood_mode";
    private static final int JOB_ID = 509;
    private Future<?> running;

    static SharedPreferences preferences(Context context) {
        return context.getSharedPreferences("hermesh_daily_reports", Context.MODE_PRIVATE);
    }

    static boolean enabled(Context context) {
        return preferences(context).getBoolean("enabled", false);
    }
    static boolean woodEnabled(Context context) {
        return preferences(context).getBoolean("woodEnabled",false);
    }
    static boolean anyEnabled(Context context) { return enabled(context) || woodEnabled(context); }

    static void configure(Context context, boolean enabled) {
        preferences(context).edit().putBoolean("enabled", enabled).apply();
        refreshSchedule(context);
    }
    static void configureWood(Context context,boolean enabled) {
        boolean wasEnabled=woodEnabled(context);
        SharedPreferences.Editor change=preferences(context).edit().putBoolean("woodEnabled",enabled);
        if(enabled && !wasEnabled) change.putLong("woodLast",System.currentTimeMillis()/1000L)
            .putString("woodInstallation","");
        change.apply();
        refreshSchedule(context);
    }
    private static void refreshSchedule(Context context) {
        JobScheduler scheduler = context.getSystemService(JobScheduler.class);
        if (!anyEnabled(context)) {
            scheduler.cancel(JOB_ID);
            return;
        }
        if (scheduler.getPendingJob(JOB_ID) == null) {
            JobInfo job = new JobInfo.Builder(JOB_ID, new ComponentName(context, DailyReportJob.class))
                .setRequiredNetworkType(JobInfo.NETWORK_TYPE_ANY)
                .setPeriodic(15 * 60 * 1000L)
                .setPersisted(true)
                .build();
            if (scheduler.schedule(job) != JobScheduler.RESULT_SUCCESS) {
                Log.w("Hermesh", "Periodieke rapportcontrole kon niet worden gepland");
            }
        }
    }
    static void refresh(Context context) { refreshSchedule(context); }

    static void checkSoon(Context context) {
        Context app = context.getApplicationContext();
        if (anyEnabled(app)) HermeshWidgetApi.WORK.execute(() -> check(app));
    }

    private static void check(Context context) {
        if (!anyEnabled(context)) return;
        if (Build.VERSION.SDK_INT >= 33 && context.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)
                != PackageManager.PERMISSION_GRANTED) return;
        NotificationManager manager = context.getSystemService(NotificationManager.class);
        if (!manager.areNotificationsEnabled()) return;
        if (enabled(context)) checkDaily(context,manager);
        if (woodEnabled(context)) checkWood(context,manager);
    }

    private static void checkDaily(Context context,NotificationManager manager) {
        try {
            JSONObject data = HermeshWidgetApi.dailyReport(context, HermeshWidgetApi.session(context));
            long timestamp = data.optLong("latest", 0);
            String installation = data.optString("installationId", "");
            if (timestamp <= 0 || !installation.matches("[0-9a-f]{32}")) return;
            SharedPreferences prefs = preferences(context);
            if (installation.equals(prefs.getString("installation", "")) && timestamp <= prefs.getLong("last", 0)) return;
            if (Thread.currentThread().isInterrupted() || !enabled(context)) return;

            manager.createNotificationChannel(new NotificationChannel(CHANNEL, "24-uursrapport",
                NotificationManager.IMPORTANCE_DEFAULT));
            if (manager.getNotificationChannel(CHANNEL).getImportance() == NotificationManager.IMPORTANCE_NONE) return;
            Intent open = new Intent(context, MainActivity.class).setData(Uri.parse("hermesh://daily-report"))
                .addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP);
            PendingIntent action = PendingIntent.getActivity(context, JOB_ID, open,
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
            Notification notice = new Notification.Builder(context, CHANNEL)
                .setSmallIcon(android.R.drawable.ic_dialog_info)
                .setContentTitle("Hermesh: 24-uursrapport klaar")
                .setContentText("Tik voor het overzicht van verbindingen en sensoren.")
                .setVisibility(Notification.VISIBILITY_PRIVATE)
                .setContentIntent(action)
                .setAutoCancel(true)
                .build();
            manager.notify(JOB_ID, notice);
            prefs.edit().putString("installation", installation).putLong("last", timestamp).apply();
        } catch (Exception unavailable) {
            // Bij geen route of sessie volgt de volgende periodieke controle.
        }
    }
    private static void checkWood(Context context,NotificationManager manager) {
        try {
            String cookie=HermeshWidgetApi.session(context);
            JSONObject data=HermeshWidgetApi.thermostatInfo(context,cookie);
            String installation=data.optString("installationId","");
            long now=data.optLong("now",0);
            if(!installation.matches("[0-9a-f]{32}") || now<1700000000L) return;
            SharedPreferences prefs=preferences(context);
            String previous=prefs.getString("woodInstallation","");
            long last=prefs.getLong("woodLast",0);
            if((!previous.isEmpty() && !previous.equals(installation)) || last<=0 || last>now+300)
                last=now;
            if(previous.isEmpty() && last>now-2) last=now-2;
            JSONArray items=data.optJSONArray("items");
            if(items==null)return;
            long newest=last;
            manager.createNotificationChannel(new NotificationChannel(WOOD_CHANNEL,"Houtkachelstand",
                NotificationManager.IMPORTANCE_DEFAULT));
            NotificationChannel channel=manager.getNotificationChannel(WOOD_CHANNEL);
            boolean show=channel!=null && channel.getImportance()!=NotificationManager.IMPORTANCE_NONE;
            JSONObject[] selected=new JSONObject[4];
            String[] names=new String[4];
            for(int i=0;i<items.length();i++) {
                JSONObject thermostat=items.optJSONObject(i);
                if(thermostat==null || thermostat.optLong("woodSensor",0)<=0)continue;
                int id=thermostat.optInt("id",0);
                if(id<1 || id>4)continue;
                JSONArray events=HermeshWidgetApi.thermostatModeEvents(context,cookie,id);
                JSONObject latest=null;
                for(int j=0;j<events.length();j++) {
                    JSONObject event=events.optJSONObject(j);
                    if(event==null || !event.optBoolean("automatic",false))continue;
                    long timestamp=event.optLong("timestamp",0);
                    if(timestamp>last && timestamp>=now-86400 && timestamp<=now+120 &&
                            (latest==null || timestamp>latest.optLong("timestamp",0))) latest=event;
                }
                if(latest==null)continue;
                newest=Math.max(newest,latest.optLong("timestamp",0));
                selected[id-1]=latest;
                names[id-1]=thermostat.optString("name","Thermostaat "+id);
            }
            if(!woodEnabled(context) || Thread.currentThread().isInterrupted())return;
            if(!prefs.edit().putString("woodInstallation",installation)
                .putLong("woodLast",Math.max(newest,now-2)).commit() || !show)return;
            for(int index=0;index<selected.length;index++) {
                JSONObject latest=selected[index];
                if(latest==null)continue;
                int id=index+1;
                boolean active=latest.optBoolean("active",false);
                String when=android.text.format.DateFormat.getTimeFormat(context)
                    .format(new Date(latest.optLong("timestamp",0)*1000L));
                Intent open=new Intent(context,MainActivity.class)
                    .addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP);
                PendingIntent action=PendingIntent.getActivity(context,610+id,open,
                    PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
                Notification notice=new Notification.Builder(context,WOOD_CHANNEL)
                    .setSmallIcon(android.R.drawable.ic_dialog_info)
                    .setContentTitle("Hermesh · houtkachelstand "+(active?"ingeschakeld":"uitgeschakeld"))
                    .setContentText(names[index]+" is automatisch omgeschakeld om "+when+".")
                    .setVisibility(Notification.VISIBILITY_PRIVATE)
                    .setContentIntent(action).setAutoCancel(true).build();
                manager.notify(610+id,notice);
            }
        } catch(Exception unavailable) {
            // Zonder gatewayverbinding of aanmelding volgt de volgende periodieke controle.
        }
    }

    @Override public boolean onStartJob(JobParameters params) {
        running = HermeshWidgetApi.WORK.submit(() -> {
            check(this);
            if (!Thread.currentThread().isInterrupted()) jobFinished(params, false);
        });
        return true;
    }

    @Override public boolean onStopJob(JobParameters params) {
        if (running != null) running.cancel(true);
        return anyEnabled(this);
    }
}
