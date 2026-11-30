// No pauses in texts (runtime/src/mods/msbt_waits.h): the waits of a message file set to 0 and put back; the
// texts' instant-off tags made instant-on and put back (Instant text, #753).
// Fixture files: an MSBT header, a LBL1-like section before TXT2 (skipped), TXT2 strings with waits of various
// lengths, other tags (a colour tag of 4 bytes, a group-1 tag 6 with another size, a closing tag), a wait of 0
// frames, a string cut short, and files that are not message files.
#include "../src/mods/msbt_waits.h"

#include <cstdio>
#include <vector>

using namespace mods::msbt;

static int g_failed = 0;
#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            g_failed++;                                                            \
        }                                                                          \
    } while (0)

namespace {
using Bytes = std::vector<uint8_t>;
void w16(Bytes& b, uint16_t v) { b.push_back(uint8_t(v >> 8)); b.push_back(uint8_t(v)); }
void w32(Bytes& b, uint32_t v) { w16(b, uint16_t(v >> 16)); w16(b, uint16_t(v)); }
void pad16(Bytes& b) { while (b.size() % 16) b.push_back(0xAB); }
Bytes text(const char* s) { Bytes b; for (; *s; s++) w16(b, uint16_t(*s)); return b; }
Bytes wait_code(uint16_t frames) { Bytes b; w16(b, 0x0E); w16(b, 1); w16(b, 6); w16(b, 2); w16(b, frames); return b; }
Bytes cat(std::initializer_list<Bytes> parts) { Bytes b; for (auto& p : parts) b.insert(b.end(), p.begin(), p.end()); return b; }

// an MSBT holding the strings (each ends with 0); a small other section first
Bytes msbt(const std::vector<Bytes>& strings) {
    Bytes f;
    for (char c : kMagic) f.push_back(uint8_t(c));
    w16(f, 0xFEFF); w16(f, 0); w16(f, 0x0103); w16(f, 2);  // BOM, -, version, sections
    w16(f, 0); w32(f, 0);                                   // -, size (later)
    while (f.size() < 0x20) f.push_back(0);
    // "LBL1" with bytes that look like a wait: never touched
    f.insert(f.end(), {'L', 'B', 'L', '1'}); w32(f, 10); w32(f, 0); w32(f, 0);
    Bytes fake = wait_code(30);
    f.insert(f.end(), fake.begin(), fake.end());
    pad16(f);
    Bytes data;
    w32(data, uint32_t(strings.size()));
    uint32_t at = 4 + 4 * uint32_t(strings.size());
    for (auto& s : strings) { w32(data, at); at += uint32_t(s.size()) + 2; }
    for (auto& s : strings) { data.insert(data.end(), s.begin(), s.end()); w16(data, 0); }
    f.insert(f.end(), {'T', 'X', 'T', '2'}); w32(f, uint32_t(data.size())); w32(f, 0); w32(f, 0);
    f.insert(f.end(), data.begin(), data.end());
    pad16(f);
    const uint32_t size = uint32_t(f.size());
    f[0x12] = uint8_t(size >> 24); f[0x13] = uint8_t(size >> 16); f[0x14] = uint8_t(size >> 8); f[0x15] = uint8_t(size);
    return f;
}
Bytes colour() { Bytes b; w16(b, 0x0E); w16(b, 0); w16(b, 3); w16(b, 4); w16(b, 0x0001); w16(b, 0x0006); return b; }
Bytes other_tag6() { Bytes b; w16(b, 0x0E); w16(b, 1); w16(b, 6); w16(b, 4); w16(b, 7); w16(b, 8); return b; }
Bytes closing() { Bytes b; w16(b, 0x0F); w16(b, 0); w16(b, 3); return b; }
}  // namespace

