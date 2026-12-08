#include <cstring>
#include <map>
// SPDX-License-Identifier: MPL-2.0
// Mod demo step: manifest parsing, checks and the compiled STB (read back with demo_stb).
#include "mods/demo_event_image.h"
#include "mods/demo_scene.h"
#include "mods/demo_stb.h"
#include "mods/demo_attach_math.h"
#include "mods/demo_start_gate.h"
#include "mods/story_scene_needs.h"

#include <cmath>
#include <map>
#include <vector>

#include <cassert>
#include <cstdio>
#include <string>

namespace D = demo_scene;
static bool has(const std::string& text, const std::string& line) { return text.find(line) != std::string::npos; }
static D::Demo parsed(const std::string& json) {
    D::Demo d;
    std::string why;
    if (!D::parse(mods::json::parse(json), d, why)) { std::fprintf(stderr, "parse: %s\n", why.c_str()); assert(false); }
    return d;
}
static std::string refused(const std::string& json) {
    D::Demo d;
    std::string why;
    assert(!D::parse(mods::json::parse(json), d, why));
    return why;
}

static const char* kBird = R"({"type":"demo","frames":240,"origin":"link",
 "camera":{"eye":{"keys":[{"frame":0,"value":{"x":0,"y":700,"z":-1200}}]},
           "target":{"curve":"linear","keys":[{"frame":0,"value":{"x":-2500,"y":1800,"z":3000}},{"frame":240,"value":{"x":2500,"y":900,"z":3000}}]},
           "fovy":{"keys":[{"frame":0,"value":55}]}},
 "actors":[{"id":"bird","actor":"Dk",
            "position":{"curve":"linear","keys":[{"frame":0,"value":{"x":-2500,"y":1800,"z":3000}},{"frame":240,"value":{"x":2500,"y":900,"z":3000}}]},
            "rotation":{"keys":[{"frame":0,"value":{"x":0,"y":90,"z":0}}]},
            "clips":[{"frame":0,"archive":"Dk","file":"fly1.bck"}]},
           {"id":"gull","model":{"archive":"Kamome","file":"ka.bdl"},
            "position":{"curve":"smooth","keys":[{"frame":0,"value":{"x":1500,"y":600,"z":1500}},{"frame":120,"value":{"x":0,"y":650,"z":1500}},{"frame":240,"value":{"x":-1500,"y":700,"z":1500}}]},
            "clips":[{"frame":0,"archive":"Kamome","file":"ka_fly1.bck","speed":1.5}]},
           {"id":"hero","actor":"Link","modes":[{"frame":0,"mode":2},{"frame":100,"mode":512,"data":"3a03008f002a003439030000"}]}],
 "sounds":[{"frame":30,"id":22820,"actor":"bird","volume":0.8}],
 "particles":[{"frame":50,"id":33059,"actor":"bird","joint":"j_dk_ashi_r3"}],
 "messages":[{"frame":60,"text":"Help!"},{"frame":150,"text":"Big brother!"}]})";

// the clips under a message hold: an actor object's time-driven clip frames age a frame and its adaptor takes them; its
// position (a function value), a camera object and an ended actor stay
void test_clips_through_hold() {
    std::map<uint32_t, uint32_t> mem;
    auto f = [](float x) { uint32_t b; std::memcpy(&b, &x, 4); return b; };
    auto as_f = [](uint32_t b) { float x; std::memcpy(&x, &b, 4); return x; };
    const uint32_t control = 0x20000000, update_time = 0x02839DB4, update_fn = 0x02839DF4;
    const double spf = 1.0 / 30.0;
    uint64_t bits;
    std::memcpy(&bits, &spf, 8);
    mem[control + 0x58] = uint32_t(bits >> 32), mem[control + 0x5C] = uint32_t(bits);
    // three objects: an actor (waiting), a camera (11 values), an actor that ended (status 1)
    const uint32_t objects[3] = {0x20001000, 0x20002000, 0x20003000}, adaptors[3] = {0x20011000, 0x20012000, 0x20013000};
    const uint32_t counts[3] = {14, 11, 14}, status[3] = {2, 2, 1};
    uint32_t prev = control + 0x10;
    for (int i = 0; i < 3; ++i) {
        mem[prev] = objects[i] + 8, prev = objects[i] + 8;
        mem[objects[i] + 0x2C] = status[i], mem[objects[i] + 0x34] = adaptors[i];
        mem[adaptors[i]] = adaptors[i] + 0x100, mem[adaptors[i] + 4] = counts[i];
        const uint32_t v = adaptors[i] + 0x100;
        mem[v + 4] = 45, mem[v + 8] = update_time, mem[v + 0xC] = f(30.f), mem[v] = f(45.f);  // the clip frame: 30 per second, 45 frames in
        mem[v + 0x14 + 4] = 10, mem[v + 0x14 + 8] = update_fn;                                 // (texture frame: a function value)
        mem[v + 0x28 * 2 - 0x14 + 4] = 7;                                                      // a position (value 3...) not touched
    }
    mem[prev] = control + 0x10;
    std::map<uint32_t, uint8_t> bytes = {{objects[0] + 0x1A, 1}, {objects[1] + 0x1A, 1}, {objects[2] + 0x1A, 1}};
    std::vector<uint32_t> updated;
    std::vector<float> outputs;
    D::HoldMemory m;
    m.ld32 = [&](uint32_t a) { return mem.count(a) ? mem[a] : 0u; };
    m.ld8 = [&](uint32_t a) { return bytes.count(a) ? bytes[a] : uint8_t(0); };
    m.st32 = [&](uint32_t a, uint32_t v) { mem[a] = v; };
    m.output = [&](uint32_t, uint32_t, float v) { outputs.push_back(v); };
    m.update = [&](uint32_t adaptor, uint32_t) { updated.push_back(adaptor); };
    mem[adaptors[0] + 0x100 + 0x10] = 0x20020000;  // the actor's clip frame has an output
    for (int step = 0; step < 3; ++step) assert(D::clips_through_hold(m, control, update_time) == 1);
    const uint32_t v = adaptors[0] + 0x100;
    assert(mem[v + 4] == 48 && std::fabs(as_f(mem[v]) - 48.f) < 1e-3f);       // three frames on: 48
    assert(mem[v + 0x14 + 4] == 10);                                           // the function value waits
    assert(updated == std::vector<uint32_t>(3, adaptors[0]) && outputs.size() == 3 && std::fabs(outputs[2] - 48.f) < 1e-3f);
    assert(mem[adaptors[1] + 0x100 + 4] == 45 && mem[adaptors[2] + 0x100 + 4] == 45);  // the camera and the ended actor stay
    mem[v + 4] = 0xFFFFFFFFu;                                                  // a saturated age stays
    assert(D::clips_through_hold(m, control, update_time) == 0 && mem[v + 4] == 0xFFFFFFFFu);
    // moves_through_hold: the walker's curve-valued values (a position, value 3) age too and are read off their curve
    // (the game's update_functionValue_: here the age itself); its texture frame (value 1, a function value but a clip
    // value) stays as before, the others' values too
    {
        mem[v + 4] = 48;
        const uint32_t pos = v + 3 * 0x14;
        mem[pos + 4] = 7, mem[pos + 8] = update_fn, mem[pos + 0x10] = 0x20030000;
        m.moves = [&](uint32_t object) { return object == objects[0]; };
        m.update_function = [&](uint32_t value, double seconds) { mem[value] = f(float(mem[value + 4] * seconds * 30.0)); };
        m.function_update = update_fn;
        outputs.clear();
        assert(D::clips_through_hold(m, control, update_time) == 1 && D::clips_through_hold(m, control, update_time) == 1);
        assert(mem[pos + 4] == 9 && std::fabs(as_f(mem[pos]) - 9.f) < 1e-3f && mem[v + 0x14 + 4] == 10);
        assert(outputs.size() == 4 && std::fabs(outputs[3] - 9.f) < 1e-3f);  // the clip frame and the position, twice
        // only its tracks (translation, rotation, scaling: values 3..11) move: a function-valued value 2 or 12 waits
        const uint32_t v2 = v + 2 * 0x14, v12 = v + 12 * 0x14;
        mem[v2 + 4] = 5, mem[v2 + 8] = update_fn, mem[v12 + 4] = 5, mem[v12 + 8] = update_fn;
        assert(D::clips_through_hold(m, control, update_time) == 1 && mem[pos + 4] == 10 && mem[v2 + 4] == 5 && mem[v12 + 4] == 5);
        m.moves = [&](uint32_t) { return false; };                          // not a walker: its position waits
        assert(D::clips_through_hold(m, control, update_time) == 1 && mem[pos + 4] == 10);
        m.moves = nullptr;
    }
    // an STB object's name: its id may lie in the port's arena above guest memory (the demo's STB at 0x6003D...)
    {
        std::map<uint32_t, uint32_t> w;
        std::map<uint32_t, uint8_t> b;
        w[0x21000000] = 0x6003D96C, w[0x21000004] = 3;
        b[0x6003D96C] = 'D', b[0x6003D96D] = 'k', b[0x6003D96E] = 0;
        auto r32 = [&](uint32_t a) { auto i = w.find(a); return i == w.end() ? 0u : i->second; };
        auto r8 = [&](uint32_t a) { auto i = b.find(a); return i == b.end() ? uint8_t(0) : i->second; };
        assert(D::stb_object_name(r32, r8, 0x21000000) == "Dk");
        w[0x21000000] = 0x100;  // not an address
        assert(D::stb_object_name(r32, r8, 0x21000000).empty());
    }
    assert(D::clips_through_hold(m, 0, update_time) == 0);
}

