// SPDX-License-Identifier: MPL-2.0
// A mod's HUD text in the game's own fonts (runtime/src/mods/mod_hud_font.h): which texts become pictures of the game's letters,
// which stay whole in the port's font, the limits, and that nothing is composed or read twice.
#include <cassert>
#include <cmath>
#include <set>
#include "mods/mod_hud_font.h"

using namespace mod_hud_font;
namespace {
unsigned reads = 0, asked = 0;
bool loaded = true;
std::set<uint32_t> characters[2];  // menu, message
bool reader(int slot, const std::vector<uint32_t>& cps, font::Face& face) {
    if (!loaded) return false;
    ++reads, asked += unsigned(cps.size()), face.cell_height = 40;
    for (uint32_t cp : cps) {
        if (!characters[slot].count(cp)) { face.missing[cp] = true; continue; }
        game_glyph::Glyph g;
        g.bitmap.width = 18, g.bitmap.height = 40, g.advance = 20;
        g.bitmap.rgba.assign(18 * 40 * 4, 255);
        face.glyphs[cp] = g;
    }
    return true;
}
Command text(const std::string& s, uint32_t f, float x = 10, float y = 20, float size = 30) {
    Command c;
    c.kind = Command::Text, c.text = s, c.font = f, c.x = x, c.y = y, c.size = size, c.rgba = 0xFF8800C0;
    return c;
}
unsigned pictures(const std::vector<Command>& v) { unsigned n = 0; for (const auto& c : v) n += c.kind == Command::Picture && c.image; return n; }
unsigned texts(const std::vector<Command>& v) { unsigned n = 0; for (const auto& c : v) n += c.kind == Command::Text; return n; }
}

