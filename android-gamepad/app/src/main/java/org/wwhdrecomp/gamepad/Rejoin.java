package org.wwhdrecomp.gamepad;

import java.util.function.LongSupplier;

/** Leaving the app keeps the link for GRACE_NS; coming back later connects again to the same computer
 *  (as ios/WWHDGamePad/GamePadLink.swift suspend and resumeIfNeeded, which drop the link at once). */
final class Rejoin {
    enum Back { NOTHING, RESUME, RECONNECT }

    static final long GRACE_NS = 30_000_000_000L;

    private final LongSupplier clock;
    // the link thread asks expired() too
    private volatile boolean away;
    private volatile long leftAt;

    /** clock: nanoseconds that keep counting while the phone sleeps */
    Rejoin(LongSupplier clock) { this.clock = clock; }

    /** the app left the screen with a connection open */
    void left() {
        leftAt = clock.getAsLong();
        away = true;
    }

    /** away for the whole grace period: drop the link now */
    boolean expired() { return away && clock.getAsLong() - leftAt >= GRACE_NS; }

    /** the app is on the screen again */
    Back back() {
        if (!away) return Back.NOTHING;
        away = false;
        return clock.getAsLong() - leftAt >= GRACE_NS ? Back.RECONNECT : Back.RESUME;
    }

    /** the player disconnected: nothing to rejoin */
    void cancel() { away = false; }
}
