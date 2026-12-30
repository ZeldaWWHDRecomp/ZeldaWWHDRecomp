// SPDX-License-Identifier: MPL-2.0
// The game side of enemy_effects.h.
#include "enemy_effects.h"
#include "item_icons.h"
#include "guest_addr.h"
#include "runtime.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>

namespace enemy_effects {
namespace {

// dPa_control_c::createRoomScene(data): r3 the particle control, r4 the room's set
const uint32_t CreateRoomScene = GC(0x025A7C30);

// The room-set ids of the enemies a mod or the editor can place (from their actors' effect calls):
// Wizzrobe, Darknut and Moblin, rat bomb, Bubble, Stalfos, Poe, Armos Knight, Floormaster.
const std::vector<uint16_t> kIds = {
    0x8238, 0x823A, 0x823B, 0x823C, 0x823D, 0x8280, 0x8282, 0x8283, 0x8284, 0x8287, 0x8288, 0x8289,
    0x8058, 0x8061, 0x81B4, 0x81B5, 0x8188, 0x8122, 0x8123, 0x8124, 0x8179, 0x817A, 0x817B, 0x817E,
    0x82EE, 0x8445, 0x81AE, 0x81AF, 0x81B0, 0x809E};

std::string g_path;
uint32_t g_buffer = 0, g_size = 0;
void (*g_original)(Cpu*, uint32_t) = nullptr;
std::vector<Bytes> g_sets;  // the game's room sets, smallest first
std::once_flag g_read;

// the files embedded in a BFRES (its twelfth index group)
void read_sets(const Bytes& d) {
    auto u32 = [&](size_t p) -> uint32_t {
        if (p + 4 > d.size()) throw std::runtime_error("truncated particle file");
        return uint32_t(d[p]) << 24 | uint32_t(d[p + 1]) << 16 | uint32_t(d[p + 2]) << 8 | d[p + 3];
    };
    auto rel = [&](size_t p) { return size_t(int64_t(p) + int32_t(u32(p))); };
    const size_t group = rel(0x20 + 11 * 4);
    for (uint32_t i = 1, n = u32(group + 4); i <= n; i++) {
        const size_t entry = group + 8 + 16 * size_t(i), name = rel(entry + 8), file = rel(entry + 12);
        const size_t start = rel(file), size = u32(file + 4);
        if (name + 6 > d.size() || start > d.size() || size > d.size() - start) throw std::runtime_error("bad particle file");
        if (!memcmp(&d[name], "Pscene", 6)) g_sets.emplace_back(d.begin() + start, d.begin() + start + size);
    }
    std::sort(g_sets.begin(), g_sets.end(), [](const Bytes& a, const Bytes& b) { return a.size() < b.size(); });
}

void load() {
    try {
        std::ifstream f(g_path, std::ios::binary);
        if (!f) throw std::runtime_error(g_path + " can't be read");
        const Bytes packed((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        const auto files = item_icons::read_sarc(item_icons::yaz0_decode(packed));
        read_sets(files.at("Particle.bfres"));
    } catch (const std::exception& e) {
        LOG("[mods] enemy effects unavailable: %s", e.what());
        g_sets.clear();
    }
}

// The bytes of the set at `at`: its header's counts say where it ends.
std::span<const uint8_t> guest_set(uint32_t at) {
    const uint8_t* p = mem::ptr(at);
    for (const Bytes& s : g_sets)
        if (!memcmp(p, s.data(), std::min<size_t>(s.size(), 0x40)) && !memcmp(p, s.data(), s.size())) return {p, s.size()};
    return {};
}

void create_room_scene(Cpu* c) {
    std::call_once(g_read, load);
    const std::span<const uint8_t> room = c->r[4] ? guest_set(c->r[4]) : std::span<const uint8_t>{};
    if (!room.empty()) {
        std::vector<std::span<const uint8_t>> donors(g_sets.begin(), g_sets.end());
        const Bytes merged = merge(room, donors, kIds);
        if (!merged.empty() && merged.size() <= g_size) {
            memcpy(mem::ptr(g_buffer), merged.data(), merged.size());
            c->r[4] = g_buffer;
            LOG("[mods] enemy effects: %u added to this room's effects (%zu -> %zu bytes)",
                unsigned(merged[9] | merged[8] << 8) - unsigned(room[9] | room[8] << 8), room.size(), merged.size());
        }
    }
    g_original(c, CreateRoomScene);
}

}

bool install(const std::string& particle_szs, void (*original)(Cpu*, uint32_t),
             const std::function<std::string(uint32_t)>& owner,
             const std::function<void(uint32_t, void (*)(Cpu*))>& replace) {
    const char* off = std::getenv("WWHD_ENEMY_EFFECTS");  // =0: the room's own effects only (comparisons)
    if ((off && *off == '0') || !original || !owner(CreateRoomScene).empty()) return false;
    const uint32_t buffer = mem::runtime_alloc(kBufferBytes, 16);
    if (!buffer) return false;
    g_path = particle_szs;
    g_buffer = buffer;
    g_size = kBufferBytes;
    g_original = original;
    replace(CreateRoomScene, create_room_scene);
    return true;
}

}
