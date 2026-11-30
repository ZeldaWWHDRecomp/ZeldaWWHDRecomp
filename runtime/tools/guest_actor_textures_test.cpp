// SPDX-License-Identifier: MPL-2.0
// guest_actor_textures: the "actor_textures" manifest section, the Obj_Magmarock floe admission and Kyjim mapping,
// the per-draw re-bind after the native material refresh, and the shared refresh hook (native_texture_refresh).
#include "mods/guest_actor_textures.h"
#include "mods/guest_actor_textures_manifest.h"
#include "mods/native_texture_refresh.h"
#include "runtime.h"
#include <cassert>
#include <cstring>
#include <map>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
void log_msg(const char*, ...) {}
namespace G = guest_actor_textures;
namespace T = story_actor_textures;
namespace {
constexpr uint32_t A = 0x20000000, Heap = A + 0x800, Start = 0x20010000, Size = 0x8000, M = Start + 0x100, Mat = Start + 0x400,
                   Refs = Start + 0x800, Fmdl = 0x20020000, Res = 0x20021000, Str = 0x20030000, Orig = 0x20040000, Vt = 0x10145B38;
bool texture_ok = true;
unsigned bindings = 0, fail_after = ~0u;
void map(uint32_t p, uint32_t n) {
#ifdef _WIN32
    assert(VirtualAlloc(mem::ptr(p), n, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
#else
    assert(mmap(mem::ptr(p), n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != MAP_FAILED);
#endif
}
void rel(uint32_t at, uint32_t target) { st32(at, target - at); }
uint32_t str_next = Str;
uint32_t str(const char* s) {const uint32_t at = str_next; std::memcpy(mem::ptr(at), s, std::strlen(s) + 1); str_next += 64; return at;}
uint32_t original(unsigned m) { return Orig + (m < 6 ? 0 : 0x100); }
void fixture(uint32_t params) {
    std::memset(mem::ptr(A), 0, 0x50000);
    str_next = Str;
    st32(A + 4, 77); st16(A + 8, 0x2A); st16(A + 0xE, 0x2A); st8(A + 0xC, 1); st32(A + 0xB0, params); st32(A + 0xB4, 0x1002C330);
    st32(A + 0xF4, Heap); st32(Heap + 0xC, Vt); st32(Vt + 0x5C, 0x02755280); st32(Vt + 0x6C, 0x02755298); st32(Vt + 0x64, 0x02755288);
    st32(Heap + 0x1C, Start); st32(Heap + 0x20, Size);
    st32(A + 0x408, M); st32(M + 0x14, Fmdl); st16(M + 0x2A, 12); st32(M + 0x34, Mat);
    st32(Fmdl, 0x464D444C); rel(Fmdl + 4, str("kyjim_00"));
    st32(Orig, 0x46544558); st32(Orig + 0x100, 0x46544558); st32(Orig + 0x200, 0x46544558);
    const uint32_t yogan03 = str("k_yogan03"), yogan01 = str("k_yogan01"), yogan04 = str("k_yogan04");
    static const char* suffix[6] = {"", "_2_", "_3_", "_4_", "_5_", "_6_"};
    for (unsigned m = 0; m < 12; ++m) {
        const uint32_t mat = Mat + m * 0x3C, r = Res + m * 0x100, names = r + 0x80, refs = Refs + m * 8;
        st32(mat, r); st32(mat + 0x2C, refs); st32(r, 0x464D4154); st8(r + 0x11, 2);
        rel(r + 4, str((std::string(m < 6 ? "k_yuganj_0308_00_lambert2_v" : "k_yuganj_0308_00_lambert3_v") + suffix[m % 6]).c_str()));
        rel(r + 0x28, names); rel(names, m < 6 ? yogan03 : yogan01); rel(names + 4, original(m)); rel(names + 8, yogan04); rel(names + 12, Orig + 0x200);
        st32(refs, original(m)); st32(refs + 4, Orig + 0x200);
    }
}
bool all_refs(uint32_t ftex, uint32_t second = 0) {for (unsigned m = 0; m < 12; ++m) if (ld32(Refs + m * 8) != (ftex ? ftex : original(m)) || ld32(Refs + m * 8 + 4) != (second ? second : Orig + 0x200)) return false; return true;}
void native_refresh_both() {for (unsigned m = 0; m < 12; ++m) {st32(Refs + m * 8, original(m)); st32(Refs + m * 8 + 4, Orig + 0x200);}}
void native_refresh() {for (unsigned m = 0; m < 12; ++m) st32(Refs + m * 8, original(m));}
std::map<uint32_t, void (*)(Cpu*)> hooks;
unsigned originals = 0, observed = 0;
uint32_t observed_model = 0;
void original_call(Cpu* c, uint32_t f) {assert(f == 0x027F50F8); ++originals; c->r[3] = 0x1234;}
void observer(Cpu* c, uint32_t model) {++observed; observed_model = model; c->r[3] = 9;}
}  // namespace
namespace story_actor_textures {
bool cached(Cpu*, uint32_t token, Texture& out) {if (!texture_ok || token < 5 || token > 7) return false; out = {}; out.ftex = 0x60000000 + (token - 5) * 0x1000; return true;}
bool cached_ready(uint32_t token, Texture& out) {return cached(nullptr, token, out);}
bool bind(const Binding& b, const Texture& t) {
    if (bindings >= fail_after || !G::binding_valid(b)) return false;
    ++bindings;
    st32(ld32(ld32(b.model + 0x34) + b.material * 0x3C + 0x2C) + b.slot * 4, t.ftex);
    return true;
}
}  // namespace story_actor_textures
int main() {
    // ---- the manifest section ----
    {
        using mods::json::parse;
        std::vector<G::ManifestTexture> out; std::string why;
        assert(G::parse(parse("{}"), out, why) && out.empty());
        assert(G::parse(parse(R"({"actor_textures":[{"id":"floe-ice","png":"assets/floe_ice.png","target":"Obj_Magmarock"}]})"), out, why) &&
               out.size() == 1 && out[0].id == "floe-ice" && out[0].png == "assets/floe_ice.png" && out[0].sampler == 0);
        assert(G::parse(parse(R"({"actor_textures":[{"id":"tint","png":"assets/t.png","target":"Obj_Magmarock","sampler":"_a1"}]})"), out, why) && out[0].sampler == 1);
        for (const char* bad : {R"({"actor_textures":[]})", R"({"actor_textures":{}})", R"({"actor_textures":["x"]})",
                                R"({"actor_textures":[{"id":"Floe","png":"assets/a.png","target":"Obj_Magmarock"}]})",
                                R"({"actor_textures":[{"id":"floe","png":"assets/../a.png","target":"Obj_Magmarock"}]})",
                                R"({"actor_textures":[{"id":"floe","png":"a.png","target":"Obj_Magmarock"}]})",
                                R"({"actor_textures":[{"id":"floe","png":"assets/a.jpg","target":"Obj_Magmarock"}]})",
                                R"({"actor_textures":[{"id":"floe","png":"assets/a.png","target":"Obj_Tsubo"}]})",
                                R"({"actor_textures":[{"id":"floe","png":"assets/a.png","target":"Obj_Magmarock","slot":1}]})",
                                R"({"actor_textures":[{"id":"floe","png":"assets/a.png","target":"Obj_Magmarock","sampler":"_a2"}]})",
                                R"({"actor_textures":[{"id":"a","png":"assets/a.png","target":"Obj_Magmarock"},{"id":"a","png":"assets/b.png","target":"Obj_Magmarock"}]})",
                                R"({"actor_textures":[{"id":"a","png":"assets/a.png","target":"Obj_Magmarock"},{"id":"b","png":"assets/a.png","target":"Obj_Magmarock"},{"id":"c","png":"assets/a.png","target":"Obj_Magmarock"},{"id":"d","png":"assets/a.png","target":"Obj_Magmarock"},{"id":"e","png":"assets/a.png","target":"Obj_Magmarock"}]})"})
            assert(!G::parse(parse(bad), out, why) && out.empty() && !why.empty());
    }
    // ---- the shared refresh hook: original first, then each observer; the caller's registers come back ----
    {
        auto owner = [](uint32_t a) {return hooks.count(a) ? std::string("port") : std::string();};
        auto replace = [](uint32_t a, void (*f)(Cpu*)) {hooks[a] = f;};
        assert(!native_texture_refresh::install(owner, replace));  // nothing configured
        native_texture_refresh::configure(original_call);
        assert(native_texture_refresh::add(observer) && native_texture_refresh::add(observer));
        assert(native_texture_refresh::available(owner) && native_texture_refresh::install(owner, replace) && native_texture_refresh::installed());
        assert(native_texture_refresh::install(owner, replace) && hooks.size() == 1 && native_texture_refresh::available(owner));
        Cpu c{}; c.r[3] = M;
        hooks.at(0x027F50F8)(&c);
        assert(originals == 1 && observed == 1 && observed_model == M && c.r[3] == 0x1234);
    }
    // ---- declarations ----
    map(0x10144000, 0x4000); map(A, 0x50000);
    std::string why;
    assert(!G::declared());
    assert(G::declare("rime", "floe-ice", "Obj_Magmarock", 0, 5, why) && G::declare("rime", "other", "Obj_Magmarock", 0, 6, why) && G::declare("rime", "floe-tint", "Obj_Magmarock", 1, 7, why) && G::declared());
    assert(!G::declare("rime", "floe-ice", "Obj_Magmarock", 0, 7, why) && !G::declare("rime", "x", "Obj_Tsubo", 0, 7, why) && !G::declare("rime", "y", "Obj_Magmarock", 0, 0, why) && !G::declare("rime", "z", "Obj_Magmarock", 2, 7, why));
    const size_t mark = G::checkpoint(); assert(G::declare("rime", "temp", "Obj_Magmarock", 0, 8, why)); G::rollback(mark); assert(G::checkpoint() == mark);
    Cpu c{};
    // ---- admission: a floe in its create window binds _a0 of all 12 materials; _a1 untouched ----
    fixture(0x00F10E00);
    assert(G::bind(&c, "rime", A, "floe-ice") == G::kBound && bindings == 12 && all_refs(0x60000000) && G::active() == 1);
    assert(G::bind(&c, "rime", A, "floe-ice") == G::kBound && G::active() == 1);       // again in the window: same binding
    assert(G::bind(&c, "rime", A, "other") == G::kBusy);                                 // another texture on the same instance
    // per draw: the native refresh restores the originals; the observer binds again while the instance verifies
    native_refresh(); G::refreshed(&c, M); assert(all_refs(0x60000000) && G::active() == 1);
    native_refresh(); G::refreshed(&c, M + 4); assert(all_refs(0) && G::active() == 1);    // another model: untouched
    st32(A + 4, 78); native_refresh(); G::refreshed(&c, M); assert(all_refs(0) && G::active() == 0);  // a new process: forgotten
    // ---- the second sampler: _a1 alongside _a0 on one instance, both re-bound per draw ----
    fixture(0x00F10E00); bindings = 0;
    assert(G::bind(&c, "rime", A, "floe-tint") == G::kBound && bindings == 12 && all_refs(0, 0x60002000));
    assert(G::bind(&c, "rime", A, "floe-ice") == G::kBound && bindings == 36 && all_refs(0x60000000, 0x60002000) && G::active() == 1);
    native_refresh_both(); G::refreshed(&c, M); assert(all_refs(0x60000000, 0x60002000));
    assert(G::bind(&c, "rime", A, "other") == G::kBusy);
    G::state_loaded();
    // ---- refusals ----
    fixture(0x00F10F00); assert(G::bind(&c, "rime", A, "floe-ice") == G::kBound); G::state_loaded(); assert(G::active() == 0);
    native_refresh(); G::refreshed(&c, M); assert(all_refs(0));                             // a full-state load forgets
    fixture(0x00F10E00); assert(G::bind(&c, "other-mod", A, "floe-ice") == G::kUnknownTexture && all_refs(0));
    assert(G::bind(&c, "rime", A, "missing") == G::kUnknownTexture);
    fixture(0x00000E00); assert(G::bind(&c, "rime", A, "floe-ice") == G::kNotAdmitted && all_refs(0));  // a game magma rock
    fixture(0x00F10E00); st16(A + 8, 0x2B); assert(G::bind(&c, "rime", A, "floe-ice") == G::kNotAdmitted);
    fixture(0x00F10E00); st32(A + 0xB4, 0x1002C334); assert(G::bind(&c, "rime", A, "floe-ice") == G::kNotAdmitted);
    fixture(0x00F10E00); st8(A + 0xC, 2); assert(G::bind(&c, "rime", A, "floe-ice") == G::kOutsideWindow && all_refs(0));
    fixture(0x00F10E00); st32(A + 0x408, 0); assert(G::bind(&c, "rime", A, "floe-ice") == G::kOutsideWindow);
    fixture(0x00F10E00); st32(Heap + 0x20, 0x100); assert(G::bind(&c, "rime", A, "floe-ice") == G::kLayoutMismatch);  // model outside its own heap
    fixture(0x00F10E00); st32(Vt + 0x5C, 0); assert(G::bind(&c, "rime", A, "floe-ice") == G::kLayoutMismatch);
    fixture(0x00F10E00); st16(M + 0x2A, 11); assert(G::bind(&c, "rime", A, "floe-ice") == G::kLayoutMismatch);
    fixture(0x00F10E00); rel(Fmdl + 4, str("obm_kotubo1")); assert(G::bind(&c, "rime", A, "floe-ice") == G::kLayoutMismatch);
    fixture(0x00F10E00); rel(Res + 3 * 0x100 + 4, str("k_yuganj_0308_00_lambert2_v_7_")); assert(G::bind(&c, "rime", A, "floe-ice") == G::kLayoutMismatch && all_refs(0));
    fixture(0x00F10E00); rel(Res + 9 * 0x100 + 0x80 + 8, str("ZAtoon")); assert(G::bind(&c, "rime", A, "floe-ice") == G::kLayoutMismatch && all_refs(0));
    fixture(0x00F10E00); st8(Res + 0x11, 3); assert(G::bind(&c, "rime", A, "floe-ice") == G::kLayoutMismatch);
    fixture(0x00F10E00); texture_ok = false; assert(G::bind(&c, "rime", A, "floe-ice") == G::kTextureUnavailable && all_refs(0)); texture_ok = true;
    // a refusal half-way through rolls back the slots already written
    fixture(0x00F10E00); bindings = 0; fail_after = 5; assert(G::bind(&c, "rime", A, "floe-ice") == G::kLayoutMismatch && all_refs(0) && G::active() == 0); fail_after = ~0u;
    // the owner verifier answers only for the instance being bound
    T::Binding stray{A, 77, 1, 1, M, 0, 0, Res, Orig, Start + 0x9C, Start + Size, true};
    assert(!G::binding_valid(stray));
    // a deleted instance's slot (same address, another process now) is reused
    fixture(0x00F10E00); assert(G::bind(&c, "rime", A, "floe-ice") == G::kBound); st32(A + 4, 2000);
    assert(G::bind(&c, "rime", A, "floe-ice") == G::kBound && G::active() == 1);
    return 0;
}
