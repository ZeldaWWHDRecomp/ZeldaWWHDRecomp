// SPDX-License-Identifier: MPL-2.0
package org.wwhdrecomp.wwhd;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;

/**
 * Sync folder (SaveSync): the phone's external files folder and the chosen folder as java.io.File trees in a
 * temporary folder. Plain Java (javac + java, like tools/android/*Test.java; CI: .github/workflows/android.yml).
 * Each check throws, so it fails without -ea too.
 */
public final class SaveSyncTest {
    static File tmp;
    static int stampCount;

    static void check(boolean ok, String what) { if (!ok) throw new AssertionError(what); }

    static void put(File root, String path, String text, long modified) throws IOException {
        File f = new File(root, path);
        f.getParentFile().mkdirs();
        Files.write(f.toPath(), text.getBytes(StandardCharsets.UTF_8));
        if (modified > 0) check(f.setLastModified(modified), "mtime " + f);
    }

    static String get(File root, String path) throws IOException {
        File f = new File(root, path);
        return f.isFile() ? new String(Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8) : null;
    }

    /** Every file under root: its bytes and modification time (byte-for-byte and untouched). */
    static Map<String, String> snapshot(File root) throws IOException {
        Map<String, String> out = new TreeMap<>();
        snapshot(root, "", out);
        return out;
    }
    static void snapshot(File dir, String prefix, Map<String, String> out) throws IOException {
        File[] children = dir.listFiles();
        if (children == null) return;
        for (File c : children) {
            String path = prefix + c.getName();
            if (c.isDirectory()) { out.put(path + "/", ""); snapshot(c, path + "/", out); }
            else out.put(path, SaveSync.hash(Files.readAllBytes(c.toPath())) + "@" + c.lastModified());
        }
    }

    /** Every file's text under root, to find a content wherever it was kept. */
    static boolean somewhere(File root, String text) throws IOException {
        File[] children = root.listFiles();
        if (children == null) return false;
        for (File c : children) {
            if (c.isDirectory() ? somewhere(c, text) : new String(Files.readAllBytes(c.toPath()), StandardCharsets.UTF_8).equals(text))
                return true;
        }
        return false;
    }

    static File fresh(String name) throws IOException {
        File d = new File(tmp, name);
        d.mkdirs();
        return d;
    }

    /** One device: its external files folder (phone), its randomizer storage and its sync record. */
    static final class Device {
        final File files, randomizer;
        String state;
        boolean interactive;
        Map<String, SaveSync.Decision> decisions = new java.util.HashMap<>();
        SaveSync.Tree folderOverride;
        Device(String name) throws IOException { files = fresh(name + "/files"); randomizer = fresh(name + "/randomizer"); }

        SaveSync.Report sync(File folder) { return sync(folder, "enabled=true\nfolder=content://test/" + folder.getName()); }

        SaveSync.Report sync(File folder, String settingsText) {
            SaveSync.Settings settings = SaveSync.Settings.parse(settingsText);
            SaveSync.Tree folderTree = folderOverride != null ? folderOverride : new SaveSync.FileTree(folder, true);
            String stamp = String.format("20261214-%06d", ++stampCount);
            return SaveSync.runIfEnabled(settings, new SaveSync.Session() {
                public List<SaveSync.Pair> pairs() throws IOException {
                    return SaveSync.pairs(new SaveSync.FileTree(files, false), folderTree, new SaveSync.FileTree(randomizer, false));
                }
                public SaveSync.State state() { return SaveSync.State.parse(state, settings.folder); }
                public void saveState(SaveSync.State s) { state = s.format(); }
                public SaveSync.Options options() {
                    SaveSync.Options o = new SaveSync.Options();
                    o.interactive = interactive;
                    o.decisions = decisions;
                    o.stamp = stamp;
                    o.phoneBackups = new SaveSync.FileTree(new File(new File(files, SaveSync.PHONE_BACKUPS), stamp), false);
                    o.folderBackups = new SaveSync.SubTree(folderTree, SaveSync.FOLDER_BACKUPS + "/" + stamp);
                    return o;
                }
            });
        }
    }