int main() {
    const std::vector<Bytes> strings = {
        cat({text("Hi"), wait_code(15), text("there"), wait_code(1)}),
        cat({colour(), text("red"), closing(), wait_code(60), text(".")}),
        cat({other_tag6(), text("x"), wait_code(0)}),  // a tag 6 of another size and a wait of 0 frames stay
        text("no waits"),
    };
    const Bytes original = msbt(strings);
    {  // all waits of the TXT2 strings to 0, the game's values kept, everything else the same
        Bytes f = original;
        Saved saved;
        CHECK(file_size(f.data(), f.size()) == f.size());
        CHECK(patch(f.data(), f.size(), saved) == 3);
        CHECK(saved.size() == 3);
        CHECK(saved[0].value == 15 && saved[1].value == 1 && saved[2].value == 60);
        size_t changed = 0;
        for (size_t i = 0; i < f.size(); i++) changed += f[i] != original[i];
        CHECK(changed == 3);  // the low bytes of 15, 1 and 60 (their high bytes were 0 already)
        for (auto& c : saved) CHECK(c.kind == kWaits && is_wait_frames(f.data(), c.at) && be16(f.data() + c.at) == 0);
        Saved again;
        CHECK(patch(f.data(), f.size(), again) == 0);  // a second patch finds nothing to do
        CHECK(restore(f.data(), f.size(), saved) == 3);
        CHECK(f == original && saved.empty());
    }
    {  // a wait the game changed since (not a 0 any more) or that is no wait any more stays as it is
        Bytes f = original;
        Saved saved;
        patch(f.data(), f.size(), saved);
        const Saved before = saved;
        f[before[0].at + 1] = 9;
        f[before[1].at - 8 + 1] = 0x0D;  // the wait code itself overwritten
        CHECK(restore(f.data(), f.size(), saved) == 1);
        CHECK(be16(f.data() + before[2].at) == 60);
        CHECK(be16(f.data() + before[0].at) == 9);
    }
    {  // not a message file: little endian, size past the readable bytes, no magic, too short
        Bytes f = original;
        f[8] = 0xFF; f[9] = 0xFE;
        Saved saved;
        CHECK(patch(f.data(), f.size(), saved) == 0 && saved.empty());
        f = original;
        CHECK(file_size(f.data(), f.size() - 1) == 0);
        f[0] = 'X';
        CHECK(file_size(f.data(), f.size()) == 0);
        CHECK(file_size(original.data(), 0x10) == 0);
    }
    {  // a string cut short in the middle of a wait: nothing beyond the section is read or written
        Bytes s = cat({text("ab"), wait_code(20)});
        s.resize(s.size() - 2);  // the frames missing: the next bytes are the terminator
        Bytes f = msbt({s});
        Saved saved;
        CHECK(patch(f.data(), f.size(), saved) == 0);
    }
    {  // Instant text (#753): an item-get message as the game has it (00122: instant on, the name in red, instant
       // off, a 10-frame wait, the rest), with a choice, a wait for A and an auto-advance wait that must stay
        auto tag = [](uint16_t grp, uint16_t t, std::initializer_list<uint16_t> params) {
            Bytes b; w16(b, 0x0E); w16(b, grp); w16(b, t); w16(b, uint16_t(2 * params.size()));
            for (uint16_t p : params) w16(b, p);
            return b;
        };
        const Bytes on = tag(1, 0, {}), off = tag(1, 1, {}), choice = tag(1, 7, {}), wait_a = tag(1, 4, {0}),
                    auto_wait = tag(1, 3, {30});
        auto item = [&](const Bytes& second, uint16_t frames) {
            return cat({on, text("You got a "), colour(), text("small key"), closing(), text("!"), second, text("\n"),
                        wait_code(frames), text("Use it."), wait_a, auto_wait, choice, text("Yes\nNo")});
        };
        const Bytes orig = msbt({item(off, 10), text("plain")});
        Bytes f = orig;
        Saved saved;
        CHECK(patch(f.data(), f.size(), saved, kInstantOff) == 1);  // the instant-off tag only
        CHECK(f == msbt({item(on, 10), text("plain")}));
        CHECK(saved.size() == 1 && saved[0].kind == kInstantOff && saved[0].value == 1);
        CHECK(patch(f.data(), f.size(), saved, kInstantOff) == 0);  // already done
        CHECK(patch(f.data(), f.size(), saved, kWaits) == 1);       // the other switch later: the wait too
        CHECK(f == msbt({item(on, 0), text("plain")}));
        CHECK(restore(f.data(), f.size(), saved, kInstantOff) == 1);  // Instant text off: only its tag goes back
        CHECK(f == msbt({item(off, 0), text("plain")}) && saved.size() == 1 && saved[0].kind == kWaits);
        CHECK(restore(f.data(), f.size(), saved, kWaits) == 1);
        CHECK(f == orig && saved.empty());
        // both at once; a tag changed since (by the game, or no longer such a tag) is left as it is
        CHECK(patch(f.data(), f.size(), saved, kWaits | kInstantOff) == 2);
        const uint32_t tag_at = saved[0].at;
        CHECK(saved[0].kind == kInstantOff);
        f[tag_at + 3] = 4;  // the instant-on tag got a parameter size: no longer the tag patch() made
        CHECK(restore(f.data(), f.size(), saved) == 1 && saved.empty());
        CHECK(be16(f.data() + tag_at) == 0);  // left as it was
    }
    if (g_failed) {
        std::fprintf(stderr, "msbt_waits_test: %d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("msbt_waits_test: ok\n");
    return 0;
}
