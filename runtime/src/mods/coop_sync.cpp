// SPDX-License-Identifier: MPL-2.0
// From Galvakron/ZeldaWWHDRecompMP 8a4400d (MPL-2.0), co-op work by AsadSi and Galvakron; adapted to this port.
//
// Online co-op, the session (coop_sync.h).
//
// Each other player's poses are kept by the time they were taken on their game (its clock), and shown 60 ms behind
// the newest: between the two around that time, carried on along the last move for at most 250 ms when the next is
// late, then held. That player's clock against ours is the smallest gap seen, creeping up a little with each pose
// (so a slower link is followed, a faster one at once). The host's ship and monsters are shown the same way
// (host_state). A guest takes the host's world at its join: the host's portable state (its save data, stage and
// place; savestate.cpp), sent in pieces and loaded into the Quest Log the guest plays; the guest's saves are blocked at
// the file system from then (hle/fs.cpp) and it goes back to the title screen when the host is gone (or it leaves).
#include "coop_access.h"
#include "coop_guard.h"
#include "coop_voice.h"
#include "coop_voice_codec.h"
#include "coop_server_options.h"
#include "coop_join_check.h"
#include "mod_stages.h"
#include "coop_sync.h"
#include "coop_local.h"

#include <algorithm>
#include <random>
#include <bit>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <memory>
#include <mutex>

#include "coop_deck.h"
#include "coop_chat.h"
#include "coop_emotes.h"
#include "coop_block.h"
#include "coop_modset.h"
#include "coop_radar.h"
#include "coop_layout.h"
#include "coop_names.h"
#include "coop_monsters.h"
#include "coop_pose.h"
#include "coop_progress.h"
#include "link_appearance.h"
#include "guest_addr.h"
#include "mods.h"
#include "runtime.h"
#include "../input.h"
#include "../input_map.h"
#include "../overlay/hostui.h"
#include "../overlay/overlay.h"
#include "../platform/keycodes.h"
#include "imgui.h"
#include "../portable_state.h"
#include "../savestate.h"
#include "../screenshot.h"
#include "../hle/save_root.h"
#include "../platform/host.h"

#include <filesystem>
#include <fstream>

namespace hlefs { extern std::atomic<bool> g_block_saves; }

