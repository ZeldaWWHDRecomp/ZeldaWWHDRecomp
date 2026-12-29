#include "text.h"

#include <cstdint>

namespace gamepad {

std::string printable(std::string_view s, size_t max_bytes) {
    std::string out;
    size_t i = 0;
    while (i < s.size()) {
        const auto b = uint8_t(s[i]);
        size_t len = b < 0x80 ? 1 : (b >> 5) == 6 ? 2 : (b >> 4) == 14 ? 3 : (b >> 3) == 30 ? 4 : 0;
        uint32_t cp = len == 1 ? b : len == 2 ? b & 0x1F : len == 3 ? b & 0x0F : b & 0x07;
        bool ok = len != 0 && i + len <= s.size();
        for (size_t k = 1; ok && k < len; k++) {
            const auto c = uint8_t(s[i + k]);
            ok = (c >> 6) == 2;
            cp = (cp << 6) | (c & 0x3F);
        }
        // overlong forms, surrogates and code points past U+10FFFF are malformed too
        static constexpr uint32_t kMin[5] = {0, 0, 0x80, 0x800, 0x10000};
        ok = ok && cp >= kMin[len] && cp <= 0x10FFFF && (cp < 0xD800 || cp > 0xDFFF);
        if (!ok) {
            if (out.size() + 1 > max_bytes) break;
            out += '?';
            i++;
            continue;
        }
        const bool control = cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp <= 0x9F);
        const bool bidi = (cp >= 0x202A && cp <= 0x202E) || (cp >= 0x2066 && cp <= 0x2069) || cp == 0x200E || cp == 0x200F;
        if (!control && !bidi) {
            if (out.size() + len > max_bytes) break;
            out.append(s.substr(i, len));
        }
        i += len;
    }
    return out;
}

}  // namespace gamepad
