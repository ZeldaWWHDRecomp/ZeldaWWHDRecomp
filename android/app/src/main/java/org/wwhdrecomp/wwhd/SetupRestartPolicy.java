package org.wwhdrecomp.wwhd;

/**
 * Setup runs that Android ended (issue #999): the low-memory killer, or a vendor's battery saver or autostart limits
 * (MIUI), stop the setup process mid-way; Android restarts the sticky service and setup ran the stage that was
 * interrupted again, from its start, without a word. A run marks itself active in its job folder and clears the mark
 * whenever it ends (done, paused, failed); a mark left behind is a run the system ended. Consecutive ends in the same
 * stage are counted: after a compile end the next attempt runs one compiler process, and after MAX_KILLS setup stops
 * restarting by itself and says why (Continue tries again). Pure code, unit-tested in SetupRestartPolicyTest.
 */
public final class SetupRestartPolicy {
    private SetupRestartPolicy() {}

    public static final int MAX_KILLS = 3;
    /** The job-folder records: the active run's mark, the count of ends, the stop that waits for the player. */
    public static final String ACTIVE = "run-active.json", RESTARTS = "restarts.json", STOPPED = "killed-stop.json";
    /** The pause reason of a stop after MAX_KILLS ends (SetupPolicy.description, the setup screen). */
    public static final String REASON = "killed";

    /** Consecutive runs the system ended, and the stage the last one was in ("" when unknown). */
    public static final class Record {
        public final String stage;
        public final int kills;
        public Record(String stage, int kills) { this.stage = stage == null ? "" : stage; this.kills = kills; }
    }

    /** The record after a run that ended in `stage`: one more in the same stage, else the first in a new one. */
    public static Record afterKill(Record previous, String stage) {
        String now = stage == null ? "" : stage;
        if (previous != null && previous.stage.equals(now)) return new Record(now, previous.kills + 1);
        return new Record(now, 1);
    }

    /** Setup stops restarting by itself. */
    public static boolean stops(Record record) { return record != null && record.kills >= MAX_KILLS; }

    /** Compiler processes for the next attempt: one after the system ended a compile (it is the memory peak). */
    public static int compileJobs(int jobs, Record record) {
        if (record != null && record.kills > 0 && ("compile".equals(record.stage) || "decomp".equals(record.stage)))
            return 1;
        return jobs;
    }

    /** Android's ApplicationExitInfo reason, in words (0: unknown). */
    public static String exitReason(int reason) {
        switch (reason) {
            case 3: return "Android needed the memory (low memory)";           // REASON_LOW_MEMORY
            case 2: return "stopped by a signal (the system or a vendor's task killer)";  // REASON_SIGNALED
            case 9: return "the system ended it (excessive resource use)";     // REASON_EXCESSIVE_RESOURCE_USAGE
            case 10: return "stopped by the user";                               // REASON_USER_REQUESTED
            case 11: return "stopped by the user (app data or settings)";        // REASON_USER_STOPPED
            case 13: return "the system ended it (other reason)";               // REASON_OTHER
            case 12: return "a process it depends on ended";                    // REASON_DEPENDENCY_DIED
            case 14: return "Android froze it in the background";               // REASON_FREEZER
            case 15: return "the app was disabled or its package changed";      // REASON_PACKAGE_STATE_CHANGE
            case 16: return "the app was updated";                              // REASON_PACKAGE_UPDATED
            case 4: return "a crash in the setup code";                         // REASON_CRASH
            case 5: return "a crash in native setup code";                      // REASON_CRASH_NATIVE
            case 6: return "Android reported it not responding";                // REASON_ANR
            case 7: return "it could not start";                                // REASON_INITIALIZATION_FAILURE
            case 8: return "a permission changed";                              // REASON_PERMISSION_CHANGE
            case 1: return "it ended itself";                                   // REASON_EXIT_SELF
            default: return "the reason is not known";
        }
    }

    /** setup.log's line for a stage event: "stage compile complete (peak memory so far: setup worker 161 MB, largest
     *  finished child 215 MB)"; memory {worker, largest child} in bytes, or null. */
    public static String stageLine(String stage, String state, long[] memory) {
        return "stage " + stage + " " + state + (memory == null ? "" : " (peak memory so far: setup worker " + (memory[0] >> 20) +
            " MB, largest finished child " + (memory[1] >> 20) + " MB)");
    }

    /** The setup screen's text for a stop after MAX_KILLS ends in `stageLabel`. */
    public static String message(Record record, String stageLabel, String why) {
        return "Android ended setup " + record.kills + " times while it was at “" + stageLabel + "”" +
            (why == null || why.isEmpty() ? "" : " (" + why + ")") + ", so setup stopped trying by itself.\n" +
            "To let it finish: allow the app to run without battery restrictions (on Xiaomi/POCO phones: Battery " +
            "saver → No restrictions, and Autostart on), close other apps, keep the phone charging and the setup " +
            "screen open, then tap Continue. Share log shows what happened.";
    }
}
