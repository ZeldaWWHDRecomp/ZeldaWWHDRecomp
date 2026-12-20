#pragma once
#include "../../exception_report.h"
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>
#if defined(__ARM_NEON) || defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace gfxvk::vk {
// Emit the same uint32 stream as the original draw conversion. Native guest
// indices remain on their existing upload path; this helper owns no GPU state.
template<class Read>
void expand_indices(uint32_t prim, uint32_t count, bool indexed,
                    Read read, std::vector<uint32_t>& out) {
  size_t n = indexed ? size_t(count) : 0;
  switch (prim) {
  case 5: n = count > 2 ? size_t(count - 2) * 3 : 0; break;
  case 0x13: n = size_t(count / 4) * 6; break;
  case 0x14: n = count >= 4 ? size_t((count - 2) / 2) * 6 : 0; break;
  case 0x12: n = size_t(count) + 1; break;
  case 1: case 2: case 3: case 4: case 6: break;
  default: exception_report::raise("unsupported Vulkan primitive");
  }
  // Preserve the original empty-conversion indexed fallback (short fan).
  if (!n && indexed) n = count;
  out.resize(n);
  size_t o = 0;
  if (prim == 5 && count > 2) {
    const auto a = read(0); auto b = read(1);
    for (uint32_t i = 2; i < count; ++i) {
      auto c = read(i); out[o++] = a; out[o++] = b; out[o++] = c; b = c;
    }
  } else if (prim == 0x13 && count >= 4) {
    for (uint32_t i = 0; i + 3 < count; i += 4) {
      auto a = read(i), b = read(i+1), c = read(i+2), d = read(i+3);
      out[o++] = a; out[o++] = b; out[o++] = c;
      out[o++] = a; out[o++] = c; out[o++] = d;
    }
  } else if (prim == 0x14 && count >= 4) {
    auto a = read(0), b = read(1);
    for (uint32_t i = 2; i + 1 < count; i += 2) {
      auto c = read(i), d = read(i+1);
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
void convert_index_words(const void* data, uint32_t prim, uint32_t count,
                         uint32_t marker, std::vector<uint32_t>& out) {
  const auto* bytes = static_cast<const uint8_t*>(data);
  auto read = [&](uint32_t i) {
    Word word; std::memcpy(&word, bytes + size_t(i) * sizeof(Word), sizeof(Word));
    if constexpr (BigEndian) {
      if constexpr (sizeof(Word) == 2) word = __builtin_bswap16(word);
      else word = __builtin_bswap32(word);
    }
    uint32_t value = word;
    if constexpr (Restart) if (value == marker) return UINT32_MAX;
    return value;
  };
#if defined(__ARM_NEON) || defined(__aarch64__)
  // NEON fast paths for direct index streams (points/lines/triangles/strips/line-loop) and quads.
  if (prim == 1 || prim == 2 || prim == 3 || prim == 4 || prim == 6 || prim == 0x12) {
    const size_t n = (prim == 0x12) ? size_t(count) + 1 : size_t(count);
    out.resize(n);
    uint32_t* dst = out.data();
    uint32_t i = 0;
    if constexpr (sizeof(Word) == 2) {
      const uint32x4_t vMarker = vdupq_n_u32(marker);
      const uint32x4_t vMax = vdupq_n_u32(UINT32_MAX);
      for (; i + 8 <= count; i += 8) {
        uint8x16_t raw = vld1q_u8(bytes + size_t(i) * 2);
        if constexpr (BigEndian) raw = vrev16q_u8(raw);
        uint16x8_t v = vreinterpretq_u16_u8(raw);
        uint32x4_t lo = vmovl_u16(vget_low_u16(v));
        uint32x4_t hi = vmovl_high_u16(v);
        if constexpr (Restart) {
          lo = vbslq_u32(vceqq_u32(lo, vMarker), vMax, lo);
          hi = vbslq_u32(vceqq_u32(hi, vMarker), vMax, hi);
        }
        vst1q_u32(dst + i, lo);
        vst1q_u32(dst + i + 4, hi);
      }
    } else if constexpr (sizeof(Word) == 4) {
      if constexpr (!BigEndian && !Restart) {
        if (count) std::memcpy(dst, bytes, size_t(count) * 4);
        i = count;
      } else {
        const uint32x4_t vMarker = vdupq_n_u32(marker);
        const uint32x4_t vMax = vdupq_n_u32(UINT32_MAX);
        for (; i + 8 <= count; i += 8) {
          uint8x16_t r0 = vld1q_u8(bytes + size_t(i) * 4);
          uint8x16_t r1 = vld1q_u8(bytes + size_t(i + 4) * 4);
          if constexpr (BigEndian) {
            r0 = vrev32q_u8(r0);
            r1 = vrev32q_u8(r1);
          }
          uint32x4_t v0 = vreinterpretq_u32_u8(r0);
          uint32x4_t v1 = vreinterpretq_u32_u8(r1);
          if constexpr (Restart) {
            v0 = vbslq_u32(vceqq_u32(v0, vMarker), vMax, v0);
            v1 = vbslq_u32(vceqq_u32(v1, vMarker), vMax, v1);
          }
          vst1q_u32(dst + i, v0);
          vst1q_u32(dst + i + 4, v1);
        }
      }
    }
    for (; i < count; ++i) dst[i] = read(i);
    if (prim == 0x12) dst[count] = read(0);
    return;
  }
  if (prim == 0x13 && count >= 4) {
    const size_t n = size_t(count / 4) * 6;
    out.resize(n);
    uint32_t* dst = out.data();
    size_t o = 0;
    uint32_t i = 0;
    const uint32x4_t vMarker = vdupq_n_u32(marker);
    const uint32x4_t vMax = vdupq_n_u32(UINT32_MAX);
    auto emit_quad = [&](uint32x4_t q) {
      if constexpr (Restart) q = vbslq_u32(vceqq_u32(q, vMarker), vMax, q);
      const uint32_t a = vgetq_lane_u32(q, 0);
      const uint32_t b = vgetq_lane_u32(q, 1);
      const uint32_t c = vgetq_lane_u32(q, 2);
      const uint32_t d = vgetq_lane_u32(q, 3);
      dst[o + 0] = a; dst[o + 1] = b; dst[o + 2] = c;
      dst[o + 3] = a; dst[o + 4] = c; dst[o + 5] = d;
      o += 6;
    };
    if constexpr (sizeof(Word) == 2) {
      for (; i + 8 <= count; i += 8) {
        uint8x16_t raw = vld1q_u8(bytes + size_t(i) * 2);
        if constexpr (BigEndian) raw = vrev16q_u8(raw);
        uint16x8_t v = vreinterpretq_u16_u8(raw);
        emit_quad(vmovl_u16(vget_low_u16(v)));
        emit_quad(vmovl_high_u16(v));
      }
    } else if constexpr (sizeof(Word) == 4) {
      for (; i + 4 <= count; i += 4) {
        uint8x16_t raw = vld1q_u8(bytes + size_t(i) * 4);
        if constexpr (BigEndian) raw = vrev32q_u8(raw);
        emit_quad(vreinterpretq_u32_u8(raw));
      }
    }
    for (; i + 3 < count; i += 4) {
      auto a = read(i), b = read(i + 1), c = read(i + 2), d = read(i + 3);
      dst[o++] = a; dst[o++] = b; dst[o++] = c;
      dst[o++] = a; dst[o++] = c; dst[o++] = d;
    }
    return;
  }
#endif
  expand_indices(prim, count, true, read, out);
}
inline void convert_indices(const void* data, uint32_t prim, uint32_t count,
                            uint32_t type, bool restart, uint32_t marker,
                            std::vector<uint32_t>& out) {
  if (!data) {
    expand_indices(prim, count, false, [](uint32_t i) { return i; }, out);
    return;
  }
  // Empty indexed conversions never invoked the original reader, except
  // line-loop closure, which still reads index zero when count is zero.
  if (!count && prim != 0x12) {
    expand_indices(prim, count, true, [](uint32_t) -> uint32_t {
      exception_report::raise("unsupported index type");
    }, out);
    return;
  }
#define WWHD_INDEX_CASE(T, W, BE) case T: \
  if (restart) convert_index_words<W, BE, true>(data, prim, count, marker, out); \
  else convert_index_words<W, BE, false>(data, prim, count, marker, out); break
  switch (type) {
    WWHD_INDEX_CASE(0, uint16_t, false);
    WWHD_INDEX_CASE(1, uint32_t, false);
    WWHD_INDEX_CASE(4, uint16_t, true);
    WWHD_INDEX_CASE(9, uint32_t, true);
    default: exception_report::raise("unsupported index type");
  }
#undef WWHD_INDEX_CASE
}
} // namespace gfxvk::vk
