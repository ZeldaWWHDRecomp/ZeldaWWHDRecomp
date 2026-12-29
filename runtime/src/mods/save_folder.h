// The save folder a player chooses (Settings > Saves > Save folder, desktop), for example inside
// OneDrive, Dropbox, iCloud Drive or Google Drive, so the cloud app keeps the save the same on all
// of their computers (issue #190).
//
// The choice is per machine: save-folder.json in the config folder, never in the synced folder.
// Without one nothing changes: the save stays in config::save_dir ("save"), and --save still wins.
// A change applies at the next start, before the game reads any save (startup()):
//   - the new folder has no save yet: the current save folder is copied there (never moved);
//   - it has one: the player picks which save to keep (both dates shown), after a backup.
// In a chosen folder, at every start:
//   - extra cking*.sav copies, the way cloud apps keep both sides of a conflict (OneDrive
//     "cking-PCNAME.sav", Dropbox "cking (conflicted copy ...).sav", iCloud "cking 2.sav"), offer
//     a choice after a backup of the whole folder;
//   - a lock file names the computer playing; another computer's recent lock gives a warning;
//   - cking.sav is read once: a file the cloud app can't provide (an online-only placeholder that
//     fails to download) stops the start with a message, so the game never makes a new, empty save;
//     the same for a chosen folder that is gone, or a save that was there at an earlier start;
//   - with no way to ask, nothing is removed and nothing is made anew;
//   - the game's save files are written to a temporary file and renamed over the old one when
//     closed (hle/fs.cpp), so the cloud app never uploads half a save. The story block (story_store.h)
//     is added after that rename, through its own temporary file, as everywhere else.
// Portable save states can also go there (opt-in): synced slots live in <chosen>/states/, with
// cloud conflict copies resolved per slot the same way, after a backup in the local state-backups
// folder. Full states, crash recovery, screenshots and settings stay in the local states folder.
// Backups go to the local save-backups folder (mods/save_backup.h), never into the synced folder.
#pragma once
#include "../platform/host.h"
#include "../randomizer_paths.h"
#include "../state_files.h"
#include "mod_json.h"
#include "save_backup.h"
#include "save_profile.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <vector>
#include <sys/stat.h>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace save_folder {
namespace fs = std::filesystem;

// ---------------------------------------------------------------- the per-machine choice
struct Choice {
    std::string folder;     // the chosen save folder; empty: the default one
    std::string copy_from;  // a change waiting for the next start: the folder the save comes from
    bool had_save = false;  // the folder had a save at a start: a missing one is asked about, never made anew
    int state_sync = 0;     // portable save states synced into <folder>/states: 0 off, 1 manual slots, 2 manual + auto
    int state_seed = 0;     // synced states to copy into <folder>/states: 0 done/off, 1 check empty, 2 copy missing, 3 copy missing (mode widened)
    std::string state_seed_from; // previous states folder to seed from (empty: the local states folder)
    int state_seed_prev_mode = 0; // mode that was synced in state_seed_from (0: none)
    std::string state_restore_from; // states folder to copy back into the local states folder at the next start
    int state_restore_mode = 0; // mode that was synced in state_restore_from
};
inline fs::path choice_file(const fs::path& config_dir) { return config_dir / "save-folder.json"; }

inline std::optional<Choice> read_choice(const fs::path& file) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) return std::nullopt;
    try {
        std::ifstream in(file, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const mods::json::Value v = mods::json::parse(text);
        Choice c;
        c.folder = v.get("folder").string();
        c.copy_from = v.get("copy_from").string();
        c.had_save = v.get("had_save").boolean;
        const double sync = v.get("state_sync").number;
        if (sync >= 1 && sync <= 2 && sync == double(int(sync))) c.state_sync = int(sync);
        const double seed = v.get("state_seed").number;
        if (seed >= 1 && seed <= 3 && seed == double(int(seed))) c.state_seed = int(seed);
        c.state_seed_from = v.get("state_seed_from").string();
        const double seed_prev = v.get("state_seed_prev_mode").number;
        if (seed_prev >= 1 && seed_prev <= 2 && seed_prev == double(int(seed_prev))) c.state_seed_prev_mode = int(seed_prev);
        c.state_restore_from = v.get("state_restore_from").string();
        const double restore = v.get("state_restore_mode").number;
        if (restore >= 1 && restore <= 2 && restore == double(int(restore))) c.state_restore_mode = int(restore);
        if (c.folder.empty() && c.copy_from.empty() && c.state_sync == 0 && c.state_seed == 0 &&
            c.state_seed_from.empty() && c.state_restore_from.empty())
            return std::nullopt;
        return c;
    } catch (const std::exception&) {
        return std::nullopt;  // a broken file: as if no folder was chosen
    }
}
// Inspect before any backup restore or cloud copy, including vanilla launches.
// Legacy seed directories are refused rather than silently abandoned/deleted.
inline bool legacy_randomizer_preflight(const fs::path& default_dir, const fs::path& config_dir,
                                        bool explicit_save, std::string& why) {
    auto inspect = [&](const fs::path& root) {
        return randomizer_paths::legacy_children(root, why) &&
               randomizer_paths::legacy_children(root / "save-backups", why, root.parent_path() / "save-backups");
    };
    if (!inspect(default_dir) || !randomizer_paths::legacy_children(default_dir.parent_path() / "save-backups", why))
        return false;
    if (explicit_save) return true;
    auto choice = [&](const fs::path& file) {
        auto c = read_choice(file);
        if (!c) return true;
        for (const auto& text : {c->folder, c->copy_from}) {
            if (text.empty()) continue;
            const fs::path path(text);
            if (!randomizer_paths::legacy_reference(path, why) || !inspect(path)) {
                why += " Saved folder choice: " + file.string();
                return false;
            }
        }
        return true;
    };
    if (!choice(choice_file(config_dir))) return false;
    std::error_code ec;
    const bool exists = fs::exists(config_dir, ec);
    auto failed = [&] {
        why = "Cannot inspect save-folder choices in " + config_dir.string() + ": " + ec.message();
        return false;
    };
    if (ec) return failed();
    if (!exists) return true;
    fs::directory_iterator it(config_dir, ec), end;
    if (ec) return failed();
    for (; it != end; it.increment(ec)) {
        if (ec) return failed();
        if (randomizer_paths::seed_name(it->path().filename().string()) && !choice(choice_file(it->path())))
            return false;
    }
    return ec ? failed() : true;
}
// Written through a temporary file; an empty choice removes the file (the default folder).
inline bool write_choice(const fs::path& file, const Choice& c) {
    std::error_code ec;
    if (c.folder.empty() && c.copy_from.empty() && c.state_sync == 0 && c.state_seed == 0 &&
        c.state_seed_from.empty() && c.state_restore_from.empty()) {
        fs::remove(file, ec);
        return !ec;
    }
    fs::create_directories(file.parent_path(), ec);
    mods::json::Value v;
    v["folder"] = c.folder;
    if (!c.copy_from.empty()) v["copy_from"] = c.copy_from;
    if (c.had_save) v["had_save"] = true;
    if (c.state_sync) v["state_sync"] = c.state_sync;
    if (c.state_seed) v["state_seed"] = c.state_seed;
    if (!c.state_seed_from.empty()) v["state_seed_from"] = c.state_seed_from;
    if (c.state_seed_prev_mode) v["state_seed_prev_mode"] = c.state_seed_prev_mode;
    if (!c.state_restore_from.empty()) v["state_restore_from"] = c.state_restore_from;
    if (c.state_restore_mode) v["state_restore_mode"] = c.state_restore_mode;
    const fs::path temp = file.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out << mods::json::dump(v) << "\n";
        out.flush();
        if (!out) return false;
    }
    return host::replace_file(temp.string(), file.string());
}

// ---------------------------------------------------------------- what a save folder holds
inline std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
inline bool digits(const std::string& s, size_t from, size_t to) {
    if (from >= to) return false;
    for (size_t i = from; i < to; i++)
        if (!std::isdigit((unsigned char)s[i])) return false;
    return true;
}
// The files the game itself writes in user/: cking.sav, cking_pic<N>_<M>.sav (the pictographs),
// cking_pic_order<N>.sav and cking_playlog.sav.
inline bool game_file(const std::string& name) {
    const std::string n = lower(name);
    if (n == "cking.sav" || n == "cking_playlog.sav") return true;
    if (n.size() < 4 || n.compare(n.size() - 4, 4, ".sav") != 0) return false;
    const size_t end = n.size() - 4;
    if (n.rfind("cking_pic_order", 0) == 0) return digits(n, 15, end);
    if (n.rfind("cking_pic", 0) == 0) {
        const size_t us = n.find('_', 9);
        return us != std::string::npos && us < end && digits(n, 9, us) && digits(n, us + 1, end);
    }
    return false;
}
// A copy of the main save the game doesn't know: "cking" + something other than "_" + ".sav".
inline bool main_save_copy(const std::string& name) {
    const std::string n = lower(name);
    return n.size() > 9 && n.rfind("cking", 0) == 0 && n[5] != '_' && n.compare(n.size() - 4, 4, ".sav") == 0 &&
           n != "cking.sav";
}
// The main save's conflict copies in <save>/user, sorted by name.
inline std::vector<std::string> conflict_copies(const fs::path& save_dir) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(save_dir / "user", ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const std::string name = entry.path().filename().string();
        if (main_save_copy(name)) out.push_back(name);
    }
    std::sort(out.begin(), out.end());
    return out;
}
// A name for another copy of the main save that isn't taken: <stem>.sav, <stem>-2.sav, ...
inline std::string free_copy_name(const fs::path& user_dir, const std::string& stem) {
    std::error_code ec;
    std::string name = stem + ".sav";
    for (int i = 2; fs::exists(user_dir / name, ec); i++) name = stem + "-" + std::to_string(i) + ".sav";
    return name;
}
inline bool has_save(const fs::path& save_dir) {
    std::error_code ec;
    return fs::is_regular_file(save_dir / "user" / "cking.sav", ec);
}

