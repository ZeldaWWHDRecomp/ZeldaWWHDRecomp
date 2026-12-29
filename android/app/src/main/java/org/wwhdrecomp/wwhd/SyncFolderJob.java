// SPDX-License-Identifier: MPL-2.0
package org.wwhdrecomp.wwhd;

import android.app.job.JobInfo;
import android.app.job.JobParameters;
import android.app.job.JobScheduler;
import android.app.job.JobService;
import android.content.ComponentName;
import android.content.Context;
import android.util.Log;

/** Sync folder: the copy after playing. In a process of its own (":savesync"), it can take the SessionLease only once the
 *  game's process has ended (Quit Game, or Android ending it in the background); while the game is still there it
 *  waits and tries again later (JobScheduler's back-off), never copying while a save may be written. */
public final class SyncFolderJob extends JobService {
    private static final int JOB = 0x5ACE5;

    /** After the game went to the background or was quit (WwhdActivity); nothing with the option off. */
    static void schedule(Context context, long delay) {
        try {
            if (!SyncFolder.on(context)) return;
            JobScheduler scheduler = context.getSystemService(JobScheduler.class);
            if (scheduler == null) return;
            scheduler.schedule(new JobInfo.Builder(JOB, new ComponentName(context, SyncFolderJob.class))
                .setMinimumLatency(delay)
                .setBackoffCriteria(30_000, JobInfo.BACKOFF_POLICY_LINEAR)
                .build());
        } catch (RuntimeException failure) { Log.w(SyncFolder.TAG, "sync after the game not scheduled", failure); }
    }

    @Override public boolean onStartJob(JobParameters params) {
        new Thread(() -> {
            SyncFolder.Outcome outcome = SyncFolder.Outcome.DONE;
            try { outcome = SyncFolder.runNow(getApplicationContext(), false, null, null); }
            catch (Throwable failure) { Log.e(SyncFolder.TAG, "sync after the game failed", failure); }
            jobFinished(params, outcome == SyncFolder.Outcome.BUSY);  // the game still runs: again later
        }, "wwhd-sync-folder").start();
        return true;
    }

    @Override public boolean onStopJob(JobParameters params) { return true; }
}
