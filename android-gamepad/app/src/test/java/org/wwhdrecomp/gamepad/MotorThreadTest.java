package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import java.util.List;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.CountDownLatch;
import org.junit.Test;

public final class MotorThreadTest {
    /** the app closing while the game rumbles: the motor's last call is the stop, and a level the link sends
     *  later (its reset, or a late Rumble) never reaches it */
    @Test public void closeStillsTheMotorLast() throws Exception {
        List<Integer> calls = new CopyOnWriteArrayList<>();
        MotorThread m = new MotorThread(calls::add);
        m.level(200);
        m.close();
        m.level(255);
        m.level(0);
        assertTrue(m.awaitClosed(2000));
        assertEquals(List.of(200, 0), calls);
    }

    /** a vibrator call that blocks does not reorder the ones behind it */
    @Test public void callsKeepTheirOrder() throws Exception {
        List<Integer> calls = new CopyOnWriteArrayList<>();
        CountDownLatch slow = new CountDownLatch(1);
        MotorThread m = new MotorThread(level -> {
            if (level == 1) try { slow.await(); } catch (InterruptedException e) { Thread.currentThread().interrupt(); }
            calls.add(level);
        });
        for (int level = 1; level <= 5; level++) m.level(level);
        slow.countDown();
        m.close();
        assertTrue(m.awaitClosed(2000));
        assertEquals(List.of(1, 2, 3, 4, 5, 0), calls);
    }
}