// A file's last change at the file system's full precision, to order a temporary file and its save
// (a write and the save's rename often land in the same second); the oldest time if unknown.
inline fs::file_time_type changed(const fs::path& file) {
    std::error_code ec;
    const auto t = fs::last_write_time(file, ec);
    return ec ? fs::file_time_type::min() : t;
}
// `a` was not changed before `b`: a temporary file that may hold the newest contents. The same time
// counts too (coarse file systems, cloud apps that set times), so such a file is offered, not removed.
inline bool not_older(const fs::path& a, const fs::path& b) { return !(changed(a) < changed(b)); }

// seconds since the epoch of a file's last change (0 if unknown), shown to the player
inline int64_t modified(const fs::path& file) {
#ifdef _WIN32
    struct _stat64 st;
    return _wstat64(file.wstring().c_str(), &st) == 0 ? int64_t(st.st_mtime) : 0;
#else
    struct stat st;
    return stat(file.c_str(), &st) == 0 ? int64_t(st.st_mtime) : 0;
#endif
}
inline std::string local_time(int64_t t) {
    if (t <= 0) return "unknown time";
    std::time_t tt = std::time_t(t);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &tt);
#else
    localtime_r(&tt, &tm);
#endif
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%d %H:%M", &tm);
    return text;
}
inline int64_t now() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
inline bool same_bytes(const fs::path& a, const fs::path& b) {
    std::ifstream x(a, std::ios::binary), y(b, std::ios::binary);
    if (!x || !y) return false;
    return std::string((std::istreambuf_iterator<char>(x)), std::istreambuf_iterator<char>()) ==
           std::string((std::istreambuf_iterator<char>(y)), std::istreambuf_iterator<char>());
}

// Reads the whole file once. Cloud apps download an online-only file when it is opened; when that
// fails the read fails, and the start stops instead of letting the game see no save.
enum class Readable { NoSave, Ok, Failed };
inline Readable read_check(const fs::path& file, std::string* error = nullptr) {
    std::error_code ec;
    if (!fs::exists(file, ec)) return Readable::NoSave;
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        if (error) *error = "the file can't be opened";
        return Readable::Failed;
    }
    char buffer[65536];
    while (in.read(buffer, sizeof buffer) || in.gcount() > 0)
        if (in.bad()) break;
    if (in.bad()) {
        if (error) *error = "the file can't be read";
        return Readable::Failed;
    }
    return Readable::Ok;
}

// Copies a save folder's files into another one; existing files are replaced only with `replace`.
// The states folder in a chosen cloud folder is not copied: save states stay where they are.
inline bool copy_save(const fs::path& from, const fs::path& to, bool replace, std::string& error) {
    std::error_code ec;
    fs::create_directories(to, ec);
    if (ec) return error = "can't create " + to.string() + ": " + ec.message(), false;
    auto options = fs::copy_options::recursive | (replace ? fs::copy_options::overwrite_existing : fs::copy_options::skip_existing);
    fs::directory_iterator it(from, ec), end;
    if (ec) return error = "can't copy the save to " + to.string() + ": " + ec.message(), false;
    for (; it != end; it.increment(ec)) {
        if (ec) break;
        if (lower(it->path().filename().string()) == "states") continue;
        fs::copy(it->path(), to / it->path().filename(), options, ec);
        if (ec) return error = "can't copy the save to " + to.string() + ": " + ec.message(), false;
    }
    if (ec) return error = "can't copy the save to " + to.string() + ": " + ec.message(), false;
    return true;
}

// ---------------------------------------------------------------- the lock: who is playing
struct Lock {
    std::string machine;
    int64_t time = 0;  // when it was last refreshed (seconds since the epoch)
};
inline constexpr int64_t kLockRefresh = 5 * 60;   // a running game rewrites its lock this often (the cloud app uploads it)
inline constexpr int64_t kLockStale = 15 * 60;    // an older lock is left over from a crash or a power cut
inline fs::path lock_file(const fs::path& save_dir) { return save_dir / "wwhd-playing.lock"; }

inline std::string machine_name() {
#ifdef _WIN32
    wchar_t name[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD size = MAX_COMPUTERNAME_LENGTH + 1;
    if (GetComputerNameW(name, &size)) return fs::path(std::wstring(name, size)).string();
#else
    char name[256] = {};
    if (gethostname(name, sizeof name - 1) == 0 && name[0]) return name;
#endif
    return "this computer";
}
inline std::optional<Lock> read_lock(const fs::path& file) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) return std::nullopt;
    try {
        std::ifstream in(file, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const mods::json::Value v = mods::json::parse(text);
        Lock l;
        l.machine = v.get("machine").string();
        l.time = int64_t(v.get("time").number);
        if (l.machine.empty()) return std::nullopt;
        return l;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}
inline bool write_lock(const fs::path& file, const Lock& l) {
    mods::json::Value v;
    v["machine"] = l.machine;
    v["time"] = double(l.time);
    const fs::path temp = file.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out << mods::json::dump(v) << "\n";
        out.flush();
        if (!out) return false;
    }
    return host::replace_file(temp.string(), file.string());
}
// Another computer's lock, refreshed recently: that computer is probably playing right now.
inline bool held_elsewhere(const std::optional<Lock>& l, const std::string& me, int64_t at) {
    return l && l->machine != me && at - l->time < kLockStale && l->time - at < kLockStale;
}

// ---------------------------------------------------------------- start-up
// A question for the player: returns the chosen button's index, or -1 when this host can't ask
// (each question then takes its safe answer, written in the log and in the Saves tab).
using Ask = std::function<int(const std::string& title, const std::string& text, const std::vector<std::string>& buttons)>;

// Empty for ordinary startup. A declarative profile owns only paths bearing
// its namespace and never nests inside normal save/backup roots.
struct Policy {
    std::string namespace_key;
    fs::path backups;
    std::vector<fs::path> protected_roots, actual_save_roots;
    bool windows_budget=false;
};
inline bool inside(const fs::path&,const fs::path&);
inline bool profile_location(const fs::path& path,const Policy& policy,std::string& why) {
    if(!mods::save_profile::owned_location(path,policy.namespace_key,policy.protected_roots,why))return false;
    if(!policy.namespace_key.empty()&&!policy.backups.empty()) {
        std::error_code ec;
        const auto target=fs::weakly_canonical(path,ec);
        if(ec) {why="Cannot verify the save profile folder: "+ec.message();return false;}
        const auto backups=fs::weakly_canonical(policy.backups,ec);
        if(ec) {why="Cannot verify profile backups: "+ec.message();return false;}
        if(mods::save_profile::contains_path(backups,target)||mods::save_profile::contains_path(target,backups)) {
            why="The save folder and its backup folder must be separate";return false;
        }
    }
    if(!policy.namespace_key.empty()&&policy.windows_budget&&
       !mods::save_profile::windows_budget(mods::save_profile::path_units(path),48)) {
        why="The save profile folder is too long for Windows; choose a shorter folder";return false;
    }
    return true;
}

struct State {
    Policy policy;
    std::mutex mu;
    bool active = false;     // the game uses a chosen folder (safe writes, the lock)
    fs::path folder;         // the save folder in use
    fs::path default_folder; // where the save goes without a choice
    std::string seed_namespace; // randomized saves also isolate chosen folders and backup restores
    fs::path backups;        // the local save-backups folder
    fs::path state_backups;  // the local state-backups folder (same location and namespace as backups)
    fs::path active_states_dir; // the synced states folder in use this session (empty: sync off)
    int active_state_sync = 0;  // 0 off, 1 manual slots, 2 manual + autosaved states
    fs::path config_dir;
    std::string machine;
    std::string notice;      // shown once in the Saves tab
    std::atomic<bool> stop{false};
};
inline State& state() { static State s; return s; }

// A backup before a step that replaces or removes save files. False: the step must not happen.
inline bool backup(const fs::path& folder, const fs::path& backups, const std::string& reason, std::function<void(const std::string&)> log,
                   std::string& error) {
    mods::saves::Store store(folder, backups);
    if (log) store.log = std::move(log);
    const auto result = store.create(reason);
    if (!result.ok) error = result.error;
    return result.ok;
}

// The local state-backups folder beside save-backups (or its profile/seed namespaced sibling).
inline fs::path state_backup_path(const fs::path& save_backups) {
    std::string name = save_backups.filename().string();
    const std::string prefix = "save-backups";
    name = name.rfind(prefix, 0) == 0 ? "state-backups" + name.substr(prefix.size()) : std::string("state-backups");
    return save_backups.parent_path() / name;
}

