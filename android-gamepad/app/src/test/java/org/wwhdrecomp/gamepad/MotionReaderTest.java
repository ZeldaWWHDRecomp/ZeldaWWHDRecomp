package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public final class MotionReaderTest {
    private static Protocol.Input read(MotionReader m) {
        Protocol.Input in = new Protocol.Input();
        m.read(in);
        return in;
    }

    private static MotionReader started() {
        MotionReader m = new MotionReader(null, null);
        m.begin(100);
        return m;
    }

    @Test public void aGyroSampleGoesOutOnceWithTheLatestAcceleration() {
        MotionReader m = started();
        m.accel(150, new float[] {0.1f, 0.2f, 9.8f});
        m.gyro(200, new float[] {1, 2, 3}, 1);
        Protocol.Input in = read(m);
        assertTrue(in.motion);
        assertEquals(200, in.motionNs);
        assertEquals(1, in.quarterTurns);
        assertArrayEquals(new float[] {1, 2, 3}, in.gyro, 0);
        assertArrayEquals(new float[] {0.1f, 0.2f, 9.8f}, in.accel, 0);
        assertFalse("sent already", read(m).motion);
        m.gyro(210, new float[] {4, 5, 6}, 3);
        in = read(m);
        assertTrue(in.motion);
        assertEquals(210, in.motionNs);
        assertEquals(3, in.quarterTurns);
    }

    @Test public void noMotionBeforeTheFirstAcceleration() {
        MotionReader m = started();
        m.gyro(200, new float[] {1, 2, 3}, 0);
        assertFalse(read(m).motion);
        m.accel(205, new float[] {0, 0, 9.8f});
        assertTrue(read(m).motion);
    }

    @Test public void aGyroSampleFromBeforeTheStartIsDropped() {
        MotionReader m = started();
        m.accel(150, new float[] {0, 0, 9.8f});
        m.gyro(90, new float[] {1, 2, 3}, 0);  // queued a stop ago
        assertFalse(read(m).motion);
    }

    @Test public void anAccelerationFromBeforeTheStartIsDropped() {
        MotionReader m = started();
        m.accel(90, new float[] {0, 0, 9.8f});
        m.gyro(200, new float[] {1, 2, 3}, 0);
        assertFalse(read(m).motion);
    }

    @Test public void nothingAfterAStop() {
        MotionReader m = started();
        m.accel(150, new float[] {0, 0, 9.8f});
        m.gyro(200, new float[] {1, 2, 3}, 0);
        m.begin(Long.MAX_VALUE);
        assertFalse("the unsent sample is gone", read(m).motion);
        m.accel(250, new float[] {0, 0, 9.8f});
        m.gyro(260, new float[] {1, 2, 3}, 0);
        assertFalse("a late one is dropped", read(m).motion);
        m.begin(300);
        m.gyro(310, new float[] {1, 2, 3}, 0);
        assertFalse("the acceleration from before the stop is not reused", read(m).motion);
    }

    @Test public void noSensorsNothingToTurnOn() {
        MotionReader m = new MotionReader(null, null);
        assertFalse(m.available());
        m.setOn(true);
        assertFalse(read(m).motion);
    }
}
