// SPDX-License-Identifier: MPL-2.0
// Marks: a developer playing a mod in the editor's test mode points at a spot ("the wall here has a gap") with the Mark
// shortcut (or a held touch in the GamePad picture's top right corner): a one-line note, and what the game shows there:
// stage, room, Link's place and heading, the camera's eye, target and field of view, the TV picture, the time, this
// build and the enabled mods' versions. An AI fixes what is marked: list_marks / get_mark / resolve_mark / view_mark
// (the camera back at a mark's view, for before/after pictures) and wait_marks (the MCP tool waits for new marks).
//
// Stored per mod, outside its package (never published): <manager>/Data/<mod>/editor-marks/marks.json and one PNG per
// mark (mark-<id>.png). marks.json: {"format": 1, "next": <id>, "marks": [mark, ...]}; a mark is
//   {"id", "time" (UTC, ISO 8601), "note", "stage", "room", "link": {"position", "angle"}?, "camera": {"eye", "target",
//    "fovy"}?, "picture": "mark-<id>.png" (or none), "build", "mods": [{"id", "version"}], "resolved"?: {"note", "time"}}
// Pure file handling (editor_marks_test); the commands are in commands.cpp, the capture in editor_game.cpp.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "../mods/mod_json.h"

namespace editor::marks {
using mods::json::Value;

inline constexpr const char* kFolder = "editor-marks";
inline constexpr size_t kMaxNote = 500;  // bytes of UTF-8
inline constexpr int kMaxMarks = 1000;   // per mod

// The marks of the folder `dir` (<Data>/<mod>/editor-marks): {"format", "next", "marks"}; an empty list when there is
// no file yet. False (and why) for a file that is not marks.
bool read(const std::string& dir, Value& out, std::string& why);
// Adds `mark` (its fields but id, time and picture) with its picture (PNG bytes, may be empty): the next id, the time
// `time`; `stored` is the mark as written. Creates the folder.
bool add(const std::string& dir, Value mark, const std::string& png, const std::string& time, Value& stored, std::string& why);
// Marks mark `id` resolved with `note` at `time` (again: the note is replaced).
bool resolve(const std::string& dir, int id, const std::string& note, const std::string& time, Value& stored, std::string& why);
// Sets field `key` of mark `id` (null removes it).
bool set_field(const std::string& dir, int id, const std::string& key, const Value& value, Value& stored, std::string& why);
// The mark `id` of the list (nullptr if none).
const Value* find(const Value& list, int id);
// A note as stored: one line (line breaks become spaces), trimmed, at most kMaxNote bytes at a character boundary.
std::string clean_note(const std::string& note);
// The current time, UTC, ISO 8601 ("2026-12-08T17:02:03Z").
std::string now_utc();

// Marks added in this run (any thread): a counter that grows with each add, and a wait for it to pass `seen`.
uint64_t added();
bool wait_added(uint64_t seen, int ms);

// ---- checks (check_marks): pictures as RGBA, compared and laid out side by side
struct Image {
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> rgba;  // w * h * 4
};
// `a` scaled to w x h (box average when smaller, nearest when larger)
Image scale(const Image& a, uint32_t w, uint32_t h);
// How different two pictures are, 0 (the same) .. 1: the mean absolute difference of their luminance at 160 x 90,
// after each is scaled there (so a 1280 x 720 find and a 640 x 360 check compare). Empty pictures: 1.
double diff_score(const Image& a, const Image& b);
inline constexpr double kChanged = 0.04;  // a score above this is "changed" (the water and the sky move a little)
// The parts side by side, each scaled to cell_w x cell_h with a 4 pixel gap; an empty part is a grey cell.
Image sheet(const std::vector<const Image*>& parts, uint32_t cell_w, uint32_t cell_h);
// What a check found for a mark: "open" (not resolved), else "unchanged" / "changed" by the score.
std::string check_state(bool resolved, double score);
// The summary line: "2 unchanged, 1 changed, 1 open, 1 checked in the background game, 0 on other stages (not checked)".
std::string summary(int unchanged, int changed, int open, int background, int not_checked);
// bytes as lower-case hex, and back (false: not hex of whole bytes)
std::string hex(const uint8_t* p, size_t n);
bool unhex(const std::string& s, std::vector<uint8_t>& out);

}  // namespace editor::marks
