#include "../mods/manager.h"
#include "shader_prebuild.h"
// Menu bar: app menu (Quit, which asks first while a game is in progress: quit_prompt.mm), a Window
// menu (Close Window on the TV window quits the same way) and a Graphics menu to switch fixes and
// enhancements while playing. Each option also has a single-key shortcut in the game window.
#import <Cocoa/Cocoa.h>
#include <Carbon/Carbon.h>  // kVK_* key codes
#include "../input.h"
#include "../platform/host.h"
#include <sys/stat.h>
#include <ctime>
#include <string>
#include <tuple>

#include "../interp.h"
#if WWHD_DECOMP
#include "../t60/t60.h"  // (Frame rate: true logic, saved as t60Steps)
#endif
#include "../framegen.h"
#include "../savestate.h"
#include "../screenshot.h"
#include "../input_map.h"
#include "menu_shortcuts.h"
#include "../overlay/hostui.h"
#include "../overlay/overlay.h"
#include "../mods/code_mods.h"
#include "../crashrec.h"
#include "../aspect.h"
#include "renderer.h"
#ifdef WWHD_HAS_VULKAN
#include "vulkan/settings.h"  // Presentation (present mode), kept with the other graphics options
#endif
#include "runtime.h"

// graphics options and capture go to the renderer in use (Metal or Vulkan: renderer.h)
namespace gfx {
bool drc_window_available();
bool drc_window_shown();
void show_drc_window(bool on);
void install_display_menu(NSMenu* bar);
void set_host_setting(const char* key, const std::string& value);  // display.mm
}  // namespace gfx

// internal resolution steps (Graphics menu; R cycles)
static const float kResScales[] = {1.0f, 1.5f, 2.0f, 3.0f, 5.0f, 6.0f};
static float g_res_shown = 0;  // last value set from the UI (res_scale() lags a frame)
static float current_res_scale() { return g_res_shown ? g_res_shown : render::res_scale(); }
static void set_res(float f) { g_res_shown = f; render::set_res_scale(f); }



namespace gx2 { uint64_t flips_presented(); bool uncapped(); }
#include "../mods/mods.h"
#include "../overlay/overlay.h"
namespace ax { void start_sound_trace(const char* path, double seconds); }
namespace gfx { bool menu_hotkey(uint16_t code); NSMenuItem* controls_menu_item(); /* controls_ui.mm */ void install_overlay_input(); }

static NSWindow* g_tv;
static double g_fps = 0;  // frames presented per second, measured over the last half second
static NSString* const kTitle = @"The Legend of Zelda: The Wind Waker HD (recompiled)";

