// SPDX-License-Identifier: MPL-2.0
// The background check game's platform parts (editor/marks.h, check_marks): its command line and environment as Windows
// takes them, how the player's mod manager folder is shared with it, and its Data as hard links or copies. Pure where it
// can be (editor_scene_test runs these on every platform); the process itself is started in editor_game.cpp.
#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace editor::bg_game {

// One argument quoted as CommandLineToArgvW / the MSVC runtime read it back: in double quotes, a quote as \", the
// backslashes before a quote (and before the closing quote) doubled, other backslashes as they are.
std::string quote_argument(const std::string& arg);
// The whole command line: each argument quoted, separated by spaces.
std::string command_line(const std::vector<std::string>& args);
// CreateProcess's environment block (UTF-8 here; converted to UTF-16 when started): "NAME=value" entries sorted by
// name without regard to case (as Windows wants them), each ended by a NUL, the block by one more NUL.
std::string environment_block(const std::map<std::string, std::string>& env);

// How each entry of the player's mod manager folder reaches the background game's: its own Data (skipped here: cloned
// separately), a copy of profiles.json and of every other file, and each other folder shared: a symbolic link (macOS,
// Linux) or a directory junction (Windows: no administrator rights or developer mode needed).
enum class Share { kSkip, kCopy, kSymlink, kJunction };
struct Entry {
    std::string name;
    bool directory = false;
};
struct Planned {
    std::string name;
    Share how = Share::kSkip;
};
std::vector<Planned> plan_manager(const std::vector<Entry>& entries, bool windows);
const char* share_name(Share s);

// `from` into `to` (a folder tree; existing files are kept): hard links where the file system allows them (one volume),
// otherwise copies. `skip`: names of top-level entries left out (the marks).
struct CloneResult {
    uint64_t files = 0, linked = 0, copied = 0, bytes = 0, failed = 0;
    double ms = 0;
};
CloneResult clone_tree(const std::filesystem::path& from, const std::filesystem::path& to, bool hard_links,
                       const std::vector<std::string>& skip = {});

// A step of test_background_game's report: what, whether it went, how long, what it said.
struct Step {
    std::string what;
    bool ok = false;
    double ms = 0;
    std::string detail;
};
// The report as text: one line per step ("OK      1234 ms  start the game  pid 4242"), then a verdict once `finished`
// (before: "Still running..." unless a step failed).
std::string report_text(const std::vector<Step>& steps, bool finished = true);

}  // namespace editor::bg_game
