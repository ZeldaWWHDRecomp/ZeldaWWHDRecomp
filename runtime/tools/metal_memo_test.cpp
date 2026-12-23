// Metal memo helpers and switches (gfx/metal_memo.h): flags, hash collisions, view epochs.
#include "gfx/metal_memo.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
// portable environment edits (no setenv/unsetenv on Windows)
void set_env(const char* key, const char* value) {
#ifdef _WIN32
    _putenv_s(key, value ? value : "");
#else
    if (value) setenv(key, value, 1); else unsetenv(key);
#endif
}
}

int main() {
    using namespace gfx::mtlmemo;

    assert(env_on(nullptr) && env_on("") && env_on("1") && env_on("-1"));
    assert(!env_on("0") && !env_on("00") && !env_on("false"));

    const char* const flags[] = {"WWHD_MTL_MEMO_FETCH", "WWHD_MTL_MEMO_SAMPLER", "WWHD_MTL_MEMO_VIEW",
                                 "WWHD_MTL_MEMO_TARGET", "WWHD_MTL_MEMO_PIPELINE", "WWHD_MTL_MEMO_RESERVE"};
    const char* const master = "WWHD_MTL_CPU_MEMO";
    for (auto* f : flags) { set_env(f, nullptr); assert(memo_on(f)); }
    for (auto* f : flags) {
        set_env(f, "0");
        for (auto* g : flags) assert(memo_on(g) == (g != f));
        set_env(f, "1");
        assert(memo_on(f));
        set_env(f, nullptr);
    }
    set_env(master, "0");
    for (auto* f : flags) { set_env(f, "1"); assert(!memo_on(f)); set_env(f, nullptr); }
    set_env(master, "2");
    set_env(flags[2], "0");
    assert(!memo_on(flags[2]) && memo_on(flags[3]));
    set_env(flags[2], nullptr);
    set_env(master, nullptr);
    for (auto* f : flags) assert(memo_on(f));

    // program hash: hits per tag/frame, misses on change or collision
    ProgramHashMemo memo;
    int calls = 0;
    auto hash = [&](uint32_t addr, uint32_t size) {
        ++calls;
        return (uint64_t(addr) << 32) ^ uint64_t(size) ^ (uint64_t(calls) << 48);
    };
    assert((((0x40100u >> 8) ^ (0x40100u >> 18)) & 1023) == 0);  // collides with address 0
    const uint64_t h0 = memo.get(0x1000, 0x40, 7, hash);
    assert(calls == 1 && memo.get(0x1000, 0x40, 7, hash) == h0 && calls == 1);
    const uint64_t hs = memo.get(0x1000, 0x44, 7, hash);
    assert(calls == 2 && hs != h0);
    const uint64_t hf = memo.get(0x1000, 0x44, 8, hash);
    assert(calls == 3 && hf != hs);
    const uint64_t hc = memo.get(0x40100, 0x40, 6, hash);
    assert(calls == 4 && memo.get(0x40100, 0x40, 6, hash) == hc && calls == 4);
    memo.get(0, 0x40, 6, hash);  // evicts the colliding entry
    assert(calls == 5 && memo.get(0x40100, 0x40, 6, hash) != hc && calls == 6);

    // one-entry memo: key hit, other keys miss
    LastMemo<uint64_t, uint32_t> last;
    assert(!last.find(7));
    last.put(7, 42);
    assert(last.find(7) && *last.find(7) == 42 && !last.find(8));

    // view memo: entries miss after the epoch bumps
    struct ViewEntry { uint32_t epoch = 0; bool valid = false; uint64_t value = 0; };
    DirectMemo<ViewEntry, 4> views;
    MemoEpoch epoch;
    views.slot(0) = {epoch.value, true, 0xABCD};
    assert(views.slot(4).valid && epoch.matches(views.slot(4).epoch));
    epoch.bump();
    assert(!epoch.matches(views.slot(0).epoch));

    std::printf("metal_memo: okay\n");
    return 0;
}
