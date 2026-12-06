#pragma once
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace guestmods::hud {
inline constexpr uint32_t kMaxTextureDimension=2048;
inline constexpr size_t kMaxTextureBytes=16*1024*1024;
struct Pixels { uint32_t width=0,height=0; std::vector<uint8_t> rgba; };
// Throws a bounded, path-free diagnostic on malformed or oversized input.
Pixels decode_png(std::span<const uint8_t> bytes);
// A mod stage's packed room picture (docs/mod-stages.md "Packed pictures"): up to 4096 a side, the PNG up to 32 MiB.
inline constexpr uint32_t kMaxRoomPictureDimension=4096;
inline constexpr size_t kMaxRoomPictureFile=32*1024*1024;
Pixels decode_room_png(std::span<const uint8_t> bytes);
// The caller supplies its own package or per-mod Data root, never a guest path.
Pixels load_png(const std::filesystem::path& root,const std::string& relative);
}
