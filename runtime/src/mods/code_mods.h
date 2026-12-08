#pragma once
#include <filesystem>
#include <string>
#include <vector>
namespace mods::code {
struct Status {
    bool requested=false, target=false, building=false, ready=false;
    unsigned done=0,total=0;
    std::string stage,error,exe;
    std::string mod; // package queued to be enabled after the rebuild ("" for none)
};
bool enabled();
const char* rebuild_duration();  // "about 5 minutes" (the phone: as long as its first setup)
// fixed_build: this executable is never replaced by a cached code-mod build (the decomp version)
void startup(int argc, char** argv, bool fixed_build = false, bool has_mod_hooks = true);
// has_mod_hooks (the decomp version): whether its game code was built with code-mod support (recomp.py --mod-hooks)
bool restart(std::string& error);
// Starts this executable again with the arguments it was started with and ends this process (the world
// editor's Restart and return). False (and why) where the game can't start itself (Android).
bool relaunch(std::string& error);
// The command line the game started with (argv; empty before startup or on Android): the editor's background check
// game (editor/marks.h) starts with the same one.
const std::vector<std::string>& launch_arguments();
// A randomized game's build whose files are gone (main.cpp): the normal game becomes the one the game starts (its
// build when it is ready, else the installed executable; randomizer_fallback.h) and starts now, ending this process.
// False (and why) where it can't (Android: the setup screen chooses).
bool play_normal_game(std::string& error);
void request(bool on, const std::string& pending_mod = {}); // confirmation is shown in the Mods page
Status status();
void begin();
void cancel();
void dismiss();
// startup(..., true): the decomp version (no code-mod builds, no randomized games)
bool fixed_build();
// The installed setup as a command (desktop): the Python and setup.py of guest-sdk.json with --data-dir; data_dir
// is set to the install folder (script: to setup.py). Raises with a message for the player when setup's tools
// are missing.
std::vector<std::string> setup_command(std::filesystem::path& data_dir, std::filesystem::path* script = nullptr);
}