namespace mods::coop::sync {
static_assert((int)kVoice == voice::kStateKind);
bool together();  // (below)
namespace {

using namespace names;  // (C18: the offsets by name, coop_names.h)
const uint32_t kPlay = GD(0x1046F0B0), kStage = kPlay + inf::kCurStage;
constexpr uint32_t kPos = ac::kPos, kRoom = ac::kRoom, kAngleY = ac::kAngleY;
constexpr int32_t kBehind = 60, kReach = 250, kStale = 500;  // (kBehind: a pose every 33 ms, and some to spare for a late one)  // a player with no pose for kStale is loading or away
constexpr size_t kChunk = 1000;

std::mutex g_mu;  // the settings (the menu writes them on the main thread)
Settings g_set;
bool g_set_read = false;
uint32_t g_set_gen = 1;
std::string g_status = "Off";

struct Clock {  // another game's clock: ours less theirs
    int32_t offset = 0;
    bool known = false;
    void seen(uint32_t theirs, uint32_t ours) {
        const int32_t gap = (int32_t)(ours - theirs);
        offset = !known || gap < offset ? gap : offset + 1, known = true;
    }
    // how far behind their poses are shown: through a server, poses come at 15 Hz (100 ms, the design's buffer), but
    // the server's tick and the upload limit's thinning space them 67 to 270 ms apart, and a pose shown past the
    // newest one is guessed (Link on along his last move, what he holds held still): a thrown bomb stood still for a
    // gap, then jumped. The buffer follows the gaps lately seen (the longest, fading 2 ms a pose), 25 ms over it, up
    // to 250 ms, so the next pose is nearly always there
    int32_t jitter = 0;
    void gap(uint32_t g) { jitter = std::max<int32_t>((int32_t)std::min<uint32_t>(g, 1000), jitter - 2); }
    int32_t behind() const {
        const int32_t base = net::via_server() ? 100 : kBehind;
        return std::clamp<int32_t>(jitter + 25, base, std::max<int32_t>(base, 250));
    }
    uint32_t shown(uint32_t ours) const { return ours - offset - behind(); }
};
struct Remote {
    Clock clock;
    uint32_t heard = 0, gaps = 0, gap_sum = 0, gap_max = 0;  // poses' arrivals (the trace)
    mutable uint32_t late = 0;  // steps shown past the newest pose (the trace)
    size_t size = 0;
    std::deque<std::pair<uint32_t, Pose>> poses;  // by their time
    bool shown = false;
    float at[3] = {};
    int16_t yaw = 0;
    uint32_t sounds = 0;  // its sounds played here since the last trace
    uint32_t voice = 0;   // its voice frames played here since the last trace
    // (C13) at mid range: its last place and when (its speed picks the cheap puppet's gait); far: a radar dot
    float mid_at[3] = {};
    uint32_t mid_ms = 0;
    emotes::Gait gait = emotes::kWait;
    bool is_far = false;
    float far_at[3] = {};
    uint32_t far_ms = 0;
    // (C29) a party member drawn as the cheap figure beyond the nearest few (the phone's cap): its speed picks the gait
    float cheap_at[3] = {};
    uint32_t cheap_ms = 0;
    bool cheap = false;
    // the newest pose a mid one (its stage and room the party report's, not its own), and when its place last jumped
    // far (a stage change the once-a-second report may not tell yet)
    bool mid_last = false;
    uint32_t jump_ms = 0;
    // sailing: the newest full pose's models (Link at the helm, his boat), for a mid pose while he sails on
    std::vector<Model> sail_models;
};
Remote g_remote[net::kMaxPlayers];
static_assert(deck::kDecks >= net::kMaxParty, "a deck for every party number (C29)");

// (C29) how many party members, nearest first, are drawn in full; the rest of a big party as the cheap figure (Link's
// body in a wait, walk or dash clip, as at mid range, C13). Desktop: all (0 = no cap). Phone: provisional 4 (a party as
// large as before C29) until the C21 phone pass sets it. WWHD_COOP_PARTY_FULL=<n> sets it (tests, the pairwise check)
int party_full_cap() {
    static const int cap = [] {
#ifdef __ANDROID__
        int n = 4;
#else
        int n = 0;
#endif
        if (const char* e = getenv("WWHD_COOP_PARTY_FULL")) n = std::max(0, atoi(e));
        return n;
    }();
    return cap;
}
std::deque<std::pair<uint32_t, std::string>> g_state[net::kMaxPlayers][kKinds];  // each player's states by kind, by its time
struct Area { char stage[8]; int8_t room; uint8_t owner; };
std::vector<Area> g_owners;  // who runs each place's monsters (owner())
std::vector<WorldMsg> g_world;
struct Effects { int from; uint32_t at; std::string body; };
std::vector<Effects> g_effects_in;  // the others' particles, started at their puppets as those are shown (kBehind)
// Link's sound effects (Anchor's PlayerSfx): JAIZelBasic::seStart(this, id, Vec* pos, u32, s8 reverb, u8, f32 x4), the
// place as an offset from Link's; played on the others at his puppet, 60 ms behind as it is shown
struct Sound { uint32_t id, r6, r7, r8; float f[4], off[3]; };
std::vector<Sound> g_sounds_out;
std::vector<Effects> g_sounds_in;

std::vector<int> g_send_join;    // host: guests the world is still to go to
std::vector<int> g_send_team;    // Anchor's way: members this game's team state is still to go to (each who joined)
std::string g_join;              // guest: the host's portable state as it comes
uint32_t g_join_total = 0;
std::atomic<int> g_join_load{0};  // guest: the host's world 0 not asked for, 1 loading, 2 arrived (ss's done)
uint32_t g_join_wait = 0;        // guest: "stay together" on, since when nothing of the host's world has come
bool g_host_together = false;     // host: "stay together" as last seen
uint32_t g_world_of = 0;          // guest: whose world it plays in (net::leader_id when it came)
bool g_deck_drop = false;
float g_deck[3];
bool g_was_guest = false;
uint32_t g_gen = 0, g_failed = 0;  // the settings the session runs with; ones it gave up on
std::string g_back;              // guest: why it goes back to the title (set once the host is gone)

float f32(uint32_t a) { return (float)ldf32(a); }
uint32_t now_ms_since(uint32_t t) { return net::now_ms() - t; }
std::string stage_now() { return std::string((const char*)mem::ptr(kStage), strnlen((const char*)mem::ptr(kStage), 8)); }

// a ship's frame (extras.cpp's to_local / to_world: local +x is (cos a, -sin a), +z (sin a, cos a))
void to_world(uint32_t hull, const float l[3], float w[3]) {
    const double t = (int16_t)ld16(hull + kAngleY) * M_PI / 32768;
    w[0] = (float)(f32(hull + kPos) + l[0] * cos(t) + l[2] * sin(t));
    w[1] = f32(hull + kPos + 4) + l[1];
    w[2] = (float)(f32(hull + kPos + 8) - l[0] * sin(t) + l[2] * cos(t));
}
// a frame given by its place and heading (a friend's boat, C16): the same as to_world / to_local below
void frame_to_world(const float at[3], int16_t yaw, const float l[3], float w[3]) {
    const double t = yaw * M_PI / 32768;
    const float x = l[0], y = l[1], z = l[2];
    w[0] = (float)(at[0] + x * cos(t) + z * sin(t)), w[1] = at[1] + y, w[2] = (float)(at[2] - x * sin(t) + z * cos(t));
}
void frame_to_local(const float at[3], int16_t yaw, const float w[3], float l[3]) {
    const double t = yaw * M_PI / 32768, dx = w[0] - at[0], dz = w[2] - at[2];
    const float y = w[1] - at[1];
    l[0] = (float)(dx * cos(t) - dz * sin(t)), l[1] = y, l[2] = (float)(dx * sin(t) + dz * cos(t));
}
void to_local(uint32_t hull, const float w[3], float l[3]) {
    const double t = (int16_t)ld16(hull + kAngleY) * M_PI / 32768;
    const double dx = w[0] - f32(hull + kPos), dz = w[2] - f32(hull + kPos + 8);
    l[0] = (float)(dx * cos(t) - dz * sin(t)), l[1] = w[1] - f32(hull + kPos + 4), l[2] = (float)(dx * sin(t) + dz * cos(t));
}

bool same_place(const Pose& a, const Pose& b) {
    const float d = std::hypot(a.pos[0] - b.pos[0], a.pos[2] - b.pos[2]);
    return !memcmp(a.stage, b.stage, 8) && a.flags == b.flags && d < 500;
}

// the pose shown at their time `rt`
bool pose_at(const Remote& r, uint32_t rt, Pose& out) {
    const auto& q = r.poses;
    if (q.empty()) return false;
    if ((int32_t)(rt - q.front().first) <= 0) return out = q.front().second, true;
    for (size_t i = 1; i < q.size(); i++)
        if ((int32_t)(rt - q[i].first) <= 0) {
            const auto &a = q[i - 1], &b = q[i];
            if (same_place(a.second, b.second)) blend(a.second, b.second, (float)(rt - a.first) / (float)(b.first - a.first), out);
            else out = b.second;  // a stage change or a jump: there at once
            return true;
        }
    out = q.back().second;  // late: on along its last move for a while, then held
    if (q.size() >= 2 && same_place(q[q.size() - 2].second, q.back().second)) {
        const auto &a = q[q.size() - 2], &b = q.back();
        const float k = (float)std::min<int32_t>((int32_t)(rt - b.first), kReach) / (float)std::max<int32_t>(1, (int32_t)(b.first - a.first));
        for (int i = 0; i < 3; i++) out.pos[i] += (b.second.pos[i] - a.second.pos[i]) * k;
        // (and his other models, what he holds or threw (a bomb in flight), on along their last move too: not still
        // until the next pose)
        for (Model& m : out.models) {
            if (m.k != kHeld && (int)m.k == body_model()) continue;  // (his body: his place moves it)
            for (const Model& n : a.second.models)
                if (n.k == m.k && n.file == m.file && n.j.size() == m.j.size()) {
                    for (size_t j = 0; j < m.j.size(); j++)
                        for (int e = 0; e < 3; e++)
                            m.j[j].t[e] = (int16_t)std::clamp<long>(std::lround(m.j[j].t[e] + (m.j[j].t[e] - n.j[j].t[e]) * k), -32767, 32767);
                    break;
                }
        }
        if (k > 0) r.late++;
    }
    return true;
}

// before the first online session with a save folder: a copy of its Quest Logs (cking.sav) into the user folder's
// online-backups/, once (a marker beside it); team progress is written into the player's own file (Anchor's way)
void backup_save() {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root = fs::u8path(hle_fs::save_root());
    fs::path save;
    for (const fs::path& p : {root / "cking.sav", root / "user" / "cking.sav"}) if (fs::exists(p, ec)) save = p;
    if (save.empty()) for (const auto& d : fs::directory_iterator(root, ec)) if (fs::exists(d.path() / "cking.sav", ec)) save = d.path() / "cking.sav";
    if (save.empty()) return;
    uint64_t h = 0xcbf29ce484222325ull;  // (the marker: by the save's own path)
    for (const char ch : fs::absolute(save, ec).string()) h = (h ^ (uint8_t)ch) * 0x100000001b3ull;
    const fs::path dir = fs::u8path(host::config_dir()) / "online-backups";
    char name[64];
    snprintf(name, sizeof name, "%016llx", (unsigned long long)h);
    const fs::path marker = dir / (std::string(name) + ".done");
    if (fs::exists(marker, ec)) return;
    fs::create_directories(dir, ec);
    const std::time_t t = std::time(nullptr);
    char when[32];
    std::strftime(when, sizeof when, "%Y%m%d-%H%M%S", std::localtime(&t));
    const fs::path to = dir / (std::string(when) + "-" + name + "-cking.sav");
    if (!fs::copy_file(save, to, fs::copy_options::overwrite_existing, ec) || ec) {
        mods::trace("coop: the save's backup failed (%s)", ec.message().c_str());
        return;
    }
    std::ofstream(marker) << save.string() << "\n";
    mods::trace("coop: the save backed up before the first online session: %s", to.string().c_str());
    ss::notice("Online co-op: your save was backed up first. A new Quest Log just for co-op is recommended.");
}

std::atomic<bool> g_hud_hidden{false};
uint32_t g_hud_link = 0;  // Link when it was hidden: shown again once there is another (the guest plays again)
bool g_to_title = false;  // asked for at the play scene's next execute (below)
void back_to_title(const std::string& why) {
    ss::notice(why);
    mods::trace("coop: back to the title: %s", why.c_str());
    g_to_title = true, g_hud_hidden = true, g_hud_link = ld32(kPlay + inf::kLink);
}

// doors (Asad's rule: a guest going into a house, cave or dungeon the host isn't in needs the host's permission): the
// guest's dComIfGp_setNextStage (0252012C: r3 stage, r4 point, r5 room, r6 layer, f1 speed, r7 mode, r8 set point, r9
// wipe) into a stage other than the sea, its own or the host's is held there (its door or exit waits as the scene
// change does) and the host asked; let in, it is made as it was asked; refused, or no answer in 30 s, the guest is
// brought back beside the host as one who fell. The host answers on a panel, A or B
struct Door { bool held = false, go = false; char stage[8]; uint32_t r[7]; double f1; uint32_t since; };
Door g_door;                                // guest
uint32_t g_door_refused = 0;                // guest: when it was last refused (its exit asks again until it is moved)
char g_door_refused_stage[8];               //   and where to
struct Ask { int from; std::string stage; uint32_t at, no; };
std::deque<Ask> g_asks;                     // host: who asks to go where, oldest first
uint32_t g_asks_made = 0;
std::string g_ask_text;                     // host: the panel's question (g_mu)
uint32_t g_ask_no = 0;                      // host: the question on the panel (g_mu, with its text)
int g_ask_said = -1;                        // host: the panel's answer (1 let in, 0 not) to question g_ask_said_no (g_mu)
uint32_t g_ask_said_no = 0;
constexpr uint32_t kDoorWait = 30000;

// cutscenes (Asad's rule: everyone watches): a cutscene the host's game starts (an event of the stage's list: the story's,
// `MEET_TETORA`, `master_sword`, and the places' own camera ones, `MagmaDemo`, `Bridge00`; not the everyday ones each
// player has for themselves, talking, chests, doors, item gets, warps, falls: generic(), by their names) is
// started on each guest in the same stage and room, or within 3000 of the host with the host's room loaded (one a room
// plays as the host walks in starts before a guest following is through the door; a room not loaded here would be
// a black void), by its name (fopAcM_orderOtherEvent2 025D77DC: r3 actor, r4 name,
// r5 flag, r6 hind), so its own Link and people play it. dEvt_control_c is play's mEvtCtrl (its mMode, mEventId),
// dEvent_manager_c mEvtManager (getEventData 02544044: r3 it, r4 the event; a dEvDtEvent_c, its name first).
// One a guest's game cannot finish (a person it lacks) would hold it there: still playing 10 s after the host's is
// over, the guest is brought back beside the host, which ends it (not counting while a text box is open here: each
// player reads at their own pace)
constexpr uint32_t kEvMode = inf::kEvtCtrl + evt::mMode, kEvId = inf::kEvtCtrl + evt::mEventId, kEvManager = inf::kEvtManager;
struct Cut { std::string name; char stage[8]; int8_t room; uint32_t since = 0; bool asked = false; };
Cut g_cut;            // guest: the host's, to start here
std::string g_cut_on;  // guest: the host's playing here
std::atomic<int> g_go_to{-1};  // the menu's "Go to": the player to be taken beside
uint32_t g_cut_over = 0;  // guest: when the host's was over (0: not yet)
// a room of the stage is loaded here (its status's mFlags bit 0: as door10's openProc waits for)
bool room_loaded(int room) {
    return room >= 0 && room < 64 && (ld8(rmc::kStatus + rmc::mFlags + rmc::kStatusSize * (uint32_t)room) & 1);
}
// (a guest) the host stands within 3000 of this game's Link, in its stage (not on a ship's deck: another frame)
bool host_near(uint32_t link) {
    const Remote& h = g_remote[0];
    if (h.poses.empty()) return false;
    const Pose& p = h.poses.back().second;
    return !(p.flags & (kOnDeck | kOnFriend)) && !strncmp(p.stage, (const char*)mem::ptr(kStage), 8) &&
           std::hypot(p.pos[0] - f32(link + kPos), p.pos[2] - f32(link + kPos + 8)) < 3000;
}
// an everyday event: its own player's alone (Dragon Roost Cavern's list: DEFAULT_TALK, KNOB_START, SHUTTER_START,
// MAGMA_COMEBACK, TACT_WINDOW...)
// a warp a player steps into is theirs alone: a boss room's way out (daWarpf: WARP_WIND, WARP_WIND_AFTER), the warps to
// Hyrule and Ganon's tower, the Tower of the Gods' lifts, the sea's warps. Started in another player's game too, the
// warp's actor there plays its staff part (its light put out) while that Link goes nowhere: that player's way out stays
// dark until the event is over. Never sent, whatever its kind
bool personal(const std::string& n) {
    for (const char* p : {"WARP_WIND", "TO_HYRULE_WARP", "TO_MAJYUU_WARP", "TO_SEA_WARP", "TOWER_WARP"})
        if (!n.compare(0, strlen(p), p)) return true;
    return false;
}
bool generic(const std::string& n) {
    if (personal(n)) return true;
    for (const char* p : {"DEFAULT_", "KNOB", "SHUTTER", "BS_SHUTTER", "TACT_WINDOW", "OPTION_CHAR", "TIMEWARP", "RiddleSound",
                          "MapToolCamera", "FALL_START", "DUNGEON_WARP", "WARPT_OPEN", "fire_", "zenfire_", "magma_cam"})
        if (!n.compare(0, strlen(p), p)) return true;
    return n.size() > 9 && !n.compare(n.size() - 9, 9, "_COMEBACK");
}
// the event running here: its name and kind ("" none)
std::string event_now(Cpu* c, uint32_t* kind = nullptr) {
    const int16_t id = (int16_t)ld16(kPlay + kEvId);
    if (!ld8(kPlay + kEvMode) || id < 0) return "";
    const uint32_t ev = guest_call(c, GC(0x02544044), {kPlay + kEvManager, (uint32_t)(int32_t)id});
    if (!ev) return "";
    if (kind) *kind = ld32(ev + evt::ev_field_0x24);
    return std::string((const char*)mem::ptr(ev), strnlen((const char*)mem::ptr(ev), 32));
}

bool door_draw(const float* pad) {
    const input::PadState st = input_map::controller_state(input_map::current(), pad);
    const uint32_t now = st.buttons;
    static uint32_t prev = ~0u;
    static bool keys_prev[256];
    bool keys[256];
    input::held_keys(keys);
    if (prev == ~0u) prev = now, std::copy(keys, keys + 256, keys_prev);
    auto hit = [&](uint32_t b, std::initializer_list<int> ks) {
        bool k = false;
        for (int c : ks) k |= keys[c] && !keys_prev[c];
        return (now & b && !(prev & b)) || k;
    };
    const bool yes = hit(input::kA, {kVK_ANSI_K, kVK_Space, kVK_Return}), no = !yes && hit(input::kB, {kVK_ANSI_J, kVK_Escape});
    prev = now, std::copy(keys, keys + 256, keys_prev);
    std::string text;
    {
        std::lock_guard<std::mutex> l(g_mu);
        text = g_ask_text;
        if (!text.empty() && (yes || no)) g_ask_said = yes, g_ask_said_no = g_ask_no;  // (to the question shown)
    }
    if (text.empty() || yes || no) return prev = ~0u, true;  // (or no longer asked: the host went there, the guest left)
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowBgAlpha(0.85f);
    if (ImGui::Begin("##coop_door", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav)) {
        ImGui::TextUnformatted(text.c_str());
        ImGui::Separator();
        ImGui::TextDisabled("A let them in    B no");
    }
    ImGui::End();
    return yes || no;
}

// (the hook) this stage change is held for the host's answer
bool door_held(Cpu* c) {
    if (g_door.go || !guest() || !arrived() || !c->r[3] || !together()) return false;
    char st[8] = {};
    strncpy(st, (const char*)mem::ptr(c->r[3]), 8);
    const Remote& h = g_remote[0];
    if (!strncmp(st, "sea", 8) || !strncmp(st, (const char*)mem::ptr(kStage), 8) || h.poses.empty() ||
        !strncmp(st, h.poses.back().second.stage, 8)) {
        if (g_door.held && !memcmp(st, g_door.stage, 8)) g_door = Door{};  // (the host went in meanwhile: as let in)
        return false;
    }
    if (g_door.held && !memcmp(st, g_door.stage, 8)) return true;  // (asked already)
    if (g_door_refused && now_ms_since(g_door_refused) < 5000 && !memcmp(st, g_door_refused_stage, 8)) return true;  // (refused: on its way back)
    static const uint32_t name = mem::host_alloc(16);
    for (int i = 0; i < 8; i++) st8(name + i, (uint8_t)st[i]);
    st8(name + 8, 0);
    g_door = Door{true, false, {}, {name, c->r[4], c->r[5], c->r[6], c->r[7], c->r[8], c->r[9]}, c->f[1].ps0, net::now_ms()};
    memcpy(g_door.stage, st, 8);
    net::send(0, net::kDoorAsk, std::string(st, 8));
    ss::notice("Waiting for " + net::name(0) + " to let you into " + ss::area_name((const char*)mem::ptr(name)));
    mods::trace("coop: going into %.8s: the host asked", st);
    return true;
}

// each player's look (kLook: link_appearance::encode, empty: none heard), and this game's look as last sent. Played
// directly, the look goes to everyone at each join; through a server it goes to the server, which keeps it and passes it
// to every player who sees this one (party or not), also to those who come into sight later
std::vector<uint8_t> g_looks[net::kMaxPlayers];
std::vector<uint8_t> g_look_sent;
bool g_look_due = false;
uint32_t g_look_ms = 0;
// this game's look to the others: at a join (anyone's) and when it changes (the colour page's preview too), at most
// twice a second
void send_look() {
    if (net::role() == net::Role::kOff) return g_look_sent.clear();
    const std::vector<uint8_t> now = link_appearance::encode(link_appearance::shown());
    const uint32_t ms = net::now_ms();
    if ((now == g_look_sent && !g_look_due) || ms - g_look_ms < 500) return;
    net::send(-1, net::kLook, std::string(now.begin(), now.end()));
    g_look_sent = now, g_look_due = false, g_look_ms = ms;
    mods::trace("coop: my look sent: %s", link_appearance::to_text(link_appearance::shown()).c_str());
}

// what is still queued for or from player `id`, gone: when it leaves, and before its number is given to another (a
// newer player's states would otherwise be older than the ones kept, and dropped)
void forget(int id) {
    if (id < 0 || id >= net::kMaxPlayers) return;
    for (auto& q : g_state[id]) q.clear();
    guard::forget_from(g_world, id), guard::forget_from(g_effects_in, id), guard::forget_from(g_sounds_in, id);
    std::erase(g_send_join, id), std::erase(g_send_team, id);
    const size_t asks = g_asks.size();
    guard::forget_from(g_asks, id);
    if (g_asks.size() != asks) {  // (its question off the panel)
        std::lock_guard<std::mutex> l(g_mu);
        g_ask_text.clear();
    }
}

struct Handler : net::Handler {
    void message(int from, net::Msg type, const uint8_t* d, size_t n) override {
        // (C14) nothing heard from a blocked or muted player
        if ((type == net::kEffect || type == net::kSound || type == net::kEmote) && block::silent_id(from)) return;
        if (type == net::kEffect || type == net::kSound) {  // (bounded: in all, of one player, in one message)
            auto& q = type == net::kEffect ? g_effects_in : g_sounds_in;
            if (g_effects_in.size() + g_sounds_in.size() >= 256 ||
                (size_t)std::count_if(q.begin(), q.end(), [&](const auto& e) { return e.from == from; }) >= guard::kFxPerPlayer)
                return;
        }
        if (type == net::kEffect)
            return g_effects_in.push_back({from, net::now_ms(), std::string((const char*)d, guard::records_kept(n, sizeof(Effect)))});
        if (type == net::kProgress || type == net::kJoinCounts)
            return net::party_flag(net::kShareProgress, true) ? progress::received(d, n, type == net::kJoinCounts) : void();
        if (type == net::kDoorMove) return progress::door_moved(d, n);
        if (type == net::kRupees) return progress::rupees_received(d, n);
        if (type == net::kEmote) return n == 1 ? emotes::play(from, d[0]) : void();  // (traced: its poses carry it, C22)
        if (type == net::kLook) {  // (a look this port can't read: the game's colours)
            link_appearance::Look l;
            if (from < 0 || from >= net::kMaxPlayers) return;
            g_looks[from] = link_appearance::decode(d, n, l) ? std::vector<uint8_t>(d, d + n) : std::vector<uint8_t>();
            return mods::trace("coop: player %d's look: %s", from, link_appearance::to_text(l).c_str());
        }
        if (type == net::kSound)
            return g_sounds_in.push_back({from, net::now_ms(), std::string((const char*)d, guard::records_kept(n, sizeof(Sound)))});
        if (type == net::kOwner && net::via_server()) return;  // (through a server: its runners, X2)
        if (type == net::kOwner) {  // (a guest) the host's table of who runs each place
            g_owners.clear();
            for (size_t o = 0; o + 10 <= n; o += 10) {
                Area a;
                memcpy(a.stage, d + o, 8), a.room = (int8_t)d[o + 8], a.owner = d[o + 9];
                g_owners.push_back(a);
            }
            return;
        }
        if ((type == net::kJoinState || type == net::kDead || type == net::kCutscene || type == net::kDoorAnswer) &&
            !guard::from_host(from, guest()))
            return mods::trace("coop: player %d sent message %d, the host's: dropped", from, (int)type);
        if (type == net::kDead) return monsters::dead_from(d, n);  // (a guest) the host's killed monsters
        if (type == net::kCutscene && n == 9 && guest()) {  // (over: not started here yet, not started; started, its 10 s from now)
            if (g_cut.since && !g_cut.asked) g_cut = Cut{};
            return void(g_cut_over = net::now_ms());
        }
        if (type == net::kCutscene && n >= 9 + 1 && guest()) {
            g_cut = Cut{std::string((const char*)d + 9, strnlen((const char*)d + 9, std::min<size_t>(n - 9, 32))), {}, (int8_t)d[8], net::now_ms()};
            g_cut_over = 0;
            memcpy(g_cut.stage, d, 8);
            return;
        }
        if (type == net::kDoorAsk && n >= 8 && host()) {  // (once each, a few at most)
            const std::string st((const char*)d, 8);
            if (g_asks.size() < 8 && std::none_of(g_asks.begin(), g_asks.end(), [&](const Ask& a) { return a.from == from && a.stage == st; }))
                g_asks.push_back({from, st, net::now_ms(), ++g_asks_made});
            return;
        }
        if (type == net::kDoorAnswer && n >= 9 && g_door.held && !memcmp(d, g_door.stage, 8)) {
            if (d[8]) g_door.go = true;
            else g_door.since = net::now_ms() - kDoorWait;  // (refused: back beside the host at the next step)
            return;
        }
        if (type == net::kDown) {  // (host) a guest fell, or has no world yet: its world, beside the host
            if (net::role() == net::Role::kHost && together() &&
                std::find(g_send_join.begin(), g_send_join.end(), from) == g_send_join.end())
                g_send_join.push_back(from), mods::trace("coop: player %d brought here (fell, or asks for the world)", from);
            return;
        }
        if (type != net::kJoinState) {
            if ((size_t)std::count_if(g_world.begin(), g_world.end(), [&](const WorldMsg& m) { return m.from == from; }) <
                guard::kWorldPerPlayer)
                g_world.push_back({from, type, std::string((const char*)d, n)});
            return;
        }
        uint32_t total, at;
        if (n < 8) return;
        g_join_wait = 0;  // (on its way: not asked for again)
        memcpy(&total, d, 4), memcpy(&at, d + 4, 4);
        if (!together()) {  // (the host's world takes this game's place only where this player chose it too)
            if (at == 0) ss::notice(net::name(0) + " plays with Stay together: switch it on to join their world");
            return;
        }
        if (at == 0) g_join.clear(), g_join_total = total;
        if (at != g_join.size() || total != g_join_total || total > pstate::kMaxFileSize) return;
        g_join.append((const char*)d + 8, n - 8);
        if (g_join.size() < g_join_total) return;
        auto s = std::make_shared<pstate::State>();
        std::string why;
        const auto known = [](const std::string& stage) { return mod_stages::exists(stage); };
        if (!pstate::read(g_join, *s, why) || !guard::join_ok(*s, known, why)) {
            mods::trace("coop: the host's world does not load: %s", why.c_str());
            ss::notice("Can't load the host's world (" + why + ")");
            return;
        }
        // set down on the host's own spot (the only one known to have a floor: beside it can be a hole or a wall; the
        // Links then push each other apart); on Tetra's ship's deck, there once this game has made her (take_deck_drop)
        Pose hp;
        const Remote& h = g_remote[0];
        g_deck_drop = pose_at(h, h.clock.shown(net::now_ms()), hp) && (hp.flags & 1);
        if (g_deck_drop) g_deck[0] = hp.pos[0] + 120, g_deck[1] = hp.pos[1], g_deck[2] = hp.pos[2];
        g_door = Door{};  // (a door it waited at is behind it)
        g_join_load = 1;
        g_world_of = net::leader_id();
        hlefs::g_block_saves = true;
        if (static bool once = false; once) ss::notice("Beside " + net::name(0) + " again");  // (after a story moment, a fall or a door refused)
        else once = true;
        ss::request_load_portable_state(s, [](bool ok, const std::string& why) {
            if (g_join_load == 1) g_join_load = ok ? 2 : 0;
            if (!ok) mods::trace("coop: the host's world did not load: %s", why.c_str());
        });
        mods::trace("coop: the host's world (%zu bytes): %s room %d at %.0f %.0f %.0f%s", g_join.size(), s->stage.c_str(), s->room,
                    s->pos[0], s->pos[1], s->pos[2], g_deck_drop ? ", the host on the ship's deck" : "");
    }
    void state(int from, uint8_t kind, uint32_t ms, const uint8_t* d, size_t n) override {
        Remote& r = g_remote[from];
        if (kind == kVoice)  // (direct play alone: a server's players are not heard)
            return void(net::via_server() ? 0 : r.voice += voice::received(from, d, n, r.shown ? r.at : nullptr));
        if (kind == kMid || kind == kFar) return far_pose(r, from, kind, ms, d, n);
        r.is_far = false;
        r.clock.seen(ms, net::now_ms());
        if (kind == kPose) {
            Pose p;
            if (!unpack(d, n, p)) return;
            if (const uint32_t now = net::now_ms(), gap = now - r.heard; r.heard)
                r.gaps++, r.gap_sum += gap, r.gap_max = std::max(r.gap_max, gap), r.heard = now, r.clock.gap(gap);
            else r.heard = now;
            r.size = n;
            if (static uint32_t k = 0; getenv("WWHD_COOP_DECK_TRACE") && ++k % 40 == 0)
                mods::trace("coop: deck test: pose from %d at %u (newest kept %u), flags %02X, %zu bytes", from, ms, r.poses.empty() ? 0 : r.poses.back().first, p.flags, n);
            if (!r.poses.empty() && (int32_t)(ms - r.poses.back().first) <= 0) {
                if ((int32_t)(r.poses.back().first - ms) < 2000) return;  // (out of order: dropped)
                r.poses.clear();  // (C13: after mid poses timed by this game's clock, its own again)
            }
            // that player came into this game's stage or left it: told by name
            const std::string mine = stage_now(), now_at(p.stage, strnlen(p.stage, 8));
            if (const std::string was = r.poses.empty() ? now_at : std::string(r.poses.back().second.stage, strnlen(r.poses.back().second.stage, 8));
                was != now_at && !mine.empty()) {
                if (now_at == mine) ss::notice(net::name(from) + " is back");
                else if (was == mine) ss::notice(net::name(from) + (now_at == "sea" ? " went out to sea" : " went inside"));
            }
            r.mid_last = false;
            if (!(p.flags & kSailing)) r.sail_models.clear();
            else if (!p.models.empty()) r.sail_models = p.models;
            r.poses.emplace_back(ms, std::move(p));
            while (r.poses.size() > 2 && ((int32_t)(ms - r.poses.front().first) > 1000 || r.poses.size() > 64)) r.poses.pop_front();
        } else if (kind < kKinds) {
            auto& q = g_state[from][kind];
            if (!q.empty() && (int32_t)(ms - q.back().first) <= 0) return;
            q.emplace_back(ms, std::string((const char*)d, n));
            while (q.size() > 2 && ((int32_t)(ms - q.front().first) > 1000 || q.size() > 64)) q.pop_front();
        }
    }
    // (C13) a player at mid range: a cheap puppet (Link's body in a wait, walk or dash clip by its speed) at its place,
    // shown like a near pose; far: a dot on the radar only (its puppet goes once no pose comes, kStale)
    void far_pose(Remote& r, int from, uint8_t kind, uint32_t ms, const uint8_t* d, size_t n) {
        struct __attribute__((packed)) Afar { float x, y, z; uint16_t yaw, anim; uint8_t flags, frame; } a;  // (coop_net_server.cpp's)
        if (n < sizeof a) return;
        memcpy(&a, d, sizeof a);
        if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(a.z)) return;
        const uint32_t now = net::now_ms();
        if (kind == kFar) {
            r.is_far = true, r.far_at[0] = a.x, r.far_at[1] = a.y, r.far_at[2] = a.z, r.far_ms = now;
            return;
        }
        r.is_far = false;
        r.clock.seen(ms, now);
        const float dt = r.mid_ms ? (now - r.mid_ms) / 1000.f : 0;
        if (r.mid_ms && dt < 2 && std::hypot(a.x - r.mid_at[0], a.z - r.mid_at[2]) > 3000) r.jump_ms = now;  // (a warp, a stage change)
        if (dt > 0.05f || !r.mid_ms) {
            const float speed = r.mid_ms && dt < 2 ? std::hypot(a.x - r.mid_at[0], a.z - r.mid_at[2]) / dt : 0;
            r.gait = emotes::gait_for(speed, r.gait);
            r.mid_at[0] = a.x, r.mid_at[1] = a.y, r.mid_at[2] = a.z, r.mid_ms = now;
        }
        Pose p;
        // (mid poses carry no stage or room. A party member's come wherever it is, its place from the server's party
        // report; a stranger's only from this game's instance: this game's stage and room)
        if (net::member(from)) {
            net::Place pl;
            if (!net::member_place(from, pl)) return;  // (not shown before its place is known: never in this game's stage by mistake)
            memcpy(p.stage, pl.stage, 8), p.room = pl.room;
        } else {
            const std::string st = stage_now();
            memcpy(p.stage, st.data(), std::min<size_t>(st.size(), 8));
            const uint32_t link = ld32(kPlay + inf::kLink);
            p.room = link >= 0x10000000u ? (int8_t)ld8(link + kRoom) : 0;
        }
        p.pos[0] = a.x, p.pos[1] = a.y, p.pos[2] = a.z, p.yaw = (int16_t)a.yaw;
        emotes::from_header(a.anim, a.frame, p.emote, p.emote_s, p.emote_w);  // (C22: the emote his Link plays)
        if (a.flags & 2) {  // (sailing: his boat where he is; "go to" then asks for the boat near, never the water at his place)
            p.flags |= kSailing, p.boat_yaw = p.yaw;
            memcpy(p.boat, p.pos, sizeof p.boat);
        }
        // (sailing: Link at the helm on his boat as his last full pose had them, moved with this place and heading; the
        // walking figure without a boat otherwise)
        if ((a.flags & 2) && !r.sail_models.empty()) {
            p.models = r.sail_models;
            if (!r.heard || now - r.heard > 2000) mods::trace("coop: player %d at mid range on his boat (%zu models)", from, p.models.size());
        }
        else if (!emotes::cheap_pose(r.gait, now / 1000.f, body_model(), p)) return;
        if (!r.poses.empty() && (int32_t)(ms - r.poses.back().first) <= 0) {
            if ((int32_t)(r.poses.back().first - ms) < 2000) return;  // (out of order: dropped)
            r.poses.clear();  // (another clock: this game's for a mid stream without a near pose before)
        }
        if (!r.heard || now - r.heard > 2000)
            mods::trace("coop: player %d: a cheap puppet (%s) at %.0f %.0f %.0f", from, emotes::kGaitClips[r.gait], a.x, a.y, a.z);
        r.heard = now;  // (heard: shown while its poses come, kStale)
        r.mid_last = true;
        r.poses.emplace_back(ms, std::move(p));
        while (r.poses.size() > 2 && ((int32_t)(ms - r.poses.front().first) > 1000 || r.poses.size() > 64)) r.poses.pop_front();
    }
    void joined(int id) override {
        forget(id);  // (a number given again without a left(), as when the host changes)
        if (id >= 0 && id < net::kMaxPlayers) g_looks[id].clear(), g_remote[id] = Remote{};
        if (!net::via_server()) g_look_due = true;  // (the newcomer gets this game's look; a server keeps it and passes it on)
        ss::notice(net::name(id) + " joined (" + kTunics[net::tunic(id)] + ")");
        // (with "stay together" the host's world goes to a guest; else, Anchor's way, every member's team state goes to
        // each who joined and the newcomer's to each member, so what anyone did while apart is merged in both ways)
        if (together()) { if (net::role() == net::Role::kHost) g_send_join.push_back(id); }
        else if (std::find(g_send_team.begin(), g_send_team.end(), id) == g_send_team.end()) g_send_team.push_back(id);
    }
    void left(int id, const char* why) override {
        g_remote[id] = Remote{};
        forget(id);
        if (id >= 0 && id < net::kMaxPlayers) g_looks[id].clear();
        release(id < net::my_id() ? id : std::max(0, id - 1));  // (hidden, its kit given back)
        if (!strcmp(why, net::kStrangerGone)) return;  // (a stranger's puppet: shown and gone without a word)
        if (id != 0 || net::role() != net::Role::kOff) return ss::notice(net::name(id) + " left");
        g_failed = g_gen;  // (not joined again until the toggle, Connect again or the settings change)
        g_status = std::string("Stopped: ") + why;
        if (g_was_guest && together()) g_back = why;  // (the fork's way: the host's world is gone with it)
        else if (g_was_guest) {  // (Anchor's way: this game plays on, alone, in its own Quest Log, which it saves itself)
            hlefs::g_block_saves = false, g_was_guest = false;
            ss::notice(std::string("Online co-op: ") + why + ". You play on alone.");
            mods::trace("coop: the host is gone (%s): playing on here", why);
        }
        else ss::notice(std::string("Online co-op: ") + why);
    }
} g_handler;

}  // namespace