// Graphics options are kept across launches (macOS user defaults, domain "wwhd"); an option's WWHD_*
// environment variable overrides the saved value for that run and is not saved. Scripted test runs
// (WWHD_NO_HOST_INPUT) neither read nor write them.
static const bool g_prefs = getenv("WWHD_NO_HOST_INPUT") == nullptr;
static bool g_prefs_loaded = false;  // nothing is saved before the saved values were applied
static bool env_set(std::initializer_list<const char*> env) {
    for (const char* e : env)
        if (getenv(e)) return true;
    return false;
}
// Saved graphics options: NSUserDefaults, or in portable mode a plist in the folder (portable.txt).
static NSString* portable_prefs_path() {
    return host::portable() ? @((host::portable_user_dir() + "/graphics.plist").c_str()) : nil;
}
static NSMutableDictionary* g_portable_prefs;
// The user defaults of setup's macOS app also for a build the app started from code-builds (a randomized game, another
// code-mod choice: mods/code_mods.cpp sets WWHD_APP_BUNDLE); outside its bundle the standard ones would be others.
static NSUserDefaults* app_defaults() {
    static NSUserDefaults* defaults = [] {
        const char* app = getenv("WWHD_APP_BUNDLE");
        NSString* own = NSBundle.mainBundle.bundleIdentifier;
        NSString* id = app && *app ? [NSBundle bundleWithPath:@(app)].bundleIdentifier : nil;
        NSUserDefaults* d = id && ![id isEqualToString:own] ? [[NSUserDefaults alloc] initWithSuiteName:id] : nil;
        return d ?: NSUserDefaults.standardUserDefaults;
    }();
    return defaults;
}
static id pref(NSString* key) {
    if (NSString* p = portable_prefs_path()) {
        if (!g_portable_prefs)
            g_portable_prefs = [[NSDictionary dictionaryWithContentsOfFile:p] mutableCopy] ?: [NSMutableDictionary new];
        return g_portable_prefs[key];
    }
    return [app_defaults() objectForKey:key];
}
static void set_pref(NSString* key, id value) {
    if (portable_prefs_path()) {
        pref(key);  // loads the file
        g_portable_prefs[key] = value;
    } else {
        [app_defaults() setObject:value forKey:key];
    }
}
#ifdef WWHD_HAS_VULKAN
namespace gfxvk {
void load_device_setting() {
    if (g_prefs) if (id value = pref(@"vkDevice"))
        if ([value isKindOfClass:[NSString class]]) set_device_setting([value UTF8String]);
}
void save_device_setting() {
    if (!g_prefs || env_set({"WWHD_VK_DEVICE"})) return;
    set_pref(@"vkDevice", [NSString stringWithUTF8String:device_setting().c_str()]);
    if (NSString* p = portable_prefs_path()) [g_portable_prefs writeToFile:p atomically:YES];
}
}
#endif
static void load_prefs() {
    g_prefs_loaded = true;
    if (!g_prefs) return;
    auto saved = [&](NSString* key, std::initializer_list<const char*> env) { return !env_set(env) && pref(key) != nil; };
    if (saved(@"resScale", {"WWHD_RES_SCALE"})) set_res([pref(@"resScale") floatValue]);
    if (saved(@"aoMode", {"WWHD_AO_MODE", "WWHD_NO_AO_QUIRK"})) render::set_ao_mode([pref(@"aoMode") intValue]);
    if (saved(@"aoHires", {"WWHD_AO_HIRES"})) render::set_ao_hires([pref(@"aoHires") boolValue]);
    if (saved(@"aniso", {"WWHD_ANISO"})) render::set_aniso([pref(@"aniso") boolValue]);
    if (saved(@"bloomStrength", {"WWHD_BLOOM_STRENGTH"})) render::set_bloom_strength([pref(@"bloomStrength") floatValue]);
    if (saved(@"depthOfField", {"WWHD_DOF"})) render::set_depth_of_field([pref(@"depthOfField") boolValue]);
    if (saved(@"horizonHaze", {"WWHD_HORIZON_HAZE", "WWHD_SKY_HAZE"})) render::set_horizon_haze([pref(@"horizonHaze") floatValue]);
    if (saved(@"cloudShadows", {"WWHD_CLOUD_SHADOWS"})) render::set_cloud_shadows([pref(@"cloudShadows") boolValue]);
    if (saved(@"fullLight", {"WWHD_FULL_LIGHT"})) render::set_full_light([pref(@"fullLight") boolValue]);
    if (saved(@"sharpText", {"WWHD_SHARP_TEXT"})) render::set_sharp_text([pref(@"sharpText") boolValue]);
    if (saved(@"shadowEdges", {"WWHD_SHADOW_EDGES"})) render::set_shadow_edges([pref(@"shadowEdges") boolValue]);
    if (saved(@"shadowRims", {"WWHD_SHADOW_RIMS", "WWHD_SHADOW_EDGES"})) render::set_shadow_rims([pref(@"shadowRims") boolValue]);
    if (saved(@"cloudStyle", {"WWHD_CLOUD_STYLE"})) render::set_cloud_style([pref(@"cloudStyle") intValue]);
    {  // Anti-aliasing (#1033, #1056; gfx/aa_choice.h: without aaOff a saved "Off" loads as Original, its old picture)
        auto flag = [&](NSString* key, std::initializer_list<const char*> env) { return saved(key, env) ? (int)[pref(key) boolValue] : -1; };
        render::set_aa_mode(render::aa::loaded(render::aa_mode(), flag(@"aaOff", {"WWHD_AA_OFF"}), flag(@"fxaa", {"WWHD_FXAA"}),
                                               flag(@"smaa", {"WWHD_SMAA"}), flag(@"taa", {"WWHD_TAA"})));
    }
    if (saved(@"sharpen", {"WWHD_SHARPEN"})) render::set_sharpen([pref(@"sharpen") floatValue]);
    if (saved(@"vibrance", {"WWHD_VIBRANCE"})) render::set_vibrance([pref(@"vibrance") floatValue]);
    // frame rate: fps60 is the mode (0 30 fps, 1 frame interpolation; a saved 2, the retired True 60,
    // loads as 60 fps interpolation; the key predates
    // 120/240 fps), interpFps the interpolation's rate (40, 60, 90, 120, 240); "keep game speed" for 60 and for 90/120/240 fps
    if (saved(@"interpFps", {"WWHD_INTERP_FPS"})) interp::set_fps([pref(@"interpFps") intValue]);
    if (saved(@"fps60", {"WWHD_INTERP", "WWHD_TRUE60", "WWHD_INTERP_FPS"})) interp::set_mode([pref(@"fps60") intValue]);
    if (saved(@"fpsGenerated", {"WWHD_FRAMEGEN"})) framegen::set_chosen([pref(@"fpsGenerated") boolValue]);  // 60 fps (generated)
    if (saved(@"fps60Paced", {"WWHD_INTERP_PACED"})) interp::load_paced_interpolation_at(60, [pref(@"fps60Paced") boolValue]);
    if (saved(@"fpsHighPaced", {"WWHD_INTERP_PACED"})) interp::load_paced_interpolation_at(120, [pref(@"fpsHighPaced") boolValue]);
    if (saved(@"displayVrr", {"WWHD_DISPLAY_VRR"})) interp::set_vrr_chosen([pref(@"displayVrr") boolValue]);  // 90 fps (overlay)
#if WWHD_DECOMP
    // true logic (decomp build): the steps per 30 Hz frame, 1 / 2 / 3 / 4 (WWHD_T60_STEPS wins and is not saved)
    if (saved(@"t60Steps", {"WWHD_T60_STEPS"})) t60::load_saved_n([pref(@"t60Steps") intValue]);
#endif
#ifdef WWHD_HAS_VULKAN
    if (saved(@"vkPresentMode", {"WWHD_VK_PRESENT_MODE"})) gfxvk::set_present_mode([pref(@"vkPresentMode") intValue]);
#endif
}
static void save_prefs() {
    if (!g_prefs || !g_prefs_loaded) return;
    if (!env_set({"WWHD_RES_SCALE"})) set_pref(@"resScale", @(current_res_scale()));
    if (!env_set({"WWHD_AO_MODE", "WWHD_NO_AO_QUIRK"})) set_pref(@"aoMode", @(render::ao_mode()));
    if (!env_set({"WWHD_AO_HIRES"})) set_pref(@"aoHires", @(render::ao_hires()));
    if (!env_set({"WWHD_ANISO"})) set_pref(@"aniso", @(render::aniso()));
    if (!env_set({"WWHD_BLOOM_STRENGTH"})) set_pref(@"bloomStrength", @(render::bloom_strength()));
    if (!env_set({"WWHD_DOF"})) set_pref(@"depthOfField", @(render::depth_of_field()));
    if (!env_set({"WWHD_HORIZON_HAZE", "WWHD_SKY_HAZE"})) set_pref(@"horizonHaze", @(render::horizon_haze()));
    if (!env_set({"WWHD_CLOUD_SHADOWS"})) set_pref(@"cloudShadows", @(render::cloud_shadows()));
    if (!env_set({"WWHD_FULL_LIGHT"})) set_pref(@"fullLight", @(render::full_light()));
    if (!env_set({"WWHD_SHARP_TEXT"})) set_pref(@"sharpText", @(render::sharp_text()));
    if (!env_set({"WWHD_SHADOW_EDGES"})) set_pref(@"shadowEdges", @(render::shadow_edges()));
    if (!env_set({"WWHD_SHADOW_RIMS", "WWHD_SHADOW_EDGES"})) set_pref(@"shadowRims", @(render::shadow_rims()));
    if (!env_set({"WWHD_CLOUD_STYLE"})) set_pref(@"cloudStyle", @(render::cloud_style()));
    const auto aa = render::aa::saved(render::aa_mode());  // (#1033, #1056)
    if (!env_set({"WWHD_AA_OFF"})) set_pref(@"aaOff", @(aa.aaOff));
    if (!env_set({"WWHD_FXAA"})) set_pref(@"fxaa", @(aa.fxaa));
    if (!env_set({"WWHD_SMAA"})) set_pref(@"smaa", @(aa.smaa));
    if (!env_set({"WWHD_TAA"})) set_pref(@"taa", @(aa.taa));
    if (!env_set({"WWHD_SHARPEN"})) set_pref(@"sharpen", @(render::sharpen()));
    if (!env_set({"WWHD_VIBRANCE"})) set_pref(@"vibrance", @(render::vibrance()));
    if (!env_set({"WWHD_INTERP", "WWHD_TRUE60", "WWHD_INTERP_FPS"})) set_pref(@"fps60", @(interp::mode()));
    if (!env_set({"WWHD_INTERP_FPS"})) set_pref(@"interpFps", @(interp::fps()));
    if (!env_set({"WWHD_FRAMEGEN"})) set_pref(@"fpsGenerated", @(framegen::chosen()));
    if (!env_set({"WWHD_INTERP_PACED"})) {
        set_pref(@"fps60Paced", @(interp::paced_interpolation_at(60)));
        set_pref(@"fpsHighPaced", @(interp::paced_interpolation_at(120)));
    }
    if (!env_set({"WWHD_DISPLAY_VRR"})) set_pref(@"displayVrr", @(interp::vrr_chosen()));
#if WWHD_DECOMP
    if (!env_set({"WWHD_T60_STEPS"})) set_pref(@"t60Steps", @(t60::requested_n()));
#endif
#ifdef WWHD_HAS_VULKAN
    if (!env_set({"WWHD_VK_DEVICE"})) set_pref(@"vkDevice", [NSString stringWithUTF8String:gfxvk::device_setting().c_str()]);
    if (!env_set({"WWHD_VK_PRESENT_MODE"})) set_pref(@"vkPresentMode", @(gfxvk::present_mode()));
#endif
    if (NSString* p = portable_prefs_path()) [g_portable_prefs writeToFile:p atomically:YES];
}

// the TV title summarises the active options so a key press is visible without opening the menu;
// it starts with the renderer in use (and notes a fallback or a choice waiting for a restart).
// Every option change ends here, so this also saves them
static void update_title() {
    save_prefs();
    static const char* ao[3] = {"original", "centre fix", "centre + noise fix"};
    NSString* res = current_res_scale() != 1.0f ? [NSString stringWithFormat:@" \u00b7 %gx res", current_res_scale()] : @"";
    if (aspect::mode() != aspect::kOriginal) res = [res stringByAppendingFormat:@" \u00b7 %s", aspect::mode_name(aspect::mode())];
    NSString* rnd = @(render::api_name(render::active()));
    if (render::active() != render::requested())
        rnd = [rnd stringByAppendingFormat:@" (%s unavailable)", render::api_name(render::requested())];
    else if (render::restart_pending())
        rnd = [rnd stringByAppendingFormat:@" (%s after restart)", render::api_name(render::preferred())];
    // the middle dots of the optional parts are NSStrings: %s would read UTF-8 as Mac Roman ("¬∑")
    NSString* t = [NSString stringWithFormat:@"%@ \u2014 %@ \u00b7 %.0f fps%@ \u00b7 AO: %s%s \u00b7 AF: %s%@%@", kTitle, rnd, g_fps, res,
                                             ao[render::ao_mode()], render::ao_hires() ? " + full-size depth" : "",
                                             render::aniso() ? "16x" : "game",
                                             interp::mode() ? [@" \u00b7 " stringByAppendingString:@(interp::mode_name())] : @"", render::fxaa() ? @" \u00b7 FXAA" : @""];
    if (gx2::uncapped()) t = [t stringByAppendingString:@" \u00b7 UNCAPPED (debug)"];
    std::string msg = ss::last_message();  // save state confirmations
    if (!msg.empty()) t = [NSString stringWithFormat:@"%@ \u2014 %@ \u2014 %s", kTitle, rnd, msg.c_str()];
    if (getenv("WWHD_LOG_TITLE") && ![t isEqualToString:g_tv.title]) {  // tests: the window title as it changes
        NSString* noFps = [t stringByReplacingOccurrencesOfString:[NSString stringWithFormat:@"%.0f fps", g_fps] withString:@"N fps"];
        static NSString* last;
        if (![noFps isEqualToString:last]) LOG("[display] title: %s", noFps.UTF8String);
        last = noFps;
    }
    [g_tv setTitle:t];
}

