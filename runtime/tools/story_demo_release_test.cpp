// SPDX-License-Identifier: MPL-2.0
// story_demo::release when a scene is cut off. Synthetic guest memory; everything story_demo.cpp calls outside
// itself is a stub here. A demo that started the camera stops it again only if that camera still runs: after a
// stage change (door, death, a stage set by mod code) dCam_getBody returns 0x248 (the camera process is gone,
// the body is at +0x248), and dCamera_c::Stop on it wrote to guest 0x24C (the crash this test is for); after a
// loaded state or once the next stage is up it returns another camera, which goes on unstopped.
// --first-frame: the demo manager's first update of a playing demo already gives the demo's values to its
// characters (manager_update), before the actors run and are drawn; before, that waited for poll() to mark the
// demo playing after the logic step, and the first played frame showed them as they stood before the demo.
#include "mods/story_demo.h"
#include "mods/story_demo_parts.h"
#include "mods/story_mail.h"
#include "mods/story_scenes.h"
#include "mods/mod_actor.h"
#include "mods/demo_event_image.h"
#include "runtime.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#include <vector>

void log_msg(const char*, ...) {}
namespace demo_scene { bool compile(const Demo&, const Resolver&, Compiled&, std::string& why, uint32_t) { why = "stub"; return false; } }
namespace demo_event_image { bool make(const Spec&, std::vector<uint8_t>&, std::string& why) { why = "stub"; return false; } }
namespace story_mail { void say(uint32_t, const std::u16string*) {} void unsay() {} bool can_say() { return false; } void say_opening(uint8_t) {} }
namespace story_scenes {
bool any_demo_step(const std::function<bool(const demo_scene::Demo&)>&) { return false; }
bool editor_previews() { return false; }
void register_demo_backend(const DemoBackend&) {}
}  // namespace story_scenes
namespace mod_actor {
bool identify(Cpu*, uint32_t, Identity&) { return false; }
bool begin_scene(Cpu*, const Identity&, uint32_t) { return false; }
bool end_scene(Cpu*, const Identity&, uint32_t) { return false; }
bool scene_animation(Cpu*, const Identity&, uint32_t, const std::string&, float, bool, bool) { return false; }
bool scene_pose(Cpu*, const Identity&, uint32_t, story_notebook::WorldPoint, story_notebook::WorldPoint) { return false; }
}  // namespace mod_actor
namespace story_demo_parts {
namespace attach {
void begin(const Context&) {}
void update(Cpu*, const Context&, const demo_scene::Demo&, uint32_t, const ActorOf&) {}
void release(Cpu*, const Context&) {}
}  // namespace attach
namespace light {
void begin(Cpu*, const Context&, const demo_scene::Demo&) {}
void update(Cpu*, const Context&, const demo_scene::Demo&, uint32_t, uint32_t) {}
void release(Cpu*, const Context&) {}
void install(const Context&, void (*)(Cpu*, uint32_t), const std::function<std::string(uint32_t)>&, const std::function<void(uint32_t, void (*)(Cpu*))>&, bool, bool) {}
bool time_ready() { return false; }
}  // namespace light
}  // namespace story_demo_parts