// A cloud app's copy of <base>.wwstate in the same folder: "<base>-PC.wwstate",
// "<base> (conflicted copy ...).wwstate", "<base> 2.wwstate".
inline bool state_conflict_copy(const std::string& name, const std::string& base) {
    const std::string n = lower(name), b = lower(base), ext = std::string(".") + state_files::kExtension;
    if (n.size() <= b.size() + ext.size()) return false;
    if (n.compare(0, b.size(), b) != 0) return false;
    if (n.compare(n.size() - ext.size(), ext.size(), ext) != 0) return false;
    return n[b.size()] != '.';
}
inline std::vector<std::string> state_conflict_copies(const fs::path& dir, const std::string& base) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const std::string name = entry.path().filename().string();
        if (state_conflict_copy(name, base)) out.push_back(name);
    }
    return out;
}
// The extra suffix of a state copy ("-PC", " (conflicted copy ...)", " 2"); empty for the canonical file.
inline std::string state_suffix(const std::string& state_name, const std::string& base) {
    const size_t tail = 1 + std::char_traits<char>::length(state_files::kExtension);
    if (state_name.size() <= base.size() + tail) return {};
    return state_name.substr(base.size(), state_name.size() - base.size() - tail);
}
// Records files that may hold a state's mod progress: cloud apps insert the suffix before .records
// ("slot1.wwstate-PC.records"); a copied state's own companion is "<state>.records".
inline std::vector<fs::path> state_records_candidates(const fs::path& dir, const std::string& base, const std::string& state_name) {
    const std::string suffix = state_suffix(state_name, base);
    std::vector<fs::path> out;
    out.push_back(dir / (base + "." + state_files::kExtension + suffix + state_files::kRecordsSuffix));
    out.push_back(dir / (state_name + state_files::kRecordsSuffix));
    if (out.size() == 2 && out[0] == out[1]) out.pop_back();
    return out;
}
inline fs::path state_records_for(const fs::path& dir, const std::string& base, const std::string& state_name) {
    std::error_code ec;
    for (const auto& p : state_records_candidates(dir, base, state_name))
        if (fs::is_regular_file(p, ec)) return p;
    return {};
}
// For a conflict copy of a records file ("slot1.wwstate-PC.records" or "slot1-PC.wwstate.records"),
// the state copy it belongs to ("slot1-PC.wwstate"); false for the canonical records file.
inline bool state_records_conflict_state(const std::string& name, const std::string& base, std::string& state_name) {
    const std::string n = lower(name), b = lower(base);
    const std::string state_ext = std::string(".") + state_files::kExtension;
    const std::string records_ext = state_files::kRecordsSuffix;
    if (n.size() <= b.size() + state_ext.size() + records_ext.size()) return false;
    if (n.compare(n.size() - records_ext.size(), records_ext.size(), records_ext) != 0) return false;
    if (n.size() > records_ext.size() + state_ext.size() &&
        n.compare(n.size() - records_ext.size() - state_ext.size(), state_ext.size(), state_ext) == 0) {
        std::string candidate = name.substr(0, name.size() - records_ext.size());
        if (state_conflict_copy(candidate, base)) {
            state_name = candidate;
            return true;
        }
    }
    if (n.compare(0, base.size(), b) != 0 || n.compare(base.size(), state_ext.size(), state_ext) != 0) return false;
    const size_t prefix = base.size() + state_ext.size();
    if (n.size() <= prefix + records_ext.size()) return false;
    const std::string suffix = name.substr(prefix, name.size() - prefix - records_ext.size());
    if (suffix.empty()) return false;
    std::string candidate = name.substr(0, base.size()) + suffix + state_ext;
    if (!state_conflict_copy(candidate, base)) return false;
    state_name = candidate;
    return true;
}
// Records conflict copies whose state copy does not exist (so resolving a state copy never sees them).
inline std::vector<std::string> state_orphan_records(const fs::path& dir, const std::string& base) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const std::string name = entry.path().filename().string();
        std::string state_name;
        if (!state_records_conflict_state(name, base, state_name)) continue;
        if (!fs::exists(dir / state_name, ec)) out.push_back(name);
    }
    return out;
}
// Writes `from` over `to` through a temporary file in `to`'s folder (the cloud app never sees half a file).
inline bool replace_from_copy(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    if (ec) return false;
    const fs::path temp = fs::path(to.string() + ".wwhd-choice");
    fs::copy_file(from, temp, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        fs::remove(temp, ec);
        return false;
    }
    if (!host::replace_file(temp.string(), to.string())) {
        fs::remove(temp, ec);
        return false;
    }
    return true;
}
// Whether a chosen folder's states/ already holds any state-related file. Metadata files that cloud
// folders carry on their own do not count as states.
inline bool cloud_states_present(const fs::path& root) {
    std::error_code ec;
    if (!fs::exists(root, ec)) return false;
    if (!fs::is_directory(root, ec)) return true;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        std::error_code type_ec;
        if (!it->is_regular_file(type_ec)) continue;
        const std::string name = lower(it->path().filename().string());
        if (name == ".ds_store" || name == "desktop.ini" || name == "thumbs.db" || name == "wwhd-playing.lock") continue;
        return true;
    }
    return ec ? true : false;  // if it can't be inspected, leave the folder alone
}
// Copies one local file into the chosen folder's states/ only when the target is missing: seeding
// never overwrites an existing state and never removes the local file.
inline bool seed_state_file(const fs::path& from, const fs::path& to, size_t* copied = nullptr) {
    std::error_code ec;
    if (!fs::is_regular_file(from, ec)) return true;
    if (fs::exists(to, ec)) return true;
    if (!replace_from_copy(from, to)) return false;
    if (copied) ++*copied;
    return true;
}
// Copies the portable states covered by `mode` (with their mod-progress companions) into a chosen
// folder's states/. Kinds already synced under `prev_mode` come from `cloud_from` (the previous
// states folder; missing files are not revived from a stale local copy); newly synced kinds come
// from `local_root`. Existing target files are never replaced.
inline bool seed_cloud_states(const fs::path& local_root, const fs::path& cloud_from, int prev_mode,
                              const fs::path& cloud_root, int mode, std::string& error,
                              size_t* copied_count = nullptr) {
    if (mode <= 0 || (local_root.empty() && cloud_from.empty())) return true;
    bool ok = true;
    size_t copied = 0;
    auto fail = [&](const fs::path& from, const fs::path& to) {
        if (ok) error = "couldn't copy " + from.string() + " to " + to.string();
        ok = false;
    };
    auto one = [&](const fs::path& sub, const std::string& base, bool prev_synced) {
        const fs::path& source = prev_synced ? cloud_from : local_root;
        if (source.empty()) return;
        const fs::path src_state = source / sub / state_files::state_filename(base);
        std::error_code ec;
        if (!fs::is_regular_file(src_state, ec)) return;
        const fs::path dst_state = cloud_root / sub / state_files::state_filename(base);
        if (!seed_state_file(src_state, dst_state, &copied)) {
            fail(src_state, dst_state);
            return;  // no orphan records without the state
        }
        const fs::path src_records = source / sub / state_files::records_filename(base);
        if (!fs::is_regular_file(src_records, ec)) return;
        const fs::path dst_records = cloud_root / sub / state_files::records_filename(base);
        if (!seed_state_file(src_records, dst_records, &copied)) fail(src_records, dst_records);
    };
    for (int i = 1; i <= state_files::kManualSlots; i++)
        if (state_files::sync_manual(i, mode))
            one({}, state_files::manual_base(i), state_files::sync_manual(i, prev_mode));
    if (state_files::sync_last_session(mode))
        one({}, state_files::kLastSessionBase, state_files::sync_last_session(prev_mode));
    for (int n = 1; n <= state_files::kAutoSaves; n++)
        if (state_files::sync_auto(n, mode))
            one(state_files::kAutoSubdir, state_files::auto_base(n), state_files::sync_auto(n, prev_mode));
    if (copied_count) *copied_count = copied;
    return ok;
}
// Makes the chosen state (canonical or a cloud copy) the slot's canonical file, with its mod progress.
// Both files are copied to temporary files first; the state file is replaced last, so the slot keeps
// its previous state if the records file cannot be prepared or replaced.
inline bool install_state_candidate(const fs::path& dir, const std::string& base, const std::string& state_name,
                                    std::string& why) {
    const fs::path canonical = dir / state_files::state_filename(base);
    const fs::path chosen = dir / state_name;
    const fs::path canonical_records = dir / state_files::records_filename(base);
    const fs::path chosen_records = state_records_for(dir, base, state_name);
    if (chosen == canonical) return true;

    const fs::path state_tmp = fs::path(canonical.string() + ".wwhd-choice");
    const fs::path records_tmp = fs::path(canonical_records.string() + ".wwhd-choice");
    const fs::path old_records = fs::path(canonical_records.string() + ".wwhd-choice-old");
    auto cleanup = [&] {
        std::error_code ec;
        fs::remove(state_tmp, ec);
        fs::remove(records_tmp, ec);
        fs::remove(old_records, ec);
    };
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) return why = "cannot create " + dir.string(), false;
    fs::copy_file(chosen, state_tmp, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        cleanup();
        return why = "cannot copy " + chosen.string(), false;
    }
    const bool copy_records = !chosen_records.empty() && chosen_records != canonical_records;
    if (!copy_records) {
        if (!host::replace_file(state_tmp.string(), canonical.string())) {
            cleanup();
            return why = "cannot replace " + canonical.string(), false;
        }
        if (chosen_records.empty()) {
            std::error_code rec_ec;
            fs::remove(canonical_records, rec_ec);
        }
        cleanup();
        return true;
    }
    fs::copy_file(chosen_records, records_tmp, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        cleanup();
        return why = "cannot copy " + chosen_records.string(), false;
    }
    std::error_code rec_ec;
    const fs::file_status records_status = fs::status(canonical_records, rec_ec);
    if (rec_ec && rec_ec != std::errc::no_such_file_or_directory) {
        cleanup();
        return why = "cannot inspect " + canonical_records.string(), false;
    }
    const bool had_records = !rec_ec && fs::is_regular_file(records_status);
    if (had_records) {
        fs::copy_file(canonical_records, old_records, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            cleanup();
            return why = "cannot copy " + canonical_records.string(), false;
        }
    }
    if (!host::replace_file(records_tmp.string(), canonical_records.string())) {
        cleanup();
        return why = "cannot replace " + canonical_records.string(), false;
    }
    if (!host::replace_file(state_tmp.string(), canonical.string())) {
        const bool restored = had_records ? host::replace_file(old_records.string(), canonical_records.string())
                                          : (fs::remove(canonical_records, ec), !ec);
        cleanup();
        if (!restored)
            return why = "cannot replace " + canonical.string() + " or restore " + canonical_records.string(), false;
        return why = "cannot replace " + canonical.string(), false;
    }
    cleanup();
    return true;
}
// Removes one offered cloud copy and its own records file (never the canonical pair).
inline void remove_state_candidate(const fs::path& dir, const std::string& base, const std::string& state_name) {
    if (!state_conflict_copy(state_name, base)) return;
    std::error_code ec;
    for (const auto& p : state_records_candidates(dir, base, state_name))
        if (fs::path(p.filename().string()) != fs::path(state_files::records_filename(base))) fs::remove(p, ec);
    fs::remove(dir / state_name, ec);
}
// At startup in a chosen cloud folder: ask about cloud-app copies of the synced portable states, one
// slot at a time (the same choice as cking*.sav). Only copies are handled; nothing is removed without
// the backup in state-backups first, and without an answer nothing is removed.
inline void resolve_state_conflicts(const fs::path& states_root, const fs::path& state_backups, int mode,
                                    const Ask& question, const std::function<void(const std::string&)>& say,
                                    const std::function<void(const std::string&)>& notice) {
    auto log_line = [&](const std::string& line) { if (say) say(line); };
    auto notify = [&](const std::string& line) { if (notice) notice(line); };
    struct Slot { fs::path dir; std::string base, label; };
    std::vector<Slot> slots;
    for (int i = 1; i <= state_files::kManualSlots; i++)
        if (state_files::sync_manual(i, mode))
            slots.push_back({states_root, state_files::manual_base(i), "Slot " + std::to_string(i)});
    if (state_files::sync_last_session(mode))
        slots.push_back({states_root, state_files::kLastSessionBase, "Last session"});
    for (int n = 1; n <= state_files::kAutoSaves; n++)
        if (state_files::sync_auto(n, mode))
            slots.push_back({states_root / state_files::kAutoSubdir, state_files::auto_base(n), "Auto save " + std::to_string(n)});
    bool any = false;
    for (const auto& sl : slots) {
        std::error_code ec;
        if (!fs::is_directory(sl.dir, ec)) continue;
        if (!state_conflict_copies(sl.dir, sl.base).empty() || !state_orphan_records(sl.dir, sl.base).empty()) {
            any = true;
            break;
        }
    }
    if (!any) return;
    std::string backup_error;
    if (!backup(states_root, state_backups, "cloud-conflict", say, backup_error)) {
        const std::string msg = "Your save states folder has more than one copy of a save state, but it could not be backed up (" +
                                backup_error + "), so nothing was changed.";
        log_line(msg);
        notify(msg);
        if (question) question("Wind Waker HD: two save states", msg, {"OK"});
        return;
    }
    auto remove_orphans = [&](const Slot& sl) {
        std::error_code ec;
        for (const auto& n : state_orphan_records(sl.dir, sl.base))
            if (fs::remove(sl.dir / n, ec)) log_line("removed stray conflict copy " + n + " (" + sl.label + "; kept in state-backups)");
    };
    for (const auto& sl : slots) {
        std::error_code ec;
        if (!fs::is_directory(sl.dir, ec)) continue;
        auto copies = state_conflict_copies(sl.dir, sl.base);
        const auto orphans = state_orphan_records(sl.dir, sl.base);
        if (copies.empty()) {
            if (!orphans.empty()) remove_orphans(sl);
            continue;
        }
        std::stable_sort(copies.begin(), copies.end(), [&](const std::string& a, const std::string& b) {
            return changed(sl.dir / fs::path(a)) > changed(sl.dir / fs::path(b));
        });
        const fs::path canonical = sl.dir / state_files::state_filename(sl.base);
        const std::string canonical_name = canonical.filename().string();
        std::vector<std::string> names;
        if (fs::exists(canonical, ec)) names.push_back(canonical_name);
        for (const auto& c : copies) names.push_back(c);
        if (names.size() > 4) names.resize(4);
        if (names.size() == 1) {  // only a cloud copy: it becomes the slot, without a question
            std::string why;
            if (install_state_candidate(sl.dir, sl.base, names[0], why)) {
                remove_state_candidate(sl.dir, sl.base, names[0]);
                remove_orphans(sl);
                log_line(names[0] + " became " + canonical_name + " (" + sl.label + ", the only copy)");
            } else {
                notify(sl.label + ": " + names[0] + " could not become " + canonical_name + " (" + why + "). Nothing was changed.");
            }
            continue;
        }
        std::string text = "Your save states folder has more than one copy of " + sl.label + ":\n\n";
        std::vector<std::string> buttons;
        for (const auto& n : names) {
            text += n + ": saved " + local_time(modified(sl.dir / fs::path(n))) + "\n";
            buttons.push_back("Use " + n);
        }
        text += "\nWhich one do you want to use? All of them are kept in state-backups.";
        const int pick = question ? question("Wind Waker HD: two save states", text, buttons) : -1;
        if (pick < 0 || pick >= int(names.size())) {
            if (!fs::exists(canonical, ec)) {
                std::string why;
                if (install_state_candidate(sl.dir, sl.base, names[0], why))
                    log_line("no " + canonical_name + ": playing a copy of " + names[0]);
                else
                    log_line("no " + canonical_name + ": " + names[0] + " could not be copied (" + why + ")");
            }
            notify("Your save states folder has more than one copy of " + sl.label +
                   ". Nothing was removed; you'll be asked again at the next start.");
            continue;
        }
        const std::string chosen = names[pick];
        if (chosen != canonical_name) {
            std::string why;
            if (!install_state_candidate(sl.dir, sl.base, chosen, why)) {
                const std::string msg = chosen + " could not be used (" + why + "): " + sl.label +
                                        " is in use and the other copies are still in " + sl.dir.string() +
                                        "; all copies are in state-backups.";
                log_line(msg);
                notify(msg);
                if (question) question("Wind Waker HD: two save states", msg, {"OK"});
                continue;
            }
        }
        for (const auto& n : names)
            if (n != canonical_name) remove_state_candidate(sl.dir, sl.base, n);
        remove_orphans(sl);
        const std::string msg = "Your save states folder had more than one copy of " + sl.label + "; " + chosen +
                                " is in use. All copies are in state-backups.";
        log_line(msg);
        notify(msg);
    }
}

