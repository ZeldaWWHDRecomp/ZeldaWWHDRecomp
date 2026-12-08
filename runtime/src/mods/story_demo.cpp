// SPDX-License-Identifier: MPL-2.0
#include "game_archive_copies.h"
#include "story_demo.h"

#include "demo_event_image.h"
#include "guest_addr.h"
#include "runtime.h"
#include "guest_pointer.h"
#include "story_scenes.h"
#include "story_mail.h"
#include "story_mail_book.h"
#include "mod_actor.h"
#include "story_demo_parts.h"
#include "demo_start_gate.h"
#include "text_size.h"
#include "demo_model_joints.h"
#include "mod_searchlight.h"

#include <optional>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <set>

namespace story_demo {
void hide_actors(Cpu* c);  // below: the residents a demo hides
namespace {
// game functions (HD US addresses; see docs/decomp-notes.md "Events, demos")
const uint32_t kPlay = GC(0x025200D4), kCamera = GC(0x024F8044), kStartCamera = GC(0x02514F38), kStopCamera = GC(0x02514F2C);
const uint32_t kClearBase = GC(0x0254273C), kSetData = GC(0x025443B4), kOrderEvent = GC(0x02544534);
const uint32_t kResLoad = GC(0x02520460), kResDelete = GC(0x025204C8);
const uint32_t kDemoRemove = GC(0x02528AC4), kSearchFromName = GC(0x025D9F38), kGetArchive = GC(0x026065A8);
const uint32_t kManagerCreate = GC(0x02528CEC);  // dDemo_manager_c::create
const uint32_t kLookupId = GC(0x026067F4), kLookupName = GC(0x02606900), kManagerUpdate = GC(0x025291C8);
const uint32_t kSearchName = GC(0x025C109C), kActorCreate = GC(0x025D5834), kSearchById = GC(0x025D54C4), kActorDelete = GC(0x025D57E0);
const uint32_t kCurrentLayer = GC(0x025DED64), kSetCurrentLayer = GC(0x025DEAB4);  // fpcLy_CurrentLayer, fpcLy_SetCurrentLayer
constexpr uint32_t kProcessLayer = 0x2C;  // base_process_class: the layer the process lives in
const uint32_t kResidentAnm = GC(0x022BED70), kResidentPlayAnm = GC(0x022C2D6C), kResidentPlayTex = GC(0x022C2CC0);
const uint32_t kResidentWalk = GD(0x101C31BA), kResidentWait = GD(0x101C31B4);  // daNpcPeople_c walk/wait animation tables (as the routes use)
const uint32_t kDemoActor = GC(0x02526E70), kDemoPool = GD(0x101D5FFC), kResidentMtx = GC(0x022BF3A0), kDemoFrame = GD(0x101D6008);
// The demo's frame in its own time (the STB's, which the scene's key frames are in): the game's frame counter, held
// with the rest of the demo's update while it stands at a message point (manager_update, demo_scene::demo_update_held)
uint32_t demo_frame() { return ld32(kDemoFrame); }
const uint32_t kFindDemoMessage = GC(0x025F60EC);  // message resources: demo message code -> message label (the demo window's lookup)
const uint32_t kDemoMessageOn = GC(0x025DB58C), kDemoMessageOff = GC(0x025DB59C);  // fopMsgM_demoMsgFlagOn / Off
// the demo message window (HD parts object): its idle state's execute (it polls the demo's message code),
// the parts state change, and the window's own states Wait (idle) and Close (out animation, then the
// window's cleanup: message status 0, the demo's suspend count back, back to Wait)
const uint32_t kSetCamera = GC(0x02514F50);  // the stopped camera's place (target, eye)
const uint32_t kDemoWindowWait = GC(0x026AEEB8), kStateChange = GC(0x020063C0), kCurrentState = GC(0x02006478);
const uint32_t kDemoWindowIdle = GD(0x10497F80), kDemoWindowClose = GD(0x104980A0);
// game data
const uint32_t kDemoMode = GD(0x101D6010), kDemoFile = GD(0x101D6004), kDemoControl = GD(0x101D5FE8), kResControl = GD(0x101F4F28);
const uint32_t kDemoArcName = GD(0x1047E6B8);  // dStage_roomControl_c::mDemoArcName, char[12]; mProcID follows at +0xC
const uint32_t kLiteralVtable = GD(0x1004BDC8);  // the literal-string vtable set_demo_data uses for its archive names
const uint32_t kIdTable = GD(0x100DE8F4), kIdTableCount = GD(0x100C45C0);  // archive CRC32 -> resource id order
const uint32_t kMessageResources = GD(0x101F4AE8), kLabelVtable = GD(0x100E0A68);  // message resources; a label string's vtable
const uint32_t kDemoMessageFlag = GD(0x101F3480);  // fopMsgM_demoMsgFlagCheck's byte
constexpr uint32_t kManager = 0x52C4, kFlagBytes = 1280;
const uint32_t kPlayer = GI(0x5B34);
// the HUD on a demo's first drawn frame (manager_create): the meter hides itself for an event only from its next
// execute (d_meter: dComIfGp_event_runCheck), a frame after the demo is created, so the hearts showed on frame 0. The
// game's own off switch (dMeter_mtrHide / mtrShow: dComIfGp_2dShowOff / On, play+0x5C22 the 2D shown) hides it at
// create; release shows it again if the demo hid it
const uint32_t kHideHud = GC(0x025916C4), kShowHud = GC(0x0259169C), kHudShown = GI(0x5C22);
bool g_hud_hidden = false;
constexpr uint32_t kActorVtable = 0xB4, kSetPlayerPosAndAngle = 0x114;  // daPy_lk_c: its vtable; setPlayerPosAndAngle(cXyz*, s16) in it
// guest record (arena)
constexpr uint32_t kMarker = 0x444D4F31;  // 'DMO1'
constexpr uint32_t kDraining = 9;  // released; archives are given back after a few frames
constexpr uint32_t kDrainTicks = 10, kDrainTicksChained = 2;
constexpr uint32_t kSpawning = 5;  // archives loaded; missing game actors are being created
enum : uint32_t {
    Marker = 0x000, Phase = 0x004, ManagerAt = 0x008, RetailWords = 0x00C, RetailCameraPlay = 0x02C, RetailCurrent = 0x030, Ticks = 0x034,
    SavedArc = 0x040, VirtualCount = 0x050, MessageIndex = 0x054, StbBytes = 0x058, CameraStarted = 0x05C, MessageCount = 0x060,
    SpawnCount = 0x038, CharacterCount = 0x03C, Lease = 0x04C,
    Virtual = 0x080,        // 48 x {archive[12], id}
    Spawned = 0x380,        // 8 x {process id, stage name[12]} game actors created for the demo
    Characters = 0x400,     // 16 x {actor, process id} mod-placed actors behind the stand-in names MA00..
    Scratch = 0x480,        // request struct + names for the bridge
    CharacterState = 0x500, // 12 x {last x, last z, animation, own table} resident villagers' walk/wait choice
    Origin = 0x5C0,         // x, y, z, angle the demo's tracks are relative to (end poses on skip)
    RetailFlags = 0x600,    // manager+0x3C, 1280 bytes
    Archives = 0xB00,       // 16 x {name[12], phase request[8], held} archives this demo loads
    ArchiveCount = 0x064,
    MessageNumbers = 0x068, // 2 x the message each demo message code shows (resolved when the demo starts)
    DemoFlagSet = 0x070,    // the port turned the game's demo message flag on
    MessageShown = 0x074,   // index + 1 of the message whose point the demo waits at
    WindowAt = 0x078,       // the demo message window (noted while it waits for a message code)
    WindowClosing = 0x07C,  // 1: released with the window open; 2: and skipped (end poses after the close)
    Image = 0xC80,          // event image (<= 0x300)
    Stb = 0xF80,            // STB (<= 0xC000)
    // phases 3 and 5 (story_demo_parts.h)
    TransformSaved = 0x5D4, // 0x10000 | the demo control's transform flags (+0x74, +0x75) before this demo
    ImageAt = 0x5D0,        // where this demo's event image is (Image, or ImageLarge with a LIGHT staff)
    LightRecord = Stb + 0xC000,                                     // 0x80: saved time and weather, held rain
    AttachRecord = LightRecord + story_demo_parts::light::kRecordBytes,  // 0x100: 8 attachments
    PartsScratch = AttachRecord + story_demo_parts::attach::kRecordBytes, // 0x40
    ImageLarge = PartsScratch + 0x40,                               // <= 0xC00
    Kept = ImageLarge + 0xC00,                                      // 0x10, never cleared by a demo: +0 the demo message window
    Carry = Kept + 0x10,                                            // 0x100, never cleared by a demo: the carried cast (see carry_*)
    CarryMethods = Carry,                                           // 0x20: daDemo00's process methods with a do-nothing execute
    CarryArchives = Carry + 0x20,                                   // 8 x the Archives entry of an archive a carried model draws from
    MessageCodeFirst = 0x5D8,  // the demo's message code alternation starts at kDemoMessageCodes[this]
    FloorCheck = Carry + 0x100,                                     // 0xA0: +0 'GND1' once built, +0x20 a dBgS_ObjGndChk (floor_under)
    ResidentMethods = FloorCheck + 0xA0,                            // 4 x 0x20: residents' process methods with a do-nothing execute
};
static_assert(ResidentMethods + 0x80 == kArenaBytes, "story_demo.h kArenaBytes");
uint32_t g_arena = 0;
Call g_call = nullptr;
void (*g_original)(Cpu*, uint32_t) = nullptr;
bool g_installed = false;
std::vector<demo_scene::Message> g_messages;  // host copy of the running demo's messages (the record keeps the index)
std::vector<std::u16string> g_texts;           // their text, kept alive while armed
void arm(uint32_t index) {
    if (index >= g_texts.size()) return;
    story_mail::say(ld32(g_arena + MessageNumbers + ((index + ld32(g_arena + MessageCodeFirst)) % 2) * 4), &g_texts[index]);
    if (index < g_messages.size()) story_mail::say_opening(text_voice::opening(g_messages[index].voice));
}

uint32_t call(Cpu* c, uint32_t fn, std::initializer_list<uint32_t> args) { Cpu saved = *c; const uint32_t r = g_call(c, fn, args); *c = saved; return r; }
std::string cstr(uint32_t p, size_t max = 64) { std::string s; if (!p) return s; for (size_t i = 0; i < max; ++i) { const char ch = char(ld8(p + uint32_t(i))); if (!ch) break; s += ch; } return s; }
bool recorded() { return g_arena && ld32(g_arena + Marker) == kMarker; }
uint32_t crc32(const std::string& s) {
    uint32_t c = 0xFFFFFFFFu;
    for (unsigned char b : s) { c ^= b; for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1))); }
    return ~c;
}
// The game's id of a file in an archive: its position in the archive's row of the id table.
int32_t resource_id(const demo_scene::Resource& r) {
    // a game archive's renamed copy (game_archive_copies.h: AhM): its own numbering, the game's id table doesn't know it
    if (const int32_t copy = game_archive_copies::resource_index(r.archive, r.file); copy >= 0 || game_archive_copies::find(r.archive)) return copy;
    const uint32_t hash = crc32(r.archive), rows = ld32(kIdTableCount);
    if (rows > 4096) return -1;
    for (uint32_t i = 0; i < rows; ++i) {
        const uint32_t row = kIdTable + i * 12;
        if (ld32(row) != hash) continue;
        const uint32_t names = ld32(row + 4), count = ld32(row + 8);
        for (uint32_t k = 0; k < count && k < 0x10000; ++k)
            if (cstr(ld32(names + k * 8), 40) == r.file) return int32_t(k);
        return -1;
    }
    return -1;
}
}  // namespace
std::vector<std::string> resource_names(const std::string& archive) {
    std::vector<std::string> out;
    const uint32_t hash = crc32(archive), rows = ld32(kIdTableCount);
    if (archive.empty() || rows > 4096) return out;
    for (uint32_t i = 0; i < rows; ++i) {
        const uint32_t row = kIdTable + i * 12;
        if (ld32(row) != hash) continue;
        const uint32_t names = ld32(row + 4), count = ld32(row + 8);
        for (uint32_t k = 0; k < count && k < 0x1000; ++k) {
            const uint32_t at = ld32(names + k * 8);
            if (std::string name = at ? cstr(at, 40) : std::string(); !name.empty()) out.push_back(std::move(name));
        }
        break;
    }
    return out;
}
namespace {
uint32_t text(uint32_t at, const std::string& s) { std::memset(mem::ptr(at), 0, 16); std::memcpy(mem::ptr(at), s.c_str(), std::min<size_t>(s.size(), 15)); return at; }
bool archive_loaded(Cpu* c, const std::string& archive) {
    const uint32_t req = g_arena + Scratch;
    st32(req, text(req + 0x10, archive)); st32(req + 4, kLiteralVtable);  // a {char*, vtable} literal name, as the game passes them
    return call(c, kGetArchive, {ld32(kResControl), req}) != 0;
}

// --- the virtual archive bridge (dComIfG_getObjectIDRes / getObjectRes in HD) ---
bool virtual_name(uint32_t request) { return request && recorded() && cstr(ld32(request), 16) == kVirtualArchive; }
// The demo's models of the game's archives: their model data's joint callbacks are taken off while it plays
// (demo_model_joints.h: an NPC's callbacks read the NPC from the model, and the demo's model has none)
std::vector<bool> g_model_entry;  // virtual id n is a model (.bdl)
std::vector<uint32_t> g_model_data;
std::vector<demo_model_joints::Taken> g_joints_taken;
struct GuestMemory { uint32_t load32(uint32_t a) { return ld32(a); } void store32(uint32_t a, uint32_t v) { st32(a, v); } };
void quiet_models() {
    GuestMemory m;
    for (const uint32_t data : g_model_data)
        if (const unsigned n = demo_model_joints::quiet(m, data, g_joints_taken))
            LOG("[demo] a demo model's data %08X: %u joint callbacks of the game's actor off while the demo plays", data, n);
}
void restore_models() {
    GuestMemory m;
    if (!g_joints_taken.empty()) LOG("[demo] %zu joint callbacks back on the demo models' data", g_joints_taken.size());
    demo_model_joints::restore(m, g_joints_taken);
    g_model_data.clear();
}
void lookup(Cpu* c, uint32_t fn) {
    const uint32_t request = c->r[4], id = c->r[5];
    if (!virtual_name(request)) { g_original(c, fn); return; }
    const uint32_t n = id & 0xFFFF, count = ld32(g_arena + VirtualCount);
    if (n >= count) { LOG("[demo] virtual archive id %u is not mapped", n); c->r[3] = 0; return; }
    const uint32_t entry = g_arena + Virtual + n * 16, req = g_arena + Scratch + 0x40;
    st32(req, entry); st32(req + 4, ld32(request + 4));
    c->r[4] = req; c->r[5] = ld32(entry + 12);
    g_original(c, fn);
    if (!c->r[3]) LOG("[demo] virtual id %u -> %s id 0x%X: not found", n, cstr(entry, 12).c_str(), ld32(entry + 12));
    else if (fn == kLookupId && n < g_model_entry.size() && g_model_entry[n]) {
        // a model's data, before the demo's model actor makes its model of it (and calcs it)
        if (std::find(g_model_data.begin(), g_model_data.end(), c->r[3]) == g_model_data.end()) g_model_data.push_back(c->r[3]);
        quiet_models();
    }
}
void lookup_id(Cpu* c) { lookup(c, kLookupId); }
// getObjectRes(control, {archive}, {name}): the PACKAGE staff's STB by name
void lookup_name(Cpu* c) {
    const uint32_t archive = c->r[4], name = c->r[5];
    if (!virtual_name(archive)) { g_original(c, kLookupName); return; }
    const std::string file = cstr(name ? ld32(name) : 0, 32);
    c->r[3] = file == "moddemo.stb" && ld32(g_arena + StbBytes) ? g_arena + Stb : 0;
    LOG("[demo] PACKAGE loads %s from the virtual archive: %08X", file.c_str(), c->r[3]);
}

// fopAcM_searchFromName: the stand-in names MA00.. of a running demo are the mod-placed actors it
// drives (the game's demo system finds its actors by name and gives each a demo slot)
uint32_t spawned_actor(Cpu* c, const std::string& name);
uint32_t carried_model(const std::string& name);  // the carried cast (below): a model actor the next demo takes over
void carry_near_end(Cpu* c);                      // and its model actors kept near the demo's end
void carry_place_models(Cpu* c);                  // a taken-over model's model in its new demo slot
uint32_t character(uint32_t index) {
    if (!recorded() || index >= ld32(g_arena + CharacterCount)) return 0;
    const uint32_t entry = g_arena + Characters + index * 8, actor = ld32(entry);
    return actor && ld32(actor + 4) == ld32(entry + 4) ? actor : 0;
}
void search_name(Cpu* c) {
    const std::string name = cstr(c->r[3], 8);
    if (name.size() == 4 && name[0] == 'M' && name[1] == 'A' && std::isdigit(uint8_t(name[2])) && std::isdigit(uint8_t(name[3])) && recorded()) {
        c->r[3] = character(uint32_t((name[2] - '0') * 10 + (name[3] - '0')));
        return;
    }
    // a model actor carried over from the scene's demo before: the demo binds it instead of making another
    if (name.size() > 5 && name.compare(0, 5, "d_act") == 0 && recorded())
        if (const uint32_t carried = carried_model(name)) { c->r[3] = carried; return; }
    // the demo's own copy of a game actor (created for it) is the one its demo object binds to
    if (!name.empty()) {
        const Cpu saved = *c;
        const uint32_t own = spawned_actor(c, name);
        *c = saved;
        if (own != ~0u) { c->r[3] = own; return; }
    }
    g_original(c, GC(0x025D9F38));
}
void apply_characters(Cpu* c);
void apply_spawned(Cpu* c);
void apply_residents(Cpu* c);
void hold_clips(Cpu* c);
// the actors' clips under a message hold (demo_scene::clips_through_hold)
const uint32_t kUpdateTime = GC(0x02839DB4);  // JStudio::TVariableValue::update_time_
const uint32_t kUpdateFunction = GC(0x02839DF4);  // JStudio::TVariableValue::update_functionValue_
std::vector<std::string> g_through_hold;  // the STB objects (actors) whose tracks go on through a message hold
void clips_through_hold(Cpu* c, uint32_t control);
void particle_settings(uint32_t control);
// The demo message window's idle execute: the window is noted for a release with a message open.
void demo_window_wait(Cpu* c) {
    if (recorded()) st32(g_arena + WindowAt, c->r[3]);
    if (g_arena) st32(g_arena + Kept, c->r[3]);  // the window outlives a demo: the next demo reads its last code
    g_original(c, kDemoWindowWait);
}
void parts_update(Cpu* c);
uint32_t image_at() { const uint32_t at = ld32(g_arena + ImageAt); return at ? at : g_arena + Image; }
story_demo_parts::Context parts(uint32_t record) { return {g_arena + record, g_arena + PartsScratch, call, g_call}; }
// dDemo_manager_c::update, then the demo's values go to actors whose own code doesn't read a demo slot
void manager_create(Cpu* c);
// A demo's model actors (the game's daDemo00) are made by the demo manager's first update of the demo and take a
// few steps to load their model: a demo that opened on one showed the place empty for its first 3 or 4 frames. The
// demo waits on its first frame until every slot with a model (its shape id, +0x28, a demo file 0x10000|n) has the
// model in it (+0x48), then one step more for its first draw, at most 30 steps (demo_start_gate::ModelsWait). (The
// game's camera takes the demo's first shot in that first update, at the switch into the demo: a cut to a new shot
// still comes a step or two before the models; keeping the last shot there would need a hook on the camera.)
demo_start_gate::ModelsWait g_models_wait;
uint32_t g_models_result = 1;
uint32_t g_models_expected = 0;  // the demo's model actors
bool g_first_applied = false;    // its first played update was logged (manager_update)
bool models_ready(Cpu* c) {  // every model actor has its slot, and the slot its model
    const uint32_t pool = ld32(kDemoPool);
    if (!pool) return false;
    carry_place_models(c);
    uint32_t in = 0;
    for (uint32_t index = 1, count = std::min<uint32_t>(ld8(pool), 32); index <= count; ++index) {
        const uint32_t slot = call(c, kDemoActor, {pool, index});
        if (slot < 0x10000000u || slot >= 0x50000000u || !(ld32(slot + 0x28) & 0x10000u)) continue;
        if (!ld32(slot + 0x48)) return false;
        ++in;
    }
    return in >= g_models_expected;
}
bool models_wait(Cpu* c) {  // true: this step the demo stays on its first frame
    if (!g_models_wait.pending) return false;
    const bool playing = recorded() && ld32(kDemoFile) == g_arena + Stb && ld32(kDemoMode) == 1;
    const bool wait = g_models_wait.step(playing, playing && g_models_wait.steps && models_ready(c));
    if (playing && !g_models_wait.pending) LOG("[demo] its models are in after %u steps: the demo goes on", g_models_wait.steps - 1);
    return wait;
}
void start_clips(Cpu* c);
// The demo's values go to its actors in every update of our playing demo, its first one included. The game's logic
// step runs this update before the actors execute; poll() marks the demo playing (phase 2) only after that step, so
// waiting for it left the first played frame drawn with the actors as they stood before the demo (a mount without
// its riders, in its old place and pose, for one frame). Also on the steps the demo waits for its models (frame 0).
bool applies_now() {
    if (!recorded()) return false;
    const uint32_t phase = ld32(g_arena + Phase);
    return phase == 2 || (phase == 1 && ld32(kDemoFile) == g_arena + Stb && ld32(kDemoMode) == 1);
}
void manager_update(Cpu* c) {
    mod_searchlight::g_demo_keeps_lights = false;  // set again below while a demo that keeps them applies (apply_residents)
    uint32_t result = g_models_result;
    if (models_wait(c)) c->r[3] = result;
    else {
        // ours at a message point: the whole update waits for the press (the camera, the tracks, the frame counter)
        const uint32_t control = ld32(kDemoControl);
        if (recorded() && ld32(kDemoFile) == g_arena + Stb && ld32(kDemoMode) == 1 && control && demo_scene::demo_update_held(int32_t(ld32(control + 0x38))))
            c->r[3] = 1, clips_through_hold(c, control);  // what the game's update returns with a demo file
        else
            g_original(c, kManagerUpdate);
        result = c->r[3];
        g_models_result = result;
        carry_near_end(c);
    }
    if (applies_now()) {
        const Cpu saved = *c;
        if (ld32(g_arena + Phase) == 1 && !g_first_applied) {
            g_first_applied = true;
            LOG("[demo] first played update (demo frame %u): its actors take it before they are drawn", demo_frame());
        }
        start_clips(c);   // a clip listed at this frame: the actor plays it in this step already
        parts_update(c);  // carried actors' slots first: mod-placed ones take them in apply_characters
        if (ld32(g_arena + CharacterCount)) apply_characters(c);
        if (ld32(g_arena + SpawnCount)) apply_spawned(c);
        hold_clips(c);
        apply_residents(c);  // after hold_clips: a clip played once has its frame kept on its end before he takes it
        if (const uint32_t demo_control = ld32(kDemoControl); demo_control && ld32(kDemoFile) == g_arena + Stb) particle_settings(demo_control);
        *c = saved;
    }
    c->r[3] = result;
}
// The message the demo message window shows for a demo message code, found with the window's own
// lookup (the code is one of the message data's demo codes); 0xFFFFFFFF when the game has none.
// Uses the STB area as scratch (a label string needs a buffer of at least 256 bytes), so it runs
// before the demo data is copied there.
uint32_t resolve_message(Cpu* c, uint32_t code) {
    const uint32_t out = g_arena + Stb, label = out + 4, buffer = label + 12;
    std::memset(mem::ptr(out), 0, 0x120);
    st32(label, buffer); st32(label + 4, kLabelVtable); st32(label + 8, 0x100);  // {data, vtable, capacity}
    st32(out, 0xFFFFFFFFu);
    if (!call(c, kFindDemoMessage, {ld32(kMessageResources), label, out, code})) return 0xFFFFFFFFu;
    return ld32(out);
}

void restore_manager(Cpu* c) {
    const uint32_t manager = ld32(g_arena + ManagerAt);
    if (!manager) return;
    call(c, kClearBase, {manager});
    for (unsigned i = 0; i < 8; ++i) st32(manager + i * 4, ld32(g_arena + RetailWords + i * 4));
    st32(manager + 0x20, ld32(g_arena + RetailCameraPlay));
    st32(manager + 0x53C, ld32(g_arena + RetailCurrent));
    std::memcpy(mem::ptr(manager + 0x3C), mem::ptr(g_arena + RetailFlags), kFlagBytes);
}
}  // namespace

