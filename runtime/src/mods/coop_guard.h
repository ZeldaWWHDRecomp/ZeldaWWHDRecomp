// SPDX-License-Identifier: MPL-2.0
// Adapted from AsadSi's Co-op 1.0 (MPL-2.0): coop_guard.h.
//
// Online co-op: the limits on what another player's messages may make this game keep, do or pass to the game, without
// the game, so they are tested (runtime/tools/coop_guard_test.cpp) and fuzzed (coop_fuzz_test.cpp).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace mods::coop::guard {

// Messages kept until a step takes them (world messages, particles and sounds, those held until the stage is settled),
// at most so many from each player: the rest dropped. (The world is kept while the game is at the title or loading.)
constexpr size_t kWorldPerPlayer = 128, kHeldMost = 512, kFxPerPlayer = 8, kFxRecords = 32;
// a particle or sound message's records (rec bytes each) taken: at most kFxRecords, as the sender sends at most
inline size_t records_kept(size_t n, size_t rec) { return rec ? (n / rec < kFxRecords ? n / rec : kFxRecords) * rec : 0; }

// a sound another player's Link made: a sound effect's id (the upper bits of JAIBasic::startSoundBasic's id pick a
// sequence or a stream instead), its floats (pitch, volume...) finite, its place near its player
inline bool sound_ok(uint32_t id, const float f[4], const float off[3]) {
    if (id >= 0x8000) return false;
    for (int k = 0; k < 4; k++) if (!(f[k] >= -1e6f && f[k] <= 1e6f)) return false;  // (NaN too)
    for (int k = 0; k < 3; k++) if (!(off[k] > -10000.f && off[k] < 10000.f)) return false;
    return true;
}
// JAIZelBasic::seStart's integer arguments as the game's own calls give them: info, reverb, flag
inline void sound_args(uint32_t& info, uint32_t& reverb, uint32_t& flag) {
    info = std::min<uint32_t>(info, 0x7FFF), reverb = std::min<uint32_t>(reverb, 127), flag = flag == 1;
}

// the differed-list flags the game makes Link's and his boat's models with (mDoExt_J3DModel__create); what another
// game names for a held model is one of these, or the game's commonest
inline uint32_t model_diff(uint32_t diff) {
    for (const uint32_t d : {0x11000002u, 0x11001222u, 0x11000022u, 0x11020203u, 0x11020222u, 0x11200202u, 0x11612832u,
                             0x13000022u, 0x13000222u, 0x13000223u, 0x37220202u, 0x37221222u})
        if (diff == d) return diff;
    return 0x37221222u;
}

// A token bucket: at most `rate` a second on average, `burst` at once (messages that make actors or hurt)
struct Bucket {
    float tokens = -1;  // (-1: full at the first take)
    uint32_t at = 0;
    bool take(uint32_t now, float rate, float burst) {
        if (tokens < 0) tokens = burst;
        else tokens = std::min(burst, tokens + (float)(uint32_t)(now - at) * rate / 1000.f);
        at = now;
        if (tokens < 1) return false;
        tokens -= 1;
        return true;
    }
};

// friendly fire: the furthest a player's sword, arrow or bomb reaches another from where that player stands, and how
// often one player's blows count
constexpr float kBlowReach = 8000, kBlowRate = 3, kBlowBurst = 4;
// the boat shots and bombs gone off (each a real actor in every game) of one player
constexpr float kActorRate = 4, kActorBurst = 8;

// the messages only the host sends (its world at a join, its killed monsters, its cutscenes, its answer at a door):
// taken by a guest, from number 0 (the host, or through a server the party's leader) alone
inline bool from_host(int from, bool guest) { return guest && from == 0; }
// what is still queued from player `id` (entries with a `from`): gone with that player, as its number is another's next
template <class Q> void forget_from(Q& q, int id) {
    q.erase(std::remove_if(q.begin(), q.end(), [id](const auto& e) { return e.from == id; }), q.end());
}

// "Stay together": a game playing in a host's world (its world loaded: `arrived`) that no longer has that host goes back
// to the title, whoever leads now (the world is the lost host's, never passed on by the next leader). `world_of` is the
// leader's id when the world came (net::leader_id), `leader` the one now: 0 in no party
enum class WorldLoss { kNone, kHostLeft, kLeftParty };
inline WorldLoss world_loss(bool arrived, uint32_t world_of, uint32_t leader) {
    if (!arrived || leader == world_of) return WorldLoss::kNone;
    return leader ? WorldLoss::kHostLeft : WorldLoss::kLeftParty;
}

// players push each other by putting their own Link elsewhere, which the game's collision does not see: only onto a
// floor as high as the one under him (never over a hole or off a ledge; walls: a line check). `here` and `there` are the
// floors under his place and the other one, false when none is found
constexpr float kPushApart = 70, kPushDrop = 50;
inline bool push_floor_ok(bool here, float floor_here, bool there, float floor_there) {
    return here && there && floor_there >= floor_here - kPushDrop;
}
// where this game's Link (at `me`) is put to stand apart from another's (at `other`): false when apart already. On the
// very same spot (brought there by the host's world) each player goes its own way, by its number
inline bool push_to(const float me[3], const float other[3], int my_id, float out[3]) {
    float dx = me[0] - other[0], dz = me[2] - other[2], d = std::hypot(dx, dz);
    if (!(d < kPushApart) || !(std::fabs(me[1] - other[1]) < 80)) return false;
    if (d < 1) dx = std::sin(my_id * 2.4f), dz = std::cos(my_id * 2.4f), d = 1;  // (about 137 degrees apart)
    out[0] = other[0] + dx / d * kPushApart, out[1] = me[1], out[2] = other[2] + dz / d * kPushApart;
    return true;
}

// the sword trail's most drawn segments (copySwBlur 02407310 stops at 58; the draw reads one point past the count,
// and its arrays hold 60)
constexpr int kTrailMax = 58;

inline bool room_ok(int room) { return room >= 0 && room < 64; }
inline bool place_ok(const float p[3]) {
    for (int i = 0; i < 3; i++) if (!(std::fabs(p[i]) <= 1e6f)) return false;  // (NaN too)
    return true;
}

}  // namespace mods::coop::guard
