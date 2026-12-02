// SPDX-License-Identifier: MPL-2.0
// Removing a randomized game from inside the game (Settings > Randomizer). The same rules and the same files as setup's
// Delete... (tools/installer/randomizer_seeds.py delete): the game's folder <install>/randomizer/seeds/<id> goes (its
// changed files, its settings and its spoiler log) and then its entry in seeds.json. Its saves and save states stay, and
// so does its built game code (code-builds: setup clears old builds itself when it needs the space).
//   - never the game being played; one chosen for the next start: the game as it is becomes the choice first;
//   - the folder of that id only: an id is 16 hex digits, a link in its place (or in place of "seeds") is refused, and
//     a link inside the folder is deleted itself, never what it points to;
//   - out/code/cking.rpx goes first: a removal that stops halfway (a file another program has open, a crash) leaves a
//     game that is listed as missing its files, which can be removed again; the entry goes last.
// On Android the phone's setup keeps the same folder and list in its storage, but its own records of the chosen game and
// its builds: the Release a caller gives changes those first (AndroidGame.releaseRandomized), in place of
// code-mods-active.json.
// Setup's own files are used instead of its Python tool, so it also works where setup's release folder is gone.
#pragma once
#include "code_mods_io.h"
#include "mod_json.h"
#include "randomizer_fallback.h"

#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace randomizer_remove {
namespace fs = std::filesystem;
namespace json = mods::json;

// Setup's lock on building game code (code_mods.py BuildLock, <install>/code-build.lock): held while a game is removed,
// so a setup window can't be building that game meanwhile.
class BuildLock {
public:
    explicit BuildLock(const fs::path& install) {
        const fs::path path = install / "code-build.lock";
#ifdef _WIN32
        file_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file_ == INVALID_HANDLE_VALUE) return;
        OVERLAPPED at{};  // (the first byte, as msvcrt.locking)
        held_ = LockFileEx(file_, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &at) != 0;
#else
        file_ = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        held_ = file_ >= 0 && ::flock(file_, LOCK_EX | LOCK_NB) == 0;
#endif
    }
    ~BuildLock() {
#ifdef _WIN32
        if (file_ == INVALID_HANDLE_VALUE) return;
        OVERLAPPED at{};
        if (held_) UnlockFileEx(file_, 0, 1, 0, &at);
        CloseHandle(file_);
#else
        if (file_ >= 0) ::close(file_);  // (releases the lock)
#endif
    }
    BuildLock(const BuildLock&) = delete;
    BuildLock& operator=(const BuildLock&) = delete;
    bool held() const { return held_; }

private:
#ifdef _WIN32
    HANDLE file_ = INVALID_HANDLE_VALUE;
#else
    int file_ = -1;
#endif
    bool held_ = false;
};

inline std::string utf8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

// ---- one file or folder at a time, links never followed
enum class Kind { Missing, File, Folder, Link, FolderLink, Unreadable };