    static String hex64(String c) { StringBuilder b = new StringBuilder(); for (int i = 0; i < 64; i++) b.append(c); return b.toString(); }

    static final long OLD = 1_700_000_000_000L, NEW = 1_800_000_000_000L;

    // 1. Off (the default): an app update with saves in place changes nothing, even with a folder that has a newer save
    static void offAcrossUpdate() throws IOException {
        Device d = new Device("off");
        File folder = fresh("off-folder");
        put(d.files, "save/user/cking.sav", "phone save", OLD);
        put(d.files, "save/pictures/photo1.tga", "photo", OLD);
        put(folder, "save/user/cking.sav", "other device's newer save", NEW);
        Map<String, String> phone = snapshot(d.files), outside = snapshot(folder);
        for (String settings : new String[] {null, "", "enabled=false\nfolder=content://x", "enabled=true\nfolder=", "folder=content://x"}) {
            SaveSync.Report r = d.sync(folder, settings);  // the first start of the updated app
            check(!r.ran, "off: nothing runs for " + settings);
        }
        check(snapshot(d.files).equals(phone), "off: the phone's files are byte-for-byte and time-for-time the same");
        check(snapshot(folder).equals(outside), "off: the folder is untouched");
        check(!new File(d.files, SaveSync.PHONE_BACKUPS).exists(), "off: no backup folder is made");
        check(d.state == null, "off: no sync record is written");
        System.out.println("PASS off by default: nothing read or written across a simulated update");
    }

    // 2. First switch-on with an empty folder: copied out only
    static void emptyFolder() throws IOException {
        Device d = new Device("empty");
        File folder = fresh("empty-folder");
        put(d.files, "save/user/cking.sav", "phone save", OLD);
        put(d.files, "save/user/cking.sav.wwhd-part", "half a save", OLD);  // the game's temporary file: never synced
        put(d.files, "save-backups/1/cking.sav", "the game's own backup", OLD);  // not a save folder
        put(d.files, "save-randomizer-" + hex64("a") + "/user/cking.sav", "randomized save", OLD);
        put(d.randomizer, "settings/config.yaml", "seed: abc", OLD);
        put(d.randomizer, "settings/progress", "50", OLD);
        put(d.randomizer, "seeds.json", "{\"seeds\":[]}", OLD);
        put(d.randomizer, "seeds/0123456789abcdef/last.json", "{\"permalink\":\"XYZ\"}", OLD);
        put(d.randomizer, "seeds/0123456789abcdef/logs/Seed Spoiler Log.txt", "spoiler", OLD);
        put(d.randomizer, "seeds/0123456789abcdef/out/code/cking.rpx", "big game file", OLD);
        Map<String, String> phone = snapshot(d.files), rando = snapshot(d.randomizer);
        SaveSync.Report r = d.sync(folder);
        check(r.ok() && r.pulled.isEmpty(), "empty folder: nothing copied in: " + r.summary());
        check(snapshot(d.files).equals(phone), "empty folder: the phone's files are untouched");
        check(snapshot(d.randomizer).equals(rando), "empty folder: the randomizer's files are untouched");
        check("phone save".equals(get(folder, "save/user/cking.sav")), "copied out: save");
        check("randomized save".equals(get(folder, "save-randomizer-" + hex64("a") + "/user/cking.sav")), "copied out: randomized save");
        check("seed: abc".equals(get(folder, "randomizer/settings/config.yaml")), "copied out: randomizer settings");
        check("{\"permalink\":\"XYZ\"}".equals(get(folder, "randomizer/seeds/0123456789abcdef/last.json")), "copied out: seed record");
        check("spoiler".equals(get(folder, "randomizer/seeds/0123456789abcdef/logs/Seed Spoiler Log.txt")), "copied out: spoiler log");
        check(get(folder, "save/user/cking.sav.wwhd-part") == null, "temporary files stay");
        check(!new File(folder, "save-backups").exists(), "the game's own backups stay");
        check(!new File(folder, "randomizer/seeds/0123456789abcdef/out").exists(), "the randomized game's files stay");
        check(get(folder, "randomizer/settings/progress") == null, "only the randomizer's settings files");
        // and again: nothing left to do
        SaveSync.Report again = d.sync(folder);
        check(again.ok() && again.pulled.isEmpty() && again.pushed.isEmpty() && again.backups.isEmpty(), "second run: up to date");
        System.out.println("PASS empty folder: copied out only; temporary files, game backups and game files left out");
    }

