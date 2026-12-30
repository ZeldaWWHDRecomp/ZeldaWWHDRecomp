// SPDX-License-Identifier: MPL-2.0
// enemy_effects.h merge: hand-made sets (no game data).
#include "../src/mods/enemy_effects.h"
#include <cstdio>
#include <cstring>

using enemy_effects::Bytes;
namespace {
int failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failed++; } } while (0)
void be16(Bytes& d, size_t at, unsigned v) { d[at] = uint8_t(v >> 8); d[at + 1] = uint8_t(v); }
void be32(Bytes& d, size_t at, unsigned v) { be16(d, at, v >> 16); be16(d, at + 2, v & 0xFFFF); }
// an effect with one TDB1 block listing `tex`
Bytes effect(unsigned id, std::vector<unsigned> tex) {
    Bytes e(0x20 + 0x20);
    memcpy(e.data(), "JEFFjpa1", 8);
    be32(e, 0x0C, 1);
    e[0x16] = uint8_t(tex.size());
    be16(e, 0x18, id);
    memcpy(&e[0x20], "TDB1", 4);
    be32(e, 0x24, 0x20);
    for (size_t i = 0; i < tex.size(); i++) be16(e, 0x2C + 2 * i, tex[i]);
    return e;
}
Bytes set(std::vector<Bytes> effects, std::vector<const char*> textures) {
    Bytes s(0x20);
    memcpy(s.data(), "JPAC1-00", 8);
    be16(s, 8, unsigned(effects.size()));
    be16(s, 10, unsigned(textures.size()));
    for (const auto& e : effects) s.insert(s.end(), e.begin(), e.end());
    for (const char* name : textures) {
        Bytes t(0x20);
        memcpy(t.data(), "TEX1", 4);
        memcpy(&t[12], name, strlen(name));
        s.insert(s.end(), t.begin(), t.end());
    }
    return s;
}
}

int main() {
    const Bytes room = set({effect(0x8001, {0})}, {"smoke"});
    const Bytes donor = set({effect(0x823A, {1, 0}), effect(0x8001, {0})}, {"smoke", "fire"});
    const Bytes out = enemy_effects::merge(room, {donor}, {0x823A, 0x8001, 0x9999});
    // one effect added; its textures renumbered to the merged table (fire added, smoke shared)
    CHECK(out == set({effect(0x8001, {0}), effect(0x823A, {1, 0})}, {"smoke", "fire"}));
    const Bytes other = set({effect(0x8002, {0})}, {"leaf"});
    CHECK(enemy_effects::merge(other, {donor}, {0x823A}) ==
          set({effect(0x8002, {0}), effect(0x823A, {1, 2})}, {"leaf", "fire", "smoke"}));
    CHECK(enemy_effects::merge(room, {donor}, {0x8001}).empty());  // nothing missing
    CHECK(enemy_effects::merge(Bytes(room.begin(), room.end() - 1), {donor}, {0x823A}).empty());  // truncated
    CHECK(enemy_effects::merge(room, {set({effect(0x823A, {7})}, {"x"})}, {0x823A}).empty());  // bad texture number
    if (!failed) std::printf("enemy_effects: ok\n");
    return failed != 0;
}