#ifdef _WIN32
// the path for Windows file calls without the MAX_PATH limit (setup.py longpath)
inline std::wstring long_path(const fs::path& p) {
    std::error_code ec;
    std::wstring s = fs::absolute(p, ec).lexically_normal().make_preferred().wstring();
    if (s.rfind(L"\\\\?\\", 0) == 0) return s;
    if (s.rfind(L"\\\\", 0) == 0) return L"\\\\?\\UNC\\" + s.substr(2);
    return L"\\\\?\\" + s;
}
inline std::string windows_reason(DWORD code) {
    if (code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION || code == ERROR_USER_MAPPED_FILE)
        return "another program has it open";
    if (code == ERROR_ACCESS_DENIED) return "Windows denies access to it (read-only, or another program has it open)";
    if (code == ERROR_DIR_NOT_EMPTY) return "the folder is not empty";
    return "Windows error " + std::to_string(code);
}
// a junction, a symbolic link or a mount point (a name that stands for another place); not a cloud drive's placeholder
inline Kind kind_of(const WIN32_FIND_DATAW& d) {
    const bool folder = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if ((d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(d.dwReserved0))
        return folder ? Kind::FolderLink : Kind::Link;
    return folder ? Kind::Folder : Kind::File;
}
inline Kind kind_of(const fs::path& p) {
    WIN32_FIND_DATAW d{};
    const HANDLE find = FindFirstFileW(long_path(p).c_str(), &d);
    if (find == INVALID_HANDLE_VALUE) {
        const DWORD code = GetLastError();
        return code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND ? Kind::Missing : Kind::Unreadable;
    }
    FindClose(find);
    return kind_of(d);
}
inline bool children(const fs::path& dir, std::vector<std::pair<fs::path, Kind>>& out, std::string& why) {
    WIN32_FIND_DATAW d{};
    const HANDLE find = FindFirstFileW((long_path(dir) + L"\\*").c_str(), &d);
    if (find == INVALID_HANDLE_VALUE) return why = windows_reason(GetLastError()), false;
    do {
        const std::wstring name = d.cFileName;
        if (name != L"." && name != L"..") out.emplace_back(dir / name, kind_of(d));
    } while (FindNextFileW(find, &d));
    const DWORD code = GetLastError();
    FindClose(find);
    return code == ERROR_NO_MORE_FILES ? true : (why = windows_reason(code), false);
}
// one file, link or empty folder; read-only ones too (Explorer and other programs set that); a virus scanner that looks
// at it gets a moment
inline bool erase(const fs::path& p, Kind kind, std::string& why) {
    const std::wstring path = long_path(p);
    const bool folder = kind == Kind::Folder || kind == Kind::FolderLink;
    for (int attempt = 0;; attempt++) {
        if (folder ? RemoveDirectoryW(path.c_str()) : DeleteFileW(path.c_str())) return true;
        const DWORD code = GetLastError();
        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) return true;
        const DWORD attributes = GetFileAttributesW(path.c_str());
        if (code == ERROR_ACCESS_DENIED && attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY))
            SetFileAttributesW(path.c_str(), attributes & ~DWORD(FILE_ATTRIBUTE_READONLY));
        if (attempt == 4) return why = windows_reason(code), false;
        Sleep(50);
    }
}
#else
inline Kind kind_of(const fs::path& p) {
    std::error_code ec;
    const auto type = fs::symlink_status(p, ec).type();
    if (type == fs::file_type::not_found) return Kind::Missing;
    if (type == fs::file_type::none) return Kind::Unreadable;
    return type == fs::file_type::symlink ? Kind::Link : type == fs::file_type::directory ? Kind::Folder : Kind::File;
}
inline bool children(const fs::path& dir, std::vector<std::pair<fs::path, Kind>>& out, std::string& why) {
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) out.emplace_back(it->path(), kind_of(it->path()));
    return ec ? (why = ec.message(), false) : true;
}
inline bool erase(const fs::path& p, Kind, std::string& why) {
    std::error_code ec;
    fs::remove(p, ec);  // (a link itself; never what it points to)
    return ec ? (why = ec.message(), false) : true;
}
#endif

struct Failures {
    size_t count = 0;
    std::string first;  // "<path>: <reason>"
    void add(const fs::path& p, const std::string& why) {
        if (!count++) first = utf8(p) + ": " + why;
    }
};
// a folder and everything in it; what can't be deleted is counted and the rest goes on. deleted: after each file
inline bool erase_tree(const fs::path& p, Kind kind, Failures& failures, const std::function<void()>& deleted) {
    std::string why;
    if (kind == Kind::Folder) {
        std::vector<std::pair<fs::path, Kind>> list;
        if (!children(p, list, why)) return failures.add(p, why), false;
        bool all = true;
        for (const auto& [child, k] : list) all = erase_tree(child, k, failures, deleted) && all;
        if (!all) return false;  // (the files that stayed say why)
    }
    if (!erase(p, kind, why)) return failures.add(p, why), false;
    if (kind != Kind::Folder && deleted) deleted();
    return true;
}