    // 3. Only one side changed: that one is copied, and a replaced phone file is kept in the backups
    static void oneSideChanged() throws IOException {
        Device d = new Device("one");
        File folder = fresh("one-folder");
        put(d.files, "save/user/cking.sav", "v1", OLD);
        d.sync(folder);
        put(folder, "save/user/cking.sav", "v2 from the other device", OLD + 1000);  // the folder's changed
        SaveSync.Report r = d.sync(folder);
        check(r.ok() && r.pulled.size() == 1, "folder change pulled: " + r.summary());
        check("v2 from the other device".equals(get(d.files, "save/user/cking.sav")), "phone has the folder's");
        check(somewhere(new File(d.files, SaveSync.PHONE_BACKUPS), "v1"), "the replaced phone file is in the backups");
        put(d.files, "save/user/cking.sav", "v3 played on the phone", OLD + 2000);  // the phone's changed
        r = d.sync(folder);
        check(r.ok() && r.pushed.size() == 1 && r.pulled.isEmpty(), "phone change pushed: " + r.summary());
        check("v3 played on the phone".equals(get(folder, "save/user/cking.sav")), "folder has the phone's");
        check("v3 played on the phone".equals(get(d.files, "save/user/cking.sav")), "phone keeps its own");
        // randomizer settings both ways too
        put(d.randomizer, "settings/preferences.yaml", "tunic: red", OLD);
        d.sync(folder);
        put(folder, "randomizer/settings/preferences.yaml", "tunic: blue", OLD + 5000);
        d.sync(folder);
        check("tunic: blue".equals(get(d.randomizer, "settings/preferences.yaml")), "randomizer settings pulled");
        check(somewhere(new File(d.files, SaveSync.PHONE_BACKUPS), "tunic: red"), "replaced settings in the backups");
        System.out.println("PASS one side changed: copied that way, replaced phone file backed up first");
    }

