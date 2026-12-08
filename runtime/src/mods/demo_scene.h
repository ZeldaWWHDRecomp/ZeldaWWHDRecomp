// SPDX-License-Identifier: MPL-2.0
// A mod scene's "demo" step: keyframe tracks for the camera, game actors (by stage name, Link
// included), models from the player's game archives, sounds, particles and messages, compiled into
// a JStudio STB (demo_stb.h) that the game's own demo system plays. The manifest is parsed and
// checked at load; the STB is built when the step starts, once the game's resource ids are known.
//
// {"type":"demo","frames":240,"origin":"link"|{"x","y","z"},"angle":0,
//  "camera":{"eye":TRACK,"target":TRACK,"fovy":TRACK,"roll":TRACK},
//  "actors":[{"id":"bird","actor":"Dk"|"Link"|"model":{"archive":"Kamome","file":"ka.bdl"},
//             "position":TRACK,"rotation":TRACK,"scale":TRACK,
//             "clips":[{"frame":0,"archive":"Dk","file":"fly1.bck","speed":1,"loop":true,"blend":6}],
//             "modes":[{"frame":0,"mode":2,"data":"hex"},          (Link: demo modes)
//                      {"frame":9,"clip":"x.bck","btp":"x.btp","btk":"x.btk","loop":false,"blend":5}],
//             "data":[{"frame":0,"id":1,"bytes":"hex"}]}],           (raw actor data paragraphs)
//  "sounds":[{"frame":30,"id":22820,"actor":"bird"|"position":{..},"volume":1,"pan":0.5}],
//  "particles":[{"frame":50,"id":33059,"actor":"bird","joint":"j_dk_ashi_r3"|"position":{..}}],
//  "messages":[{"frame":60,"text":"..."}]}
// TRACK = {"curve":"linear"|"smooth"|"bspline"|"step","keys":[{"frame":0,"value":{x,y,z} or number}]}
// Frames are the game's 30 Hz demo frames.
#pragma once
#include "mod_json.h"
#include "text_voice.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace demo_scene {
inline constexpr uint32_t kMaxFrames = 9000, kMaxActors = 24, kMaxKeys = 64, kMaxEvents = 64, kMaxStbBytes = 0xC000;
struct Vec { float x = 0, y = 0, z = 0; bool operator==(const Vec&) const = default; };
enum class Curve { Linear, Smooth, BSpline, Step };
struct Key { uint32_t frame = 0; Vec value; bool operator==(const Key&) const = default; };
struct Track { Curve curve = Curve::Linear; std::vector<Key> keys; bool operator==(const Track&) const = default; };  // scalars use value.x
struct Resource { std::string archive, file; bool operator==(const Resource&) const = default; };
// loop: the clip repeats (the demo's animation mode 1); false plays it once and holds its last frame (mode 3; the
// port also keeps the game's player of the clip from wrapping, story_demo.cpp hold_clips).
// blend: frames from the pose shown before into the clip (the game's morph, 0..60); -1: kDefaultBlend, none for an
// actor's first clip (there is no pose before it)
inline constexpr int32_t kDefaultBlend = 6;
struct Clip { uint32_t frame = 0; Resource resource; float speed = 1; bool loop = true; int32_t blend = -1; bool operator==(const Clip&) const = default; };
// clip: Link's own demo animation (.bck), with loop as for Clip, his face animations (btp, btk: both or
// neither, from the same archive) and blend (frames from his previous pose, 0..60; -1: the game's default)
struct Mode {
    uint32_t frame = 0, mode = 0;
    std::vector<uint8_t> data;
    std::string clip, btp, btk;
    bool loop = true;
    int32_t blend = -1;
    bool operator==(const Mode&) const = default;
};
// a mod character's own clip; blend as for Clip (the character's own morph from its pose, kDefaultBlend when left out)
struct NamedClip { uint32_t frame = 0; std::string clip; bool loop = true; int32_t blend = -1; bool operator==(const NamedClip&) const = default; };
struct Data { uint32_t frame = 0, id = 0; std::vector<uint8_t> bytes; bool operator==(const Data&) const = default; };
// Link's look from a frame on: another demo actor's id (his head and eyes follow it), or "" (his own again)
// whom or where Link looks from a frame: another demo actor (its eyes), a world point (relative to the demo's origin,
// as its keys), or nothing (actor empty, no point: he looks where he will)
struct LookAt { uint32_t frame = 0; std::string actor; std::optional<Vec> position; bool operator==(const LookAt&) const = default; };
// Link's face from a frame while his body clip runs on: his cutscene face (btp + btk of his demo animations, the game's
// demo face data), one of his own player faces (face: daPyFace index, the faces his gameplay shows), or back to his own
// (own: the game's resetDemoTextureAnime)
inline constexpr uint32_t kLinkFaces = 0xAD;  // daPyFace 0..0xAC (0xAD: none)
struct Face {
    uint32_t frame = 0;
    std::string btp, btk;  // his demo archive's (both), or
    int32_t face = -1;     // daPyFace index, or
    bool own = false;      // his own face again
    bool operator==(const Face&) const = default;
};
struct Actor {
    enum class Kind { Game, Link, Model, Character } kind = Kind::Game;
    std::string id, actor;  // demo-local id; the game's stage actor name (Game, Link)
    Resource model;         // Model
    Resource btp;           // Model: a texture pattern animation (its eyes: the blink) the model plays from the start
    std::string character;  // Character: an actor this mod placed (resident villager, mod actor, enemy) by its id
    bool spawn = true;      // Game: created for the demo when the room doesn't have one (and removed after)
    // Game ("resident": its name): the room's own character, driven by the demo through its own animation player (the
    // game's dDemo_setDemoData on its behalf); never created, and back to its own routine from its last pose after
    bool resident = false;
    bool own = false;       // Game ("spawn": "always"): created for the demo even when the room has one
    uint32_t params = 0;    // Game: the spawned actor's parameters
    std::vector<NamedClip> named_clips;  // Character: the mod actor's own clips
    Track position, rotation, scale;
    std::vector<Clip> clips;
    std::vector<Mode> modes;
    std::vector<Data> data;
    // Game: the room's own actor not drawn during the demo (`hidden`), or drawn where `show` (a 0/1 step track) is 1;
    // its state stays as it is (an actor with nothing else to do in the demo isn't part of it: the event holds it)
    bool hidden = false;
    Track show;
    // Link: whom his head and eyes follow (the game's own head code, daPy_lk_c::setNeckAngle through getDemoLookActor:
    // in his wait, walk and dash modes), and his position keys as offsets from where he stands when the demo starts
    std::vector<LookAt> look_at;
    std::vector<Face> faces;  // Link: his face changes at frames while his clip runs on
    bool position_relative = false;
    // Character: kept on the floor under its position track (the game's ground check each frame, as the game keeps
    // its actors on the ground): a walk over a slope or stairs follows them between its keys
    bool ground = false;
    // its position, rotation and scale tracks go on while a demo message holds the demo (the camera, the others and the
    // demo's time wait for the press): a walker keeps walking under a box; its track runs ahead of the demo's time
    // by the hold, as its clips do (clips_through_hold)
    bool moves_through_hold = false;
    bool operator==(const Actor&) const = default;
};
// the actor Link looks at at a demo frame ("" none)
inline std::string look_target(const Actor& link, uint32_t frame) {
    std::string out;
    for (const auto& l : link.look_at)
        if (l.frame <= frame) out = l.actor;
    return out;
}
// the look_at in force at a demo frame (nullptr: none yet)
inline const LookAt* look_at(const Actor& link, uint32_t frame) {
    const LookAt* out = nullptr;
    for (const auto& l : link.look_at)
        if (l.frame <= frame) out = &l;
    return out;
}
// the face change due at a demo frame: the last one at or before it (nullptr: none yet)
inline const Face* face_at(const Actor& link, uint32_t frame) {
    const Face* out = nullptr;
    for (const auto& f : link.faces)
        if (f.frame <= frame) out = &f;
    return out;
}
// whether a demo actor is drawn at a demo frame (hidden / its show track's last key at or before the frame)
inline bool shown(const Actor& a, uint32_t frame) {
    if (a.hidden) return false;
    if (a.show.keys.empty()) return true;
    float v = a.show.keys.front().value.x;
    for (const auto& k : a.show.keys)
        if (k.frame <= frame) v = k.value.x;
    return v != 0;
}
// a room actor the demo only hides or shows (no tracks, clips or data): left out of the demo's cast
inline bool visibility_only(const Actor& a) {
    return a.kind == Actor::Kind::Game && (a.hidden || !a.show.keys.empty()) && a.position.keys.empty() && a.rotation.keys.empty() && a.scale.keys.empty() &&
           a.clips.empty() && a.modes.empty() && a.data.empty();
}
// The cast a demo hands on to the next demo of its scene: an actor of `before` whose id the next demo has for the same
// thing (a model of the same archive file, the same mod-placed character, the same game actor with the same params)
// stays as it is across the seam (story_demo.cpp: not removed at its demo's end, taken over by the next) instead of
// going and being made again. Returns the ids, in `after`'s order.
inline bool carries(const Actor& a, const Actor& b) {
    if (a.id != b.id || a.kind != b.kind || visibility_only(a) || visibility_only(b)) return false;
    switch (a.kind) {
    case Actor::Kind::Model: return a.model == b.model;
    case Actor::Kind::Character: return a.character == b.character;
    case Actor::Kind::Game: return a.actor == b.actor && a.params == b.params && a.own == b.own;
    default: return false;  // Link is always there
    }
}
inline std::vector<std::string> carried(const std::vector<Actor>& before, const std::vector<Actor>& after) {
    std::vector<std::string> out;
    for (const auto& b : after)
        for (const auto& a : before)
            if (carries(a, b)) { out.push_back(b.id); break; }
    return out;
}
// When the carry takes the demo's cast, near its end: by the game's frame counter, which runs on at message points
// while the demo's own time stands, so it is never behind the demo and the capture comes before the game ends it,
// however many messages the demo has (`frames`: the demo's length)
inline constexpr uint32_t kCarryLead = 2;
inline bool carry_due(uint32_t game_frame, uint32_t frames) { return frames && game_frame + kCarryLead >= frames; }
struct Sound { uint32_t frame = 0, id = 0; std::string actor; std::optional<Vec> position; float volume = 1, pan = 0.5f; bool operator==(const Sound&) const = default; };
// A demo particle's emitter as the game sets its own (d_a_player_particle setFootEffect: the landing puff's setLifeTime(40),
// setRate(10)): `frames` how long it emits (JPABaseEmitter mMaxFrame; after that it stops and its particles live out
// their lives: a one-shot), `life` each particle's life (mLifeTime), `rate` particles a frame (mRate); 0 / none: the
// effect's own. `fade_out`: the demo keys END_FADE_OUT (JStudio_JParticle, code 47) at its frame, and the emitter fades
// out over its frames and is removed, as the game's demos end an effect before the demo does.
inline constexpr uint32_t kMaxParticleFrames = 600, kMaxParticleLife = 600, kMaxParticleFade = 300;
inline constexpr float kMaxParticleRate = 100.f;
struct ParticleFade { uint32_t frame = 0, frames = 0; bool operator==(const ParticleFade&) const = default; };
struct Particle {
    uint32_t frame = 0, id = 0; std::string actor, joint; std::optional<Vec> position;
    uint32_t frames = 0, life = 0; std::optional<float> rate; std::optional<ParticleFade> fade_out;
    bool emitter_settings() const { return frames || life || rate; }
    bool operator==(const Particle&) const = default;
};
// The emitter a demo particle object made: its adaptor's JPABaseEmitter* (+0x1A0), checked by the emitter's callback
// (+0x1E4: the adaptor's TJPACallback_ right after it, as JStudio_JParticle sets it; 0 once the emitter is gone). HD emitter:
// rate +0x34 (f32), mMaxFrame +0x5C (s32), mLifeTime +0x60 (s16). An object's id {data +0, size +4} ("efx<n>": the
// demo's particle n, its size with the NUL; the id lies in the STB); its adaptor +0x34. Applies each particle's settings once to each emitter it makes; returns how many.
struct ParticleMemory {
    std::function<uint32_t(uint32_t)> ld32;
    std::function<uint8_t(uint32_t)> ld8;
    std::function<void(uint32_t, uint32_t)> st32;
    std::function<void(uint32_t, uint16_t)> st16;
};
inline constexpr uint32_t kEmitterCallback = 0x1E4, kEmitterRate = 0x34, kEmitterMaxFrame = 0x5C, kEmitterLifeTime = 0x60;
inline constexpr uint32_t kAdaptorEmitter = 0x1A0;  // TAdaptor_particle::mEmitter, as on the GameCube (its callback +0x1A4)
inline uint32_t particle_emitter_of(const ParticleMemory& m, uint32_t adaptor) {
    auto at = [](uint32_t a) { return a >= 0x10000000u && a < 0x50000000u; };
    const uint32_t w = m.ld32(adaptor + kAdaptorEmitter);
    return at(w) && m.ld32(w + kEmitterCallback) == adaptor + kAdaptorEmitter + 4 ? w : 0;
}
inline unsigned particle_settings(const ParticleMemory& m, uint32_t control, const std::vector<Particle>& particles, std::vector<uint32_t>& applied) {
    auto at = [](uint32_t a) { return a >= 0x10000000u && a < 0x50000000u; };
    if (!at(control)) return 0;
    applied.resize(particles.size(), 0);
    unsigned n = 0;
    const uint32_t end = control + 0x10;
    uint32_t node = m.ld32(end);
    for (int k = 0; at(node) && node != end && k < 512; ++k) {
        const uint32_t object = node - 8;
        node = m.ld32(node);
        const uint32_t id = m.ld32(object), size = m.ld32(object + 4), adaptor = m.ld32(object + 0x34);
        // (the id is in the demo's STB, which may sit in the port's own arena above guest memory)
        if (id < 0x10000000u || size < 4 || size > 8 || !at(adaptor) || m.ld8(id) != 'e' || m.ld8(id + 1) != 'f' || m.ld8(id + 2) != 'x') continue;
        uint32_t index = 0;
        bool digits = true;
        for (uint32_t i = 3; i < size && m.ld8(id + i); ++i) {
            const uint8_t ch = m.ld8(id + i);
            if (ch < '0' || ch > '9') { digits = false; break; }
            index = index * 10 + (ch - '0');
        }
        if (!digits || index >= particles.size() || !particles[index].emitter_settings()) continue;
        const uint32_t emitter = particle_emitter_of(m, adaptor);
        if (!emitter || applied[index] == emitter) continue;
        const Particle& p = particles[index];
        if (p.frames) m.st32(emitter + kEmitterMaxFrame, p.frames);
        if (p.life) m.st16(emitter + kEmitterLifeTime, uint16_t(p.life));
        if (p.rate) { uint32_t bits; std::memcpy(&bits, &*p.rate, 4); m.st32(emitter + kEmitterRate, bits); }
        applied[index] = emitter;
        ++n;
    }
    return n;
}
// voice: text_voice.h; speaker: the demo actor who says it (for the world editor's checks: in view, facing the camera,
// Link facing them; the game shows the line the same either way)
struct Message { uint32_t frame = 0; std::string text; text_voice::Voice voice; std::string speaker; bool operator==(const Message&) const = default; };
// A mod demo at a message point. The STB's suspend item (a step after the message) suspends only its control object
// (its +0x38 count, which the demo message window waits on and counts back at the press); the game's demo update
// would go on forwarding every other object under the open box: the camera's moves and cuts, the actors' tracks,
// shakes, sounds, and its frame counter. The port holds the whole update while that count is up: the tracks, the camera
// and the frame counter (the demo's time) wait for the press. The actors' clips do not (clips_through_hold).
inline bool demo_update_held(int32_t message_suspend) { return message_suspend > 0; }
// The clips under a held update, as in the game's own cutscenes at a box: there the message suspends the control
// (dDemo_manager_c::update, stb::TObject::forward), which still runs each object's on_wait with the frame, so every
// time-driven value ages on (TAdaptor::adaptor_updateVariableValue). A clip's frame is one (its rate per second,
// update_time_), so the actors go on animating while the box waits. Here only the clip frames age: an actor object's
// values 0 (the animation frame) and 1 (the texture frame), then its adaptor takes them (do_update with 0 frames, as the
// true-60 evaluate pass runs it). Positions, the camera and the keys stay. A looping clip goes round; one that holds
// its end stops there (its once mode). HD layout: a control's objects at +0x10 (node at object +8), its seconds per
// frame (f64) at +0x58; an object's bSequence_ +0x1A, status +0x2C (2 wait, 4 suspend), adaptor +0x34; an adaptor's
// values +0, count +4 (14: JStudio::TAdaptor_actor, the only one with 14); a value {f32 value, u32 age, update,
// param, output}, 0x14 bytes. Returns the actors whose clips aged.
struct HoldMemory {
    std::function<uint32_t(uint32_t)> ld32;
    std::function<uint8_t(uint32_t)> ld8;
    std::function<void(uint32_t, uint32_t)> st32;
    std::function<void(uint32_t output, uint32_t adaptor, float value)> output;  // a value's output (its vtable +0xC)
    std::function<void(uint32_t adaptor, uint32_t object)> update;                // the adaptor's do_update, 0 frames
    // actors that keep moving their tracks through the hold ("moves_through_hold"): whether an object is one, and a
    // function-valued value's update at its age (the game's TVariableValue::update_functionValue_, its curve at age x
    // seconds per frame). Unset: only the clips age.
    std::function<bool(uint32_t object)> moves;
    std::function<void(uint32_t value, double seconds)> update_function;
    uint32_t function_update = 0;  // the update routine of a function-valued value (its +8)
};
inline constexpr uint32_t kActorValueCount = 14;
// TAdaptor_actor's tracks: translation x..z (3..5), rotation x..z (6..8), scaling x..z (9..11)
inline constexpr uint32_t kTrackValues[2] = {3, 12};
// An STB object's name: its id {data +0, size +4 with its NUL} (stb::TObject); the data lies in the demo's STB, which
// may sit in the port's own arena above guest memory (0x6003D...). Empty when it isn't one.
inline std::string stb_object_name(const std::function<uint32_t(uint32_t)>& ld32, const std::function<uint8_t(uint32_t)>& ld8, uint32_t object) {
    const uint32_t text = ld32(object), size = ld32(object + 4);
    if (text < 0x10000000u || size < 2 || size > 32) return {};
    std::string name;
    for (uint32_t i = 0; i + 1 < size; ++i) {
        const char ch = char(ld8(text + i));
        if (!ch) break;
        name += ch;
    }
    return name;
}
inline unsigned clips_through_hold(const HoldMemory& m, uint32_t control, uint32_t update_time) {
    auto at = [](uint32_t a) { return a >= 0x10000000u && a < 0x50000000u; };
    if (!at(control)) return 0;
    const uint64_t bits = uint64_t(m.ld32(control + 0x58)) << 32 | m.ld32(control + 0x5C);
    double seconds;
    std::memcpy(&seconds, &bits, 8);
    if (!(seconds > 0 && seconds < 1)) return 0;
    unsigned aged = 0;
    const uint32_t end = control + 0x10;
    uint32_t node = m.ld32(end);
    for (int k = 0; at(node) && node != end && k < 512; ++k) {
        const uint32_t object = node - 8;
        node = m.ld32(node);
        const uint32_t status = m.ld32(object + 0x2C), adaptor = m.ld32(object + 0x34);
        if ((status != 2 && status != 4) || !m.ld8(object + 0x1A) || !at(adaptor) || m.ld32(adaptor + 4) != kActorValueCount) continue;
        const uint32_t values = m.ld32(adaptor);
        if (!at(values)) continue;
        bool any = false;
        for (uint32_t i = 0; i < 2; ++i) {
            const uint32_t v = values + i * 0x14, age = m.ld32(v + 4);
            if (m.ld32(v + 8) != update_time || age == 0xFFFFFFFFu) continue;
            m.st32(v + 4, age + 1);
            const uint32_t rate_bits = m.ld32(v + 0xC);
            float rate;
            std::memcpy(&rate, &rate_bits, 4);
            const float value = float(double(age + 1) * seconds * double(rate));
            uint32_t value_bits;
            std::memcpy(&value_bits, &value, 4);
            m.st32(v, value_bits);
            if (const uint32_t output = m.ld32(v + 0x10); at(output)) m.output(output, adaptor, value);
            any = true;
        }
        // its tracks: every curve-valued value (position, rotation, scale) ages a frame too, read off its curve
        if (m.function_update && m.moves && m.update_function && m.moves(object))
            for (uint32_t i = kTrackValues[0]; i < kTrackValues[1]; ++i) {
                const uint32_t v = values + i * 0x14, age = m.ld32(v + 4);
                if (m.ld32(v + 8) != m.function_update || age == 0xFFFFFFFFu) continue;
                m.st32(v + 4, age + 1);
                m.update_function(v, seconds);
                uint32_t bits = m.ld32(v);
                float value;
                std::memcpy(&value, &bits, 4);
                if (const uint32_t output = m.ld32(v + 0x10); at(output)) m.output(output, adaptor, value);
                any = true;
            }
        if (any) ++aged, m.update(adaptor, object);
    }
    return aged;
}
// One demo actor carried on a joint of another from `frame` until `release` (a detach's frame, or
// kNoRelease: to the end). Its pose is the carrier joint's matrix times offset/rotation (degrees, ZXY).
inline constexpr uint32_t kNoRelease = 0xFFFFFFFFu, kMaxAttach = 8;
struct Attach {
    uint32_t frame = 0, release = kNoRelease;
    std::string actor, to, joint;
    Vec offset, rotation;
    bool upright = false;
    uint32_t blend = 0;    // frames over which the carried actor moves from where it is onto the joint (0: at once)
    bool fall = false;     // detach: the released actor falls to the ground (else it stays where it was let go)  // keep only the joint's heading (the carried actor stays upright, as in the game's Demo07)
    bool operator==(const Attach&) const = default;
};
// Time and weather at a frame: hour 0..24, rain 0..1 (0 no rain, 1 the game's full rain).
struct TimeKey { uint32_t frame = 0; float hour = 0; bool operator==(const TimeKey&) const = default; };
struct WeatherKey { uint32_t frame = 0; float rain = 0; bool operator==(const WeatherKey&) const = default; };
// The picture fading to black inside a demo while its actors play on (`fade_out`), and a demo that starts black and
// fades in (`fade_in`). The black stays through a stage change in between (story_scenes.cpp, the curtain) until a
// demo's fade_in or, without one, a short hold on the new stage. Demo frames (30 a second); the defaults are the game's
// own stage change: 30 frames out, 28 in; the black is the curtain's (the load, then the new stage's light settling),
// so a fade_in opens as soon as that is over (hold 0) unless its hold asks for more black.
inline constexpr uint32_t kFadeOutFrames = 30, kFadeHoldFrames = 0, kFadeInFrames = 28, kMaxFadeFrames = 300;
// `color`: the fade's colour (red, green, blue 0..1; black without it), packed for the game's fade colour (0xRRGGBB00,
// its alpha byte the game's): a fade_out's colour stays on the curtain through a stage change, and the next demo's
// fade_in opens from it (or from its own colour, when it starts the curtain itself)
struct FadeOut { uint32_t frame = 0, frames = kFadeOutFrames, color = 0; bool operator==(const FadeOut&) const = default; };
struct FadeIn { uint32_t frames = kFadeInFrames, hold = kFadeHoldFrames; std::optional<uint32_t> color; bool operator==(const FadeIn&) const = default; };
inline uint32_t fade_color(float r, float g, float b) {
    auto byte = [](float v) { return uint32_t(std::lround(std::clamp(v, 0.f, 1.f) * 255.f)); };
    return byte(r) << 24 | byte(g) << 16 | byte(b) << 8;
}
// The package's music inside a demo (`music`): a cue started or stopped at a demo frame through the package's music
// hook, as a scene's music step does; its cues are restored at the scene's end as that step's are.
inline constexpr uint32_t kMaxDemoMusic = 16, kMaxMusicFade = 600;
struct MusicCue { uint32_t frame = 0; std::string cue; bool start = true; uint32_t fade_frames = 0; bool operator==(const MusicCue&) const = default; };
// The game's camera shake and controller rumble (dVibration_c, as its own earthquakes, landings and blows): with
// `frames` a quake that lasts that long, without it a single jolt. Strength 1..8, the game's own patterns (stronger and
// longer up the scale); `rumble: false` shakes the camera only. Demo frames.
inline constexpr uint32_t kMaxShakes = 16, kMaxShakeStrength = 8;
struct Shake { uint32_t frame = 0, frames = 0, strength = 4; bool rumble = true; bool operator==(const Shake&) const = default; };
// A room's door opened or closed at a demo frame (`doors`): the game's door10 (a stone shutter) rising or falling as its
// own code moves it (speed, height, sounds, its collision taken off while open), driven by the scene; its lock and the
// player's way through it are not touched, and at the demo's end it is as it was. `params` picks one of several doors.
inline constexpr uint32_t kMaxDoors = 8;
struct DoorMove { uint32_t frame = 0; std::string actor; std::optional<uint32_t> params; bool open = true; bool operator==(const DoorMove&) const = default; };
struct Demo {
    uint32_t frames = 0;
    bool origin_link = false;
    std::optional<Vec> origin;
    float angle = 0;
    Track eye, target, fovy, roll;
    std::vector<Actor> actors;
    std::vector<Sound> sounds;
    std::vector<Particle> particles;
    std::vector<Message> messages;
    std::vector<Attach> attach;
    std::vector<TimeKey> time;
    std::vector<WeatherKey> weather;
    bool keep_time = false, keep_weather = false;  // otherwise both come back when the demo ends
    bool searchlights = false;  // the mods' data searchlights stay lit while it plays (else they go dark for a demo)
    std::optional<FadeOut> fade_out;
    std::optional<FadeIn> fade_in;
    std::vector<MusicCue> music;
    std::vector<Shake> shakes;
    std::vector<DoorMove> doors;
    bool operator==(const Demo&) const = default;
};
// The demo's time and weather changes merged per frame, in frame order: each is one CHANGE cut of the
// LIGHT staff in the demo's event (demo_event_image.h), started by the port with flag
// kLightStartFlag0 + index at its frame; the cut sets kLightEndFlag0 + index when it ends.
inline constexpr uint32_t kMaxLightPoints = 8, kLightWaitFlag = 20, kLightEndFlag0 = 21, kLightStartFlag0 = 40;
struct LightPoint { uint32_t frame = 0; std::optional<float> hour, rain; };
inline std::vector<LightPoint> light_points(const Demo& d) {
    std::vector<LightPoint> out;
    auto at = [&](uint32_t frame) -> LightPoint& {
        for (auto& p : out) if (p.frame == frame) return p;
        auto it = out.begin();
        while (it != out.end() && it->frame < frame) ++it;
        return *out.insert(it, LightPoint{frame, {}, {}});
    };
    for (const auto& t : d.time) at(t.frame).hour = t.hour;
    for (const auto& w : d.weather) at(w.frame).rain = w.rain;
    return out;
}
inline bool parse(const mods::json::Value& step, Demo& out, std::string& why);  // demo_scene_parse.h