// a demo particle's emitter the game's way: frames (how long it emits), life, rate set once on the emitter its object
// makes; fade_out keyed as END_FADE_OUT; refusals name the ranges
static void particle_emitters() {
    const D::Demo d = parsed(R"({"type":"demo","frames":200,"camera":{"eye":{"keys":[{"frame":0,"value":{"x":0,"y":0,"z":0}}]},"target":{"keys":[{"frame":0,"value":{"x":0,"y":0,"z":1}}]}},
      "particles":[{"frame":10,"id":8231,"position":{"x":0,"y":0,"z":0},"frames":6,"life":40,"rate":10},
                   {"frame":20,"id":8226,"position":{"x":1,"y":0,"z":0},"fade_out":{"frame":60,"frames":15}},
                   {"frame":30,"id":503,"position":{"x":2,"y":0,"z":0}}]})");
    assert(d.particles[0].frames == 6 && d.particles[0].life == 40 && *d.particles[0].rate == 10.f && d.particles[0].emitter_settings());
    assert(d.particles[1].fade_out->frame == 60 && d.particles[1].fade_out->frames == 15 && !d.particles[1].emitter_settings() && !d.particles[2].emitter_settings());
    D::Compiled c;
    std::string why;
    assert(D::compile(d, [](const D::Resource&) { return int32_t(-1); }, c, why));
    demo_stb::File f;
    assert(demo_stb::parse(c.stb, f, why));
    const std::string t = demo_stb::dump(f);
    assert(has(t, "== JPTC \"efx1\"\n  f20 TXYZ = 1,0,0\n  f20 PARTICLE = u32 33562658\n  f20 code46 = 0\n  f60 code47 = 15\n  f200 end\n"));
    assert(has(t, "== JPTC \"efx0\"\n  f10 TXYZ = 0,0,0\n  f10 PARTICLE = u32 33562663\n  f10 code46 = 0\n  f200 end\n"));  // its settings go to the emitter
    const char* base = R"({"type":"demo","frames":100,"camera":{"eye":{"keys":[{"frame":0,"value":{"x":0,"y":0,"z":0}}]},"target":{"keys":[{"frame":0,"value":{"x":0,"y":0,"z":1}}]}},"particles":[{"frame":10,"id":1,"position":{"x":0,"y":0,"z":0},)";
    assert(has(refused(std::string(base) + R"("frames":0}]})"), "frames (how long it emits) is 1..600"));
    assert(has(refused(std::string(base) + R"("life":601}]})"), "life (each particle's, in frames) is 1..600"));
    assert(has(refused(std::string(base) + R"("rate":0}]})"), "rate (particles a frame)"));
    assert(has(refused(std::string(base) + R"("fade_out":{"frame":10,"frames":5}}]})"), "fade_out is {frame (after the particle's"));
    assert(has(refused(std::string(base) + R"("fade_out":{"frame":50,"frames":400}}]})"), "frames 1..300"));
    // the settings on the emitter (simulated memory: a control with the three objects; an adaptor whose emitter's
    // callback is the word after it)
    std::map<uint32_t, uint32_t> mem32;
    std::map<uint32_t, uint8_t> mem8;
    auto w32 = [&](uint32_t a, uint32_t v) { mem32[a] = v; };
    auto r32 = [&](uint32_t a) { auto i = mem32.find(a); return i == mem32.end() ? 0u : i->second; };
    uint16_t life = 0;
    const D::ParticleMemory m{r32, [&](uint32_t a) { auto i = mem8.find(a); return i == mem8.end() ? uint8_t(0) : i->second; }, w32,
                              [&](uint32_t a, uint16_t v) { if (a == 0x30000000 + D::kEmitterLifeTime) life = v; }};
    const uint32_t control = 0x20000000;
    uint32_t prev = control + 0x10;
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t object = 0x21000000 + i * 0x100, id = 0x6003D96C + i * 0x44, adaptor = 0x22000000 + i * 0x1000;  // the id in the STB
        const std::string name = "efx" + std::to_string(i);
        for (size_t k = 0; k < name.size(); ++k) mem8[id + uint32_t(k)] = uint8_t(name[k]);
        w32(object, id), w32(object + 4, uint32_t(name.size() + 1)), w32(object + 0x34, adaptor);
        w32(prev, object + 8), prev = object + 8;
    }
    w32(prev, control + 0x10);
    std::vector<uint32_t> applied;
    assert(D::particle_settings(m, control, d.particles, applied) == 0);  // no emitter yet (before its BEGIN_FADE_IN)
    const uint32_t emitter = 0x30000000, slot = 0x22000000 + 0x1A0;
    w32(slot, emitter), w32(emitter + D::kEmitterCallback, slot + 4);
    assert(D::particle_emitter_of(m, 0x22000000) == emitter);
    assert(D::particle_settings(m, control, d.particles, applied) == 1 && r32(emitter + D::kEmitterMaxFrame) == 6 && life == 40 &&
           r32(emitter + D::kEmitterRate) == 0x41200000u && applied[0] == emitter);
    w32(emitter + D::kEmitterMaxFrame, 0);
    assert(D::particle_settings(m, control, d.particles, applied) == 0 && r32(emitter + D::kEmitterMaxFrame) == 0);  // once per emitter
    w32(0x22001000 + 0x1A0, 0x30001000), w32(0x30001000 + D::kEmitterCallback, 0x22001000 + 0x1A4);
    assert(D::particle_settings(m, control, d.particles, applied) == 0);  // efx1 has no emitter settings (only its fade)
    // efx0's emitter ends (its adaptor's word cleared): its neighbour's emitter is never taken for it
    w32(slot, 0);
    assert(D::particle_emitter_of(m, 0x22000000) == 0 && D::particle_settings(m, control, d.particles, applied) == 0);
}

