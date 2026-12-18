package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertEquals;

import java.util.ArrayList;
import java.util.List;
import org.junit.Test;

/** The motor's rules from ios/WWHDGamePad/Haptics.swift (which has no tests of its own), on a fake motor and clock. */
public final class RumblePlayerTest {
    final List<Integer> motor = new ArrayList<>();
    long now = 1_000_000_000L;
    final RumblePlayer p = new RumblePlayer(motor::add, () -> now);

    static final long MS = 1_000_000L;

    @Test public void followsTheLevelAndIssuesOnlyChanges() {
        p.set(1, 200);
        p.set(2, 200);  // a refresh: nothing new to the motor
        p.set(3, 90);
        p.set(4, 0);
        assertEquals(List.of(200, 90, 0), motor);
    }

    @Test public void olderAndRepeatedAreDropped() {
        p.set(5, 200);
        p.set(5, 10);
        p.set(4, 20);
        assertEquals(List.of(200), motor);
        p.set(0x7FFFFFFF, 30);
        p.set(0x80000000, 40);  // past the signed limit: newer
        p.set(0xFFFFFFFF, 50);
        p.set(0, 60);           // wrapped: newer
        assertEquals(List.of(200, 30, 40, 50, 60), motor);
    }

    @Test public void stopsWhenNoLongerRefreshed() {
        p.set(1, 200);
        now += 200 * MS;
        p.tick();
        p.set(2, 200);
        now += 250 * MS;
        p.tick();  // exactly the limit: still on
        assertEquals(List.of(200), motor);
        now += MS;
        p.tick();
        p.tick();
        assertEquals(List.of(200, 0), motor);
        p.set(3, 200);  // the game again
        assertEquals(List.of(200, 0, 200), motor);
    }

    @Test public void resetStopsAndForgetsTheSequence() {
        p.set(10, 200);
        p.reset();
        p.set(1, 120);  // a new session counts from anywhere
        assertEquals(List.of(200, 0, 120), motor);
    }

    @Test public void theSettingOffKeepsItStill() {
        p.set(1, 200);
        p.setOn(false);
        p.set(2, 180);
        assertEquals(List.of(200, 0), motor);
        p.setOn(true);
        p.set(3, 180);
        assertEquals(List.of(200, 0, 180), motor);
    }
}
