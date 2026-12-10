// Alternate button appearance (input_map::prompt_style): Xbox face colours/placement or
// PlayStation shapes, and L1/R1/L2/R2 or LB/RB/LT/RT shoulder labels. By label already binds
// Xbox A to game A: the letters must NOT be transposed. The same palette styles the dialog icon
// font and the HUD's button backgrounds; keyboard bindings are separate.
#pragma once
#include <array>
#include <cstdint>
#include <string_view>
#include "ppc.h"

namespace button_glyphs {

// Face order: A, B, X, Y. -1 means this is not a face-button picture.
constexpr int face_character(uint32_t code) { return code >= 0xE000 && code <= 0xE003 ? int(code - 0xE000) : -1; }
constexpr int shoulder_character(uint32_t code) { return code >= 0xE083 && code <= 0xE086 ? int(code - 0xE083) : -1; }
constexpr bool cstick_character(uint32_t code) { return code == 0xE082; }
constexpr bool start_character(uint32_t code) { return code == '+'; }
inline int shoulder_text(std::string_view name) {
    if (name == "T_L_00") return 0;
    if (name == "T_R_00") return 1;
    if (name == "T_ZL_00") return 2;
    if (name == "T_ZR_00") return 3;
    return -1;
}
// The HUD's face letters: a one-letter text pane on its button picture (T_A_00 on P_A_00, ...).
inline int face_text(std::string_view name) {
    if (name == "T_A_00") return 0;
    if (name == "T_B_00") return 1;
    if (name == "T_X_00") return 2;
    if (name == "T_Y_00") return 3;
    return -1;
}
inline int face_picture(std::string_view name) {
    if (name == "P_A_00" || name == "P_ASpecial_00") return 0;
    if (name == "P_B_00") return 1;
    if (name == "P_X_00") return 2;
    if (name == "P_Y_00") return 3;
    return -1;
}

struct ClusterPoint { float x, y; };
// The GameCube arrangement around A, spaced like the GameCube release's HUD in multiples of the
// A disc's radius `r`: B down-left, X right, Y above, Z (the R item button) between Y and X just
// outside A's ring, and R (the ZR plate) up and right beyond Z. The last entry is not a place but
// the ZR plate's word's offset from the plate: over the plate's left half, as on the GameCube (the
// word ends a little past the plate's middle, just below its centre line). The Wii U's Y
// (left of A) and B (below it) give the layout's directions.
inline std::array<ClusterPoint,7> gamecube_cluster(ClusterPoint a, ClusterPoint b, ClusterPoint y, float r) {
    const float right = a.x >= y.x ? 1.f : -1.f, up = b.y <= a.y ? 1.f : -1.f;
    return {a,
            {a.x-1.562f*r*right, a.y-1.164f*r*up},
            {a.x+1.969f*r*right, a.y-0.127f*r*up},
            {a.x-0.150f*r*right, a.y+1.960f*r*up},
            {a.x+1.826f*r*right, a.y+1.672f*r*up},
            {a.x+2.737f*r*right, a.y+3.483f*r*up},
            {0.04f*r*right, -0.17f*r*up}};
}

// The GameCube controller's face colours, for Face button colours: GameCube on the Xbox look (pads
// coloured like it): green A, red B, grey X and Y. The GameCube look itself draws the release's HUD
// colours (kGameCubeA, kGameCubeB, kGameCubeItem).
constexpr uint32_t gamecube_colour(int face) {
    constexpr uint32_t colours[] = {0x58BE36FF, 0xE34B49FF, 0xA9ADB1FF, 0xA9ADB1FF};
    return face >= 0 && face < 4 ? colours[face] : 0xFFFFFFFF;
}
// The Xbox look's colours of host button A/B/X/Y: Xbox (green, red, blue, yellow), or with
// Face button colours: GameCube (#584) the GameCube controller's on the same letters
constexpr uint32_t colour(int face, bool gamecube = false) {
    constexpr uint32_t colours[] = {0x58BE36FF, 0xE34B49FF, 0x3B91E5FF, 0xEBC52EFF};
    if (gamecube) return gamecube_colour(face);
    return face >= 0 && face < 4 ? colours[face] : 0xFFFFFFFF;
}

// Packed RGBA, as the game keeps vertex colours. Multiply RGB to retain authored shading and
// animation; keep alpha exactly, including fully transparent glyphs and HUD fade-in/out.
constexpr uint32_t tint(uint32_t rgba, int face, bool gamecube = false) {
    const uint32_t rgb = colour(face, gamecube);
    uint32_t out = rgba & 0xFF;
    for (int shift = 24; shift > 0; shift -= 8) out |= (((rgba >> shift) & 0xFF) * ((rgb >> shift) & 0xFF) / 255) << shift;
    return out;
}

// A cached glyph quad's byte +0x2F uses only bit 0 (coverage glyph: an alpha-font letter that
// takes the text colours; the icon font's RGBA glyphs have it clear). The generated code
// resets that byte on every rebuild, and every reader masks out only its own bits (+0x2C 16-bit
// value, +0x2E page, bit 0 flag — see docs/button-glyphs.md). Record face identity in the spare
// high bits so it follows cached text and save-state restores without a host-side registry.
// Prefix D marks face icons; prefix E marks shoulder icons. Nothing is written until a restyled look
// has been enabled once in the session; that first activation rebuilds each cached text box once.
constexpr uint8_t mark(uint8_t flags, int face) {
    return face >= 0 && face < 4 && !(flags & 0xFE) ? uint8_t(0xD0 | (face << 1) | flags) : flags;
}
constexpr int marked_face(uint8_t flags) { return (flags & 0xF0) == 0xD0 ? (flags >> 1) & 3 : -1; }
constexpr uint8_t mark_shoulder(uint8_t flags, int shoulder) {
    return shoulder >= 0 && shoulder < 4 && !(flags & 0xFE) ? uint8_t(0xE0 | (shoulder << 1) | flags) : flags;
}
constexpr int marked_shoulder(uint8_t flags) { return (flags & 0xF0) == 0xE0 ? (flags >> 1) & 3 : -1; }
constexpr uint8_t mark_cstick(uint8_t flags) { return !(flags & 0xFE) ? uint8_t(0xC0 | flags) : flags; }
constexpr bool marked_cstick(uint8_t flags) { return (flags & 0xF0) == 0xC0; }
constexpr uint8_t mark_start(uint8_t flags) { return !(flags & 0xFE) ? uint8_t(0xB0 | flags) : flags; }
constexpr bool marked_start(uint8_t flags) { return (flags & 0xF0) == 0xB0; }
// Other input glyphs in CKingPic. Prefixes 1..A are unused by the game and the
// existing face/shoulder markers; bit 3 remains available for cached-style tracking.
constexpr uint32_t kInputCharacters[] = {0xE041,0xE045,0xE046,0xE079,0xE07A,0xE07B,0xE07C,
    0xE080,0xE081,0xE082,0xE0A0,0xE0A1,0xE0A2,0xE0A3,0xE0A4,0xE0A5,0xE0A6,0xE0A7,0xE0A8};
constexpr int input_character(uint32_t code) {
    for (int i=0;i<int(std::size(kInputCharacters));++i) if (kInputCharacters[i]==code) return i;
    return -1;
}
constexpr int kParryInput = input_character(0xE0A8);  // the parry prompt's A (a star) in message text
constexpr uint8_t mark_input(uint8_t flags, int index) {
    return index>=0 && index<int(std::size(kInputCharacters)) && !(flags&0xFE)
         ? uint8_t(((index/4+1)<<4) | ((index%4)<<1) | flags) : flags;
}
constexpr int marked_input(uint8_t flags) {
    const int prefix=flags>>4;
    const int index=(prefix-1)*4+((flags>>1)&3);
    return prefix>=1 && prefix<=10 && index<int(std::size(kInputCharacters)) ? index : -1;
}
// Bit 3: the quad's vertices were generated with a restyled look. A change between two restyled
// looks (colours, shapes, shoulder names) is caught by the style signature instead, which
// rebuilds every cached text box once.
constexpr bool styled(uint8_t flags) { return flags & 8; }
constexpr uint8_t rendered(uint8_t flags, bool restyled) { return uint8_t((flags & ~8u) | (restyled ? 8 : 0)); }

// Called before TextBox::DrawSelf checks its cached-vertex valid byte. A live style change must
// invalidate generated vertices as well as identify the face glyphs in the cached quad list.
void prepare_text_box(uint32_t text_box, Cpu* cpu = nullptr);
// Scope the HUD shoulder and face-letter panes while the existing text/RTL hook draws them.
void draw_text_box(Cpu* c, PpcFunc draw);

// Compose the HUD's face-button placement with the existing pane/aspect matrix calculation:
// each restyled face's complete group moves to the spot of the pad button bound to it
// (PromptStyle::spots; by label puts A south, B east, X west and Y north).
void calculate_pane(Cpu* c, PpcFunc calculate);
// Pane::Draw for the CommandGuide cluster (aspect.cpp's hook): with a restyled look its action words
// are drawn after its buttons, so moved groups never cover another button's word.
void draw_pane(Cpu* c, PpcFunc draw);
// Scope the displayed command-guide button set while calculating its layout.
void calculate_parts(Cpu* c, PpcFunc calculate);
// While set on this thread, pane matrix updates are a replay of matrices a calcLayout already made this frame (true N
// logic: t60_ui.cpp redoes the frame's recorded layout matrices on its earlier steps): each cluster keeps the guide
// layout its calcLayout last described (a lone face prompt stays where the game draws it, #1019).
void set_replaying_layouts(bool on);

// a full save state was loaded: forget which text boxes were rebuilt for by label, and rebuild
// texts that bind another process's sheets (savestate.cpp)
void ss_reset();

}  // namespace button_glyphs
