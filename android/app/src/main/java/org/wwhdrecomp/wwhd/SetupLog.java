package org.wwhdrecomp.wwhd;

import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.Context;
import android.os.Build;
import android.util.Log;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.List;
import java.util.Locale;

/**
 * Setup's own log on disk (issue #999): captures/setup.log, written by the setup process and kept across its restarts,
 * so a run Android ended leaves a trace the player can share (LogShare). Each line also goes to logcat (wwhd-setup).
 * A run that starts after a clean end moves the old log to setup-previous.log; a run that starts after the system ended
 * the last one keeps appending, so the whole loop is in one file. Best effort: logging never stops setup.
 */
final class SetupLog {
    private SetupLog() {}
    static final String NAME = "setup.log", PREVIOUS = "setup-previous.log";
    private static final long LIMIT = 4L << 20;

    static File file(Context context) {
        File root = context.getExternalFilesDir(null);
        return root == null ? null : new File(new File(root, "captures"), NAME);
    }

    static synchronized void line(Context context, String text) {
        Log.i("wwhd-setup", text);
        File log = file(context);
        if (log == null) return;
        try {
            File dir = log.getParentFile();
            if (dir != null && !dir.isDirectory() && !dir.mkdirs()) return;
            if (log.length() > LIMIT) rotate(log);
            String stamp = new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.ROOT).format(new Date());
            try (FileOutputStream out = new FileOutputStream(log, true)) {
                out.write((stamp + " " + text + "\n").getBytes(StandardCharsets.UTF_8));
                out.getFD().sync();  // the process may be ended right after: the line is on disk
            }
        } catch (IOException ignored) { }
    }

    /** A new run after a clean end: the last run's log becomes setup-previous.log. */
    static synchronized void newRun(Context context) {
        File log = file(context);
        if (log != null && log.isFile()) rotate(log);
    }

    private static void rotate(File log) {
        File previous = new File(log.getParentFile(), PREVIOUS);
        if (previous.exists() && !previous.delete()) return;
        if (!log.renameTo(previous)) log.delete();
    }

    /** The last `lines` lines of a text file (at most 64 KiB read), or "". */
    static String tail(File file, int lines) {
        if (file == null || !file.isFile()) return "";
        try (RandomAccessFile in = new RandomAccessFile(file, "r")) {
            long size = in.length(), from = Math.max(0, size - 65536);
            byte[] bytes = new byte[(int) (size - from)];
            in.seek(from);
            in.readFully(bytes);
            String[] all = new String(bytes, StandardCharsets.UTF_8).split("\n");
            StringBuilder out = new StringBuilder();
            for (int i = Math.max(0, all.length - lines); i < all.length; ++i) out.append("    | ").append(all[i]).append('\n');
            return out.toString();
        } catch (IOException e) {
            return "";
        }
    }

    /** The newest *.log under `dir` (the job's stage folders), two levels deep, or null. */
    static File newestLog(File dir) {
        File best = null;
        File[] level = dir == null ? null : dir.listFiles();
        if (level == null) return null;
        for (File f : level) {
            File[] inner = f.isDirectory() ? f.listFiles() : new File[] {f};
            if (inner == null) continue;
            for (File g : inner) {
                File[] deeper = g.isDirectory() ? g.listFiles() : new File[] {g};
                if (deeper == null) continue;
                for (File h : deeper)
                    if (h.isFile() && h.getName().endsWith(".log") && (best == null || h.lastModified() > best.lastModified())) best = h;
            }
        }
        return best;
    }

    /** Android's record of how the setup process (":setup") last ended after `since` (ms): {the reason in words, the
     *  whole record}, or {"", ""} when Android kept none. */
    static String[] lastExit(Context context, long since) {
        String[] none = {"", ""};
        if (Build.VERSION.SDK_INT < 30) return none;
        try {
            ActivityManager manager = context.getSystemService(ActivityManager.class);
            if (manager == null) return none;
            List<ApplicationExitInfo> history = manager.getHistoricalProcessExitReasons(context.getPackageName(), 0, 16);
            if (history == null) return none;
            for (ApplicationExitInfo e : history) {  // newest first
                if (e.getProcessName() == null || !e.getProcessName().endsWith(":setup") || e.getTimestamp() < since) continue;
                String words = SetupRestartPolicy.exitReason(e.getReason());
                return new String[] {words, "Android's record: " + words + " (reason " + e.getReason() + ", importance " +
                    e.getImportance() + ", PSS " + (e.getPss() >> 10) + " MB, RSS " + (e.getRss() >> 10) + " MB" +
                    (e.getDescription() == null ? "" : ", " + e.getDescription()) + ")"};
            }
        } catch (RuntimeException ignored) { }
        return none;
    }
}
