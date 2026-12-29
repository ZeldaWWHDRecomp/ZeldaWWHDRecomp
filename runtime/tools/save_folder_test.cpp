// A save folder chosen in the Saves tab (mods/save_folder.h, issue #190): the per-machine choice, the
// copy at the next start, cloud conflict copies, the lock, and the safe answers without a host.
#include "mods/save_folder.h"

#include <cassert>
#include <cstdio>
#include <fstream>
#include <memory>
#include <thread>

namespace fs = std::filesystem;
using namespace save_folder;

static void write(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}
static std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
static size_t backups_with(const fs::path& root, const std::string& reason) {
    size_t n = 0;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(root, ec))
        if (read(e.path() / "backup.json").find("\"" + reason + "\"") != std::string::npos) n++;
    return n;
}

struct Asked {
    std::vector<std::string> titles;
    std::vector<int> answers;  // given in order; -1 once they run out
    Ask fn() {
        return [this](const std::string& title, const std::string&, const std::vector<std::string>& buttons) {
            titles.push_back(title);
            const size_t i = titles.size() - 1;
            const int a = i < answers.size() ? answers[i] : -1;
            assert(a < int(buttons.size()));
            return a;
        };
    }
};

int main() {
    const fs::path root = fs::temp_directory_path() / ("wwhd-save-folder-test-" + std::to_string(now()));
    fs::remove_all(root);
    const fs::path def = root / "data" / "save", config = root / "config", cloud = root / "OneDrive" / "Wind Waker HD";
    const fs::path backups = root / "data" / "save-backups";

    // the launchers' --save <install>/save is the default folder, not an override
    assert(install_default(def, {root / "elsewhere", root / "data"}));
    assert(install_default(root / "data" / "save" / "", {root / "data"}));
    assert(install_default(root / "data" / "bin" / ".." / "save", {root / "data"}));
#if defined(_WIN32) || defined(__APPLE__)
    assert(install_default(root / "DATA" / "Save", {root / "data"}));
#endif
    assert(!install_default(root / "data" / "save" / "user", {root / "data"}));
    assert(!install_default(root / "my-saves", {root / "data"}));
    assert(!install_default(def, {fs::path(), root / "other"}));
    assert(!install_default(def, {}));

    // the game's own files and the copies cloud apps make
    assert(game_file("cking.sav") && game_file("CKING_PLAYLOG.sav") && game_file("cking_pic0_11.sav") && game_file("cking_pic_order2.sav"));
    assert(!game_file("cking-DESKTOP.sav") && !game_file("cking_pic0_0-DESKTOP.sav") && !game_file("cking_pic.sav"));
    assert(main_save_copy("cking-DESKTOP.sav") && main_save_copy("cking (conflicted copy 2026-10-17).sav") && main_save_copy("cking 2.sav"));
    assert(!main_save_copy("cking.sav") && !main_save_copy("cking_pic0_0-DESKTOP.sav") && !main_save_copy("cking.sav.wwhd-part"));

    // portable save state conflict copies and backup folder naming
    assert(state_conflict_copy("slot1-PC.wwstate", "slot1"));
    assert(state_conflict_copy("slot1 (conflicted copy 2026-10-17).wwstate", "slot1"));
    assert(state_conflict_copy("slot1 2.wwstate", "slot1"));
    assert(state_conflict_copy("last_session-PC.wwstate", "last_session"));
    assert(state_conflict_copy("autosave1-PC.wwstate", "autosave1"));
    assert(!state_conflict_copy("slot1.wwstate", "slot1"));
    assert(!state_conflict_copy("slot1.wwstate.records", "slot1"));
    assert(!state_conflict_copy("slot1.wwstate.tmp", "slot1"));
    assert(!state_conflict_copy("slot1.wwstate-2.wwstate", "slot1"));
    assert(state_backup_path(root / "data/save-backups") == root / "data/state-backups");
    assert(state_backup_path(root / "data/save-backups-mod-x") == root / "data/state-backups-mod-x");
    assert(state_backup_path(root / "data/save-backups-randomizer-x") == root / "data/state-backups-randomizer-x");

    // A cloud copy whose records file cannot be prepared leaves the canonical state untouched, and
    // the failure message does not falsely claim that nothing changed.
    {
        const fs::path dir = root / "install-fail", fail_backups = root / "install-fail-backups";
        write(dir / "slot1.wwstate", "old state");
        write(dir / "slot1.wwstate.records", "old records");
        write(dir / "slot1-PC.wwstate", "new state");
        write(dir / "slot1.wwstate-PC.records", "new records");
        fs::create_directories(dir / "slot1.wwstate.records.wwhd-choice");  // blocks the records copy
        Asked pick{{}, {1, 0}};  // canonical is offered first, the cloud copy second; then the failure notice
        std::string notice;
        resolve_state_conflicts(dir, fail_backups, 1, pick.fn(), {}, [&](const std::string& line) { notice = line; });
        assert(pick.titles.size() == 2);
        assert(read(dir / "slot1.wwstate") == "old state");
        assert(read(dir / "slot1.wwstate.records") == "old records");
        assert(read(dir / "slot1-PC.wwstate") == "new state");
        assert(fs::is_directory(fail_backups));
        assert(!fs::exists(dir / "slot1.wwstate.wwhd-choice"));
        assert(notice.find("nothing was changed") == std::string::npos);
        assert(notice.find("state-backups") != std::string::npos);
    }

    // the choice: written through a temporary file; an empty one is no file at all
    assert(!read_choice(choice_file(config)));
    assert(write_choice(choice_file(config), {"D:/Saves", "C:/old"}));
    auto c = read_choice(choice_file(config));
    assert(c && c->folder == "D:/Saves" && c->copy_from == "C:/old" && c->state_sync == 0 && c->state_seed == 0);
    assert(write_choice(choice_file(config), {"D:/Saves", "", false, 2, 1}));
    c = read_choice(choice_file(config));
    assert(c && c->state_sync == 2 && c->state_seed == 1);
    assert(write_choice(choice_file(config), {"", "", false, 1}));
    c = read_choice(choice_file(config));
    assert(c && c->folder.empty() && c->copy_from.empty() && c->state_sync == 1 && c->state_seed == 0);
    Choice pending{"D:/Saves", "C:/old", true, 2, 3, "Y:/from/states", 1, "Z:/from/states", 2};
    assert(write_choice(choice_file(config), pending));
    c = read_choice(choice_file(config));
    assert(c && c->state_seed == 3 && c->state_seed_from == "Y:/from/states" && c->state_seed_prev_mode == 1 &&
           c->state_restore_from == "Z:/from/states" && c->state_restore_mode == 2);
    assert(write_choice(choice_file(config), {}) && !fs::exists(choice_file(config)));
    write(choice_file(config), "not json");
    assert(!read_choice(choice_file(config)));  // broken: as if nothing was chosen
    fs::remove(choice_file(config));

    // the lock
    const int64_t t = now();
    assert(!held_elsewhere(std::nullopt, "A", t));
    assert(held_elsewhere(Lock{"B", t - 30}, "A", t));
    assert(!held_elsewhere(Lock{"A", t - 30}, "A", t));           // this computer's own (an earlier crash)
    assert(!held_elsewhere(Lock{"B", t - kLockStale - 1}, "A", t)); // left over
    write_lock(root / "x.lock", {"PC one", 1234});
    auto l = read_lock(root / "x.lock");
    assert(l && l->machine == "PC one" && l->time == 1234);

    // no choice: nothing changes
    write(def / "user/cking.sav", "local save");
    Asked none;
    auto s = startup(def, config, none.fn(), {});
    assert(s.save_dir == def && !s.quit && !safe_writes() && none.titles.empty());

    // a folder chosen in the Saves tab: the next start copies the save there and uses it
    assert(choose(cloud.string()));
    c = read_choice(choice_file(config));
    assert(c && fs::path(c->folder) == fs::absolute(cloud).lexically_normal() && !c->copy_from.empty());
    s = startup(def, config, none.fn(), {});
    assert(fs::absolute(s.save_dir) == fs::absolute(cloud).lexically_normal() && safe_writes());
    assert(read(cloud / "user/cking.sav") == "local save" && read(def / "user/cking.sav") == "local save");  // copied, not moved
    c = read_choice(choice_file(config));
    assert(c && c->copy_from.empty());  // done
    l = read_lock(lock_file(cloud));
    assert(l && l->machine == machine_name());
    release();
    assert(!fs::exists(lock_file(cloud)));

    // back to the default folder, while the cloud folder has a newer save: the player picks
    write(cloud / "user/cking.sav", "cloud save");
    s = startup(def, config, none.fn(), {});  // (in use again)
    assert(choose(""));
    Asked keep_new{{}, {1}};  // "Use the previous folder's save"
    s = startup(def, config, keep_new.fn(), {});
    assert(s.save_dir == def && !safe_writes() && keep_new.titles.size() == 1);
    assert(read(def / "user/cking.sav") == "cloud save" && backups_with(backups, "save-folder") == 1);
    assert(!fs::exists(choice_file(config)));

    // two copies after a cloud conflict: everything is backed up, the chosen one becomes cking.sav
    assert(choose(cloud.string()));
    s = startup(def, config, none.fn(), {});
    release();
    write(cloud / "user/cking-LAPTOP.sav", "laptop save");
    Asked pick_copy{{}, {1}};
    s = startup(def, config, pick_copy.fn(), {});
    assert(pick_copy.titles.size() == 1 && read(cloud / "user/cking.sav") == "laptop save");
    assert(!fs::exists(cloud / "user/cking-LAPTOP.sav") && backups_with(backups, "cloud-conflict") == 1);
    assert(!fs::exists(cloud / "save-backups"));  // backups stay on this computer
    release();

    // no way to ask: cking.sav is played, nothing is removed (and still backed up)
    write(cloud / "user/cking 2.sav", "other");
    s = startup(def, config, nullptr, {});
    assert(read(cloud / "user/cking.sav") == "laptop save" && backups_with(backups, "cloud-conflict") == 2);
    assert(read(cloud / "user/cking 2.sav") == "other");
    release();
    fs::remove(cloud / "user/cking 2.sav");

    // another computer playing: warned; "Quit" ends the start
    write_lock(lock_file(cloud), {"SOMEONE-ELSE", now()});
    Asked quit{{}, {1}};
    s = startup(def, config, quit.fn(), {});
    assert(s.quit && quit.titles.size() == 1);
    Asked anyway{{}, {0}};
    s = startup(def, config, anyway.fn(), {});
    assert(!s.quit && read_lock(lock_file(cloud))->machine == machine_name());
    release();

    // review of #238: nothing is replaced or removed without a backup
    write(cloud / "user/cking-DESKTOP.sav", "desktop save");
    fs::rename(backups, root / "data" / "backups-moved");
    write(backups, "a file where the backups folder should be");  // the backup fails
    Asked pick_desktop{{}, {0}};  // the only question: "nothing was changed"
    s = startup(def, config, pick_desktop.fn(), {});
    assert(read(cloud / "user/cking.sav") == "laptop save" && fs::exists(cloud / "user/cking-DESKTOP.sav"));  // untouched
    assert(!pick_desktop.titles.empty());  // told
    release();
    fs::remove(backups);
    fs::rename(root / "data" / "backups-moved", backups);
    fs::remove(cloud / "user/cking-DESKTOP.sav");

    // the temporary file: a leftover older than the save is set aside; a newer one (a failed rename) stays
    const fs::path sav = cloud / "user/cking.sav";
    write(part_of(sav), "stale part");
    fs::last_write_time(part_of(sav), fs::last_write_time(sav) - std::chrono::hours(1));
    std::string error;
    assert(prepare_part(sav, true, error) && read(part_of(sav)) == "laptop save");  // rebuilt from the save
    assert(read(older_of(sav)) == "stale part");                                     // not deleted
    // written in the same second as the save, or with the same time: still the newest contents
    write(part_of(sav), "same time");
    fs::last_write_time(part_of(sav), fs::last_write_time(sav));
    assert(prepare_part(sav, true, error) && read(part_of(sav)) == "same time");
    assert(pending_parts(cloud / "user") == std::vector<std::string>{"cking.sav.wwhd-part"});
    assert(prepare_part(sav, false, error));  // a full write: the copy isn't needed
    write(part_of(sav), "newer unsaved write");
    fs::last_write_time(part_of(sav), fs::last_write_time(sav) + std::chrono::hours(1));
    assert(prepare_part(sav, true, error) && read(part_of(sav)) == "newer unsaved write");  // kept
    assert(commit_part(sav, 1, 0) && read(sav) == "newer unsaved write" && !fs::exists(part_of(sav)));

    // a write that could not be finished is offered at the next start
    write(part_of(sav), "finished later");
    fs::last_write_time(part_of(sav), fs::last_write_time(sav) + std::chrono::hours(1));
    assert(pending_parts(cloud / "user") == std::vector<std::string>{"cking.sav.wwhd-part"});
    Asked use_part{{}, {1}};
    s = startup(def, config, use_part.fn(), {});
    assert(use_part.titles.size() == 1 && read(sav) == "finished later" && !fs::exists(part_of(sav)));
    assert(!fs::exists(older_of(sav)));  // the set-aside part went after the backup
    release();

    // no way to ask: a newer unfinished write is kept as a copy of its own (the game's next save
    // would write into the part), so it is offered again at the next start
    write(part_of(sav), "newer, no one to ask");
    fs::last_write_time(part_of(sav), fs::last_write_time(sav) + std::chrono::hours(1));
    s = startup(def, config, nullptr, {});
    assert(read(cloud / "user/cking-unfinished.sav") == "newer, no one to ask" && !fs::exists(part_of(sav)));
    assert(read(sav) == "finished later");
    release();
    Asked keep_save{{}, {0}};  // "Use cking.sav": now the copy goes (it is in the backup)
    s = startup(def, config, keep_save.fn(), {});
    assert(keep_save.titles.size() == 1 && !fs::exists(cloud / "user/cking-unfinished.sav"));
    release();

    // the only copy, with no cking.sav, becomes cking.sav without a question
    fs::rename(sav, part_of(sav));
    Asked silent;
    s = startup(def, config, silent.fn(), {});
    assert(silent.titles.empty() && read(sav) == "finished later" && !fs::exists(part_of(sav)));
    release();

    // more than four copies: four are offered, only those go, the rest wait for the next start
    for (int i = 1; i <= 5; i++) {
        const fs::path copy = cloud / ("user/cking-PC" + std::to_string(i) + ".sav");
        write(copy, "pc " + std::to_string(i));
        fs::last_write_time(copy, fs::last_write_time(sav) + std::chrono::minutes(i));  // PC5 newest
    }
    Asked pick_newest{{}, {1}};  // after cking.sav: the newest copy
    s = startup(def, config, pick_newest.fn(), {});
    assert(read(sav) == "pc 5" && !fs::exists(cloud / "user/cking-PC5.sav") && !fs::exists(cloud / "user/cking-PC3.sav"));
    assert(fs::exists(cloud / "user/cking-PC2.sav") && fs::exists(cloud / "user/cking-PC1.sav"));
    release();
    fs::remove(cloud / "user/cking-PC2.sav");
    fs::remove(cloud / "user/cking-PC1.sav");

    // a chosen folder that is gone is never made again: try again, the default folder, or quit
    fs::rename(cloud, root / "OneDrive" / "moved");
    Asked gone{{}, {2}};
    s = startup(def, config, gone.fn(), {});
    assert(s.quit && gone.titles.size() == 1 && !fs::exists(cloud));
    s = startup(def, config, nullptr, {});
    assert(s.quit && !fs::exists(cloud));  // no way to ask: quit
    Asked use_default{{}, {1}};
    s = startup(def, config, use_default.fn(), {});
    assert(!s.quit && s.save_dir == def && !safe_writes() && !fs::exists(cloud));
    fs::rename(root / "OneDrive" / "moved", cloud);

    // a save that was there and is gone: asked too (the choice remembers it had one)
    assert(read_choice(choice_file(config))->had_save);
    fs::rename(sav, root / "away.sav");
    Asked missing{{}, {2}};
    s = startup(def, config, missing.fn(), {});
    assert(s.quit && missing.titles.size() == 1 && !fs::exists(sav));
    Asked fresh{{}, {1}};  // "Start without a save"
    s = startup(def, config, fresh.fn(), {});
    assert(!s.quit && !fs::exists(sav) && !read_choice(choice_file(config))->had_save);
    release();
    fs::rename(root / "away.sav", sav);

    // the replace path: a backup that fails replaces nothing
    assert(choose(""));
    write(def / "user/cking.sav", "local again");
    s = startup(def, config, none.fn(), {});
    assert(choose(cloud.string()));
    fs::rename(backups, root / "data" / "backups-moved");
    write(backups, "a file where the backups folder should be");
    Asked replace{{}, {1, 0}};  // "Use the previous folder's save", then "OK"
    s = startup(def, config, replace.fn(), {});
    assert(replace.titles.size() == 2 && read(sav) == "pc 5" && read(def / "user/cking.sav") == "local again");
    assert(fs::path(read_choice(choice_file(config))->copy_from) == def);  // asked again at the next start
    release();
    fs::remove(backups);
    fs::rename(root / "data" / "backups-moved", backups);
    Asked keep_cloud{{}, {0}};
    s = startup(def, config, keep_cloud.fn(), {});
    release();

    // a copy that fails at open fails the open; a rename that fails keeps the part
    const fs::path not_a_file = cloud / "user/folder.sav";
    fs::create_directories(not_a_file);
    assert(!prepare_part(not_a_file, true, error));
    fs::remove(not_a_file);
    assert(!commit_part(cloud / "user/no-part.sav", 2, 0));
#ifdef _WIN32
    {  // a cloud app holding the save for a moment: the rename is retried until it works
        write(part_of(sav), "after a wait");
        auto held = std::make_unique<std::ifstream>(sav, std::ios::binary);
        assert(!commit_part(sav, 1, 0) && fs::exists(part_of(sav)));
        std::thread let_go([&] { std::this_thread::sleep_for(std::chrono::milliseconds(150)); held.reset(); });
        assert(commit_part(sav, 20, 50) && read(sav) == "after a wait");
        let_go.join();
    }
#endif

    // nested folders are refused, also through another case or a symbolic link
    assert(!choose((cloud / "inner").string()));
    assert(view().notice.find("inside") != std::string::npos);
    assert(choose(cloud.string()));                // the same folder is fine
    assert(choose(cloud.parent_path().string()));  // its parent means the save folder inside it
    assert(fs::path(read_choice(choice_file(config))->folder) == fs::absolute(cloud).lexically_normal());
#if defined(_WIN32) || defined(__APPLE__)
    std::string upper = cloud.string();
    for (char& ch : upper) ch = char(std::toupper((unsigned char)ch));
    assert(!choose((fs::path(upper) / "inner").string()));
    assert(choose(upper));  // the same folder spelled in another case: no change
    assert(fs::path(read_choice(choice_file(config))->folder) == fs::absolute(cloud).lexically_normal());
    assert(read_choice(choice_file(config))->copy_from.empty());
#endif
    std::error_code link_error;
    fs::create_directory_symlink(cloud, root / "link", link_error);
    if (!link_error) assert(!choose((root / "link" / "inner").string()));  // (Windows needs developer mode)

    // a folder that holds other things (the cloud folder itself) gets a folder for the save
    write(root / "Dropbox" / "photo.jpg", "not a save");
    assert(choose((root / "Dropbox").string()));
    assert(fs::path(read_choice(choice_file(config))->folder).filename() == "Wind Waker HD");
    assert(view().notice.find("Wind Waker HD") != std::string::npos);
    assert(choose(cloud.string()));

    // Choosing the same cloud root in different randomized installations cannot copy the vanilla
    // save into a seed, nor share a pending restore or folder preference with another seed.
    const std::string seed = "randomizer-" + std::string(64, 'a');
    const fs::path seed_default = randomizer_paths::sibling(root / "seed-data/save",seed);
    const fs::path seed_config = config / seed;
    write(seed_default / "user/cking.sav", "seed A");
    const std::string vanilla_before = read(cloud / "user/cking.sav");
    s = startup(seed_default, seed_config, none.fn(), {}, seed);
    assert(state().backups == randomizer_paths::sibling(seed_default.parent_path() / "save-backups",seed));
    assert(choose(cloud.string()));
    assert(fs::path(read_choice(choice_file(seed_config))->folder) == randomizer_paths::sibling(cloud,seed));
    s = startup(seed_default, seed_config, none.fn(), {}, seed);
    assert(!s.quit && s.save_dir == randomizer_paths::sibling(cloud,seed));
    assert(read(s.save_dir / "user/cking.sav") == "seed A");
    assert(read(cloud / "user/cking.sav") == vanilla_before);
    release();

    // Empty/new synced roots contain seed data, rather than selecting a sibling
    // outside the folder the player actually syncs. Non-save contents do too.
    for (const std::string kind : {"empty", "new", "occupied"}) {
        const fs::path picked = root / ("seed-cloud-" + kind);
        if (kind == "empty") fs::create_directories(picked);
        if (kind == "occupied") write(picked / "photo.jpg", "unrelated cloud file");
        s = startup(seed_default, seed_config, none.fn(), {}, seed);
        assert(choose(picked.string()));
        const fs::path expected = picked / ("Wind Waker HD-" + seed);
        assert(fs::path(read_choice(choice_file(seed_config))->folder) == expected);
        assert(view().notice.find("already holds other files") == std::string::npos);
        assert(view().notice.find(expected.string()) != std::string::npos);
        s = startup(seed_default, seed_config, none.fn(), {}, seed);
        assert(!s.quit && s.save_dir == expected);
        assert(read(expected / "user/cking.sav") == "seed A");
        assert(!fs::exists(randomizer_paths::sibling(picked, seed)));
        if (kind == "occupied") assert(read(picked / "photo.jpg") == "unrelated cloud file");
        release();
    }

    // Vanilla backup restore and cloud-folder copy cannot reach seed siblings.
    const fs::path local = root / "isolation/save";
    const fs::path local_seed = randomizer_paths::sibling(local, seed);
    const fs::path local_backup = local.parent_path() / "save-backups";
    const fs::path seed_backup = randomizer_paths::sibling(local_backup, seed);
    write(local / "user/cking.sav", "vanilla original");
    write(local_seed / "user/cking.sav", "randomizer progress");
    write(seed_backup / "sentinel", "randomizer backup");
    mods::saves::Store vanilla(local, local_backup);
    auto backup = vanilla.create("manual");
    assert(backup.ok && backup.created);
    const fs::path snapshot = local_backup / backup.name / "save";
    size_t snapshot_files = 0;
    for (const auto& entry : fs::recursive_directory_iterator(snapshot)) {
        if (!entry.is_regular_file()) continue;
        ++snapshot_files;
        assert(entry.path() == snapshot / "user/cking.sav");
    }
    assert(snapshot_files == 1);
    write(local / "user/cking.sav", "vanilla changed");
    std::string restore_error;
    assert(vanilla.restore(backup.name, restore_error));
    assert(vanilla.apply_pending().ok);
    assert(read(local / "user/cking.sav") == "vanilla original");
    assert(read(local_seed / "user/cking.sav") == "randomizer progress");
    assert(read(seed_backup / "sentinel") == "randomizer backup");

    const fs::path vanilla_config = root / "isolation/config";
    const fs::path new_cloud = root / "new-cloud";
    const fs::path cloud_seed = randomizer_paths::sibling(new_cloud, seed);
    write(cloud_seed / "user/cking.sav", "cloud randomizer progress");
    s = startup(local, vanilla_config, none.fn(), {});
    assert(choose(new_cloud.string()));
    s = startup(local, vanilla_config, none.fn(), {});
    assert(!s.quit && read(new_cloud / "user/cking.sav") == "vanilla original");
    assert(!fs::exists(new_cloud / local_seed.filename()));
    assert(read(local_seed / "user/cking.sav") == "randomizer progress");
    assert(read(cloud_seed / "user/cking.sav") == "cloud randomizer progress");
    assert(read(seed_backup / "sentinel") == "randomizer backup");
    release();

    // Legacy data stops planning before a pending copy or restore can write.
    std::string legacy_why;
    assert(legacy_randomizer_preflight(local, vanilla_config, false, legacy_why));
    write(local / seed / "user/cking.sav", "legacy seed");
    assert(vanilla.restore(backup.name, restore_error));
    write(local / "user/cking.sav", "pending restore must wait");
    write_choice(choice_file(vanilla_config), {(root / "blocked-cloud").string(), local.string(), true});
    assert(!legacy_randomizer_preflight(local, vanilla_config, false, legacy_why));
    assert(legacy_why.find((local / seed).string()) != std::string::npos);
    assert(legacy_why.find(local_seed.string()) != std::string::npos);
    assert(read(local / "user/cking.sav") == "pending restore must wait");
    assert(read(local / seed / "user/cking.sav") == "legacy seed");
    assert(vanilla.pending() == backup.name && !fs::exists(root / "blocked-cloud"));
    assert(read_choice(choice_file(vanilla_config))->copy_from == local.string());
    fs::remove_all(local / seed);
    write_choice(choice_file(vanilla_config / seed), {(new_cloud / seed).string(), "", true});
    // Even a missing legacy path is not silently abandoned.
    assert(!legacy_randomizer_preflight(local, vanilla_config, false, legacy_why));
    // --save ignores remembered choices, retaining the exact requested folder.
    assert(legacy_randomizer_preflight(local, vanilla_config, true, legacy_why));

    // Save states in the chosen save folder: split paths, per-slot cloud conflict resolution,
    // state-backups, mode 1 vs mode 2, promotion of the only copy, and no changes without backup.
    {
        const fs::path sr = root / "statesync";
        const fs::path sdef = sr / "data/save", sconfig = sr / "config", scloud = sr / "cloud";
        write(sdef / "user/cking.sav", "base save");
        Asked no_choice;
        auto st = startup(sdef, sconfig, no_choice.fn(), {});
        assert(!st.quit && st.state_sync == 0 && st.states_dir.empty());
        // state sync cannot be turned on while the default save folder is selected
        assert(!set_state_sync(1));
        assert(view().notice.find("Choose a save folder") != std::string::npos);
        assert(!read_choice(choice_file(sconfig)));
        // a legacy/stale state sync setting without a chosen folder is cleared at startup
        write_choice(choice_file(sconfig), {"", "", false, 1, 1});
        st = startup(sdef, sconfig, no_choice.fn(), {});
        assert(!st.quit && st.state_sync == 0 && !read_choice(choice_file(sconfig)));
        assert(choose(scloud.string()));
        assert(set_state_sync(1));
        assert(view().state_sync == 1 && read_choice(choice_file(sconfig))->state_sync == 1);
        st = startup(sdef, sconfig, no_choice.fn(), {});
        assert(!st.quit && st.state_sync == 1 && st.states_dir == fs::absolute(scloud).lexically_normal() / "states");
        assert(read(scloud / "user/cking.sav") == "base save");
        release();

        // mode 1: slot 1 conflict is resolved per slot; records travel with the chosen state;
        // Last session and Auto save conflicts are ignored (they are local in this mode).
        const fs::path cstates = scloud / "states";
        write(cstates / "slot1.wwstate", "canonical state 1");
        write(cstates / "slot1.wwstate.records", "records canonical");
        write(cstates / "slot1-PC.wwstate", "laptop state 1");
        write(cstates / "slot1.wwstate-PC.records", "records laptop");
        fs::last_write_time(cstates / "slot1.wwstate", fs::last_write_time(cstates / "slot1.wwstate") - std::chrono::minutes(2));
        write(cstates / "last_session.wwstate", "canonical last");
        write(cstates / "last_session-PC.wwstate", "laptop last");
        write(cstates / "autosave/autosave1.wwstate", "canonical auto");
        write(cstates / "autosave/autosave1-PC.wwstate", "laptop auto");
        Asked pick_slot{{}, {1}};
        st = startup(sdef, sconfig, pick_slot.fn(), {});
        assert(!st.quit && pick_slot.titles.size() == 1 && pick_slot.titles[0] == "Wind Waker HD: two save states");
        assert(read(cstates / "slot1.wwstate") == "laptop state 1");
        assert(read(cstates / "slot1.wwstate.records") == "records laptop");
        assert(!fs::exists(cstates / "slot1-PC.wwstate") && !fs::exists(cstates / "slot1.wwstate-PC.records"));
        assert(read(cstates / "last_session.wwstate") == "canonical last" && fs::exists(cstates / "last_session-PC.wwstate"));
        assert(read(cstates / "autosave/autosave1.wwstate") == "canonical auto" && fs::exists(cstates / "autosave/autosave1-PC.wwstate"));
        assert(fs::is_directory(sr / "data/state-backups") && !fs::exists(scloud / "state-backups"));
        assert(backups_with(sr / "data/state-backups", "cloud-conflict") == 1);
        assert(view().notice.find("Slot 1") != std::string::npos);
        release();

        // mode 2: Last session and Auto save 1 conflicts are resolved too (canonical chosen)
        assert(set_state_sync(2));
        Asked pick_convenience{{}, {0, 0}};
        st = startup(sdef, sconfig, pick_convenience.fn(), {});
        assert(!st.quit && st.state_sync == 2 && pick_convenience.titles.size() == 2);
        assert(read(cstates / "last_session.wwstate") == "canonical last" && !fs::exists(cstates / "last_session-PC.wwstate"));
        assert(read(cstates / "autosave/autosave1.wwstate") == "canonical auto" && !fs::exists(cstates / "autosave/autosave1-PC.wwstate"));
        release();

        // the only copy (no canonical file) becomes the slot without a question, with its records
        write(cstates / "slot2 2.wwstate", "only copy 2");
        write(cstates / "slot2.wwstate 2.records", "only records 2");
        Asked silent_state;
        st = startup(sdef, sconfig, silent_state.fn(), {});
        assert(!st.quit && silent_state.titles.empty());
        assert(read(cstates / "slot2.wwstate") == "only copy 2");
        assert(read(cstates / "slot2.wwstate.records") == "only records 2");
        assert(!fs::exists(cstates / "slot2 2.wwstate") && !fs::exists(cstates / "slot2.wwstate 2.records"));
        release();

        // no way to ask: nothing is removed, the canonical file stays, the notice says so
        write(cstates / "slot3.wwstate", "canonical state 3");
        write(cstates / "slot3-PC.wwstate", "laptop state 3");
        st = startup(sdef, sconfig, nullptr, {});
        assert(!st.quit && read(cstates / "slot3.wwstate") == "canonical state 3");
        assert(read(cstates / "slot3-PC.wwstate") == "laptop state 3");
        assert(view().notice.find("Slot 3") != std::string::npos && view().notice.find("Nothing was removed") != std::string::npos);
        release();
        fs::remove(cstates / "slot3-PC.wwstate");

        // a failed backup changes nothing
        const fs::path bad = sr / "bad-states", bad_backups = sr / "bad-backups-file";
        write(bad / "slot1.wwstate", "bad canonical");
        write(bad / "slot1-PC.wwstate", "bad copy");
        write(bad_backups, "not a folder");
        std::string bad_notice;
        Asked bad_ask;
        resolve_state_conflicts(bad, bad_backups, 1, bad_ask.fn(), {}, [&](const std::string& line) { bad_notice = line; });
        assert(bad_ask.titles.size() == 1 && bad_ask.titles[0] == "Wind Waker HD: two save states");  // the "OK" notice
        assert(read(bad / "slot1.wwstate") == "bad canonical" && read(bad / "slot1-PC.wwstate") == "bad copy");
        assert(bad_notice.find("nothing was changed") != std::string::npos);

        // a save folder change copies the save but leaves its states folder alone
        const fs::path copy_from = sr / "copy-from", copy_to = sr / "copy-to";
        write(copy_from / "user/cking.sav", "copied save");
        write(copy_from / "states/slot1.wwstate", "cloud state stays");
        std::string copy_error;
        assert(copy_save(copy_from, copy_to, false, copy_error));
        assert(read(copy_to / "user/cking.sav") == "copied save");
        assert(!fs::exists(copy_to / "states"));
    }

    // Seeding: enabling state sync for an already chosen empty cloud states folder copies local
    // synced portable states (including one made during the enabling session) and their records;
    // local files stay; unsynced kinds stay local; metadata files do not count as states.
    {
        const fs::path sr = root / "seed1";
        const fs::path sdef = sr / "data/save", sconfig = sr / "config", scloud = sr / "cloud";
        const fs::path local_states = sr / "local-states";
        write(sdef / "user/cking.sav", "save");
        Asked none;
        auto st = startup(sdef, sconfig, none.fn(), {});
        assert(!st.quit);
        release();
        assert(choose(scloud.string()));
        st = startup(sdef, sconfig, none.fn(), {});
        assert(!st.quit);
        release();
        write(local_states / "slot1.wwstate", "local slot1");
        write(local_states / "slot1.wwstate.records", "records slot1");
        write(local_states / "slot4.wwstate", "local slot4");
        write(local_states / "slot1.bin", "full state");
        write(local_states / "slot1.png", "picture");
        write(local_states / "save_options.cfg", "cfg");
        write(local_states / "last_session.wwstate", "local last");
        write(local_states / "autosave/autosave1.wwstate", "local auto1");
        write(scloud / "states/.DS_Store", "metadata");
        assert(set_state_sync(1));
        write(local_states / "slot2.wwstate", "slot made while enabling");
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit && st.state_sync == 1);
        const fs::path cstates = scloud / "states";
        assert(read(cstates / "slot1.wwstate") == "local slot1");
        assert(read(cstates / "slot1.wwstate.records") == "records slot1");
        assert(read(cstates / "slot2.wwstate") == "slot made while enabling");
        assert(read(cstates / "slot4.wwstate") == "local slot4");
        assert(!fs::exists(cstates / "last_session.wwstate"));  // mode 1: local only
        assert(!fs::exists(cstates / "autosave/autosave1.wwstate"));
        assert(!fs::exists(cstates / "slot1.bin") && !fs::exists(cstates / "slot1.png"));
        assert(!fs::exists(cstates / "save_options.cfg"));
        assert(read(local_states / "slot1.wwstate") == "local slot1");  // copy, never move
        assert(read_choice(choice_file(sconfig))->state_seed == 0);
        assert(view().notice.find("Copied your local save states") != std::string::npos);
        release();
        // once seeded, a later local state is not copied again on an ordinary startup
        write(local_states / "slot5.wwstate", "later local slot5");
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit && !fs::exists(cstates / "slot5.wwstate"));
        release();
        // choosing a new empty folder while sync is already on seeds it from the previous chosen
        // folder's states, not from the stale local copies
        write(cstates / "slot5.wwstate", "later synced slot5");
        write(local_states / "slot3.wwstate", "stale local slot3");
        const fs::path scloud2 = sr / "cloud2";
        assert(choose(scloud2.string()));
        assert(read_choice(choice_file(sconfig))->state_seed == 1);
        assert(read_choice(choice_file(sconfig))->state_sync == 1);
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit && read(scloud2 / "states/slot5.wwstate") == "later synced slot5");
        assert(!fs::exists(scloud2 / "states/slot3.wwstate"));  // stale local is not mixed in
        assert(read(scloud2 / "states/slot1.wwstate") == "local slot1");
        release();
        // returning to the default folder schedules a copy-back of the synced states
        assert(choose(""));
        auto back = read_choice(choice_file(sconfig));
        assert(back && back->state_sync == 0 && back->state_seed == 0 && back->folder.empty());
        assert(!back->state_restore_from.empty() && back->state_restore_mode == 1);
    }

    // Seeding mode 2 copies Last session and Auto save 1-3 with their records.
    {
        const fs::path sr = root / "seed2";
        const fs::path sdef = sr / "data/save", sconfig = sr / "config", scloud = sr / "cloud";
        const fs::path local_states = sr / "local-states";
        write(sdef / "user/cking.sav", "save");
        Asked none;
        auto st = startup(sdef, sconfig, none.fn(), {});
        assert(!st.quit);
        release();
        assert(choose(scloud.string()));
        write(local_states / "slot1.wwstate", "slot1");
        write(local_states / "last_session.wwstate", "last");
        write(local_states / "last_session.wwstate.records", "last records");
        write(local_states / "autosave/autosave2.wwstate", "auto2");
        write(local_states / "autosave/autosave2.wwstate.records", "auto2 records");
        assert(set_state_sync(2));
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit && st.state_sync == 2);
        const fs::path cstates = scloud / "states";
        assert(read(cstates / "slot1.wwstate") == "slot1");
        assert(read(cstates / "last_session.wwstate") == "last");
        assert(read(cstates / "last_session.wwstate.records") == "last records");
        assert(read(cstates / "autosave/autosave2.wwstate") == "auto2");
        assert(read(cstates / "autosave/autosave2.wwstate.records") == "auto2 records");
        assert(read(local_states / "last_session.wwstate") == "last");
        release();
    }

    // A chosen folder that already has save states is never mixed with local states.
    {
        const fs::path sr = root / "seed3";
        const fs::path sdef = sr / "data/save", sconfig = sr / "config", scloud = sr / "cloud";
        const fs::path local_states = sr / "local-states";
        write(sdef / "user/cking.sav", "save");
        Asked none;
        auto st = startup(sdef, sconfig, none.fn(), {});
        release();
        assert(choose(scloud.string()));
        write(local_states / "slot1.wwstate", "local slot1");
        write(local_states / "slot2.wwstate", "local slot2");
        write(scloud / "states/slot1.wwstate", "existing cloud slot1");
        assert(set_state_sync(1));
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit && st.state_sync == 1);
        assert(read(scloud / "states/slot1.wwstate") == "existing cloud slot1");
        assert(!fs::exists(scloud / "states/slot2.wwstate"));
        assert(read(local_states / "slot2.wwstate") == "local slot2");
        assert(read_choice(choice_file(sconfig))->state_seed == 0);
        assert(view().notice.find("already has save states") != std::string::npos);
        release();
    }

    // A partially failed seed keeps the pending marker, keeps the local files, and resumes missing
    // slots at the next start without overwriting copies that already succeeded.
    {
        const fs::path sr = root / "seedfail";
        const fs::path sdef = sr / "data/save", sconfig = sr / "config", scloud = sr / "cloud";
        const fs::path local_states = sr / "local-states";
        write(sdef / "user/cking.sav", "save");
        Asked none;
        auto st = startup(sdef, sconfig, none.fn(), {});
        release();
        assert(choose(scloud.string()));
        write(local_states / "slot1.wwstate", "local slot1");
        write(local_states / "slot2.wwstate", "local slot2");
        write(local_states / "slot2.wwstate.records", "local slot2 records");
        fs::create_directories(scloud / "states/slot2.wwstate.wwhd-choice");  // blocks slot2's temp file
        assert(set_state_sync(1));
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit);
        const fs::path cstates = scloud / "states";
        assert(read(cstates / "slot1.wwstate") == "local slot1");
        assert(!fs::exists(cstates / "slot2.wwstate"));
        assert(!fs::exists(cstates / "slot2.wwstate.records"));
        assert(read(local_states / "slot2.wwstate") == "local slot2");
        assert(read_choice(choice_file(sconfig))->state_seed == 2);
        assert(view().notice.find("could not be copied") != std::string::npos);
        release();
        fs::remove_all(cstates / "slot2.wwstate.wwhd-choice");
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit);
        assert(read(cstates / "slot2.wwstate") == "local slot2");
        assert(read(cstates / "slot2.wwstate.records") == "local slot2 records");
        assert(read_choice(choice_file(sconfig))->state_seed == 0);
        release();
    }

    // Turning sync off copies newer synced slots back to the local folder, leaves newer local
    // files alone, drops stale local records, and backs up the local files it replaces.
    {
        const fs::path sr = root / "copyback";
        const fs::path sdef = sr / "data/save", sconfig = sr / "config", scloud = sr / "cloud";
        const fs::path local_states = sr / "local-states";
        write(sdef / "user/cking.sav", "save");
        Asked none;
        auto st = startup(sdef, sconfig, none.fn(), {});
        release();
        assert(choose(scloud.string()));
        st = startup(sdef, sconfig, none.fn(), {});
        release();
        write(local_states / "slot1.wwstate", "old local slot1");
        write(local_states / "slot1.wwstate.records", "old local records");
        write(local_states / "slot2.wwstate", "newer local slot2");
        write(local_states / "slot4.wwstate", "old local slot4");
        write(local_states / "slot4.wwstate.records", "old local records 4");
        assert(set_state_sync(1));
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit && st.state_sync == 1);
        const fs::path cstates = scloud / "states";
        write(cstates / "slot1.wwstate", "new cloud slot1");
        write(cstates / "slot1.wwstate.records", "new cloud records");
        write(cstates / "slot2.wwstate", "older cloud slot2");
        write(cstates / "slot3.wwstate", "cloud-only slot3");
        fs::remove(cstates / "slot4.wwstate.records");
        write(cstates / "slot4.wwstate", "new cloud slot4");
        const auto m = fs::last_write_time(local_states / "slot1.wwstate");
        fs::last_write_time(cstates / "slot1.wwstate", m + std::chrono::minutes(2));
        fs::last_write_time(cstates / "slot1.wwstate.records", m + std::chrono::minutes(2));
        const auto m2 = fs::last_write_time(local_states / "slot2.wwstate");
        fs::last_write_time(cstates / "slot2.wwstate", m2 - std::chrono::minutes(2));
        const auto m4 = fs::last_write_time(local_states / "slot4.wwstate");
        fs::last_write_time(cstates / "slot4.wwstate", m4 + std::chrono::minutes(2));
        assert(set_state_sync(0));
        auto pending = read_choice(choice_file(sconfig));
        assert(pending && pending->state_sync == 0 && pending->state_restore_mode == 1 &&
               !pending->state_restore_from.empty());
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit && st.state_sync == 0 && st.states_dir.empty());
        assert(read(local_states / "slot1.wwstate") == "new cloud slot1");
        assert(read(local_states / "slot1.wwstate.records") == "new cloud records");
        assert(read(local_states / "slot2.wwstate") == "newer local slot2");  // cloud copy was older
        assert(read(local_states / "slot3.wwstate") == "cloud-only slot3");   // missing locally
        assert(read(local_states / "slot4.wwstate") == "new cloud slot4");
        assert(!fs::exists(local_states / "slot4.wwstate.records"));  // old records dropped with the old state
        assert(read_choice(choice_file(sconfig))->state_restore_from.empty());
        assert(view().notice.find("Copied your synced save states back") != std::string::npos);
        assert(backups_with(sr / "data/state-backups", "cloud-conflict") >= 1);
        bool backed_up = false;
        for (const auto& e : fs::directory_iterator(sr / "data/state-backups"))
            if (fs::is_directory(e.path()) && read(e.path() / "save/slot1.wwstate") == "old local slot1") backed_up = true;
        assert(backed_up);
        release();
    }

    // A failed copy-back keeps the local files, leaves the pending marker, and retries next start.
    {
        const fs::path sr = root / "copybackfail";
        const fs::path sdef = sr / "data/save", sconfig = sr / "config", scloud = sr / "cloud";
        const fs::path local_states = sr / "local-states";
        write(sdef / "user/cking.sav", "save");
        Asked none;
        auto st = startup(sdef, sconfig, none.fn(), {});
        release();
        assert(choose(scloud.string()));
        st = startup(sdef, sconfig, none.fn(), {});
        release();
        write(local_states / "slot1.wwstate", "old local slot1");
        assert(set_state_sync(1));
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit);
        const fs::path cstates = scloud / "states";
        write(cstates / "slot1.wwstate", "new cloud slot1");
        fs::last_write_time(cstates / "slot1.wwstate", fs::last_write_time(local_states / "slot1.wwstate") + std::chrono::minutes(2));
        assert(set_state_sync(0));
        const fs::path state_backups = sr / "data/state-backups";
        write(state_backups, "not a folder");  // blocks the backup
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit);
        assert(read(local_states / "slot1.wwstate") == "old local slot1");
        assert(!read_choice(choice_file(sconfig))->state_restore_from.empty());
        assert(view().notice.find("could not be copied back") != std::string::npos);
        release();
        fs::remove(state_backups);
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit);
        assert(read(local_states / "slot1.wwstate") == "new cloud slot1");
        assert(read_choice(choice_file(sconfig))->state_restore_from.empty());
        release();
    }

    // Going back to the default save folder copies the newer synced states back too.
    {
        const fs::path sr = root / "backdefault";
        const fs::path sdef = sr / "data/save", sconfig = sr / "config", scloud = sr / "cloud";
        const fs::path local_states = sr / "local-states";
        write(sdef / "user/cking.sav", "save");
        Asked none;
        auto st = startup(sdef, sconfig, none.fn(), {});
        release();
        assert(choose(scloud.string()));
        st = startup(sdef, sconfig, none.fn(), {});
        release();
        write(local_states / "slot1.wwstate", "old local slot1");
        assert(set_state_sync(1));
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit);
        const fs::path cstates = scloud / "states";
        write(cstates / "slot1.wwstate", "new cloud slot1");
        fs::last_write_time(cstates / "slot1.wwstate", fs::last_write_time(local_states / "slot1.wwstate") + std::chrono::minutes(2));
        assert(choose(""));
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit && st.state_sync == 0 && st.states_dir.empty());
        assert(read(local_states / "slot1.wwstate") == "new cloud slot1");
        assert(!read_choice(choice_file(sconfig)));
        release();
    }

    // Widening the mode copies the newly synced kinds from local; narrowing copies them back.
    {
        const fs::path sr = root / "modechange";
        const fs::path sdef = sr / "data/save", sconfig = sr / "config", scloud = sr / "cloud";
        const fs::path local_states = sr / "local-states";
        write(sdef / "user/cking.sav", "save");
        Asked none;
        auto st = startup(sdef, sconfig, none.fn(), {});
        release();
        assert(choose(scloud.string()));
        st = startup(sdef, sconfig, none.fn(), {});
        release();
        write(local_states / "slot1.wwstate", "local slot1");
        write(local_states / "last_session.wwstate", "old local last");
        write(local_states / "autosave/autosave1.wwstate", "old local auto1");
        assert(set_state_sync(1));
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit && st.state_sync == 1);
        const fs::path cstates = scloud / "states";
        assert(!fs::exists(cstates / "last_session.wwstate"));
        write(local_states / "last_session.wwstate", "latest local last");
        write(local_states / "autosave/autosave1.wwstate", "latest local auto1");
        assert(set_state_sync(2));
        auto widened = read_choice(choice_file(sconfig));
        assert(widened && widened->state_seed == 3 && widened->state_seed_prev_mode == 1 &&
               !widened->state_seed_from.empty());
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit && st.state_sync == 2);
        assert(read(cstates / "slot1.wwstate") == "local slot1");
        assert(read(cstates / "last_session.wwstate") == "latest local last");
        assert(read(cstates / "autosave/autosave1.wwstate") == "latest local auto1");
        assert(read_choice(choice_file(sconfig))->state_seed == 0);
        release();
        // narrowing 2 -> 1 copies Last session and Auto saves back, keeps manual slots in the cloud
        write(cstates / "slot1.wwstate", "new cloud slot1");
        write(cstates / "last_session.wwstate", "new cloud last");
        write(local_states / "autosave/autosave1.wwstate", "old local auto1");
        fs::last_write_time(cstates / "slot1.wwstate", fs::last_write_time(local_states / "slot1.wwstate") + std::chrono::minutes(2));
        fs::last_write_time(cstates / "last_session.wwstate",
                            fs::last_write_time(local_states / "last_session.wwstate") + std::chrono::minutes(2));
        fs::last_write_time(cstates / "autosave/autosave1.wwstate",
                            fs::last_write_time(local_states / "autosave/autosave1.wwstate") + std::chrono::minutes(2));
        assert(set_state_sync(1));
        auto narrowed = read_choice(choice_file(sconfig));
        assert(narrowed && narrowed->state_sync == 1 && narrowed->state_restore_mode == 2 &&
               !narrowed->state_restore_from.empty());
        st = startup(sdef, sconfig, none.fn(), {}, Policy{}, std::string(), [&] { return local_states; });
        assert(!st.quit && st.state_sync == 1);
        assert(read(local_states / "slot1.wwstate") == "local slot1");  // still synced: not copied back
        assert(read(local_states / "last_session.wwstate") == "new cloud last");
        assert(read(local_states / "autosave/autosave1.wwstate") == "latest local auto1");  // cloud copy was newer
        assert(read_choice(choice_file(sconfig))->state_restore_from.empty());
        release();
    }

    // Records conflict copies without a matching state copy are backed up and cleaned up.
    {
        const fs::path dir = root / "orphan-records", backups = root / "orphan-backups";
        write(dir / "slot1.wwstate", "canonical");
        write(dir / "slot1.wwstate-PC.records", "orphan one");
        write(dir / "slot1-PC.wwstate.records", "orphan two");
        write(dir / "slot2.wwstate", "canonical two");
        write(dir / "slot2.wwstate.records", "canonical records two");
        write(dir / "slot2.wwstate 2.records", "orphan three");
        Asked silent;
        resolve_state_conflicts(dir, backups, 1, silent.fn(), {}, {});
        assert(silent.titles.empty());
        assert(read(dir / "slot1.wwstate") == "canonical");
        assert(!fs::exists(dir / "slot1.wwstate-PC.records") && !fs::exists(dir / "slot1-PC.wwstate.records"));
        assert(read(dir / "slot2.wwstate.records") == "canonical records two");
        assert(!fs::exists(dir / "slot2.wwstate 2.records"));
        assert(backups_with(backups, "cloud-conflict") == 1);
    }

    fs::remove_all(root);
    std::puts("save_folder_test: ok");
    return 0;
}