// The game's id of a file in one of its archives (the archive's resource id table), or -1.
using Resolver = std::function<int32_t(const Resource&)>;
// Link's demo modes by name (the game's daPy_demo_c modes); "clip" plays one of his demo animations.
inline constexpr std::pair<const char*, uint32_t> kLinkModes[] = {{"wait", 1}, {"walk", 2}, {"dash", 3}, {"turn", 5}, {"talk", 6}, {"holdup", 13}, {"keep", 14},
    {"look_around", 15}, {"salute", 19}, {"surprised", 24}, {"lookup", 26}, {"nod", 36}, {"present", 37}, {"smile", 50}, {"clip", 512}};
inline uint32_t link_mode(const std::string& name) {
    for (const auto& [n, v] : kLinkModes) if (name == n) return v;
    return 0;
}
inline constexpr const char* kLinkClipArchives[] = {"LkD00", "LkD01"};  // Link's demo animations (one is loaded at a time)
// A point of the demo's own coordinates in the world: turned by the demo's angle (degrees, the game's
// OffsetAngY) around the origin (OffsetPos), as the game places the tracks.
inline Vec to_world(const Vec& origin, float angle, const Vec& v) {
    const float a = angle * 3.14159265f / 180.f, cs = std::cos(a), sn = std::sin(a);
    return {origin.x + v.x * cs + v.z * sn, origin.y + v.y, origin.z - v.x * sn + v.z * cs};
}
// a demo slot's yaw (s16) turned by the demo's angle (degrees), as the update places it
inline int16_t yaw_to_world(int16_t yaw, float angle) { return int16_t(int32_t(yaw) + int32_t(std::lround(angle * 32768.f / 180.f))); }
inline Vec to_local(const Vec& origin, float angle, const Vec& w) {
    const float a = angle * 3.14159265f / 180.f, cs = std::cos(a), sn = std::sin(a), dx = w.x - origin.x, dz = w.z - origin.z;
    return {dx * cs - dz * sn, w.y - origin.y, dx * sn + dz * cs};
}
// Link without a position track stays where he is, also through his clips and modes: one of his demo animations
// places him at the demo's translation for him, which without a key is the world's origin (the sky island's roc demo
// took him to 0, 0, 0 and the game unloaded the sea room he stood in). His place when the demo starts (`here`, in the
// world) becomes his one position key (in the demo's frame: origin and angle as the demo started). True when it did.
inline bool pin_link(Demo& d, const Vec& here, const Vec& origin, float angle) {
    for (auto& a : d.actors) {
        if (a.kind != Actor::Kind::Link || !a.position.keys.empty() || a.modes.empty()) continue;
        a.position.keys.push_back({0, to_local(origin, angle, here)});
        return true;
    }
    return false;
}
// Link with "position_relative": his position keys are offsets from where he stands when the demo starts (`here`, in the
// world), in the demo's frame (turned by its angle): "three steps toward Wren" from wherever the player left him. With
// the demo's origin at Link the keys already are; otherwise his place in the demo's frame is added to each. True when it did.
inline bool relative_link(Demo& d, const Vec& here, const Vec& origin, float angle) {
    for (auto& a : d.actors) {
        if (a.kind != Actor::Kind::Link || !a.position_relative || a.position.keys.empty()) continue;
        const Vec at = to_local(origin, angle, here);
        for (auto& k : a.position.keys) k.value = {k.value.x + at.x, k.value.y + at.y, k.value.z + at.z};
        return true;
    }
    return false;
}
// Where Link stands when a demo with his position track starts: its first key, in the world, and his
// heading (degrees) from the first rotation key (origin and angle as the demo started; none: the
// world). The game moves Link onto his track only in a few of his demo modes (its own cutscenes start
// with a placing mode); in wait, walk and the other modes he stays where he stood, or walks there from
// wherever that is, so the port places him first.
struct LinkStart { Vec position; std::optional<float> heading; };
inline std::optional<LinkStart> link_start(const Demo& d, const Vec& origin, float angle) {
    for (const auto& a : d.actors) {
        if (a.kind != Actor::Kind::Link || a.position.keys.empty()) continue;
        LinkStart s{to_world(origin, angle, a.position.keys.front().value), std::nullopt};
        if (!a.rotation.keys.empty()) s.heading = std::remainder(a.rotation.keys.front().value.y + angle, 360.f);
        return s;
    }
    return std::nullopt;
}
// The demo's first picture: its camera at frame 0 in the world (origin and angle as the demo starts; none: the world).
// A scene shows it from the first frame after the step before (a talk, another demo) until the demo's own camera draws,
// as the game's events hand over from one to the next with no frame of another camera between. None without a camera.
struct FirstShot { Vec centre, eye; std::optional<float> fovy; };
inline std::optional<FirstShot> first_shot(const Demo& d, const Vec& origin, float angle) {
    if (d.eye.keys.empty() || d.target.keys.empty()) return std::nullopt;
    FirstShot s{to_world(origin, angle, d.target.keys.front().value), to_world(origin, angle, d.eye.keys.front().value), std::nullopt};
    if (!d.fovy.keys.empty()) s.fovy = d.fovy.keys.front().value.x;
    return s;
}
// The log line when what Link's head turns to (a look_at's place, an actor during his clip: story_demo look_point)
// changes: "Link looks at <it> from demo frame N", or when it ends "Link looks where he will again (demo frame N)";
// empty when nothing changed. `previous` becomes `now`.
inline std::string look_note(std::string& previous, const std::string& now, uint32_t frame) {
    if (now == previous) return {};
    previous = now;
    if (now.empty()) return "Link looks where he will again (demo frame " + std::to_string(frame) + ")";
    return "Link looks at " + now + " from demo frame " + std::to_string(frame);
}
struct Cast { std::string name; bool spawn = true; uint32_t params = 0; bool placed = false; Vec position; bool own = false; };  // a game actor the demo names
struct CharacterRef { std::string name, character; std::vector<NamedClip> clips; bool ground = false; };                       // "MA00".. -> a mod-placed actor
// A model actor's clip over its frames [from, to) (to: the actor's next clip or the demo's end) under its STB id.
// The game's player of a demo clip (dDemo_setDemoData: setFrame(frame - 1), then play) plays it in the clip's own
// mode, a loop for the game's clips; past its end it wraps to the first pose whatever the demo's frame does. A clip
// that doesn't loop is held: its demo frame stays inside the clip (hold_frame), so it ends on its last pose.
// preroll: the frames before a model actor's first clip, which has it from frame 0 standing in its first pose (the
// game's demo model gets its clip player only when its first update has a clip: one set later never played)
// blend: the morph into it (frames; -1: none asked, the game's own); the port hands it to the model at the switch
struct ClipSpan { uint32_t from = 0, to = 0, id = 0; bool loop = true, preroll = false; int32_t blend = -1; bool operator==(const ClipSpan&) const = default; };
// the morph a model's switch to clip `id` at `frame` takes: the blend of that clip's span whose start is nearest the
// frame (the port's count of a demo's frames can be a step off the game's around a message point), -1 for none
inline int32_t switch_blend(const std::vector<ClipSpan>& spans, uint32_t frame, uint32_t id) {
    int32_t blend = -1;
    uint64_t best = ~uint64_t(0);
    for (const auto& s : spans) {
        if (s.preroll || s.id != id) continue;
        const uint64_t d = s.from > frame ? s.from - frame : frame - s.from;
        if (d <= best) best = d, blend = s.blend;
    }
    return blend;
}
// true when the demo actor showing clip `id` at `frame` plays a clip that doesn't loop (one that does with the same
// clip at that frame, on another actor, leaves it alone: the slot doesn't say whose it is)
inline bool held(const std::vector<ClipSpan>& spans, uint32_t frame, uint32_t id) {
    bool hold = false;
    for (const auto& s : spans)
        if (!s.preroll && s.id == id && frame >= s.from && frame < s.to) {
            if (s.loop) return false;
            hold = true;
        }
    return hold;
}
// true while a model actor stands in its first clip's first pose before that clip's frame
inline bool prerolled(const std::vector<ClipSpan>& spans, uint32_t frame, uint32_t id) {
    for (const auto& s : spans)
        if (s.preroll && s.id == id && frame >= s.from && frame < s.to) return true;
    return false;
}
// the demo frame a held clip is shown at: the game sets frame - 1 (whole frames) and plays one step on, which must
// stay below the clip's end (`end`, its frame count) not to wrap; so it ends one frame before its end frame, the
// last pose a looping player shows
inline float hold_frame(float frame, float end) { return end >= 1.f && frame > end - 0.5f ? end - 0.5f : frame; }
// One demo slot's held clip over the ticks. JStudio's own frame of the slot repeats past the clip's end (its hold
// mode doesn't reach the actor adaptor), so once the clip reached its end, or its frame went back between two
// ticks (a wrap at a high speed), it stays at the end until the slot shows another clip.
struct HoldState {
    uint32_t ended = 0, seen = 0;
    float last = 0;
    float step(uint32_t id, float shown, float end) {
        const bool wrapped = seen == id && shown < last;
        if (ended != id && end >= 1.f && (shown > end - 0.5f || wrapped)) ended = id;
        seen = id, last = shown;
        return ended == id ? end - 0.5f : hold_frame(shown, end);
    }
    void clear() { *this = {}; }
};
struct Compiled {
    std::vector<uint8_t> stb;
    std::vector<ClipSpan> clip_spans;                         // model actors' clips (hold_clips)
    std::vector<std::pair<Resource, uint32_t>> virtual_ids;  // virtual id n (0x10000|n in the STB) -> archive file and its id
    std::vector<std::string> participants;                   // stage actor names that must exist when the demo starts
    std::vector<Cast> cast;                                  // the same, with how to spawn them
    std::vector<CharacterRef> characters;                    // mod-placed actors, by their stand-in names
    std::vector<std::string> through_hold;                   // STB object names of the actors that move through a message hold
    std::vector<Message> messages;                           // in frame order; one suspend point each
};
// The demo message codes the JMSG track carries. The game's demo message window looks a code up in
// the message data's demo codes (not by message number) and takes a message only when the code
// differs from the last one, so messages alternate between two retail demo codes whose messages
// start without text codes (no size or colour carried over); the port resolves their message
// numbers at run time and gives them the mod's text.
inline constexpr uint32_t kDemoMessageCodes[2] = {889, 891};
// A demo particle's PARTICLE word (JStudio_JParticle::TAdaptor_particle, createSimpleEmitterID): the id, its resource
// manager (1 for a stage bank's id, 0x8000, as dPa_control_c::getRM_ID) and its draw group as the game sets each kind
// (dPa_control_c's set / setToon / setProjection: 0 normal, 2 toon for a toon id 0x2000, 4 projection for 0x4000)
inline constexpr uint32_t demo_particle_word(uint32_t id) {
    const uint32_t group = (id & 0x4000) ? 4 : (id & 0x2000) ? 2 : 0;
    return group << 24 | ((id >> 15) & 1) << 16 | (id & 0xFFFF);
}
inline constexpr uint32_t demo_message_code(size_t index, uint32_t first = 0) { return kDemoMessageCodes[(index + first) % 2]; }
// The alternation continues across demos: the window still holds the code it took last (a demo right
// after another one starts where that left off), so a demo's first message never repeats it.
inline constexpr uint32_t first_message_code(uint32_t window_last_code) { return window_last_code == kDemoMessageCodes[0] ? 1 : 0; }
// Each message: its demo message code at its frame (the port arms its text before the point); the
// demo waits one frame later until the player closes it (the game's own unsuspend).
bool compile(const Demo& demo, const Resolver& resolve, Compiled& out, std::string& why, uint32_t first_code = 0);  // first_code: first_message_code()
}  // namespace demo_scene
#include "demo_scene_parse.h"
