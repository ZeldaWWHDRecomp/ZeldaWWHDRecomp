// SPDX-License-Identifier: MPL-2.0
// HUD fades (hud_fade.h has the rules) and the game's HUD parts the port hides: the options, the
// per-step reading, and what aspect.cpp's Pane hooks ask.
//
// Panes (the game's HUD layout, found with WWHD_PLAYCTX_LOG=2 / WWHD_ASPECT_TRACE_FRAME):
//   L_HeartAll_00 the hearts, L_Rupy_00 the rupee counter, L_MagicBar_00 the magic bar; the buttons (#453):
//   CommandGuide_00's N_All_00 (the cluster: A, B, X, Y, R, ZR and their words; told apart from the other
//   N_All_00 by its child P_ZR_00, as aspect_panes.h does) and L_Shortcut_00 (the d-pad's shortcut icons
//   under the hearts). Each is faded through its own alpha (nw::lyt::Pane +0x45) for the matrix
//   calculation, which passes it on to the children that inherit alpha; fully faded it isn't drawn at all.
//   The button cluster hidden while the touch controls show the context buttons (context_touch.cpp):
//   N_X_00, N_Y_00, N_R_00 (the item buttons), P_B_00, P_ZR_00, L_CommandA_00, W_SetSeatA_00 and
//   P_SetSeatASpecial_00 (A and its seat): only in TV layouts (the GamePad's own screens keep theirs).
//
// Options (settings.ini hudFadeHearts, hudFadeRupees, hudFadeMagic, hudFadeButtons; all off by default; Minimal
// HUD is all four at once; tests: WWHD_HUD_FADE=hearts,rupees,magic,buttons or =minimal, not saved).
// The player's own HUD layout (#937; hud_layout_parts.h): the same panes moved, resized or always hidden. Settings.ini
// hudPlaceHearts, hudPlaceRupees, hudPlaceMagic, hudPlaceButtons, hudPlaceDpad = x,y,size,hide (tenths of a percent of
// the screen, percent, 0 or 1; tests: WWHD_HUD_PLACE="hearts=100,0,150,0;rupees=0,0,100,1", not saved).
// WWHD_HUD_FADE_LOG=1 logs what each wants on change. The Show HUD shortcut (input_map::kShowHud) calls
// hud_show_all(): everything back for 5 s; Android's Show HUD touch button (TouchControls) calls it too.
#include "hud_fade.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

#include "cutscene_race.h"
#include "cutscene_skip_host.h"
#include "guest_addr.h"
#include "mods.h"
#include "play_context.h"
#include "../overlay/hostui.h"
#include "../runtime.h"
#ifdef __ANDROID__
#include <jni.h>
#endif