// ---- the rules
// The game the next start plays is that one (code-mods-active.json, the selection both setup and the game write).
inline bool selected(const json::Value& registry, const fs::path& install, const std::string& id, bool* hooks = nullptr) {
    const auto active = mods::code::poll_build_json(install / "code-mods-active.json");
    if (!active || active->get("state").string() != "ready") return false;
    const std::string fp = active->get("fingerprint").string();
    if (fp.empty()) return false;  // (the decomp version's: only the code-mod choice)
    if (hooks) *hooks = active->get("hooks").boolean;
    for (const auto& s : registry.get("seeds").array)
        if (s.get("id").string() == id)
            for (const auto& [kind, build] : s.get("builds").object)
                if (build.string() == fp) return true;
    return false;
}
// the same for the page's question, from the files as they are
inline bool plays_next(const fs::path& install, const std::string& id) {
    const auto registry = mods::code::poll_build_json(install / "randomizer" / "seeds.json");
    return registry && selected(*registry, install, id);
}

struct Result {
    bool removed = false;
    bool normal_next = false;  // it was the game the next start plays: the game as it is now (also when it could not be removed)
    std::string error;         // why it is still listed
};

// what has to let go of the game before its files are deleted; false and why: nothing is deleted
using Release = std::function<bool(const std::string& id, bool& normal_next, std::string& why)>;

