// SPDX-License-Identifier: MPL-2.0
// From Galvakron/ZeldaWWHDRecompMP 8a4400d (MPL-2.0), co-op work by AsadSi and Galvakron; adapted to this port.
//
// Online co-op: a pose's bytes, packed and unpacked (coop_pose.h). unpack() reads another player's data: everything it
// accepts is checked (tested: runtime/tools/coop_guard_test.cpp, fuzzed: coop_fuzz_test.cpp).
#include "coop_pose_wire.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "coop_emotes.h"
#include "coop_guard.h"
#include "mods.h"

namespace interp {
bool mtx_to_quat(const float* m, float* s, float* q);
}

namespace mods::coop {

constexpr uint32_t kTrailPts = 2 * 60 * 3;  // Link's sword trail; its points mTopPos, mBottomPos
// a pose's most models (Link's, at most 64, and what he holds) and a model's most joints (coop_pose.cpp's kMaxJoints)
constexpr int kMaxPoseModels = 96, kMaxPoseJoints = 128;

// Compact joints (GAPS C10, the pose's flags bit 7): a model's joints in 8 bytes each instead of 15: the rotation as
// the smallest three of its quaternion (2 bits which is left out, 3 x 10 bits of the others, sign made positive for
// the one left out) and the translation relative to Link as 3 x 10 bits at half a unit (within 256 of him); a
// model's scales only when not all 1, its shown materials only when not all. A model with a joint further away (an
// arrow flown off) keeps the full form. A model's mode byte: bit 0 all shown, bit 1 compact, bit 2 every scale 1.
constexpr uint8_t kCompact = 0x80;
uint32_t q_pack(const int16_t q[4]) {
    float f[4];
    for (int e = 0; e < 4; e++) f[e] = q[e] / 32767.f;
    int big = 0;
    for (int e = 1; e < 4; e++) if (std::fabs(f[e]) > std::fabs(f[big])) big = e;
    const float sign = f[big] < 0 ? -1.f : 1.f;
    uint32_t out = (uint32_t)big << 30;
    for (int e = 0, k = 0; e < 4; e++) {
        if (e == big) continue;
        const float v = std::clamp(f[e] * sign * (float)M_SQRT2, -1.f, 1.f);  // (the others lie within +-1/sqrt 2)
        out |= (uint32_t)std::lround((v + 1) * 511.5f) << (20 - 10 * k++);
    }
    return out;
}
void q_unpack(uint32_t w, int16_t q[4]) {
    const int big = (int)(w >> 30);
    float f[4], sum = 0;
    for (int e = 0, k = 0; e < 4; e++) {
        if (e == big) continue;
        f[e] = ((float)((w >> (20 - 10 * k++)) & 1023) / 511.5f - 1) / (float)M_SQRT2;
        sum += f[e] * f[e];
    }
    f[big] = std::sqrt(std::max(0.f, 1 - sum));
    for (int e = 0; e < 4; e++) q[e] = (int16_t)std::lround(std::clamp(f[e], -1.f, 1.f) * 32767);
}
// a translation (x8 units) as 3 x 10 bits at half a unit; false when it is not within 255.5 units
bool t_pack(const int16_t t[3], uint32_t& out) {
    out = 0;
    for (int e = 0; e < 3; e++) {
        const long v = std::lround(t[e] / 4.0) + 512;  // (x8 -> x2)
        if (v < 0 || v > 1023) return false;
        out |= (uint32_t)v << (20 - 10 * e);
    }
    return true;
}
void t_unpack(uint32_t w, int16_t t[3]) {
    for (int e = 0; e < 3; e++) t[e] = (int16_t)((((int)(w >> (20 - 10 * e)) & 1023) - 512) * 4);
}

// Local joints (mode bit 3): each joint of one of Link's models as its rotation under its parent (the model's
// skeleton, FSKL: the same game data on every game) in 32 bits, and a translation only where it is not the
// skeleton's own (the root's, relative to Link; one an animation moves), in 32 bits. Both games build the joints the
// same way from those numbers, the sender from what it sent (so no error adds up down the chain), into the pose's
// joints as before (relative to Link). For a model of a unit scale whose skeleton has its joints' count.
void jmtx(const Joint& j, float m[12]) {
    float w = j.q[0] / 32767.f, x = j.q[1] / 32767.f, y = j.q[2] / 32767.f, z = j.q[3] / 32767.f;
    const float n = 1 / std::sqrt(std::max(1e-9f, w * w + x * x + y * y + z * z));
    w *= n, x *= n, y *= n, z *= n;
    const float r[12] = {1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y), j.t[0] / 8.f,
                         2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x), j.t[1] / 8.f,
                         2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y), j.t[2] / 8.f};
    memcpy(m, r, sizeof r);
}
Joint jof(const float m[12]) {
    Joint j{};
    float sc[3], q[4] = {1, 0, 0, 0};
    interp::mtx_to_quat(m, sc, q);
    for (int e = 0; e < 4; e++) j.q[e] = (int16_t)std::lround(std::clamp(q[e], -1.f, 1.f) * 32767);
    for (int e = 0; e < 3; e++) j.t[e] = (int16_t)std::clamp<long>(std::lround(m[4 * e + 3] * 8), -32768, 32767);
    j.s = 64;
    return j;
}
void inv_rigid(const float a[12], float o[12]) {  // [R | t]^-1 = [R^T | -R^T t]
    rot_t(a, o);
    for (int i = 0; i < 3; i++) o[4 * i + 3] = -(o[4 * i] * a[3] + o[4 * i + 1] * a[7] + o[4 * i + 2] * a[11]);
}
// one joint's local transform as sent: its rotation (32 bits) and, if it has one, translation (32 bits); out: the
// matrix both games use
void local_of(uint32_t rot, const uint32_t* t, const Bone& b, float out[12]) {
    Joint j{};
    q_unpack(rot, j.q);
    if (t) t_unpack(*t, j.t);
    jmtx(j, out);
    if (!t) out[3] = b.local[3], out[7] = b.local[7], out[11] = b.local[11];
}
// The smaller local form (mode bit 4, GAPS C10 step 3): a rotation only where it is not the skeleton's own (within
// rest_deg(), 0.3 degrees: 197 bytes on average, 0.30 degrees off at worst, 238 bytes before; a second mask); a joint without one takes the skeleton's. (24-bit rotations were tried:
// 1.7 degrees off at worst, and larger poses, as fewer joints then stay at rest.)
float rest_deg() {
    static const float d = getenv("WWHD_COOP_REST_DEG") ? (float)atof(getenv("WWHD_COOP_REST_DEG")) : 0.3f;  // (tests)
    return d;
}
// as local_of, the rotation possibly none (the skeleton's own)
void local_of2(const uint32_t* rot, const uint32_t* t, const Bone& b, float out[12]) {
    if (rot) {
        Joint j{};
        q_unpack(*rot, j.q);
        jmtx(j, out);
    } else {
        for (int r = 0; r < 3; r++) for (int col = 0; col < 3; col++) out[4 * r + col] = b.local[4 * r + col];
    }
    if (t) {
        int16_t tt[3];
        t_unpack(*t, tt);
        out[3] = tt[0] / 8.f, out[7] = tt[1] / 8.f, out[11] = tt[2] / 8.f;
    } else out[3] = b.local[3], out[7] = b.local[7], out[11] = b.local[11];
}
double q_angle_deg(const int16_t a[4], const float m[12]) {  // between a rotation and a matrix's
    float sc[3], q[4] = {1, 0, 0, 0};
    interp::mtx_to_quat(m, sc, q);
    double dot = 0, na = 0;
    for (int e = 0; e < 4; e++) dot += a[e] / 32767.0 * q[e], na += (a[e] / 32767.0) * (a[e] / 32767.0);
    return 2 * std::acos(std::min(1.0, std::fabs(dot) / std::sqrt(std::max(1e-12, na)))) * 180 / M_PI;
}

