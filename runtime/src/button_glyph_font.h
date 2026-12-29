// Compose shoulder captions from the player's actual HUD font; no font data is shipped.
#pragma once
#include <array>
#include <cstdint>
#include <vector>
#include <span>

namespace button_glyphs {

// The composed button atlas: 256x3072 RGBA, linear, in 20 rows of 64x64 cells and then 14 of 128x128
// (the GameCube rows, drawn on the same 64-unit grid but sharp at the HUD's sizes), two to a row. Column
// 0 is the framed/disc version (dialog icons), column 1 the bare one (HUD panes, which have their
// own button pictures). Rows: 0-3 L1 R1 L2 R2, 4-7 LB RB LT RT (for the game's L R ZL ZR), 8-11 the
// PlayStation shapes for A B X Y in colour, 12-15 the same shapes without colour, 16-18 A1 A2 A3,
// 19 unused, 20-23 GameCube face buttons, 24-27 GameCube shoulders, 28 C-stick, 29 Start, 30 the
// GameCube HUD cluster's A with its ring, 31 its Z level (outside the cluster), 32 the parry A's star
// with the cluster's ring, 33 without (the floating prompt). Row 32's column 1 is the star's text badge. The GameCube rows
// 20-27 hold the HUD pictures in column 0 and the message-text badges in column 1
// (kGameCubeBadgeColumn); the C-stick and Start rows are badges in both.
constexpr int numbered_row(int shoulder) { return shoulder; }
constexpr int xbox_row(int shoulder) { return 4 + shoulder; }
constexpr int shape_row(int face, bool colour) { return (colour ? 8 : 12) + face; }
constexpr int item_name_row(int item_button) { return 16 + item_button; }  // 0 X (A1), 1 Y (A2), 2 R (A3)
constexpr int kGameCubeFirstRow = 20;  // rows 20-33: the GameCube look's
constexpr int kAtlasRows = 34;
constexpr int atlas_cell_size(int row) { return row < kGameCubeFirstRow ? 64 : 128; }
constexpr int atlas_row_top(int row) {
    return row < kGameCubeFirstRow ? row*64 : kGameCubeFirstRow*64 + (row - kGameCubeFirstRow)*128;
}
constexpr int kAtlasWidth = 256, kAtlasHeight = atlas_row_top(kAtlasRows);
constexpr int gamecube_row(int face) { return 20 + face; }
constexpr int gamecube_shoulder_row(int shoulder) { return 24 + shoulder; }
constexpr int gamecube_cstick_row() { return 28; }
constexpr int gamecube_start_row() { return 29; }
constexpr int gamecube_ring_row() { return 30; }
constexpr int gamecube_flat_z_row() { return 31; }
constexpr int gamecube_star_row(bool ring) { return ring ? 32 : 33; }

// Atlas cell of a composed label/shape, as the quad's texture coordinates (+0x18..+0x24).
struct Cell { float u0, v0, u1, v1; };
constexpr Cell atlas_cell(int row, bool frame) {
    const int size = atlas_cell_size(row), x = frame ? 0 : size, y = atlas_row_top(row);
    return {float(x) / kAtlasWidth, float(y) / kAtlasHeight, float(x + size) / kAtlasWidth, float(y + size) / kAtlasHeight};
}

// atlas_quad's `frame` argument for a GameCube badge: column 1
constexpr bool kGameCubeBadgeColumn = false;

// Native nw::font::Glyph records for L, R, 1, 2, B, T, A, 3, X, Y, Z, S (0x18 bytes each). Empty
// means unsupported/not ready.
constexpr int kAtlasGlyphs = 12;
// `gamecube`: also the GameCube rows (kGameCubeFirstRow on), the costly part; without them their
// cells stay empty. `stand_in`: the font's record for a character it lacks (GetGlyph of U+FFFF);
// a letter matching it gets the stroke letter in the GameCube cells.
std::vector<uint8_t> button_atlas(const std::array<uint32_t, kAtlasGlyphs>& glyphs, bool gamecube = true,
                                  uint32_t stand_in = 0);

std::vector<uint8_t> keycap_pixels(std::span<const uint32_t> records);

// The game draws the atlas as linear colour into an sRGB target, which brightens it (a #58BE36 A
// showed as #9FE07F): the GameCube cells store their colours linearised, so they show as drawn.
uint32_t sheet_colour(uint32_t rgba);

}  // namespace button_glyphs
