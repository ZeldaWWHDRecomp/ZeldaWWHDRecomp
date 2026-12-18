// SPDX-License-Identifier: MPL-2.0
package org.wwhdrecomp.wwhd;

import android.content.Context;
import android.content.Intent;
import android.content.UriPermission;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.List;
import java.util.Map;

/**
 * Sync folder (the setup screen's "Keep a copy in a sync folder"): SaveSync with the app's folders and the chosen
 * folder. The choice, the sync record and the last result are small files in the app's own storage
 * (files/save-sync/), read fresh each time, so the game's process and the background copy (SyncFolderJob, its own
 * process) see the same. Every run holds the SessionLease (no game runs meanwhile, as for save import and export).
 *
 * When it runs (only with the option on):
 * - before the game starts (SaveSession.enterGame, with the game's lease, a few seconds at most): both ways, a
 *   conflict keeps both (no one to ask there);
 * - from the setup screen before it starts the game, and right after the folder is chosen: both ways, conflicts asked;
 * - after the game went to the background or was quit (SyncFolderJob, once the game's process has ended).
 */
final class SyncFolder {
    private SyncFolder() {}
    static final String TAG = "wwhd-sync";
    /** How long the game's start may wait for it (the rest follows after the game). */
    static final long GAME_START_BUDGET = 3000;

    static File dir(Context c) { return new File(c.getFilesDir(), "save-sync"); }

    private static String readText(File f) {
        try { return f.isFile() ? new String(Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8) : null; }
        catch (IOException unreadable) { return null; }
    }

