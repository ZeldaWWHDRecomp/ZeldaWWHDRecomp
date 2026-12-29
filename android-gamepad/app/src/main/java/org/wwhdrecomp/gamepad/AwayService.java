package org.wwhdrecomp.gamepad;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.IBinder;

/** Runs only while the app is away with a session (Rejoin): without it Android cuts a background app's network
 *  within seconds, and the game ends the session after 1.5 s of silence. */
public final class AwayService extends Service {
    static final AwayStart START = new AwayStart();

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        NotificationManager nm = getSystemService(NotificationManager.class);
        nm.createNotificationChannel(new NotificationChannel("away", "While away from the GamePad", NotificationManager.IMPORTANCE_LOW));
        Intent back = getPackageManager().getLaunchIntentForPackage(getPackageName());
        Notification n = new Notification.Builder(this, "away")
            .setSmallIcon(R.mipmap.ic_launcher)
            .setContentTitle("The GamePad is still connected")
            .setContentText("Come back within " + Rejoin.GRACE_NS / 1_000_000_000L + " seconds to keep playing")
            .setContentIntent(PendingIntent.getActivity(this, 0, back, PendingIntent.FLAG_IMMUTABLE))
            .build();
        startForeground(1, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
        if (START.started()) stopSelf();  // the player came back before this ran
        return START_NOT_STICKY;
    }

    @Override public IBinder onBind(Intent intent) { return null; }
}
