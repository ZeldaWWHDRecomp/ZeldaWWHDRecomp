// SPDX-License-Identifier: MPL-2.0
// A randomized game whose files were deleted by hand (runtime/src/mods/randomizer_fallback.h): the selected build is
// found to be that seed's, the normal game's build (or none: the installed executable) becomes the selection, seeds.json
// plays the normal game, saves are not touched; and what a seed's build tells the player at start.
#include "mods/randomizer_fallback.h"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
namespace rf = randomizer_fallback;

namespace {
void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}
std::string read(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
const std::string kSeed = "0123456789abcdef";
const std::string kSeedBuild = std::string(64, 'a'), kNormalBuild = std::string(64, 'b');
void build(const fs::path& install, const std::string& fp, bool hooks) {
    const fs::path cache = install / "code-builds" / fp.substr(0, 16);
    write(cache / "ready.json", "{\"fingerprint\": \"" + fp + "\", \"hooks\": " + (hooks ? "true" : "false") + "}");
    write(cache / "bin" / "wwhd", "exe");
}
void select(const fs::path& install, const std::string& fp, bool hooks) {
    write(install / "code-mods-active.json", "{\"state\": \"ready\", \"hooks\": " + std::string(hooks ? "true" : "false") +
                                                 ", \"fingerprint\": \"" + fp + "\", \"exe\": \"x\"}");
}
void registry(const fs::path& install, bool vanilla_recorded = true) {
    write(install / "randomizer" / "seeds.json",
          "{\"format\": 1, \"playing\": \"" + kSeed + "\", \"seeds\": [{\"id\": \"" + kSeed +
              "\", \"hash\": \"Hash Words\", \"builds\": {\"plain\": \"" + kSeedBuild + "\"}, \"settings\": {\"values\": "
              "{\"Progress Mail\": 1}}}]" +
              (vanilla_recorded ? ", \"vanilla_builds\": {\"plain\": \"" + kNormalBuild + "\"}" : std::string()) + "}");
}
fs::path fresh(const char* name) {
    const fs::path root = fs::temp_directory_path() /
                          ("wwhd-rando-fallback-" + std::string(name) + "-" +
                           std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    return root;
}
}  // namespace

int main() {
    // the decision a seed's build makes at start
    using S = rf::SeedFiles;
    assert(rf::seed_files_state(true, true, false) == S::Ok);
    assert(rf::seed_files_state(true, false, true) == S::Ok);         // a seed installed as the whole game folder
    assert(rf::seed_files_state(false, false, false) == S::Missing);  // its folder deleted: the normal game is there
    assert(rf::seed_files_state(false, true, false) == S::Mismatch);  // another seed made in its place
    assert(rf::seed_files_state(false, false, true) == S::Mismatch);  // another output folder installed as the game

    {  // the game folder's title
        const fs::path root = fresh("title");
        write(root / "normal" / "meta" / "meta.xml", "<menu><title_id type=\"hexBinary\" length=\"8\">0005000010143500</title_id></menu>");
        write(root / "seed" / "meta" / "meta.xml", "<menu><title_id type=\"hexBinary\" length=\"8\">\n 0005000010143599 </title_id>");
        assert(!rf::randomized_game_folder(root / "normal"));
        assert(rf::randomized_game_folder(root / "seed"));
        assert(!rf::randomized_game_folder(root / "none"));
        fs::remove_all(root);
    }

    {  // the seed played, its folder deleted by hand, the normal game's build ready: that build is selected
        const fs::path install = fresh("normal-build");
        registry(install);
        build(install, kSeedBuild, false), build(install, kNormalBuild, false);
        select(install, kSeedBuild, false);
        write(install / "randomizer" / "seeds" / kSeed / "out" / "code" / "cking.rpx", "randomized");
        assert(!rf::missing_selected(install));  // its files are there: nothing to do
        fs::remove_all(install / "randomizer" / "seeds" / kSeed);
        write(install / ("save-randomizer-" + std::string(64, 'c')) / "slot", "seed save");
        write(install / "save" / "slot", "normal save");
        const auto m = rf::missing_selected(install);
        assert(m && m->seed == kSeed && m->normal_build == kNormalBuild && !m->hooks);
        std::string why;
        assert(rf::switch_to_normal(install, m->normal_build, why));
        const auto active = mods::code::poll_build_json(install / "code-mods-active.json");
        assert(active && active->get("fingerprint").string() == kNormalBuild && active->get("state").string() == "ready");
        assert(fs::equivalent(active->get("exe").string(), install / "code-builds" / kNormalBuild.substr(0, 16) / "bin" / "wwhd"));
        const auto reg = mods::code::poll_build_json(install / "randomizer" / "seeds.json");
        assert(reg && reg->get("playing").string() == "vanilla");
        // the rest of the seed list is kept as it was
        assert(reg->get("seeds").array.size() == 1 && reg->get("seeds").array[0].get("hash").string() == "Hash Words");
        assert(reg->get("seeds").array[0].get("settings").get("values").get("Progress Mail").number == 1);
        assert(reg->get("vanilla_builds").get("plain").string() == kNormalBuild);
        assert(!rf::missing_selected(install));  // the next start: the normal game, no second notice
        // saves are the player's: untouched
        assert(read(install / ("save-randomizer-" + std::string(64, 'c')) / "slot") == "seed save");
        assert(read(install / "save" / "slot") == "normal save");
        fs::remove_all(install);
    }

    {  // no normal build with that code-mod support: no build selected, the installed executable plays
        const fs::path install = fresh("installed");
        registry(install);
        build(install, kSeedBuild, true);
        build(install, kNormalBuild, false);  // (without code-mod support: not this one)
        select(install, kSeedBuild, true);
        const auto m = rf::missing_selected(install);
        assert(m && m->normal_build.empty() && m->hooks);
        std::string why;
        assert(rf::switch_to_normal(install, m->normal_build, why));
        assert(!fs::exists(install / "code-mods-active.json"));
        assert(mods::code::poll_build_json(install / "randomizer" / "seeds.json")->get("playing").string() == "vanilla");
        fs::remove_all(install);
    }

    {  // the normal game's build recorded but gone from code-builds; the registry without vanilla_builds
        const fs::path install = fresh("gone");
        registry(install);
        build(install, kSeedBuild, false);
        select(install, kSeedBuild, false);
        assert(rf::missing_selected(install)->normal_build.empty());
        registry(install, false);
        assert(rf::missing_selected(install)->normal_build.empty());
        fs::remove_all(install);
    }

    {  // builds the seed list does not know (the normal game's), no seed list, no selection: nothing
        const fs::path install = fresh("other");
        build(install, kNormalBuild, false);
        select(install, kNormalBuild, false);
        assert(!rf::missing_selected(install));
        registry(install);
        assert(!rf::missing_selected(install));
        fs::remove(install / "code-mods-active.json");
        assert(!rf::missing_selected(install));
        std::string why;
        assert(!rf::select_build(install, std::string(64, 'd'), why) && !why.empty());  // not built
        fs::remove_all(install);
    }

    std::puts("randomizer fallback: ok");
    return 0;
}
