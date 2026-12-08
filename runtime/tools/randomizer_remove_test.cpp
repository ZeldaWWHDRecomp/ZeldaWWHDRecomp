// SPDX-License-Identifier: MPL-2.0
// Removing a randomized game from inside the game (runtime/src/mods/randomizer_remove.h), in temporary install folders:
// its folder and its entry go and nothing else (saves, states, other games, built game code); games whose files are
// missing and games never built; not the one being played; the next start's choice goes back to the game as it is;
// ids and links that lead elsewhere; a file that can't be deleted leaves a list that can be used again.
#include "mods/randomizer_remove.h"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
namespace rr = randomizer_remove;
namespace rf = randomizer_fallback;

namespace {
const std::string kA = "0123456789abcdef", kB = "fedcba9876543210", kC = "00000000000000cc";
std::string build_of(const std::string& id) { return id + std::string(48, 'a'); }
const std::string kNormal = std::string(64, 'b');

void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}
fs::path seed(const fs::path& install, const std::string& id) { return install / "randomizer" / "seeds" / id; }
void make_files(const fs::path& install, const std::string& id) {
    write(seed(install, id) / "config.yaml", "settings");
    write(seed(install, id) / "logs" / "spoiler.txt", "spoiler");
    write(seed(install, id) / "out" / "code" / "cking.rpx", "randomized");
    write(seed(install, id) / "out" / "content" / "Cafe" / "sea.szs", "changed");
    write(seed(install, id) / "out" / "meta" / "meta.xml", "meta");
}
void make_build(const fs::path& install, const std::string& fp) {
    const fs::path cache = install / "code-builds" / fp.substr(0, 16);
    write(cache / "ready.json", "{\"fingerprint\": \"" + fp + "\", \"hooks\": false}");
    write(cache / "bin" / "wwhd", "exe");
}
void choose(const fs::path& install, const std::string& fp) {
    write(install / "code-mods-active.json", "{\"state\": \"ready\", \"hooks\": false, \"fingerprint\": \"" + fp + "\", \"exe\": \"x\"}");
}
std::string entry(const std::string& id, bool built) {
    return "{\"id\": \"" + id + "\", \"hash\": \"Hash " + id.substr(0, 4) + "\", \"settings\": {\"values\": {\"Progress Mail\": 1}}" +
           (built ? ", \"builds\": {\"plain\": \"" + build_of(id) + "\"}" : "") + "}";
}
// three games: A and B built, C never built; saves and states of A beside them
fs::path fresh(const char* name, const std::string& playing = "vanilla") {
    const fs::path install = fs::temp_directory_path() / ("wwhd-rando-remove-" + std::string(name) + "-" +
                                                          std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    write(install / "randomizer" / "seeds.json",
          "{\"format\": 1, \"playing\": \"" + playing + "\", \"seeds\": [" + entry(kA, true) + ", " + entry(kB, true) + ", " +
              entry(kC, false) + "], \"vanilla_builds\": {\"plain\": \"" + kNormal + "\"}}");
    write(install / "randomizer" / "settings" / "config.yaml", "next");
    write(install / "randomizer" / "places.tsv", "places");
    for (const auto& id : {kA, kB, kC}) make_files(install, id);
    for (const auto& fp : {build_of(kA), build_of(kB), kNormal}) make_build(install, fp);
    choose(install, kNormal);
    write(install / ("save-randomizer-" + std::string(64, 'c')) / "slot", "seed save");
    write(install / "user" / "states" / ("randomizer-" + std::string(64, 'c')) / "state", "seed state");
    write(install / "save" / "slot", "normal save");
    return install;
}
mods::json::Value registry(const fs::path& install) {
    const auto v = mods::code::poll_build_json(install / "randomizer" / "seeds.json");
    assert(v);
    return *v;
}
bool listed(const fs::path& install, const std::string& id) {
    const auto v = registry(install);
    for (const auto& s : v.get("seeds").array)
        if (s.get("id").string() == id) return true;
    return false;
}
std::string chosen(const fs::path& install) {
    const auto v = mods::code::poll_build_json(install / "code-mods-active.json");
    return v ? v->get("fingerprint").string() : std::string();
}
void others_untouched(const fs::path& install, const std::string& removed) {
    for (const auto& id : {kA, kB, kC})
        if (id != removed) assert(listed(install, id) && fs::is_regular_file(seed(install, id) / "logs" / "spoiler.txt"));
    assert(fs::is_regular_file(install / ("save-randomizer-" + std::string(64, 'c')) / "slot"));
    assert(fs::is_regular_file(install / "user" / "states" / ("randomizer-" + std::string(64, 'c')) / "state"));
    assert(fs::is_regular_file(install / "save" / "slot"));
    assert(fs::is_regular_file(install / "randomizer" / "settings" / "config.yaml"));
    assert(fs::is_regular_file(install / "randomizer" / "places.tsv"));
    assert(rf::build_ready(install, build_of(kA)) && rf::build_ready(install, build_of(kB)) && rf::build_ready(install, kNormal));
    const auto v = registry(install);
    assert(v.get("format").number == 1 && v.get("vanilla_builds").get("plain").string() == kNormal);
    for (const auto& s : v.get("seeds").array) assert(s.get("settings").get("values").get("Progress Mail").number == 1);
}
// a link to a folder: a junction on Windows (no rights needed), as Explorer users make them with mklink /J
bool link_folder(const fs::path& target, const fs::path& link) {
#ifdef _WIN32
    const std::string command = "cmd /c mklink /J \"" + link.string() + "\" \"" + target.string() + "\" >NUL";
    return std::system(command.c_str()) == 0;
#else
    std::error_code ec;
    fs::create_directory_symlink(target, link, ec);
    return !ec;
#endif
}
}  // namespace