int main() {
    for (char c = ' '; c < 127; ++c) characters[0].insert(uint32_t(c)), characters[1].insert(uint32_t(c));
    characters[1].insert(0xF1);  // n with a tilde: only the message font has it, as in the game
    {   // an existing list is left alone: no font asked for, a number that isn't one of ours
        Fonts fonts; Mod mod;
        std::vector<Command> v{text("plain", 0), Command{}, text("odd", 7)};
        assert(resolve(v, fonts, mod, reader, 1.5f) && v.size() == 3 && texts(v) == 2 && reads == 0 && v[0].text == "plain" && v[2].font == 0);
    }
    {   // the message font: the line becomes a picture in its place in the order, fading with the text's alpha
        Fonts fonts; Mod mod;
        std::vector<Command> v{Command{}, text("Ophion", kMessage), Command{}};
        assert(resolve(v, fonts, mod, reader, 1.5f) && v.size() == 3 && v[1].kind == Command::Picture && v[1].image && v[1].font == 0);
        assert((v[1].rgba & 0xFF) == 0xC0 && std::fabs(v[1].h - 30 * kScale) < .01f && v[1].w > 0);
        assert(std::fabs(v[1].w - fonts.width(kMessage, "Ophion", reader) * 30) < 6);
        // the next step: the same picture, no glyph read again
        const auto image = v[1].image; const unsigned before = reads;
        std::vector<Command> w{Command{}, text("Ophion", kMessage), Command{}};
        assert(resolve(w, fonts, mod, reader, 1.5f) && w[1].image == image && reads == before);
        // another mod shares the glyphs
        Mod other; std::vector<Command> o{text("Ophion", kMessage)};
        assert(resolve(o, fonts, other, reader, 1.5f) && pictures(o) == 1 && reads == before);
    }
    {   // a missing character: the whole line stays, and the other lines don't
        Fonts fonts; Mod mod;
        std::vector<Command> v{text("Se\xC3\xB1or", kMessage), text("Se\xC3\xB1or", kMenu), text("\xE6\x97\xA5", kMessage), text("ok", kMenu)};
        assert(resolve(v, fonts, mod, reader, 2) && v[0].kind == Command::Picture && v[1].kind == Command::Text && v[1].text == "Se\xC3\xB1or" &&
               v[2].kind == Command::Text && v[3].kind == Command::Picture);
        assert(fonts.width(kMenu, "Se\xC3\xB1or", reader) == 0 && fonts.width(kMessage, "Se\xC3\xB1or", reader) > 0);
        assert(fonts.width(kMessage, "", reader) == 0 && fonts.width(5, "ok", reader) == 0);
    }
    {   // right-to-left letters and the game's button pictures stay in the port's font, without asking the game
        Fonts fonts; Mod mod; const unsigned before = asked;
        std::vector<Command> v{text("\xD7\x90\xD7\x91", kMessage), text("\xEE\x80\x80", kMessage)};
        assert(resolve(v, fonts, mod, reader, 2) && texts(v) == 2 && asked == before);
    }
    {   // the font isn't loaded yet: the text shows in the port's font, and in the game's once it is there
        Fonts fonts; Mod mod; loaded = false;
        std::vector<Command> v{text("Ophion", kMessage)};
        assert(resolve(v, fonts, mod, reader, 2) && texts(v) == 1 && fonts.width(kMessage, "Ophion", reader) == 0);
        loaded = true; v = {text("Ophion", kMessage)};
        assert(resolve(v, fonts, mod, reader, 2) && pictures(v) == 1);
    }
    {   // several lines in one element: one below the other; a bad one keeps all of them in the port's font
        Fonts fonts; Mod mod;
        std::vector<Command> v{text("one\n\nthree", kMessage)};
        assert(resolve(v, fonts, mod, reader, 2) && v.size() == 2 && pictures(v) == 2 && std::fabs(v[1].y - v[0].y - 60) < .01f);
        v = {text("one\n\xE6\x97\xA5", kMessage)};
        assert(resolve(v, fonts, mod, reader, 2) && v.size() == 1 && v[0].text == "one\n\xE6\x97\xA5");
    }
    {   // the font's own border (about half coverage in the game's fonts) isn't drawn: it would shine through a mod's dark outline
        auto half = [](int slot, const std::vector<uint32_t>& cps, font::Face& face) {
            if (!reader(slot, cps, face)) return false;
            for (auto& [cp, g] : face.glyphs) for (size_t i = 3; i < g.bitmap.rgba.size(); i += 4) g.bitmap.rgba[i] = 128;
            return true;
        };
        auto most = [](const Command& c) { int a = 0; for (size_t i = 3; i < c.image->rgba.size(); i += 4) a = std::max(a, int(c.image->rgba[i])); return a; };
        Fonts fonts; Mod mod; std::vector<Command> v{text("O", kMessage)};
        assert(resolve(v, fonts, mod, half, 2) && pictures(v) == 1 && most(v[0]) == 0);
        Fonts full; Mod other; v = {text("O", kMessage)};
        assert(resolve(v, full, other, reader, 2) && pictures(v) == 1 && most(v[0]) == 255);
    }
    {   // the limits: the lines past them in the port's font, and the caller is told
        Fonts fonts; Mod mod; std::vector<Command> v;
        for (unsigned i = 0; i < kMaxLines + 3; ++i) v.push_back(text("line " + std::to_string(i), kMessage));
        assert(!resolve(v, fonts, mod, reader, 2) && pictures(v) == kMaxLines && texts(v) == 3);
        v = {text(std::string(kMaxLineBytes + 1, 'a'), kMessage)};
        assert(!resolve(v, fonts, mod, reader, 2) && texts(v) == 1);
    }
    {   // a name card with an outline: each line nine times in two colours is two different lines
        Fonts fonts; Mod mod; std::vector<Command> v;
        for (int line = 0; line < 2; ++line)
            for (int i = 0; i < 9; ++i) { v.push_back(text(line ? "The Star-Eel" : "OPHION", kMessage, float(i))); v.back().rgba = i < 8 ? 0x08102280 : 0xE8F6FFFF; }
        assert(resolve(v, fonts, mod, reader, 2) && pictures(v) == 18);
    }
    {   // a text that changes every step doesn't grow: old lines give their place back
        Fonts fonts; Mod mod;
        for (int i = 0; i < 600; ++i) {
            std::vector<Command> v{text("Time " + std::to_string(i), kMessage, 10, 20, 60)};
            assert(resolve(v, fonts, mod, reader, 3) && pictures(v) == 1);
            assert(mod.atlas[1].bytes() <= kBudget && mod.atlas[1].live_pages() <= kPages);
        }
    }
    {   // another font in the game's slot, or a save state: no old letter, no old picture
        Fonts fonts; Mod mod; fonts.now(1, 77);
        std::vector<Command> v{text("Ophion", kMessage)}; assert(resolve(v, fonts, mod, reader, 2)); const auto old = v[0].image;
        fonts.now(1, 77); v = {text("Ophion", kMessage)}; assert(resolve(v, fonts, mod, reader, 2) && v[0].image == old);
        for (int how = 0; how < 3; ++how) {
            unsigned before = reads;
            if (how == 0) fonts.now(1, 78); else if (how == 1) fonts.forget(); else fonts.now(1, 0);  // the font was unloaded
            assert(fonts.face[1].glyphs.empty());
            v = {text("Ophion", kMessage)}; assert(resolve(v, fonts, mod, reader, 2) && v[0].kind == Command::Picture && v[0].image != old && reads > before);
            fonts.now(1, 79 + uint32_t(how));
        }
    }
    {   // very many letters (a page of Japanese after the other) aren't kept for ever
        Fonts fonts; fonts.now(1, 5); for (uint32_t cp = 0x4E00; cp < 0x4E00 + 1100; ++cp) fonts.face[1].glyphs[cp] = {};
        fonts.now(1, 5); assert(fonts.face[1].glyphs.empty() && fonts.revision[1] == 1);
    }
    {   // a mod that stops using such text gives its pictures back
        Fonts fonts; Mod mod; std::vector<Command> v{text("Ophion", kMessage)}; assert(resolve(v, fonts, mod, reader, 2) && mod.atlas[1].bytes() > 0);
        for (unsigned i = 0; i + 1 < kIdle; ++i) mod.rest();
        assert(mod.atlas[1].bytes() > 0); mod.rest(); assert(mod.atlas[1].bytes() == 0); mod.rest();
        v = {text("Ophion", kMessage)}; assert(resolve(v, fonts, mod, reader, 2) && pictures(v) == 1 && mod.idle == 0);
    }
    {   // a list without such text isn't touched
        auto& store = guestmods::hud::store(); const auto list = store.begin("plain", 0); std::vector<Command> v;
        assert(store.append("plain", list, text("plain", 0)) && !store.take("plain", list, v) && store.commit("plain", list));
    }
    {   // in the store: taken out of the recorded list and put back; a list that is dropped isn't touched
        auto& store = guestmods::hud::store(); Fonts fonts; Mod mod;
        const auto list = store.begin("mod", 0); std::vector<Command> v;
        assert(store.append("mod", list, text("Ophion", kMessage)) && !store.take("else", list, v) && store.take("mod", list, v) && v.size() == 1 && v[0].font == kMessage);
        assert(resolve(v, fonts, mod, reader, 2)); store.put("mod", list, std::move(v)); assert(store.commit("mod", list));
        const auto bad = store.begin("mod", 0); store.fail("mod", bad, "test"); assert(!store.take("mod", bad, v)); store.commit("mod", bad);
    }
    return 0;
}
