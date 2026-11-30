// guest_ptr_test: gabi.h's is_guest / ArgPack in a game unit built and linked as setup builds the decomp version
// (tools/decomp_build/test_guest_ptr.py). A decompiled function passed by name to a guest call (as d_a_npc_bj1's
// static initializer passes its record constructor to __construct_array, 028EFFD0) must reach the guest as its WWHD
// address, never as its host address: #178, where the Linux decomp build (zig: a non-PIE image at 16 MB) passed
// 05760CB0, the constructor's host address, and the game stopped with "indirect branch to unknown address".
#include "gabi.h"
#include <cstdio>
#include <cstdlib>

static u32 record_ctor(void* p) { return gabi::ea(p); }
static gabi::HostFn record_ctor_reg((const void*)record_ctor, 0x021FA534u);

extern "C" __attribute__((visibility("default"))) int wwhd_guest_ptr_check() {
    int bad = 0;
    static Cpu cpu{};
    gabi::ArgPack a{&cpu};
    a.put(record_ctor);  // a function passed by name, as the units' `ext` wrappers pass it
    if (cpu.r[3] != 0x021FA534u) std::printf("function passed by name reached the guest as %08X, not 021FA534\n", cpu.r[3]), bad++;
    if (gabi::is_guest((const void*)record_ctor)) std::printf("host function %p counts as a guest address\n", (const void*)record_ctor), bad++;
    static const char literal[] = "a host string literal";
    if (gabi::is_guest(literal)) std::printf("host literal %p counts as a guest address\n", (const void*)literal), bad++;
    static int host_static;
    if (gabi::is_guest(&host_static)) std::printf("host static %p counts as a guest address\n", (const void*)&host_static), bad++;
    void* heap = std::malloc(16);
    if (gabi::is_guest(heap)) std::printf("host heap block %p counts as a guest address\n", heap), bad++;
    std::free(heap);
    // what ea() must keep wrapping: a NULL guest object's member (d_a_npc_pf1 reads mArcName at 0x7E6) and the window
    if (!gabi::is_guest((const void*)0x7E6)) std::printf("a NULL guest object's member is not a guest address\n"), bad++;
    if (!gabi::is_guest(PPC_MEM_BASE + 0x10465DB0u)) std::printf("the guest window is not a guest address\n"), bad++;
    std::printf("image at %p: %s\n", (const void*)record_ctor, bad ? "FAILED" : "ok");
    return bad;
}