    // 4. Both changed since the last sync: never lose either
    static void bothChanged() throws IOException {
        // a) nobody to ask (the game's start, the background job): the phone's is kept, the folder's as a conflict copy
        Device d = new Device("both");
        File folder = fresh("both-folder");
        put(d.files, "save/user/cking.sav", "base", OLD);
        d.sync(folder);
        put(d.files, "save/user/cking.sav", "phone progress", OLD + 1000);
        put(folder, "save/user/cking.sav", "tablet progress", OLD + 2000);
        SaveSync.Report r = d.sync(folder);
        check(r.keptBoth.size() == 1 && r.pulled.isEmpty(), "kept both: " + r.summary());
        check("phone progress".equals(get(d.files, "save/user/cking.sav")), "the phone plays its own");
        check(somewhere(folder, "tablet progress") && somewhere(d.files, "tablet progress"), "the folder's is kept (folder and phone)");
        check(somewhere(folder, "phone progress"), "the phone's is in the folder too");
        File[] copies = new File(folder, "save/user").listFiles((dir, n) -> n.contains(SaveSync.CONFLICT));
        check(copies != null && copies.length == 1, "one conflict copy beside the save");
        SaveSync.Report quiet = d.sync(folder);
        check(quiet.ok() && quiet.pushed.isEmpty() && quiet.pulled.isEmpty(), "conflict copy is not synced back: " + quiet.summary());

        // b) the setup screen asks: nothing changes until the player chose; then the choice, the other one kept
        for (SaveSync.Choice choice : SaveSync.Choice.values()) {
            Device e = new Device("ask-" + choice);
            File f = fresh("ask-folder-" + choice);
            put(e.files, "save/user/cking.sav", "base", OLD);
            e.sync(f);
            put(e.files, "save/user/cking.sav", "phone side", OLD + 1000);
            put(f, "save/user/cking.sav", "folder side", OLD + 2000);
            e.interactive = true;
            Map<String, String> phone = snapshot(e.files), outside = snapshot(f);
            SaveSync.Report asked = e.sync(f);
            check(asked.pending.size() == 1, "asked about the conflict");
            check(snapshot(e.files).equals(phone) && snapshot(f).equals(outside), "nothing changed while asking");
            e.decisions.put(asked.pending.get(0).key, new SaveSync.Decision(asked.pending.get(0), choice));
            SaveSync.Report done = e.sync(f);
            check(done.pending.isEmpty() && done.errors.isEmpty(), "choice applied " + choice + ": " + done.summary());
            String main = choice == SaveSync.Choice.FOLDER ? "folder side" : "phone side";
            check(main.equals(get(e.files, "save/user/cking.sav")) && main.equals(get(f, "save/user/cking.sav")), choice + ": both have " + main);
            check(somewhere(e.files, "phone side") || somewhere(f, "phone side"), choice + ": the phone's kept");
            check(somewhere(e.files, "folder side") && somewhere(f, "folder side"), choice + ": the folder's kept");
            if (choice == SaveSync.Choice.FOLDER) check(somewhere(new File(e.files, SaveSync.PHONE_BACKUPS), "phone side"), "FOLDER: phone's in backups");
        }

        System.out.println("PASS both changed: asked, or phone's kept with the folder's as a conflict copy");
    }

    // 4b. First sync with a different save on each side (no record): asked, like the desktop's Save folder; with no one
    //     to ask nothing is replaced on either side, the phone's goes beside the folder's, and it stays asked
    static void firstMeeting() throws IOException {
        Device n = new Device("first");
        File nf = fresh("first-folder");
        put(n.files, "save/user/cking.sav", "new game on a reinstalled phone", NEW);
        put(nf, "save/user/cking.sav", "60 hours of progress", OLD);
        for (int run = 0; run < 2; run++) {  // the game's start, then the background job: the same, no churn
            SaveSync.Report quiet = n.sync(nf);
            check(quiet.waiting.size() == 1 && quiet.pulled.isEmpty() && quiet.pushed.isEmpty(), "first, no one to ask: waiting " + quiet.summary());
            check("new game on a reinstalled phone".equals(get(n.files, "save/user/cking.sav")), "first: the phone's stays");
            check("60 hours of progress".equals(get(nf, "save/user/cking.sav")), "first: the folder's save is not replaced");
            check("new game on a reinstalled phone".equals(get(nf, "save/user/cking.sav" + SaveSync.CONFLICT + "phone")),
                "first: the phone's is beside it in the folder");
            check(!new File(n.files, SaveSync.PHONE_BACKUPS).exists(), "first, waiting: no backup churn on the phone");
        }
        for (SaveSync.Choice choice : SaveSync.Choice.values()) {
            Device e = new Device("first-" + choice);
            File f = fresh("first-folder-" + choice);
            put(e.files, "save/user/cking.sav", "phone side", NEW);
            put(f, "save/user/cking.sav", "folder side", OLD);
            e.interactive = true;
            SaveSync.Report asked = e.sync(f);
            check(asked.pending.size() == 1 && asked.pending.get(0).first, "first: asked (" + choice + ")");
            check("folder side".equals(get(f, "save/user/cking.sav")) && "phone side".equals(get(e.files, "save/user/cking.sav")),
                "first: nothing changed while asking");
            e.decisions.put(asked.pending.get(0).key, new SaveSync.Decision(asked.pending.get(0), choice));
            SaveSync.Report done = e.sync(f);
            check(done.ok() && done.pending.isEmpty(), "first: " + choice + " applied: " + done.summary());
            String main = choice == SaveSync.Choice.FOLDER ? "folder side" : "phone side";
            check(main.equals(get(e.files, "save/user/cking.sav")) && main.equals(get(f, "save/user/cking.sav")), "first " + choice + ": both have " + main);
            check(somewhere(f, "folder side") && (somewhere(e.files, "phone side") || somewhere(f, "phone side")), "first " + choice + ": neither lost");
            SaveSync.Report again = e.sync(f);
            check(again.ok() && again.pending.isEmpty() && again.pushed.isEmpty(), "first " + choice + ": then up to date");
        }
        System.out.println("PASS first sync, different on each side: asked; with no one to ask nothing replaced, asked later");
    }