// Link's head and eyes during his clips and toward a place (look_at): the game's own head code, daPy_lk_c::setNeckAngle,
// which turns them to a point (head half the way, eyes the rest, within its limits, eased as in play) when his mode lets
// his head look (mModeFlg 0x80) and it has a point. In his clip mode (dProcTool) neither is so: the game's demos let the
// clip move his head. Around the call the port gives it both, the way the game gives the Pictobox selfie pose its
// point (player status1 0x100000: the camera's eye plus its selfie offset, HD), and puts everything back after it.
const uint32_t kSetNeckAngle = GC(0x02400C4C);
constexpr uint32_t kLinkModeFlg = 0x6A70, kLinkCurProc = 0x65F0, kLinkCameraIdx = 0x69BC, kDemoToolProc = 0xA9;
const uint32_t kPlayStatus1 = GI(0x5CDC), kPlayCameras = GI(0x5AF8);  // play_c mPlayerStatus[0][1] (+0x4A3C), mCameraInfo (+0x4858)
constexpr uint32_t kCameraInfoSize = 0x34, kCameraEye = 0x264, kCameraSelfie = 0x7C0;
bool look_point(Cpu* c, uint32_t link, float out[3], std::string& what);
std::string g_point_looking;  // the place Link's head turns to now (for the log)
void set_neck_angle(Cpu* c) {
    const uint32_t link = c->r[3];
    float p[3];
    std::string what;
    const bool turning = g_arena && g_call && look_point(c, link, p, what);
    // the place (or the actor during his clip) he looks at, logged when it changes, as an actor's look_at is
    if (const std::string note = demo_scene::look_note(g_point_looking, turning ? what : std::string(), playing_frame()); !note.empty())
        LOG("[demo] %s", note.c_str());
    if (!turning) { g_original(c, kSetNeckAngle); return; }
    const uint32_t play = call(c, kPlay, {});
    const uint32_t idx = ld32(link + kLinkCameraIdx);
    const uint32_t camera = play && idx < 4 ? ld32(play + kPlayCameras + idx * kCameraInfoSize) : 0;
    if (camera < 0x10000000u || camera >= 0x50000000u) {
        static bool told = false;
        if (!told) told = true, LOG("[demo] Link's look_at: no camera %u (%08X): his head code as it is", idx, camera);
        g_original(c, kSetNeckAngle);
        return;
    }
    const uint32_t flags = ld32(link + kLinkModeFlg), status = ld32(play + kPlayStatus1);
    uint32_t offset[3];
    for (unsigned k = 0; k < 3; ++k) {
        offset[k] = ld32(camera + kCameraSelfie + k * 4);
        st32(camera + kCameraSelfie + k * 4, f32_as_u32(p[k] - u32_as_f32(ld32(camera + kCameraEye + k * 4))));
    }
    st32(link + kLinkModeFlg, flags | 0x80u);
    st32(play + kPlayStatus1, status | 0x100000u);
    g_original(c, kSetNeckAngle);
    st32(link + kLinkModeFlg, flags);
    st32(play + kPlayStatus1, status);
    for (unsigned k = 0; k < 3; ++k) st32(camera + kCameraSelfie + k * 4, offset[k]);
    static std::string looked;
    if (looked != what) looked = what, LOG("[demo] Link's head and eyes turn to %s (the game's head code)", what.c_str());
}

void configure(uint32_t arena, Call call_fn, void (*original)(Cpu*, uint32_t)) {
    g_arena = arena; g_call = call_fn; g_original = original;
    if (g_arena) std::memset(mem::ptr(g_arena), 0, kArenaBytes);
}
bool configured() { return g_arena && g_call && g_original; }

void install(const std::function<std::string(uint32_t)>& replaced_by, const std::function<void(uint32_t, void (*)(Cpu*))>& replace) {
    if (g_installed || !configured()) return;
    for (uint32_t fn : {kLookupId, kLookupName, kManagerUpdate, kManagerCreate, kSearchFromName, kDemoWindowWait})
        if (!replaced_by(fn).empty()) { LOG("[demo] %s owns %08X; demo steps disabled", replaced_by(fn).c_str(), fn); return; }
    replace(kLookupId, lookup_id);
    replace(kLookupName, lookup_name);
    replace(kManagerUpdate, manager_update);
    replace(kManagerCreate, manager_create);
    replace(kSearchFromName, search_name);
    replace(kDemoWindowWait, demo_window_wait);
    if (replaced_by(kSetNeckAngle).empty()) replace(kSetNeckAngle, set_neck_angle);
    else LOG("[demo] %s owns %08X; Link's look_at only in his wait, walk and dash modes", replaced_by(kSetNeckAngle).c_str(), kSetNeckAngle);
    g_installed = true;
    // the environment's execute only when a declared demo changes the weather (holds it on the Great Sea)
    const bool weather = story_scenes::any_demo_step([](const demo_scene::Demo& d) { return !d.weather.empty(); });
    const bool time = story_scenes::any_demo_step([](const demo_scene::Demo& d) { return !d.time.empty(); });
    // (the world editor's previews: both, a scene made in it may change either)
    const bool editor = story_scenes::editor_previews();
    if (weather || time || editor) story_demo_parts::light::install(parts(LightRecord), g_original, replaced_by, replace, weather || editor, time || editor);
    LOG("[demo] installed: virtual demo archive %s", kVirtualArchive);
}