namespace mods {
namespace {
using namespace hudfade;

constexpr const char* kKeys[kCount] = {"hudFadeHearts", "hudFadeRupees", "hudFadeMagic", "hudFadeButtons"};
constexpr const char* kNames[kCount] = {"hearts", "rupees", "magic", "buttons"};
constexpr const char* kPanes[kCount] = {"L_HeartAll_00", "L_Rupy_00", "L_MagicBar_00", "L_Shortcut_00"};
constexpr const char* kCluster[] = {"N_X_00", "N_Y_00", "N_R_00", "P_B_00", "P_ZR_00", "L_CommandA_00", "W_SetSeatA_00",
                                    "P_SetSeatASpecial_00"};
constexpr uint32_t kPaneName = 0x80;

std::atomic<int> g_on[kCount] = {-1, -1, -1, -1};
const char* test_env() { return getenv("WWHD_HUD_FADE"); }
bool option(int e) {
    int v = g_on[e].load(std::memory_order_relaxed);
    if (v >= 0) return v != 0;
    if (const char* t = test_env(); t && *t) v = strstr(t, kNames[e]) != nullptr || strstr(t, "minimal") != nullptr;
    else {
        std::string s;
        v = hostui::get(kKeys[e], s) && s == "1";
    }
    g_on[e].store(v, std::memory_order_relaxed);
    return v != 0;
}
bool any_on() { return option(kHearts) || option(kRupees) || option(kMagic) || option(kButtons); }
std::atomic<bool> g_show_all{false};  // the Show HUD shortcut was pressed (taken by the next step)
bool log_on() {
    static const bool on = getenv("WWHD_HUD_FADE_LOG") != nullptr;
    return on;
}

// the large Picto Box view (controls plan P8): the finder's black frame (PictographBox_00 N_Frame_00: P_FramerT_00,
// P_FrameL_00, P_FramerR_00, P_FrameB_00) isn't drawn while the finder is up; the game draws the scene on the whole
// screen behind it, so the picture fills it. The photo is still the finder's part (its corner marks stay).
// Option hudLargePicto (WWHD_LARGE_PICTO for tests, not saved), off by default.
std::atomic<int> g_large_picto{-1};
std::atomic<bool> g_picto_frame_hidden{false};
bool large_picto_option() {
    int v = g_large_picto.load(std::memory_order_relaxed);
    if (v >= 0) return v != 0;
    if (const char* e = getenv("WWHD_LARGE_PICTO"); e && *e) v = atoi(e) != 0;
    else {
        std::string s;
        v = hostui::get("hudLargePicto", s) && s == "1";
    }
    g_large_picto.store(v, std::memory_order_relaxed);
    return v != 0;
}

// the player's own HUD layout, by hudparts::Part
constexpr const char* kPlaceKeys[hudparts::kPartCount] = {"hudPlaceHearts", "hudPlaceRupees", "hudPlaceMagic", "hudPlaceButtons", "hudPlaceDpad"};
constexpr const char* kPlaceNames[hudparts::kPartCount] = {"hearts=", "rupees=", "magic=", "buttons=", "dpad="};
constexpr const char* kPlacePanes[hudparts::kPartCount] = {"L_HeartAll_00", "L_Rupy_00", "L_MagicBar_00", nullptr, "L_Shortcut_00"};
struct Places {
    std::atomic<uint64_t> place[hudparts::kPartCount];
    // stays on once a part was changed: panes drawn at the changed place then still get their own back
    std::atomic<bool> used{false};
    Places() {
        const char* t = test();
        for (int e = 0; e < hudparts::kPartCount; e++) {
            std::string s;
            if (t) {
                if (const char* at = strstr(t, kPlaceNames[e])) at += strlen(kPlaceNames[e]), s.assign(at, strcspn(at, ";"));
            } else if (!hostui::get(kPlaceKeys[e], s)) s.clear();
            const auto p = hudparts::parse(s);
            place[e].store(hudparts::pack(p), std::memory_order_relaxed);
            if (hudparts::changed(p)) used.store(true, std::memory_order_relaxed);
        }
    }
    static const char* test() { const char* t = getenv("WWHD_HUD_PLACE"); return t && *t ? t : nullptr; }
};
Places& places() {
    static Places p;
    return p;
}

std::mutex g_mu;
Rules g_rules;
std::atomic<float> g_alpha[kCount] = {1.f, 1.f, 1.f, 1.f};
std::chrono::steady_clock::time_point g_last;

// the button cluster: CommandGuide_00's N_All_00, the one with a P_ZR_00 child (its children: +0x14, a list)
bool button_cluster(uint32_t pane) {
    const uint32_t sentinel = pane + 0x14;
    uint32_t child = ld32(sentinel);
    for (unsigned guard = 0; child && child != sentinel && guard < 64; guard++, child = ld32(child))
        if (!strncmp(reinterpret_cast<const char*>(mem::ptr(child + kPaneName)), "P_ZR_00", 24)) return true;
    return false;
}

int element_of(uint32_t pane, const char* n) {
    if (n[0] == 'N') {
        // (only asked while the buttons fade: N_All_00 is a common name, and its children are walked)
        return !strncmp(n, "N_All_00", 24) && option(kButtons) && button_cluster(pane) ? kButtons : -1;
    }
    if (n[0] != 'L') return -1;
    for (int e = 0; e < kCount; e++)
        if (!strncmp(n, kPanes[e], 24)) return e;
    return -1;
}
}  // namespace

bool hud_fade_on(int e) { return e >= 0 && e < kCount && option(e); }
void set_hud_fade_on(int e, bool on) {
    if (e < 0 || e >= kCount) return;
    g_on[e].store(on, std::memory_order_relaxed);
    if (!test_env()) hostui::set(kKeys[e], on ? "1" : "0");
}

bool hud_minimal_on() {
    for (int e = 0; e < kCount; e++)
        if (!option(e)) return false;
    return true;
}
void set_hud_minimal_on(bool on) {
    for (int e = 0; e < kCount; e++) set_hud_fade_on(e, on);
}
void hud_show_all() {
    g_show_all.store(true, std::memory_order_relaxed);
    if (log_on()) LOG("[hudfade] Show HUD");
}

bool large_picto_on() { return large_picto_option(); }
void set_large_picto_on(bool on) {
    g_large_picto.store(on, std::memory_order_relaxed);
    if (!getenv("WWHD_LARGE_PICTO")) hostui::set("hudLargePicto", on ? "1" : "0");
}

void hud_fade_step(const playctx::PlayContext& c) {
    const auto now = std::chrono::steady_clock::now();
    const float seconds = g_last.time_since_epoch().count() ? std::min(0.25f, std::chrono::duration<float>(now - g_last).count()) : 0.f;
    g_last = now;
    if (large_picto_option()) {
        static const bool wanted = (play_context_want(true), true);
        (void)wanted;
    }
    g_picto_frame_hidden.store(large_picto_option() && c.has(playctx::kPictoFinder) && !c.has(playctx::kAlbum), std::memory_order_relaxed);
    if (!any_on()) {
        g_show_all.store(false, std::memory_order_relaxed);  // (nothing is faded: nothing to bring back)
        for (auto& a : g_alpha) a.store(1.f, std::memory_order_relaxed);
        return;
    }
    static const bool wanted = (play_context_want(true), true);  // (the reading starts with the next step)
    (void)wanted;
    In in;
    in.play = c.has(playctx::kInPlay) && c.has(playctx::kLink);
    in.sword = c.item_in_hand == playctx::kHandSword;
    in.locked = c.has(playctx::kLocked);
    in.shop = c.has(playctx::kShop);
    in.word[kA] = c.a_action, in.word[kB] = c.b_action, in.word[kZR] = c.zr_action;
    in.items[0] = c.x_item, in.items[1] = c.y_item, in.items[2] = c.r_item;
    in.item = playctx::item_in_hand(c) || playctx::aiming(c);
    const uint32_t info = ld32(GD(0x101F84DC));  // the save info (play_context.h Addresses::save_info_ptr)
    if (c.has(playctx::kInGame) && info >= mem::kMem2Start && info <= mem::kMem2End - 0x100) {
        const uint32_t s = info + 0x20;  // dSv_player_c: max life, life, rupees (u16); magic +0x14 (cheats.cpp)
        in.max_life = ld16(s), in.life = ld16(s + 2), in.rupees = ld16(s + 4), in.magic = ld8(s + 0x14);
        in.save = in.max_life >= 12 && in.max_life <= 80 && in.life <= in.max_life;
    }
    bool want[kCount];
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_show_all.exchange(false, std::memory_order_relaxed)) g_rules.show_all(c.step);
    g_rules.step(in, c.step, want);
    for (int e = 0; e < kCount; e++) {
        const float a = option(e) ? fade(g_alpha[e].load(std::memory_order_relaxed), want[e], seconds) : 1.f;
        if (log_on() && (a == 0.f || a == 1.f) && a != g_alpha[e].load(std::memory_order_relaxed))
            LOG("[hudfade] %s %s (step %llu)", kNames[e], a ? "shown" : "faded out", (unsigned long long)c.step);
        g_alpha[e].store(a, std::memory_order_relaxed);
    }
}