Settings settings() {
    std::lock_guard<std::mutex> lk(g_mu);
    if (!g_set_read) {
        g_set_read = true;
        std::string v;
        if (hostui::get("mod.coop.choice", v)) g_set.role = atoi(v.c_str()) == 1;
        if (hostui::get("mod.coop.addr", v) && !v.empty()) g_set.addr = v;
        if (hostui::get("mod.coop.code", v)) g_set.code = access::clean_code(v);
        if (hostui::get("mod.coop.join_code", v)) g_set.join_code = access::clean_code(v);
        if (hostui::get("mod.coop.internet", v)) g_set.internet = atoi(v.c_str()) != 0;
        if (g_set.code.empty()) {  // (made once, kept: friends type it in)
            std::random_device random;
            g_set.code = access::new_code(random);
            hostui::set("mod.coop.code", g_set.code);
        }
        if (const char* e = getenv("WWHD_COOP_CODE")) g_set.code = g_set.join_code = access::clean_code(e);  // (tests)
        if (const char* e = getenv("WWHD_COOP_INTERNET")) g_set.internet = atoi(e) != 0;
        if (hostui::get("mod.coop.port", v) && atoi(v.c_str()) > 0) g_set.port = atoi(v.c_str());
        if (hostui::get("mod.coop.name", v) && !v.empty()) g_set.name = v;
        if (hostui::get("mod.coop.tunic", v)) g_set.tunic = atoi(v.c_str()) & 3;
        if (hostui::get("mod.coop.voice", v)) g_set.voice = atoi(v.c_str()) != 0;
        if (hostui::get("mod.coop.ptt", v)) g_set.ptt = atoi(v.c_str()) != 0;
        if (const char* e = getenv("WWHD_COOP_PTT")) g_set.ptt = atoi(e) != 0;  // (tests)
        if (hostui::get("mod.coop.enabled", v)) g_set.on = atoi(v.c_str()) != 0;
        if (hostui::get("mod.coop.stay_together", v)) g_set.stay_together = atoi(v.c_str()) != 0;
        if (hostui::get("online.strangers", v)) g_set.strangers = atoi(v.c_str()) == 1;
        if (hostui::get("online.radar", v)) g_set.radar = atoi(v.c_str()) != 0;
        if (const char* e = getenv("WWHD_COOP_RADAR")) g_set.radar = atoi(e) != 0;  // (tests: the radar)
        if (hostui::get("online.chart_party", v)) g_set.chart_party = atoi(v.c_str()) != 0;
        if (hostui::get("online.chart_others", v)) g_set.chart_others = atoi(v.c_str()) != 0;
        if (const char* e = getenv("WWHD_COOP_CHART_PARTY")) g_set.chart_party = atoi(e) != 0;    // (tests: the Sea Chart's marks)
        if (const char* e = getenv("WWHD_COOP_CHART_OTHERS")) g_set.chart_others = atoi(e) != 0;
        if (hostui::get("online.chat_party", v)) g_set.chat_party = atoi(v.c_str()) != 0;
        if (hostui::get("online.chat_global", v)) g_set.chat_global = atoi(v.c_str()) != 0;
        if (const char* e = getenv("WWHD_COOP_CHAT_PARTY")) g_set.chat_party = atoi(e) != 0;    // (tests: the chat's channels)
        if (const char* e = getenv("WWHD_COOP_CHAT_GLOBAL")) g_set.chat_global = atoi(e) != 0;
        if (hostui::get("online.pvp_sea", v)) g_set.pvp_sea = atoi(v.c_str()) != 0;
        if (hostui::get("online.server", v)) g_set.server = atoi(v.c_str()) != 0;
        if (hostui::get("online.server_addr", v) && !v.empty()) g_set.server_addr = v;
        if (hostui::get("online.server_port", v) && atoi(v.c_str()) > 0) g_set.server_port = atoi(v.c_str());
        // (tests: WWHD_ONLINE_SERVER=<address>[:port] goes through that server)
        if (const char* e = getenv("WWHD_ONLINE_SERVER")) {
            std::string a = e;
            g_set.server = true, g_set.on = true;
            if (const size_t colon = a.rfind(':'); colon != std::string::npos) g_set.server_port = atoi(a.c_str() + colon + 1), a.resize(colon);
            g_set.server_addr = a;
        }
        if (hostui::get("online.notice_accepted", v)) g_set.notice_ok = v == kNoticeVersion;
        if (hostui::get("mod.coop.character", v)) g_set.character = atoi(v.c_str()) & 3;
        // (tests: WWHD_COOP=host[:port] or join:<address>[:port], WWHD_COOP_NAME, WWHD_COOP_TUNIC 0-3)
        if (const char* e = getenv("WWHD_COOP")) {
            std::string s = e;
            g_set.role = s.rfind("join:", 0) == 0;
            if (g_set.role) s = s.substr(5), g_set.addr = s.substr(0, s.find(':'));
            else s = s.substr(std::min(s.size(), (size_t)4));
            if (const size_t colon = s.find(':'); colon != std::string::npos) g_set.port = atoi(s.c_str() + colon + 1);
            g_set.on = true;
        }
        // (tests: the player's acceptance of the privacy notice, which a test run cannot click)
        if (const char* e = getenv("WWHD_COOP_LOOPBACK"); e && atoi(e) != 0) g_set.loopback = true, g_set.server = false;
        if (const char* e = getenv("WWHD_COOP_NOTICE_OK")) g_set.notice_ok = atoi(e) != 0;
        if (const char* e = getenv("WWHD_COOP_NAME")) g_set.name = e;
        if (const char* e = getenv("WWHD_COOP_STAY_TOGETHER")) g_set.stay_together = atoi(e) != 0;
        if (const char* e = getenv("WWHD_COOP_STRANGERS")) g_set.strangers = atoi(e) == 1;  // (1: see-through)
        if (const char* e = getenv("WWHD_COOP_TUNIC")) g_set.tunic = atoi(e) & 3;
        if (const char* e = getenv("WWHD_COOP_VOICE")) g_set.voice = atoi(e) != 0;
        if (const char* e = getenv("WWHD_CHARACTER")) g_set.character = atoi(e) & 3;
        if (!server_options()) g_set.server = false;  // (direct play only)
        if (!getenv("WWHD_COOP_TUNIC") && !hostui::get("mod.coop.tunic", v)) g_set.tunic = g_set.role;  // host green, a guest red
    }
    return g_set;
}