namespace {
demo_scene::Demo g_demo;  // host copy of the requested demo (the record says where it is)
std::vector<uint32_t> g_particle_emitters;  // each demo particle's emitter its settings went to (demo_scene::particle_settings)
// a demo particle's emitter settings (frames, life, rate), once on each emitter its object makes, as the game sets its own
void particle_settings(uint32_t control) {
    if (std::none_of(g_demo.particles.begin(), g_demo.particles.end(), [](const demo_scene::Particle& p) { return p.emitter_settings(); })) return;
    const demo_scene::ParticleMemory m{[](uint32_t a) { return ld32(a); }, [](uint32_t a) { return ld8(a); }, [](uint32_t a, uint32_t v) { st32(a, v); },
                                       [](uint32_t a, uint16_t v) { st16(a, v); }};
    if (const unsigned n = demo_scene::particle_settings(m, control, g_demo.particles, g_particle_emitters))
        LOG("[demo] %u particle emitter(s) set at frame %u (how long they emit, their particles' life, their rate)", n, demo_frame());
}
bool g_camera_stopped = false;
CharacterResolver g_characters;                        // mod-placed actors by id (the scene's characters)
std::vector<demo_scene::CharacterRef> g_character_refs; // their clips (host side; the record keeps the actors)
std::vector<size_t> g_clip_cursor;
std::vector<demo_scene::ClipSpan> g_clip_spans;         // model actors' clips, for hold_clips
demo_scene::HoldState g_clip_holds[33];                  // per demo slot
struct Preroll { uint32_t id = 0, rate = 0; } g_prerolls[33];  // per demo slot: a first clip waiting for its frame
uint32_t g_lease_serial = 0;
// ids resolved against the game: "@Link" means Link's demo animation archive that is loaded now
std::function<int32_t(const demo_scene::Resource&)> resolver(Cpu* c) {
    return [c](const demo_scene::Resource& r) -> int32_t {
        if (r.archive != "@Link") return resource_id(r);
        for (const char* a : demo_scene::kLinkClipArchives)
            if (!c || archive_loaded(c, a)) {
                const int32_t id = resource_id({a, r.file});
                if (id >= 0) {
                    static std::string logged;
                    if (c && logged != r.file + a) { logged = r.file + a; LOG("[demo] Link clip %s is id 0x%X in %s", r.file.c_str(), unsigned(id), a); }
                    return id;
                }
            }
        return -1;
    };
}
// A game actor the port created for the running demo answers to its name before any of the room's
// (the room's own one may be waiting for an event of its own and not draw, as Outset's Helmaroc King);
// 0 while its creation is still pending. Not one of ours: ~0u.
uint32_t spawned_actor(Cpu* c, const std::string& name) {
    if (!recorded()) return ~0u;
    const uint32_t count = ld32(g_arena + SpawnCount);
    for (uint32_t i = 0; i < count && i < 8; ++i) {
        if (cstr(g_arena + Spawned + i * 16 + 4, 12) != name) continue;
        const uint32_t out = g_arena + Scratch + 0x74;
        st32(out, 0);
        call(c, kSearchById, {ld32(g_arena + Spawned + i * 16), out});
        return ld32(out);
    }
    return ~0u;
}
uint32_t find_actor(Cpu* c, const std::string& name) {
    if (const uint32_t own = spawned_actor(c, name); own != ~0u) return own;
    std::memset(mem::ptr(g_arena + Scratch), 0, 16);
    std::memcpy(mem::ptr(g_arena + Scratch), name.c_str(), std::min<size_t>(name.size(), 15));
    return call(c, kSearchFromName, {g_arena + Scratch, 0, 0});
}
demo_event_image::Origin origin_now(uint32_t link) {
    if (g_demo.origin_link) return {u32_as_f32(ld32(link + 0x314)), u32_as_f32(ld32(link + 0x318)), u32_as_f32(ld32(link + 0x31C)), g_demo.angle};
    if (g_demo.origin) return {g_demo.origin->x, g_demo.origin->y, g_demo.origin->z, g_demo.angle};
    return {0, 0, 0, 0};
}
// Phase 0b: a game actor the demo names but the room doesn't have is created for the demo, at the
// first key of its position track (or beside Link), and removed again afterwards.
const uint32_t kDemo00Execute = GC(0x02121390), kDemo00IsDelete = GC(0x0212290C), kActorQueueHead = GD(0x101F3328);
constexpr uint32_t kSubMethod = 0xF0, kDemoSlotId = 0x2DC, kDemo00LoadedClip = 0x3D8;
struct CarriedModel { std::string id, name; demo_scene::Resource model; uint32_t actor = 0, process = 0, methods = 0, j3d = 0; };
std::vector<CarriedModel> g_taken_models;  // carried models a demo has taken over (their slot gets their model)
struct CarriedSpawn { std::string name; uint32_t pid = 0; };
struct CarriedCharacter { std::string character; uint32_t actor = 0, process = 0, lease = 0; };
std::vector<CarriedModel> g_carry_models;
std::vector<CarriedSpawn> g_carry_spawns;
std::vector<CarriedCharacter> g_carry_characters;
std::vector<demo_scene::Actor> g_carry_from;  // the finished demo's cast, for the next demo to match
uint32_t g_carry_archives = 0;
bool g_carry_captured = false, g_carry_drop = false;
bool alive(uint32_t actor, uint32_t process) { return actor >= 0x10000000u && actor < 0x50000000u && ld32(actor + 4) == process; }
bool spawn_missing(Cpu* c, std::string& why) {
    const uint32_t play = call(c, kPlay, {}), link = play ? ld32(play + kPlayer) : 0;
    if (!link) return why = "no game play scene", false;
    demo_scene::Compiled compiled;
    if (!demo_scene::compile(g_demo, resolver(c), compiled, why)) return false;
    uint32_t count = 0;
    for (const auto& cast : compiled.cast) {
        // the one the demo before made, carried over: this demo takes it as it stands
        if (auto it = std::find_if(g_carry_spawns.begin(), g_carry_spawns.end(), [&](const CarriedSpawn& s) { return s.name == cast.name; }); it != g_carry_spawns.end()) {
            const uint32_t slot = g_arena + Spawned + count * 16;
            st32(slot, it->pid);
            text(slot + 4, cast.name);
            st32(g_arena + SpawnCount, ++count);
            LOG("[demo] %s (process %u) goes on from the demo before", cast.name.c_str(), it->pid);
            g_carry_spawns.erase(it);
            continue;
        }
        if (!cast.own) {
            if (const uint32_t room = find_actor(c, cast.name)) {
                LOG("[demo] %s: the room's own (params %08X) plays in the demo; its own code decides whether it shows (\"spawn\": \"always\" creates one for the demo)",
                    cast.name.c_str(), ld32(room + 0xB0));
                continue;
            }
        }
        if (!cast.spawn) return why = "actor " + cast.name + " is not in this room", false;
        if (count >= 8) return why = "a demo creates at most 8 game actors", false;
        const uint32_t name = g_arena + Scratch + 0x60;
        std::memset(mem::ptr(name), 0, 16);
        std::memcpy(mem::ptr(name), cast.name.c_str(), cast.name.size());
        const uint32_t entry = call(c, kSearchName, {name});
        if (!entry) return why = "the game has no actor named " + cast.name, false;
        const demo_event_image::Origin o = origin_now(link);
        float pos[3] = {u32_as_f32(ld32(link + 0x314)), u32_as_f32(ld32(link + 0x318)), u32_as_f32(ld32(link + 0x31C))};
        if (cast.placed) {
            const float a = o.angle_y * 3.14159265f / 180.f, cs = std::cos(a), sn = std::sin(a);
            pos[0] = o.x + cast.position.x * cs + cast.position.z * sn;
            pos[1] = o.y + cast.position.y;
            pos[2] = o.z - cast.position.x * sn + cast.position.z * cs;
        }
        const uint32_t args = g_arena + Scratch + 0x30;  // position, angle (6 bytes + pad), scale
        for (unsigned i = 0; i < 3; ++i) st32(args + i * 4, f32_as_u32(pos[i]));
        std::memset(mem::ptr(args + 12), 0, 8);
        for (unsigned i = 0; i < 3; ++i) st32(args + 20 + i * 4, f32_as_u32(1.f));
        const uint32_t sub = ld8(entry + 0xA);
        // fopAcM_create puts the actor into the process layer that is current at the call. The scene
        // player runs between the game's process handlers, where the current layer is whatever the last
        // one left, often the root layer. An actor in the root layer is drawn twice a frame: by the root
        // layer's own draw and by the actor draw queue the play scene draws. Its model packets then go
        // into the same J3D draw bucket twice, the bucket's list loops on itself and
        // J3DDrawBuffer::drawHead never returns (the scene preview hang). So the demo's actors are made
        // in Link's layer (the play scene's), where the game keeps its own actors.
        const uint32_t layer = ld32(link + kProcessLayer);
        if (!layer) return why = "Link's process layer is unknown", false;
        const uint32_t previous = call(c, kCurrentLayer, {});
        uint32_t pid = 0xFFFFFFFFu;
        call(c, kSetCurrentLayer, {layer});
        try {
            pid = call(c, kActorCreate, {ld16(entry + 8), cast.params, args, uint32_t(int8_t(ld8(link + 0x326))), args + 12, args + 20, sub == 0xFF ? 0xFFFFFFFFu : sub, 0});
        } catch (...) {
            call(c, kSetCurrentLayer, {previous});
            throw;
        }
        call(c, kSetCurrentLayer, {previous});
        if (pid == 0xFFFFFFFFu) return why = "the game could not create " + cast.name, false;
        if (previous != layer) LOG("[demo] %s goes into Link's process layer %08X (the current layer was %08X)", cast.name.c_str(), layer, previous);
        const uint32_t slot = g_arena + Spawned + count * 16;
        st32(slot, pid);
        text(slot + 4, cast.name);
        st32(g_arena + SpawnCount, ++count);
        LOG("[demo] created %s (process %u, params %08X) for the demo", cast.name.c_str(), pid, cast.params);
    }
    return true;
}
bool cast_ready(Cpu* c) {
    demo_scene::Compiled compiled;
    std::string why;
    if (!demo_scene::compile(g_demo, resolver(c), compiled, why)) return false;
    for (const auto& cast : compiled.cast) if (!find_actor(c, cast.name)) return false;
    // the mod's own placed actors may still be on their way in (a scene can start as the room loads)
    for (const auto& ch : compiled.characters) { const uint32_t a = g_characters ? g_characters(ch.character) : 0; if (!a || !ld32(a + 4) || ld32(a + 4) == 0xFFFFFFFFu) return false; }
    return true;
}
std::string missing_cast(Cpu* c) {
    demo_scene::Compiled compiled;
    std::string why, out;
    if (!demo_scene::compile(g_demo, resolver(c), compiled, why)) return why;
    for (const auto& cast : compiled.cast) if (!find_actor(c, cast.name)) out += (out.empty() ? "" : ", ") + cast.name;
    for (const auto& ch : compiled.characters) if (!(g_characters ? g_characters(ch.character) : 0)) out += (out.empty() ? "" : ", ") + ch.character;
    return out;
}
void remove_spawned(Cpu* c) {
    const uint32_t count = ld32(g_arena + SpawnCount);
    for (uint32_t i = 0; i < count && i < 8; ++i) {
        const uint32_t pid = ld32(g_arena + Spawned + i * 16);
        st32(g_arena + Scratch + 0x70, 0);
        call(c, kSearchById, {pid, g_arena + Scratch + 0x70});
        const uint32_t actor = ld32(g_arena + Scratch + 0x70);
        if (actor) call(c, kActorDelete, {actor});
    }
    st32(g_arena + SpawnCount, 0);
}
// Phase 0: the archives the demo's files come from are loaded (and held) like an actor would.
bool load_archives(Cpu* c, bool& ready, std::string& why) {
    ready = true;
    const uint32_t count = ld32(g_arena + ArchiveCount);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t entry = g_arena + Archives + i * 24;
        const uint32_t state = call(c, kResLoad, {entry + 12, entry});
        if (ld32(g_arena + Ticks) < 4) LOG("[demo] archive %s load state %u (loaded %u)", cstr(entry, 12).c_str(), state, unsigned(archive_loaded(c, cstr(entry, 12))));
        if (state == 4) { st32(entry + 20, 1); continue; }
        if (state >= 5) return why = "archive " + cstr(entry, 12) + " could not be loaded", false;
        ready = false;
    }
    return true;
}
void drop_archives(Cpu* c) {
    const uint32_t count = ld32(g_arena + ArchiveCount);
    for (uint32_t i = 0; i < count && i < 16; ++i) {
        const uint32_t entry = g_arena + Archives + i * 24;
        if (ld32(entry + 20)) call(c, kResDelete, {entry + 12, entry});
        st32(entry + 20, 0);
    }
    st32(g_arena + ArchiveCount, 0);
}
// The carried cast. A demo's cast that the scene's next demo has again under the same id (demo_scene::carried: the
// same model, mod character or game actor) stays on the screen across the seam, as it was at the demo's last frame,
// and the next demo takes the same actor over, instead of the place being empty while the game clears the demo and
// the next one makes its own:
//  - model actors (the game's daDemo00, which deletes itself on its first execute without its demo slot): near the
//    demo's end their process methods are swapped for a copy whose execute does nothing (daDemo00's IsDelete, which
//    returns 1), so they stay, drawn, in their last pose; the next demo's object of the same name (d_act<n>) finds
//    the actor (search_name) and its methods are given back, its clip set again; the archives they draw from stay
//    loaded until then (their entries kept at CarryArchives), and the NPC joint callbacks stay off (quiet_models);
//  - mod characters keep their scene lease, so they stand as the demo left them; the next demo leases them again;
//  - game actors the demo created stay until the next demo takes them instead of creating its own.
// What the next demo doesn't take goes when it starts, and everything at the scenes' end (finished, skipped,
// interrupted, a new event, a loaded state) or when a demo doesn't finish.
uint32_t demo00_at(uint32_t index) {  // the daDemo00 actor of a demo slot
    uint32_t n = ld32(kActorQueueHead);
    for (int k = 0; n && k < 2048; k++, n = ld32(n + 8)) {
        if (n < 0x10000000 || n >= 0x50000000) break;
        const uint32_t a = ld32(n + 0xC);
        if (a < 0x10000000 || a >= 0x50000000 || ld8(a + kDemoSlotId) != index) continue;
        const uint32_t sub = ld32(a + kSubMethod);
        if (sub >= 0x10000000 && sub < 0x50000000 && ld32(sub + 8) == kDemo00Execute) return a;
    }
    return 0;
}
// near the demo's end (manager_update): its model actors stop executing, so they don't go with the demo
void carry_capture(Cpu* c) {
    if (g_carry_captured) return;
    g_carry_captured = true;
    std::vector<const demo_scene::Actor*> models;
    for (const auto& a : g_demo.actors) if (a.kind == demo_scene::Actor::Kind::Model) models.push_back(&a);
    const uint32_t pool = ld32(kDemoPool);
    if (models.empty() || !pool) return;
    size_t n = 0;
    for (uint32_t index = 1, count = std::min<uint32_t>(ld8(pool), 32); index <= count && n < models.size(); ++index) {
        const uint32_t slot = call(c, kDemoActor, {pool, index});
        if (slot < 0x10000000u || slot >= 0x50000000u || !(ld32(slot + 0x28) & 0x10000u)) continue;
        const auto& m = *models[n];
        const std::string name = "d_act" + std::to_string(n++);
        const uint32_t actor = demo00_at(index);
        if (!actor) continue;
        const uint32_t methods = ld32(actor + kSubMethod);
        for (uint32_t k = 0; k < 0x20; k += 4) st32(g_arena + CarryMethods + k, ld32(methods + k));
        st32(g_arena + CarryMethods + 8, kDemo00IsDelete);
        st32(actor + kSubMethod, g_arena + CarryMethods);
        g_carry_models.push_back({m.id, name, m.model, actor, ld32(actor + 4), methods, ld32(slot + 0x48)});
    }
    if (!g_carry_models.empty()) LOG("[demo] %zu model actor(s) stay for the scene's next demo", g_carry_models.size());
}
void carry_near_end(Cpu* c) {
    if (recorded() && ld32(kDemoFile) == g_arena + Stb && ld32(kDemoMode) == 1 && demo_scene::carry_due(ld32(kDemoFrame), g_demo.frames)) carry_capture(c);
}
void carry_drop_models(Cpu* c, bool all, const std::vector<std::string>& keep = {}) {
    for (auto it = g_carry_models.begin(); it != g_carry_models.end();) {
        if (!all && std::find(keep.begin(), keep.end(), it->id) != keep.end()) { ++it; continue; }
        if (alive(it->actor, it->process)) {
            st32(it->actor + kSubMethod, it->methods);
            call(c, kActorDelete, {it->actor});
            LOG("[demo] carried model %s goes", it->id.c_str());
        }
        it = g_carry_models.erase(it);
    }
}
void carry_drop_archives(Cpu* c) {
    for (uint32_t i = 0; i < g_carry_archives && i < 8; ++i) {
        const uint32_t entry = g_arena + CarryArchives + i * 24;
        if (ld32(entry + 20) && ld8(entry)) call(c, kResDelete, {entry + 12, entry});
        st32(entry + 20, 0);
    }
    g_carry_archives = 0;
}
// everything carried goes (the scenes ended, or a demo didn't finish)
void carry_drop(Cpu* c) {
    g_carry_drop = false;
    const bool models = !g_carry_models.empty();
    carry_drop_models(c, true);
    for (const auto& s : g_carry_spawns) {
        st32(g_arena + Scratch + 0x70, 0);
        call(c, kSearchById, {s.pid, g_arena + Scratch + 0x70});
        if (const uint32_t actor = ld32(g_arena + Scratch + 0x70)) call(c, kActorDelete, {actor});
    }
    g_carry_spawns.clear();
    for (const auto& ch : g_carry_characters) {
        mod_actor::Identity id;
        if (alive(ch.actor, ch.process) && mod_actor::identify(c, ch.actor, id)) mod_actor::end_scene(c, id, ch.lease);
    }
    g_carry_characters.clear();
    g_carry_from.clear();
    if (models && !recorded()) restore_models();
    carry_drop_archives(c);
}
// the next demo starts: what it has again stays for it, the rest goes
void carry_adopt(Cpu* c, const demo_scene::Demo& next) {
    if (g_carry_from.empty() && g_carry_models.empty() && g_carry_spawns.empty() && g_carry_characters.empty()) return;
    const auto keep = demo_scene::carried(g_carry_from, next.actors);
    // a model keeps its actor under the next demo's name for it
    unsigned n = 0;
    for (const auto& a : next.actors) {
        if (a.kind != demo_scene::Actor::Kind::Model) continue;
        const std::string name = "d_act" + std::to_string(n++);
        for (auto& m : g_carry_models) if (m.id == a.id) m.name = name;
    }
    carry_drop_models(c, false, keep);
    for (auto it = g_carry_spawns.begin(); it != g_carry_spawns.end();) {
        const bool kept = std::any_of(next.actors.begin(), next.actors.end(), [&](const demo_scene::Actor& a) {
            return a.kind == demo_scene::Actor::Kind::Game && a.actor == it->name && std::find(keep.begin(), keep.end(), a.id) != keep.end(); });
        if (kept) { ++it; continue; }
        st32(g_arena + Scratch + 0x70, 0);
        call(c, kSearchById, {it->pid, g_arena + Scratch + 0x70});
        if (const uint32_t actor = ld32(g_arena + Scratch + 0x70)) call(c, kActorDelete, {actor});
        it = g_carry_spawns.erase(it);
    }
    for (auto it = g_carry_characters.begin(); it != g_carry_characters.end();) {
        const bool kept = std::any_of(next.actors.begin(), next.actors.end(), [&](const demo_scene::Actor& a) {
            return a.kind == demo_scene::Actor::Kind::Character && a.character == it->character && std::find(keep.begin(), keep.end(), a.id) != keep.end(); });
        if (kept) { ++it; continue; }
        mod_actor::Identity id;
        if (alive(it->actor, it->process) && mod_actor::identify(c, it->actor, id)) mod_actor::end_scene(c, id, it->lease);
        it = g_carry_characters.erase(it);
    }
    g_carry_from.clear();
    if (!keep.empty()) LOG("[demo] carried into this demo: %zu model(s), %zu character(s), %zu game actor(s)", g_carry_models.size(), g_carry_characters.size(), g_carry_spawns.size());
}
// A taken-over daDemo00 made its model before: its new demo slot doesn't get it from it, so it gets the one it had
// (dDemo_actor_c +0x48: the demo's models wait and the joints others attach to read it)
void carry_place_models(Cpu* c) {
    const uint32_t pool = ld32(kDemoPool);
    if (!pool) return;
    for (const auto& m : g_taken_models) {
        if (!alive(m.actor, m.process) || !m.j3d) continue;
        const uint32_t index = ld8(m.actor + kDemoSlotId), slot = index && index <= 32 ? call(c, kDemoActor, {pool, index}) : 0;
        if (slot >= 0x10000000u && slot < 0x50000000u && !ld32(slot + 0x48)) st32(slot + 0x48, m.j3d);
    }
}
uint32_t carried_model(const std::string& name) {
    for (auto it = g_carry_models.begin(); it != g_carry_models.end(); ++it) {
        if (it->name != name || !alive(it->actor, it->process)) continue;
        const uint32_t actor = it->actor;
        st32(actor + kSubMethod, it->methods);       // it executes again, in the new demo's slot
        st32(actor + kDemo00LoadedClip, 0xFFFFFFFFu);  // and takes the new demo's clip (its ids are the new demo's)
        LOG("[demo] %s (%s) goes on in the next demo: the same actor %08X", it->id.c_str(), name.c_str(), actor);
        g_taken_models.push_back(*it);
        g_carry_models.erase(it);
        return actor;
    }
    return 0;
}
// Phase 1: participants present, then the demo's event list replaces the stage's until the end.
bool begin(Cpu* c, std::string& why) {
    const uint32_t play = call(c, kPlay, {}), link = play ? ld32(play + kPlayer) : 0;
    if (!play || !link) return why = "no game play scene", false;
    if (ld32(kDemoMode) || ld32(kDemoFile)) return why = "a game demo is running", false;
    // The demo message window takes a code only when it differs from the last one it took (window
    // +0x154), and keeps that across demos: this demo's messages continue the alternation from there.
    const uint32_t window = ld32(g_arena + Kept), window_code = window ? ld32(window + 0x154) : 0;
    const uint32_t first_code = demo_scene::first_message_code(window_code);
    st32(g_arena + MessageCodeFirst, first_code);
    {   // Link without a position track stays where he is through his modes and clips (demo_scene::pin_link)
        const demo_scene::Vec here{u32_as_f32(ld32(link + 0x314)), u32_as_f32(ld32(link + 0x318)), u32_as_f32(ld32(link + 0x31C))};
        const demo_scene::Vec origin = g_demo.origin_link ? here : g_demo.origin ? demo_scene::Vec{g_demo.origin->x, g_demo.origin->y, g_demo.origin->z} : demo_scene::Vec{};
        if (demo_scene::pin_link(g_demo, here, origin, g_demo.origin_link || g_demo.origin ? g_demo.angle : 0.f))
            LOG("[demo] Link has no position track: he stays where he stands (%.0f %.0f %.0f) through his modes", here.x, here.y, here.z);
        // "position_relative": his keys are offsets from here
        if (demo_scene::relative_link(g_demo, here, origin, g_demo.origin_link || g_demo.origin ? g_demo.angle : 0.f))
            LOG("[demo] Link's position keys are offsets from where he stands (%.0f %.0f %.0f)", here.x, here.y, here.z);
    }
    demo_scene::Compiled compiled;
    if (!demo_scene::compile(g_demo, resolver(c), compiled, why, first_code)) return false;
    // the mod-placed actors behind MA00..: present now, mod actors leased from their own motion
    if (compiled.characters.size() > 12) return why = "a demo drives at most 12 characters", false;
    for (size_t i = 0; i < compiled.characters.size(); ++i) {
        const uint32_t actor = g_characters ? g_characters(compiled.characters[i].character) : 0;
        if (!actor || !ld32(actor + 4) || ld32(actor + 4) == 0xFFFFFFFFu) return why = "character " + compiled.characters[i].character + " is not here", false;
        st32(g_arena + Characters + uint32_t(i) * 8, actor);
        st32(g_arena + Characters + uint32_t(i) * 8 + 4, ld32(actor + 4));
        if (ld16(actor + 8) == 0x175) st32(g_arena + CharacterState + uint32_t(i) * 16 + 12, ld32(actor + 0x89C));  // its own animation table, back after the demo
    }
    if (!++g_lease_serial) ++g_lease_serial;
    st32(g_arena + Lease, 0x444D0000u | (g_lease_serial & 0xFFFF));
    for (size_t i = 0; i < compiled.characters.size(); ++i) {
        mod_actor::Identity id;
        const uint32_t actor = ld32(g_arena + Characters + uint32_t(i) * 8);
        // carried from the demo before: its lease from there ends right before this demo's (it stood as it was)
        for (auto it = g_carry_characters.begin(); it != g_carry_characters.end(); ++it)
            if (it->actor == actor) {
                if (alive(it->actor, it->process) && mod_actor::identify(c, actor, id)) mod_actor::end_scene(c, id, it->lease);
                g_carry_characters.erase(it);
                break;
            }
        if (mod_actor::identify(c, actor, id) && !mod_actor::begin_scene(c, id, ld32(g_arena + Lease)))
            return why = "character " + compiled.characters[i].character + " is busy", false;
    }
    st32(g_arena + CharacterCount, uint32_t(compiled.characters.size()));
    g_character_refs = compiled.characters;
    g_clip_spans = compiled.clip_spans;
    g_through_hold = compiled.through_hold;
    for (auto& h : g_clip_holds) h.clear();
    for (auto& p : g_prerolls) p = {};
    for (const auto& a : g_demo.actors)
        if (a.kind == demo_scene::Actor::Kind::Model && a.clips.empty())
            LOG("[demo] model actor %s has no clip: it shows its model's bind pose", a.id.c_str());
    g_clip_cursor.assign(compiled.characters.size(), 0);
    // every participant must exist: the game refuses a whole demo when one named actor is missing
    for (const auto& name : compiled.participants) {
        std::memset(mem::ptr(g_arena + Scratch), 0, 16);
        std::memcpy(mem::ptr(g_arena + Scratch), name.c_str(), name.size());
        if (!call(c, kSearchFromName, {g_arena + Scratch, 0, 0})) return why = "actor " + name + " is not in this room", false;
    }
    if (compiled.stb.size() > kArenaBytes - Stb) return why = "demo data too large", false;
    uint32_t numbers[2] = {0, 0};
    // both codes when there are messages: the alternation may start on either (first_code)
    for (size_t i = 0; i < 2 && !compiled.messages.empty(); ++i)
        if ((numbers[i] = resolve_message(c, demo_scene::kDemoMessageCodes[i])) > 0xFFFF) return why = "the game has no message for a demo message code", false;
    demo_event_image::Spec spec;
    if (g_demo.origin_link) spec.origin = demo_event_image::Origin{u32_as_f32(ld32(link + 0x314)), u32_as_f32(ld32(link + 0x318)), u32_as_f32(ld32(link + 0x31C)), g_demo.angle};
    else if (g_demo.origin) spec.origin = demo_event_image::Origin{g_demo.origin->x, g_demo.origin->y, g_demo.origin->z, g_demo.angle};
    if (!g_demo.time.empty() && !story_demo_parts::light::time_ready()) return why = "demo time changes are not installed (another hook owns the game's time change)", false;
    const auto light = demo_scene::light_points(g_demo);
    for (uint32_t i = 0; i < light.size(); ++i)
        spec.light.push_back({demo_scene::kLightStartFlag0 + i, demo_scene::kLightEndFlag0 + i, light[i].hour, light[i].rain && *light[i].rain > 0});
    spec.light_wait_flag = demo_scene::kLightWaitFlag;
    std::vector<uint8_t> image;
    if (!demo_event_image::make(spec, image, why)) return false;
    const uint32_t image_address = image.size() <= Stb - Image ? g_arena + Image : g_arena + ImageLarge;
    if (image.size() > demo_event_image::kMaxImageBytes) return why = "demo event image too large", false;
    if (spec.origin) { st32(g_arena + Origin, f32_as_u32(spec.origin->x)); st32(g_arena + Origin + 4, f32_as_u32(spec.origin->y)); st32(g_arena + Origin + 8, f32_as_u32(spec.origin->z)); st32(g_arena + Origin + 12, f32_as_u32(spec.origin->angle_y)); }
    const uint32_t manager = play + kManager;
    (void)origin_now;
    st32(g_arena + ManagerAt, manager);
    for (unsigned i = 0; i < 8; ++i) st32(g_arena + RetailWords + i * 4, ld32(manager + i * 4));
    st32(g_arena + RetailCameraPlay, ld32(manager + 0x20));
    st32(g_arena + RetailCurrent, ld32(manager + 0x53C));
    std::memcpy(mem::ptr(g_arena + RetailFlags), mem::ptr(manager + 0x3C), kFlagBytes);
    std::memcpy(mem::ptr(g_arena + SavedArc), mem::ptr(kDemoArcName), 12);
    st32(g_arena + VirtualCount, uint32_t(compiled.virtual_ids.size()));
    restore_models();  // (a demo that did not drain: only words still cleared are set again)
    g_model_entry.assign(compiled.virtual_ids.size(), false);
    for (size_t i = 0; i < compiled.virtual_ids.size(); ++i) {
        const std::string& file = compiled.virtual_ids[i].first.file;
        g_model_entry[i] = file.size() > 4 && file.compare(file.size() - 4, 4, ".bdl") == 0;
        const uint32_t entry = g_arena + Virtual + uint32_t(i) * 16;
        text(entry, compiled.virtual_ids[i].first.archive);
        st32(entry + 12, compiled.virtual_ids[i].second);
    }
    std::memcpy(mem::ptr(image_address), image.data(), image.size());
    st32(g_arena + ImageAt, image_address);
    story_demo_parts::attach::begin(parts(AttachRecord));
    story_demo_parts::light::begin(c, parts(LightRecord), g_demo);
    std::memcpy(mem::ptr(g_arena + Stb), compiled.stb.data(), compiled.stb.size());
    st32(g_arena + StbBytes, uint32_t(compiled.stb.size()));
    st32(g_arena + MessageCount, uint32_t(compiled.messages.size()));
    g_messages = compiled.messages;
    g_texts.clear();
    for (const auto& m : g_messages) {
        std::u16string t;
        if (!story_mail::can_say()) return why = "demo messages need the story system's message hooks", false;
        if (!text_size::append(m.text, true, t, why)) return false;  // {big}, {small} ... (text_size.h)
        text_voice::apply_text(m.voice, t);  // its voice (text_voice.h): a tag in front; an opening sound goes with arm()
        g_texts.push_back(std::move(t));
    }
    st32(g_arena + MessageIndex, 0);
    st32(g_arena + DemoFlagSet, 0);
    st32(g_arena + MessageShown, 0);
    for (unsigned i = 0; i < 2; ++i) st32(g_arena + MessageNumbers + i * 4, numbers[i]);
    if (!g_messages.empty()) LOG("[demo] messages show as messages %u and %u (demo message codes %u, %u); the first message uses %u (the window's last code %u)", numbers[0], numbers[1],
        demo_scene::kDemoMessageCodes[0], demo_scene::kDemoMessageCodes[1], demo_scene::demo_message_code(0, first_code), window_code);
    arm(0);
    std::memset(mem::ptr(kDemoArcName), 0, 12);
    std::memcpy(mem::ptr(kDemoArcName), kVirtualArchive, sizeof kVirtualArchive - 1);
    st32(g_arena + Phase, 1);
    st32(g_arena + Ticks, 0);
    call(c, kClearBase, {manager});
    call(c, kSetData, {manager, image_address});
    if (!call(c, kOrderEvent, {manager, 0})) return why = "the game refused the demo event", false;
    if (g_camera_stopped) { const uint32_t camera = call(c, kCamera, {}); if (mem::in_mem2(camera)) { call(c, kStartCamera, {camera}); st32(g_arena + CameraStarted, camera); } }
    LOG("[demo] started: %zu bytes STB, %zu archive files, %zu participants, %zu messages, origin %s", compiled.stb.size(), compiled.virtual_ids.size(), compiled.participants.size(),
        compiled.messages.size(), spec.origin ? "set" : "none");
    return true;
}
}  // namespace

