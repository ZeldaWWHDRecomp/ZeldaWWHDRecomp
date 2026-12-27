// SPDX-License-Identifier: MPL-2.0
// hud_fade.h: when the hearts, the rupees and the magic bar show, and the fade itself.
#include "mods/hud_fade.h"
#include "mods/hud_layout_parts.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>

using namespace mods::hudfade;

// #453: the button icons and the Show HUD shortcut
static void buttons() {
    Rules r;
    bool v[kCount];
    In in;
    in.play = in.save = true;
    in.life = in.max_life = 40, in.rupees = 100, in.magic = 16;
    in.word[kB] = 0x35, in.word[kZR] = 0x0F;  // standing: B the sword, ZR Crouch
    in.items[0] = 0x34, in.items[1] = 0x2D, in.items[2] = 0x31;
    uint64_t s = 5000;
    // the first reading: the usual words and the items are no change
    r.step(in, s++, v);
    assert(!v[kButtons]);
    // the usual words come and go while Link runs and stops: A's Roll, ZR's Crouch / none, B's sword
    for (int i = 0; i < 20; i++) {
        in.word[kA] = i & 1 ? 0x0C : 0x00;
        in.word[kZR] = i & 1 ? 0x00 : 0x0F;
        in.word[kB] = i & 2 ? 0x0C : 0x35;
        r.step(in, s++, v);
        assert(!v[kButtons]);
    }
    in.word[kA] = 0, in.word[kB] = 0x35, in.word[kZR] = 0x0F;
    in.word[kA] = 0x3E;  // hidden
    r.step(in, s++, v);
    assert(!v[kButtons]);
    in.word[kA] = 0;
    r.step(in, s++, v);
    // A's word becomes Open at a door: shown for kButtonsAfterChange while it stays
    in.word[kA] = 0x0B;
    for (uint64_t i = 0; i < kButtonsAfterChange; i++) r.step(in, s++, v), assert(v[kButtons]);
    r.step(in, s++, v);
    assert(!v[kButtons]);  // still Open, but a few seconds have passed
    // ...or until it goes away, whichever is first
    in.word[kA] = 0x02;  // Speak
    for (int i = 0; i < 30; i++) r.step(in, s++, v), assert(v[kButtons]);
    in.word[kA] = 0x0C;  // back to Roll
    r.step(in, s++, v);
    assert(!v[kButtons]);
    // a context word on B or ZR counts too, the usual ones don't
    in.word[kZR] = 0x09;  // Drop
    r.step(in, s++, v);
    assert(v[kButtons]);
    in.word[kZR] = 0x0F;
    r.step(in, s++, v);
    assert(!v[kButtons]);
    // the prompt changes from one context word to another: a new few seconds
    in.word[kA] = 0x05;  // Climb
    for (uint64_t i = 0; i < kButtonsAfterChange - 10; i++) r.step(in, s++, v);
    in.word[kA] = 0x04;  // Lift
    for (uint64_t i = 0; i < kButtonsAfterChange; i++) r.step(in, s++, v), assert(v[kButtons]);
    r.step(in, s++, v);
    assert(!v[kButtons]);
    in.word[kA] = 0;
    // an item set on Y: shown for kButtonsAfterChange
    in.items[1] = 0x27;
    for (uint64_t i = 0; i < kButtonsAfterChange; i++) r.step(in, s++, v), assert(v[kButtons]);
    r.step(in, s++, v);
    assert(!v[kButtons]);
    // locked on, an item in hand: shown
    in.locked = true;
    r.step(in, s++, v);
    assert(v[kButtons] && v[kHearts]);
    in.locked = false, in.item = true;
    r.step(in, s++, v);
    assert(v[kButtons]);
    in.item = false;
    r.step(in, s++, v);
    assert(!v[kButtons]);
    // a menu or a talk: everything as the game shows it; what changed there is no prompt afterwards
    in.play = false;
    in.word[kA] = 0x19;  // Next (a talk)
    in.items[0] = 0x20;  // the item menu set the telescope on X
    r.step(in, s++, v);
    assert(v[kButtons] && v[kHearts] && v[kRupees] && v[kMagic]);
    in.word[kA] = 0;
    r.step(in, s++, v);
    in.play = true;
    r.step(in, s++, v);
    assert(!v[kButtons]);
    // Show HUD: every element for kShowAll steps, then the rules again
    r.show_all(s);
    for (uint64_t i = 0; i < kShowAll; i++) {
        r.step(in, s++, v);
        assert(v[kHearts] && v[kRupees] && v[kMagic] && v[kButtons]);
    }
    r.step(in, s++, v);
    assert(!v[kHearts] && !v[kRupees] && !v[kMagic] && !v[kButtons]);
    // the prompt rules
    assert(context_prompt(kA, 0x0B) && !context_prompt(kA, 0x0C) && !context_prompt(kA, 0) && !context_prompt(kA, 0x3E));
    assert(!context_prompt(kB, 0x35) && context_prompt(kB, 0x37) && !context_prompt(kZR, 0x0F) && !context_prompt(kZR, 0x36));
    assert(context_prompt(kZR, 0x09));
}

