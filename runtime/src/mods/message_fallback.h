// SPDX-License-Identifier: MPL-2.0
// A stand-in line for a message the game's text doesn't have (issue #740; message_fallback.cpp).
//
// The game looks up every message it shows by its label in the 2D language pack (hdMsgResMgr getMessage, USA
// 025F50E8). A numeric label (an item's "You got ..." message 00101 + item number, a talk's message number) that
// no message set has leaves the lookup empty, and the event that waits for the message never ends: in #740 a
// randomized game's dungeon-item chest closed its message box at once and Link stayed in his get pose, the item
// never given, because a text mod's pack lacked the seed's own messages. Text mods are merged per message now
// (text_merge.h), so a mod can't take a message away; this is the safety net for every other way a message can be
// missing (a broken or foreign pack, a seed made for other text).
//
// hook_025F50E8 wraps getMessage. When a numeric label is not found, the lookup is made again with a message every
// pack has (the Green Rupee's get message, 00102; then 00116, 00122), and while that stand-in is shown its text
// (MSBT text lookup, USA 0273A2E8, hook_0273A2E8) is a short generic line after the stand-in's own leading message
// codes (window and sound tags, such as the get-item fanfare). The event then goes on as with the real message: the
// box shows, closes on a press, and the item is given. Each missing label is logged once. Named labels (layout texts,
// which the game also looks up when they may not exist) are left as the game has them.
// Hooked on the USA, EU and JP builds (tools/recomp/hooks_message_fallback.txt). WWHD_MESSAGE_FALLBACK=0 turns it off
// for a run (the original game's lookup); WWHD_MESSAGE_FALLBACK_LOG=1 logs the lookups while a stand-in is shown.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace mods::message_fallback {

// the line shown for a missing message
inline constexpr char16_t kLine[] = u"(This message is missing\nfrom the game's text.)";
// the stand-in messages tried in order (their attributes give an ordinary message box)
inline constexpr const char* kStandIns[] = {"00102", "00116", "00122"};
// leading message codes kept from the stand-in's text, at most this many bytes
inline constexpr uint32_t kPrefixRoom = 64;

// a numeric label (the game's own test: the first character is a digit)
inline bool numeric(const std::string& label) { return !label.empty() && label[0] >= '0' && label[0] <= '9'; }

// Bytes of message codes (0x0E tag: 0E, group, type, size, size bytes of parameters; 0x0F end tag: 0F, group, type)
// at the start of a big-endian UTF-16 text, at most kPrefixRoom.
inline uint32_t leading_codes(const std::vector<uint8_t>& text) {
    auto unit = [&](size_t o) -> uint32_t { return o + 2 <= text.size() ? uint32_t(text[o]) << 8 | text[o + 1] : 0; };
    uint32_t n = 0;
    for (;;) {
        const uint32_t u = unit(n);
        const uint32_t len = u == 0x0E ? 8u + unit(n + 6) : u == 0x0F ? 6u : 0u;
        if (!len || n + len > kPrefixRoom || n + len > text.size()) return n;
        n += len;
    }
}

// The stand-in text: the stand-in's leading codes, then kLine, then a terminator (big-endian UTF-16 bytes)
inline std::vector<uint8_t> text(const std::vector<uint8_t>& stand_in) {
    std::vector<uint8_t> out(stand_in.begin(), stand_in.begin() + leading_codes(stand_in));
    for (const char16_t* p = kLine; *p; ++p) out.push_back(uint8_t(*p >> 8)), out.push_back(uint8_t(*p));
    out.push_back(0), out.push_back(0);
    return out;
}

}  // namespace mods::message_fallback
