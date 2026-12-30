// SPDX-License-Identifier: MPL-2.0
#include "enemy_effects.h"
#include <algorithm>
#include <cstring>

namespace enemy_effects {
namespace {

constexpr size_t kHeader = 0x20, kTexture = 0x20;
uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint16_t be16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }
void put16(uint8_t* p, uint16_t v) { p[0] = uint8_t(v >> 8); p[1] = uint8_t(v); }

// An effect: a 0x20-byte header (block count at 0x0C, texture count at 0x16, id at 0x18) and its blocks
// (magic, size). TDB1 lists, from its 12th byte, which of the set's textures the effect uses.
struct Effect {
    uint16_t id;
    std::span<const uint8_t> bytes;
};
struct Set {
    std::vector<Effect> effects;
    std::vector<std::span<const uint8_t>> textures;  // "TEX1" entries: the texture's name
};

bool parse(std::span<const uint8_t> d, Set& out) {
    if (d.size() < kHeader || memcmp(d.data(), "JPAC1-00", 8)) return false;
    const unsigned effects = be16(&d[8]), textures = be16(&d[10]);
    size_t p = kHeader;
    for (unsigned i = 0; i < effects; i++) {
        if (p + kHeader > d.size()) return false;
        size_t q = p + kHeader;
        for (uint32_t b = be32(&d[p + 0x0C]); b; b--) {
            if (q + 12 > d.size()) return false;
            const uint32_t n = be32(&d[q + 4]);
            if (n < 12 || n > d.size() - q) return false;
            q += n;
        }
        out.effects.push_back({be16(&d[p + 0x18]), d.subspan(p, q - p)});
        p = q;
    }
    for (unsigned i = 0; i < textures; i++, p += kTexture) {
        if (p + kTexture > d.size() || memcmp(&d[p], "TEX1", 4)) return false;
        out.textures.push_back(d.subspan(p, kTexture));
    }
    return true;
}

// the effect with its texture numbers changed from `from`'s table to `to`'s, which gains what it lacks
bool retexture(Bytes& effect, const Set& from, std::vector<std::span<const uint8_t>>& to) {
    const unsigned count = effect[0x16];
    size_t q = kHeader;
    for (uint32_t b = be32(&effect[0x0C]); b; b--, q += be32(&effect[q + 4])) {
        if (memcmp(&effect[q], "TDB1", 4)) continue;
        if (12 + 2 * size_t(count) > be32(&effect[q + 4])) return false;
        for (unsigned i = 0; i < count; i++) {
            uint8_t* at = &effect[q + 12 + 2 * i];
            const unsigned old = be16(at);
            if (old >= from.textures.size()) return false;
            const auto name = from.textures[old].subspan(12);
            const auto found = std::find_if(to.begin(), to.end(), [&](std::span<const uint8_t> t) {
                return std::equal(name.begin(), name.end(), t.begin() + 12);
            });
            put16(at, uint16_t(found - to.begin()));
            if (found == to.end()) to.push_back(from.textures[old]);
        }
    }
    return true;
}

}

Bytes merge(std::span<const uint8_t> room, const std::vector<std::span<const uint8_t>>& donors,
            const std::vector<uint16_t>& ids) {
    Set set;
    if (!parse(room, set)) return {};
    std::vector<Set> from(donors.size());
    for (size_t i = 0; i < donors.size(); i++)
        if (!parse(donors[i], from[i])) from[i] = {};
    std::vector<std::span<const uint8_t>> textures = set.textures;
    std::vector<Bytes> added;
    for (uint16_t id : ids) {
        const auto has = [id](const Effect& e) { return e.id == id; };
        if (std::any_of(set.effects.begin(), set.effects.end(), has)) continue;
        for (const Set& donor : from) {
            const auto e = std::find_if(donor.effects.begin(), donor.effects.end(), has);
            if (e == donor.effects.end()) continue;
            Bytes copy(e->bytes.begin(), e->bytes.end());
            if (retexture(copy, donor, textures)) added.push_back(std::move(copy));
            break;
        }
    }
    if (added.empty()) return {};
    Bytes out(room.begin(), room.begin() + kHeader);
    put16(&out[8], uint16_t(set.effects.size() + added.size()));
    put16(&out[10], uint16_t(textures.size()));
    for (const auto& e : set.effects) out.insert(out.end(), e.bytes.begin(), e.bytes.end());
    for (const auto& e : added) out.insert(out.end(), e.begin(), e.end());
    for (const auto& t : textures) out.insert(out.end(), t.begin(), t.end());
    return out;
}

}