// Graphics > Renderer: saved for the next start; offers to restart right away
static void choose_renderer(render::Api a) {
    if (a == render::preferred()) return;
    render::set_preferred(a);
    update_title();
    if (a == render::active()) return;  // back to the renderer in use: nothing to restart
    if (getenv("WWHD_NO_HOST_INPUT")) return;  // test runs: no dialogs
    NSAlert* alert = [NSAlert new];
    alert.messageText = [NSString stringWithFormat:@"The game will use %s after a restart.", render::api_name(a)];
    alert.informativeText = @"Restart now? Progress since your last save (in-game save or save state) is lost.";
    [alert addButtonWithTitle:@"Restart Now"];
    [alert addButtonWithTitle:@"Later"];
    [alert beginSheetModalForWindow:g_tv completionHandler:^(NSModalResponse r) {
        if (r != NSAlertFirstButtonReturn) return;
        if (!render::restart()) {
            NSAlert* e = [NSAlert new];
            e.messageText = @"The game could not restart itself.";
            e.informativeText = @"Quit and start it again to switch the renderer.";
            [e beginSheetModalForWindow:g_tv completionHandler:nil];
        }
    }];
}

@interface WWShortcutMenu : NSObject <NSMenuDelegate>
@end
@implementation WWShortcutMenu
- (void)activate:(NSMenuItem*)item { overlay::activate_shortcut((int)item.tag); }
- (void)menuNeedsUpdate:(NSMenu*)menu {
    menu_shortcuts::fill_shortcut_menu(menu, input_map::current(), self, @selector(activate:));
}
@end
static WWShortcutMenu* g_shortcut_menu;

// Save States menu: items are rebuilt each time it opens (slot time and area)
@interface WWStateMenu : NSObject <NSMenuDelegate>
@end
@implementation WWStateMenu
- (void)save:(NSMenuItem*)item { ss::request_save((int)item.tag); }
- (void)load:(NSMenuItem*)item { ss::request_load((int)item.tag); }
- (void)toggleCrashRecovery:(NSMenuItem*)item { crashrec::set_enabled(!crashrec::enabled()); }
- (void)toggleFullStates:(NSMenuItem*)item { ss::set_full_states(!ss::full_states()); }
- (void)loadAuto:(NSMenuItem*)item { crashrec::request_load((int)item.tag); }
- (void)menuNeedsUpdate:(NSMenu*)m {
    [m removeAllItems];
    ss::SlotInfo info[ss::kSlots + 1];
    for (int i = 1; i <= ss::kSlots; i++) info[i] = ss::slot_info(i);
    auto label = [&](int i) -> NSString* {
        const ss::SlotInfo& s = info[i];
        if (!s.used) return @"empty";
        NSString* d = [NSString stringWithFormat:@"%s%s%s%s", s.when.c_str(), s.area.empty() ? "" : " · ", s.area.c_str(),
                                                    s.portable ? "" : " · full"];
        if (!s.controller.empty()) d = [d stringByAppendingFormat:@" · %s", s.controller.c_str()];
        return s.compatible ? d : [d stringByAppendingString:@" (incompatible)"];
    };
    for (int i = 1; i <= ss::kSlots; i++) {
        NSMenuItem* it = [m addItemWithTitle:[NSString stringWithFormat:@"Save to slot %d  (%@)", i, label(i)] action:@selector(save:) keyEquivalent:@""];
        it.target = self;
        it.tag = i;
        it.toolTip = [NSString stringWithFormat:@"Shortcut in game: %s", input_map::shortcut_key_label(input_map::current().shortcuts[input_map::kSave1 + i - 1].keys[0]).c_str()];
    }
    [m addItem:[NSMenuItem separatorItem]];
    for (int i = 1; i <= ss::kSlots; i++) {
        NSMenuItem* it = [m addItemWithTitle:[NSString stringWithFormat:@"Load slot %d  (%@)", i, label(i)] action:@selector(load:) keyEquivalent:@""];
        it.target = self;
        it.tag = i;
        it.enabled = info[i].used && info[i].compatible;
        it.toolTip = [NSString stringWithFormat:@"Shortcut in game: %s", input_map::shortcut_key_label(input_map::current().shortcuts[input_map::kLoad1 + i - 1].keys[0]).c_str()];
    }
    // full save states (savestate.h): off by default, for debugging
    [m addItem:[NSMenuItem separatorItem]];
    NSMenuItem* fs = [m addItemWithTitle:@"Full Save States (large, contain game data, don't share)" action:@selector(toggleFullStates:)
                           keyEquivalent:@""];
    fs.target = self;
    fs.state = ss::full_states() ? NSControlStateValueOn : NSControlStateValueOff;
    fs.enabled = !ss::full_states_forced();
    fs.toolTip = @"For debugging: Save makes a snapshot of the whole running game (about 300 MB). Off: Save makes a small "
                 @"portable state (progress and position, no game data) that can be attached to bug reports.";
    // crash recovery (crashrec.cpp): automatic states every few minutes + recorded input
    [m addItem:[NSMenuItem separatorItem]];
    NSMenuItem* cr = [m addItemWithTitle:[NSString stringWithFormat:@"Crash Recovery (automatic state every %d min)",
                                                                    (crashrec::interval_seconds() + 30) / 60]
                                  action:@selector(toggleCrashRecovery:) keyEquivalent:@""];
    cr.target = self;
    cr.state = crashrec::enabled() ? NSControlStateValueOn : NSControlStateValueOff;
    cr.toolTip = @"Saves the game into automatic states in the background and records the controller input since the "
                 @"latest one. After a crash, the crash log in captures/ says how to load it and replay the input. "
                 @"Saving freezes the game for a moment.";
    for (int i = 1; i <= crashrec::kAutoSlots; i++) {
        crashrec::AutoInfo a = crashrec::auto_info(i);
        NSString* d = a.used ? [NSString stringWithFormat:@"%s%s%s", a.when.c_str(), a.area.empty() ? "" : " · ", a.area.c_str()] : @"empty";
        NSMenuItem* it = [m addItemWithTitle:[NSString stringWithFormat:@"Load automatic state %d  (%@)", i, d] action:@selector(loadAuto:) keyEquivalent:@""];
        it.target = self;
        it.tag = i;
        it.enabled = a.used;
    }
}
@end
static WWStateMenu* g_state_menu;

@interface WWGraphicsMenu : NSObject <NSMenuItemValidation>
@end