int main() {
    test_clips_through_hold();
    const D::Demo d = parsed(kBird);
    assert(d.frames == 240 && d.origin_link && d.actors.size() == 3 && d.messages.size() == 2);
    // the game's ids of the referenced files (from its resource id tables)
    const D::Resolver ids = [](const D::Resource& r) -> int32_t {
        if (r.archive == "Dk" && r.file == "fly1.bck") return 0x11;
        if (r.archive == "Kamome" && r.file == "ka.bdl") return 0x17;
        if (r.archive == "Kamome" && r.file == "ka_fly1.bck") return 0xD;
        return -1;
    };
    D::Compiled c;
    std::string why;
    assert(D::compile(d, ids, c, why));
    assert(c.participants == (std::vector<std::string>{"Dk", "Link"}));
    assert(c.virtual_ids.size() == 3 && c.virtual_ids[0].second == 0x11 && c.virtual_ids[1].second == 0x17 && c.virtual_ids[2].second == 0xD);
    demo_stb::File f;
    assert(demo_stb::parse(c.stb, f, why));
    const std::string t = demo_stb::dump(f);
    std::fputs(t.c_str(), stdout);
    assert(has(t, "== JCMR \"camera\"\n  f0 EYE_XYZ = 0,700,-1200\n  f0 TGT_XYZ = curves 0,1,2\n  f0 FOVY = 55\n  f240 TGT_XYZ = 2500,900,3000\n  f240 end\n"));
    assert(has(t, "fn #0 type 5 p18:0,8 p22:00000001 p1:n=2/2[0,-2500,8,2500]"));  // 240 frames = 8 s
    assert(has(t, "== JACT \"Dk\"\n  f0 TXYZ = curves 3,4,5\n  f0 RXYZ = 0,90,0\n  f0 ANIMATION = u32 65536\n  f0 ANIM_MODE = int 1\n  f0 ANIM_FRAME = rate 30\n  f240 TXYZ = 2500,900,3000\n  f240 end\n"));
    assert(has(t, "== JACT \"d_act0\"\n  f0 SHAPE = u32 65537\n  f0 TXYZ = curves 6,7,8\n  f0 ANIMATION = u32 65538\n  f0 ANIM_MODE = int 1\n  f0 ANIM_FRAME = rate 45\n"));
    assert(has(t, "fn #6 type 6 p18:0,8 p1:n=3/4[0,1500,-375,-375,4,0,-375,-375,8,-1500,-375,-375]"));  // smooth: Catmull-Rom slopes per second
    assert(has(t, "== JACT \"Link\"\n  f0 ANIMATION = u32 2\n  f100 ANIMATION = u32 512\n  f100 ANIM_MODE = int 1\n  f100 ANIM_FRAME = rate 30\n  f100 reserved 129 00000004000000013a03008f002a003439030000\n  f240 end\n"));
    assert(has(t, "== JSND \"se0\"\n  f0 XYZ = curves 9,10,11\n  f30 SOUND = u32 22820\n  f30 VOLUME = 0.8\n  f30 PAN = 0.5\n  f240 XYZ = 2500,900,3000\n"));
    assert(has(t, "== JPTC \"efx0\"\n  f50 PARENT = name Dk\n  f50 PARENT_NODE = name j_dk_ashi_r3\n  f50 PARENT_ENABLE = int 1\n  f50 PARTICLE = u32 98595\n  f50 code46 = 0\n"));
    // the PARTICLE word: the id, its bank (1: a stage bank id) and the draw group a toon or projection id needs
    assert(D::demo_particle_word(0x8123) == 0x18123 && D::demo_particle_word(0x2022) == 0x02002022 && D::demo_particle_word(0x01F7) == 0x01F7 && D::demo_particle_word(0x4004) == 0x04004004);
    assert(has(t, "== JMSG \"message\"\n  f60 MESSAGE = u32 889\n  f150 MESSAGE = u32 891\n  f240 end\n"));
    assert(has(t, "== CTRL \"control\"\n  f61 seq 4 1\n  f151 seq 4 1\n  f151 end\n"));  // waits one frame after each message

    // a file the game doesn't have stops the build with a reason
    D::Compiled missing;
    assert(!D::compile(d, [](const D::Resource&) { return int32_t(-1); }, missing, why) && has(why, "the game has no fly1.bck in archive Dk"));

    // refusals with reasons
    assert(has(refused(R"({"type":"demo","frames":0})"), "frames"));
    assert(has(refused(R"({"type":"demo","frames":30,"bogus":1})"), "unknown demo field"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","model":{"archive":"Demo 4","file":"ka.bdl"}}]})"), "invalid archive name"));
    // the game's demo archives lend their files too (the demo itself plays from the port's virtual archive)
    assert(parsed(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk","clips":[{"frame":0,"archive":"Demo04","file":"04_dk_cut08_esc.bck"}]}]})").actors[0].clips[0].resource.archive == "Demo04");
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"d_act1"}]})"), "invalid stage actor name"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk","position":{"keys":[{"frame":20,"value":{"x":0,"y":0,"z":0}},{"frame":10,"value":{"x":0,"y":0,"z":0}}]}}]})"), "key frames must increase"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Link","clips":[{"frame":0,"archive":"Link","file":"a.bck"}]}]})"), "Link plays demo modes"));
    assert(has(refused(R"({"type":"demo","frames":30,"camera":{"eye":{"keys":[{"frame":0,"value":{"x":0,"y":0,"z":0}}]}}})"), "eye and target together"));
    assert(has(refused(R"({"type":"demo","frames":30,"messages":[{"frame":30,"text":"late"}]})"), "frame before the end"));
    assert(has(refused(R"({"type":"demo","frames":30,"sounds":[{"frame":0,"id":5,"actor":"nobody"}],"actors":[{"id":"a","actor":"Dk"}]})"), "unknown actor nobody"));

    // phase 2: game actors created when missing, mod-placed characters, Link's modes by name and clip
    const D::Demo cast = parsed(R"({"type":"demo","frames":90,"origin":"link",
      "actors":[{"id":"bird","actor":"Dk","params":"0x00000000","position":{"keys":[{"frame":0,"value":{"x":0,"y":1500,"z":2000}}]}},
                {"id":"baker","character":"baker","position":{"curve":"linear","keys":[{"frame":0,"value":{"x":0,"y":0,"z":300}},{"frame":90,"value":{"x":200,"y":0,"z":300}}]},
                 "clips":[{"frame":0,"clip":"walk"},{"frame":60,"clip":"idle","loop":true}]},
                {"id":"hero","actor":"Link","modes":[{"frame":0,"mode":"walk"},{"frame":45,"clip":"udeage_onetime.bck"}]}]})");
    assert(cast.actors[0].spawn && cast.actors[1].kind == D::Actor::Kind::Character && cast.actors[1].named_clips.size() == 2);
    assert(cast.actors[2].modes[0].mode == 2 && cast.actors[2].modes[1].mode == 512 && cast.actors[2].modes[1].clip == "udeage_onetime.bck");
    D::Compiled cc;
    assert(D::compile(cast, [](const D::Resource& r) -> int32_t { return r.archive == "@Link" && r.file == "udeage_onetime.bck" ? 0x8f : -1; }, cc, why));
    assert(cc.cast.size() == 1 && cc.cast[0].name == "Dk" && cc.cast[0].placed && cc.cast[0].position.y == 1500);
    assert(cc.characters.size() == 1 && cc.characters[0].name == "MA00" && cc.characters[0].character == "baker" && cc.characters[0].clips.size() == 2);
    assert(!cc.characters[0].ground);
    {   // "ground": a character kept on the floor under its track (a walk over a slope or stairs); characters only
        const D::Demo g = parsed(R"({"type":"demo","frames":90,"actors":[{"id":"baker","character":"baker","ground":true,"position":{"keys":[{"frame":0,"value":{"x":0,"y":0,"z":0}}]}}]})");
        D::Compiled gc;
        assert(g.actors[0].ground && D::compile(g, [](const D::Resource&) -> int32_t { return -1; }, gc, why) && gc.characters.size() == 1 && gc.characters[0].ground);
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk","ground":true}]})"), "ground"));
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","character":"baker","ground":1}]})"), "ground"));
    }
    demo_stb::File cf;
    assert(demo_stb::parse(cc.stb, cf, why));
    const std::string ct = demo_stb::dump(cf);
    assert(has(ct, "== JACT \"MA00\"\n  f0 TXYZ = curves 0,1,2\n"));
    assert(has(ct, "  f45 ANIMATION = u32 512\n  f45 ANIM_MODE = int 1\n  f45 ANIM_FRAME = rate 30\n  f45 reserved 129 000000040000000032008f39020000\n"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Link","modes":[{"frame":0,"mode":"fly"}]}]})"), "unknown Link mode"));
    // a grab: the bird's one-shot clip then its loop; Link's clips with his face, held end, and a blend
    {
        const D::Demo g = parsed(R"({"type":"demo","frames":120,
          "actors":[{"id":"bird","actor":"Dk","clips":[{"frame":0,"archive":"Demo04","file":"04_dk_cut08_hokaku.bck","loop":false},
                                                     {"frame":30,"archive":"Demo04","file":"04_dk_cut08_esc.bck"}]},
                    {"id":"hero","actor":"Link","modes":[{"frame":0,"clip":"04_cl_cut7_odoroki.bck","loop":false,"blend":4},
                                                         {"frame":30,"clip":"07b_cl_cut8_hoba.bck","btp":"07b_cl_cut8_hoba.btp","btk":"07b_cl_cut8.btk"}]}]})");
        assert(!g.actors[0].clips[0].loop && g.actors[0].clips[1].loop);
        assert(!g.actors[1].modes[0].loop && g.actors[1].modes[0].blend == 4 && g.actors[1].modes[1].blend == -1 && g.actors[1].modes[1].btk == "07b_cl_cut8.btk");
        D::Compiled gc;
        auto ids = [](const D::Resource& r) -> int32_t {
            if (r.archive == "Demo04") return r.file == "04_dk_cut08_hokaku.bck" ? 0x38 : 0x35;
            if (r.file == "04_cl_cut7_odoroki.bck") return 0x77;
            if (r.file == "07b_cl_cut8_hoba.bck") return 0x8a;
            if (r.file == "07b_cl_cut8_hoba.btp") return 0x67;
            if (r.file == "07b_cl_cut8.btk") return 0x6a;
            return -1;
        };
        assert(D::compile(g, ids, gc, why));
        demo_stb::File gf;
        assert(demo_stb::parse(gc.stb, gf, why));
        const std::string gt = demo_stb::dump(gf);
        // the first clip keeps the game's morph (no pose before it), the next takes the default; each with its span
        assert(has(gt, "  f0 ANIMATION = u32 65536\n  f0 ANIM_MODE = int 3\n") && !has(gt, "f0 ANIM_TRANSITION"));
        assert(has(gt, "  f30 ANIM_TRANSITION = 6\n  f30 ANIMATION = u32 65537\n  f30 ANIM_MODE = int 1\n"));
        assert(gc.clip_spans == (std::vector<D::ClipSpan>{{0, 30, 0x10000, false, false, -1}, {30, 121, 0x10001, true, false, 6}}));
        // Link: {bck} with hands and a 4-frame blend (the game's 3-byte form); {bck, btp, btk} as data id 1 (the retail layout)
        assert(has(gt, "  f0 ANIMATION = u32 512\n  f0 ANIM_MODE = int 3\n  f0 ANIM_FRAME = rate 30\n  f0 reserved 129 00000004000000003200773903000004\n"));
        assert(has(gt, "  f30 reserved 129 00000004000000013a03008a0067006a39020000"));
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Link","modes":[{"frame":0,"clip":"a.bck","btp":"a.btp"}]}]})"), "both btp"));
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Link","modes":[{"frame":0,"mode":"wait","loop":false}]}]})"), "go with a Link clip"));
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Link","modes":[{"frame":0,"clip":"a.bck","blend":61}]}]})"), "blend must be 0..60"));
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk","clips":[{"frame":0,"archive":"Dk","file":"fly1.bck","loop":1}]}]})"), "loop must be true or false"));
        D::Compiled bad;
        assert(!D::compile(g, [&](const D::Resource& r) { return r.file == "07b_cl_cut8.btk" ? -1 : ids(r); }, bad, why) && has(why, "Link has no demo animation 07b_cl_cut8.btk"));
    }
    // Link's face while his clip runs on: the demo's data again with the same clip and the new face (data id 1), or the
    // same clip alone (data id 0) for one of his own faces and his own face again (the port sets those); no new
    // animation value, so his body clip plays on. A look_at at a place.
    {
        const D::Demo f = parsed(R"({"type":"demo","frames":120,
          "actors":[{"id":"hero","actor":"Link","modes":[{"frame":0,"clip":"04_cl_cut7_odoroki.bck"}],
                     "faces":[{"frame":20,"btp":"07b_cl_cut8_hoba.btp","btk":"07b_cl_cut8.btk"},{"frame":40,"face":18},{"frame":60,"face":"own"}],
                     "look_at":[{"frame":0,"position":{"x":0,"y":900,"z":-3000}},{"frame":50,"actor":null}]}]})");
        const auto& hero = f.actors[0];
        assert(hero.faces.size() == 3 && hero.faces[0].btk == "07b_cl_cut8.btk" && hero.faces[1].face == 18 && hero.faces[2].own);
        assert(D::face_at(hero, 10) == nullptr && D::face_at(hero, 45) == &hero.faces[1]);
        assert(hero.look_at[0].position && hero.look_at[0].position->z == -3000 && D::look_at(hero, 10)->position && !D::look_at(hero, 60)->position && D::look_target(hero, 10).empty());
        auto ids = [](const D::Resource& r) -> int32_t {
            if (r.file == "04_cl_cut7_odoroki.bck") return 0x77;
            if (r.file == "07b_cl_cut8_hoba.btp") return 0x67;
            if (r.file == "07b_cl_cut8.btk") return 0x6a;
            return -1;
        };
        D::Compiled fc;
        assert(D::compile(f, ids, fc, why));
        demo_stb::File ff;
        assert(demo_stb::parse(fc.stb, ff, why));
        const std::string ft = demo_stb::dump(ff);
        assert(has(ft, "  f20 reserved 129 00000004000000013a0300770067006a39020000"));
        assert(has(ft, "  f40 reserved 129 000000040000000032007739020000"));
        assert(has(ft, "  f60 reserved 129 000000040000000032007739020000"));
        assert(!has(ft, "f20 ANIMATION") && !has(ft, "f40 ANIMATION"));
        auto link = [](const std::string& faces) {
            return R"({"type":"demo","frames":120,"actors":[{"id":"hero","actor":"Link","modes":[{"frame":10,"clip":"a.bck"}],"faces":[)" + faces + "]}]}";
        };
        assert(has(refused(link(R"({"frame":5,"face":3})")), "needs a clip of his playing"));
        assert(has(refused(link(R"({"frame":10,"face":3})")), "on his clip's own frame"));
        assert(has(refused(link(R"({"frame":20,"face":173})")), "0..172"));
        assert(has(refused(link(R"({"frame":20,"btp":"a.btp"})")), "both btp"));
        assert(has(refused(link(R"({"frame":20,"btp":"a.btp","btk":"a.btk","face":2})")), "btp and btk"));
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"d","actor":"Dk","faces":[{"frame":0,"face":1}]}]})"), "faces are Link's"));
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Link","look_at":[{"frame":0,"actor":"x","position":{"x":0,"y":0,"z":0}}]}]})"), "{frame, position}"));
    }
    // clip blends: a model actor's clip morphs from the pose before over its "blend" frames (the first one too when
    // it says so), a character's clip keeps its own; 0..60; a clip that doesn't loop is held inside its frames
    {
        const D::Demo b = parsed(R"({"type":"demo","frames":200,
          "actors":[{"id":"bird","actor":"Dk","clips":[{"frame":0,"archive":"Dk","file":"a.bck","blend":3},
                                                     {"frame":40,"archive":"Dk","file":"b.bck","loop":false,"blend":12},
                                                     {"frame":90,"archive":"Dk","file":"a.bck","blend":0}]},
                    {"id":"twin","actor":"Bk","clips":[{"frame":100,"archive":"Dk","file":"b.bck"}]},
                    {"id":"wren","character":"wren","clips":[{"frame":0,"clip":"wave","loop":false,"blend":10},{"frame":50,"clip":"idle"}]}]})");
        assert(b.actors[0].clips[0].blend == 3 && b.actors[0].clips[1].blend == 12 && b.actors[0].clips[2].blend == 0 && b.actors[1].clips[0].blend == -1);
        assert(b.actors[2].named_clips[0].blend == 10 && b.actors[2].named_clips[1].blend == -1);
        D::Compiled bc;
        assert(D::compile(b, [](const D::Resource& r) -> int32_t { return r.file == "a.bck" ? 1 : 2; }, bc, why));
        demo_stb::File bf;
        assert(demo_stb::parse(bc.stb, bf, why));
        const std::string bt = demo_stb::dump(bf);
        assert(has(bt, "  f0 ANIM_TRANSITION = 3\n  f0 ANIMATION = u32 65536\n"));
        assert(has(bt, "  f40 ANIM_TRANSITION = 12\n  f40 ANIMATION = u32 65537\n  f40 ANIM_MODE = int 3\n"));
        assert(has(bt, "  f90 ANIM_TRANSITION = 0\n  f90 ANIMATION = u32 65536\n"));
        assert(has(bt, "  f100 ANIMATION = u32 65537\n  f100 ANIM_MODE = int 1\n") && !has(bt, "f100 ANIM_TRANSITION"));
        assert(bc.characters[0].clips[0].blend == 10);
        // b.bck held on the bird from 40 to 90; from 100 the twin loops it, so the shared slot clip is left alone
        assert(!D::held(bc.clip_spans, 39, 0x10001) && D::held(bc.clip_spans, 40, 0x10001) && D::held(bc.clip_spans, 89, 0x10001));
        assert(!D::held(bc.clip_spans, 95, 0x10001) && !D::held(bc.clip_spans, 120, 0x10001) && !D::held(bc.clip_spans, 60, 0x10000));
        // held inside the clip: a step below its end, so the game's player doesn't wrap to the first pose
        assert(D::hold_frame(10.f, 33.f) == 10.f && D::hold_frame(32.4f, 33.f) == 32.4f && D::hold_frame(32.6f, 33.f) == 32.5f && D::hold_frame(400.f, 33.f) == 32.5f);
        assert(D::hold_frame(5.f, 0.f) == 5.f);  // no clip length known yet
        // the morph each switch takes, by the clip's own span: the explicit blend, the default after the first, none
        // for the first; a clip set again takes its later key's blend
        assert(D::switch_blend(bc.clip_spans, 0, 0x10000) == 3 && D::switch_blend(bc.clip_spans, 40, 0x10001) == 12);
        assert(D::switch_blend(bc.clip_spans, 95, 0x10000) == 0 && D::switch_blend(bc.clip_spans, 100, 0x10001) == -1);
        assert(D::switch_blend(bc.clip_spans, 39, 0x10001) == 12 && D::switch_blend(bc.clip_spans, 41, 0x10001) == 12);  // a step off
        assert(D::switch_blend(bc.clip_spans, 50, 0x10009) == -1);  // no such clip
        // a demo with six message points and camera cuts after them: while a box waits for the press the update is
        // held, so the camera (each STB object) and the frame counter stand still; a cut fires at its authored frame
        // after the press, never under the box. Without the hold the cut at 45 came during the first wait.
        {
            const uint32_t at[6] = {30, 31, 90, 200, 201, 260}, waits[6] = {60, 40, 1, 17, 3, 9}, cuts[3] = {45, 120, 261}, frames = 300;
            for (const bool hold : {true, false}) {
                uint32_t game = 0, counter = 0, stb = 0, next = 0, wait = 0, cut = 0;
                int32_t suspend = 0;
                bool cut_under_box = false;
                while (stb < frames && game < 1000) {
                    ++game;
                    if (suspend > 0 && wait == 0) suspend = 0, ++next;  // the press: the window counts the suspension back
                    if (suspend > 0) --wait;
                    if (!hold || !D::demo_update_held(suspend)) {
                        ++stb, ++counter;  // the game's demo update: every object a step on, the frame counter with it
                        if (suspend == 0 && next < 6 && stb == at[next] + 1) suspend = 1, wait = waits[next];  // the suspend item
                    }
                    if (cut < 3 && stb >= cuts[cut]) {
                        cut_under_box |= suspend > 0 && stb > at[next] + 1;
                        ++cut;
                    }
                    if (hold) assert(counter == stb);
                }
                assert(cut == 3 && stb == frames);
                assert(cut_under_box == !hold);
            }
        }
        // over the ticks: JStudio's frame runs on and wraps; once at the end the clip stays there until another one
        D::HoldState h;
        assert(h.step(0x10001, 10.f, 33.f) == 10.f && h.step(0x10001, 32.7f, 33.f) == 32.5f);
        assert(h.step(0x10001, 0.3f, 33.f) == 32.5f && h.step(0x10001, 12.f, 33.f) == 32.5f);  // its repeat stays held
        assert(h.step(0x10000, 1.f, 20.f) == 1.f);                                               // another clip plays
        D::HoldState fast;  // at a high speed the end is never seen, only the wrap
        assert(fast.step(0x10001, 30.f, 33.f) == 30.f && fast.step(0x10001, 2.f, 33.f) == 32.5f);
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk","clips":[{"frame":0,"archive":"Dk","file":"a.bck","blend":61}]}]})"), "clip blend must be 0..60"));
        // a model actor's first clip after frame 0: the model has it from frame 0, standing in its first pose until then
        const D::Demo late = parsed(R"({"type":"demo","frames":120,"actors":[{"id":"hoho","model":{"archive":"AhM","file":"ah.bdl"},
            "clips":[{"frame":12,"archive":"AhM","file":"arms_hold.bck","loop":false},{"frame":60,"archive":"AhM","file":"hug.bck","loop":false,"blend":12}]}]})");
        D::Compiled lc;
        assert(D::compile(late, [](const D::Resource& r) -> int32_t { return r.file == "ah.bdl" ? 1 : r.file == "arms_hold.bck" ? 2 : 3; }, lc, why));
        demo_stb::File lf;
        assert(demo_stb::parse(lc.stb, lf, why));
        const std::string lt = demo_stb::dump(lf);
        assert(has(lt, "  f0 ANIMATION = u32 65537\n  f0 ANIM_MODE = int 3\n  f0 ANIM_FRAME = rate 0\n"));
        assert(has(lt, "  f12 ANIMATION = u32 65537\n") && !has(lt, "f12 ANIM_TRANSITION") && has(lt, "  f60 ANIM_TRANSITION = 12\n"));
        assert(D::prerolled(lc.clip_spans, 0, 0x10001) && D::prerolled(lc.clip_spans, 11, 0x10001) && !D::prerolled(lc.clip_spans, 12, 0x10001));
        assert(!D::held(lc.clip_spans, 5, 0x10001) && D::held(lc.clip_spans, 12, 0x10001));  // the pre-roll isn't a hold
        const D::Demo early = parsed(R"({"type":"demo","frames":60,"actors":[{"id":"hoho","model":{"archive":"AhM","file":"ah.bdl"},"clips":[{"frame":0,"archive":"AhM","file":"arms_hold.bck"}]}]})");
        D::Compiled ec;
        assert(D::compile(early, [](const D::Resource&) { return int32_t(1); }, ec, why) && ec.clip_spans.size() == 1 && !ec.clip_spans[0].preroll);
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"w","character":"wren","clips":[{"frame":0,"clip":"wave","blend":-1}]}]})"), "clip blend must be 0..60"));
    }
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","character":"x","spawn":false}]})"), "spawn and params are for game actors"));
    // a demo that keeps the mods' searchlights lit
    {
        const std::string cam = R"("camera":{"eye":{"keys":[{"frame":0,"value":{"x":0,"y":0,"z":0}}]},"target":{"keys":[{"frame":0,"value":{"x":0,"y":0,"z":1}}]}})";
        assert(parsed(R"({"type":"demo","frames":30,"searchlights":true,)" + cam + "}").searchlights && !parsed(R"({"type":"demo","frames":30,)" + cam + "}").searchlights);
    }
    assert(has(refused(R"({"type":"demo","frames":30,"searchlights":1})"), "searchlights must be true or false"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk","model":{"archive":"Dk","file":"dk.bdl"}}]})"), "one of actor, model, character or resident"));
    // moves_through_hold: parsed, named in the compiled demo by the actor's STB name; refused without a curve to move along
    {
        const D::Demo w = parsed(R"({"type":"demo","frames":120,"actors":[{"id":"w","actor":"Dk","moves_through_hold":true,
            "position":{"keys":[{"frame":0,"value":{"x":0,"y":0,"z":0}},{"frame":100,"value":{"x":500,"y":0,"z":0}}]}}]})");
        assert(w.actors[0].moves_through_hold);
        D::Compiled wc;
        std::string w2;
        assert(D::compile(w, [](const D::Resource&) { return -1; }, wc, w2) && wc.through_hold == std::vector<std::string>{"Dk"});
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"w","actor":"Dk","moves_through_hold":true,"position":{"keys":[{"frame":0,"value":{"x":0,"y":0,"z":0}}]}}]})"), "moves_through_hold needs"));
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"w","actor":"Dk","moves_through_hold":1}]})"), "moves_through_hold is true or false"));
    }
    // a resident: the room's own character (Ho Ho), bound by its name, never spawned; its clips from any archive (the
    // game_clips copy AhM, its own Ah) go into the demo's archive as a game actor's do
    {
        const D::Demo r = parsed(R"({"type":"demo","frames":120,"actors":[{"id":"hoho","resident":"Ah","rotation":{"keys":[{"frame":0,"value":{"x":0,"y":180,"z":0}}]},
            "clips":[{"frame":0,"archive":"AhM","file":"arms_out.bck","loop":false},{"frame":60,"archive":"Ah","file":"ah_wait01.bck"}]}]})");
        assert(r.actors.size() == 1 && r.actors[0].kind == D::Actor::Kind::Game && r.actors[0].resident && !r.actors[0].spawn && r.actors[0].actor == "Ah" && r.actors[0].clips.size() == 2);
        const D::Resolver any = [](const D::Resource& x) -> int32_t { return x.file == "arms_out.bck" ? 0x30 : x.file == "ah_wait01.bck" ? 0x8 : -1; };
        D::Compiled rc;
        std::string w;
        assert(D::compile(r, any, rc, w) && rc.participants == std::vector<std::string>{"Ah"} && rc.cast.size() == 1 && !rc.cast[0].spawn && rc.virtual_ids.size() == 2);
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"h","resident":"Ah","spawn":true}]})"), "a resident is the room's own character"));
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"h","resident":"Link"}]})"), "resident is the stage name of a game character"));
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"h","resident":"Ah"},{"id":"g","actor":"Ah"}]})"), "listed twice"));
    }
    // a package of stages with a wordless scene stands on its own; text, sounds and story actions need the Story Notebook
    {
        namespace N = story_scene_needs;
        auto needs = [](const char* j) { return N::needs_story(mods::json::parse(j)); };
        assert(!needs(R"({"stages":[],"scenes":[{"id":"s","trigger":{"type":"area"},"steps":[{"type":"demo","frames":30},{"type":"fade","direction":"out","frames":10},{"type":"end","then":[{"action":"stage","id":"sky"}]}]}]})"));
        assert(needs(R"({"scenes":[{"id":"s","steps":[{"type":"say","actor":"a","text":"hi","frames":10},{"type":"end"}]}]})"));
        assert(needs(R"({"scenes":[{"id":"s","steps":[{"type":"demo","frames":30,"messages":[{"frame":1,"text":"hi"}]},{"type":"end"}]}]})"));
        assert(needs(R"({"scenes":[{"id":"s","steps":[{"type":"end","then":[{"action":"give","id":"x"}]}]}]})"));
        assert(needs(R"({"scenes":[{"id":"s","trigger":{"type":"talk","actor":"a"},"steps":[{"type":"end"}]}]})"));
        assert(needs(R"({"actors":[]})") && !needs(R"({"stages":[]})"));
        // the Story Notebook as an optional dependency
        assert(N::story_optional(mods::json::parse(R"({"dependencies":[{"id":"story-notebook","optional":true}]})")));
        assert(!N::story_optional(mods::json::parse(R"({"dependencies":[{"id":"story-notebook"}]})")));
        assert(!N::story_optional(mods::json::parse(R"({})")));
    }
    // "spawn": "always": the demo's own copy even when the room has one (a room's actor may wait for its own event)
    const D::Demo own = parsed(R"({"type":"demo","frames":30,"actors":[{"id":"bird","actor":"Dk","spawn":"always","params":2}]})");
    assert(own.actors[0].own && own.actors[0].spawn && own.actors[0].params == 2);
    D::Compiled oc;
    assert(D::compile(own, [](const D::Resource&) -> int32_t { return -1; }, oc, why) && oc.cast.size() == 1 && oc.cast[0].own && oc.cast[0].params == 2);
    assert(!cast.actors[0].own && !cc.cast[0].own);
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk","spawn":"sometimes"}]})"), "spawn must be true, false or \"always\""));

    // the event image that plays it: one PACKAGE staff, PLAY cut naming the STB file
    demo_event_image::Spec spec;
    spec.origin = demo_event_image::Origin{668, 95, -197304, 0};
    std::vector<uint8_t> image;
    assert(demo_event_image::make(spec, image, why));
    demo_event_image::Spec back;
    assert(demo_event_image::validate(image, back, why) && back.file == "moddemo.stb" && back.origin && back.origin->z == -197304.f);
    assert(std::string(reinterpret_cast<const char*>(image.data() + 0xF0)) == "PACKAGE" && std::string(reinterpret_cast<const char*>(image.data() + 0x140)) == "PLAY");
    assert(image[0xF0 + 0x2C + 3] == 11);  // staff type PACKAGE
    image[0x140 + 0x3C] = 0;              // any other byte is refused
    assert(!demo_event_image::validate(image, back, why));
    spec.file = "../x";
    assert(!demo_event_image::make(spec, image, why));
    spec = {};
    assert(demo_event_image::make(spec, image, why) && demo_event_image::validate(image, back, why) && !back.origin);

    // phase 3: joint attach and detach
    const char* kCarry = R"({"type":"demo","frames":240,"origin":"link",
      "actors":[{"id":"bird","actor":"Dk","position":{"keys":[{"frame":0,"value":{"x":0,"y":800,"z":1000}}]}},
                {"id":"baker","character":"baker"},
                {"id":"hero","actor":"Link","modes":[{"frame":0,"mode":"wait"},{"frame":100,"clip":"udeage_onetime.bck"}]}],
      "attach":[{"frame":10,"actor":"baker","to":"bird","joint":"j_dk_ashi_r3","offset":{"x":0,"y":-120,"z":0},"rotation":{"x":0,"y":180,"z":0},"upright":true},
                {"frame":120,"actor":"hero","to":"bird","joint":"j_dk_ago"}],
      "detach":[{"frame":90,"actor":"baker","fall":true}]})";
    const D::Demo carry = parsed(kCarry);
    assert(carry.attach.size() == 2 && carry.attach[0].release == 90 && carry.attach[0].fall && !carry.attach[1].fall && carry.attach[1].release == D::kNoRelease);
    assert(carry.attach[0].offset.y == -120 && carry.attach[0].upright && !carry.attach[1].upright && carry.attach[0].rotation.y == 180 && carry.attach[1].joint == "j_dk_ago");
    // Link carried in a mode that isn't one of his clips
    std::string early = kCarry;
    early.replace(early.find("\"frame\":120,\"actor\":\"hero\""), 12, "\"frame\":50,");
    assert(has(refused(early), "carried Link plays one of his demo clips"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"}],"attach":[{"frame":0,"actor":"a","to":"a","joint":"j"}]})"), "carry itself"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"}],"attach":[{"frame":0,"actor":"a","to":"nobody","joint":"j"}]})"), "must be demo actors"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"},{"id":"m","model":{"archive":"Dk","file":"dk.bdl"}}],"attach":[{"frame":0,"actor":"m","to":"a","joint":"j"}]})"), "can't carry or be carried"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"},{"id":"b","actor":"Kb"}],"detach":[{"frame":5,"actor":"b"}]})"), "detach needs an attach"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"},{"id":"b","actor":"Kb"}],"attach":[{"frame":5,"actor":"b","to":"a","joint":"j"}],"detach":[{"frame":5,"actor":"b"}]})"), "without an attach before it"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"},{"id":"b","actor":"Kb"},{"id":"c","actor":"Bk"}],"attach":[{"frame":0,"actor":"b","to":"a","joint":"j"},{"frame":5,"actor":"b","to":"c","joint":"j"}]})"), "carried twice"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"},{"id":"b","actor":"Kb"},{"id":"c","actor":"Bk"}],"attach":[{"frame":0,"actor":"b","to":"a","joint":"j"},{"frame":5,"actor":"c","to":"b","joint":"j"}]})"), "carries while it is carried"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"},{"id":"b","actor":"Kb"}],"attach":[{"frame":0,"actor":"b","to":"a","joint":"j"}],"detach":[{"frame":5,"actor":"b","fall":1}]})"), "fall must be true or false"));
    // detached first, then carried by another: fine
    const D::Demo pass = parsed(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"},{"id":"b","actor":"Kb"},{"id":"c","actor":"Bk"}],
      "attach":[{"frame":0,"actor":"b","to":"a","joint":"j"},{"frame":10,"actor":"b","to":"c","joint":"j"}],"detach":[{"frame":10,"actor":"b"}]})");
    assert(pass.attach[0].release == 10 && pass.attach[1].release == D::kNoRelease);
    // the pose: identity joint at (100,200,300) scaled 2 -> offset scaled, rotation kept; ZXY angles round-trip
    {
        demo_attach_math::M34 j = {2, 0, 0, 100, 0, 2, 0, 200, 0, 0, 2, 300};
        float p[3]; int16_t r[3];
        assert(demo_attach_math::pose(j, {0, -60, 10}, {0, 90, 0}, p, r));
        assert(p[0] == 100 && p[1] == 80 && p[2] == 320 && r[0] == 0 && r[1] == 16384 && r[2] == 0);
        float m[9];
        demo_attach_math::zxy({20, -70, 35}, m);
        demo_attach_math::M34 k = {m[0], m[1], m[2], 0, m[3], m[4], m[5], 0, m[6], m[7], m[8], 0};
        assert(demo_attach_math::pose(k, {}, {}, p, r));
        auto near = [](int16_t a, float degrees) { return std::abs(int(a) - int(std::lround(degrees * 32768.f / 180.f))) <= 2; };
        assert(near(r[0], 20) && near(r[1], -70) && near(r[2], 35));
        // joint turned 90 degrees about Y, offset along its X: lands on world -Z
        demo_attach_math::zxy({0, 90, 0}, m);
        demo_attach_math::M34 y = {m[0], m[1], m[2], 0, m[3], m[4], m[5], 0, m[6], m[7], m[8], 0};
        assert(demo_attach_math::pose(y, {50, 0, 0}, {0, 90, 0}, p, r) && std::fabs(p[2] + 50) < 1e-3f && std::fabs(p[0]) < 1e-3f && r[1] == -32768);
        // upright keeps the heading only: a joint rolled 90 degrees and turned 30 gives yaw 30
        demo_attach_math::zxy({0, 30, 90}, m);
        demo_attach_math::M34 rolled = {m[0], m[1], m[2], 0, m[3], m[4], m[5], 0, m[6], m[7], m[8], 0};
        assert(demo_attach_math::pose(rolled, {}, {}, p, r, true) && r[0] == 0 && r[2] == 0 && near(r[1], 30));
        assert(demo_attach_math::pose(rolled, {}, {}, p, r, false) && near(r[2], 90));
        demo_attach_math::M34 broken = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        assert(!demo_attach_math::pose(broken, {}, {}, p, r));
        // an attach's blend: eased from where the actor was, angles the short way round (170 -> -170 passes 180)
        {
            const float from[3] = {0, 0, 0};
            const int16_t from_a[3] = {0, int16_t(30947), 0};  // 170 degrees
            float q[3] = {100, 50, -20};
            int16_t qa[3] = {0, int16_t(-30947), 0};            // -170 degrees
            demo_attach_math::blend(from, from_a, 0.5f, q, qa);
            assert(std::fabs(q[0] - 50) < 1e-3f && std::fabs(q[1] - 25) < 1e-3f && qa[1] == -32768);
            float z[3] = {100, 50, -20};
            int16_t za[3] = {0, 0, 0};
            demo_attach_math::blend(from, from_a, 0.f, z, za);
            assert(z[0] == 0 && za[1] == 30947);
            float o[3] = {100, 50, -20};
            int16_t oa[3] = {0, 0, 0};
            demo_attach_math::blend(from, from_a, 1.f, o, oa);
            assert(o[0] == 100 && oa[1] == 0);
        }
        assert(parsed(R"({"type":"demo","frames":90,"actors":[{"id":"bird","actor":"Dk"},{"id":"hero","actor":"Link","modes":[{"frame":0,"clip":"a.bck"}]}],
          "attach":[{"frame":10,"actor":"hero","to":"bird","joint":"j","blend":8}]})").attach[0].blend == 8);
        assert(has(refused(R"({"type":"demo","frames":90,"actors":[{"id":"bird","actor":"Dk"},{"id":"hero","actor":"Link","modes":[{"frame":0,"clip":"a.bck"}]}],
          "attach":[{"frame":10,"actor":"hero","to":"bird","joint":"j","blend":61}]})"), "attach blend must be 0..60"));
    }

    // phase 5: time and weather through the event's LIGHT staff
    const D::Demo night = parsed(R"({"type":"demo","frames":200,"camera":{"eye":{"keys":[{"frame":0,"value":{"x":0,"y":0,"z":0}}]},"target":{"keys":[{"frame":0,"value":{"x":0,"y":0,"z":1}}]}},
      "time":[{"frame":0,"hour":22.5},{"frame":120,"hour":3}],"weather":[{"frame":30,"rain":1},{"frame":120,"rain":0.25},{"frame":180,"rain":0}],"keep_weather":true})");
    assert(night.time.size() == 2 && night.weather.size() == 3 && night.keep_weather && !night.keep_time);
    const auto points = D::light_points(night);
    assert(points.size() == 4 && points[0].frame == 0 && points[0].hour == 22.5f && !points[0].rain);
    assert(points[1].frame == 30 && points[1].rain == 1.f && !points[1].hour);
    assert(points[2].frame == 120 && points[2].hour == 3.f && points[2].rain == 0.25f && points[3].frame == 180 && points[3].rain == 0.f);
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"}],"time":[{"frame":0,"hour":24}]})"), "hour 0..24"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"}],"weather":[{"frame":0,"rain":2}]})"), "rain 0..1"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"}],"weather":[{"frame":5,"rain":1},{"frame":5,"rain":0}]})"), "frames must increase"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"}],"keep_time":true})"), "keep_time needs a time change"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"}],"time":[{"frame":0,"hour":1},{"frame":1,"hour":2},{"frame":2,"hour":3},{"frame":3,"hour":4},{"frame":4,"hour":5}],
      "weather":[{"frame":5,"rain":1},{"frame":6,"rain":1},{"frame":7,"rain":1},{"frame":8,"rain":0}]})"), "at most at 8 frames"));
    // fades: fade_out at a frame (the game's 30 frames by default), fade_in at once (the curtain holds the black), 28 in
    {
        const D::Demo f = parsed(R"({"type":"demo","frames":200,"actors":[{"id":"a","actor":"Dk"}],"fade_out":{"frame":150}})");
        assert(f.fade_out && f.fade_out->frame == 150 && f.fade_out->frames == D::kFadeOutFrames && !f.fade_in);
        const D::Demo g = parsed(R"({"type":"demo","frames":200,"actors":[{"id":"a","actor":"Dk"}],"fade_in":{}})");
        assert(g.fade_in && g.fade_in->frames == D::kFadeInFrames && g.fade_in->hold == D::kFadeHoldFrames && !g.fade_out);
        const D::Demo h = parsed(R"({"type":"demo","frames":200,"actors":[{"id":"a","actor":"Dk"}],"fade_in":{"hold":12,"frames":40},"fade_out":{"frame":170,"frames":20}})");
        assert(h.fade_in->hold == 12 && h.fade_in->frames == 40 && h.fade_out->frame == 170 && h.fade_out->frames == 20);
        assert(D::kFadeOutFrames == 30 && D::kFadeHoldFrames == 0 && D::kFadeInFrames == 28);  // 60 out, 55 in at 60 fps
        // a colour (the flights' cloud pass): packed for the game's fade colour, its alpha byte left to the game; black without
        const D::Demo w = parsed(R"({"type":"demo","frames":200,"actors":[{"id":"a","actor":"Dk"}],"fade_out":{"frame":190,"frames":12,"color":[0.92,0.95,1.0]},"fade_in":{"color":[1,1,1]}})");
        assert(w.fade_out->color == 0xEBF2FF00u && w.fade_in->color && *w.fade_in->color == 0xFFFFFF00u);
        assert(f.fade_out->color == 0 && !g.fade_in->color && D::fade_color(0, 0, 0) == 0 && D::fade_color(2, -1, 0.5f) == 0xFF008000u);
    }
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"}],"fade_out":{}})"), "fade_out needs a frame inside the demo"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"}],"fade_out":{"frame":31}})"), "fade_out needs a frame inside the demo"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"}],"fade_out":{"frame":10,"frames":0}})"), "fade_out frames must be 1..300"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"}],"fade_in":{"black":3}})"), "unknown fade_in field"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"}],"fade_out":{"frame":10,"color":[1,1]}})"), "fade_out color is [red, green, blue]"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"}],"fade_in":{"color":[1,2,1]}})"), "fade_in color is [red, green, blue]"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"}],"fade_in":{"hold":40}})"), "fade_in hold must be a frame inside the demo"));
    assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"a","actor":"Dk"}],"fade_in":true})"), "unknown fade_in field"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"fade_in":{"hold":30},"fade_out":{"frame":20}})"), "fade_out must come after fade_in's hold"));
    // a shouted line: size marks become the game's size tag when shown; a size the game can't take is refused
    assert(parsed(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"messages":[{"frame":5,"text":"{big}WREN!!"}]})").messages[0].text == "{big}WREN!!");
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"messages":[{"frame":5,"text":"{size:400}WREN!!"}]})"), "50..250"));
    // a room actor hidden for the demo, or shown by a 0/1 track: left out of the demo's cast when that's all it does
    {
        const D::Demo h = parsed(R"({"type":"demo","frames":200,"actors":[{"id":"a","actor":"Dk"},{"id":"hoho","actor":"Ah","hidden":true},{"id":"door","actor":"door10","show":{"keys":[{"frame":0,"value":0},{"frame":120,"value":1}]}}]})");
        assert(h.actors[1].hidden && !D::shown(h.actors[1], 0) && !D::shown(h.actors[1], 150) && !h.actors[1].spawn);
        assert(!D::shown(h.actors[2], 0) && !D::shown(h.actors[2], 119) && D::shown(h.actors[2], 120) && D::shown(h.actors[0], 5));
        assert(D::visibility_only(h.actors[1]) && D::visibility_only(h.actors[2]) && !D::visibility_only(h.actors[0]));
        D::Compiled hc;
        std::string hw;
        assert(D::compile(h, [](const D::Resource&) { return int32_t(0); }, hc, hw) && hc.participants == (std::vector<std::string>{"Dk"}));
    }
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk","hidden":1}]})"), "hidden must be true or false"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk","hidden":true,"show":{"keys":[{"frame":0,"value":1}]}}]})"), "not both"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk","show":{"keys":[{"frame":0,"value":0.5}]}}]})"), "0 (not drawn) or 1"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Link","hidden":true}]})"), "room's own actors"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk","params":2,"hidden":true}]})"), "room's own actors"));
    assert(parsed(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk","spawn":false,"hidden":true}]})").actors[0].hidden);  // spawn false: the room's own
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk","spawn":"always","hidden":true}]})"), "room's own actors"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk","spawn":true,"hidden":true}]})"), "room's own actors"));
    // doors: a room's door opened or closed at a frame (by its stage name, params picking one of several)
    {
        const D::Demo dd = parsed(R"({"type":"demo","frames":200,"actors":[{"id":"a","actor":"Dk"}],"doors":[{"frame":40,"actor":"door10","params":"0x0FFFF009","action":"open"},{"frame":150,"actor":"door10","action":"close"}]})");
        assert(dd.doors.size() == 2 && dd.doors[0] == (D::DoorMove{40, "door10", 0x0FFFF009u, true}) && dd.doors[1].params == std::nullopt && !dd.doors[1].open);
    }
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"doors":[{"frame":5,"actor":"door10","action":"lift"}]})"), "open or close"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"doors":[{"frame":60,"actor":"door10","action":"open"}]})"), "frame inside the demo"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"doors":[{"frame":5,"action":"open"}]})"), "door actor"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"doors":[{"frame":9,"actor":"d","action":"open"},{"frame":5,"actor":"d","action":"close"}]})"), "frame order"));
    // music: cues started or stopped at demo frames
    {
        const D::Demo m = parsed(R"({"type":"demo","frames":400,"actors":[{"id":"a","actor":"Dk"}],"music":[{"frame":318,"cue":"flight_up_2b","action":"start"},{"frame":390,"cue":"flight.up","action":"stop","fade_frames":30}]})");
        assert(m.music.size() == 2 && m.music[0] == (D::MusicCue{318, "flight_up_2b", true, 0}) && m.music[1] == (D::MusicCue{390, "flight.up", false, 30}));
    }
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"music":[{"frame":60,"cue":"x","action":"start"}]})"), "a frame inside the demo"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"music":[{"frame":5,"cue":"x y","action":"start"}]})"), "textual id"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"music":[{"frame":5,"cue":"x","action":"play"}]})"), "start or stop"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"music":[{"frame":5,"cue":"x","action":"stop","fade_frames":601}]})"), "0..600"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"music":[{"frame":9,"cue":"x","action":"start"},{"frame":5,"cue":"y","action":"start"}]})"), "frame order"));
    // shakes: a jolt (no frames) or a quake (frames), strength 1..8 (default 4), rumble (default true)
    {
        const D::Demo q = parsed(R"({"type":"demo","frames":200,"actors":[{"id":"a","actor":"Dk"}],"shakes":[{"frame":5},{"frame":10,"frames":20,"strength":3,"rumble":false},{"frame":30,"strength":8},{"frame":100,"frames":100}]})");
        assert(q.shakes.size() == 4 && q.shakes[0] == (D::Shake{5, 0, 4, true}) && q.shakes[1] == (D::Shake{10, 20, 3, false}));
        assert(q.shakes[2] == (D::Shake{30, 0, 8, true}) && q.shakes[3] == (D::Shake{100, 100, 4, true}));
    }
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"shakes":[{"frame":60}]})"), "a shake needs a frame inside the demo"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"shakes":[{"frame":50,"frames":11}]})"), "frames must end inside the demo"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"shakes":[{"frame":5,"strength":9}]})"), "shake strength must be 1..8"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"shakes":[{"frame":5,"strength":0}]})"), "shake strength must be 1..8"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"shakes":[{"frame":5,"rumble":1}]})"), "rumble must be true or false"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"shakes":[{"frame":9},{"frame":5}]})"), "frame order"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"shakes":[{"frame":5,"frames":20},{"frame":10},{"frame":15,"frames":5}]})"), "quakes may not overlap"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"shakes":[{"frame":5,"power":2}]})"), "a shake needs a frame"));
    // a model's eyes: a texture pattern animation of the archive it plays from the start (daDemo00's btp)
    assert(parsed(R"({"type":"demo","frames":60,"actors":[{"id":"h","model":{"archive":"AhM","file":"ah.bdl"},"btp":{"archive":"AhM","file":"maba.btp"}}]})").actors[0].btp == (D::Resource{"AhM", "maba.btp"}));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"h","actor":"Ah","btp":{"archive":"Ah","file":"maba.btp"}}]})"), "btp is for a model"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"h","model":{"archive":"AhM","file":"ah.bdl"},"btp":{"archive":"AhM","file":"maba.bck"}}]})"), "btp"));
    // a message's voice: a name, a game clip by number (opening sound or tag), or none
    {
        const D::Demo v = parsed(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"messages":[{"frame":5,"text":"Hoy!","voice":"aryll_hoy"},{"frame":20,"text":"Ho ho!","voice":"ho_ho"},{"frame":30,"text":"...","voice":{"opening":173}},{"frame":40,"text":"Yuk!","voice":{"tag":125}},{"frame":50,"text":"Quiet."}]})");
        using K = text_voice::Voice::Kind;
        assert(v.messages[0].voice == (text_voice::Voice{K::Opening, 95}) && v.messages[1].voice == (text_voice::Voice{K::Tag, 259}));
        assert(v.messages[2].voice == (text_voice::Voice{K::Opening, 173}) && v.messages[3].voice == (text_voice::Voice{K::Tag, 125}) && v.messages[4].voice.kind == K::None);
        std::u16string t = u"Ho ho!";
        text_voice::apply_text(v.messages[1].voice, t);
        assert(t.size() == 10 && t[0] == 0x0E && t[1] == 4 && t[2] == 259 && t[3] == 0 && t.substr(4) == u"Ho ho!");
        std::u16string u = u"Hoy!";
        text_voice::apply_text(v.messages[0].voice, u);  // an opening sound: the text as it is
        assert(u == u"Hoy!" && text_voice::opening(v.messages[0].voice) == 95 && text_voice::opening(v.messages[1].voice) == 0);
        assert(parsed(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"messages":[{"frame":5,"text":"WREN!!","voice":"orca_yell"}]})").messages[0].voice == (text_voice::Voice{K::Opening, 6}));  // an old man's yell
        for (const auto& n : text_voice::kNamed) assert(n.voice.kind == K::None || (n.voice.kind == K::Opening ? text_voice::opening_known(n.voice.value) : std::find(std::begin(text_voice::kTags), std::end(text_voice::kTags), n.voice.value) != std::end(text_voice::kTags)));
    }
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"messages":[{"frame":5,"text":"x","voice":"wren"}]})"), "unknown voice \"wren\""));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"messages":[{"frame":5,"text":"x","voice":{"opening":16}}]})"), "not one the game's messages use"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"messages":[{"frame":5,"text":"x","voice":{"tag":1}}]})"), "not one the game's messages use"));
    assert(has(refused(R"({"type":"demo","frames":60,"actors":[{"id":"a","actor":"Dk"}],"messages":[{"frame":5,"text":"x","voice":{"opening":95,"tag":259}}]})"), "voice must be a name"));
    // the image: PACKAGE and LIGHT staff, WAIT then CHANGE cuts with the game's Hour / Weather properties
    demo_event_image::Spec lit;
    lit.origin = demo_event_image::Origin{1, 2, 3, 0};
    for (uint32_t i = 0; i < points.size(); ++i) lit.light.push_back({D::kLightStartFlag0 + i, D::kLightEndFlag0 + i, points[i].hour, points[i].rain && *points[i].rain > 0});
    lit.light_wait_flag = D::kLightWaitFlag;
    std::vector<uint8_t> lit_image;
    assert(demo_event_image::make(lit, lit_image, why));
    demo_event_image::Spec lit_back;
    assert(demo_event_image::validate(lit_image, lit_back, why) && lit_back.light == lit.light && lit_back.origin && lit_back.origin->y == 2.f && lit_back.light_wait_flag == 20);
    auto word = [&](size_t at) { return uint32_t(lit_image[at]) << 24 | uint32_t(lit_image[at + 1]) << 16 | uint32_t(lit_image[at + 2]) << 8 | lit_image[at + 3]; };
    assert(word(0x40 + 0x7C) == 2 && word(0x40 + 0x2C) == 0 && word(0x40 + 0x30) == 1);  // the event's two staffs
    assert(std::string(reinterpret_cast<const char*>(lit_image.data() + 0x140)) == "LIGHT" && word(0x140 + 0x2C) == 9 && word(0x140 + 0x30) == 1);
    const uint32_t cut_at = word(2 * 8), prop_at = word(3 * 8);
    assert(word(2 * 8 + 4) == 6 && cut_at == 0x190);
    assert(std::string(reinterpret_cast<const char*>(lit_image.data() + cut_at + 0x50)) == "WAIT" && word(cut_at + 0x50 + 0x34) == 20 && word(cut_at + 0x50 + 0x3C) == 2);
    const uint32_t change2 = cut_at + 4 * 0x50;  // frame 120: hour 3 and rain
    assert(std::string(reinterpret_cast<const char*>(lit_image.data() + change2)) == "CHANGE" && word(change2 + 0x28) == 42 && word(change2 + 0x2C) == 0xFFFFFFFFu && word(change2 + 0x34) == 23);
    const uint32_t hour = prop_at + word(change2 + 0x38) * 0x40;
    assert(std::string(reinterpret_cast<const char*>(lit_image.data() + hour)) == "Hour" && word(hour + 0x24) == 0);
    const uint32_t weather = prop_at + word(hour + 0x30) * 0x40;
    assert(std::string(reinterpret_cast<const char*>(lit_image.data() + weather)) == "Weather" && word(weather + 0x24) == 3 && word(word(5 * 8) + word(weather + 0x28) * 4) == 0);
    assert(word(cut_at + 5 * 0x50 + 0x38) == 0xFFFFFFFFu && word(cut_at + 5 * 0x50 + 0x3C) == 0xFFFFFFFFu);  // rain 0: no property, last cut
    lit_image[change2 + 0x2B] = 0;  // a changed flag is refused
    assert(!demo_event_image::validate(lit_image, lit_back, why));
    demo_event_image::Spec clash = lit;
    clash.light[1].start_flag = 5;  // the event's finish flag
    assert(!demo_event_image::make(clash, lit_image, why) && has(why, "distinct"));
    clash = lit;
    clash.light[0].hour = 24.f;
    assert(!demo_event_image::make(clash, lit_image, why));
    // messages across demos: the window keeps the last code it took, so the next demo continues the
    // alternation (a demo after one that ended on 889 starts on 891)
    {
        assert(D::first_message_code(0) == 0 && D::first_message_code(889) == 1 && D::first_message_code(891) == 0 && D::first_message_code(1234) == 0);
        D::Compiled shifted;
        assert(D::compile(d, ids, shifted, why, D::first_message_code(889)));
        demo_stb::File sf;
        assert(demo_stb::parse(shifted.stb, sf, why));
        const std::string st = demo_stb::dump(sf);
        assert(has(st, "== JMSG \"message\"\n  f60 MESSAGE = u32 891\n  f150 MESSAGE = u32 889\n"));
        // two demos in a row with one message each never repeat a code
        uint32_t last = 0;
        for (int demo = 0; demo < 4; ++demo) {
            const uint32_t code = D::demo_message_code(0, D::first_message_code(last));
            assert(code != last);
            last = code;
        }
    }
    // a demo step right after another waits for the previous demo's cleanup, bounded
    {
        namespace G = demo_start_gate;
        G::Gate g;
        assert(g.step(false, false) == G::Step::GiveUp);  // nothing waiting
        g.arm();
        for (int i = 0; i < 10; ++i) assert(g.step(true, true) == G::Step::Wait);  // cleanup takes 10 ticks
        assert(g.step(false, false) == G::Step::Start && !g.armed && g.ticks == 10);
        g.arm();
        for (uint32_t i = 0; i < G::kLimitTicks; ++i) assert(g.step(true, true) == G::Step::Wait);
        assert(g.step(true, true) == G::Step::GiveUp && !g.armed);  // never cleared: gives up
        g.arm();
        assert(g.step(false, true) == G::Step::GiveUp);  // another demo took over meanwhile
    }
    // the cast a demo hands on to the next demo of its scene: same id for the same thing
    {
        const D::Demo one = parsed(R"({"type":"demo","frames":60,"actors":[{"id":"hoho","model":{"archive":"AhM","file":"ah.bdl"}},
            {"id":"wren","character":"wren"},{"id":"roc","actor":"Dk","params":"0x00000001"},{"id":"bird","model":{"archive":"Kamome","file":"ka.bdl"}},
            {"id":"r","actor":"Ah","hidden":true},{"id":"link","actor":"Link"}]})");
        const D::Demo two = parsed(R"({"type":"demo","frames":60,"actors":[{"id":"roc","actor":"Dk","params":"0x00000001"},
            {"id":"hoho","model":{"archive":"AhM","file":"ah.bdl"}},{"id":"wren","character":"wren"},{"id":"bird","model":{"archive":"Kamome","file":"kb.bdl"}},
            {"id":"r","actor":"Ah","hidden":true},{"id":"link","actor":"Link"}]})");
        assert(D::carried(one.actors, two.actors) == (std::vector<std::string>{"roc", "hoho", "wren"}));  // not the bird (another model), not hidden ones or Link
        auto other = two;
        other.actors[0].params = 2;           // another Dk
        other.actors[2].character = "nine";   // another character under the same id
        assert(D::carried(one.actors, other.actors) == (std::vector<std::string>{"hoho"}));
        assert(D::carried(one.actors, {}).empty() && D::carried({}, two.actors).empty());
        // a chained demo with six messages still carries its cast: the capture's frame (the game's counter) reaches
        // the end before the game ends the demo on its own time; one step of lag a message would have missed it
        {
            const uint32_t at[6] = {10, 11, 20, 35, 50, 55}, frames = 60;
            uint32_t game = 0, stb = 0, next = 0, wait = 0, counted = 0;
            bool suspended = false, captured = false, lagged = false;
            while (stb < frames) {  // the game ends the demo when its own time reaches the end
                ++game;
                if (suspended && wait == 0) suspended = false, ++next;
                if (suspended) --wait;
                else if (++stb; next < 6 && stb == at[next]) suspended = true, wait = 3 + next;
                if (suspended) ++counted;
                captured |= stb < frames && D::carry_due(game, frames);
                lagged |= stb < frames && D::carry_due(game - counted, frames);
            }
            assert(captured && !lagged);
            assert(!D::carry_due(10, 0) && !D::carry_due(57, 60) && D::carry_due(58, 60));
        }
    }
    // a demo with model actors stays on its first frame until they are in (and drawn once), bounded
    {
        namespace G = demo_start_gate;
        G::ModelsWait w;
        w.arm(false);
        assert(!w.step(true, false));  // no models: never waits
        w.arm(true);
        assert(!w.step(false, false) && w.steps == 0);  // not playing yet
        assert(!w.step(true, false));                    // the first update makes the actors
        assert(w.step(true, false) && w.step(true, false) && w.step(true, false));  // loading
        assert(w.step(true, true));                      // in: one step more for the first draw
        assert(!w.step(true, true) && !w.pending);       // goes on
        assert(!w.step(true, false));
        w.arm(true);
        assert(!w.step(true, false));
        for (int i = 0; i < 29; ++i) assert(w.step(true, false));
        assert(!w.step(true, false) && !w.pending);  // never in: goes on after 30 steps
        // the room's actors it hides wait for the models: the resident a model stands in for stays drawn till then
        w.arm(true);
        assert(!w.hides(false) && w.hides(true));
        w.arm(false);
        assert(w.hides(false));  // no models, or the wait is over: at once
    }
    {
        // Link without a position track stays where he stands through his modes (a clip of his would put him at the
        // world's origin): his place at the start becomes his one key, in the demo's frame
        D::Demo roc = parsed(R"({"type":"demo","frames":300,"actors":[{"id":"link","actor":"Link","rotation":{"keys":[{"frame":0,"value":{"x":0,"y":95,"z":0}}]},
            "modes":[{"frame":0,"mode":"wait"}]}]})");
        const D::Vec here{298828.3f, 537.5f, -201748.4f}, origin{298000, 500, -201000};
        assert(D::pin_link(roc, here, origin, 30) && roc.actors[0].position.keys.size() == 1 && roc.actors[0].position.keys[0].frame == 0);
        const D::Vec back = D::to_world(origin, 30, roc.actors[0].position.keys[0].value);
        assert(std::fabs(back.x - here.x) < 0.05f && std::fabs(back.y - here.y) < 0.01f && std::fabs(back.z - here.z) < 0.05f);
        assert(!D::pin_link(roc, here, origin, 30));  // a track now (or one of its own): unchanged
        D::Demo unpinned = parsed(R"({"type":"demo","frames":30,"actors":[{"id":"link","actor":"Link"}]})");
        assert(!D::pin_link(unpinned, here, {}, 0) && unpinned.actors[0].position.keys.empty());  // no modes: the demo leaves him alone
        // issue #285: Link starts a demo at his first position key (world keys: the world; an origin:
        // turned by the demo's angle around it), facing his first rotation key; without a position
        // track he stays where he is
        const D::Demo world = parsed(R"({"type":"demo","frames":120,"actors":[{"id":"link","actor":"Link",
            "position":{"keys":[{"frame":0,"value":{"x":-1800,"y":95,"z":-199300}},{"frame":41,"value":{"x":-1500,"y":95,"z":-199300}}]}}]})");
        auto start = D::link_start(world, {}, 0);
        assert(start && start->position == (D::Vec{-1800, 95, -199300}) && !start->heading);
        const D::Demo turned = parsed(R"({"type":"demo","frames":120,"origin":"link","angle":90,"actors":[{"id":"link","actor":"Link",
            "position":{"keys":[{"frame":30,"value":{"x":100,"y":0,"z":0}}]},"rotation":{"keys":[{"frame":0,"value":{"x":0,"y":135,"z":0}}]},
            "modes":[{"frame":0,"mode":"walk"}]}]})");
        start = D::link_start(turned, {1000, 50, -2000}, 90);
        assert(start && std::fabs(start->position.x - 1000) < 0.01f && start->position.y == 50 && std::fabs(start->position.z - (-2100)) < 0.01f);
        assert(start->heading && std::fabs(*start->heading - (-135)) < 0.01f);  // 135 + 90, as -180..180
        const D::Demo still = parsed(R"({"type":"demo","frames":120,"actors":[{"id":"link","actor":"Link","modes":[{"frame":0,"mode":"walk"}]},
            {"id":"bird","actor":"Dk","position":{"keys":[{"frame":0,"value":{"x":1,"y":2,"z":3}}]}}]})");
        assert(!D::link_start(still, {}, 0));
    }
    {
        // the log of what Link's head turns to: once when it changes, and when it ends
        std::string looking;
        assert(D::look_note(looking, "the place 10,20,-30", 12) == "Link looks at the place 10,20,-30 from demo frame 12");
        assert(D::look_note(looking, "the place 10,20,-30", 13).empty());
        assert(D::look_note(looking, "wren (during his clip)", 40) == "Link looks at wren (during his clip) from demo frame 40");
        assert(D::look_note(looking, "", 80) == "Link looks where he will again (demo frame 80)" && looking.empty());
        assert(D::look_note(looking, "", 81).empty());
    }
    {
        // the demo's first picture (held from the first frame after the step before it): frame 0 of its camera, in the world
        const D::Demo shot = parsed(R"({"type":"demo","frames":90,"camera":{"eye":{"keys":[{"frame":0,"value":{"x":100,"y":200,"z":0}},{"frame":60,"value":{"x":0,"y":0,"z":0}}]},
            "target":{"keys":[{"frame":0,"value":{"x":0,"y":20,"z":0}}]},"fovy":{"keys":[{"frame":0,"value":40},{"frame":30,"value":60}]}}})");
        auto first = D::first_shot(shot, {}, 0);
        assert(first && first->eye == (D::Vec{100, 200, 0}) && first->centre == (D::Vec{0, 20, 0}) && first->fovy && *first->fovy == 40);
        first = D::first_shot(shot, {1000, 50, -2000}, 90);  // turned around the origin as the tracks are
        assert(first && std::fabs(first->eye.x - 1000) < 0.01f && first->eye.y == 250 && std::fabs(first->eye.z - (-2100)) < 0.01f);
        const D::Demo none = parsed(R"({"type":"demo","frames":30,"actors":[{"id":"bird","actor":"Dk","position":{"keys":[{"frame":0,"value":{"x":1,"y":2,"z":3}}]}}]})");
        assert(!D::first_shot(none, {}, 0));
    }
    // a demo slot's yaw turned by the demo's angle (the update's placement, applied at create for frame 0)
    assert(D::yaw_to_world(0x4000, 90) == int16_t(0x8000) && D::yaw_to_world(0, -90) == int16_t(-0x4000) && D::yaw_to_world(100, 0) == 100);
    {
        // Link's look_at: an actor id from the start, or a list of {frame, actor} (null: his own look again)
        const D::Demo roc = parsed(R"({"type":"demo","frames":300,"actors":[{"id":"roc","character":"roc-1"},
            {"id":"link","actor":"Link","look_at":[{"frame":0,"actor":null},{"frame":40,"actor":"roc"},{"frame":200,"actor":null}],
             "modes":[{"frame":0,"mode":"wait"}]}]})");
        const D::Actor& link = roc.actors[1];
        assert(D::look_target(link, 0).empty() && D::look_target(link, 39).empty() && D::look_target(link, 40) == "roc" && D::look_target(link, 199) == "roc" &&
               D::look_target(link, 200).empty());
        const D::Demo whole = parsed(R"({"type":"demo","frames":30,"actors":[{"id":"roc","character":"roc-1"},{"id":"link","actor":"Link","look_at":"roc"}]})");
        assert(D::look_target(whole.actors[1], 0) == "roc" && D::look_target(whole.actors[1], 30) == "roc");
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"link","actor":"Link","look_at":"nobody"}]})"), "unknown demo actor nobody"));
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"link","actor":"Link","look_at":"link"}]})"), "not Link"));
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"roc","character":"roc-1","look_at":"roc"}]})"), "Link's"));
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"roc","character":"r"},{"id":"link","actor":"Link","look_at":[{"frame":20,"actor":"roc"},{"frame":10,"actor":null}]}]})"),
                   "frame order"));
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"roc","character":"r"},{"id":"link","actor":"Link","look_at":[{"frame":0,"actor":3}]}]})"), "look_at is"));
        // "position_relative": his keys are offsets from where he stands, in the demo's frame (turned by its angle)
        D::Demo run = parsed(R"({"type":"demo","frames":60,"actors":[{"id":"link","actor":"Link","position_relative":true,
            "position":{"keys":[{"frame":0,"value":{"x":0,"y":0,"z":0}},{"frame":30,"value":{"x":0,"y":0,"z":300}}]},"modes":[{"frame":0,"mode":"dash"}]}]})");
        const D::Vec here{5000, 100, -2000}, origin{4000, 0, -2000};
        assert(D::relative_link(run, here, origin, 90));
        const D::Vec first = D::to_world(origin, 90, run.actors[0].position.keys[0].value), last = D::to_world(origin, 90, run.actors[0].position.keys[1].value);
        assert(std::fabs(first.x - here.x) < 0.05f && std::fabs(first.y - here.y) < 0.01f && std::fabs(first.z - here.z) < 0.05f);  // he starts where he stands
        assert(std::fabs((last.x - first.x) - 300) < 0.05f && std::fabs(last.z - first.z) < 0.05f);  // 3 m along the demo's +z, turned 90 degrees: +x
        D::Demo at_link = parsed(R"({"type":"demo","frames":60,"origin":"link","actors":[{"id":"link","actor":"Link","position_relative":true,
            "position":{"keys":[{"frame":0,"value":{"x":0,"y":0,"z":0}}]}}]})");
        assert(D::relative_link(at_link, here, here, 0) && at_link.actors[0].position.keys[0].value == (D::Vec{0, 0, 0}));  // origin at Link: as given
        assert(has(refused(R"({"type":"demo","frames":30,"actors":[{"id":"link","actor":"Link","position_relative":true}]})"), "needs his position keys"));
        D::Demo plain_keys = parsed(R"({"type":"demo","frames":60,"actors":[{"id":"link","actor":"Link","position":{"keys":[{"frame":0,"value":{"x":1,"y":2,"z":3}}]}}]})");
        assert(!D::relative_link(plain_keys, here, origin, 0) && plain_keys.actors[0].position.keys[0].value == (D::Vec{1, 2, 3}));  // without it: unchanged
    }
    particle_emitters();
    std::puts("demo_scene: ok");
    return 0;
}
