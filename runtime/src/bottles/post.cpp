// SPDX-License-Identifier: MPL-2.0
#include "post.h"

#include <algorithm>
#include <cstring>

#include "../online/proto/crypto.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 2048
#include "../../third_party/stb/stb_image.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "../../third_party/stb/stb_image_write.h"

namespace bottles {

using online::proto::Reader;
using online::proto::Writer;

namespace {
// the next character of UTF-8 `s` at `i`; false for a malformed or overlong sequence
bool next_char(const std::string& s, size_t& i, uint32_t& c) {
    const uint8_t a = (uint8_t)s[i++];
    int more = 0;
    uint32_t min = 0;
    if (a < 0x80) c = a;
    else if ((a & 0xE0) == 0xC0) c = a & 0x1F, more = 1, min = 0x80;
    else if ((a & 0xF0) == 0xE0) c = a & 0x0F, more = 2, min = 0x800;
    else if ((a & 0xF8) == 0xF0) c = a & 0x07, more = 3, min = 0x10000;
    else return false;
    for (; more; more--) {
        if (i >= s.size() || ((uint8_t)s[i] & 0xC0) != 0x80) return false;
        c = (c << 6) | ((uint8_t)s[i++] & 0x3F);
    }
    return c >= min && c <= 0x10FFFF;
}
bool shown(uint32_t c) {
    if (c < 0x20 || (c >= 0x7F && c < 0xA0) || c > 0xFFFD) return false;
    if (c >= 0xD800 && c < 0xE000) return false;  // surrogates
    if ((c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069)) return false;  // direction overrides
    return true;
}
// One baseline scan and nothing else: a progressive or multi-scan JPEG of a few hundred KB can take many seconds
// to decode. The game's pictographs and our own re-encoding are baseline with a single scan.
bool single_scan_baseline(const uint8_t* d, size_t n) {
    size_t i = 2;
    int frame = 0;  // components of the baseline frame header
    for (;;) {
        if (i + 1 >= n || d[i] != 0xFF) return false;
        while (i + 1 < n && d[i + 1] == 0xFF) i++;  // fill bytes
        if (i + 4 > n) return false;
        const uint8_t m = d[i + 1];
        const size_t len = (size_t)d[i + 2] << 8 | d[i + 3];
        if (len < 2 || i + 2 + len > n) return false;
        // headers only: tables, application data, comments, a restart interval, one SOF0, then the scan
        if (m == 0xC0) {
            if (frame || len < 8) return false;
            frame = d[i + 9];
        } else if (m == 0xDA) {
            if (!frame || len < 3 || d[i + 4] != frame) return false;  // all components in this one scan
            i += 2 + len;
            break;
        } else if (!(m == 0xC4 || m == 0xDB || m == 0xDD || m == 0xFE || (m >= 0xE0 && m <= 0xEF))) {
            return false;
        }
        i += 2 + len;
    }
    // the scan's data: the next marker (other than restarts) must end the picture
    while (i + 1 < n) {
        if (d[i] != 0xFF || d[i + 1] == 0xFF) {
            i++;
            continue;
        }
        const uint8_t m = d[i + 1];
        if (m == 0 || (m >= 0xD0 && m <= 0xD7)) i += 2;
        else return m == 0xD9;
    }
    return false;
}
}  // namespace

bool valid_text(const std::string& s, int max_chars) {
    if (s.size() > (size_t)max_chars * 3) return false;
    int n = 0;
    for (size_t i = 0; i < s.size();) {
        uint32_t c;
        if (!next_char(s, i, c) || !shown(c) || ++n > max_chars) return false;
    }
    return true;
}

bool valid_id(const std::string& s) {
    return !s.empty() && s.size() <= kIdChars && s.find_first_not_of("0123456789abcdef") == std::string::npos;
}

std::u16string to_u16(const std::string& s) {
    std::u16string o;
    for (size_t i = 0; i < s.size();) {
        uint32_t c;
        if (next_char(s, i, c) && shown(c)) o.push_back((char16_t)c);
    }
    return o;
}

std::string to_utf8(const std::u16string& s) {
    std::string o;
    for (char16_t u : s) {
        const uint32_t c = u;
        if (!shown(c)) continue;
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) o += (char)(0xC0 | (c >> 6)), o += (char)(0x80 | (c & 0x3F));
        else o += (char)(0xE0 | (c >> 12)), o += (char)(0x80 | ((c >> 6) & 0x3F)), o += (char)(0x80 | (c & 0x3F));
    }
    return o;
}

std::string clean_text(const std::string& s, int max_chars) {
    std::u16string u = to_u16(s);
    if (u.size() > (size_t)max_chars) u.resize(max_chars);
    return to_utf8(u);
}

