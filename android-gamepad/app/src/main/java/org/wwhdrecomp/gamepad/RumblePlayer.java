package org.wwhdrecomp.gamepad;

import java.util.function.LongSupplier;

/** The GamePad motor (ios/WWHDGamePad/Haptics.swift): the game's strength, kept until it changes, and stopped
 *  when it is not refreshed within Protocol.RUMBLE_STALE_NS (a lost stop, the game stalled or gone). */
final class RumblePlayer implements GamePadLink.Rumble {
    /** Vibrates at level 1..255 until told otherwise; 0 stops. Called only when the level changes. */
    interface Motor { void vibrate(int level); }

    private final Motor motor;
    private final LongSupplier clock;
    private boolean on = true, started;
    private int level, lastSeq;
    private long lastAt;

    RumblePlayer(Motor motor, LongSupplier clock) {
        this.motor = motor;
        this.clock = clock;
    }

    @Override public synchronized void set(int seq, int value) {
        if (started && seq - lastSeq <= 0) return;  // older or repeated
        started = true;
        lastSeq = seq;
        lastAt = clock.getAsLong();
        apply(on ? value : 0);
    }

    @Override public synchronized void tick() {
        if (level > 0 && clock.getAsLong() - lastAt > Protocol.RUMBLE_STALE_NS) apply(0);
    }

    @Override public synchronized void reset() {
        apply(0);
        started = false;
    }

    synchronized void setOn(boolean v) {
        on = v;
        if (!v) apply(0);
    }

    private void apply(int value) {
        if (value == level) return;
        level = value;
        motor.vibrate(value);
    }
}
