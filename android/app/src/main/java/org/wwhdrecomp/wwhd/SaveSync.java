// SPDX-License-Identifier: MPL-2.0
package org.wwhdrecomp.wwhd;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;
import java.util.TreeSet;
import java.util.function.LongSupplier;
import java.util.regex.Pattern;

/**
 * Sync folder (Android setup screen): an extra copy of the saves and the randomizer's settings in a folder the player
 * chose, for example one Syncthing keeps in step with other devices. Plain Java without Android: the folder is a
 * {@link Tree} (SyncFolderTree: Android's document provider; {@link FileTree}: java.io.File, the phone side and the
 * tests in SaveSyncTest).
 *
 * The rules, in the order they are checked:
 * - Off unless the player turned it on and chose a folder ({@link #runIfEnabled}): with it off nothing is read,
 *   written, made or converted, on the phone or in the folder.
 * - Only copies. Nothing is ever deleted or moved, on either side; a file missing on one side is copied there again
 *   from the other (a deletion is never passed on). The phone's save folder stays the one the game plays from.
 * - Callers run it only while no game runs (SyncFolder holds the SessionLease, like save import and export).
 * - A phone file about to be overwritten is copied to the phone's backups first; a folder file whose content is not
 *   the last synced one is copied to the folder's backups first. A copy that cannot be kept stops that file.
 * - Per file, the hash of the content last synced ({@link State}): only one side changed, that one is copied; both
 *   changed, the player is asked (interactive runs) or the phone's is kept and the folder's stays beside it as a
 *   conflict copy. The first time (no record yet) with a different file on each side, the player is asked; with no
 *   one to ask nothing is replaced (the phone's goes beside the folder's as a conflict copy) until they choose.
 * - A save set a computer is playing from (the desktop's fresh wwhd-playing.lock) is left alone on both sides.
 * - Any read or write failure leaves that file (or, for an unreadable folder, everything) as it was and is reported.
 */
public final class SaveSync {
    private SaveSync() {}

    /** Files larger than this are left out (saves and settings are kilobytes; Picto Box photos a few hundred). */
    public static final long MAX_FILE = 64L << 20;
    /** Phone backup folders kept (save-sync-backups/<stamp>); older ones are removed after a run that made one. */
    public static final int KEEP_BACKUPS = 10;
    public static final String PHONE_BACKUPS = "save-sync-backups";
    public static final String FOLDER_BACKUPS = "wwhd-sync-backups";
    public static final String CONFLICT = ".wwhd-conflict-";
    /** The desktop's "computer playing" lock and its age limit (runtime/src/mods/save_folder.h kLockStale). */
    public static final String LOCK = "wwhd-playing.lock";
    public static final long LOCK_STALE = 15 * 60;

    // ------------------------------------------------------------------------------------------------ trees

    /** A file or folder in a tree. */
    public static final class Item {
        public final String name;
        public final boolean directory;
        public final long size, modified;  // modified: milliseconds, 0 when unknown
        public Item(String name, boolean directory, long size, long modified) {
            this.name = name; this.directory = directory; this.size = size; this.modified = modified;
        }
    }

    /** A folder tree; paths are relative, '/'-separated, "" is the tree's own folder. */
    public interface Tree {
        /** A folder's children; empty when it does not exist. Throws when the tree cannot be read at all. */
        List<Item> list(String dir) throws IOException;
        /** A file's bytes; null when there is no such file. */
        byte[] read(String path) throws IOException;
        /** Creates or replaces a file, making its folders. */
        void write(String path, byte[] data) throws IOException;
    }

    /** A folder inside another tree. */
    public static final class SubTree implements Tree {
        private final Tree parent;
        private final String prefix;
        public SubTree(Tree parent, String prefix) { this.parent = parent; this.prefix = prefix; }
        private String at(String path) { return path.isEmpty() ? prefix : prefix + "/" + path; }
        @Override public List<Item> list(String dir) throws IOException { return parent.list(at(dir)); }
        @Override public byte[] read(String path) throws IOException { return parent.read(at(path)); }
        @Override public void write(String path, byte[] data) throws IOException { parent.write(at(path), data); }
    }