    // 4c. Mods' own save profiles (save-mod-<provider>-<hash>, the desktop's names) are synced like save/
    static void profiles() throws IOException {
        Device d = new Device("profiles");
        File folder = fresh("profiles-folder");
        String mine = "save-mod-story-quests-" + hex64("c"), theirs = "save-mod-x-" + hex64("d");
        put(d.files, mine + "/user/cking.sav", "story quest save", OLD);
        put(folder, theirs + "/user/cking.sav", "other device's mod save", OLD);
        put(d.files, "save-mod-Bad-" + hex64("e") + "/user/cking.sav", "not a profile name", OLD);
        put(d.files, "save-backups-mod-x-" + hex64("d") + "/1/cking.sav", "the game's own profile backups", OLD);
        SaveSync.Report r = d.sync(folder);
        check(r.ok(), "profiles: " + r.summary());
        check("story quest save".equals(get(folder, mine + "/user/cking.sav")), "a profile's save copied out under its own name");
        check("other device's mod save".equals(get(d.files, theirs + "/user/cking.sav")), "a profile from another device copied in");
        check(!new File(folder, "save-mod-Bad-" + hex64("e")).exists() && !new File(folder, "save-backups-mod-x-" + hex64("d")).exists(),
            "only real profile save folders");
        System.out.println("PASS mod save profiles synced under the desktop's names");
    }

    // 4d. The desktop's "computer playing" lock: a fresh one leaves that save set alone on both sides
    static void computerPlaying() throws IOException {
        long now = System.currentTimeMillis() / 1000;
        String[][] cases = {  // lock text, whether it holds
            {"{\"machine\":\"GAMING-PC\",\"time\":" + (now - 60) + "}\n", "yes"},
            {"{\"machine\":\"GAMING-PC\",\"time\":" + (now - 14 * 60) + "}", "yes"},
            {"{\"machine\":\"GAMING-PC\",\"time\":" + (now - 16 * 60) + "}", "no"},   // left over from a crash
            {"{\"machine\":\"GAMING-PC\",\"time\":" + (now + 16 * 60) + "}", "no"},   // a clock far off
            {"{\"time\":" + now + "}", "no"},                                             // no machine: none (desktop)
            {"not json", "no"},
            {"{\"machine\":\"GAMING-PC\",\"time\":1.7e9}", "no"},
        };
        int n = 0;
        for (String[] c : cases) {
            Device d = new Device("lock" + n);
            File folder = fresh("lock-folder" + n++);
            put(d.files, "save/user/cking.sav", "base", OLD);
            put(d.randomizer, "settings/config.yaml", "seed: 1", OLD);
            d.sync(folder);
            put(d.files, "save/user/cking.sav", "phone progress", OLD + 1000);
            put(folder, "save/" + SaveSync.LOCK, c[0], 0);
            put(d.randomizer, "settings/config.yaml", "seed: 2", OLD + 1000);
            Map<String, String> phone = snapshot(d.files);
            SaveSync.Report r = d.sync(folder);
            boolean held = c[1].equals("yes");
            check(r.computerPlaying.contains("save") == held, "lock " + c[0].trim() + " held: " + held + " " + r.summary());
            if (held) {
                check(snapshot(d.files).equals(phone), "computer playing: the phone's saves untouched");
                check("base".equals(get(folder, "save/user/cking.sav")), "computer playing: the folder's save untouched");
                check(r.summary().contains("A computer is playing from this folder"), "computer playing: said so");
            } else check("phone progress".equals(get(folder, "save/user/cking.sav")), "no fresh lock: synced");
            check("seed: 2".equals(get(folder, "randomizer/settings/config.yaml")), "the randomizer's settings still sync");
        }
        System.out.println("PASS a computer playing from the folder (fresh lock): that save set left alone");
    }

