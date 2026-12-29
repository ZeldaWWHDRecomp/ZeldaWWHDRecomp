// Mod progress in portable save states: the story records (story_mail_book.h) of the loaded Quest Log's
// story area at the moment a portable state is made, in a small file beside the state
// (`slotN.wwstate.records`). Pure code without game memory; runtime/tools/portable_mod_progress_test.cpp
// and runtime/tools/story_mail_test.cpp (with story_store) test it.
//
// What it holds: every record of the area (mod items and their bag places and buttons, quests, letters,
// charts, actor flags, the mod stages' resume place and their save groups' stage records), the save
// file's own records (its long name, Link's look) left out. The state is made after the game's putSave
// of the current stage, so a mod stage's live working record (opened chests, doors, switches, keys,
// dungeon items) is in it. Records are kept as the area keys them (16-bit hashes of the package id and
// the item/stage/group id: versions are not part of the keys) and listed under the installed package
// that owns their key (story_record_keys.h); records no installed package owns go under "other".
//
// File (UTF-8 JSON, at most kMaxFileSize):
//   {"format": 1, "state": "crc32:XXXXXXXX",
//    "mods": [{"id": "...", "version": "...", "records": [[kind, key, value], ...]}, ...],
//    "other": [[kind, key, value], ...]}
//   state: CRC-32 of the portable state's whole text, so a file left beside another state is not used.
//
// Loading (savestate.cpp, story_store::load_area): the loaded Quest Log's area becomes the state's
// records (records of packages that aren't installed included: kept, as a Quest Log keeps them), the
// save file's own records stay. The Quest Logs' saved copies and cking.sav are not touched: the game
// save writes the progress, as it does the game's own progress from a portable state.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "mods/story_record_keys.h"

namespace pmods {

inline constexpr int kFormat = 1;
inline constexpr const char* kSuffix = ".records";  // after the state's own file name
inline constexpr size_t kMaxFileSize = 64 * 1024;
inline constexpr size_t kMaxMods = 64, kMaxIdBytes = 128;

struct Record {
    uint8_t kind = 0;
    uint16_t key = 0;
    uint8_t value = 0;
    bool operator==(const Record& o) const { return kind == o.kind && key == o.key && value == o.value; }
};
struct Mod {
    std::string id, version;
    std::vector<Record> records;
};
struct Progress {
    uint32_t state_crc = 0;      // CRC-32 of the portable state's text
    std::vector<Mod> mods;       // installed packages with records, in the owners' order
    std::vector<Record> other;   // records no installed package owns
    size_t records() const;
};

// the save file's own records: not progress, never part of a state (long_name.h, link_appearance.h)
bool file_kind(uint8_t kind);

// the area (story_block::kAreaSize bytes, a story_mail::Book) as progress
Progress capture(const uint8_t* area, const std::vector<story_record_keys::Owner>& owners, uint32_t state_crc);

// the file text; read refuses anything else (format, sizes, ranges, repeated records)
std::string write(const Progress& p);
bool read(const std::string& text, Progress& out, std::string& why);

// the area a state's progress makes: its records, plus the save file's own records from `keep` (an area,
// may be null). False (and why) when they don't fit.
bool build_area(const Progress& p, const uint8_t* keep, uint8_t* area, std::string& why);

// the mods with records in `p` that are not in `installed` (package ids)
std::vector<std::string> missing(const Progress& p, const std::vector<std::string>& installed);

}  // namespace pmods