// Removes one randomized game. playing: the id of the game that runs now ("" the game as it is). only_missing: not when
// its files are there (after all: Remove all whose files are missing).
inline Result remove(const fs::path& install, const std::string& id, const std::string& playing, bool only_missing = false,
                     const std::function<void()>& deleted = {}, const Release& release = {}) {
    Result r;
    auto refuse = [&](std::string why) { return r.error = std::move(why), r; };
    if (!randomizer_fallback::seed_id(id)) return refuse("That is not a randomized game's id.");
    if (id == playing) return refuse("It is the game you play now.");
    if (install.empty()) return refuse("The install folder is not known.");
    const BuildLock lock(install);
    if (!lock.held()) return refuse("Setup is working on the game code (or the install folder is read-only): try again when it is done.");
    const fs::path list = install / "randomizer" / "seeds.json";
    auto registry = mods::code::poll_build_json(list);
    if (!registry || registry->get("seeds").type != json::Value::Array) return refuse("The list of randomized games can't be read: " + utf8(list));
    bool listed = false;
    for (const auto& s : registry->get("seeds").array) listed = listed || s.get("id").string() == id;
    if (!listed) return refuse("It is not in the list of randomized games any more.");
    if (only_missing && randomizer_fallback::seed_files(install, id)) return refuse("Its files are there.");
    // its own folder, not a link to another place
    const fs::path seeds = install / "randomizer" / "seeds", folder = seeds / id;
    const Kind seeds_kind = kind_of(seeds);
    const Kind kind = seeds_kind == Kind::Missing ? Kind::Missing : kind_of(folder);
    for (const auto& [p, k] : {std::pair{seeds, seeds_kind}, std::pair{folder, kind}})
        if (k != Kind::Missing && k != Kind::Folder)
            return refuse(k == Kind::Unreadable ? "Its folder can't be read: " + utf8(p)
                                                : "Its folder is a link or a file, not a folder of setup's; nothing was deleted: " + utf8(p));
    // the next start's choice first: whatever happens after this, the next start plays a game that is there
    std::string why;
    bool hooks = false;
    if (release) {
        if (!release(id, r.normal_next, why)) return refuse(why);
    } else if (selected(*registry, install, id, &hooks)) {
        if (!randomizer_fallback::switch_to_normal(install, randomizer_fallback::normal_build(*registry, install, hooks), why))
            return refuse("The game as it is could not be chosen for the next start, so nothing was deleted: " + why);
        r.normal_next = true;
    }
    if (kind == Kind::Folder) {
        Failures failures;
        // its game code first (through real folders only): from here on it is a game whose files are missing
        fs::path rpx = folder;
        Kind k = kind;
        for (const char* part : {"out", "code", "cking.rpx"})
            if (k == Kind::Folder) rpx /= part, k = kind_of(rpx);
        if (k == Kind::File && !erase(rpx, k, why))
            return refuse("Nothing was deleted: " + utf8(rpx) + ": " + why);
        if (k == Kind::File && deleted) deleted();
        if (!erase_tree(folder, kind, failures, deleted))
            return refuse(std::to_string(failures.count) + (failures.count == 1 ? " file or folder" : " files or folders") +
                          " could not be deleted (" + failures.first + "). Close what uses it, then remove the game again.");
    }
    // the entry last, in the list as it is now
    for (int attempt = 0;; attempt++) {
        registry = mods::code::poll_build_json(list);
        if (registry && registry->get("seeds").type == json::Value::Array) {
            auto& entries = (*registry)["seeds"].array;
            std::erase_if(entries, [&](const json::Value& s) { return s.get("id").string() == id; });
            if (registry->get("playing").string() == id) {
                // (setup's record of the choice; the game's page switches only code-mods-active.json)
                std::string now = "vanilla";
                for (const auto& s : entries)
                    if (selected(*registry, install, s.get("id").string())) now = s.get("id").string();
                (*registry)["playing"] = now;
            }
            if (randomizer_fallback::write_atomic(list, json::dump(*registry), why)) break;
        } else why = "cannot read " + utf8(list);
        if (attempt == 4) return refuse("Its files are deleted, but the list of randomized games could not be changed (" + why + "). Remove it again.");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    r.removed = true;
    return r;
}

// ---- the work behind the page: a randomized game is hundreds of files
struct Game {
    std::string id, name;
};
struct Status {
    bool running = false, finished = false;
    std::string name;             // running: the game being removed
    size_t files = 0;             // running: files deleted so far
    std::vector<std::string> removed;  // finished: the names
    std::vector<std::string> errors;   // finished: "<name>: <why it is still listed>"
    bool normal_next = false;
};
class Worker {
public:
    ~Worker() { if (thread_.joinable()) thread_.join(); }  // (a removal that began is finished)
    bool start(const fs::path& install, std::vector<Game> games, const std::string& playing, bool only_missing = false,
               Release release = {}) {
        std::lock_guard guard(mutex_);
        if (state_.running || games.empty()) return false;
        if (thread_.joinable()) thread_.join();  // (it has ended: not running)
        state_ = Status{};
        state_.running = true, state_.name = games.front().name;
        thread_ = std::thread([this, install, games = std::move(games), playing, only_missing, release = std::move(release)] {
            for (const Game& g : games) {
                {
                    std::lock_guard lock(mutex_);
                    state_.name = g.name;
                }
                Result r;
                try {
                    r = remove(install, g.id, playing, only_missing, [this] { std::lock_guard lock(mutex_); state_.files++; }, release);
                } catch (const std::exception& e) {
                    r.error = e.what();
                }
                std::lock_guard lock(mutex_);
                fprintf(stderr, "[randomizer] remove %s: %s\n", g.id.c_str(), r.removed ? "removed (its saves stay)" : r.error.c_str());
                if (r.removed) state_.removed.push_back(g.name);
                else state_.errors.push_back(g.name + ": " + r.error);
                state_.normal_next = state_.normal_next || r.normal_next;
            }
            std::lock_guard lock(mutex_);
            state_.running = false, state_.finished = true;
        });
        return true;
    }
    Status status() {
        std::lock_guard guard(mutex_);
        return state_;
    }
    // the finished result, once
    bool take(Status& out) {
        std::lock_guard guard(mutex_);
        if (!state_.finished) return false;
        out = std::move(state_);
        state_ = Status{};
        return true;
    }

private:
    std::mutex mutex_;
    Status state_;
    std::thread thread_;
};

// what the page says after it
inline std::string message(const Status& s) {
    std::string out;
    if (s.removed.size() == 1) out = s.removed[0] + " was removed. Its saves and save states stay.";
    else if (!s.removed.empty()) out = std::to_string(s.removed.size()) + " randomized games were removed. Their saves and save states stay.";
    for (const std::string& e : s.errors) out += (out.empty() ? "" : "\n") + ("Not removed: " + e);
    if (s.normal_next) out += "\nThe next start plays the game as it is.";
    return out;
}
}  // namespace randomizer_remove