namespace {
constexpr uint32_t kArena = 0x20000000, kCamera = 0x20100248, kOtherCamera = 0x20200248;
constexpr uint32_t kMarker = 0x444D4F31, Phase = 0x004, CameraStarted = 0x05C;
uint32_t camera_now = kCamera;
std::vector<uint32_t> stopped, framed;
uint32_t game(Cpu*, uint32_t fn, std::initializer_list<uint32_t> args) {
    std::vector<uint32_t> a(args);
    switch (fn) {
    case 0x024F8044: return camera_now;  // dCam_getBody
    case 0x02514F2C:                     // dCamera_c::Stop: writes this+4
        assert(a.size() == 1 && a[0] >= mem::kMem2Start && a[0] < mem::kMem2End && "dCamera_c::Stop on a camera that is gone");
        stopped.push_back(a[0]);
        return 0;
    case 0x02514F50: framed.push_back(a[0]); return 1;  // dCamera_c::Set
    default: return 0;
    }
}
constexpr uint32_t kDemoFile = 0x101D6004, kDemoMode = 0x101D6010, kDemoPool = 0x101D5FFC, kDemoFrame = 0x101D6008;
constexpr uint32_t kActor = 0x20300000, kSlot = 0x20301000, kPool = 0x20301800, kProcess = 0x1234;
constexpr uint32_t CharacterCount = 0x03C, Characters = 0x400, Stb = 0xF80, kManagerUpdate = 0x025291C8;
unsigned updates = 0;
void (*update_hook)(Cpu*) = nullptr, (*create_hook)(Cpu*) = nullptr;
constexpr uint32_t kManagerCreate = 0x02528CEC;
// the game's dDemo_manager_c::update: this frame's track values in the character's demo slot
void original(Cpu* c, uint32_t fn) {
    if (fn == kManagerCreate) {  // dDemo_manager_c::create: the game plays our data from here, frame 0 in the slots
        st32(kDemoFile, kArena + Stb); st32(kDemoMode, 1);
        st16(kSlot + 4, 2 | 8);
        st32(kSlot + 8, f32_as_u32(100.f)); st32(kSlot + 12, f32_as_u32(200.f)); st32(kSlot + 16, f32_as_u32(300.f));
        st16(kSlot + 0x20, 0); st16(kSlot + 0x22, 0x4000); st16(kSlot + 0x24, 0);
        return;
    }
    if (fn != kManagerUpdate) return;
    ++updates;
    st16(kSlot + 4, 2 | 8);  // translation and rotation set
    st32(kSlot + 8, f32_as_u32(100.f)); st32(kSlot + 12, f32_as_u32(200.f)); st32(kSlot + 16, f32_as_u32(300.f));
    st16(kSlot + 0x20, 0); st16(kSlot + 0x22, 0x4000); st16(kSlot + 0x24, 0);
    c->r[3] = 1;
}
uint32_t demo_game(Cpu* c, uint32_t fn, std::initializer_list<uint32_t> args) {
    std::vector<uint32_t> a(args);
    if (fn == 0x02526E70) return a.size() == 2 && a[0] == kPool && a[1] == 1 ? kSlot : 0;  // dDemo_object_c::getActor
    return game(c, fn, args);
}
// a demo whose character stands at 5,5,5 facing 0, at its phase with the game's demo state as given
void demo_at(uint32_t phase, uint32_t file, uint32_t mode) {
    story_demo::configure(kArena, demo_game, original);
    st32(kArena, kMarker);
    st32(kArena + Phase, phase);
    st32(kArena + CharacterCount, 1);
    st32(kArena + Characters, kActor); st32(kArena + Characters + 4, kProcess);
    std::memset(mem::ptr(kActor), 0, 0x400);
    std::memset(mem::ptr(kSlot), 0, 0x80);
    st32(kActor + 4, kProcess);
    st8(kActor + 0x2DC, 1);  // its demo slot
    for (uint32_t k = 0; k < 12; k += 4) st32(kActor + 0x314 + k, f32_as_u32(5.f));
    st32(kDemoPool, kPool); st32(kDemoFile, file); st32(kDemoMode, mode); st32(kDemoFrame, 0);
    updates = 0;
}
bool at_track(uint32_t actor) {
    return u32_as_f32(ld32(actor + 0x314)) == 100.f && u32_as_f32(ld32(actor + 0x318)) == 200.f && u32_as_f32(ld32(actor + 0x31C)) == 300.f && ld16(actor + 0x32A) == 0x4000;
}
int first_frame() {
    Cpu cpu{};
    story_demo::configure(kArena, demo_game, original);
    story_demo::install([](uint32_t) { return std::string(); }, [](uint32_t fn, void (*f)(Cpu*)) {
        if (fn == kManagerUpdate) update_hook = f;
        if (fn == kManagerCreate) create_hook = f;
    });
    assert(update_hook && create_hook);
    // the demo created in the event step, after the frame's demo update (n48h: home1): the game's create puts frame 0 in
    // the slots and the character takes it there, before this frame is drawn and before any update
    demo_at(1, 0, 0);
    cpu.r[3] = kArena + Stb;
    create_hook(&cpu);
    assert(updates == 0 && at_track(kActor));
    // the first update of the playing demo (the game started our data; poll() hasn't run yet): the character is on
    // its track in this update, before it is drawn
    demo_at(1, kArena + Stb, 1);
    cpu.r[3] = 0;
    update_hook(&cpu);
    assert(updates == 1 && cpu.r[3] == 1 && at_track(kActor));
    // marked playing: every update, as before
    demo_at(2, kArena + Stb, 1);
    update_hook(&cpu);
    assert(updates == 1 && at_track(kActor));
    // not playing yet (the game hasn't started the data), or another demo's data: the character stays where it is
    demo_at(1, kArena + Stb, 0);
    update_hook(&cpu);
    assert(updates == 1 && !at_track(kActor) && u32_as_f32(ld32(kActor + 0x314)) == 5.f);
    demo_at(1, 0x30000000, 1);
    update_hook(&cpu);
    assert(updates == 1 && !at_track(kActor));
    std::puts("story_demo_release_test --first-frame: ok");
    return 0;
}
void* map(uint32_t at, uint32_t bytes) {
#ifdef _WIN32
    return VirtualAlloc(mem::ptr(at), bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    return mmap(mem::ptr(at), bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
#endif
}
// a running demo (past its archives) that started the camera it found
void running(uint32_t camera) {
    story_demo::configure(kArena, game, nullptr);
    st32(kArena, kMarker);
    st32(kArena + Phase, 3);
    st32(kArena + CameraStarted, camera);
    stopped.clear(); framed.clear();
}
}  // namespace

int main(int argc, char** argv) {
    assert(map(0x101D0000, 0x30000) == mem::ptr(0x101D0000));
    assert(map(0x10470000, 0x10000) == mem::ptr(0x10470000));  // mDemoArcName
    assert(map(kArena, 0x10000) == mem::ptr(kArena));
    assert(map(0x20100000, 0x1000) == mem::ptr(0x20100000) && map(0x20200000, 0x1000) == mem::ptr(0x20200000));
    assert(map(0x20300000, 0x2000) == mem::ptr(0x20300000));
    if (argc > 1 && std::strcmp(argv[1], "--first-frame") == 0) return first_frame();
    Cpu cpu{};

    // skipped or ended on its own: the same camera is stopped again (back to the scene's held camera)
    for (const char* reason : {"skipped", "scene ended", "finished"}) {
        running(kCamera); camera_now = kCamera;
        story_demo::release(&cpu, reason);
        assert(stopped.size() == 1 && stopped[0] == kCamera);
    }
    // cut off by a stage change (door, death, mod code setting the next stage): no camera, dCam_getBody gives 0x248
    running(kCamera); camera_now = 0x248;
    story_demo::release(&cpu, "scene ended");
    assert(stopped.empty() && framed.empty());
    // the same with no camera address at all
    running(kCamera); camera_now = 0;
    story_demo::release(&cpu, "scene ended");
    assert(stopped.empty());
    // a loaded state, or the next stage already up: a different camera runs and is left running
    running(kCamera); camera_now = kOtherCamera;
    story_demo::release(&cpu, "state load");
    assert(stopped.empty() && framed.empty());
    // a demo that never started the camera never stops one
    running(0); camera_now = kCamera;
    story_demo::release(&cpu, "skipped");
    assert(stopped.empty());
    // released once only: a second release (the record is draining) touches nothing
    running(kCamera); camera_now = kCamera;
    story_demo::release(&cpu, "skipped");
    story_demo::release(&cpu, "skipped");
    assert(stopped.size() == 1);
    std::puts("story_demo_release_test: ok");
    return 0;
}