void restore_doors(Cpu* c);  // the demo's doors back as they were (below)
namespace {
// a demo step requested while the previous demo is still being cleared (host side: a state load ends
// the scene, and release() drops it)
struct Waiting { demo_scene::Demo demo; bool camera_stopped = false; CharacterResolver characters; };
std::optional<Waiting> g_waiting;
demo_start_gate::Gate g_gate;
// A demo that played to its end: its last shot in world space, held on its camera (hold_last_shot) through what
// follows without a camera of its own (steps without a camera, a chain, the next demo's start gate and loading)
// until the next demo plays, a camera step runs or the scene ends (forget_last_shot).
// The drawn view: the camera's mViewCache (+0x3C: direction R/V/U, centre +0x44, eye +0x50, fovy +0x60, bank), the
// render input. While a demo plays it is noted each camera frame; its held last shot writes it back, so the picture
// keeps the demo's last framing and lens (once the demo is released the camera's own lens comes back, a wider view).
// With it the HD projection zoom (mScale +0x730, mTarget +0x734: camera_draw eases it back to 1 once the cinema-scope
// mode ends, a wider picture from the same eye and lens) and the trim size (+0x600) the demo drew with.
// Above all the body's own view (+0x10: centre, eye, up, bank, fovy +0x38), which the camera's store copies to the
// process's look-at that camera_draw draws with: the demo's lens is there.
constexpr uint32_t kActorStatus = 0x2E0, kNoDraw = 0x01000000;
constexpr uint32_t kBodyView = 0x10, kViewCache = 0x3C, kViewBytes = 0x2C, kTrimSize = 0x600, kZoom = 0x730;
struct Drawn { uint8_t body[kViewBytes]{}, view[kViewBytes]{}; uint32_t trim = 0, zoom[2]{}; };
void note_drawn(uint32_t camera, Drawn& d) { std::memcpy(d.body, mem::ptr(camera + kBodyView), kViewBytes); std::memcpy(d.view, mem::ptr(camera + kViewCache), kViewBytes); d.trim = ld32(camera + kTrimSize); d.zoom[0] = ld32(camera + kZoom); d.zoom[1] = ld32(camera + kZoom + 4); }
void put_drawn(uint32_t camera, const Drawn& d) { std::memcpy(mem::ptr(camera + kBodyView), d.body, kViewBytes); std::memcpy(mem::ptr(camera + 0xD4 - 0x248), d.body + 0x28, 4); /* the process's fovy too */ std::memcpy(mem::ptr(camera + kViewCache), d.view, kViewBytes); st32(camera + kTrimSize, d.trim); st32(camera + kZoom, d.zoom[0]); st32(camera + kZoom + 4, d.zoom[1]); }
struct Shot { bool valid = false; uint32_t camera = 0; float centre[3]{}, eye[3]{}; bool view = false; Drawn drawn; float fovy = 0; } g_shot;
bool g_demo_view = false;
Drawn g_demo_drawn;
bool archives_of(const demo_scene::Demo& demo, std::vector<std::string>& archives, std::string& why) {
    // resolve every file now (static tables): a wrong archive or file name refuses before anything changes
    demo_scene::Compiled compiled;
    if (!demo_scene::compile(demo, resolver(nullptr), compiled, why)) return false;
    for (const auto& [r, id] : compiled.virtual_ids)
        if (std::find(archives.begin(), archives.end(), r.archive) == archives.end()) archives.push_back(r.archive);
    if (archives.size() > 16) return why = "demo uses more than 16 archives", false;
    return true;
}
}  // namespace

// A scene's demo shows its first picture from the first frame after the step before it (the talk whose words started the
// scene, the demo before it): held on the scene's stopped camera while its data loads (or the demo before is cleared),
// until its own camera draws. The game hands over from one event to the next in one event check (dEvt_control_c::check:
// the old one's endProc, then the next one starts), so no frame of another camera shows between them.
// the first shot into the stopped camera (dCamera_c): where it steers from (direction +0x08, centre +0x10, eye +0x1C,
// fovy +0x38), the view this frame is drawn from (mViewCache +0x3C: direction +0, centre +8, eye +0x14, fovy +0x24) and
// the process's look-at (centre 0xE8, eye 0xDC, fovy 0xD4; the body sits 0x248 into the process); the direction is the
// eye from the centre as a globe (radius, inclination, azimuth: cSGlobe), the fovy only when the demo has one
void put_first_shot(uint32_t camera) {
    const float dx = g_shot.eye[0] - g_shot.centre[0], dy = g_shot.eye[1] - g_shot.centre[1], dz = g_shot.eye[2] - g_shot.centre[2];
    const auto angle = [](float y, float x) { return uint16_t(int16_t(std::lround(std::atan2(y, x) * 32768.f / 3.14159265f))); };
    const float radius = std::sqrt(dx * dx + dy * dy + dz * dz);
    const uint16_t inclination = angle(dy, std::sqrt(dx * dx + dz * dz)), azimuth = angle(dx, dz);
    struct Place { uint32_t direction, centre, eye, fovy; };
    for (const Place& p : {Place{camera + 0x08, camera + 0x10, camera + 0x1C, camera + 0x38}, Place{camera + kViewCache, camera + kViewCache + 8, camera + kViewCache + 0x14, camera + kViewCache + 0x24},
                           Place{0, camera + 0xE8 - 0x248, camera + 0xDC - 0x248, camera + 0xD4 - 0x248}}) {
        if (p.direction) st32(p.direction, f32_as_u32(radius)), st16(p.direction + 4, inclination), st16(p.direction + 6, azimuth);
        for (int i = 0; i < 3; ++i) st32(p.centre + uint32_t(i) * 4, f32_as_u32(g_shot.centre[i])), st32(p.eye + uint32_t(i) * 4, f32_as_u32(g_shot.eye[i]));
        if (g_shot.fovy > 0) st32(p.fovy, f32_as_u32(g_shot.fovy));
    }
}

void hold_first_shot(Cpu* c, const demo_scene::Demo& demo) {
    const uint32_t camera = call(c, kCamera, {});
    if (!mem::in_mem2(camera)) return;
    demo_scene::Vec origin{};
    if (demo.origin_link) {
        const uint32_t play = call(c, kPlay, {}), link = play ? ld32(play + kPlayer) : 0;
        if (!link) return;
        origin = {u32_as_f32(ld32(link + 0x314)), u32_as_f32(ld32(link + 0x318)), u32_as_f32(ld32(link + 0x31C))};
    } else if (demo.origin) origin = *demo.origin;
    const auto first = demo_scene::first_shot(demo, origin, demo.angle);
    if (!first) return;
    // a model the demo before kept for this one that this one doesn't have goes when it starts: out of its first picture now
    for (const auto& m : g_carry_models)
        if (alive(m.actor, m.process) && std::none_of(demo.actors.begin(), demo.actors.end(), [&](const demo_scene::Actor& a) { return a.id == m.id; }))
            st32(m.actor + kActorStatus, ld32(m.actor + kActorStatus) | kNoDraw);
    g_shot = Shot{};
    g_shot.valid = true; g_shot.camera = camera; g_shot.fovy = first->fovy.value_or(0.f);
    const demo_scene::Vec* from[2] = {&first->centre, &first->eye};
    for (int k = 0; k < 2; ++k) for (int i = 0; i < 3; ++i) (k ? g_shot.eye : g_shot.centre)[i] = i == 0 ? from[k]->x : i == 1 ? from[k]->y : from[k]->z;
    // the stopped camera's own place (dCamera_c::Set, as the scenes' camera steps), so its next update keeps the shot
    // (and not one set before, the last demo's), and the shot into this frame's picture already
    const uint32_t at = g_arena + PartsScratch + 0x20;
    for (int i = 0; i < 3; ++i) st32(at + uint32_t(i) * 4, f32_as_u32(g_shot.centre[i])), st32(at + 12 + uint32_t(i) * 4, f32_as_u32(g_shot.eye[i]));
    call(c, kSetCamera, {camera, at, at + 12});
    put_first_shot(camera);  // this frame's picture already (the step runs after the camera's own update, before the draw)
}

bool start(Cpu* c, const demo_scene::Demo& demo, bool camera_stopped, CharacterResolver characters, std::string& why) {
    if (!g_installed || !configured()) return why = "demo steps are not installed", false;
    if (recorded() && ld32(g_arena + Phase) != kDraining) return why = "another demo is running", false;
    std::vector<std::string> archives;
    if (!archives_of(demo, archives, why)) return false;
    if (recorded()) {
        // right after another demo: this one starts once that one is cleared (poll())
        g_waiting = Waiting{demo, camera_stopped, std::move(characters)};
        if (camera_stopped) hold_first_shot(c, demo);
        g_gate.arm();
        LOG("[demo] requested while the previous demo is being cleared: it starts when that is done");
        return true;
    }
    std::memset(mem::ptr(g_arena), 0, Stb);
    for (size_t i = 0; i < archives.size(); ++i) text(g_arena + Archives + uint32_t(i) * 24, archives[i]);
    st32(g_arena + ArchiveCount, uint32_t(archives.size()));
    restore_doors(c);  // (a demo that did not drain: its doors back first)
    g_demo = demo;
    g_particle_emitters.clear();
    g_carry_captured = false;
    g_taken_models.clear();
    carry_adopt(c, demo);
    g_models_expected = uint32_t(std::count_if(demo.actors.begin(), demo.actors.end(), [](const demo_scene::Actor& a) { return a.kind == demo_scene::Actor::Kind::Model; }));
    g_models_wait.arm(g_models_expected > 0);
    g_models_result = 1;
    g_first_applied = false;
    g_camera_stopped = camera_stopped;
    g_characters = std::move(characters);
    if (camera_stopped) hold_first_shot(c, demo);
    st32(g_arena + Phase, 0);
    st32(g_arena + Marker, kMarker);
    LOG("[demo] requested: %zu archives to load", archives.size());
    return true;
}

Poll poll(Cpu* c) {
    Poll out;
    if (g_waiting) {
        const bool cleaning = recorded() && ld32(g_arena + Phase) == kDraining;
        switch (g_gate.step(cleaning, recorded())) {
        case demo_start_gate::Step::Wait: out.state = Poll::State::Running; return out;
        case demo_start_gate::Step::GiveUp:
            out.why = cleaning ? "the previous demo was not cleared in time" : "another demo is running";
            LOG("[demo] waiting demo not started: %s", out.why.c_str());
            g_waiting.reset();
            out.state = Poll::State::Failed;
            return out;
        case demo_start_gate::Step::Start: {
            Waiting w = std::move(*g_waiting);
            g_waiting.reset();
            LOG("[demo] previous demo cleared after %u ticks: the waiting demo starts", g_gate.ticks);
            std::string why;
            if (!start(c, w.demo, w.camera_stopped, std::move(w.characters), why)) { out.state = Poll::State::Failed; out.why = why; return out; }
            out.state = Poll::State::Running;
            return out;
        }
        }
    }
    if (!recorded() || ld32(g_arena + Phase) == kDraining) return out;
    const uint32_t ticks = ld32(g_arena + Ticks) + 1;
    st32(g_arena + Ticks, ticks);
    if (ld32(g_arena + Phase) == 0) {
        bool ready = false;
        std::string why;
        if (ticks > 300) why = "archives did not load in 10 seconds";
        else if (load_archives(c, ready, why) && ready && spawn_missing(c, why)) { st32(g_arena + Phase, kSpawning); st32(g_arena + Ticks, 0); }
        if (!why.empty()) { release(c, why.c_str()); out.state = Poll::State::Failed; out.why = why; return out; }
        out.state = Poll::State::Running;
        return out;
    }
    if (ld32(g_arena + Phase) == kSpawning) {
        std::string why;
        if (ticks > 300) why = "the demo's actors were not ready in 10 seconds (" + missing_cast(c) + ")";
        else if (cast_ready(c) && !begin(c, why) && why.empty()) why = "demo could not start";
        if (!why.empty()) { release(c, why.c_str()); out.state = Poll::State::Failed; out.why = why; return out; }
        out.state = Poll::State::Running;
        return out;
    }
    const uint32_t mode = ld32(kDemoMode), file = ld32(kDemoFile), state = ld32(image_at() + demo_event_image::kEventStateOffset);
    const bool ours = file == g_arena + Stb;
    if (ld32(g_arena + Phase) == 1) {
        if (ours && mode == 1) { st32(g_arena + Phase, 2); LOG("[demo] playing (event state %u)", state); carry_drop_archives(c); }
        else if (ticks > 90) {  // the PACKAGE never started the demo (refused data): never leave the event hanging
            release(c, "demo did not start");
            out.state = Poll::State::Failed; out.why = "the game did not start the demo data";
            return out;
        }
        out.state = Poll::State::Running;
        return out;
    }
    // suspended at a message point: the next message in frame order
    const uint32_t control = ld32(kDemoControl), index = ld32(g_arena + MessageIndex);
    if (ticks % 30 == 0 && std::getenv("WWHD_DEMO_TRACE"))
        LOG("[demo] trace tick %u mode %u frame %u ours %d state %u control %08X +38 %08X +50 %08X msgstatus %u msgctl %08X", ticks, mode, ld32(GD(0x101D6008)), int(ours), state, control,
            control ? ld32(control + 0x38) : 0, control ? ld32(control + 0x50) : 0, call(c, GC(0x025F795C), {ld32(GD(0x101F4B5C))}), ld32(GD(0x104756C8)));
    // Message points: only messages suspend the demo, so a suspension is the next message's point.
    // The demo message window has the message then but waits for the talk camera, which a demo has
    // none of (retail demo events pause the camera with their own CAMERA staff); the game's demo
    // message flag opens it, as the game's own demo actors do. The window turns the flag off when the
    // player closes the message, and the game resumes the demo; the next message's text is armed then.
    const bool suspended = ours && mode == 1 && control && int32_t(ld32(control + 0x38)) > 0;
    const bool waiting = index < ld32(g_arena + MessageCount) && index < g_messages.size();
    if (suspended && waiting && ld32(g_arena + MessageShown) != index + 1) {
        if (!ld8(kDemoMessageFlag)) call(c, kDemoMessageOn, {});
        st32(g_arena + DemoFlagSet, 1);
        st32(g_arena + MessageShown, index + 1);
        LOG("[demo] message %u shown", index);
    } else if (!suspended && waiting && ld32(g_arena + MessageShown) == index + 1) {
        story_mail::unsay();
        st32(g_arena + MessageIndex, index + 1);
        arm(index + 1);
        LOG("[demo] message %u closed", index);
    }
    if (ours && mode == 1) start_clips(c);  // (the demo manager's update starts them first: manager_update)
    if (!ours && mode == 0) {
        // the game's PACKAGE cut removed the demo when its data ended (its event stays running in the
        // compulsory event the scene owns): the step is done
        LOG("[demo] finished by the game at tick %u (event state %u)", ticks, state);
        release(c, "finished");
        out.state = Poll::State::Done;
        return out;
    }
    out.state = Poll::State::Running;
    return out;
}