float hud_fade_alpha_of(uint32_t pane) {
    const int e = element_of(pane, reinterpret_cast<const char*>(mem::ptr(pane + kPaneName)));
    return e < 0 ? 1.f : g_alpha[e].load(std::memory_order_relaxed);
}

hudparts::Place hud_part_place(int part) {
    if (part < 0 || part >= hudparts::kPartCount) return {};
    return hudparts::unpack(places().place[part].load(std::memory_order_relaxed));
}
void set_hud_part_place(int part, const hudparts::Place& wanted) {
    if (part < 0 || part >= hudparts::kPartCount) return;
    const auto p = hudparts::limited(wanted);
    if (p == hud_part_place(part)) return;
    places().place[part].store(hudparts::pack(p), std::memory_order_relaxed);
    if (hudparts::changed(p)) places().used.store(true, std::memory_order_relaxed);
    if (!Places::test()) hostui::set(kPlaceKeys[part], hudparts::text(p));
}
bool hud_parts_used() { return places().used.load(std::memory_order_relaxed); }
int hud_part_of(uint32_t pane) {
    if (!hud_parts_used()) return -1;
    const char* n = reinterpret_cast<const char*>(mem::ptr(pane + kPaneName));
    if (n[0] == 'N') return !strncmp(n, "N_All_00", 24) && button_cluster(pane) ? hudparts::kButtons : -1;
    if (n[0] != 'L') return -1;
    for (int e = 0; e < hudparts::kPartCount; e++) {
        if (!kPlacePanes[e] || strncmp(n, kPlacePanes[e], 24)) continue;
        if (e != hudparts::kHearts) return e;
        const uint32_t parent = ld32(pane + 0x0C);
        return parent && !strncmp(reinterpret_cast<const char*>(mem::ptr(parent + kPaneName)), hudparts::kHeartsParent, 24) ? e : -1;
    }
    return -1;
}

