// SPDX-License-Identifier: MPL-2.0
// Switches and memo helpers for the Metal renderer's per-draw CPU paths.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdlib>

namespace gfx::mtlmemo {

// Default-on switch: unset, empty or any nonzero integer enables it.
inline bool env_on(const char* v) { return !v || !*v || std::atoi(v) != 0; }

// Memo switch; WWHD_MTL_CPU_MEMO=0 overrides all families.
inline bool memo_on(const char* name) {
    const char* master = std::getenv("WWHD_MTL_CPU_MEMO");
    return (!master || !*master || std::atoi(master) != 0) && env_on(std::getenv(name));
}

// Direct-mapped memo table; N is a power of two. Callers check tags.
template <typename Entry, size_t N>
struct DirectMemo {
    static_assert(N && (N & (N - 1)) == 0, "memo table size must be a power of two");
    Entry entries[N];
    Entry& slot(size_t i) { return entries[i & (N - 1)]; }
};

// One-entry memo of the last key/value, checked before a slower lookup.
template <typename Key, typename Value>
struct LastMemo {
    bool valid = false;
    Key key{};
    Value value{};
    const Value* find(const Key& k) const { return valid && key == k ? &value : nullptr; }
    void put(const Key& k, const Value& v) { key = k; value = v; valid = true; }
};

// Memo entries compare stored epochs; bump when their cache is cleared.
struct MemoEpoch {
    uint32_t value = 0;
    void bump() { ++value; }
    bool matches(uint32_t e) const { return e == value; }
};

// Shader program hashes, cached per address and revalidated once per frame.
struct ProgramHashMemo {
    struct Entry {
        uint32_t addr = 0, size = 0;
        uint64_t hash = 0, frame = ~0ull;
    };
    DirectMemo<Entry, 1024> cache;
    template <typename HashFn>
    uint64_t get(uint32_t addr, uint32_t size, uint64_t frame, HashFn&& hash) {
        Entry& e = cache.slot((addr >> 8) ^ (addr >> 18));
        if (e.addr == addr && e.size == size && e.frame == frame) return e.hash;
        e.addr = addr; e.size = size; e.frame = frame;
        return e.hash = hash(addr, size);
    }
};

}  // namespace gfx::mtlmemo