@implementation WWGraphicsMenu
- (void)rebuildShaders:(NSMenuItem*)item {
    NSAlert* alert = [NSAlert new];
    alert.messageText = shaderprebuild::request_rebuild() ? @"Shader cache rebuild requested" : @"Could not save the rebuild request";
    alert.informativeText = [NSString stringWithUTF8String:shaderprebuild::setup_hint()];
    [alert runModal];
}
- (void)setBloom:(NSMenuItem*)item { render::set_bloom_strength(item.tag / 100.0f); update_title(); }
- (void)setHaze:(NSMenuItem*)item { render::set_horizon_haze(item.tag / 100.0f); update_title(); }
- (void)setSharpen:(NSMenuItem*)item { render::set_sharpen(item.tag / 100.0f); update_title(); }
- (void)setVibrance:(NSMenuItem*)item { render::set_vibrance(item.tag / 100.0f); update_title(); }
- (void)setCloudStyle:(NSMenuItem*)item { render::set_cloud_style((int)item.tag); update_title(); }
- (void)toggleDepthOfField:(NSMenuItem*)item { render::set_depth_of_field(!render::depth_of_field()); update_title(); }
- (void)toggleCloudShadows:(NSMenuItem*)item { render::set_cloud_shadows(!render::cloud_shadows()); update_title(); }
- (void)toggleFullLight:(NSMenuItem*)item { render::set_full_light(!render::full_light()); update_title(); }
- (void)toggleSharpText:(NSMenuItem*)item { render::set_sharp_text(!render::sharp_text()); update_title(); }
- (void)setAO:(NSMenuItem*)item { render::set_ao_mode((int)item.tag); update_title(); }
- (void)toggleAniso:(NSMenuItem*)item { render::set_aniso(!render::aniso()); update_title(); }
- (void)capture:(NSMenuItem*)item { render::request_capture(); }
- (void)screenshot:(NSMenuItem*)item { screenshot::request(); }
- (void)openScreenshots:(NSMenuItem*)item { hostui::open_folder(screenshot::dir()); }
- (void)toggleScreenshotGamePad:(NSMenuItem*)item { screenshot::set_gamepad_too(!screenshot::gamepad_too()); }
- (void)openSettings:(NSMenuItem*)item { overlay::set_open(!overlay::is_open()); }  // Cmd+, toggles
- (void)setRenderer:(NSMenuItem*)item { choose_renderer((render::Api)item.tag); }
- (void)recordSound:(NSMenuItem*)item { gfx::menu_hotkey(kVK_ANSI_9); }
- (void)setController:(NSMenuItem*)item {
    input::set_pro_controller(item.tag == 1);
    gfx::show_drc_window(item.tag == 0);  // the GamePad window follows the controller choice
    gfx::set_host_setting("proController", item.tag == 1 ? "1" : "0");  // as the settings overlay saves it
}
- (void)setFaceLayout:(NSMenuItem*)item {
    // issue #78: which host face buttons drive the Wii U's A/B/X/Y (the same as the Controls window)
    input_map::Mapping m = input_map::current();
    if (item.tag == 4) input_map::restore_pad_preset(m);
    else if (item.tag == 3) {
        bool legacy = false;std::string guid,name;input_map::active_controller(guid,name);
        for (const auto& pad : input::controllers())
            if (pad.guid == guid && pad.name == name) legacy = input_map::legacy_gamecube_faces(pad);
        input_map::apply_gamecube(m,legacy);
    }
    else if (item.tag == 2) input_map::set_face_auto(m, true);
    else input_map::apply_face_layout(m, item.tag == 1 ? input_map::FaceLayout::kLabels : input_map::FaceLayout::kPosition);
    input_map::set_current(m);
}
- (void)toggleInterpFps:(NSMenuItem*)item { interp::toggle_fps((int)item.tag); update_title(); }
#if WWHD_DECOMP
// true logic (decomp build): N 2 / 3 / 4 steps per 30 Hz frame on, or back to 30 fps if it is on at that N already
- (void)toggleTrueLogic:(NSMenuItem*)item {
    if (t60::requested_n() == (int)item.tag) {
        interp::set_true_logic(1);
        interp::set_mode(0);
    } else {
        interp::set_true_logic((int)item.tag);
    }
    update_title();
}
#endif
- (void)toggleDrcWindow:(NSMenuItem*)item { gfx::show_drc_window(!gfx::drc_window_shown()); }
// Anti-aliasing (#1033, #1056): the menu's items choose one (tag: render::AaMode); choosing the checked one again goes
// back to Original (the game's own FXAA, the default)
- (void)toggleFxaa:(NSMenuItem*)item {
    render::set_aa_mode(render::aa_mode() == item.tag ? render::kAaOriginal : (int)item.tag);
    update_title();
}
- (void)toggleHires:(NSMenuItem*)item { render::set_ao_hires(!render::ao_hires()); update_title(); }
- (void)setRes:(NSMenuItem*)item { set_res(kResScales[item.tag]); update_title(); }
- (void)setAspect:(NSMenuItem*)item {
    aspect::set_mode((int)item.tag);
    gfx::set_host_setting("aspectMode", std::to_string((int)item.tag));  // as the settings overlay saves it
    update_title();
}
- (BOOL)validateMenuItem:(NSMenuItem*)item {
    if (item.action == @selector(setRes:))
        item.state = fabsf(kResScales[item.tag] - current_res_scale()) < 0.01f ? NSControlStateValueOn : NSControlStateValueOff;
    if (item.action == @selector(setAspect:)) item.state = item.tag == aspect::mode() ? NSControlStateValueOn : NSControlStateValueOff;
    if (item.action == @selector(setAO:)) {
        item.state = item.tag == render::ao_mode() ? NSControlStateValueOn : NSControlStateValueOff;
        return render::feature_available(render::kFeatureAO);
    }
    if (item.action == @selector(setRenderer:)) {
        render::Api a = (render::Api)item.tag;
        item.state = a == render::preferred() ? NSControlStateValueOn : NSControlStateValueOff;
        NSString* name = a == render::Api::Vulkan ? @"    Vulkan (MoltenVK)" : @"    Metal";
        item.title = a == render::active() ? [name stringByAppendingString:@"  \u2014 in use"] : name;
        if (!render::compiled(a)) return NO;
        return YES;
    }
    if (item.action == @selector(setController:))
        item.state = (item.tag == 1) == input::pro_controller() ? NSControlStateValueOn : NSControlStateValueOff;
    if (item.action == @selector(setFaceLayout:)) {
        const auto m = input_map::current();
        input_map::FaceLayout fl = input_map::face_layout(m);
        bool on = item.tag == 3 ? m.preset.gamecube : item.tag == 2 ? m.face_auto :
            item.tag < 2 && !m.face_auto && !m.preset.gamecube &&
            fl == (item.tag == 1 ? input_map::FaceLayout::kLabels : input_map::FaceLayout::kPosition);
        if (item.tag == 4) return m.preset.saved;
        item.state = on ? NSControlStateValueOn : NSControlStateValueOff;
    }
#if WWHD_DECOMP
    if (item.action == @selector(toggleInterpFps:))
        item.state = interp::mode() == 1 && interp::fps() == item.tag && t60::requested_n() <= 1 ? NSControlStateValueOn : NSControlStateValueOff;
    if (item.action == @selector(toggleTrueLogic:))
        item.state = t60::requested_n() == item.tag ? NSControlStateValueOn : NSControlStateValueOff;
#else
    if (item.action == @selector(toggleInterpFps:))
        item.state = interp::mode() == 1 && interp::fps() == item.tag ? NSControlStateValueOn : NSControlStateValueOff;
#endif
    if (item.action == @selector(toggleDrcWindow:)) {
        item.state = gfx::drc_window_shown() ? NSControlStateValueOn : NSControlStateValueOff;
        return gfx::drc_window_available();
    }
    if (item.action == @selector(setBloom:))
        item.state = fabsf(render::bloom_strength() * 100.0f - item.tag) < 0.5f ? NSControlStateValueOn : NSControlStateValueOff;
    if (item.action == @selector(setCloudStyle:))
        item.state = render::cloud_style() == item.tag ? NSControlStateValueOn : NSControlStateValueOff;
    if (item.action == @selector(toggleDepthOfField:))
        item.state = render::depth_of_field() ? NSControlStateValueOn : NSControlStateValueOff;
    if (item.action == @selector(toggleCloudShadows:))
        item.state = render::cloud_shadows() ? NSControlStateValueOn : NSControlStateValueOff;
    if (item.action == @selector(toggleFullLight:))
        item.state = render::full_light() ? NSControlStateValueOn : NSControlStateValueOff;
    if (item.action == @selector(toggleSharpText:))
        item.state = render::sharp_text() ? NSControlStateValueOn : NSControlStateValueOff;
    if (item.action == @selector(setSharpen:))
        item.state = fabsf(render::sharpen() * 100.0f - item.tag) < 0.5f ? NSControlStateValueOn : NSControlStateValueOff;
    if (item.action == @selector(setVibrance:))
        item.state = fabsf(render::vibrance() * 100.0f - item.tag) < 0.5f ? NSControlStateValueOn : NSControlStateValueOff;
    if (item.action == @selector(setHaze:))
        item.state = fabsf(render::horizon_haze() * 100.0f - item.tag) < 0.5f ? NSControlStateValueOn : NSControlStateValueOff;
    if (item.action == @selector(toggleFxaa:)) {
        item.state = render::aa_mode() == item.tag ? NSControlStateValueOn : NSControlStateValueOff;
        if (item.tag == render::kAaOriginal || item.tag == render::kAaOff) return YES;
        return render::feature_available(item.tag == render::kAaTemporal ? render::kFeatureTAA
                                         : item.tag == render::kAaSmaa  ? render::kFeatureSMAA
                                                                         : render::kFeatureFXAA);
    }
    if (item.action == @selector(toggleHires:)) {
        item.state = render::ao_hires() ? NSControlStateValueOn : NSControlStateValueOff;
        return render::feature_available(render::kFeatureAOHires);
    }
    if (item.action == @selector(toggleAniso:)) {
        item.state = render::aniso() ? NSControlStateValueOn : NSControlStateValueOff;
        return render::feature_available(render::kFeatureAniso);
    }
    if (item.action == @selector(capture:)) return render::feature_available(render::kFeatureCapture);
    if (item.action == @selector(screenshot:)) {
        item.title = @"Take Screenshot";

    }
    if (item.action == @selector(toggleScreenshotGamePad:))
        item.state = screenshot::gamepad_too() ? NSControlStateValueOn : NSControlStateValueOff;
    return YES;
}
@end