int hud_pane_hide(uint32_t pane) {
    const char* n = reinterpret_cast<const char*>(mem::ptr(pane + kPaneName));
    if (const int e = element_of(pane, n); e >= 0) return g_alpha[e].load(std::memory_order_relaxed) <= 0.f ? 1 : 0;
    if (one_screen_hidden_pane(n)) return 1;
    // a scene racing by (cutscene_race.h) shows no text: pages nobody can read would blend into each other
    if ((n[0] == 'P' && !strncmp(n, "P_MsgWindow_00", 24)) || (n[0] == 'N' && !strncmp(n, "N_Msg_00", 24)) ||
        (n[0] == 'L' && !strncmp(n, "L_KeyIcon_00", 24))) {
        const auto skip = cutscene_skip_view();
        if (cutrace::blends(skip.since_begin, skip.since_end)) return 1;
    }
    if (n[0] == 'N' && !strncmp(n, "N_Frame_00", 24) && g_picto_frame_hidden.load(std::memory_order_relaxed)) return 1;
    if (!context_touch_hide_cluster()) return 0;
    if (n[0] != 'N' && n[0] != 'P' && n[0] != 'L' && n[0] != 'W') return 0;
    for (const char* c : kCluster)
        if (!strncmp(n, c, 24)) return one_screen_off_tv() ? 1 : 2;  // (One screen: the game's HUD is the GamePad's)
    return 0;
}
}  // namespace mods

#ifdef __ANDROID__
// the Show HUD touch button (#1129): it shows only while some part of the HUD fades
extern "C" JNIEXPORT void JNICALL Java_org_wwhdrecomp_wwhd_TouchControls_nativeShowHud(JNIEnv*, jclass) {
    mods::hud_show_all();
}
extern "C" JNIEXPORT jboolean JNICALL Java_org_wwhdrecomp_wwhd_TouchControls_nativeHudFades(JNIEnv*, jclass) {
    for (int e = 0; e < mods::hudfade::kCount; e++)
        if (mods::hud_fade_on(e)) return JNI_TRUE;
    return JNI_FALSE;
}
#endif