    // 5. The folder missing, unreadable or not writable: the phone's saves stay exactly as they are
    static void folderUnavailable() throws IOException {
        Device d = new Device("missing");
        File folder = fresh("missing-folder");
        put(d.files, "save/user/cking.sav", "phone save", OLD);
        d.sync(folder);
        put(d.files, "save/user/cking.sav", "phone save 2", OLD + 1000);
        Map<String, String> phone = snapshot(d.files);
        String record = d.state;
        File gone = new File(tmp, "missing-folder-gone");
        check(folder.renameTo(gone), "folder removed");
        SaveSync.Report r = d.sync(folder);
        check(r.ran && r.folderUnavailable && !r.ok(), "missing folder reported: " + r.summary());
        check(!folder.exists(), "the missing folder is not made anew");
        check(snapshot(d.files).equals(phone), "missing folder: phone untouched");
        check(d.state.equals(record), "missing folder: the sync record is unchanged");

        // permission revoked: the folder cannot be listed
        d.folderOverride = new SaveSync.Tree() {
            public List<SaveSync.Item> list(String dir) throws IOException { throw new IOException("Permission revoked"); }
            public byte[] read(String path) throws IOException { throw new IOException("Permission revoked"); }
            public void write(String path, byte[] data) throws IOException { throw new IOException("Permission revoked"); }
        };
        r = d.sync(folder);
        check(r.folderUnavailable && snapshot(d.files).equals(phone), "revoked: phone untouched");

        // readable but not writable (a read-only share): the phone is untouched, nothing claims to be synced
        check(gone.renameTo(folder), "folder back");
        put(folder, "save/user/cking.sav", "phone save", OLD);  // as last synced
        SaveSync.FileTree real = new SaveSync.FileTree(folder, true);
        d.folderOverride = new SaveSync.Tree() {
            public List<SaveSync.Item> list(String dir) throws IOException { return real.list(dir); }
            public byte[] read(String path) throws IOException { return real.read(path); }
            public void write(String path, byte[] data) throws IOException { throw new IOException("Read-only folder"); }
        };
        r = d.sync(folder);
        check(!r.errors.isEmpty() && r.pushed.isEmpty(), "unwritable: reported, nothing pushed: " + r.summary());
        check(snapshot(d.files).equals(phone), "unwritable: phone untouched");
        d.folderOverride = null;
        r = d.sync(folder);
        check(r.ok() && "phone save 2".equals(get(folder, "save/user/cking.sav")), "writable again: pushed then");
        System.out.println("PASS folder missing, revoked or read-only: phone saves untouched, nothing made");
    }