    private static void writeText(File f, String text) throws IOException {
        File parent = f.getParentFile();
        if (!parent.isDirectory() && !parent.mkdirs()) throw new IOException("Cannot make " + parent);
        File part = new File(parent, f.getName() + ".part");
        try (FileOutputStream out = new FileOutputStream(part)) {
            out.write(text.getBytes(StandardCharsets.UTF_8));
            out.getFD().sync();
        }
        Files.move(part.toPath(), f.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
    }

    static SaveSync.Settings settings(Context c) { return SaveSync.Settings.parse(readText(new File(dir(c), "settings.txt"))); }
    static boolean on(Context c) { return settings(c).on(); }

    /** The folder's name for the setup screen ("" when none). */
    static String folderName(Context c) {
        SaveSync.Settings s = settings(c);
        if (s.folder.isEmpty()) return "";
        try {
            String id = android.provider.DocumentsContract.getTreeDocumentId(Uri.parse(s.folder));
            return id.substring(id.indexOf(':') + 1).isEmpty() ? id : id.substring(id.indexOf(':') + 1);
        } catch (RuntimeException e) { return s.folder; }
    }

    /** The folder the player chose: its permission kept, the option on. Not this app's own files (GameFilesProvider). */
    static void choose(Context c, Uri tree) throws IOException {
        if ((c.getPackageName() + ".files").equals(tree.getAuthority()))
            throw new IOException("Choose a folder outside the app's own files, for example in Download or Documents.");
        c.getContentResolver().takePersistableUriPermission(tree,
            Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
        writeText(new File(dir(c), "settings.txt"), new SaveSync.Settings(true, tree.toString()).format());
        status(c, "Folder chosen.");
    }

    /** Turned off: syncing stops, both copies stay as they are; the folder's permission is given back. */
    static void turnOff(Context c) {
        SaveSync.Settings s = settings(c);
        try { writeText(new File(dir(c), "settings.txt"), new SaveSync.Settings(false, "").format()); }
        catch (IOException failure) { Log.w(TAG, "sync folder setting not saved", failure); }
        if (!s.folder.isEmpty()) {
            try {
                c.getContentResolver().releasePersistableUriPermission(Uri.parse(s.folder),
                    Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
            } catch (RuntimeException ignored) { /* already gone */ }
        }
        status(c, "");
    }

    static String status(Context c) { String s = readText(new File(dir(c), "status.txt")); return s == null ? "" : s.trim(); }
    private static void status(Context c, String line) {
        try { writeText(new File(dir(c), "status.txt"), line); } catch (IOException ignored) { }
    }

    private static void requireAccess(Context c, Uri tree) throws IOException {
        for (UriPermission p : c.getContentResolver().getPersistedUriPermissions())
            if (p.getUri().equals(tree) && p.isReadPermission() && p.isWritePermission()) return;
        throw new IOException("The app no longer has access to the folder: choose it again in Game setup.");
    }

    /** One run; the caller holds the SessionLease. With the option off: nothing at all (not even the record is read). */
    static SaveSync.Report runLocked(Context context, File root, boolean interactive, Map<String, SaveSync.Decision> decisions, long budget) {
        Context c = context.getApplicationContext();
        SaveSync.Settings settings = settings(c);
        File backupsRoot = new File(root, SaveSync.PHONE_BACKUPS);
        SyncFolderTree[] made = new SyncFolderTree[1];
        SaveSync.Report report = SaveSync.runIfEnabled(settings, new SaveSync.Session() {
            SyncFolderTree folder;
            SyncFolderTree folder() throws IOException {
                if (folder == null) {
                    Uri tree = Uri.parse(settings.folder);
                    requireAccess(c, tree);
                    folder = new SyncFolderTree(c, tree);
                    made[0] = folder;
                }
                return folder;
            }
            @Override public List<SaveSync.Pair> pairs() throws IOException {
                // an import cut short is put right first, exactly as the game's start does (TransactionalSaveStore)
                SaveSession.store(root).recover();
                SaveSync.Tree randomizer = null;
                try {
                    if (AndroidRandomizer.available(c) && AndroidRandomizer.replaceable(SetupStore.current(c)))
                        randomizer = new SaveSync.FileTree(AndroidRandomizer.root(c), false);
                } catch (Exception busy) { /* setup is running: the randomizer's files wait for the next time */ }
                return SaveSync.pairs(new SaveSync.FileTree(root, false), folder(), randomizer);
            }
            @Override public SaveSync.State state() { return SaveSync.State.parse(readText(new File(dir(c), "state.txt")), settings.folder); }
            @Override public void saveState(SaveSync.State state) throws IOException { writeText(new File(dir(c), "state.txt"), state.format()); }
            @Override public SaveSync.Options options() throws IOException {
                SaveSync.Options o = new SaveSync.Options();
                o.interactive = interactive;
                if (decisions != null) o.decisions = decisions;
                o.stamp = SaveSync.newStamp(backupsRoot, SaveFiles.stamp());
                o.phoneBackups = new SaveSync.FileTree(new File(backupsRoot, o.stamp), false);
                o.folderBackups = new SaveSync.SubTree(folder(), SaveSync.FOLDER_BACKUPS + "/" + o.stamp);
                o.deadline = budget <= 0 ? Long.MAX_VALUE : System.currentTimeMillis() + budget;
                return o;
            }
        });
        if (!report.ran) return report;
        if (!report.backups.isEmpty()) {
            List<String> removed = SaveSync.prune(backupsRoot, SaveSync.KEEP_BACKUPS);
            if (!removed.isEmpty()) Log.i(TAG, "older sync backups removed: " + removed);
        }
        if (!report.folderBackupsMade.isEmpty() && made[0] != null) {
            try {
                List<String> removed = SaveSync.pruneFolder(made[0], made[0]::removeBackup, SaveSync.KEEP_BACKUPS);
                if (!removed.isEmpty()) Log.i(TAG, "older sync backups removed in the folder: " + removed);
            } catch (IOException failure) { Log.w(TAG, "older backups in the folder not removed", failure); }
        }
        String line = SaveFiles.stamp() + ": " + report.summary();
        Log.i(TAG, line + " pulled " + report.pulled + " pushed " + report.pushed + " backups " + report.backups +
            " kept both " + report.keptBoth + " pending " + report.pending.size() + " errors " + report.errors + " notes " + report.notes);
        status(c, line);
        return report;
    }

    /** SaveSession.enterGame, with the game's lease: never stops or fails the game's start. */
    static void beforeGame(Context context, File root) {
        try {
            if (!on(context)) return;
            SaveSync.Report r = runLocked(context, root, false, null, GAME_START_BUDGET);
            if (!r.ok() || !r.keptBoth.isEmpty()) note(context, r.summary());
        } catch (Throwable failure) {  // (never the game's start)
            Log.e(TAG, "sync before the game failed", failure);
            note(context, "Sync folder: not synced (" + failure.getMessage() + "). Playing with the phone's saves.");
        }
    }

    enum Outcome { OFF, BUSY, DONE }

    /** A run of its own (the setup screen, SyncFolderJob): BUSY while the game (or a save import or export) holds the lease. */
    static Outcome runNow(Context context, boolean interactive, Map<String, SaveSync.Decision> decisions, SaveSync.Report[] out) {
        if (!on(context)) return Outcome.OFF;
        File root;
        try { root = SaveSession.root(context); }
        catch (IOException unavailable) { return Outcome.BUSY; }
        try (SessionLease lease = SessionLease.acquire(root)) {
            SaveSync.Report r = runLocked(context, root, interactive, decisions, 0);
            if (out != null) out[0] = r;
            return Outcome.DONE;
        } catch (IOException busy) {
            Log.i(TAG, "sync waits: " + busy.getMessage());
            return Outcome.BUSY;
        } catch (RuntimeException failure) {
            Log.e(TAG, "sync failed", failure);
            status(context, SaveFiles.stamp() + ": not synced (" + failure.getMessage() + ")");
            return Outcome.DONE;
        }
    }

    /** The game's start finds the lease held by a run that is finishing: wait for it a little (never long). */
    static SessionLease waitForLease(File root, IOException busy) throws IOException {
        long until = System.currentTimeMillis() + 5000;
        while (System.currentTimeMillis() < until) {
            try { Thread.sleep(100); } catch (InterruptedException e) { Thread.currentThread().interrupt(); break; }
            try { return SessionLease.acquire(root); } catch (IOException stillBusy) { /* again */ }
        }
        throw busy;
    }

    private static void note(Context context, String text) {
        Log.w(TAG, text);
        Context app = context.getApplicationContext();
        new Handler(Looper.getMainLooper()).post(() ->
            android.widget.Toast.makeText(app, text, android.widget.Toast.LENGTH_LONG).show());
    }
}