namespace {
// The mod-placed characters' clips listed up to the demo's frame, each once, from its start
void start_clips(Cpu* c) {
    const uint32_t frame = demo_frame();
    for (size_t i = 0; i < g_character_refs.size() && i < g_clip_cursor.size(); ++i) {
        const auto& clips = g_character_refs[i].clips;
        while (g_clip_cursor[i] < clips.size() && clips[g_clip_cursor[i]].frame <= frame) {
            mod_actor::Identity id;
            const auto& clip = clips[g_clip_cursor[i]++];
            if (mod_actor::identify(c, character(uint32_t(i)), id)) {
                const bool ok = mod_actor::scene_animation(c, id, ld32(g_arena + Lease), clip.clip, float(clip.blend >= 0 ? clip.blend : demo_scene::kDefaultBlend), clip.loop, true);  // from its start, as listed
                LOG("[demo] %s plays its clip %s at demo frame %u%s", g_character_refs[i].character.c_str(), clip.clip.c_str(), frame, ok ? "" : " (refused)");
            }
        }
    }
}
}  // namespace

namespace {
// A model actor's clip that doesn't loop ends on its last pose. The demo slot (dDemo_actor_c) has its clip id at
// +0x2C, the demo's frame of it at +0x30 and the clip's frame count at +0x38. Two players take it:
//  - the game's demo model actor daDemo00 loads the slot's clip into its own morf (+0x3F0; the id it wants at
//    +0x3BC, the one loaded at +0x3D8) in the clip's own play mode, a loop for the game's clips, and plays it on by
//    itself: a held clip gets the once mode (the morf's J3DFrameCtrl attribute +0xA6: 0), so it stops on its last
//    frame;
//  - an actor whose code takes its slot through dDemo_setDemoData (+0x5C: the clip its morf plays) shows the slot's
//    frame - 1 and plays a step in the clip's mode: its frame is kept inside the clip (demo_scene::HoldState).
// Run after the demo manager's update wrote this tick's values, before the actors take them.
// (g_fopAcTg_Queue, daDemo00's execute, its sub_method and slot id: kActorQueueHead, kDemo00Execute, kSubMethod, kDemoSlotId above)
constexpr uint32_t kDemo00Morf = 0x3F0, kDemo00Wanted = 0x3BC, kDemo00Loaded = 0x3D8, kMorfAttribute = 0xA6;
uint32_t demo00_of(uint32_t index) {
    uint32_t n = ld32(kActorQueueHead);
    for (int k = 0; n && k < 2048; k++, n = ld32(n + 8)) {
        if (n < 0x10000000 || n >= 0x50000000) break;
        const uint32_t a = ld32(n + 0xC);
        if (a < 0x10000000 || a >= 0x50000000 || ld8(a + kDemoSlotId) != index) continue;
        const uint32_t sub = ld32(a + kSubMethod);
        if (sub >= 0x10000000 && sub < 0x50000000 && ld32(sub + 8) == kDemo00Execute) return a;
        static const bool trace = std::getenv("WWHD_DEMO_HOLD_TRACE") != nullptr;
        if (trace) LOG("[demo-hold] slot %u: actor %08X profile %X execute %08X is not daDemo00's", index, a, ld16(a + 8), sub >= 0x10000000 && sub < 0x50000000 ? ld32(sub + 8) : 0);
    }
    return 0;
}
void clips_through_hold(Cpu* c, uint32_t control) {
    demo_scene::HoldMemory m;
    m.ld32 = [](uint32_t a) { return ld32(a); };
    m.ld8 = [](uint32_t a) { return ld8(a); };
    m.st32 = [](uint32_t a, uint32_t v) { st32(a, v); };
    m.output = [c](uint32_t output, uint32_t adaptor, float value) {
        const uint32_t fn = ld32(ld32(output) + 0xC);
        if (!fn || fn >= 0x10000000u) return;
        Cpu saved = *c;
        c->f[1].ps0 = c->f[1].ps1 = value;
        g_call(c, fn, {output, adaptor});
        *c = saved;
    };
    m.update = [c](uint32_t adaptor, uint32_t object) {
        const uint32_t fn = ld32(ld32(adaptor + 8) + 0x2C);  // the adaptor's do_update
        if (fn && fn < 0x10000000u) call(c, fn, {adaptor, object, 0});
    };
    if (!g_through_hold.empty()) {
        // an STB object's id: its name's bytes and their count at its start (stb::TObject id)
        m.moves = [](uint32_t object) {
            const std::string name = demo_scene::stb_object_name([](uint32_t a) { return ld32(a); }, [](uint32_t a) { return ld8(a); }, object);
            if (name.empty()) return false;
            const bool moves = std::find(g_through_hold.begin(), g_through_hold.end(), name) != g_through_hold.end();
            static std::set<uint32_t> noted;
            if (noted.size() > 64) noted.clear();
            if (moves && noted.insert(object).second) LOG("[demo] message hold: %s moves on along its tracks", name.c_str());
            return moves;
        };
        m.update_function = [c](uint32_t value, double seconds) {
            Cpu k = *c;
            k.f[1].ps0 = k.f[1].ps1 = seconds;
            g_call(&k, kUpdateFunction, {value});
        };
        m.function_update = kUpdateFunction;
    }
    static uint32_t logged = 0;
    const unsigned aged = demo_scene::clips_through_hold(m, control, kUpdateTime);
    if (aged && logged != control)
        logged = control, LOG("[demo] message hold: the tracks wait, %u actors' clips play on%s", aged, g_through_hold.empty() ? "" : " (and the tracks of those that move through it)");
}
void hold_clips(Cpu* c) {
    const uint32_t pool = ld32(kDemoPool);
    if (!pool || g_clip_spans.empty()) return;
    const uint32_t frame = demo_frame();
    static const bool trace = std::getenv("WWHD_DEMO_HOLD_TRACE") != nullptr;
    // dDemo_object_c: its actor count in its first byte, the actors at words 1..count (dDemo_object_c::getActor)
    for (uint32_t index = 1, count = std::min<uint32_t>(ld8(pool), 32); index <= count; ++index) {
        const uint32_t slot = call(c, kDemoActor, {pool, index});
        if (slot < 0x10000000u || slot >= 0x50000000u) continue;
        const uint32_t id = ld32(slot + 0x2C);
        // a clip switch: its blend goes into the slot's transition (+0x34, flag 0x80) right before the actor takes the
        // new clip (daDemo00's setAnm, dDemo_setDemoData's getPrm_Morf read it there). The transition the STB carries
        // (code 60) reached the slot as 0, so every switch cut without a morph
        if (id & 0x10000u) {
            const uint32_t taking = demo00_of(index);
            const uint32_t has = taking ? ld32(taking + kDemo00Loaded) : ld32(slot + 0x5C);
            if (has != id)
                if (const int32_t blend = demo_scene::switch_blend(g_clip_spans, frame, id); blend >= 0) {
                    st32(slot + 0x34, f32_as_u32(float(blend)));
                    st16(slot + 4, uint16_t(ld16(slot + 4) | 0x80));
                    if (trace) LOG("[demo-hold] f%u slot %u: clip %X takes a %d-frame blend", frame, index, id, blend);
                }
        }
        // a model's first clip before its frame: standing in its first pose (the clip player still, at frame 0);
        // at its frame it plays from its start
        auto& pre = g_prerolls[index];
        if (id & 0x10000u) {
            const bool now = demo_scene::prerolled(g_clip_spans, frame, id);
            if (now || pre.id == id) {
                const uint32_t actor = demo00_of(index), morf = actor ? ld32(actor + kDemo00Morf) : 0;
                if (morf >= 0x10000000u && morf < 0x50000000u && ld32(actor + kDemo00Loaded) == id) {
                    if (now) {
                        if (pre.id != id) pre = {id, ld32(morf + 0x98)};
                        st32(morf + 0x98, f32_as_u32(0.f));
                        st32(morf + 0x9C, f32_as_u32(0.f));
                    } else {
                        st32(morf + 0x98, pre.rate);
                        st32(morf + 0x9C, f32_as_u32(0.f));
                        if (trace) LOG("[demo-hold] f%u slot %u: clip %X starts at its frame", frame, index, id);
                        pre = {};
                    }
                }
                if (now) continue;
            }
        }
        if (!(id & 0x10000u) || !demo_scene::held(g_clip_spans, frame, id)) { g_clip_holds[index].clear(); continue; }
        if (id == ld32(slot + 0x5C)) {
            const float shown = u32_as_f32(ld32(slot + 0x30)), held = g_clip_holds[index].step(id, shown, u32_as_f32(ld32(slot + 0x38)));
            if (held != shown) st32(slot + 0x30, f32_as_u32(held));
            continue;
        }
        const uint32_t actor = demo00_of(index), morf = actor ? ld32(actor + kDemo00Morf) : 0;
        if (morf < 0x10000000u || morf >= 0x50000000u || ld32(actor + kDemo00Loaded) != id || ld32(actor + kDemo00Wanted) != id) continue;
        if (trace && ld8(morf + kMorfAttribute)) LOG("[demo-hold] f%u slot %u: daDemo00 %08X clip %X once (was mode %u, frame %.1f of %d)", frame, index, actor, id, ld8(morf + kMorfAttribute), u32_as_f32(ld32(morf + 0x9C)), int(int16_t(ld16(morf + 0xA2))));
        st8(morf + kMorfAttribute, 0);
    }
}
// The floor under a character that keeps to it ("ground": a villager's walk over a slope or stairs): the game's own
// ground check (dBgS::GroundCross with a dBgS_ObjGndChk, what its actors' collision does each frame), from a little
// above the track's height; a floor too far below it (a pit, the sea) leaves the track's height.
const uint32_t kGndChkCtor = GC(0x0237AABC), kGroundCross = GC(0x02008974);
constexpr float kFloorAbove = 100.f, kFloorBelow = 300.f;  // the probe's start over the track (a step, not a wall top); the deepest floor taken
bool floor_under(Cpu* c, float x, float y, float z, float& floor) {
    const uint32_t play = call(c, kPlay, {});
    if (!play || !g_arena) return false;
    const uint32_t g_floor_chk = g_arena + FloorCheck + 0x20;
    if (ld32(g_arena + FloorCheck) != 0x474E4431u) {  // 'GND1': built once (the arena outlives demos)
        std::memset(mem::ptr(g_floor_chk), 0, 0x80);
        call(c, kGndChkCtor, {g_floor_chk});
        st32(g_arena + FloorCheck, 0x474E4431u);
    }
    st32(g_floor_chk + 0x24, f32_as_u32(x));
    st32(g_floor_chk + 0x28, f32_as_u32(y + kFloorAbove));
    st32(g_floor_chk + 0x2C, f32_as_u32(z));
    st32(g_floor_chk + 8, 0xFFFFFFFFu);
    Cpu k = *c;
    g_call(&k, kGroundCross, {play + 0x12A0, g_floor_chk});
    const double h = k.f[1].ps0;
    if (!std::isfinite(h) || h < double(y) - kFloorBelow || h > double(y) + kFloorAbove) return false;
    floor = float(h);
    return true;
}
// A demo slot's values (dDemo_actor_c: flags +4, translation +8, scale +0x14, rotation s16 +0x20) go to an
// actor whose code doesn't read its slot: mod actors through their scene lease, resident villagers with
// their own matrix update, any other actor (enemies, objects) by its position, angles and scale.
void apply_characters(Cpu* c) {
    const uint32_t pool = ld32(kDemoPool);
    if (!pool) return;
    for (uint32_t i = 0; i < ld32(g_arena + CharacterCount) && i < 16; ++i) {
        const uint32_t actor = character(i);
        if (!actor) continue;
        const uint32_t slot = ld8(actor + 0x2DC);
        const uint32_t demo = slot ? call(c, kDemoActor, {pool, slot}) : 0;
        if (!demo) continue;
        const uint16_t flags = ld16(demo + 4);
        if (!(flags & 0x0E)) continue;
        const uint32_t position = (flags & 2) ? demo + 8 : actor + 0x314;
        const int16_t rx = int16_t(ld16((flags & 8) ? demo + 0x20 : actor + 0x328)), ry = int16_t(ld16((flags & 8) ? demo + 0x22 : actor + 0x32A)), rz = int16_t(ld16((flags & 8) ? demo + 0x24 : actor + 0x32C));
        const bool ground = (flags & 2) && i < g_character_refs.size() && g_character_refs[i].ground;
        mod_actor::Identity id;
        if (mod_actor::identify(c, actor, id)) {
            story_notebook::WorldPoint p{u32_as_f32(ld32(position)), u32_as_f32(ld32(position + 4)), u32_as_f32(ld32(position + 8))};
            if (float h = 0; ground && floor_under(c, p.x, p.y, p.z, h)) p.y = h;
            mod_actor::scene_pose(c, id, ld32(g_arena + Lease), p, {rx * 180.f / 32768.f, ry * 180.f / 32768.f, rz * 180.f / 32768.f});
            continue;
        }
        if (flags & 2) for (uint32_t off : {0x314u, 0x300u}) for (unsigned k = 0; k < 12; k += 4) st32(actor + off + k, ld32(demo + 8 + k));
        if (float h = 0; ground && floor_under(c, u32_as_f32(ld32(demo + 8)), u32_as_f32(ld32(demo + 12)), u32_as_f32(ld32(demo + 16)), h))
        {
            for (uint32_t off : {0x318u, 0x304u}) st32(actor + off, f32_as_u32(h));  // on the floor (current and old y)
            if (std::getenv("WWHD_DEMO_TRACE") && ld32(kDemoFrame) % 30 == 0)
                LOG("[demo-ground] f%u %s: track y %.1f, floor %.1f at %.0f %.0f", ld32(kDemoFrame), g_character_refs[i].character.c_str(), u32_as_f32(ld32(demo + 12)), h, u32_as_f32(ld32(demo + 8)), u32_as_f32(ld32(demo + 16)));
        }
        if (flags & 8) for (uint32_t off : {0x320u, 0x328u}) { st16(actor + off, uint16_t(rx)); st16(actor + off + 2, uint16_t(ry)); st16(actor + off + 4, uint16_t(rz)); }
        if (flags & 4) for (unsigned k = 0; k < 12; k += 4) st32(actor + 0x330 + k, ld32(demo + 0x14 + k));
        if (ld16(actor + 8) == 0x175) {
            // a villager walks while its track moves it and waits when it stands, with its own clips
            const uint32_t state = g_arena + CharacterState + i * 16;
            const float x = u32_as_f32(ld32(actor + 0x314)), z = u32_as_f32(ld32(actor + 0x31C));
            const float dx = x - u32_as_f32(ld32(state)), dz = z - u32_as_f32(ld32(state + 4));
            const uint32_t previous = ld32(state + 8), now = previous >> 16;
            const bool moving = now != 0 && dx * dx + dz * dz > 0.25f;  // more than half a unit a frame
            const uint32_t settled = moving ? 0 : std::min<uint32_t>((previous & 0xFFFF) + 1, 0xFFFF);
            uint32_t target = now;
            if (!now) target = 2;
            else if (moving && now != 1) target = 1;
            else if (!moving && now != 2 && settled >= 4) target = 2;
            if (target != now) call(c, kResidentAnm, {actor, target == 1 ? kResidentWalk : kResidentWait, 1});
            st32(state, f32_as_u32(x)); st32(state + 4, f32_as_u32(z));
            st32(state + 8, target << 16 | settled);
            call(c, kResidentPlayTex, {actor}); call(c, kResidentPlayAnm, {actor});
            call(c, kResidentMtx, {actor});  // daNpcPeople_c::setMtx
        }
        if (std::getenv("WWHD_DEMO_TRACE") && ld32(kDemoFrame) % 30 == 0)
            LOG("[demo] character %u profile %04X at %.0f,%.0f,%.0f angle %d (frame %u)", i, ld16(actor + 8), u32_as_f32(ld32(actor + 0x314)), u32_as_f32(ld32(actor + 0x318)),
                u32_as_f32(ld32(actor + 0x31C)), int(int16_t(ld16(actor + 0x32A))), ld32(kDemoFrame));
    }
}
}  // namespace

