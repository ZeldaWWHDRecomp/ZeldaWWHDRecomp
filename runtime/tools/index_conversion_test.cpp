// Exhaustive equivalence tests for gfxvk::vk::convert_indices (runtime/src/gfx/vulkan/index_conversion.h),
// verifying the ARM64 NEON fast paths against the reference scalar conversion across all primitives,
// index types, restart markers, boundary counts, and unaligned input buffers.
#include "gfx/vulkan/index_conversion.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace {
template<class Read>
void ref_expand(uint32_t prim, uint32_t count, bool indexed, Read read, std::vector<uint32_t>& out) {
  size_t n = indexed ? size_t(count) : 0;
  switch (prim) {
  case 5: n = count > 2 ? size_t(count - 2) * 3 : 0; break;
  case 0x13: n = size_t(count / 4) * 6; break;
  case 0x14: n = count >= 4 ? size_t((count - 2) / 2) * 6 : 0; break;
  case 0x12: n = size_t(count) + 1; break;
  case 1: case 2: case 3: case 4: case 6: break;
  default: throw std::runtime_error("unsupported");
  }
  if (!n && indexed) n = count;
  out.resize(n);
  size_t o = 0;
  if (prim == 5 && count > 2) {
    const auto a = read(0); auto b = read(1);
    for (uint32_t i = 2; i < count; ++i) {
      auto c = read(i);
      out[o++] = a; out[o++] = b; out[o++] = c;
      b = c;
    }
  } else if (prim == 0x13 && count >= 4) {
    for (uint32_t i = 0; i + 3 < count; i += 4) {
      auto a = read(i), b = read(i + 1), c = read(i + 2), d = read(i + 3);
      out[o++] = a; out[o++] = b; out[o++] = c;
      out[o++] = a; out[o++] = c; out[o++] = d;
    }
  } else if (prim == 0x14 && count >= 4) {
    auto a = read(0), b = read(1);
    for (uint32_t i = 2; i + 1 < count; i += 2) {
      auto c = read(i), d = read(i + 1);
      out[o++] = a; out[o++] = b; out[o++] = c;
      out[o++] = b; out[o++] = d; out[o++] = c;
      a = c; b = d;
    }
  } else if (prim == 0x12) {
    for (uint32_t i = 0; i < count; ++i) out[i] = read(i);
    out[count] = read(0);
  } else {
    for (size_t i = 0; i < n; ++i) out[i] = read(uint32_t(i));
  }
}

template<class Word, bool BigEndian, bool Restart>
void ref_convert_words(const void* data, uint32_t prim, uint32_t count,
                       uint32_t marker, std::vector<uint32_t>& out) {
  const auto* bytes = static_cast<const uint8_t*>(data);
  auto read = [&](uint32_t i) {
    Word word;
    std::memcpy(&word, bytes + size_t(i) * sizeof(Word), sizeof(Word));
    if constexpr (BigEndian) {
      if constexpr (sizeof(Word) == 2) word = __builtin_bswap16(word);
      else word = __builtin_bswap32(word);
    }
    uint32_t value = word;
    if constexpr (Restart) if (value == marker) return UINT32_MAX;
    return value;
  };
  ref_expand(prim, count, true, read, out);
}

void ref_convert(const void* data, uint32_t prim, uint32_t count,
                 uint32_t type, bool restart, uint32_t marker,
                 std::vector<uint32_t>& out) {
  if (!data) {
    ref_expand(prim, count, false, [](uint32_t i) { return i; }, out);
    return;
  }
  if (!count && prim != 0x12) {
    ref_expand(prim, count, true, [](uint32_t) -> uint32_t {
      throw std::runtime_error("unexpected read");
    }, out);
    return;
  }
  switch (type) {
  case 0:
    if (restart) ref_convert_words<uint16_t, false, true>(data, prim, count, marker, out);
    else ref_convert_words<uint16_t, false, false>(data, prim, count, marker, out);
    break;
  case 1:
    if (restart) ref_convert_words<uint32_t, false, true>(data, prim, count, marker, out);
    else ref_convert_words<uint32_t, false, false>(data, prim, count, marker, out);
    break;
  case 4:
    if (restart) ref_convert_words<uint16_t, true, true>(data, prim, count, marker, out);
    else ref_convert_words<uint16_t, true, false>(data, prim, count, marker, out);
    break;
  case 9:
    if (restart) ref_convert_words<uint32_t, true, true>(data, prim, count, marker, out);
    else ref_convert_words<uint32_t, true, false>(data, prim, count, marker, out);
    break;
  default:
    throw std::runtime_error("unsupported index type");
  }
}
}  // namespace

