// SPDX-License-Identifier: MPL-2.0
// Adapted from AsadSi's Co-op 1.0 (MPL-2.0): coop_guard_test.cpp.
//
// Online co-op: what another player's data may not do (coop_guard.h, coop_bounds.h, coop_join_check.h, the pose's
// decoder and the save merge).
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "coop_decoder_stubs.h"
#include "mods/coop_access.h"
#include "mods/coop_bounds.h"
#include "mods/coop_guard.h"
#include "mods/coop_join_check.h"
#include "mods/coop_layout.h"
#include "mods/coop_voice_codec.h"

using namespace mods::coop;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); fails++; } } while (0)

static Pose sample_pose() {
    Pose p;
    memcpy(p.stage, "sea", 4);
    p.models.resize(3);
    for (Model& m : p.models) m.j.resize(10, Joint{{32767, 0, 0, 0}, {0, 0, 0}, 64});
    p.models[1].k = 1;
    p.models[2].k = kHeld, p.models[2].file = 7;
    return p;
}
static bool round_trip(const Pose& p) {
    std::string b;
    pack(p, b);
    Pose back;
    return unpack((const uint8_t*)b.data(), b.size(), back);
}

int main() {
    // poses
    CHECK(round_trip(sample_pose()));
    Pose p = sample_pose();
    p.models[1].k = 0;
    CHECK(!round_trip(p));  // one of Link's models twice
    p = sample_pose();
    p.models.push_back(p.models[2]);
    CHECK(!round_trip(p));  // one held file twice
    p.models.back().file = 8;
    CHECK(round_trip(p));   // two held files
    p = sample_pose();
    p.pos[1] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!round_trip(p));

    // the sword's trail: at most what the game makes (its arrays hold 60 points)
    p = sample_pose();
    p.trail_pts.assign(360, 1);
    p.trail = guard::kTrailMax;
    CHECK(round_trip(p));
    for (const int bad : {guard::kTrailMax + 1, 60, 1000, 0x7FFFFFFF}) {
        p.trail = bad;
        CHECK(!round_trip(p));
    }
    {  // (a negative count, which pack() never writes: put into the bytes of a pose without a trail)
        Pose q = sample_pose();
        q.models.clear();
        std::string b;
        pack(q, b);
        const int32_t minus = -1;
        memcpy(&b[33], &minus, 4);  // (after the size, stage, room, flags, place, yaw, proc, equip and model count)
        Pose back;
        CHECK(!unpack((const uint8_t*)b.data(), b.size(), back));
    }

    // the host's messages: a guest takes them from number 0 alone
    CHECK(guard::from_host(0, true));
    CHECK(!guard::from_host(1, true) && !guard::from_host(-1, true) && !guard::from_host(0, false));

    // "Stay together": every guest whose world's host is gone goes back, the one now leading too
    using guard::WorldLoss;
    CHECK(guard::world_loss(true, 5, 5) == WorldLoss::kNone);      // the same host still leads
    CHECK(guard::world_loss(true, 5, 7) == WorldLoss::kHostLeft);  // another leads (or this game itself)
    CHECK(guard::world_loss(true, 5, 0) == WorldLoss::kLeftParty); // out of the party
    CHECK(guard::world_loss(false, 5, 7) == WorldLoss::kNone);     // in no host's world: nothing to leave

    // players push each other only onto a floor no lower than theirs
    CHECK(guard::push_floor_ok(true, 150, true, 150) && guard::push_floor_ok(true, 150, true, 400));
    CHECK(guard::push_floor_ok(true, 150, true, 110));
    CHECK(!guard::push_floor_ok(true, 150, false, 0) && !guard::push_floor_ok(true, 150, true, -5000));
    CHECK(!guard::push_floor_ok(false, 0, true, 150));
    {
        const float other[3] = {-880, 150, 8980}, near[3] = {-870, 150, 8980}, far[3] = {-800, 150, 8980}, above[3] = {-880, 300, 8980};
        float out[3], out2[3];
        CHECK(guard::push_to(near, other, 1, out) && std::fabs(out[0] + 810) < 0.1f && std::fabs(out[2] - 8980) < 0.1f);
        CHECK(!guard::push_to(far, other, 1, out) && !guard::push_to(above, other, 1, out));
        // two on the very same spot: apart, and not the same way
        CHECK(guard::push_to(other, other, 1, out) && guard::push_to(other, other, 2, out2));
        CHECK(std::fabs(std::hypot(out[0] - other[0], out[2] - other[2]) - 70) < 0.1f);
        CHECK(std::hypot(out[0] - out2[0], out[2] - out2[2]) > 70);
    }

    // a player gone: what was queued from it goes, the others' stays
    struct Queued { int from, what; };
    std::vector<Queued> q = {{1, 0}, {2, 1}, {1, 2}, {0, 3}};
    guard::forget_from(q, 1);
    CHECK(q.size() == 2 && q[0].from == 2 && q[0].what == 1 && q[1].from == 0 && q[1].what == 3);

    // sounds
    const float f[4] = {1, 1, 0.5f, 0}, off[3] = {1, 2, 3};
    CHECK(guard::sound_ok(0x1803, f, off));
    CHECK(!guard::sound_ok(0x80000001u, f, off));  // a sequence
    CHECK(!guard::sound_ok(0xC0000001u, f, off));  // a stream
    CHECK(!guard::sound_ok(0x12345, f, off));
    float bad[4] = {1, std::numeric_limits<float>::infinity(), 0, 0};
    CHECK(!guard::sound_ok(0x1803, bad, off));
    const float far_off[3] = {1e9f, 0, 0};
    CHECK(!guard::sound_ok(0x1803, f, far_off));
    uint32_t info = 0xFFFFFFFF, reverb = 0x10000, flag = 7;
    guard::sound_args(info, reverb, flag);
    CHECK(info == 0x7FFF && reverb == 127 && flag == 0);
    CHECK(guard::model_diff(0x13000222) == 0x13000222 && guard::model_diff(0xFFFFFFFF) == 0x37221222);
    CHECK(guard::records_kept(5000 * 14, 14) == guard::kFxRecords * 14);

    // save values
    const uint8_t big[2] = {0xFF, 0x00}, hearts[2] = {0x00, 0x50};
    CHECK(!bounds::count_ok(0x000, 2, big) && bounds::count_ok(0x000, 2, hearts));
    const uint8_t three = 3, two = 2, seventeen = 17, sixteen = 16, hundred = 100;
    CHECK(!bounds::count_ok(0x012, 1, &three) && bounds::count_ok(0x012, 1, &two));
    CHECK(!bounds::count_ok(0x013, 1, &seventeen) && bounds::count_ok(0x013, 1, &sixteen));
    CHECK(!bounds::count_ok(0x06F, 1, &hundred));
    CHECK(!bounds::count_ok(layout::memory(3, layout::sv::kKeyNum), 1, &seventeen));
    CHECK(bounds::item_ok(layout::sv::kItem + 0, 0x20) && !bounds::item_ok(layout::sv::kItem + 0, 0x99));

    // the merge: a value out of range is refused, the rest of the message taken
    std::vector<uint8_t> save(layout::kSaveSize, 0);
    for (int i = 0; i < layout::sv::kItemSlots; i++) save[layout::sv::kItem + i] = 0xFF;
    const std::string m = {0x00, 0x00, 2, (char)0xFF, (char)0xFF,          // max life 65535
                           0x3C, 0x00, 1, (char)0x99,                      // an item the telescope's slot can't hold
                           0x12, 0x00, 1, 2};                              // wallet 2
    CHECK(layout::merge(save.data(), (const uint8_t*)m.data(), m.size()));
    CHECK(save[0] == 0 && save[1] == 0 && save[layout::sv::kItem] == 0xFF && save[0x12] == 2);

    // the host's world at a join
    pstate::State s;
    s.stage = "sea", s.room = 44;
    s.savedata.assign(0xA94, 0);
    for (int i = 0; i < bounds::kInventorySlots; i++) s.savedata[bounds::kInventory + i] = 0xFF;
    for (int i = 0; i < 3; i++) s.savedata[bounds::kSelectEquip + i] = 0xFF;
    pstate::seal_savedata(s.savedata);
    const auto known = [](const std::string& st) { return st == "sea"; };
    std::string why;
    pstate::State t = s;
    CHECK(guard::join_ok(t, known, why));
    t = s, t.stage = "nowhere";
    CHECK(!guard::join_ok(t, known, why));
    t = s, t.room = 64;
    CHECK(!guard::join_ok(t, known, why));
    t = s, t.layer = 16;
    CHECK(!guard::join_ok(t, known, why));
    t = s, t.pos[0] = 1e9f;
    CHECK(!guard::join_ok(t, known, why));
    t = s, t.savedata[1] = 0xFF;
    CHECK(!guard::join_ok(t, known, why));
    t = s, t.savedata[bounds::kInventory] = 0x99;
    CHECK(guard::join_ok(t, known, why) && t.savedata[bounds::kInventory] == 0xFF && pstate::savedata_checksum_ok(t.savedata));
    // a packed save as the game writes it: the card block has no padding, so stage 2's small keys' image offset holds
    // another stage's switches there (all set here: 0xFF, which is no key count)
    {
        std::vector<uint8_t> image(layout::kSaveSize, 0);
        image[layout::memory(3, layout::sv::kKeyNum)] = 2;
        for (int i = 0; i < 16; i++) image[layout::memory(3, layout::sv::kSwitch) + i] = 0xFF;
        // packed as memory_to_card does: the padding left out
        const uint16_t gaps[][2] = {{0x08E, 2}, {0x0C1, 3}, {0x1A9, 3}, {0x37C, 4}, {0x774, 4}};
        std::vector<uint8_t> block;
        uint16_t at = 0;
        for (const auto& g : gaps) block.insert(block.end(), image.begin() + at, image.begin() + g[0]), at = g[0] + g[1];
        CHECK(block.size() == layout::kCardPacked && layout::unpack_card(block.data()) == image);
        CHECK(block[layout::memory(2, layout::sv::kKeyNum)] == 0xFF);
        pstate::State u = s;
        std::copy(block.begin(), block.end(), u.savedata.begin());
        for (int i = 0; i < bounds::kInventorySlots; i++) u.savedata[bounds::kInventory + i] = 0xFF;
        for (int i = 0; i < 3; i++) u.savedata[bounds::kSelectEquip + i] = 0xFF;
        pstate::seal_savedata(u.savedata);
        CHECK(guard::join_ok(u, known, why));
        u.savedata[layout::memory(3, layout::sv::kKeyNum) - 12] = 16;  // (stage 3's keys in the block: 12 bytes lower)
        CHECK(!guard::join_ok(u, known, why));
    }

    // who may join
    auto ip = [](int a, int b, int c, int d) { return (uint32_t)a << 24 | (uint32_t)b << 16 | (uint32_t)c << 8 | (uint32_t)d; };
    for (uint32_t a : {ip(127, 0, 0, 1), ip(10, 1, 2, 3), ip(172, 16, 0, 1), ip(172, 31, 255, 255), ip(192, 168, 1, 2),
                       ip(169, 254, 3, 4), ip(100, 64, 0, 1), ip(100, 127, 255, 255)})
        CHECK(access::local_address(a));
    for (uint32_t a : {ip(8, 8, 8, 8), ip(172, 15, 0, 1), ip(172, 32, 0, 1), ip(192, 169, 0, 1), ip(100, 63, 0, 1),
                       ip(100, 128, 0, 1), ip(11, 0, 0, 1), ip(0, 0, 0, 0), ip(255, 255, 255, 255)})
        CHECK(!access::local_address(a));
    CHECK(access::same_code("ABC234", "ABC234") && !access::same_code("ABC234", "ABC235") && !access::same_code("ABC234", "") &&
          !access::same_code("", "A") && access::same_code("", ""));
    CHECK(access::clean_code("abc-2 34") == "ABC234");
    access::Guesses g;
    for (int i = 0; i < access::Guesses::kTries; i++) {
        CHECK(!g.locked(1, 1000));
        g.wrong(1, 1000);
    }
    CHECK(g.locked(1, 1000) && !g.locked(2, 1000) && !g.locked(1, 1000 + access::Guesses::kLockMs));
    for (uint32_t a = 2; a < 40; a++) g.wrong(a, 2000);
    CHECK(g.locked(999, 2000) && !g.locked(999, 1000 + access::Guesses::kLockMs));
    access::Guesses again;  // (a hello sent again until it is answered: one guess, another code another one)
    for (int i = 0; i < 50; i++) again.wrong(1, 1000, 7);
    CHECK(!again.locked(1, 1000));
    for (int i = 0; i < access::Guesses::kTries - 1; i++) again.wrong(1, 1000, 100 + i);
    CHECK(again.locked(1, 1000));

    // voice frames
    CHECK(voice::packet_ok(voice::kFrameBytes) && voice::packet_ok(6 * voice::kFrameBytes));
    CHECK(!voice::packet_ok(0) && !voice::packet_ok(voice::kFrameBytes + 1) && !voice::packet_ok(7 * voice::kFrameBytes));
    std::vector<int16_t> wave(voice::kFrame), back(voice::kFrame);
    for (int i = 0; i < voice::kFrame; i++) wave[i] = (int16_t)(8000 * std::sin(2 * M_PI * 440 * i / 16000.0));
    const std::string frame = voice::codec::encode(wave.data());
    CHECK(frame.size() == voice::kFrameBytes);
    voice::codec::decode((const uint8_t*)frame.data(), back.data());
    double err = 0, sig = 0;
    for (int i = 0; i < voice::kFrame; i++) err += std::pow(back[i] - wave[i], 2), sig += std::pow(wave[i], 2);
    CHECK(err < sig / 100);  // (the tone comes back 20 dB above its error)

    // rates
    guard::Bucket b;
    int taken = 0;
    for (int i = 0; i < 100; i++) taken += b.take(1000, guard::kBlowRate, guard::kBlowBurst);
    CHECK(taken == (int)guard::kBlowBurst);
    CHECK(b.take(2000, guard::kBlowRate, guard::kBlowBurst));

    printf(fails ? "coop_guard: %d FAILED\n" : "coop_guard: all checks passed\n", fails);
    return fails != 0;
}