namespace {
// dDemo_manager_c::create for a mod demo starts from a fresh control's transform state. create applies
// frame 0 (TControl::forward(0)) before it sets the demo's origin (control +0x74/+0x75 and the origin
// transform); with the flags still on from the previous demo, actors without a position track got
// (0,0,0) instead of the origin, and Link, who takes his slot's place in his demo clips, stood at the
// world origin and fell out of his room (the scene was interrupted). The game's own values come back
// once the demo is cleared (tick()).
// Link with a position track starts the demo at its first key. Of his demo modes, only the placing
// ones the game's own cutscenes start with (and his clips) move him onto his track: in wait, walk and
// the others he stayed where he stood, so a demo whose keys are away from him (made with the editor's
// fly camera somewhere else) played without him in the picture, or with him walking there from afar.
// daPy_lk_c::setPlayerPosAndAngle(cXyz*, s16), the virtual those placing modes call, places him.
void place_link(Cpu* c) {
    const uint32_t play = call(c, kPlay, {}), link = play ? ld32(play + kPlayer) : 0;
    if (!link) return;
    const demo_scene::Vec origin{u32_as_f32(ld32(g_arena + Origin)), u32_as_f32(ld32(g_arena + Origin + 4)), u32_as_f32(ld32(g_arena + Origin + 8))};
    const auto start = demo_scene::link_start(g_demo, origin, u32_as_f32(ld32(g_arena + Origin + 12)));
    if (!start) return;
    const uint32_t vtable = ld32(link + kActorVtable), place = vtable ? ld32(vtable + kSetPlayerPosAndAngle) : 0;
    if (!place) return;
    const float dx = u32_as_f32(ld32(link + 0x314)) - start->position.x, dy = u32_as_f32(ld32(link + 0x318)) - start->position.y, dz = u32_as_f32(ld32(link + 0x31C)) - start->position.z;
    const uint32_t at = g_arena + Scratch + 0x50;
    st32(at, f32_as_u32(start->position.x)); st32(at + 4, f32_as_u32(start->position.y)); st32(at + 8, f32_as_u32(start->position.z));
    const int16_t heading = start->heading ? int16_t(int32_t(*start->heading * 32768.f / 180.f)) : int16_t(ld16(link + 0x32A));
    call(c, place, {link, at, uint32_t(int32_t(heading))});
    LOG("[demo] Link starts at his first position key %.0f,%.0f,%.0f (he stood %.0f units from it)", start->position.x, start->position.y, start->position.z,
        std::sqrt(dx * dx + dy * dy + dz * dz));
}
void manager_create(Cpu* c) {
    if (recorded() && c->r[3] == g_arena + Stb) {
        const uint32_t control = ld32(kDemoControl);
        if (control) {
            if (!(ld32(g_arena + TransformSaved) >> 16)) st32(g_arena + TransformSaved, 0x10000u | uint32_t(ld8(control + 0x74)) << 8 | ld8(control + 0x75));
            st8(control + 0x74, 0); st8(control + 0x75, 0);
        }
    }
    g_original(c, kManagerCreate);
    if (!recorded() || ld32(kDemoFile) != g_arena + Stb) return;
    // create applied frame 0 to the slots (TControl::forward(0)) with the transform flags off (above): in the demo's own
    // frame, without its origin (measured: a key at 150,0,0 reads 150,0,0 there, the first update's 299000,538,-201500 is
    // the origin and that). The game's own demo update runs before the event step that created the demo, so the first
    // update comes a frame later, after this frame is drawn: the participants are placed in the world here (the origin
    // and its angle, as the update does) and frame 0 is applied now (start_clips, the characters, carried and created
    // actors), so the demo's first drawn frame is its start (a mount with its riders, in its place and pose).
    const Cpu saved = *c;
    const uint32_t pool = ld32(kDemoPool), play = call(c, kPlay, {});
    const bool has_origin = g_demo.origin_link || g_demo.origin;
    const demo_scene::Vec origin{u32_as_f32(ld32(g_arena + Origin)), u32_as_f32(ld32(g_arena + Origin + 4)), u32_as_f32(ld32(g_arena + Origin + 8))};
    const float angle = has_origin ? u32_as_f32(ld32(g_arena + Origin + 12)) : 0.f;
    unsigned placed = 0, characters = 0;
    for (const auto& d : g_demo.actors) {
        uint32_t actor = 0;
        if (d.kind == demo_scene::Actor::Kind::Link) actor = play ? ld32(play + kPlayer) : 0;
        else if (d.kind == demo_scene::Actor::Kind::Character) actor = character(characters++);
        else if (d.kind == demo_scene::Actor::Kind::Game) actor = find_actor(c, d.actor);
        const uint32_t id = actor && actor != ~0u ? ld8(actor + 0x2DC) : 0;
        const uint32_t slot = pool && id && id <= 32 ? call(c, kDemoActor, {pool, id}) : 0;
        if (!slot || !(ld16(slot + 4) & 0x0E)) continue;
        if (has_origin) {  // the update's own placement: the origin and its angle (flags: 2 translation, 8 rotation)
            const uint16_t flags = ld16(slot + 4);
            if (flags & 2) {
                const demo_scene::Vec w = demo_scene::to_world(origin, angle, {u32_as_f32(ld32(slot + 8)), u32_as_f32(ld32(slot + 12)), u32_as_f32(ld32(slot + 16))});
                st32(slot + 8, f32_as_u32(w.x)); st32(slot + 12, f32_as_u32(w.y)); st32(slot + 16, f32_as_u32(w.z));
            }
            if (flags & 8) st16(slot + 0x22, uint16_t(demo_scene::yaw_to_world(int16_t(ld16(slot + 0x22)), angle)));
        }
        ++placed;
    }
    if (placed) LOG("[demo] created: frame 0 applied before its first drawn frame (%u actor slots placed in the world)", placed);
    g_first_applied = true;
    start_clips(c);
    parts_update(c);
    if (ld32(g_arena + CharacterCount)) apply_characters(c);
    if (ld32(g_arena + SpawnCount)) apply_spawned(c);
    hold_clips(c);
    apply_residents(c);
    place_link(c);
    // the residents it hides and the HUD, not shown on its first frame either
    hide_actors(c);
    if (play && ld8(play + kHudShown)) call(c, kHideHud, {}), g_hud_hidden = true;
    LOG("[demo] created: its hidden actors and the HUD hidden before its first drawn frame");
    *c = saved;
}
// Phases 3 and 5: carried actors and the demo's time/weather changes, each demo frame
void parts_update(Cpu* c) {
    if (g_demo.attach.empty() && g_demo.time.empty() && g_demo.weather.empty()) return;
    const uint32_t frame = demo_frame();
    story_demo_parts::light::update(c, parts(LightRecord), g_demo, frame, ld32(g_arena + ManagerAt));
    if (g_demo.attach.empty()) return;
    const uint32_t play = call(c, kPlay, {});
    story_demo_parts::attach::update(c, parts(AttachRecord), g_demo, frame, [&](const std::string& id) -> uint32_t {
        uint32_t characters = 0;
        for (const auto& d : g_demo.actors) {
            const bool is_character = d.kind == demo_scene::Actor::Kind::Character;
            if (d.id == id) {
                if (d.kind == demo_scene::Actor::Kind::Link) return play ? ld32(play + kPlayer) : 0;
                if (is_character) return character(characters);
                if (d.kind == demo_scene::Actor::Kind::Game) return find_actor(c, d.actor);
                return 0;
            }
            characters += is_character ? 1 : 0;
        }
        return 0;
    });
}
// Game actors the port created for the demo follow their tracks also where their own code doesn't read
// a demo slot (a pig, an enemy, an object): their slot's values go to their position, angles and scale,
// as for the mod-placed actors. Without that a created pig stood where its own code put it (at
// Windfall, on a point of the room's pig path), not in the picture. Actors whose code reads its slot
// set the same values themselves; the room's own actors are left to their code.
void apply_spawned(Cpu* c) {
    const uint32_t pool = ld32(kDemoPool);
    if (!pool) return;
    const uint32_t count = std::min<uint32_t>(ld32(g_arena + SpawnCount), 8);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t out = g_arena + Scratch + 0x74;
        st32(out, 0);
        call(c, kSearchById, {ld32(g_arena + Spawned + i * 16), out});
        const uint32_t actor = ld32(out), slot = actor ? ld8(actor + 0x2DC) : 0;
        const uint32_t demo = slot && slot <= 32 ? call(c, kDemoActor, {pool, slot}) : 0;
        if (!demo) continue;
        const uint16_t flags = ld16(demo + 4);
        if (flags & 2) for (uint32_t off : {0x314u, 0x300u}) for (unsigned k = 0; k < 12; k += 4) st32(actor + off + k, ld32(demo + 8 + k));
        if (flags & 8) for (uint32_t off : {0x320u, 0x328u}) for (unsigned k = 0; k < 6; k += 2) st16(actor + off + k, ld16(demo + 0x20 + k));
        if (flags & 4) for (unsigned k = 0; k < 12; k += 4) st32(actor + 0x330 + k, ld32(demo + 0x14 + k));
        if (std::getenv("WWHD_DEMO_TRACE") && ld32(kDemoFrame) % 30 == 0)
            LOG("[demo] %s (created for the demo) at %.0f,%.0f,%.0f (frame %u)", cstr(g_arena + Spawned + i * 16 + 4, 12).c_str(), u32_as_f32(ld32(actor + 0x314)),
                u32_as_f32(ld32(actor + 0x318)), u32_as_f32(ld32(actor + 0x31C)), ld32(kDemoFrame));
    }
}
// The stage's own characters a demo takes over ("resident": Ho Ho, a Rito, a villager). The game's demos drive their
// characters through the character's own code: in its demo mode it calls dDemo_setDemoData(this, flags, its morf, its
// archive, ...), which takes its slot's place and angles and plays the slot's clip on the character's own animation
// player (mDoExt_McaMorf), a clip of the demo's archive (id 0x10000|n) or its own. Characters whose code has no demo
// mode (Ho Ho's daNpcAh_c) never call it, so the port calls it on their behalf each demo update, before they execute:
// the same model, no second one, nothing hidden. Their own execute goes on (their head, collision, matrix). When the
// demo ends their player gets back the animation it had (their routine's), blended from the demo's last pose.
const uint32_t kSetDemoData = GC(0x02527028), kMorfSetAnm = GC(0x025E4A98), kMorfVtable = GD(0x10058CC0);
constexpr uint32_t kMorfAnm = 0x94, kMorfRate = 0x98, kMorfMode = 0xA6;  // mpAnm; mFrameCtrl rate, attribute
constexpr float kResidentBlendBack = 8.f;  // frames from the demo's last pose into its own animation again
struct Resident { std::string id, name; uint32_t actor = 0, process = 0, morf = 0, anm = 0, mode = 0; float rate = 1; bool applied = false; uint32_t methods = 0;
    bool written = false; int last_angle = 0; float last[3] = {0, 0, 0};  // the trace: what the demo wrote last step
};
std::vector<Resident> g_residents;
// the character's own animation player: the first mDoExt_McaMorf its actor points at
uint32_t morf_of(uint32_t actor) {
    for (uint32_t off = 0x300; off < 0x1400; off += 4) {
        const uint32_t p = ld32(actor + off);
        if (p >= 0x10000000u && p < 0x50000000u && !(p & 3) && ld32(p) == kMorfVtable) return p;
    }
    return 0;
}
// a held resident's model where the demo put him: his model's base matrix (J3DModel +0xC8, what his setMtx sets) from
// his place and turn (Z, X, Y order as the game's actors), scaled by his scale
// a resident's own blink step (its playTexPatternAnm) by its profile: Ho Ho's daNpcAh_c (0 none known: no blink while held)
uint32_t resident_blink(uint32_t profile) {
    switch (profile) {
    case 0x017D: return GC(0x021E6510);  // daNpcAh_c::playTexPatternAnm
    default: return 0;
    }
}
void resident_matrix(const Resident& r) {
    const uint32_t model = ld32(r.morf + 0x90);
    if (model < 0x10000000u || model >= 0x50000000u) return;
    const float px = u32_as_f32(ld32(r.actor + 0x314)), py = u32_as_f32(ld32(r.actor + 0x318)), pz = u32_as_f32(ld32(r.actor + 0x31C));
    const float k = 3.14159265f / 32768.f;
    const float ax = int16_t(ld16(r.actor + 0x328)) * k, ay = int16_t(ld16(r.actor + 0x32A)) * k, az = int16_t(ld16(r.actor + 0x32C)) * k;
    const float cx = std::cos(ax), sx = std::sin(ax), cy = std::cos(ay), sy = std::sin(ay), cz = std::cos(az), sz = std::sin(az);
    // R = Ry * Rx * Rz (mDoMtx ZXYrotM)
    const float m[3][3] = {{cy * cz + sy * sx * sz, -cy * sz + sy * sx * cz, sy * cx},
                           {cx * sz, cx * cz, -sx},
                           {-sy * cz + cy * sx * sz, sy * sz + cy * sx * cz, cy * cx}};
    const float s[3] = {u32_as_f32(ld32(r.actor + 0x330)), u32_as_f32(ld32(r.actor + 0x334)), u32_as_f32(ld32(r.actor + 0x338))};
    const float t[3] = {px, py, pz};
    for (unsigned i = 0; i < 3; ++i) {
        for (unsigned j = 0; j < 3; ++j) st32(model + 0xC8 + (i * 4 + j) * 4, f32_as_u32(m[i][j]));
        st32(model + 0xC8 + (i * 4 + 3) * 4, f32_as_u32(t[i]));
    }
    for (unsigned i = 0; i < 3; ++i) st32(model + 0x18 + i * 4, f32_as_u32(std::isfinite(s[i]) && s[i] > 0 ? s[i] : 1.f));  // its base scale
}
void apply_residents(Cpu* c) {
    mod_searchlight::g_demo_keeps_lights = g_demo.searchlights;  // the mods' searchlights stay lit in it (runs each applied update)
    const uint32_t pool = ld32(kDemoPool);
    if (!pool) return;
    for (const auto& d : g_demo.actors) {
        if (d.kind != demo_scene::Actor::Kind::Game || !d.resident) continue;
        auto it = std::find_if(g_residents.begin(), g_residents.end(), [&](const Resident& r) { return r.id == d.id; });
        if (it == g_residents.end()) {
            const uint32_t actor = find_actor(c, d.actor);
            Resident r{d.id, d.actor};
            if (actor && actor != ~0u) r = {d.id, d.actor, actor, ld32(actor + 4), morf_of(actor)};
            if (r.morf) r.anm = ld32(r.morf + kMorfAnm), r.mode = ld8(r.morf + kMorfMode), r.rate = u32_as_f32(ld32(r.morf + kMorfRate));
            if (!r.actor) LOG("[demo] resident %s (%s): the room has no such character", d.id.c_str(), d.actor.c_str());
            else if (!r.morf) LOG("[demo] resident %s (%s): no animation player (mDoExt_McaMorf) found: its tracks move it, its clips don't play", d.id.c_str(), d.actor.c_str());
            else LOG("[demo] resident %s: the room's %s (profile %04X) taken over, its own animation player %08X (clip %08X)", d.id.c_str(), d.actor.c_str(), ld16(r.actor + 8), r.morf, r.anm);
            // under the demo only the demo drives him, as a game character's own demo mode does: his own execute (his
            // turn and head toward Link, his move and ground check, his idle clips) is held, through his process
            // methods with a do-nothing execute, until the release gives them back. Without that his turn code moved
            // him up to 11 degrees a step and the demo set him back the next: he juddered between the two.
            const size_t slot = g_residents.size();
            static const bool free_run = std::getenv("WWHD_DEMO_RESIDENT_OWN") != nullptr;  // (to compare: his own execute runs)
            if (r.actor && r.morf && slot < 4 && !free_run) {
                const uint32_t methods = ld32(r.actor + kSubMethod), held = g_arena + ResidentMethods + uint32_t(slot) * 0x20;
                for (uint32_t k = 0; k < 0x20; k += 4) st32(held + k, ld32(methods + k));
                st32(held + 8, kDemo00IsDelete);
                st32(r.actor + kSubMethod, held);
                r.methods = methods;
                LOG("[demo] resident %s: his own execute held while the demo drives him%s", d.id.c_str(), resident_blink(ld16(r.actor + 8)) ? " (his blink goes on)" : " (no blink known for it: its eyes stay)");
            }
            g_residents.push_back(r);
            it = g_residents.end() - 1;
        }
        if (!alive(it->actor, it->process)) continue;
        const uint32_t slot = ld8(it->actor + kDemoSlotId);
        if (!slot || slot > 32 || !call(c, kDemoActor, {pool, slot})) continue;
        // as its own demo mode would: place, angles, the slot's clip and frame (0x6A: translation, rotation, clip, frame)
        const uint32_t demo = call(c, kDemoActor, {pool, slot});
        if (!it->applied) {
            it->applied = true;
            LOG("[demo] resident %s at %.0f,%.0f,%.0f angle %d: its slot %u flags %04X", it->id.c_str(), u32_as_f32(ld32(it->actor + 0x314)), u32_as_f32(ld32(it->actor + 0x318)),
                u32_as_f32(ld32(it->actor + 0x31C)), int(int16_t(ld16(it->actor + 0x32A))), slot, ld16(demo + 4));
        }
        // only what the demo gives it: the slot's translation and rotation flags are on even without a track (its
        // translation then 0,0,0), so its place and angles are taken only from a position or rotation track
        const uint32_t mask = 0x60u | (d.position.keys.empty() ? 0u : 0x2u) | (d.rotation.keys.empty() ? 0u : 0x8u);
        // what stands there before the demo writes this step: the demo's last values, unless his own code changed them since
        const int before_angle = int16_t(ld16(it->actor + 0x32A));
        const float before[3] = {u32_as_f32(ld32(it->actor + 0x314)), u32_as_f32(ld32(it->actor + 0x318)), u32_as_f32(ld32(it->actor + 0x31C))};
        call(c, kSetDemoData, {it->actor, mask, it->morf, kDemoArcName, 0, 0, 0, 0});
        if (it->methods) {
            resident_matrix(*it);  // his own setMtx doesn't run while his execute is held
            // his blink goes on, as the game's characters blink in their demo modes (their texture pattern step runs
            // beside the demo's data; only their turn, look and move give way to it)
            if (const uint32_t blink = resident_blink(ld16(it->actor + 8))) call(c, blink, {it->actor});
        }
        // the per-frame trace (WWHD_DEMO_RESIDENT_TRACE=1): each step what the demo writes (angle y, place) and what his own
        // code had written over the demo's last values ("own": none while his execute is held)
        static const bool trace_each = std::getenv("WWHD_DEMO_RESIDENT_TRACE") != nullptr;
        if (trace_each) {
            const int angle = int16_t(ld16(it->actor + 0x32A));
            const float now[3] = {u32_as_f32(ld32(it->actor + 0x314)), u32_as_f32(ld32(it->actor + 0x318)), u32_as_f32(ld32(it->actor + 0x31C))};
            const bool own = it->written && (before_angle != it->last_angle || std::fabs(before[0] - it->last[0]) > 0.01f || std::fabs(before[1] - it->last[1]) > 0.01f || std::fabs(before[2] - it->last[2]) > 0.01f);
            LOG("[demo-resident] %s f%u demo angle %d at %.1f,%.1f,%.1f clip frame %.1f | own %s angle %d at %.1f,%.1f,%.1f%s", it->id.c_str(), demo_frame(), angle, now[0], now[1], now[2],
                it->morf ? u32_as_f32(ld32(it->morf + 0x9C)) : 0.f, own ? "CHANGED" : "none", before_angle, before[0], before[1], before[2],
                ld16(it->actor + 8) == 0x017D ? (" | blink " + std::to_string(ld8(it->actor + 0x8B9))).c_str() : "");  // daNpcAh_c::mBtpFrame
            it->written = true, it->last_angle = angle;
            for (unsigned k = 0; k < 3; ++k) it->last[k] = now[k];
        }
        // a clip played once stops on its last frame under his own player too (its once mode, as hold_clips gives the
        // demo's model actors): his execute plays a step more, which wrapped it back to its start
        if (it->morf) {
            const uint32_t id = ld32(demo + 0x2C);
            if ((id & 0x10000u) && demo_scene::held(g_clip_spans, demo_frame(), id)) st8(it->morf + kMorfMode, 0);
        }
        if (std::getenv("WWHD_DEMO_TRACE") && ld32(kDemoFrame) % 30 == 0)
            LOG("[demo] resident %s at %.0f,%.0f,%.0f clip %08X frame %.1f (frame %u)", it->id.c_str(), u32_as_f32(ld32(it->actor + 0x314)), u32_as_f32(ld32(it->actor + 0x318)),
                u32_as_f32(ld32(it->actor + 0x31C)), it->morf ? ld32(it->morf + kMorfAnm) : 0, it->morf ? u32_as_f32(ld32(it->morf + 0x9C)) : 0.f, ld32(kDemoFrame));
    }
}
// the demo ends: each resident's player gets its own animation back, blended from where the demo left it
void release_residents(Cpu* c) {
    for (const auto& r : g_residents) {
        if (!alive(r.actor, r.process) || !r.morf) continue;
        if (r.methods && ld32(r.actor + kSubMethod) >= g_arena + ResidentMethods && ld32(r.actor + kSubMethod) < g_arena + ResidentMethods + 0x80)
            st32(r.actor + kSubMethod, r.methods);  // his own execute again
        const uint32_t last = ld32(r.morf + kMorfAnm);
        if (last != r.anm && r.anm) {
            Cpu k = *c;
            k.f[1].ps0 = k.f[1].ps1 = kResidentBlendBack;
            k.f[2].ps0 = k.f[2].ps1 = r.rate;
            k.f[3].ps0 = k.f[3].ps1 = 0.0;
            k.f[4].ps0 = k.f[4].ps1 = -1.0;
            g_call(&k, kMorfSetAnm, {r.morf, r.anm, r.mode, 0});
        }
        LOG("[demo] resident %s back to its own routine at %.0f,%.0f,%.0f angle %d: its own clip %08X again (the demo's was %08X), blended from the demo's last pose",
            r.id.c_str(), u32_as_f32(ld32(r.actor + 0x314)), u32_as_f32(ld32(r.actor + 0x318)), u32_as_f32(ld32(r.actor + 0x31C)), int(int16_t(ld16(r.actor + 0x32A))),
            ld32(r.morf + kMorfAnm), last);
    }
    g_residents.clear();
}
// Skip: every participant takes the pose of its tracks' last keys (relative to the demo's origin).
void end_poses(Cpu* c) {
    const float ox = u32_as_f32(ld32(g_arena + Origin)), oy = u32_as_f32(ld32(g_arena + Origin + 4)), oz = u32_as_f32(ld32(g_arena + Origin + 8));
    const float angle = u32_as_f32(ld32(g_arena + Origin + 12)), a = angle * 3.14159265f / 180.f, cs = std::cos(a), sn = std::sin(a);
    const uint32_t play = call(c, kPlay, {});
    uint32_t character_index = 0;
    for (const auto& d : g_demo.actors) {
        const bool is_character = d.kind == demo_scene::Actor::Kind::Character;
        const uint32_t index = is_character ? character_index++ : 0;
        if (d.kind == demo_scene::Actor::Kind::Model || (d.position.keys.empty() && d.rotation.keys.empty())) continue;
        uint32_t actor = 0;
        if (d.kind == demo_scene::Actor::Kind::Link) actor = play ? ld32(play + kPlayer) : 0;
        else if (is_character) actor = character(index);
        else {
            bool spawned = false;
            for (uint32_t k = 0; k < ld32(g_arena + SpawnCount) && k < 8; ++k) spawned |= cstr(g_arena + Spawned + k * 16 + 4, 12) == d.actor;
            if (!spawned) actor = find_actor(c, d.actor);
        }
        if (!actor) continue;
        story_notebook::WorldPoint p{u32_as_f32(ld32(actor + 0x314)), u32_as_f32(ld32(actor + 0x318)), u32_as_f32(ld32(actor + 0x31C))};
        if (!d.position.keys.empty()) {
            const auto& v = d.position.keys.back().value;
            p = {ox + v.x * cs + v.z * sn, oy + v.y, oz - v.x * sn + v.z * cs};
        }
        story_notebook::WorldPoint r{int16_t(ld16(actor + 0x328)) * 180.f / 32768.f, int16_t(ld16(actor + 0x32A)) * 180.f / 32768.f, int16_t(ld16(actor + 0x32C)) * 180.f / 32768.f};
        if (!d.rotation.keys.empty()) { const auto& v = d.rotation.keys.back().value; r = {v.x, std::remainder(v.y + angle, 360.f), v.z}; }
        mod_actor::Identity id;
        if (is_character && mod_actor::identify(c, actor, id)) {
            const bool ok = mod_actor::scene_pose(c, id, ld32(g_arena + Lease), p, r);
            LOG("[demo] skip: %s (mod actor) takes its end pose %.0f,%.0f,%.0f angle %.0f%s", d.id.c_str(), p.x, p.y, p.z, r.y, ok ? "" : " (refused)");
            continue;
        }
        for (uint32_t off : {0x314u, 0x300u}) { st32(actor + off, f32_as_u32(p.x)); st32(actor + off + 4, f32_as_u32(p.y)); st32(actor + off + 8, f32_as_u32(p.z)); }
        const uint16_t rx = uint16_t(int32_t(r.x * 32768.f / 180.f)), ry = uint16_t(int32_t(r.y * 32768.f / 180.f)), rz = uint16_t(int32_t(r.z * 32768.f / 180.f));
        for (uint32_t off : {0x320u, 0x328u}) { st16(actor + off, rx); st16(actor + off + 2, ry); st16(actor + off + 4, rz); }
        if (ld16(actor + 8) == 0x175) call(c, kResidentMtx, {actor});
        LOG("[demo] skip: %s takes its end pose %.0f,%.0f,%.0f", d.id.c_str(), p.x, p.y, p.z);
    }
}

