// SPDX-License-Identifier: MPL-2.0
// Mod stages: the editor's Check of a package's stages (check_stage, docs/mod-stages.md "Check"), as structured
// problems: the manifest's rules (mod_stages_manifest.h parse), whether every room can be reached in play with
// the keys the stage gives before each locked door, and what each room's ground model lacks (texture
// coordinates, named materials). Pure code, unit-tested in runtime/tools/mod_stages_test.cpp; the files are read
// by the caller.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "mod_stages_manifest.h"
#include "mod_stages_pictures.h"

namespace mod_stages {

struct Problem {
    std::string severity;  // "error" (the stage can't be built or played through) or "warning"
    std::string stage, field, message;  // field: where in the stage ("rooms/1/ground", "doors/0", ...)
};

// What a room's ground model (a .glb) has: its visible parts' texture coordinates and materials. False when the
// bytes are not a readable GLB.
struct GlbFacts {
    unsigned visible_primitives = 0, without_uvs = 0;
    uint64_t visible_vertices = 0;  // the visible parts' vertices (their POSITION accessors' counts)
    std::set<std::string> materials;  // the visible parts' material names ("" a material without a name or none)
};
inline bool glb_facts(const std::vector<uint8_t>& b, GlbFacts& out) {
    out = GlbFacts{};
    auto u32 = [&](size_t at) { return uint32_t(b[at]) | uint32_t(b[at + 1]) << 8 | uint32_t(b[at + 2]) << 16 | uint32_t(b[at + 3]) << 24; };
    if (b.size() < 20 || std::memcmp(b.data(), "glTF", 4) != 0 || u32(4) != 2) return false;
    const uint32_t length = u32(12);
    if (std::memcmp(b.data() + 16, "JSON", 4) != 0 || 20 + uint64_t(length) > b.size()) return false;
    Value doc;
    try {
        doc = mods::json::parse(std::string(reinterpret_cast<const char*>(b.data() + 20), length));
    } catch (...) {
        return false;
    }
    std::vector<std::string> material_names;
    for (const auto& m : doc.get("materials").array) material_names.push_back(m.get("name").string());
    const auto& meshes = doc.get("meshes").array;
    std::vector<bool> collision(meshes.size(), false);
    for (size_t i = 0; i < meshes.size(); ++i) {
        const std::string n = meshes[i].get("name").string();
        collision[i] = n.size() >= 4 && n.substr(n.size() - 4) == "_col";
    }
    std::vector<bool> used(meshes.size(), false), visible(meshes.size(), false);
    for (const auto& node : doc.get("nodes").array) {
        const Value& mesh = node.get("mesh");
        if (mesh.type != Value::Number || mesh.number < 0 || size_t(mesh.number) >= meshes.size()) continue;
        const size_t i = size_t(mesh.number);
        const std::string n = node.get("name").string();
        const bool col = collision[i] || (n.size() >= 4 && n.substr(n.size() - 4) == "_col");
        used[i] = true;
        if (!col) visible[i] = true;
    }
    for (size_t i = 0; i < meshes.size(); ++i) {
        if (!visible[i]) continue;
        for (const auto& p : meshes[i].get("primitives").array) {
            ++out.visible_primitives;
            if (p.get("attributes").get("TEXCOORD_0").type == Value::Null) ++out.without_uvs;
            const Value& position = p.get("attributes").get("POSITION");
            const auto& accessors = doc.get("accessors").array;
            if (position.type == Value::Number && position.number >= 0 && size_t(position.number) < accessors.size()) {
                const double n = accessors[size_t(position.number)].get("count").number;
                if (n > 0 && n < 1e7) out.visible_vertices += uint64_t(n);
            }
            const Value& m = p.get("material");
            out.materials.insert(m.type == Value::Number && m.number >= 0 && size_t(m.number) < material_names.size() ? material_names[size_t(m.number)] : "");
        }
    }
    return true;
}

// A ground model's collision as the stage builder takes it (stage_builder.py read_glb, collision_from): the meshes
// whose mesh or node name ends in _col, or every mesh when there are none; node transforms applied; game units (the
// GLB's metres x 100). Each triangle's surface is its material's name ("col_water", ...; a kit material's name for a
// mesh without one). False when the bytes are not a GLB this can read (the builder says why on a rebuild).
struct GlbCollision {
    std::vector<std::array<double, 3>> vertices;
    std::vector<std::array<uint32_t, 3>> triangles;
    std::vector<std::string> surfaces;  // per triangle
};
inline bool glb_collision(const std::vector<uint8_t>& b, GlbCollision& out, size_t max_triangles = 20000) {
    out = GlbCollision{};
    auto u32 = [&](size_t at) { return uint32_t(b[at]) | uint32_t(b[at + 1]) << 8 | uint32_t(b[at + 2]) << 16 | uint32_t(b[at + 3]) << 24; };
    if (b.size() < 28 || std::memcmp(b.data(), "glTF", 4) != 0 || u32(4) != 2) return false;
    const uint32_t jlen = u32(12);
    if (std::memcmp(b.data() + 16, "JSON", 4) != 0 || 28 + uint64_t(jlen) > b.size()) return false;
    Value doc;
    try {
        doc = mods::json::parse(std::string(reinterpret_cast<const char*>(b.data() + 20), jlen));
    } catch (...) {
        return false;
    }
    const size_t bin_at = 28 + jlen;
    if (std::memcmp(b.data() + 20 + jlen + 4, "BIN", 3) != 0) return false;
    const uint64_t bin_len = u32(20 + jlen);
    if (bin_at + bin_len > b.size()) return false;
    auto accessor = [&](const Value& index, unsigned want, std::vector<double>& values) -> bool {
        values.clear();
        const auto& accs = doc.get("accessors").array;
        if (index.type != Value::Number || index.number < 0 || size_t(index.number) >= accs.size()) return false;
        const Value& a = accs[size_t(index.number)];
        const std::string type = a.get("type").string();
        const unsigned n = type == "SCALAR" ? 1 : type == "VEC3" ? 3 : 0;
        const unsigned ct = unsigned(a.get("componentType").number);
        const unsigned size = ct == 5126 || ct == 5125 ? 4 : ct == 5123 ? 2 : ct == 5121 ? 1 : 0;
        const auto& views = doc.get("bufferViews").array;
        const Value& vi = a.get("bufferView");
        if (n != want || !size || a.get("sparse").type != Value::Null || vi.type != Value::Number || size_t(vi.number) >= views.size()) return false;
        const Value& v = views[size_t(vi.number)];
        const uint64_t stride = v.get("byteStride").type == Value::Number ? uint64_t(v.get("byteStride").number) : n * size;
        const uint64_t off = uint64_t(v.get("byteOffset").number) + uint64_t(a.get("byteOffset").number);
        const uint64_t count = uint64_t(a.get("count").number);
        if (!count || count > 3 * 4 * max_triangles || off + (count - 1) * stride + n * size > bin_len) return false;
        values.reserve(count * n);
        for (uint64_t k = 0; k < count; ++k)
            for (unsigned c = 0; c < n; ++c) {
                const size_t at = size_t(bin_at + off + k * stride + c * size);
                if (ct == 5126) {
                    const uint32_t w = u32(at);
                    float f;
                    std::memcpy(&f, &w, 4);
                    if (!std::isfinite(f)) return false;
                    values.push_back(f);
                } else
                    values.push_back(ct == 5125 ? u32(at) : ct == 5123 ? double(uint32_t(b[at]) | uint32_t(b[at + 1]) << 8) : double(b[at]));
            }
        return true;
    };
    using M = std::array<double, 16>;  // column-major, as glTF's
    auto mul = [](const M& a, const M& c) {
        M r{};
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j)
                for (int k = 0; k < 4; ++k) r[j * 4 + i] += a[k * 4 + i] * c[j * 4 + k];
        return r;
    };
    auto local = [](const Value& node) {
        M m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        if (node.get("matrix").array.size() == 16) {
            for (int i = 0; i < 16; ++i) m[size_t(i)] = node.get("matrix").array[size_t(i)].number;
            return m;
        }
        double t[3] = {0, 0, 0}, q[4] = {0, 0, 0, 1}, sc[3] = {1, 1, 1};
        for (int i = 0; i < 3 && node.get("translation").array.size() == 3; ++i) t[i] = node.get("translation").array[size_t(i)].number;
        for (int i = 0; i < 4 && node.get("rotation").array.size() == 4; ++i) q[i] = node.get("rotation").array[size_t(i)].number;
        for (int i = 0; i < 3 && node.get("scale").array.size() == 3; ++i) sc[i] = node.get("scale").array[size_t(i)].number;
        const double x = q[0], y = q[1], z = q[2], w = q[3];
        const double r[9] = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 2 * (x * y - z * w), 1 - 2 * (x * x + z * z),
                             2 * (y * z + x * w), 2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};
        for (int c = 0; c < 3; ++c)
            for (int rr = 0; rr < 3; ++rr) m[size_t(c * 4 + rr)] = r[c * 3 + rr] * sc[c];
        m[12] = t[0], m[13] = t[1], m[14] = t[2];
        return m;
    };
    const auto& nodes = doc.get("nodes").array;
    const auto& meshes = doc.get("meshes").array;
    std::vector<std::string> materials;
    for (const auto& m : doc.get("materials").array) materials.push_back(m.get("name").string());
    auto ends_col = [](const std::string& n) { return n.size() >= 4 && n.substr(n.size() - 4) == "_col"; };
    struct Placed {
        size_t mesh;
        M m;
        bool col;
    };
    std::vector<Placed> placed;
    std::vector<bool> seen(nodes.size(), false);
    std::function<bool(size_t, const M&, int)> visit = [&](size_t i, const M& parent, int depth) {
        if (i >= nodes.size() || seen[i] || depth > 32) return false;
        seen[i] = true;
        const Value& node = nodes[i];
        const M m = mul(parent, local(node));
        if (node.get("mesh").type == Value::Number && size_t(node.get("mesh").number) < meshes.size()) {
            const size_t mi = size_t(node.get("mesh").number);
            placed.push_back({mi, m, ends_col(node.get("name").string()) || ends_col(meshes[mi].get("name").string())});
        }
        for (const auto& c : node.get("children").array)
            if (c.type != Value::Number || !visit(size_t(c.number), m, depth + 1)) return false;
        return true;
    };
    const M identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const auto& scenes = doc.get("scenes").array;
    const size_t scene = doc.get("scene").type == Value::Number ? size_t(doc.get("scene").number) : 0;
    if (scene < scenes.size()) {
        for (const auto& r : scenes[scene].get("nodes").array)
            if (r.type != Value::Number || !visit(size_t(r.number), identity, 0)) return false;
    } else
        for (size_t i = 0; i < nodes.size(); ++i)
            if (!seen[i] && !visit(i, identity, 0)) return false;
    const bool any_col = std::any_of(placed.begin(), placed.end(), [](const Placed& p) { return p.col; });
    std::vector<double> pos, idx;
    for (const auto& p : placed) {
        if (p.col != any_col) continue;
        const double det = p.m[0] * (p.m[5] * p.m[10] - p.m[9] * p.m[6]) - p.m[4] * (p.m[1] * p.m[10] - p.m[9] * p.m[2]) + p.m[8] * (p.m[1] * p.m[6] - p.m[5] * p.m[2]);
        for (const auto& prim : meshes[p.mesh].get("primitives").array) {
            if (prim.get("mode").type == Value::Number && prim.get("mode").number != 4) continue;
            if (!accessor(prim.get("attributes").get("POSITION"), 3, pos)) return false;
            const size_t nv = pos.size() / 3, base = out.vertices.size();
            if (prim.get("indices").type != Value::Null) {
                if (!accessor(prim.get("indices"), 1, idx)) return false;
            } else {
                idx.resize(nv);
                for (size_t k = 0; k < nv; ++k) idx[k] = double(k);
            }
            if (idx.size() % 3) return false;
            for (size_t k = 0; k < nv; ++k) {
                const double x = pos[k * 3], y = pos[k * 3 + 1], z = pos[k * 3 + 2];
                out.vertices.push_back({100 * (p.m[0] * x + p.m[4] * y + p.m[8] * z + p.m[12]), 100 * (p.m[1] * x + p.m[5] * y + p.m[9] * z + p.m[13]),
                                        100 * (p.m[2] * x + p.m[6] * y + p.m[10] * z + p.m[14])});
            }
            const Value& mat = prim.get("material");
            const std::string surface = mat.type == Value::Number && size_t(mat.number) < materials.size() ? materials[size_t(mat.number)] : "";
            for (size_t k = 0; k + 2 < idx.size(); k += 3) {
                if (idx[k] >= nv || idx[k + 1] >= nv || idx[k + 2] >= nv) return false;
                std::array<uint32_t, 3> t = {uint32_t(base + size_t(idx[k])), uint32_t(base + size_t(idx[k + 1])), uint32_t(base + size_t(idx[k + 2]))};
                if (det < 0) std::swap(t[1], t[2]);
                out.triangles.push_back(t);
                out.surfaces.push_back(surface);
                if (out.triangles.size() > max_triangles) return false;
            }
        }
    }
    return true;
}