    /** A java.io.File folder. Writes go to a temporary file that replaces the old one in one rename. */
    public static final class FileTree implements Tree {
        public static final String PART = ".wwhd-sync-part";
        private final File root;
        private final boolean rootMustExist;
        /** rootMustExist: a missing root is an error (the chosen folder), else an empty tree (the phone's folders). */
        public FileTree(File root, boolean rootMustExist) { this.root = root; this.rootMustExist = rootMustExist; }

        private File file(String path) throws IOException {
            if (path.isEmpty()) return root;
            for (String part : path.split("/"))
                if (part.isEmpty() || part.equals(".") || part.equals("..")) throw new IOException("Bad path " + path);
            return new File(root, path);
        }

        @Override public List<Item> list(String dir) throws IOException {
            File d = file(dir);
            if (dir.isEmpty() && rootMustExist && !d.isDirectory()) throw new IOException("Folder unavailable: " + root);
            if (!d.isDirectory()) return Collections.emptyList();
            File[] children = d.listFiles();
            if (children == null) throw new IOException("Cannot list " + d);
            List<Item> out = new ArrayList<>();
            for (File c : children) {
                if (Files.isSymbolicLink(c.toPath())) continue;  // never follow a link out of the folder
                out.add(new Item(c.getName(), c.isDirectory(), c.isDirectory() ? 0 : c.length(), c.lastModified()));
            }
            return out;
        }

        @Override public byte[] read(String path) throws IOException {
            File f = file(path);
            if (!f.isFile() || Files.isSymbolicLink(f.toPath())) return null;
            if (f.length() > MAX_FILE) throw new IOException("Too large: " + path);
            try (InputStream in = new FileInputStream(f)) { return readAll(in); }
        }

        @Override public void write(String path, byte[] data) throws IOException {
            File f = file(path);
            File parent = f.getParentFile();
            if (!parent.isDirectory() && !parent.mkdirs()) throw new IOException("Cannot make " + parent);
            File part = new File(parent, f.getName() + PART);
            try (FileOutputStream out = new FileOutputStream(part)) {
                out.write(data);
                out.getFD().sync();
            } catch (IOException failure) {
                part.delete();  // (only our own temporary file)
                throw failure;
            }
            Files.move(part.toPath(), f.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        }
    }

