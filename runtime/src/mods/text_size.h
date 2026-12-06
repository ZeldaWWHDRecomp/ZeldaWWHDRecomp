#pragma once
// Mod text in the game's message window at another size, as the game's own shouts ("Big Brother!!", "Ah! Stop!
// Desist!") and small asides are: the game's text size tag (group 0, type 2: the size in percent; its messages use
// 75, 100, 125, 150 and 200 and go back to 100 at the end). In a demo message's, a say step's or a choice's text:
//   {big}   150 %    {huge}  200 %    {small}  75 %    {size:N}  N % (50..250)    {/}  back to the normal size
// Other braces are kept as they are. The text goes back to the normal size at its end.
#include "story_mail_book.h"

#include <cstdint>
#include <string>

namespace text_size {
inline constexpr uint16_t kNormal = 100, kBig = 150, kHuge = 200, kSmall = 75, kMin = 50, kMax = 250;
inline constexpr char16_t kTag = 0x0E;
// the game's size tag in UTF-16 message text: 0E, group 0, type 2, 2 bytes of parameter, the size
inline void append_tag(std::u16string& out, uint16_t percent) {
    out.append({kTag, 0, 2, 2, char16_t(percent)});
}
// `in` (UTF-8 with size marks) -> message text appended to `out`; false (with `why`) for invalid UTF-8, a control
// character or a size outside 50..250. `sized` says whether the text changes size at all.
inline bool append(const std::string& in, bool allow_newline, std::u16string& out, std::string& why, bool* sized = nullptr) {
    uint16_t size = kNormal;
    bool any = false;
    std::string plain;
    auto flush = [&] {
        const bool ok = story_mail::append_utf16(plain, allow_newline, out);
        plain.clear();
        if (!ok) why = "text must be UTF-8 without control characters";
        return ok;
    };
    auto set = [&](uint16_t to) {
        if (!flush()) return false;
        if (to != size) append_tag(out, to), size = to, any = true;
        return true;
    };
    for (size_t i = 0; i < in.size();) {
        if (in[i] == '{') {
            const size_t end = in.find('}', i);
            const std::string mark = end == std::string::npos ? std::string() : in.substr(i + 1, end - i - 1);
            int to = -1;
            if (mark == "big") to = kBig;
            else if (mark == "huge") to = kHuge;
            else if (mark == "small") to = kSmall;
            else if (mark == "/") to = kNormal;
            else if (mark.rfind("size:", 0) == 0) {
                const std::string n = mark.substr(5);
                if (n.empty() || n.size() > 3 || n.find_first_not_of("0123456789") != std::string::npos || std::stoi(n) < kMin || std::stoi(n) > kMax)
                    return why = "text size {size:N} must be 50..250", false;
                to = std::stoi(n);
            }
            if (to >= 0) {
                if (!set(uint16_t(to))) return false;
                i = end + 1;
                continue;
            }
        }
        plain.push_back(in[i++]);
    }
    if (!set(kNormal)) return false;  // the game's own sized lines end at the normal size
    if (sized) *sized = any;
    return true;
}
}  // namespace text_size
