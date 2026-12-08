// SPDX-License-Identifier: MPL-2.0
// Stand-in for the game in test_install_folder.py: the game's own start-up step (mods::code::startup) and what it found,
// as one JSON line. WWHD_PROBE_DECOMP=1: as the decomp version starts it.
#include "mods/code_mods.h"
#include "mods/code_mods_io.h"
#include "mods/mod_json.h"
#include "platform/host.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <string>

namespace hostui {
bool get(const char*, std::string&) { return false; }
void set(const char*, const std::string&) {}
void post(std::function<void()> fn) { fn(); }
}  // namespace hostui
namespace mods::packages {
bool enable_after_code_rebuild(const std::string&, std::string&) { return true; }
}  // namespace mods::packages

int main(int argc, char** argv) {
    mods::code::startup(argc, argv, std::getenv("WWHD_PROBE_DECOMP") != nullptr);
    auto env = [](const char* name) { const char* v = std::getenv(name); return std::string(v ? v : ""); };
    mods::json::Value out;
    out["exe_dir"] = host::exe_dir();
    out["install"] = env("WWHD_INSTALL_DIR");
    out["config"] = env("WWHD_GUEST_BUILD_CONFIG");
    out["app"] = env("WWHD_APP_BUNDLE");
    // Settings > Randomizer's list (overlay/randomizer_tab.cpp)
    const auto seeds = mods::code::poll_build_json(std::filesystem::path(env("WWHD_INSTALL_DIR")) / "randomizer" / "seeds.json");
    out["seeds"] = double(seeds ? seeds->get("seeds").array.size() : 0);
    std::printf("%s\n", mods::json::dump(out).c_str());
    return 0;
}
