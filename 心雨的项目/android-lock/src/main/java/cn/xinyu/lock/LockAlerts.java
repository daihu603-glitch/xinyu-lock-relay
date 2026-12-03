package cn.xinyu.lock;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.content.SharedPreferences;
import android.os.IBinder;
import android.content.pm.ServiceInfo;

import org.json.JSONArray;
import org.json.JSONObject;

import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.TimeUnit;

public final class LockAlerts extends Service {
    private static final String WATCH_CHANNEL = "lock_watch", ALERT_CHANNEL = "lock_vibration",
            OPEN_CHANNEL = "lock_open", AJAR_CHANNEL = "lock_door_ajar";
    private static final int WATCH_ID = 100, ALERT_ID = 101;
    private ScheduledExecutorService worker;
    private NetworkUnlock network;
    private NotificationManager notifications;
    static volatile boolean running;

    @Override public void onCreate() {
        super.onCreate();
        network = new NetworkUnlock(this);
        notifications = getSystemService(NotificationManager.class);
        notifications.createNotificationChannel(new NotificationChannel(WATCH_CHANNEL,
                "门锁告警接收状态", NotificationManager.IMPORTANCE_LOW));
        NotificationChannel vibration = new NotificationChannel(ALERT_CHANNEL,
                "门锁震动告警", NotificationManager.IMPORTANCE_HIGH);
        vibration.enableVibration(true);
        notifications.createNotificationChannel(vibration);
        NotificationChannel opened = new NotificationChannel(OPEN_CHANNEL,
                "门锁开门通知", NotificationManager.IMPORTANCE_HIGH);
        opened.enableVibration(true);
        notifications.createNotificationChannel(opened);
        NotificationChannel ajar = new NotificationChannel(AJAR_CHANNEL,
                "门长时间未关提醒", NotificationManager.IMPORTANCE_HIGH);
        ajar.enableVibration(true);
        notifications.createNotificationChannel(ajar);
    }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        startForeground(WATCH_ID, notification(WATCH_CHANNEL, "心雨智能门锁",
                "正在接收门锁开门与震动通知", true), ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
        if (worker == null) {
            running = true;
            worker = Executors.newSingleThreadScheduledExecutor();
            worker.scheduleWithFixedDelay(this::poll, 0, 5, TimeUnit.SECONDS);
        }
        return START_STICKY;
    }

    @Override public IBinder onBind(Intent intent) { return null; }

    @Override public void onDestroy() {
        running = false;
        if (worker != null) worker.shutdownNow();
        stopForeground(STOP_FOREGROUND_REMOVE);
        super.onDestroy();
    }

    private Notification notification(String channel, String title, String message, boolean ongoing) {
        Intent open = new Intent(this, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP |
                Intent.FLAG_ACTIVITY_SINGLE_TOP);
        PendingIntent tap = PendingIntent.getActivity(this, 0, open,
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
        return new Notification.Builder(this, channel).setSmallIcon(android.R.drawable.ic_lock_idle_alarm)
                .setContentTitle(title).setContentText(message).setContentIntent(tap)
                .setCategory(ongoing ? Notification.CATEGORY_SERVICE : Notification.CATEGORY_EVENT)
                .setVisibility(Notification.VISIBILITY_PRIVATE).setOngoing(ongoing).setAutoCancel(!ongoing).build();
    }

    private String cursorKey(String source, String scope) throws Exception {
        byte[] digest = MessageDigest.getInstance("SHA-256").digest(
                (source + "\n" + scope).getBytes(StandardCharsets.UTF_8));
        return Protocol.uid(digest);
    }

    private void showEvent(String source, JSONObject event) {
        long id = event.optLong("id");
        int method = event.optInt("method");
        int notificationId = ALERT_ID + (int)(id % 1000000) + ("lan".equals(source) ? 1000000 : 0);
        int result = event.optInt("result");
        String channel = method == 6 ? ALERT_CHANNEL : method == 8 && result == 3 ? AJAR_CHANNEL : OPEN_CHANNEL;
        notifications.notify(notificationId, notification(channel,
                LockTimeline.eventTitle(method, result), LockTimeline.eventTime(event), false));
    }

    private void pollRemote(NetworkUnlock.Config config) throws Exception {
        if (!config.remoteReady()) return;
        String key = cursorKey("remote", config.relay + "\n" + config.relayToken);
        SharedPreferences cursors = getSharedPreferences("lock_alert_cursor", MODE_PRIVATE);
        long cursor = cursors.getLong(key, -1);
        if (cursor < 0) {
            long latest = Long.parseLong(NetworkUnlock.relayData(config, "/v1/app/alerts/latest"));
            cursors.edit().putLong(key, latest).apply();
            return;
        }
        JSONArray alerts = new JSONArray(NetworkUnlock.relayData(config, "/v1/app/alerts/" + cursor));
        for (int i = 0; i < alerts.length() && running; i++) {
            JSONObject event = alerts.getJSONObject(i);
            long id = event.getLong("id");
            if (id <= cursor) continue;
            showEvent("remote", event);
            cursor = id;
        }
        if (running) cursors.edit().putLong(key, cursor).apply();
    }

    private void pollLan(NetworkUnlock.Config config) throws Exception {
        if (!config.lanReady()) return;
        String key = cursorKey("lan", config.lanAddress + "\n" + config.fingerprint + "\n" + config.lanToken);
        SharedPreferences cursors = getSharedPreferences("lock_alert_cursor", MODE_PRIVATE);
        long cursor = cursors.getLong(key, -1);
        if (cursor < 0) {
            NetworkUnlock.HttpReply latest = network.lanCall(config, "/v1/notifications", null, 5000, 64);
            if (latest.status != 200) throw new java.io.IOException("HTTP " + latest.status);
            cursors.edit().putLong(key, Long.parseLong(latest.body)).apply();
            return;
        }
        for (int count = 0; count < 32 && running; count++) {
            NetworkUnlock.HttpReply reply = network.lanCall(config, "/v1/notifications",
                    Long.toString(cursor), 5000, 128);
            if (reply.status == 204) break;
            if (reply.status != 200) throw new java.io.IOException("HTTP " + reply.status);
            String[] fields = reply.body.split(" ");
            if (fields.length != 6) throw new java.io.IOException("Invalid event");
            JSONObject event = new JSONObject();
            event.put("id", Long.parseLong(fields[0]));
            event.put("boot", Long.parseLong(fields[1]));
            event.put("elapsed", Long.parseLong(fields[2]));
            event.put("epoch", Long.parseLong(fields[3]));
            event.put("method", Integer.parseInt(fields[4]));
            event.put("result", Integer.parseInt(fields[5]));
            long id = event.getLong("id");
            if (id <= cursor) break;
            showEvent("lan", event);
            cursor = id;
            cursors.edit().putLong(key, cursor).apply();
        }
    }

    private void poll() {
        if (!running) return;
        NetworkUnlock.Config config = network.load();
        try {
            pollRemote(config);
        } catch (Exception ignored) {
            // Keep the remote cursor so missed events are retried after connectivity returns.
        }
        try {
            pollLan(config);
        } catch (Exception ignored) {
            // LAN polling is independent of the remote relay.
        }
    }
}
