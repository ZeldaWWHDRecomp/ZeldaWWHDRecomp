package org.wwhdrecomp.gamepad;

import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.SystemClock;
import android.view.Display;

/** The phone's gyro and accelerometer for gyro aiming, as the iPhone's MotionReader. Android's own axes and
 *  units are the protocol's: rad/s, and m/s^2 with +9.81 on z lying face up. */
final class MotionReader implements SensorEventListener {
    static final int PERIOD_US = 10_000;  // 100 Hz, as the iPhone

    private final SensorManager sensors;
    private final Sensor gyro, accel;
    private final Display display;
    private HandlerThread thread;  // main thread

    // the sensor thread writes, the link thread reads
    private long startNs = Long.MAX_VALUE;  // samples from before the last start are dropped (a queued one, a stop ago)
    private boolean haveAccel;
    private long gyroNs, sentNs;
    private int turns;
    private final float[] g = new float[3], a = new float[3];

    /** null sensors: none to read (the JVM tests) */
    MotionReader(SensorManager sensors, Display display) {
        this.sensors = sensors;
        this.display = display;
        gyro = sensors != null ? sensors.getDefaultSensor(Sensor.TYPE_GYROSCOPE) : null;
        accel = sensors != null ? sensors.getDefaultSensor(Sensor.TYPE_ACCELEROMETER) : null;
    }

    boolean available() { return gyro != null && accel != null; }

    /** main thread */
    void setOn(boolean on) {
        if (!available() || on == (thread != null)) return;
        if (on) {
            begin(SystemClock.elapsedRealtimeNanos());
            thread = new HandlerThread("gamepad-motion");
            thread.start();
            Handler h = new Handler(thread.getLooper());
            sensors.registerListener(this, gyro, PERIOD_US, h);
            sensors.registerListener(this, accel, PERIOD_US, h);
        } else {
            sensors.unregisterListener(this);
            thread.quitSafely();
            thread = null;
            begin(Long.MAX_VALUE);
        }
    }

    @Override public void onSensorChanged(SensorEvent e) {
        if (e.sensor.getType() == Sensor.TYPE_GYROSCOPE) gyro(e.timestamp, e.values, display.getRotation());
        else accel(e.timestamp, e.values);
    }

    @Override public void onAccuracyChanged(Sensor sensor, int accuracy) {}

    synchronized void begin(long nowNs) {
        startNs = nowNs;
        haveAccel = false;
        gyroNs = sentNs = 0;
    }

    /** `rotation` is Display.getRotation(): Surface.ROTATION_90 (1) is the top to the left, protocol.h's quarter turn */
    synchronized void gyro(long ns, float[] v, int rotation) {
        if (ns < startNs) return;
        gyroNs = ns;
        System.arraycopy(v, 0, g, 0, 3);
        turns = rotation & 3;
    }

    synchronized void accel(long ns, float[] v) {
        if (ns < startNs) return;
        haveAccel = true;
        System.arraycopy(v, 0, a, 0, 3);
    }

    /** link thread: the latest gyro sample not sent before, with the latest acceleration; else no motion */
    synchronized void read(Protocol.Input in) {
        if (!haveAccel || gyroNs == sentNs) return;
        sentNs = gyroNs;
        in.motion = true;
        in.motionNs = gyroNs;
        in.quarterTurns = turns;
        System.arraycopy(g, 0, in.gyro, 0, 3);
        System.arraycopy(a, 0, in.accel, 0, 3);
    }
}
