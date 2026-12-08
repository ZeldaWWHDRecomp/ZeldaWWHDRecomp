// SPDX-License-Identifier: MPL-2.0
#pragma once
// A mod stage's pictures as the game's own are stored (docs/mod-stages.md, "Packed pictures"): BC1 for one without
// transparent parts, BC3 with, every smaller size, in the game's tiling (GX2 tile mode 4). The encoder is the slow kind
// (every split of a block's colours along their main axis, then a search around the best ends), as a picture is packed
// once and looked at often; the stage cache keeps the result.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace picture_packer {
inline constexpr uint32_t kVersion = 1;  // the encoder's: a change of it packs every picture again (the recipe names it)
inline constexpr uint32_t kBc1 = 0x31, kBc3 = 0x33, kSrgb = 0x400;
inline constexpr uint32_t kMaxSide = 4096;  // a packed picture's side (stage_builder.py MAX_PACKED_SIDE; the game's own room pictures reach 4096)

struct Packed {
    uint32_t width = 0, height = 0, format = 0, levels = 0, tile_mode = 0, swizzle = 0, alignment = 0, pitch = 0;
    std::array<uint32_t, 13> mip_offsets{};
    std::vector<uint8_t> image, mips;
};
// What packing costs the full-size picture.
struct Loss {
    float psnr = 0;     // dB over red, green and blue (99: no difference)
    float texel = 0;    // the colour difference that one texel in a hundred exceeds (OKLab, times 100)
    float block = 0;    // the same for the average colour of a block of 4 x 4: where blocks show in a soft shade
    bool visible = false;
};
// srgb: the picture's colours are for the eye (a colour texture of the game); else its numbers count as they are.
// Empty (levels 0) when the size isn't one a room picture may have (64..4096 wide by 64, 8..4096 high by 8).
Packed pack(std::span<const uint8_t> rgba, uint32_t width, uint32_t height, bool srgb, unsigned threads = 0);
// a level of a packed picture as RGBA8 (0: the full size)
std::vector<uint8_t> unpack(const Packed& p, uint32_t level = 0);
Loss loss(std::span<const uint8_t> rgba, const Packed& p);
inline bool has_alpha(std::span<const uint8_t> rgba) {
    for (size_t i = 3; i < rgba.size(); i += 4)
        if (rgba[i] < 255) return true;
    return false;
}
// the file stage_builder.py reads (read_packed)
std::vector<uint8_t> file(const Packed& p, const Loss& l);
}