    public static byte[] readAll(InputStream in) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] buffer = new byte[65536];
        for (int n; (n = in.read(buffer)) > 0; ) {
            out.write(buffer, 0, n);
            if (out.size() > MAX_FILE) throw new IOException("Too large");
        }
        return out.toByteArray();
    }

    // ------------------------------------------------------------------------------------------------ what is synced

    /** Which paths of a pair take part (directories: whether to look inside). */
    public interface Filter { boolean accept(String path, boolean directory); }

    /** A phone folder and its place in the chosen folder. exportOnly: copied out, never copied in. */
    public static final class Pair {
        public final String id;
        public final Tree phone, folder;
        public final Filter filter;
        public final boolean exportOnly;
        /** A save set (the desktop's lock applies). */
        public final boolean saves;
        public Pair(String id, Tree phone, Tree folder, Filter filter, boolean exportOnly) {
            this.id = id; this.phone = phone; this.folder = folder; this.filter = filter; this.exportOnly = exportOnly;
            this.saves = filter == SAVES;
        }
    }

    private static final Pattern SEED = Pattern.compile("randomizer-[0-9a-f]{64}");
    /** A randomized game's saves (randomizer_paths.h sibling) or a mod's own save profile (save_profile.h: "save-" and
     *  its namespace, mod-<provider>-<64 hex>), beside save/ with the same names on the phone and on a computer. */
    static final Pattern SAVE_SET = Pattern.compile("save-(randomizer-[0-9a-f]{64}|mod-[a-z][a-z0-9-]{0,23}-[0-9a-f]{64})");
    private static final Pattern SEED_ID = Pattern.compile("[0-9a-f]{16}");

    /** Temporary files, locks and other programs' conflict copies: never synced. */
    public static boolean ignored(String name) {
        String n = name.toLowerCase(java.util.Locale.ROOT);
        return n.isEmpty() || n.startsWith(".") || n.startsWith("~") || n.contains(CONFLICT) ||
            n.endsWith(FileTree.PART) || n.endsWith(".wwhd-part") || n.endsWith(".wwhd-older") || n.endsWith(".tmp") ||
            n.endsWith(".part") || n.equals("wwhd-playing.lock") || n.contains(".sync-conflict-") ||
            n.contains("conflicted copy") || n.equals("desktop.ini") || n.equals("thumbs.db") || n.indexOf('\t') >= 0 ||
            n.indexOf('\n') >= 0;
    }

    /** The game's saves: everything in the folder but temporary files, and never an old randomized save inside it
     *  (randomizer-<hash>: the game refuses to start with one there, randomizer_paths.h legacy_children). */
    public static final Filter SAVES = (path, directory) -> {
        String name = path.substring(path.lastIndexOf('/') + 1);
        if (ignored(name)) return false;
        return !(directory && path.indexOf('/') < 0 && SEED.matcher(name).matches());
    };

    /** The randomizer's settings for the next game (wwhd-rando --work: config.yaml with the seed and the settings,
     *  preferences.yaml with the cosmetic choices); not its logs, progress or last.json. */
    public static final Filter RANDOMIZER_SETTINGS = (path, directory) ->
        !directory && (path.equals("config.yaml") || path.equals("preferences.yaml"));

    /** What each randomized game was made from (randomizer/: seeds.json, seeds/<id>/ config.yaml, preferences.yaml,
     *  last.json with the permalink, logs/*.txt with the spoiler log), never its game files (seeds/<id>/out). */
    public static final Filter RANDOMIZER_SEEDS = (path, directory) -> {
        String[] p = path.split("/");
        if (p.length == 1) return directory ? p[0].equals("seeds") : p[0].equals("seeds.json");
        if (!p[0].equals("seeds") || !SEED_ID.matcher(p[1]).matches()) return false;
        if (p.length == 2) return directory;
        if (p.length == 3) return directory ? p[2].equals("logs") :
            p[2].equals("config.yaml") || p[2].equals("preferences.yaml") || p[2].equals("last.json");
        return p.length == 4 && p[2].equals("logs") && !directory && p[3].endsWith(".txt") && !ignored(p[3]);
    };

    /** The pairs: save/, each randomized game's save-randomizer-<hash>/ and each mod's save-mod-<...>/ (on the phone or
     *  already in the folder)
     *  with the same names in the folder, so a computer can use <folder>/save as its save folder; randomizer null
     *  (no randomizer, or setup is running) leaves the randomizer's files out. */
    public static List<Pair> pairs(Tree phoneFiles, Tree folder, Tree randomizer) throws IOException {
        TreeSet<String> saves = new TreeSet<>();
        saves.add("save");
        for (Tree t : new Tree[] {phoneFiles, folder})
            for (Item i : t.list("")) if (i.directory && SAVE_SET.matcher(i.name).matches()) saves.add(i.name);
        List<Pair> out = new ArrayList<>();
        for (String s : saves) out.add(new Pair(s, new SubTree(phoneFiles, s), new SubTree(folder, s), SAVES, false));
        if (randomizer != null) {
            out.add(new Pair("randomizer-settings", new SubTree(randomizer, "settings"),
                new SubTree(folder, "randomizer/settings"), RANDOMIZER_SETTINGS, false));
            out.add(new Pair("randomizer-seeds", randomizer, new SubTree(folder, "randomizer"), RANDOMIZER_SEEDS, true));
        }
        return out;
    }

    // ------------------------------------------------------------------------------------------------ the player's choice

    /** The option (SyncFolder keeps it in a small file): on only with "enabled=true" and a folder. */
    public static final class Settings {
        public final boolean enabled;
        public final String folder;
        public Settings(boolean enabled, String folder) { this.enabled = enabled; this.folder = folder == null ? "" : folder; }
        public boolean on() { return enabled && !folder.isEmpty(); }
        public static Settings parse(String text) {
            boolean enabled = false;
            String folder = "";
            if (text != null) for (String line : text.split("\n")) {
                int eq = line.indexOf('=');
                if (eq < 0) continue;
                String key = line.substring(0, eq).trim(), value = line.substring(eq + 1).trim();
                if (key.equals("enabled")) enabled = value.equals("true");
                else if (key.equals("folder")) folder = value;
            }
            return new Settings(enabled, folder);
        }
        public String format() { return "enabled=" + enabled + "\nfolder=" + folder + "\n"; }
    }

    // ------------------------------------------------------------------------------------------------ what was synced

    /** Per file (pair id + "/" + path): the SHA-256 of the content both sides had after the last sync, for one folder;
     *  and the copies to the folder that were started but not seen finished (a write through a document provider
     *  replaces the file in place, so one cut short by the app being stopped leaves part of a file there). */
    public static final class State {
        public final String folder;
        final Map<String, String> synced = new TreeMap<>(), writing = new TreeMap<>();
        public State(String folder) { this.folder = folder == null ? "" : folder; }
        public String get(String key) { return synced.get(key); }
        public int size() { return synced.size(); }
        /** A state for another folder (or none) is not this folder's: start afresh. */
        public static State parse(String text, String folder) {
            State s = new State(folder);
            if (text == null) return s;
            String[] lines = text.split("\n");
            if (lines.length == 0 || !lines[0].equals("folder\t" + folder)) return s;
            for (int i = 1; i < lines.length; i++) {
                String[] f = lines[i].split("\t");
                if (f.length != 3) continue;
                if (f[0].equals("S")) s.synced.put(f[1], f[2]);
                else if (f[0].equals("W")) s.writing.put(f[1], f[2]);
            }
            return s;
        }
        public String format() {
            StringBuilder b = new StringBuilder("folder\t").append(folder).append('\n');
            for (Map.Entry<String, String> e : synced.entrySet()) b.append("S\t").append(e.getKey()).append('\t').append(e.getValue()).append('\n');
            for (Map.Entry<String, String> e : writing.entrySet()) b.append("W\t").append(e.getKey()).append('\t').append(e.getValue()).append('\n');
            return b.toString();
        }
    }

    public enum Choice { PHONE, FOLDER, BOTH }

    /** Both sides changed since the last sync: what the player is asked about. */
    public static final class Conflict {
        public final String key, pair, path, phoneHash, folderHash;
        public final long phoneModified, folderModified;
        /** No sync record yet (the first sync of this file): both sides had their own. */
        public final boolean first;
        Conflict(String key, String pair, String path, String phoneHash, String folderHash, long phoneModified, long folderModified, boolean first) {
            this.key = key; this.pair = pair; this.path = path; this.phoneHash = phoneHash; this.folderHash = folderHash;
            this.phoneModified = phoneModified; this.folderModified = folderModified; this.first = first;
        }
    }

    /** The player's answer to a conflict; it applies only while both files are still the ones they were asked about. */
    public static final class Decision {
        final Choice choice;
        final String phoneHash, folderHash;
        public Decision(Conflict c, Choice choice) { this.choice = choice; this.phoneHash = c.phoneHash; this.folderHash = c.folderHash; }
    }

    // ------------------------------------------------------------------------------------------------ a run

    public static final class Options {
        public boolean interactive;            // conflicts are left for the player (Report.pending), else kept both
        public Map<String, Decision> decisions = new HashMap<>();
        public String stamp = "00000000-000000";  // the backups' folder name for this run
        public Tree phoneBackups;              // the phone's save-sync-backups/<stamp>/ (required)
        public Tree folderBackups;             // the folder's wwhd-sync-backups/<stamp>/ (required)
        public LongSupplier clock = System::currentTimeMillis;
        public long deadline = Long.MAX_VALUE;  // stops between files after this (the game must not wait long)
        public Checkpoint checkpoint = () -> { };  // saves the state (runIfEnabled: Session.saveState) before a folder write
    }

    public interface Checkpoint { void save() throws IOException; }

    public static final class Report {
        public final List<String> pulled = new ArrayList<>(), pushed = new ArrayList<>(), backups = new ArrayList<>();
        public final List<String> keptBoth = new ArrayList<>(), errors = new ArrayList<>(), notes = new ArrayList<>();
        public final List<Conflict> pending = new ArrayList<>();
        /** First sync, different on both sides, no one to ask: nothing replaced, asked in the setup screen. */
        public final List<String> waiting = new ArrayList<>();
        /** Save sets a computer is playing from right now (its wwhd-playing.lock): left alone. */
        public final List<String> computerPlaying = new ArrayList<>();
        public final List<String> folderBackupsMade = new ArrayList<>();
        public boolean ran, folderUnavailable, stoppedEarly;
        public boolean ok() { return errors.isEmpty() && !folderUnavailable && !stoppedEarly && computerPlaying.isEmpty() && waiting.isEmpty(); }
        /** One short line for the player. */
        public String summary() {
            if (!ran) return "";
            if (folderUnavailable) return "Sync folder unavailable: playing with the phone's saves. " + first(errors);
            StringBuilder b = new StringBuilder();
            if (!computerPlaying.isEmpty())
                b.append("A computer is playing from this folder: ").append(String.join(", ", computerPlaying))
                 .append(" not synced, playing with the phone's saves. ");
            if (!waiting.isEmpty())
                b.append(waiting.size()).append(" different on the phone and in the folder: both kept as they are; open Game setup to choose. ");
            if (pulled.isEmpty() && pushed.isEmpty() && pending.isEmpty() && keptBoth.isEmpty()) { if (b.length() == 0) b.append("Up to date."); }
            else {
                if (!pulled.isEmpty()) b.append(pulled.size()).append(" copied to the phone. ");
                if (!pushed.isEmpty()) b.append(pushed.size()).append(" copied to the folder. ");
                if (!keptBoth.isEmpty()) b.append(keptBoth.size()).append(" changed on both sides: the phone's kept, the folder's kept as a conflict copy. ");
                if (!pending.isEmpty()) b.append(pending.size()).append(" changed on both sides, waiting for your choice. ");
            }
            if (!errors.isEmpty()) b.append(" Not synced: ").append(errors.size()).append(" (").append(first(errors)).append(")");
            if (stoppedEarly) b.append(" Not finished; the rest follows next time.");
            return b.toString().trim();
        }
        private static String first(List<String> l) { return l.isEmpty() ? "" : l.get(0); }
    }

    /** What a caller provides; nothing of it is touched while the option is off. */
    public interface Session {
        List<Pair> pairs() throws IOException;
        State state();
        void saveState(State state) throws IOException;
        Options options() throws IOException;
    }

    /** The only entry point the app uses: with the option off it returns at once and touches nothing. */
    public static Report runIfEnabled(Settings settings, Session session) {
        Report report = new Report();
        if (settings == null || !settings.on()) return report;
        State state;
        List<Pair> pairs;
        Options options;
        try {
            state = session.state();
            options = session.options();
            pairs = session.pairs();
        } catch (IOException | RuntimeException failure) {
            report.ran = true;
            report.folderUnavailable = true;
            report.errors.add(message(failure));
            return report;
        }
        final State saved = state;
        options.checkpoint = () -> session.saveState(saved);
        report = run(pairs, state, options);
        try { session.saveState(state); }
        catch (IOException | RuntimeException failure) { report.errors.add("Sync record not saved: " + message(failure)); }
        return report;
    }

    static String message(Exception e) {
        return e.getMessage() == null || e.getMessage().isEmpty() ? e.getClass().getSimpleName() : e.getMessage();
    }

    public static Report run(List<Pair> pairs, State state, Options o) {
        return new Run(state, o).all(pairs);
    }

    private static final class Run {
        final State state;
        final Options o;
        final Report report = new Report();
        Run(State state, Options o) { this.state = state; this.o = o; }

        Report all(List<Pair> pairs) {
            report.ran = true;
            for (Pair p : pairs) {
                Map<String, Item> phone, folder;
                try {
                    if (p.saves && computerPlaying(p.folder)) {
                        report.computerPlaying.add(p.id);
                        continue;  // that computer may write this save set any moment: neither side is touched
                    }
                    folder = walk(p.folder, p.filter);
                    phone = walk(p.phone, p.filter);
                } catch (IOException | RuntimeException failure) {
                    // the folder cannot be read: nothing is written, on either side
                    report.folderUnavailable = true;
                    report.errors.add(p.id + ": " + message(failure));
                    return report;
                }
                TreeSet<String> paths = new TreeSet<>(phone.keySet());
                paths.addAll(folder.keySet());
                for (String path : paths) {
                    if (o.clock.getAsLong() > o.deadline) { report.stoppedEarly = true; return report; }
                    try { file(p, path, phone.get(path), folder.get(path)); }
                    catch (IOException | RuntimeException failure) { report.errors.add(p.id + "/" + path + ": " + message(failure)); }
                }
            }
            return report;
        }

        /** The desktop's lock (mods/save_folder.h held_elsewhere): {"machine": ..., "time": seconds} in the save folder,
         *  rewritten every 5 minutes while a computer plays; younger than 15 minutes (either way) means it plays now.
         *  An unreadable or nameless lock counts as none, as on the desktop. (The phone never writes one.) */
        boolean computerPlaying(Tree folder) throws IOException {
            byte[] lock = folder.read(LOCK);
            if (lock == null) return false;
            String text = new String(lock, StandardCharsets.UTF_8);
            java.util.regex.Matcher machine = Pattern.compile("\"machine\"\\s*:\\s*\"([^\"]+)\"").matcher(text);
            java.util.regex.Matcher time = Pattern.compile("\"time\"\\s*:\\s*(-?[0-9.eE+-]+)").matcher(text);
            if (!machine.find() || !time.find()) return false;
            double at;
            try { at = Double.parseDouble(time.group(1)); } catch (NumberFormatException e) { return false; }
            double now = o.clock.getAsLong() / 1000.0;
            return now - at < LOCK_STALE && at - now < LOCK_STALE;
        }

        Map<String, Item> walk(Tree t, Filter f) throws IOException {
            Map<String, Item> out = new TreeMap<>();
            walk(t, f, "", 0, out);
            return out;
        }

        void walk(Tree t, Filter f, String dir, int depth, Map<String, Item> out) throws IOException {
            if (depth > 8) return;
            for (Item i : t.list(dir)) {
                String path = dir.isEmpty() ? i.name : dir + "/" + i.name;
                if (ignored(i.name) || !f.accept(path, i.directory)) continue;
                if (i.directory) walk(t, f, path, depth + 1, out);
                else if (i.size > MAX_FILE) report.notes.add("left out (too large): " + path);
                else if (out.size() < 5000) out.put(path, i);
            }
        }

        void file(Pair p, String path, Item phoneItem, Item folderItem) throws IOException {
            String key = p.id + "/" + path;
            byte[] phone = phoneItem == null ? null : p.phone.read(path);
            byte[] folder = folderItem == null ? null : p.folder.read(path);
            String hp = hash(phone), hf = hash(folder), base = state.get(key), started = state.writing.get(key);
            if (phone == null && folder == null) return;
            if (started != null && folder != null && !hf.equals(started) && !hf.equals(base)) {
                // a copy to the folder was cut short: what is there is (most likely) part of our own write, never
                // something to copy in. It is kept in the folder's backups all the same, then written again.
                if (phone != null) { keepPhone(p, path, phone, hp, folder, key); return; }
                o.folderBackups.write("unfinished/" + key, folder);
                report.folderBackupsMade.add("unfinished/" + key);
                state.writing.remove(key);
                report.notes.add("unfinished copy kept in the folder's backups: " + key);
                return;
            }
            if (phone != null && folder != null && hp.equals(hf)) { state.synced.put(key, hp); state.writing.remove(key); return; }
            // only one side has it (new there, or deleted on the other side: a deletion is never passed on)
            if (folder == null) { push(p, path, phone, hp, key); return; }
            if (phone == null) {
                if (!p.exportOnly) pull(p, path, folder, hf, key);
                return;
            }
            // both have it, different
            if (p.exportOnly) {
                if (hf.equals(base)) push(p, path, phone, hp, key);
                else report.notes.add("left the folder's own " + key);
                return;
            }
            if (base != null && hp.equals(base)) { pull(p, path, folder, hf, key); return; }  // only the folder's changed
            if (base != null && hf.equals(base)) { push(p, path, phone, hp, key); return; }   // only the phone's changed
            // both changed since the last sync, or the first sync with a different file on each side (a save from
            // another device, like the desktop's Save folder when the chosen folder has one): the player chooses
            Conflict c = new Conflict(key, p.id, path, hp, hf, phoneItem.modified, folderItem.modified, base == null);
            Decision d = o.decisions.get(key);
            Choice choice = d != null && d.phoneHash.equals(hp) && d.folderHash.equals(hf) ? d.choice : null;
            if (choice == null) {
                if (o.interactive) { report.pending.add(c); return; }
                if (c.first) {
                    // no one to ask: nothing is replaced on either side; the phone's goes beside the folder's as a
                    // conflict copy (outside the app too), and the setup screen asks next time
                    String copy = path + CONFLICT + "phone";
                    if (!hp.equals(hash(p.folder.read(copy)))) {
                        p.folder.write(copy, phone);
                        if (!hp.equals(hash(p.folder.read(copy)))) throw new IOException("Conflict copy not written");
                    }
                    report.waiting.add(key);
                    return;
                }
                choice = Choice.BOTH;  // no one to ask: the phone's is kept, the folder's stays as a conflict copy
            }
            switch (choice) {
                case PHONE: keepPhone(p, path, phone, hp, folder, key); break;
                case FOLDER: keepFolder(p, path, phone, folder, hf, key); break;
                default:
                    p.folder.write(conflictName(path), folder);
                    if (!hf.equals(hash(p.folder.read(conflictName(path))))) throw new IOException("Conflict copy not written");
                    backupPhoneSide("from-folder/" + key, folder);
                    push(p, path, phone, hp, key);
                    report.keptBoth.add(key);
            }
        }

        String conflictName(String path) { return path + CONFLICT + o.stamp; }

        /** The phone's copy goes to the folder (the folder's own content, unless it was the last synced one, was kept first). */
        void push(Pair p, String path, byte[] data, String hash, String key) throws IOException {
            state.writing.put(key, hash);
            o.checkpoint.save();  // (a failure here stops before the folder is written)
            p.folder.write(path, data);
            if (!hash.equals(hash(p.folder.read(path)))) throw new IOException("The folder's copy reads back different");
            state.synced.put(key, hash);
            state.writing.remove(key);
            report.pushed.add(key);
        }

        /** The folder's copy comes to the phone; the phone's file it replaces goes to the backups first. */
        void pull(Pair p, String path, byte[] data, String hash, String key) throws IOException {
            byte[] old = p.phone.read(path);  // read again: whatever is there now is kept
            if (old != null && !hash.equals(hash(old))) backupPhoneSide(key, old);
            p.phone.write(path, data);
            if (!hash.equals(hash(p.phone.read(path)))) throw new IOException("The phone's copy reads back different");
            state.synced.put(key, hash);
            state.writing.remove(key);
            report.pulled.add(key);
        }

        void keepPhone(Pair p, String path, byte[] phone, String hp, byte[] folder, String key) throws IOException {
            // the folder's version is kept in the folder (outside the app) and on the phone before it is replaced
            o.folderBackups.write("from-folder/" + key, folder);
            report.folderBackupsMade.add("from-folder/" + key);
            backupPhoneSide("from-folder/" + key, folder);
            push(p, path, phone, hp, key);
        }

        void keepFolder(Pair p, String path, byte[] phone, byte[] folder, String hf, String key) throws IOException {
            try { o.folderBackups.write("from-phone/" + key, phone); report.folderBackupsMade.add("from-phone/" + key); }  // an extra copy outside the app, when the folder takes it
            catch (IOException ignored) { report.notes.add("no copy of the phone's " + key + " in the folder's backups"); }
            pull(p, path, folder, hf, key);  // (pull keeps the phone's version in the phone's backups)
        }

        void backupPhoneSide(String path, byte[] data) throws IOException {
            o.phoneBackups.write(path, data);
            report.backups.add(path);
        }
    }

    static String hash(byte[] data) {
        if (data == null) return null;
        try {
            StringBuilder s = new StringBuilder();
            for (byte b : MessageDigest.getInstance("SHA-256").digest(data)) s.append(String.format("%02x", b & 255));
            return s.toString();
        } catch (NoSuchAlgorithmException e) { throw new IllegalStateException(e); }
    }

    // ------------------------------------------------------------------------------------------------ phone backups

    private static final Pattern STAMP = Pattern.compile("\\d{8}-\\d{6}(-\\d+)?");

    /** A new, unused backup folder name under root for this run. */
    public static String newStamp(File root, String stamp) {
        String s = stamp;
        for (int i = 2; new File(root, s).exists(); i++) s = stamp + "-" + i;
        return s;
    }

    /** Removes the oldest of the phone's backup folders beyond keep; only folders named like a stamp, nothing else. */
    public static List<String> prune(File root, int keep) {
        List<String> removed = new ArrayList<>();
        String[] names = root.list();
        if (names == null) return removed;
        List<String> dirs = new ArrayList<>();
        for (String n : names) if (new File(root, n).isDirectory()) dirs.add(n);
        for (String stamp : beyond(dirs, keep)) if (deleteTree(new File(root, stamp))) removed.add(stamp);
        return removed;
    }

    /** The stamped backup folders to remove beyond keep, oldest first (only names like a stamp). */
    public static List<String> beyond(List<String> names, int keep) {
        List<String> stamps = new ArrayList<>();
        for (String n : names) if (STAMP.matcher(n).matches()) stamps.add(n);
        Collections.sort(stamps);
        return new ArrayList<>(stamps.subList(0, Math.max(0, stamps.size() - keep)));
    }

    /** Removes one of the folder's backup folders (FOLDER_BACKUPS/<stamp>); nothing else can be named. */
    public interface BackupRemover { void remove(String stamp) throws IOException; }

    /** The folder's wwhd-sync-backups: the last keep stamped folders stay; others there (not stamped) are never touched. */
    public static List<String> pruneFolder(Tree folder, BackupRemover remover, int keep) throws IOException {
        List<String> names = new ArrayList<>();
        for (Item i : folder.list(FOLDER_BACKUPS)) if (i.directory) names.add(i.name);
        List<String> removed = new ArrayList<>();
        for (String stamp : beyond(names, keep)) { remover.remove(stamp); removed.add(stamp); }
        return removed;
    }

    public static boolean isStamp(String name) { return STAMP.matcher(name).matches(); }

    private static boolean deleteTree(File f) {
        if (Files.isSymbolicLink(f.toPath())) return f.delete();
        File[] children = f.listFiles();
        if (children != null) for (File c : children) deleteTree(c);
        return f.delete();
    }

}