    // 6. A file deleted on one side is never deleted on the other (it is copied back)
    static void deletionNeverPassedOn() throws IOException {
        Device d = new Device("del");
        File folder = fresh("del-folder");
        put(d.files, "save/user/cking.sav", "save", OLD);
        put(d.files, "save/pictures/photo1.tga", "photo 1", OLD);
        put(d.randomizer, "seeds/0123456789abcdef/last.json", "seed record", OLD);
        d.sync(folder);
        check(new File(folder, "save/pictures/photo1.tga").delete(), "deleted in the folder");
        check(new File(d.files, "save/user/cking.sav").delete(), "deleted on the phone");
        check(new File(d.randomizer, "seeds/0123456789abcdef/last.json").delete(), "seed removed on the phone");
        SaveSync.Report r = d.sync(folder);
        check(r.errors.isEmpty(), "deletions: " + r.summary());
        check("photo 1".equals(get(d.files, "save/pictures/photo1.tga")), "folder deletion did not delete the phone's");
        check("photo 1".equals(get(folder, "save/pictures/photo1.tga")), "... it is copied to the folder again");
        check("save".equals(get(folder, "save/user/cking.sav")), "phone deletion did not delete the folder's");
        check("save".equals(get(d.files, "save/user/cking.sav")), "... it is copied to the phone again");
        check("seed record".equals(get(folder, "randomizer/seeds/0123456789abcdef/last.json")), "seed record stays in the folder");
        check(get(d.randomizer, "seeds/0123456789abcdef/last.json") == null, "seed records are never copied to the phone");
        System.out.println("PASS deletion on one side never deletes on the other");
    }

    // 7. Odds and ends: an old in-folder randomized save is not copied in; backups are bounded; another folder starts afresh
    static void details() throws IOException {
        Device d = new Device("details");
        File folder = fresh("details-folder");
        put(folder, "save/randomizer-" + hex64("b") + "/user/cking.sav", "old layout", OLD);
        put(folder, "save/user/cking.sav.sync-conflict-20260101-000000-ABCDEFG", "syncthing's conflict copy", OLD);
        put(folder, "save/user/cking.sav", "from another device", OLD);
        d.sync(folder);
        check("from another device".equals(get(d.files, "save/user/cking.sav")), "new device gets the folder's save");
        check(!new File(d.files, "save/randomizer-" + hex64("b")).exists(), "old randomized layout never copied into save/");
        check(get(d.files, "save/user/cking.sav.sync-conflict-20260101-000000-ABCDEFG") == null, "other programs' conflict copies stay");
        File backups = fresh("prune/" + SaveSync.PHONE_BACKUPS);
        for (int i = 0; i < 14; i++) put(backups, String.format("20261214-%06d/save/user/cking.sav", i), "b" + i, 0);
        put(backups, "keep-me/note.txt", "not a backup folder", 0);
        List<String> removed = SaveSync.prune(backups, SaveSync.KEEP_BACKUPS);
        check(removed.size() == 4 && removed.get(0).equals("20261214-000000"), "oldest backups pruned: " + removed);
        check(new File(backups, "keep-me/note.txt").isFile() && new File(backups, "20261214-000013").isDirectory(), "others kept");
        // the folder's wwhd-sync-backups: bounded the same way, only stamped folders
        File fb = fresh("prune-folder/" + SaveSync.FOLDER_BACKUPS);
        for (int i = 0; i < 13; i++) put(fb, String.format("20261214-%06d/from-folder/save/user/cking.sav", i), "f" + i, 0);
        put(fb, "my notes/readme.txt", "the player's own", 0);
        put(fb, "20261214-000000.txt", "a file, not a folder", 0);
        File pruneRoot = new File(tmp, "prune-folder");
        List<String> gone = SaveSync.pruneFolder(new SaveSync.FileTree(pruneRoot, true),
            stamp -> delete(new File(fb, stamp)), SaveSync.KEEP_BACKUPS);
        check(gone.size() == 3 && gone.get(0).equals("20261214-000000"), "folder backups pruned: " + gone);
        check(new File(fb, "my notes/readme.txt").isFile() && new File(fb, "20261214-000000.txt").isFile()
            && new File(fb, "20261214-000012").isDirectory() && !new File(fb, "20261214-000002").exists(), "folder: others kept");
        SaveSync.State s = SaveSync.State.parse(d.state, "content://test/details-folder");
        check(s.size() > 0, "record read back");
        check(SaveSync.State.parse(d.state, "content://test/another").size() == 0, "another folder: no record");
        System.out.println("PASS old layouts and conflict copies left out, backups bounded, record per folder");
    }

