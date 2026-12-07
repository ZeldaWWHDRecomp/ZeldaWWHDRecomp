// SPDX-License-Identifier: MPL-2.0
#include "demo_scene.h"

#include "demo_stb.h"

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <map>
#include <set>

namespace demo_scene {
namespace {
namespace S = demo_stb;
bool fail(std::string& why, const std::string& text) { why = text; return false; }
float seconds(uint32_t frames) { return float(frames) / 30.f; }
float component(const Vec& v, unsigned i) { return i == 0 ? v.x : i == 1 ? v.y : v.z; }
// One curve function for component i of a track (from its first key), or none for a single key.
uint32_t curve(S::Builder& b, const Track& t, unsigned i) {
    const uint32_t f0 = t.keys.front().frame;
    if (t.curve == Curve::Smooth) {
        std::vector<S::HermiteKey> keys;
        for (size_t k = 0; k < t.keys.size(); ++k) {
            const size_t a = k ? k - 1 : k, c = k + 1 < t.keys.size() ? k + 1 : k;
            const float dt = seconds(t.keys[c].frame - t.keys[a].frame);
            const float slope = dt > 0 ? (component(t.keys[c].value, i) - component(t.keys[a].value, i)) / dt : 0;
            keys.push_back({seconds(t.keys[k].frame - f0), component(t.keys[k].value, i), slope, slope});
        }
        return b.hermite(keys);
    }
    std::vector<std::pair<float, float>> keys;
    for (const auto& k : t.keys) keys.push_back({seconds(k.frame - f0), component(k.value, i)});
    return b.list(keys, t.curve == Curve::BSpline ? S::Interpolation::BSpline : S::Interpolation::Linear);
}
// Writes a vector track (3 components, code3 = the XYZ paragraph code) or a scalar one (code1).
void emit(S::Builder& b, size_t o, const Track& t, uint32_t code3, uint32_t code1, bool scalar) {
    if (t.keys.empty()) return;
    auto at = [&](const Key& k) {
        if (scalar) b.immediate(o, k.frame, code1, {k.value.x});
        else b.immediate(o, k.frame, code3, {k.value.x, k.value.y, k.value.z});
    };
    if (t.keys.size() == 1 || t.curve == Curve::Step) { for (const auto& k : t.keys) at(k); return; }
    if (scalar) b.curves(o, t.keys.front().frame, code1, {curve(b, t, 0)});
    else { const uint32_t x = curve(b, t, 0), y = curve(b, t, 1), z = curve(b, t, 2); b.curves(o, t.keys.front().frame, code3, {x, y, z}); }
    at(t.keys.back());  // hold the last value after the curve
}
}  // namespace

bool compile(const Demo& d, const Resolver& resolve, Compiled& out, std::string& why, uint32_t first_code) {
    out = {};
    S::Builder b;
    std::vector<Resource> virtual_table;
    auto virtual_id = [&](const Resource& r, uint32_t& id) {
        auto it = std::find(virtual_table.begin(), virtual_table.end(), r);
        if (it == virtual_table.end()) {
            if (virtual_table.size() >= 48) return fail(why, "demo uses more than 48 archive files");
            const int32_t real = resolve ? resolve(r) : -1;
            if (real < 0) return fail(why, "the game has no " + r.file + " in archive " + r.archive);
            virtual_table.push_back(r);
            out.virtual_ids.push_back({r, uint32_t(real)});
            it = virtual_table.end() - 1;
        }
        id = 0x10000u | uint32_t(it - virtual_table.begin());
        return true;
    };
    if (!d.eye.keys.empty() || !d.fovy.keys.empty() || !d.roll.keys.empty()) {
        const size_t cam = b.object(S::kCamera, "camera");
        emit(b, cam, d.eye, S::camera::Eye, 0, false);
        emit(b, cam, d.target, S::camera::Target, 0, false);
        emit(b, cam, d.fovy, 0, S::camera::Fovy, true);
        emit(b, cam, d.roll, 0, S::camera::Roll, true);
        b.end(cam, d.frames);
    }
    std::map<std::string, std::pair<size_t, const Actor*>> objects;  // demo id -> builder object
    unsigned models = 0, characters = 0;
    for (const auto& a : d.actors) {
        if (visibility_only(a)) continue;  // only hidden or shown (story_demo): the event holds it as it is
        std::string name = a.actor;
        if (a.kind == Actor::Kind::Model) name = "d_act" + std::to_string(models++);
        else if (a.kind == Actor::Kind::Character) {
            char stand_in[8];
            std::snprintf(stand_in, sizeof stand_in, "MA%02u", characters++);
            name = stand_in;
            out.characters.push_back({name, a.character, a.named_clips, a.ground});
        } else {
            out.participants.push_back(a.actor);
            if (a.kind == Actor::Kind::Game) {
                Cast cast{a.actor, a.spawn, a.params, !a.position.keys.empty(), {}, a.own};
                if (cast.placed) cast.position = a.position.keys.front().value;
                out.cast.push_back(cast);
            }
        }
        const size_t o = b.object(S::kActor, name);
        objects[a.id] = {o, &a};
        if (a.moves_through_hold) out.through_hold.push_back(name);
        if (a.kind == Actor::Kind::Model) {
            uint32_t shape;
            if (!virtual_id(a.model, shape)) return false;
            b.value(o, 0, S::actor::Shape, shape);
            if (!a.btp.file.empty()) {  // its texture pattern (daDemo00: data selector 0, a btp, before its model is made)
                uint32_t btp;
                if (!virtual_id(a.btp, btp)) return false;
                b.data(o, 0, 0, {0x3B, 0x02, 0, 0, 0, 0, uint8_t(btp >> 24), uint8_t(btp >> 16), uint8_t(btp >> 8), uint8_t(btp)});
            }
        }
        emit(b, o, a.position, S::actor::TXYZ, 0, false);
        emit(b, o, a.rotation, S::actor::RXYZ, 0, false);
        emit(b, o, a.scale, S::actor::SXYZ, 0, false);
        // a model actor's first clip after frame 0: the model has it from frame 0, standing in its first pose until
        // its frame (story_demo hold_clips), so the game's demo model makes its clip player (prerolled)
        if (a.kind == Actor::Kind::Model && !a.clips.empty() && a.clips.front().frame > 0) {
            uint32_t id;
            if (!virtual_id(a.clips.front().resource, id)) return false;
            b.value(o, 0, S::actor::Animation, id);
            b.immediate_word(o, 0, S::actor::AnimationMode, 3);
            b.time(o, 0, S::actor::AnimationFrame, 0.f);
            out.clip_spans.push_back({0, a.clips.front().frame, id, false, true});
        }
        for (size_t k = 0; k < a.clips.size(); ++k) {
            const auto& c = a.clips[k];
            uint32_t id;
            if (!virtual_id(c.resource, id)) return false;
            // the morph from the pose shown before (dDemo_actor_c's transition, the game's setAnm morph): the
            // default for every clip after the first; the first has no pose before it and keeps the game's own
            const int32_t blend = c.blend >= 0 ? c.blend : k ? kDefaultBlend : -1;
            if (blend >= 0) b.immediate(o, c.frame, S::actor::AnimationTransition, {float(blend)});
            b.value(o, c.frame, S::actor::Animation, id);
            b.immediate_word(o, c.frame, S::actor::AnimationMode, c.loop ? 1 : 3);  // JStudio: 1 repeat, 3 hold the end
            b.time(o, c.frame, S::actor::AnimationFrame, 30.f * c.speed);
            out.clip_spans.push_back({c.frame, k + 1 < a.clips.size() ? a.clips[k + 1].frame : d.frames + 1, id, c.loop, false, blend});
        }
        for (const auto& m : a.modes) {
            b.value(o, m.frame, S::actor::Animation, m.mode);
            if (!m.clip.empty()) {
                // one of Link's demo animations (daPy_lk_c::dProcTool): data id 0 = {u16 bck} or, with his
                // face, id 1 = {u16 bck, btp, btk}; then the hands {u8 left, right} or, with a blend,
                // {u8 left, right, blend frames}. Tagged as the game's STB data: 0x32 one u16, 0x3A n u16, 0x39 n u8.
                auto link_id = [&](const std::string& file, int32_t& id) {
                    id = resolve ? resolve({"@Link", file}) : -1;
                    return id >= 0 || fail(why, "Link has no demo animation " + file);
                };
                int32_t id, btp = 0, btk = 0;
                if (!link_id(m.clip, id) || (!m.btp.empty() && (!link_id(m.btp, btp) || !link_id(m.btk, btk)))) return false;
                b.immediate_word(o, m.frame, S::actor::AnimationMode, m.loop ? 1 : 3);
                b.time(o, m.frame, S::actor::AnimationFrame, 30.f);
                S::Bytes bytes;
                if (m.btp.empty()) bytes = {0x32, uint8_t(id >> 8), uint8_t(id)};
                else bytes = {0x3A, 0x03, uint8_t(id >> 8), uint8_t(id), uint8_t(btp >> 8), uint8_t(btp), uint8_t(btk >> 8), uint8_t(btk)};
                if (m.blend >= 0) bytes.insert(bytes.end(), {0x39, 0x03, 0x00, 0x00, uint8_t(m.blend)});
                else bytes.insert(bytes.end(), {0x39, 0x02, 0x00, 0x00});
                b.data(o, m.frame, m.btp.empty() ? 0 : 1, bytes);
            } else if (!m.data.empty()) {
                b.immediate_word(o, m.frame, S::actor::AnimationMode, 1);
                b.time(o, m.frame, S::actor::AnimationFrame, 30.f);
                b.data(o, m.frame, 1, m.data);
            }
        }
        // his face at a frame while his clip runs on, the game's way: the demo's animation data again with the same clip
        // (dProcTool takes a new body clip only when its id or mode changes, so the clip plays on) and the new face:
        // data id 1 {bck, btp, btk} for his cutscene face (setDemoTextureAnime); for one of his own faces or his own face
        // again, data id 0 {bck} (no demo face to hold) and the port sets the face (story_demo link_faces)
        for (const auto& f : a.faces) {
            const Mode* in = nullptr;
            for (const auto& m : a.modes) if (m.frame <= f.frame) in = &m;
            if (!in || in->clip.empty()) return fail(why, "Link's face needs a clip of his playing at its frame");
            int32_t id = resolve ? resolve({"@Link", in->clip}) : -1, btp = 0, btk = 0;
            if (id < 0) return fail(why, "Link has no demo animation " + in->clip);
            S::Bytes bytes;
            if (!f.btp.empty()) {
                btp = resolve ? resolve({"@Link", f.btp}) : -1, btk = resolve ? resolve({"@Link", f.btk}) : -1;
                if (btp < 0 || btk < 0) return fail(why, "Link has no demo animation " + (btp < 0 ? f.btp : f.btk));
                bytes = {0x3A, 0x03, uint8_t(id >> 8), uint8_t(id), uint8_t(btp >> 8), uint8_t(btp), uint8_t(btk >> 8), uint8_t(btk)};
            } else bytes = {0x32, uint8_t(id >> 8), uint8_t(id)};
            bytes.insert(bytes.end(), {0x39, 0x02, 0x00, 0x00});
            b.data(o, f.frame, f.btp.empty() ? 0 : 1, bytes);
        }
        for (const auto& e : a.data) b.data(o, e.frame, e.id, e.bytes);
        b.end(o, d.frames);
    }
    unsigned n = 0;
    for (const auto& s : d.sounds) {
        const size_t o = b.object(S::kSound, "se" + std::to_string(n++));
        if (!s.actor.empty()) {
            const Actor* a = objects[s.actor].second;
            Track t = a->position;
            // the sound follows the actor's own position track from the sound's frame on
            if (!t.keys.empty()) emit(b, o, t, S::sound::XYZ, 0, false);
        } else if (s.position) b.immediate(o, s.frame, S::sound::XYZ, {s.position->x, s.position->y, s.position->z});
        b.value(o, s.frame, S::sound::Sound, s.id);
        b.immediate(o, s.frame, S::sound::Volume, {s.volume});
        b.immediate(o, s.frame, S::sound::Pan, {s.pan});
        b.end(o, d.frames);
    }
    n = 0;
    for (const auto& p : d.particles) {
        const size_t o = b.object(S::kParticle, "efx" + std::to_string(n++));
        if (!p.actor.empty()) {
            const Actor* a = objects[p.actor].second;
            const std::string target = a->kind == Actor::Kind::Model ? "d_act" + std::to_string(std::count_if(d.actors.begin(), d.actors.begin() + (a - d.actors.data()), [](const Actor& x) { return x.kind == Actor::Kind::Model; })) : a->actor;
            b.name(o, p.frame, S::particle::Parent, target);
            if (!p.joint.empty()) b.name(o, p.frame, S::particle::ParentNode, p.joint);
            b.immediate_word(o, p.frame, S::particle::ParentEnable, 1);
        } else b.immediate(o, p.frame, S::particle::TXYZ, {p.position->x, p.position->y, p.position->z});
        // JStudio_JParticle's adaptor makes the emitter only at BEGIN_FADE_IN (its output, code 46), with the PARTICLE
        // word's parts: the id (low 16 bits), the resource manager (bits 16..23: 1 for a stage bank id, 0x8000) and the
        // draw group (bits 24..31, dPa_control_c's: 0 normal, 2 toon for a toon id, 0x2000; 4 projection, 0x4000)
        b.value(o, p.frame, S::particle::Particle, demo_particle_word(p.id));
        b.immediate(o, p.frame, S::particle::BeginFadeIn, {0.f});
        // the game's end of an effect inside a demo: END_FADE_OUT (code 47) with the fade's length in frames
        if (p.fade_out) b.immediate(o, p.fade_out->frame, S::particle::EndFadeOut, {float(p.fade_out->frames)});
        b.end(o, d.frames);
    }
    if (!d.messages.empty()) {
        const size_t o = b.object(S::kMessage, "message");
        for (const auto& m : d.messages) { b.value(o, m.frame, S::message::Message, demo_message_code(out.messages.size(), first_code)); b.suspend(m.frame + 1); out.messages.push_back(m); }
        b.end(o, d.frames);
    }
    out.stb = b.finish();
    if (out.stb.size() > kMaxStbBytes) return fail(why, "demo data exceeds 48 KiB");
    return true;
}
}  // namespace demo_scene
