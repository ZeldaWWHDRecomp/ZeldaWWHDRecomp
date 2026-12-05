// SPDX-License-Identifier: MPL-2.0
// A mod line's voice: the sound a game character makes as its message box opens. Mod text boxes are silent by
// default (story_mail.cpp); a demo message or a scene's `say` may name a voice. The game has two kinds, and a voice
// is one of them:
//  - an opening sound: the message's attribute that plays a character's clip as its box opens (MSBT ATR1 byte 10;
//    Aryll's "Hoy!" is 95 on her line 3113). story_mail writes it into the carrier's entry while the line is shown;
//  - a voice tag: the inline message code at the start of a line (0E, group 4, the clip, no parameters; Ho Ho's
//    "Ho ho!" is 259). It goes in front of the line's text.
// Names for some of the game's own clips (each from the line given), or any clip a game message uses by number.
#pragma once
#include "mod_json.h"

#include <algorithm>
#include <cstdint>
#include <string>

namespace text_voice {

struct Voice {
    enum class Kind { None, Opening, Tag } kind = Kind::None;
    uint16_t value = 0;
    bool operator==(const Voice&) const = default;
};
struct Named { const char* name; Voice voice; const char* line; };
inline constexpr Named kNamed[] = {
    {"none", {}, "no voice (the default)"},
    {"aryll_hoy", {Voice::Kind::Opening, 95}, "Aryll: 'Hoy! Big Brother!"},
    {"aryll_big_brother", {Voice::Kind::Opening, 104}, "Aryll: Big Brother!"},
    {"aryll_laugh", {Voice::Kind::Opening, 107}, "Aryll: Hee hee hee!"},
    {"grandma", {Voice::Kind::Opening, 173}, "Grandma: Ohh, ...? Is that you?"},
    {"komali", {Voice::Kind::Opening, 218}, "Komali: Huh? Who are you supposed to be?"},
    {"makar", {Voice::Kind::Opening, 175}, "Makar: Swordsman... Are you the one who rescued me?"},
    {"beedle", {Voice::Kind::Opening, 122}, "Beedle: OHHHHH! A customer!"},
    {"beedle_laugh", {Voice::Kind::Tag, 125}, "Beedle: Yuk yuk yuk!"},
    {"ho_ho", {Voice::Kind::Tag, 259}, "Ho Ho: Ho ho!"},
    {"orca_yell", {Voice::Kind::Opening, 6}, "Orca: Ah! Stop! Desist! (an old man's yell)"},
};
// the clips the game's own messages use (US English message sets), the only ones a number may name
inline constexpr uint16_t kTags[] = {3, 4, 5, 6, 8, 10, 30, 36, 42, 44, 52, 59, 65, 69, 70, 84, 87, 91, 125, 126, 127, 128, 134,
    135, 140, 141, 142, 159, 160, 163, 167, 228, 240, 256, 257, 258, 259, 260, 261, 262, 263, 264, 265, 266, 267, 268, 269, 270,
    271, 272, 273, 274, 275, 276, 277};
inline bool opening_known(uint32_t v) {
    // every value from 1 to 255 but these (no game message opens with them)
    constexpr uint8_t unused[] = {16, 17, 30, 36, 40, 42, 44, 47, 52, 59, 65, 69, 70, 71, 87, 91, 126, 127, 128, 130, 131, 133,
        135, 140, 141, 142, 159, 160, 163, 167, 169, 170, 171, 179, 201, 205, 221, 225, 236, 239, 240};
    return v >= 1 && v <= 255 && std::find(std::begin(unused), std::end(unused), uint8_t(v)) == std::end(unused);
}
// "voice": a name of kNamed, {"opening": n} or {"tag": n} (a clip a game message uses)
inline bool parse(const mods::json::Value& v, Voice& out, std::string& why) {
    using mods::json::Value;
    out = {};
    if (v.type == Value::String) {
        for (const auto& n : kNamed)
            if (v.text == n.name) return out = n.voice, true;
        return why = "unknown voice \"" + v.text + "\"", false;
    }
    if (v.type == Value::Object && v.object.size() == 1) {
        const bool opening = v.object.contains("opening");
        const auto& n = v.get(opening ? "opening" : "tag");
        if ((opening || v.object.contains("tag")) && n.type == Value::Number && n.number == double(uint32_t(n.number))) {
            const uint32_t x = uint32_t(n.number);
            if (opening && opening_known(x)) return out = {Voice::Kind::Opening, uint16_t(x)}, true;
            if (!opening && std::find(std::begin(kTags), std::end(kTags), x) != std::end(kTags)) return out = {Voice::Kind::Tag, uint16_t(x)}, true;
            return why = std::string("voice ") + (opening ? "opening" : "tag") + " " + std::to_string(x) + " is not one the game's messages use", false;
        }
    }
    return why = "voice must be a name, {\"opening\": n} or {\"tag\": n}", false;
}
// the line's text with its voice tag in front (a tag voice; others leave it as it is)
inline void apply_text(const Voice& v, std::u16string& text) {
    if (v.kind == Voice::Kind::Tag) text.insert(0, std::u16string{u'\x0E', u'\x04', char16_t(v.value), u'\x00'});
}
// the opening sound a carrier's entry takes while the line is shown (0: none)
inline uint8_t opening(const Voice& v) { return v.kind == Voice::Kind::Opening ? uint8_t(v.value) : 0; }

}  // namespace text_voice