static WWGraphicsMenu* g_target;

// Menu items backed by two blocks: `get` gives the check mark, `set` is called with !get() on a click.
// Used by the Gameplay menu: one line per option (see install_menu).
@interface WWBlockItem : NSObject <NSMenuItemValidation>
@property(copy) BOOL (^get)(void);
@property(copy) void (^set)(BOOL);
@end
@implementation WWBlockItem
- (void)act:(NSMenuItem*)item { self.set(!self.get()); update_title(); }
- (BOOL)validateMenuItem:(NSMenuItem*)item {
    item.state = self.get() ? NSControlStateValueOn : NSControlStateValueOff;
    return YES;
}
@end
static NSMutableArray<WWBlockItem*>* g_block_items;  // menu items hold their targets weakly

// add a checkable item: toggle(menu, @"Title", ^{ return state(); }, ^(BOOL on) { set_state(on); })
static NSMenuItem* toggle(NSMenu* m, NSString* title, BOOL (^get)(void), void (^set)(BOOL), NSString* tip = @"") {
    WWBlockItem* t = [WWBlockItem new];
    t.get = get;
    t.set = set;
    if (!g_block_items) g_block_items = [NSMutableArray new];
    [g_block_items addObject:t];
    NSMenuItem* it = [m addItemWithTitle:title action:@selector(act:) keyEquivalent:@""];
    it.target = t;
    if (tip.length) it.toolTip = tip;
    return it;
}

static NSMenuItem* add(NSMenu* m, NSString* title, SEL action, NSString* key, NSInteger tag = 0) {
    NSMenuItem* it = [m addItemWithTitle:title action:action keyEquivalent:@""];
    it.target = g_target;
    it.tag = tag;
    // shown for reference; the game window's key monitor handles the actual key (no Cmd needed)
    if (key.length) it.toolTip = [NSString stringWithFormat:@"Shortcut in game: %@", key];
    return it;
}

namespace mods { bool climb_enabled(); void set_climb_enabled(bool on); }  // mods/climb.cpp