// "stay together": through a server in a party the party's switch, else this game's setting
bool together() { return net::party_flag(net::kStayTogether, settings().stay_together); }

void set_settings(const Settings& s) {
    settings();
    std::lock_guard<std::mutex> lk(g_mu);
    // (a session restarts only for what it was started with: not the character or voice chat)
    if (s.role != g_set.role || s.addr != g_set.addr || s.port != g_set.port || s.name != g_set.name || s.tunic != g_set.tunic ||
        s.server != g_set.server || s.loopback != g_set.loopback || s.server_addr != g_set.server_addr || s.server_port != g_set.server_port ||
        s.on != g_set.on || (s.role == 1 && s.join_code != g_set.join_code))  // (switched on again: a session given up on is tried again)
        g_set_gen++;
    g_set = s;
}

void retry() {
    settings();
    std::lock_guard<std::mutex> lk(g_mu);
    g_set_gen++;
}

void save_settings(const Settings& s) {
    set_settings(s);
    if (s.loopback) return;  // "Play on this computer": that session's settings are not the player's choices
    hostui::set("mod.coop.voice", s.voice ? "1" : "0"), hostui::set("mod.coop.ptt", s.ptt ? "1" : "0");
    hostui::set("mod.coop.enabled", s.on ? "1" : "0");
    hostui::set("online.notice_accepted", s.notice_ok ? kNoticeVersion : "");
    hostui::set("mod.coop.choice", std::to_string(s.role));
    hostui::set("mod.coop.addr", s.addr), hostui::set("mod.coop.port", std::to_string(s.port));
    hostui::set("mod.coop.name", s.name), hostui::set("mod.coop.tunic", std::to_string(s.tunic));
    hostui::set("mod.coop.stay_together", s.stay_together ? "1" : "0");
    hostui::set("mod.coop.code", s.code), hostui::set("mod.coop.join_code", s.join_code);
    hostui::set("mod.coop.internet", s.internet ? "1" : "0");
    hostui::set("online.strangers", std::to_string(s.strangers));
    hostui::set("online.radar", s.radar ? "1" : "0");
    hostui::set("online.chart_party", s.chart_party ? "1" : "0");
    hostui::set("online.chart_others", s.chart_others ? "1" : "0");
    hostui::set("online.chat_party", s.chat_party ? "1" : "0");
    hostui::set("online.chat_global", s.chat_global ? "1" : "0");
    hostui::set("online.pvp_sea", s.pvp_sea ? "1" : "0");
    hostui::set("online.server", s.server ? "1" : "0");
    hostui::set("online.server_addr", s.server_addr), hostui::set("online.server_port", std::to_string(s.server_port));
}

const char* status() { return g_status.c_str(); }
bool shown_at(int id, float out[3], int16_t* yaw) {
    if (id < 0 || id >= net::kMaxPlayers || id == net::my_id() || !g_remote[id].shown) return false;
    memcpy(out, g_remote[id].at, 12);
    if (yaw) *yaw = g_remote[id].yaw;
    return true;
}
bool host() { return net::role() == net::Role::kHost; }
bool guest() { return net::role() == net::Role::kGuest && net::my_id() != 0; }

bool place(int id, float out[3]) {
    if (id < 0 || id >= net::kMaxPlayers || !g_remote[id].shown || !net::member(id)) return false;  // (strangers: puppets only)
    memcpy(out, g_remote[id].at, 12);
    return true;
}

void nearest(const float at[3], uint32_t link, int& target, float out[3]) {
    const int me = net::role() == net::Role::kOff ? 0 : net::my_id();
    auto where = [&](int id, float p[3]) {
        if (id == me) return p[0] = f32(link + kPos), p[1] = f32(link + kPos + 4), p[2] = f32(link + kPos + 8), true;
        return id >= 0 && id < net::kMaxPlayers && g_remote[id].shown && net::member(id) && (memcpy(p, g_remote[id].at, 12), true);
    };
    auto dist = [&](const float p[3]) { return std::hypot(p[0] - at[0], p[2] - at[2]); };
    float p[3], best[3];
    int pick = -1;
    for (int id = 0; id < net::kMaxPlayers; id++)
        if (where(id, p) && (pick < 0 || dist(p) < dist(best))) pick = id, memcpy(best, p, 12);
    if (pick < 0) pick = me, where(me, best);
    if (float cur[3]; target != pick && where(target, cur) && dist(best) > 0.7f * dist(cur)) pick = target, memcpy(best, cur, 12);
    target = pick;
    memcpy(out, best, 12);
}

// the Wind Waker's sounds as a player conducts (JAIZelInst, d_a_player_tact.inc: judge's beat pulses and metronome,
// metronomePlay's drone and upbeat, melodyPlay's song once it is matched); started with no place, so they go to the
// others as if at his head (the conductor's own menu sounds, seStartSystem's, stay his)
bool tact_sound(uint32_t id) {
    return (id >= 0x887 && id <= 0x895) || id == 0x8ED || id == 0x8EE || id == 0x2868 || id == 0x2880 || id == 0x2881;
}
bool sound_started(Cpu* c) {
    const uint32_t link = ld32(kPlay + inf::kLink), pos = c->r[5];
    if (link && !pos && tact_sound(c->r[4]) && net::role() != net::Role::kOff && g_sounds_out.size() < 32) {
        Sound sd{c->r[4], c->r[6], c->r[7], c->r[8], {}, {0, 100, 0}};
        for (int k = 0; k < 4; k++) sd.f[k] = (float)c->f[k + 1].ps0;
        g_sounds_out.push_back(sd);
        return true;
    }
    if (!link || pos < link || pos >= link + py::kSize) return true;  // (a place in daPy_lk_c)
    if (net::role() != net::Role::kOff && g_sounds_out.size() < 32) {  // (as Link's: each game says it as that player's character)
        Sound sd{c->r[4], c->r[6], c->r[7], c->r[8], {}, {}};
        for (int k = 0; k < 4; k++) sd.f[k] = (float)c->f[k + 1].ps0;
        for (int k = 0; k < 3; k++) sd.off[k] = f32(pos + 4 * k) - f32(link + kPos + 4 * k);
        g_sounds_out.push_back(sd);
    }
    return (c->r[4] = char_voice(c->r[4], own_char())) != 0;
}

// (the host's world arrived: not the Quest Log the guest picked to have it loaded into, whose Link comes first)
bool arrived() { return host() || (guest() && (!together() || g_join_load == 2)); }

bool take_deck_drop(float local[3]) {
    if (!g_deck_drop || !arrived()) return false;
    g_deck_drop = false;
    memcpy(local, g_deck, 12);
    return true;
}

std::vector<WorldMsg> take_world() { return std::move(g_world); }

bool host_state(Kind k, std::string& a, std::string& b, float& t) { return state_of(0, k, a, b, t); }

int owner(const char stage[8], int room) {
    for (const Area& a : g_owners) if (!memcmp(a.stage, stage, 8) && a.room == room) return a.owner;
    return -1;
}

bool anyone_in(const char stage[8]) {
    return std::any_of(g_owners.begin(), g_owners.end(), [&](const Area& a) { return !memcmp(a.stage, stage, 8); });
}

bool state_of(int from, Kind k, std::string& a, std::string& b, float& t) {
    if (from < 0 || from >= net::kMaxPlayers || k >= kKinds) return false;
    const auto& q = g_state[from][k];
    if (q.empty()) return false;
    const uint32_t rt = g_remote[from].clock.shown(net::now_ms());
    a = b = q.back().second, t = 0;
    for (size_t i = 1; i < q.size(); i++)
        if ((int32_t)(rt - q[i].first) <= 0) {
            a = q[i - 1].second, b = q[i].second;
            t = std::clamp((float)(int32_t)(rt - q[i - 1].first) / (float)(q[i].first - q[i - 1].first), 0.f, 1.f);
            return true;
        }
    if (q.size() >= 2) {  // late: on past the newest for a while (t over 1)
        const auto &p = q[q.size() - 2], &n = q.back();
        a = p.second, t = 1 + (float)std::min<int32_t>((int32_t)(rt - n.first), kReach) / (float)std::max<int32_t>(1, (int32_t)(n.first - p.first));
    }
    return true;
}

