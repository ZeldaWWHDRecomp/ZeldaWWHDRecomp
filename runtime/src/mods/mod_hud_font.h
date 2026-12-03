// SPDX-License-Identifier: MPL-2.0
// A mod's HUD text in the game's own fonts (docs/mod-sdk-v2.md "Text in the game's font"). A text element that asks for one
// (its `image` field, which texts don't use) is turned into pictures of the game's letters when its list is finished: the glyphs
// are read at run time from the fonts the running game has loaded (story_notebook_game.h GameUi), composed by the port's own
// pages' code (story_notebook_font.h); nothing of the game is stored by the port or the mod.
// A text stays in the port's font, whole, when the font isn't there yet, lacks one of its characters, or is past the limits
// below. Pure code apart from the glyph reader it is given; unit-tested in runtime/tools/mod_hud_font_test.cpp.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "guest_hud.h"
#include "story_notebook_font.h"

namespace mod_hud_font {
using guestmods::hud::Command;
namespace font = story_notebook::font;

inline constexpr uint32_t kVersion = 1;  // the setting hud.game-font.version
// wwhd_guest.h WWHD_HUD_FONT_*: numbers no image handle and no forgotten field is likely to have
inline constexpr uint32_t kMessage = 0x464F4E01, kMenu = 0x464F4E02;
inline constexpr bool known(uint32_t f) { return f == kMessage || f == kMenu; }
// per mod: the different lines of one list (text, colour and size: a line drawn nine times for an outline is two), and per font
// the pictures of lines kept for the next lists (a line is composed once)
inline constexpr unsigned kMaxLines = 16;
inline constexpr size_t kMaxLineBytes = 256, kBudget = 4u << 20, kPages = 8;
inline constexpr size_t kMaxGlyphs = 1024;  // letters kept per font for all mods: past it they are read again
inline constexpr unsigned kIdle = 900;      // lists without such a text after which a mod's composed lines are given back (30 s)
inline constexpr float kScale = 1.05f;  // a line's drawn height per text size, as on the port's own pages

// the glyphs of `cps` from the game's font slot (0 menu, 1 message) into the face; false while the font isn't loaded
using Reader = std::function<bool(int slot, const std::vector<uint32_t>& cps, font::Face& face)>;

struct Fonts {  // the glyphs read so far, for all mods
    font::Face face[2];
    uint64_t revision[2] = {0, 0};  // only ever rises: lines composed from other glyphs are composed again
    uint32_t source[2] = {0, 0};    // which font of the game the glyphs are from (GameUi::font)
    // Before the glyphs are used: the font the game has in this slot now (0: none). Another one (the game loaded its fonts again)
    // throws the old glyphs away, and so do too many of them.
    void now(int slot, uint32_t font);
    void forget();  // after a save state: the same place in memory may hold another font
    // whether the font has every character of a line (read now if need be)
    bool has(uint32_t which, const std::string& line, const Reader& read);
    // a line's width at text size 1; 0 when it would be drawn in the port's font
    float width(uint32_t which, const std::string& line, const Reader& read);
};
struct Mod {  // one mod's composed lines
    font::Atlas atlas[2];
    bool told = false;  // its limit was reached once
    unsigned idle = 0;
    // a list without such a text: after a while the composed lines go
    void rest();
};
// right-to-left letters: the game's fonts have none of the joined forms, such a line stays in the port's font
bool right_to_left(uint32_t cp);
// the list's texts that ask for a game font as pictures, the others as they are. pixels: screen pixels per unit of the list
// (0 unknown). Returns false when lines were left to the port's font because of kMaxLines or kMaxLineBytes.
bool resolve(std::vector<Command>& commands, Fonts& fonts, Mod& mod, const Reader& read, float pixels);
}  // namespace mod_hud_font
