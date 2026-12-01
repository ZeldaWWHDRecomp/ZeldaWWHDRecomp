// SPDX-License-Identifier: MPL-2.0
// guest_actor_textures: the "actor_textures" manifest section, the Obj_Magmarock floe admission and Kyjim mapping,
// the per-draw re-bind after the native material refresh, and the shared refresh hook (native_texture_refresh).
#include "mods/guest_actor_textures.h"
#include "mods/guest_actor_textures_manifest.h"
#include "mods/native_texture_refresh.h"
#include "runtime.h"
#include <array>
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
std::vector<std::string> logs;
void log_msg(const char* f, ...) {
    char b[1024];
    va_list a;
    va_start(a, f);
    std::vsnprintf(b, sizeof b, f, a);
    va_end(a);
    logs.push_back(b);
}
// the log lines (since the last clear) that contain every one of the parts
size_t logged(std::initializer_list<const char*> parts) {
    size_t n = 0;
    for (const auto& l : logs) {
        bool all = true;
        for (const char* p : parts) all = all && l.find(p) != std::string::npos;
        n += all;
    }
    return n;
}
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
// ---- a mod-stage piece: Htoge1 (one model, htoge1: lambert15_v h_kkika01, lambert17_v h_xkikai5) or Htobi1 (two
// models, htobi1: one material os_body2) ----
constexpr uint32_t M2 = Start + 0x1000, Mat2 = Start + 0x1400, Refs2 = Start + 0x1800, Fmdl2 = 0x20022000, Orig2 = 0x20044000;
std::string stage_mod, stage_id;
bool stage_query(std::string& mod, std::string& id) {if (stage_mod.empty()) return false; mod = stage_mod; id = stage_id; return true;}
void piece_model(uint32_t model, uint32_t fmdl, uint32_t mats, uint32_t res, uint32_t refs, const char* fmdl_name,
                 std::initializer_list<const char*> textures, uint32_t orig) {
    st32(model + 0x14, fmdl); st16(model + 0x2A, uint16_t(textures.size())); st32(model + 0x34, mats);
    st32(fmdl, 0x464D444C); rel(fmdl + 4, str(fmdl_name));
    unsigned m = 0;
    for (const char* t : textures) {
        const uint32_t mat = mats + m * 0x3C, r = res + m * 0x100, names = r + 0x80, ref = refs + m * 8, o = orig + m * 0x100;
        st32(o, 0x46544558);
        st32(mat, r); st32(mat + 0x2C, ref); st32(r, 0x464D4154); st8(r + 0x10, 1); st8(r + 0x11, 1);
        rel(r + 4, str("lambert_v")); rel(r + 0x28, names); rel(names, str(t)); rel(names + 4, o);
        st32(ref, o);
        ++m;
    }
}
void piece_fixture(bool shutter = false) {
    std::memset(mem::ptr(A), 0, 0x50000);
    str_next = Str;
    st32(A + 4, 501); st8(A + 0xC, 1);
    st32(A + 0xF4, Heap); st32(Heap + 0xC, Vt); st32(Vt + 0x5C, 0x02755280); st32(Vt + 0x6C, 0x02755298); st32(Vt + 0x64, 0x02755288);
    st32(Heap + 0x1C, Start); st32(Heap + 0x20, Size);
    if (!shutter) {
        st16(A + 8, 0x7A); st32(A + 0xB4, 0x100407C4); st32(A + 0x3B4, M);
        piece_model(M, Fmdl, Mat, Res, Refs, "htoge1", {"h_kkika01", "h_xkikai5"}, Orig);
    } else {
        st16(A + 8, 0x70); st32(A + 0xB4, 0x1003CA3C); st32(A + 0x3B4, M); st32(A + 0x3B8, M2);
        piece_model(M, Fmdl, Mat, Res, Refs, "htobi1", {"os_body2"}, Orig);
        piece_model(M2, Fmdl2, Mat2, Res + 0x800, Refs2, "htobi1", {"os_body2"}, Orig2);
    }
}
bool piece_refs(uint32_t spikes, uint32_t mask = 0) {return ld32(Refs) == (spikes ? spikes : Orig) && ld32(Refs + 8) == (mask ? mask : Orig + 0x100);}
std::map<uint32_t, void (*)(Cpu*)> create_hooks;
unsigned creates = 0;
uint32_t create_status = 4;
void create_call(Cpu* c, uint32_t f) {assert(f == 0x025D4C70); ++creates; c->r[3] = create_status;}
}  // namespace
namespace story_actor_textures {
bool cached(Cpu*, uint32_t token, Texture& out) {if (!texture_ok || token < 5 || token > 12) return false; out = {}; out.ftex = 0x60000000 + (token - 5) * 0x1000; return true;}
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
                                R"({"actor_textures":[{"id":"a","png":"assets/a.png","target":"Obj_Magmarock"},{"id":"a","png":"assets/b.png","target":"Obj_Magmarock"}]})"})
            assert(!G::parse(parse(bad), out, why) && out.empty() && !why.empty());
        // the mod-stage pieces: an actor name or a mod-stage kind, a texture (default the piece's first), a stage scope
        const char* stages = R"("stages":[{"id":"rime"},{"id":"vault"}])";
        auto with = [&](const std::string& entries) {return parse(std::string("{") + stages + R"(,"actor_textures":)" + entries + "}");};
        assert(G::parse(with(R"([{"id":"lift","png":"assets/l.png","target":"moving_platform"}])"), out, why, "obs") && out[0].target == "Hmlif" &&
               out[0].texture == "V_me_lift" && out[0].scope_mod == "obs" && out[0].scope_id.empty() && G::automatic(out[0].target));
        assert(G::parse(with(R"([{"id":"grate","png":"assets/g.png","target":"Hami1","texture":"h_pb04","stage":"vault"}])"), out, why, "obs") &&
               out[0].texture == "h_pb04" && out[0].scope_mod == "obs" && out[0].scope_id == "vault");
        assert(G::parse(with(R"([{"id":"door","png":"assets/d.png","target":"shutter","texture":"h_pb01","stage":"other-pkg/hall"}])"), out, why, "obs") &&
               out[0].target == "Htobi3" && out[0].scope_mod == "other-pkg" && out[0].scope_id == "hall");
        assert(G::parse(parse(R"({"actor_textures":[{"id":"a","png":"assets/a.png","target":"beamos","texture":"h_bee_me2","stage":"*"}]})"), out, why, "theme") &&
               out[0].target == "Hmos1" && out[0].scope_mod == "*");
        assert(G::parse(with(R"([{"id":"a","png":"assets/a.png","target":"rising_stairs"},{"id":"b","png":"assets/a.png","target":"light_bridge"},{"id":"c","png":"assets/a.png","target":"Htobi1"},{"id":"d","png":"assets/a.png","target":"drop_ladder"},{"id":"e","png":"assets/a.png","target":"big_gate"},{"id":"f","png":"assets/a.png","target":"spike_wall"},{"id":"g","png":"assets/a.png","target":"blade_trap"},{"id":"h","png":"assets/a.png","target":"elevator"}])"), out, why, "obs") && out.size() == 8);
        for (const char* bad : {R"([{"id":"a","png":"assets/a.png","target":"shutter"}])",                                  // several actors: texture needed
                                R"([{"id":"a","png":"assets/a.png","target":"Hmlif","texture":"e3"}])",                       // a mask texture
                                R"([{"id":"a","png":"assets/a.png","target":"Hmlif","texture":"ZAtoon"}])",
                                R"([{"id":"a","png":"assets/a.png","target":"shutter","texture":"V_me_lift"}])",
                                R"([{"id":"a","png":"assets/a.png","target":"Hmlif","sampler":"_a0"}])",
                                R"([{"id":"a","png":"assets/a.png","target":"Obj_Magmarock","stage":"rime"}])",
                                R"([{"id":"a","png":"assets/a.png","target":"Obj_Magmarock","texture":"k_yogan03"}])",
                                R"([{"id":"a","png":"assets/a.png","target":"Hmlif","stage":"nowhere"}])",                  // not this package's stage
                                R"([{"id":"a","png":"assets/a.png","target":"Hmlif","stage":"Bad/Name"}])",
                                R"([{"id":"a","png":"assets/a.png","target":"Hmlif","stage":3}])",
                                R"([{"id":"a","png":"assets/a.png","target":"moving_platform"},{"id":"b","png":"assets/b.png","target":"Hmlif"}])",  // same texture, same scope
                                R"([{"id":"a","png":"assets/a.png","target":"Hmlif","texture":7}])"})
            assert(!G::parse(with(bad), out, why, "obs") && out.empty() && !why.empty());
        // without stages of its own the package names the stage
        assert(!G::parse(parse(R"({"actor_textures":[{"id":"a","png":"assets/a.png","target":"Hmlif"}]})"), out, why, "theme") && why.find("stage") != std::string::npos);
        assert(G::parse(parse(R"({"actor_textures":[{"id":"a","png":"assets/a.png","target":"Hmlif","stage":"obs/rime"}]})"), out, why, "theme") && out[0].scope_mod == "obs");
        // nine entries are too many
        std::string nine = "[";
        for (int i = 0; i < 9; ++i) nine += std::string(i ? "," : "") + R"({"id":"t)" + std::to_string(i) + R"(","png":"assets/a.png","target":"Hmlif","stage":"s)" + std::to_string(i) + R"("})";
        assert(!G::parse(with(nine + "]"), out, why, "obs"));
        // every target's textures are distinct and each target resolves by its name
        for (const auto& t : G::kTargets) {
            const G::Target* r = nullptr; std::string tex, reason;
            assert(G::resolve_target(t.name, "", r, tex, reason) && r == &t && tex == t.textures[0]);
            assert(t.vtable && t.proc && t.model_count >= 1 && t.model_count <= 2 && t.models[0].field >= 0x3AC && t.bytes > t.models[t.model_count - 1].field);
        }
        // the push blocks: one process (Obj_Movebox), told apart by the model of the type's archive; each by its
        // decoration variant's name
        for (const auto& [kind, actor, texture] : std::vector<std::array<const char*, 3>>{
                 {"crate", "Kkiba", "k_taru02"}, {"black_block", "osiBLK0", "Txm_mblk01"}, {"golden_box", "Hbox2", "V_Kbox"}, {"mossy_block", "Ecube", "Ecube"}}) {
            const G::Target* r = nullptr; std::string tex, reason;
            assert(G::resolve_target(kind, "", r, tex, reason) && std::string(r->name) == actor && tex == texture && r->proc == 0x2B && r->models[0].field == 0x418);
        }
        assert(G::parse(parse(R"({"stages":[{"id":"rime"}],"actor_textures":[{"id":"stud","png":"assets/stud.png","target":"mossy_block"}]})"), out, why, "obs") &&
               out[0].target == "Ecube" && out[0].texture == "Ecube" && out[0].scope_mod == "obs");
        std::set<std::string> models;
        for (const auto& t : G::kTargets)
            if (t.proc == 0x2B) assert(models.insert(t.models[0].names[0]).second);  // a model names one target
        assert(models.size() == 4);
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
    map(0x10144000, 0x4000); map(A, 0x50000); map(0x101F0000, 0x10000);  // the actor queue (empty) a state load walks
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
    // ---- the mod-stage pieces: bound by the port in their create window, only in a mod stage in scope ----
    G::state_loaded();
    assert(!G::pieces_declared());
    assert(G::declare_piece("obs", "spikes", "Htoge1", "h_kkika01", "obs", "", 8, why) && G::pieces_declared());
    assert(G::declare_piece("obs", "vault-spikes", "Htoge1", "h_kkika01", "obs", "vault", 9, why));        // first declared wins in the vault
    assert(G::declare_piece("obs", "door", "Htobi1", "os_body2", "obs", "rime", 10, why));
    assert(G::declare_piece("theme", "spikes", "Htoge1", "h_kkika01", "*", "", 11, why));                  // another mod: refused where obs binds
    assert(!G::declare_piece("obs", "mask", "Htoge1", "h_xkikai5", "obs", "", 12, why));                    // a mask texture
    assert(!G::declare_piece("obs", "bad", "Nope", "h_kkika01", "obs", "", 12, why));
    assert(!G::declare_piece("obs", "spikes", "Htoge1", "h_kkika01", "obs", "", 12, why));                  // duplicate id
    assert(!G::declare_piece("obs", "x", "Htoge1", "h_kkika01", "*", "rime", 12, why));
    assert(G::bind(&c, "obs", A, "spikes") == G::kUnknownTexture);                                          // the port binds pieces, not the mod
    G::set_stage_query(stage_query);
    bindings = 0;
    piece_fixture(); stage_mod.clear(); G::created(&c, A); assert(piece_refs(0) && G::active() == 0);      // a game stage: never
    piece_fixture(); stage_mod = "obs"; stage_id = "rime"; G::created(&c, A);
    assert(piece_refs(0x60003000) && bindings == 1 && G::active() == 1);                                    // only h_kkika01, mask untouched
    G::created(&c, A); assert(bindings == 1 && G::active() == 1);                                           // once per instance
    st32(Refs, Orig); G::refreshed(&c, M); assert(piece_refs(0x60003000));                                 // re-bound per draw
    st32(Refs, Orig); G::refreshed(&c, M + 4); assert(piece_refs(0));                                      // another model untouched
    st32(A + 0xB4, 0x100407C8); st32(Refs, Orig); G::refreshed(&c, M); assert(piece_refs(0) && G::active() == 0);  // no longer verifies
    G::state_loaded();
    piece_fixture(); stage_id = "vault"; G::created(&c, A); assert(piece_refs(0x60003000) && G::active() == 1);  // obs's first entry in scope
    G::state_loaded();
    piece_fixture(); stage_mod = "other"; stage_id = "hall"; G::created(&c, A); assert(piece_refs(0x60006000)); // theme's "*" elsewhere
    G::state_loaded();
    // refusals: outside the window, the audit's process facts, the model or its materials
    stage_mod = "obs"; stage_id = "rime";
    piece_fixture(); st8(A + 0xC, 2); G::created(&c, A); assert(piece_refs(0) && G::active() == 0);
    piece_fixture(); st32(A + 0xB4, 0x1003CA3C); G::created(&c, A); assert(piece_refs(0) && G::active() == 0);
    piece_fixture(); st16(A + 8, 0x7B); G::created(&c, A); assert(piece_refs(0));
    piece_fixture(); rel(Fmdl + 4, str("htoge2")); G::created(&c, A); assert(piece_refs(0));
    piece_fixture(); st16(M + 0x2A, 3); G::created(&c, A); assert(piece_refs(0));
    piece_fixture(); rel(Res + 0x80, str("h_kkika02")); G::created(&c, A); assert(piece_refs(0) && G::active() == 0);  // texture not found
    piece_fixture(); st8(Res + 0x10, 2); G::created(&c, A); assert(piece_refs(0));
    piece_fixture(); st32(Heap + 0x20, 0x100); G::created(&c, A); assert(piece_refs(0) && G::active() == 0);
    piece_fixture(); texture_ok = false; G::created(&c, A); assert(piece_refs(0) && G::active() == 0); texture_ok = true;
    // two models (the double shutter's halves): both bound, each re-bound on its own refresh
    piece_fixture(true); G::created(&c, A);
    assert(ld32(Refs) == 0x60005000 && ld32(Refs2) == 0x60005000 && G::active() == 1);
    st32(Refs2, Orig2); G::refreshed(&c, M2); assert(ld32(Refs2) == 0x60005000);
    st32(A + 0x3B8, M); st32(Refs, Orig); G::refreshed(&c, M); assert(ld32(Refs) == Orig && G::active() == 0);  // a model swapped: forgotten
    G::state_loaded();
    // a full-state load: the pieces restored from it (already drawing, past their create window) are found in the actor
    // queue at the first draw and bound at their own model's refresh; in a game stage, or with another model, nothing
    piece_fixture(); st8(A + 0xC, 2); st32(0x101F3328, 0x101F4000); st32(0x101F4008, 0); st32(0x101F400C, A);
    G::state_loaded(); stage_mod.clear(); G::refreshed(&c, M); assert(piece_refs(0) && G::active() == 0);
    G::state_loaded(); stage_mod = "obs"; G::refreshed(&c, M + 4); assert(piece_refs(0) && G::active() == 0);
    G::refreshed(&c, M); assert(piece_refs(0x60003000) && G::active() == 1);
    st32(Refs, Orig); G::refreshed(&c, M); assert(piece_refs(0x60003000));
    G::state_loaded(); st32(A + 4, 502); G::refreshed(&c, M + 4); G::refreshed(&c, M); assert(G::active() == 1);  // a new process at that place: bound as found
    st32(0x101F3328, 0); G::state_loaded();
    // the log: every texture in scope that never bound gets a line with the reason when Link leaves the stage (or a state
    // loads), lines about one texture are limited per visit (a spike room must not hide the others), losses are logged
    {
        stage_mod = "obs"; stage_id = "rime";
        logs.clear();
        piece_fixture(); G::created(&c, A);                                       // spikes bound; the door never created
        assert(logged({"pictures in scope", "obs:spikes (Htoge1 h_kkika01)", "obs:door (Htobi1 os_body2)"}) == 1);
        assert(logged({"obs:spikes: Htoge1", "bound in obs/rime"}) == 1);
        stage_mod.clear(); piece_fixture(); st32(A + 4, 600); G::created(&c, A);  // Link leaves: the summary
        assert(logged({"obs:door: Htobi1 never bound in obs/rime: no instance was created"}) == 1);
        assert(logged({"obs:spikes: Htoge1 bound 1 time(s) in obs/rime"}) == 1);
        assert(logged({"theme:spikes: Htoge1 never bound in obs/rime", "refused: the instance shows obs's pictures"}) == 1);  // "*": in scope, obs first
        G::state_loaded();
        // refused: the texture name not in the model; the reason is logged at once and in the summary
        logs.clear(); stage_mod = "obs";
        piece_fixture(); rel(Res + 0x80, str("h_kkika02")); G::created(&c, A);
        assert(logged({"obs:spikes: Htoge1", "not bound: the texture name is not in its model"}) == 1 && G::active() == 0);
        G::state_loaded();
        assert(logged({"obs:spikes: Htoge1 never bound in obs/rime: 1 instance(s) created, refused: the texture name is not in its model"}) == 1);
        // refused by the audit's process facts and by an unaudited model name
        logs.clear();
        piece_fixture(); st32(A + 0xB4, 0x1003CA3C); G::created(&c, A);
        assert(logged({"obs:spikes", "not bound: the audit's process facts do not hold", "vtable 1003CA3C (audited 100407C4)"}) == 1);
        piece_fixture(); st32(A + 4, 601); rel(Fmdl + 4, str("htoge2")); G::created(&c, A);
        assert(logged({"obs:spikes", "not bound: its model is not the audited one"}) == 1);
        G::state_loaded();
        // lost at a material refresh
        logs.clear();
        piece_fixture(); G::created(&c, A); assert(G::active() == 1);
        st16(M + 0x2A, 3); st32(Refs, Orig); G::refreshed(&c, M); assert(G::active() == 0);
        assert(logged({"obs:spikes", "lost its picture at a material refresh: its model's material count is not the audited one"}) == 1);
        G::state_loaded();
        assert(logged({"obs:spikes: Htoge1 bound 1 time(s) in obs/rime, 1 lost the picture"}) == 1);
        // many instances of one texture: six lines, then one note; the summary still comes
        logs.clear();
        for (uint32_t k = 0; k < 10; ++k) {piece_fixture(); st32(A + 4, 700 + k); G::created(&c, A);}
        assert(logged({"obs:spikes: Htoge1", "bound in obs/rime"}) == 6 && logged({"obs:spikes: further lines"}) == 1);
        G::state_loaded();
        assert(logged({"obs:spikes: Htoge1 bound 10 time(s) in obs/rime"}) == 1 && logged({"obs:door: Htobi1 never bound"}) == 1);
        logs.clear();
    }
    // the create observer: the original first; only a completed create binds; the caller's registers come back
    {
        auto owner = [](uint32_t a) {return create_hooks.count(a) ? std::string("port") : std::string();};
        auto replace = [](uint32_t a, void (*f)(Cpu*)) {create_hooks[a] = f;};
        assert(!G::install_create(owner, replace));  // nothing configured
        G::configure_create(create_call);
        assert(G::install_create(owner, replace) && G::install_create(owner, replace) && create_hooks.size() == 1);
        piece_fixture(); create_status = 2; Cpu k{}; k.r[3] = A;
        create_hooks.at(0x025D4C70)(&k); assert(creates == 1 && k.r[3] == 2 && piece_refs(0) && G::active() == 0);
        create_status = 4; k.r[3] = A;
        create_hooks.at(0x025D4C70)(&k); assert(creates == 2 && k.r[3] == 4 && piece_refs(0x60003000) && G::active() == 1);
    }
    return 0;
}