// One-sided walls Link can reach from behind (docs/mod-stages.md "Collision is one-sided"): the game's collision
// stops Link only on a face's front, so a wall made of one face (a parapet of one outward face and a top, say) lets him
// walk through from its back and climb over it. A wall face is flagged when the space behind it is open (a ray
// straight back meets nothing, or the front of another face: not the inside of a solid) and there is floor behind
// it near its foot that the face stands at least 50 cm over. Returns the flagged faces' centres (game units).
inline std::vector<std::array<double, 3>> one_sided_walls(const GlbCollision& c, size_t max_triangles = 12000) {
    std::vector<std::array<double, 3>> out;
    const size_t n = c.triangles.size();
    if (n > max_triangles) return out;
    auto sub = [](const std::array<double, 3>& a, const std::array<double, 3>& b) { return std::array<double, 3>{a[0] - b[0], a[1] - b[1], a[2] - b[2]}; };
    auto cross = [](const std::array<double, 3>& a, const std::array<double, 3>& b) {
        return std::array<double, 3>{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    };
    auto dot = [](const std::array<double, 3>& a, const std::array<double, 3>& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    std::vector<std::array<double, 3>> normal(n);
    std::vector<double> area(n);
    std::vector<bool> solid(n), walkable(n);
    for (size_t i = 0; i < n; ++i) {
        const auto& t = c.triangles[i];
        auto nn = cross(sub(c.vertices[t[1]], c.vertices[t[0]]), sub(c.vertices[t[2]], c.vertices[t[0]]));
        const double len = std::sqrt(dot(nn, nn));
        area[i] = len / 2;
        normal[i] = len > 1e-9 ? std::array<double, 3>{nn[0] / len, nn[1] / len, nn[2] / len} : std::array<double, 3>{0, 0, 0};
        const std::string& s = c.surfaces[i];
        // what stops Link: everything but water, lava, the void and falling water
        solid[i] = s != "col_water" && s != "col_lava" && s != "col_void" && s != "col_waterfall";
        walkable[i] = solid[i] || s == "col_shallow";
    }
    // the first face a ray meets (Moller-Trumbore), or n
    auto ray = [&](const std::array<double, 3>& o, const std::array<double, 3>& d, size_t skip, double max_t, double& hit_t) {
        size_t best = n;
        hit_t = max_t;
        for (size_t j = 0; j < n; ++j) {
            if (j == skip || area[j] <= 0 || !solid[j]) continue;
            const auto& t = c.triangles[j];
            const auto e1 = sub(c.vertices[t[1]], c.vertices[t[0]]), e2 = sub(c.vertices[t[2]], c.vertices[t[0]]);
            const auto pv = cross(d, e2);
            const double det = dot(e1, pv);
            if (std::fabs(det) < 1e-9) continue;
            const auto tv = sub(o, c.vertices[t[0]]);
            const double u = dot(tv, pv) / det;
            if (u < 0 || u > 1) continue;
            const auto qv = cross(tv, e1);
            const double v = dot(d, qv) / det;
            if (v < 0 || u + v > 1) continue;
            const double tt = dot(e2, qv) / det;
            if (tt > 0 && tt < hit_t) hit_t = tt, best = j;
        }
        return best;
    };
    for (size_t i = 0; i < n; ++i) {
        if (!solid[i] || area[i] < 400 || std::fabs(normal[i][1]) > 0.3) continue;  // a wall of at least 20 x 20 cm
        const auto& t = c.triangles[i];
        const auto& a = c.vertices[t[0]];
        const auto& b = c.vertices[t[1]];
        const auto& d = c.vertices[t[2]];
        const std::array<double, 3> centre = {(a[0] + b[0] + d[0]) / 3, (a[1] + b[1] + d[1]) / 3, (a[2] + b[2] + d[2]) / 3};
        const auto& nv = normal[i];
        const std::array<double, 3> back = {-nv[0], -nv[1], -nv[2]};
        double hit_t = 0;
        const std::array<double, 3> from = {centre[0] + nv[0], centre[1] + nv[1], centre[2] + nv[2]};
        const size_t hit = ray(from, back, i, 3000, hit_t);
        if (hit < n && dot(normal[hit], back) > 0) continue;  // the back of another face: inside a solid (or a two-faced wall)
        // floor behind it, near its foot (60 cm back, from 1.5 m under its foot to 1.5 m over it)
        const double foot = std::min({a[1], b[1], d[1]});
        const std::array<double, 3> probe = {centre[0] - nv[0] * 60, foot + 150, centre[2] - nv[2] * 60};
        if (hit < n && hit_t < 60) continue;  // the open side is narrower than Link
        double down_t = 0;
        const size_t below = ray(probe, {0, -1, 0}, i, 300, down_t);
        // ... and the face stands at least 50 cm over that floor (a stair's riser has the next tread at its top)
        const double top = std::max({a[1], b[1], d[1]});
        if (below < n && walkable[below] && normal[below][1] > 0.5 && top - (probe[1] - down_t) >= 50) out.push_back(centre);
    }
    return out;
}

// A door's passage (docs/mod-stages.md "Doors and speed"): the door's scene sends Link through on his own, from
// where he pressed A (up to 1.1 m in front of the door, d_door.cpp checkArea) to about 2.5 m past it
// (dDoor_info_c::setGoal), and waits until he gets there. A solid collision face in his way (a post, a rail, a wall
// of the room's model across the doorway) stops him, and the scene never ends: the game is stuck in it (the Rime
// Observatory's D5: a gallery post 32 cm in front of the door). A face counts when it is a wall (not a floor or a
// ceiling: |normal y| up to 0.7), solid (not water, lava, the void or a waterfall) and meets the box along the
// door's centre line: kPassageSide to either side (Link and a little room; the doorway's edges and the port's jambs
// stay out), kPassageAlong in front of and behind the door, from kPassageLow (a step Link takes) to kPassageHigh
// over its foot. Returns the faces' centres (game units).
inline constexpr double kPassageSide = 70, kPassageAlong = 200, kPassageLow = 40, kPassageHigh = 150;
inline std::vector<std::array<double, 3>> door_passage_blocks(const GlbCollision& c, const Point& door, double angle_degrees) {
    std::vector<std::array<double, 3>> out;
    const double a = angle_degrees * 3.14159265358979323846 / 180.0;
    const double fx = std::sin(a), fz = std::cos(a);  // the door's facing
    const double rx = std::cos(a), rz = -std::sin(a);  // along the door
    // the box in the door's frame (side, up, along): centre and half extents
    const std::array<double, 3> centre = {0, (kPassageLow + kPassageHigh) / 2, 0};
    const std::array<double, 3> half = {kPassageSide, (kPassageHigh - kPassageLow) / 2, kPassageAlong};
    auto sub = [](const std::array<double, 3>& p, const std::array<double, 3>& q) { return std::array<double, 3>{p[0] - q[0], p[1] - q[1], p[2] - q[2]}; };
    auto cross = [](const std::array<double, 3>& p, const std::array<double, 3>& q) {
        return std::array<double, 3>{p[1] * q[2] - p[2] * q[1], p[2] * q[0] - p[0] * q[2], p[0] * q[1] - p[1] * q[0]};
    };
    auto dot = [](const std::array<double, 3>& p, const std::array<double, 3>& q) { return p[0] * q[0] + p[1] * q[1] + p[2] * q[2]; };
    for (size_t i = 0; i < c.triangles.size(); ++i) {
        const std::string& s = c.surfaces[i];
        if (s == "col_water" || s == "col_lava" || s == "col_void" || s == "col_waterfall") continue;
        std::array<std::array<double, 3>, 3> v;  // the triangle in the box's frame, relative to its centre
        for (int k = 0; k < 3; ++k) {
            const auto& p = c.vertices[c.triangles[i][k]];
            const double dx = p[0] - door.x, dz = p[2] - door.z;
            v[k] = sub({dx * rx + dz * rz, p[1] - door.y, dx * fx + dz * fz}, centre);
        }
        const std::array<std::array<double, 3>, 3> e = {sub(v[1], v[0]), sub(v[2], v[1]), sub(v[0], v[2])};
        const auto n = cross(e[0], e[1]);
        const double len = std::sqrt(dot(n, n));
        if (len < 1e-6 || std::fabs(n[1]) / len > 0.7) continue;  // degenerate, a floor or a ceiling
        // separating axes (Akenine-Moller): the box's three, the triangle's normal, and the nine edge crosses
        auto separated = [&](const std::array<double, 3>& axis) {
            const double p0 = dot(v[0], axis), p1 = dot(v[1], axis), p2 = dot(v[2], axis);
            const double r = half[0] * std::fabs(axis[0]) + half[1] * std::fabs(axis[1]) + half[2] * std::fabs(axis[2]);
            return std::min({p0, p1, p2}) >= r || std::max({p0, p1, p2}) <= -r;
        };
        bool apart = separated({1, 0, 0}) || separated({0, 1, 0}) || separated({0, 0, 1}) || separated(n);
        for (int k = 0; k < 3 && !apart; ++k)
            for (int j = 0; j < 3 && !apart; ++j) {
                std::array<double, 3> unit = {0, 0, 0};
                unit[j] = 1;
                const auto axis = cross(unit, e[k]);
                if (dot(axis, axis) > 1e-12) apart = separated(axis);
            }
        if (apart) continue;
        const auto& p0 = c.vertices[c.triangles[i][0]];
        const auto& p1 = c.vertices[c.triangles[i][1]];
        const auto& p2 = c.vertices[c.triangles[i][2]];
        out.push_back({(p0[0] + p1[0] + p2[0]) / 3, (p0[1] + p1[1] + p2[1]) / 3, (p0[2] + p1[2] + p2[2]) / 3});
    }
    return out;
}

// The problems of one room's ground: missing texture coordinates; one material for everything, or materials
// without names, which the port can't tell apart (it draws them all with one kit material).
inline void ground_problems(const Stage& s, const Room& r, unsigned room_index, const GlbFacts& f, std::vector<Problem>& out) {
    const std::string field = "rooms/" + std::to_string(room_index) + "/ground";
    if (!f.visible_primitives) {
        out.push_back({"error", s.id, field, "room " + std::to_string(r.room) + ": the ground model " + r.ground + " has nothing visible (only _col meshes)"});
        return;
    }
    if (f.without_uvs)
        out.push_back({"warning", s.id, field,
                       "room " + std::to_string(r.room) + ": " + std::to_string(f.without_uvs) + " of the ground model's " + std::to_string(f.visible_primitives) +
                           " parts have no texture coordinates (UVs): they show one colour of the texture. Unwrap them in Blender (UV > Smart UV Project, or Cube "
                           "Projection) before exporting."});
    const bool unnamed = f.materials.count("") > 0;
    if (unnamed)
        out.push_back({"warning", s.id, field,
                       "room " + std::to_string(r.room) + ": parts of the ground model have no named material: name its materials (floor, wall, ceiling, ...) "
                           "and map them to kit materials with \"materials\"."});
    else if (f.materials.size() == 1 && !r.materials.count(*f.materials.begin()) && !r.extra_materials.count(*f.materials.begin()))
        out.push_back({"warning", s.id, field,
                       "room " + std::to_string(r.room) + ": the whole ground model uses one material (" + *f.materials.begin() +
                           "): floors, walls and ceilings all look the same. Give them their own named materials in Blender and map each with \"materials\"."});
}

// Whether every room can be reached in play: from where Link comes in, through open doors, joins and exits in
// the stage, opening a small-key door only with a small key found in a room already reached (each opens one),
// the boss door with the boss key, a shutter counted as open (its switch is the package's). The rooms that
// can't be reached that way are problems, with the door that keeps them shut.
inline void key_order_problems(const Stage& s, std::vector<Problem>& out) {
    const size_t n = s.rooms.size();
    std::vector<bool> reached(n, false), open(s.doors.size(), false);
    if (s.entries.empty()) reached[0] = true;
    for (const auto& e : s.entries)
        if (e.to_room < n) reached[e.to_room] = true;
    unsigned keys_used = 0;
    for (bool changed = true; changed;) {
        changed = false;
        auto reach = [&](unsigned room) {
            if (room < n && !reached[room]) reached[room] = changed = true;
        };
        for (size_t d = 0; d < s.doors.size(); ++d) {
            const Door& door = s.doors[d];
            if ((door.lock == "none" || door.lock == "shutter" || door.lock == "enemies" || open[d]) && (reached[door.a] || reached[door.b])) {
                reach(door.a);
                reach(door.b);
            }
        }
        for (const auto& [a, b] : s.joins)
            if (reached[a] || reached[b]) reach(a), reach(b);
        for (unsigned room = 0; room < n; ++room)
            if (reached[room])
                for (const auto& e : s.rooms[room].exits)
                    if (e.to.own && e.to.stage.empty()) reach(e.to.room);
        if (changed) continue;
        // with nothing more to walk to: the keys found so far open the next locked door
        unsigned keys = 0;
        bool boss_key = false;
        for (unsigned room = 0; room < n; ++room)
            if (reached[room])
                for (const auto& a : s.rooms[room].actors) {
                    keys += a.actor == "chest" && a.item == "small_key";
                    boss_key |= a.actor == "chest" && a.item == "boss_key";
                }
        for (size_t d = 0; d < s.doors.size() && !changed; ++d) {
            const Door& door = s.doors[d];
            if (open[d] || !(reached[door.a] || reached[door.b]) || (reached[door.a] && reached[door.b])) continue;
            if ((door.lock == "small_key" && keys > keys_used) || (door.lock == "boss" && boss_key)) {
                keys_used += door.lock == "small_key";
                open[d] = changed = true;
            }
        }
    }
    for (unsigned room = 0; room < n; ++room) {
        if (reached[room]) continue;
        std::string behind;
        for (size_t d = 0; d < s.doors.size(); ++d)
            if ((s.doors[d].a == room || s.doors[d].b == room) && s.doors[d].lock != "none" && s.doors[d].lock != "shutter" && s.doors[d].lock != "enemies")
                behind = "doors/" + std::to_string(d);
        out.push_back({"error", s.id, behind.empty() ? "rooms/" + std::to_string(room) : behind,
                       "room " + std::to_string(room) + " can't be reached in play: " +
                           (behind.empty() ? std::string("no door, join or exit leads to it")
                                           : "it is behind a locked door, and the stage gives no key for it before that door (a small key in a chest of a "
                                             "room Link can reach first, or the boss key for the boss door)")});
    }
}

// The switches of a stage's save group (docs/mod-stages.md, "Switches and puzzles"): a switch something waits for
// (a door, chest, fire, AND, hold) that nothing in the save group sets, a switch set that nothing reads, a switch
// name that is also used as a bare number, rooms that wait for their enemies without any, more than eight lava floors.
inline void switch_problems(const std::vector<Stage>& all, const Stage& s, std::vector<Problem>& out) {
    struct Use {
        std::string field, what;
    };
    std::map<unsigned, std::vector<Use>> produced, consumed;
    std::map<unsigned, std::set<std::string>> labels;  // each number's names (and "" for a bare number)
    auto note = [&](const SwitchRef& r) {
        if (r.given()) labels[r.value].insert(r.name);
    };
    for (const auto& o : all) {
        if (o.save_group != s.save_group) continue;
        for (size_t ri = 0; ri < o.rooms.size(); ++ri)
            for (size_t ai = 0; ai < o.rooms[ri].actors.size(); ++ai) {
                const RoomActor& a = o.rooms[ri].actors[ai];
                const std::string field = (o.id == s.id ? "" : "stage " + o.id + ": ") + "rooms/" + std::to_string(ri) + "/actors/" + std::to_string(ai);
                const PuzzleFields& p = a.puzzle;
                if (p.sets.given()) produced[p.sets.value].push_back({field, a.actor + " " + a.id}), note(p.sets);
                for (const SwitchRef* r : {&p.hold, &p.appears_on, &p.locked_until, &p.wakes_on, &p.stops_on})
                    if (r->given()) consumed[r->value].push_back({field, a.actor + " " + a.id}), note(*r);
                for (const auto& in : p.inputs) consumed[in.value].push_back({field, a.actor + " " + a.id}), note(in);
                if (gate_kind(a.actor) && a.gate.sw.given()) consumed[a.gate.sw.value].push_back({field, a.actor + " " + a.id}), note(a.gate.sw);
                if (a.moving.sw.given()) consumed[a.moving.sw.value].push_back({field, a.actor + " " + a.id}), note(a.moving.sw);
            }
        for (size_t ri = 0; ri < o.rooms.size(); ++ri)
            if (o.rooms[ri].water.given)
                consumed[o.rooms[ri].water.sw.value].push_back({(o.id == s.id ? "" : "stage " + o.id + ": ") + "rooms/" + std::to_string(ri) + "/water",
                                                               "room " + std::to_string(ri) + "'s water"}),
                    note(o.rooms[ri].water.sw);
        // the package's mod lamps in the stage: their stops_on switch is read (story_actors mod_searchlights)
        for (const auto& [lamp, name] : o.lamp_stops) {
            const std::string field = (o.id == s.id ? "" : "stage " + o.id + ": ") + "actors: " + lamp;
            if (const auto it = o.switches.find(name); it != o.switches.end()) {
                SwitchRef r;
                r.name = name, r.value = it->second;
                consumed[it->second].push_back({field, "mod lamp " + lamp + " (its stops_on)"}), note(r);
            } else if (o.id == s.id)
                out.push_back({"error", s.id, field, "mod lamp " + lamp + " is put out by switch \"" + name + "\", but nothing in the stage sets it (an operator's \"sets\", say)"});
        }
        // the package's moving models in the stage: their switch_move switches are read (story_actors switch_moves)
        for (const auto& [model, name] : o.model_switches) {
            const std::string field = (o.id == s.id ? "" : "stage " + o.id + ": ") + "actors: " + model;
            if (const auto it = o.switches.find(name); it != o.switches.end()) {
                SwitchRef r;
                r.name = name, r.value = it->second;
                consumed[it->second].push_back({field, "model " + model + " (its switch_move)"}), note(r);
            } else if (o.id == s.id)
                out.push_back({"error", s.id, field, "model " + model + " moves on switch \"" + name + "\", but nothing in the stage sets it"});
        }
        for (size_t di = 0; di < o.doors.size(); ++di) {
            const Door& d = o.doors[di];
            const std::string field = (o.id == s.id ? "" : "stage " + o.id + ": ") + "doors/" + std::to_string(di);
            if (d.shutter.given()) consumed[d.shutter.value].push_back({field, "door"}), note(d.shutter);
            if (d.back.given()) consumed[d.back.value].push_back({field, "door's back bars"}), note(d.back);
        }
    }
    auto name_of = [&](unsigned v) {
        std::string n;
        for (const auto& l : labels[v]) n += (n.empty() ? "" : " / ") + (l.empty() ? std::to_string(v) : "\"" + l + "\"");
        return "switch " + n;
    };
    // switch 0 in a save group with a searchlight: the searchlight turns it on as it starts (kSearchlightSwitch), so
    // whatever waits for it opens at once and whatever sets it means nothing (the names never get 0 there; a number or
    // a pinned name can)
    bool searchlight = false;
    for (const auto& o : all)
        if (o.save_group == s.save_group)
            for (const auto& r : o.rooms)
                for (const auto& a : r.actors) searchlight = searchlight || a.actor == "searchlight";
    // a Bokoblin's or Darknut's death switch 0 is the game's "none": it would never come on
    for (size_t ri = 0; ri < s.rooms.size(); ++ri)
        for (size_t ai = 0; ai < s.rooms[ri].actors.size(); ++ai) {
            const RoomActor& a = s.rooms[ri].actors[ai];
            if ((a.actor == "bokoblin" || a.actor == "darknut") && a.puzzle.sets.given() && a.puzzle.sets.value == kDeathSwitchNone)
                out.push_back({"error", s.id, "rooms/" + std::to_string(ri) + "/actors/" + std::to_string(ai),
                               a.actor + " " + a.id + " sets switch 0, which the game's " + a.actor + " reads as none (its defeat would set nothing): give it another number"});
        }
    if (searchlight)
        for (const auto* uses : {&produced, &consumed})
            if (const auto it = uses->find(kSearchlightSwitch); it != uses->end())
                for (const auto& u : it->second)
                    if (u.field.rfind("stage ", 0) != 0)  // the stage's own (another stage of the group reports its own)
                        out.push_back({"error", s.id, u.field,
                                       u.what + " uses switch 0, which the stage's searchlight turns on as it starts (the game's searchlight "
                                                "without a lookout Bokoblin does): give it another number"});
    std::string set_names;
    for (const auto& [v, uses] : produced) set_names += (set_names.empty() ? "" : ", ") + name_of(v).substr(7);
    for (const auto& [v, uses] : consumed)
        if (!produced.count(v))
            for (const auto& u : uses)
                out.push_back({"error", s.id, u.field,
                               u.what + " waits for " + name_of(v) + ", but nothing in the stage sets it (a crystal_switch, floor_switch, torch, "
                                                                    "area_switch, and_switch, enemies_dead_switch or an enemy with \"sets\"" +
                                   (set_names.empty() ? std::string(")") : "; the stage sets " + set_names + ")")});
    for (const auto& [v, uses] : produced)
        if (!consumed.count(v))
            for (const auto& u : uses) out.push_back({"warning", s.id, u.field, u.what + " sets " + name_of(v) + ", which nothing reads"});
    for (const auto& [v, ls] : labels)
        if (ls.size() > 1)
            out.push_back({"warning", s.id, "switches",
                           name_of(v) + ": one switch under several names (a name pinned in \"switches\" and a bare number, say): check that is meant"});
    // the enemies' groups: an enemies_dead_switch or an earth shutter that waits for a group nobody is in never comes on;
    // a group nothing waits for is a slip
    {
        std::map<std::string, std::vector<std::string>> members, watchers;  // group -> the actors' fields
        for (size_t ri = 0; ri < s.rooms.size(); ++ri)
            for (size_t ai = 0; ai < s.rooms[ri].actors.size(); ++ai) {
                const RoomActor& a = s.rooms[ri].actors[ai];
                const std::string field = "rooms/" + std::to_string(ri) + "/actors/" + std::to_string(ai);
                if (a.actor == "enemies_dead_switch" && !a.puzzle.group.empty()) watchers[a.puzzle.group].push_back(field);
                else if (gate_kind(a.actor) && !a.gate.group.empty()) watchers[a.gate.group].push_back(field);
                else if (!a.puzzle.group.empty()) members[a.puzzle.group].push_back(field);
            }
        for (const auto& [g, fields] : watchers)
            if (!members.count(g))
                for (const auto& f : fields)
                    out.push_back({"error", s.id, f, "waits for the enemies of group \"" + g + "\", but no enemy of the stage has \"group\": \"" + g + "\""});
        // a switch that waits for enemies that are there only by day (or night): in the other half of the day it finds
        // none and sets its switch (the game's ALLdie does the same): it should have their "time" too
        for (size_t ri = 0; ri < s.rooms.size(); ++ri)
            for (size_t ai = 0; ai < s.rooms[ri].actors.size(); ++ai) {
                const RoomActor& w = s.rooms[ri].actors[ai];
                const bool waits = w.actor == "enemies_dead_switch" || (gate_kind(w.actor) && w.gate.enemies);
                if (!waits || !w.time.empty()) continue;
                const std::string g = w.actor == "enemies_dead_switch" ? w.puzzle.group : w.gate.group;
                std::set<std::string> times;
                unsigned counted = 0;
                for (size_t rj = 0; rj < s.rooms.size(); ++rj)
                    for (const auto& e : s.rooms[rj].actors) {
                        if (!stage_enemy(e.actor) || e.actor == "searchlight") continue;
                        if (g.empty() ? rj != ri : e.puzzle.group != g) continue;
                        ++counted;
                        times.insert(e.time);
                    }
                if (counted && times.size() == 1 && !times.begin()->empty())
                    out.push_back({"warning", s.id, "rooms/" + std::to_string(ri) + "/actors/" + std::to_string(ai),
                                   w.actor + " " + w.id + " waits for enemies that are there only by " + *times.begin() + ": by " +
                                       (*times.begin() == "day" ? "night" : "day") + " it finds none and goes on at once; " +
                                       (gate_kind(w.actor) ? std::string("a gate is there day and night: have the fight's enemies there day and night, or open it "
                                                                         "with an enemies_dead_switch that has their \"time\"")
                                                           : "give it \"time\": \"" + *times.begin() + "\" too")});
            }
        for (const auto& [g, fields] : members)
            if (!watchers.count(g))
                out.push_back({"warning", s.id, fields.front(), "group \"" + g + "\": nothing waits for it (an enemies_dead_switch with \"group\", or an earth shutter's \"opens_when_enemies_dead\")"});
    }
    // a spike wall stays down for good when the switch after its own is on as its room loads (d_a_mtoge.cpp CreateInit)
    for (size_t ri = 0; ri < s.rooms.size(); ++ri)
        for (size_t ai = 0; ai < s.rooms[ri].actors.size(); ++ai) {
            const RoomActor& a = s.rooms[ri].actors[ai];
            if (a.actor != "spike_wall" || !a.moving.sw.given()) continue;
            const unsigned next = a.moving.sw.value + 1;
            if (produced.count(next) || consumed.count(next))
                out.push_back({"warning", s.id, "rooms/" + std::to_string(ri) + "/actors/" + std::to_string(ai),
                               "spike_wall " + a.id + ": the game keeps it down for good when " + name_of(next) +
                                   " (the number after its own) is on as the room loads: give its switch a number whose next one is unused (\"switches\")"});
        }
    // waiting for enemies in a room without any
    auto enemies_in = [&](unsigned room) {
        if (room >= s.rooms.size()) return false;
        for (const auto& a : s.rooms[room].actors)
            if (stage_enemy(a.actor)) return true;
        return false;
    };
    for (size_t di = 0; di < s.doors.size(); ++di)
        if (s.doors[di].lock == "enemies" && !enemies_in(s.doors[di].a))
            out.push_back({"warning", s.id, "doors/" + std::to_string(di),
                           "an enemies door opens when room " + std::to_string(s.doors[di].a) + "'s enemies are defeated (the first of its rooms), but that room has none"});
    unsigned lava = 0;
    for (size_t ri = 0; ri < s.rooms.size(); ++ri)
        for (size_t ai = 0; ai < s.rooms[ri].actors.size(); ++ai) {
            const RoomActor& a = s.rooms[ri].actors[ai];
            lava += a.actor == "lava";
            if (a.actor == "chest" && a.puzzle.enemies && !enemies_in(unsigned(ri)))
                out.push_back({"warning", s.id, "rooms/" + std::to_string(ri) + "/actors/" + std::to_string(ai),
                               a.actor + " " + a.id + " waits for the room's enemies, but room " + std::to_string(ri) + " has none"});
        }
    if (lava > 8) out.push_back({"error", s.id, "rooms", "the game draws at most 8 lava floors in a stage; this one has " + std::to_string(lava)});
    // a water's camera shot plays when its switch comes on with Link within 25.5 m of the shot's target (the event tag's
    // cylinder, mod_stages_water.h): the pieces of its room that set the switch should stand inside it
    for (size_t ri = 0; ri < s.rooms.size(); ++ri) {
        const WaterFields& w = s.rooms[ri].water;
        if (!w.given || !w.has_camera) continue;
        for (const auto& a : s.rooms[ri].actors) {
            if (!a.puzzle.sets.given() || a.puzzle.sets.value != w.sw.value) continue;
            const double across = std::hypot(a.position.x - w.camera_target[0], a.position.z - w.camera_target[2]), up = std::fabs(a.position.y - w.camera_target[1]);
            if (across > kWaterTagScale * 10.0 || up > kWaterTagScale * 10.0)
                out.push_back({"warning", s.id, "rooms/" + std::to_string(ri) + "/water",
                               "room " + std::to_string(ri) + "'s water: its camera shot plays only while Link is within 25.5 m of the camera's target, and " + a.actor +
                                   " " + a.id + " that sets its switch is " + std::to_string(int(std::lround(std::max(across, up) / 100))) +
                                   " m away: move the target nearer (the water still moves; the shot is left out when Link is too far)"});
        }
    }
    // a crystal switch with a shot of its own whose switch also starts one of the game's: the player would watch two in a row
    for (size_t ri = 0; ri < s.rooms.size(); ++ri)
        for (size_t ai = 0; ai < s.rooms[ri].actors.size(); ++ai) {
            const RoomActor& c = s.rooms[ri].actors[ai];
            if (!c.puzzle.camera.given) continue;
            const unsigned sw = c.puzzle.sets.value;
            std::string other;
            for (const auto& r : s.rooms) {
                if (r.water.given && r.water.has_camera && r.water.sw.value == sw) other = "room " + std::to_string(r.room) + "'s water";
                for (const auto& a : r.actors)
                    if ((gate_kind(a.actor) && a.gate.cutscene && a.gate.sw.given() && a.gate.sw.value == sw) || (a.actor == "chest" && a.puzzle.appears_on.given() && a.puzzle.appears_on.value == sw))
                        other = a.actor + " " + a.id;
            }
            if (!other.empty())
                out.push_back({"warning", s.id, "rooms/" + std::to_string(ri) + "/actors/" + std::to_string(ai) + "/camera",
                               "crystal_switch " + c.id + " has a camera shot, and " + other + " that its switch starts has one too: they play one after the other. "
                               "Leave one out"});
        }
    // the ambient effects whose particles are the template stage's own (docs/mod-stages.md "Decorations and ambient
    // effects"): the heat haze shows only with Dragon Roost's bank
    for (size_t ri = 0; ri < s.rooms.size(); ++ri)
        for (size_t ai = 0; ai < s.rooms[ri].actors.size(); ++ai) {
            const RoomActor& a = s.rooms[ri].actors[ai];
            if (const char* t = decor_needs_template(a.actor, a.variant); t && s.template_stage != t)
                out.push_back({"warning", s.id, "rooms/" + std::to_string(ri) + "/actors/" + std::to_string(ai),
                               a.actor + (a.variant.empty() ? "" : " " + a.variant) + " " + a.id + ": its particles are in " + t +
                                   "'s particle bank; with the template " + s.template_stage + " it may not show (use the template " + t + ")"});
        }

}

// Memory: the game loads the room Link is in and every room of its room table row (the rooms behind its doors and
// joins) at once, each room archive whole, next to the stage archive. Together they must stay under
// kRoomArchiveBudget, or a room's load fails (the game halts in d_s_room.cpp, "fileList != (0)"). Check can only
// estimate a room's archive (stage_builder.py: the texture overrides exactly, as linear RGBA8 with their mip chains;
// the ground model by its vertices; the kit's textures and shader archives by an allowance); rebuild_stage notes the
// built sizes. docs/mod-stages.md "Memory".
// A room's camera zones against its collision (stage_builder.py camera_ids): a zone whose box holds no upward-facing
// collision triangle (water and lava aside) never switches the camera, and the builder refuses it; boxes that overlap
// share floor the first zone takes; a path eye whose "at" is outside its box is never the nearest for any of the box's floor.
inline void camera_problems(const Stage& s, const Room& r, unsigned room_index, const GlbCollision* c, std::vector<Problem>& out) {
    const std::string rf = "rooms/" + std::to_string(room_index) + "/cameras/";
    const std::string at = "room " + std::to_string(r.room) + ": camera zone ";
    auto inside = [](const CameraZone& z, const std::array<double, 3>& p) {
        for (int k = 0; k < 3; ++k)
            if (p[k] < z.min[k] || p[k] > z.max[k]) return false;
        return true;
    };
    for (size_t i = 0; i < r.cameras.size(); ++i) {
        const CameraZone& z = r.cameras[i];
        const std::string field = rf + std::to_string(i);
        if (c) {
            size_t floors = 0;
            for (size_t t = 0; t < c->triangles.size(); ++t) {
                if (c->surfaces[t] == "col_water" || c->surfaces[t] == "col_lava") continue;
                const auto& pa = c->vertices[c->triangles[t][0]];
                const auto& pb = c->vertices[c->triangles[t][1]];
                const auto& pc = c->vertices[c->triangles[t][2]];
                const double ny = (pb[2] - pa[2]) * (pc[0] - pa[0]) - (pb[0] - pa[0]) * (pc[2] - pa[2]);
                const std::array<double, 3> mid = {(pa[0] + pb[0] + pc[0]) / 3, (pa[1] + pb[1] + pc[1]) / 3, (pa[2] + pb[2] + pc[2]) / 3};
                if (ny > 1e-6 && inside(z, mid)) ++floors;
            }
            if (!floors)
                out.push_back({"error", s.id, field + "/box", at + z.id + ": its box holds no floor of " + r.ground +
                                                                  " (the camera switches while the ground under Link is a floor triangle whose middle is inside the box)"});
        }
        for (size_t j = 0; j < i; ++j) {
            const CameraZone& o = r.cameras[j];
            bool overlap = true;
            for (int k = 0; k < 3; ++k) overlap = overlap && z.min[k] < o.max[k] && o.min[k] < z.max[k];
            if (overlap)
                out.push_back({"warning", s.id, field + "/box", at + z.id + " overlaps camera zone " + o.id + ": the floor in both takes " + o.id + "'s camera (the first in the list)"});
        }
        for (size_t e = 0; e < z.path.size(); ++e)
            if (!inside(z, z.path[e].at))
                out.push_back({"warning", s.id, field + "/path/" + std::to_string(e) + "/at",
                               at + z.id + ": path eye " + std::to_string(e) + "'s \"at\" is outside the box: each floor triangle of the box takes the eye whose \"at\" is nearest"});
    }
}

inline constexpr uint64_t kRoomArchiveBudget = 96ull << 20;  // stage_builder.py ROOM_ARCHIVE_BUDGET
inline constexpr uint64_t kKitAllowance = 2ull << 20;        // a grafted room: the kit textures it samples, the shader archives
inline constexpr uint64_t kKitGroundAllowance = 10ull << 20; // a room drawn with the kit room's own models: a whole game room
inline constexpr uint64_t kStageAllowance = 6ull << 20;      // the stage archive (the template's)
inline constexpr uint64_t kBytesPerVertex = 96;              // the ground model: vertex records, indices, shapes
// the rooms the game holds while Link is in `room`: it, the rooms behind its doors and the rooms joined to it
inline void memory_problems(const Stage& s, const std::map<unsigned, uint64_t>& estimate, std::vector<Problem>& out) {
    for (size_t i = 0; i < s.rooms.size(); ++i) {
        const auto rooms = loaded_rooms(s, s.rooms[i].room);
        uint64_t total = kStageAllowance;
        std::string list;
        for (unsigned r : rooms) {
            const auto it = estimate.find(r);
            total += it == estimate.end() ? 0 : it->second;
            list += (list.empty() ? "" : ", ") + std::to_string(r);
        }
        if (total <= kRoomArchiveBudget) continue;
        char mib[32];
        std::snprintf(mib, sizeof mib, "%.0f", double(total) / 1048576.0);
        out.push_back({"warning", s.id, "rooms/" + std::to_string(i),
                       "room " + std::to_string(s.rooms[i].room) + ": the game loads rooms " + list + " together when Link is in it; their archives take about " + mib +
                           " MiB (estimated), more than the " + std::to_string(kRoomArchiveBudget >> 20) +
                           " MiB the game has room for: the room may fail to load (the game halts). Give it fewer doors and joins to other rooms, or its "
                           "rooms fewer or smaller pictures (texture overrides and extra materials' pictures: a 1024 x 1024 one takes 5.6 MiB, a 512 x 512 one 1.4 MiB) or pack them (packed_textures: 0.7 and 0.2 MiB); rebuild_stage notes the built sizes"});
    }
}

// A room's actors as points, with the decorations (as their points) and the pieces that make more than one actor by their
// number (the rising stairs' steps, the fireflies): what the editor shows for the rooms loaded together. The refusal comes
// from their measured costs (mod_stages_manifest.h loaded_actor_problem, room_actor_budget.h Shared).
inline unsigned shared_points(const RoomActor& a) {
    if (a.actor == "rising_stairs") return a.gate.tall ? 31 : 15;
    if (a.actor == "ambient" && a.variant == "fireflies") return std::max(1u, a.decor.count);
    return decor_kind(a.actor) ? room_budget::decoration_points(a.variant) : room_budget::points(a.actor);
}
inline unsigned shared_points(const Room& r) {
    unsigned n = 0;
    for (const auto& a : r.actors) n += shared_points(a);
    return n;
}

// ---- push blocks (docs/mod-stages.md "Push blocks of any size") ----
// A segment p -> q crosses one of the collision's triangles (either side)
inline bool segment_hits(const GlbCollision& c, const std::array<double, 3>& p, const std::array<double, 3>& q) {
    const std::array<double, 3> d{q[0] - p[0], q[1] - p[1], q[2] - p[2]};
    for (const auto& t : c.triangles) {
        const auto &a = c.vertices[t[0]], &b = c.vertices[t[1]], &v = c.vertices[t[2]];
        const std::array<double, 3> e1{b[0] - a[0], b[1] - a[1], b[2] - a[2]}, e2{v[0] - a[0], v[1] - a[1], v[2] - a[2]};
        const std::array<double, 3> h{d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0]};
        const double det = e1[0] * h[0] + e1[1] * h[1] + e1[2] * h[2];
        if (std::fabs(det) < 1e-9) continue;
        const double inv = 1 / det;
        const std::array<double, 3> sv{p[0] - a[0], p[1] - a[1], p[2] - a[2]};
        const double u = inv * (sv[0] * h[0] + sv[1] * h[1] + sv[2] * h[2]);
        if (u < 0 || u > 1) continue;
        const std::array<double, 3> qv{sv[1] * e1[2] - sv[2] * e1[1], sv[2] * e1[0] - sv[0] * e1[2], sv[0] * e1[1] - sv[1] * e1[0]};
        const double w = inv * (d[0] * qv[0] + d[1] * qv[1] + d[2] * qv[2]);
        if (w < 0 || u + w > 1) continue;
        const double tt = inv * (e2[0] * qv[0] + e2[1] * qv[1] + e2[2] * qv[2]);
        if (tt >= 0 && tt <= 1) return true;
    }
    return false;
}
// A push block's place in the room's units: its position, its own axes (x and z after its angle), half width, height
// and push step (mod_stages_decor.h), and its grid point (i, j) steps away
struct PushBlockShape {
    double x = 0, y = 0, z = 0, ax = 1, az = 0, half = 75, height = 150, step = 75;  // ax, az: cos and sin of its angle
    std::array<double, 3> at(double i, double j, double up = 0) const {
        return {x + (i * ax + j * az) * step, y + up, z + (-i * az + j * ax) * step};
    }
};
inline PushBlockShape push_block_shape(const RoomActor& a) {
    PushBlockShape b;
    const double r = a.angle * 3.14159265358979 / 180;
    b.x = a.position.x, b.y = a.position.y, b.z = a.position.z;
    b.ax = std::cos(r), b.az = std::sin(r);  // the actor's x axis (cos, 0, -sin) and z axis (sin, 0, cos), as at() uses them
    b.half = push_width_units(a.decor.scale) / 2;
    b.height = push_height_units(a.decor.scale, a.decor.scale_y);
    b.step = push_step_units(a.decor.scale);
    return b;
}
// the game's wall check for a push from grid point (i, j) one step along (di, dj) (Bgc_c::wall_pos, M_lin5): five lines
// from the block's middle plane, at the middle of its face and at its four corners (1 unit in: the bottom ones 1 unit
// over its floor), each a half width and 74/75 of a step long
inline bool push_blocked(const GlbCollision& c, const PushBlockShape& b, double i, double j, int di, int dj) {
    const double side = (b.half - 1) / b.step, reach = (b.half + b.step * 74 / 75) / b.step;
    const double lateral[5] = {0, -side, -side, side, side}, up[5] = {b.height / 2, b.height - 1, 1, 1, b.height - 1};
    for (int k = 0; k < 5; ++k) {
        const double si = i - dj * lateral[k], sj = j + di * lateral[k];  // across the push: (-dj, di)
        if (segment_hits(c, b.at(si, sj, up[k]), b.at(si + di * reach, sj + dj * reach, up[k]))) return true;
    }
    return false;
}
// The problems of a room's push blocks: a floor switch none of its blocks' grids reaches; with the room's collision, a
// block that doesn't fit where it is, has no floor under it, can't be pushed or pulled at all, or whose grid reaches a
// floor switch only through a wall.
inline void push_block_problems(const Stage& s, const Room& r, unsigned ri, const GlbCollision* col, std::vector<Problem>& out) {
    struct Block {
        size_t index;
        const RoomActor* a;
        PushBlockShape shape;
    };
    std::vector<Block> blocks;
    for (size_t ai = 0; ai < r.actors.size(); ++ai) {
        const RoomActor& a = r.actors[ai];
        const DecorVariant* d = a.actor == "decoration" ? decor_variant(a.actor, a.variant) : nullptr;
        if (d && d->push) blocks.push_back({ai, &a, push_block_shape(a)});
    }
    if (blocks.empty()) return;
    const std::string room = "room " + std::to_string(r.room) + ": ";
    auto field = [&](size_t ai) { return "rooms/" + std::to_string(ri) + "/actors/" + std::to_string(ai); };
    char b[400];
    // the floor switches: each one on some block's grid (a block that comes to rest there holds it down); a plate
    // counts what stands within about 0.4 m of its middle at scale 1 (floor_switch), a block's grid point must be closer
    for (size_t ai = 0; ai < r.actors.size(); ++ai) {
        const RoomActor& p = r.actors[ai];
        if (p.actor != "floor_switch") continue;
        const double reach = 30 * p.puzzle.plate_scale;
        double best = 1e30;
        const Block* nearest = nullptr;
        for (const auto& k : blocks) {
            const PushBlockShape& g = k.shape;
            if (std::fabs(p.position.y - g.y) > 100) continue;  // another floor
            const double dx = p.position.x - g.x, dz = p.position.z - g.z;
            const double li = (dx * g.ax - dz * g.az) / g.step, lj = (dx * g.az + dz * g.ax) / g.step;
            const double miss = std::hypot(li - std::round(li), lj - std::round(lj)) * g.step;
            if (miss < best) best = miss, nearest = &k;
            if (miss > reach || !col) continue;
            // the grid path: along its x steps then its z steps, or the other way round, each push free of walls
            const int ti = int(std::lround(li)), tj = int(std::lround(lj));
            auto free_path = [&](bool x_first) {
                int i = 0, j = 0;
                for (int leg = 0; leg < 2; ++leg) {
                    const bool along_x = (leg == 0) == x_first;
                    const int target = along_x ? ti : tj;
                    int& at = along_x ? i : j;
                    const int dir = target > at ? 1 : -1;
                    while (at != target) {
                        if (push_blocked(*col, g, i, j, along_x ? dir : 0, along_x ? 0 : dir)) return false;
                        at += dir;
                    }
                }
                return true;
            };
            if ((ti || tj) && !free_path(true) && !free_path(false)) {
                std::snprintf(b, sizeof b, "push block %s: its grid reaches floor switch %s (%d and %d pushes along its sides) only through the room's walls: "
                              "pushed either way round, it stops at a wall first", k.a->id.c_str(), p.id.c_str(), std::abs(ti), std::abs(tj));
                out.push_back({"warning", s.id, field(k.index), room + b});
            }
        }
        if (nearest && best > reach) {
            std::snprintf(b, sizeof b, "floor switch %s is off every push block's grid: %s moves %.0f cm a push from where it stands and comes no closer "
                          "than %.0f cm to the plate's middle (a block holds a plate down only within about %.0f cm). If a block is meant to hold it, "
                          "put the plate a whole number of pushes from the block along its sides",
                          p.id.c_str(), nearest->a->id.c_str(), nearest->shape.step, best, reach);
            out.push_back({"warning", s.id, field(ai), room + b});
        }
    }
    if (!col) return;
    for (const auto& k : blocks) {
        const PushBlockShape& g = k.shape;
        // where it stands: the room's collision inside its box (edges and diagonals at a quarter and three quarters up)
        const double c = (g.half - 2) / g.step;
        bool inside = false;
        for (double up : {g.height / 4, g.height * 3 / 4}) {
            const std::array<double, 3> q[4] = {g.at(-c, -c, up), g.at(c, -c, up), g.at(c, c, up), g.at(-c, c, up)};
            for (int e = 0; e < 4 && !inside; ++e) inside = segment_hits(*col, q[e], q[(e + 1) % 4]);
            inside = inside || segment_hits(*col, q[0], q[2]) || segment_hits(*col, q[1], q[3]);
        }
        if (inside) {
            std::snprintf(b, sizeof b, "push block %s (%.2f m wide, %.2f m high) doesn't fit where it stands: the room's collision runs through it",
                          k.a->id.c_str(), g.half * 2 / 100, g.height / 100);
            out.push_back({"warning", s.id, field(k.index), room + b});
            continue;
        }
        if (!segment_hits(*col, g.at(0, 0, 40), g.at(0, 0, -40))) {
            out.push_back({"warning", s.id, field(k.index), room + "push block " + k.a->id + " has no floor under it (within 40 cm): it drops when the room loads"});
            continue;
        }
        bool any = false;
        for (const auto& d : {std::array<int, 2>{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) any = any || !push_blocked(*col, g, 0, 0, d[0], d[1]);
        if (!any) {
            std::snprintf(b, sizeof b, "push block %s can't move: a wall is within one push (%.0f cm) on each of its four sides", k.a->id.c_str(), g.step);
            out.push_back({"warning", s.id, field(k.index), room + b});
        }
    }
}

// Every problem of the package's stages. `ground`: a room's ground file's bytes (empty: missing).
// the package's actors placed in this stage ("stage": "stage:<id>") in a room it doesn't have: never shown
inline void actor_room_problems(const Value& manifest, const Stage& s, std::vector<Problem>& out) {
    std::vector<unsigned> rooms;
    for (const auto& r : s.rooms) rooms.push_back(r.room);
    const auto& actors = manifest.get("actors").array;
    for (size_t i = 0; i < actors.size(); ++i) {
        const Value& a = actors[i];
        if (a.get("stage").type != Value::String || a.get("stage").text != "stage:" + s.id || a.get("room").type != Value::Number) continue;
        const std::string text = story_notebook::world_manifest::missing_room(a.get("id").string(), unsigned(a.get("room").number), s.id, rooms);
        if (!text.empty()) out.push_back({"warning", s.id, "actors/" + std::to_string(i), text});
    }
}
// A searchlight's beam (the game's Search in a stage, or a mod lamp's "searchlight", mod_searchlight.h) against the rooms'
// collision: the nearest point along the line from the lens to `spot` where a face cuts it, as a distance from the lens
// (-1: none before the spot; the last kBeamSpotSlack units are the ground the spot lies on). The game's beam stops at
// the first face (d_a_obj_search: its beam is cut at the first wall), so its spot never reaches the path there.
inline constexpr double kBeamSpotSlack = 120, kBeamLensClear = 600;
inline double beam_cut(const std::map<size_t, GlbCollision>& rooms, const std::array<double, 3>& lens, const std::array<double, 3>& spot) {
    const double dx = spot[0] - lens[0], dy = spot[1] - lens[1], dz = spot[2] - lens[2], len = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (len < 1) return -1;
    const std::array<double, 3> d = {dx / len, dy / len, dz / len};
    double best = -1;
    for (const auto& [i, c] : rooms)
        for (const auto& t : c.triangles) {
            const auto &a = c.vertices[t[0]], &b = c.vertices[t[1]], &v = c.vertices[t[2]];
            const std::array<double, 3> e1 = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, e2 = {v[0] - a[0], v[1] - a[1], v[2] - a[2]};
            const std::array<double, 3> p = {d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0]};
            const double det = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];
            if (std::fabs(det) < 1e-9) continue;  // both sides: a one-sided wall stops the beam as well
            const double inv = 1 / det;
            const std::array<double, 3> s0 = {lens[0] - a[0], lens[1] - a[1], lens[2] - a[2]};
            const double u = (s0[0] * p[0] + s0[1] * p[1] + s0[2] * p[2]) * inv;
            if (u < 0 || u > 1) continue;
            const std::array<double, 3> q = {s0[1] * e1[2] - s0[2] * e1[1], s0[2] * e1[0] - s0[0] * e1[2], s0[0] * e1[1] - s0[1] * e1[0]};
            const double w = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) * inv;
            if (w < 0 || u + w > 1) continue;
            const double at = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) * inv;
            if (at > 1 && at < len - kBeamSpotSlack && (best < 0 || at < best)) best = at;
        }
    return best;
}
inline std::vector<Problem> check(const Value& manifest, const std::function<std::vector<uint8_t>(const std::string& path)>& ground,
                                  const std::string& only = {}, const std::function<bool(const std::vector<uint8_t>& png)>& has_alpha = {}) {
    std::vector<Problem> out;
    std::vector<Stage> stages;
    std::string why;
    if (!parse(manifest, stages, why)) {
        // the manifest's own rule: its message names the stage, room and field
        out.push_back({"error", "", "", why});
        return out;
    }
    for (const auto& s : stages) {
        if (!only.empty() && s.id != only) continue;
        key_order_problems(s, out);
        switch_problems(stages, s, out);
        gate_problems(s, out);
        std::map<unsigned, uint64_t> estimate;  // each room's archive, estimated (memory_problems)
        std::map<size_t, GlbCollision> collisions;  // each room's ground collision (door_passage_blocks), by room index
        for (size_t i = 0; i < s.rooms.size(); ++i) {
            const Room& r = s.rooms[i];
            uint64_t& archive = estimate[r.room];
            archive = r.kit_ground ? kKitGroundAllowance : kKitAllowance;
            // a picture of the package for a texture of the room: its problems, its bytes in the room's archive
            auto picture = [&](const std::string& png, const std::string& field, const std::string& at) {
                const auto pic = ground(png);
                if (pic.empty()) {
                    out.push_back({"error", s.id, field, at + "the picture " + png + " is missing"});
                    return;
                }
                auto be32 = [&](size_t o) { return (uint32_t(pic[o]) << 24) | (uint32_t(pic[o + 1]) << 16) | (uint32_t(pic[o + 2]) << 8) | pic[o + 3]; };
                if (pic.size() < 33 || pic[0] != 0x89 || pic[1] != 'P' || pic[2] != 'N' || pic[3] != 'G' || pic[12] != 'I' || pic[13] != 'H' || pic[14] != 'D' || pic[15] != 'R') {
                    out.push_back({"error", s.id, field, at + png + " is not a PNG file"});
                    return;
                }
                const uint32_t w = be32(16), h = be32(20);
                if (pic[24] != 8 || (pic[25] != 2 && pic[25] != 6) || pic[28])
                    out.push_back({"error", s.id, field, at + png + " must be an 8-bit RGB or RGBA PNG without interlacing"});
                else if (const uint32_t side = r.packs(png) ? picture_packer::kMaxSide : 1024; w < 64 || w > side || w % 64 || h < 8 || h > side || h % 8)
                    out.push_back({"error", s.id, field, at + png + " is " + std::to_string(w) + " x " + std::to_string(h) + ": it must be 64.." + std::to_string(side) +
                                                         " wide (a multiple of 64) and 8.." + std::to_string(side) + " high (a multiple of 8)" +
                                                         (r.packs(png) ? "" : "; a packed picture (packed_textures) may be up to 4096")});
                else
                    // a packed RGBA picture without transparent parts takes half of one with: told apart when the caller can decode it
                    archive += r.packs(png) ? packed_bytes(w, h, pic[25] == 6 && (!has_alpha || has_alpha(pic))) : override_bytes(w, h);
            };
            for (const auto& [tex, png] : r.textures)  // the pictures that replace kit textures (stage_builder.py override_textures)
                picture(png, "rooms/" + std::to_string(i) + "/textures/" + tex, "room " + std::to_string(r.room) + ": texture " + tex + ": ");
            // the extra materials' pictures (stage_builder.py extra_materials): each one a texture of its own in the room's
            // archive, once however many of the room's extra materials sample it (the builder makes one texture of a
            // picture several copies give the same kit texture; the estimate counts a picture once per room)
            std::set<std::string> counted;
            for (const auto& [name, x] : r.extra_materials)
                for (const auto& [tex, png] : x.textures)
                    if (counted.insert(png).second)
                        picture(png, "rooms/" + std::to_string(i) + "/extra_materials/" + name + "/textures/" + tex,
                                "room " + std::to_string(r.room) + ": extra material " + name + ": texture " + tex + ": ");
            if (r.kit_ground) {
                camera_problems(s, r, unsigned(i), nullptr, out);
                push_block_problems(s, r, unsigned(i), nullptr, out);  // the kit room's collision is the game's: the grid only
                continue;
            }
            const auto bytes = ground(r.ground);
            if (bytes.empty()) {
                out.push_back({"error", s.id, "rooms/" + std::to_string(i) + "/ground", "room " + std::to_string(r.room) + ": the ground model " + r.ground + " is missing"});
                continue;
            }
            GlbFacts facts;
            if (!glb_facts(bytes, facts)) {
                out.push_back({"error", s.id, "rooms/" + std::to_string(i) + "/ground", "room " + std::to_string(r.room) + ": " + r.ground + " is not a GLB (glTF 2.0) file"});
                continue;
            }
            ground_problems(s, r, unsigned(i), facts, out);
            archive += facts.visible_vertices * kBytesPerVertex;
            GlbCollision collision;
            const bool has_collision = glb_collision(bytes, collision);
            push_block_problems(s, r, unsigned(i), has_collision ? &collision : nullptr, out);
            if (r.water.given && has_collision) {  // moving water: the col_water faces it moves (stage_builder.py water_facts)
                double top = -1e30;
                for (size_t t = 0; t < collision.triangles.size(); ++t)
                    if (collision.surfaces[t] == "col_water")
                        for (uint32_t v : collision.triangles[t]) top = std::max(top, collision.vertices[v][1]);
                const std::string field = "rooms/" + std::to_string(i) + "/water";
                if (top < -1e29)
                    out.push_back({"error", s.id, field, "room " + std::to_string(r.room) + ": \"water\" moves the room's col_water faces, and " + r.ground + " has none"});
                else if (std::fabs(r.water.level - top) < kWaterTravelMin || std::fabs(r.water.level - top) > kWaterTravelMax) {
                    char b[200];
                    std::snprintf(b, sizeof b, "room %u: the water's level %.0f is %.0f units from its modelled height %.0f (its col_water): it moves %.0f to %.0f units",
                                  r.room, r.water.level, std::fabs(r.water.level - top), top, kWaterTravelMin, kWaterTravelMax);
                    out.push_back({"error", s.id, field, b});
                }
            }
            camera_problems(s, r, unsigned(i), has_collision ? &collision : nullptr, out);
            if (has_collision) {
                collisions[i] = collision;
                const auto walls = one_sided_walls(collision);
                if (!walls.empty()) {
                    // where: up to three places, 2 m apart
                    std::vector<std::array<double, 3>> places;
                    for (const auto& w : walls)
                        if (places.size() < 3 && std::none_of(places.begin(), places.end(), [&](const auto& q) { return std::hypot(q[0] - w[0], q[2] - w[2]) < 200 && std::fabs(q[1] - w[1]) < 200; }))
                            places.push_back(w);
                    std::string at;
                    for (const auto& q : places) {
                        char buf[64];
                        std::snprintf(buf, sizeof buf, "%s(%.0f, %.0f, %.0f)", at.empty() ? "" : ", ", q[0], q[1], q[2]);
                        at += buf;
                    }
                    out.push_back({"warning", s.id, "rooms/" + std::to_string(i) + "/ground",
                                   "room " + std::to_string(r.room) + ": " + std::to_string(walls.size()) + " collision wall face" + (walls.size() == 1 ? " is" : "s are") +
                                       " one-sided with floor behind (near " + at + "): where Link can get behind one, he walks through it and climbs over a "
                                       "low one. Give every wall Link can reach from both sides two faces (Solidify in Blender), and a rail he must not cross "
                                       "about 1.8 m of collision"});
                }
            }
        }
        // the searchlights' beams (the stage's own and the package's mod lamps in it): a face between the lens and a point of
        // its sweep cuts the beam there (d_a_obj_search stops its beam at the first wall), so the spot never reaches it;
        // one right under the lens is the lamp's own ring or parapet: the fortress's lights stand clear above their walls
        {
            struct Lamp {
                std::string field, what;
                std::array<double, 3> lens;
                std::vector<std::array<double, 3>> path;
            };
            std::vector<Lamp> lamps;
            for (size_t ri = 0; ri < s.rooms.size(); ++ri)
                for (size_t ai = 0; ai < s.rooms[ri].actors.size(); ++ai) {
                    const RoomActor& a = s.rooms[ri].actors[ai];
                    if (a.actor == "searchlight" && !a.puzzle.path.empty())
                        lamps.push_back({"rooms/" + std::to_string(ri) + "/actors/" + std::to_string(ai), "searchlight " + a.id, {a.position.x, a.position.y, a.position.z}, a.puzzle.path});
                }
            for (const auto& av : manifest.get("actors").array) {  // a mod lamp's (its lens unturned: the lamp's place plus its "lens")
                const Value& sl = av.get("searchlight");
                if (sl.type != Value::Object || av.get("stage").string() != "stage:" + s.id || sl.get("path").type != Value::Array) continue;
                Lamp l;
                l.field = "actors: " + av.get("id").string();
                l.what = "mod lamp " + av.get("id").string();
                const Value& p = av.get("position");
                const Value& lo = sl.get("lens");
                l.lens = {p.get("x").number + lo.get("x").number, p.get("y").number + lo.get("y").number, p.get("z").number + lo.get("z").number};
                for (const auto& q : sl.get("path").array) l.path.push_back({q.get("x").number, q.get("y").number, q.get("z").number});
                lamps.push_back(l);
            }
            for (const auto& l : lamps) {
                double nearest = -1;
                size_t at_point = 0;
                unsigned cut = 0, tried = 0;
                for (size_t k = 0; k < l.path.size(); ++k) {
                    const auto& p0 = l.path[k];
                    const auto& p1 = l.path[(k + 1) % l.path.size()];
                    for (const auto& q : {p0, std::array<double, 3>{(p0[0] + p1[0]) / 2, (p0[1] + p1[1]) / 2, (p0[2] + p1[2]) / 2}}) {
                        ++tried;
                        const double hit = beam_cut(collisions, l.lens, q);
                        if (hit < 0) continue;
                        ++cut;
                        if (nearest < 0 || hit < nearest) nearest = hit, at_point = k;
                    }
                }
                if (!cut) continue;
                char b[400];
                if (nearest < kBeamLensClear)
                    std::snprintf(b, sizeof b,
                                  "%s: its beam is cut %.1f m from the lens (on %u of %u points of its sweep, first near point %zu): its own ring, parapet or "
                                  "tower is in the way, so the spot never reaches the ground there. Stand the lamp clear above its walls, as the fortress's "
                                  "lights stand on their towers",
                                  l.what.c_str(), nearest / 100, cut, tried, at_point + 1);
                else
                    std::snprintf(b, sizeof b, "%s: its beam is cut %.1f m from the lens on %u of %u points of its sweep (first near point %zu): the spot doesn't reach the path there",
                                  l.what.c_str(), nearest / 100, cut, tried, at_point + 1);
                out.push_back({"warning", s.id, l.field, b});
            }
        }
        // the doors' passages: a wall of either room's collision in the path the door's scene walks Link along
        for (size_t di = 0; di < s.doors.size(); ++di) {
            const Door& d = s.doors[di];
            if (d.lock == "sealed") continue;  // never opens (the builder walls it off)
            for (const unsigned room : {d.a, d.b}) {
                const auto it = collisions.find(room);
                if (it == collisions.end()) continue;
                const auto blocks = door_passage_blocks(it->second, d.position, d.angle);
                if (blocks.empty()) continue;
                char at[64];
                std::snprintf(at, sizeof at, "(%.0f, %.0f, %.0f)", blocks[0][0], blocks[0][1], blocks[0][2]);
                char span[96];
                std::snprintf(span, sizeof span, "%.1f m to either side of its centre line and %.0f m", kPassageSide / 100, kPassageAlong / 100);
                out.push_back({"warning", s.id, "doors/" + std::to_string(di),
                               "the door between rooms " + std::to_string(d.a) + " and " + std::to_string(d.b) + " has collision of room " + std::to_string(s.rooms[room].room) +
                                   "'s ground in its passage (" + std::to_string(blocks.size()) + " wall face" + (blocks.size() == 1 ? "" : "s") + ", near " + at +
                                   "): the door's scene walks Link straight through and waits until he is past, so a post, rail or wall there stops him and "
                                   "the scene never ends (a softlock). Keep the doorway clear " + span + " in front of and behind the door"});
                if (d.a == d.b) break;
            }
        }
        memory_problems(s, estimate, out);
        actor_room_problems(manifest, s, out);
    }
    return out;
}

}  // namespace mod_stages
