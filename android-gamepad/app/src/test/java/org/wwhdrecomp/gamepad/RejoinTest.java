package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public final class RejoinTest {
    static final long S = 1_000_000_000L;
    long now = 5 * S;
    final Rejoin r = new Rejoin(() -> now);

    @Test public void backWithinTheGracePeriodResumes() {
        r.left();
        now += Rejoin.GRACE_NS - 1;
        assertFalse(r.expired());
        assertEquals(Rejoin.Back.RESUME, r.back());
        assertEquals(Rejoin.Back.NOTHING, r.back());  // once
    }

    @Test public void backAfterItReconnects() {
        r.left();
        now += Rejoin.GRACE_NS;
        assertTrue(r.expired());
        assertEquals(Rejoin.Back.RECONNECT, r.back());
        assertFalse(r.expired());
    }

    @Test public void nothingWithoutAConnectionOrAfterDisconnect() {
        assertEquals(Rejoin.Back.NOTHING, r.back());
        r.left();
        r.cancel();
        now += 2 * Rejoin.GRACE_NS;
        assertFalse(r.expired());
        assertEquals(Rejoin.Back.NOTHING, r.back());
    }
}