// The demo message window with a message open (any state but its idle Wait).
uint32_t open_window(Cpu* c) {
    const uint32_t window = ld32(g_arena + WindowAt);
    if (!window || !ld32(g_arena + MessageShown)) return 0;
    return call(c, kCurrentState, {window + 0x18}) != kDemoWindowIdle ? window : 0;
}
// The game removes the demo; a skipped demo's actors then take their end poses, and the game actors
// created for it go.
void remove_demo(Cpu* c, bool skipped) {
    if (ld32(kDemoFile) == g_arena + Stb && ld32(kDemoMode)) call(c, kDemoRemove, {});
    if (skipped && !g_demo.actors.empty()) end_poses(c);
    remove_spawned(c);
}
}  // namespace

void forget_last_shot() { g_shot.valid = false; }

bool hold_last_shot(uint32_t camera) {
    // the camera's own centre and eye (+0x10, +0x1C: where it steers from) and the picture's look-at in its process
    // (centre 0xE8, eye 0xDC; the body sits 0x248 into the process), which this frame is drawn from
    const uint32_t centre[2] = {camera + 0x10, camera + 0xE8 - 0x248}, eye[2] = {camera + 0x1C, camera + 0xDC - 0x248};
    if (recorded() && ld32(g_arena + Phase) != kDraining && ld32(kDemoFile) == g_arena + Stb && ld32(kDemoMode) == 1) {
        g_shot.valid = false;  // a demo plays: its own camera
        note_drawn(camera, g_demo_drawn); g_demo_view = true;
        return false;
    }
    if (g_shot.valid && camera == g_shot.camera) {  // released after its end: until a camera of its own comes
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i < 3; ++i) st32(centre[k] + uint32_t(i) * 4, f32_as_u32(g_shot.centre[i])), st32(eye[k] + uint32_t(i) * 4, f32_as_u32(g_shot.eye[i]));
        if (g_shot.view) put_drawn(camera, g_shot.drawn);
        else put_first_shot(camera);
        return true;
    }
    if (!recorded() || ld32(g_arena + Phase) != 2 || !ld32(g_arena + CameraStarted) || g_demo.eye.keys.empty() || g_demo.target.keys.empty()) return false;
    const float ox = u32_as_f32(ld32(g_arena + Origin)), oy = u32_as_f32(ld32(g_arena + Origin + 4)), oz = u32_as_f32(ld32(g_arena + Origin + 8));
    const float a = u32_as_f32(ld32(g_arena + Origin + 12)) * 3.14159265f / 180.f, cs = std::cos(a), sn = std::sin(a);
    for (int k = 0; k < 2; ++k) {
        const uint32_t to[2] = {centre[k], eye[k]};
        int i = 0;
        for (const auto* t : {&g_demo.target, &g_demo.eye}) {
            const auto& v = t->keys.back().value;
            const uint32_t at = to[i++];
            st32(at, f32_as_u32(ox + v.x * cs + v.z * sn)); st32(at + 4, f32_as_u32(oy + v.y)); st32(at + 8, f32_as_u32(oz - v.x * sn + v.z * cs));
        }
    }
    if (g_demo_view) {  // the picture last drawn rather than the last keys (a demo the game ended before them)
        put_drawn(camera, g_demo_drawn);
        std::memcpy(mem::ptr(centre[1]), g_demo_drawn.body, 12); std::memcpy(mem::ptr(eye[1]), g_demo_drawn.body + 12, 12);
    }
    return true;
}

// A room actor hidden when its demo ends stays hidden until the scene's next demo plays (which then decides) or the
// scenes end (scene_ended: finished, skipped, interrupted, a new event, a loaded state), so it doesn't show for the
// steps between two demos of a scene that both hide it (or that a model stands in for it). Kept with its process id:
// an actor gone meanwhile (a stage change) is left alone.
struct Hidden { uint32_t actor = 0, process = 0; };
std::vector<Hidden> g_hidden_now, g_hidden_after;
namespace { void give_pt1_back(Cpu* c); }
void release(Cpu* c, const char* reason) {
    give_pt1_back(c);  // a look_at's Pt1 back to the event
    if (!g_point_looking.empty()) { LOG("[demo] Link looks where he will again (the demo ended)"); g_point_looking.clear(); }
    if (g_waiting) { g_waiting.reset(); g_gate.reset(); LOG("[demo] the waiting demo is dropped (%s)", reason); }
    if (!recorded() || ld32(g_arena + Phase) == kDraining) return;
    g_shot.valid = false;  // held again below only after a demo that played to its end
    g_models_wait.pending = false;
    const bool finished = std::strcmp(reason, "finished") == 0;
    if (finished) {
        g_carry_from = g_demo.actors;  // its cast may go on in the scene's next demo (carry_adopt)
        for (uint32_t i = 0; i < ld32(g_arena + SpawnCount) && i < 8; ++i)
            g_carry_spawns.push_back({cstr(g_arena + Spawned + i * 16 + 4, 12), ld32(g_arena + Spawned + i * 16)});
        st32(g_arena + SpawnCount, 0);
    } else carry_drop(c);
    g_hidden_after = std::move(g_hidden_now);  // hidden until the scene's next demo or its end (keep_hidden)
    g_hidden_now.clear();
    const bool ours = ld32(kDemoFile) == g_arena + Stb && ld32(g_arena + StbBytes);
    const bool skipped = std::strcmp(reason, "skipped") == 0 && ld32(g_arena + Phase) >= 2;
    // A message still open (skip or abort at a message point): the window closes through its own Close
    // state (out animation, its cleanup, which also gives the demo's suspend count back) and the demo is
    // removed once the window is idle again (tick()), the order the game itself closes a demo message in.
    st32(g_arena + WindowClosing, 0);
    if (const uint32_t window = ours && ld32(kDemoMode) ? open_window(c) : 0) {
        call(c, kStateChange, {window + 0x18, kDemoWindowClose});
        st32(g_arena + WindowClosing, skipped ? 2 : 1);
        LOG("[demo] open demo message: the window closes before the demo is removed");
    } else remove_demo(c, skipped);
    if (ld32(g_arena + Phase) >= 1) {
        restore_manager(c);
        std::memcpy(mem::ptr(kDemoArcName), mem::ptr(g_arena + SavedArc), 12);
    }
    story_demo_parts::attach::release(c, parts(AttachRecord));
    story_demo_parts::light::release(c, parts(LightRecord));
    // CameraStarted holds the camera the demo started. Only that one is stopped again: a stage change (door, death,
    // a stage set by mod code) or a loaded state cut the demo off, and the camera then is gone (dCam_getBody gives
    // 0x248 without one) or is the next stage's or the loaded state's, which goes on.
    if (const uint32_t started = ld32(g_arena + CameraStarted)) {
        const uint32_t camera = call(c, kCamera, {});
        if (mem::in_mem2(camera) && camera == started) {
            // the picture last drawn: its look-at in the camera's process (centre 0xE8, eye 0xDC; the body sits 0x248 into
            // the process), read before the stop changes it
            float drawn_centre[3], drawn_eye[3];
            bool drawn_ok = true;
            for (int i = 0; i < 3; ++i) {
                drawn_centre[i] = u32_as_f32(ld32(camera + 0xE8 - 0x248 + uint32_t(i) * 4));
                drawn_eye[i] = u32_as_f32(ld32(camera + 0xDC - 0x248 + uint32_t(i) * 4));
                drawn_ok = drawn_ok && std::isfinite(drawn_centre[i]) && std::isfinite(drawn_eye[i]);
            }
            drawn_ok = drawn_ok && (drawn_centre[0] != drawn_eye[0] || drawn_centre[1] != drawn_eye[1] || drawn_centre[2] != drawn_eye[2]);
            call(c, kStopCamera, {camera});
            // A demo that played to its end leaves the scene's held camera on its last framing (not the
            // view from before the demo), so a following step (another demo, which waits for this one's
            // cleanup, a say or camera step) continues from it.
            if (std::strcmp(reason, "finished") == 0 && !g_demo.eye.keys.empty()) {
                const float ox = u32_as_f32(ld32(g_arena + Origin)), oy = u32_as_f32(ld32(g_arena + Origin + 4)), oz = u32_as_f32(ld32(g_arena + Origin + 8));
                const float a = u32_as_f32(ld32(g_arena + Origin + 12)) * 3.14159265f / 180.f, cs = std::cos(a), sn = std::sin(a);
                const uint32_t at = g_arena + PartsScratch + 0x20;  // target, eye
                unsigned k = 0;
                for (const auto* t : {&g_demo.target, &g_demo.eye}) {
                    const auto& v = t->keys.back().value;
                    st32(at + k, f32_as_u32(ox + v.x * cs + v.z * sn)); st32(at + k + 4, f32_as_u32(oy + v.y)); st32(at + k + 8, f32_as_u32(oz - v.x * sn + v.z * cs));
                    k += 12;
                }
                // the shot held is the one last drawn (the camera's own view): the demo's last keys need not be where its
                // picture ended (a demo the game finished before its last key, a curve's end), and a held shot that differs
                // from the last picture shows as a stray shot until the next demo's first frame
                if (drawn_ok)
                    for (int i = 0; i < 3; ++i) st32(at + uint32_t(i) * 4, f32_as_u32(drawn_centre[i])), st32(at + 12 + uint32_t(i) * 4, f32_as_u32(drawn_eye[i]));
                call(c, kSetCamera, {camera, at, at + 12});
                g_shot.valid = true; g_shot.camera = camera; g_shot.view = g_demo_view; g_shot.drawn = g_demo_drawn; g_demo_view = false;
                for (int i = 0; i < 3; ++i) g_shot.centre[i] = u32_as_f32(ld32(at + uint32_t(i) * 4)), g_shot.eye[i] = u32_as_f32(ld32(at + 12 + uint32_t(i) * 4));
            }
        }
    }
    if (ld32(g_arena + MessageCount)) story_mail::unsay();
    for (uint32_t i = 0; i < ld32(g_arena + CharacterCount) && i < 16; ++i) {
        mod_actor::Identity id;
        const uint32_t actor = character(i);
        if (mod_actor::identify(c, actor, id)) {
            if (finished && i < g_character_refs.size()) g_carry_characters.push_back({g_character_refs[i].character, actor, ld32(actor + 4), ld32(g_arena + Lease)});  // stays as it is
            else mod_actor::end_scene(c, id, ld32(g_arena + Lease));
        }
        else if (actor && ld16(actor + 8) == 0x175 && i < 12 && ld32(g_arena + CharacterState + i * 16 + 8)) {
            const uint32_t own = ld32(g_arena + CharacterState + i * 16 + 12);
            call(c, kResidentAnm, {actor, own ? own : kResidentWait, 1});
        }
    }
    release_residents(c);
    mod_searchlight::g_demo_keeps_lights = false;
    st32(g_arena + CharacterCount, 0);
    g_character_refs.clear();
    g_clip_spans.clear();
    if (ld32(g_arena + DemoFlagSet) && ld8(kDemoMessageFlag)) { call(c, kDemoMessageOff, {}); LOG("[demo] demo message flag off (was on at release; now %u)", ld8(kDemoMessageFlag)); }
    st32(g_arena + DemoFlagSet, 0);
    if (g_hud_hidden) call(c, kShowHud, {}), g_hud_hidden = false;
    LOG("[demo] released (%s)%s", reason, ours ? (ld32(g_arena + WindowClosing) ? ": demo data removed after the message window" : ": demo data removed") : "");
    // the demo's model actors delete themselves on their next execute; the archives they draw from
    // are given back a few frames later (tick())
    st32(g_arena + Phase, kDraining);
    st32(g_arena + Ticks, 0);
    st32(g_arena + StbBytes, 0);
    g_messages.clear();
    g_texts.clear();
}

