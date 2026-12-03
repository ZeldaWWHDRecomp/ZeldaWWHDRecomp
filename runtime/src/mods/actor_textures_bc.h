// SPDX-License-Identifier: MPL-2.0
// A mod model's pictures in the game's own texture format (a model with "detail": "high", docs/mod-sdk-v3.md "Detailed
// models"): block compressed (BC1 for opaque ones, half a byte a texel; BC3 where the alpha matters, one byte) with a full
// chain of smaller copies, as the game's own skins are. The model converter (tools/story_mods/skinned_actor_model.py) only
// places the result in the model file: compressing a 1024 x 1024 picture takes milliseconds here and half a minute in Python
// on a phone. The surfaces are linear aligned (GX2 tile mode 1), like the port's other textures.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>
namespace actor_textures_bc {
inline constexpr uint32_t kBc1Srgb=0x431,kBc3Srgb=0x433;
struct Surface {
    uint32_t width=0,height=0,format=0,levels=0,pitch=0;  // pitch in 4 x 4 blocks
    std::array<uint32_t,13> mip_offsets{};                // GX2Surface mipOffset
    std::vector<uint8_t> image,mips;
};
// The stored size of a picture (its level 0 and the smaller copies), without compressing it.
size_t stored_bytes(uint32_t width,uint32_t height,bool alpha);
Surface encode(std::span<const uint8_t> rgba,uint32_t width,uint32_t height,bool alpha);
// Back to RGBA8 (level 0), for tests and quality checks.
std::vector<uint8_t> decode(const Surface&);
// The file the converter reads: "WMTX", version 1, count; per picture its name (32 bytes), width, height, format, levels,
// pitch, the 13 offsets, the two sizes; then the data in the same order, each padded to 16 bytes. Little endian.
struct Named {std::string name;Surface surface;};
std::vector<uint8_t> pack(const std::vector<Named>&);
}