int main() {
  std::vector<uint8_t> buf(512 * 4 + 16);
  uint32_t seed = 0x12345678u;
  for (size_t i = 0; i < buf.size(); ++i) {
    seed = seed * 1664525u + 1013904223u;
    buf[i] = uint8_t(seed >> 24);
  }
  // Seed restart markers across both 16-bit and 32-bit lanes and alignments.
  for (size_t i = 0; i < 128; i += 7) {
    buf[i * 2] = 0xFF; buf[i * 2 + 1] = 0xFF;
  }
  for (size_t i = 3; i < 128; i += 11) {
    buf[i * 2] = 0x12; buf[i * 2 + 1] = 0x34;
  }
  for (size_t i = 5; i < 128; i += 13) {
    buf[i * 4 + 0] = 0xFF; buf[i * 4 + 1] = 0xFF; buf[i * 4 + 2] = 0xFF; buf[i * 4 + 3] = 0xFF;
  }

  const uint32_t prims[] = {1, 2, 3, 4, 5, 6, 0x12, 0x13, 0x14};
  const uint32_t types[] = {0, 1, 4, 9};
  const uint32_t counts[] = {0, 1, 2, 3, 4, 5, 7, 8, 9, 12, 15, 16, 17, 23, 24, 31, 32, 33, 63, 64, 65, 255, 300};
  const uint32_t markers[] = {0xFFFFu, 0x1234u, 0xFFFFFFFFu};

  std::vector<uint32_t> ref, got;
  uint64_t cases = 0;

  // Non-indexed conversion (data == nullptr)
  for (uint32_t prim : prims) {
    for (uint32_t count : counts) {
      ref_convert(nullptr, prim, count, 0, false, 0, ref);
      gfxvk::vk::convert_indices(nullptr, prim, count, 0, false, 0, got);
      if (ref != got) {
        std::fprintf(stderr, "non-indexed mismatch prim=%u count=%u\n", prim, count);
        return 1;
      }
      ++cases;
    }
  }

  // Indexed conversion: all primitives, index types, restart flags, markers, and alignments
  for (uint32_t prim : prims) {
    for (uint32_t type : types) {
      for (uint32_t count : counts) {
        for (int restart = 0; restart <= 1; ++restart) {
          for (uint32_t marker : markers) {
            for (size_t align = 0; align < 4; ++align) {
              const void* ptr = buf.data() + align;
              ref_convert(ptr, prim, count, type, restart != 0, marker, ref);
              gfxvk::vk::convert_indices(ptr, prim, count, type, restart != 0, marker, got);
              if (ref != got) {
                std::fprintf(stderr, "mismatch prim=%u type=%u count=%u restart=%d marker=%X align=%zu\n",
                             prim, type, count, restart, marker, align);
                return 1;
              }
              ++cases;
            }
          }
        }
      }
    }
  }

  // Error handling checks
  bool threwType = false;
  try { gfxvk::vk::convert_indices(buf.data(), 4, 6, 99, false, 0, got); } catch (const std::runtime_error&) { threwType = true; }
  assert(threwType);
  bool threwPrim = false;
  try { gfxvk::vk::convert_indices(buf.data(), 0x77, 6, 4, false, 0, got); } catch (const std::runtime_error&) { threwPrim = true; }
  assert(threwPrim);

  std::printf("index_conversion_test: %llu cases passed\n", (unsigned long long)cases);
  return 0;
}