// The room's actors a demo hides (demo_scene.h shown): the game's no-draw status bit (fopAcStts_NODRAW_e, actor status
// +0x2E0), which fopAc_Draw takes back after each draw, set again every step before the draw; nothing else of the
// actor changes, and it is drawn again as soon as the demo shows it or ends (skip, a loaded state)
// (g_hidden_now, g_hidden_after: see release and keep_hidden)
void hide_actors(Cpu* c) {
    const uint32_t frame = playing_frame();
    if (frame == kNoFrame) return;
    // not before the demo's models are in: the resident a model stands in for stays until it is drawn (an earlier
    // demo's hidden ones stay hidden meanwhile: keep_hidden)
    if (!g_models_wait.hides(!g_models_wait.pending || models_ready(c))) return;
    g_hidden_after.clear();  // a demo plays: it decides
    g_hidden_now.clear();
    for (const auto& a : g_demo.actors) {
        if (a.kind != demo_scene::Actor::Kind::Game || demo_scene::shown(a, frame)) continue;
        if (const uint32_t actor = find_actor(c, a.actor); actor && actor != ~0u) {
            st32(actor + kActorStatus, ld32(actor + kActorStatus) | kNoDraw);
            g_hidden_now.push_back({actor, ld32(actor + 4)});
        }
    }
}
void keep_hidden() {
    if (playing_frame() != kNoFrame) return;
    for (const auto& h : g_hidden_after)
        if (ld32(h.actor + 4) == h.process) st32(h.actor + kActorStatus, ld32(h.actor + kActorStatus) | kNoDraw);
}
void scene_ended() {
    if (!g_carry_models.empty() || !g_carry_spawns.empty() || !g_carry_characters.empty() || g_carry_archives) g_carry_drop = true;
    g_carry_from.clear();
    if (!g_hidden_after.empty()) LOG("[demo] the scene ended: %zu hidden actor(s) shown again", g_hidden_after.size());
    g_hidden_after.clear();
    g_hidden_now.clear();
}
// WWHD_DEMO_DRAW_TRACE=1: one line a step while a demo record is there (playing, or being cleared after it), the
// demo's frame ("-" when it isn't playing) and the ids of its actors that are drawn: a game actor that is there and
// not hidden (fopAcStts_NODRAW_e), a mod-placed character the same, a model actor whose demo slot has its model
// (the n-th slot with a model for the n-th model actor). A stand-in that vanishes at a seam shows as an id missing.
void draw_trace(Cpu* c) {
    static const bool on = std::getenv("WWHD_DEMO_DRAW_TRACE") != nullptr;
    if (!on) return;
    auto shown = [](uint32_t actor) { return actor && actor != ~0u && !(ld32(actor + kActorStatus) & kNoDraw); };
    if (!recorded() || ld32(g_arena + Phase) == kDraining) {  // between two demos: what is carried over
        if (g_carry_models.empty() && g_carry_characters.empty() && g_carry_spawns.empty()) return;
        std::string ids;
        for (const auto& m : g_carry_models) if (alive(m.actor, m.process) && shown(m.actor)) ids += " " + m.id;
        for (const auto& ch : g_carry_characters) if (alive(ch.actor, ch.process) && shown(ch.actor)) ids += " " + ch.character;
        for (const auto& sp : g_carry_spawns) {
            st32(g_arena + Scratch + 0x70, 0);
            call(c, kSearchById, {sp.pid, g_arena + Scratch + 0x70});
            if (shown(ld32(g_arena + Scratch + 0x70))) ids += " " + sp.name;
        }
        LOG("[demo] drawn f-:%s (between demos)", ids.c_str());
        return;
    }
    const uint32_t frame = playing_frame(), pool = ld32(kDemoPool);
    std::vector<uint32_t> model_slots;
    if (pool)
        for (uint32_t index = 1, count = std::min<uint32_t>(ld8(pool), 32); index <= count; ++index) {
            const uint32_t slot = call(c, kDemoActor, {pool, index});
            if (slot >= 0x10000000u && slot < 0x50000000u && (ld32(slot + 0x28) & 0x10000u)) model_slots.push_back(slot);
        }
    std::string ids;
    size_t models = 0;
    uint32_t characters = 0;
    for (const auto& a : g_demo.actors) {
        bool drawn = false;
        if (a.kind == demo_scene::Actor::Kind::Model) { drawn = models < model_slots.size() && ld32(model_slots[models] + 0x48); ++models; }
        else if (a.kind == demo_scene::Actor::Kind::Character) drawn = shown(character(characters++));
        else if (a.kind == demo_scene::Actor::Kind::Game) drawn = shown(find_actor(c, a.actor));
        else continue;  // Link
        if (drawn) ids += " " + a.id;
    }
    // carried actors not taken over yet, and taken-over models before their new slot has the model, are drawn too
    auto add = [&](const std::string& id) { if ((" " + ids + " ").find(" " + id + " ") == std::string::npos) ids += " " + id; };
    for (const auto& m : g_carry_models) if (alive(m.actor, m.process) && shown(m.actor)) add(m.id);
    for (const auto& m : g_taken_models) if (alive(m.actor, m.process) && shown(m.actor)) add(m.id);
    for (const auto& ch : g_carry_characters) if (alive(ch.actor, ch.process) && shown(ch.actor)) add(ch.character);
    if (frame == kNoFrame) LOG("[demo] drawn f-:%s", ids.c_str());
    else LOG("[demo] drawn f%u:%s", frame, ids.c_str());
}
// The demo's doors (demo_scene.h DoorMove): door10 (vtable 1000DE80 at +0xB4) moved as its own openProc / closeProc
// move it: mOpenHeight (+0x4F0) chased to 300 at a speed (+0x370) chased to 30 by 4 (down: to 0, 60 by 6), its
// calcMtx (02125FA4) placing the shutter, its collision (mpBgW +0x4E8) out of the play's BgS while it is up, and its
// sounds. Its action, flags, lock and event state stay as they are (the scene's event holds it); at the demo's end
// it is back as it was (height, matrix, collision).
const uint32_t kDoorVtable = GD(0x1000DE80), kBgRelease = GC(0x020087EC), kBgRegist = GC(0x024EEA6C), kSeStart = GC(0x025E1A40);
constexpr uint32_t kDoorBgW = 0x4E8, kPlayBgS = 0x12A0;
// The door's and its bars' models are lifted by their base matrix's height (J3DModel +0xC8, its y at +0xE4) from the
// matrix the game gave them (its own calcMtx places a knob door's panel by the door's home angle, which isn't always
// the angle the game drew it at: so the matrices are kept as they were and only raised), and given back at the end.
constexpr uint32_t kBaseMtx = 0xC8, kDoorModel = 0x4E4;
struct DoorState { uint32_t actor = 0, process = 0; float start = 0; bool released = false, moving = false, open = false;
                   std::array<uint32_t, 12> door{}, bars{}; bool has_bars = false; float height = 0, speed = 0; };  // the lift and its speed: ours (the door's own fields untouched)
// its stop bars (dDoor_stop_c at +0x4C4: model, mOffsY +4 (0: down, barring the door), present +8): up with the shutter,
// their calcMtx (0252BA9C); back down at the end when they were down (the lock is the door's own state, untouched)
constexpr uint32_t kDoorStop = 0x4C4;
void save_mtx(uint32_t model, std::array<uint32_t, 12>& out) { for (uint32_t i = 0; i < 12; ++i) out[i] = ld32(model + kBaseMtx + i * 4); }
void place_mtx(uint32_t model, const std::array<uint32_t, 12>& saved, float lift) {
    for (uint32_t i = 0; i < 12; ++i) st32(model + kBaseMtx + i * 4, saved[i]);
    st32(model + kBaseMtx + 7 * 4, f32_as_u32(u32_as_f32(saved[7]) + lift));
}
std::vector<DoorState> g_door_states;
size_t g_door_next = 0;
uint32_t door_actor(Cpu* c, const demo_scene::DoorMove& m) {
    std::memset(mem::ptr(g_arena + Scratch), 0, 16);
    std::memcpy(mem::ptr(g_arena + Scratch), m.actor.c_str(), std::min<size_t>(m.actor.size(), 15));
    const uint32_t actor = call(c, kSearchFromName, {g_arena + Scratch, m.params ? 0xFFFFFFFFu : 0u, m.params.value_or(0)});
    return actor && ld32(actor + 0xB4) == kDoorVtable ? actor : 0;
}
void door_sound(Cpu* c, uint32_t actor, uint32_t id) { call(c, kSeStart, {id, actor + 0x37C, 0, 0}); }
void move_doors(Cpu* c) {
    const uint32_t frame = playing_frame();
    if (frame == kNoFrame) return;
    for (; g_door_next < g_demo.doors.size() && frame >= g_demo.doors[g_door_next].frame; ++g_door_next) {
        const auto& m = g_demo.doors[g_door_next];
        const uint32_t actor = door_actor(c, m);
        if (!actor) { LOG("[demo] door %s: no door10 of that name%s in the room", m.actor.c_str(), m.params ? " and params" : ""); continue; }
        auto found = std::find_if(g_door_states.begin(), g_door_states.end(), [&](const DoorState& d) { return d.actor == actor; });
        if (found == g_door_states.end()) {
            DoorState d{actor, ld32(actor + 4), 0};
            if (const uint32_t model = ld32(actor + kDoorModel)) save_mtx(model, d.door);
            if (const uint32_t bars = ld32(actor + kDoorStop); bars && ld8(actor + kDoorStop + 8)) { save_mtx(bars, d.bars); d.has_bars = true; }
            g_door_states.push_back(d);
            found = g_door_states.end() - 1;
        }
        found->open = m.open; found->moving = true;
        found->speed = 0;
        const uint32_t bgs = call(c, kPlay, {}) + kPlayBgS, bgw = ld32(actor + kDoorBgW);
        if (m.open && bgw && !found->released) { call(c, kBgRelease, {bgs, bgw}); found->released = true; }
        if (!m.open && bgw && found->released) { call(c, kBgRegist, {bgs, bgw, actor}); found->released = false; }
        door_sound(c, actor, m.open ? 0x6907 : 0x6908);
        LOG("[demo] door %s %s at demo frame %u", m.actor.c_str(), m.open ? "opens" : "closes", frame);
    }
    // every step until the demo ends: the door's own execute places its panel again by its own (closed) height, so the
    // lift goes on top after it (the scene's tick comes after the execute, before the draw) also once it stands still
    for (auto& d : g_door_states) {
        if (ld32(d.actor + 4) != d.process) continue;
        if (d.moving) {
            const float target = d.open ? 300.f : 0.f, top = d.open ? 30.f : 60.f, step = d.open ? 4.f : 6.f;
            d.speed = std::min(top, d.speed + step);
            d.height = d.open ? std::min(target, d.height + d.speed) : std::max(target, d.height - d.speed);
            if (d.height == target) { d.moving = false; d.speed = 0; door_sound(c, d.actor, d.open ? 0x6909 : 0x690A); }
        }
        if (const uint32_t model = ld32(d.actor + kDoorModel)) place_mtx(model, d.door, d.height);
        if (d.has_bars) if (const uint32_t bars = ld32(d.actor + kDoorStop)) place_mtx(bars, d.bars, d.height);  // the bars with it
    }
}
void restore_doors(Cpu* c) {
    for (const auto& d : g_door_states) {
        if (ld32(d.actor + 4) != d.process || ld32(d.actor + 0xB4) != kDoorVtable) continue;  // gone (a stage change, a loaded state)
        if (const uint32_t model = ld32(d.actor + kDoorModel)) place_mtx(model, d.door, 0);
        if (d.has_bars) if (const uint32_t bars = ld32(d.actor + kDoorStop)) place_mtx(bars, d.bars, 0);
        if (d.released && ld32(d.actor + kDoorBgW)) call(c, kBgRegist, {call(c, kPlay, {}) + kPlayBgS, ld32(d.actor + kDoorBgW), d.actor});
    }
    if (!g_door_states.empty()) LOG("[demo] %zu door(s) back as they were", g_door_states.size());
    g_door_states.clear();
    g_door_next = 0;
}
void tick(Cpu* c) {
    if (g_carry_drop) carry_drop(c);
    if (recorded() && ld32(g_arena + Phase) != kDraining) { hide_actors(c); move_doors(c); }
    draw_trace(c);
    if (!g_hidden_after.empty()) keep_hidden();
    if (recorded() && ld32(g_arena + Phase) != kDraining && !g_model_data.empty()) quiet_models();  // an NPC created meanwhile sets them again
    if (!recorded() || ld32(g_arena + Phase) != kDraining) return;
    const uint32_t ticks = ld32(g_arena + Ticks) + 1;
    st32(g_arena + Ticks, ticks);
    if (const uint32_t closing = ld32(g_arena + WindowClosing)) {
        if (open_window(c) && ticks <= 120) return;  // the window's out animation and cleanup run
        if (open_window(c)) LOG("[demo] the message window did not close in time");
        remove_demo(c, closing == 2);
        st32(g_arena + WindowClosing, 0);
        st32(g_arena + Ticks, 0);
        LOG("[demo] message window closed after %u ticks: demo data removed", ticks);
        return;
    }
    // the demo's model actors delete themselves on their next execute: a demo waiting to start (a scene's next demo)
    // takes over after 2 ticks, so its first frame comes as soon after the last one as it can (the held shot, the last
    // picture, in between); without one the clean-up waits as before
    if (ticks < (g_waiting ? kDrainTicksChained : kDrainTicks)) return;
    restore_doors(c);  // the demo's doors back as they were
    if (g_carry_models.empty()) {
        restore_models();  // the demo's actors are gone
        drop_archives(c);
    } else {  // the carried models draw on from the demo's archives: kept until the next demo has them
        for (uint32_t i = 0; i < ld32(g_arena + ArchiveCount) && i < 16; ++i) {
            const uint32_t entry = g_arena + Archives + i * 24;
            if (!ld32(entry + 20)) continue;
            if (g_carry_archives < 8) {
                std::memcpy(mem::ptr(g_arena + CarryArchives + g_carry_archives++ * 24), mem::ptr(entry), 24);
                st32(entry + 20, 0);
            }
        }
        drop_archives(c);
    }
    if (const uint32_t t = ld32(g_arena + TransformSaved); (t >> 16) && !ld32(kDemoFile))
        if (const uint32_t control = ld32(kDemoControl)) { st8(control + 0x74, uint8_t(t >> 8)); st8(control + 0x75, uint8_t(t)); }
    st32(g_arena + TransformSaved, 0);
    st32(g_arena + Marker, 0);
    st32(g_arena + Phase, 0);
}
// Link's look_at (demo_scene::Actor::look_at): the game's own head code turns his head and eyes to an actor's eyePos
// (daPy_lk_c::setNeckAngle, in his wait, init-wait, walk, dash and look-wait modes) when getDemoLookActor names one:
// his demo's param0 (daPy_demo_c, Link +0x420; param0 +8) 1 is the event's Pt1 (dEvt_control_c +0xC4, play +0x51D0:
// a process id). In a demo from data (his tool demo) setDemoData sets param0 to 0 each step, so it is set again after.
namespace {
constexpr uint32_t kLinkDemoParam0 = 0x420 + 0x08, kEventPt1 = 0x51D0 + 0xC4;
bool g_pt1_saved = false;
uint32_t g_pt1 = 0;
std::string g_looking;  // the actor Link looks at now (for the log)
uint32_t g_looked_pid = 0xFFFFFFFFu;  // the process id written to Pt1
void give_pt1_back(Cpu* c) {
    if (!g_pt1_saved) return;
    if (const uint32_t play = call(c, kPlay, {})) st32(play + kEventPt1, g_pt1);
    g_pt1_saved = false;
    if (!g_looking.empty()) LOG("[demo] Link looks where he will again");
    g_looking.clear();
}
uint32_t demo_actor_address(Cpu* c, const std::string& id) {  // a Character or Game actor of the demo (0: none)
    uint32_t characters = 0;
    for (const auto& d : g_demo.actors) {
        const bool is_character = d.kind == demo_scene::Actor::Kind::Character;
        if (d.id == id) {
            if (is_character) return character(characters);
            if (d.kind == demo_scene::Actor::Kind::Game) { const uint32_t a = find_actor(c, d.actor); return a == ~0u ? 0 : a; }
            return 0;
        }
        characters += is_character ? 1 : 0;
    }
    return 0;
}
}  // namespace
uint32_t look_pt1() { return g_pt1_saved ? g_looked_pid : 0xFFFFFFFFu; }
// the point Link's head turns to through set_neck_angle: a look_at's place (in the demo's frame, as its keys), or a
// demo actor's eyes while he plays a clip of his (in his wait, walk and dash modes the game's own Pt1 way does it)
bool look_point(Cpu* c, uint32_t link, float out[3], std::string& what) {
    const uint32_t frame = playing_frame();
    if (frame == kNoFrame || !link) return false;
    const demo_scene::LookAt* l = nullptr;
    for (const auto& a : g_demo.actors)
        if (a.kind == demo_scene::Actor::Kind::Link) l = demo_scene::look_at(a, frame);
    if (!l) return false;
    if (l->position) {
        const demo_scene::Vec origin{u32_as_f32(ld32(g_arena + Origin)), u32_as_f32(ld32(g_arena + Origin + 4)), u32_as_f32(ld32(g_arena + Origin + 8))};
        const demo_scene::Vec w = (g_demo.origin_link || g_demo.origin) ? demo_scene::to_world(origin, u32_as_f32(ld32(g_arena + Origin + 12)), *l->position) : *l->position;
        out[0] = w.x, out[1] = w.y, out[2] = w.z;
        char text[64];
        std::snprintf(text, sizeof text, "the place %.0f,%.0f,%.0f", w.x, w.y, w.z);
        what = text;
        return true;
    }
    if (l->actor.empty() || ld32(link + kLinkCurProc) != kDemoToolProc) return false;
    const uint32_t actor = demo_actor_address(c, l->actor);
    if (!actor || !alive(actor, ld32(actor + 4))) return false;
    for (unsigned k = 0; k < 3; ++k) out[k] = u32_as_f32(ld32(actor + 0x37C + k * 4));  // its eyePos
    what = l->actor + " (during his clip)";
    return true;
}
// Link's own player faces in a demo (faces with "face"): the game's daPy_lk_c::changeTextureAnime(btp, btk, -1), as its
// event "face" does, with the face's pair from his face table (daPyFace: {u16 btp, u16 btk} of LkAnm); "own": his face
// back to his own (resetDemoTextureAnime). His cutscene faces (btp + btk) come with the demo's data (dProcTool).
const uint32_t kChangeTextureAnime = GC(0x02443DA0), kResetDemoTextureAnime = GC(0x023DDD48), kFaceTable = GD(0x100362A8);
const demo_scene::Face* g_face_done = nullptr;
void link_faces(Cpu* c, uint32_t link, uint32_t frame) {
    const demo_scene::Face* f = nullptr;
    if (frame != kNoFrame)
        for (const auto& a : g_demo.actors)
            if (a.kind == demo_scene::Actor::Kind::Link) f = demo_scene::face_at(a, frame);
    if (f == g_face_done) return;
    g_face_done = f;
    if (!f || !f->btp.empty()) return;
    if (f->own) {
        call(c, kResetDemoTextureAnime, {link});
        LOG("[demo] Link's face: his own again (demo frame %u)", frame);
        return;
    }
    const uint32_t entry = kFaceTable + uint32_t(f->face) * 4;
    const uint32_t btp = ld16(entry), btk = ld16(entry + 2);
    call(c, kChangeTextureAnime, {link, btp, btk, 0xFFFFFFFFu});
    LOG("[demo] Link's face: his face %d (LkAnm btp %u, btk %u) from demo frame %u", f->face, btp, btk, frame);
}
void link_demo_data(Cpu* c, uint32_t link) {
    if (!g_arena || !g_call) return;
    const uint32_t frame = playing_frame();
    if (link) link_faces(c, link, frame);
    const demo_scene::Actor* me = nullptr;
    if (frame != kNoFrame)
        for (const auto& a : g_demo.actors)
            if (a.kind == demo_scene::Actor::Kind::Link && !a.look_at.empty()) me = &a;
    const std::string target = me ? demo_scene::look_target(*me, frame) : std::string();
    const uint32_t actor = target.empty() ? 0 : demo_actor_address(c, target);
    const uint32_t play = actor ? call(c, kPlay, {}) : 0;
    if (!actor || !play || !link || !alive(actor, ld32(actor + 4))) { give_pt1_back(c); return; }
    if (!g_pt1_saved) g_pt1 = ld32(play + kEventPt1), g_pt1_saved = true;
    g_looked_pid = ld32(actor + 4);
    st32(play + kEventPt1, g_looked_pid);
    st32(link + kLinkDemoParam0, 1);
    if (g_looking != target) LOG("[demo] Link looks at %s from demo frame %u", target.c_str(), frame);
    g_looking = target;
}
bool active() { return recorded() && ld32(g_arena + Phase) != kDraining; }
// a demo message is up and the demo waits for the player's press (JStudio's control suspended at its point)
bool waiting_at_message() {
    if (!active() || ld32(kDemoFile) != g_arena + Stb || ld32(kDemoMode) != 1) return false;
    const uint32_t control = ld32(kDemoControl);
    return control && int32_t(ld32(control + 0x38)) > 0;
}
uint32_t playing_frame() { return active() && ld32(kDemoFile) == g_arena + Stb && ld32(kDemoMode) == 1 ? demo_frame() : kNoFrame; }
}  // namespace story_demo

namespace {
// registers the demo-step backend with the scene player at startup (story_scenes.h DemoBackend)
const bool g_registered = [] {
    story_scenes::DemoBackend b;
    b.arena_bytes = story_demo::kArenaBytes;
    b.configure = story_demo::configure;
    b.configured = story_demo::configured;
    b.install = story_demo::install;
    b.start = story_demo::start;
    b.poll = [](Cpu* c, std::string& why) {
        const auto p = story_demo::poll(c);
        why = p.why;
        if (p.state == story_demo::Poll::State::Running && story_demo::waiting_at_message()) return 4;
        return p.state == story_demo::Poll::State::Running ? 1 : p.state == story_demo::Poll::State::Done ? 2 : p.state == story_demo::Poll::State::Failed ? 3 : 0;
    };
    b.release = story_demo::release;
    b.tick = story_demo::tick;
    b.hold = story_demo::hold_last_shot;
    b.forget = story_demo::forget_last_shot;
    b.scene_ended = story_demo::scene_ended;
    b.frame = story_demo::playing_frame;
    b.look_pt1 = story_demo::look_pt1;
    story_scenes::register_demo_backend(b);
    return true;
}();
}  // namespace