    // 8. A copy to the folder cut short (the app stopped mid-write; a document provider writes in place): the part
    //    written is never copied in as a save; it is kept in the folder's backups and the copy is made again
    static void unfinishedWrite() throws IOException {
        for (boolean synced : new boolean[] {false, true}) {
            Device d = new Device("cut-" + synced);
            File folder = fresh("cut-folder-" + synced);
            put(d.files, "save/user/cking.sav", "the whole save, many bytes long", OLD);
            if (synced) {
                d.sync(folder);
                put(d.files, "save/user/cking.sav", "the whole save after more play", OLD + 1000);
            }
            String whole = get(d.files, "save/user/cking.sav");
            SaveSync.FileTree real = new SaveSync.FileTree(folder, true);
            d.folderOverride = new SaveSync.Tree() {
                public List<SaveSync.Item> list(String dir) throws IOException { return real.list(dir); }
                public byte[] read(String path) throws IOException { return real.read(path); }
                public void write(String path, byte[] data) throws IOException {
                    File f = new File(folder, path);
                    f.getParentFile().mkdirs();
                    Files.write(f.toPath(), java.util.Arrays.copyOf(data, data.length / 2));  // in place, then the app is gone
                    throw new IOException("process ended");
                }
            };
            SaveSync.Report cut = d.sync(folder);
            check(!cut.errors.isEmpty(), "cut short: reported");
            d.folderOverride = null;
            Map<String, String> phone = snapshot(d.files);
            SaveSync.Report next = d.sync(folder);
            check(snapshot(d.files).get("save/user/cking.sav").equals(phone.get("save/user/cking.sav")),
                "unfinished copy never replaces the phone's save (" + synced + "): " + next.summary());
            check(whole.equals(get(folder, "save/user/cking.sav")), "the copy is made again (" + synced + ")");
            check(somewhere(new File(folder, SaveSync.FOLDER_BACKUPS), whole.substring(0, whole.length() / 2)), "the part written is kept");
            SaveSync.Report quiet = d.sync(folder);
            check(quiet.ok() && quiet.pushed.isEmpty() && quiet.pulled.isEmpty(), "then up to date: " + quiet.summary());
        }
        System.out.println("PASS a copy to the folder cut short is never copied in; it is made again");
    }

    public static void main(String[] args) throws IOException {
        tmp = Files.createTempDirectory("wwhd-save-sync-test").toFile();
        try {
            // (one test by name: the negative controls run each against its own protection)
            java.util.Set<String> only = new java.util.HashSet<>(java.util.Arrays.asList(args));
            if (only.isEmpty() || only.contains("off")) offAcrossUpdate();
            if (only.isEmpty() || only.contains("empty")) emptyFolder();
            if (only.isEmpty() || only.contains("one")) oneSideChanged();
            if (only.isEmpty() || only.contains("both")) bothChanged();
            if (only.isEmpty() || only.contains("unavailable")) folderUnavailable();
            if (only.isEmpty() || only.contains("deletion")) deletionNeverPassedOn();
            if (only.isEmpty() || only.contains("details")) details();
            if (only.isEmpty() || only.contains("unfinished")) unfinishedWrite();
            if (only.isEmpty() || only.contains("first")) firstMeeting();
            if (only.isEmpty() || only.contains("profiles")) profiles();
            if (only.isEmpty() || only.contains("lock")) computerPlaying();
            System.out.println("Sync folder: all PASS");
        } finally { delete(tmp); }
    }

    static void delete(File f) {
        File[] children = f.listFiles();
        if (children != null) for (File c : children) delete(c);
        f.delete();
    }
}
