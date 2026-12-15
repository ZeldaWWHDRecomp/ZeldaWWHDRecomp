package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public final class AwayStartTest {
    /** back before the service ran: no stopService (Android would crash the app); the service stops itself */
    @Test public void backBeforeTheServiceStartedLetsItStopItself() {
        AwayStart a = new AwayStart();
        a.requested();
        assertFalse(a.stopNow());
        assertTrue(a.started());
        assertTrue(a.stopNow());  // later stops (the session ending) go straight to stopService
    }

    @Test public void backAfterTheServiceStartedStopsIt() {
        AwayStart a = new AwayStart();
        a.requested();
        assertFalse(a.started());
        assertTrue(a.stopNow());
    }

    /** away, back and away again before the first start ran: the service is wanted again and stays */
    @Test public void awayAgainKeepsIt() {
        AwayStart a = new AwayStart();
        a.requested();
        assertFalse(a.stopNow());
        a.requested();
        assertFalse(a.started());
        assertTrue(a.stopNow());
    }

    @Test public void stoppingWithNothingStartedIsAPlainStop() {
        assertTrue(new AwayStart().stopNow());
    }
}
