// SPDX-License-Identifier: MPL-2.0
#pragma once
// The bytes a picture of the package takes in a room's archive (stage_builder.py override_textures), for the stage check.
#include <algorithm>
#include <bit>
#include <cstdint>

namespace mod_stages {
// The picture as it is: linear aligned RGBA8, levels above 0 padded to powers of two and a 64-texel pitch, every level
// 256-byte aligned; image and smaller sizes 8 KiB aligned.
inline uint64_t override_bytes(uint32_t w, uint32_t h) {
    if (!w || !h || w > 4096 || h > 4096) return 0;
    uint64_t total = uint64_t((w + 63) / 64 * 64) * h * 4 + 0x2000, mips = 0;
    const unsigned levels = unsigned(std::bit_width(std::max(w, h)));
    for (unsigned k = 1; k < levels; ++k) {
        const uint32_t lw = std::bit_ceil(std::max(1u, w >> k)), lh = std::bit_ceil(std::max(1u, h >> k));
        mips = (mips + 255) / 256 * 256 + uint64_t((lw + 63) / 64 * 64) * lh * 4;
    }
    return total + mips + 0x2000;
}
// The picture packed (picture_packer.h): blocks of 4 x 4 texels of 8 bytes (16 with transparent parts) in macro tiles of
// 32 x 16 blocks; a level smaller than one, and those after it, in tiles of 8 x 8 blocks.
inline uint64_t packed_bytes(uint32_t w, uint32_t h, bool alpha) {
    if (!w || !h || w > 4096 || h > 4096) return 0;
    const uint64_t block = alpha ? 16 : 8;
    uint64_t total = 0, mips = 0;
    bool macro = true;
    const unsigned levels = unsigned(std::bit_width(std::max(w, h)));
    for (unsigned k = 0; k < levels; ++k) {
        uint32_t lw = std::max(1u, w >> k), lh = std::max(1u, h >> k);
        if (k) lw = std::bit_ceil(lw), lh = std::bit_ceil(lh);
        uint32_t bw = (lw + 3) / 4, bh = (lh + 3) / 4;
        if (k && (bw < 32 || bh < 16)) macro = false;
        bw = macro ? (bw + 31) / 32 * 32 : (bw + 7) / 8 * 8, bh = macro ? (bh + 15) / 16 * 16 : (bh + 7) / 8 * 8;
        const uint64_t size = bw * bh * block, align = macro ? 32 * 16 * block : 256;
        if (!k) total = size;
        else mips = (mips + align - 1) / align * align + size;
    }
    return total + mips + 2 * 0x2000;
}
}