void pack(const Pose& p, std::string& out) {
    static const bool full = getenv("WWHD_COOP_FULL_POSES") != nullptr;  // (test aid: the fork's form, to compare)
    auto put_bytes = [&](const void* v, size_t n) { out.append((const char*)v, n); };
    const size_t start = out.size();
    uint32_t size = 0;
    put_bytes(&size, 4);  // filled in below
    const uint8_t flags = (uint8_t)((p.flags & ~kCompact) | (full ? 0 : kCompact));
    put_bytes(p.stage, 8), put_bytes(&p.room, 1), put_bytes(&flags, 1), put_bytes(p.pos, 12), put_bytes(&p.yaw, 2);
    put_bytes(&p.proc, 2), put_bytes(&p.equip, 2);
    const uint8_t nm = (uint8_t)p.models.size();
    put_bytes(&nm, 1);
    for (const Model& m : p.models) {
        const uint8_t nj = (uint8_t)m.j.size();
        if (full) {
            put_bytes(&m.k, 1), put_bytes(&m.shown, 4), put_bytes(&nj, 1);
            if (m.k == kHeld) put_bytes(&m.file, 2), put_bytes(&m.diff, 4), put_bytes(&m.brk, 4);
            for (const Joint& j : m.j) put_bytes(j.q, 8), put_bytes(j.t, 6), put_bytes(&j.s, 1);
            continue;
        }
        std::vector<uint32_t> ts(m.j.size());
        bool compact = true, unit = true;
        for (size_t i = 0; i < m.j.size(); i++) compact &= t_pack(m.j[i].t, ts[i]), unit &= m.j[i].s == 64;
        if (const std::vector<Bone>* sk = unit && m.k != kHeld && !getenv("WWHD_COOP_NO_LOCAL") ? skel_for(m.k, m.j.size()) : nullptr) {
            // local: each joint under the parent as rebuilt (the receiver's), its translation only if not the skeleton's
            std::vector<std::array<float, 12>> built(m.j.size());
            std::vector<uint32_t> rots, trs;
            std::vector<uint8_t> mask((m.j.size() + 7) / 8, 0), rmask((m.j.size() + 7) / 8, 0);
            bool ok = true;
            for (size_t i = 0; i < m.j.size() && ok; i++) {
                const Bone& b = (*sk)[i];
                float w[12], l[12], ip[12], bl[12];
                jmtx(m.j[i], w);
                if (b.parent >= 0) inv_rigid(built[b.parent].data(), ip), mul(ip, w, l);
                else memcpy(l, w, sizeof l);
                const Joint lj = jof(l);
                for (int e = 0; e < 12; e++) bl[e] = b.local[e];
                const bool turned = b.parent < 0 || q_angle_deg(lj.q, bl) > rest_deg();
                uint32_t rw = 0;
                if (turned) rw = q_pack(lj.q), rmask[i / 8] |= (uint8_t)(1 << (i % 8)), rots.push_back(rw);
                const bool own = b.parent < 0 || std::fabs(l[3] - b.local[3]) > 0.3f || std::fabs(l[7] - b.local[7]) > 0.3f ||
                                 std::fabs(l[11] - b.local[11]) > 0.3f;
                uint32_t tw = 0;
                if (own) ok = t_pack(lj.t, tw), mask[i / 8] |= (uint8_t)(1 << (i % 8)), trs.push_back(tw);
                float lq[12];
                local_of2(turned ? &rw : nullptr, own ? &tw : nullptr, b, lq);
                if (b.parent >= 0) mul(built[b.parent].data(), lq, built[i].data());
                else memcpy(built[i].data(), lq, sizeof lq);
            }
            if (ok) {
                const uint8_t mode = (uint8_t)((m.shown == ~0u ? 1 : 0) | 8 | 0x10);
                put_bytes(&m.k, 1), put_bytes(&mode, 1);
                if (!(mode & 1)) put_bytes(&m.shown, 4);
                put_bytes(&nj, 1), put_bytes(mask.data(), mask.size()), put_bytes(rmask.data(), rmask.size());
                put_bytes(rots.data(), 4 * rots.size());
                put_bytes(trs.data(), 4 * trs.size());
                continue;
            }
        }
        const uint8_t mode = (uint8_t)((m.shown == ~0u ? 1 : 0) | (compact ? 2 : 0) | (unit ? 4 : 0));
        put_bytes(&m.k, 1), put_bytes(&mode, 1);
        if (!(mode & 1)) put_bytes(&m.shown, 4);
        put_bytes(&nj, 1);
        if (m.k == kHeld) put_bytes(&m.file, 2), put_bytes(&m.diff, 4), put_bytes(&m.brk, 4);
        for (size_t i = 0; i < m.j.size(); i++) {
            const Joint& j = m.j[i];
            if (compact) {
                const uint32_t q = q_pack(j.q);
                put_bytes(&q, 4), put_bytes(&ts[i], 4);
            } else {
                put_bytes(j.q, 8), put_bytes(j.t, 6);
            }
            if (!unit) put_bytes(&j.s, 1);
        }
    }
    // A pose fits the server's limit (kPoseBudget, online/proto kMaxPoseBlob): one over it is not sent at all (the
    // player stands still on the others' screens), and the sword trail (720 bytes) or the grappling hook's rope (up to
    // 1200) can take it over, on top of the models. What does not fit is left out of this pose: the trail first, then
    // every other rope point (its ends kept) until the rest fits.
    const size_t nr_all = p.rope_pts.size() / 3;
    const size_t tail = 2 + (p.chain ? 10 : 0) + 1 + ((p.flags & kSailing) ? 14 + 17 : 0) + ((p.flags & kOnFriend) ? 1 : 0) + 1 + (p.emote ? 3 : 0);
    const size_t used = out.size() - start, trail_bytes = p.trail > 0 ? 12 + 2 * p.trail_pts.size() : 0;
    const auto rope_bytes = [](size_t n) { return n ? 4 + 6 * n : 0; };
    const bool trail = p.trail > 0 && used + 4 + trail_bytes + tail + rope_bytes(nr_all) <= kPoseBudget;
    size_t step = 1;
    while (nr_all > 2 && used + 4 + (trail ? trail_bytes : 0) + tail + rope_bytes((nr_all - 1 + step - 1) / step + 1) > kPoseBudget) step++;
    const int32_t trail_n = trail ? p.trail : 0;
    put_bytes(&trail_n, 4);
    if (trail) {
        put_bytes(&p.trail_idx, 4), put_bytes(&p.trail_color, 4), put_bytes(&p.trail_top, 4);
        put_bytes(p.trail_pts.data(), 2 * p.trail_pts.size());
    }
    put_bytes(&p.chain, 2);
    if (p.chain) put_bytes(p.chain_root, 6), put_bytes(p.chain_angle, 4);
    std::vector<size_t> keep;  // (the rope's points sent: every step-th, and its last)
    for (size_t i = 0; i < nr_all; i += step) keep.push_back(i);
    if (nr_all && keep.back() != nr_all - 1) keep.push_back(nr_all - 1);
    const uint8_t nr = (uint8_t)keep.size();
    put_bytes(&nr, 1);
    if (nr) {
        put_bytes(&p.rope_width, 4);
        for (size_t i : keep) put_bytes(&p.rope_pts[3 * i], 6);
    }
    if ((p.trail > 0 && !trail) || step > 1)
        if (static uint32_t n = 0; n++ % 300 == 0)
            trace("coop: a pose over %zu bytes: %s%s (%u so far)", kPoseBudget, p.trail > 0 && !trail ? "its sword trail left out" : "",
                  step > 1 ? ", its rope thinned" : "", n);
    if (p.flags & kSailing) {
        put_bytes(p.boat, 12), put_bytes(&p.boat_yaw, 2);  // (C16: his boat, for a friend's deck)
        const Pose::Sail& sl = p.sail;  // (his sail, 17 bytes)
        put_bytes(sl.rel, 6), put_bytes(sl.angle, 6), put_bytes(&sl.scale_y, 1), put_bytes(&sl.furl, 1), put_bytes(&sl.sail_angle, 2), put_bytes(&sl.on, 1);
    }
    if (p.flags & kOnFriend) put_bytes(&p.deck_of, 1);
    put_bytes(&p.emote, 1);  // (C22: his emote, its time in 60ths of a second and its weight)
    if (p.emote) {
        const uint16_t t = (uint16_t)std::clamp<long>(std::lround(p.emote_s * 60), 0, 0xFFFF);
        put_bytes(&t, 2), put_bytes(&p.emote_w, 1);
    }
    size = (uint32_t)(out.size() - start);
    memcpy(&out[start], &size, 4);
    // test aid WWHD_COOP_POSE_CHECK=1: each compact pose read back and compared with what was packed (largest joint
    // rotation error in degrees, largest translation error in units, the sizes), traced every 300 poses
    if (static const bool check = getenv("WWHD_COOP_POSE_CHECK") != nullptr; check && !full) {
        static double worst_deg = 0, worst_t = 0, sum_size = 0;
        static uint32_t n = 0;
        Pose back;
        if (unpack((const uint8_t*)out.data() + start, size, back)) {
            for (size_t mi = 0; mi < p.models.size() && mi < back.models.size(); mi++)
                for (size_t ji = 0; ji < p.models[mi].j.size() && ji < back.models[mi].j.size(); ji++) {
                    const Joint &a = p.models[mi].j[ji], &b = back.models[mi].j[ji];
                    double dot = 0, na = 0, nb = 0;
                    for (int e = 0; e < 4; e++) dot += (double)a.q[e] * b.q[e], na += (double)a.q[e] * a.q[e], nb += (double)b.q[e] * b.q[e];
                    if (na > 0 && nb > 0) worst_deg = std::max(worst_deg, 2 * std::acos(std::min(1.0, std::fabs(dot) / std::sqrt(na * nb))) * 180 / M_PI);
                    for (int e = 0; e < 3; e++) worst_t = std::max(worst_t, std::fabs(a.t[e] - b.t[e]) / 8.0);
                }
        } else worst_deg = 999;
        sum_size += size;
        if (++n % 300 == 0) {
            trace("coop: pose check: %u poses, %.0f bytes on average (this one %u), worst joint error %.2f degrees, %.2f units", n,
                  sum_size / n, size, worst_deg, worst_t);
            worst_deg = worst_t = 0;
        }
    }
}