// Copies only the given local state files (relative to local_root) into state-backups. The whole
// local states folder is not backed up: it can hold hundreds of MB of full states.
inline bool backup_local_state_files(const fs::path& local_root, const std::vector<fs::path>& files,
                                     const fs::path& state_backups,
                                     const std::function<void(const std::string&)>& log, std::string& error) {
    if (files.empty()) return true;
    std::error_code ec;
    fs::create_directories(state_backups, ec);
    if (ec) return error = "cannot create " + state_backups.string(), false;
    fs::path stage = state_backups / (".stage-" + std::to_string(now()));
    for (int n = 2; fs::exists(stage, ec); ++n)
        stage = state_backups / (".stage-" + std::to_string(now()) + "-" + std::to_string(n));
    for (const auto& rel : files) {
        const fs::path to = stage / rel;
        fs::create_directories(to.parent_path(), ec);
        if (!ec) fs::copy_file(local_root / rel, to, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            error = "couldn't stage " + rel.string();
            fs::remove_all(stage, ec);
            return false;
        }
    }
    const bool ok = backup(stage, state_backups, "cloud-conflict", log, error);
    fs::remove_all(stage, ec);
    return ok;
}

// Copies synced slots that are no longer synced (sync turned off, narrowed, or back to the default
// save folder) back into the local states folder, only when the synced copy is newer or the local
// one is missing; the local state files it replaces are backed up into state-backups first.
inline bool restore_states(const fs::path& from_root, int from_mode, const fs::path& local_root, int to_mode,
                           const fs::path& state_backups, const std::function<void(const std::string&)>& say,
                           std::string& error, size_t* copied_count = nullptr) {
    if (copied_count) *copied_count = 0;
    if (from_mode <= 0) return true;
    if (local_root.empty()) return error = "the local save states folder is unknown", false;
    std::error_code ec;
    if (!fs::is_directory(from_root, ec))
        return error = "the save states folder " + from_root.string() + " can't be found", false;
    struct Op { fs::path sub; std::string base; };
    std::vector<Op> ops;
    auto add = [&](const fs::path& sub, const std::string& base) {
        std::error_code file_ec;
        const fs::path src = from_root / sub / state_files::state_filename(base);
        if (!fs::is_regular_file(src, file_ec)) return;
        const fs::path dst = local_root / sub / state_files::state_filename(base);
        if (fs::is_regular_file(dst, file_ec) && !(changed(src) > changed(dst))) return;
        ops.push_back({sub, base});
    };
    for (int i = 1; i <= state_files::kManualSlots; i++)
        if (state_files::sync_manual(i, from_mode) && !state_files::sync_manual(i, to_mode))
            add({}, state_files::manual_base(i));
    if (state_files::sync_last_session(from_mode) && !state_files::sync_last_session(to_mode))
        add({}, state_files::kLastSessionBase);
    for (int n = 1; n <= state_files::kAutoSaves; n++)
        if (state_files::sync_auto(n, from_mode) && !state_files::sync_auto(n, to_mode))
            add(state_files::kAutoSubdir, state_files::auto_base(n));
    if (ops.empty()) return true;
    std::vector<fs::path> backup_files;
    for (const auto& op : ops) {
        std::error_code file_ec;
        for (const auto& name : {state_files::state_filename(op.base), state_files::records_filename(op.base)})
            if (fs::is_regular_file(local_root / op.sub / name, file_ec)) backup_files.push_back(op.sub / name);
    }
    std::string backup_error;
    if (!backup_local_state_files(local_root, backup_files, state_backups, say, backup_error))
        return error = "the local save states could not be backed up (" + backup_error + ")", false;
    size_t copied = 0;
    for (const auto& op : ops) {
        const fs::path src_state = from_root / op.sub / state_files::state_filename(op.base);
        const fs::path dst_state = local_root / op.sub / state_files::state_filename(op.base);
        const fs::path src_records = from_root / op.sub / state_files::records_filename(op.base);
        const fs::path dst_records = local_root / op.sub / state_files::records_filename(op.base);
        const fs::path state_tmp = fs::path(dst_state.string() + ".wwhd-choice");
        const fs::path records_tmp = fs::path(dst_records.string() + ".wwhd-choice");
        auto cleanup = [&] {
            std::error_code temp_ec;
            fs::remove(state_tmp, temp_ec);
            fs::remove(records_tmp, temp_ec);
        };
        fs::create_directories(dst_state.parent_path(), ec);
        if (ec) {
            cleanup();
            return error = "cannot create " + dst_state.parent_path().string(), false;
        }
        fs::copy_file(src_state, state_tmp, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            cleanup();
            return error = "couldn't copy " + src_state.string() + " to " + dst_state.string(), false;
        }
        const bool has_records = fs::is_regular_file(src_records, ec);
        if (has_records) {
            fs::copy_file(src_records, records_tmp, fs::copy_options::overwrite_existing, ec);
            if (ec) {
                cleanup();
                return error = "couldn't copy " + src_records.string() + " to " + dst_records.string(), false;
            }
        }
        if (has_records) {
            if (!host::replace_file(records_tmp.string(), dst_records.string())) {
                cleanup();
                return error = "couldn't replace " + dst_records.string(), false;
            }
        } else if (fs::exists(dst_records, ec)) {
            if (!fs::remove(dst_records, ec)) {
                cleanup();
                return error = "couldn't remove " + dst_records.string(), false;
            }
        }
        if (!host::replace_file(state_tmp.string(), dst_state.string())) {
            cleanup();
            return error = "couldn't replace " + dst_state.string(), false;
        }
        ++copied;
    }
    if (copied_count) *copied_count = copied;
    return true;
}

