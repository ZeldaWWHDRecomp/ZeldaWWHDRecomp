package org.wwhdrecomp.gamepad;

/** Main thread only: the activity's lifecycle and AwayService.onStartCommand both run there. Android crashes an app
 *  whose service, started with startForegroundService, is stopped before it calls startForeground; a player who
 *  comes back at once would do that, so the stop then waits for the service, which stops itself. */
final class AwayStart {
    private boolean starting, stopWhenStarted;

    /** startForegroundService returned */
    void requested() {
        starting = true;
        stopWhenStarted = false;  // away again before the earlier start ran: it stays
    }

    /** onStartCommand, after startForeground: true = stop now, the player came back meanwhile */
    boolean started() {
        starting = false;
        boolean stop = stopWhenStarted;
        stopWhenStarted = false;
        return stop;
    }

    /** the player is back or the session ended: true = stopService now; false = the service is still starting and
     *  stops itself in started() */
    boolean stopNow() {
        if (!starting) return true;
        stopWhenStarted = true;
        return false;
    }
}