bool unpack(const uint8_t* d, size_t n, Pose& p, size_t* used) {
    size_t o = 0;
    auto get = [&](void* v, size_t k) {
        if (o + k > n) return false;
        memcpy(v, d + o, k), o += k;
        return true;
    };
    uint32_t size = 0;
    if (!get(&size, 4) || size > n || size < 35) return false;
    n = size;
    uint8_t nm = 0;
    if (!get(p.stage, 8) || !get(&p.room, 1) || !get(&p.flags, 1) || !get(p.pos, 12) || !get(&p.yaw, 2) ||
        !get(&p.proc, 2) || !get(&p.equip, 2) || !get(&nm, 1))
        return false;
    const bool compact_form = p.flags & kCompact;
    p.flags &= ~kCompact;
    if (nm > kMaxPoseModels) return false;
    p.models.resize(nm);
    for (Model& m : p.models) {
        uint8_t nj = 0, mode = 0;
        if (!get(&m.k, 1)) return false;
        if (compact_form && !get(&mode, 1)) return false;
        if (compact_form && (mode & 1)) m.shown = ~0u;
        else if (!get(&m.shown, 4)) return false;
        if (!get(&nj, 1) || nj > kMaxPoseJoints) return false;
        if (m.k == kHeld && (!get(&m.file, 2) || !get(&m.diff, 4) || !get(&m.brk, 4))) return false;
        m.j.resize(nj);
        if (compact_form && (mode & 8)) {  // local joints: rebuilt as the sender did
            const std::vector<Bone>* sk = skel_for(m.k, nj);
            std::vector<uint8_t> mask((nj + 7) / 8), rmask((nj + 7) / 8, 0xFF);
            if (!sk || !get(mask.data(), mask.size())) return false;
            const bool masked = mode & 0x10;
            if (masked && !get(rmask.data(), rmask.size())) return false;
            std::vector<uint32_t> rots(nj, 0);
            for (size_t i = 0; i < nj; i++)
                if (rmask[i / 8] >> (i % 8) & 1)
                    if (!get(&rots[i], 4)) return false;
            std::vector<std::array<float, 12>> built(nj);
            for (size_t i = 0; i < nj; i++) {
                const Bone& b = (*sk)[i];
                uint32_t tw = 0;
                const bool own = mask[i / 8] >> (i % 8) & 1, turned = rmask[i / 8] >> (i % 8) & 1;
                if (own && !get(&tw, 4)) return false;
                float lq[12];
                if (masked) local_of2(turned ? &rots[i] : nullptr, own ? &tw : nullptr, b, lq);
                else local_of(rots[i], own ? &tw : nullptr, b, lq);
                if (b.parent >= 0) mul(built[b.parent].data(), lq, built[i].data());
                else memcpy(built[i].data(), lq, sizeof lq);
                m.j[i] = jof(built[i].data());
            }
            continue;
        }
        for (Joint& j : m.j) {
            if (!compact_form) {
                if (!get(j.q, 8) || !get(j.t, 6) || !get(&j.s, 1)) return false;
                continue;
            }
            if (mode & 2) {
                uint32_t q, t;
                if (!get(&q, 4) || !get(&t, 4)) return false;
                q_unpack(q, j.q), t_unpack(t, j.t);
            } else if (!get(j.q, 8) || !get(j.t, 6)) return false;
            j.s = 64;
            if (!(mode & 4) && !get(&j.s, 1)) return false;
        }
    }
    if (!get(&p.trail, 4) || p.trail < 0 || p.trail > guard::kTrailMax) return false;
    if (p.trail > 0) {
        p.trail_pts.resize(kTrailPts);
        if (!get(&p.trail_idx, 4) || !get(&p.trail_color, 4) || !get(&p.trail_top, 4) || !get(p.trail_pts.data(), 2 * kTrailPts)) return false;
    }
    uint8_t nr = 0;
    if (!get(&p.chain, 2) || (p.chain && (!get(p.chain_root, 6) || !get(p.chain_angle, 4))) || !get(&nr, 1)) return false;
    p.rope_pts.resize(3 * nr);
    if (nr && (!get(&p.rope_width, 4) || !get(p.rope_pts.data(), 6 * nr))) return false;
    if ((p.flags & kSailing) && (!get(p.boat, 12) || !get(&p.boat_yaw, 2) || !get(p.sail.rel, 6) || !get(p.sail.angle, 6) ||
                                 !get(&p.sail.scale_y, 1) || !get(&p.sail.furl, 1) || !get(&p.sail.sail_angle, 2) || !get(&p.sail.on, 1)))
        return false;
    if ((p.flags & kOnFriend) && !get(&p.deck_of, 1)) return false;
    if (!get(&p.emote, 1)) return false;
    if (p.emote) {
        uint16_t t = 0;
        if (!get(&t, 2) || !get(&p.emote_w, 1)) return false;
        p.emote_s = t / 60.f;
        if (!emotes::find(p.emote)) p.emote = 0, p.emote_w = 0, p.emote_s = 0;  // (one this game doesn't have: none)
    }
    if (used) *used = size;
    if (o != size) return false;
    // (another game's data, written into this game's objects as it is drawn: what the game itself could not have made
    // is refused: a place off any stage, numbers that are no numbers, a trail index, chain or rope past their arrays)
    auto finite = [](float v, float most) { return std::isfinite(v) && std::fabs(v) <= most; };
    for (float v : p.pos) if (!finite(v, 1e6f)) return false;
    for (float v : p.boat) if (!finite(v, 1e6f)) return false;
    if ((p.flags & kOnFriend) && (p.deck_of >= 16 || !finite(p.pos[0], 1000) || !finite(p.pos[1], 1000) || !finite(p.pos[2], 1000)))
        return false;  // (a friend's deck: a party member's (up to 16, deck::kDecks), a few steps across)
    if (p.trail > 0 && (p.trail_idx < 0 || p.trail_idx >= 60 || !finite(p.trail_top, 1e4f))) return false;
    if (p.chain > 300 || p.rope_pts.size() > 3 * 200 || (nr && !finite(p.rope_width, 1e3f))) return false;
    for (const Model& m : p.models) if (m.k == kHeld && !finite(m.brk, 1e5f)) return false;
    // one of each model, one of each held file (as a game sends them: a repeat would be posed and entered twice)
    for (size_t a = 0; a < p.models.size(); a++)
        for (size_t b = a + 1; b < p.models.size(); b++)
            if (p.models[a].k == p.models[b].k && (p.models[a].k != kHeld || p.models[a].file == p.models[b].file)) return false;
    return true;
}

}  // namespace mods::coop
