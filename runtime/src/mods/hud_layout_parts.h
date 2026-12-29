// SPDX-License-Identifier: MPL-2.0
// The player's own HUD layout (#937, all platforms): each part of the game's HUD can be moved, resized or
// always hidden (Display > Screen (HUD)). Everything starts as the game draws it.
// Pure rules, so hud_fade_test checks them; hud_fade.cpp keeps the options and finds the parts' panes,
// aspect.cpp applies them while a TV layout's matrices are calculated.
//
//   Hearts   L_HeartAll_00           Rupees  L_Rupy_00           Magic  L_MagicBar_00
//   Buttons  CommandGuide_00's N_All_00 (A, B, X, Y, R, ZR and their words)
//   D-pad    L_Shortcut_00 (the d-pad's icons under the hearts). A part of its own here, though it fades with
//            the buttons: the two sit in opposite corners, so moving them together would push one off the screen.
//
// Moves are shares of the HUD's width and height, so a part keeps its place in the picture at any screen shape.
// They are added to where the game (and the widescreen anchoring) puts the part, for the calculation only: the
// game's animations keep their values. A part grows from its corner nearest the edge it sits at, so a bigger
// one doesn't leave the screen.
//
// The game slides some parts off the screen instead of hiding them (the buttons wait at y 466). A moved or
// larger part would show there, so it fades out as the game's own position reaches the edge.
//
// Always hide wins over everything that brings the HUD back (the fades, Show HUD): it is a choice, not a fade.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace mods::hudparts {

// The file select shows a pane L_HeartAll_00 of its own (SaveData_00): the HUD's hearts are the ones in this pane
inline constexpr char kHeartsParent[] = "N_Default_00";

enum Part : int { kHearts, kRupees, kMagic, kButtons, kDpad, kPartCount };

constexpr int kMaxMove = 1000;                                   // tenths of a percent: the whole width or height
constexpr int kMinSize = 50, kMaxSize = 200, kGameSize = 100;    // percent

struct Place {
    int x = 0, y = 0;  // tenths of a percent of the HUD's width and height; right and down are positive
    int size = kGameSize;
    bool hide = false;
    bool operator==(const Place&) const = default;
};
inline bool changed(const Place& p) { return !(p == Place{}); }
inline Place limited(Place p) {
    p.x = std::clamp(p.x, -kMaxMove, kMaxMove);
    p.y = std::clamp(p.y, -kMaxMove, kMaxMove);
    p.size = std::clamp(p.size, kMinSize, kMaxSize);
    return p;
}

// one word, so the game's threads read a place in one piece while the settings change it
inline uint64_t pack(const Place& p) {
    return uint64_t(uint16_t(int16_t(p.x))) | uint64_t(uint16_t(int16_t(p.y))) << 16 | uint64_t(uint16_t(p.size)) << 32 |
           uint64_t(p.hide) << 48;
}
inline Place unpack(uint64_t v) {
    return {int16_t(uint16_t(v)), int16_t(uint16_t(v >> 16)), int(uint16_t(v >> 32)), (v >> 48 & 1) != 0};
}

// settings.ini: x,y,size,hide. Anything else (an edited file) is the game's own look.
inline std::string text(const Place& p) {
    char b[64];
    std::snprintf(b, sizeof b, "%d,%d,%d,%d", p.x, p.y, p.size, p.hide ? 1 : 0);
    return b;
}
inline Place parse(const std::string& s) {
    int x, y, size, hide, end = 0;
    if (std::sscanf(s.c_str(), "%d,%d,%d,%d%n", &x, &y, &size, &hide, &end) != 4 || size_t(end) != s.size()) return {};
    return limited({x, y, size, hide != 0});
}

// the point of a part that stays in place while its size changes, in the part's own units
struct Point { float x, y; };
inline constexpr Point kPivot[kPartCount] = {
    {-204, 38},   // hearts: the first heart's top left
    {128, -27},   // rupees: the number's bottom right
    {0, 17},      // magic: the bar starts at its origin
    {94, 123},    // buttons: ZR's top right
    {-93, 41},    // d-pad: its icons' top left
};

struct Change { float dx, dy, k; };  // added to the pane's translation; its scale times k
// sx, sy: the pane's own scale; px, py: its parents' together; kx, ky: how many times wider and taller than 16:9
// the HUD is (aspect_panes.h)
inline Change change(int part, const Place& p, float sx, float sy, float px, float py, float kx, float ky) {
    const float k = float(p.size) / kGameSize;
    Change c{0, 0, k};
    if (px != 0) c.dx = float(p.x) * .001f * 1280 * kx / px;
    if (py != 0) c.dy = -float(p.y) * .001f * 720 * ky / py;
    c.dx += sx * kPivot[part].x * (1 - k);
    c.dy += sy * kPivot[part].y * (1 - k);
    return c;
}

// How much of a changed part shows while the game slides it off the screen: x, y: where the game has it on its
// 1280x720 screen. The resting places are at least 70 units inside aspect_panes.h's parked_hud limits.
inline float shown(float x, float y) {
    const float inside = std::min(672 - std::fabs(x), 392 - std::fabs(y));
    return std::clamp(inside / 60, 0.f, 1.f);
}

}  // namespace mods::hudparts