void poll(Cpu* c, bool on) {
    local::tick();
    uint32_t &gen = g_gen, &failed = g_failed;
    Settings s = settings();
    uint32_t want_gen;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        static int role = -1;
        if (role != s.role) role = s.role, g_set_gen++;
        want_gen = g_set_gen;
    }
    // test aid: WWHD_COOP_SHOT=<file>: a screenshot when that file appears (a test driver touches it), then it is removed
    if (static const char* shot = getenv("WWHD_COOP_SHOT"); shot && remove(shot) == 0) screenshot::request(), mods::trace("coop: shot");
    const std::string stage = stage_now();
    const bool title = stage.empty() || stage == "sea_T" || stage == "Name";
    if (static bool was = true; title != was && (was = title)) mods::trace("coop: at the title");
    // the guest's own Quest Logs again: offline, or at the title with no host's world (a guest that went back to it stays
    // online, and may even lead the party now)
    if (title && (net::role() == net::Role::kOff || g_join_load == 0)) hlefs::g_block_saves = false;
    // test aid WWHD_COOP_TEST_RECONNECT=<every s>[:<away s>]: every so often this game goes offline (the session stopped
    // as switching online off stops it) and, <away s> (5) later, online again (soak tests: disconnect and reconnect)
    if (static float every = -1, away = 5; every != 0 && on) {
        if (every < 0) {
            every = 0;
            if (const char* e = getenv("WWHD_COOP_TEST_RECONNECT")) sscanf(e, "%f:%f", &every, &away);
        }
        static uint32_t since = 0, gone = 0;
        const uint32_t t = net::now_ms();
        if (every > 0 && !gone && net::role() != net::Role::kOff) {
            if (!since) since = t;
            if (t - since >= (uint32_t)(every * 1000)) gone = t, mods::trace("coop: test: offline");
        }
        if (gone && t - gone < (uint32_t)(away * 1000)) on = false;
        else if (gone) gone = 0, since = t, mods::trace("coop: test: online again");
    }
    if (net::role() != net::Role::kOff && (!on || gen != want_gen)) {  // switched off, or other settings
        const bool was = guest();
        net::stop(nullptr);
        for (Remote& r : g_remote) r = Remote{};
        for (int i = 0; i < kPuppets; i++) release(i);
        deck::clear(c);  // (C16: no friend's deck without the session)
        if (was && together()) g_back = "You left the host's game";
        else if (was) hlefs::g_block_saves = false, g_was_guest = false;
    }
    if (!g_back.empty()) {
        back_to_title(g_back);
        g_back.clear(), g_was_guest = false, g_deck_drop = false, g_door = Door{}, g_join_load = 0;
        g_join_wait = 0;
    }
    // opt-in: no socket, no packet before the player has switched online on and accepted the privacy notice
    if (on && !s.notice_ok) {
        if (static bool told = false; !told) told = true, mods::trace("coop: not started: the privacy notice is not accepted");
        g_status = "Not started: accept the privacy notice first (other players see your IP address)";
        on = false;
    }
    // voice chat: only when this player has it on, in a direct session
    voice::step(on && s.voice && s.notice_ok && net::role() != net::Role::kOff && !net::via_server(), s.ptt, arrived());
    {  // who may join: as set, also while the session runs (a new code or the internet switch keeps the players in)
        static std::string code;
        static int internet = -1;
        const std::string& want = s.role ? s.join_code : s.code;
        if (want != code || internet != (int)s.internet) code = want, internet = s.internet, net::set_access(code, s.internet);
    }
    if (on && net::role() == net::Role::kOff && failed != want_gen) {
        gen = want_gen;
        std::string why;
        // (C5) this game's gameplay mods: in its hello, and the host's (the party's) set its guests must have
        net::set_hello_mods(modset::encode(modset::current()));
        net::set_hello_check([](const uint8_t* d, size_t n) -> std::string {
            modset::Set theirs;
            if (!modset::decode(d, n, theirs)) return "Your game's mod list could not be read.";
            const auto problems = modset::diff(modset::current(), theirs);
            if (problems.empty()) return "";
            mods::trace("coop: a guest's gameplay mods differ: %s", modset::describe(problems).c_str());
            return "Your mods that change the game differ from the party's: " + modset::describe(problems) + ".";
        });
        net::set_loopback_only(s.loopback);
        if (!(s.server ? net::start_server(s.server_addr, s.server_port, s.name, s.tunic, why)
                       : net::start(s.role ? net::Role::kGuest : net::Role::kHost, s.addr, s.port, s.name, s.tunic, why))) {
            failed = want_gen;
            g_status = "Not started: " + why;
            ss::notice("Online co-op: " + why);
        } else backup_save();
    }
    if (!on && net::role() == net::Role::kOff && g_status.rfind("Not started", 0) != 0) g_status = "Off";
    // test aid: WWHD_COOP_TEST_USE_PARTY_MODS=1: refused for its gameplay mods, this game takes the party's set (as the
    // Online page's "Use the party's mods" does) and connects again (C5)
    if (static const bool use_party = getenv("WWHD_COOP_TEST_USE_PARTY_MODS") != nullptr; use_party && (net::role() == net::Role::kOff || net::via_server()))
        if (const std::string got = net::refused_mods(); !got.empty()) {
            static std::string done;
            modset::Set party;
            if (got != done && modset::decode((const uint8_t*)got.data(), got.size(), party)) {
                done = got;
                bool restart = false;
                std::string why;
                const bool ok = modset::use(party, restart, why);
                mods::trace("coop: test: the party's mods taken: %s%s", ok ? "yes" : why.c_str(), restart ? " (a restart needed)" : "");
                if (ok && !restart) {
                    if (net::role() != net::Role::kOff) net::stop("your mods changed: connecting again");  // (a server: the new list goes in the next hello)
                    retry();
                }
            }
        }
    if (net::role() == net::Role::kOff) {
        progress::stop();
        for (int id = 0; id < net::kMaxPlayers; id++) forget(id);
        g_asks.clear(), g_cut = Cut{}, g_cut_on.clear();
        std::lock_guard<std::mutex> l(g_mu);
        g_ask_text.clear(), g_ask_said = -1;  // (a question still up closes)
    }
    // test aid WWHD_COOP_TEST_STAY_AT=<s>: this game's "stay together" switched on that long after the session began
    if (static const char* e = getenv("WWHD_COOP_TEST_STAY_AT"); e && net::role() != net::Role::kOff) {
        static const uint32_t since = net::now_ms();
        if (static bool done = false; !done && net::now_ms() - since >= (uint32_t)atoi(e) * 1000) {
            done = true;
            std::lock_guard<std::mutex> l(g_mu);
            g_set.stay_together = true;
            mods::trace("coop: test: stay together switched on");
        }
    }
    net::poll(g_handler);
    chat::step();  // (text chat: the settings followed, its test aids)
    if (static bool told = false; !arrived() || !guest()) told = false;  // (told again at each join: drop-in, C17)
    else if (!told) told = true, net::send(0, net::kArrived, std::string());
    own_tunic(host() ? net::tunic(0) : guest() ? net::tunic(net::my_id()) : -1);
    send_look();
    if (guest() && !g_was_guest && net::tunic(net::my_id()) != s.tunic)
        ss::notice(std::string(kTunics[s.tunic]) + " was taken, you're " + kTunics[net::tunic(net::my_id())]);
    if (guest()) g_was_guest = true;
    // a guest that left the party (or whose party left it) while the session goes on (drop-out, C17): out of the host's
    // world it plays on in its own Quest Log, saves its own, and can be invited again
    else if (g_was_guest && net::role() != net::Role::kOff && g_join_load == 0) {
        hlefs::g_block_saves = false, g_was_guest = false;
        mods::trace("coop: out of the party: playing on here");
    }
    // in a host's world ("stay together") whose host is gone, or whose party this game left: back to the title as the
    // fork did. Also the guest the server makes leader: every guest does the same, and none passes that world on
    if (net::role() != net::Role::kOff && g_back.empty())
        if (const auto lost = guard::world_loss(g_join_load == 2, g_world_of, net::leader_id()); lost != guard::WorldLoss::kNone)
            g_back = lost == guard::WorldLoss::kHostLeft ? "The host left" : "You left the host's game";
    if (net::role() != net::Role::kOff)
        g_status = std::string(net::status()) + (guest() && g_join_total && g_join.size() < g_join_total ? ", loading the host's world" : "");
    else if (!g_back.empty() || failed != want_gen) g_status = net::status();
}

bool hud_hidden() { return g_hud_hidden.load(std::memory_order_relaxed); }

void go_to(int id) { g_go_to = id; }
int nearest_stranger() {
    const uint32_t link = ld32(kPlay + inf::kLink);
    if (link < 0x10000000u) return -1;
    int best = -1;
    float d = 1e30f;
    for (int id = 0; id < net::kMaxPlayers; id++) {
        const Remote& r = g_remote[id];
        if (id == net::my_id() || !r.shown || net::member(id)) continue;
        const float e = std::hypot(r.at[0] - f32(link + kPos), r.at[2] - f32(link + kPos + 8));
        if (e < d) d = e, best = id;
    }
    return best;
}


// ---- sails (the boat's cloth, daGrid_c): a friend's sail on their boat here
// The King of Red Lions' sail is an actor of its own (daGrid_c, made by the boat), a cloth the boat places at its mast
// each step and draws through its own packet: no model, so a pose's models never carried it and a friend's boat sailed
// here bare. Each sailing puppet now gets a sail of its own, placed each step as the friend's boat places theirs (its
// place in the boat's frame, angles, height and furl come with the pose). The cloth reads the one boat it knows (its
// l_ship: this game's own) for the sail's angle and whether it is up, in its execute and its draw; around those two,
// for a friend's sail, this game's boat carries the friend's values (put back right after).
// A friend's sail needs this game's own boat: the cloth's constructor takes its texture from the "Ship" archive, which
// only a boat holds loaded (none in a dungeon: a null resource, a crash), and l_ship keeps pointing at the last boat
// after it is gone. So the boat is looked for, and the sail made with one boat goes with it (a stage change).
namespace {
constexpr uint32_t kShipStateFlag = 0x644, kShipSailOn = 0x200, kShipSailAngle = 0x64C, kShipGridId = 0x6F8;  // daShip_c (wwhd_src)
constexpr uint32_t kGridAngle = 0x320, kGridScaleY = 0x334, kGridFurl = 0x2B78;  // fopAc_ac_c current.angle, scale.y; daGrid_c::furl
const uint32_t kLShip = GD(0x1046438C);  // d_a_grid's l_ship (gridCreate sets it: this game's boat)
uint32_t g_sail[net::kMaxPlayers];        // each puppet's sail (process id; 0 none)
uint32_t g_sail_boat[net::kMaxPlayers];   // and this game's boat it was made with (process id)
Pose::Sail g_sail_state[net::kMaxPlayers];
int16_t g_grid_proc = -1;                 // daGrid_c's process name here (from this game's own sail)
uint32_t by_id(Cpu* c, uint32_t id) { return id && id != ~0u ? guest_call(c, GC(0x025DE50C), {id}) : 0; }  // fopAcM_SearchByID

// this game's own boat now (its process id; 0 none), found as gridCreate finds it
uint32_t own_boat(Cpu* c) {
    static const uint32_t name = mem::host_alloc(2);
    st16(name, 0xA5);  // PROC_SHIP
    const uint32_t ship = guest_call(c, GC(0x025D5218), {GC(0x025E121C), name});  // fopAcIt_Judge(fpcSch_JudgeForPName)
    return ship ? ld32(ship + 4) : 0;
}

void sail_out(Cpu* c, uint32_t ship, Pose& me) {
    const uint32_t grid = by_id(c, ld32(ship + kShipGridId));
    if (!grid) return;
    g_grid_proc = (int16_t)ld16(grid + 8);
    const double t = (int16_t)ld16(ship + kAngleY) * M_PI / 32768;
    const float dx = f32(grid + kPos) - f32(ship + kPos), dy = f32(grid + kPos + 4) - f32(ship + kPos + 4), dz = f32(grid + kPos + 8) - f32(ship + kPos + 8);
    const float lx = dx * (float)cos(t) - dz * (float)sin(t), lz = dx * (float)sin(t) + dz * (float)cos(t);
    auto s16 = [](float v) { return (int16_t)std::clamp(std::lround(v), -32767l, 32767l); };
    Pose::Sail& sl = me.sail;
    sl.rel[0] = s16(lx), sl.rel[1] = s16(dy), sl.rel[2] = s16(lz);
    sl.angle[0] = (int16_t)ld16(grid + kGridAngle), sl.angle[1] = (int16_t)(ld16(grid + kGridAngle + 2) - ld16(ship + kAngleY));
    sl.angle[2] = (int16_t)ld16(grid + kGridAngle + 4);
    sl.scale_y = (uint8_t)std::clamp(std::lround(f32(grid + kGridScaleY) * 100), 0l, 255l);
    sl.furl = (uint8_t)std::clamp(std::lround(f32(grid + kGridFurl) * 255), 0l, 255l);
    sl.sail_angle = (int16_t)ld16(ship + kShipSailAngle), sl.on = (ld32(ship + kShipStateFlag) & kShipSailOn) ? 1 : 0;
}

void sail_drop(Cpu* c, int id) {
    if (const uint32_t a = by_id(c, g_sail[id])) guest_call(c, GC(0x025D57E4), {ld32(a + 4)});  // fopAcM_delete
    if (g_sail[id]) mods::trace("coop: player %d's sail taken away", id);
    g_sail[id] = 0;
}

// puppet id's sail this step: p its pose as shown (sailing), or none (no sail)
void sail_show(Cpu* c, int id, uint32_t link, const Pose* p) {
    if (g_grid_proc < 0)
        if (const uint32_t ship = ld32(kPlay + inf::kShip); ship >= 0x10000000u)
            if (const uint32_t grid = by_id(c, ld32(ship + kShipGridId))) g_grid_proc = (int16_t)ld16(grid + 8);
    const uint32_t boat = p || g_sail[id] ? own_boat(c) : 0;
    if (g_sail[id] && (!p || boat != g_sail_boat[id])) sail_drop(c, id);
    if (!p || !boat || g_grid_proc < 0) return;
    const double t = p->boat_yaw * M_PI / 32768;
    const Pose::Sail& sl = p->sail;
    const float at[3] = {p->boat[0] + sl.rel[0] * (float)cos(t) + sl.rel[2] * (float)sin(t), p->boat[1] + sl.rel[1],
                         p->boat[2] - sl.rel[0] * (float)sin(t) + sl.rel[2] * (float)cos(t)};
    uint32_t a = by_id(c, g_sail[id]);
    if (!a && g_sail[id] == 0) {
        static const uint32_t buf = mem::host_alloc(0x30);  // pos +0, angle +0x10, scale +0x20
        for (int e = 0; e < 3; e++) stf32(buf + 4 * e, at[e]), stf32(buf + 0x20 + 4 * e, 1.f);
        for (int e = 0; e < 3; e++) st16(buf + 0x10 + 2 * e, 0);
        const uint32_t layer = guest_call(c, GC(0x025DED64));  // (made in Link's process layer, as the others' items)
        guest_call(c, GC(0x025DEAB4), {ld32(link + 0x2C)});
        g_sail[id] = guest_call(c, GC(0x025D5834), {(uint32_t)(uint16_t)g_grid_proc, 1, buf, 0xFFFFFFFF, buf + 0x10, buf + 0x20, 0, 0});
        guest_call(c, GC(0x025DEAB4), {layer});
        g_sail_boat[id] = boat;
        mods::trace("coop: player %d's sail made (%08X)", id, g_sail[id]);
        return;
    }
    if (!a) return;  // (being made)
    g_sail_state[id] = sl;
    for (int e = 0; e < 3; e++) stf32(a + kPos + 4 * e, at[e]);
    st16(a + kGridAngle, (uint16_t)sl.angle[0]), st16(a + kGridAngle + 2, (uint16_t)(sl.angle[1] + p->boat_yaw)), st16(a + kGridAngle + 4, (uint16_t)sl.angle[2]);
    stf32(a + kGridScaleY, sl.scale_y / 100.f), stf32(a + kGridFurl, sl.furl / 255.f);
}
}  // namespace

