package org.wwhdrecomp.wwhd;

import android.content.Context;

import java.io.File;
import java.io.IOException;

/** Test stand-in for the Sync folder (its real class needs Android's folder access): the option is off, as it is by
 *  default, so SaveSession runs exactly as without it; the sync itself is tested in SaveSyncTest. */
final class SyncFolder {
    private SyncFolder() {}
    static boolean on(Context c) { return false; }
    static void beforeGame(Context context, File root) {}
    static SessionLease waitForLease(File root, IOException busy) throws IOException { throw busy; }
}