// ---------------------------------------------------------------- safe writes (hle/fs.cpp)
inline fs::path part_of(const fs::path& save) { return fs::path(save.string() + ".wwhd-part"); }
// An older temporary file set aside during play (prepare_part); startup() backs it up, then removes it.
inline fs::path older_of(const fs::path& save) { return fs::path(save.string() + ".wwhd-older"); }
// Before the game writes `save`: the temporary file it writes instead. For updates and appends it
// starts as a copy of the save. A part not older than the save is a write whose rename failed
// (commit_part): it stays, as the newest contents. An older one (a crash, or a part a cloud app
// brought from another computer) is never deleted here: it is set aside for the next start's backup.
// False: the game's open fails, and nothing is written.
inline bool prepare_part(const fs::path& save, bool keep_contents, std::string& error) {
    const fs::path part = part_of(save);
    std::error_code ec;
    const bool has_save = fs::exists(save, ec), has_part = fs::exists(part, ec);
    if (has_part && (!has_save || not_older(part, save))) return true;
    if (has_part && !host::replace_file(part.string(), older_of(save).string()))
        return error = "can't set aside the old " + part.string(), false;
    if (keep_contents && has_save && !fs::copy_file(save, part, fs::copy_options::overwrite_existing, ec))
        return error = "can't copy " + save.string() + ": " + ec.message(), false;
    return true;
}
// After the game closed it: the temporary file becomes the save. A cloud app can hold the save open
// right after a sync, and Windows refuses the rename then, so it is retried for about a second. If
// it still fails the part stays (the next write builds on it, and startup() offers it).
inline bool commit_part(const fs::path& save, int tries = 10, int wait_ms = 100) {
    for (int i = 0; i < tries; i++) {
        if (host::replace_file(part_of(save).string(), save.string())) return true;
        if (i + 1 < tries) std::this_thread::sleep_for(std::chrono::milliseconds(wait_ms));
    }
    return false;
}
inline bool ends_with(const std::string& s, const std::string& end) {
    return s.size() > end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
}
// A folder's pending writes (<file>.wwhd-part) not older than their file.
inline std::vector<std::string> pending_parts(const fs::path& user_dir) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(user_dir, ec)) {
        const std::string name = e.path().filename().string();
        if (!ends_with(name, ".wwhd-part")) continue;
        const fs::path file = user_dir / name.substr(0, name.size() - 10);
        if (!fs::exists(file, ec) || not_older(e.path(), file)) out.push_back(name);
    }
    std::sort(out.begin(), out.end());
    return out;
}
// Leftovers removed after a backup: parts older than their file, and parts set aside (.wwhd-older).
inline std::vector<std::string> stale_parts(const fs::path& user_dir) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(user_dir, ec)) {
        const std::string name = e.path().filename().string();
        if (ends_with(name, ".wwhd-older")) out.push_back(name);
        else if (ends_with(name, ".wwhd-part")) {
            const fs::path file = user_dir / name.substr(0, name.size() - 10);
            if (fs::exists(file, ec) && !not_older(e.path(), file)) out.push_back(name);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

struct Startup {
    fs::path save_dir;   // the folder the game uses
    bool quit = false;   // the player chose to quit
    fs::path states_dir; // <save folder>/states when save states sync is on (else empty)
    int state_sync = 0;  // 0 off, 1 manual slots, 2 manual + autosaved states
};

// main(), before the game reads any save. default_dir: config::save_dir without a choice.
// local_states returns the local states folder (only used to seed synced states into a chosen folder).
inline Startup startup(const fs::path& default_dir, const fs::path& config_dir, const Ask& ask, std::function<void(const std::string&)> log,
                       const Policy& policy = {}, const std::string& seed_namespace = {},
                       std::function<fs::path()> local_states = {}) {
    auto& s = state();
    std::lock_guard guard(s.mu);
    Startup out;
    const fs::path def = fs::absolute(default_dir).lexically_normal();
    out.save_dir = default_dir;
    s.default_folder = def;
    s.policy = policy;
    s.backups = policy.backups.empty() ? def.parent_path() / "save-backups" : policy.backups;
    s.seed_namespace = seed_namespace;
    if (!seed_namespace.empty() && policy.backups.empty())
        s.backups = randomizer_paths::sibling(s.backups, seed_namespace);
    s.state_backups = state_backup_path(s.backups);
    s.config_dir = config_dir;
    s.machine = machine_name();
    s.folder = def;
    s.active = false;
    s.active_states_dir.clear();
    s.active_state_sync = 0;
    s.notice.clear();
    auto say = [&](const std::string& line) { if (log) log("[save-folder] " + line); };
    auto append_notice = [&](const std::string& line) {
        if (line.empty()) return;
        if (!s.notice.empty()) s.notice += "\n";
        s.notice += line;
    };
    auto question = [&](const std::string& title, const std::string& text, const std::vector<std::string>& buttons) {
        return ask ? ask(title, text, buttons) : -1;
    };
    auto refuse_profile = [&](const std::string& why) {
        s.notice=why;say(why);question("Save profile",why,{"Quit Game"});out.quit=true;return out;
    };
    const fs::path file = choice_file(config_dir);
    if(!policy.namespace_key.empty()) {
        std::string why;
        if(!profile_location(def,policy,why))return refuse_profile(why);
        if(!profile_location(config_dir,policy,why))return refuse_profile(why);
        if(!mods::save_profile::owned_location(s.backups,policy.namespace_key,policy.protected_roots,why))
            return refuse_profile(why);
        if(!mods::save_profile::owned_location(s.state_backups,policy.namespace_key,policy.protected_roots,why))
            return refuse_profile(why);
        try {
            mods::save_profile::Paths budget;
            budget.save=def;budget.backups=s.backups;budget.preferences=config_dir;
            budget.namespace_key=policy.namespace_key;
            mods::save_profile::check_budget(budget,policy.windows_budget);
        } catch(const std::exception& e) {return refuse_profile(e.what());}
        std::error_code ec;
        const auto status=fs::symlink_status(file,ec);
        if(ec&&ec!=std::errc::no_such_file_or_directory)
            return refuse_profile("Cannot read save profile preferences: "+file.string()+": "+ec.message());
        if(status.type()!=fs::file_type::not_found) {
            if(!fs::is_regular_file(status)||fs::is_symlink(status))
                return refuse_profile("Save profile preferences must be a regular file: "+file.string());
            const auto size=fs::file_size(file,ec);
            if(ec||size>64*1024)return refuse_profile("Cannot read bounded save profile preferences: "+file.string());
            if(!read_choice(file))return refuse_profile("Save profile preferences are invalid; keep the file and correct its folder choice: "+file.string());
        }
    }
    auto choice = read_choice(file);
    if (!choice) return out;
    // An earlier session turned sync off (or narrowed it): copy the newer synced slots back to the
    // local states folder before the game reads them. Kept pending if the folder or backup fails.
    auto restore_pending_states = [&] {
        if (choice->state_restore_mode <= 0 || choice->state_restore_from.empty() || !local_states) return;
        const fs::path local = local_states();
        if (local.empty()) return;
        const fs::path from(choice->state_restore_from);
        resolve_state_conflicts(from, s.state_backups, choice->state_restore_mode, question, say, append_notice);
        std::string restore_error;
        size_t restored = 0;
        if (restore_states(from, choice->state_restore_mode, local, choice->state_sync, s.state_backups, say,
                           restore_error, &restored)) {
            choice->state_restore_from.clear();
            choice->state_restore_mode = 0;
            write_choice(file, *choice);
            if (restored) {
                say("copied " + std::to_string(restored) + " synced save state(s) back to " + local.string());
                append_notice("Copied your synced save states back to " + local.string() + " (the copies they replaced are in " +
                              s.state_backups.string() + ").");
            } else {
                say("local save states are already at least as new as " + from.string() + "; nothing copied back");
            }
        } else {
            say("copying synced save states back failed: " + restore_error);
            append_notice("Your synced save states could not be copied back to " + local.string() + " (" + restore_error +
                          "); they are kept in " + from.string() + " and the copy is tried again at the next start.");
        }
    };
    const fs::path target = choice->folder.empty() ? def : fs::absolute(fs::path(choice->folder)).lexically_normal();
    if(!policy.namespace_key.empty()) {
        std::string why;
        if(!profile_location(target,policy,why))return refuse_profile(why);
        if(!choice->copy_from.empty()&&!profile_location(fs::absolute(choice->copy_from).lexically_normal(),policy,why))
            return refuse_profile(why);
    }

    // a change made in the Saves tab: bring the save along
    if (!choice->copy_from.empty()) {
        const fs::path source = fs::absolute(fs::path(choice->copy_from)).lexically_normal();
        std::string error;
        bool ok = true;
        if (source != target && has_save(source)) {
            if (!has_save(target)) {
                ok = copy_save(source, target, false, error);
                if (ok) say("copied the save from " + source.string() + " to " + target.string());
            } else if (!same_bytes(source / "user/cking.sav", target / "user/cking.sav")) {
                const int64_t ts = modified(source / "user/cking.sav"), tt = modified(target / "user/cking.sav");
                const std::string text = "The new save folder already has a save.\n\n"
                                         "In the new folder (" + target.string() + "): saved " + local_time(tt) + "\n"
                                         "In the previous folder (" + source.string() + "): saved " + local_time(ts) + "\n\n"
                                         "Which save do you want to keep? The other one is kept in save-backups.";
                const int pick = question("Wind Waker HD: save folder", text, {"Keep the new folder's save", "Use the previous folder's save"});
                if (pick == 1) {
                    std::string backup_error;
                    if (!backup(target, s.backups, "save-folder", log, backup_error)) {
                        // nothing is replaced without a backup; the question comes again at the next start
                        s.notice = "The save in " + target.string() + " was not replaced: it could not be backed up first (" + backup_error +
                                   "). Both saves are unchanged.";
                        say(s.notice);
                        question("Wind Waker HD: save folder", s.notice, {"OK"});
                        out.save_dir = target;
                        s.folder = target;
                        s.active = target != def;
                        return out;
                    }
                    ok = copy_save(source, target, true, error);
                    if (ok) say("replaced the save in " + target.string() + " with the one from " + source.string());
                } else {
                    say("kept the save already in " + target.string());
                }
            }
        }
        if (!ok) {
            // the previous folder stays in use; the change waits for the next start
            say(error);
            s.notice = "The save folder change didn't work: " + error + ". The previous save folder is still in use.";
            question("Wind Waker HD: save folder", s.notice, {"OK"});
            out.save_dir = source;
            s.folder = source;
            s.active = source != def;
            return out;
        }
        choice->copy_from.clear();
        write_choice(file, *choice);
        std::error_code ec;
        fs::create_directories(target / "user", ec);  // only now, when the player just chose it
    }
    out.save_dir = target;
    s.folder = target;
    if (target == def) {  // the default folder: state sync and seeding are inactive here
        restore_pending_states();
        if (choice->state_sync || choice->state_seed || !choice->state_seed_from.empty()) {
            choice->state_sync = 0;
            choice->state_seed = 0;
            choice->state_seed_from.clear();
            choice->state_seed_prev_mode = 0;
            write_choice(file, *choice);
        }
        return out;
    }
    s.active = true;
    std::error_code ec;
    const fs::path user = target / "user";

    // a chosen folder that is gone (a cloud app signed out, a drive unplugged, a renamed folder) is
    // never made again here: the game would start a new, empty save that a cloud app could later
    // prefer over the real one
    while (!fs::is_directory(target, ec)) {
        const std::string text = "Your save folder can't be found:\n" + target.string() +
                                 "\n\nIf it is in a cloud folder or on a removable drive, check that the cloud app is running and "
                                 "signed in, or that the drive is connected.";
        const int pick = question("Wind Waker HD: save folder", text, {"Try again", "Use the default save folder this time", "Quit"});
        if (pick == 0) continue;
        if (pick == 1) {
            say(target.string() + " is missing: using the default save folder for this session");
            s.notice = "Your save folder " + target.string() + " couldn't be found, so the default save folder is used for this session.";
            out.save_dir = def;
            s.folder = def;
            s.active = false;
            return out;
        }
        say(target.string() + " is missing: quitting");  // also when this host can't ask
        out.quit = true;
        return out;
    }
    // the same for a save that was there and is gone
    // (cking.sav, its unfinished write or a cloud copy of it all count as the save)
    while (choice->had_save && !fs::exists(user / "cking.sav", ec) && !fs::exists(part_of(user / "cking.sav"), ec) &&
           conflict_copies(target).empty()) {
        const std::string text = "Your save is missing from " + user.string() +
                                 ".\n\nIf it is in a cloud folder, the cloud app may still be downloading it, or it may have been "
                                 "moved. Starting without it begins a new game in this folder.";
        const int pick = question("Wind Waker HD: save folder", text, {"Try again", "Start without a save", "Quit"});
        if (pick == 0) continue;
        if (pick == 1) {
            say("cking.sav is missing: starting without a save");
            choice->had_save = false;
            write_choice(file, *choice);
            break;
        }
        say("cking.sav is missing: quitting");
        out.quit = true;
        return out;
    }
    fs::create_directories(user, ec);

    // a save the cloud app can't provide
    for (;;) {
        std::string error;
        if (read_check(user / "cking.sav", &error) != Readable::Failed) break;
        const std::string text = "Your save in " + target.string() + " can't be read (" + error + ").\n\n"
                                 "If it is in a cloud folder, check that the cloud app is running and signed in, "
                                 "and that the file is available on this computer.";
        const int pick = question("Wind Waker HD: save folder", text, {"Try again", "Quit"});
        if (pick != 0) {
            say("cking.sav unreadable (" + error + "): quitting");
            out.quit = true;
            return out;
        }
    }

    // both sides of a cloud conflict, writes whose rename failed (commit_part) and leftover parts
    const auto copies = conflict_copies(target);
    const auto parts = pending_parts(user);
    const auto stale = stale_parts(user);
    const bool main_part = std::find(parts.begin(), parts.end(), "cking.sav.wwhd-part") != parts.end();
    if (!copies.empty() || !parts.empty() || !stale.empty()) {
        std::string backup_error;
        if (!backup(target, s.backups, "cloud-conflict", log, backup_error)) {
            // nothing is replaced or removed without a backup
            s.notice = "Your save folder has more than one copy of your save, but it could not be backed up (" + backup_error +
                       "), so nothing was changed. cking.sav is in use; the other copies are still in " + user.string() + ".";
            say(s.notice);
            question("Wind Waker HD: two saves", s.notice, {"OK"});
        } else {
            for (const auto& p : stale)  // older than their file, and in the backup
                if (fs::remove(user / p, ec)) say("removed the leftover " + p + " (kept in save-backups)");
            // the other files' pending writes are not older than their files: they become the files
            for (const auto& p : parts) {
                if (p == "cking.sav.wwhd-part") continue;
                const std::string file = p.substr(0, p.size() - 10);
                if (host::replace_file((user / p).string(), (user / file).string())) say("finished an earlier write of " + file);
            }
            // the copies of the main save: cking.sav (if there is one), the unfinished write, then
            // the cloud copies, newest first; the buttons offer four, the rest wait for the next start
            std::vector<std::string> names;
            if (fs::exists(user / "cking.sav", ec)) names.push_back("cking.sav");
            if (main_part) names.push_back("cking.sav.wwhd-part");
            std::vector<std::string> newest = copies;
            std::stable_sort(newest.begin(), newest.end(),
                             [&](const std::string& a, const std::string& b) { return changed(user / fs::path(a)) > changed(user / fs::path(b)); });
            for (const auto& c : newest) names.push_back(c);
            if (names.size() > 4) names.resize(4);
            if (names.size() == 1 && names[0] != "cking.sav") {
                // no cking.sav: the only copy becomes it, nothing to choose
                if (host::replace_file((user / fs::path(names[0])).string(), (user / "cking.sav").string()))
                    say(names[0] + " became cking.sav (the only copy of the save)");
            } else if (names.size() > 1) {
                std::string text = "Your save folder has more than one copy of your save:\n\n";
                std::vector<std::string> buttons;
                for (const auto& n : names) {
                    const char* what = n == "cking.sav.wwhd-part" ? " (a save that could not be finished)" : "";
                    text += n + what + ": saved " + local_time(modified(user / fs::path(n))) + "\n";
                    buttons.push_back("Use " + n);
                }
                text += "\nWhich one do you want to play with? All of them are kept in save-backups.";
                const int pick = question("Wind Waker HD: two saves", text, buttons);
                if (pick < 0 || pick >= int(names.size())) {
                    // no way to ask: nothing is removed, cking.sav (or the newest copy) is played and
                    // the choice comes again at the next start. The unfinished write becomes a copy
                    // of its own, since the game's next save would otherwise write into it.
                    if (names[0] == "cking.sav.wwhd-part") {
                        if (host::replace_file((user / names[0]).string(), (user / "cking.sav").string()))
                            say("no cking.sav: the unfinished write became cking.sav");
                        else
                            say("no cking.sav: the unfinished write could not become cking.sav (kept as cking.sav.wwhd-part)");
                    } else {
                        if (names[0] != "cking.sav") {
                            fs::copy_file(user / fs::path(names[0]), user / "cking.sav", ec);
                            say("no cking.sav: playing a copy of " + names[0]);
                        }
                        if (main_part) {
                            const std::string copy = free_copy_name(user, "cking-unfinished");
                            if (host::replace_file((user / "cking.sav.wwhd-part").string(), (user / copy).string()))
                                say("kept the unfinished write as " + copy);
                            else  // the game's next save builds on the part; the unfinished write is in the backup
                                say("the unfinished write could not be renamed to " + copy +
                                    ": it stays as cking.sav.wwhd-part, and the next save writes into it (it is in save-backups)");
                        }
                    }
                    s.notice = "Your save folder has more than one copy of your save. Nothing was removed; you'll be asked again at the next start.";
                    say(s.notice);
                } else {
                    const std::string chosen = names[size_t(pick)];
                    bool used = chosen == "cking.sav";
                    if (!used) {
                        const fs::path temp = user / "cking.sav.wwhd-choice";
                        fs::copy_file(user / fs::path(chosen), temp, fs::copy_options::overwrite_existing, ec);
                        used = !ec && host::replace_file(temp.string(), (user / "cking.sav").string());
                        if (!used) fs::remove(temp, ec);
                    }
                    if (used) {
                        for (const auto& n : names)  // the ones offered, all in the backup
                            if (n != "cking.sav") fs::remove(user / fs::path(n), ec);
                        s.notice = "Your save folder had more than one copy of your save; " + chosen + " is in use. All copies are in save-backups.";
                    } else {
                        s.notice = chosen + " could not be used, so nothing was changed: cking.sav is in use and the other copies are still in " +
                                   user.string() + ".";
                        question("Wind Waker HD: two saves", s.notice, {"OK"});
                    }
                    say(s.notice);
                }
            }
        }
    }
    if (!choice->had_save && fs::exists(user / "cking.sav", ec)) {
        choice->had_save = true;
        write_choice(file, *choice);
    }

    // another computer playing
    const auto lock = read_lock(lock_file(target));
    if (held_elsewhere(lock, s.machine, now())) {
        const std::string text = "Wind Waker HD seems to be running on " + lock->machine + " with this save folder (last seen " +
                                 local_time(lock->time) + ").\n\nPlaying on two computers at once can lose progress: "
                                 "each one overwrites the other's save. Close the game there first.";
        const int pick = question("Wind Waker HD: save folder in use", text, {"Play anyway", "Quit"});
        if (pick == 1) {
            say("in use on " + lock->machine + ": quitting");
            out.quit = true;
            return out;
        }
        say("in use on " + lock->machine + ": playing anyway");
    }
    write_lock(lock_file(target), {s.machine, now()});
    restore_pending_states();
    if (choice->state_sync > 0) {
        out.state_sync = choice->state_sync;
        out.states_dir = target / "states";
        s.active_state_sync = out.state_sync;
        s.active_states_dir = out.states_dir;
        // Copy synced portable states into a chosen folder that has none. This is a copy, never a
        // move; an existing cloud set is left alone (no mixing of two computers' states). A widened
        // mode (state_seed 3) skips the empty check so the newly synced kinds can follow.
        if (choice->state_seed == 1) {
            if (cloud_states_present(out.states_dir)) {
                choice->state_seed = 0;
                choice->state_seed_from.clear();
                choice->state_seed_prev_mode = 0;
                write_choice(file, *choice);
                say("save states already exist in " + out.states_dir.string() + "; local save states were not copied");
                append_notice("Your save folder already has save states; local save states were not copied.");
            } else {
                choice->state_seed = 2;  // persist before copying so a partial copy resumes at the next start
                if (!write_choice(file, *choice)) {
                    choice->state_seed = 1;
                    say("save state seeding could not start: save-folder.json could not be written");
                    append_notice("Save state seeding could not start; local save states stay local and the copy will be "
                                  "tried again at the next start.");
                }
            }
        } else if (choice->state_seed == 3) {
            choice->state_seed = 2;
            if (!write_choice(file, *choice)) {
                choice->state_seed = 3;
                say("save state seeding could not start: save-folder.json could not be written");
                append_notice("Save state seeding could not start; local save states stay local and the copy will be "
                              "tried again at the next start.");
            }
        }
        if (choice->state_seed == 2) {
            std::string seed_error;
            size_t copied = 0;
            const fs::path local = local_states ? local_states() : fs::path();
            const fs::path cloud_from = choice->state_seed_from.empty() ? fs::path() : fs::path(choice->state_seed_from);
            const bool seeded = seed_cloud_states(local, cloud_from, choice->state_seed_prev_mode, out.states_dir,
                                                  out.state_sync, seed_error, &copied);
            if (seeded) {
                choice->state_seed = 0;
                choice->state_seed_from.clear();
                choice->state_seed_prev_mode = 0;
                write_choice(file, *choice);
                if (copied) {
                    const std::string what = cloud_from.empty() ? "local save state" : "save state";
                    say("copied " + std::to_string(copied) + " " + what + " file(s) to " + out.states_dir.string());
                    append_notice("Copied your " + (cloud_from.empty() ? std::string("local save states") : std::string("save states")) +
                                  " to " + out.states_dir.string() + " (the copies are kept).");
                }
            } else {
                say("save state seeding failed: " + seed_error);
                append_notice("Some save states could not be copied to " + out.states_dir.string() +
                              "; they stay local and the copy is tried again at the next start.");
            }
        }
        resolve_state_conflicts(out.states_dir, s.state_backups, out.state_sync, question, say, append_notice);
    }
    s.stop = false;
    std::thread([] {
        auto& st = state();
        for (int64_t waited = 0; !st.stop; waited++) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            if (waited % kLockRefresh != kLockRefresh - 1) continue;
            std::lock_guard g(st.mu);
            if (st.active && !st.stop) write_lock(lock_file(st.folder), {st.machine, now()});
        }
    }).detach();
    say("using " + target.string());
    return out;
}

// The game ends: the lock goes (only ours).
inline void release() {
    auto& s = state();
    s.stop = true;
    std::lock_guard guard(s.mu);
    if (!s.active) return;
    const auto lock = read_lock(lock_file(s.folder));
    std::error_code ec;
    if (lock && lock->machine == s.machine) fs::remove(lock_file(s.folder), ec);
}

// hle/fs.cpp: write save files through a temporary file in a chosen folder
inline bool safe_writes() { return state().active; }
inline void write_not_finished(const fs::path& save) {
    auto& s = state();
    std::lock_guard guard(s.mu);
    s.notice = "Your last save could not be finished in " + save.parent_path().string() +
               " (another program, such as the cloud app, had it open). It is kept next to it and offered at the next start.";
}

inline void write_failed(const fs::path& save) {
    auto& s = state();
    std::lock_guard guard(s.mu);
    s.notice = "Your last save could not be written to " + save.parent_path().string() +
               " (the disk may be full). The previous save is unchanged; free some space and save again.";
}

// ---------------------------------------------------------------- the Saves tab
struct View {
    std::string folder;      // in use now
    std::string chosen;      // for the next start (empty: the default folder)
    bool pending = false;    // a change waits for the next start
    bool custom = false;     // a chosen folder is in use
    int state_sync = 0;      // for the next start: 0 off, 1 manual slots, 2 manual + autosaved states
    std::string notice;
};
inline View view() {
    auto& s = state();
    std::lock_guard guard(s.mu);
    View v;
    v.folder = s.folder.empty() ? std::string("the folder given on the command line") : s.folder.string();
    v.custom = s.active;
    v.notice = s.notice;
    if (!s.config_dir.empty())
        if (auto c = read_choice(choice_file(s.config_dir))) {
            v.chosen = c->folder;
            v.pending = !c->copy_from.empty();
            v.state_sync = c->state_sync;
        }
    return v;
}
// `a` is `b` or a folder inside it, after following symbolic links (case-insensitive on Windows and
// macOS, whose usual file systems ignore case)
inline bool inside(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    fs::path x = fs::weakly_canonical(a, ec);
    if (ec) x = a;
    fs::path y = fs::weakly_canonical(b, ec);
    if (ec) y = b;
#if defined(_WIN32) || defined(__APPLE__)
    x = fs::path(lower(x.lexically_normal().string()));
    y = fs::path(lower(y.lexically_normal().string()));
#else
    x = x.lexically_normal();
    y = y.lexically_normal();
#endif
    const fs::path rel = x.lexically_relative(y);
    return !rel.empty() && *rel.begin() != "..";
}
// the same folder, through another case (Windows, macOS) or a symbolic link. inside() ignores case on
// Windows and macOS, so on a case-sensitive volume there (rare, e.g. a case-sensitive APFS volume) two
// folders whose names differ only in case count as the same one: choosing the other is treated as no
// change, and a folder inside it is refused as nested.
inline bool same_folder(const fs::path& a, const fs::path& b) { return inside(a, b) && inside(b, a); }
// Setup, the launchers and the shortcuts start the game with --save <install>/save: that is the
// default folder, not one the player gave, so a folder chosen in the Saves tab still applies.
inline bool install_default(const fs::path& save, const std::vector<fs::path>& installs) {
    for (const auto& install : installs)
        if (!install.empty() && same_folder(save, install / "save")) return true;
    return false;
}
// A folder that already holds other things (for example the cloud folder itself) gets the save in a
// "Wind Waker HD" folder inside it, so backups copy only the save. Empty folders and save folders
// (with a user folder) are used as they are.
inline fs::path save_folder_in(const fs::path& folder) {
    std::error_code ec;
    if (!fs::is_directory(folder, ec) || fs::is_directory(folder / "user", ec)) return folder;
    for (const auto& e : fs::directory_iterator(folder, ec)) {
        const std::string name = e.path().filename().string();
        if (name != "wwhd-playing.lock" && name != ".DS_Store" && lower(name) != "desktop.ini") return folder / "Wind Waker HD";
    }
    return folder;
}
inline fs::path profile_folder_in(const fs::path& folder,const Policy& policy) {
    if(policy.namespace_key.empty())return save_folder_in(folder);
    for(const auto& save:policy.actual_save_roots)
        if(same_folder(folder,save))return mods::save_profile::sibling(folder,policy.namespace_key);
    if(mods::save_profile::owned_basename(folder,policy.namespace_key))return folder;
    std::error_code ec;
    if(fs::is_directory(folder/"user",ec))return mods::save_profile::sibling(folder,policy.namespace_key);
    // A new/empty cloud container must keep this profile inside the selected synced root.
    return folder/("Wind Waker HD-"+policy.namespace_key);
}
// Compatibility entry for executable-based seeds; declarative mod profiles use Policy.
inline Startup startup(const fs::path& default_dir, const fs::path& config_dir,
                       const Ask& ask, std::function<void(const std::string&)> log,
                       const std::string& seed_namespace) {
    return startup(default_dir, config_dir, ask, std::move(log), Policy{}, seed_namespace);
}
// Settings > Saves: a new folder (empty: back to the default one) for the next start. A failure is
// shown as the Saves tab's notice.
inline bool choose(const std::string& folder) {
    auto& s = state();
    std::lock_guard guard(s.mu);
    if (s.config_dir.empty()) return s.notice = "The save folder can't be changed in this session (--save or a test run).", false;
    const fs::path current = s.folder.empty() ? s.default_folder : s.folder;
    fs::path picked = folder.empty() ? s.default_folder : fs::absolute(fs::path(folder)).lexically_normal();
    if (same_folder(picked, current)) picked = current;  // the same folder, spelled another way
    else if (same_folder(picked, s.default_folder)) picked = s.default_folder;
    fs::path next = folder.empty() || picked == current ? picked : profile_folder_in(picked,s.policy);
    if (!s.seed_namespace.empty() && !folder.empty() && picked != current && next != s.default_folder) {
        std::error_code ec;
        if (fs::is_directory(picked / "user", ec)) {
            // An actual vanilla save is a target, not a general synced root.
            next = randomizer_paths::sibling(picked, s.seed_namespace);
        } else {
            // Keep a newly selected synced root in the path of the saved data.
            next = picked / ("Wind Waker HD-" + s.seed_namespace);
        }
    }
    std::string profile_error;
    if(!profile_location(next,s.policy,profile_error))return s.notice=profile_error,false;
    if (next != current && (inside(next, current) || inside(current, next)))
        return s.notice = "The new save folder can't be inside the current one, or the other way round: choose a separate folder.", false;
    const bool syncing = s.active && s.active_state_sync > 0 && !s.active_states_dir.empty();
    Choice c;
    if (auto old = read_choice(choice_file(s.config_dir))) c = *old;
    c.folder = next == s.default_folder ? std::string() : next.string();
    if (next != current) {
        c.copy_from = current.string();
        c.had_save = false;
        c.state_seed = 0;
        c.state_seed_from.clear();
        c.state_seed_prev_mode = 0;
        if (next != s.default_folder && c.state_sync > 0) {
            c.state_seed = 1;
            if (syncing) {  // the newest synced states are in the previous chosen folder, not local
                c.state_seed_from = s.active_states_dir.string();
                c.state_seed_prev_mode = s.active_state_sync;
            }
        }
    } else {
        c.copy_from.clear();
    }
    if (next == s.default_folder) {
        if (syncing) {  // sync ends here: copy the synced states back to the local folder
            c.state_restore_from = s.active_states_dir.string();
            c.state_restore_mode = s.active_state_sync;
        }
        c.state_sync = 0;
        c.state_seed = 0;
        c.state_seed_from.clear();
        c.state_seed_prev_mode = 0;
    }
    if (!write_choice(choice_file(s.config_dir), c)) return s.notice = "The new save folder could not be remembered.", false;
    s.notice = next != picked ? (!s.seed_namespace.empty() ? "This seed's save goes in " : s.policy.namespace_key.empty() ? "That folder already holds other files, so your save goes in " : "This mod keeps a separate save in ") + next.string() + "." : std::string();
    return true;
}
// Settings > Saves > Save folder: sync portable save states into <save folder>/states (from the next start).
// Turning sync on (or changing the mode) asks the next start to copy local synced states into the
// chosen folder when that folder has no save states yet. Needs a non-default save folder.
inline bool set_state_sync(int mode) {
    auto& s = state();
    std::lock_guard guard(s.mu);
    if (s.config_dir.empty()) return s.notice = "Save state sync can't be changed in this session (--save or a test run).", false;
    mode = mode < 0 ? 0 : mode > 2 ? 2 : mode;
    Choice c;
    if (auto old = read_choice(choice_file(s.config_dir))) c = *old;
    if (mode > 0 && c.folder.empty())
        return s.notice = "Choose a save folder before turning on save states sync.", false;
    const bool syncing = s.active && s.active_state_sync > 0 && !s.active_states_dir.empty();
    const int active = syncing ? s.active_state_sync : 0;
    c.state_sync = mode;
    if (active > 0) {
        if (mode == active) {
            c.state_seed = 0;
            c.state_seed_from.clear();
            c.state_seed_prev_mode = 0;
            c.state_restore_from.clear();
            c.state_restore_mode = 0;
        } else if (mode == 0 || mode < active) {  // dropped kinds go back to the local folder
            c.state_seed = 0;
            c.state_seed_from.clear();
            c.state_seed_prev_mode = 0;
            c.state_restore_from = s.active_states_dir.string();
            c.state_restore_mode = active;
        } else {  // 1 -> 2: newly synced kinds copy from local; keep the synced ones in the cloud folder
            c.state_restore_from.clear();
            c.state_restore_mode = 0;
            c.state_seed = 3;
            c.state_seed_from = s.active_states_dir.string();
            c.state_seed_prev_mode = active;
        }
    } else {
        c.state_seed_from.clear();
        c.state_seed_prev_mode = 0;
        if (mode > 0) {
            c.state_restore_from.clear();
            c.state_restore_mode = 0;
            c.state_seed = 1;
        } else {
            c.state_seed = 0;
        }
    }
    if (!write_choice(choice_file(s.config_dir), c)) return s.notice = "The save state sync setting could not be remembered.", false;
    return true;
}
}  // namespace save_folder
