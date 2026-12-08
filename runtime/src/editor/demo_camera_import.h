// SPDX-License-Identifier: MPL-2.0
// A demo's camera from a camera animated in Blender (or any glTF tool): the camera node of a GLB 2.0, its animated
// translation and rotation, as keys of a demo step's camera.eye and camera.target lanes, and its field of view as
// camera.fovy. GLB coordinates are metres (100 game units each, as the port's models); the demo runs 30 frames a
// second (a key's frame is the glTF time in seconds times 30). The target is `distance` units ahead of the eye along
// the camera's view (a glTF camera looks down its own -Z). Pure code, unit-tested in editor_scene_test.
#pragma once
#include "../mods/mod_json.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace editor {

struct DemoCameraImport {
    std::string camera;            // the camera node's name ("": the first camera node)
    double distance = 1000;        // how far ahead of the eye the target is (game units)
    std::array<double, 3> origin{};  // added to every point (game units): where the GLB's origin is in the demo's coordinates
    unsigned start = 0;            // the demo frame the animation's time 0 lands on
    double units = 100;            // game units per GLB unit (metres)
};
struct DemoCameraKeys {
    std::string camera;  // the node it took
    std::vector<std::pair<unsigned, std::array<double, 3>>> eye, target;
    double fovy = 0;     // degrees (0: the camera had none)
    unsigned frames = 0;  // the last key's frame
};

namespace demo_camera_detail {
inline uint32_t le32(const std::vector<uint8_t>& b, size_t o) {
    uint32_t v;
    std::memcpy(&v, b.data() + o, 4);
    return v;
}
// an accessor's floats (FLOAT components only), `n` per element
inline bool floats(const mods::json::Value& doc, const std::vector<uint8_t>& bin, size_t index, unsigned n, std::vector<float>& out, std::string& why) {
    using V = mods::json::Value;
    const auto& accs = doc.get("accessors").array;
    if (index >= accs.size()) return why = "an animation names an accessor the file hasn't got", false;
    const V& a = accs[index];
    const std::string type = a.get("type").string();
    const unsigned want = type == "SCALAR" ? 1 : type == "VEC3" ? 3 : type == "VEC4" ? 4 : 0;
    if (want != n || a.get("componentType").number != 5126) return why = "the camera's animation must be floats (" + type + ")", false;
    const size_t count = size_t(a.get("count").number);
    const auto& views = doc.get("bufferViews").array;
    const size_t vi = size_t(a.get("bufferView").number);
    if (a.get("bufferView").type != V::Number || vi >= views.size()) return why = "an accessor without its data", false;
    const V& v = views[vi];
    const size_t stride = v.get("byteStride").type == V::Number ? size_t(v.get("byteStride").number) : 4 * n;
    const size_t off = size_t(v.get("byteOffset").number) + size_t(a.get("byteOffset").number);
    if (count == 0 || count > 100000 || stride < 4 * n || off + (count - 1) * stride + 4 * n > bin.size()) return why = "an accessor runs past the file's data", false;
    out.resize(count * n);
    for (size_t i = 0; i < count; ++i) std::memcpy(&out[i * n], bin.data() + off + i * stride, 4 * n);
    for (float f : out)
        if (!std::isfinite(f)) return why = "the camera's animation has a value that isn't a number", false;
    return true;
}
// a sampled channel: times (seconds) and values, linear (STEP is held; CUBICSPLINE takes the middle value of three)
struct Channel {
    std::vector<float> t, v;
    unsigned n = 0;
    std::vector<double> at(double time) const {
        std::vector<double> out(n);
        if (t.empty()) return out;
        size_t i = size_t(std::upper_bound(t.begin(), t.end(), float(time)) - t.begin());
        if (i == 0) i = 1;
        if (i >= t.size()) {
            for (unsigned k = 0; k < n; ++k) out[k] = v[(t.size() - 1) * n + k];
            return out;
        }
        const double t0 = t[i - 1], t1 = t[i], f = t1 > t0 ? std::clamp((time - t0) / (t1 - t0), 0.0, 1.0) : 0;
        for (unsigned k = 0; k < n; ++k) out[k] = v[(i - 1) * n + k] + (v[i * n + k] - v[(i - 1) * n + k]) * f;
        if (n == 4) {  // a quaternion: normalised (a linear blend of two close ones)
            double l = 0;
            for (double c : out) l += c * c;
            l = std::sqrt(l);
            if (l > 0)
                for (double& c : out) c /= l;
        }
        return out;
    }
};
inline std::array<double, 3> rotate(const std::vector<double>& q, const std::array<double, 3>& p) {
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    // v' = v + 2 w (q x v) + 2 q x (q x v)
    const double cx = y * p[2] - z * p[1], cy = z * p[0] - x * p[2], cz = x * p[1] - y * p[0];
    const double dx = y * cz - z * cy, dy = z * cx - x * cz, dz = x * cy - y * cx;
    return {p[0] + 2 * (w * cx + dx), p[1] + 2 * (w * cy + dy), p[2] + 2 * (w * cz + dz)};
}
}  // namespace demo_camera_detail

