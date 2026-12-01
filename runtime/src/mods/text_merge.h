// SPDX-License-Identifier: MPL-2.0
// Text mods merged per message (issue #740). A content mod that replaces a 2D language pack
// (Common/Pack/permanent_2d_<Region><Language>.pack: the game's message files, fonts and 2D layouts) used to
// replace the whole file. A mod made from the game's own pack then also took away every message the pack the
// game would otherwise read has and the mod's lacks: a randomized game's (the seed's pack adds its own messages,
// such as 00165 "You got a Dragon Roost Cavern Small Key!"), or a later game version's. The game finds no message
// for the item, the get-item event never ends and Link stays in his get pose, the item never given (#740: a
// player model's gender-adjusted dialogue softlocked a seed's dungeon-item chests).
//
// Now the mod's pack is laid over the base pack, the one the game would read without the mod (a randomized
// game's own pack, a language source's, or the installed game's):
//   - every member of the base pack stays unless the mod changed it;
//   - a message archive (*.szs holding *.msbt) that both have is merged per message (label): the mod's messages
//     that differ from the installed game's own (`original`) win; messages the mod left as the game has them keep
//     the base's (a seed's changed line is not undone by the mod's copy of the game's line); messages only one
//     side has are kept;
//   - other members the mod changed (fonts, layouts) are the mod's;
//   - safety net: a message file of the mod that can't be read is replaced by the base's (logged), so the game
//     never loses a message the base pack has.
// The merged pack is built once on the player's machine from the player's own files and kept in a cache
// (only this code ships, never a game file). Pure parts: text_merge_test.
#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace mods::text_merge {

using Bytes = std::vector<uint8_t>;

struct Report {
    size_t from_mod = 0;      // messages the mod changed or added (they win)
    size_t from_base = 0;     // messages the mod lacks or left unchanged, taken from the base where they differ
    size_t files_merged = 0;  // message files merged per message
    size_t members_mod = 0;   // other pack members the mod changed (used whole)
    std::vector<std::string> notes;  // what was kept from the base, in words (for the log)
};

// ---- pure parts (unit-tested) ----
// One message file (MSBT): `base`'s messages with the mod's changed ones over them. `original`: the installed
// game's file (empty: every message of the mod counts as changed). False when the base or the mod can't be read
// (`out` untouched). When nothing of the base is missing from the mod or differs from it, `out` is the mod's
// file byte for byte.
bool merge_msbt(const Bytes& original, const Bytes& base, const Bytes& mod, Bytes& out, Report& report);
// A whole 2D pack (SARC of Yaz0 SARCs). Throws std::runtime_error when the mod's or the base's pack is not a SARC.
Bytes merge_pack(const Bytes& original, const Bytes& base, const Bytes& mod, Report& report);

// ---- the port ----
// Where merged packs are kept (the mod manager's storage); "" uses the system's temporary folder.
void set_cache_dir(const std::filesystem::path& dir);
// For the game's read of a language pack a content mod replaces: the path to read. `mod_pack` is the mod's file,
// `base` the file the game would read without the mod, `original` the installed game's (either may be "" or
// missing: then the mod's file as it is). Built once per session and kept in the cache; on any failure the
// mod's own file (logged).
std::string pack_for(const std::string& mod_pack, const std::string& base, const std::string& original);

}  // namespace mods::text_merge
