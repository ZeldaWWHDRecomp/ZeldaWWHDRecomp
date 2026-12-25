#include "render_objects.h"
#include "tooltip.h"
#include "controls_options.h"
#include "gfx/display_modes.h"
#include "gfx/gamepad_backdrop_options.h"
#include "gfx/auto_pip_options.h"
#include "platform/touch_options.h"
#include <mutex>
// In-game settings overlay: the Dear ImGui user interface (see overlay.h). The renderers draw the
// resulting ImDrawData (gfx/overlay_metal.mm, gfx/vulkan/overlay.cpp); the hosts feed input and apply
// changes on their main thread (hostui.h).
#include "overlay.h"
#include "imgui_internal.h"
#include "pointer.h"
#ifdef WWHD_SDL_HOST
#include "window_target.h"
#endif
#include "gfx/shader_prebuild.h"
#include "gfx/post_color.h"
#include "../audio_mix.h"
#include "../audio_out.h"
#include "guest_hud.h"
#include "setup_test.h"
#include "setup_flow.h"
#include "mods_tab.h"
#include "editor_panel.h"
#include "graphics_switch.h"
#include "restart_dialog.h"
#include "quit_dialog.h"
#include "../file_select_quit.h"
#include "gyro_popup.h"
#include "controller_setup.h"
#include "touch_question.h"
#include "controller_details.h"
#include "popup.h"
#include "widgets.h"
#include "slot_row.h"
#include "gamepad_nav.h"
#include "perf_average.h"
#include "../framegen.h"
#ifdef __ANDROID__
#include "android_telemetry.h"
#include <SDL3/SDL_system.h>
#include <jni.h>
#endif

#include <algorithm>
#include <cstdarg>
#include <functional>
#include <atomic>
#include <chrono>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <set>
#include <thread>
#include <vector>

#include "imgui.h"
#include "trace.h"
#include "hostui.h"
#include "../mods/link_poses.h"
#include "../mods/game_progress_host.h"
#include "../mods/achievements_host.h"
#include "../mods/menu_sounds_port.h"
#include "../mods/code_mods.h"
#include "../mods/save_folder.h"
#include "controls_view.h"
#include "binding_widget.h"
#include "extensions.h"
#include "release_gate.h"
#include "text_entry.h"
#include "../aspect.h"
#include "gfx/stereo.h"
#include "gfx/vulkan/leiasr.h"
#include "gfx/hdr.h"
#include "../crashrec.h"
#include "../game_languages.h"
#include "../gfx/renderer.h"
#ifdef __ANDROID__
#include "../gfx/vulkan/android_driver.h"
#endif
#ifdef WWHD_HAS_VULKAN
#include "../gfx/vulkan/settings.h"
namespace gfxvk { bool buffer_cache_enabled(); unsigned submission_pool_slots(); }  // buffer_cache.h, submission_pool.h
#endif
#include "../input.h"
#include "../input_map.h"
#include "../mods/climb.h"
#include "../editor/editor_game.h"
#include "../mods/mods.h"
#include "../mods/camera_mouse.h"
#include "../mods/player_name.h"
#include "../mods/manager.h"
#include "../mods/game_settings.h"
#include "../mods/packages.h"
#include "../mods/catalogue_client.h"
#include "../platform/https.h"
#include "guest_addr.h"
#include "../motion/motion.h"
#include "../platform/keycodes.h"
#include "../rumble.h"
#include "../remote_pad/host_video.h"
#include "../remote_pad/remote_pad.h"
#ifdef __ANDROID__
#include "../platform/phone_rumble.h"
#include "../platform/heat_guard.h"
#include "../platform/core_choice.h"
#include "../platform/android_documents.h"
#include "../mods/mod_archive.h"
#endif
#include "../interp.h"
#if WWHD_DECOMP
#include "../t60/t60.h"  // (Frame rate: true logic)
#endif
#include "../interp_pacing.h"
#include "../runtime.h"
#include "../savestate.h"
#include "../state_names.h"
#include "../console_language.h"
#include "../mods/story_lyt_text_markup.h"  // to_utf8
#include "../save_convenience.h"
#include "../screenshot.h"
#ifndef __ANDROID__
#include "template_export.h"
#endif
#include "../render_prof.h"
#include "../background_shaders.h"
#include <cctype>
#include "../perf_metrics.h"
#include "../build_info.h"
#include "settings_shortcut.h"
#include "layer_escape.h"
#include "toggle_guard.h"
#include "open_reason.h"
#include "host_focus.h"
#include "binding_capture.h"
#include "mobile_ui.h"
#include "../report_header.h"
#include "../dynres.h"
#include "settings_registry.h"
namespace s2 = settings_registry;
#ifdef WWHD_DECOMP_FAST
#include "../cheapib/render_replay.h"  // Frame rate: "Faster rendering" (decomp build, fast mode)
#endif
#ifdef WWHD_VK_SMOOTH
#include "gfx/vulkan/smooth_defaults.h"
#endif

namespace gx2 { uint64_t flips_presented(); bool uncapped(); void set_uncapped(bool on); }

namespace overlay {
namespace {

using clock = std::chrono::steady_clock;
double now_s() { return std::chrono::duration<double>(clock::now().time_since_epoch()).count(); }

std::atomic<bool> g_open{false};
std::atomic<int> g_perf{int(PerfOverlay::Off)};  // PerfOverlay
std::atomic<bool> g_stereo_pointer_visible{false};
PerfAverage g_average;
#if WWHD_DECOMP
// the decomp build's true logic: logic steps a second with every true-60 step counted (t60::steps_run; the logic
// steps/s of g_average count 30 Hz frames: 30 while true 60 runs), over 2-second windows (sampled with g_average)
struct T60Rate {
    double t0 = 0, rate = 0;
    uint64_t s0 = 0;
    void sample(double t) {
        const uint64_t s = t60::steps_run();
        if (t0 == 0 || t < t0) t0 = t, s0 = s;
        else if (t - t0 >= 2.0) rate = double(s - s0) / (t - t0), t0 = t, s0 = s;
    }
    // "True logic: N 2 chosen, 59.9 steps/s" (empty while N 1 is chosen and no true-60 step ran)
    std::string line() const {
        const int n = t60::requested_n();
        if (n <= 1 && rate < 31) return {};
        char b[96];
        snprintf(b, sizeof b, "True logic: %d steps per frame chosen, %.1f logic steps/s", n, rate);
        return b;
    }
};
T60Rate g_t60_rate;
#endif
std::atomic<float> g_density{1.0f};
std::atomic<float> g_android_dpi{160.0f};
std::atomic<int> g_ui_size{0};
std::atomic<double> g_last_frame{0};      // frame() ran (alive(): the game's text prompt can show)
const bool g_no_host = getenv("WWHD_NO_HOST_INPUT") != nullptr;  // test runs ignore the user's input
// ... except keys a test posts itself (WWHD_TEST_POST_KEYS, gfx/input.mm; the hidden test window never
// has the user's keyboard)
const bool g_no_host_keys = g_no_host && !getenv("WWHD_TEST_POST_KEYS");
// ... and the mouse events a test posts (WWHD_TEST_POST_MOUSE, gfx/overlay_appkit.mm: only those reach here then)
const bool g_no_host_mouse = g_no_host && !getenv("WWHD_TEST_POST_MOUSE");
bool g_pad_b_used = false;  // B answered a dialog this frame: it does not also close the menu
std::atomic<bool> g_pip_editing{false};  // the PiP placement diagram moves with the D-pad: Esc is its (#1095)
bool g_pip_editing_frame = false;         // ... this frame (the render thread's)
// a dialog (or a list) is open in Settings: Esc and Android's Back close it, not the menu (popup.h)
std::atomic<bool> g_dialog_open{false};
// A host shortcut requests the render thread's existing confirmation. Keep the source until it is
// answered: cancelling a shortcut used in play returns to play; Settings > Quit stays in Settings.
enum class QuitShortcut { None, PendingGame, PendingSettings, Game, Settings };
std::atomic<QuitShortcut> g_quit_shortcut{QuitShortcut::None};

// input events from the host's main thread, replayed into ImGui on the render thread
struct Event {
    enum Kind { Key, MousePos, MouseButton, Wheel, Focus, Text } kind;
    int code = 0;
    bool down = false;
    float x = 0, y = 0;
    int mods = 0;
    bool touch = false;
    std::string text = {};  // Text: typed characters (UTF-8)
};
std::mutex g_mu;
std::vector<Event> g_events;
// the system clipboard as the host last read it (main thread, before it passes the paste shortcut on);
// Dear ImGui reads it on the render thread when Ctrl/Cmd+V reaches a text field
std::string g_clipboard;
std::atomic<bool> g_wants_text{false};  // a text field of the overlay has the keyboard
std::atomic<bool> g_shortcut_capture{false};
std::atomic<int> g_capture_mods{0};
std::atomic<int> g_capture_key{-2};  // remap: key pressed while capturing (-2 means none)
std::atomic<bool> g_capturing_keys{false};
std::atomic<bool> g_external_capture{false}, g_external_capture_finished{false};
// keys held while the overlay is open (the Controls tab lights them; the game never sees them)
std::atomic<bool> g_held_keys[256];

void push(const Event& e) {
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_events.size() < 4096) g_events.push_back(e);
}

ImGuiKey imgui_key(int code) {
    switch (code) {
    case kVK_ANSI_A: return ImGuiKey_A; case kVK_ANSI_B: return ImGuiKey_B; case kVK_ANSI_C: return ImGuiKey_C;
    case kVK_ANSI_D: return ImGuiKey_D; case kVK_ANSI_E: return ImGuiKey_E; case kVK_ANSI_F: return ImGuiKey_F;
    case kVK_ANSI_G: return ImGuiKey_G; case kVK_ANSI_H: return ImGuiKey_H; case kVK_ANSI_I: return ImGuiKey_I;
    case kVK_ANSI_J: return ImGuiKey_J; case kVK_ANSI_K: return ImGuiKey_K; case kVK_ANSI_L: return ImGuiKey_L;
    case kVK_ANSI_M: return ImGuiKey_M; case kVK_ANSI_N: return ImGuiKey_N; case kVK_ANSI_O: return ImGuiKey_O;
    case kVK_ANSI_P: return ImGuiKey_P; case kVK_ANSI_Q: return ImGuiKey_Q; case kVK_ANSI_R: return ImGuiKey_R;
    case kVK_ANSI_S: return ImGuiKey_S; case kVK_ANSI_T: return ImGuiKey_T; case kVK_ANSI_U: return ImGuiKey_U;
    case kVK_ANSI_V: return ImGuiKey_V; case kVK_ANSI_W: return ImGuiKey_W; case kVK_ANSI_X: return ImGuiKey_X;
    case kVK_ANSI_Y: return ImGuiKey_Y; case kVK_ANSI_Z: return ImGuiKey_Z;
    case kVK_ANSI_0: return ImGuiKey_0; case kVK_ANSI_1: return ImGuiKey_1; case kVK_ANSI_2: return ImGuiKey_2;
    case kVK_ANSI_3: return ImGuiKey_3; case kVK_ANSI_4: return ImGuiKey_4; case kVK_ANSI_5: return ImGuiKey_5;
    case kVK_ANSI_6: return ImGuiKey_6; case kVK_ANSI_7: return ImGuiKey_7; case kVK_ANSI_8: return ImGuiKey_8;
    case kVK_ANSI_9: return ImGuiKey_9;
    case kVK_Return: case kVK_ANSI_KeypadEnter: return ImGuiKey_Enter;
    case kVK_Tab: return ImGuiKey_Tab;
    case kVK_Space: return ImGuiKey_Space;
    case kVK_Delete: return ImGuiKey_Backspace;
    case kVK_ForwardDelete: return ImGuiKey_Delete;
    case kVK_Escape: return ImGuiKey_Escape;
    case kVK_LeftArrow: return ImGuiKey_LeftArrow; case kVK_RightArrow: return ImGuiKey_RightArrow;
    case kVK_UpArrow: return ImGuiKey_UpArrow; case kVK_DownArrow: return ImGuiKey_DownArrow;
    case kVK_Home: return ImGuiKey_Home; case kVK_End: return ImGuiKey_End;
    case kVK_PageUp: return ImGuiKey_PageUp; case kVK_PageDown: return ImGuiKey_PageDown;
    case kVK_Shift: return ImGuiKey_LeftShift; case kVK_RightShift: return ImGuiKey_RightShift;
    case kVK_Control: return ImGuiKey_LeftCtrl; case kVK_RightControl: return ImGuiKey_RightCtrl;
    case kVK_Option: return ImGuiKey_LeftAlt; case kVK_RightOption: return ImGuiKey_RightAlt;
    case kVK_Command: return ImGuiKey_LeftSuper; case kVK_RightCommand: return ImGuiKey_RightSuper;
    default: return ImGuiKey_None;
    }
}

// ---------------------------------------------------------------- UI state (render thread)
// the built-in tabs (extensions.h kBuiltinTabs: ids and names); the tab bar is ext::tabs(), which a
// platform may extend (added tabs, hidden ones)
enum Tab { kSaves, kGraphics, kDisplay, kAudio, kMods, kControls, kShortcuts, kAbout, kTabs };
static_assert(kTabs == ext::kBuiltinCount, "a built-in tab per kBuiltinTabs entry");

struct Ui {
    bool init = false;
    // tab: the open tab, an index in ext::tabs() (remembered while the game runs); select_tab: switch to
    // this one next frame (shoulder buttons, tests)
    int tab = 0, select_tab = -1;
    double last_time = 0;
    // controller
    float values[input_map::kPadCount] = {};
    float prev[input_map::kPadCount] = {};
    PadValues nav_values{}, nav_prev{};
    ReleaseGate capture_navigation_gate;
    bool capture_completed = false;
    GamepadNavigation gamepad_navigation;
    ImVec2 mouse_position = {-FLT_MAX, -FLT_MAX};
    // remap capture: action, column (0, 1 keys; 2 controller)
    int cap_action = -1, cap_col = 0;
    BindingCapture binding_capture;
    double cap_started = 0;
    std::string cap_note;
    // save state slots, refreshed twice a second while the Saves tab is shown
    ss::SlotInfo slots[ss::kSlots + 1];
    crashrec::AutoInfo autos[crashrec::kAutoSlots + 1];
    ss::SlotInfo last_session, auto_saves[ss::convenience::kAutoSaves + 1];
    double slots_time = -1;
    // performance
    double fps_t0 = 0, fps = 0;
    uint64_t fps_n0 = 0;
    float frame_ms[120] = {};
    int frame_i = 0;
    double last_present = 0;
    // language (applies on the next start)
    int language = -1;
    int language_at_start = -1;  // the language this start runs with (game_lang: the one on the disc)
    int language_region = 0;     // game_lang region of a language source (0: the installed game)
    int language_region_at_start = 0;
    bool linearized = false;
    bool just_opened = false;
    int controls_page = 0, select_controls_page = -1;
#ifdef __ANDROID__
    bool list_view = true;
#else
    bool list_view = false;
#endif  // Controls: the table instead of the drawing
    int hover_action = -1;   // Controls: input under the cursor (status line)
};
Ui U;

bool navigation_pressed(int p) { return U.cap_action < 0 && !U.capture_completed && U.gamepad_navigation.pressed(U.nav_values.data(), U.nav_prev.data(), p); }
// the open tab's Tab, -1 for an added one; a Settings 2.0 page: the tab whose window it needs (Controls: the large
// one, Picture: out of the picture-in-picture preview's way, Performance: the performance figures)
int shown_builtin() {
    switch (ext::page_tab(U.tab)) {
    case -1: return ext::builtin_tab(U.tab);
    case 2: return kControls;
    case 3: return kDisplay;
    case 4: return kGraphics;
    default: return -1;
    }
}

void post_changed(std::function<void()> fn) {
    hostui::post([fn] {
        fn();
        hostui::graphics_changed();
    });
}

// ---------------------------------------------------------------- style
void setup_style() {
    ImGuiStyle& s = ImGui::GetStyle();
    ImGui::StyleColorsDark(&s);
    s.WindowRounding = 10;
    s.ChildRounding = 6;
    s.FrameRounding = 5;
    s.PopupRounding = 6;
    s.GrabRounding = 5;
    s.TabRounding = 6;
    s.WindowPadding = ImVec2(16, 14);
    s.FramePadding = ImVec2(9, 5);
#ifdef __ANDROID__
    mobile_ui::apply_touch_style(s, mobile_ui::Layout{});  // touch-sized controls; each frame sizes them for the screen
#endif
    s.ItemSpacing = ImVec2(10, 7);
    s.WindowBorderSize = 1;
    s.FrameBorderSize = 1;  // unchecked boxes and radio buttons stay visible on the dark background
    // Locked controls must look locked (issue #593): ImGui's 0.6 barely dims them, the more so as
    // sRGB targets blend in linear light.
    s.DisabledAlpha = 0.35f;
    s.WindowTitleAlign = ImVec2(0.5f, 0.5f);
    ImVec4* c = s.Colors;
    // deep sea blue with a teal accent
    c[ImGuiCol_WindowBg] = ImVec4(0.03f, 0.07f, 0.12f, 0.975f);  // sRGB targets blend in linear light: keep it dense
    c[ImGuiCol_ChildBg] = ImVec4(0.06f, 0.13f, 0.20f, 0.35f);
    c[ImGuiCol_PopupBg] = ImVec4(0.05f, 0.11f, 0.18f, 0.98f);
    c[ImGuiCol_Border] = ImVec4(0.30f, 0.62f, 0.70f, 0.45f);
    c[ImGuiCol_TitleBg] = ImVec4(0.05f, 0.20f, 0.30f, 1.0f);
    c[ImGuiCol_TitleBgActive] = ImVec4(0.06f, 0.27f, 0.38f, 1.0f);
    c[ImGuiCol_FrameBg] = ImVec4(0.10f, 0.22f, 0.32f, 0.85f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.14f, 0.34f, 0.46f, 0.90f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.17f, 0.42f, 0.54f, 1.0f);
    c[ImGuiCol_Button] = ImVec4(0.12f, 0.36f, 0.48f, 0.90f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.18f, 0.50f, 0.62f, 1.0f);
    c[ImGuiCol_ButtonActive] = ImVec4(0.22f, 0.60f, 0.70f, 1.0f);
    c[ImGuiCol_Header] = ImVec4(0.12f, 0.36f, 0.48f, 0.70f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.18f, 0.50f, 0.62f, 0.85f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.22f, 0.60f, 0.70f, 1.0f);
    c[ImGuiCol_Tab] = ImVec4(0.08f, 0.24f, 0.34f, 0.90f);
    c[ImGuiCol_TabHovered] = ImVec4(0.20f, 0.52f, 0.64f, 1.0f);
    c[ImGuiCol_TabSelected] = ImVec4(0.16f, 0.44f, 0.56f, 1.0f);
    c[ImGuiCol_CheckMark] = ImVec4(0.55f, 0.95f, 0.85f, 1.0f);
    c[ImGuiCol_SliderGrab] = ImVec4(0.40f, 0.80f, 0.80f, 1.0f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.55f, 0.95f, 0.90f, 1.0f);
    c[ImGuiCol_Separator] = ImVec4(0.30f, 0.62f, 0.70f, 0.35f);
    c[ImGuiCol_NavCursor] = ImVec4(1.0f, 0.85f, 0.35f, 1.0f);  // controller cursor: gold, easy to follow
    c[ImGuiCol_TableHeaderBg] = ImVec4(0.08f, 0.24f, 0.34f, 1.0f);
    c[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.03f);
}

// a font with arrows and accents if the system has one; Dear ImGui's own scalable font otherwise
void setup_fonts() {
    ImGuiIO& io = ImGui::GetIO();
    if (const ext::FontLoader& load = ext::font_loader(); load && load(io)) return;  // the platform's (extensions.h)
    static const char* const candidates[] = {
#if defined(__APPLE__)
        "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
        "/System/Library/Fonts/Supplemental/Arial.ttf",
#elif defined(_WIN32)
        "C:/Windows/Fonts/segoeui.ttf",
        "C:/Windows/Fonts/arial.ttf",
#else
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
#endif
    };
    for (const char* path : candidates) {
        if (FILE* f = fopen(path, "rb")) {
            fclose(f);
            if (io.Fonts->AddFontFromFileTTF(path, 17.0f)) {
                LOG("[overlay] font %s", path);
                return;
            }
        }
    }
    ImFontConfig cfg;
    cfg.SizePixels = 17.0f;
    io.Fonts->AddFontDefaultVector(&cfg);
}

// Kana and kanji for Japanese games only (the Japanese build, a Japanese start through a language source, or
// the game's text prompt in Japanese): a system font merged into the overlay's font as a fallback, so a run
// without Japanese text never reads it (these fonts are 9-14 MB). Dear ImGui bakes glyphs on demand, so the
// merge can come after the first frames (the game reads its language after the overlay starts); called
// before NewFrame, while the atlas is not locked. Tried once.
bool japanese_text_wanted() {
    return strcmp(g_guest_build_name, "JP") == 0 || game_lang::started() == 0 || text_entry::japanese_requested();
}
void merge_japanese_font() {
    static bool tried = false;
    if (tried || !japanese_text_wanted()) return;
    tried = true;
    static const char* const candidates[] = {
#if defined(__APPLE__)
        "/System/Library/Fonts/\xE3\x83\x92\xE3\x83\xA9\xE3\x82\xAE\xE3\x83\x8E\xE8\xA7\x92\xE3\x82\xB4\xE3\x82\xB7\xE3\x83\x83\xE3\x82\xAF W3.ttc",  // Hiragino Kaku Gothic W3 (UTF-8)
        "/System/Library/Fonts/Hiragino Sans GB.ttc",
        "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
#elif defined(_WIN32)
        "C:/Windows/Fonts/YuGothM.ttc",
        "C:/Windows/Fonts/meiryo.ttc",
        "C:/Windows/Fonts/msgothic.ttc",
#elif defined(__ANDROID__)
        "/system/fonts/NotoSansCJK-Regular.ttc",
#else
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/opentype/noto/NotoSansCJKjp-Regular.otf",
        "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
#endif
    };
    ImGuiIO& io = ImGui::GetIO();
    if (io.Fonts->Fonts.empty()) return;
    for (const char* path : candidates) {
        if (FILE* f = fopen(path, "rb")) {
            fclose(f);
            ImFontConfig cfg;
            cfg.MergeMode = true;           // a fallback: the main font's own glyphs come first
            cfg.DstFont = io.Fonts->Fonts[0];
            cfg.SizePixels = 0.0f;          // the main font's scale (it may have an implicit size: the platform's)
            if (io.Fonts->AddFontFromFileTTF(path, 0.0f, &cfg)) {
                LOG("[overlay] Japanese font %s", path);
                return;
            }
        }
    }
    LOG("[overlay] no Japanese font found: kana and kanji show as boxes");
}

void init_context() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // nothing written next to the game
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    io.BackendPlatformName = "wwhd";
    io.ConfigNavCaptureKeyboard = true;
#ifdef NDEBUG
    // Dear ImGui's red "conflicting ID" box is for developers: release builds never show it to players (debug
    // builds and the offscreen tests keep it, and mods_tab_ids checks the Mods tab for conflicts)
    io.ConfigDebugHighlightIdConflicts = false;
#endif
    ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
    pio.Platform_GetClipboardTextFn = [](ImGuiContext*) -> const char* {
        static std::string copy;
        std::lock_guard<std::mutex> lk(g_mu);
        copy = g_clipboard;
        return copy.c_str();
    };
    pio.Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text) {
        std::string copy = text ? text : "";
        { std::lock_guard<std::mutex> lk(g_mu); g_clipboard = copy; }
        hostui::post([copy] { hostui::set_clipboard(copy); });
    };
    setup_style();
    setup_fonts();
    ImGui::GetStyle().FontSizeBase = 17.0f;
    U.init = true;
}

// ---------------------------------------------------------------- test switch
bool settings2_on();  // (Settings 2.0, below)
struct TestSwitch {
    bool open = false, perf = false, perf_minimal = false, quit = false;
    int tab = -1;
    uint64_t at = 1;
    bool done = false;
};
TestSwitch parse_test() {
    TestSwitch t;
    const char* e = getenv("WWHD_TEST_OVERLAY");
    if (!e || !*e) { t.done = true; return t; }
    std::string s = e;
    if (size_t at = s.find('@'); at != std::string::npos) {
        t.at = strtoull(s.c_str() + at + 1, nullptr, 10);
        s.resize(at);
    }
    std::string what = s, tab;
    if (size_t c = s.find(':'); c != std::string::npos) { what = s.substr(0, c); tab = s.substr(c + 1); }
    // quit: open the menu and choose Quit Game (its confirmation stays up unless WWHD_TEST_QUIT_ANSWER answers)
    t.quit = what == "quit";
    t.open = what == "open" || t.quit;
    t.perf = what == "perf";
    t.perf_minimal = what == "perf-minimal";
    if (!tab.empty()) {
        ext::set_pages(settings2_on());  // (a page id unless WWHD_SETTINGS2=0; an old id finds its page)
        t.tab = ext::tab_index(tab);  // built-in or added (extensions.h)
    }
    return t;
}

// ---------------------------------------------------------------- controller
// debug: WWHD_TEST_PAD=320-400:B+LeftStickRight:0.8+LeftStickUp:0.4 holds host controller inputs
// (controls.json names, value 1 unless given) during TV frames 320..400. They reach only the
// Controls tab's live display and the game's text prompt (not the menu navigation, capture or the game).
void test_pad(float* v) {
    struct Hold { uint64_t from, to; int pad; float value; };
    static const std::vector<Hold> holds = [] {
        std::vector<Hold> out;
        const char* e = getenv("WWHD_TEST_PAD");
        while (e && *e) {
            unsigned long long a, b;
            int n;
            if (sscanf(e, "%llu-%llu:%n", &a, &b, &n) != 2) break;
            e += n;
            for (;;) {
                size_t len = strcspn(e, "+,");
                std::string item(e, len), id = item;
                float value = 1;
                if (size_t c = item.find(':'); c != std::string::npos) { id = item.substr(0, c); value = (float)atof(item.c_str() + c + 1); }
                int p = input_map::pad_from_id(id);
                if (p > 0) out.push_back({a, b, p, value});
                else LOG("[overlay] WWHD_TEST_PAD: unknown controller input %s", id.c_str());
                e += len;
                if (*e != '+') break;
                e++;
            }
            if (*e != ',') break;
            e++;
        }
        return out;
    }();
    const uint64_t f = render::frame_count();
    for (const Hold& h : holds)
        if (f >= h.from && f <= h.to) v[h.pad] = std::max(v[h.pad], h.value);
}

void read_controller() {
    std::copy(std::begin(U.values), std::end(U.values), std::begin(U.prev));
    if (g_no_host) {
        std::fill(std::begin(U.values), std::end(U.values), 0.0f);
#ifndef WWHD_SDL_HOST
        if (getenv("WWHD_TEST_PAD")) { test_pad(U.values); poll_controller_shortcuts(U.values); }
#endif
        return;
    }
    input::host_controller_values(U.values);
    if (ext::text_input()) {
        // a platform keyboard of a text field (text_entry::field) has the controller: the inputs held
        // there stay from the menu until each one is released, as from the game (release_gate.h)
        static ReleaseGate keyboard_gate;
        keyboard_gate.filter(U.values, text_entry::field_active());
    }
    using namespace input_map;
#ifndef WWHD_SDL_HOST
    // The AppKit host still supplies controller state on its render path.
    poll_controller_shortcuts(U.values);
#endif
}

// ---------------------------------------------------------------- widgets
using widgets::help;
using widgets::note;
using widgets::radio;
using widgets::check;
using widgets::selectable;
void heading(const char* text) {
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.95f, 0.85f, 1.0f));
    ImGui::SeparatorText(text);
    ImGui::PopStyleColor();
}
void warn(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void warn(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.80f, 0.35f, 1.0f));
    ImGui::TextWrappedV(fmt, ap);
    ImGui::PopStyleColor();
    va_end(ap);
}

bool combo(const char* label, int* current, const char* items) {
#ifndef __ANDROID__
    return ImGui::Combo(label, current, items);
#else
    const char* preview = items;
    for (int i = 0; i < *current && *preview; ++i) preview += strlen(preview) + 1;
    bool changed = false;
    if (ImGui::BeginCombo(label, preview)) {
        int index = 0;
        for (const char* item = items; *item; item += strlen(item) + 1, ++index) {
            const bool selected = index == *current;
            if (selectable(item, selected)) { *current = index; changed = true; }
            if (selected) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    return changed;
#endif
}

// ---------------------------------------------------------------- tabs
void refresh_slots(bool force) {
    double t = now_s();
    if (!force && U.slots_time >= 0 && t - U.slots_time < 0.5) return;
    U.slots_time = t;
    for (int i = 1; i <= ss::kSlots; i++) U.slots[i] = ss::slot_info(i);
    for (int i = 1; i <= crashrec::kAutoSlots; i++) U.autos[i] = crashrec::auto_info(i);
    U.last_session = ss::slot_info(ss::convenience::kLastSessionSlot);
    for (int i = 1; i <= ss::convenience::kAutoSaves; i++) U.auto_saves[i] = ss::slot_info(ss::convenience::kAutoSaveBase + i);
}

// Asks for a slot's name with the game's text prompt, which a controller and a phone's keyboard can type in too. It
// shows over the game, not over this window: Settings closes for it and comes back with the answer.
std::atomic<int> g_renamed_slot{0};  // Settings comes back from this slot's prompt
void rename_slot(int slot, const std::string& name) {
    set_open(false, OpenReason::API);
    hostui::post([slot, name] {
        text_entry::Request r;
        r.initial = state_names::utf16(name);
        r.hint = u"Name for save state slot " + state_names::utf16(std::to_string(slot)) + u" (empty: no name)";
        r.max_len = state_names::kMaxLen;
        r.language = int(console_language());  // the keyboard layout
        auto done = [slot](bool ok, std::u16string text) {
            hostui::post([slot, ok, text] {
                if (ok && !ss::set_slot_name(slot, story_lyt_text::to_utf8(text)))
                    ss::notice("The name of slot " + std::to_string(slot) + " could not be saved");
                g_renamed_slot = slot;
                set_open(true, OpenReason::API);
            });
        };
        if (!text_entry::start(r, done)) input::prompt_text(r.initial, r.max_len, done);
    });
}

void r_game_last_session();
void r_game_auto_save();
void r_game_at_start();
void r_game_save_folder();
void r_game_state_sync();
void r_system_screenshot_gamepad();
void r_system_screenshot_folder();
void r_game_crash_recovery();
void r_system_settings2();  // (Settings 2.0, below)
void help_about();
// ---- Settings rows: each option's drawing, keyed by its settings_registry.h id. The tabs below draw them in
// their order under their headings; Settings 2.0's pages (settings2_page) draw the same functions.
void r_game_link_name() {
    {   // Link's name on the save file being played (mods/player_name.h), as the settings page's Game tab;
        // the prompt shows over the game, not over this window, so Change closes it
        const bool loaded = player_name::loaded();
        ImGui::AlignTextToFramePadding();
        if (loaded) ImGui::Text("Link's name: %s", player_name::current().c_str());
        else ImGui::TextDisabled("Link's name");
        ImGui::SameLine();
        ImGui::BeginDisabled(!loaded);
        if (ImGui::Button("Change...")) {
            set_open(false, OpenReason::API);
            hostui::post([] { player_name::ask(); });
        }
        ImGui::EndDisabled();
        if (loaded) help(s2::help_of("game.link_name"));
        else note("Load a save file first.");
    }
}
void r_game_save_states() {
    refresh_slots(false);
    if (ext::pages()) {  // (the Saves tab shows it at its top)
        const std::string msg = ss::last_message();
        if (!msg.empty()) note("%s", msg.c_str());
    }
    const bool full = ss::full_states();
    const char* keys = ext::features().keyboard ? " Shift+F1..F5 save in game, F6 loads slot 1, F2..F5 load slots 2..5 (Esc or F1 opens this menu)." : "";
    if (full)
        note("Full save states: the whole running game (large, contain game data: never share them).%s", keys);
    else
        note("A save state keeps your progress and where Link stands (a few KB, no game data). Loading enters that place "
             "with that progress; enemies and cutscenes start fresh.%s", keys);
    const int renamed = g_renamed_slot.exchange(0);
    if (ImGui::BeginTable("slots", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Slot", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Saved");
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed);
        for (int i = 1; i <= ss::kSlots; i++) {
            const ss::SlotInfo& s = U.slots[i];
            ImGui::PushID(i);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::Text("Slot %d", i);
            ImGui::TableNextColumn();
            if (!s.used) ImGui::TextDisabled("empty");
            else {
                std::string d = s.when + (s.area.empty() ? "" : "  -  " + s.area);
                if (!s.controller.empty()) d += "  -  " + s.controller;
                if (!s.portable) d += "  (full)";
                if (!s.compatible) d += "  (incompatible)";
                slot_row::label(s.name, d);
                if (s.older_other && s.portable) {
                    // decision: an older full state stays on disk; say so (it is large and must not be shared)
                    ImGui::TextDisabled("also holds an older full state (slot%d.bin, %.0f MB)", i, s.older_bytes / 1048576.0);
                    if (overlay::tooltip_hovered())
                        ImGui::SetTooltip("Kept on disk, not loaded: the newer portable state is. It contains game data: "
                                          "don't share it. Delete it in the states folder if you no longer need it.");
                } else if (s.older_other) {
                    ImGui::TextDisabled("also holds an older portable state (slot%d.wwstate)", i);
                }
            }
            ImGui::TableNextColumn();
            switch (slot_row::buttons(s.used, s.used && s.compatible, renamed == i)) {
            case slot_row::Action::Rename: rename_slot(i, s.name); break;
            case slot_row::Action::Save:
                ss::request_save(i);
                U.slots_time = -1;
                break;
            case slot_row::Action::Load:
                ss::request_load(i);
                set_open(false, OpenReason::LoadSlot);
                break;
            case slot_row::Action::None: break;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
}
// bug reports: the portable state and the save file, never a full state
void r_system_copy_save_report() {
    const ext::Features& features = ext::features();
    if (features.clipboard) {
        static double copiedAt = -10;
        if (ImGui::Button("Copy save for bug report")) {
            std::string text = ss::bug_report_text();
            hostui::post([text] { hostui::set_clipboard(text); });
            copiedAt = ImGui::GetTime();
        }
        if (ImGui::GetTime() - copiedAt < 2.0) {
            ImGui::SameLine();
            ImGui::TextDisabled("Copied");
        }
        help(s2::help_of("system.copy_save_report"));
    } else {
        // no clipboard on this host: the paths are shown (looked up at most once a second)
        static std::string paths;
        static double pathsAt = -10;
        if (ImGui::GetTime() - pathsAt > 1.0) {
            paths = ss::bug_report_text();
            pathsAt = ImGui::GetTime();
        }
        note("For a bug report, attach your newest save state and your save file (cking.sav). Save a state at the "
             "place of the problem first.");
        note("%s", paths.c_str());
    }
    note("States folder: %s", ss::states_dir().c_str());
    if (const std::string synced = ss::synced_states_dir(); !synced.empty())
        note("Synced save states: %s (%s)", synced.c_str(),
             ss::state_sync_mode() == 1 ? "manual slots 1-5" : "manual slots, Last session and auto saves");
}
void r_system_full_states() {
    if (ext::features().full_states) {
        const bool full = ss::full_states();
        bool fs;
        if (check("Full save states (large, contain game data, don't share) - for debugging", full, &fs, !ss::full_states_forced()))
            ss::set_full_states(fs);
        help(ss::full_states_forced() ? "Set by WWHD_FULL_SAVE_STATES or a test variable for this start."
                                      : "Saves the whole running game instead (about 300 MB per slot), exactly as it is. "
                                        "These files contain game code and data: never attach them to a bug report.");
    }
}
void r_system_full_state_path() {
    if (ext::features().full_states) {
        int savePath=int(ss::save_path());
        if (ImGui::Combo("Full-state save path", &savePath, "Auto\0Streaming (less memory)\0Fast (background compression)\0"))
            ss::set_save_path(ss::SavePath(savePath));
        help(s2::help_of("system.full_state_path"));

    }
}

void tab_saves() {
    refresh_slots(false);
    std::string msg = ss::last_message();
    if (!msg.empty()) note("%s", msg.c_str());
    heading("Save file");
    r_game_link_name();
    heading("Save states");
    r_game_save_states();
    heading("Last session and auto saves");
    r_game_last_session();
    r_game_auto_save();
    r_game_at_start();
    r_system_copy_save_report();
    r_system_full_states();
    r_system_full_state_path();
#ifndef __ANDROID__
    heading("Save folder");
    r_game_save_folder();
    r_game_state_sync();
#endif
    if (ext::features().screenshots) {
        heading("Screenshots");
        r_system_screenshot_gamepad();
        r_system_screenshot_folder();
    }
    if (ext::features().full_states) {  // its automatic states are full states
        heading("Crash Recovery");
        r_game_crash_recovery();
    }
}

// Settings > Saves > Save folder (mods/save_folder.h): for example a cloud folder, from the next start.
void r_game_save_folder() {
#ifndef __ANDROID__
    const save_folder::View v = save_folder::view();
    if (!v.notice.empty()) note("%s", v.notice.c_str());
    note("In use: %s%s", v.folder.c_str(), v.custom ? "" : " (the default folder)");
    if (v.pending)
        note("From the next start: %s. Your save is copied there then (never moved).",
             v.chosen.empty() ? "the default folder" : v.chosen.c_str());
    if (ImGui::Button("Choose save folder...")) hostui::choose_save_folder([](std::string path) { save_folder::choose(path); });
    ImGui::SameLine();
    ImGui::BeginDisabled(!v.custom && v.chosen.empty());
    if (ImGui::Button("Back to default")) save_folder::choose("");
    ImGui::EndDisabled();
    help(s2::help_of("game.save_folder"));
#endif
}

// Settings > Saves > Save folder: portable save states synced into <save folder>/states (from the next start).
void r_game_state_sync() {
#ifndef __ANDROID__
    const save_folder::View v = save_folder::view();
    const bool canSyncStates = !v.chosen.empty();
    ImGui::BeginDisabled(!canSyncStates);
    int stateSync = v.state_sync;
    if (combo("Save states sync", &stateSync, "No sync\0Manual save slots only\0Manual and autosaved states\0"))
        save_folder::set_state_sync(stateSync);
    ImGui::EndDisabled();
    help(s2::help_of("game.state_sync"));
    if (v.state_sync > 0 && canSyncStates && (v.pending || ss::state_sync_mode() != v.state_sync)) {
        std::string states_path = v.chosen;
        while (!states_path.empty() && (states_path.back() == '/' || states_path.back() == '\\')) states_path.pop_back();
        states_path += "/states";
        note("From the next start: save states sync is %s in %s. Close the game and open it again to apply it and "
             "copy your local save states there (local copies stay; a folder that already has save states is left alone; "
             "switching to manual and autosaved states also copies the newly synced kinds).",
             v.state_sync == 1 ? "manual save slots only" : "manual and autosaved states", states_path.c_str());
    } else if (v.state_sync == 0 && ss::state_sync_mode() != 0) {
        note("From the next start: save states sync is off. Close the game and open it again to apply it; synced save "
             "states are copied back to your local states folder when they are newer (the copies they replace stay in "
             "state-backups).");
    }
#endif
}

void r_system_screenshot_gamepad() {
    if (!ext::features().screenshots) return;
    {
        // The Screenshot shortcut and any migrated single-button controller binding.
        const input_map::Mapping m = input_map::current();
        std::string keys;
        for (auto k : m.shortcuts[input_map::kPhoto].keys)
            if (k.code != input_map::kNoKey) keys += (keys.empty() ? "" : " or ") + input_map::shortcut_key_label(k);
        if (m.pad[input_map::kScreenshot] != input_map::kPadNone)
            keys += (keys.empty() ? "controller " : " or controller ") + std::string(input_map::pad_short_label(m.pad[input_map::kScreenshot]));
        if (keys.empty()) note("Screenshot is not bound: set a key in the Shortcuts tab.");
        else note("%s in game saves the TV picture as a PNG at the internal resolution, without this menu (change the key in Controls).", keys.c_str());
    }
    bool gp;
    if (check("Also save the GamePad screen (while it is shown)", screenshot::gamepad_too(), &gp))
        hostui::post([gp] { screenshot::set_gamepad_too(gp); });
    help(s2::help_of("system.screenshot_gamepad"));
}
void r_system_screenshot_folder() {
    if (!ext::features().screenshots) return;
    if (hostui::can_open_folder()) {
        if (ImGui::Button("Open screenshots folder")) {
            std::string d = screenshot::dir();
            hostui::post([d] { hostui::open_folder(d); });
        }
        ImGui::SameLine();
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", screenshot::dir().c_str());
}

// Last session, Auto save and At start (save_convenience.h): portable states in their own slots
void r_game_last_session() {
    refresh_slots(false);
    namespace conv = ss::convenience;
    auto row = [](int id, const char* name, const ss::SlotInfo& s) {
        ImGui::PushID(id);
        ImGui::BeginDisabled(!s.used || !s.compatible);
        if (ImGui::Button("Load")) {
            ss::request_load(id);
            set_open(false, OpenReason::LoadSlot);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        if (s.used && s.compatible) ImGui::Text("%s:  %s%s%s", name, s.when.c_str(), s.area.empty() ? "" : "  -  ", s.area.c_str());
        else ImGui::TextDisabled("%s:  %s", name, s.used ? "incompatible" : "empty");
        ImGui::PopID();
    };
    row(conv::kLastSessionSlot, "Last session", U.last_session);
    help(s2::help_of("game.last_session"));
    for (int i = 1; i <= conv::kAutoSaves; i++) {
        char name[32];
        snprintf(name, sizeof name, "Auto save %d", i);
        row(conv::kAutoSaveBase + i, name, U.auto_saves[i]);
    }
}
void r_game_auto_save() {
    namespace conv = ss::convenience;
    const int minutes = ss::auto_save_minutes();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Auto save every");
    for (int m : conv::kAutoSaveMinutes) {
        ImGui::SameLine();
        char label[16];
        if (m) snprintf(label, sizeof label, "%d min", m);
        else snprintf(label, sizeof label, "Off");
        if (radio(label, minutes == m)) ss::set_auto_save_minutes(m);
    }
    help(s2::help_of("game.auto_save"));
}
void r_game_at_start() {
    namespace conv = ss::convenience;
    const conv::StartChoice start = conv::parse_start(ss::at_start());
    int current = start.what == conv::Start::kLastSession ? 1 : start.what == conv::Start::kSlot ? 1 + start.slot : 0;
    if (combo("At start", &current, "Intro as usual\0Continue last session\0Slot 1\0Slot 2\0Slot 3\0Slot 4\0Slot 5\0\0"))
        ss::set_at_start(current == 0 ? "intro" : current == 1 ? "last" : "slot" + std::to_string(current - 1));
    help(s2::help_of("game.at_start"));
}

void r_game_crash_recovery() {
    if (!ext::features().full_states) return;
    refresh_slots(false);
    bool on;
    if (check("Crash Recovery (automatic state every few minutes)", crashrec::enabled(), &on)) crashrec::set_enabled(on);
    help(s2::help_of("game.crash_recovery"));
    for (int i = 1; i <= crashrec::kAutoSlots; i++) {
        const crashrec::AutoInfo& a = U.autos[i];
        ImGui::PushID(100 + i);
        ImGui::BeginDisabled(!a.used);
        if (ImGui::Button("Load")) {
            crashrec::request_load(i);
            set_open(false, OpenReason::LoadSlot);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        if (a.used) ImGui::Text("Automatic state %d:  %s%s%s", i, a.when.c_str(), a.area.empty() ? "" : "  -  ", a.area.c_str());
        else ImGui::TextDisabled("Automatic state %d:  empty", i);
        ImGui::PopID();
    }
}

std::string performance_device() {
    std::string device = render::device();
#ifdef __APPLE__
    if (!render::vulkan()) device += ", driver: " + reporthdr::os_description();
#endif
#ifdef __ANDROID__
    const auto driver = gfxvk::drivers::active_name();
    if (!driver.empty()) device += " (" + driver + ")";
#endif
    return device.empty() ? "GPU/driver: n/a" : device;
}

std::string performance_report() {
    float sum = 0, worst = 0;
    for (float f : U.frame_ms) { sum += f; worst = std::max(worst, f); }
    char frame[180];
    snprintf(frame, sizeof frame, "Output FPS %.1f (average %.1f), render interval %.2f ms (worst %.2f), average logic steps/s %.1f\n",
             U.fps, g_average.fps, sum / 120.0f, worst, g_average.logic);
    std::string report = std::string(frame);
#if WWHD_DECOMP
    if (const std::string t60line = g_t60_rate.line(); !t60line.empty()) report += t60line + "\n";
#endif
    report += perf::summary();
    report += render_objects::line() + "\n";  // live shaders/pipelines, memory mappings (render_objects.h)
    report += dynres::status() + "\n";
#ifdef __ANDROID__
    report += android_telemetry() + "\n";
    if (bool available = false; core_choice::chosen()) report += "Keep off the fastest cores: " + core_choice::device_status(available) + "\n";
#endif
    report += "CPU time is thread running time per output frame. GPU submission intervals may include stalls; not GPU load.\n";
    report += bgshaders::report_line();  // Shader compile level: draws left out, waits
    report += rprof::report_section();  // the detailed sections, or a line on how to turn them on
    // which build, system, GPU and rendering-path switches (report_header.h)
    reporthdr::Info h;
    h.version = build::version();
    h.commit = build::commit();
    h.variant = build::variant();
    h.os = reporthdr::os_description();
    h.gpu = performance_device();
    h.renderer = render::api_name(render::active());
    h.host = hostui::name();
    h.fps = framegen::requested() ? "60 fps (generated)" : interp::mode() == 1 ? std::to_string(interp::fps()) + " fps interpolation" : "30 fps";
    if (interp::mode() == 1) h.keepGameSpeed = interp::paced_interpolation();  // at that rate
    h.scale = hostui::res_scale();
#ifdef WWHD_HAS_VULKAN
    if (render::vulkan()) {
        h.bufferCache = gfxvk::buffer_cache_enabled();
        h.submissionPool = int(gfxvk::submission_pool_slots());
        h.overrides = reporthdr::vulkan_overrides([](const char* n) -> const char* { return getenv(n); });
    }
#endif
    if (const int g = motion::settings().source; g != motion::kOff) h.gyro = motion::source_id(g);
    reporthdr::Display d;
    d.hz = interp::display_hz();
    d.overridden = interp::display_hz_overridden();
    d.requestedHz = interp::requested_display_hz();
    interp::display_hz_seen(&d.seenLo, &d.seenHi);
    // the drawn rate: frame interpolation's (capped to the display) or the original 30
    d.fps = interp::mode() == 1 ? interp::output_fps() : 30;
    h.display = reporthdr::display_line(d);
    report = reporthdr::format(h) + report;
    return report;
}

// Graphics > Shader cache. Left out with a platform backend (gfx/renderer_ext.h), which keeps its own
// shader caches: the rebuild request and the template export work on Metal's and Vulkan's.
void r_performance_shader_rebuild() {
    if (render::platform()) return;
    static bool rebuildFailed = false;
    if (ImGui::Button("Rebuild shader cache"))
        rebuildFailed = !shaderprebuild::request_rebuild();
    if (rebuildFailed) note("Could not save the request. Check that the settings folder is writable.");
    else if (shaderprebuild::requested()) note(shaderprebuild::setup_hint());
    help(shaderprebuild::setup_hint());
}
void r_performance_shader_template() {
#ifndef __ANDROID__
    if (render::platform()) return;
    {
        const auto exported = template_export::status();
        ImGui::BeginDisabled(exported.running);
        if (ImGui::Button("Export shader template")) template_export::start();
        ImGui::EndDisabled();
        if (!exported.line.empty()) note("%s", exported.line.c_str());
        help(s2::help_of("performance.shader_template"));
    }
#endif
}

static bool vk_backend() {
#ifdef WWHD_HAS_VULKAN
    return render::g_backend->api == render::Api::Vulkan;
#else
    return false;
#endif
}
void r_performance_gpu_driver() {
#ifdef __ANDROID__
    note("Active: %s", gfxvk::drivers::active_name().c_str());
    auto driver_action = [](auto fn) { hostui::post([fn] { try { fn(); } catch (const std::exception& e) { LOG("[vulkan driver] %s", e.what()); } }); };
    if (ImGui::Button("Install driver ZIP...")) driver_action([] { gfxvk::drivers::request_install(); });
    auto selected = gfxvk::drivers::selection();
    if (radio("System driver", selected.empty())) driver_action([] { gfxvk::drivers::select(""); });
    for (const auto& driver : gfxvk::drivers::installed()) {
        ImGui::PushID(driver.id.c_str());
        auto id = driver.id;
        if (radio((driver.name + " " + driver.version).c_str(), selected == id))
            driver_action([id] { gfxvk::drivers::select(id); });
        ImGui::SameLine();
        if (ImGui::Button("Remove")) driver_action([id] { gfxvk::drivers::remove(id); });
        ImGui::PopID();
    }
    note("%s", gfxvk::drivers::message().c_str());
    help(s2::help_of("performance.gpu_driver"));
#endif
}
void r_performance_renderer() {
    if (render::can_choose()) {
        for (render::Api a : {render::Api::Metal, render::Api::Vulkan}) {
            std::string label = a == render::Api::Vulkan ? "Vulkan (MoltenVK)" : "Metal";
            if (a == render::active()) label += "  - in use";
            if (radio(label.c_str(), render::preferred() == a, render::compiled(a)))
                post_changed([a] { render::set_preferred(a); });
            ImGui::SameLine();
        }
        ImGui::NewLine();
        if (!render::fallback_reason().empty()) note("This start: %s", render::fallback_reason().c_str());
        if (render::restart_pending()) {
            note("The game uses %s after a restart. Progress since your last save is lost.", render::api_name(render::preferred()));
            if (ImGui::Button("Restart now")) hostui::post([] { render::restart(); });
        }
    }
}
// the frame rate choices (the Frame rate row and Quick setup's presets): 30 fps (original), r fps interpolation
#if WWHD_DECOMP
// the decomp build's true logic (t60/t60.h): its own choices; every other choice returns to 30 logic steps
static void logic30() { interp::set_true_logic(1); }
#else
static void logic30() {}
#endif
void choose_frame_rate_30() { post_changed([] { logic30(); interp::set_mode(0); framegen::set_chosen(false); }); }
void choose_frame_rate(int r) { post_changed([r] { logic30(); framegen::set_chosen(false); interp::set_fps(r); interp::set_mode(1); }); }
void choose_res_scale(float s) { post_changed([s] { hostui::set_res_scale(s); }); }
void choose_dynres_min(float m) { post_changed([m] { dynres::set_min(m); hostui::set("dynResMin", m > 0 ? std::to_string(m) : "0"); }); }
void choose_shader_compile(bgshaders::Level l) {
    bgshaders::set_level(l);  // applies to the next draw
    hostui::post([l] { hostui::set(bgshaders::kSettingKey, bgshaders::level_value(l)); });
}
void r_performance_frame_rate() {
    int m = interp::mode(), f = interp::fps();
#if WWHD_DECOMP
    const int tn = t60::requested_n();
#else
    constexpr int tn = 1;
#endif
    // 60 fps (generated, framegen.h): Vulkan only; one choice with the others (picking another clears it)
    const bool genShown = framegen::available(), gen = genShown && m == 0 && framegen::chosen(), genFixed = framegen::env_override();
    if (radio("30 fps (original)", m == 0 && !gen && tn <= 1)) choose_frame_rate_30();
    for (int r : {40, 60, 90, 120, 240}) {
        ImGui::SameLine();
        char label[16];
        snprintf(label, sizeof label, "%d fps", r);
        if (radio(label, m == 1 && f == r && tn <= 1)) choose_frame_rate(r);
    }
    help(s2::help_of("performance.frame_rate"));
    if (genShown) {
        if (radio("60 fps (generated, experimental)", gen && tn <= 1, !genFixed))
            post_changed([] { logic30(); interp::set_mode(0); framegen::set_chosen(true); });
        help(s2::help_of("performance.frame_rate_generated"));
        if (genFixed) note("Set by WWHD_FRAMEGEN for this start.");
    }
#if WWHD_DECOMP
    if (radio("60 fps (true logic)", tn == 2)) post_changed([] { interp::set_true_logic(2); });
    ImGui::SameLine();
    if (radio("90 fps (true logic)", tn == 3)) post_changed([] { interp::set_true_logic(3); });
    ImGui::SameLine();
    if (radio("120 fps (true logic, experimental)", tn == 4)) post_changed([] { interp::set_true_logic(4); });
    help(s2::help_of("performance.true_logic"));
    if (t60::n_from_env()) note("Set by WWHD_T60_STEPS for this start (not saved).");
#endif
    // the display's refresh rate, and what the chosen rate draws on it (interp::output_fps)
    if (const int hz = interp::display_hz(); hz > 0) {
        const int out = interp::output_fps();
        if (m == 1 && f == 90 && out < f)
            note("Your display: %d Hz%s. 90 fps needs a 90 or 180 Hz display or variable refresh (VRR) at\n"
                 "90 Hz or more: here 90 fps would be shown unevenly, so an even 60 fps is drawn%s.", hz,
                 interp::display_vrr() ? " (VRR, below 90 Hz)" : "", tn == 3 ? " (true logic at 60 steps)" : "");
        else if (m == 1 && f == 90 && interp::display_vrr())
            note("Your display: %d Hz with variable refresh (VRR%s): 90 fps are shown evenly.", hz,
                 interp::display_vrr_overridden() ? ", WWHD_DISPLAY_VRR" : interp::display_vrr_detected() ? ", detected" : ", as you chose");
        else if (m == 1 && f == 40 && !interp::pacing::even_on_display(40, hz))
            note("Your display: %d Hz. 40 fps needs a 40, 80 or 120 Hz screen: here each frame stays on\n"
                 "screen for 1 or 2 refreshes in turn (uneven motion). Choose 30 or 60 fps, or set the\n"
                 "screen to 40, 80 or 120 Hz.", hz);
        else if (m == 1 && out < f)
            note("Your display: %d Hz. %d fps needs a %d Hz display; %d fps are drawn (the display cannot show more).", hz, f, f, out);
        else if (m == 1 && f > hz + 2)
            note("Your display: %d Hz. Frames beyond %d a second are drawn but not shown (presentation without vsync).", hz, hz);
        else
            note("Your display: %d Hz", hz);
    } else if (m == 1 && f > 60) {
        note("Display refresh rate unknown: %d fps are drawn; frames beyond the display's rate are not shown.", f);
    }
}
void r_performance_display_vrr() {
    const int m = interp::mode(), f = interp::fps();
    (void)m, (void)f;
    // 90 fps: FreeSync / G-Sync (Vulkan cannot see them) as the player says (saved: displayVrr); hosts that detect
    // variable refresh (Android's adaptive refresh rate) need no choice
#ifndef __ANDROID__  // (Android detects an adaptive refresh rate itself)
    if (m == 1 && f == 90 && !interp::display_vrr_detected()) {
        bool vrr;
        if (check("My display has variable refresh (FreeSync / G-Sync / Adaptive-Sync)", interp::vrr_chosen(), &vrr,
                  !interp::display_vrr_overridden()))
            post_changed([vrr] { interp::set_vrr_chosen(vrr); });
        help(s2::help_of("performance.display_vrr"));
        if (interp::display_vrr_overridden()) note("Set by WWHD_DISPLAY_VRR for this start.");
    }
#endif
}
void r_performance_keep_speed() {
    const int m = interp::mode();
    if (m == 1) {
        bool paced;
        if (check("Keep game speed (recommended)", interp::paced_interpolation(), &paced, !getenv("WWHD_INTERP_PACED")))
            post_changed([paced] { interp::set_paced_interpolation(paced); });
        help(s2::help_of("performance.keep_speed"));
        if (!interp::paced_interpolation())
            note("Off: if this computer cannot reach %d fps, the whole game slows down (the performance\n"
                 "overlay then shows fewer than 30 logic steps/s). Turn it on to keep the game's speed.", interp::fps());
#if WWHD_DECOMP
        else if (t60::requested_n() > 1)
            note("With true logic: a frame that doesn't fit in time runs as one 30 fps step instead of %d\n"
                 "steps, so the game keeps its speed and that moment is shown at 30 fps.", t60::requested_n());
#endif
    }
}
void r_performance_render_replay() {
#ifdef WWHD_DECOMP_FAST
    // decomp build, fast mode: cheap in-between frames + c2 as one set (cheapib/render_replay.h; saved, read at start)
    {
        static bool renderReplay = cheapib::render_replay::chosen();
        const bool fixed = getenv("WWHD_RENDER_REPLAY") != nullptr;
        bool on;
        if (check("Faster rendering (replays unchanged draws)", renderReplay, &on, !fixed)) {
            renderReplay = on;
            hostui::post([on] { hostui::set("renderReplay", on ? "1" : "0"); });
        }
        help(s2::help_of("performance.render_replay"));
        if (fixed) note("Set by WWHD_RENDER_REPLAY for this start.");
        else if (renderReplay != cheapib::render_replay::chosen()) note("Restart the game to apply.");
        else if (const char* why = cheapib::render_replay::inactive_reason()) note("%s", why);
    }
#endif
}
void r_performance_heat_guard() {
#ifdef __ANDROID__
    // the heat guard exists on Android only (platform/perf_hint.cpp); WWHD_HEAT_GUARD wins and is not saved
    {
        const int hg = heat_guard::choice.load();
        const bool editable = !heat_guard::env_override();
        ImGui::TextUnformatted("Heat guard");
        static const char* const hgNames[] = {"Normal", "Relaxed", "Off"};
        for (int i = heat_guard::kNormal; i <= heat_guard::kOff; i++) {
            ImGui::SameLine();
            char label[24];
            snprintf(label, sizeof label, "%s##heatguard", hgNames[i]);
            if (radio(label, hg == i, editable)) post_changed([i] { heat_guard::choice = i; });
        }
        help(s2::help_of("performance.heat_guard"));
    }
#endif
}
void r_performance_avoid_fastest_cores() {
#ifdef __ANDROID__
    // Android only too (platform/core_choice.cpp, #810); saved as avoidFastestCores, WWHD_AVOID_FASTEST_CORES wins
    {
        bool available = false, on = false;
        const std::string state = core_choice::device_status(available);
        if (check("Keep off the fastest cores", core_choice::chosen(), &on,
                  (available || core_choice::chosen()) && !core_choice::env_override()))
            hostui::post([on] { core_choice::choose(on); hostui::set("avoidFastestCores", on ? "1" : "0"); });
        help(s2::help_of("performance.avoid_fastest_cores"));
        note("%s", state.c_str());
    }
#endif
}
void r_system_uncapped() {
    // debug only, not saved (gx2::uncapped)
    bool unc;
    if (check("Uncapped (debug: the game runs too fast)", gx2::uncapped(), &unc)) hostui::post([unc] { gx2::set_uncapped(unc); });
    help(s2::help_of("system.uncapped"));
}
void r_performance_internal_resolution() {
    static const float scales[] = {1.0f, 1.5f, 2.0f, 3.0f, 5.0f, 6.0f};
    static const char* const names[] = {"1x  (1280x720)",  "1.5x  (1920x1080)", "2x  (2560x1440)",
                                        "3x  (3840x2160)", "5x  (6400x3600)",   "6x  (7680x4320)"};
#ifdef __ANDROID__
    constexpr int kScales = 4;  // (5x and 6x: too much for a phone)
#else
    constexpr int kScales = 6;
#endif
    float cur = hostui::res_scale();
    for (int i = 0; i < kScales; i++) {
        if (i) flow::next(flow::check(names[i]));
        float s = scales[i];
        if (radio(names[i], std::fabs(cur - s) < 0.01f)) choose_res_scale(s);
        if (s > 3.0f) help(s2::help_of("performance.internal_resolution"));
    }
    // the factor drawn, where the chosen one is larger than this graphics card's images (gfx/res_limit.h)
    if (render::g_backend && render::g_backend->drawn_res_scale) {
        const float drawn = render::g_backend->drawn_res_scale();
        if (drawn > 0 && drawn < cur - 0.01f)
            note("Limited to %.3gx: %gx is larger than this graphics card's largest image.", drawn, cur);
    }
}
void r_performance_dynamic_resolution() {
    {
        static const float mins[] = {0.0f, 0.75f, 0.5f};
        static const char* const dnames[] = {"Off##dynres", "Down to 75%##dynres", "Down to 50%##dynres"};
        const float dm = dynres::min_factor();
        for (int i = 0; i < 3; i++) {
            if (i) ImGui::SameLine();
            const float m = mins[i];
            if (radio(dnames[i], std::fabs(dm - m) < 0.01f, !dynres::min_from_env()))
                choose_dynres_min(m);
        }
        help(s2::help_of("performance.dynamic_resolution"));
        if (dynres::on()) note("%s", dynres::status().c_str());
    }

}
void r_performance_grass_distance() {
#ifdef WWHD_HAS_VULKAN
    if (render::g_backend->api == render::Api::Vulkan) {
        static const int dists[] = {0, 4000, 3000, 2000};
        static const char* const gnames[] = {"All (original)##grass", "Far##grass", "Medium##grass", "Near##grass"};
        const int gd = render::grass_distance();
        const bool editable = !getenv("WWHD_GRASS_DISTANCE");
        for (int i = 0; i < 4; i++) {
            if (i) ImGui::SameLine();
            const int d = dists[i];
            if (radio(gnames[i], gd == d, editable)) post_changed([d] { render::set_grass_distance(d); });
        }
        help(s2::help_of("performance.grass_distance"));
    }
#endif
}
void r_picture_fov() {
    float fovPercent=aspect::fov_scale()*100.0f;
    if(ImGui::SliderFloat("Gameplay FOV", &fovPercent,75.0f,250.0f,"%.0f%%",ImGuiSliderFlags_AlwaysClamp))
        hostui::post([fovPercent] { game_settings::set_fov_scale(fovPercent / 100.0f); });  // (game_settings.h, as the item menu's page)
    help(s2::help_of("picture.fov"));
}
void r_picture_aspect() {
    int am = aspect::mode();
    for (const auto i : aspect::kPresets) {
        if (i) flow::next(flow::check(aspect::mode_name(i)));
        if (radio(aspect::mode_name(i), am == i))
            post_changed([i] { aspect::set_mode(i); hostui::set("aspectMode", std::to_string(i)); });
    }
}
void r_game_hud_aspect() {
    {
        const float display = aspect::requested();
        const int hm = aspect::hud_mode();
        // A saved choice from a wider display is inactive here; show Match as the effective choice.
        const bool chosen = aspect::hud_mode_fits(hm, display);
        // "21:9"/"32:9" repeat the Aspect ratio radios above: a scope keeps their IDs apart.
        ImGui::PushID("hudAspect");
        for (const auto i : aspect::kHudPresets) {
            if (i) flow::next(flow::check(aspect::hud_mode_name(i)));
            const bool enabled = aspect::hud_mode_fits(i, display);
            if (radio(aspect::hud_mode_name(i), chosen ? hm == i : i == aspect::kHudMatch, enabled))
                post_changed([i] { aspect::set_hud_mode(i); hostui::set("hudAspectMode", std::to_string(i)); });
        }
        ImGui::PopID();
        help(s2::help_of("game.hud_aspect"));
    }

}
void r_picture_stereo_mode() {
#ifdef WWHD_HAS_VULKAN
    if (render::g_backend->api == render::Api::Vulkan) {
#if WWHD_LEIASR
        const char* modes[] = {"Off", "Half SBS", "Full SBS", "Top and bottom (TAB)", "LeiaSR (glasses-free 3D monitor)"};
#else
        const char* modes[] = {"Off", "Half SBS", "Full SBS", "Top and bottom (TAB)"};
#endif
        int mode = stereo::requestedMode.load();
        if (ImGui::Combo("3D output", &mode, modes, int(std::size(modes))))
            post_changed([mode] { stereo::set_mode(mode); hostui::set("stereoMode", std::to_string(mode)); });
#if WWHD_LEIASR
        if (mode == stereo::LeiaSR) {
            if (const char* text = leiasr::status_text(); *text) note("%s", text);
            help(s2::help_of("picture.leiasr"));
        }
#endif
    }
#endif
}
void r_picture_stereo_depth() {
#ifdef WWHD_HAS_VULKAN
    if (render::g_backend->api == render::Api::Vulkan) {
        float depth = stereo::requestedDepth.load();
        if (ImGui::SliderFloat("3D depth", &depth, 0.0f, 5.0f, "%.2fx", ImGuiSliderFlags_AlwaysClamp))
            post_changed([depth] { stereo::set_depth(depth); hostui::set("stereoDepth", std::to_string(depth)); });
    }
#endif
}
void r_picture_stereo_convergence() {
#ifdef WWHD_HAS_VULKAN
    if (render::g_backend->api == render::Api::Vulkan) {
        float convergence = stereo::requestedConvergence.load();
        if (ImGui::SliderFloat("Convergence", &convergence, 10.0f, 10000.0f, "%.0f", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp))
            post_changed([convergence] { stereo::set_convergence(convergence); hostui::set("stereoConvergence", std::to_string(convergence)); });
    }
#endif
}
void r_picture_stereo_swap() {
#ifdef WWHD_HAS_VULKAN
    if (render::g_backend->api == render::Api::Vulkan) {
        bool swap = stereo::requestedSwap.load();
        if (ImGui::Checkbox("Swap eyes", &swap))
            post_changed([swap] { stereo::requestedSwap = swap; hostui::set("stereoSwap", swap ? "1" : "0"); });
        help(s2::help_of("picture.stereo_swap"));
    }
#endif
}
#if defined(WWHD_HAS_VULKAN) && defined(WWHD_HDR_OUTPUT)
static void hdr_slider(const char* label,const char* key,std::atomic<float>& setting,float lo,float hi,const char* fmt) {
    float v=setting.load();ImGui::SetNextItemWidth(260);
    if(ImGui::SliderFloat(label,&v,lo,hi,fmt,ImGuiSliderFlags_AlwaysClamp)) {
        auto* dst=&setting;
        post_changed([dst,v,lo,hi,key] {hdr::set(*dst,v,lo,hi);hostui::set(key,std::to_string(v));});
    }
}
#endif
void r_picture_hdr() {
#if defined(WWHD_HAS_VULKAN) && defined(WWHD_HDR_OUTPUT)
    if(render::vulkan()) {
        note("HDR expands the game's SDR picture; it cannot recover clipped lighting. Highlight expansion controls the HDR effect. For an SDR comparison, use Gamma 2.2, exposure 0 and highlight expansion 0. SDR screenshots remain SDR.");
        // On XWayland the saved HDR choice applies from the next start (it falls back to SDR now).
        const bool restart=hdr::waylandAfterRestart.load();
        const bool chosen=hdr::enabled.load()||(restart&&hdr::fellBackToSdr.load());
        if(radio("SDR",!chosen))post_changed([] {hdr::enabled=false;hdr::fellBackToSdr=false;hostui::set("hdrEnabled","0");});
        ImGui::SameLine();
        // Report the active swapchain; Auto prefers scRGB (backend.cpp make_swapchain).
        const bool pq=hdr::enabled.load()?hdr::pqOutput.load():!hdr::scrgbSupported.load()&&hdr::pqSupported.load();
        const bool display=hdr::displayEnabled.load(),formatOk=hdr::formatSupported.load();
        if(radio(restart?"HDR (after restart)":pq?"HDR (HDR10 PQ)":"HDR (scRGB)",chosen,
                 restart||hdr::selectable(hdr::kWindowsHost,display,formatOk)))
            post_changed([] {hdr::enabled=true;hdr::fellBackToSdr=false;hostui::set("hdrEnabled","1");});
        if(restart)note("The game is running through XWayland, which has no HDR. Choose HDR and restart the game to use Wayland.");
        else {
            if(hdr::fellBackToSdr.load())note("HDR is unavailable on this display. Using SDR output.");
#ifdef _WIN32
            // Issue #593: Windows' own HDR state for this window's monitor (DXGI), not SDL's flag. HDR stays
            // selectable whenever the GPU offers an HDR format; Windows shows it as SDR until HDR is on.
            switch(hdr::availability_note(display,formatOk)) {
            case hdr::Note::NoFormat: note("Your GPU driver offers neither scRGB nor HDR10 output for this window, so HDR can't be chosen."); break;
            case hdr::Note::DisplayOff:
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.80f, 0.35f, 1.0f));
                ImGui::TextWrapped("Windows reports HDR off for the display this window is on. You can still choose HDR, but it "
                                   "will look like SDR until \"Use HDR\" is turned on for this display in Settings > System > Display.");
                ImGui::PopStyleColor();
                break;
            case hdr::Note::None: break;
            }
#else
            if(!hdr::displayEnabled.load())note("Enable HDR in your compositor for the display containing this window.");
            else if(!hdr::formatSupported.load())note("This Vulkan surface supports neither scRGB nor HDR10 PQ output.");
#endif
        }
        auto slider=hdr_slider;
        if(hdr::enabled.load() && hdr::format.load()!=0 &&
           ((hdr::format.load()==1 && hdr::pqOutput.load()) || (hdr::format.load()==2 && !hdr::pqOutput.load())))
            note(hdr::pqOutput.load()?"scRGB is unavailable on this surface. Using HDR10 (PQ).":"HDR10 (PQ) is unavailable on this surface. Using scRGB.");
        ImGui::BeginDisabled(!hdr::enabled.load());
        int curve=hdr::sdrCurve.load();
        if(combo("SDR curve in HDR",&curve,"Gamma 2.2\0Gamma 2.4\0sRGB\0"))
            post_changed([curve] {hdr::sdrCurve=curve;hostui::set("hdrSdrCurve",std::to_string(curve));});
        help(s2::help_of("picture.hdr_sdr_curve"));
        int format=hdr::format.load();
        if(combo("HDR format",&format,"Auto\0scRGB\0HDR10 (PQ)\0"))
            post_changed([format] {hdr::format=format;hostui::set("hdrFormat",std::to_string(format));});
        help(s2::help_of("picture.hdr_format"));
        slider("Paper white","hdrPaperWhite",hdr::paperWhite,80,500,"%.0f nits");
        help(s2::help_of("picture.hdr_paper_white"));
        bool autoPeak=hdr::peakAuto.load();
        if(ImGui::Checkbox("Automatic peak brightness",&autoPeak))
            post_changed([autoPeak] {hdr::peakAuto=autoPeak;hostui::set("hdrPeakAuto",autoPeak?"1":"0");});
        help(s2::help_of("picture.hdr_peak_auto"));
        if(autoPeak) {
            ImGui::Text("Peak brightness: %.0f nits",hdr::parameters().peak);
            if(!hdr::valid_automatic_peak(hdr::paperWhite.load(),hdr::headroom.load()))
#ifdef _WIN32
                note("The display reports no peak brightness above the Windows SDR content brightness. Auto uses "
                     "1025 nits; disable Auto to set Peak manually.");
#else
                note("HDR headroom is unavailable. Auto uses 1025 nits; disable Auto to set Peak manually.");
#endif
        }
        else {
            slider("Peak brightness","hdrPeak",hdr::peak,200,4000,"%.0f nits");
            help(s2::help_of("picture.hdr_peak"));
        }
        slider("Exposure","hdrExposure",hdr::exposure,-3,3,"%+.2f EV");
        help(s2::help_of("picture.hdr_exposure"));
        slider("Highlight expansion","hdrHighlights",hdr::highlights,0,1,"%.2f");
        help(s2::help_of("picture.hdr_highlights"));
        ImGui::EndDisabled();
    }
#endif
}
void r_system_menu_brightness() {
#if defined(WWHD_HAS_VULKAN) && defined(WWHD_HDR_OUTPUT)
    if(render::vulkan()) {
        ImGui::BeginDisabled(!hdr::enabled.load());
        hdr_slider("Settings menu brightness","hdrMenuWhite",hdr::menuWhite,80,500,"%.0f nits");
        help(s2::help_of("system.menu_brightness"));
        ImGui::EndDisabled();
    }
#endif
}
void r_picture_bloom() {
    float bloom = render::bloom_strength() * 100.0f;
    ImGui::SetNextItemWidth(260);
    if (ImGui::SliderFloat("Bloom strength", &bloom, 0.0f, 200.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp))
        post_changed([bloom] { render::set_bloom_strength(bloom / 100.0f); });
    flow::next(flow::button("Off##bloom"));
    if (ImGui::Button("Off##bloom")) post_changed([] { render::set_bloom_strength(0.0f); });
    flow::next(flow::button("Default##bloom"));
    if (ImGui::Button("Default##bloom")) post_changed([] { render::set_bloom_strength(1.0f); });
    help(s2::help_of("picture.bloom"));
}
void r_picture_depth_of_field() {
    bool v;
    if (check("Depth of field", render::depth_of_field(), &v)) post_changed([v] { render::set_depth_of_field(v); });
    help(s2::help_of("picture.depth_of_field"));
}
void r_picture_horizon_haze() {
    float haze = render::horizon_haze() * 100.0f;
    ImGui::SetNextItemWidth(260);
    if (ImGui::SliderFloat("Horizon haze", &haze, 0.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp))
        post_changed([haze] { render::set_horizon_haze(haze / 100.0f); });
    flow::next(flow::button("Default##haze"));
    if (ImGui::Button("Default##haze")) post_changed([] { render::set_horizon_haze(1.0f); });
    help(s2::help_of("picture.horizon_haze"));
}
void r_picture_cloud_style() {
    static const char* const cloudStyles[] = {"Clouds: original", "Toon clouds (Lite)", "Toon clouds (High)"};
    for (int i = 0; i < 3; i++) {
        if (i) flow::next(flow::check(cloudStyles[i]));
        if (radio(cloudStyles[i], render::cloud_style() == i)) post_changed([i] { render::set_cloud_style(i); });
    }
    help(s2::help_of("picture.cloud_style"));
}
void r_picture_cloud_shadows() {
    bool v;
    if (check("Cloud shadows", render::cloud_shadows(), &v)) post_changed([v] { render::set_cloud_shadows(v); });
    help(s2::help_of("picture.cloud_shadows"));
}
void r_picture_ao() {
    const bool ao_ok = render::feature_available(render::kFeatureAO);
    static const char* const ao[] = {"AO: original", "AO: centre fix", "AO: centre + noise fix"};
    for (int i = 0; i < 3; i++) {
        if (i) flow::next(flow::check(ao[i]));
        if (radio(ao[i], render::ao_mode() == i, ao_ok)) post_changed([i] { render::set_ao_mode(i); });
    }
}
void r_picture_ao_hires() {
    bool v;
    if (check("Full-size occlusion depth", render::ao_hires(), &v, render::feature_available(render::kFeatureAOHires)))
        post_changed([v] { render::set_ao_hires(v); });
}
void r_picture_full_light() {
    bool v;
    flow::next(flow::check("Full-size torchlight"), 30);
    if (check("Full-size torchlight", render::full_light(), &v)) post_changed([v] { render::set_full_light(v); });
    help(s2::help_of("picture.full_light"));
}
void r_picture_shadow_blur() {
    // the sun shadow's softening at outlines: the game's blur, depth-aware both ways, or Hybrid
    // (render::shadow_edges, render::shadow_rims)
    {
        static const char* const blur[] = {"Original", "Depth-aware", "Hybrid"};
        static const char* const blurHelp[] = {
            "The game's own shadow blur, with a halo on both sides of an outline: outer (on the background behind "
            "an object) and inner (on the object's own edge).",
            "Blurs each surface only with itself: no halos. Shading stops exactly at outlines, a little flatter on "
            "characters. Costs extra GPU time and VRAM (about 83 MB at 3x, 150 MB at 4x), and switching on compiles "
            "new pipelines the first time. (Vulkan)",
            "No outer halo on backgrounds behind objects, while keeping the original inner shadow softening and "
            "rounded character shading. Costs extra GPU time and VRAM (about 120 MB at 3x, 205 MB at 4x), and "
            "switching on compiles new pipelines the first time. (Vulkan)"};
        const char* label = "Shadow blur";
        // Vulkan only: off on the Metal renderer (a disabled combo never opens, so its popup is never inside)
        const bool blurOk = render::feature_available(render::kFeatureShadowBlur);
        const int mode = !blurOk || !render::shadow_edges() ? 0 : render::shadow_rims() ? 2 : 1;
        flow::next(flow::labeled(200, label), 30);
        ImGui::SetNextItemWidth(200);
        ImGui::BeginDisabled(!blurOk);
        if (!blurOk) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        const bool open = ImGui::BeginCombo(label, blur[mode]);
        if (!blurOk) ImGui::PopStyleColor();
        ImGui::EndDisabled();
        if (open) {
            for (int i = 0; i < 3; i++) {
                if (selectable(blur[i], i == mode) && i != mode)
                    post_changed([i] {
                        if (i) render::set_shadow_rims(i == 2);
                        render::set_shadow_edges(i != 0);
                    });
                help(blurHelp[i]);
                if (i == mode) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        help(blurHelp[mode]);
    }
}
void r_picture_aniso() {
    bool v;
    flow::next(flow::check("16x anisotropic filtering"), 30);
    if (check("16x anisotropic filtering", render::aniso(), &v, render::feature_available(render::kFeatureAniso)))
        post_changed([v] { render::set_aniso(v); });
}
void r_picture_aa() {
    {  // Anti-aliasing (#1033, #1056; gfx/aa_choice.h): Original, Off, FXAA, SMAA or Temporal
        const int mode = render::aa_mode();
        flow::next(flow::check("Anti-aliasing"), 30);
        ImGui::SetNextItemWidth(160);
        if (ImGui::BeginCombo("Anti-aliasing", render::aa::name(mode))) {
            for (int i = 0; i < render::kAaModes; i++) {
                const int m = render::aa::kShown[i];
                if ((m != render::kAaFxaa || render::feature_available(render::kFeatureFXAA)) &&
                    (m != render::kAaSmaa || render::feature_available(render::kFeatureSMAA)) &&
                    (m != render::kAaTemporal || render::feature_available(render::kFeatureTAA)) &&
                    ImGui::Selectable(render::aa::kShownNames[i], m == mode))
                    post_changed([m] { render::set_aa_mode(m); });
            }
            ImGui::EndCombo();
        }
        help(s2::help_of("picture.aa"));
    }
}
void r_picture_sharpen() {
    // sharpening and colour saturation (#746, gfx/post_color.h): the 3D picture before the HUD, after FXAA
    float sharpen = render::sharpen() * 100.0f;
    ImGui::SetNextItemWidth(260);
    if (ImGui::SliderFloat("Sharpening (CAS)", &sharpen, 0.0f, 100.0f, sharpen < 0.5f ? "Off" : "%.0f%%", ImGuiSliderFlags_AlwaysClamp))
        post_changed([sharpen] { render::set_sharpen(sharpen / 100.0f); });
    flow::next(flow::button("Off##sharpen"));
    if (ImGui::Button("Off##sharpen")) post_changed([] { render::set_sharpen(0.0f); });
    flow::next(flow::button("50%##sharpen"));
    if (ImGui::Button("50%##sharpen")) post_changed([] { render::set_sharpen(0.5f); });
    help(s2::help_of("picture.sharpen"));
}
void r_picture_vibrance() {
    float vibrance = render::vibrance() * 100.0f;
    ImGui::SetNextItemWidth(260);
    if (ImGui::SliderFloat("Colour saturation", &vibrance, 0.0f, post_color::kMaxVibrance * 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp))
        post_changed([vibrance] { render::set_vibrance(vibrance / 100.0f); });
    flow::next(flow::button("Original##vibrance"));
    if (ImGui::Button("Original##vibrance")) post_changed([] { render::set_vibrance(1.0f); });
    flow::next(flow::button("Vivid##vibrance"));
    if (ImGui::Button("Vivid##vibrance")) post_changed([] { render::set_vibrance(post_color::kVivid); });
    help(s2::help_of("picture.vibrance"));
}
void r_picture_sharp_text() {
    bool v;
    flow::next(flow::check("Sharper text"), 30);
    if (check("Sharper text", render::sharp_text(), &v)) post_changed([v] { render::set_sharp_text(v); });
    help(s2::help_of("picture.sharp_text"));
}
void r_performance_shader_compile() {
    // background_shaders.h: what a draw does while its shader compiles (off / fast)
    {
        static const char* const names[] = {"Shader compile: Off (exact)", "Fast (not exact)"};
        static const char* const tips[] = {
            "Default. Frames wait for their shaders, so pictures are complete, but a first visit to a place can "
            "stutter. (Metal waits up to 25 ms per frame, then leaves that object out for a moment.)",
            "Fast: smoother first visits, objects, shadows or effects may be missing for a moment. Anything the "
            "game reads back or keeps (photos, snapshots) still waits."};
        const bool env = bgshaders::env_override() != nullptr;
        const bgshaders::Level shown = env ? bgshaders::level() : bgshaders::requested();
        for (int i = 0; i < bgshaders::kLevels; i++) {
            if (i) flow::next(flow::check(names[i]));
            if (radio(names[i], shown == i, !env)) choose_shader_compile(bgshaders::Level(i));
            help(tips[i]);
        }
        if (env) note("WWHD_BG_SHADERS=%s is set for this start and takes precedence.", bgshaders::env_override());
    }
}
void r_performance_gpu() {
#if defined(WWHD_HAS_VULKAN) && !defined(__ANDROID__)
    if (render::vulkan()) {
        const bool env = gfxvk::device_from_env();
        if (radio("Automatic", gfxvk::device_setting().empty(), !env))
            post_changed([] { gfxvk::set_device_setting(""); });
        for (size_t i = 0; i < gfxvk::device_inventory.size(); ++i) {
            const auto& gpu = gfxvk::device_inventory[i];
            ImGui::PushID(int(i));
            const auto label = gpu.name + " (" + gpu.type + ")";
            if (radio(label.c_str(), gfxvk::device_setting() == gpu.identity, !env && gpu.usable())) {
                const auto identity = gpu.identity;
                post_changed([identity] { gfxvk::set_device_setting(identity); });
            }
            if (!gpu.usable()) note("%s", gpu.unavailable.c_str());
            ImGui::PopID();
        }
        note("GPU changes apply after a restart. Currently using %s.", gfxvk::active_device.c_str());
#ifndef _WIN32
        if (ImGui::Button("Restart now##gpu")) hostui::post([] { render::restart(); });
#endif
        if (env) note("WWHD_VK_DEVICE=%s takes precedence for this start.", getenv("WWHD_VK_DEVICE"));
        if (!gfxvk::device_fallback.empty()) note("%s", gfxvk::device_fallback.c_str());
    }
#endif
}
void r_performance_present_mode() {
#ifdef WWHD_HAS_VULKAN
    {
        const bool vk = render::vulkan(), env = gfxvk::present_mode_from_env();
        static const char* const names[] = {"Vsync (smooth)", "Low latency", "Off (may tear)"};
        static const char* const tips[] = {"FIFO: every frame waits for the display's refresh; no tearing (default)",
                                           "MAILBOX: the newest finished frame is shown at the next refresh; no tearing, less delay",
                                           "IMMEDIATE: frames are shown at once; lowest delay, may tear"};
        // the mode in use: the setting, or vsync when this driver does not offer it
        const int in_use = gfxvk::present_mode_offered(gfxvk::present_mode()) ? gfxvk::present_mode() : gfxvk::kPresentFifo;
        for (int i = 0; i < gfxvk::kPresentModes; i++) {
            if (i) ImGui::SameLine();
            const bool offered = gfxvk::present_mode_offered(i);
            if (radio(names[i], in_use == i, vk && !env && offered)) post_changed([i] { gfxvk::set_present_mode(i); });
            if (vk && !offered) help("not offered by this driver");
            else help(tips[i]);
        }
        if (!vk) note("Used by the Vulkan renderer only (Metal always presents with vsync).");
        else if (env) note("WWHD_VK_PRESENT_MODE=%s is set for this start and takes precedence.", getenv("WWHD_VK_PRESENT_MODE"));
        else {
            std::string missing;
            for (int i = 1; i < gfxvk::kPresentModes; i++)
                if (!gfxvk::present_mode_offered(i)) missing += std::string(missing.empty() ? "" : ", ") + names[i];
            if (!missing.empty()) note("Not offered by this driver: %s.", missing.c_str());
        }
    }
#else
    ImGui::BeginDisabled();
    radio("Vsync (smooth)", true);
    ImGui::EndDisabled();
    note("This build has no Vulkan renderer.");
#endif
}
void r_performance_overlay() {
    {
        int mode = int(perf_mode());
        if (combo("Performance overlay", &mode, "Off\0Minimal (one line: fps, frame time)\0Full\0"))
            set_perf_mode(PerfOverlay(mode));
        help(s2::help_of("performance.overlay"));
    }
}
void r_performance_reset_averages() {
    if (ImGui::Button("Reset performance averages")) { g_average.reset(); perf::reset(); interp::reset_display_hz_seen(); }
}
void r_performance_profiling() {
    bool v;
    // the render-thread profiler (render_prof.h): its report is the detailed part of the performance report
    if (check("Detailed performance profiling", rprof::requested(), &v, !rprof::env_override())) {
        rprof::set_requested(v);  // applied at the next frame
        hostui::post([v] { hostui::set(rprof::kSettingKey, v ? "1" : "0"); });
    }
    if (rprof::env_override()) note("WWHD_PROFILE=%s is set for this start and takes precedence.", rprof::env_override());
    else help(s2::help_of("performance.profiling"));
}
void r_performance_copy_report() {
    // the render-thread profiler's latest report (render_prof.h), for performance bug reports
    if (ext::features().clipboard) {
        static double copiedAt = -10;
        if (ImGui::Button("Copy performance report")) {
            std::string report = performance_report();
            hostui::post([report] { hostui::set_clipboard(report); });
            copiedAt = ImGui::GetTime();
        }
        if (ImGui::GetTime() - copiedAt < 2.0) {
            ImGui::SameLine();
            ImGui::TextDisabled("Copied");
        }
        help(s2::help_of("performance.copy_report"));
    }
}
void r_performance_record_worker() {
#ifdef WWHD_HAS_VULKAN
    bool v;
    // Vulkan commands recorded and submitted on a worker thread (gfx/vulkan/record_worker.h)
#ifdef WWHD_VK_SMOOTH
    // (on for phones and the Steam Deck, gfx/vulkan/smooth_defaults.h)
    static const bool recordWorkerDefault = gfxvk::smooth_defaults::record_worker();
#else
    constexpr bool recordWorkerDefault = false;  // gfx/vulkan/record_worker.h record_worker_default()
#endif
    static bool recordWorker = [] { std::string value; return hostui::get("vkRecordWorker", value) ? value == "1" : recordWorkerDefault; }();
    if (check("Record graphics on a second thread", recordWorker, &v, !getenv("WWHD_VK_RECORD_WORKER"))) {
        recordWorker = v;
        hostui::post([v] { hostui::set("vkRecordWorker", v ? "1" : "0"); });
    }
#ifdef WWHD_VK_SMOOTH
    help(recordWorkerDefault
         ? "Applies after restarting the game. Hands the graphics work to a second CPU thread, which raises the "
           "frame rate on this device. Uses a little more CPU and battery. On by default here."
         : s2::help_of("performance.record_worker"));
    // Smooth frame pacing (gfx/vulkan/smooth_defaults.h, display_timing.h): phones and the Steam Deck
    if (gfxvk::smooth_defaults::device()) {
        static bool smoothPacing = [] { std::string value; return !hostui::get("vkSmoothPacing", value) || value != "0"; }();
        if (check("Smooth frame pacing", smoothPacing, &v, !getenv("WWHD_VK_DISPLAY_PACING"))) {
            smoothPacing = v;
            hostui::post([v] { hostui::set("vkSmoothPacing", v ? "1" : "0"); });
        }
        help(s2::help_of("performance.smooth_pacing"));
    }
#else
    help(s2::help_of("performance.record_worker"));
#endif
#endif
}
void r_system_vertex_fallback() {
#ifdef WWHD_HAS_VULKAN
    bool v;
    static bool forceVertexFallback = [] { std::string value; return hostui::get("vkVertexFallback", value) && value == "1"; }();
    if (check("Force RGB vertex fallback", forceVertexFallback, &v, !getenv("WWHD_VK_VERTEX_FALLBACK"))) {
        forceVertexFallback = v;
        hostui::post([v] { hostui::set("vkVertexFallback", v ? "1" : "0"); });
    }
    help(s2::help_of("system.vertex_fallback"));
#endif
}
void r_system_cpu_vertices() {
#ifdef WWHD_HAS_VULKAN
    bool v;
    // issue #207 driver troubleshooting (gfx/vulkan/vertex_format_policy.h VertexDiagnostics)
    struct Diagnostic { const char* label; const char* key; const char* env; const char* tip; };
    static const Diagnostic diagnostics[] = {
        {"Convert vertices on the CPU", "vkCpuVertices", "WWHD_VK_CPU_VERTICES",
         "Applies after restarting the game. Byte swap and format conversion of the game's vertices run on the "
         "CPU instead of the vertex shader (slower; for driver troubleshooting)."},
        {"Full precision in shaders", "vkFullPrecision", "WWHD_VK_FULL_PRECISION", s2::help_of("system.full_precision")},
        {"No vertex reuse", "vkNoVertexReuse", "WWHD_VK_NO_VERTEX_REUSE", s2::help_of("system.no_vertex_reuse")},
    };
    static bool diagnosticOn[3] = {};
    static bool diagnosticRead = false;
    if (!diagnosticRead) {
        diagnosticRead = true;
        for (int i = 0; i < 3; ++i) { std::string value; diagnosticOn[i] = hostui::get(diagnostics[i].key, value) && value == "1"; }
    }
    static int cpuMode = [] { std::string value; hostui::get("vkCpuVertices", value);
        return value == "1" ? 1 : value == "0" ? 2 : 0; }();
    ImGui::BeginDisabled(getenv("WWHD_VK_CPU_VERTICES") != nullptr);
    if (ImGui::Combo("Convert vertices on the CPU", &cpuMode, "Automatic\0On (all)\0Off\0")) {
        const std::string value = cpuMode == 1 ? "1" : cpuMode == 2 ? "0" : "auto";
        hostui::post([value] { hostui::set("vkCpuVertices", value); });
    }
    ImGui::EndDisabled();
    help(s2::help_of("system.cpu_vertices"));
    if (ImGui::TreeNode("Vertex conversion diagnostics")) {
        static int cpuClass = [] { std::string value; hostui::get("vkCpuVertexClasses", value);
            const char* names[] = {"", "none", "swap16", "swap32", "snorm", "scaled", "3comp", "unaligned", "integer", "unorm", "all"};
            for (int i = 0; i < 11; ++i) if (value == names[i]) return i;
            return 0; }();
        ImGui::BeginDisabled(cpuMode != 0 || getenv("WWHD_VK_CPU_VERTICES") || getenv("WWHD_VK_CPU_VERTEX_CLASSES"));
        if (ImGui::Combo("CPU conversion class", &cpuClass,
            "Driver default\0None\0Swap16\0Swap32\0SNORM\0Scaled integers\0Three components\0Unaligned offset\0Integer\0UNORM\0All\0")) {
            const char* names[] = {"", "none", "swap16", "swap32", "snorm", "scaled", "3comp", "unaligned", "integer", "unorm", "all"};
            const std::string value = names[cpuClass];
            hostui::post([value] { hostui::set("vkCpuVertexClasses", value); });
        }
        ImGui::EndDisabled();
        help(s2::help_of("system.cpu_vertex_class"));
        ImGui::TreePop();
    }
    for (int i = 1; i < 3; ++i) {
        if (check(diagnostics[i].label, diagnosticOn[i], &v, !getenv(diagnostics[i].env))) {
            diagnosticOn[i] = v;
            const char* key = diagnostics[i].key;
            hostui::post([key, v] { hostui::set(key, v ? "1" : "0"); });
        }
        help(diagnostics[i].tip);
    }
#endif
}
void r_system_share_log() {
#ifdef __ANDROID__
    // off at every start: the save files go along only when the player ticks it for this share
    static bool share_saves = false;
    const bool saves = share_saves;
    if (ImGui::Button("Share log")) hostui::post([saves] {
        auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!env || !activity) return;
        auto cls = env->GetObjectClass(activity);
        auto method = env->GetMethodID(cls, "shareLogWithSaves", "(Z)V");
        if (method) env->CallVoidMethod(activity, method, jboolean(saves));
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->DeleteLocalRef(cls);
        env->DeleteLocalRef(activity);
    });
    check("Include my save files", share_saves, &share_saves);
    help(s2::help_of("system.share_saves"));
#endif
}
void r_system_log_file() {
    bool v;
    // read once at start-up (main.cpp start_log_file); WWHD_LOG_FILE decides when set
    static bool logFile = [] { std::string v;
#ifdef __ANDROID__
        return !hostui::get("logFile", v) || v != "0";
#else
        return hostui::get("logFile", v) && v == "1";
#endif
    }();
    if (check("Write a log file", logFile, &v, !getenv("WWHD_LOG_FILE"))) {
        logFile = v;
        hostui::post([v] { hostui::set("logFile", v ? "1" : "0"); });
    }
#ifdef __ANDROID__
    help(s2::help_of("system.log_file"));
#else
    help(s2::help_of("system.log_file"));
#endif
}

void tab_graphics() {
    if (!render::platform()) {
        heading("Shader cache");
        r_performance_shader_rebuild();
        r_performance_shader_template();
    }
#ifdef __ANDROID__
    heading("GPU driver (Snapdragon / Adreno)");
    r_performance_gpu_driver();
#endif
    if (render::can_choose()) heading("Renderer (takes effect after a restart)");
    r_performance_renderer();
    heading("Frame rate");
    r_performance_frame_rate();
    r_performance_display_vrr();
    r_performance_keep_speed();
    r_performance_render_replay();
    r_performance_heat_guard();
    r_performance_avoid_fastest_cores();
    r_system_uncapped();
    heading("Internal resolution");
    r_performance_internal_resolution();
    heading("Dynamic resolution");
    r_performance_dynamic_resolution();
    if (vk_backend()) heading("Grass draw distance");
    r_performance_grass_distance();
    r_picture_fov();
    heading("Aspect ratio");
    r_picture_aspect();
    heading("Constrain HUD to aspect ratio");
    r_game_hud_aspect();
    if (vk_backend()) heading("Stereoscopic 3D (experimental)");
    r_picture_stereo_mode();
    r_picture_stereo_depth();
    r_picture_stereo_convergence();
    r_picture_stereo_swap();
#if defined(WWHD_HAS_VULKAN) && defined(WWHD_HDR_OUTPUT)
    if (render::vulkan()) heading("HDR output");
#endif
    r_picture_hdr();
    r_system_menu_brightness();
    heading("Effects");
    r_picture_bloom();
    r_picture_depth_of_field();
    r_picture_horizon_haze();
    r_picture_cloud_style();
    r_picture_cloud_shadows();
    r_picture_ao();
    r_picture_ao_hires();
    r_picture_full_light();
    r_picture_shadow_blur();
    r_picture_aniso();
    r_picture_aa();
    r_picture_sharpen();
    r_picture_vibrance();
    r_picture_sharp_text();
    r_performance_shader_compile();
#if defined(WWHD_HAS_VULKAN) && !defined(__ANDROID__)
    if (render::vulkan()) heading("GPU (Vulkan)");
#endif
    r_performance_gpu();
    heading("Presentation (Vulkan)");
    r_performance_present_mode();
    heading("Overlay");
    r_performance_overlay();
    r_performance_reset_averages();
    r_performance_profiling();
    r_performance_copy_report();
#ifdef WWHD_HAS_VULKAN
    heading("Advanced");
#endif
    r_performance_record_worker();
    r_system_vertex_fallback();
    r_system_cpu_vertices();
    heading("Bug reports");
    r_system_share_log();
    r_system_log_file();
}

// Both previews use the exact same geometry as the host compositor.
static gfx::Box pip_tv_box() {
    float x = 0, y = 0, w = 1, h = 1;
    gfx::main_picture(&x, &y, &w, &h);
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    return {x * ds.x, y * ds.y, w * ds.x, h * ds.y};
}
// Dragging and the D-pad place the picture freely (#221): passing over a preset never catches it.
static void pip_move(gfx::Box tv, float x, float y) {
    gfx::pip_set_position(gfx::pip_place(tv, gfx::g_drc_aspect, gfx::g_pip_size, x, y));
}
// The nine preset targets in the diagram: large enough to see and to hit with a finger.
static float pip_target_radius() { return std::max(7.0f, ImGui::GetFontSize() * 0.5f); }
static void pip_diagram() {
    const gfx::Box screen = pip_tv_box();
    const float w = std::min(320.0f, ImGui::GetContentRegionAvail().x);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const gfx::Box tv{origin.x, origin.y, w, w * screen.h / screen.w};
    ImGui::InvisibleButton("Placement diagram", ImVec2(tv.w, tv.h), ImGuiButtonFlags_EnableNav);
    const bool active = ImGui::IsItemActive(), focused = ImGui::IsItemFocused();
    auto b = gfx::pip_box(tv, gfx::g_drc_aspect, gfx::g_pip_size, gfx::pip_position());
    const float radius = pip_target_radius();
    // A press only becomes a drag once the pointer moves past ImGui's drag threshold. A press that is
    // released without dragging is a click/tap: on a preset target it snaps there, elsewhere outside the
    // picture it moves the picture's centre to that point.
    static ImVec2 offset;
    static bool pointer = false, dragged = false, grabbed = false;
    // Like a slider (#1095): A / Enter on the focused diagram starts moving the picture with the D-pad / arrow
    // keys, A again or B / Esc finishes; otherwise the D-pad moves on through the page as everywhere else.
    static bool editing = false;
    static int drawn = -1;
    if (drawn != ImGui::GetFrameCount() - 1)
        editing = false;  // (the diagram was not drawn last frame: another tab, the menu closed)
    drawn = ImGui::GetFrameCount();
    if (ImGui::IsItemActivated()) {
        pointer = ImGui::GetCurrentContext()->ActiveIdSource == ImGuiInputSource_Mouse;
        if (!pointer)
            editing = !editing;
        dragged = false;
        const ImVec2 m = ImGui::GetIO().MousePos;
        grabbed = m.x >= b.x && m.x <= b.x + b.w && m.y >= b.y && m.y <= b.y + b.h;
        offset = grabbed ? ImVec2(m.x - b.x - b.w / 2, m.y - b.y - b.h / 2) : ImVec2(0, 0);
    }
    if (active && pointer && ImGui::IsMouseDown(0) && ImGui::IsMouseDragging(0))
        dragged = true;
    if (active && pointer && dragged) {
        const auto m = ImGui::GetIO().MousePos;
        pip_move(tv, (m.x - offset.x - tv.x) / tv.w, (m.y - offset.y - tv.y) / tv.h);
    }
    if (ImGui::IsItemDeactivated()) {
        if (pointer && !dragged) {
            const ImVec2 m = ImGui::GetIO().MouseClickedPos[0];
            const int a = gfx::pip_target_at(tv, m.x, m.y, radius * 1.5f);
            if (a >= 0)
                gfx::pip_set_position({a, gfx::g_pip_x, gfx::g_pip_y});
            else if (!grabbed)
                pip_move(tv, (m.x - tv.x) / tv.w, (m.y - tv.y) / tv.h);
        }
        pointer = dragged = false;
        hostui::post([] { hostui::save_pip_position(); });
    }
    if (!focused)
        editing = false;
    if (editing) {
        // B / Esc finish moving instead of leaving the page or closing the menu (g_pad_b_used; key() hands Esc
        // to Dear ImGui while g_pip_editing)
        const bool finish = ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false, ImGui::GetItemID()) ||
                            ImGui::IsKeyPressed(ImGuiKey_Escape, false, ImGui::GetItemID()) ||
                            navigation_pressed(input_map::menu_input(input_map::kB));
        if (finish) {
            editing = false;
            g_pad_b_used = true;
        }
    }
    g_pip_editing_frame = editing;
    if (editing) {
        for (auto key :
             {ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown,
              ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow,
              ImGuiKey_GamepadFaceRight, ImGuiKey_Escape})
            ImGui::SetKeyOwner(key, ImGui::GetItemID(), ImGuiInputFlags_LockThisFrame);
        auto pressed = [](ImGuiKey key) {
            return ImGui::IsKeyPressed(key, ImGuiInputFlags_Repeat, ImGui::GetItemID());
        };
        float dx = 0, dy = 0;
        if (pressed(ImGuiKey_GamepadDpadLeft) || pressed(ImGuiKey_LeftArrow))
            dx = -0.01f;
        if (pressed(ImGuiKey_GamepadDpadRight) || pressed(ImGuiKey_RightArrow))
            dx = 0.01f;
        if (pressed(ImGuiKey_GamepadDpadUp) || pressed(ImGuiKey_UpArrow))
            dy = -0.01f;
        if (pressed(ImGuiKey_GamepadDpadDown) || pressed(ImGuiKey_DownArrow))
            dy = 0.01f;
        if (dx || dy) {
            pip_move(tv, (b.x - tv.x + b.w / 2) / tv.w + dx, (b.y - tv.y + b.h / 2) / tv.h + dy);
            hostui::post([] { hostui::save_pip_position(); });
        }
    }
    b = gfx::pip_box(tv, gfx::g_drc_aspect, gfx::g_pip_size, gfx::pip_position());
    auto *d = ImGui::GetWindowDrawList();
    d->AddRectFilled(origin, ImVec2(tv.x + tv.w, tv.y + tv.h), IM_COL32(18, 28, 36, 255));
    if (editing)  // moving with the D-pad: a thick light border, unlike the focused one
        d->AddRect(origin, ImVec2(tv.x + tv.w, tv.y + tv.h), IM_COL32(120, 230, 255, 255), 0.0f,
                   std::max(3.0f, ImGui::GetFontSize() * 0.2f));
    else
        d->AddRect(origin, ImVec2(tv.x + tv.w, tv.y + tv.h),
                   focused ? IM_COL32(255, 210, 80, 255) : IM_COL32(180, 190, 200, 255));
    d->AddRectFilled(ImVec2(b.x, b.y), ImVec2(b.x + b.w, b.y + b.h),
                     IM_COL32(75, 180, 220, int(255 * gfx::g_pip_opacity)));
    d->AddRect(ImVec2(b.x, b.y), ImVec2(b.x + b.w, b.y + b.h), IM_COL32(235, 245, 255, 255));
    // Targets on top of the picture, so they stay visible at large sizes; the chosen preset is filled.
    const int anchor = gfx::g_pip_anchor;
    for (int a = 0; a < gfx::kPipCustom; ++a) {
        ImVec2 c;
        gfx::pip_target_centre(tv, a, &c.x, &c.y);
        d->AddCircleFilled(c, radius, a == anchor ? IM_COL32(255, 210, 80, 235) : IM_COL32(18, 28, 36, 170));
        d->AddCircle(c, radius, a == anchor ? IM_COL32(255, 240, 200, 255) : IM_COL32(220, 230, 240, 230), 0,
                     std::max(1.5f, radius * 0.22f));
    }
    note(editing ? "Moving: use the D-pad or arrow keys. A or B finishes."
                 : "Drag to place the picture anywhere. Click or tap a circle to snap it to that spot. "
                   "With a controller or keyboard, press A (Enter) on the diagram to start moving it with the "
                   "D-pad (arrow keys); A again or B (Esc) finishes.");
}
static void pip_live_drag() {
    if (!gfx::g_pip_preview)
        return;
    const auto tv = pip_tv_box();
    const auto b = gfx::pip_box(tv, gfx::g_drc_aspect, gfx::g_pip_size, gfx::pip_position());
    ImGui::SetNextWindowPos(ImVec2(b.x, b.y));
    ImGui::SetNextWindowSize(ImVec2(b.w, b.h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    const auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                       ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing;
    ImGui::Begin("##pip_live_drag", nullptr, flags);
    ImGui::InvisibleButton("##drag", ImVec2(b.w, b.h));
    static ImVec2 offset;
    if (ImGui::IsItemActivated()) {
        const auto m = ImGui::GetIO().MousePos;
        offset = ImVec2(m.x - b.x - b.w / 2, m.y - b.y - b.h / 2);
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDown(0)) {
        const auto m = ImGui::GetIO().MousePos;
        pip_move(tv, (m.x - offset.x - tv.x) / tv.w, (m.y - offset.y - tv.y) / tv.h);
    }
    if (ImGui::IsItemDeactivated())
        hostui::post([] { hostui::save_pip_position(); });
    ImGui::GetForegroundDrawList(ImGui::GetMainViewport())->AddRect(ImVec2(b.x, b.y), ImVec2(b.x + b.w, b.y + b.h), IM_COL32(255, 220, 90, 255),
                                            0, 1.5f);
    ImGui::End();
    ImGui::PopStyleVar();
}

// One slider per value; the bounds hold for mouse, touch, controller and ImGui's Ctrl+click typing.
static void pip_percent(const char* label, float value, float minimum, float maximum, void (*save)(float)) {
    const int lo = int(std::lround(minimum * 100)), hi = int(std::lround(maximum * 100));
    int percent = std::clamp(int(std::lround(value * 100)), lo, hi);
    if (ImGui::SliderInt(label, &percent, lo, hi, "%d%%", ImGuiSliderFlags_AlwaysClamp))
        hostui::post([percent, save] { save(percent / 100.0f); });
}

void r_picture_gamepad_bars() {
    bool v;
    if (check("Fill GamePad bars with background", gfx::gamepad_backdrop::enabled.load(std::memory_order_relaxed), &v))
        hostui::post([v] { gfx::gamepad_backdrop::set_option(v); });
    help(s2::help_of("picture.gamepad_bars"));
}
void r_picture_one_screen() {
    bool v;
    // One screen (handheld) mode (mods/one_screen.cpp): applies at the next start
    if (check("One screen (handheld)", mods::one_screen_next(), &v)) hostui::post([v] { mods::set_one_screen_next(v); });
    help(s2::help_of("picture.one_screen"));
    if (mods::one_screen_next() != mods::one_screen_enabled()) note("Restart the game to apply.");
}
void r_picture_swap_displays() {
#ifdef __ANDROID__
    bool v;
    if (check("Swap TV and GamePad displays", hostui::displays_swapped(), &v))
        hostui::post([v] { hostui::set_displays_swapped(v); });
#endif
}
void r_picture_gamepad_view() {
    // Offer separate-window mode while Android has a usable display, including
    // when its surface has been released.
    const int mode = hostui::drc_mode();
    if (hostui::drc_modes() >= 4) {
        static const char* const modes[] = {"Separate window", "Picture-in-picture", "Automatic picture-in-picture", "Off", "GamePad only"};
        if (ImGui::BeginCombo("View", modes[mode])) {
            for (int i=0; i<5; ++i) {
                if (hostui::drc_mode_offered(i) && ImGui::Selectable(modes[i],mode==i))
                    hostui::post([i] { hostui::set_drc_mode(i); });
            }
            ImGui::EndCombo();
        }
        if (mode == 0)
            note("Gaming Mode shows one window at a time. A separate GamePad window may make the game picture blurry.");
        if (mode == 2)
            note("%s", gfx::g_auto_song_list ? "Shows GamePad menus and the Wind Waker song list while open and follows Off-TV Play."
                                       : "Shows GamePad menus while open and follows Off-TV Play.");
        // #694: Automatic only (the other views show the GamePad picture, song list included, as they always do)
        if (hostui::drc_modes() >= 4) {
            int songs = gfx::g_auto_song_list ? 0 : 1;
            ImGui::BeginDisabled(mode != 2);
            if (combo("Song list while conducting", &songs, "Show\0Hide\0"))
                hostui::post([songs] { gfx::auto_pip_options::set_option(songs == 0); });
            ImGui::EndDisabled();
            help(mode == 2 ? "The Wind Waker's song list in picture-in-picture while Link conducts. Hide: only menus open it; "
                             "the picture-in-picture shortcut shows or hides it while you conduct."
                           : "Used with Automatic picture-in-picture.");
        }
        if (mode == 4)
            note("Only the GamePad picture. In the game, Minus switches to Off-TV "
                 "Play (the game on the GamePad).");
    }
}
void r_picture_show_gamepad() {
    bool v;
    const int mode = hostui::drc_mode();
    if (check(mode == 2 ? "Pin GamePad picture-in-picture" : "Show GamePad screen", hostui::drc_shown(), &v,
              hostui::drc_available() && (gfx::g_second_display_available ||
                  !(hostui::drc_modes() >= 4 && (mode == 3 || mode == 4)))))
        hostui::post([v] { hostui::show_drc(v); });
}
void r_picture_pip_position() {
    const int mode = hostui::drc_mode();
    if (hostui::drc_modes() >= 4 && (mode == 1 || mode == 2 || mode == 3)) {
        bool eligible = true;
#ifdef __ANDROID__
        eligible = !gfx::g_has_drc_window;
#endif
        if (eligible && ImGui::CollapsingHeader("Picture-in-picture placement", ImGuiTreeNodeFlags_DefaultOpen)) {
            gfx::g_pip_preview = true;
            static const char *const names[] = {"Top left",     "Top centre",   "Top right",   "Centre left",
                                                "Centre",       "Centre right", "Bottom left", "Bottom centre",
                                                "Bottom right", "Custom"};
            if (ImGui::BeginCombo("Position", names[hostui::pip_anchor()])) {
                for (int i = 0; i < 10; ++i)
                    if (ImGui::Selectable(names[i], hostui::pip_anchor() == i))
                        hostui::post([i] { hostui::set_pip_anchor(i); });
                ImGui::EndCombo();
            }
            pip_diagram();
            pip_percent("Size (%)", hostui::pip_size(), gfx::kPipSizeMin, gfx::kPipSizeMax, hostui::set_pip_size);
            pip_percent("Opacity (%)", hostui::pip_opacity(), gfx::kPipOpacityMin, gfx::kPipOpacityMax,
                        hostui::set_pip_opacity);
            note("The game picture previews changes while this section is open.");
        }
    }
}
void r_picture_fullscreen() {
    bool v;
    if (check("Full screen", hostui::fullscreen(), &v))
        hostui::post([v] { hostui::set_fullscreen(v); });
#ifndef __ANDROID__ // always full screen there
    help(!strcmp(hostui::name(), "AppKit") ? "The TV window (Cmd+F); remembered for the next start"
                                           : "The TV window (F11 or Alt+Enter); remembered for the next start");
#endif
}
void r_system_ui_size() {
#ifdef __ANDROID__
    int uiItem = mobile_ui::menu_index(g_ui_size);
    if (combo("UI size", &uiItem, mobile_ui::kMenuItems))
        hostui::post([uiSize = mobile_ui::kMenuOrder[uiItem]] {
            g_ui_size = uiSize;
            hostui::set("uiSize", std::to_string(uiSize));
        });
    help(s2::help_of("system.ui_size"));
#endif
}
void r_controls_touch_buttons() {
#ifdef __ANDROID__
    int touchMode = gfx::g_touch_buttons;
    if (combo("Touch buttons", &touchMode, "Automatic\0Always show\0Hide\0"))
        hostui::post([touchMode] {
            gfx::g_touch_buttons = touchMode;
            hostui::set("touchButtons", std::to_string(touchMode));
        });
    help(s2::help_of("controls.touch_buttons"));
#endif
}
void r_controls_touch_controls() {
#ifdef __ANDROID__
    bool v;
    if (check("On-screen controls", gfx::g_touch_controls, &v))
        hostui::post([v] {
            gfx::g_touch_controls = v;
            hostui::set("touchControls", v ? "1" : "0");
        });
#endif
}
void r_controls_touch_style() {
#ifdef __ANDROID__
    bool v;
    {
        // touch_style.h; the same options as the item menu's settings page (game_settings.cpp)
        const touch_style::Options to = touch_options::get();
        auto apply = [](touch_style::Options o) { hostui::post([o] { touch_options::set(o); }); };
        int style = to.style;
        if (combo("Touch style", &style, "Classic\0Flexible\0")) { auto o = to; o.style = style; apply(o); }
        help(s2::help_of("controls.touch_style"));
        const bool flexible = to.style == touch_style::Flexible;
        if (!flexible) ImGui::BeginDisabled();
        int right = to.right;
        if (combo("Right half", &right, "Swipe camera\0Camera stick\0")) { auto o = to; o.right = right; apply(o); }
        if (check("Show sticks", to.show_sticks, &v)) { auto o = to; o.show_sticks = v; apply(o); }
        help(s2::help_of("controls.touch_show_sticks"));
        if (!flexible) ImGui::EndDisabled();
        if (check("Left stick follows the thumb", to.follow, &v)) { auto o = to; o.follow = v; apply(o); }
        help(s2::help_of("controls.touch_follow"));
        if (!flexible || to.right != touch_style::RightSwipe) ImGui::BeginDisabled();
        float speed = to.swipe_speed * 100.0f, boat = to.swipe_boat;
        if (ImGui::SliderFloat("Swipe speed", &speed, mods::camera_swipe::kSpeedMin * 100, mods::camera_swipe::kSpeedMax * 100,
                               "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) {
            auto o = to; o.swipe_speed = std::round(speed / 5.0f) * 0.05f; apply(o);
        }
        if (ImGui::SliderFloat("Swipe speed on the boat", &boat, mods::camera_swipe::kBoatMin, mods::camera_swipe::kBoatMax,
                               "%.2fx", ImGuiSliderFlags_AlwaysClamp)) {
            auto o = to; o.swipe_boat = std::round(boat * 20.0f) / 20.0f; apply(o);
        }
        help(s2::help_of("controls.touch_swipe_boat"));
        if (!flexible || to.right != touch_style::RightSwipe) ImGui::EndDisabled();
    }
#endif
}
void r_controls_context_buttons() {
#ifdef __ANDROID__
    bool v;
    // the context buttons (mods/context_touch.cpp, touch_play.h): each applies at once
    if (check("Context buttons", mods::context_buttons_on(), &v)) hostui::post([v] { mods::set_context_buttons_on(v); });
    help(s2::help_of("controls.context_buttons"));
    if (!mods::context_buttons_on()) ImGui::BeginDisabled();
    if (check("Link in the button pictures", link_poses::enabled(), &v)) hostui::post([v] { link_poses::set_enabled(v); });
    help(s2::help_of("controls.link_poses"));
    if (!mods::context_buttons_on()) ImGui::EndDisabled();
#endif
}
void r_controls_item_tap() {
#ifdef __ANDROID__
    bool v;
    if (check("Items by tap", mods::item_tap_on(), &v)) hostui::post([v] { mods::set_item_tap_on(v); });
    help(s2::help_of("controls.item_tap"));
    if (!mods::item_tap_on()) ImGui::BeginDisabled();
    if (check("Only aiming buttons while aiming", mods::aim_only_on(), &v)) hostui::post([v] { mods::set_aim_only_on(v); });
    help(s2::help_of("controls.aim_only"));
    if (!mods::item_tap_on()) ImGui::EndDisabled();
#endif
}
void r_controls_auto_put_away() {
#ifdef __ANDROID__
    bool v;
    if (check("Put away the sword and the Deku Leaf", mods::auto_put_away_on(), &v)) hostui::post([v] { mods::set_auto_put_away_on(v); });
    help(s2::help_of("controls.auto_put_away"));
#endif
}
void r_controls_zl_latch() {
#ifdef __ANDROID__
    {
        int zl = mods::zl_latch_mode();
        if (combo("ZL tapped", &zl, "Holds nothing\0Locks on until tapped; lets go after a defeat\0Locks on until tapped; next target after a defeat\0"))
            hostui::post([zl] { mods::set_zl_latch_mode(zl); });
        help(s2::help_of("controls.zl_latch"));
    }
#endif
}
// HUD fades (mods/hud_fade.h): every platform
void r_game_hud_minimal() {
    bool v;
    if (check("Minimal HUD", mods::hud_minimal_on(), &v)) hostui::post([v] { mods::set_hud_minimal_on(v); });
    help(s2::help_of("game.hud_minimal"));
}
void r_game_hud_hearts() {
    bool v;
    if (check("Hearts only in combat", mods::hud_fade_on(0), &v)) hostui::post([v] { mods::set_hud_fade_on(0, v); });
    help(s2::help_of("game.hud_hearts"));
}
void r_game_hud_rupees() {
    bool v;
    if (check("Rupees only when they change", mods::hud_fade_on(1), &v)) hostui::post([v] { mods::set_hud_fade_on(1, v); });
    help(s2::help_of("game.hud_rupees"));
}
void r_game_hud_magic() {
    bool v;
    if (check("Magic only while used", mods::hud_fade_on(2), &v)) hostui::post([v] { mods::set_hud_fade_on(2, v); });
    help(s2::help_of("game.hud_magic"));
}
void r_game_hud_buttons() {
    bool v;
    if (check("Buttons only when needed", mods::hud_fade_on(3), &v)) hostui::post([v] { mods::set_hud_fade_on(3, v); });
    help(s2::help_of("game.hud_buttons"));
}
void r_game_large_picto() {
    bool v;
    if (check("Large Picto Box view", mods::large_picto_on(), &v)) hostui::post([v] { mods::set_large_picto_on(v); });
    help(s2::help_of("game.large_picto"));
}
void r_picture_scale_filter() {
    static const char *const f[] = {"Smooth", "Sharp", "Integer scale (pixel exact)"};
    const bool fok = hostui::scale_filter_available();
    for (int i = 0; i < 3; i++) {
        if (i)
            flow::next(flow::check(f[i]));
        if (radio(f[i], hostui::scale_filter() == i, fok))
            hostui::post([i] { hostui::set_scale_filter(i); });
    }
    help(s2::help_of("picture.scale_filter"));
}

void tab_display() {
    heading("GamePad screen");
    r_picture_gamepad_bars();
    r_picture_one_screen();
    r_picture_swap_displays();
    r_picture_gamepad_view();
    r_picture_show_gamepad();
    r_picture_pip_position();
    heading("Window");
    r_picture_fullscreen();
#ifdef __ANDROID__
    heading("Interface");
    r_system_ui_size();
    heading("Touch controls");
    r_controls_touch_buttons();
    r_controls_touch_controls();
    r_controls_touch_style();
    r_controls_context_buttons();
    r_controls_item_tap();
    r_controls_auto_put_away();
    r_controls_zl_latch();
#endif
    heading("Screen (HUD)");
    r_game_hud_minimal();
    r_game_hud_hearts();
    r_game_hud_rupees();
    r_game_hud_magic();
    r_game_hud_buttons();
    r_game_large_picto();
    heading("Picture scaling");
    r_picture_scale_filter();
}

mods::catalogue::Version catalogue_port_version() {
    // a build ahead of its release counts as the next one (mods::catalogue::port_version_from_build)
    return mods::catalogue::port_version_from_build(build::version());
}
using setupflow::setup_run;
using setupflow::setup_run_tick;

void code_mod_dialog() {
    auto status=mods::code::status();
    if(!status.requested)return;
    // Explicit test acceptance drives the same offer/rebuild path in an isolated,
    // input-free run. The normal native-code trust check still runs first.
    static bool test_accepted=false;
    if(g_no_host&&getenv("WWHD_TEST_CODE_MOD_REBUILD")&&!test_accepted&&!status.building&&!status.ready) {
        test_accepted=true;mods::code::begin();
    }
#ifdef __ANDROID__
    const bool closable=true;  // building: Hide
#else
    const bool closable=!status.building;  // building: Cancel rebuild, or wait for it
#endif
    if(popup::begin("Rebuild code-mod support",true,0,closable)) {
        // the X, a tap outside, Esc or B: Later, Hide or Cancel (never cancels a rebuild on desktop)
        const bool back=navigation_pressed(input_map::menu_input(input_map::kB));
        const bool dismissed=popup::dismissed(back);
        if(dismissed&&back)g_pad_b_used=true;
        ImGui::PushTextWrapPos(popup::wrap_pos(30));
        if(status.ready) {
            ImGui::TextWrapped("Game code is ready. Restart the game to apply the change.");
            if(!status.error.empty())ImGui::TextWrapped("%s",status.error.c_str());
            if(ImGui::Button("Restart now"))hostui::post([] {std::string error;if(!mods::code::restart(error))fprintf(stderr,"[code mods] %s\n",error.c_str());});
            ImGui::SameLine();
            if(ImGui::Button("Later")||dismissed){mods::code::dismiss();ImGui::CloseCurrentPopup();}
        } else if(status.building) {
            ImGui::TextUnformatted(status.stage.c_str());
            if(status.total)ImGui::ProgressBar(float(status.done)/status.total,ImVec2(360,0));
#ifdef __ANDROID__
            ImGui::TextWrapped("The setup builds it in the background; you can keep playing. Its notification and screen can pause it.");
            if(ImGui::Button("Hide")||dismissed){mods::code::cancel();mods::code::dismiss();ImGui::CloseCurrentPopup();}
#else
            if(ImGui::Button("Cancel rebuild"))mods::code::cancel();
#endif
        } else {
            // opened by the Use code mods switch (no mod) or for a mod that needs code mods (status.mod)
            if(!status.mod.empty())ImGui::TextWrapped("This mod needs code mods turned on.");
            if(status.target)ImGui::TextWrapped("To use code mods, the game code is rebuilt with mod support. This takes %s. Rebuild now?",mods::code::rebuild_duration());
            else ImGui::TextWrapped("To turn code mods off, the game code is rebuilt without mod support. This takes %s. Rebuild now?",mods::code::rebuild_duration());
            if(!status.error.empty())ImGui::TextWrapped("%s",status.error.c_str());
            if(ImGui::Button("Rebuild now"))mods::code::begin();
            ImGui::SameLine();
            if(ImGui::Button("Cancel")||dismissed){mods::code::dismiss();ImGui::CloseCurrentPopup();}
        }
        ImGui::PopTextWrapPos();
        popup::end();
    }
}

// ---- "Restart required": derived each frame from the mod manager's state (restart_notice.h)
restart::Notice g_restart_notice;
std::vector<restart::Item> g_restart_items;
bool restart_possible(const mods::code::Status& code) {
#ifdef __ANDROID__
    return false;
#else
    // a finished code-mod rebuild relaunches through its own path, which also works on Windows
    return render::can_restart() || code.ready;
#endif
}
void restart_now(bool code_build) {
    hostui::post([code_build] {
        std::string error;
        if (code_build) { if (!mods::code::restart(error)) LOG("[code mods] %s", error.c_str()); }
        else if (!render::restart()) LOG("[mods] cannot relaunch the game; restart it to apply mod changes");
    });
}
// Every frame the settings window is shown (any tab), and once at the first overlay frame so that
// changes made before the menu is opened (a resumed one-click setup) still count as new.
void restart_notice_frame(bool draw) {
    auto code = mods::code::status();
    g_restart_items = restart::pending(mods::packages::list(), code, experimental::staged_restore());
    // the rebuild dialog has told the player already ("Restart now" / "Later")
    if (code.requested) for (const auto& item : g_restart_items) if (item.key.starts_with("code:")) g_restart_notice.acknowledge(item.key);
    // ... and so has the end of a mod install (Restart now / Later on the mod's page)
    const auto& flow = modsui::state().job.flow;
    if (flow.active())
        for (const auto& item : g_restart_items)
            if (item.key == "code:on:" + flow.id) g_restart_notice.acknowledge(item.key);
    // a mod switched on or off says "Restart to apply" in its row, and the Mods tab has the Restart now line:
    // no popup on top of that
    for (const auto& item : g_restart_items)
        if (item.key.starts_with("pkg:")) g_restart_notice.acknowledge(item.key);
    const bool blocked = !draw || code.requested || code.building || (!setup_run.id.empty() && setup_run.error.empty()) || flow.active() ||
                         ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || ImGui::IsAnyItemActive();
    const bool open = g_restart_notice.update(g_restart_items, ImGui::GetTime(), blocked);
    if (!draw) return;
    const bool back = navigation_pressed(input_map::menu_input(input_map::kB));
    auto answer = restart::dialog(g_restart_notice, open, restart_possible(code), back);
    if (answer == restart::Answer::Later && back) g_pad_b_used = true;
    if (answer == restart::Answer::RestartNow) restart_now(code.ready);
}

// A built-in mod's options on its page (Mods > the mod).
void builtin_options(const std::string& id) {
    if (id == "achievements") {  // (achievements.cpp): its options, what pauses them, the goals
        achievements::Settings a = achievements::settings();
        auto save = [](const achievements::Settings& s) {
            hostui::post([s] {
                achievements::set_settings(s);
                hostui::set("mod.achievements.popup", s.popup ? "1" : "0");
                hostui::set("mod.achievements.link", s.link ? "1" : "0");
                hostui::set("mod.achievements.jingle", s.jingle ? "1" : "0");
                hostui::set("mod.achievements.each-file", s.each_file ? "1" : "0");
                hostui::set("mod.achievements.with-cheats", s.with_cheats ? "1" : "0");
                hostui::set("mod.achievements.volume", std::to_string(s.volume));
            });
        };
        bool changed = false;
        changed |= ImGui::Checkbox("Pop-up on screen", &a.popup);
        changed |= ImGui::Checkbox("Link holds it up", &a.link);
        changed |= ImGui::Checkbox("Jingle (the game's item fanfare)", &a.jingle);
        changed |= ImGui::SliderFloat("Jingle volume", &a.volume, 0.f, 1.f, "%.2f");
        changed |= ImGui::Checkbox("Pop-ups in every save game", &a.each_file);
        help(s2::help_of("game.achievements_each_file"));
        changed |= ImGui::Checkbox("Earn with cheats", &a.with_cheats);
        help(s2::help_of("game.achievements_with_cheats"));
        if (changed) save(a);
        const achievements::View v = achievements::view();
        if (!v.pausing.empty()) {
            std::string p;
            for (const auto& s : v.pausing) p += (p.empty() ? "" : ", ") + s;
            note("Paused now: %s.", p.c_str());
        }
        unsigned all = 0, here = 0;
        for (const auto& r : v.rows) all += r.all != 0, here += r.file != 0;
        ImGui::Text("All save games: %u of %zu earned", all, v.rows.size());
        if (!v.file.empty()) ImGui::Text("This save game: %u of %zu earned", here, v.rows.size());
        static const char* const groups[achievements::kGroups] = {"Story", "Items and upgrades", "Songs", "Side quests", "Collections", "Nintendo Gallery"};
        for (int g = 0; g < achievements::kGroups; g++) {
            if (!ImGui::TreeNode(groups[g])) continue;
            for (const auto& r : v.rows)
                if (r.group == g) ImGui::Text("%s %s (%u): %s", r.all ? "[x]" : "[ ]", r.title.c_str(), r.points, r.desc.c_str());
            ImGui::TreePop();
        }
        static bool ask = false;
        if (!ask && ImGui::Button("Reset achievements")) ask = true;
        if (ask) {
            ImGui::TextUnformatted("All of them become open again, for every save game.");
            if (ImGui::Button("Reset")) hostui::post([] { achievements::reset(); }), ask = false;
            ImGui::SameLine();
            if (ImGui::Button("Keep them")) ask = false;
        }
    } else if (id == "game-progress") {  // (game_progress.cpp): its option, and the count of the save in play
        bool shown = game_progress::on_screen();
        if (ImGui::Checkbox("Percent on screen", &shown))
            hostui::post([shown] { game_progress::set_on_screen(shown); hostui::set("mod.game-progress.on-screen", shown ? "1" : "0"); });
        help(s2::help_of("game.progress_on_screen"));
        gp_result r;
        std::vector<std::string> names;
        if (!game_progress::result(r, &names)) {
            note("The checklist and the map are on the item menu's settings page (Game tab) while a save file is played.");
            return;
        }
        ImGui::Text("This save file: %d %%", gp_percent(&r));
        static const char* const parts[GP_PARTS] = {"Dungeons", "Hearts", "Items", "Equipment", "Upgrades", "Songs",
                                                    "Pearls and Triforce", "Treasure charts", "Sea chart", "Nintendo Gallery"};
        for (int p = 0; p < GP_PARTS; p++) {
            char label[96];
            std::snprintf(label, sizeof label, "%s: %u / %u###gp%d", parts[p], r.done[p], r.total[p], p);
            if (!ImGui::TreeNode(label)) continue;
            for (unsigned i = r.first[p]; i < r.first[p + 1]; i++) {
                const gp_entry& e = r.e[i];
                const std::string n = i < names.size() ? names[i] : std::string();
                if (e.total > 1) ImGui::Text("%s %s: %u / %u", e.done >= e.total ? "[x]" : "[ ]", n.c_str(), e.done, e.total);
                else ImGui::Text("%s %s", e.done ? "[x]" : "[ ]", n.c_str());
            }
            ImGui::TreePop();
        }
        note("The map of where each thing is found is on the item menu's settings page (Game tab).");
    } else if (id == "target-letterbox") {
        int mode = mods::targeting_letterbox_mode();
        if (ImGui::Combo("Letterbox while targeting", &mode, "On\0Off with enemies\0Always off\0"))
            hostui::post([mode] { game_settings::set_targeting_letterbox_mode(mode); });
        help(s2::help_of("game.target_letterbox"));
        if (const char* value = std::getenv("WWHD_TARGET_LETTERBOX_MODE"))
            note("WWHD_TARGET_LETTERBOX_MODE=%s overrides the saved choice at startup.", value);
    } else if (id == "direct-camera") {
        float speed = mods::camera_speed();
        if (ImGui::SliderFloat("Camera speed", &speed, .5f, 2.f, "%.2fx"))
            hostui::post([speed] { game_settings::set_camera_speed(speed); });  // as the item menu's settings page (game_settings.h)
    } else if (id == "lock-on") {
        float range = mods::lock_on_range();
        if (ImGui::SliderFloat("Enemy lock-on range", &range, 1.f, 3.f, "%.2fx"))
            hostui::post([range] { mods::set_lock_on_range(range); hostui::set("mod.lock-on.range", std::to_string(range)); mods::packages::remember_option("lock-on.range", range); });
        bool cycling = mods::lock_on_cycling();
        if (ImGui::Checkbox("Cycle enemy targets with R3", &cycling))
            hostui::post([cycling] { mods::set_lock_on_cycling(cycling); hostui::set("mod.lock-on.cycling", cycling ? "1" : "0"); mods::packages::remember_option("lock-on.cycling", cycling); });
        help(s2::help_of("game.lock_on_cycling"));
        for (const char* env : {"WWHD_MOD_LOCK_ON_RANGE", "WWHD_MOD_LOCK_ON_CYCLING"})
            if (const char* override = std::getenv(env))
                note("%s=%s overrides the saved option at startup.", env, override);
    } else if (id == "jump-anywhere") {
        // its own input (input_map kJump): it never presses the game's L; set in Controls or by the setup
        const input_map::Mapping m = input_map::current();
        const std::string pad = m.pad[input_map::kJump] == input_map::kPadNone ? "none" : input_map::pad_label(m.pad[input_map::kJump]);
        const std::string key = m.keys[input_map::kJump][0] == input_map::kNoKey ? "none" : input_map::key_label(m.keys[input_map::kJump][0]);
        note("Jump: controller %s, key %s. Change them in Controls (the Jump anywhere row), or with Controls > "
             "Set up controller. On a touch screen it has a button of its own.", pad.c_str(), key.c_str());
        bool dj = mods::double_jump();
        if (ImGui::Checkbox("Double jump (once more in the air)", &dj))
            hostui::post([dj] { mods::set_double_jump(dj); hostui::set("mod.jump-anywhere.double", dj ? "1" : "0"); mods::packages::remember_option("jump-anywhere.double", dj); });
        bool no_auto = mods::no_auto_jump();
        if (ImGui::Checkbox("No automatic jumps off ledges", &no_auto))
            hostui::post([no_auto] { mods::set_no_auto_jump(no_auto); hostui::set("mod.jump-anywhere.no-auto", no_auto ? "1" : "0"); mods::packages::remember_option("jump-anywhere.no-auto", no_auto); });
        help(s2::help_of("game.no_auto_jump"));
    } else if (id == "quick-doors") {
        for (int m : {0, 1}) {
            const char* label = m == 0 ? "Faster" : "Walk through";
            if (m) flow::next(flow::check(label));
            if (radio(label, int(mods::door_mode()) == m))
                hostui::post([m] { mods::set_door_mode(mods::DoorMode(m)); hostui::set("mod.quick-doors.mode", m ? "walk" : "faster"); mods::packages::remember_option("quick-doors.mode", float(m)); });
        }
        help(s2::help_of("game.quick_doors_mode"));
        bool by_a = mods::walk_doors_by_a();
        if (ImGui::Checkbox("Walk-through doors open with A", &by_a))
            hostui::post([by_a] { mods::set_walk_doors_by_a(by_a); hostui::set("mod.quick-doors.by-a", by_a ? "1" : "0"); mods::packages::remember_option("quick-doors.by-a", by_a); });
        help(s2::help_of("game.quick_doors_by_a"));
        for (const char* env : {"WWHD_MOD_DOOR_MODE", "WWHD_MOD_WALK_DOORS_A"})
            if (const char* override = std::getenv(env))
                note("%s=%s overrides the saved option at startup.", env, override);
    } else if (id == "leaf-rise") {
        ImGui::TextUnformatted("Height of one wave");
        for (int pct : {50, 100, 150, 200}) {
            char label[16];
            std::snprintf(label, sizeof label, "%d%%", pct);
            if (pct != 50) flow::next(flow::check(label));
            if (radio(label, int(mods::leaf_rise_height()) == pct))
                hostui::post([pct] { mods::set_leaf_rise_height(float(pct)); hostui::set("mod.leaf-rise.height", std::to_string(pct)); mods::packages::remember_option("leaf-rise.height", float(pct)); });
        }
        help(s2::help_of("game.leaf_rise_height"));
        if (const char* override = std::getenv("WWHD_MOD_LEAF_HEIGHT"))
            note("WWHD_MOD_LEAF_HEIGHT=%s overrides the saved height at startup.", override);
    } else if (id == "quick-use") {
        ImGui::TextUnformatted("Quick-use animation speed");
        for (float speed : {1.f, 1.25f, 1.5f}) {
            const char* label = speed == 1.f ? "1x (vanilla)" : speed == 1.25f ? "1.25x" : "1.5x";
            if (speed != 1.f) flow::next(flow::check(label));
            if (radio(label, mods::quick_use_speed() == speed))
                hostui::post([speed] { mods::set_quick_use_speed(speed); hostui::set("mod.quick-use.speed", std::to_string(speed)); mods::packages::remember_option("quick-use.speed", speed); });
        }
        help(s2::help_of("game.quick_use_speed"));
        if (const char* override = std::getenv("WWHD_MOD_QUICK_USE_SPEED"))
            note("WWHD_MOD_QUICK_USE_SPEED=%s overrides the saved speed at startup.", override);
    } else if (id == "fast-forward") {
        for (unsigned rate : {2u, 3u, 4u}) {
            if (rate != 2) flow::next(flow::check(rate == 2 ? "2x" : rate == 3 ? "3x" : "4x"));
            if (radio(rate == 2 ? "2x" : rate == 3 ? "3x" : "4x", mods::fast_forward_rate() == rate))
                hostui::post([rate] { mods::set_fast_forward_rate(rate); hostui::set("mod.fast-forward.rate", std::to_string(rate)); mods::packages::remember_option("fast-forward.rate", rate); });
        }
        const char* names[] = {"L3", "R3", "L", "R", "ZL", "ZR"};
        const uint32_t buttons[] = {input::kStickL, input::kStickR, input::kL, input::kR, input::kZL, input::kZR};
        for (int i = 0; i < 6; ++i) {
            if (i) flow::next(flow::check(names[i]));
            if (radio(names[i], mods::fast_forward_button() == buttons[i])) {
                auto button = buttons[i];
                hostui::post([button] { mods::set_fast_forward_button(button); hostui::set("mod.fast-forward.button", std::to_string(button)); mods::packages::remember_option("fast-forward.button", button); });
            }
        }
        bool mute = mods::fast_forward_mute();
        if (ImGui::Checkbox("Mute audio while fast forwarding", &mute))
            hostui::post([mute] { mods::set_fast_forward_mute(mute); hostui::set("mod.fast-forward.mute", mute ? "1" : "0"); mods::packages::remember_option("fast-forward.mute", mute); });
        help(s2::help_of("game.fast_forward_mute"));
    } else if (id == "move-speed") {
        if (radio("Hold the button", mods::move_speed_mode() == mods::MoveMode::kHold))
            hostui::post([] { mods::set_move_speed_mode(mods::MoveMode::kHold); hostui::set("mod.move-speed.mode", "0"); mods::packages::remember_option("move-speed.mode", 0); });
        flow::next(flow::check("Press to toggle"));
        if (radio("Press to toggle", mods::move_speed_mode() == mods::MoveMode::kToggle))
            hostui::post([] { mods::set_move_speed_mode(mods::MoveMode::kToggle); hostui::set("mod.move-speed.mode", "1"); mods::packages::remember_option("move-speed.mode", 1); });
        if (radio("Native animation, played faster", mods::move_speed_anim() == mods::MoveAnim::kNative))
            hostui::post([] { mods::set_move_speed_anim(mods::MoveAnim::kNative); hostui::set("mod.move-speed.anim", "native"); mods::packages::remember_option("move-speed.anim", std::string("native")); });
        modsui::same_line_if_fits("Dash instead of walk while boosting");
        if (radio("Dash instead of walk while boosting", mods::move_speed_anim() == mods::MoveAnim::kDash))
            hostui::post([] { mods::set_move_speed_anim(mods::MoveAnim::kDash); hostui::set("mod.move-speed.anim", "dash"); mods::packages::remember_option("move-speed.anim", std::string("dash")); });
        if (radio("Sprint pose (lean and arm drive)", mods::move_speed_anim() == mods::MoveAnim::kSprint))
            hostui::post([] { mods::set_move_speed_anim(mods::MoveAnim::kSprint); hostui::set("mod.move-speed.anim", "sprint"); mods::packages::remember_option("move-speed.anim", std::string("sprint")); });
        float running = mods::move_speed_land_factor();
        if (ImGui::SliderFloat("Running", &running, 1.f, 4.f, "%.2fx"))
            hostui::post([running] { mods::set_move_speed_land_factor(running); hostui::set("mod.move-speed.land", std::to_string(running)); mods::packages::remember_option("move-speed.land", running); });
        float swimming = mods::move_speed_swim_factor();
        if (ImGui::SliderFloat("Swimming", &swimming, 1.f, 4.f, "%.2fx"))
            hostui::post([swimming] { mods::set_move_speed_swim_factor(swimming); hostui::set("mod.move-speed.swim", std::to_string(swimming)); mods::packages::remember_option("move-speed.swim", swimming); });
        float seconds = mods::move_speed_stamina_seconds();
        if (ImGui::SliderFloat("Boost time", &seconds, 0.f, 20.f, seconds <= 0.f ? "no limit" : "%.1f s"))
            hostui::post([seconds] { mods::set_move_speed_stamina_seconds(seconds); hostui::set("mod.move-speed.stamina", std::to_string(seconds)); mods::packages::remember_option("move-speed.stamina", seconds); });
        float cooldown = mods::move_speed_cooldown_seconds();
        if (ImGui::SliderFloat("Cooldown", &cooldown, 0.f, 20.f, cooldown <= 0.f ? "none" : "%.1f s"))
            hostui::post([cooldown] { mods::set_move_speed_cooldown_seconds(cooldown); hostui::set("mod.move-speed.cooldown", std::to_string(cooldown)); mods::packages::remember_option("move-speed.cooldown", cooldown); });
        bool bar = mods::move_speed_bar();
        if (ImGui::Checkbox("Show boost bar", &bar))
            hostui::post([bar] { game_settings::set_move_speed_bar(bar); });
        const char* names[] = {"L3", "R3", "L", "R", "ZL", "ZR"};
        const uint32_t buttons[] = {input::kStickL, input::kStickR, input::kL, input::kR, input::kZL, input::kZR};
        for (int i = 0; i < 6; ++i) {
            if (i) flow::next(flow::check(names[i]));
            if (radio(names[i], mods::move_speed_button() == buttons[i])) {
                auto button = buttons[i];
                hostui::post([button] { mods::set_move_speed_button(button); hostui::set("mod.move-speed.button", std::to_string(button)); mods::packages::remember_option("move-speed.button", button); });
            }
        }
        modsui::same_line_if_fits("Roll, then hold A");
        if (radio("Roll, then hold A", mods::move_speed_button() == mods::kMoveButtonRollA))
            hostui::post([] { mods::set_move_speed_button(mods::kMoveButtonRollA); hostui::set("mod.move-speed.button", std::to_string(mods::kMoveButtonRollA)); mods::packages::remember_option("move-speed.button", mods::kMoveButtonRollA); });
        if (const char* override = std::getenv("WWHD_MOD_MOVE_BUTTON"))
            note("WWHD_MOD_MOVE_BUTTON=%s overrides the saved button at startup.", override);
        help(s2::help_of("game.move_speed_land"));
    } else if (id == "ladder-speed" || id == "sidle-speed" || id == "ivy-speed" || id == "hang-speed") {
        const char* key = id == "ladder-speed" ? "ladder-speed.factor" : id == "sidle-speed" ? "sidle-speed.factor"
                        : id == "ivy-speed" ? "ivy-speed.factor" : "hang-speed.factor";
        float factor = id == "ladder-speed" ? mods::ladder_speed_factor() : id == "sidle-speed" ? mods::sidle_speed_factor()
                     : id == "ivy-speed" ? mods::ivy_speed_factor() : mods::hang_speed_factor();
        if (ImGui::SliderFloat("Speed", &factor, 1.f, 3.f, "%.2fx"))
            hostui::post([key, factor] { mods::manager::set_traversal_option(key, factor); });
    } else if (id == "sail-speed") {
        float normal = mods::sail_speed_normal_factor();
        if (ImGui::SliderFloat("Normal sail", &normal, 1.f, 3.f, "%.2fx"))
            hostui::post([normal] { mods::manager::set_traversal_option("sail-speed.normal", normal); });
        float swift = mods::sail_speed_swift_factor();
        if (ImGui::SliderFloat("Swift Sail", &swift, 1.f, 3.f, "%.2fx"))
            hostui::post([swift] { mods::manager::set_traversal_option("sail-speed.swift", swift); });
        help(s2::help_of("game.sail_speed_normal"));
    } else if (id == "mouse-camera") {
        float sensitivity = mods::mouse_sensitivity();
        if (ImGui::SliderFloat("Sensitivity", &sensitivity, mods::camera_mouse::kSensitivityMin,
                               mods::camera_mouse::kSensitivityMax, "%.3f"))
            hostui::post([sensitivity] { game_settings::set_mouse_sensitivity(sensitivity); });
        float first = mods::mouse_first_person_scale();
        if (ImGui::SliderFloat("First-person sensitivity", &first, mods::camera_mouse::kFirstPersonMin,
                               mods::camera_mouse::kFirstPersonMax, "%.2fx"))
            hostui::post([first] { game_settings::set_mouse_first_person_scale(first); });
        help(s2::help_of("controls.mouse_sensitivity"));
    }
}

void cheats() {
    bool v;
    note("Save in the game to keep them.");
    auto cheat = [first = true](const char* label, int which) mutable {
        if (!first) modsui::same_line_if_fits(label);
        first = false;
        if (ImGui::Button(label)) mods::request_cheat(which);
    };
    cheat("Give all items", mods::kCheatItems);
    cheat("Equip Master Sword + Mirror Shield (until reload)", mods::kCheatSword);
    cheat("20 hearts, double magic, 5000 rupees", mods::kCheatStats);
    cheat("Fill the bags (spoils and bait)", mods::kCheatBags);
    cheat("All Nintendo Gallery figurines", mods::kCheatFigurines);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Once you are a member (Carlov took a picto). Carlov then leaves his workshop, as in the game's ending; this can't be undone.");
    static const std::pair<const char*, int> inf[] = {{"Infinite health", mods::kInfHealth}, {"Infinite magic", mods::kInfMagic},
                                                      {"Infinite arrows and bombs", mods::kInfAmmo},
                                                      {"Infinite rupees", mods::kInfRupees},
                                                      {"Infinite bait and spoils", mods::kInfBags},
                                                      {"Infinite swimming", mods::kInfBreath},
                                                      {"Moon jump (hold its input, L1 / Q by default: Controls; left stick steers)", mods::kMoonJump},
                                                      {"No fall damage after moon jump", mods::kMoonNoFall}};
    for (const auto& [label, which] : inf) {
        int bit = which;
        if (check(label, mods::infinite(bit), &v)) hostui::post([bit, v] { mods::set_infinite(bit, v); });
    }
    static int story_item = 0;
    if (ImGui::CollapsingHeader("Story items")) {
        note("Inventory only. Place the pearls at the statues yourself.");
        note("A backup of your last in-game save is made before the first grant this session.");
        const std::pair<const char*,int> items[] = {{"Nayru's Pearl",mods::kStoryNayru},
            {"Din's Pearl",mods::kStoryDin}, {"Farore's Pearl",mods::kStoryFarore},
            {"Own the fully upgraded Master Sword",mods::kStorySword}};
        bool first = true;
        for (const auto& [label,item] : items) {
            if (!first) modsui::same_line_if_fits(label);
            first = false;
            if (ImGui::Button(label)) {
                if (mods::story_item_confirmation_needed()) {
                    story_item = item;
                    ImGui::OpenPopup("Story item warning");
                } else mods::request_story_item(item);
            }
        }
        help(s2::help_of("mods.story_items"));
    }
    ImGui::SetNextWindowSize(ImVec2(std::min(460.f,ImGui::GetIO().DisplaySize.x-24.f),0.f),ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("Story item warning",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextWrapped("This can change or break the story's order. A save backup is made first.");
        ImGui::TextWrapped("The backup contains your last in-game save. No item is granted if the backup fails. "
                            "Pearls still need placing at the statues. Upgraded sword ownership can change which characters appear.");
        if (ImGui::Button("Back up and give item")) {
            mods::request_story_item(story_item,true);
            story_item = 0;
            ImGui::CloseCurrentPopup();
        }
        modsui::same_line_if_fits("Cancel");
        if (ImGui::Button("Cancel")) { story_item = 0; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    heading("Story cheats (can break story events; use a spare save file)");
    auto story = [first = true](const char* label, int which) mutable {
        if (!first) modsui::same_line_if_fits(label);
        first = false;
        if (ImGui::Button(label)) mods::request_cheat(which);
    };
    story("All songs", mods::kCheatSongs);
    story("All Triforce shards", mods::kCheatTriforce);
    story("Map, compass, boss key", mods::kCheatDungeon);
    story("Small key", mods::kCheatKey);
}

modsui::Host& mods_host() {
    static modsui::Host h = [] {
        modsui::Host h;
        h.choose_game_source = [](bool folder, std::function<void(std::string)> chosen) { hostui::choose_game_source(folder, std::move(chosen)); };
        h.choose_mod_source = [](bool folder, std::function<void(std::string)> chosen) { hostui::choose_mod_source(folder, std::move(chosen)); };
        h.fetch = host::download_https;
        h.can_restart = [] { return restart_possible(mods::code::status()); };
        h.restart = [](bool code_build) { restart_now(code_build); };
        h.builtin_options = [](const char* id) { builtin_options(id); };
        h.cheats = [] { cheats(); };
        h.port_version = catalogue_port_version();
        h.build_name = g_guest_build_name;
#ifdef __ANDROID__
        h.android = true;
        h.copy_document = [](const std::string& uri) { return host::android::copy_picked_document(uri, mods::archive::kArchiveLimit); };
#endif
        h.test = g_no_host && getenv("WWHD_MOD_MANAGER_DIR");
        h.file_picker = ext::features().file_picker;
        h.code_mods = ext::features().code_mods;
        h.mod_downloads = ext::features().mod_downloads;
        return h;
    }();
    h.hide_builtin = ext::pages();  // Settings 2.0: the built-in features are rows of Game and Controls
    h.back = false;
    h.b_used = false;
    return h;
}

void tab_mods() {
    auto& h = mods_host();
    h.back = navigation_pressed(input_map::menu_input(input_map::kB));
    modsui::draw(h, restart::summary(g_restart_items));
    if (h.b_used) g_pad_b_used = true;
}

void tab_shortcuts() {
    using namespace input_map;
    static int capture_hold = 0;
    auto m = current();
    note("Tap a controller button, or hold one and press another. Right-click to clear; Delete, Backspace or X clears the focused binding. Home is listed under Settings. Select used as a hold button is reserved for combinations.");
    if (ImGui::Button("Reset to defaults")) {
        m.shortcuts = shortcut_defaults();
        m.pad[kScreenshot] = kPadNone;
        set_current(m);
        U.cap_action = -1; g_capturing_keys = false; capture_hold = 0;
    }
    if (U.cap_action >= kActionCount) {
        int a = U.cap_action - kActionCount;
        int code = g_capture_key.exchange(-2);
        bool done = false;
        if (U.cap_col < 2 && code >= 0 && code < kInputCount && code != kVK_Shift && code != kVK_RightShift &&
            code != kVK_Control && code != kVK_RightControl && code != kVK_Option && code != kVK_RightOption &&
            code != kVK_Command && code != kVK_RightCommand) {
            m.shortcuts[a].keys[U.cap_col] = {code, g_capture_mods.load() & 15};
            done = true; set_current(m);
        }
        if (U.cap_col == 2 && !done) {
            // Wait for the button that activated the UI to be released before capturing a hold.
            // (BindingCapture: each input against its resting value; one held at the start counts
            // once let go and pressed again)
            int& hold = capture_hold;
            const int pressed = U.binding_capture.poll(U.values);
            if (pressed > 0 && !hold) hold = pressed;
            if (hold && !U.binding_capture.down(U.values, hold)) {
                m.shortcuts[a].hold = kPadNone; m.shortcuts[a].button = hold;
                if (a == kPhoto) m.pad[kScreenshot] = kPadNone;
                set_current(m); done = true; hold = 0;
            }
            if (hold) for (int p = 1; p < kPadCount; ++p) if (p != hold && U.binding_capture.down(U.values, p)) {
                m.shortcuts[a].hold = hold; m.shortcuts[a].button = p;
                if (a == kPhoto) m.pad[kScreenshot] = kPadNone;
                set_current(m); done = true; hold = 0; break;
            }
            if (done) hold = 0;
        }
        if (done || now_s() - U.cap_started > 15) { U.capture_completed = true; U.cap_action = -1; g_capturing_keys = false; capture_hold = 0; g_pad_b_used = true; }
        else note(U.cap_col == 2 ? "Tap a controller button, or hold one and press another." : "Press a key or mouse button with optional modifiers.");
    }
    if (ImGui::BeginTable("shortcut bindings", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 1.4f);
        ImGui::TableSetupColumn("Key"); ImGui::TableSetupColumn("Alternate"); ImGui::TableSetupColumn("Controller");
        ImGui::TableHeadersRow();
        std::string group;
        for (int a = 0; a < kShortcutCount; ++a) {
            if (group != shortcut_info(a).group) {
                group = shortcut_info(a).group;
                ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextUnformatted(group.c_str());
            }
            ImGui::PushID(a); ImGui::TableNextRow(); ImGui::TableNextColumn();
            const bool conflict = shortcut_conflict(m, a);
            if (conflict) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.45f, 0.3f, 1));
            ImGui::TextWrapped("%s%s", shortcut_info(a).name, conflict ? " (conflict)" : "");
            if (conflict) ImGui::PopStyleColor();
            for (int col = 0; col < 3; ++col) {
                ImGui::TableNextColumn(); ImGui::PushID(col);
                const auto& b = m.shortcuts[a];
                std::string label = col < 2 ? shortcut_key_label(b.keys[col]) :
                    b.hold ? "Hold " + std::string(pad_short_label(b.hold)) + " + " + pad_short_label(b.button) :
                    b.button ? std::string(pad_short_label(b.button)) :
                    a == kPhoto && m.pad[kScreenshot] ? std::string(pad_short_label(m.pad[kScreenshot])) + " (legacy)" : "Unbound";
                if (U.cap_action == kActionCount + a && U.cap_col == col) label = "Press...";
                if (ImGui::Button((label + "###shortcut_binding").c_str(), ImVec2(-FLT_MIN, 0)) && U.cap_action < 0) {
                    U.cap_action = kActionCount + a; U.cap_col = col; U.cap_started = now_s();
                    U.binding_capture.reset(); capture_hold = 0; g_capture_key = -2; g_shortcut_capture = true; g_capturing_keys = true;
                }
                if (binding_clear_requested(U.cap_action >= 0 || U.capture_completed)) {
                    if (col < 2) m.shortcuts[a].keys[col] = {};
                    else { m.shortcuts[a].hold = m.shortcuts[a].button = 0; if (a == kPhoto) m.pad[kScreenshot] = 0; }
                    if (settings_reachable(m)) set_current(m);
                    U.cap_action = -1; g_capturing_keys = false; capture_hold = 0;
                }
                ImGui::PopID();
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
}

// P6: per-controller bindings, the setup and its offer (see controller_setup_frame below)
std::mutex g_offer_mu;
std::vector<std::pair<std::string, std::string>> g_offers;  // guid, name: offers waiting for the menu
// (made on first use: a State holds a Mapping, which tests that include this file without input_map
// must not construct at start-up)
controller_setup::State& setup_state() {
    static controller_setup::State s;
    return s;
}
std::atomic<bool> g_setup_opened_menu{false};  // the offer opened Settings: closing the setup closes it
bool g_setup_capture = false;
controller_setup::Displacing g_displace;
bool g_details_open = false;
bool g_edit_controller = false;  // the Controls tab edits g_edit_guid / g_edit_name's bindings
std::string g_edit_guid, g_edit_name;
// "Bindings for" opens on the controller in use (its own bindings when it has them, input_map::
// BindingChoice); a set the user picks wins while that controller stays in use. Due again each time
// the menu opens.
input_map::BindingChoice g_binding_choice;
std::atomic<bool> g_binding_choice_due{true};  // (set where the menu opens: any thread)

int edit_index(const input_map::Mapping& m) {
    return g_edit_controller ? input_map::profile_index(m, g_edit_guid, g_edit_name) : -1;
}
input_map::Mapping edit_current() {
    const input_map::Mapping m = input_map::current();
    return input_map::view_for(m, edit_index(m));
}
void edit_set(const input_map::Mapping& view) {
    input_map::Mapping m = input_map::current();
    input_map::store_view(m, view, edit_index(m));
    input_map::set_current(m);
}

void start_capture(int a, int col) {
    g_shortcut_capture = false;
    U.cap_action = a;
    U.cap_col = col;
    U.binding_capture.reset();
    U.cap_started = now_s();
    U.cap_note.clear();
    g_capture_key = -2;
    g_capturing_keys = true;
}

void clear_binding(int a, int col) {
    input_map::Mapping m = edit_current();
    if (col == kColPad) input_map::set_pad_binding(m, a, input_map::kPadNone);
    else m.keys[a][col] = input_map::kNoKey;
    edit_set(m);
}

void apply_capture() {
    // Shortcuts owns its encoded action IDs and must receive the pending input itself.
    if (U.cap_action < 0 || U.cap_action >= input_map::kActionCount) return;
    using namespace input_map;
    input_map::Mapping m = edit_current();
    const int a = U.cap_action, colm = U.cap_col;
    int code = g_capture_key.exchange(-2);
    bool done = false;
    if (code >= 0 && colm != kColPad) {
        if (const char* r = input_map::reserved_key(code)) {
            U.cap_note = std::string("That key is used for ") + r;
            LOG("[controls] %s: %s refused (%s)", input_map::action_label(a), input_map::key_label(code).c_str(), U.cap_note.c_str());
        } else {
            m.keys[a][colm == kColAny ? 0 : colm] = code;
            edit_set(m);
            done = true;
            LOG("[controls] %s: key %d = %s", input_map::action_label(a), (colm == kColAny ? 0 : colm) + 1, input_map::key_label(code).c_str());  // #844
        }
    }
    if (!done) {
        // controller: the first input pressed clearly above its resting value (BindingCapture; one held
        // at the start counts once let go and pressed again) (controller slots); for a key slot, any
        // controller input (B too) cancels
        const int pressed = U.binding_capture.poll(U.values);
        if (pressed > 0) {
            if ((colm == kColPad || colm == kColAny) && is_virtual(a)) {
                // Jump or the moon jump on a game button: Move / Move to L1 or d-pad down / Take off
                if (controller_setup::bind_or_ask(g_displace, m, a, pressed)) edit_set(m);
            } else if (colm == kColPad || colm == kColAny) {
                set_pad_binding(m, a, pressed);
                edit_set(m);
                LOG("[controls] %s: controller = %s", input_map::action_label(a), input_map::pad_label(pressed));
            }
            done = true;  // (key slots: any controller input cancels)
            g_pad_b_used = true;  // issue #111: the input just assigned (B too) does not also close the menu this frame
        }
    }
    if (!done && now_s() - U.cap_started > 8) done = true;  // nothing pressed: give up
    if (done) {
        U.capture_completed = true;
        U.cap_action = -1;
        g_capturing_keys = false;
    }
}

std::string summary(const input_map::Mapping& m, int a) {
    std::string out;
    for (int k : m.keys[a])
        if (k != input_map::kNoKey) out += (out.empty() ? "" : "  -  ") + input_map::key_label(k);
    if (m.pad[a] != input_map::kPadNone) out += (out.empty() ? "controller " : "  -  controller ") + std::string(input_map::pad_label(m.pad[a]));
    return out.empty() ? "not bound" : out;
}

// the table (List view)
void controls_list(input_map::Mapping& m, float h) {
    if (ImGui::BeginTable("map", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchSame,
                          ImVec2(0, h))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Wii U input", ImGuiTableColumnFlags_WidthStretch, 1.6f);
        ImGui::TableSetupColumn("Key");
        ImGui::TableSetupColumn("Key 2");
        ImGui::TableSetupColumn("Controller");
        ImGui::TableHeadersRow();
        for (int a = 0; a < input_map::kScreenshot; a++) {
            ImGui::PushID(a);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            const bool conflict = input_map::has_conflict(m, a);
            if (conflict) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.62f, 0.20f, 1.0f));
            ImGui::TextUnformatted(input_map::action_label(a));
            if (conflict) ImGui::PopStyleColor();
            for (int col = 0; col < 3; col++) {
                ImGui::TableNextColumn();
                std::string label;
                if (U.cap_action == a && (U.cap_col == col || (U.cap_col == kColAny && col != kColKey1))) label = "...";
                else if (col < 2) label = m.keys[a][col] == input_map::kNoKey ? "-" : input_map::key_label(m.keys[a][col]);
                else label = m.pad[a] == input_map::kPadNone ? "-" : input_map::pad_label(m.pad[a]);
                label += "##c" + std::to_string(col);
                if (ImGui::Button(label.c_str(), ImVec2(-FLT_MIN, 0)) && U.cap_action < 0) start_capture(a, col);
                if (binding_clear_requested(U.cap_action >= 0 || U.capture_completed))
                    clear_binding(a, col);
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
}

// ---------------------------------------------------------------- gyro (motion/motion.h)
void save_gyro(const motion::Settings& g) {
    hostui::post([g] {
        motion::set_settings(g);
        for (const char* k : motion::kKeys) hostui::set(k, motion::value_of(g, k));
    });
}
void load_gyro() {
    std::vector<std::pair<std::string, std::string>> saved;
    std::string v;
    for (const char* k : motion::kKeys)
        if (hostui::get(k, v)) saved.emplace_back(k, v);
    motion::set_settings(motion::from_saved(saved));
}
// the Gyro dialog (Controls > Controller > Gyro..., gyro_popup.h): what it changes is saved at once
void gyro_window(bool& open) {
    motion::Settings g = motion::settings(), before = g;
    const bool back = navigation_pressed(input_map::menu_input(input_map::kB));
    if (gyro::dialog(open, g, back)) g_pad_b_used = true;  // B closed the dialog: the menu stays open
    open = false;
    if (!(g == before)) save_gyro(g);
}

// ---------------------------------------------------------------- controllers (P6 of the controls plan)
// The controller setup (controller_setup.h) and its offer on a new controller's first press, Controller
// details (controller_details.h), Jump anywhere and the moon jump on inputs of their own, and which
// bindings the Controls tab edits: the shared ones, or one controller's own (input_map profiles).
// Idea from the GreenNaugahyde Android fork, reimplemented.
// the connected controller a setup is for: the one being edited, else the one in use, else the first
bool setup_target(std::string& guid, std::string& name) {
    const auto list = controller_details::ordered(input::controllers());
    if (g_edit_controller) {
        guid = g_edit_guid;
        name = g_edit_name;
        return true;
    }
    for (const auto& c : list)
        if (!c.is_virtual) {
            guid = c.guid;
            name = c.name;
            return true;
        }
    return false;
}

const input::ControllerInfo* find_controller(const std::vector<input::ControllerInfo>& list, const std::string& guid,
                                             const std::string& name) {
    for (const auto& c : list)
        if (!c.is_virtual && c.guid == guid && c.name == name) return &c;
    for (const auto& c : list)
        if (!c.is_virtual && ((!guid.empty() && c.guid == guid) || c.name == name)) return &c;
    return nullptr;
}

// Settings' frame: the setup and its offer, over any tab
void controller_setup_frame() {
    using namespace controller_setup;
    if (!setup_state().active() && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
        std::lock_guard<std::mutex> lk(g_offer_mu);
        if (!g_offers.empty()) {
            const auto [guid, name] = g_offers.front();
            g_offers.erase(g_offers.begin());
            if (input_map::setup_offer_due(input_map::current(), guid, name, false)) setup_state().begin(guid, name, true);
        }
    }
    if (!setup_state().active()) return;
    static std::vector<input::ControllerInfo> list;
    list = input::controllers();
    const input::ControllerInfo* pad = find_controller(list, setup_state().guid, setup_state().name);
    input_map::FaceLabel labels[4];
    for (int i = 0; i < 4; i++) labels[i] = pad ? input_map::FaceLabel(pad->labels[i]) : input_map::FaceLabel::kUnknown;
    Io io;
    io.values = pad && int(pad->values.size()) >= input_map::kPadCount ? pad->values.data() : nullptr;
    io.labels = labels;
    io.now = now_s();
    io.back = !setup_state().takes_controller() && navigation_pressed(input_map::menu_input(input_map::kB));
    const Answer a = frame(setup_state(), input_map::current(), io);
    if (io.back) g_pad_b_used = true;  // B answered the setup: the menu stays open
    // its own steps take the controller: no shortcut (hold Select closes the menu) while they run
    if (setup_state().takes_controller() != g_setup_capture) {
        g_setup_capture = setup_state().takes_controller();
        external_binding_capture(g_setup_capture);
    }
    if (a == Answer::kDone) {
        input_map::set_current(setup_state().result.mapping);
        LOG("[input] controller setup: %s has its own bindings%s", setup_state().name.c_str(),
            setup_state().result.jump_on ? "; Jump anywhere on" : "");
        if (setup_state().result.jump_on && !mods::jump_anywhere()) hostui::post([] { mods::manager::set_enabled("jump-anywhere", true); });
        g_edit_controller = true;  // the Controls tab shows what was made
        g_edit_guid = setup_state().guid;
        g_edit_name = setup_state().name;
        g_binding_choice_due = false;
    } else if (a == Answer::kNeverAsk) {
        input_map::Mapping m = input_map::current();
        m.setup_declined.push_back(input_map::controller_key(setup_state().guid, setup_state().name));
        input_map::set_current(m);
    }
    if (a != Answer::kNone && !setup_state().active() && g_setup_opened_menu.exchange(false)) {
        if (a != Answer::kDone) set_open(false, OpenReason::API);  // back to the game (after Done: Controls stays)
    }
    if (!setup_state().active() && g_setup_capture) {
        g_setup_capture = false;
        external_binding_capture(false);
    }
}

// The first-start question (controls plan P8; touch_style.h ask_first_start): "Use the new touch controls?",
// once, over the game's first pictures on a touch device. Test aid on the Mac: WWHD_TEST_TOUCH_QUESTION=1 asks it
// there (never answered by the test: an answer is saved) and takes a screenshot of it.
std::atomic<bool> g_touch_question{false}, g_question_opened_menu{false};
void touch_question_check(bool open) {
    static bool decided = false;
    if (decided || render::frame_count() < 120) return;  // (the game's first pictures are up)
    decided = true;
#ifdef __ANDROID__
    // test runs (WWHD_NO_HOST_INPUT, e.g. tools/android/bench_phone.py) read no settings.ini, so the question
    // would open Settings over every run; they skip it unless the test asks for it
    const bool touch = !getenv("WWHD_NO_HOST_INPUT") || getenv("WWHD_TEST_TOUCH_QUESTION");
#else
    const bool touch = getenv("WWHD_TEST_TOUCH_QUESTION") != nullptr;
#endif
    if (!touch_style::ask_first_start(touch, gfx::g_touch_controls.load(), touch_options::style_saved(), touch_options::first_start_asked()))
        return;
    LOG("[touch] first start: asking which touch controls to use");
    g_touch_question = true;
    if (!open) {
        g_question_opened_menu = true;
        set_open(true, OpenReason::API);
    }
}
void touch_question_frame() {
    if (!g_touch_question.load()) return;
    const bool back = navigation_pressed(input_map::menu_input(input_map::kB));
    const touch_question::Answer answer = touch_question::frame(back);
    if (back) g_pad_b_used = true;
    static int test_frames = 0;
    if (getenv("WWHD_TEST_TOUCH_QUESTION") && ++test_frames == 30) screenshot::request();
    if (answer == touch_question::kNone) return;
    const bool flexible = answer == touch_question::kNew;
    hostui::post([flexible] { touch_options::answer_first_start(flexible); });
    LOG("[touch] first start: %s touch controls", flexible ? "the new (Flexible)" : "the classic");
    g_touch_question = false;
    if (g_question_opened_menu.exchange(false)) set_open(false, OpenReason::API);
}

// ---- the iPhone GamePad (remote_pad.h): its section in Controls and the pairing dialog
std::atomic<bool> g_pairing_opened_menu{false};  // the dialog opened the menu: it closes it again

// Settings' frame, over any tab: a phone waits for its code. Closes by itself once the phone paired
// (or the code expired); "Don't pair" (or the X, a tap outside, Esc, B) refuses it.
void remote_pad_pairing_frame() {
    constexpr const char* kTitle = "Pair a phone##remotepad";
    const auto code = remote_pad::pairing_code();
    const bool open_now = ImGui::IsPopupOpen(kTitle);
    if (!code && !open_now) {
        if (g_pairing_opened_menu.exchange(false)) set_open(false, OpenReason::API);  // paired: back to the game
        return;
    }
    if (!popup::begin(kTitle, code && !open_now)) return;
    const bool back = navigation_pressed(input_map::menu_input(input_map::kB));
    const bool dismissed = popup::dismissed(back);
    if (dismissed && back) g_pad_b_used = true;
    if (!code) {
        ImGui::CloseCurrentPopup();
        popup::end();
        return;
    }
    ImGui::PushTextWrapPos(popup::wrap_pos(28));
    ImGui::TextWrapped("%s wants to be the GamePad. Type this code in the GamePad app on the phone:",
                       code->device.c_str());
    ImGui::Spacing();
    ImGui::PushFont(nullptr, ImGui::GetFontSize() * 2.4f);  // the code, large enough to read from the couch
    ImGui::Text("%03u %03u", code->code / 1000, code->code % 1000);
    ImGui::PopFont();
    ImGui::Spacing();
    note("Pair only a phone you know: it will play the game. The code works for 2 minutes and 3 tries.");
    ImGui::PopTextWrapPos();
    if (ImGui::Button("Don't pair") || dismissed) {
        LOG("[remote pad] pairing refused");
        remote_pad::refuse_pairing();
        ImGui::CloseCurrentPopup();
    }
    popup::end();
}

// Controls > Phone GamePad
void r_controls_remote_pad() {
    if (!remote_pad::host_supported()) return;
    bool v;
    if (check("Use a phone as the GamePad", remote_pad::enabled(), &v, !remote_pad::env_forced())) {
        remote_pad::set_enabled(v);
        hostui::post([v] { hostui::set("remotePad", v ? "1" : "0"); });
    }
    help(s2::help_of("controls.remote_pad"));
    if (remote_pad::env_forced()) note("WWHD_REMOTE_PAD keeps it on.");
    // the phone's picture is encoded on the Metal path only (gfx/remote_video.mm); while the option is on, Metal is
    // the default renderer (render::default_api), but a chosen Vulkan stays
    if (render::can_choose() && remote_pad::enabled() && render::active() == render::Api::Vulkan)
        note(render::preferred() == render::Api::Metal
                 ? "The phone shows the GamePad picture only with Metal: the game uses Metal from the next start."
                 : "The phone shows the GamePad picture only with Metal (Graphics > Renderer); controls and sound work with Vulkan.");
    const remote_pad::Status st = remote_pad::status();
    const remote_pad::HostVideo video = remote_pad::host_video();  // (Linux: remote_pad/host_video.h)
    if (st.connected && st.video && !video.problem.empty())
        note("No picture on the phone: %s. Controls and sound work without it.", video.problem.c_str());
    if (st.connected) {
        std::string what = st.video && video.problem.empty() ? "the GamePad screen" : "no picture";
        what += st.audio ? " and sound" : "";
        note("Connected: %s%s%s (%s).", st.device.c_str(), st.controller.empty() ? "" : " with ",
             st.controller.c_str(), what.c_str());
    } else if (st.listening && st.advertised) {
        note("Waiting for the phone: open GamePad on the phone (UDP port %u).", (unsigned)st.port);
    } else if (st.listening) {
        note("Waiting for the phone: open GamePad on the phone and enter this computer's address (UDP port %u).",
             (unsigned)st.port);
    }
    if (const size_t n = remote_pad::paired_phones()) {
        note("%zu paired phone%s.", n, n == 1 ? "" : "s");
        flow::next(flow::button("Forget paired phones"));
        if (ImGui::Button("Forget paired phones")) remote_pad::forget_paired_phones();
        help(s2::help_of("controls.remote_pad_forget"));
    }
}

void start_controller_setup(const std::string& guid, const std::string& name) {
    setup_state().begin(guid, name, false);
}

// Controls profile chooser, with optional setup and controller-details actions.
void controller_row(bool tools = true) {
    const input_map::Mapping cur = input_map::current();
    const auto connected = controller_details::ordered(input::controllers());
    const auto entries = input_map::binding_targets(cur, connected);
    std::string active_guid, active_name;
    input_map::active_controller(active_guid, active_name);
    if (U.cap_action < 0 && g_binding_choice_due.exchange(false)) {  // the page opens on the controller in use
        bool own = false;
        std::string guid, name;
        if (g_binding_choice.open(cur, active_guid, active_name, own, guid, name)) {
            g_edit_controller = own;
            g_edit_guid = guid;
            g_edit_name = name;
        }
    }
    if (g_edit_controller) { // still listed (connected or with bindings of its own)?
        bool listed = false;
        for (const auto& e : entries)
            listed |= e.guid == g_edit_guid && e.name == g_edit_name;
        if (!listed)
            g_edit_controller = false;
    }
    const bool own = g_edit_controller && edit_index(cur) >= 0;
    const std::string preview =
        !g_edit_controller ? std::string("All controllers") : g_edit_name + (own ? " (its own)" : " (shared)");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Bindings for");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(
        std::min(ImGui::GetFontSize() * 16, std::max(ImGui::GetFontSize() * 8, ImGui::GetContentRegionAvail().x)));
    if (ImGui::BeginCombo("##bindings_for", preview.c_str())) {
        if (selectable("All controllers (shared)", !g_edit_controller)) {
            g_edit_controller = false;
            g_binding_choice.choose(active_guid, active_name);
        }
        for (size_t i = 0; i < entries.size(); i++) {
            const auto& e = entries[i];
            const bool has = input_map::profile_index(cur, e.guid, e.name) >= 0;
            const std::string label = e.name + (has ? " - its own buttons" : " - the shared buttons") +
                                      (e.connected ? "" : " (not connected)") + "##pad" + std::to_string(i);
            if (selectable(label.c_str(), g_edit_controller && e.guid == g_edit_guid && e.name == g_edit_name)) {
                g_edit_controller = true;
                g_edit_guid = e.guid;
                g_edit_name = e.name;
                g_binding_choice.choose(active_guid, active_name);
            }
        }
        ImGui::EndCombo();
    }
    help(s2::help_of("controls.bindings_for"));
    if (tools) {
        if (g_edit_controller) {
            const char* label = own ? "Use the shared buttons" : "Give it its own buttons";
            flow::next(flow::button(label));
            if (ImGui::Button(label)) {
                input_map::Mapping m = cur;
                if (own)
                    input_map::remove_profile(m, input_map::profile_index(m, g_edit_guid, g_edit_name));
                else
                    input_map::ensure_profile(m, g_edit_guid, g_edit_name);
                input_map::set_current(m);
            }
        }
        std::string guid, name;
        const bool target = setup_target(guid, name);
        flow::next(flow::button("Set up controller..."));
        ImGui::BeginDisabled(!target);
        if (ImGui::Button("Set up controller..."))
            start_controller_setup(guid, name);
        ImGui::EndDisabled();
        help(target ? "Face buttons by position or by letters, where Jump anywhere goes, and a Try it screen."
                    : "Connect a controller to set it up.");
        flow::next(flow::button("Controller details..."));
        if (ImGui::Button("Controller details..."))
            g_details_open = true;
        help(s2::help_of("controls.controller_details"));
    }
    // the shared bindings while the controller in use plays with its own: edits here don't reach it
    if (!own) {
        const std::string notice = input_map::shared_view_notice(cur, active_guid, active_name);
        if (!notice.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.62f, 0.20f, 1.0f));
            ImGui::TextWrapped("%s", notice.c_str());
            ImGui::PopStyleColor();
        }
    }
}

// Slow walk (issue #626): hold its input and the left stick (keys or a controller) walks at a share of
// its tilt. Its own line under the jumps: a controller input and a key, and the share.
void slow_walk_row(const input_map::Mapping& m) {
    using namespace input_map;
    ImGui::PushID("slowwalk");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Slow walk (hold)");
    for (int col : {(int)kColPad, (int)kColKey0}) {
        std::string label = U.cap_action == kSlowWalk && (U.cap_col == col || U.cap_col == kColAny) ? std::string("Press...")
                          : col == kColPad ? (m.pad[kSlowWalk] == kPadNone ? std::string("-") : std::string(pad_short_label(m.pad[kSlowWalk])))
                                           : (m.keys[kSlowWalk][0] == kNoKey ? std::string("-") : key_short_label(m.keys[kSlowWalk][0]));
        label += "##s" + std::to_string(col);
        flow::next(flow::button(label.c_str()));
        if (ImGui::Button(label.c_str()) && U.cap_action < 0) start_capture(kSlowWalk, col);
        if (binding_clear_requested(U.cap_action >= 0 || U.capture_completed)) clear_binding(kSlowWalk, col);
        help(col == kColPad ? "Controller input: press to change. A button the game uses asks what happens to its use."
                            : "Key: press to change.");
    }
    float share = std::round(m.slow_walk_share * 100.0f);
    const float width = flow::item_width(ImGui::GetFontSize() * 9, "Speed", ImGui::GetFontSize() * 6);
    flow::next(flow::labeled(width, "Speed"));
    ImGui::SetNextItemWidth(width);
    if (ImGui::SliderFloat("Speed", &share, kMinSlowWalk * 100.0f, kMaxSlowWalk * 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) {
        input_map::Mapping e = edit_current();
        e.slow_walk_share = std::clamp(std::round(share) / 100.0f, kMinSlowWalk, kMaxSlowWalk);
        edit_set(e);
    }
    help(s2::help_of("controls.slow_walk_speed"));
    ImGui::PopID();
}

// Menu confirm / Menu back (issue #858): the menus' A and B on inputs of their own, outside play only (the
// title, file select, menus, talks, choices and this overlay). Unbound ("as A" / "as B"): A and B's inputs.
void menu_rows(const input_map::Mapping& m) {
    using namespace input_map;
    for (int a : {(int)kMenuConfirm, (int)kMenuBack}) {
        ImGui::PushID(a);
        if (a == kMenuBack) flow::next(flow::text(action_label(a)), 24);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(action_label(a));
        const char* same = a == kMenuConfirm ? "as A" : "as B";
        // unbound, it may have the other one's swapped input (input_map::menu_pads): shown as "(swap)"
        const int i = a == kMenuConfirm ? 0 : 1;
        const int pad = menu_pads(m.pad)[i], key = menu_keys(m)[i][0];
        for (int col : {(int)kColPad, (int)kColKey0}) {
            std::string label = U.cap_action == a && (U.cap_col == col || U.cap_col == kColAny) ? std::string("Press...")
                              : col == kColPad ? (m.pad[a] != kPadNone ? std::string(pad_short_label(m.pad[a]))
                                                  : pad != kPadNone  ? std::string(pad_short_label(pad)) + " (swap)"
                                                                     : std::string(same))
                                               : (m.keys[a][0] != kNoKey ? key_short_label(m.keys[a][0])
                                                  : key != kNoKey        ? key_short_label(key) + " (swap)"
                                                                         : std::string(same));
            label += "##m" + std::to_string(col);
            flow::next(flow::button(label.c_str()));
            if (ImGui::Button(label.c_str()) && U.cap_action < 0) start_capture(a, col);
            if (binding_clear_requested(U.cap_action >= 0 || U.capture_completed)) clear_binding(a, col);
            help(a == kMenuConfirm
                     ? "Confirms in menus, talks, choices, the title and file select and in Settings, instead of A. "
                       "Link's A in play stays as bound. Unbound (\"as A\"): A's inputs confirm, as before. "
                       "Right-click or X clears it."
                     : "Goes back in menus, talks, choices, the title and file select and in Settings, instead of B. "
                       "Link's B (the sword) in play stays as bound. Unbound (\"as B\"): B's inputs go back, as before. "
                       "Right-click or X clears it.");
        }
        ImGui::PopID();
    }
}

// Jump anywhere, the moon jump and the slow walk: their own inputs (they never press the game's L)
void jump_row(const input_map::Mapping& m) {
    using namespace input_map;
    for (int a : {(int)kJump, (int)kMoonJump}) {
        ImGui::PushID(a);
        if (a == kMoonJump) flow::next(flow::text("Moon jump"), 24);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(a == kJump ? "Jump anywhere" : "Moon jump");
        for (int col : {(int)kColPad, (int)kColKey0}) {
            std::string label = U.cap_action == a && (U.cap_col == col || U.cap_col == kColAny) ? std::string("Press...")
                              : col == kColPad ? (m.pad[a] == kPadNone ? std::string("-") : std::string(pad_short_label(m.pad[a])))
                                               : (m.keys[a][0] == kNoKey ? std::string("-") : key_short_label(m.keys[a][0]));
            label += "##j" + std::to_string(col);
            flow::next(flow::button(label.c_str()));
            if (ImGui::Button(label.c_str()) && U.cap_action < 0) start_capture(a, col);
            if (binding_clear_requested(U.cap_action >= 0 || U.capture_completed)) clear_binding(a, col);
            help(col == kColPad ? "Controller input: press to change. A button the game uses asks what happens to its use."
                                : "Key: press to change.");
        }
        ImGui::PopID();
    }
    if (!mods::jump_anywhere() || !mods::infinite(mods::kMoonJump)) {
        flow::next(flow::text(mods::jump_anywhere() ? "(moon jump: Mods > Cheats)" : "(off: Mods > Jump anywhere)"));
        ImGui::TextDisabled("%s", mods::jump_anywhere() ? "(moon jump: Mods > Cheats)" : "(off: Mods > Jump anywhere)");
    }
    slow_walk_row(m);
    menu_rows(m);
}

// The item ring (mods/item_ring.h): hold X, Y or R to pick an item. One switch (on for touch by default,
// off for controllers: it holds a tap back for a moment), the game's pace while it is open, and the item
// buttons' names. Each applies at once.
void item_ring_rows() {
    ImGui::PushID("itemring");
    auto row = [](const char* title, int cur, std::initializer_list<const char*> labels, void (*set)(int)) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(title);
        int i = 0;
        for (const char* l : labels) {
            flow::next(flow::check(l));
            if (radio(l, cur == i)) hostui::post([set, i] { set(i); });
            i++;
        }
    };
    row("Item ring", mods::item_ring_mode(), {"Off", "Touch only", "Touch and controllers"}, mods::set_item_ring_mode);
    help(s2::help_of("controls.item_ring"));
    ImGui::BeginDisabled(mods::item_ring_mode() == 0);
    row("While the ring is open", mods::item_ring_pace(), {"Normal", "Slow motion", "Paused"}, mods::set_item_ring_pace);
    help(s2::help_of("controls.item_ring_pace"));
    ImGui::EndDisabled();
    row("Item button names", mods::item_button_names(), {"X Y R", "A1 A2 A3", "Automatic"}, mods::set_item_button_names);
    help(s2::help_of("controls.item_button_names"));
    ImGui::PopID();
}

// camera extras (mods/steer.cpp): each applies at once
void r_controls_steer_mode() {
    int mode = mods::steer_mode();
    if (combo("Walking direction", &mode, "Follows the camera (as the game)\0Kept while you turn the camera\0Kept while the stick is held\0"))
        hostui::post([mode] { mods::set_steer_mode(mode); });
    help(s2::help_of("controls.steer_mode"));
}
void r_controls_camera_swing() {
    bool v;
    if (mods::steer_mode() == 0) ImGui::BeginDisabled();
    if (check("Camera swings behind Link", mods::camera_swing(), &v)) hostui::post([v] { mods::set_camera_swing(v); });
    help(s2::help_of("controls.camera_swing"));
    if (mods::steer_mode() == 0) ImGui::EndDisabled();
}
void r_controls_direct_boat_speed() {
    bool v;
    if (check("Direct camera as fast on the boat", mods::direct_boat_speed(), &v)) hostui::post([v] { mods::set_direct_boat_speed(v); });
    help(s2::help_of("controls.direct_boat_speed"));
}
void r_controls_pinch_fov() {
#ifdef __ANDROID__
    bool v;
    if (check("Pinch changes the field of view", mods::pinch_fov_on(), &v)) hostui::post([v] { mods::set_pinch_fov_on(v); });
    help(s2::help_of("controls.pinch_fov"));
#endif
}
// talks, answers and shops by touch or mouse, hold to go on (mods/touch_talk.cpp): each applies at once
void talk_by_row() {
    bool v;
#ifdef __ANDROID__
    const char* by = "Talks, answers and shops by touch";
    const char* how = s2::help_of("controls.touch_talk");
#else
    const char* by = "Talks, answers and shops by mouse";
    const char* how = s2::help_of("controls.mouse_talk");
#endif
    if (check(by, mods::touch_talk_on(), &v)) hostui::post([v] { mods::set_touch_talk_on(v); });
    help(how);
}
void r_controls_touch_talk() {
#ifdef __ANDROID__
    talk_by_row();
#endif
}
void r_controls_mouse_talk() {
#ifndef __ANDROID__
    talk_by_row();
#endif
}
void r_controls_pad_hold_a() {
    bool v;
    if (check("Hold A to go on in talks", mods::pad_hold_a_on(), &v)) hostui::post([v] { mods::set_pad_hold_a_on(v); });
    help(s2::help_of("controls.pad_hold_a"));
}
void r_controls_talk_hold_ff() {
    bool v;
    if (check("Fast forward while a talk is held", mods::talk_hold_ff_on(), &v)) hostui::post([v] { mods::set_talk_hold_ff_on(v); });
    help(s2::help_of("controls.talk_hold_ff"));
}
void talk_rows() {
    talk_by_row();
    r_controls_pad_hold_a();
    r_controls_talk_hold_ff();
}
// Keep automatic-resolution hints beside their choices when there is room.
void controls_resolved_note(const std::string& text) {
    flow::next(flow::text(text.c_str()));
    ImGui::TextDisabled("%s", text.c_str());
}

void controls_bindings_page(input_map::Mapping& m, bool pro) {
    controller_row();
    m = edit_current();
    const bool compact = ImGui::GetContentRegionAvail().x < 900;
    bool list_view = U.list_view || compact;
    ImGui::BeginDisabled(compact);
    if (ImGui::Checkbox("List view", &list_view))
        U.list_view = list_view;
    ImGui::EndDisabled();
    help(compact ? "The list keeps every binding readable in this window. Widen it to use the controller drawing."
                 : "A plain table of all inputs instead of the controller drawing.");
    jump_row(m);
    // status line: capture prompt > note > hovered input > duplicates > help
    std::string status;
    ImVec4 sc(0.70f, 0.78f, 0.84f, 1.0f);
    if (U.cap_action >= 0) {
        sc = ImVec4(1.0f, 0.85f, 0.35f, 1.0f);
        status = std::string(input_map::action_label(U.cap_action)) + ": " +
                 (U.cap_col == kColPad   ? "press a controller button or stick direction (the next input is recorded)"
                  : U.cap_col == kColAny ? "press a key, mouse button or controller button (the next input is recorded)"
                                         : "press a key or mouse button (the next input is recorded)");
    } else if (!U.cap_note.empty()) {
        status = U.cap_note;
    } else if (U.hover_action >= 0) {
        status = std::string(input_map::action_label(U.hover_action)) + "  -  " + summary(m, U.hover_action) +
                 ".  A / Enter / click: rebind; X / Delete / right-click: clear.";
    } else if (int n = input_map::conflict_count(m)) {
        sc = ImVec4(1.0f, 0.62f, 0.20f, 1.0f);
        status = std::to_string(n) + " input(s) are bound to more than one action (orange).";
    } else {
        status = "Select a controller button or a binding to change it. Changes are saved automatically.";
    }
    // The drawing owns a full page. Reserve the actual wrapped status height.
    const float bottom = ImGui::CalcTextSize(status.c_str(), nullptr, false, ImGui::GetContentRegionAvail().x).y +
                         ImGui::GetStyle().ItemSpacing.y;
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const bool use_list = U.list_view || compact;
    const float h = std::max(use_list ? ImGui::GetFrameHeightWithSpacing() * 3 : 360.0f, avail.y - bottom);
    U.hover_action = -1;
    if (use_list) {
        controls_list(m, h);
    } else {
        ControlsView cv;
        cv.m = m;
        cv.pro = pro;
        cv.cap_action = U.cap_action;
        cv.cap_col = U.cap_col;
        static float live[input_map::kPadCount];
        std::copy(std::begin(U.values), std::end(U.values), live);
        test_pad(live);
        cv.pad = live;
        cv.t = now_s();
        // live display: pressed inputs and stick deflection through the current mapping, from the raw
        // host state (as the Controls window's poll; camera inversion left out)
        static bool keys[256];
        for (int i = 0; i < 256; i++)
            keys[i] = g_held_keys[i].load(std::memory_order_relaxed);
        cv.keys = keys;
        for (int a = 0; a < input_map::kScreenshot; a++) {
            float x = 0;
            for (int key : m.keys[a])
                if (key != input_map::kNoKey && keys[key])
                    x = 1;
            if (int p = m.pad[a]; p != input_map::kPadNone)
                x = std::max(x, live[p]);
            cv.act[a] = x;
        }
        input::PadState ks = input_map::keyboard_state(m, keys), cs = input_map::controller_state(m, live);
        const bool kl = ks.lx || ks.ly, kr = ks.rx || ks.ry;
        cv.stick[0][0] = kl ? ks.lx : cs.lx;
        cv.stick[0][1] = kl ? ks.ly : cs.ly;
        cv.stick[1][0] = kr ? ks.rx : cs.rx;
        cv.stick[1][1] = kr ? ks.ry : cs.ry;
        draw_controls(cv, avail.x, h);
        U.hover_action = cv.hover_action;
        if (cv.start_action >= 0)
            start_capture(cv.start_action, cv.start_col);
        if (cv.clear_action >= 0)
            clear_binding(cv.clear_action, cv.clear_col);
    }
    ImGui::PushStyleColor(ImGuiCol_Text, sc);
    ImGui::TextWrapped("%s", status.c_str());
    ImGui::PopStyleColor();
}

void r_controls_pro_controller() {
    const bool pro = input::pro_controller();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Keyboard and controllers act as");
    flow::next(flow::check("Wii U GamePad"));
    // the choice is saved (issue #26: every start went back to the GamePad and showed its screen)
    if (radio("Wii U GamePad", !pro))
        hostui::post([] {
            hostui::set_pro_controller(false);
            hostui::set("proController", "0");
        });
    flow::next(flow::check("Wii U Pro Controller"));
    if (radio("Wii U Pro Controller", pro))
        hostui::post([] {
            hostui::set_pro_controller(true);
            hostui::set("proController", "1");
        });
}
void r_controls_face_buttons() {
    input_map::Mapping m = edit_current();
    auto disabled_after = controls_resolved_note;
    // face-button preset (issue #78): which host face buttons drive A/B/X/Y
    const input_map::FaceLayout fl = input_map::face_layout(m);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Face buttons");
    flow::next(flow::check(input_map::face_layout_label(input_map::FaceLayout::kPosition)));
    if (radio(input_map::face_layout_label(input_map::FaceLayout::kPosition),
              !m.face_auto && !m.preset.gamecube && fl == input_map::FaceLayout::kPosition)) {
        input_map::apply_face_layout(m, input_map::FaceLayout::kPosition);
        edit_set(m);
    }
    flow::next(flow::check(input_map::face_layout_label(input_map::FaceLayout::kLabels)));
    if (radio(input_map::face_layout_label(input_map::FaceLayout::kLabels),
              !m.face_auto && !m.preset.gamecube && fl == input_map::FaceLayout::kLabels)) {
        input_map::apply_face_layout(m, input_map::FaceLayout::kLabels);
        edit_set(m);
    }
    if (input_map::automatic_face_available(g_edit_controller)) {
        flow::next(flow::check("automatic"));
        if (radio("automatic", m.face_auto)) {
            input_map::set_face_auto(m, true);
            edit_set(m);
        }
    }
    help(s2::help_of("controls.face_buttons"));
    if (m.face_auto) {
        disabled_after(std::string("Using ") + input_map::face_layout_label(fl));
    } else if (!m.preset.gamecube && fl == input_map::FaceLayout::kCustom) {
        disabled_after("Custom bindings");
    }
    bool legacy_gc_faces = false;
    std::string gc_guid = g_edit_guid, gc_name = g_edit_name;
    if (!g_edit_controller)
        input_map::active_controller(gc_guid, gc_name);
    for (const auto& c : input::controllers())
        if (c.guid == gc_guid && c.name == gc_name)
            legacy_gc_faces = input_map::legacy_gamecube_faces(c);
    flow::next(flow::check("GameCube"));
    if (radio("GameCube", m.preset.gamecube)) {
        // A selected controller gets its own profile before applying the preset.
        if (g_edit_controller) {
            auto all = input_map::current();
            const int index = input_map::ensure_profile(all, g_edit_guid, g_edit_name);
            auto view = input_map::view_for(all, index);
            input_map::apply_gamecube(view, legacy_gc_faces);
            input_map::store_view(all, view, index);
            input_map::set_current(all);
        } else {
            input_map::apply_gamecube(m, legacy_gc_faces);
            edit_set(m);
        }
    }
    help(s2::help_of("controls.gamecube_layout"));
    flow::next(flow::button("Restore previous controller bindings"));
    ImGui::BeginDisabled(!m.preset.saved);
    if (ImGui::Button("Restore previous controller bindings")) {
        input_map::restore_pad_preset(m);
        edit_set(m);
    }
    ImGui::EndDisabled();
}
void r_controls_deadzone() {
    input_map::Mapping m = edit_current();
    // Device tuning (controls_options.h) wraps in a narrow window.
    controls_options::Values o;
    o.deadzone = m.deadzone;
    o.invert_camera_y = m.invert_camera_y;
    o.invert_camera_x = m.invert_camera_x;
    o.invert_x_available = mods::invert_camera_x_available();
    o.rumble = rumble::enabled();
    o.rumble_available = input::has_rumble();
#ifdef __ANDROID__
    o.phone_vibration = phone_rumble::choice.load();
#endif
    static bool gyro_open = false;
    const motion::Settings gs = motion::settings();
    const std::string gyro_label =
        std::string("Gyro: ") + (gs.source == motion::kOff ? "off" : motion::source_label(gs.source)) + "...";
    o.gyro_label = gyro_label.c_str();
    o.range[0] = m.left_range;
    o.range[1] = m.right_range;
    o.range_min = input_map::kMinStickRange;
    o.range_max = input_map::kMaxStickRange;
    const unsigned changed = controls_options::draw(o);
    if (changed & (controls_options::kDeadzone | controls_options::kInvert | controls_options::kRangeLeft |
                   controls_options::kRangeRight)) {
        m.deadzone = o.deadzone;
        m.invert_camera_y = o.invert_camera_y;
        m.invert_camera_x = o.invert_camera_x;
        m.left_range = o.range[0];
        m.right_range = o.range[1];
        edit_set(m);
    }
    if (changed & controls_options::kRumble) {
        const bool on = o.rumble;
        rumble::set_enabled(on);
        hostui::post([on] { game_settings::set_rumble(on); });
    }
#ifdef __ANDROID__
    if (changed & controls_options::kPhone) {
        const int phone = o.phone_vibration;
        phone_rumble::choice = static_cast<phone_rumble::Mode>(phone);
        hostui::post([phone] { hostui::set("phoneRumble", std::to_string(phone)); });
    }
#endif
    if (changed & controls_options::kGyro)
        gyro_open = true;
    gyro_window(gyro_open);
    if (changed & controls_options::kReset) {
        // the bindings shown: the shared ones (controllers keep their own) or this controller's
        input_map::Mapping d = input_map::Mapping::defaults();
        if (edit_index(input_map::current()) >= 0) {
            d = edit_current();
            d.pad = input_map::Mapping::defaults().pad;
        }
        edit_set(d);
    }
#ifdef __ANDROID__
    // a controller whose motion sensors or rumble Android doesn't hand to apps (no kernel driver)
    for (const auto& c : input::controllers()) {
        const std::string why = controller_details::missing_note(c, true);
        if (!why.empty())
            note("%s", why.c_str());
    }
#endif
}
void r_controls_settings_pause_page() {
    {
        const auto cur = input_map::current();
        bool v;
        if (check("Settings page in the pause menu", cur.settings_pause_page, &v)) {
            input_map::Mapping m = cur;
            m.settings_pause_page = v;
            input_map::set_current(m);
        }
        help(s2::help_of("controls.settings_pause_page"));
    }
}
void r_controls_l_turns_page() {
    {
        const auto cur = input_map::current();
        bool v;
        if (check("L turns the GamePad page", cur.l_turns_page, &v)) {
            input_map::Mapping m = cur;
            m.l_turns_page = v;
            input_map::set_current(m);
        }
        help(s2::help_of("controls.l_turns_page"));
    }
}
void r_controls_file_select_quit() {
    input_map::Mapping m = edit_current();
    bool v;
    if (check("File select Quit button", m.file_select_quit, &v)) {
        m.file_select_quit = v;
        edit_set(m);
    }
    help(s2::help_of("controls.file_select_quit"));
}
void r_controls_skip_controller_selection() {
    input_map::Mapping m = edit_current();
    bool v;
    if (check("Skip controller selection", m.skip_controller_selection, &v)) {
        m.skip_controller_selection = v;
        edit_set(m);
    }
    help(s2::help_of("controls.skip_controller_selection"));
}
void r_controls_background_input() {
#ifndef __ANDROID__
    input_map::Mapping m = edit_current();
    bool v;
    // issue #267 (not on Android: the app is in front or paused there). Saved with the controls; the host
    // applies it at once (input_sdl.cpp, gfx/input.mm); beside Skip, or below it in a narrow window
    flow::next(flow::check("Controller input in the background"), 24);
    if (check("Controller input in the background", m.background_controllers, &v)) {
        m.background_controllers = v;
        edit_set(m);
    }
    help(s2::help_of("controls.background_input"));
#endif
}
void r_controls_home_button() {
#ifndef __ANDROID__
    input_map::Mapping m = edit_current();
    // issue #757: Automatic leaves the button to Steam in Steam's Gaming Mode (input_map.h, input_sdl.cpp)
    int home = (int)m.home_button;
    if (combo("Home / Guide button", &home, "Automatic\0On\0Off\0")) {
        m.home_button = (input_map::Mapping::HomeButton)home;
        edit_set(m);
    }
    help(s2::help_of("controls.home_button"));
#endif
}
void controls_controller_page(input_map::Mapping& m, bool pro) {
    (void)pro;
    controller_row(false);
    m = edit_current();
    heading("Wii U controller");
    r_controls_pro_controller();
    heading("Face-button layout");
    r_controls_face_buttons();
    heading("Sticks, vibration and gyro");
    r_controls_deadzone();
    if (remote_pad::host_supported()) {
        heading("Phone GamePad");
        r_controls_remote_pad();
    }
    heading("Menus and background input");
    r_controls_settings_pause_page();
    r_controls_l_turns_page();
    r_controls_file_select_quit();
    r_controls_skip_controller_selection();
    r_controls_background_input();
    r_controls_home_button();
}

void r_controls_prompts() {
    auto disabled_after = controls_resolved_note;
    input_map::Mapping m = edit_current();
    using P = input_map::Mapping::Prompts;
    using N = input_map::Mapping::ShoulderNames;
    const input_map::PromptStyle look = input_map::prompt_style(m, input_map::pad_family(), input_map::input_device());
    ImGui::TextUnformatted("Button prompts");
    ImGui::PushID("prompts"); // "automatic" is also a face-buttons choice
    for (P p : {P::kAuto, P::kOriginal, P::kNintendo, P::kXbox, P::kPlayStation, P::kGameCube, P::kKeyboard}) {
        flow::next(flow::check(input_map::prompts_label(p)));
        if (radio(input_map::prompts_label(p), m.prompts == p)) {
            m.prompts = p;
            edit_set(m);
        }
    }
    ImGui::PopID();
    help(s2::help_of("controls.prompts"));
    if (m.prompts == P::kAuto) disabled_after(std::string("Using ") +
                   (look.face == input_map::FaceStyle::kPlayStation ? "PlayStation"
                    : look.face == input_map::FaceStyle::kXbox      ? "Xbox"
                    : look.face == input_map::FaceStyle::kKeyboard  ? "Keyboard / mouse"
                    : look.face == input_map::FaceStyle::kGameCube  ? "GameCube"
                                                                    : "original"));
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Shoulder names");
    ImGui::PushID("shoulders");
    for (N n : {N::kAuto, N::kNintendo, N::kNumbered, N::kXbox}) {
        flow::next(flow::check(input_map::shoulder_names_label(n)));
        if (radio(input_map::shoulder_names_label(n), m.shoulder_names == n)) {
            m.shoulder_names = n;
            edit_set(m);
        }
    }
    ImGui::PopID();
    help(s2::help_of("controls.shoulder_names"));
    if (m.shoulder_names == N::kAuto) disabled_after(std::string("Using ") +
                   (look.shoulders == input_map::ShoulderStyle::kXbox       ? "LB / RB / LT / RT"
                    : look.shoulders == input_map::ShoulderStyle::kNumbered ? "L1 / R1 / L2 / R2"
                    : look.shoulders == input_map::ShoulderStyle::kGameCube ? "L / R / Z"
                                                                            : "L / R / ZL / ZR"));
    // dimmed where the resolved look ignores them (#584); the saved choice stays as it is
    const bool colours_apply = input_map::face_colours_apply(look), text_apply = input_map::text_colours_apply(look);
    using F = input_map::Mapping::FaceColours;
    ImGui::BeginDisabled(!colours_apply);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Face button colours");
    ImGui::PushID("face-colours");  // "Xbox" and "GameCube" are also button prompts choices
    for (F f : {F::kOff, F::kXbox, F::kGameCube}) {
        flow::next(flow::check(input_map::face_colours_label(f)));
        if (radio(input_map::face_colours_label(f), m.face_colours == f)) {
            m.face_colours = f;
            edit_set(m);
        }
    }
    ImGui::PopID();
    ImGui::EndDisabled();
    help(s2::help_of("controls.face_colours"));
    if (!colours_apply) disabled_after(input_map::face_colours_note());
    else if (input_map::face_colours_shapes(m, look)) disabled_after(input_map::face_colours_shapes_note());
    bool text_colours = m.prompt_text_colours;  // its own line, after the colour choice
    ImGui::BeginDisabled(!text_apply);
    if (ImGui::Checkbox("Coloured face button text", &text_colours)) {
        m.prompt_text_colours = text_colours;
        edit_set(m);
    }
    ImGui::EndDisabled();
    help(s2::help_of("controls.prompt_text_colours"));
    if (!text_apply) disabled_after(input_map::text_colours_note());
}

// A built-in mod (mods/manager.cpp) as a row: its switch, its description and, while on, its options
// (builtin_options, as its page in Mods shows them). notes: also what its page in Mods says under the switch.
void builtin_row(const char* id, bool notes = false) {
    const auto* entry = mods::manager::find(id);
    if (!entry) return;
    bool enabled = entry->enabled();
    if (ImGui::Checkbox(entry->name, &enabled)) {
        const std::string key = id;
        hostui::post([key, enabled] { mods::manager::set_enabled(key, enabled); });
    }
    help(entry->description);
    if (notes && entry->restart_required) note("Changes apply after a restart.");
    if (notes)
        if (const char* o = getenv(entry->startup_env)) note("%s=%s overrides the saved choice at startup.", entry->startup_env, o);
    if (enabled)
        builtin_options(id);
}
void r_controls_mouse_camera() { builtin_row("mouse-camera"); }
void r_controls_direct_camera() { builtin_row("direct-camera"); }
void r_controls_mouse_wheel() {
    // issue #696: what the mouse wheel does (mods/mouse_wheel.h; the old First-person shortcut switch is First person)
    int wheel = mods::mouse_wheel_mode();
    if (combo("Mouse wheel", &wheel, "First person\0Zoom\0Bindings\0"))
        hostui::post([wheel] { mods::manager::set_mouse_wheel(wheel); });
    help(s2::help_of("controls.mouse_wheel"));
    if (wheel == 1) {  // Zoom: what it zooms (mouse_wheel.h Style) and how the camera catches up (kSmoothSeconds)
        ImGui::Indent();
        int zstyle = mods::wheel_zoom_style();
        if (combo("Wheel zoom", &zstyle, "Original\0Distance only\0"))
            hostui::post([zstyle] { mods::set_wheel_zoom_style(zstyle); });
        help(s2::help_of("controls.wheel_zoom_style"));
        int smooth = mods::wheel_zoom_smoothing();
        if (combo("Wheel zoom smoothing", &smooth, "Off\0" "0.15 s\0" "0.3 s\0" "0.5 s\0" "1 s\0"))
            hostui::post([smooth] { mods::set_wheel_zoom_smoothing(smooth); });
        help(s2::help_of("controls.wheel_zoom_smoothing"));
        ImGui::Unindent();
    }
}
void r_controls_stick_pitch() {
    // issue #661: the right stick's up/down in the follow camera (mods/camera.cpp look_pitch; saved, applies at once)
    int pitch = mods::camera_stick_pitch() ? 1 : 0;
    if (combo("Right stick up/down", &pitch, "Zoom (original)\0Look up and down\0"))
        hostui::post([pitch] { mods::set_camera_stick_pitch(pitch == 1); });
    help(s2::help_of("controls.stick_pitch"));
    // issue #688: with Look up and down, the original zoom while a Wii U button is held (mods/camera_zoom_hold.h)
    if (pitch == 1) {
        ImGui::Indent();
        int hold = mods::camera_zoom_hold();
        if (combo("Zoom while holding", &hold, "Off\0L\0ZL (targeting)\0"))
            hostui::post([hold] { mods::set_camera_zoom_hold(hold); });
        help(s2::help_of("controls.zoom_hold"));
        ImGui::Unindent();
    }
}
void r_controls_aim_left_stick() {
    // issue #666: which controller stick aims in first person (mods/camera.cpp aim_stick_filter; saved, applies at once)
    int aim = mods::aim_left_stick() ? 1 : 0;
    if (combo("First-person aiming", &aim, "Right stick (HD)\0Left stick (classic)\0"))
        hostui::post([aim] { mods::set_aim_left_stick(aim == 1); });
    help(s2::help_of("controls.aim_left_stick"));
}
void controls_camera_page() {
    heading("Camera controls");
    r_controls_mouse_camera();
    r_controls_direct_camera();
    r_controls_mouse_wheel();
    r_controls_stick_pitch();
    r_controls_aim_left_stick();
    heading("Movement and sailing");
    r_controls_steer_mode();
    r_controls_camera_swing();
    r_controls_direct_boat_speed();
    r_controls_pinch_fov();
}

void controls_gameplay_page() {
    heading("Item selection");
    item_ring_rows();
    heading("Talks, answers and shops");
    talk_rows();
}

// Pages hold presentation state only; no controls.json migration is needed.
void controls_dialogs();
void tab_controls() {
    input_map::Mapping m = edit_current();
    const bool pro = input::pro_controller();
    if (ImGui::BeginTabBar("controls_sections", ImGuiTabBarFlags_FittingPolicyScroll)) {
        if (ImGui::BeginTabItem("Bindings", nullptr, U.select_controls_page == 0 ? ImGuiTabItemFlags_SetSelected : 0)) {
            if (U.controls_page != 0) {
                U.cap_action = -1;
                g_capturing_keys = false;
                U.cap_note.clear();
            }
            U.controls_page = 0;
            ImGui::BeginChild("BindingsPage", ImVec2(0, 0), ImGuiChildFlags_NavFlattened);
            controls_bindings_page(m, pro);
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Controller", nullptr,
                                U.select_controls_page == 1 ? ImGuiTabItemFlags_SetSelected : 0)) {
            if (U.controls_page != 1) {
                U.cap_action = -1;
                g_capturing_keys = false;
                U.cap_note.clear();
            }
            U.controls_page = 1;
            ImGui::BeginChild("ControllerPage", ImVec2(0, 0), ImGuiChildFlags_NavFlattened);
            controls_controller_page(m, pro);
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Prompts", nullptr, U.select_controls_page == 2 ? ImGuiTabItemFlags_SetSelected : 0)) {
            if (U.controls_page != 2) {
                U.cap_action = -1;
                g_capturing_keys = false;
                U.cap_note.clear();
            }
            U.controls_page = 2;
            ImGui::BeginChild("PromptsPage", ImVec2(0, 0), ImGuiChildFlags_NavFlattened);
            heading("In-game button prompts");
            r_controls_prompts();
            m = edit_current();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Camera", nullptr, U.select_controls_page == 3 ? ImGuiTabItemFlags_SetSelected : 0)) {
            if (U.controls_page != 3) {
                U.cap_action = -1;
                g_capturing_keys = false;
                U.cap_note.clear();
            }
            U.controls_page = 3;
            ImGui::BeginChild("CameraPage", ImVec2(0, 0), ImGuiChildFlags_NavFlattened);
            controls_camera_page();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Gameplay", nullptr, U.select_controls_page == 4 ? ImGuiTabItemFlags_SetSelected : 0)) {
            if (U.controls_page != 4) {
                U.cap_action = -1;
                g_capturing_keys = false;
                U.cap_note.clear();
            }
            U.controls_page = 4;
            ImGui::BeginChild("GameplayPage", ImVec2(0, 0), ImGuiChildFlags_NavFlattened);
            controls_gameplay_page();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        U.select_controls_page = -1;
        ImGui::EndTabBar();
    }
    controls_dialogs();
}
// the question when Jump or the moon jump takes a game button, and Controller details (the Controls tab and page)
void controls_dialogs() {
    const bool back = navigation_pressed(input_map::menu_input(input_map::kB));
    if (g_displace.active()) {
        input_map::Mapping view = edit_current();
        if (controller_setup::displace_dialog(g_displace, view, back))
            edit_set(view);
        if (back)
            g_pad_b_used = true;
    }
    if (controller_details::dialog(g_details_open, input::controllers(), input_map::current(),
#ifdef __ANDROID__
                                   true,
#else
                                   false,
#endif
                                   back))
        g_pad_b_used = true;
    g_details_open = false;
}

int saved_language() {
    std::string v;
    if (hostui::get("language", v) && !v.empty()) {
        int l = atoi(v.c_str());
        if (l >= 0 && l < game_lang::kLanguages) return l;
    }
    return 1;
}

// the region of the saved language when it comes from a language source (game_lang::kNoRegion: the game's own)
int saved_language_region() {
    std::string v;
    if (hostui::get("language_region", v)) {
        const int r = game_lang::region_from_code(v);
        if (r != game_lang::kUsa) return r;
    }
    return game_lang::kNoRegion;
}

// "English, French and Spanish"
std::string language_list(const std::vector<int>& langs) {
    std::string s;
    for (size_t k = 0; k < langs.size(); k++)
        s += std::string(k == 0 ? "" : k + 1 == langs.size() ? " and " : ", ") + game_lang::name(langs[k]);
    return s;
}

void choose_language(int language, int region) {
    U.language = language;
    U.language_region = region;
    hostui::post([language, region] {
        hostui::set("language", std::to_string(language));
        hostui::set("language_region", game_lang::region_code(region));
    });
}

// with_heading: the About tab's heading (a Settings 2.0 section has its own)
void system_language(bool with_heading) {
    const char* env = getenv("WWHD_LANGUAGE");
    const bool env_set = env && *env;
    char* end = nullptr;
    const long env_value = env_set ? strtol(env, &end, 10) : 1;
    const int env_language = env_set && !*end && env_value >= 0 && env_value < game_lang::kLanguages ? (int)env_value : 1;
    if (U.language < 0) {
        U.language = saved_language();
        U.language_region = saved_language_region();
        const game_lang::Start now = game_lang::current();
        U.language_at_start = now.language;  // the game reads it early in the boot
        U.language_region_at_start = now.pack ? now.region : game_lang::kNoRegion;
        if (U.language_at_start < 0) {
            const game_lang::Start s = game_lang::choose(env_set ? env_language : U.language,
                                                         env_set ? game_lang::kNoRegion : U.language_region);
            U.language_at_start = s.language;
            U.language_region_at_start = s.pack ? s.region : game_lang::kNoRegion;
        }
    }
    const std::vector<int>& avail = game_lang::available();
    if (with_heading) heading("Console language (applies on the next start)");
    if (avail.empty())
        note("The game picks its text language from the console language. Its language packs (content/Common/Pack) "
             "were not found, so every language is offered; the game shows only those its disc carries.");
    else
        note("The game picks its text language from the console language. This game (%s) contains %s; the other "
             "languages need a disc that carries them.", game_lang::region().c_str(), language_list(avail).c_str());
    ImGui::BeginDisabled(env_set);
    for (int i : {1, 2, 5, 3, 4, 8, 9, 10, 7, 0, 6, 11}) {
        if (i != 1 && i != 3 && i != 9 && i != 0) flow::next(flow::check(game_lang::name(i)));  // rows of three
        if (radio(game_lang::name(i), U.language == i && U.language_region == game_lang::kNoRegion,
                  game_lang::is_available(i)))
            choose_language(i, game_lang::kNoRegion);
    }
    // the languages of the language sources (a European or Japanese disc of the player's, set up with
    // the setup's --language-source): docs/language-packs.md
    for (int region : {(int)game_lang::kEurope, (int)game_lang::kJapan}) {
        const std::vector<int> langs = game_lang::source_languages(region);
        if (langs.empty()) continue;
        heading(region == game_lang::kEurope ? "From your European game (language source, experimental)"
                                             : "From your Japanese game (language source, experimental)");
        for (size_t k = 0; k < langs.size(); k++) {
            if (k % 3) ImGui::SameLine();
            const std::string label = std::string(game_lang::name(langs[k])) + " (" + game_lang::region_name(region) + ")";
            if (radio(label.c_str(), U.language == langs[k] && U.language_region == region))
                choose_language(langs[k], region);
        }
    }
    if (!game_lang::source_languages(game_lang::kJapan).empty())
        note("Japanese language sources are untested so far: report what looks wrong.");
    ImGui::EndDisabled();
    const bool from_source = U.language_region != game_lang::kNoRegion &&
                             game_lang::source_pack(U.language, U.language_region) != nullptr;
    if (env_set) {
        note("WWHD_LANGUAGE=%s is set for this start and takes precedence.", env);
        if (!game_lang::is_available(env_language))
            warn("%s is not on this disc: the game runs in %s.", game_lang::name(env_language),
                 game_lang::name(game_lang::usable(env_language)));
    } else if (U.language_region != game_lang::kNoRegion && !from_source) {
        warn("%s (%s) is saved but its language source is missing (%s): the game runs in %s.",
             game_lang::name(U.language), game_lang::region_name(U.language_region),
             game_lang::sources_dir().c_str(), game_lang::name(game_lang::usable(U.language)));
    } else if (!from_source && !game_lang::is_available(U.language)) {
        warn("%s is saved but is not on this disc: the game runs in %s. Choose one of the languages above.",
             game_lang::name(U.language), game_lang::name(game_lang::usable(U.language)));
    } else if (U.language != U.language_at_start || (from_source ? U.language_region : 0) != U.language_region_at_start) {
        warn("%s is saved. Restart the game to apply it: the game reads the console language only when it starts.",
             game_lang::name(U.language));
    }
}
void r_system_language() { system_language(false); }
void help_about() {
    ImGui::Text("The Legend of Zelda: The Wind Waker HD - native port (%s host, %s renderer)", hostui::name(),
                render::api_name(render::active()));
    if (*build::variant())  // the decomp build (docs/decomp-build.md)
        ImGui::Text("%s (%s), %s build: the game code runs from the decompiled source", build::version(),
                    build::commit(), build::variant());
    if (!ext::features().keyboard) {  // a controller only
        note("Settings overlay: hold Select / press Home on a controller. B closes. L / R switch tabs. The game keeps "
             "running and sees no input while this menu is open.");
        note("When the game asks for text (your name), a text window appears over the game: D-pad / left stick choose a "
             "key, A types it, B deletes, X adds a space, Y is Shift, L / R switch between letters, accents and symbols, "
             "Start confirms.");
    } else {
#ifdef __APPLE__
        note("Settings overlay: Esc or F1 (Fn+F1 on most Mac keyboards), Cmd+, or Settings... in the app menu, or hold Select / "
             "press Home on a controller. With a captured mouse, the first Esc frees the mouse. Esc, F1 or B closes. "
#else
        note("Settings overlay: Esc or F1, or hold Select / press Home on a controller. With a captured mouse, the first "
             "Esc frees the mouse. Esc, F1 or B closes. "
#endif
             "L / R switch tabs on a controller. The game keeps running and sees no input while this menu is open.");
        note("When the game asks for text (your name), a text window appears over the game: type on the keyboard "
             "(Enter = OK, Esc = Cancel), click the on-screen keys, or use a controller: D-pad / left stick choose a key, "
             "A types it, B deletes, X adds a space, Y is Shift, L / R switch between letters, accents and symbols, "
             "Start confirms.");
    }
    note("Built with Dear ImGui %s (MIT License, Omar Cornut and contributors).", IMGUI_VERSION);
    note("The world editor's handles use ImGuizmo (MIT License, Cedric Guillemet).");
}
void tab_about() {
    system_language(true);
    heading("About");
    help_about();
    r_system_settings2();
}

// the presented frame rate, over half a second; true when it was just updated
bool update_fps(double t) {
    if (U.fps_t0 == 0) { U.fps_t0 = t; U.fps_n0 = gx2::flips_presented(); }
    if (t - U.fps_t0 < 0.5) return false;
    uint64_t n = gx2::flips_presented();
    U.fps = (double)(n - U.fps_n0) / (t - U.fps_t0);
    U.fps_t0 = t;
    U.fps_n0 = n;
    return true;
}
// The minimal performance overlay: one small line in the top-left corner, updated twice a second (frame rate, the
// average frame time over the last 120 frames, and the render thread's CPU time per frame once it has samples).
void perf_line() {
    static char text[96] = "";
    if (update_fps(now_s()) || !text[0]) {
        float sum = 0;
        for (float f : U.frame_ms) sum += f;
        const perf::Metric render = perf::snapshot().render;
        if (render.count)
            snprintf(text, sizeof text, "%.0f fps  %.1f ms  R %.1f ms", U.fps, sum / 120.0f, render.average());
        else
            snprintf(text, sizeof text, "%.0f fps  %.1f ms", U.fps, sum / 120.0f);
    }
    ImGui::SetNextWindowPos(ImVec2(6, 6), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.4f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(5, 2));
    const ImGuiWindowFlags fl = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin("##perf_line", nullptr, fl)) ImGui::TextUnformatted(text);
    ImGui::End();
    ImGui::PopStyleVar();
}
void perf_window(bool menu_open) {
    const double t = now_s();
    update_fps(t);
    float worst = 0, sum = 0;
    for (float f : U.frame_ms) { worst = std::max(worst, f); sum += f; }
    ImGui::SetNextWindowPos(ImVec2(10, 10), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.55f);
    ImGuiWindowFlags fl = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                          ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin("##perf", nullptr, fl)) {
        ImGui::Text("%.0f fps   Render interval %.1f ms (worst %.1f)", U.fps, sum / 120.0f, worst);
        ImGui::Text("Average %.1f fps   %.1f logic steps/s", g_average.fps, g_average.logic);
#if WWHD_DECOMP
        if (const std::string t60line = g_t60_rate.line(); !t60line.empty()) ImGui::TextUnformatted(t60line.c_str());
#endif
        {
            // slow motion: frame interpolation without Keep game speed below its frame target
            // Shown from the second 2-second window in a row below 29 logic steps/s (the game's rate is
            // 29.97; a single hitch or load does not show it), hidden again from a window at 29.5: a game
            // a few percent slow is noticeable over time, and the gap keeps it from flickering.
            static double t0 = 0; static uint64_t s0 = 0; static double rate = 30;
            static int slowWindows = 0;
            static bool slow = false;
            if (t0 == 0 || t - t0 < 0) { t0 = t; s0 = interp::executed_steps(); }
            else if (t - t0 >= 2.0) {
                rate = (double)(interp::executed_steps() - s0) / (t - t0); t0 = t; s0 = interp::executed_steps();
                slowWindows = rate > 1 && rate < 29.0 ? slowWindows + 1 : 0;
                slow = slow ? rate > 1 && rate < 29.5 : slowWindows >= 2;
            }
            if (slow && interp::mode() == 1 && !interp::paced_interpolation())
                ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "Slow motion: %.1f of 30 logic steps/s. Turn on Keep game speed", rate);
        }
#ifdef __ANDROID__
        ImGui::TextUnformatted(android_telemetry().c_str());
#endif
        ImGui::Separator();
        ImGui::TextUnformatted(performance_device().c_str());
        ImGui::TextUnformatted(perf::summary().c_str());
        ImGui::PlotLines("##ft", U.frame_ms, 120, U.frame_i, nullptr, 0.0f, 50.0f, ImVec2(220, 36));
        ImGui::TextDisabled("%s  %gx  %s", render::api_name(render::active()), hostui::res_scale(), interp::mode_name());
        if (dynres::on()) ImGui::TextDisabled("%s", dynres::status().c_str());
        if (float share = interp::paced_drawn_share(); share >= 0)
            ImGui::TextDisabled("in-between frames drawn: %.0f%%", share * 100.0f);
    }
    ImGui::End();
    (void)menu_open;
}

void r_sound_master() {
    float volume = audio::master_volume() * 100.0f;
    ImGui::SetNextItemWidth(260);
    if (ImGui::SliderFloat("Master volume", &volume, 0.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp))
        hostui::post([volume] { audio::set_master_volume(volume / 100.0f, false); });  // live while dragging
    if (ImGui::IsItemDeactivatedAfterEdit())
        hostui::post([volume] { audio::set_master_volume(volume / 100.0f); });  // saved once on release
    ImGui::SameLine();
    if (ImGui::Button("Mute##volume")) hostui::post([] { audio::set_master_volume(0.0f); });
    ImGui::SameLine();
    if (ImGui::Button("Default##volume")) hostui::post([] { audio::set_master_volume(1.0f); });
    help(s2::help_of("sound.master"));
    if (audio::master_volume_from_env())
        note("WWHD_AUDIO_VOLUME=%s is set for this start and takes precedence; changes here are not saved.",
             getenv("WWHD_AUDIO_VOLUME"));
}
// Music, Sound effects, Voices, Ambience (audio_mix.h)
void sound_kind_row(int which) {
    static constexpr struct {
        audio::Sound kind;
        const char* label;
        const char* help;
    } kSounds[] = {
        {audio::Sound::kMusic, "Music", s2::help_of("sound.music")},
        {audio::Sound::kEffects, "Sound effects", s2::help_of("sound.effects")},
        {audio::Sound::kVoices, "Voices", s2::help_of("sound.voices")},
        {audio::Sound::kAmbience, "Ambience", s2::help_of("sound.ambience")},
    };
    if (which < 0 || which >= int(std::size(kSounds))) return;
    {
        const auto& s = kSounds[which];
        float level = audio::sound_volume(s.kind) * 100.0f;
        ImGui::PushID(s.label);
        ImGui::SetNextItemWidth(260);
        if (ImGui::SliderFloat(s.label, &level, 0.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp))
            hostui::post([k = s.kind, level] { audio::set_sound_volume(k, level / 100.0f, false); });
        if (ImGui::IsItemDeactivatedAfterEdit())
            hostui::post([k = s.kind, level] { audio::set_sound_volume(k, level / 100.0f); });
        ImGui::SameLine();
        if (ImGui::Button("Default")) hostui::post([k = s.kind] { audio::set_sound_volume(k, 1.0f); });
        ImGui::PopID();
        help(s.help);
    }
}
void r_sound_music() { sound_kind_row(0); }
void r_sound_effects() { sound_kind_row(1); }
void r_sound_voices() { sound_kind_row(2); }
void r_sound_ambience() { sound_kind_row(3); }
void r_sound_gamepad_sounds() {
    bool pad_sounds = audio::gamepad_sounds();
    if (ImGui::Checkbox("GamePad sounds through main speakers", &pad_sounds))
        hostui::post([pad_sounds] { audio::set_gamepad_sounds(pad_sounds); });
}
void r_sound_gamepad_volume() {
    float pad_volume = audio::gamepad_sounds_volume() * 100.0f;
    ImGui::SetNextItemWidth(260);
    if (ImGui::SliderFloat("GamePad sounds volume", &pad_volume, 0.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp))
        hostui::post([pad_volume] { audio::set_gamepad_sounds_volume(pad_volume / 100.0f, false); });
    if (ImGui::IsItemDeactivatedAfterEdit())
        hostui::post([pad_volume] { audio::set_gamepad_sounds_volume(pad_volume / 100.0f); });
    help(s2::help_of("sound.gamepad_volume"));
}
void r_sound_menu_sounds() {
    bool menu_sounds_on = menu_sounds::option();
    if (ImGui::Checkbox("Menu sounds", &menu_sounds_on))
        hostui::post([menu_sounds_on] { menu_sounds::set_option(menu_sounds_on); });
    help(s2::help_of("sound.menu_sounds"));
    if (audio::gamepad_sounds_from_env() || audio::gamepad_sounds_volume_from_env())
        note("GamePad audio test overrides are set for this start; overridden preferences are not saved.");
}
void r_sound_speakers() {
    if (ext::features().speaker_choice) {
        int speakers = audio::requested_surround() ? 1 : 0;
        if (combo("Speakers", &speakers, "Stereo\0Surround 5.1\0"))
            hostui::post([speakers] { audio::set_requested_surround(speakers == 1); });
        note("Restart the game after changing Speakers.");
    }
    if (audio::surround_fallback())
        note("Surround 5.1 unavailable on this output. Using stereo; restart after connecting a 5.1 device.");
    if (audio::output_device_changed())
        note("Output device changed. Audio is muted; restart the game to use the current device.");
    note("Current output: %s", audio::channels() == 6 ? "Surround 5.1" : "Stereo");
}
void r_sound_test_speakers() {
    if (const char *ch = audio::speaker_test_channel()) {
        note("Speaker test: %s", ch);
        if (ImGui::Button("Stop speaker test"))
            audio::stop_speaker_test();
    } else if (ImGui::Button("Test speakers"))
        audio::start_speaker_test();
    note("Plays each active channel in turn at a low level. Subwoofer uses an 80 Hz tone.");
}
void tab_audio() {
    r_sound_master();
    for (int i = 0; i < 4; i++) sound_kind_row(i);
    r_sound_gamepad_sounds();
    r_sound_gamepad_volume();
    r_sound_menu_sounds();
    r_sound_speakers();
    r_sound_test_speakers();
}

// ---------------------------------------------------------------- Settings 2.0 (settings_registry.h)
// The goal pages instead of the tabs: the default; "New Settings layout" off (saved settings2=0) / WWHD_SETTINGS2=0 shows the old tabs. Each
// page is the registry's rows of that page, by section (collapsing headers, the first open), drawn by the same row
// functions the tabs use (r_<id> above: no option is drawn twice in the code). A row the registry groups under
// another (.group) is drawn by that one; Mods is today's Mods tab without the built-in features (they are rows of
// Game and Controls now); Help is About without the language (System).
static_assert(ext::kPageCount == int(s2::Page::Count), "a page tab per settings_registry::Page, in its order");

// Game > Gameplay features, Game progress, Achievements: the built-in mods as rows (their page in Mods shows the same)
void r_game_lock_on() { builtin_row("lock-on", true); }
void r_game_wall_climb() { builtin_row("wall-climb", true); }
void r_game_quick_use() { builtin_row("quick-use", true); }
void r_game_quick_doors() { builtin_row("quick-doors", true); }
void r_game_move_speed() { builtin_row("move-speed", true); }
void r_game_ladder_speed() { builtin_row("ladder-speed", true); }
void r_game_sidle_speed() { builtin_row("sidle-speed", true); }
void r_game_ivy_speed() { builtin_row("ivy-speed", true); }
void r_game_hang_speed() { builtin_row("hang-speed", true); }
void r_game_sail_speed() { builtin_row("sail-speed", true); }
void r_game_auto_wind() { builtin_row("auto-wind", true); }
void r_game_jump_anywhere() { builtin_row("jump-anywhere", true); }
void r_game_leaf_rise() { builtin_row("leaf-rise", true); }
void r_game_fast_forward() { builtin_row("fast-forward", true); }
void r_game_fast_scenes() { builtin_row("fast-scenes", true); }
void r_game_instant_text() { builtin_row("instant-text", true); }
void r_game_no_text_pauses() { builtin_row("no-text-pauses", true); }
void r_game_fix_game_bugs() { builtin_row("fix-game-bugs", true); }
void r_game_camera_directed_items() { builtin_row("camera-directed-items", true); }
void r_game_story_system() { builtin_row("story-system", true); }
void r_game_progress() { builtin_row("game-progress", true); }
void r_game_achievements() { builtin_row("achievements", true); }
// (no switch of its own, as in Mods: the choice is the option)
void r_game_target_letterbox() {
    if (const auto* entry = mods::manager::find("target-letterbox")) help(entry->description);
    builtin_options("target-letterbox");
}
void r_controls_bindings() {
    input_map::Mapping m = edit_current();
    controls_bindings_page(m, input::pro_controller());
}
void r_controls_item_ring() { item_ring_rows(); }
void r_controls_shortcuts() { tab_shortcuts(); }

struct RowDrawer {
    const char* id;
    void (*draw)();
};
// every row the registry has that is no part of another (settings_registry_test checks each id is here)
const RowDrawer kRowDrawers[] = {
    {"game.lock_on", r_game_lock_on}, {"game.wall_climb", r_game_wall_climb}, {"game.quick_use", r_game_quick_use},
    {"game.quick_doors", r_game_quick_doors}, {"game.move_speed", r_game_move_speed}, {"game.ladder_speed", r_game_ladder_speed},
    {"game.sidle_speed", r_game_sidle_speed}, {"game.ivy_speed", r_game_ivy_speed}, {"game.hang_speed", r_game_hang_speed},
    {"game.sail_speed", r_game_sail_speed}, {"game.auto_wind", r_game_auto_wind}, {"game.jump_anywhere", r_game_jump_anywhere},
    {"game.leaf_rise", r_game_leaf_rise}, {"game.fast_forward", r_game_fast_forward}, {"game.fast_scenes", r_game_fast_scenes},
    {"game.instant_text", r_game_instant_text}, {"game.no_text_pauses", r_game_no_text_pauses},
    {"game.fix_game_bugs", r_game_fix_game_bugs}, {"game.camera_directed_items", r_game_camera_directed_items},
    {"game.story_system", r_game_story_system},
    {"game.hud_minimal", r_game_hud_minimal}, {"game.hud_hearts", r_game_hud_hearts}, {"game.hud_rupees", r_game_hud_rupees},
    {"game.hud_magic", r_game_hud_magic}, {"game.hud_buttons", r_game_hud_buttons}, {"game.large_picto", r_game_large_picto},
    {"game.hud_aspect", r_game_hud_aspect}, {"game.target_letterbox", r_game_target_letterbox},
    {"game.link_name", r_game_link_name}, {"game.save_states", r_game_save_states}, {"game.last_session", r_game_last_session},
    {"game.auto_save", r_game_auto_save}, {"game.at_start", r_game_at_start}, {"game.crash_recovery", r_game_crash_recovery},
    {"game.save_folder", r_game_save_folder}, {"game.state_sync", r_game_state_sync}, {"game.progress", r_game_progress}, {"game.achievements", r_game_achievements},
    {"controls.bindings", r_controls_bindings}, {"controls.pro_controller", r_controls_pro_controller},
    {"controls.face_buttons", r_controls_face_buttons}, {"controls.deadzone", r_controls_deadzone},
    {"controls.remote_pad", r_controls_remote_pad}, {"controls.settings_pause_page", r_controls_settings_pause_page},
    {"controls.l_turns_page", r_controls_l_turns_page}, {"controls.file_select_quit", r_controls_file_select_quit},
    {"controls.skip_controller_selection", r_controls_skip_controller_selection},
    {"controls.background_input", r_controls_background_input}, {"controls.home_button", r_controls_home_button},
    {"controls.prompts", r_controls_prompts}, {"controls.mouse_camera", r_controls_mouse_camera},
    {"controls.direct_camera", r_controls_direct_camera}, {"controls.mouse_wheel", r_controls_mouse_wheel},
    {"controls.stick_pitch", r_controls_stick_pitch}, {"controls.aim_left_stick", r_controls_aim_left_stick},
    {"controls.steer_mode", r_controls_steer_mode}, {"controls.camera_swing", r_controls_camera_swing},
    {"controls.direct_boat_speed", r_controls_direct_boat_speed}, {"controls.item_ring", r_controls_item_ring},
    {"controls.touch_talk", r_controls_touch_talk}, {"controls.mouse_talk", r_controls_mouse_talk},
    {"controls.pad_hold_a", r_controls_pad_hold_a}, {"controls.talk_hold_ff", r_controls_talk_hold_ff},
    {"controls.touch_controls", r_controls_touch_controls}, {"controls.touch_buttons", r_controls_touch_buttons},
    {"controls.touch_style", r_controls_touch_style}, {"controls.context_buttons", r_controls_context_buttons},
    {"controls.item_tap", r_controls_item_tap}, {"controls.auto_put_away", r_controls_auto_put_away},
    {"controls.zl_latch", r_controls_zl_latch}, {"controls.pinch_fov", r_controls_pinch_fov},
    {"controls.shortcuts", r_controls_shortcuts},
    {"picture.gamepad_view", r_picture_gamepad_view}, {"picture.show_gamepad", r_picture_show_gamepad},
    {"picture.one_screen", r_picture_one_screen}, {"picture.gamepad_bars", r_picture_gamepad_bars},
    {"picture.pip_position", r_picture_pip_position}, {"picture.swap_displays", r_picture_swap_displays},
    {"picture.fullscreen", r_picture_fullscreen}, {"picture.scale_filter", r_picture_scale_filter},
    {"picture.aspect", r_picture_aspect}, {"picture.fov", r_picture_fov}, {"picture.bloom", r_picture_bloom},
    {"picture.depth_of_field", r_picture_depth_of_field}, {"picture.horizon_haze", r_picture_horizon_haze},
    {"picture.cloud_style", r_picture_cloud_style}, {"picture.cloud_shadows", r_picture_cloud_shadows},
    {"picture.ao", r_picture_ao}, {"picture.ao_hires", r_picture_ao_hires}, {"picture.full_light", r_picture_full_light},
    {"picture.shadow_blur", r_picture_shadow_blur}, {"picture.aniso", r_picture_aniso}, {"picture.sharp_text", r_picture_sharp_text},
    {"picture.vibrance", r_picture_vibrance}, {"picture.aa", r_picture_aa}, {"picture.sharpen", r_picture_sharpen},
    {"picture.stereo_mode", r_picture_stereo_mode}, {"picture.stereo_depth", r_picture_stereo_depth},
    {"picture.stereo_convergence", r_picture_stereo_convergence}, {"picture.stereo_swap", r_picture_stereo_swap},
    {"picture.hdr", r_picture_hdr},
    {"performance.frame_rate", r_performance_frame_rate}, {"performance.display_vrr", r_performance_display_vrr},
    {"performance.keep_speed", r_performance_keep_speed}, {"performance.render_replay", r_performance_render_replay},
    {"performance.heat_guard", r_performance_heat_guard}, {"performance.avoid_fastest_cores", r_performance_avoid_fastest_cores},
    {"performance.internal_resolution", r_performance_internal_resolution},
    {"performance.dynamic_resolution", r_performance_dynamic_resolution},
    {"performance.grass_distance", r_performance_grass_distance}, {"performance.shader_compile", r_performance_shader_compile},
    {"performance.shader_rebuild", r_performance_shader_rebuild}, {"performance.shader_template", r_performance_shader_template},
    {"performance.renderer", r_performance_renderer}, {"performance.gpu", r_performance_gpu},
    {"performance.gpu_driver", r_performance_gpu_driver}, {"performance.present_mode", r_performance_present_mode},
    {"performance.overlay", r_performance_overlay}, {"performance.reset_averages", r_performance_reset_averages},
    {"performance.profiling", r_performance_profiling}, {"performance.copy_report", r_performance_copy_report},
    {"performance.record_worker", r_performance_record_worker},
    {"sound.master", r_sound_master}, {"sound.music", r_sound_music}, {"sound.effects", r_sound_effects},
    {"sound.voices", r_sound_voices}, {"sound.ambience", r_sound_ambience}, {"sound.gamepad_sounds", r_sound_gamepad_sounds},
    {"sound.gamepad_volume", r_sound_gamepad_volume}, {"sound.menu_sounds", r_sound_menu_sounds},
    {"sound.speakers", r_sound_speakers}, {"sound.test_speakers", r_sound_test_speakers},
    {"system.language", r_system_language}, {"system.settings2", r_system_settings2}, {"system.ui_size", r_system_ui_size},
    {"system.menu_brightness", r_system_menu_brightness}, {"system.screenshot_gamepad", r_system_screenshot_gamepad},
    {"system.screenshot_folder", r_system_screenshot_folder}, {"system.copy_save_report", r_system_copy_save_report},
    {"system.share_log", r_system_share_log}, {"system.log_file", r_system_log_file}, {"system.uncapped", r_system_uncapped},
    {"system.full_states", r_system_full_states}, {"system.full_state_path", r_system_full_state_path},
    {"system.vertex_fallback", r_system_vertex_fallback}, {"system.cpu_vertices", r_system_cpu_vertices},
};
// an option's row function (nullptr: part of another row, or drawn by its page), looked up once per option
void (*row_drawer(const settings_registry::Option& o))() {
    static const auto table = [] {
        std::vector<void (*)()> t(settings_registry::kOptionCount, nullptr);
        for (size_t i = 0; i < settings_registry::kOptionCount; i++)
            for (const RowDrawer& r : kRowDrawers)
                if (!strcmp(settings_registry::kOptions[i].id, r.id)) t[i] = r.draw;
        return t;
    }();
    const size_t i = size_t(&o - settings_registry::kOptions);
    return i < table.size() ? table[i] : nullptr;
}

// the row an option is drawn by: itself, or the row it belongs to
const s2::Option* row_of(const s2::Option& o) {
    if (!o.group) return &o;
    const s2::Option* lead = s2::find(o.group);
    return lead ? lead : &o;
}

// left out where this platform, build or host has not got it (not greyed: Settings 2.0 shows what applies)
bool row_applies(const s2::Option& o) {
#ifdef __ANDROID__
    if (!(o.platform & s2::kAndroid)) return false;
#else
    if (!(o.platform & s2::kDesktop)) return false;
#endif
    if (ext::tab_hidden(o.old_tab)) return false;  // a port that hides a built-in tab: its options stay out
    const ext::Features& f = ext::features();
    const uint32_t n = o.needs;
#ifndef WWHD_HAS_VULKAN
    if (n & (s2::kVulkan | s2::kVulkanBuild)) return false;
#else
    if ((n & s2::kVulkan) && !render::vulkan()) return false;
#endif
#if !(defined(WWHD_HAS_VULKAN) && defined(WWHD_HDR_OUTPUT))
    if (n & s2::kHdr) return false;
#endif
#if !WWHD_DECOMP
    if (n & s2::kDecomp) return false;
#endif
#ifndef WWHD_DECOMP_FAST
    if (n & s2::kDecompFast) return false;
#endif
#if !WWHD_LEIASR
    if (n & s2::kLeiaSR) return false;
#endif
#if defined(WWHD_HAS_VULKAN) && defined(WWHD_VK_SMOOTH)
    if ((n & s2::kSmoothDevice) && !gfxvk::smooth_defaults::device()) return false;
#else
    if (n & s2::kSmoothDevice) return false;
#endif
    if ((n & s2::kRendererChoice) && !render::can_choose()) return false;
    if ((n & s2::kBuiltinRenderer) && render::platform()) return false;
    if ((n & s2::kClipboard) && !f.clipboard) return false;
    if ((n & s2::kFullStates) && !f.full_states) return false;
    if ((n & s2::kScreenshots) && !f.screenshots) return false;
    if ((n & s2::kRemotePad) && !remote_pad::host_supported()) return false;
    if ((n & s2::kSpeakerChoice) && !f.speaker_choice) return false;
    if ((n & s2::kCodeMods) && !f.code_mods) return false;
    if ((n & s2::kModDownloads) && !f.mod_downloads) return false;
    if ((n & s2::kFilePicker) && !f.file_picker) return false;
    if ((n & s2::kDrcModes) && hostui::drc_modes() < 4) return false;
    if ((n & s2::kFrameGen) && !framegen::available()) return false;
    return true;
}

// ---- each row's value as text, and its setter (the same functions and save paths its row uses): the "changed"
// dot, Reset section and Quick setup's presets. Text as the registry's .def / preset values (settings_registry.h).
std::string num_text(double v) {
    char b[32];
    snprintf(b, sizeof b, "%g", std::round(v * 10000.0) / 10000.0);
    return b;
}
bool text_on(std::string_view v) { return v == "1"; }
int text_int(std::string_view v) { return atoi(std::string(v).c_str()); }
float text_float(std::string_view v) { return strtof(std::string(v).c_str(), nullptr); }
struct RowValue {
    const char* id;
    std::string (*get)();
    void (*set)(std::string_view value);  // render thread; posts to the main thread as its row does
};
#define WWHD_S2_BOOL(id, getter, setter) \
    {id, [] { return std::string((getter) ? "1" : "0"); }, [](std::string_view v) { const bool on = text_on(v); hostui::post([on] { setter; }); }}
#define WWHD_S2_INT(id, getter, setter) \
    {id, [] { return std::to_string(int(getter)); }, [](std::string_view v) { const int n = text_int(v); hostui::post([n] { setter; }); }}
#define WWHD_S2_RENDER_BOOL(id, getter, setter) \
    {id, [] { return std::string((getter) ? "1" : "0"); }, [](std::string_view v) { const bool on = text_on(v); post_changed([on] { setter; }); }}
#define WWHD_S2_RENDER_FLOAT(id, getter, setter) \
    {id, [] { return num_text(getter); }, [](std::string_view v) { const float f = text_float(v); post_changed([f] { setter; }); }}
const RowValue kRowValues[] = {
    // Game
    WWHD_S2_BOOL("game.hud_hearts", mods::hud_fade_on(0), mods::set_hud_fade_on(0, on)),
    WWHD_S2_BOOL("game.hud_rupees", mods::hud_fade_on(1), mods::set_hud_fade_on(1, on)),
    WWHD_S2_BOOL("game.hud_magic", mods::hud_fade_on(2), mods::set_hud_fade_on(2, on)),
    WWHD_S2_BOOL("game.hud_buttons", mods::hud_fade_on(3), mods::set_hud_fade_on(3, on)),
    WWHD_S2_BOOL("game.large_picto", mods::large_picto_on(), mods::set_large_picto_on(on)),
    // Controls
    WWHD_S2_INT("controls.steer_mode", mods::steer_mode(), mods::set_steer_mode(n)),
    WWHD_S2_BOOL("controls.camera_swing", mods::camera_swing(), mods::set_camera_swing(on)),
    WWHD_S2_BOOL("controls.direct_boat_speed", mods::direct_boat_speed(), mods::set_direct_boat_speed(on)),
    WWHD_S2_BOOL("controls.stick_pitch", mods::camera_stick_pitch(), mods::set_camera_stick_pitch(on)),
    WWHD_S2_INT("controls.zoom_hold", mods::camera_zoom_hold(), mods::set_camera_zoom_hold(n)),
    WWHD_S2_BOOL("controls.aim_left_stick", mods::aim_left_stick(), mods::set_aim_left_stick(on)),
    WWHD_S2_INT("controls.mouse_wheel", mods::mouse_wheel_mode(), mods::manager::set_mouse_wheel(n)),
    WWHD_S2_INT("controls.wheel_zoom_style", mods::wheel_zoom_style(), mods::set_wheel_zoom_style(n)),
    WWHD_S2_INT("controls.wheel_zoom_smoothing", mods::wheel_zoom_smoothing(), mods::set_wheel_zoom_smoothing(n)),
    WWHD_S2_INT("controls.item_ring", mods::item_ring_mode(), mods::set_item_ring_mode(n)),
    WWHD_S2_INT("controls.item_ring_pace", mods::item_ring_pace(), mods::set_item_ring_pace(n)),
    WWHD_S2_INT("controls.item_button_names", mods::item_button_names(), mods::set_item_button_names(n)),
    WWHD_S2_BOOL("controls.touch_talk", mods::touch_talk_on(), mods::set_touch_talk_on(on)),
    WWHD_S2_BOOL("controls.mouse_talk", mods::touch_talk_on(), mods::set_touch_talk_on(on)),
    WWHD_S2_BOOL("controls.pad_hold_a", mods::pad_hold_a_on(), mods::set_pad_hold_a_on(on)),
    WWHD_S2_BOOL("controls.talk_hold_ff", mods::talk_hold_ff_on(), mods::set_talk_hold_ff_on(on)),
#ifdef __ANDROID__
    WWHD_S2_BOOL("controls.pinch_fov", mods::pinch_fov_on(), mods::set_pinch_fov_on(on)),
    WWHD_S2_BOOL("controls.context_buttons", mods::context_buttons_on(), mods::set_context_buttons_on(on)),
    WWHD_S2_BOOL("controls.link_poses", link_poses::enabled(), link_poses::set_enabled(on)),
    WWHD_S2_BOOL("controls.item_tap", mods::item_tap_on(), mods::set_item_tap_on(on)),
    WWHD_S2_BOOL("controls.aim_only", mods::aim_only_on(), mods::set_aim_only_on(on)),
    WWHD_S2_BOOL("controls.auto_put_away", mods::auto_put_away_on(), mods::set_auto_put_away_on(on)),
    WWHD_S2_INT("controls.zl_latch", mods::zl_latch_mode(), mods::set_zl_latch_mode(n)),
    // the touch style's options: one set, changed one field at a time (as their rows do)
    WWHD_S2_INT("controls.touch_style", touch_options::get().style, { auto o = touch_options::get(); o.style = n; touch_options::set(o); }),
    WWHD_S2_INT("controls.touch_right", touch_options::get().right, { auto o = touch_options::get(); o.right = n; touch_options::set(o); }),
    WWHD_S2_BOOL("controls.touch_show_sticks", touch_options::get().show_sticks, { auto o = touch_options::get(); o.show_sticks = on; touch_options::set(o); }),
    WWHD_S2_BOOL("controls.touch_follow", touch_options::get().follow, { auto o = touch_options::get(); o.follow = on; touch_options::set(o); }),
    {"controls.touch_swipe_speed", [] { return num_text(touch_options::get().swipe_speed); },
     [](std::string_view v) { const float f = text_float(v); hostui::post([f] { auto o = touch_options::get(); o.swipe_speed = f; touch_options::set(o); }); }},
    {"controls.touch_swipe_boat", [] { return num_text(touch_options::get().swipe_boat); },
     [](std::string_view v) { const float f = text_float(v); hostui::post([f] { auto o = touch_options::get(); o.swipe_boat = f; touch_options::set(o); }); }},
#endif
    // Picture
    WWHD_S2_BOOL("picture.gamepad_bars", gfx::gamepad_backdrop::enabled.load(std::memory_order_relaxed), gfx::gamepad_backdrop::set_option(on)),
    WWHD_S2_BOOL("picture.song_list", gfx::g_auto_song_list, gfx::auto_pip_options::set_option(on)),
    {"picture.fov", [] { return num_text(aspect::fov_scale()); },
     [](std::string_view v) { const float f = text_float(v); hostui::post([f] { game_settings::set_fov_scale(f); }); }},
    WWHD_S2_INT("picture.scale_filter", hostui::scale_filter(), hostui::set_scale_filter(n)),
    WWHD_S2_RENDER_FLOAT("picture.bloom", render::bloom_strength(), render::set_bloom_strength(f)),
    WWHD_S2_RENDER_BOOL("picture.depth_of_field", render::depth_of_field(), render::set_depth_of_field(on)),
    WWHD_S2_RENDER_FLOAT("picture.horizon_haze", render::horizon_haze(), render::set_horizon_haze(f)),
    {"picture.cloud_style", [] { return std::to_string(render::cloud_style()); },
     [](std::string_view v) { const int n = text_int(v); post_changed([n] { render::set_cloud_style(n); }); }},
    WWHD_S2_RENDER_BOOL("picture.cloud_shadows", render::cloud_shadows(), render::set_cloud_shadows(on)),
    // (an effect this renderer has not got is left as it is, as its row shows it greyed)
    {"picture.ao", [] { return std::to_string(render::ao_mode()); },
     [](std::string_view v) {
         const int n = text_int(v);
         if (render::feature_available(render::kFeatureAO)) post_changed([n] { render::set_ao_mode(n); });
     }},
    {"picture.ao_hires", [] { return std::string(render::ao_hires() ? "1" : "0"); },
     [](std::string_view v) {
         const bool on = text_on(v);
         if (render::feature_available(render::kFeatureAOHires)) post_changed([on] { render::set_ao_hires(on); });
     }},
    WWHD_S2_RENDER_BOOL("picture.full_light", render::full_light(), render::set_full_light(on)),
    // Shadow blur, as its combo: 0 original, 1 depth-aware, 2 hybrid
    {"picture.shadow_blur", [] { return std::to_string(!render::shadow_edges() ? 0 : render::shadow_rims() ? 2 : 1); },
     [](std::string_view v) {
         const int n = text_int(v);
         if (render::feature_available(render::kFeatureShadowBlur))
             post_changed([n] { if (n) render::set_shadow_rims(n == 2); render::set_shadow_edges(n != 0); });
     }},
    {"picture.aa", [] { return std::to_string(render::aa_mode()); },
     [](std::string_view v) { const int n = text_int(v); post_changed([n] { render::set_aa_mode(n); }); }},
    {"picture.aniso", [] { return std::string(render::aniso() ? "1" : "0"); },
     [](std::string_view v) {
         const bool on = text_on(v);
         if (render::feature_available(render::kFeatureAniso)) post_changed([on] { render::set_aniso(on); });
     }},
    WWHD_S2_RENDER_FLOAT("picture.sharpen", render::sharpen(), render::set_sharpen(f)),
    WWHD_S2_RENDER_FLOAT("picture.vibrance", render::vibrance(), render::set_vibrance(f)),
    WWHD_S2_RENDER_BOOL("picture.sharp_text", render::sharp_text(), render::set_sharp_text(on)),
#ifdef WWHD_HAS_VULKAN
    {"picture.stereo_mode", [] { return std::to_string(stereo::requestedMode.load()); },
     [](std::string_view v) { const int m = text_int(v); post_changed([m] { stereo::set_mode(m); hostui::set("stereoMode", std::to_string(m)); }); }},
    {"picture.stereo_depth", [] { return num_text(stereo::requestedDepth.load()); },
     [](std::string_view v) { const float d = text_float(v); post_changed([d] { stereo::set_depth(d); hostui::set("stereoDepth", std::to_string(d)); }); }},
    {"picture.stereo_convergence", [] { return num_text(stereo::requestedConvergence.load()); },
     [](std::string_view v) {
         const float c = text_float(v);
         post_changed([c] { stereo::set_convergence(c); hostui::set("stereoConvergence", std::to_string(c)); });
     }},
    {"picture.stereo_swap", [] { return std::string(stereo::requestedSwap.load() ? "1" : "0"); },
     [](std::string_view v) { const bool s = text_on(v); post_changed([s] { stereo::requestedSwap = s; hostui::set("stereoSwap", s ? "1" : "0"); }); }},
#endif
#if defined(WWHD_HAS_VULKAN) && defined(WWHD_HDR_OUTPUT)
    {"picture.hdr_sdr_curve", [] { return std::to_string(hdr::sdrCurve.load()); },
     [](std::string_view v) { const int c = text_int(v); post_changed([c] { hdr::sdrCurve = c; hostui::set("hdrSdrCurve", std::to_string(c)); }); }},
    {"picture.hdr_format", [] { return std::to_string(hdr::format.load()); },
     [](std::string_view v) { const int f = text_int(v); post_changed([f] { hdr::format = f; hostui::set("hdrFormat", std::to_string(f)); }); }},
    {"picture.hdr_peak_auto", [] { return std::string(hdr::peakAuto.load() ? "1" : "0"); },
     [](std::string_view v) { const bool a = text_on(v); post_changed([a] { hdr::peakAuto = a; hostui::set("hdrPeakAuto", a ? "1" : "0"); }); }},
    // the sliders (hdr_slider's save: hdr::set within its range, then the key)
    {"picture.hdr_paper_white", [] { return num_text(hdr::paperWhite.load()); },
     [](std::string_view v) { const float f = text_float(v); post_changed([f] { hdr::set(hdr::paperWhite, f, 80, 500); hostui::set("hdrPaperWhite", std::to_string(f)); }); }},
    {"picture.hdr_peak", [] { return num_text(hdr::peak.load()); },
     [](std::string_view v) { const float f = text_float(v); post_changed([f] { hdr::set(hdr::peak, f, 200, 4000); hostui::set("hdrPeak", std::to_string(f)); }); }},
    {"picture.hdr_exposure", [] { return num_text(hdr::exposure.load()); },
     [](std::string_view v) { const float f = text_float(v); post_changed([f] { hdr::set(hdr::exposure, f, -3, 3); hostui::set("hdrExposure", std::to_string(f)); }); }},
    {"picture.hdr_highlights", [] { return num_text(hdr::highlights.load()); },
     [](std::string_view v) { const float f = text_float(v); post_changed([f] { hdr::set(hdr::highlights, f, 0, 1); hostui::set("hdrHighlights", std::to_string(f)); }); }},
    {"system.menu_brightness", [] { return num_text(hdr::menuWhite.load()); },
     [](std::string_view v) { const float f = text_float(v); post_changed([f] { hdr::set(hdr::menuWhite, f, 80, 500); hostui::set("hdrMenuWhite", std::to_string(f)); }); }},
#endif
    // Performance
    {"performance.frame_rate",
     [] {
#if WWHD_DECOMP
         if (t60::requested_n() > 1) return "t" + std::to_string(t60::requested_n());
#endif
         if (interp::mode() == 0) return std::string(framegen::available() && framegen::chosen() ? "gen" : "30");
         return std::to_string(interp::fps());
     },
     [](std::string_view v) {
         const int r = text_int(v);
         if (v == "gen") post_changed([] { logic30(); interp::set_mode(0); framegen::set_chosen(true); });
#if WWHD_DECOMP
         else if (!v.empty() && v[0] == 't') { const int n = text_int(v.substr(1)); post_changed([n] { interp::set_true_logic(n); }); }
#endif
         else if (r == 30) choose_frame_rate_30();
         else if (r == 40 || r == 60 || r == 90 || r == 120 || r == 240) choose_frame_rate(r);
     }},
    {"performance.internal_resolution", [] { return num_text(hostui::res_scale()); },
     [](std::string_view v) { if (const float s = text_float(v); s >= 1.0f && s <= 6.0f) choose_res_scale(s); }},
    {"performance.dynamic_resolution", [] { return num_text(dynres::min_factor()); },
     [](std::string_view v) { if (!dynres::min_from_env()) choose_dynres_min(text_float(v)); }},
    {"performance.shader_compile", [] { return std::string(bgshaders::level_value(bgshaders::requested())); },
     [](std::string_view v) { if (!bgshaders::env_override()) choose_shader_compile(v == "fast" ? bgshaders::kLevelFast : bgshaders::kLevelOff); }},
    {"performance.grass_distance", [] { return std::to_string(render::grass_distance()); },
     [](std::string_view v) { const int d = text_int(v); post_changed([d] { render::set_grass_distance(d); }); }},
#ifdef WWHD_HAS_VULKAN
    {"performance.present_mode", [] { return std::to_string(gfxvk::present_mode()); },
     [](std::string_view v) {
         const int m = text_int(v);
         if (render::vulkan() && !gfxvk::present_mode_from_env()) post_changed([m] { gfxvk::set_present_mode(m); });
     }},
#endif
    {"performance.profiling", [] { return std::string(rprof::requested() ? "1" : "0"); },
     [](std::string_view v) {
         const bool on = text_on(v);
         if (rprof::env_override()) return;
         rprof::set_requested(on);
         hostui::post([on] { hostui::set(rprof::kSettingKey, on ? "1" : "0"); });
     }},
    // Sound (each saves itself)
    {"sound.master", [] { return std::to_string(int(std::lround(audio::master_volume() * 100.0f))); },
     [](std::string_view v) { const float g = text_float(v) / 100.0f; hostui::post([g] { audio::set_master_volume(g); }); }},
    {"sound.music", [] { return std::to_string(int(std::lround(audio::sound_volume(audio::Sound::kMusic) * 100.0f))); },
     [](std::string_view v) { const float g = text_float(v) / 100.0f; hostui::post([g] { audio::set_sound_volume(audio::Sound::kMusic, g); }); }},
    {"sound.effects", [] { return std::to_string(int(std::lround(audio::sound_volume(audio::Sound::kEffects) * 100.0f))); },
     [](std::string_view v) { const float g = text_float(v) / 100.0f; hostui::post([g] { audio::set_sound_volume(audio::Sound::kEffects, g); }); }},
    {"sound.voices", [] { return std::to_string(int(std::lround(audio::sound_volume(audio::Sound::kVoices) * 100.0f))); },
     [](std::string_view v) { const float g = text_float(v) / 100.0f; hostui::post([g] { audio::set_sound_volume(audio::Sound::kVoices, g); }); }},
    {"sound.ambience", [] { return std::to_string(int(std::lround(audio::sound_volume(audio::Sound::kAmbience) * 100.0f))); },
     [](std::string_view v) { const float g = text_float(v) / 100.0f; hostui::post([g] { audio::set_sound_volume(audio::Sound::kAmbience, g); }); }},
    WWHD_S2_BOOL("sound.gamepad_sounds", audio::gamepad_sounds(), audio::set_gamepad_sounds(on)),
    {"sound.gamepad_volume", [] { return std::to_string(int(std::lround(audio::gamepad_sounds_volume() * 100.0f))); },
     [](std::string_view v) { const float g = text_float(v) / 100.0f; hostui::post([g] { audio::set_gamepad_sounds_volume(g); }); }},
    WWHD_S2_BOOL("sound.menu_sounds", menu_sounds::option(), menu_sounds::set_option(on)),
    {"sound.speakers", [] { return std::string(audio::requested_surround() ? "surround" : "stereo"); },
     [](std::string_view v) { const bool s = v == "surround"; hostui::post([s] { audio::set_requested_surround(s); }); }},
    // System
    WWHD_S2_BOOL("system.screenshot_gamepad", screenshot::gamepad_too(), screenshot::set_gamepad_too(on)),
};
#undef WWHD_S2_BOOL
#undef WWHD_S2_INT
#undef WWHD_S2_RENDER_BOOL
#undef WWHD_S2_RENDER_FLOAT

// a built-in mod's switch (key mod.<id>.enabled): mods::manager, as its row and its page in Mods
std::string builtin_id(const s2::Option& o) {
    if (!o.key) return {};
    const std::string_view k = o.key;
    if (k.size() < 13 || k.substr(0, 4) != "mod." || k.substr(k.size() - 8) != ".enabled") return {};
    return std::string(k.substr(4, k.size() - 12));
}
// the value of a row as text, and set it; false when this build has no getter / setter for it
bool row_value(const s2::Option& o, std::string& out) {
    if (const std::string b = builtin_id(o); !b.empty()) {
        const auto* e = mods::manager::find(b);
        if (!e) return false;
        out = e->enabled() ? "1" : "0";
        return true;
    }
    for (const RowValue& r : kRowValues)
        if (!strcmp(r.id, o.id)) { out = r.get(); return true; }
    return false;
}
bool set_row_value(const s2::Option& o, std::string_view value) {
    if (o.env && getenv(o.env)) return false;  // a WWHD_* variable decides for this start
    if (const std::string b = builtin_id(o); !b.empty()) {
        if (!mods::manager::find(b)) return false;
        const bool on = value == "1";
        hostui::post([b, on] { mods::manager::set_enabled(b, on); });
        return true;
    }
    for (const RowValue& r : kRowValues)
        if (!strcmp(r.id, o.id)) { r.set(value); return true; }
    return false;
}
bool has_setter(const s2::Option& o) {
    if (!builtin_id(o).empty()) return mods::manager::find(builtin_id(o)) != nullptr;
    for (const RowValue& r : kRowValues)
        if (!strcmp(r.id, o.id)) return true;
    return false;
}
// "1" == "1.000000", "0.75" == "0.750000"
bool same_value(std::string_view a, std::string_view b) {
    if (a == b) return true;
    const std::string sa(a), sb(b);
    char *ea = nullptr, *eb = nullptr;
    const double x = strtod(sa.c_str(), &ea), y = strtod(sb.c_str(), &eb);
    if (ea == sa.c_str() || *ea || eb == sb.c_str() || *eb) return false;
    return std::fabs(x - y) <= 1e-3 * std::max(1.0, std::fabs(y));
}

// the "changed from default" dot: where the registry knows the default. The live value where the row has a getter
// (kRowValues, a built-in mod's switch), else the value saved in settings.ini.
bool changed_from_default(const s2::Option& o) {
    if (!o.def) return false;
    if (o.env && getenv(o.env)) return false;  // set for this start, not the player's choice
    std::string v;
    if (row_value(o, v)) return !same_value(v, o.def);
    if (!o.key) return false;
    if (o.store != s2::Store::Settings && o.store != s2::Store::ModSettings && o.store != s2::Store::Graphics &&
        o.store != s2::Store::Display)
        return false;
    if (!hostui::get(o.key, v) || v.empty()) return false;
    return !same_value(v, o.def);
}

std::atomic<int> g_settings2{-1};  // -1: not read yet
bool settings2_on() {
    int v = g_settings2.load(std::memory_order_relaxed);
    if (v < 0) {
        std::string s;
        if (const char* e = getenv("WWHD_SETTINGS2"); e && *e) v = atoi(e) != 0;
        else v = !(hostui::get("settings2", s) && s == "0");  // on unless switched off (the old tabs, one more release)
        g_settings2.store(v, std::memory_order_relaxed);
    }
    return v != 0;
}
// the tab bar follows the switch (render thread: settings_window, before the tab bar)
// a page with no row for this platform, build or port (a hidden tab's options): left out of the tab bar
bool page_has_rows(int page) {
    switch (page) {
    case int(s2::Page::QuickSetup):
        for (const char* id : s2::kQuickSetup)
            if (const s2::Option* o = s2::find(id); o && row_applies(*o)) return true;
        return false;
    case int(s2::Page::Mods): case int(s2::Page::Help): return true;  // (hidden with their tabs: extensions.cpp)
    default: break;
    }
    for (const s2::Option& o : s2::kOptions)
        if (int(o.page) == page && !o.group && !(o.flags & s2::kOwnPage) && row_drawer(o) && row_applies(o)) return true;
    return false;
}
void apply_settings2() {
    const bool on = settings2_on();
    static bool first = true;
    if (first) {  // the start: the first page or tab (or WWHD_TEST_OVERLAY's)
        first = false;
        ext::set_page_filter(page_has_rows);
        if (ext::pages() != on) {
            ext::set_pages(on);
            U.tab = 0;
        }
        return;
    }
    if (ext::pages() == on) return;
    const std::string was = U.tab >= 0 && U.tab < int(ext::tabs().size()) ? ext::tabs()[U.tab].id : std::string();
    ext::set_pages(on);
    // the switch is on System (pages) and on Language / About (tabs): stay there
    int at = ext::tab_index(on ? "system" : "about");
    if (at < 0) at = ext::tab_index(was);
    U.tab = std::max(0, at);
    U.select_tab = U.tab;
}
void r_system_settings2() {
    bool v;
    if (check("New Settings layout", settings2_on(), &v, !getenv("WWHD_SETTINGS2"))) {
        g_settings2.store(v, std::memory_order_relaxed);
        hostui::post([v] { hostui::set("settings2", v ? "1" : "0"); });
    }
    help(s2::help_of("system.settings2"));
    if (getenv("WWHD_SETTINGS2")) note("WWHD_SETTINGS2 is set for this start and takes precedence.");
}

// "Show advanced" at the foot of each page (saved per page as settings2.advanced.<page id>, off by default)
std::string advanced_key(int page) { return std::string("settings2.advanced.") + ext::kPageTabs[page].id; }
bool g_advanced[ext::kPageCount];
bool g_advanced_read = false;
bool advanced_shown(int page) {
    if (!g_advanced_read) {
        g_advanced_read = true;
        for (int p = 0; p < ext::kPageCount; p++) {
            std::string v;
            g_advanced[p] = hostui::get(advanced_key(p).c_str(), v) && v == "1";
        }
    }
    return page >= 0 && page < ext::kPageCount && g_advanced[page];
}
void set_advanced_shown(int page, bool on) {
    if (page < 0 || page >= ext::kPageCount) return;
    advanced_shown(page);  // (the saved ones read first)
    g_advanced[page] = on;
    hostui::post([page, on] { hostui::set(advanced_key(page).c_str(), on ? "1" : "0"); });
}

// one row: its mint dot when changed, then its own drawing (an ID scope of its own: rows share labels such as "Speed")
void draw_row(const s2::Option& o) {
    void (*draw)() = row_drawer(o);
    if (!draw) return;
    ImGui::PushID(o.id);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    if (changed_from_default(o)) {
        const float r = ImGui::GetFontSize() * 0.18f;
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(at.x - r * 2.2f, at.y + ImGui::GetFrameHeight() * 0.5f), r,
                                                    ImGui::GetColorU32(ImGuiCol_CheckMark));
        if (overlay::tooltip_hovered() && ImGui::IsMouseHoveringRect(ImVec2(at.x - r * 4, at.y), ImVec2(at.x, at.y + ImGui::GetFrameHeight())))
            ImGui::SetTooltip("Changed from the default");
    }
    if (o.flags & s2::kShowLabel) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(o.label);
    }
    draw();
    ImGui::PopID();
}
bool row_visible(const s2::Option& o, int page) {
    if (o.group || (o.flags & s2::kOwnPage) || !row_applies(o)) return false;
    if ((o.flags & s2::kAdvanced) && !advanced_shown(page)) return false;
    return row_drawer(o) != nullptr;
}

// search: every page's rows by label, section, page, search words and help text; a result shows where it lives and its control
char g_search[64] = "";
bool matches(const s2::Option& o, const std::string& q) {
    auto has = [&q](const char* text) {
        if (!text) return false;
        std::string t = text;
        for (char& c : t) c = char(std::tolower((unsigned char)c));
        return t.find(q) != std::string::npos;
    };
    return has(o.label) || has(o.synonyms) || has(o.section) || has(s2::page_name(o.page)) || has(o.help);
}
void search_results(const std::string& query) {
    std::string q = query;
    for (char& c : q) c = char(std::tolower((unsigned char)c));
    std::set<std::string> shown;
    int count = 0;
    for (const s2::Option& o : s2::kOptions) {
        if (!matches(o, q) || !row_applies(o)) continue;
        const s2::Option* row = row_of(o);
        if (!row_applies(*row)) continue;
        // System > Debug only with that page's Show advanced, here too
        if ((row->flags & s2::kDebug) && !advanced_shown(int(s2::Page::System))) continue;
        if (!shown.insert(row->id).second) continue;
        count++;
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::Text("%s  >  %s", s2::page_name(row->page), row->section);
        ImGui::PopStyleColor();
        if (row->flags & s2::kOwnPage) {
            // drawn by its page (Mods): a way there
            std::string label = std::string(row->label) + "  (open " + s2::page_name(row->page) + ")";
            if (ImGui::Button(label.c_str())) {
                U.select_tab = ext::tab_index(ext::kPageTabs[int(row->page)].id);
                g_search[0] = 0;
            }
        } else {
            draw_row(*row);
        }
        ImGui::Separator();
    }
    if (!count) note("Nothing found for \"%s\".", query.c_str());
}

// Reset section: the rows of a section (and the options inside them) that have a known default and a setter
bool resettable(const s2::Option& o, int page) {
    if (!o.def || !row_applies(o) || (o.env && getenv(o.env)) || !has_setter(o)) return false;
    const s2::Option* row = row_of(o);
    return row_applies(*row) && row_visible(*row, page);
}
void section_reset(int page, const char* section, bool& any, bool& changed) {
    any = changed = false;
    for (const s2::Option& o : s2::kOptions)
        if (int(o.page) == page && !strcmp(o.section, section) && resettable(o, page)) {
            any = true;
            std::string v;
            changed |= row_value(o, v) && !same_value(v, o.def);
        }
}
void reset_section(int page, const char* section) {
    for (const s2::Option& o : s2::kOptions)
        if (int(o.page) == page && !strcmp(o.section, section) && resettable(o, page)) {
            std::string v;
            if (row_value(o, v) && !same_value(v, o.def)) set_row_value(o, o.def);
        }
}

// Quick setup's presets (settings_registry.h kPresets): a value this device cannot take is left out
bool preset_value_applies(const s2::Option& o) {
    if (!row_applies(o) || (o.env && getenv(o.env))) return false;
    const std::string_view id = o.id;
    if (id == "picture.ao") return render::feature_available(render::kFeatureAO);
    if (id == "picture.ao_hires") return render::feature_available(render::kFeatureAOHires);
    if (id == "picture.aniso") return render::feature_available(render::kFeatureAniso);
    if (id == "picture.shadow_blur") return render::feature_available(render::kFeatureShadowBlur);
    if (id == "performance.dynamic_resolution") return !dynres::min_from_env();
    if (id == "performance.shader_compile") return !bgshaders::env_override();
    return true;
}
bool preset_matches(const s2::Preset& p) {
    for (size_t i = 0; i < p.count; i++) {
        const s2::Option* o = s2::find(p.values[i].id);
        if (!o || !preset_value_applies(*o)) continue;
        std::string v;
        if (row_value(*o, v) && !same_value(v, p.values[i].value)) return false;
    }
    return true;
}
void apply_preset(const s2::Preset& p) {
    for (size_t i = 0; i < p.count; i++)
        if (const s2::Option* o = s2::find(p.values[i].id); o && preset_value_applies(*o)) set_row_value(*o, p.values[i].value);
}
// Custom: the player's own setup, "id=value;..." of every option a preset sets. Kept when a preset is picked over
// settings that match none, so the Custom button can bring them back.
constexpr const char* kCustomPresetKey = "customPreset";
const std::set<std::string_view>& preset_ids() {
    static const auto ids = [] {
        std::set<std::string_view> s;
        for (const s2::Preset& p : s2::kPresets)
            for (size_t i = 0; i < p.count; i++) s.insert(p.values[i].id);
        return s;
    }();
    return ids;
}
void save_custom() {
    std::string out, v;
    for (std::string_view id : preset_ids())
        if (const s2::Option* o = s2::find(id); o && preset_value_applies(*o) && row_value(*o, v))
            out += std::string(id) + "=" + v + ";";
    hostui::post([out] { hostui::set(kCustomPresetKey, out); });
}
void apply_custom(const std::string& saved) {
    for (size_t a = 0; a < saved.size();) {
        size_t b = saved.find(';', a);
        if (b == std::string::npos) b = saved.size();
        const std::string item = saved.substr(a, b - a);
        a = b + 1;
        const size_t eq = item.find('=');
        if (eq == std::string::npos || !preset_ids().count(std::string_view(item).substr(0, eq))) continue;
        if (const s2::Option* o = s2::find(item.substr(0, eq)); o && preset_value_applies(*o))
            set_row_value(*o, std::string_view(item).substr(eq + 1));
    }
}
void presets_row() {
    const s2::Preset* now = nullptr;
    for (const s2::Preset& p : s2::kPresets)
        if (!now && preset_matches(p)) now = &p;
    std::string custom;
    const bool have_custom = hostui::get(kCustomPresetKey, custom) && !custom.empty();
    // the four presets and Custom in a row, or in rows of three where the window is narrow (a phone)
    const float avail = ImGui::GetContentRegionAvail().x, gap = ImGui::GetStyle().ItemSpacing.x;
    const int per_row = avail >= ImGui::GetFontSize() * 6 * 5 + gap * 4 ? 5 : 3;
    const ImVec2 size(std::max(ImGui::GetFontSize() * 4, (avail - gap * (per_row - 1)) / per_row), ImGui::GetFrameHeight() * 1.6f);
    int i = 0;
    auto button = [&](const char* name, bool on) {
        if (i++ % per_row) ImGui::SameLine();
        if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        const bool pressed = ImGui::Button(name, size);
        if (on) ImGui::PopStyleColor();
        return pressed;
    };
    for (const s2::Preset& p : s2::kPresets) {
        if (button(p.name, now == &p)) {
            if (!now) save_custom();
            apply_preset(p);
        }
        if (overlay::tooltip_hovered()) ImGui::SetTooltip("%s", p.summary);
    }
    // lit while the settings match no preset; greyed while a preset is on and there is no own setup to go back to
    ImGui::BeginDisabled(now && !have_custom);
    if (button("Custom", !now) && now) apply_custom(custom);
    ImGui::EndDisabled();
    if (overlay::tooltip_hovered()) ImGui::SetTooltip("Your own settings, as they were before you picked a preset");
    note("Now: %s. A preset changes its options at once. Custom brings your own settings back.", now ? now->name : "Custom");
}

void draw_section_rows(int page, const char* section) {
    for (const s2::Option& o : s2::kOptions)
        if (int(o.page) == page && !strcmp(o.section, section) && row_visible(o, page)) draw_row(o);
}

void settings2_page(int page) {
    // the search field above every page (a controller opens the on-screen keyboard: text_entry.h)
    ImGui::SetNextItemWidth(std::min(ImGui::GetFontSize() * 20, ImGui::GetContentRegionAvail().x));
    text_entry::field("##settings2_search", g_search, sizeof g_search, 0, "Search all settings");
    if (g_search[0]) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Clear##settings2_search")) g_search[0] = 0;
    }
    ImGui::Spacing();
    if (g_search[0]) {
        search_results(g_search);
        controls_dialogs();  // (a binding found here may ask its question)
        return;
    }
    const float dot = ImGui::GetFontSize() * 0.8f;  // room for the changed dot
    switch (page) {
    case int(s2::Page::QuickSetup): {
        heading("Presets");
        presets_row();
        heading("Most changed");
        note("The settings most people change first. Every other option is on its page, or type its name above.");
        ImGui::Indent(dot);
        for (const char* id : s2::kQuickSetup)
            if (const s2::Option* o = s2::find(id); o && row_applies(*o)) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                ImGui::Text("%s  >  %s", s2::page_name(o->page), o->section);
                ImGui::PopStyleColor();
                draw_row(*o);
                ImGui::Spacing();
            }
        ImGui::Unindent(dot);
        return;
    }
    case int(s2::Page::Mods): tab_mods(); return;  // (without the built-in features: mods_host().hide_builtin)
    case int(s2::Page::Help): heading("About"); help_about(); return;
    default: break;
    }
    bool first = true;
    for (const s2::Section& s : s2::kSections) {
        if (int(s.page) != page) continue;
        bool any = false;
        for (const s2::Option& o : s2::kOptions)
            any |= int(o.page) == page && !strcmp(o.section, s.name) && row_visible(o, page);
        if (!any) continue;
        // the first section starts open; ImGui keeps each one's state after that
        const bool open = ImGui::CollapsingHeader(s.name, (first ? ImGuiTreeNodeFlags_DefaultOpen : 0) | ImGuiTreeNodeFlags_AllowOverlap);
        bool resets = false, changed = false;
        section_reset(page, s.name, resets, changed);
        if (resets) {  // Reset section, at the right end of the header
            const char* label = "Reset section";
            const float bw = ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2;
            // the content region's right edge (window coordinates), read at the start of the line below the header
            const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
            ImGui::SameLine(std::max(0.0f, right - bw));
            ImGui::PushID(s.name);
            ImGui::BeginDisabled(!changed);
            if (ImGui::SmallButton(label)) reset_section(page, s.name);
            ImGui::EndDisabled();
            if (overlay::tooltip_hovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", changed ? "Sets this section's options back to their defaults (where known)"
                                                : "Every option here with a known default has it");
            ImGui::PopID();
        }
        if (open) {
            ImGui::Indent(dot);
            draw_section_rows(page, s.name);
            ImGui::Unindent(dot);
        }
        first = false;
    }
    if (first) note("This page's options are advanced ones: Show advanced below shows them.");
    if (page == int(s2::Page::Controls)) controls_dialogs();
    ImGui::Spacing();
    ImGui::Separator();
    bool adv = advanced_shown(page), v;
    if (check("Show advanced", adv, &v)) set_advanced_shown(page, v);
    help(page == int(s2::Page::System) ? "Also shows the less common options of this page, and Debug."
                                       : "Also shows the less common options of this page.");
}

// The bottom row of the Settings window (every tab): Quit Game, and on Android Close Settings before it.
// Quit Game asks first (quit_dialog.h); Quit then ends the game through the host (hostui::quit).
bool g_test_quit = false;  // WWHD_TEST_OVERLAY=quit: choose Quit Game once the menu is up
void quit_row(bool& open) {
#ifdef __ANDROID__
    bool close = false;
    bool ask = quit::bottom_row(true, &close);
    if (close) open = false;
#else
    (void)open;
    bool ask = quit::bottom_row(false, nullptr);
#endif
    if (ask) LOG("[quit] Settings > Quit Game: asking");
    auto request = g_quit_shortcut.load();
    if (request == QuitShortcut::PendingGame || request == QuitShortcut::PendingSettings) {
        const auto showing = request == QuitShortcut::PendingGame ? QuitShortcut::Game : QuitShortcut::Settings;
        if (g_quit_shortcut.compare_exchange_strong(request, showing)) {
            ask = true;
            LOG("[quit] shortcut: asking");
        }
    }
    if (g_test_quit && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
        g_test_quit = false;
        ask = true;
        LOG("[quit] test: Settings > Quit Game chosen");
    }
    // test runs: WWHD_TEST_QUIT_ANSWER=quit|cancel answers 1.5 s after the question shows (as on macOS)
    static const quitprompt::Answer test = quitprompt::test_answer([](const char* n) -> const char* { return getenv(n); });
    static double asked = -1;
    if (ask) asked = ImGui::GetTime();
    quit::Answer forced = quit::Answer::None;
    if (asked >= 0 && ImGui::GetTime() - asked >= 1.5) {
        if (test == quitprompt::Answer::Quit) forced = quit::Answer::Quit;
        if (test == quitprompt::Answer::Cancel) forced = quit::Answer::Cancel;
    }
    const bool back = navigation_pressed(input_map::menu_input(input_map::kB));
    const auto answer = quit::dialog(ask, ss::in_gameplay(), back, forced);
    if (answer == quit::Answer::None) return;
    asked = -1;
    const bool return_to_game = g_quit_shortcut.exchange(QuitShortcut::None) == QuitShortcut::Game;
    if (answer == quit::Answer::Cancel) {
        if (back) g_pad_b_used = true;  // B answered: the menu stays open
        if (return_to_game) open = false;
        LOG("[quit] answer: Cancel; back to %s", return_to_game ? "game" : "Settings");
        return;
    }
    LOG("[quit] answer: Quit");
    // posted: the settings changes posted before (each one saved as it is made) are done first
    hostui::post([] { hostui::quit(); });
}

void settings_window() {
    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 ds = io.DisplaySize;
    // the Controls drawing wants room: that tab gets (almost) the whole picture
#ifdef __ANDROID__
    const ImVec2 size(ds.x * 0.98f, ds.y * 0.97f);
#else
    const ImVec2 size = shown_builtin() == kControls ? ImVec2(std::min(1240.0f, ds.x * 0.98f), std::min(720.0f, ds.y * 0.97f))
                                           : ImVec2(std::min(860.0f, ds.x * 0.94f), std::min(620.0f, ds.y * 0.92f));
#endif
    ImVec2 panelSize = size, panelPos(ds.x * 0.5f, ds.y * 0.5f);
    bool placement = shown_builtin() == kDisplay &&
                     (gfx::g_mode == gfx::kDrcPip || gfx::g_mode == gfx::kDrcAuto || gfx::g_mode == gfx::kDrcOff);
#ifdef __ANDROID__
    placement = placement && !gfx::g_has_drc_window;
#endif
    // Moving the panel out of the preview's way: never while dragging (the panel would jump under the
    // pointer), and only to a space that keeps it usable; otherwise it stays centred over the preview.
    static ImVec2 lastPanelSize, lastPanelPos;
    static bool lastPlaced = false;
    if (placement && lastPlaced && ImGui::IsAnyItemActive()) {
        panelSize = lastPanelSize, panelPos = lastPanelPos;
    } else if (placement) {
        const auto b = gfx::pip_box(pip_tv_box(), gfx::g_drc_aspect, gfx::g_pip_size, gfx::pip_position());
        const float gap = 8;
        const gfx::Box spaces[] = {
            {0, 0, std::max(0.0f, b.x - gap), ds.y},
            {b.x + b.w + gap, 0, std::max(0.0f, ds.x - b.x - b.w - gap), ds.y},
            {0, 0, ds.x, std::max(0.0f, b.y - gap)},
            {0, b.y + b.h + gap, ds.x, std::max(0.0f, ds.y - b.y - b.h - gap)}
        };
        auto usable = [&](gfx::Box area) { return std::min(area.w, size.x) * std::min(area.h, size.y); };
        auto best = spaces[0];
        for (auto area : spaces)
            if (usable(area) > usable(best)) best = area;
        const ImVec2 fitted(std::min(size.x, best.w), std::min(size.y, best.h));
        if (fitted.x >= size.x * 0.75f && fitted.y >= size.y * 0.6f) {
            panelSize = fitted;
            panelPos = ImVec2(best.x + best.w / 2, best.y + best.h / 2);
        }
    }
    lastPlaced = placement, lastPanelSize = panelSize, lastPanelPos = panelPos;
    ImGui::SetNextWindowPos(panelPos, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(panelSize, ImGuiCond_Always);
    ImGuiWindowFlags fl = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                          ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking;  // docking: the editor's panels only
    bool open = true;
    if (U.just_opened) {
        ImGui::SetNextWindowFocus();  // keyboard / controller navigation starts in the menu
        U.just_opened = false;
    }
    if (ImGui::Begin("Wind Waker HD  -  Settings", &open, fl)) {
        apply_settings2();  // the pages or the old tabs (New Settings layout)
        const std::vector<ext::ShownTab>& tabs = ext::tabs();  // built-in and added (extensions.h)
        // L / R on a controller switch tabs
        if (U.cap_action < 0 && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
            // in Mods (or an added tab with sub-tabs), L / R move between its areas first
            auto areas = [](int builtin, int direction) {
                if (builtin == kControls) {
                    const int next = U.controls_page + direction;
                    if (next < 0 || next >= 5) return false;
                    U.select_controls_page = next;
                    return true;
                }
                return builtin == kMods && modsui::shoulder(direction, ext::pages());
            };
            for (int direction : {-1, +1})
                if (navigation_pressed(direction < 0 ? input_map::kPadLB : input_map::kPadRB))
                    if (const int t = ext::shoulder(U.tab, direction, areas); t >= 0) U.select_tab = t;
        }
        if(!setup_run.rebuilding)code_mod_dialog();
        restart_notice_frame(true);
        if (ImGui::BeginTabBar("tabs", ImGuiTabBarFlags_FittingPolicyShrink)) {
            for (int i = 0; i < int(tabs.size()); i++) {
                if (!tabs[i].visible()) continue;  // a tab only some launches have (the world editor's, with --editor)
                ImGuiTabItemFlags f = U.select_tab == i ? ImGuiTabItemFlags_SetSelected : 0;
                if (ImGui::BeginTabItem(tabs[i].name.c_str(), nullptr, f)) {
                    if (U.tab != i) U.cap_action = -1, g_capturing_keys = false, U.cap_note.clear();
                    U.tab = i;
                    // the page ends one row above the bottom of the window: the bottom row (quit_row)
                    ImGui::BeginChild("page", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()), ImGuiChildFlags_NavFlattened);
                    if (tabs[i].page >= 0) settings2_page(tabs[i].page);  // Settings 2.0
                    else switch (tabs[i].builtin) {
                    case kSaves: tab_saves(); break;
                    case kGraphics: tab_graphics(); break;
                    case kDisplay: tab_display(); break;
                    case kAudio: tab_audio(); break;
                    case kMods: tab_mods(); break;
                    case kControls: tab_controls(); break;
                    case kShortcuts: tab_shortcuts(); break;
                    case kAbout: tab_about(); break;
                    default:  // an added tab
                        popup::tab_back() = {navigation_pressed(input_map::menu_input(input_map::kB)), false};
                        if (tabs[i].draw) tabs[i].draw();
                        if (popup::tab_back().used) g_pad_b_used = true;
                        break;
                    }
                    ImGui::EndChild();
                    ImGui::EndTabItem();
                }
            }
            U.select_tab = -1;
            ImGui::EndTabBar();
        }
        quit_row(open);
        controller_setup_frame();  // the controller setup and its offer, over any tab
        remote_pad_pairing_frame();  // a phone waits for its pairing code
        touch_question_frame();    // the first-start touch controls question (P8)
    }
    ImGui::End();
    // B (not while choosing an input or in a list) or the close button closes the menu
    if (!open) set_open(false, OpenReason::CloseButton);
    if (U.cap_action < 0 && navigation_pressed(input_map::menu_input(input_map::kB)) && !g_pad_b_used && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId))
        set_open(false, OpenReason::B);
    g_pad_b_used = false;
}

}  // namespace

// ---------------------------------------------------------------- API
bool is_open() { return g_open.load(std::memory_order_relaxed); }
static std::atomic<bool> g_shortcut_took{false};  // a platform shortcut took a poll's input (shortcut_took_input)
void activate_shortcut(int action, KeyOrigin origin) {
    using namespace input_map;
    if (action < 0 || action >= kShortcutCount) return;
    if (action == kSettings) { set_open(!is_open(), OpenReason::F1, origin); return; }
    if (action == kQuit) {
        if (g_capturing_keys.load() || g_external_capture.load() || g_dialog_open.load() || text_entry::active()) return;
        auto expected = QuitShortcut::None;
        const auto request = is_open() ? QuitShortcut::PendingSettings : QuitShortcut::PendingGame;
        if (!g_quit_shortcut.compare_exchange_strong(expected, request)) return;
        set_open(true, OpenReason::API, origin);
        if (!is_open()) g_quit_shortcut = QuitShortcut::None;  // no visible window to host the question
        return;
    }
    LOG("[shortcuts] %s", shortcut_info(action).id);
    hostui::post([action] {
        if (action >= kSave1 && action <= kSave5) { ss::request_save(action - kSave1 + 1); return; }
        if (action >= kLoad1 && action <= kLoad5) { ss::request_load(action - kLoad1 + 1); return; }
        switch (action) {
        case kFullscreen: hostui::set_fullscreen(!hostui::fullscreen()); break;
        case kPhoto: screenshot::request(); break;
        case kResolution: {
            const float scales[] = {1, 1.5f, 2, 3};
            float next = scales[0];
            for (float scale : scales) if (scale > hostui::res_scale() + 0.01f) { next = scale; break; }
            hostui::set_res_scale(next); break;
        }
        case kAO: if (render::feature_available(render::kFeatureAO)) render::set_ao_mode((render::ao_mode() + 1) % 3); break;
        case kAOHires: if (render::feature_available(render::kFeatureAOHires)) render::set_ao_hires(!render::ao_hires()); break;
        case kAniso: if (render::feature_available(render::kFeatureAniso)) render::set_aniso(!render::aniso()); break;
        case kInterpolation: interp::toggle_fps(60); break;
        case kFXAA:  // (Anti-aliasing: Original -> Off -> FXAA -> SMAA -> Temporal -> Original, #1033, #1056)
            render::set_aa_mode(render::next_aa_mode());
            break;
        case kPiP:  // as Cmd+G in picture-in-picture and Automatic (there it pins, or peeks at the song list: #694)
            if (hostui::drc_mode() != gfx::kDrcPip && hostui::drc_mode() != gfx::kDrcAuto) { hostui::set_drc_mode(gfx::kDrcPip); hostui::show_drc(true); }
            else hostui::show_drc(!hostui::drc_shown());
            break;
        case kPerformance:  // off -> minimal -> full -> off
            set_perf_mode(perf_mode() == PerfOverlay::Off ? PerfOverlay::Minimal
                          : perf_mode() == PerfOverlay::Minimal ? PerfOverlay::Full : PerfOverlay::Off);
            break;
        case kMute: {
            static float before = 1;
            float v = audio::master_volume(); if (v > 0) before = v;
            audio::set_master_volume(v > 0 ? 0 : before); break;
        }
        case kVolumeDown: audio::set_master_volume(std::max(0.0f, audio::master_volume() - 0.05f)); break;
        case kVolumeUp: audio::set_master_volume(std::min(1.0f, audio::master_volume() + 0.05f)); break;
        case kAimStick: ss::notice(mods::switch_aim_stick()); break;  // #666: saved; the next pad read uses it
        case kShowHud: mods::hud_show_all(); break;  // #453: the faded HUD for 5 s (the next logic step)
        case kMark: editor::start_mark(); break;    // the world editor's test mode: a note on the spot shown (marks.h)
        default: break;
        }
        hostui::graphics_changed();
    });
}
void offer_controller_setup(const std::string& guid, const std::string& name) {
    {
        std::lock_guard<std::mutex> lk(g_offer_mu);
        for (const auto& o : g_offers)
            if (o.first == guid && o.second == name) return;
        g_offers.emplace_back(guid, name);
    }
    LOG("[input] new controller %s: the controller setup is offered", name.c_str());
    if (!is_open()) {
        g_setup_opened_menu = true;
        set_open(true, OpenReason::API);
    }
}
void external_binding_capture(bool active) {
    if (active) { g_external_capture = true; g_external_capture_finished = false; }
    else if (g_external_capture.load()) {
        g_external_capture_finished = true; // publish before releasing the active capture flag
        g_external_capture = false;
    }
}
// The held-Select Settings shortcut is on: Select is no other shortcut's modifier and no binding capture runs
// (poll_controller_shortcuts opens Settings with it; hold_select_for_settings keeps Select from the game meanwhile).
static bool select_hold_shortcut(const input_map::Mapping& m) {
    for (const auto& b : m.shortcuts) if (b.hold == input_map::kPadOptions && b.button) return false;
    return !g_capturing_keys.load();
}
void poll_controller_shortcuts(const float* values) {
    if (g_no_host && !getenv("WWHD_TEST_PAD")) return;
    PadValues pad;
    std::copy(values, values + input_map::kPadCount, pad.begin());
    static ReleaseGate capture_gate;
    capture_gate.filter(pad.data(), g_capturing_keys.load() || g_external_capture.load() || g_external_capture_finished.exchange(false));
    // the platform's shortcuts (extensions.h) first: the inputs one takes stay from the settings shortcut
    // until released, and from the game (shortcut_took_input)
    if (!ext::shortcuts().empty() && ext::poll_shortcuts(pad, is_open())) g_shortcut_took = true;
    static input_map::ShortcutPoll bindings;
    const auto m = input_map::current();
    const PadValues available = pad;
    const auto pressed = bindings.poll(m, available.data(), pad.data());
    // issue #267: a background controller press never opens Settings (settings_shortcut.h)
    const bool may_open = controller_may_open_settings(input::window_focused(), input::background_controllers());
    auto activate = [&](int a) {
        if (a == input_map::kQuit && !is_open() && !may_open) return;
        if (a == input_map::kSettings) {
            const auto& b = m.shortcuts[a];
            if (!is_open() && !may_open) return;
            set_open(!is_open(), !b.hold && b.button == input_map::kPadHome ? OpenReason::Home : OpenReason::API);
        } else activate_shortcut(a);
    };
    if (!captures()) for (int a : pressed) activate(a);
    else for (int a : pressed) if (a == input_map::kSettings && !g_capturing_keys.load()) activate(a);
    static SettingsShortcut shortcut;
    const auto action = shortcut.poll(now_s(), select_hold_shortcut(m) && pad[input_map::kPadOptions] > 0.5f,
                                     false, is_open()); // Home is an ordinary, remappable Settings binding.

    if (action == SettingsShortcut::Close || (action == SettingsShortcut::Open && may_open))
        set_open(action == SettingsShortcut::Open, shortcut.reason());
}
void hold_select_for_settings(uint64_t device, float* game) {
    static std::mutex mu;
    static std::map<uint64_t, SelectForGame> states;
    if (g_no_host && !getenv("WWHD_TEST_PAD")) return;
    // while a Select hold could open Settings (the conditions of poll_controller_shortcuts)
    const bool active = select_hold_shortcut(input_map::current()) && !is_open() &&
        controller_may_open_settings(input::window_focused(), input::background_controllers());
    std::lock_guard<std::mutex> lk(mu);
    game[input_map::kPadOptions] = states[device].filter(now_s(), game[input_map::kPadOptions], active);
}
bool shortcut_took_input() { return g_shortcut_took.exchange(false); }

void set_open(bool open, OpenReason reason, KeyOrigin origin) {
#ifdef WWHD_SDL_HOST
    if (open && window_target::selected.load() == window_target::Window::None) return;
#endif
    if (g_open.exchange(open) == open) return;
    if (!open) {
        g_dialog_open = false;
        g_quit_shortcut = QuitShortcut::None;
    }
    for (auto& k : g_held_keys) k = false;
    input::release_keys();  // keys held now belong to the menu (opening) or are not stuck in the game (closing)
    if (open) {
        mods::fast_forward_reset();
        mods::lock_on_reset();
        mods::quick_use_reset();
        mods::mouse_suspend();  // a captured mouse is captured again when play has the window back (issue #733)
        U.just_opened = true;
        U.slots_time = -1;
        g_binding_choice_due = true;  // Controls opens on the controller in use again
    }
    const auto message = open_message(open, reason, origin, render::frame_count());
    LOG("%s", message.c_str());
}
// inputs still held when the overlay closes stay from the game in the hosts' input pumps (release_gate.h)
bool blocks_input() { return captures(); }
// A platform's input layer (extensions.h, the world editor): its mode while the menu is closed, and
// whether its overlay windows were under the pointer at the last frame.
std::atomic<bool> g_layer_mouse{false};
std::atomic<float> g_quit_pointer_x{-1}, g_quit_pointer_y{-1};
int layer_mode() {
    if (!ext::sealed() || is_open()) return 0;
    const auto& layer = ext::input_layer();
    return layer.mode ? layer.mode() : 0;
}
bool layer_takes_pointer() {
    const int m = layer_mode();
    return file_select_quit::pointer(g_quit_pointer_x.load(), g_quit_pointer_y.load()) || m == 1 || (m == 2 && g_layer_mouse.load());
}
bool pointer_layer_active() { return file_select_quit::visible() || layer_mode() != 0; }
bool captures() { return is_open() || text_entry::active(); }
bool dialog_open() { return is_open() && (g_dialog_open.load() || g_pip_editing.load()); }  // (and Back finishes moving the PiP diagram)
bool alive() { return now_s() - g_last_frame.load(std::memory_order_relaxed) < 1.0; }
PerfOverlay perf_mode() { return PerfOverlay(g_perf.load(std::memory_order_relaxed)); }
bool perf_shown() { return perf_mode() != PerfOverlay::Off; }
void set_perf_mode(PerfOverlay mode) {
    g_perf = int(mode);
    // settings.ini keeps 1 = full (files from before the minimal mode), 2 = minimal
    const char* saved = mode == PerfOverlay::Full ? "1" : mode == PerfOverlay::Minimal ? "2" : "0";
    hostui::post([saved] { hostui::set("perfOverlay", saved); });
}
void set_perf_shown(bool on) { set_perf_mode(on ? PerfOverlay::Full : PerfOverlay::Off); }

void focus_lost() {
    for (auto& k : g_held_keys) k = false;
    if (captures()) push({Event::Focus});
}

bool key(int code, bool down, bool repeat, int mods, KeyOrigin origin) {
    if (g_no_host_keys) return false;
#ifdef __ANDROID__
    if (!getenv("WWHD_ANDROID_KEYBOARD") && !captures()) return false;
#endif
#ifdef __ANDROID__
    const int action = getenv("WWHD_ANDROID_KEYBOARD") ? input_map::shortcut_for_key(input_map::current(), code, mods) : -1;
#else
    const int action = input_map::shortcut_for_key(input_map::current(), code, mods);
#endif
    const bool escape = code == kVK_Escape;
    // Esc with a captured mouse (mouse camera) only frees the mouse, whatever it is bound to; Settings
    // opens on the next Esc. Both hosts route keys here before their own mouse handling.
    if (escape && !captures() && mods::mouse_captured()) {
        if (down && !repeat) mods::mouse_release();
        return true;
    }
    // Next, an action of a platform layer (the world editor's placing, handle drag or quest connection):
    // the first Esc cancels it, its release and repeats stay with it; Settings opens on an Esc with nothing
    // to cancel.
    static LayerEscape layer_escape;
    if (escape) {
        static const std::function<bool()> none;
        const bool active = !captures() && layer_mode() != 0;  // layer_mode: only once the registry is sealed
        if (layer_escape.route(down, repeat, active, active ? ext::input_layer().cancel : none)) return true;
    }
    // Inside Settings or the game's text prompt Esc keeps its own meaning (close, cancel) below,
    // also when it is the Settings key.
    const bool settings = action == input_map::kSettings && !(escape && captures());
    if (!g_capturing_keys.load() && action >= 0 && (settings || !captures())) {
        static ToggleGuard settingsGuard;
        const bool activate = settings ? settingsGuard.press(down, repeat, now_s()) : down && !repeat;
        if (activate && settings && escape) set_open(!is_open(), OpenReason::Esc, origin);
        else if (activate) activate_shortcut(action, origin);
        return true;
    }
    if (const int layer = text_entry::active() ? 0 : layer_mode()) {
        // the world editor's overlays: their key handler first (Tab), then Dear ImGui sees the key too;
        // the game keeps it unless a text field of the overlays has the keyboard
        const bool typing = g_wants_text.load();
        const auto& filter = ext::input_layer().key;
        if (filter && filter(code, down, repeat, typing)) return true;
        if (layer == 1 || typing) {
            if (code >= 0 && code < 256 && !repeat) g_held_keys[code] = down;
            push({Event::Key, code, down, 0, 0, mods});
        }
        if (typing) return true;
    }
    if (!is_open()) {
        // the game's text prompt (text_entry.h) has the keyboard while it shows; F1 above still opens the menu
        if (!text_entry::active()) return false;
        text_entry::key(code, down, repeat);
        return true;
    }
    if (code >= 0 && code < 256 && !repeat) g_held_keys[code] = down;
    if (g_capturing_keys.load()) {
        if (down && !repeat) {
            g_capture_mods = mods; g_capture_key = code;
        }
        return true;
    }
    // a dialog or a list in Settings: Esc closes that (popup.h), the menu stays
    if (code == kVK_Escape && (g_dialog_open.load() || g_pip_editing.load())) {
        push({Event::Key, code, down, 0, 0, mods});
        return true;
    }
    if (code == kVK_Escape && down && !repeat) {
        set_open(false, OpenReason::Esc, origin);
        return true;
    }
    push({Event::Key, code, down, 0, 0, mods});
    return true;
}
bool text(const char* utf8) {
    if ((!is_open() && !(layer_mode() && g_wants_text.load())) || g_no_host_keys || !utf8 || !*utf8) return false;
    Event e{Event::Text};
    e.text = utf8;
    push(e);
    return true;
}
void set_clipboard_text(const char* utf8) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_clipboard = utf8 ? utf8 : "";
}
bool wants_text() { return (is_open() || layer_mode() != 0) && g_wants_text.load(); }
void set_stereo_pointer_visible(bool visible) { g_stereo_pointer_visible=visible; }
bool mouse_move(float nx, float ny, bool touch) {
    g_quit_pointer_x = nx; g_quit_pointer_y = ny;
    const int layer = layer_mode();
    if (g_no_host_mouse || (!captures() && stereo::requestedMode==stereo::Off && !layer && !file_select_quit::visible())) return false;
    push({Event::MousePos, 0, false, nx, ny, 0, touch});
    return captures() || layer_takes_pointer();
}
void test_pointer(float nx, float ny, bool down) {
    g_quit_pointer_x = nx; g_quit_pointer_y = ny;
    push({Event::MousePos, 0, false, nx, ny, 0, false});
    push({Event::MouseButton, 0, down, 0, 0, 0, false});
}
// The capture and navigation order is shared with the game-free SDL UI regression.
void prepare_menu_input(ImGuiIO& io, bool open, bool mouse_used) {
    U.capture_completed = false;
    const bool capturing_at_start = U.cap_action >= 0;
    apply_capture();
    std::copy(std::begin(U.prev), std::end(U.prev), U.nav_prev.begin());
    std::copy(std::begin(U.values), std::end(U.values), U.nav_values.begin());
    const auto quit = g_quit_shortcut.load();
    const bool opening_quit = quit == QuitShortcut::PendingGame || quit == QuitShortcut::PendingSettings;
    // The opening chord must not activate a Settings control before the confirmation is drawn.
    U.capture_navigation_gate.filter(U.nav_values.data(), capturing_at_start || U.capture_completed || opening_quit);
    const int face[4] = {input_map::menu_input(input_map::kA), input_map::menu_input(input_map::kB),
                          input_map::menu_input(input_map::kX), input_map::menu_input(input_map::kY)};
    U.gamepad_navigation.feed(io, U.nav_values.data(), U.nav_prev.data(), open && U.cap_action < 0 && !capturing_at_start, mouse_used, face);  // the text prompt reads the controller itself
    popup::controller_nav() = (io.ConfigFlags & ImGuiConfigFlags_NavEnableGamepad) != 0;  // dialogs: a selection, stick scrolling
}
bool pointer_shortcut(int code, bool down) {
    if (g_no_host_mouse || captures()) return false;
    const int action = input_map::shortcut_for_key(input_map::current(), code, 0);
    if (action < 0) return false;
    if (down) activate_shortcut(action);
    return true;
}
bool mouse_button(int button, bool down, bool touch) {
    if (!captures() && layer_takes_pointer() && !g_no_host_mouse) {
        if (button >= 0 && button < 5) push({Event::MouseButton, button, down, 0, 0, 0, touch});
        return true;
    }
    if (!captures() || g_no_host_mouse) return false;
    if (button < 0 || button >= 5) return true;
    if (!touch && g_capturing_keys.load() && down) {
        g_capture_mods = 0; g_capture_key = input_map::kMouse1 + button;
        return true;
    }
    push({Event::MouseButton, button, down, 0, 0, 0, touch});
    return true;
}
bool mouse_wheel(float dx, float dy) {
    if (!captures() && layer_takes_pointer() && !g_no_host_mouse) {
        push({Event::Wheel, 0, false, dx, dy, 0});
        return true;
    }
    if (!captures() || g_no_host_mouse) return false;
    if (g_capturing_keys.load() && dy != 0) {
        g_capture_mods = 0; g_capture_key = dy > 0 ? input_map::kWheelUp : input_map::kWheelDown;
        return true;
    }
    push({Event::Wheel, 0, false, dx, dy, 0});
    return true;
}
void set_android_screen_dpi(float dpi) { g_android_dpi = dpi; }
void set_density(float d) { g_density = d > 0.5f ? d : 1.0f; }

ImDrawData* frame(float pw, float ph, void (*renderer_init)()) {
    static TestSwitch test = parse_test();
    static bool prefs_read = false;
    if (!prefs_read) {
        prefs_read = true;
        std::string v;
        if (hostui::get("perfOverlay", v))
            g_perf = int(v == "1" ? PerfOverlay::Full : v == "2" ? PerfOverlay::Minimal : PerfOverlay::Off);
        // the saved controller choice (WWHD_PRO_CONTROLLER wins); it also hides or shows the GamePad screen
        if (!getenv("WWHD_PRO_CONTROLLER") && hostui::get("proController", v))
            hostui::post([pro = v == "1"] { hostui::set_pro_controller(pro); });
        // the iPhone GamePad: its paired phones, and on if it was (WWHD_REMOTE_PAD starts it anyway)
        remote_pad::load_paired(hostui::get("remotePadPhones", v) ? v : std::string());  // (also when none is saved)
        if (remote_pad::host_supported() && hostui::get("remotePad", v) && v == "1") remote_pad::set_enabled(true);
        // the saved rumble choice (WWHD_RUMBLE wins)
        if (!rumble::env_override() && hostui::get("rumble", v)) rumble::set_enabled(v != "0");
#ifdef __ANDROID__
        if (!phone_rumble::env_override() && hostui::get("phoneRumble", v)) phone_rumble::choice = phone_rumble::parse(v.c_str());
        // the saved "Keep off the fastest cores" (WWHD_AVOID_FASTEST_CORES wins)
        if (!core_choice::env_override() && hostui::get("avoidFastestCores", v)) core_choice::choose(v == "1");
#endif
        // the saved aspect ratio (WWHD_ASPECT wins; issue #108: it was not remembered)
        if(!getenv("WWHD_FOV_SCALE")&&hostui::get("gameplayFovScale",v))aspect::set_fov_scale(strtof(v.c_str(),nullptr));
        // the saved dynamic resolution (WWHD_DYNRES_MIN wins)
        if (!dynres::min_from_env() && hostui::get("dynResMin", v)) dynres::set_min(strtof(v.c_str(), nullptr));
        if (!getenv("WWHD_ASPECT") && hostui::get("aspectMode", v)) {
            const int m = atoi(v.c_str());
            if (aspect::is_preset(m)) aspect::set_mode(m);
        }
        if (!getenv("WWHD_HUD_ASPECT") && hostui::get("hudAspectMode", v)) {
            const int m = atoi(v.c_str());
            if (m >= 0 && m < aspect::kHudModes) aspect::set_hud_mode(m);
        }
        // the saved gyro settings (WWHD_GYRO overrides the source)
        hostui::post([] { load_gyro(); });
    }
    if (!test.done && render::frame_count() + 1 >= test.at) {
        test.done = true;
        if (test.tab >= 0) U.select_tab = U.tab = test.tab;
        if (test.open) set_open(true);
        if (test.quit) g_test_quit = true;
        if (test.perf) g_perf = int(PerfOverlay::Full);
        if (test.perf_minimal) g_perf = int(PerfOverlay::Minimal);
        LOG("[overlay] test switch: %s", getenv("WWHD_TEST_OVERLAY"));
    }
    // WWHD_TEST_OVERLAY_CLOSE=<TV frame>: the menu closed again (a test that opened it goes on playing)
    static uint64_t test_close = getenv("WWHD_TEST_OVERLAY_CLOSE") ? strtoull(getenv("WWHD_TEST_OVERLAY_CLOSE"), nullptr, 10) : 0;
    if (test_close && render::frame_count() + 1 >= test_close) {
        test_close = 0;
        set_open(false);
        LOG("[overlay] test switch: closed");
    }
#ifdef WWHD_HAS_VULKAN
    // debug: WWHD_TEST_PRESENT_MODE=mailbox@330 picks Graphics > Presentation at TV frame 330, as the
    // radio button does (the swapchains are recreated)
    static const char* tpm = getenv("WWHD_TEST_PRESENT_MODE");
    if (tpm) {
        const char* at = strchr(tpm, '@');
        if (render::frame_count() + 1 >= (at ? strtoull(at + 1, nullptr, 10) : 1)) {
            std::string m(tpm, at ? at - tpm : strlen(tpm));
            int mode = m == "mailbox" ? gfxvk::kPresentMailbox : m == "immediate" ? gfxvk::kPresentImmediate : gfxvk::kPresentFifo;
            LOG("[overlay] test: presentation %s", m.c_str());
            post_changed([mode] { gfxvk::set_present_mode(mode); });
            tpm = nullptr;
        }
    }
#endif
    // debug: WWHD_TEST_PROFILING=1@600 (or 0@N) sets Graphics > Detailed performance profiling at TV
    // frame N, as the checkbox does (saved too)
    static const char* tprof = getenv("WWHD_TEST_PROFILING");
    if (tprof) {
        const char* at = strchr(tprof, '@');
        if (render::frame_count() + 1 >= (at ? strtoull(at + 1, nullptr, 10) : 1)) {
            const bool on = tprof[0] == '1';
            LOG("[overlay] test: detailed performance profiling %s", on ? "on" : "off");
            rprof::set_requested(on);
            hostui::post([on] { hostui::set(rprof::kSettingKey, on ? "1" : "0"); });
            tprof = nullptr;
        }
    }
    // debug: WWHD_TEST_BG_SHADERS=fast@600 (or 0@N) sets Graphics > Shader compile at TV frame N, as the
    // radio buttons do (saved too)
    static const char* tbg = getenv("WWHD_TEST_BG_SHADERS");
    if (tbg) {
        const char* at = strchr(tbg, '@');
        if (render::frame_count() + 1 >= (at ? strtoull(at + 1, nullptr, 10) : 1)) {
            const std::string value(tbg, at ? size_t(at - tbg) : strlen(tbg));
            const auto l = bgshaders::parse_level(value.c_str());
            LOG("[overlay] test: shader compile %s", bgshaders::level_name(l));
            bgshaders::set_level(l);
            hostui::post([l] { hostui::set(bgshaders::kSettingKey, bgshaders::level_value(l)); });
            tbg = nullptr;
        }
    }
    // the iPhone GamePad: a phone asks to pair (Settings opens with the code); a changed list is saved
    if (remote_pad::take_pairing_request() && !is_open()) {
        g_pairing_opened_menu = true;
        set_open(true, OpenReason::API);
    }
    if (std::string phones; remote_pad::take_paired_changed(phones))
        hostui::post([phones] { hostui::set("remotePadPhones", phones); });
    const double t = now_s();
    if (U.last_present > 0) {
        U.frame_ms[U.frame_i] = (float)((t - U.last_present) * 1000.0);
        U.frame_i = (U.frame_i + 1) % 120;
    }
    U.last_present = t;
    g_last_frame = t;
    g_average.sample(t, gx2::flips_presented(), interp::executed_steps(), int(render::active()),
                     interp::mode(), interp::fps(), hostui::res_scale());
#if WWHD_DECOMP
    g_t60_rate.sample(t);
#endif
    read_controller();
    // the game's text prompt shows unless the menu is open over it (the menu has the input then)
    const PerfOverlay perfMode = perf_mode();
    const bool open = is_open(), perf = perfMode != PerfOverlay::Off, text = !open && text_entry::active();
    if (wwhd_trace::enabled()) {
        wwhd_trace::sink = [](const char* line) { LOG("[overlay-trace] %s",line); };
        wwhd_trace::open = open;
        static bool was_open = false;
        if (open && !was_open) { U.gamepad_navigation.reset_trace(); wwhd_trace::emit("open frame=%d", U.init ? ImGui::GetFrameCount() : 0); }
        was_open = open;
    }
    perf::set_demand(perf, open && shown_builtin() == kGraphics, perfMode == PerfOverlay::Full);
    // Headless report QA uses the same formatter as the clipboard button; no clipboard mutation.
    // WWHD_TEST_PERF_REPORT=file (at WWHD_TEST_PERF_REPORT_AT presented frames, default 300), or
    // file@frames,file@frames,... for several reports in one run
    struct TestReport { std::string path; uint64_t at; bool written; };
    static std::vector<TestReport> testReports = [] {
        std::vector<TestReport> list;
        const char* e = getenv("WWHD_TEST_PERF_REPORT");
        const char* a = getenv("WWHD_TEST_PERF_REPORT_AT");
        const uint64_t defaultAt = a ? strtoull(a, nullptr, 10) : 300;
        for (std::string rest = e ? e : ""; !rest.empty();) {
            const size_t comma = rest.find(',');
            std::string item = rest.substr(0, comma);
            rest = comma == std::string::npos ? "" : rest.substr(comma + 1);
            const size_t at = item.rfind('@');
            if (at != std::string::npos && at + 1 < item.size() && isdigit((unsigned char)item[at + 1]))
                list.push_back({item.substr(0, at), strtoull(item.c_str() + at + 1, nullptr, 10), false});
            else if (!item.empty()) list.push_back({item, defaultAt, false});
        }
        return list;
    }();
    for (TestReport& r : testReports)
        if (!r.written && gx2::flips_presented() >= r.at)
            if (FILE* f = fopen(r.path.c_str(), "w")) {
                const std::string report = performance_report();
                fwrite(report.data(), 1, report.size(), f); fclose(f);
                r.written = true;
            }
    // save state notices (saved, refused during a cutscene, loaded into another Quest Log) show over the
    // game for a few seconds while the menu is closed (the window title is not visible everywhere)
    std::string toast = open ? std::string() : ss::last_message();
    // the platform's layers over the game (extensions.h): which draw this frame; their notice replaces
    // the save state notice
    const std::vector<ext::FrameLayer>& layers = ext::frame_layers();
    static std::vector<const ext::FrameLayer*> drawn_layers;
    drawn_layers.clear();
    if (!open)
        for (const ext::FrameLayer& layer : layers) {
            std::string line;
            if (layer.wanted(line)) drawn_layers.push_back(&layer);
            if (!line.empty()) toast = std::move(line);
        }
    const bool stereoPointer=stereo::frame.mode!=stereo::Off && g_stereo_pointer_visible.load()
#ifdef WWHD_SDL_HOST
        && window_target::selected.load()==window_target::Window::TV
#endif
        ;
    U.linearized = false;
    // a mod install keeps running (and shows its progress) while the menu is closed
    const bool mods_busy = !setup_run.id.empty() || (U.init && modsui::wants_background()) || modsui::startup_notice_pending() ||
                           mods::packages::toasts_waiting();  // a notice posted while nothing was drawn
    if (!open) gfx::g_pip_preview=false;
    if (!open && !perf && !text && toast.empty() && !guesthud::active() && !file_select_quit::visible() && !mods_busy && !stereoPointer && drawn_layers.empty()) {
        if (U.init) {  // forget events and pressed keys while nothing is shown
            std::lock_guard<std::mutex> lk(g_mu);
            g_events.clear();
        }
        menu_sounds::observe({});  // Settings closed: its closing sound (menu_sounds.h)
        return nullptr;
    }
    if (pw < 16 || ph < 16) return nullptr;
    if (!U.init) {
        init_context();
        if (renderer_init) renderer_init();
    }
    ImGuiIO& io = ImGui::GetIO();
    // UI scale: HiDPI backing scale, and larger on large windows (a TV across the room)
#ifdef __ANDROID__
    static const bool loadedUiSize = [] {
        std::string saved;
        if (hostui::get("uiSize", saved)) g_ui_size = std::clamp(atoi(saved.c_str()), 0, mobile_ui::kPresetCount - 1);
        return true;
    }();
    (void)loadedUiSize;
    // phones get a more compact layout than tablets and handhelds (mobile_ui.h); a UI size the player chose decides
    const mobile_ui::Layout ui = mobile_ui::layout(g_android_dpi, g_density, g_ui_size, float(pw), float(ph));
    mobile_ui::apply_touch_style(ImGui::GetStyle(), ui);
    const float scale = ui.scale;
#else
    const float scale = mobile_ui::desktop_scale(g_density.load(), float(ph));
#endif
    io.DisplaySize = ImVec2(pw / scale, ph / scale);
    io.DisplayFramebufferScale = ImVec2(scale, scale);
    io.MouseDrawCursor=stereoPointer;
    // Refresh a stationary pointer too: resizing/HiDPI can change DisplaySize.
    const ImVec2 pointer=pointer_position(U.mouse_position.x,U.mouse_position.y,io.DisplaySize);
    overlay_trace::mouse_pos(io,pointer.x,pointer.y);
    io.DeltaTime = U.last_time > 0 ? (float)std::clamp(t - U.last_time, 1e-4, 0.25) : 1.0f / 60.0f;
    U.last_time = t;
    std::vector<Event> events;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        events.swap(g_events);
    }
    bool mouse_used = false;
    for (const Event& e : events) {
        if (wwhd_trace::enabled() && open && e.kind == Event::Key)
            wwhd_trace::emit("event kind=%d code=%d down=%d x=%.6f y=%.6f mods=%d", int(e.kind), e.code, e.down, e.x, e.y, e.mods);
        switch (e.kind) {
        case Event::Key:
            io.AddKeyEvent(ImGuiMod_Shift, e.mods & kShift);
            io.AddKeyEvent(ImGuiMod_Ctrl, e.mods & kCtrl);
            io.AddKeyEvent(ImGuiMod_Alt, e.mods & kAlt);
            io.AddKeyEvent(ImGuiMod_Super, e.mods & kSuper);
            if (ImGuiKey k = imgui_key(e.code); k != ImGuiKey_None) io.AddKeyEvent(k, e.down);
            break;
        case Event::MousePos:
            io.AddMouseSourceEvent(e.touch ? ImGuiMouseSource_TouchScreen : ImGuiMouseSource_Mouse);
            mouse_used |= e.x != U.mouse_position.x || e.y != U.mouse_position.y;
            U.mouse_position = ImVec2(e.x, e.y);
            {
                const ImVec2 p=pointer_position(e.x,e.y,io.DisplaySize);
                overlay_trace::mouse_pos(io,p.x,p.y);
            }
            break;
        case Event::MouseButton: io.AddMouseSourceEvent(e.touch ? ImGuiMouseSource_TouchScreen : ImGuiMouseSource_Mouse); mouse_used = true; overlay_trace::mouse_button(io, e.code, e.down); break;
        case Event::Wheel: mouse_used |= e.x != 0 || e.y != 0; overlay_trace::wheel(io, e.x, e.y); break;
        case Event::Text: io.AddInputCharactersUTF8(e.text.c_str()); break;
        case Event::Focus:
            // Clear ImGui keys/buttons in event order; the overlay stays active on the other window.
            release_focus_inputs(io);
            break;
        default: break;
        }
    }
    prepare_menu_input(io, open, mouse_used);
    merge_japanese_font();
    ImGui::NewFrame();
    setup_run_tick();
    modsui::tick(mods_host(), open);
    if (!open && !g_restart_notice.started()) restart_notice_frame(false);
    touch_question_check(open);
    const int layer = open ? 0 : layer_mode();
    g_wants_text = (open || layer) && io.WantTextInput;
    guesthud::set_tv_hud_anchor_extra(aspect::hud_anchor_extra(1280.0f));
    guesthud::frame();
    if (!open && !text) file_select_quit::frame(io.DisplaySize.x, io.DisplaySize.y);
    gfx::g_pip_preview=false;
    g_pip_editing_frame = false;
    if (open) settings_window();
    else modsui::background(mods_host());
    g_pip_editing = g_pip_editing_frame;  // (only while the diagram is drawn and moving)
    g_dialog_open = open && ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    {
        // the game's menu sounds for what happened in Settings this frame (menu_sounds.h)
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        menu_sounds::Frame mf;
        mf.open = open && is_open();  // (closed by B or the close button this frame: its closing sound)
        if (mf.open) {
            mf.tab = U.tab;
            mf.moved = g.NavJustMovedToId != 0 && g.NavCursorVisible;
            mf.activated = g.ActiveId != 0 && g.ActiveIdIsJustActivated;
            mf.edited = g.ActiveIdHasBeenEditedThisFrame;
            mf.popups = g.OpenPopupStack.Size;
            mf.back = navigation_pressed(input_map::menu_input(input_map::kB)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        }
        menu_sounds::observe(mf);
    }
    pip_live_drag();
    if (text) {
        float pad[input_map::kPadCount];
        std::copy(std::begin(U.values), std::end(U.values), pad);
        if (g_no_host) test_pad(pad);  // WWHD_TEST_PAD drives the on-screen keyboard in test runs
        if (text_entry::draw(pad)) {
            // answered: the button that confirmed stays from the game until released (release_gate.h)
            for (auto& k : g_held_keys) k = false;
        }
    }
    bool covered = false;  // a platform layer drew over the whole picture: no notice
    for (const ext::FrameLayer* layer : drawn_layers) covered |= layer->draw(io.DisplaySize.x, io.DisplaySize.y);
    if (perfMode == PerfOverlay::Full) perf_window(open);
    else if (perfMode == PerfOverlay::Minimal) perf_line();
    if (!toast.empty() && !covered) {
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y - 24), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
        ImGui::SetNextWindowBgAlpha(0.7f);
        ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(io.DisplaySize.x * 0.8f, FLT_MAX));
        const ImGuiWindowFlags fl = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                    ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
        if (ImGui::Begin("##savestate_notice", nullptr, fl)) {
            ImGui::PushTextWrapPos(io.DisplaySize.x * 0.75f);
            ImGui::TextUnformatted(toast.c_str());
            ImGui::PopTextWrapPos();
        }
        ImGui::End();
    }
    g_layer_mouse = !open && layer && io.WantCaptureMouse;
    // test aid: WWHD_TEST_LOG_HOVER=1 logs the window under the pointer when it changes, and each click
    static const bool log_hover = getenv("WWHD_TEST_LOG_HOVER") != nullptr;
    if (log_hover) {
        static std::string last;
        const ImGuiWindow* hw = ImGui::GetCurrentContext()->HoveredWindow;
        std::string now = hw ? hw->Name : "(none)";
        const ImGuiID hid = ImGui::GetHoveredID();
        if (now != last || io.MouseClicked[0] || io.MouseClicked[1])
            LOG("[overlay] hover: %s id %08x at %.0f %.0f (layer %d, clicked %d/%d, open %d)", now.c_str(), hid, io.MousePos.x,
                io.MousePos.y, layer, io.MouseClicked[0], io.MouseClicked[1], open);
        if (io.MouseClicked[0]) {  // the windows under the pointer's reach, back to front
            std::string order;
            for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
                if (w->Active && (!(w->Flags & ImGuiWindowFlags_ChildWindow) || w->DockNode))
                    order += std::string(w->Name) + (w->DockNode ? " (docked)" : "") + " | ";
            LOG("[overlay] windows back to front: %s", order.c_str());
        }
        last = std::move(now);
    }
    ImGui::Render();
    overlay_trace::state();
    return ImGui::GetDrawData();
}

void linearize_colors(ImDrawData* d,bool fresh_copy) {
    if (!d || (!fresh_copy && U.linearized)) return;
    if (!fresh_copy) U.linearized = true;
    static uint8_t table[256];
    static bool made = false;
    if (!made) {
        for (int i = 0; i < 256; i++) {
            float c = i / 255.0f;
            c = c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
            table[i] = (uint8_t)std::lround(c * 255.0f);
        }
        made = true;
    }
    for (ImDrawList* l : d->CmdLists)
        for (ImDrawVert& v : l->VtxBuffer) {
            uint32_t c = v.col;
            v.col = (c & 0xFF000000u) | (uint32_t)table[(c >> 16) & 0xFF] << 16 | (uint32_t)table[(c >> 8) & 0xFF] << 8 |
                    table[c & 0xFF];
        }
}

// WWHD_TEST_PAD's controller inputs now (see test_pad), for the hosts' WWHD_TEST_PAD_GAME
void test_pad_values(float* v) { test_pad(v); }

}  // namespace overlay