// The camera's keys from a GLB. False with a reason.
inline bool demo_camera_from_glb(const std::vector<uint8_t>& b, const DemoCameraImport& opt, DemoCameraKeys& out, std::string& why) {
    using namespace demo_camera_detail;
    using V = mods::json::Value;
    out = DemoCameraKeys{};
    if (b.size() < 28 || std::memcmp(b.data(), "glTF", 4) || le32(b, 4) != 2 || le32(b, 8) != b.size()) return why = "not a GLB 2.0 file", false;
    const uint32_t jlen = le32(b, 12);
    if (le32(b, 16) != 0x4E4F534A || jlen > b.size() - 20) return why = "the GLB has no JSON", false;
    V doc;
    try {
        doc = mods::json::parse(std::string(reinterpret_cast<const char*>(b.data() + 20), jlen));
    } catch (...) {
        return why = "the GLB's JSON can't be read", false;
    }
    std::vector<uint8_t> bin;
    const size_t bo = 20 + jlen;
    if (bo + 8 <= b.size() && le32(b, bo + 4) == 0x004E4942) {
        const uint32_t blen = le32(b, bo);
        if (blen <= b.size() - bo - 8) bin.assign(b.begin() + long(bo + 8), b.begin() + long(bo + 8 + blen));
    }
    // the camera node: named, else the first with a camera
    const auto& nodes = doc.get("nodes").array;
    size_t node = nodes.size();
    std::vector<std::string> cams;
    for (size_t i = 0; i < nodes.size(); ++i)
        if (nodes[i].get("camera").type == V::Number) {
            cams.push_back(nodes[i].get("name").string());
            if (node == nodes.size() && (opt.camera.empty() || nodes[i].get("name").string() == opt.camera)) node = i;
        }
    if (node == nodes.size()) {
        std::string list;
        for (const auto& c : cams) list += (list.empty() ? "" : ", ") + c;
        return why = cams.empty() ? "the GLB has no camera (export it with the camera selected and \"Cameras\" ticked)"
                                  : "the GLB has no camera \"" + opt.camera + "\" (it has " + list + ")", false;
    }
    for (const auto& n : nodes)
        for (const auto& c : n.get("children").array)
            if (size_t(c.number) == node)
                return why = "the camera has a parent: unparent it in Blender (Clear Parent, Keep Transform) before exporting, so its animation is the world's", false;
    out.camera = nodes[node].get("name").string();
    const auto& camera = doc.get("cameras").array;
    const size_t ci = size_t(nodes[node].get("camera").number);
    if (ci < camera.size() && camera[ci].get("type").string() == "perspective") out.fovy = camera[ci].get("perspective").get("yfov").number * 180.0 / 3.14159265358979323846;
    // its channels (the first animation that moves it)
    Channel tr, rot;
    tr.n = 3, rot.n = 4;
    bool moved = false;
    for (const auto& a : doc.get("animations").array) {
        for (const auto& ch : a.get("channels").array) {
            if (size_t(ch.get("target").get("node").number) != node || ch.get("target").get("node").type != V::Number) continue;
            const std::string path = ch.get("target").get("path").string();
            if (path != "translation" && path != "rotation") continue;
            const size_t si = size_t(ch.get("sampler").number);
            if (si >= a.get("samplers").array.size()) return why = "an animation channel names a sampler it hasn't got", false;
            const V& s = a.get("samplers").array[si];
            Channel& c = path == "translation" ? tr : rot;
            std::vector<float> v;
            if (!floats(doc, bin, size_t(s.get("input").number), 1, c.t, why) || !floats(doc, bin, size_t(s.get("output").number), c.n, v, why)) return false;
            if (s.get("interpolation").string() == "CUBICSPLINE") {  // in-tangent, value, out-tangent: the value
                if (v.size() != c.t.size() * 3 * c.n) return why = "a cubic channel's values don't match its times", false;
                c.v.resize(c.t.size() * c.n);
                for (size_t i = 0; i < c.t.size(); ++i)
                    for (unsigned k = 0; k < c.n; ++k) c.v[i * c.n + k] = v[(i * 3 + 1) * c.n + k];
            } else {
                if (v.size() != c.t.size() * c.n) return why = "a channel's values don't match its times", false;
                c.v = v;
            }
            moved = true;
        }
        if (moved) break;
    }
    // the node's own place when a part isn't animated
    auto fixed = [&](const char* key, unsigned n, Channel& c, std::vector<double> dflt) {
        if (!c.t.empty()) return;
        const V& p = nodes[node].get(key);
        c.t = {0.f};
        c.v.clear();
        for (unsigned k = 0; k < n; ++k) c.v.push_back(float(p.type == V::Array && p.array.size() == n ? p.array[k].number : dflt[k]));
    };
    fixed("translation", 3, tr, {0, 0, 0});
    fixed("rotation", 4, rot, {0, 0, 0, 1});
    // a key at each time either channel has, on the demo's frames (30 a second)
    std::set<unsigned> frames;
    for (const auto* c : {&tr, &rot})
        for (float t : c->t) frames.insert(unsigned(std::lround(std::max(0.f, t) * 30.0)));
    if (frames.size() > 2000) return why = "the camera has more than 2000 keys: bake it at a lower rate (every 2 or 3 frames)", false;
    for (unsigned f : frames) {
        const double t = f / 30.0;
        const auto p = tr.at(t);
        const auto q = rot.at(t);
        std::array<double, 3> eye{}, ahead = rotate(q, {0, 0, -1});
        for (int k = 0; k < 3; ++k) eye[size_t(k)] = p[size_t(k)] * opt.units + opt.origin[size_t(k)];
        std::array<double, 3> target{};
        for (int k = 0; k < 3; ++k) target[size_t(k)] = eye[size_t(k)] + ahead[size_t(k)] * opt.distance;
        out.eye.push_back({opt.start + f, eye});
        out.target.push_back({opt.start + f, target});
        out.frames = opt.start + f;
    }
    return true;
}

}  // namespace editor