bool sail_swap(uint32_t actor, bool begin) {
    static uint32_t saved_flag = 0;
    static uint16_t saved_angle = 0;
    static int on = -1;
    const uint32_t ship = ld32(kLShip);
    if (!ship || net::role() == net::Role::kOff) return false;
    if (!begin) {
        if (on < 0) return false;
        st32(ship + kShipStateFlag, saved_flag), st16(ship + kShipSailAngle, saved_angle), on = -1;
        return true;
    }
    const uint32_t id = ld32(actor + 4);
    for (int i = 0; i < net::kMaxPlayers; i++)
        if (g_sail[i] && g_sail[i] == id) {
            saved_flag = ld32(ship + kShipStateFlag), saved_angle = ld16(ship + kShipSailAngle), on = i;
            st32(ship + kShipStateFlag, (saved_flag & ~kShipSailOn) | (g_sail_state[i].on ? kShipSailOn : 0));
            st16(ship + kShipSailAngle, (uint16_t)g_sail_state[i].sail_angle);
            return true;
        }
    return false;
}

void step(Cpu* c, uint32_t link, uint32_t hull, bool aboard) {
    if (link != g_hud_link) g_hud_hidden = false;  // (playing again)
    if (net::role() == net::Role::kOff) {  // (C16: no friend's deck without the session; no friend's sail)
        for (int id = 0; id < net::kMaxPlayers; id++) if (g_sail[id]) sail_drop(c, id);
        return deck::clear(c);
    }
    // this game's pose out (on Tetra's ship's deck, or the craft's: in its frame)
    Pose me;
    const float at[3] = {f32(link + kPos), f32(link + kPos + 4), f32(link + kPos + 8)};
    const bool on_deck = hull && aboard;
    const uint32_t ship = ld32(kPlay + inf::kShip), proc = ld32(link + py::mCurProc);  // dComIfGp_getShipActor, daPy_lk_c::mCurProc
    const bool sailing = ship >= 0x10000000 && proc >= 0x86 && proc <= 0x91 && proc != 0x90;  // (SHIP_READY..SHIP_RESTART)
    const int deck_of = deck::standing_on(link);
    static int deck_was = -1;
    if (own_pose(me)) {
        if (on_deck) {
            to_local(hull, me.pos, me.pos);
            me.yaw = (int16_t)(me.yaw - (int16_t)ld16(hull + kAngleY)), me.flags |= 1;
        }
        if (sailing) {  // (C16: his boat's place, for a friend standing on it)
            for (int e = 0; e < 3; e++) me.boat[e] = f32(ship + kPos + 4 * e);
            me.boat_yaw = (int16_t)ld16(ship + kAngleY), me.flags |= kSailing;
            sail_out(c, ship, me);
        }
        float at[3];
        int16_t yaw;
        if (!on_deck && !sailing && deck_of >= 0 && deck::frame(deck_of, at, yaw)) {  // on a friend's boat: in its frame
            net::put_pose_place(me.pos);  // (the server's interest: where Link is in the world)
            frame_to_local(at, yaw, me.pos, me.pos);
            me.yaw = (int16_t)(me.yaw - yaw), me.flags |= kOnFriend, me.deck_of = (uint8_t)deck_of;
            if (deck_was != deck_of) deck_was = deck_of, mods::trace("coop: standing on %d's deck at %.0f %.0f %.0f", deck_of, me.pos[0], me.pos[1], me.pos[2]);
        } else if (deck_was != -1) deck_was = -1, mods::trace("coop: off the deck");
        if (static bool told = false; sailing != told) told = sailing, mods::trace("coop: %s", sailing ? "sailing" : "not sailing");
        // test aid: WWHD_COOP_TEST_DRIFT=<units a step>,<seconds>: while sailing, this game's boat is held where it began
        // and, after that many seconds, goes straight ahead that fast (a friend sailing steadily, without the controls);
        // 0 units: let go then, the game sailing it (its sail is up in sea_boat.wwstate)
        static float drift = -2, drift_after = 0, anchor[3];
        static uint32_t sail_since = 0, steps = 0;
        if (drift == -2) drift = -1, sscanf(getenv("WWHD_COOP_TEST_DRIFT") ? getenv("WWHD_COOP_TEST_DRIFT") : "", "%f,%f", &drift, &drift_after);
        if (!sailing) sail_since = 0;
        else if (!sail_since) sail_since = net::now_ms(), steps = 0, anchor[0] = f32(ship + kPos), anchor[1] = f32(ship + kPos + 4), anchor[2] = f32(ship + kPos + 8);
        // (a speed of 0 after the hold: the boat let go then, sailing on by itself as the game sails it)
        const bool held = now_ms_since(sail_since) < (uint32_t)(drift_after * 1000);
        if (sailing && drift >= 0 && (held || drift > 0)) {
            const double t = (int16_t)ld16(ship + kAngleY) * M_PI / 32768;
            const float d = held ? 0 : drift * (float)++steps;
            stf32(ship + kPos, anchor[0] + d * (float)sin(t)), stf32(ship + kPos + 8, anchor[2] + d * (float)cos(t));
        }
        if (static uint32_t n = 0; ++n % 150 == 0 && (sailing || deck_of >= 0))
            mods::trace("coop: at %.0f %.0f %.0f%s%s (boat %.0f %.0f %.0f)", f32(link + kPos), f32(link + kPos + 4), f32(link + kPos + 8),
                        sailing ? ", sailing" : "", deck_of >= 0 ? ", on a friend's deck" : "", me.boat[0], me.boat[1], me.boat[2]);
        std::string b;
        pack(me, b);
        net::put_state(kPose, b);
    }
    if (const std::vector<Effect> fx = take_effects(); !fx.empty())
        net::send(-1, net::kEffect, std::string((const char*)fx.data(), fx.size() * sizeof(Effect)));
    if (!g_sounds_out.empty())
        net::send(-1, net::kSound, std::string((const char*)g_sounds_out.data(), g_sounds_out.size() * sizeof(Sound))), g_sounds_out.clear();
    progress::step(c, arrived());
    // who runs each place's monsters (owner()): the host where it is; elsewhere the player there longest, kept while they
    // stay (Valheim's way: no handing over mid-fight to whoever comes nearer). Sent to the guests as it changes, and every
    // 3 s for those who joined since
    // (through a server in a party: the server names each place's runner, the same table on every member, X2)
    std::vector<net::Runner> served;
    if (net::server_runners(served)) {
        g_owners.clear();
        for (const net::Runner& r : served) {
            Area a{};
            memcpy(a.stage, r.stage, 8), a.room = r.room, a.owner = (uint8_t)r.slot;
            g_owners.push_back(a);
        }
    } else if (host()) {
        struct Here { char stage[8]; int8_t room; uint32_t since; bool in; };
        static Here here[net::kMaxPlayers];
        const uint32_t now = net::now_ms();
        for (int id = 0; id < net::kMaxPlayers; id++) {
            const Remote& r = g_remote[id];
            const Pose* p = id && net::member(id) && !r.poses.empty() && now - r.heard < (uint32_t)kStale ? &r.poses.back().second : nullptr;
            Here& h = here[id];
            if (id && !p) { h.in = false; continue; }
            char st[8];
            if (p) memcpy(st, p->stage, 8);
            else clean_stage(mem::ptr(kStage), st);
            const int8_t rm = p ? p->room : (int8_t)ld8(link + kRoom);
            if (!h.in || memcmp(h.stage, st, 8) || h.room != rm) memcpy(h.stage, st, 8), h.room = rm, h.since = now;
            h.in = true;
        }
        std::vector<Area> next;
        for (int id = 0; id < net::kMaxPlayers; id++) {
            auto same = [&](const Area& a, int p) { return here[p].in && !memcmp(here[p].stage, a.stage, 8) && here[p].room == a.room; };
            if (!here[id].in || std::any_of(next.begin(), next.end(), [&](const Area& a) { return same(a, id); })) continue;
            Area a{};
            memcpy(a.stage, here[id].stage, 8), a.room = here[id].room;
            const int was = owner(a.stage, a.room);
            int first = id;
            for (int p = id; p < net::kMaxPlayers; p++) if (same(a, p) && here[p].since < here[first].since) first = p;
            a.owner = (uint8_t)(same(a, 0) ? 0 : was >= 0 && same(a, was) ? was : first);
            next.push_back(a);
        }
        static uint32_t sent = 0;
        const bool changed = next.size() != g_owners.size() ||
                             !std::equal(next.begin(), next.end(), g_owners.begin(), [](const Area& x, const Area& y) {
                                 return !memcmp(x.stage, y.stage, 8) && x.room == y.room && x.owner == y.owner;
                             });
        g_owners = std::move(next);
        if (changed || now - sent > 3000) {
            std::string b;
            for (const Area& a : g_owners) b.append(a.stage, 8), b += (char)a.room, b += (char)a.owner;
            net::send(-1, net::kOwner, b), sent = now;
        }
    }
    // the host's story moments: an event (dComIfGp_event_runCheck) of 3 s or more that set story bits (dSv_event_c) or
    // changed the stage: each guest elsewhere (another stage or room, or over 1500 away) is brought beside the host
    // afterwards, by the host's world sent again as at the join (Asad's rule: guests are pulled to the host; a shared
    // cutscene itself is not played on the guests). Talking, chests and doors are shorter or set no story bits
    if (host()) {
        static bool ev_was = false;
        static uint32_t ev_steps = 0;
        static std::string ev_bits, ev_stage;
        const uint32_t sv = ld32(GD(0x101F84DC)) + 0x20;  // dSv_info_c (savestate.cpp)
        const auto bits = [&] { return std::string((const char*)mem::ptr(sv + layout::sv::kEvent), layout::sv::kEventSize); };
        const bool ev = ld8(kPlay + kEvMode) != 0;  // dEvt_control_c mode (savestate.cpp kEventRun)
        static int16_t ev_seen = -1;  // (the event last looked at: one leads into another without the mode dropping)
        static bool ev_cut = false;
        if (ev && !ev_was) ev_steps = 0, ev_bits = bits(), ev_stage = stage_now(), ev_seen = -1, ev_cut = false;
        if (!ev && ev_was && ev_cut) net::send(-1, net::kCutscene, std::string(9, '\0'));  // (over)
        if (ev) ev_steps++;
        // a cutscene: to the guests, who play it where they are in the same stage and room
        if (uint32_t kind = 0; ev && (int16_t)ld16(kPlay + kEvId) != ev_seen) {
            const std::string name = event_now(c, &kind);
            if (!name.empty()) {
                ev_seen = (int16_t)ld16(kPlay + kEvId);
                mods::trace("coop: the host plays event %s (kind %u)", name.c_str(), kind);
                if (!personal(name) && (kind == 3 || !generic(name))) {
                    ev_cut = true;
                    std::string b(8, '\0');
                    clean_stage(mem::ptr(kStage), &b[0]);
                    b += (char)ld8(link + kRoom), b += name;
                    net::send(-1, net::kCutscene, b);
                    mods::trace("coop: the host's cutscene %s: to the guests", name.c_str());
                }
            }
        }
        if (together() && !ev && ev_was && ev_steps >= 90 && (bits() != ev_bits || stage_now() != ev_stage)) {
            const std::string here = stage_now();
            const int8_t my_room = (int8_t)ld8(link + kRoom);
            for (int id = 1; id < net::kMaxPlayers; id++) {
                if (!net::member(id) || std::find(g_send_join.begin(), g_send_join.end(), id) != g_send_join.end()) continue;
                const Remote& r = g_remote[id];
                const Pose* p = r.poses.empty() ? nullptr : &r.poses.back().second;
                const bool here_near = p && !strncmp(p->stage, here.c_str(), 8) && p->room == my_room && !(p->flags & (kOnDeck | kOnFriend)) &&
                                  std::hypot(p->pos[0] - at[0], p->pos[2] - at[2]) < 1500;
                if (here_near) continue;
                g_send_join.push_back(id);
                mods::trace("coop: a story moment (%u steps) over: player %d brought here", ev_steps, id);
            }
        }
        ev_was = ev;
    }
    // "Go to" a player: on their spot, facing as they do, by a warp; one on a ship's deck is in her
    // frame, not taken to
    // (test aid: WWHD_COOP_GOTO=<player>@<seconds>: the menu's button, that long after joining)
    if (static const char* e = getenv("WWHD_COOP_GOTO"); e && arrived()) {
        static uint32_t since = net::now_ms();
        static bool done = false;
        int who = -1; float secs = 0;
        if (!done && sscanf(e, "%d@%f", &who, &secs) == 2 && now_ms_since(since) >= (uint32_t)(secs * 1000)) done = true, g_go_to = who;
    }
    if (const int id = g_go_to.exchange(-1); id >= 0 && id < net::kMaxPlayers && id != net::my_id() && net::member(id)) {
        const Remote& r = g_remote[id];
        std::string why;
        net::Place pl;
        if (!net::connected(id) || r.poses.empty()) why = "not playing yet";
        // (a mid pose: its stage and room from the party report. The warp needs the place the position is in: a stage
        // or room that is not the position's never finishes loading, the screen dark; so only a place known, fresh and
        // settled, with no far jump since it came)
        else if (r.mid_last && (!net::member_place(id, pl) || pl.age_ms > 3000 || pl.settled_ms < 1500 ||
                                strncmp(pl.stage, r.poses.back().second.stage, 8) ||
                                (r.jump_ms && now_ms_since(r.jump_ms) < 2500 && pl.settled_ms > now_ms_since(r.jump_ms))))
            why = "they are on their way somewhere; try again in a moment";
        else if (r.poses.back().second.flags & kOnDeck) why = "on a ship's deck";
        else if (r.poses.back().second.flags & kOnFriend) why = "on a friend's boat";
        else if ((r.poses.back().second.flags & kSailing) && id < deck::kDecks) {  // (C16: onto their boat, if it is here)
            const uint32_t proc = ld32(link + py::mCurProc);
            if (proc >= 0x86 && proc <= 0x91) why = "get off your boat first";
            else if (!deck::hop(link, id)) why = "their boat is not near you";
        } else {
            const Pose& p = r.poses.back().second;
            // (on their own spot, a little over it: a spot beside them can be water or a drop, off a pier or a ledge, and
            // a mid pose's height is rounded to 4 units; the two Links push each other apart as they land)
            const float at[3] = {p.pos[0], p.pos[1] + 10, p.pos[2]};
            ss::Warp w;
            w.stage = std::string(p.stage, strnlen(p.stage, 8)), w.room = p.room, w.angle = (uint16_t)p.yaw, w.at_position = true;
            // (at sea the room is the square the place is in, 7 x 7 of 100000 units from -350000, room 1 the first: a
            // room told by a pose can lag or be 0 between squares, and a room that is not the place's never loads)
            if (w.stage == "sea") {
                const int col = (int)std::floor((at[0] + 350000.f) / 100000.f), row = (int)std::floor((at[2] + 350000.f) / 100000.f);
                if (col >= 0 && col < 7 && row >= 0 && row < 7) w.room = 1 + col + 7 * row;
            }
            mods::trace("coop: go to player %d: %s room %d at %.0f %.0f %.0f (%s pose)", id, w.stage.c_str(), w.room, at[0], at[1], at[2],
                        r.mid_last ? "mid" : "near");
            memcpy(w.pos, at, sizeof w.pos);
            ss::request_warp(w, [id](bool ok, const std::string& no) {
                if (!ok) ss::notice("Can't go to " + net::name(id) + ": " + no);
            });
        }
        ss::notice(why.empty() ? "Going to " + net::name(id) : "Can't go to " + net::name(id) + ": " + why);
        mods::trace("coop: go to player %d: %s", id, why.empty() ? "warped" : why.c_str());
    }
    // the host's cutscene, started here where this game is in its stage and room (for 3 s, until it plays)
    if (g_cut.since && guest() && arrived()) {
        const std::string here = event_now(c);
        if (here == g_cut.name) {
            mods::trace("coop: the host's cutscene %s plays here", here.c_str());
            g_cut_on = here, g_cut = Cut{};
        } else if (now_ms_since(g_cut.since) > 3000) {
            mods::trace("coop: the host's cutscene %s: not here (%s)", g_cut.name.c_str(), g_cut.asked ? "it did not start" : "elsewhere or busy");
            g_cut = Cut{};
        } else if (here.empty() && !ld8(kPlay + kEvMode) && !strncmp(g_cut.stage, (const char*)mem::ptr(kStage), 8) &&
                   (g_cut.room == (int8_t)ld8(link + kRoom) || (host_near(link) && room_loaded(g_cut.room)))) {
            static const uint32_t name = mem::host_alloc(40);
            for (size_t i = 0; i <= g_cut.name.size(); i++) st8(name + i, i < g_cut.name.size() ? (uint8_t)g_cut.name[i] : 0);
            guest_call(c, GC(0x025D77DC), {link, name, 1, 0xFFFF});
            g_cut.asked = true;
        }
    }
    if (!g_cut_on.empty() && event_now(c) != g_cut_on) g_cut_on.clear();  // (over here too)
    if (!g_cut_on.empty() && g_cut_over && ld8(kPlay + inf::kMesgStatus)) g_cut_over = net::now_ms();  // (dComIfGp_getMesgStatus)
    if (!g_cut_on.empty() && g_cut_over && now_ms_since(g_cut_over) > 10000) {
        mods::trace("coop: the host's cutscene %s is over there, not here: back beside the host", g_cut_on.c_str());
        net::send(0, net::kDown, std::string());
        g_cut_on.clear(), g_cut_over = 0;
    }
    // doors: the guest's held stage change, made once let in (or the host has gone in); refused or unanswered, back
    // beside the host
    if (const Remote& h = g_remote[0]; g_door.held && !h.poses.empty() && !memcmp(h.poses.back().second.stage, g_door.stage, 8))
        g_door.go = true;
    if (g_door.held && !g_door.go && now_ms_since(g_door.since) >= kDoorWait) {
        g_door.held = false, g_door_refused = net::now_ms();
        memcpy(g_door_refused_stage, g_door.stage, 8);
        net::send(0, net::kDown, std::string());
        ss::notice("Not let in: back beside " + net::name(0));
        mods::trace("coop: not let into %.8s: back beside the host", g_door.stage);
    }
    if (g_door.held && g_door.go) {
        const Door d = g_door;
        g_door = Door{};
        double keep = c->f[1].ps0;
        c->f[1].ps0 = d.f1;
        g_door.go = true;  // (the hook lets it through)
        guest_call(c, GC(0x0252012C), {d.r[0], d.r[1], d.r[2], d.r[3], d.r[4], d.r[5], d.r[6]});
        g_door.go = false, c->f[1].ps0 = keep;
        mods::trace("coop: let into %.8s", d.stage);
    }
    // the host: the first question on its panel while none is open, the answer sent
    if (host()) {
        int said;
        uint32_t said_no;
        { std::lock_guard<std::mutex> l(g_mu); said = g_ask_said, said_no = g_ask_said_no, g_ask_said = -1; }
        if (said >= 0 && !g_asks.empty() && g_asks.front().no == said_no) {
            const Ask& a = g_asks.front();
            net::send(a.from, net::kDoorAnswer, a.stage + (char)said);
            mods::trace("coop: player %d %s into %.8s", a.from, said ? "let" : "not let", a.stage.c_str());
            g_asks.pop_front();
        }
        // no longer asked: the guest gone, the host there itself, or the guest's 30 s over (it is on its way back)
        while (!g_asks.empty() && (!net::connected(g_asks.front().from) || !strncmp(g_asks.front().stage.c_str(), stage_now().c_str(), 8) ||
                                   now_ms_since(g_asks.front().at) > kDoorWait)) {
            g_asks.pop_front();
            std::lock_guard<std::mutex> l(g_mu);
            g_ask_text.clear();
        }
        if (!g_asks.empty() && !overlay::captures()) {
            const Ask& a = g_asks.front();
            std::lock_guard<std::mutex> l(g_mu);
            g_ask_text = net::name(a.from) + " wants to go into " + ss::area_name(a.stage.c_str()), g_ask_no = a.no;
            overlay::show_panel(door_draw);
        }
    }
    // falling (Asad's rule: a guest comes back beside the host; the host falling is a Game Over for everyone): a guest's
    // Link with no health for 45 steps (a fairy in a bottle revives sooner) tells the host, which sends its world again;
    // the host's own fall: once it plays again (a new Link after the Game Over), every guest is brought to it
    if (together()) {
        const uint16_t life = ld16(ld32(GD(0x101F84DC)) + 0x20 + layout::sv::kStatusA + layout::sv::kLife);  // (quarter hearts)
        static uint32_t down_steps = 0, down_link = 0;
        down_steps = life ? 0 : down_steps + 1;
        if (guest() && arrived() && down_steps == 45) {
            net::send(0, net::kDown, std::string());
            ss::notice("You fell: back beside " + net::name(0));
        }
        if (host() && down_steps == 45) down_link = link;
        if (host() && down_link && link != down_link && life) {
            down_link = 0;
            for (int id = 1; id < net::kMaxPlayers; id++)
                if (net::member(id) && std::find(g_send_join.begin(), g_send_join.end(), id) == g_send_join.end())
                    g_send_join.push_back(id);
            mods::trace("coop: the host plays again after falling: every guest brought here");
        }
    }
    // the host: to each guest that has just joined, the team state (Anchor's way: the shared progress, union-merged into
    // the guest's own Quest Log, the guest staying where it is); with "stay together" (the fork's way) its world
    // the team state goes both ways at a join (drop-in, C17): bits, maxima and items merge as union, and of the counts
    // (small keys), sent apart, each game keeps the higher (else two games would swap or lose theirs)
    // "stay together" switched on after guests joined (the party's switch, or the host's own): each gets the world now
    if (const bool on_now = host() && together(); on_now != g_host_together) {
        g_host_together = on_now;
        for (int id = 1; on_now && id < net::kMaxPlayers; id++)
            if (net::member(id) && std::find(g_send_join.begin(), g_send_join.end(), id) == g_send_join.end())
                g_send_join.push_back(id), mods::trace("coop: stay together on: the world goes to player %d", id);
    }
    // a guest with it on that has no world (switched on after joining; the host's came before its own switch did):
    // asked for, every 5 s until one comes. Switched off, a later switch on takes the host's world afresh
    if (guest() && !together()) g_join_load = 0, g_join_wait = 0;
    else if (guest() && g_join_load == 0 && net::connected(0)) {
        if (!g_join_wait) g_join_wait = net::now_ms();
        else if (now_ms_since(g_join_wait) >= 5000) {
            g_join_wait = net::now_ms();
            net::send(0, net::kDown, std::string());
            mods::trace("coop: no world of the host's yet: asked for");
        }
    } else g_join_wait = 0;
    if (!together()) {
        for (const int id : g_send_join)  // (a guest that fell, without "stay together": the team state again)
            if (host() && std::find(g_send_team.begin(), g_send_team.end(), id) == g_send_team.end()) g_send_team.push_back(id);
        g_send_join.clear();
        for (const int id : g_send_team) {
            if (!net::member(id)) continue;
            const std::vector<std::string> team = progress::team_state();
            size_t bytes = 0;
            if (net::party_flag(net::kShareProgress, true)) {
                for (const std::string& m : team) if (!m.empty()) net::send(id, net::kProgress, m), bytes += m.size();
                if (const std::string m = progress::join_counts(); !m.empty()) net::send(id, net::kJoinCounts, m), bytes += m.size();
            }
            mods::trace("coop: the team state sent to player %d (%zu messages and the counts, %zu bytes)", id, team.size(), bytes);
        }
        g_send_team.clear();
    }
    // (a world this game is about to leave, its host gone, is not sent to anyone: they would follow it out of it)
    const bool leaving = !g_back.empty() || g_to_title || (host() && g_join_load != 0);
    for (size_t i = 0; !leaving && i < g_send_join.size();) {
        std::string text, why;
        if (!ss::capture_portable_text(c, text, why)) {
            if (static uint32_t told = 0; told != g_send_join[i]) told = g_send_join[i], mods::trace("coop: the world waits to be sent: %s", why.c_str());
            break;
        }
        const uint32_t total = (uint32_t)text.size();
        for (uint32_t at = 0; at < total; at += kChunk) {
            std::string b(8, '\0');
            memcpy(&b[0], &total, 4), memcpy(&b[4], &at, 4);
            b += text.substr(at, kChunk);
            net::send(g_send_join[i], net::kJoinState, b);
        }
        mods::trace("coop: the world sent to player %d (%u bytes)", g_send_join[i], total);
        g_send_join.erase(g_send_join.begin() + i);
    }
    if (static uint32_t traced = 0; now_ms_since(traced) >= 5000) {  // how the link goes (the trace)
        traced = net::now_ms();
        for (int id = 0; id < net::kMaxPlayers; id++)
            if (Remote& r = g_remote[id]; id != net::my_id() && r.gaps) {
                mods::trace("coop: player %d: ping %d ms, a pose every %u ms (longest gap %u), %zu bytes, shown %d ms behind (%u steps past the newest), %u sounds, %u voice frames", id,
                            net::ping_ms(id), r.gap_sum / r.gaps, r.gap_max, r.size, r.clock.behind(), r.late, r.sounds, r.voice);
                r.gaps = r.gap_sum = r.gap_max = r.sounds = r.voice = r.late = 0;
            }
    }
    // the others, each where its pose was taken (in the same stage and room; on the ship's deck, wherever she is here)
    const std::string stage = stage_now();
    const int8_t room = (int8_t)ld8(link + kRoom);
    const uint32_t now = net::now_ms();
    // (C16) first each party member's boat as shown here (theirs as their pose has it; this game's own as it is), then
    // the players: one standing on a member's boat is put in that boat's frame; the decks follow the boats shown
    static Pose shown[net::kMaxPlayers];
    static bool has[net::kMaxPlayers];
    deck::Boat boats[deck::kDecks];
    for (int id = 0; id < net::kMaxPlayers; id++) {
        has[id] = id != net::my_id() && net::connected(id) && now - g_remote[id].heard < (uint32_t)kStale &&
                  pose_at(g_remote[id], g_remote[id].clock.shown(now), shown[id]);
        // (in this game's room; or, carrying Link, wherever it sails: he goes into its room with it, c16drift0)
        if (id < deck::kDecks && has[id] && net::member(id) && (shown[id].flags & kSailing) && !strncmp(shown[id].stage, stage.c_str(), 8) &&
            (shown[id].room == room || deck_of == id)) {
            deck::Boat& b = boats[id];
            b.on = true, memcpy(b.pos, shown[id].boat, 12), b.yaw = shown[id].boat_yaw, b.room = shown[id].room;
        }
        // a boat sailing here is put on this game's waves (each game runs its own: the friend's boat height there is
        // not the water here, and a deck at it had the rider swimming, c16z), its sailor and anyone on it with it
        if (float y; has[id] && (shown[id].flags & kSailing) && stage == "sea" && deck::water(c, shown[id].boat[0], shown[id].boat[2], y)) {
            const float dy = y - shown[id].boat[1];
            shown[id].boat[1] = y, shown[id].pos[1] += dy;
            if (id < deck::kDecks) boats[id].pos[1] = y;
        }
    }
    if (static bool had = false; getenv("WWHD_COOP_DECK_TRACE") && had != boats[0].on && (had = boats[0].on, !had))
        mods::trace("coop: deck test: player 0's boat gone here: shown %d, flags %02X, stage %.8s, room %d (here %d), heard %u ms ago", has[0],
                    shown[0].flags, shown[0].stage, shown[0].room, room, now - g_remote[0].heard);
    if (static uint32_t n = 0; getenv("WWHD_COOP_DECK_TRACE") && ++n % 150 == 0)
        for (int id = 0; id < deck::kDecks; id++)
            if (has[id]) mods::trace("coop: deck test: player %d flags %02X stage %.8s room %d (here %d), boat %.0f %.0f %.0f, newest %.0f %.0f, %zu poses", id, shown[id].flags,
                                     shown[id].stage, shown[id].room, room, shown[id].boat[0], shown[id].boat[1], shown[id].boat[2],
                                     g_remote[id].poses.back().second.boat[0], g_remote[id].poses.back().second.boat[2], g_remote[id].poses.size());
    deck::update(c, boats, ship >= 0x10000000 && !sailing ? ship : 0);  // (riding his own boat: no friend's deck to stand on)
    // (C29) with a cap on full party members: those beyond the nearest `cap` (by where each was drawn the step before)
    bool cheap[net::kMaxPlayers] = {};
    if (const int cap = party_full_cap(); cap > 0) {
        std::vector<std::pair<float, int>> nearby;
        const float me[3] = {f32(link + kPos), f32(link + kPos + 4), f32(link + kPos + 8)};
        for (int id = 0; id < net::kMaxPlayers; id++)
            if (id != net::my_id() && has[id] && net::member(id) && g_remote[id].shown)
                nearby.push_back({std::hypot(g_remote[id].at[0] - me[0], g_remote[id].at[1] - me[1], g_remote[id].at[2] - me[2]), id});
        std::sort(nearby.begin(), nearby.end());
        for (size_t i = (size_t)cap; i < nearby.size(); i++) cheap[nearby[i].second] = true;
    }
    for (int id = 0; id < net::kMaxPlayers; id++) {
        if (id == net::my_id()) continue;
        const int slot = id < net::my_id() ? id : id - 1;
        Remote& r = g_remote[id];
        Pose& p = shown[id];
        const bool was = r.shown;
        // a friend's deck: this game's own boat (it sails), or a member's as shown here
        float deck_at[3] = {};
        int16_t deck_yaw = 0;
        bool deck_known = false;
        if (has[id] && (p.flags & kOnFriend)) {
            if (p.deck_of == net::my_id() && sailing)
                for (int e = 0; e < 3; e++) deck_at[e] = f32(ship + kPos + 4 * e), deck_yaw = (int16_t)ld16(ship + kAngleY), deck_known = true;
            else if (p.deck_of < net::kMaxPlayers && has[p.deck_of] && (shown[p.deck_of].flags & kSailing))
                memcpy(deck_at, shown[p.deck_of].boat, 12), deck_yaw = shown[p.deck_of].boat_yaw, deck_known = true;
        }
        r.shown = has[id] && !block::blocked_id(id) && !strncmp(p.stage, stage.c_str(), 8) &&
                  ((p.flags & 1) ? hull != 0 : (p.flags & kOnFriend) ? deck_known
                                             : p.room == room || stage == "sea" || (deck_of == id && (p.flags & kSailing)));  // (at sea: any square)
        if (!r.shown) {
            if (g_sail[id]) sail_drop(c, id);
            if (was) show(slot, nullptr, nullptr, 0);  // (only the ones it showed: the ghost test aid has slot 0 to itself)
            continue;
        }
        int16_t yaw = p.yaw;
        if (p.flags & 1) to_world(hull, p.pos, r.at), yaw = (int16_t)(yaw + (int16_t)ld16(hull + kAngleY));
        else if (p.flags & kOnFriend) frame_to_world(deck_at, deck_yaw, p.pos, r.at), yaw = (int16_t)(yaw + deck_yaw);
        else memcpy(r.at, p.pos, 12);
        r.yaw = yaw;
        sail_show(c, id, link, (p.flags & kSailing) && !(p.flags & (1 | kOnFriend)) ? &p : nullptr);
        // test aid: WWHD_COOP_TEST_HELD=1 traces, each step, where a puppet's model away from him (over 60 units: a bomb
        // in flight) is shown: its root joint from Link's place, in units (how smoothly it moves)
        if (static const bool held = getenv("WWHD_COOP_TEST_HELD"); held)
            for (const Model& m : p.models)
                if (!m.j.empty() && std::hypot(m.j[0].t[0] / 8.f, m.j[0].t[1] / 8.f, m.j[0].t[2] / 8.f) > 60)
                    mods::trace("coop: test: player %d holds %04X at %.1f %.1f %.1f (Link %.0f %.0f %.0f)", id, m.file, m.j[0].t[0] / 8.f, m.j[0].t[1] / 8.f,
                                m.j[0].t[2] / 8.f, r.at[0], r.at[1], r.at[2]);
        if (cheap[id] != r.cheap) {
            r.cheap = cheap[id], r.cheap_ms = 0;
            mods::trace("coop: player %d: %s (party cap %d)", id, r.cheap ? "the cheap figure" : "in full again", party_full_cap());
        }
        if (cheap[id]) {  // (C29) Link's body only, in a clip by its speed (no gear, trail, chain or rope)
            const float dt = r.cheap_ms ? (now - r.cheap_ms) / 1000.f : 0;
            if (dt > 0.05f || !r.cheap_ms) {
                const float speed = r.cheap_ms && dt < 2 ? std::hypot(r.at[0] - r.cheap_at[0], r.at[2] - r.cheap_at[2]) / dt : 0;
                r.gait = emotes::gait_for(speed, r.gait);
                memcpy(r.cheap_at, r.at, 12), r.cheap_ms = now;
            }
            if (block::silent_id(id)) p.emote = 0;  // (muted or blocked: no emotes from them, C22)
            Pose q;
            memcpy(q.stage, p.stage, 8), q.room = p.room, q.flags = 0, q.yaw = 0;
            memcpy(q.pos, r.at, 12);
            q.emote = p.emote, q.emote_s = p.emote_s, q.emote_w = p.emote_w;
            if (emotes::cheap_pose(r.gait, now / 1000.f, body_model(), q)) {
                puppet_look(slot, g_looks[id]);
                show(slot, &q, r.at, yaw, net::tunic(id), false);
                continue;
            }
        }
        if (block::silent_id(id)) p.emote = 0;  // (muted or blocked: no emotes from them, C22)
        puppet_look(slot, g_looks[id]);
        show(slot, &p, r.at, yaw, net::tunic(id), !net::member(id) && settings().strangers == 1);  // (X1b)
    }
    // test aid: WWHD_COOP_TEST_BLOCK=<s>[:mute]: that many seconds into the session, the first player outside the party
    // is blocked (or muted), as the Online page's button does (C14)
    if (static const char* e = getenv("WWHD_COOP_TEST_BLOCK"); e && net::role() != net::Role::kOff) {
        static uint32_t since = 0;
        static bool done = false;
        if (!since) since = now;
        if (!done && now - since >= (uint32_t)(atof(e) * 1000))
            for (int id = 0; id < net::kMaxPlayers && !done; id++)
                if (id != net::my_id() && net::connected(id) && !net::member(id) && net::player_key(id)) {
                    std::string why;
                    done = true;
                    const bool ok = block::set(id, strstr(e, "mute") ? block::kMuted : block::kBlocked, why);
                    mods::trace("coop: test: player %d (%s) %s: %s", id, net::name(id).c_str(), strstr(e, "mute") ? "muted" : "blocked", ok ? "yes" : why.c_str());
                }
    }
    {  // (C13) the far players (no puppet): the far tier's places, else the server's markers, on the sea radar
        std::vector<radar::Far> far_players;
        bool known[net::kMaxPlayers] = {};
        for (int id = 0; id < net::kMaxPlayers; id++)
            if (Remote& r = g_remote[id]; id != net::my_id() && r.is_far && !r.shown && now - r.far_ms < 3000 && !block::blocked_id(id))
                far_players.push_back({r.far_at[0], r.far_at[2], net::member(id), (net::pvp_mark(id) & 1) != 0}), known[id] = true;
        for (const net::Marker& m : net::server_markers())
            if (m.slot >= 0 && m.slot < net::kMaxPlayers && !known[m.slot] && !g_remote[m.slot].shown && !block::blocked_id(m.slot)) far_players.push_back({m.x, m.z, m.party, (net::pvp_mark(m.slot) & 1) != 0}), known[m.slot] = true;
        radar::step(link, far_players);
    }
    // their sounds, at their puppets as those are shown (each player's place kept for the sound engine, which keeps reading
    // it while the sound plays)
    static const uint32_t sound_at = mem::host_alloc(16 * net::kMaxPlayers);
    for (size_t i = 0; i < g_sounds_in.size();) {
        const Effects& e = g_sounds_in[i];
        if (now - e.at < (uint32_t)kBehind) { i++; continue; }
        if (e.from >= 0 && e.from < net::kMaxPlayers && g_remote[e.from].shown)
            for (size_t o = 0; o + sizeof(Sound) <= e.body.size(); o += sizeof(Sound)) {
                Sound sd;
                memcpy(&sd, e.body.data() + o, sizeof sd);
                if (!guard::sound_ok(sd.id, sd.f, sd.off)) continue;  // (another game's numbers, into the sound call)
                guard::sound_args(sd.r6, sd.r7, sd.r8);
                const uint32_t pos = sound_at + 16 * e.from;
                for (int k = 0; k < 3; k++) st32(pos + 4 * k, std::bit_cast<uint32_t>(g_remote[e.from].at[k] + sd.off[k]));
                double keep[4];
                for (int k = 0; k < 4; k++) keep[k] = c->f[k + 1].ps0, c->f[k + 1].ps0 = sd.f[k];
                const uint32_t id = char_voice(sd.id, g_remote[e.from].poses.empty() ? 0 : char_of(g_remote[e.from].poses.back().second.flags));
                if (id) guest_call(c, GC(0x0201EBA0), {ld32(GD(0x101FFC78)), id, pos, sd.r6, sd.r7, sd.r8});  // (JAIZelBasic)
                g_remote[e.from].sounds++;
                for (int k = 0; k < 4; k++) c->f[k + 1].ps0 = keep[k];
            }
        g_sounds_in.erase(g_sounds_in.begin() + i);
    }
    // their particles, as their puppets are where they were made (dropped for a player not shown here)
    for (size_t i = 0; i < g_effects_in.size();) {
        const Effects& e = g_effects_in[i];
        if (now - e.at < (uint32_t)kBehind) { i++; continue; }
        if (e.from >= 0 && e.from < net::kMaxPlayers && g_remote[e.from].shown)
            for (size_t o = 0; o + sizeof(Effect) <= e.body.size(); o += sizeof(Effect)) {
                Effect fx;
                memcpy(&fx, e.body.data() + o, sizeof fx);
                // a scene particle (id bit 15, pa_getRM_ID) only where this game's stage has its own loaded: the
                // emitter manager halts the game on a resource set it doesn't have
                if (fx.id & 0x8000 && !ld32(ld32(GD(0x1047B2D4)) + 0x34)) continue;  // (JPAEmitterManager pResMgrArray[1])
                effect_at(c, fx, g_remote[e.from].at, g_remote[e.from].yaw);
            }
        g_effects_in.erase(g_effects_in.begin() + i);
    }
}

}  // namespace mods::coop::sync

// dComIfG_resetToOpening (025202F8, this scene): every scene's execute asks it each step whether the reset button
// sends the game back to the opening; a guest's way back to the title is taken here, as that reset is:
// changeOpeningScene(this scene, the opening), the music faded and the sound stopped (asked for from the mods' step,
// in the middle of the actors' executes, the scene change request crashed)
extern "C" void f_025202F8_orig(Cpu* c);
extern "C" void hook_025202F8(Cpu* c) {
    if (!mods::coop::sync::g_to_title) return f_025202F8_orig(c);
    mods::coop::sync::g_to_title = false;
    const uint32_t scene = c->r[3];
    guest_call(c, GC(0x02520230), {scene, 8});
    guest_call(c, GC(0x025E1904), {0x1E});
    guest_call(c, GC(0x025E1D40));
    mods::trace("coop: the opening asked for (scene proc name %d)", (int16_t)ld16(scene + 8));
    c->r[3] = 1;
}

// dComIfGp_setNextStage (0252012C): a guest's door into a stage the host isn't in waits for the host's answer (doors)
extern "C" void f_0252012C_orig(Cpu* c);
extern "C" void hook_0252012C(Cpu* c) {
    if (!mods::coop::sync::door_held(c)) f_0252012C_orig(c);
}