int main() {
    {  // an ordinary game, not the one chosen
        const fs::path install = fresh("normal");
        size_t files = 0;
        const auto r = rr::remove(install, kA, "", false, [&] { files++; });
        assert(r.removed && r.error.empty() && !r.normal_next && files == 5);
        assert(!listed(install, kA) && !fs::exists(seed(install, kA)));
        others_untouched(install, kA);
        assert(chosen(install) == kNormal);
        assert(!rr::remove(install, kA, "").removed);  // a second time: not in the list
        fs::remove_all(install);
    }
    {  // its files are missing (the folder gone, or only partly), and a game never built
        const fs::path install = fresh("missing");
        fs::remove_all(seed(install, kA));
        assert(rr::remove(install, kA, "", true).removed);
        others_untouched(install, kA);
        fs::remove_all(seed(install, kB) / "out");
        assert(rr::remove(install, kB, "", true).removed && !fs::exists(seed(install, kB)));
        const auto kept = rr::remove(install, kC, "", true);  // its files are there: not one of the missing ones
        assert(!kept.removed && listed(install, kC) && fs::exists(seed(install, kC) / "out" / "code" / "cking.rpx"));
        assert(rr::remove(install, kC, "").removed);  // never built
        assert(registry(install).get("seeds").array.empty() && registry(install).get("playing").string() == "vanilla");
        fs::remove_all(install / "randomizer" / "seeds");  // no folder of games at all
        write(install / "randomizer" / "seeds.json", "{\"format\": 1, \"seeds\": [" + entry(kA, false) + "]}");
        assert(rr::remove(install, kA, "").removed);
        fs::remove_all(install);
    }
    {  // not the game being played
        const fs::path install = fresh("playing", kA);
        choose(install, build_of(kA));
        const auto r = rr::remove(install, kA, kA);
        assert(!r.removed && !r.error.empty() && !r.normal_next);
        others_untouched(install, "");
        assert(chosen(install) == build_of(kA) && registry(install).get("playing").string() == kA);
        // another one can go meanwhile, and the choice stays
        assert(rr::remove(install, kB, kA).removed);
        assert(chosen(install) == build_of(kA) && registry(install).get("playing").string() == kA);
        fs::remove_all(install);
    }
    {  // the game chosen for the next start: the game as it is is chosen again
        const fs::path install = fresh("next", kA);
        choose(install, build_of(kA));
        assert(rr::plays_next(install, kA) && !rr::plays_next(install, kB));
        const auto r = rr::remove(install, kA, kB);
        assert(r.removed && r.normal_next);
        assert(chosen(install) == kNormal && registry(install).get("playing").string() == "vanilla");
        others_untouched(install, kA);
        // ... and without a build of the normal game that is ready: the installed executable (no selection)
        choose(install, build_of(kB));
        fs::remove_all(install / "code-builds" / kNormal.substr(0, 16));
        assert(rr::remove(install, kB, "").normal_next && !fs::exists(install / "code-mods-active.json"));
        fs::remove_all(install);
    }
    {  // setup's record names A, the game's page has chosen B since: B stays the choice, in both
        const fs::path install = fresh("record", kA);
        choose(install, build_of(kB));
        const auto r = rr::remove(install, kA, "");
        assert(r.removed && !r.normal_next && chosen(install) == build_of(kB) && registry(install).get("playing").string() == kB);
        fs::remove_all(install);
    }
    {  // the decomp version's choice file (no build in it) stays
        const fs::path install = fresh("decomp");
        write(install / "code-mods-active.json", "{\"state\": \"ready\", \"hooks\": true, \"game_version\": \"decomp\"}");
        const auto r = rr::remove(install, kA, "");
        assert(r.removed && !r.normal_next && mods::code::poll_build_json(install / "code-mods-active.json")->get("game_version").string() == "decomp");
        fs::remove_all(install);
    }
    {  // the phone: its records let go of the game first (Release), code-mods-active.json is not used
        const fs::path install = fresh("phone", kA);
        choose(install, build_of(kA));
        std::string asked;
        auto r = rr::remove(install, kA, "", false, {}, [&](const std::string& id, bool&, std::string& why) {
            assert(fs::exists(seed(install, id) / "out" / "code" / "cking.rpx"));  // (before anything is deleted)
            return asked = id, why = "Setup is running.", false;
        });
        assert(!r.removed && r.error == "Setup is running." && asked == kA && listed(install, kA) && rf::seed_files(install, kA));
        asked.clear();
        r = rr::remove(install, kA, kA, false, {}, [&](const std::string& id, bool&, std::string&) { return asked = id, true; });
        assert(!r.removed && asked.empty());  // the game being played: not even asked
        r = rr::remove(install, kA, "", false, {}, [&](const std::string&, bool& normal, std::string&) { return normal = true; });
        assert(r.removed && r.normal_next && !listed(install, kA) && chosen(install) == build_of(kA));
        fs::remove_all(install);
    }
    {  // ids that are no ids, also when the list names them
        const fs::path install = fresh("ids");
        write(install / "randomizer" / "keep", "keep");
        for (const std::string id : {"", "..", "../../save", "0123456789abcde", "0123456789ABCDEF", "0123456789abcdef0", "../seeds/0123456",
                                     "0123456789abcde/", "0123456789abcde\\", "0123456789abcd.."}) {
            write(install / "randomizer" / "seeds.json", "{\"format\": 1, \"seeds\": [{\"id\": " + mods::json::quote(id) + "}]}");
            const auto r = rr::remove(install, id, "");
            assert(!r.removed && !r.error.empty());
        }
        assert(fs::exists(install / "randomizer" / "keep") && fs::exists(install / "save" / "slot") && fs::exists(seed(install, kA) / "config.yaml"));
        assert(!rr::remove(install, kA, "").removed);  // a real folder the list does not name: not touched
        assert(fs::exists(seed(install, kA) / "config.yaml"));
        assert(!rr::remove({}, kA, "").removed);
        fs::remove_all(install);
    }
    {  // links: one in place of the folder is refused, one inside it goes without what it points to
        const fs::path install = fresh("links");
        const fs::path outside = install / "elsewhere";
        write(outside / "out" / "code" / "cking.rpx", "precious");
        write(outside / "code" / "cking.rpx", "precious");
        write(outside / "cking.rpx", "precious");
        auto precious = [&] {
            assert(fs::is_regular_file(outside / "out" / "code" / "cking.rpx") && fs::is_regular_file(outside / "code" / "cking.rpx") &&
                   fs::is_regular_file(outside / "cking.rpx"));
        };
        fs::remove_all(seed(install, kA));
        assert(link_folder(outside, seed(install, kA)));
        const auto r = rr::remove(install, kA, "");
        assert(!r.removed && listed(install, kA));
        precious();
        // out, or out/code, is a link to another folder with a code/cking.rpx of its own
        fs::remove_all(seed(install, kB) / "out");
        assert(link_folder(outside, seed(install, kB) / "out"));
        assert(rr::remove(install, kB, "").removed && !fs::exists(seed(install, kB)));
        precious();
        fs::remove_all(seed(install, kC) / "out" / "code");
        assert(link_folder(outside, seed(install, kC) / "out" / "code"));
        assert(rr::remove(install, kC, "").removed && !fs::exists(seed(install, kC)));
        precious();
        // the whole folder of games is a link
        std::string why;
        assert(rr::erase(seed(install, kA), rr::kind_of(seed(install, kA)), why));  // (the link)
        precious();
        fs::remove_all(install / "randomizer" / "seeds");
        write(outside / "seeds" / kA / "out" / "code" / "cking.rpx", "precious");
        assert(link_folder(outside / "seeds", install / "randomizer" / "seeds"));
        assert(!rr::remove(install, kA, "").removed && listed(install, kA));
        assert(fs::is_regular_file(outside / "seeds" / kA / "out" / "code" / "cking.rpx"));
        assert(rr::erase(install / "randomizer" / "seeds", rr::kind_of(install / "randomizer" / "seeds"), why));
        fs::remove_all(install);
    }
#ifndef _WIN32
    if (geteuid() != 0) {  // (root deletes it anyway)
        const fs::path install = fresh("locked", kA);
        choose(install, build_of(kA));
        const fs::path locked = seed(install, kA) / "out" / "content" / "Cafe";
        fs::permissions(locked, fs::perms::owner_read | fs::perms::owner_exec);
        auto r = rr::remove(install, kA, "");
        assert(!r.removed && r.error.find("sea.szs") != std::string::npos);
        // still listed, as a game whose files are missing; the next start plays a game that is there
        assert(listed(install, kA) && !rf::seed_files(install, kA) && fs::exists(locked / "sea.szs") && !fs::exists(seed(install, kA) / "logs"));
        assert(r.normal_next && chosen(install) == kNormal && !rf::missing_selected(install));
        others_untouched(install, kA);
        fs::permissions(locked, fs::perms::owner_all);
        r = rr::remove(install, kA, "", true);  // again, when nothing holds it
        assert(r.removed && !listed(install, kA) && !fs::exists(seed(install, kA)));
        // its game code can't be deleted: nothing is
        const fs::path code = seed(install, kB) / "out" / "code";
        fs::permissions(code, fs::perms::owner_read | fs::perms::owner_exec);
        r = rr::remove(install, kB, "");
        assert(!r.removed && rf::seed_files(install, kB) && fs::exists(seed(install, kB) / "logs" / "spoiler.txt") && listed(install, kB));
        fs::permissions(code, fs::perms::owner_all);
        // the list can't be written: the files are gone, the entry stays and can be removed later
        fs::permissions(install / "randomizer", fs::perms::owner_read | fs::perms::owner_exec);
        r = rr::remove(install, kB, "");
        assert(!r.removed && listed(install, kB) && !rf::seed_files(install, kB));
        fs::permissions(install / "randomizer", fs::perms::owner_all);
        assert(rr::remove(install, kB, "").removed);
        fs::remove_all(install);
    }
#else
    {  // a file another program has open; read-only files
        const fs::path install = fresh("locked", kA);
        choose(install, build_of(kA));
        const fs::path open = seed(install, kA) / "out" / "content" / "Cafe" / "sea.szs";
        HANDLE held = CreateFileW(open.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(held != INVALID_HANDLE_VALUE);
        auto r = rr::remove(install, kA, "");
        assert(!r.removed && r.error.find("sea.szs") != std::string::npos && listed(install, kA) && !rf::seed_files(install, kA));
        assert(r.normal_next && chosen(install) == kNormal);
        CloseHandle(held);
        assert(rr::remove(install, kA, "", true).removed && !fs::exists(seed(install, kA)));
        const fs::path rpx = seed(install, kB) / "out" / "code" / "cking.rpx";
        held = CreateFileW(rpx.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        r = rr::remove(install, kB, "");
        assert(!r.removed && rf::seed_files(install, kB) && fs::exists(seed(install, kB) / "logs" / "spoiler.txt"));
        CloseHandle(held);
        SetFileAttributesW(rpx.c_str(), FILE_ATTRIBUTE_READONLY);
        SetFileAttributesW((seed(install, kB) / "config.yaml").c_str(), FILE_ATTRIBUTE_READONLY);
        assert(rr::remove(install, kB, "").removed && !fs::exists(seed(install, kB)));
        fs::remove_all(install);
    }
#endif
    {  // setup is building game code; a list that can't be read
        const fs::path install = fresh("busy");
        {
            const rr::BuildLock setup(install);
            assert(setup.held() && !rr::remove(install, kA, "").removed && fs::exists(seed(install, kA) / "out"));
        }
        const std::string damaged = "{\"format\": 1, \"seeds\": [";
        write(install / "randomizer" / "seeds.json", damaged);
        assert(!rr::remove(install, kA, "").removed && fs::exists(seed(install, kA) / "out"));
        std::ifstream f(install / "randomizer" / "seeds.json");
        assert(std::string((std::istreambuf_iterator<char>(f)), {}) == damaged);
        f.close();
        fs::remove_all(install);
    }
    {  // the work in the background: several at once, one of them refused
        const fs::path install = fresh("worker");
        rr::Worker worker;
        rr::Status s;
        assert(!worker.take(s) && !worker.start(install, {}, ""));
        assert(worker.start(install, {{kA, "Game A"}, {kB, "Game B"}, {kC, "Game C"}}, kB));
        while (!worker.take(s)) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        assert(s.removed.size() == 2 && s.errors.size() == 1 && s.files == 10 && !worker.status().running && !worker.take(s));
        assert(rr::message(s) == "2 randomized games were removed. Their saves and save states stay.\nNot removed: Game B: It is the game you play now.");
        assert(!listed(install, kA) && listed(install, kB) && !listed(install, kC));
        assert(worker.start(install, {{kB, "Game B"}}, ""));
        while (!worker.take(s)) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        assert(rr::message(s) == "Game B was removed. Its saves and save states stay.");
        fs::remove_all(install);
    }
    std::puts("randomizer remove: ok");
    return 0;
}