namespace gfx {

void install_menu(NSWindow* tv) {
    g_tv = tv;
    g_target = [WWGraphicsMenu new];
    NSMenu* bar = [NSMenu new];

    NSMenuItem* appItem = [bar addItemWithTitle:@"" action:nil keyEquivalent:@""];
    NSMenu* app = [NSMenu new];
    // the settings overlay (overlay/overlay.h), at the place and with the fixed Cmd+, macOS apps use;
    // Esc and F1 work in the game window (Fn+F1 unless the top row sends standard function keys)
    menu_shortcuts::add_settings_item(app, g_target, @selector(openSettings:));
    [app addItem:[NSMenuItem separatorItem]];
    [app addItemWithTitle:@"Quit Wind Waker HD" action:@selector(terminate:) keyEquivalent:@"q"];
    appItem.submenu = app;

    NSMenuItem* gfxItem = [bar addItemWithTitle:@"Graphics" action:nil keyEquivalent:@""];
    NSMenu* g = [[NSMenu alloc] initWithTitle:@"Graphics"];
    add(g, @"Rebuild shader cache", @selector(rebuildShaders:), @"", 0);
    if (render::can_choose()) {
        // both renderers are built in: the choice is saved and used from the next start
        [g addItemWithTitle:@"Renderer (takes effect after a restart)" action:nil keyEquivalent:@""].enabled = NO;
        NSString* why = render::fallback_reason().empty() ? @"" : [NSString stringWithFormat:@"\nThis start: %s", render::fallback_reason().c_str()];
        add(g, @"    Metal", @selector(setRenderer:), @"", (NSInteger)render::Api::Metal).toolTip =
            @"Apple's Metal: the original renderer, all features";
        add(g, @"    Vulkan (MoltenVK)", @selector(setRenderer:), @"", (NSInteger)render::Api::Vulkan).toolTip =
            [@"Vulkan through MoltenVK (included in the release; source builds: brew install vulkan-loader molten-vk glslang). Falls back to Metal if it cannot start." stringByAppendingString:why];
        [g addItem:[NSMenuItem separatorItem]];
    }
    [g addItemWithTitle:@"Internal resolution" action:nil keyEquivalent:@""].enabled = NO;
    add(g, @"    1x (1280x720, as on Wii U)", @selector(setRes:), @"R", 0);
    add(g, @"    1.5x (1920x1080)", @selector(setRes:), @"R", 1);
    add(g, @"    2x (2560x1440)", @selector(setRes:), @"R", 2);
    add(g, @"    3x (3840x2160)", @selector(setRes:), @"R", 3);
    add(g, @"    5x (6400x3600)", @selector(setRes:), @"", 4);
    add(g, @"    6x (7680x4320)", @selector(setRes:), @"", 5);
    [g addItem:[NSMenuItem separatorItem]];
    [g addItemWithTitle:@"Aspect ratio" action:nil keyEquivalent:@""].enabled = NO;
    add(g, @"    16:9 (original)", @selector(setAspect:), @"", aspect::kOriginal);
    add(g, @"    Match window", @selector(setAspect:), @"", aspect::kWindow).toolTip =
        @"The picture takes the shape of the TV window (or the screen in full screen): wider shows more to the sides";
    add(g, @"    4:3", @selector(setAspect:), @"", aspect::k4x3);
    add(g, @"    16:10", @selector(setAspect:), @"", aspect::k16x10);
    add(g, @"    21:9", @selector(setAspect:), @"", aspect::k21x9);
    add(g, @"    32:9", @selector(setAspect:), @"", aspect::k32x9);
    [g addItem:[NSMenuItem separatorItem]];
    [g addItemWithTitle:@"Ambient occlusion" action:nil keyEquivalent:@""].enabled = NO;
    add(g, @"    Original (as on Wii U)", @selector(setAO:), @"O", 0);
    add(g, @"    Centre fix", @selector(setAO:), @"O", 1);
    add(g, @"    Centre + noise fix", @selector(setAO:), @"O", 2);
    add(g, @"Full-size occlusion depth", @selector(toggleHires:), @"M");
    add(g, @"Full-size torchlight", @selector(toggleFullLight:), @"").toolTip =
        @"Torches and other point lights at the screen's resolution: no blocky, flickering outlines around lit objects";
    [g addItem:[NSMenuItem separatorItem]];
    // HUD fades (mods/hud_fade.h; #453), as Settings > Display > Screen (HUD)
    NSMenuItem* hudItem = [g addItemWithTitle:@"Screen (HUD)" action:nil keyEquivalent:@""];
    NSMenu* hudMenu = [[NSMenu alloc] initWithTitle:@"Screen (HUD)"];
    hudItem.submenu = hudMenu;
    toggle(hudMenu, @"Minimal HUD", ^BOOL { return mods::hud_minimal_on(); }, ^(BOOL on) { mods::set_hud_minimal_on(on); },
           @"All the fades below at once: a clean picture, and less burn-in on OLED screens. The Show HUD shortcut "
           @"(Settings > Shortcuts) brings everything back for a few seconds");
    [hudMenu addItem:[NSMenuItem separatorItem]];
    toggle(hudMenu, @"Hearts only in combat", ^BOOL { return mods::hud_fade_on(0); }, ^(BOOL on) { mods::set_hud_fade_on(0, on); },
           @"Shown with the sword out, while locked on, after a hit or a heal, and at low life");
    toggle(hudMenu, @"Rupees only when they change", ^BOOL { return mods::hud_fade_on(1); }, ^(BOOL on) { mods::set_hud_fade_on(1, on); },
           @"Shown for a few seconds after the count changed, and in shops");
    toggle(hudMenu, @"Magic only while used", ^BOOL { return mods::hud_fade_on(2); }, ^(BOOL on) { mods::set_hud_fade_on(2, on); },
           @"Shown for a moment whenever magic is used or refilled");
    toggle(hudMenu, @"Buttons only when needed", ^BOOL { return mods::hud_fade_on(3); }, ^(BOOL on) { mods::set_hud_fade_on(3, on); },
           @"The button icons show while locked on or with an item out, and for a few seconds when a button offers a "
           @"new action (Open, Speak, Climb...) or an item was set on X, Y or R");
    [g addItem:[NSMenuItem separatorItem]];
    NSMenuItem* bloomItem = [g addItemWithTitle:@"Bloom strength" action:nil keyEquivalent:@""];
    NSMenu* bloomMenu = [[NSMenu alloc] initWithTitle:@"Bloom strength"];
    bloomItem.submenu = bloomMenu;
    add(bloomMenu, @"Off", @selector(setBloom:), @"", 0);
    add(bloomMenu, @"50%", @selector(setBloom:), @"", 50);
    add(bloomMenu, @"100% (default)", @selector(setBloom:), @"", 100);
    add(bloomMenu, @"150%", @selector(setBloom:), @"", 150);
    add(bloomMenu, @"200%", @selector(setBloom:), @"", 200);
    add(g, @"Depth of field", @selector(toggleDepthOfField:), @"").toolTip =
        @"The game's blur of distant objects; off shows far islands and scenery sharply";
    NSMenuItem* hazeItem = [g addItemWithTitle:@"Horizon haze" action:nil keyEquivalent:@""];
    hazeItem.toolTip = @"The pale band low in the sky. Less haze gives a clearer, deeper blue sky.";
    NSMenu* hazeMenu = [[NSMenu alloc] initWithTitle:@"Horizon haze"];
    hazeItem.submenu = hazeMenu;
    add(hazeMenu, @"Off (clear sky)", @selector(setHaze:), @"", 0);
    add(hazeMenu, @"30%", @selector(setHaze:), @"", 30);
    add(hazeMenu, @"60%", @selector(setHaze:), @"", 60);
    add(hazeMenu, @"100% (default)", @selector(setHaze:), @"", 100);
    NSMenuItem* cloudItem = [g addItemWithTitle:@"Cloud style" action:nil keyEquivalent:@""];
    NSMenu* cloudMenu = [[NSMenu alloc] initWithTitle:@"Cloud style"];
    cloudItem.submenu = cloudMenu;
    add(cloudMenu, @"Original (default)", @selector(setCloudStyle:), @"", 0);
    add(cloudMenu, @"Toon clouds (Lite)", @selector(setCloudStyle:), @"", 1);
    add(cloudMenu, @"Toon clouds (High)", @selector(setCloudStyle:), @"", 2);
    add(g, @"Cloud shadows", @selector(toggleCloudShadows:), @"").toolTip =
        @"Soft shadows of the drifting sky clouds on the sea, islands and characters";
    add(g, @"16x anisotropic filtering (N)", @selector(toggleAniso:), @"N");
    add(g, @"Anti-aliasing: Original (the game's own)", @selector(toggleFxaa:), @"").tag = render::kAaOriginal;
    add(g, @"Anti-aliasing: Off", @selector(toggleFxaa:), @"").tag = render::kAaOff;
    add(g, @"Anti-aliasing: FXAA", @selector(toggleFxaa:), @"8").tag = render::kAaFxaa;
    add(g, @"Anti-aliasing: SMAA", @selector(toggleFxaa:), @"").tag = render::kAaSmaa;
    add(g, @"Anti-aliasing: Temporal (experimental)", @selector(toggleFxaa:), @"").tag = render::kAaTemporal;
    NSMenuItem* sharpenItem = [g addItemWithTitle:@"Sharpening (CAS)" action:nil keyEquivalent:@""];
    sharpenItem.toolTip = @"Contrast-adaptive sharpening of the 3D picture; the HUD and text are not touched. "
                          @"Any value: Settings > Graphics";
    NSMenu* sharpenMenu = [[NSMenu alloc] initWithTitle:@"Sharpening (CAS)"];
    sharpenItem.submenu = sharpenMenu;
    add(sharpenMenu, @"Off (default)", @selector(setSharpen:), @"", 0);
    add(sharpenMenu, @"25%", @selector(setSharpen:), @"", 25);
    add(sharpenMenu, @"50%", @selector(setSharpen:), @"", 50);
    add(sharpenMenu, @"75%", @selector(setSharpen:), @"", 75);
    add(sharpenMenu, @"100%", @selector(setSharpen:), @"", 100);
    NSMenuItem* vibranceItem = [g addItemWithTitle:@"Colour saturation" action:nil keyEquivalent:@""];
    vibranceItem.toolTip = @"Stronger or paler colours; the HUD and text are not touched. Any value: Settings > Graphics";
    NSMenu* vibranceMenu = [[NSMenu alloc] initWithTitle:@"Colour saturation"];
    vibranceItem.submenu = vibranceMenu;
    add(vibranceMenu, @"Muted (70%)", @selector(setVibrance:), @"", 70);
    add(vibranceMenu, @"Original (100%, default)", @selector(setVibrance:), @"", 100);
    add(vibranceMenu, @"Vivid (130%)", @selector(setVibrance:), @"", 130);
    add(vibranceMenu, @"Extra vivid (160%)", @selector(setVibrance:), @"", 160);
    add(g, @"Sharper text", @selector(toggleSharpText:), @"").toolTip =
        @"The game's text and button words keep crisp edges above 1x resolution instead of being scaled up soft";
    add(g, @"40 fps: frame interpolation (for 40, 80 and 120 Hz screens)", @selector(toggleInterpFps:), @"", 40);
    add(g, @"60 fps: frame interpolation (6)", @selector(toggleInterpFps:), @"6", 60);
    add(g, @"90 fps: frame interpolation (90 or 180 Hz and variable-refresh screens)", @selector(toggleInterpFps:), @"", 90);
    add(g, @"120 fps: frame interpolation", @selector(toggleInterpFps:), @"", 120);
    add(g, @"240 fps: frame interpolation", @selector(toggleInterpFps:), @"", 240);
#if WWHD_DECOMP
    add(g, @"60 fps: true logic (the game runs 60 steps a second)", @selector(toggleTrueLogic:), @"", 2);
    add(g, @"90 fps: true logic (90 or 180 Hz, or variable refresh)", @selector(toggleTrueLogic:), @"", 3);
    add(g, @"120 fps: true logic (experimental)", @selector(toggleTrueLogic:), @"", 4);
#endif
    [g addItem:[NSMenuItem separatorItem]];
    add(g, @"Take Screenshot", @selector(screenshot:), @"").toolTip =
        @"Saves the TV picture as a PNG (internal resolution, without the settings overlay) in the screenshots folder. "
        @"The key can be changed in Settings > Shortcuts.";
    add(g, @"    Also Save the GamePad Screen", @selector(toggleScreenshotGamePad:), @"").toolTip =
        @"A second file, ..._GamePad.png, while the GamePad picture is shown (its window or the overlay)";
    add(g, @"    Open Screenshots Folder", @selector(openScreenshots:), @"");
    add(g, @"Capture frame for debugging (P)", @selector(capture:), @"P").toolTip =
        render::active() == render::Api::Vulkan ? @"Shortcut in game: P. Vulkan: the TV, GamePad and window pictures (the draw log is Metal only)"
                                                 : @"Shortcut in game: P";
    add(g, @"Record 3 s of sound activity (9)", @selector(recordSound:), @"9");
    gfxItem.submenu = g;

    NSMenuItem* inItem = [bar addItemWithTitle:@"Input" action:nil keyEquivalent:@""];
    NSMenu* in = [[NSMenu alloc] initWithTitle:@"Input"];
    [in addItemWithTitle:@"Keyboard and controllers act as" action:nil keyEquivalent:@""].enabled = NO;
    add(in, @"    Wii U GamePad", @selector(setController:), @"", 0);
    add(in, @"    Wii U Pro Controller", @selector(setController:), @"", 1);
    [in addItemWithTitle:@"Face buttons drive the Wii U's A/B/X/Y" action:nil keyEquivalent:@""].enabled = NO;
    add(in, @"    By position (Nintendo)", @selector(setFaceLayout:), @"", 0).toolTip =
        @"The bottom face button is B and the right one is A (Nintendo layout)";
    add(in, @"    By label (Xbox)", @selector(setFaceLayout:), @"", 1).toolTip =
        @"The button named A is A: on an Xbox pad A accepts/acts and B goes back (issue #78). "
        @"Rewrites the A/B/X/Y controller bindings only";
    add(in, @"    Automatic", @selector(setFaceLayout:), @"", 2).toolTip =
        @"Follows the labels printed on the pad that was plugged in first: by label on an Xbox pad, "
        @"by position on a Nintendo one";
    add(in, @"    GameCube", @selector(setFaceLayout:), @"", 3).toolTip = @"GameCube controls; keeps previous bindings for Restore.";
    add(in, @"    Restore previous controller bindings", @selector(setFaceLayout:), @"", 4);
    [in addItem:[NSMenuItem separatorItem]];
    add(in, @"Show GamePad screen (\u2318G)", @selector(toggleDrcWindow:), @"");
    [in addItem:gfx::controls_menu_item()];
    inItem.submenu = in;
    install_display_menu(bar);  // Display: full screen, scaling, GamePad screen mode (display.mm)

    // Gameplay: optional mods, all off by default (runtime/src/mods/). One line per option.
    NSMenuItem* gpItem = [bar addItemWithTitle:@"Gameplay" action:nil keyEquivalent:@""];
    NSMenu* gp = [[NSMenu alloc] initWithTitle:@"Gameplay"];
    toggle(gp, @"Enable code mods (PowerPC mods)", ^BOOL { return mods::code::enabled(); }, ^(BOOL on) {
        mods::code::request(on);overlay::set_open(true);
    }, @"Rebuild game code with mod support; confirmation is in Settings > Mods");
    [gp addItemWithTitle:@"Camera" action:nil keyEquivalent:@""].enabled = NO;
    toggle(gp, @"    Direct right-stick camera (no easing)", ^BOOL { return mods::direct_camera(); }, ^(BOOL on) { mods::set_direct_camera(on); },
           @"The right stick turns the camera at a constant rate as soon as it is pushed");
    for (float sp : {0.5f, 1.0f, 1.5f, 2.0f})
        toggle(gp, [NSString stringWithFormat:@"        Speed %gx", sp], ^BOOL { return mods::camera_speed() == sp; }, ^(BOOL) { mods::set_camera_speed(sp); });
    toggle(gp, @"    Mouse camera (click the picture to capture, Esc releases)", ^BOOL { return mods::mouse_camera(); },
           ^(BOOL on) { mods::set_mouse_camera(on); }, @"Mouse turns the camera; middle click or Esc releases the pointer; left click fires an aimed item");
    for (float se : {0.08f, 0.15f, 0.3f})
        toggle(gp, [NSString stringWithFormat:@"        Sensitivity %s", se < 0.1f ? "low" : se < 0.2f ? "medium" : "high"],
               ^BOOL { return mods::mouse_sensitivity() == se; }, ^(BOOL) { mods::set_mouse_sensitivity(se); });
    // Mouse wheel (issue #696, mods/mouse_wheel.h): one of three, saved
    [gp addItemWithTitle:@"    Mouse wheel" action:nil keyEquivalent:@""].enabled = NO;
    for (auto [title, mode, tip] : {std::tuple{@"        First person", 0, @"Wheel forward enters the first-person view, wheel back leaves it"},
                                    {@"        Zoom", 1, @"Wheel forward zooms the camera in, back out, as the right stick does in the game"},
                                    {@"        Bindings", 2, @"The wheel is the Wheel up / Wheel down bindings in Controls"}}) {
        const int m = mode;
        toggle(gp, title, ^BOOL { return mods::mouse_wheel_mode() == m; }, ^(BOOL) { mods::manager::set_mouse_wheel(m); }, tip);
    }
    [gp addItem:[NSMenuItem separatorItem]];
    toggle(gp, @"Climb any wall", ^BOOL { return mods::climb_enabled(); }, ^(BOOL on) { mods::set_climb_enabled(on); },
           @"Grab and climb any wall (stamina wheel; B or A lets go)");
    // traversal mods (mods/traversal.cpp): the switch, then the factor presets (the overlay has sliders)
    auto factors = [gp](NSString* title, const char* id, BOOL (^on)(void), NSString* tip, const char* key, float (*value)()) {
        std::string mod = id;
        toggle(gp, title, on, ^(BOOL v) { mods::manager::set_enabled(mod, v); }, tip);
        std::string option = key;
        for (float f : {1.25f, 1.5f, 2.f, 3.f})
            toggle(gp, [NSString stringWithFormat:@"        Speed %gx", f], ^BOOL { return value() == f; },
                   ^(BOOL) { mods::manager::set_traversal_option(option, f); });
    };
    factors(@"Faster ladders", "ladder-speed", ^BOOL { return mods::ladder_speed(); },
            @"The climbing animation plays faster, so hands and feet stay in step", "ladder-speed.factor", mods::ladder_speed_factor);
    factors(@"Faster sidling", "sidle-speed", ^BOOL { return mods::sidle_speed(); },
            @"Sidling along walls is faster; the animation speeds up with the movement", "sidle-speed.factor", mods::sidle_speed_factor);
    factors(@"Faster ivy climbing", "ivy-speed", ^BOOL { return mods::ivy_speed(); },
            @"Climbing ivy and vines is faster, up, down and sideways", "ivy-speed.factor", mods::ivy_speed_factor);
    factors(@"Faster ledge hanging", "hang-speed", ^BOOL { return mods::hang_speed(); },
            @"Moving along a ledge while hanging from it is faster", "hang-speed.factor", mods::hang_speed_factor);
    toggle(gp, @"Sailing speed", ^BOOL { return mods::sail_speed(); }, ^(BOOL on) { mods::manager::set_enabled("sail-speed", on); },
           @"Multiplies the speed the wind gives the boat; the jump keeps its normal height");
    for (auto [title, key, value] : {std::tuple{@"    Normal sail", "sail-speed.normal", mods::sail_speed_normal_factor},
                                     {@"    Swift Sail", "sail-speed.swift", mods::sail_speed_swift_factor}}) {
        [gp addItemWithTitle:title action:nil keyEquivalent:@""].enabled = NO;
        std::string option = key;
        float (*get)() = value;  // (blocks cannot capture structured bindings)
        for (float f : {1.25f, 1.5f, 2.f, 3.f})
            toggle(gp, [NSString stringWithFormat:@"        Speed %gx", f], ^BOOL { return get() == f; },
                   ^(BOOL) { mods::manager::set_traversal_option(option, f); });
    }
    toggle(gp, @"Automatic wind with the normal sail", ^BOOL { return mods::auto_wind(); },
           ^(BOOL on) { mods::manager::set_enabled("auto-wind", on); },
           @"Makes the normal sail behave like the Swift Sail: the wind always blows the way the boat is heading");
    toggle(gp, @"Quick doors", ^BOOL { return mods::quick_doors(); }, ^(BOOL on) { mods::set_quick_doors(on); },
           @"Door events (walk-in, opening, closing) run at 4x speed, or Link walks through the doors (below)");
    toggle(gp, @"        Faster", ^BOOL { return mods::door_mode() == mods::kDoorFaster; },
           ^(BOOL) { mods::set_door_mode(mods::kDoorFaster); hostui::set("mod.quick-doors.mode", "faster"); });
    toggle(gp, @"        Walk through", ^BOOL { return mods::door_mode() == mods::kDoorWalk; },
           ^(BOOL) { mods::set_door_mode(mods::kDoorWalk); hostui::set("mod.quick-doors.mode", "walk"); },
           @"Dungeon shutters and house doors open as Link walks up; he walks through without the door scene");
    toggle(gp, @"Jump anywhere (L by default)", ^BOOL { return mods::jump_anywhere(); },
           ^(BOOL on) { mods::manager::set_enabled("jump-anywhere", on); },
           @"Choose the button, double jump and automatic ledge jumps in Settings > Mods > Gameplay");
    toggle(gp, @"Deku Leaf: wave to rise", ^BOOL { return mods::leaf_rise(); },
           ^(BOOL on) { mods::manager::set_enabled("leaf-rise", on); },
           @"While gliding, each wave of the leaf lifts Link a little; choose the height in Settings > Mods > Gameplay");
    toggle(gp, @"Fast forward cutscenes and dialogue (hold ZR by default)", ^BOOL { return mods::fast_forward(); },
           ^(BOOL on) { mods::manager::set_enabled("fast-forward", on); }, @"Choose the speed, hold button and audio setting in Settings > Mods > Gameplay");
    toggle(gp, @"Fast scene changes", ^BOOL { return mods::fast_scenes(); }, ^(BOOL on) { mods::set_fast_scenes(on); },
           @"Fades and loading between areas run at 4x speed; the scenes themselves are not sped up");
    toggle(gp, @"Instant text", ^BOOL { return mods::instant_text(); }, ^(BOOL on) { mods::manager::set_enabled("instant-text", on); },
           @"Message boxes show their whole text at once instead of letter by letter");
    toggle(gp, @"No pauses in texts", ^BOOL { return mods::no_text_pauses(); }, ^(BOOL on) { mods::manager::set_enabled("no-text-pauses", on); },
           @"Leaves out the short pauses written into some texts");
    [gp addItem:[NSMenuItem separatorItem]];
    [gp addItemWithTitle:@"Cheats (save in game to keep them)" action:nil keyEquivalent:@""].enabled = NO;
    toggle(gp, @"    Give all items", ^BOOL { return NO; }, ^(BOOL) { mods::request_cheat(mods::kCheatItems); },
           @"Every inventory item, light arrows, deluxe picto box, power bracelets, 4 bottles, 99 arrows and bombs");
    toggle(gp, @"    Equip Master Sword and Mirror Shield (until reload)", ^BOOL { return NO; }, ^(BOOL) { mods::request_cheat(mods::kCheatSword); });
    toggle(gp, @"    20 hearts, double magic, 5000 rupees", ^BOOL { return NO; }, ^(BOOL) { mods::request_cheat(mods::kCheatStats); },
           @"Also refills hearts and magic");
    toggle(gp, @"    Fill the bags (spoils and bait)", ^BOOL { return NO; }, ^(BOOL) { mods::request_cheat(mods::kCheatBags); },
           @"Spoils bag and bait bag (if missing), every kind of spoils x99, empty bait slots filled");
    toggle(gp, @"    All Nintendo Gallery figurines", ^BOOL { return NO; }, ^(BOOL) { mods::request_cheat(mods::kCheatFigurines); },
           @"Every figurine Carlov makes, in the gallery and in his count (once you are a member: Carlov took a picto). Carlov then leaves his workshop, as in the game's ending; this can't be undone");
    for (auto [title, which] : {std::pair{@"    Infinite health", mods::kInfHealth}, {@"    Infinite magic", mods::kInfMagic},
                                {@"    Infinite arrows and bombs", mods::kInfAmmo}, {@"    Infinite rupees", mods::kInfRupees},
                                {@"    Infinite bait and spoils", mods::kInfBags}, {@"    Infinite swimming", mods::kInfBreath}}) {
        int bit = which;  // (blocks cannot capture structured bindings)
        toggle(gp, title, ^BOOL { return mods::infinite(bit); }, ^(BOOL on) { mods::set_infinite(bit, on); });
    }
    [gp addItem:[NSMenuItem separatorItem]];
    NSString* story = @"Can change or break story events: the game may skip or repeat scenes that teach or check this. "
                      @"Save to a different file first.";
    [gp addItemWithTitle:@"⚠️ Story cheats (can break story events; use a spare save file)" action:nil keyEquivalent:@""].enabled = NO;
    toggle(gp, @"    All songs", ^BOOL { return NO; }, ^(BOOL) { mods::request_cheat(mods::kCheatSongs); }, story);
    toggle(gp, @"    All Triforce shards", ^BOOL { return NO; }, ^(BOOL) { mods::request_cheat(mods::kCheatTriforce); }, story);
    toggle(gp, @"    Map, compass and boss key (this dungeon)", ^BOOL { return NO; }, ^(BOOL) { mods::request_cheat(mods::kCheatDungeon); }, story);
    toggle(gp, @"    Add a small key (this dungeon)", ^BOOL { return NO; }, ^(BOOL) { mods::request_cheat(mods::kCheatKey); }, story);
    gpItem.submenu = gp;
    mods::mouse_init((__bridge void*)tv);

    // Save States: 5 slots (savestate.cpp); Shift+F1..F5 save, F1..F5 load
    NSMenuItem* ssItem = [bar addItemWithTitle:@"Save States" action:nil keyEquivalent:@""];
    NSMenu* sm = [[NSMenu alloc] initWithTitle:@"Save States"];
    sm.autoenablesItems = NO;
    g_state_menu = [WWStateMenu new];
    sm.delegate = g_state_menu;
    ssItem.submenu = sm;

    // Window: the standard items. Close Window (Cmd+W) on the TV window quits, asking first while a
    // game is in progress (quit_prompt.mm); on the GamePad window it only hides it
    NSMenuItem* winItem = [bar addItemWithTitle:@"Window" action:nil keyEquivalent:@""];
    NSMenu* wm = [[NSMenu alloc] initWithTitle:@"Window"];
    [wm addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
    [wm addItemWithTitle:@"Zoom" action:@selector(performZoom:) keyEquivalent:@""];
    [wm addItem:[NSMenuItem separatorItem]];
    [wm addItemWithTitle:@"Close Window" action:@selector(performClose:) keyEquivalent:@"w"];
    winItem.submenu = wm;
    NSApp.windowsMenu = wm;  // macOS lists the open windows below

    menu_shortcuts::clear_host_keys(bar);  // Settings... keeps its fixed Cmd+,
    g_shortcut_menu = [WWShortcutMenu new];
    NSMenu* shortcuts = [[NSMenu alloc] initWithTitle:@"Shortcuts"];
    shortcuts.delegate = g_shortcut_menu;
    [g_shortcut_menu menuNeedsUpdate:shortcuts];
    [bar addItemWithTitle:@"Shortcuts" action:nil keyEquivalent:@""].submenu = shortcuts;
    NSApp.mainMenu = bar;
    install_overlay_input();  // settings overlay (F1): mouse in the TV window (overlay_appkit.mm)
    update_title();
    // apply the saved options once the renderer is settled: the menu is installed with the windows,
    // before a Vulkan start can still fail and fall back to Metal; the main queue runs after that
    dispatch_async(dispatch_get_main_queue(), ^{
        load_prefs();
        update_title();
    });
    // live frame rate: presented frames over the last half second
    [NSTimer scheduledTimerWithTimeInterval:0.5 repeats:YES block:^(NSTimer*) {
        static uint32_t shortcutGeneration = 0;
        if (shortcutGeneration != input_map::generation()) {
            shortcutGeneration = input_map::generation();
            [g_shortcut_menu menuNeedsUpdate:shortcuts];
        }
        static uint64_t last = gx2::flips_presented();
        static CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent();
        uint64_t n = gx2::flips_presented();
        CFAbsoluteTime t = CFAbsoluteTimeGetCurrent();
        if (t > t0) g_fps = (double)(n - last) / (t - t0);
        last = n;
        t0 = t;
        update_title();
    }];
}

// settings overlay (overlay_appkit.mm): the same internal resolution value and title / saved options
float menu_res_scale() { return current_res_scale(); }
// "Play on this computer": player 2's folder gets these graphics options (portable mode reads them from there)
void menu_copy_graphics_options(const std::string& user_dir) {
    NSDictionary* all = nil;
    if (NSString* p = portable_prefs_path()) all = [NSDictionary dictionaryWithContentsOfFile:p];
    else {
        NSString* app = getenv("WWHD_APP_BUNDLE") ? [NSBundle bundleWithPath:@(getenv("WWHD_APP_BUNDLE"))].bundleIdentifier : nil;
        all = [app_defaults() persistentDomainForName:app ?: (NSBundle.mainBundle.bundleIdentifier ?: NSProcessInfo.processInfo.processName)];
    }
    [all writeToFile:[@(user_dir.c_str()) stringByAppendingPathComponent:@"graphics.plist"] atomically:YES];
}
void menu_set_res_scale(float f) { set_res(f); }
void menu_options_changed() { update_title(); }

// single-key shortcuts from the game window; true if the key was used
bool menu_hotkey(uint16_t code) {
    switch (code) {
    case kVK_ANSI_P: case kVK_F12: render::request_capture(); return true;
    case kVK_ANSI_9: {
        // 3 s of sound activity (voice starts), without the frame capture's stall
        char path[96];
        time_t t = time(nullptr);
        mkdir("captures", 0755);
        strftime(path, sizeof path, "captures/%Y%m%d-%H%M%S-sound.log", localtime(&t));
        ax::start_sound_trace(path, 3.0);
        return true;
    }
    default: return false;
    }
    dispatch_async(dispatch_get_main_queue(), ^{ update_title(); });
    return true;
}

}  // namespace gfx