// #937: the player's own place for each part (hud_layout_parts.h)
static void parts() {
    namespace hp = mods::hudparts;
    using hp::Place, hp::change;
    const auto near_to = [](float a, float b) { return std::fabs(a - b) < .01f; };
    // the game's own look: no change at all, whatever the pane's scale
    assert(!hp::changed({}) && hp::changed({5, 0, 100, false}) && hp::changed({0, 0, 99, false}) && hp::changed({0, 0, 100, true}));
    for (int part = 0; part < hp::kPartCount; part++) {
        const auto none = change(part, {}, .8f, .8f, .9f, .9f, 1.3333f, 1);
        assert(none.dx == 0 && none.dy == 0 && none.k == 1);
        // a resized part keeps its corner: translation + scale * corner stays
        for (int size : {50, 150, 200}) {
            const auto c = change(part, {0, 0, size, false}, .8f, .8f, 1, 1, 1, 1);
            assert(near_to(c.dx + .8f * c.k * hp::kPivot[part].x, .8f * hp::kPivot[part].x));
            assert(near_to(c.dy + .8f * c.k * hp::kPivot[part].y, .8f * hp::kPivot[part].y));
        }
    }
    // moves: shares of the HUD, right and down, in the parent's units
    auto c = change(hp::kRupees, {-500, 100, 100, false}, .6f, .6f, 1, 1, 1, 1);
    assert(near_to(c.dx, -640) && near_to(c.dy, -72) && c.k == 1);
    c = change(hp::kHearts, {500, 0, 100, false}, .8f, .8f, .9f, .9f, 2, 1);
    assert(near_to(c.dx * .9f, 1280));
    // the resting places show whole; the place where the buttons wait doesn't
    for (hp::Point p : {hp::Point{509, 238}, {-454, 310}, {-589, 298}, {525, -319}, {-551, 255}}) assert(hp::shown(p.x, p.y) == 1);
    assert(hp::shown(509, 466) == 0 && hp::shown(-700, 0) == 0 && hp::shown(509, 362) == .5f);
    // saved, read back, limited; anything else is the game's own look
    for (Place p : {Place{}, Place{-1000, 1000, 50, true}, Place{125, -5, 200, false}})
        assert(hp::parse(hp::text(p)) == p && hp::unpack(hp::pack(p)) == p);
    assert(hp::parse("5000,-5000,900,1") == (Place{1000, -1000, 200, true}) && hp::parse("0,0,1,0").size == 50);
    for (const char* bad : {"", "1", "1,2,3", "a,b,c,d", "1,2,100,0,5", "1,2,100,0x"}) assert(!hp::changed(hp::parse(bad)));
}

int main() {
    Rules r;
    bool v[kCount];
    In in;
    in.play = in.save = true;
    in.life = in.max_life = 40;  // 10 hearts, full
    in.rupees = 100;
    in.magic = 16;
    uint64_t s = 1000;
    r.step(in, s++, v);  // the first reading: no change
    assert(!v[kHearts] && !v[kRupees] && !v[kMagic]);
    // the sword out, a lock-on: hearts
    in.sword = true;
    r.step(in, s++, v);
    assert(v[kHearts] && !v[kRupees]);
    in.sword = false, in.locked = true;
    r.step(in, s++, v);
    assert(v[kHearts]);
    in.locked = false;
    r.step(in, s++, v);
    assert(!v[kHearts]);
    // a hit: hearts for kHeartsAfterChange
    in.life = 36;
    for (uint64_t i = 0; i < kHeartsAfterChange; i++) r.step(in, s++, v), assert(v[kHearts]);
    r.step(in, s++, v);
    assert(!v[kHearts]);
    // low life: always
    in.life = 10;
    r.step(in, s, v);
    s += 1000;
    r.step(in, s++, v);
    assert(v[kHearts]);
    in.max_life = 80, in.life = 20;  // a quarter of 20 hearts
    r.step(in, s, v);
    s += 1000;
    r.step(in, s++, v);
    assert(v[kHearts]);
    in.life = 21;
    r.step(in, s, v);
    s += 1000;
    r.step(in, s++, v);
    assert(!v[kHearts]);
    // #797: a new game's three hearts are no low life, one heart is
    assert(!low_life(12, 12) && !low_life(5, 12) && low_life(4, 12) && low_life(1, 12) && !low_life(12, 40));
    // rupees: on change, in shops
    in.rupees = 120;
    for (uint64_t i = 0; i < kRupeesAfterChange; i++) r.step(in, s++, v), assert(v[kRupees] && !v[kMagic]);
    r.step(in, s++, v);
    assert(!v[kRupees]);
    in.shop = true;
    r.step(in, s++, v);
    assert(v[kRupees]);
    in.shop = false;
    // magic: on change
    in.magic = 15;
    for (uint64_t i = 0; i < kMagicAfterChange; i++) r.step(in, s++, v), assert(v[kMagic]);
    r.step(in, s++, v);
    assert(!v[kMagic]);
    // not in play (an event, a menu): all as the game shows them
    in.play = false;
    r.step(in, s++, v);
    assert(v[kHearts] && v[kRupees] && v[kMagic]);
    in.play = true;
    // a new file (no save for a while): its first reading is no change
    in.save = false;
    r.step(in, s++, v);
    assert(v[kRupees]);
    in.save = true, in.rupees = 5, in.magic = 0, in.life = in.max_life = 12 * 4;
    r.step(in, s++, v);
    assert(!v[kRupees] && !v[kMagic] && !v[kHearts]);
    // the fade: in quickly, out slower, clamped
    float a = 1;
    a = fade(a, false, 0.5f);
    assert(a > 0.2f && a < 0.3f);
    a = fade(a, false, 1);
    assert(a == 0);
    a = fade(a, true, 0.1f);
    assert(a > 0.39f && a < 0.41f);
    a = fade(a, true, 1);
    assert(a == 1);
    assert(fade(0.5f, true, 0) == 0.5f);
    buttons();
    parts();
    puts("hud_fade: hearts (sword, lock-on, change, low life), rupees (change, shop), magic, not in play, new file, fade, "
         "buttons (prompts, usual words, items, lock-on, item in hand, menus), Show HUD, own places PASS");
}
