package org.wwhdrecomp.gamepad;

import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.RejectedExecutionException;
import java.util.concurrent.TimeUnit;

/** The vibrator calls, in order on a thread of their own (the link thread must not wait on them). close() stills
 *  the motor as the thread's last call and drops any level asked for after it, so nothing vibrates on. */
final class MotorThread {
    /** called on the motor thread only: 0 stops */
    interface Motor { void level(int level); }

    private final Motor motor;
    private final ExecutorService thread = Executors.newSingleThreadExecutor(r -> new Thread(r, "gamepad-rumble"));

    MotorThread(Motor motor) { this.motor = motor; }

    /** any thread; synchronized with close(), so no level lands between its stop and the shutdown */
    synchronized void level(int level) {
        try {
            thread.execute(() -> motor.level(level));
        } catch (RejectedExecutionException closed) {
            // after close(): the motor is still and stays so
        }
    }

    synchronized void close() {
        level(0);
        thread.shutdown();
    }

    /** tests: wait for the calls queued before close() */
    boolean awaitClosed(long ms) throws InterruptedException { return thread.awaitTermination(ms, TimeUnit.MILLISECONDS); }
}