bool sanitize_jpeg(const uint8_t* d, size_t n, Bytes& out) {
    out.clear();
    if (!d || n < 4 || n > kImageInMax || d[0] != 0xFF || d[1] != 0xD8 || !single_scan_baseline(d, n)) return false;
    int w = 0, h = 0, comp = 0;
    if (!stbi_info_from_memory(d, (int)n, &w, &h, &comp)) return false;
    if (w < 1 || h < 1 || w > kImageWidthMax || h > kImageHeightMax || (comp != 1 && comp != 3)) return false;
    int w2 = 0, h2 = 0;
    uint8_t* px = stbi_load_from_memory(d, (int)n, &w2, &h2, &comp, 3);
    if (!px) return false;
    bool ok = w2 == w && h2 == h;
    for (int quality = 90; ok; quality -= 20) {
        out.clear();
        ok = stbi_write_jpg_to_func(
                 [](void* to, void* data, int len) {
                     auto* o = static_cast<Bytes*>(to);
                     o->insert(o->end(), (uint8_t*)data, (uint8_t*)data + len);
                 },
                 &out, w, h, 3, px, quality) != 0;
        if (out.size() <= kImageMax) break;
        if (quality <= 30) ok = false;
    }
    stbi_image_free(px);
    if (!ok) out.clear();
    return ok;
}

void str16(Writer& w, const std::string& s) {
    w.u16((uint16_t)std::min<size_t>(s.size(), 0xFFFF));
    w.bytes(s.data(), std::min<size_t>(s.size(), 0xFFFF));
}
std::string read_str16(Reader& r, size_t cap) {
    const size_t n = r.u16();
    if (n > cap) {
        r.fail();
        return {};
    }
    return std::string(r.view(n));
}

void encode_submission(const Post& p, Bytes& out) {
    Writer w(out);
    str16(w, p.name);
    str16(w, p.text);
    str16(w, p.topic);
    w.u32((uint32_t)p.image.size());
    w.bytes(p.image.data(), p.image.size());
}
namespace {
// everything up to the picture's bytes
bool submission_head(Reader& r, Post& p, uint32_t& n) {
    p.name = read_str16(r, kNameChars * 3);
    p.text = read_str16(r, kTextChars * 3);
    p.topic = read_str16(r, kTopicChars * 3);
    n = r.u32();
    return r.ok() && n <= kImageInMax && !p.name.empty() && valid_text(p.name, kNameChars) &&
           valid_text(p.text, kTextChars) && valid_text(p.topic, kTopicChars) && !(p.text.empty() && !n);
}
}  // namespace

bool decode_submission(Reader& r, Post& p) {
    uint32_t n = 0;
    if (!submission_head(r, p, n) || n > r.left()) return false;
    p.image.assign(r.here(), r.here() + n);
    r.skip(n);
    return r.ok();
}
void encode_post(const Post& p, Bytes& out) {
    Writer w(out);
    str16(w, p.id);
    w.u64(p.date);
    w.u32(p.author);
    w.u32(p.yeahs);
    encode_submission(p, out);
}
bool decode_post(Reader& r, Post& p) {
    p.id = read_str16(r, kIdChars);
    p.date = r.u64();
    p.author = r.u32();
    p.yeahs = r.u32();
    return decode_submission(r, p) && valid_id(p.id) && p.author != 0 && p.date < (1ull << 36);
}
bool decode_post_head(Reader& r, Post& p, uint32_t& image_size) {
    p.id = read_str16(r, kIdChars);
    p.date = r.u64();
    p.author = r.u32();
    p.yeahs = r.u32();
    p.image.clear();
    return submission_head(r, p, image_size) && valid_id(p.id) && p.author != 0 && p.date < (1ull << 36);
}
void encode_list(const std::vector<ListEntry>& l, Bytes& out) {
    Writer w(out);
    w.u16((uint16_t)l.size());
    for (const ListEntry& e : l) {
        str16(w, e.id);
        w.u32(e.author);
        w.u32(e.yeahs);
    }
}
bool decode_list(Reader& r, std::vector<ListEntry>& l) {
    l.clear();
    const size_t n = r.u16();
    if (n > kListMax) return false;
    for (size_t i = 0; i < n && r.ok(); i++) {
        ListEntry e;
        e.id = read_str16(r, kIdChars);
        e.author = r.u32();
        e.yeahs = r.u32();
        if (!valid_id(e.id)) return false;
        l.push_back(std::move(e));
    }
    return r.ok();
}

std::string to_hex(const uint8_t* d, size_t n) {
    static const char* k = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; i++) s += k[d[i] >> 4], s += k[d[i] & 15];
    return s;
}
bool from_hex(const std::string& hex, uint8_t* out, size_t n) {
    if (hex.size() != n * 2 || hex.find_first_not_of("0123456789abcdef") != std::string::npos) return false;
    auto v = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    for (size_t i = 0; i < n; i++) out[i] = (uint8_t)(v(hex[2 * i]) << 4 | v(hex[2 * i + 1]));
    return true;
}
uint32_t author_of(const uint8_t key[32]) {
    uint8_t h[32];
    online::proto::crypto::hash(key, 32, h);
    uint32_t v = (uint32_t)h[0] << 24 | (uint32_t)h[1] << 16 | (uint32_t)h[2] << 8 | h[3];
    return v ? v : 1;
}

}  // namespace bottles
