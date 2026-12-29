// SPDX-License-Identifier: MPL-2.0
// Adapted from AsadSi's Co-op 1.0 (MPL-2.0): coop_fuzz_test.cpp.
//
// Randomized test of the game-side decoders of another player's data: the pose (coop_pose_wire.cpp), the save merge
// (coop_layout.cpp) and the host's world at a join (pstate::read and coop_join_check.h). (Datagrams are coop_net_test's.)
// Seeded, so a run in ctest is the same every time; WWHD_FUZZ_ITERS and WWHD_FUZZ_SEED change it. Run it under
// -fsanitize=address,undefined to catch a read or write out of bounds.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "coop_decoder_stubs.h"
#include "mods/coop_join_check.h"
#include "mods/coop_layout.h"
#include "mods/coop_voice_codec.h"

using namespace mods::coop;

namespace {

struct Rng {
    uint64_t s;
    uint32_t next() {
        s ^= s << 13, s ^= s >> 7, s ^= s << 17;
        return (uint32_t)(s >> 11);
    }
    uint32_t below(uint32_t n) { return n ? next() % n : 0; }
};

std::string bytes(Rng& r, size_t most) {
    std::string b(r.below((uint32_t)most + 1), '\0');
    for (char& c : b) c = (char)r.next();
    return b;
}
// a valid message with a few bytes changed, cut or grown
std::string mutate(Rng& r, std::string b) {
    for (int k = 1 + (int)r.below(8); k > 0 && !b.empty(); k--) {
        const size_t at = r.below((uint32_t)b.size());
        switch (r.below(4)) {
        case 0: b[at] = (char)r.next(); break;
        case 1: b[at] = (char)0xFF; break;
        case 2: b.resize(at + 1); break;
        default: b += bytes(r, 16);
        }
    }
    return b;
}

int fails = 0;
size_t poses_taken = 0, merges_taken = 0, worlds_taken = 0, frames_taken = 0;

void one_voice(const std::string& b) {
    if (!voice::packet_ok(b.size())) return;
    int16_t pcm[voice::kFrame];
    for (size_t o = 0; o + voice::kFrameBytes <= b.size(); o += voice::kFrameBytes, frames_taken++)
        voice::codec::decode((const uint8_t*)b.data() + o, pcm);
}

void one_pose(const std::string& b) {
    Pose p;
    size_t used = 0;
    if (!unpack((const uint8_t*)b.data(), b.size(), p, &used)) return;
    poses_taken++;
    if (used > b.size() || p.models.size() > 96) fails++;
    for (float v : p.pos) if (!std::isfinite(v)) fails++;
}

void one_merge(const std::string& b) {
    std::vector<uint8_t> save(layout::kSaveSize, 0);
    if (!layout::merge(save.data(), (const uint8_t*)b.data(), b.size())) return;
    merges_taken++;
    if (save[0x12] > 2 || (save[0] << 8 | save[1]) > 80) fails++;
}

void one_world(const std::string& text) {
    pstate::State s;
    std::string why;
    const auto known = [](const std::string& st) { return st == "sea"; };
    if (!pstate::read(text, s, why) || !guard::join_ok(s, known, why)) return;
    worlds_taken++;
    if (s.room < 0 || s.room >= 64) fails++;
}

}  // namespace

int main() {
    const char* it = getenv("WWHD_FUZZ_ITERS");
    const char* sd = getenv("WWHD_FUZZ_SEED");
    const long iters = it ? atol(it) : 50000;
    Rng r{sd ? strtoull(sd, nullptr, 10) : 0x5EED1234ABCDull};

    Pose p;
    memcpy(p.stage, "sea", 4);
    p.models.resize(3);
    for (Model& m : p.models) m.j.resize(10, Joint{{32767, 0, 0, 0}, {0, 0, 0}, 64});
    p.models[1].k = 1, p.models[2].k = kHeld;
    p.trail = 10, p.trail_pts.assign(360, 1), p.chain = 3, p.rope_pts.assign(30, 2);
    std::string pose;
    pack(p, pose);

    std::vector<uint8_t> was(layout::kSaveSize, 0), now(layout::kSaveSize, 0);
    now[1] = 12, now[0x12] = 1, now[0x3C] = 0x20, now[0x380 + 0x20] = 2;
    const std::string progress = layout::diff(was.data(), now.data());

    pstate::State s;
    s.title_id = "0005000010143500", s.game_hash = "0123456789abcdef", s.runtime = "test", s.created = "2026-01-01 00:00:00";
    s.player_name = "Link", s.stage = "sea", s.room = 44;
    s.savedata.assign(0xA94, 0);
    s.hd_player.assign(pstate::kHdPlayerSize, 0), s.hd_status.assign(pstate::kHdStatusSize, 0);
    s.hd_event.assign(pstate::kHdEventSize, 0), s.hd_map.assign(pstate::kHdMapSize, 0);
    pstate::seal_savedata(s.savedata);
    std::string why;
    const std::string world = pstate::write(s, why);
    if (world.empty()) printf("note: no sample world (%s): only random text\n", why.c_str());

    for (long i = 0; i < iters; i++) {
        one_pose(i & 1 ? mutate(r, pose) : bytes(r, 1200));
        one_merge(i & 1 ? mutate(r, progress) : bytes(r, 1000));
        if (i % 8 == 0) one_voice(r.below(2) ? bytes(r, 7 * voice::kFrameBytes) : bytes(r, 0) + std::string((1 + r.below(6)) * voice::kFrameBytes, (char)r.next()));
        if (i % 20 == 0) one_world(r.below(4) ? mutate(r, world) : bytes(r, 2000));
    }
    if (!poses_taken || !merges_taken || !worlds_taken) fails++;  // (the generator reaches what it is meant to test)
    printf("coop_fuzz: %ld rounds, %zu poses, %zu merges, %zu worlds, %zu voice frames taken, %d FAILED\n", iters, poses_taken, merges_taken,
           worlds_taken, frames_taken, fails);
    return fails != 0;
}
