// The player's own names for the manual save state slots 1..5 (Settings > Saves > Rename; issue #1097).
// They live in one small file of their own in the local states folder, <states>/slot_names.cfg, one
// "slotN=name" line per named slot: the state files keep their formats (older versions still read them), portable
// and full states are named alike, and a missing or damaged file only means that slots have no name.
// A name belongs to the slot: saving over the slot keeps it.
// Pure code, so state_names_test checks it without the game.
#pragma once
#include <array>
#include <cstdint>
#include <string>

#include "state_files.h"

namespace state_names {

inline constexpr const char* kFile = "slot_names.cfg";
inline constexpr int kMaxLen = 32;  // UTF-16 units, as the text prompt counts: an emoji and other rare characters take two

using Names = std::array<std::string, state_files::kManualSlots + 1>;  // [1..5]; "" none

// The character at s[at] (moves `at` past it); false for a byte that is no valid UTF-8 (skips that byte).
inline bool next_char(const std::string& s, size_t& at, uint32_t& c) {
    const auto byte = [&](size_t i) { return i < s.size() ? uint8_t(s[i]) : uint8_t(0); };
    const uint8_t b = byte(at);
    const int more = b < 0x80 ? 0 : b >= 0xC2 && b < 0xE0 ? 1 : b >= 0xE0 && b < 0xF0 ? 2 : b >= 0xF0 && b < 0xF5 ? 3 : -1;
    c = more <= 0 ? b : b & (0x3F >> more);
    bool ok = more >= 0;
    for (int i = 1; ok && i <= more; i++) {
        ok = (byte(at + size_t(i)) & 0xC0) == 0x80;
        c = c << 6 | (byte(at + size_t(i)) & 0x3F);
    }
    // overlong forms, surrogates and values past the last code point
    if (ok && ((more == 2 && c < 0x800) || (more == 3 && (c < 0x10000 || c > 0x10FFFF)) || (c >= 0xD800 && c < 0xE000))) ok = false;
    at += ok ? size_t(more) + 1 : 1;
    return ok;
}

// A name as it is kept and shown: valid UTF-8 on one line, at most kMaxLen long without splitting a character, no
// spaces (of any width) around it.
// Control characters and line breaks become spaces, invalid bytes are left out. "" removes the name.
inline std::string clean(const std::string& text) {
    std::string out;
    size_t end = 0;  // after the last character that is no space
    int count = 0;
    for (size_t at = 0; at < text.size();) {
        const size_t from = at;
        uint32_t c = 0;
        if (!next_char(text, at, c)) continue;
        const bool space = c <= 0x20 || (c >= 0x7F && c <= 0xA0) || c == 0x2028 || c == 0x2029 || c == 0x3000;
        if (space && out.empty()) continue;
        count += c >= 0x10000 ? 2 : 1;
        if (count > kMaxLen) break;
        if (c < 0x20 || (c >= 0x7F && c < 0xA0) || c == 0x2028 || c == 0x2029) out += ' ';
        else out.append(text, from, at - from);
        if (!space) end = out.size();
    }
    out.resize(end);
    return out;
}

// A name for the text prompt, which works in UTF-16
inline std::u16string utf16(const std::string& text) {
    std::u16string out;
    for (size_t at = 0; at < text.size();) {
        uint32_t c = 0;
        if (!next_char(text, at, c)) continue;
        if (c >= 0x10000) {
            out += char16_t(0xD800 + ((c - 0x10000) >> 10));
            out += char16_t(0xDC00 + ((c - 0x10000) & 0x3FF));
        } else {
            out += char16_t(c);
        }
    }
    return out;
}

// Lines that are no "slotN=name" of a manual slot are ignored.
inline Names parse(const std::string& text) {
    Names names;
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        for (int slot = 1; slot <= state_files::kManualSlots; slot++) {
            const std::string key = state_files::manual_base(slot) + "=";
            if (line.compare(0, key.size(), key) == 0) names[size_t(slot)] = clean(line.substr(key.size()));
        }
        at = end + 1;
    }
    return names;
}
inline std::string format(const Names& names) {
    std::string text;
    for (int slot = 1; slot <= state_files::kManualSlots; slot++)
        if (const std::string name = clean(names[size_t(slot)]); !name.empty())
            text += state_files::manual_base(slot) + "=" + name + "\n";
    return text;
}

}  // namespace state_names
