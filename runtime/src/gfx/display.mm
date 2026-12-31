#include "metal_gamepad_backdrop.h"
#include "remote_video.h"
#include "platform/present_observer.h"
// Display: the TV and GamePad windows, full screen, and the final composition of the TV and GamePad
// images onto the screen (scale to fit with letterbox/pillarbox, scaling filter, GamePad screen as a
// separate window or as a picture-in-picture overlay inside the TV window).
//
// Everything here only decides how the finished scan-out images (R.tv.tex, R.drc.tex, any size and
// aspect) are put on the screen; what the game renders is decided elsewhere.
//
// Both renderers use these windows (renderer.h): Metal draws the composition below; Vulkan
// (gfx/vulkan, MoltenVK) gets each view's CAMetalLayer for a VK_EXT_metal_surface swapchain and asks
// display_plan() for the same layout (picture rectangles, GamePad overlay, scaling filter).
//
// Shortcuts: Cmd+F (or Ctrl+Cmd+F, or the green button) full screen; Cmd+G show/hide the GamePad screen.
// Closing the TV window (close button, Cmd+W) quits the app, asking first while a game is in progress
// (quit_prompt.mm); closing the GamePad window only hides it.
// The Display menu holds the rest. Choices are kept in ~/Library/Application Support/wwhd/display.plist
// (test runs with WWHD_NO_HOST_INPUT neither read nor write it unless WWHD_DISPLAY_SETTINGS names a file).
//
// The modes, the layout of the TV window, the automatic overlay and the overlay's touch mapping are
// shared with the SDL host (display_modes.cpp, which lists their test variables: WWHD_DRC_MODE,
// WWHD_DRC_PIP, WWHD_SCALE_FILTER, WWHD_SIM_SCREEN, WWHD_TEST_TOUCH, WWHD_TEST_DRC_TOUCH).
//
// Debug / test environment:
//   WWHD_FULLSCREEN=0|1                  TV window starts windowed / in full screen instead of as it was left
//                                        (that session's full screen is not saved; 1 takes over the screen!)
//   WWHD_DUMP_PRESENT=1                  with WWHD_DUMP_FRAMES: also write frame_<n>_present.png (the composed
//                                        TV window) and frame_<n>_present_drc.png (GamePad window, window mode)
//   WWHD_TEST_DRC_KEY=3500,3700          frames at which Cmd+G (show/hide GamePad screen) is simulated
//   WWHD_HIDDEN_WINDOWS=1                test runs: the windows are never put on screen (nothing pops up;
//                                        frame / present dumps still work, the drawables are not presented)
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#import <MetalFX/MetalFX.h>

#include "../exception_report.h"
#include "../tv_pointer.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <map>
#include <mutex>
#include <string>
#include <tuple>
#include <vector>

#include "../aspect.h"
#include "../platform/local_coop_plan.h"
#include "../mods/fast_forward.h"
#include "display.h"
#include "display_modes.h"
#include "smaa.h"
#include "taa.h"
#include "auto_pip_options.h"
#include "headless_compose.h"
#include "gx2/gx2.h"
#include "input.h"
#include "metal.h"
#include "renderer.h"
#include "post_color.h"
#include "../hud_layout.h"
#include "runtime.h"
#include "../interp.h"
#include "../savestate.h"
#ifdef WWHD_HAS_VULKAN
#include "vulkan/api.h"
#endif
#include "imgui.h"
#include "backends/imgui_impl_metal.h"
#include "../overlay/overlay.h"
#include "../overlay/guest_hud.h"
#include "../screenshot.h"
#include "../dsweep.h"
#include "hidden_presentation.h"
#include "render_prof.h"

// The game's own icon in the Dock: meta/iconTex.tga of the game folder (uncompressed 32-bit TGA,
// 128x128 in Wind Waker HD), as the SDL host does for its windows. Nothing happens without it.
static void set_dock_icon() {
    NSData* data = [NSData dataWithContentsOfFile:@((config::game_dir + "/meta/iconTex.tga").c_str())];
    const uint8_t* d = (const uint8_t*)data.bytes;
    if (data.length < 18 || d[1] != 0 || d[2] != 2 || d[16] != 32) return;  // no colour map, true colour, 32 bpp
    const NSInteger w = d[12] | d[13] << 8, h = d[14] | d[15] << 8, start = 18 + d[0];
    if (!w || !h || w > 1024 || h > 1024 || (NSInteger)data.length < start + w * h * 4) return;
    NSBitmapImageRep* rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:w pixelsHigh:h
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
        bitmapFormat:NSBitmapFormatAlphaNonpremultiplied bytesPerRow:w * 4 bitsPerPixel:32];
    if (!rep) return;
    const bool topDown = d[17] & 0x20;  // otherwise the first row is the bottom one
    for (NSInteger y = 0; y < h; y++) {
        const uint8_t* src = d + start + (topDown ? y : h - 1 - y) * w * 4;
        uint8_t* dst = rep.bitmapData + y * rep.bytesPerRow;
        for (NSInteger x = 0; x < w; x++) {  // BGRA -> RGBA
            dst[x * 4] = src[x * 4 + 2]; dst[x * 4 + 1] = src[x * 4 + 1];
            dst[x * 4 + 2] = src[x * 4]; dst[x * 4 + 3] = src[x * 4 + 3];
        }
    }
    NSImage* image = [[NSImage alloc] initWithSize:NSMakeSize(w, h)];
    [image addRepresentation:rep];
    NSApp.applicationIconImage = image;
}

#include "../menu_pointer.h"
namespace mods { bool mouse_captured(); bool mouse_camera(); menu_pointer::Cursor mouse_menu_cursor(); }

namespace gfx {
// the picture's size at the full internal resolution (dynamic resolution renders it smaller; the layout stays)
static float nominal_w(const Screen& s) { return s.tex ? float(s.tex.width) / s.dyn : 0.0f; }
static float nominal_h(const Screen& s) { return s.tex ? float(s.tex.height) / s.dyn : 0.0f; }
extern Renderer R;
void install_menu(NSWindow* tv);  // menu.mm
Class tv_window_class();           // quit_prompt.mm: closing the TV window quits (after asking)
void install_quit_prompt(NSWindow* tv);
bool fxaa_enabled();
void dump_texture(id<MTLTexture> src, const char* name, bool async, bool srgbEncode);

// ---------------------------------------------------------------- options
// (the option state itself: display_modes.cpp)
static int find_name(const char* const* names, int n, NSString* s, int def) {
    return find_name(names, n, [s isKindOfClass:[NSString class]] ? s.UTF8String : nullptr, def);
}
static bool hidden_windows() {
    static const bool h = [] { const char* e = getenv("WWHD_HIDDEN_WINDOWS"); return e && *e && strcmp(e, "0"); }();
    return h;
}

// ---------------------------------------------------------------- settings file
static NSMutableDictionary* g_settings;
static NSString* settings_path() {
    if (const char* e = getenv("WWHD_DISPLAY_SETTINGS")) return @(e);
    if (getenv("WWHD_NO_HOST_INPUT")) return nil;  // test runs leave the user's choices alone
    return [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/wwhd/display.plist"];
}
static void load_settings() {
    NSString* p = settings_path();
    g_settings = p ? [[NSDictionary dictionaryWithContentsOfFile:p] mutableCopy] : nil;
    if (!g_settings) g_settings = [NSMutableDictionary new];
}
static void save_settings() {
    NSString* p = settings_path();
    if (!p) return;
    [[NSFileManager defaultManager] createDirectoryAtPath:[p stringByDeletingLastPathComponent]
                              withIntermediateDirectories:YES attributes:nil error:nil];
    [g_settings writeToFile:p atomically:YES];
}
static void set_setting(NSString* key, id value) {
    if (!g_settings) load_settings();
    if (value) g_settings[key] = value;
    else [g_settings removeObjectForKey:key];
    save_settings();
}
// renderer.cpp: the renderer choice lives in the same file (read before the windows exist)
bool host_setting(const char* key, std::string& value) {
    if (!g_settings) load_settings();
    id v = g_settings[@(key)];
    if (![v isKindOfClass:[NSString class]]) return false;
    value = ((NSString*)v).UTF8String;
    return true;
}
void set_host_setting(const char* key, const std::string& value) { set_setting(@(key), @(value.c_str())); }
static bool g_split = false;  // "Play on this computer": borderless on its half; place and GamePad mode are not remembered
static void save_options() {
    if (!g_split) g_settings[@"drcMode"] = @(kModeNames[display_saved_mode()]);
    g_settings[@"pipAnchor"] = @(kAnchorNames[g_pip_anchor]);
    g_settings[@"pipX"] = @(g_pip_x.load());
    g_settings[@"pipY"] = @(g_pip_y.load());
    g_settings[@"pipSize"] = @(g_pip_size.load());
    g_settings[@"pipOpacity"] = @(g_pip_opacity.load());
    g_settings[@"scaleFilter"] = @(kFilterNames[g_filter]);
    save_settings();
}
static void load_options() {
    g_mode = find_name(kModeNames, kDrcModeCount, g_settings[@"drcMode"], kDrcWindow);
    if (!drc_mode_offered(g_mode)) g_mode = kDrcWindow;
    NSString* anchor = g_settings[@"pipAnchor"];
    NSString* legacy = g_settings[@"pipCorner"];
    g_pip_anchor = pip_load_anchor([anchor isKindOfClass:[NSString class]] ? anchor.UTF8String : nullptr,
                                   [legacy isKindOfClass:[NSString class]] ? legacy.UTF8String : nullptr);
    if (NSNumber* n = g_settings[@"pipX"]) g_pip_x = pip_clamp(n.floatValue, 0, 1, 0.5f);
    if (NSNumber* n = g_settings[@"pipY"]) g_pip_y = pip_clamp(n.floatValue, 0, 1, 0.5f);
    g_filter = find_name(kFilterNames, 3, g_settings[@"scaleFilter"], kSmooth);
    if (NSNumber* n = g_settings[@"pipSize"]) g_pip_size = pip_clamp_size(n.floatValue);
    if (NSNumber* n = g_settings[@"pipOpacity"]) g_pip_opacity = pip_clamp_opacity(n.floatValue);
    display_env_overrides();  // start-up overrides for tests (not saved)
}

}  // namespace gfx

// ---------------------------------------------------------------- views
// GamePad window: the mouse stands in for the touch panel
@interface WWDrcView : NSView
@end
@implementation WWDrcView
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }
- (void)touch:(NSEvent*)e down:(bool)down {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    NSSize sz = self.bounds.size;
    // the image is letterboxed to its aspect inside the view
    float a = gfx::g_drc_aspect;
    float w = sz.width, h = sz.height, x0 = 0, y0 = 0;
    if (w / h > a) { x0 = (w - h * a) / 2; w = h * a; } else { y0 = (h - w / a) / 2; h = w / a; }
    float x = (p.x - x0) / w, y = 1.0f - (p.y - y0) / h;
    input::set_touch(down, std::clamp(x, 0.0f, 1.0f), std::clamp(y, 0.0f, 1.0f));
}
- (void)mouseDown:(NSEvent*)e { [self touch:e down:true]; }
- (void)mouseDragged:(NSEvent*)e { [self touch:e down:true]; }
- (void)mouseUp:(NSEvent*)e { [self touch:e down:false]; }
@end

// TV window: clicks on the GamePad overlay are touches; while a port page on the TV wants the pointer
// (tv_pointer.h), clicks on the TV picture are that page's
@interface WWTvView : NSView
@property bool touching;
@property bool pointing;
@end
@implementation WWTvView
- (bool)map:(NSEvent*)e x:(float*)tx y:(float*)ty clamp:(bool)c {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    NSSize sz = self.bounds.size;
    if (sz.width <= 0 || sz.height <= 0) return false;
    return gfx::overlay_hit(p.x / sz.width, 1.0f - p.y / sz.height, tx, ty, c);
}
- (bool)touch:(NSEvent*)e x:(float*)tx y:(float*)ty {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    NSSize sz = self.bounds.size;
    if (sz.width <= 0 || sz.height <= 0) return false;
    return gfx::gamepad_click_hit(p.x / sz.width, 1.0f - p.y / sz.height, tx, ty, mods::mouse_camera());
}
- (BOOL)acceptsFirstMouse:(NSEvent*)e {
    float x, y;
    return [self map:e x:&x y:&y clamp:false];
}
// the picture-in-picture GamePad: a right-button or Option drag moves it (from its bottom-right corner:
// resizes it), the scroll wheel over it resizes it (display_modes.h)
- (void)point:(NSEvent*)e x:(float*)nx y:(float*)ny {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    NSSize sz = self.bounds.size;
    *nx = sz.width > 0 ? p.x / sz.width : 0;
    *ny = sz.height > 0 ? 1.0f - p.y / sz.height : 0;
}
- (bool)pipBegin:(NSEvent*)e {
    float nx, ny;
    [self point:e x:&nx y:&ny];
    if (!gfx::pip_drag_begin(nx, ny)) return false;
    [NSCursor.closedHandCursor push];
    return true;
}
- (bool)pipMove:(NSEvent*)e {
    if (!gfx::pip_dragging()) return false;
    float nx, ny;
    [self point:e x:&nx y:&ny];
    gfx::pip_drag_move(nx, ny);
    return true;
}
- (bool)pipEnd {
    if (!gfx::pip_drag_end()) return false;
    [NSCursor pop];
    gfx::save_options();
    return true;
}
- (void)rightMouseDown:(NSEvent*)e {
    if (![self pipBegin:e]) [super rightMouseDown:e];
}
- (void)rightMouseDragged:(NSEvent*)e {
    if (![self pipMove:e]) [super rightMouseDragged:e];
}
- (void)rightMouseUp:(NSEvent*)e {
    if (![self pipEnd]) [super rightMouseUp:e];
}
- (void)scrollWheel:(NSEvent*)e {
    float nx, ny;
    [self point:e x:&nx y:&ny];
    const float steps = e.hasPreciseScrollingDeltas ? e.scrollingDeltaY / 20.0f : e.scrollingDeltaY;
    float px, py, aspect;
    if (gfx::pip_wheel(nx, ny, steps)) gfx::save_options();
    else if (gfx::wheel_on_mod_claim(nx, ny, &px, &py, &aspect)) tv_pointer::add_wheel(steps, px, py, aspect);
    else [super scrollWheel:e];
}
- (bool)picture:(NSEvent*)e down:(bool)down clamp:(bool)c {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    NSSize sz = self.bounds.size;
    float x, y, aspect;
    if (sz.width <= 0 || sz.height <= 0 || !gfx::game_picture_hit(p.x / sz.width, 1.0f - p.y / sz.height, &x, &y, &aspect, c)) return false;
    tv_pointer::set(down, x, y, aspect);
    return true;
}
- (void)mouseDown:(NSEvent*)e {
    float x, y;
    if ((e.modifierFlags & NSEventModifierFlagOption) && [self pipBegin:e]) return;
    // a left button bound to a game button wins over the pointer's other users (tv_pointer.h, issue #315; the
    // mouse camera's event monitor, mods/mouse.mm, sees the click first and normally keeps it from here)
    const bool bound = tv_pointer::left_button_bound();
    const bool picture = tv_pointer::picture_takes_click(bound, mods::mouse_camera());
    if (!tv_pointer::gamepad_takes_click(bound, tv_pointer::left_binding_owns_click(mods::mouse_captured(), mods::mouse_camera(), gfx::gamepad_ui_menu()))) {
        [super mouseDown:e];
        return;
    }
    // One screen's Off-TV Play: the GamePad picture is the game's; a talk by mouse takes it first (touch_talk.h)
    if (picture && gfx::g_one_screen_off_tv.load() && tv_pointer::wanted(tv_pointer::kOwnerTalk) && [self picture:e down:true clamp:false]) {
        self.pointing = true;
        return;
    }
    // the GamePad picture's touch; in One screen's Off-TV Play only in a game menu or without the mouse camera (#514)
    if ([self touch:e x:&x y:&y]) {
        self.touching = true;
        input::set_touch(true, x, y);
    } else if (picture && tv_pointer::wanted() && [self picture:e down:true clamp:false]) {
        self.pointing = true;
    } else {
        [super mouseDown:e];
    }
}
- (void)mouseDragged:(NSEvent*)e {
    float x, y;
    if ([self pipMove:e]) return;
    if (self.pointing) { [self picture:e down:true clamp:true]; return; }
    if (self.touching && [self map:e x:&x y:&y clamp:true]) input::set_touch(true, x, y);
}
- (void)mouseUp:(NSEvent*)e {
    float x, y;
    if ([self pipEnd]) return;
    if (self.pointing) {
        self.pointing = false;
        if (![self picture:e down:false clamp:true]) tv_pointer::set(false, 0, 0, 16.0f / 9.0f);
        return;
    }
    if (!self.touching) return;
    self.touching = false;
    if (![self map:e x:&x y:&y clamp:true]) x = y = 0;
    input::set_touch(false, x, y);
}
@end

namespace gfx {

// ---------------------------------------------------------------- windows
static NSWindow* g_tv_window = nil;
static NSWindow* g_drc_window = nil;
static NSRect g_tv_normal_frame, g_drc_normal_frame;  // frames outside full screen, for saving

static bool is_fullscreen(NSWindow* w) { return w && (w.styleMask & NSWindowStyleMaskFullScreen); }
bool tv_fullscreen() { return is_fullscreen(g_tv_window); }

// a saved frame is used only if it still fits a connected screen well enough
static bool frame_usable(NSRect f) {
    if (f.size.width < 200 || f.size.height < 120) return false;
    for (NSScreen* s in NSScreen.screens) {
        NSRect v = s.visibleFrame, i = NSIntersectionRect(v, f);
        if (i.size.width * i.size.height >= 0.5 * f.size.width * f.size.height && f.size.width <= v.size.width + 1 &&
            f.size.height <= v.size.height + 1 && NSMaxY(f) <= NSMaxY(v) + 1)  // title bar reachable
            return true;
    }
    return false;
}

static NSScreen* screen_named(NSString* name) {
    if (!name) return nil;
    for (NSScreen* s in NSScreen.screens)
        if ([s.localizedName isEqualToString:name]) return s;
    return nil;
}

static void update_drawable_size(CAMetalLayer* layer, NSWindow* win) {
    if (!layer) return;
    NSView* view = win.contentView;
    layer.contentsScale = win.backingScaleFactor;  // Retina: present at the display's pixel density
    NSSize sz = view.bounds.size;
    layer.drawableSize = CGSizeMake(std::max(1.0, sz.width * layer.contentsScale), std::max(1.0, sz.height * layer.contentsScale));
}

// the layer each window's view presents to (index 0 TV, 1 GamePad); made by the renderer that starts
static CAMetalLayer* g_layers[2];
static NSWindow* g_windows[2];
static bool screen_visible(NSWindow* win) { return (win.occlusionState & NSWindowOcclusionStateVisible) != 0; }
// a window was resized, moved to another screen or (un)covered: tell the renderer
// The TV window's screen refresh rate for frame interpolation (interp::output_fps caps 120/240 fps to
// it): NSScreen.maximumFramesPerSecond, 120 on ProMotion displays (whose CAMetalLayers present at up
// to 120 Hz), 60 on most external ones. Main thread; again whenever the window changes screens.
// Variable refresh (90 fps, interp::display_vrr) is not taken from the screen's refresh-interval range: on a ProMotion
// MacBook Pro (M3 Max, macOS 26; 8.33-41.67 ms) every TV frame was shown on the 120 Hz grid (MTLDrawable presentedTime
// always a multiple of 8.33 ms, windowed and in full screen, with plain, afterMinimumDuration and atTime presents), so
// 90 fps there would be 1, 1 and 2 refreshes. The range is logged; a player with an external display that does
// refresh when a frame comes says so in the settings (interp::set_vrr_chosen), as on Windows and Linux.
static void report_refresh_rate(NSWindow* win) {
    NSScreen* sc = win.screen ?: NSScreen.mainScreen;
    int hz = 0;
    if (@available(macOS 12.0, *)) {
        hz = sc ? (int)sc.maximumFramesPerSecond : 0;
        const double lo = sc ? sc.minimumRefreshInterval : 0, hi = sc ? sc.maximumRefreshInterval : 0;
        static double loggedLo = -1, loggedHi = -1;
        if (sc && (lo != loggedLo || hi != loggedHi)) {
            loggedLo = lo, loggedHi = hi;
            LOG("[display] TV screen %s: up to %d Hz, refresh interval %.2f-%.2f ms (%s)", sc.localizedName.UTF8String, hz,
                lo * 1e3, hi * 1e3, lo > 0 && hi > lo * 1.2 ? "adaptive (ProMotion / Adaptive-Sync), frames still on its refresh grid"
                                                          : "fixed refresh");
        }
    }
    interp::set_display_hz(hz);
}

static void screen_changed(int i) {
    NSWindow* win = g_windows[i];
    if (win && i == 0) report_refresh_rate(win);
    if (!win || !g_layers[i]) return;
    update_drawable_size(g_layers[i], win);
    if (render::active() == render::Api::Metal) {
        Screen& scr = i ? R.drc : R.tv;
        scr.visible = screen_visible(win);
    }
#ifdef WWHD_HAS_VULKAN
    else gfxvk::screen_changed(i, screen_visible(win) || (i == 0 && gfx::hidden::mode().test_present));
#endif
}

static NSWindow* make_window(int index, NSString* title, NSView* view, int w, int h, NSPoint origin) {
    Class cls = index == 0 ? tv_window_class() : [NSWindow class];
    NSWindow* win = [[cls alloc] initWithContentRect:NSMakeRect(origin.x, origin.y, w, h)
                                                styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                          NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable
                                                  backing:NSBackingStoreBuffered
                                                    defer:NO];
    [win setTitle:title];
    win.collectionBehavior |= NSWindowCollectionBehaviorFullScreenPrimary;  // green button, Ctrl+Cmd+F
    win.backgroundColor = NSColor.blackColor;
    if (view) [win setContentView:view];
    view = [win contentView];
    [view setWantsLayer:YES];
    g_windows[index] = win;
    if (index == 0) report_refresh_rate(win);
    for (NSNotificationName n in @[ NSWindowDidChangeOcclusionStateNotification, NSWindowDidResizeNotification,
                                    NSWindowDidChangeBackingPropertiesNotification, NSWindowDidChangeScreenNotification ])
        [[NSNotificationCenter defaultCenter] addObserverForName:n object:win queue:nil usingBlock:^(NSNotification*) {
            screen_changed(index);
        }];
    return win;
}

// a fresh CAMetalLayer on a window's view (the renderer's presentation target)
static CAMetalLayer* attach_layer(int i) {
    NSWindow* win = g_windows[i];
    if (!win) return nil;
    CAMetalLayer* layer = i == 0 && present_observer::enabled() ? present_observer::make_layer(win) : [CAMetalLayer layer];
    if (i == 0 && present_observer::enabled()) layer.frame = win.contentView.bounds;
    layer.backgroundColor = CGColorGetConstantColor(kCGColorBlack);
    [win.contentView setLayer:layer];
    g_layers[i] = layer;
    update_drawable_size(layer, win);
    return layer;
}

// Metal: the layers present the composition below (present_screens)
static void attach_metal_layers() {
    for (int i = 0; i < 2; i++) {
        Screen& scr = i ? R.drc : R.tv;
        CAMetalLayer* layer = attach_layer(i);
        scr.layer = layer;
        if (!layer) continue;
        // The final SDR drawable contains sRGB colors. Let Core Animation match them to
        // the monitor's profile, as MoltenVK does for VK_COLOR_SPACE_SRGB_NONLINEAR_KHR.
        CGColorSpaceRef outputColorSpace = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        layer.colorspace = outputColorSpace;
        CGColorSpaceRelease(outputColorSpace);
        layer.device = R.device;
        layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
        layer.framebufferOnly = YES;
        layer.maximumDrawableCount = 3;
        if (!gfx::hidden::mode().presents()) scr.visible = false;  // never on screen: no drawables
    }
}

// remember frames (outside full screen) and full-screen state (fsKey nil: not remembered)
static void track_window(NSWindow* win, NSRect* normal, NSString* frameKey, NSString* fsKey) {
    *normal = win.frame;
    auto save_frame = ^(NSNotification*) {
        if (is_fullscreen(win) || win.inLiveResize || (g_split && win == g_tv_window)) return;
        *normal = win.frame;
        set_setting(frameKey, NSStringFromRect(*normal));
    };
    for (NSNotificationName n in @[ NSWindowDidMoveNotification, NSWindowDidEndLiveResizeNotification ])
        [[NSNotificationCenter defaultCenter] addObserverForName:n object:win queue:nil usingBlock:save_frame];
    [[NSNotificationCenter defaultCenter] addObserverForName:NSWindowWillEnterFullScreenNotification object:win queue:nil
                                                  usingBlock:^(NSNotification*) {
        set_setting(frameKey, NSStringFromRect(*normal));
        if (fsKey) set_setting(fsKey, @YES);
    }];
    if (fsKey)
        [[NSNotificationCenter defaultCenter] addObserverForName:NSWindowDidExitFullScreenNotification object:win queue:nil
                                                      usingBlock:^(NSNotification*) { set_setting(fsKey, @NO); }];
}

// show or hide the GamePad window to match the mode (main thread)
static void apply_drc_window() {
    if (!g_drc_window) return;
    if (drc_window_wanted()) {
        // never takes the keyboard; test runs stay behind the user's windows
        if (hidden_windows()) return;
        if (!g_drc_window.visible) {
            if (getenv("WWHD_NO_HOST_INPUT")) [g_drc_window orderBack:nil];
            else [g_drc_window orderFront:nil];
        }
    } else if (g_drc_window.visible) {
        if (is_fullscreen(g_drc_window)) [g_drc_window toggleFullScreen:nil];  // hidden after the transition
        else [g_drc_window orderOut:nil];
    }
}

// GamePad window, shown/hidden from the Input menu (the game keeps rendering its image either way)
bool drc_window_available() { return g_drc_window != nil || g_mode == kDrcPip || g_mode == kDrcAuto; }
bool drc_window_shown() { return drc_screen_shown(g_drc_window.visible); }
// Show / hide the GamePad screen in the current mode (Cmd+G, Input menu, Pro Controller choice)
void show_drc_window(bool on) {
    auto apply = [on] {
        display_show_drc(on);
        apply_drc_window();
        LOG("[display] GamePad screen %s (%s)", on ? "shown" : "hidden", kModeNames[g_mode]);
    };
    if ([NSThread isMainThread]) apply();
    else dispatch_async(dispatch_get_main_queue(), ^{ apply(); });
}
void toggle_drc_screen() { show_drc_window(!drc_window_shown()); }

void set_drc_mode(int m) {
    display_set_mode(m);
    apply_drc_window();
    save_options();
    LOG("[display] GamePad screen mode: %s", kModeNames[m]);
}

static void move_drc_to_screen(NSScreen* s) {
    if (!g_drc_window || !s) return;
    if (is_fullscreen(g_drc_window)) return;  // leave full screen first
    NSRect v = s.visibleFrame, f = g_drc_window.frame;
    f.size.width = std::min(f.size.width, v.size.width);
    f.size.height = std::min(f.size.height, v.size.height);
    f.origin = NSMakePoint(NSMidX(v) - f.size.width / 2, NSMidY(v) - f.size.height / 2);
    [g_drc_window setFrame:f display:YES];
    set_setting(@"drcScreen", s.localizedName);
}

static void create_windows() {
    static bool done = false;  // once, whichever renderer starts (a failed Vulkan start falls back to Metal)
    if (done) return;
    done = true;
    [NSApplication sharedApplication];
    // a game: no App Nap / timer coalescing, even when the window is in the background
    static id activity = [[NSProcessInfo processInfo]
        beginActivityWithOptions:NSActivityUserInitiated | NSActivityLatencyCritical | NSActivityIdleDisplaySleepDisabled
                          reason:@"game running"];
    (void)activity;
    // Scripted tests (WWHD_NO_HOST_INPUT) have no Dock icon. Native presentation
    // observation activates the TV window; other tests leave keyboard focus alone.
    bool test = getenv("WWHD_NO_HOST_INPUT") != nullptr;
    [NSApp setActivationPolicy:test ? NSApplicationActivationPolicyAccessory : NSApplicationActivationPolicyRegular];
    if (!test) set_dock_icon();
    load_settings();
    load_options();
    NSWindow* tv = make_window(0, @"The Legend of Zelda: The Wind Waker HD (recompiled)",
                               [[WWTvView alloc] initWithFrame:NSMakeRect(0, 0, 1280, 720)], 1280, 720, NSMakePoint(0, 0));
    g_tv_window = tv;
    install_menu(tv);
    install_quit_prompt(tv);
    NSRect saved = NSRectFromString(g_settings[@"tvFrame"] ?: @"");
    if (frame_usable(saved)) [tv setFrame:saved display:NO];
    else [tv center];
    // full screen as left (a WWHD_FULLSCREEN start leaves the saved state alone)
    track_window(tv, &g_tv_normal_frame, @"tvFrame", display_fullscreen_env() ? nil : @"tvFullScreen");
    if (!getenv("WWHD_NO_GAMEPAD")) {
        // GamePad screen to the right of the TV window (or where it was last)
        NSRect f = tv.frame;
        NSWindow* drc = make_window(1, @"GamePad", [[WWDrcView alloc] initWithFrame:NSMakeRect(0, 0, 427, 240)], 427, 240,
                                    NSMakePoint(NSMaxX(f) + 8, NSMinY(f)));
        g_drc_window = drc;
        g_has_drc_window = true;
        drc.releasedWhenClosed = NO;  // closing only hides it; the Input / Display menu can bring it back
        NSRect ds = NSRectFromString(g_settings[@"drcFrame"] ?: @"");
        NSScreen* want = screen_named(g_settings[@"drcScreen"]);
        if (frame_usable(ds)) [drc setFrame:ds display:NO];
        else if (want) move_drc_to_screen(want);
        track_window(drc, &g_drc_normal_frame, @"drcFrame", @"drcFullScreen");
        [[NSNotificationCenter defaultCenter] addObserverForName:NSWindowWillCloseNotification object:drc queue:nil
                                                      usingBlock:^(NSNotification*) { if (g_mode == kDrcWindow) g_shown = false; }];
        [[NSNotificationCenter defaultCenter] addObserverForName:NSWindowDidExitFullScreenNotification object:drc queue:nil
                                                      usingBlock:^(NSNotification*) {
            dispatch_async(dispatch_get_main_queue(), ^{ apply_drc_window(); });  // left full screen to hide
        }];
        [[NSNotificationCenter defaultCenter] addObserverForName:NSWindowDidMoveNotification object:drc queue:nil
                                                      usingBlock:^(NSNotification*) {
            if (drc.screen && !is_fullscreen(drc)) g_settings[@"drcScreen"] = drc.screen.localizedName;
        }];
    }
    g_shown = !input::pro_controller();  // Pro Controller: GamePad screen starts hidden
    apply_drc_window();
    if (hidden_windows()) {
        // test run: never on screen
    } else if (test) {
        if (present_observer::enabled()) {
            // Native presentation timing requires an onscreen drawable. Merely
            // ordering a background test window forward can leave it occluded
            // in another Space, where presentedTime stays zero.
            // Keep the observation drawable onscreen when another ordinary
            // app takes focus. Occlusion/native-time gates still apply; this
            // does not change window geometry or normal player windows.
            tv.level = NSFloatingWindowLevel;
            [tv makeKeyAndOrderFront:nil];
            [NSApp activateIgnoringOtherApps:YES];
        } else [tv orderBack:nil];  // scripted test run: stay behind, don't take focus
    } else {
        [tv makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
    }
    // full screen as last time (display_modes.cpp: never in test runs unless asked for, never with hidden windows)
    if (display_start_fullscreen([g_settings[@"tvFullScreen"] boolValue], hidden_windows()))
        dispatch_async(dispatch_get_main_queue(), ^{ if (!is_fullscreen(tv)) [tv toggleFullScreen:nil]; });
    if (!test && g_drc_window && drc_window_wanted() && [g_settings[@"drcFullScreen"] boolValue] &&
        screen_named(g_settings[@"drcScreen"]) && screen_named(g_settings[@"drcScreen"]) != tv.screen)
        dispatch_async(dispatch_get_main_queue(), ^{ if (!is_fullscreen(g_drc_window)) [g_drc_window toggleFullScreen:nil]; });

    // hide the pointer after 2 s without movement while the game window is active, in a window too
    // (issue #109); not while the settings overlay is open or the mouse camera holds it, nor while a game menu
    // keeps it shown for the mouse (issue #733, mods/mouse.mm)
    [NSTimer scheduledTimerWithTimeInterval:0.25 repeats:YES block:^(NSTimer*) {
        static NSPoint last = {-1, -1};
        static double moved = 0;
        static bool hidden = false;
        NSPoint p = [NSEvent mouseLocation];
        if (!NSEqualPoints(p, last)) { last = p; moved = display_now(); hidden = false; }
        if (!hidden && NSApp.active && g_tv_window.keyWindow && !mods::mouse_captured() && !overlay::is_open() && !overlay::pointer_layer_active() &&
            mods::mouse_menu_cursor() != menu_pointer::Cursor::kShow && display_now() - moved > 2.0) {
            [NSCursor setHiddenUntilMouseMoves:YES];
            hidden = true;
        }
    }];
    // debug: WWHD_TEST_DRC_MODE (display_modes.cpp) switches the mode as the Display menu does
    if (getenv("WWHD_TEST_DRC_MODE"))
        [NSTimer scheduledTimerWithTimeInterval:1.0 / 120 repeats:YES block:^(NSTimer*) {
            const int m = display_test_mode(render::frame_count());
            if (m >= 0) set_drc_mode(m);
        }];
    // debug: simulated Cmd+G presses
    if (const char* e = getenv("WWHD_TEST_DRC_KEY")) {
        static std::vector<uint64_t> frames;
        for (const char* p = e; *p;) {
            frames.push_back(strtoull(p, (char**)&p, 10));
            while (*p == ',') p++;
        }
        [NSTimer scheduledTimerWithTimeInterval:1.0 / 120 repeats:YES block:^(NSTimer*) {
            static size_t i = 0;
            // the active renderer's frames (gfx::frame_count is the Metal renderer's: 0 with Vulkan)
            if (i < frames.size() && render::frame_count() >= frames[i]) {
                i++;
                LOG("[display] test: Cmd+G at frame %llu", (unsigned long long)render::frame_count());
                toggle_drc_screen();
            }
        }];
    }
}

// ---------------------------------------------------------------- presentation shader
static const char* kPresentShader = R"(
#include <metal_stdlib>
using namespace metal;
struct VOut { float4 pos [[position]]; float2 uv; };
vertex VOut present_vs(uint vid [[vertex_id]], constant float4& rect [[buffer(0)]]) {
    float2 p = float2((vid << 1) & 2, vid & 2);          // fullscreen triangle strip corners
    VOut o;
    o.uv = p * 0.5;                                       // 0..1 (flipped below)
    float2 ndc = rect.xy + p * 0.5 * rect.zw;
    o.pos = float4(ndc.x * 2.0 - 1.0, 1.0 - ndc.y * 2.0, 0.0, 1.0);
    return o;
}
// optional edge smoothing (FXAA, the classic console variant), evaluated on the source picture's
// texel grid while scaling it to the window
static float luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }
static float3 fxaa(texture2d<float> t, sampler s, float2 uv) {
    float2 rcp = 1.0 / float2(t.get_width(), t.get_height());
    float3 nw = t.sample(s, uv + float2(-1, -1) * rcp).rgb, ne = t.sample(s, uv + float2(1, -1) * rcp).rgb;
    float3 sw = t.sample(s, uv + float2(-1, 1) * rcp).rgb, se = t.sample(s, uv + float2(1, 1) * rcp).rgb;
    float3 m = t.sample(s, uv).rgb;
    float lnw = luma(nw), lne = luma(ne), lsw = luma(sw), lse = luma(se), lm = luma(m);
    float lmin = min(lm, min(min(lnw, lne), min(lsw, lse))), lmax = max(lm, max(max(lnw, lne), max(lsw, lse)));
    if (lmax - lmin < max(0.0312, lmax * 0.125)) return m;  // no edge here
    float2 dir = float2(-((lnw + lne) - (lsw + lse)), (lnw + lsw) - (lne + lse));
    float reduce = max((lnw + lne + lsw + lse) * (0.25 / 8.0), 1.0 / 128.0);
    dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + reduce), -8.0, 8.0) * rcp;
    float3 a = 0.5 * (t.sample(s, uv + dir * (1.0 / 3.0 - 0.5)).rgb + t.sample(s, uv + dir * (2.0 / 3.0 - 0.5)).rgb);
    float3 b = a * 0.5 + 0.25 * (t.sample(s, uv - dir * 0.5).rgb + t.sample(s, uv + dir * 0.5).rgb);
    float lb = luma(b);
    return (lb < lmin || lb > lmax) ? a : b;
}
struct Params {
    int aa;          // FXAA
    int conv;        // 1: source is display-encoded, target expects linear; 2: the other way round
    float sharp;     // > 1: sharp bilinear (the blend band between texels shrinks by this factor)
    float foot;      // source texels per target pixel (> 1: 4-tap box filter when shrinking, 16 taps past 4)
};
static float3 to_linear(float3 c) { return select(pow((c + 0.055) / 1.055, 2.4), c / 12.92, c <= 0.04045); }
static float3 to_srgb(float3 c) { return select(1.055 * pow(c, 1.0 / 2.4) - 0.055, c * 12.92, c <= 0.0031308); }
fragment float4 present_fs(VOut in [[stage_in]], texture2d<float> tex [[texture(0)]], sampler s [[sampler(0)]],
                           constant Params& p [[buffer(0)]]) {
    float2 size = float2(tex.get_width(), tex.get_height());
    float2 uv = in.uv;
    if (p.sharp > 1.0) {
        float2 t = uv * size - 0.5, i = floor(t), f = t - i;
        f = clamp((f - 0.5) * p.sharp + 0.5, 0.0, 1.0);
        uv = (i + f + 0.5) / size;
    }
    float3 c;
    if (p.aa) {
        c = fxaa(tex, s, uv);
    } else if (p.foot > 4.0) {  // 5x / 6x in a small window: 4x4 bilinear taps, up to 8 texels wide
        float2 d = 0.25 * min(p.foot, 8.0) / size;
        c = 0.0;
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 4; ++x) c += tex.sample(s, uv + (float2(x, y) - 1.5) * d).rgb;
        c *= 1.0 / 16.0;
    } else if (p.foot > 1.25) {
        float2 d = 0.25 * p.foot / size;
        c = 0.25 * (tex.sample(s, uv + float2(-d.x, -d.y)).rgb + tex.sample(s, uv + float2(d.x, -d.y)).rgb +
                    tex.sample(s, uv + float2(-d.x, d.y)).rgb + tex.sample(s, uv + float2(d.x, d.y)).rgb);
    } else {
        c = tex.sample(s, uv).rgb;
    }
    if (p.conv == 1) c = to_linear(saturate(c));
    else if (p.conv == 2) c = to_srgb(saturate(c));
    return float4(c, 1.0);
}
fragment float4 solid_fs(VOut in [[stage_in]], constant float4& color [[buffer(0)]]) { return color; }
// FXAA before the HUD (#587, hud_layout below): the TV picture's scene smoothed from a copy of it, back
// into it, as present_fs smooths a picture when it is shown; alpha as it was
fragment float4 fxaa_fs(VOut in [[stage_in]], texture2d<float> tex [[texture(0)]], sampler s [[sampler(0)]]) {
    return float4(fxaa(tex, s, in.uv), tex.sample(s, in.uv).a);
}
// sharpening (CAS) and colour saturation (#746, gfx/post_color.h), after FXAA: k.x the strength (0: none),
// k.y the saturation (1: unchanged); from a copy of the picture, back into it, same size; alpha as it was
)" WWHD_POST_COLOR_MSL R"(
)";

static id<MTLLibrary> g_lib;
// pipelines by (target format, solid colour, blended)
static id<MTLRenderPipelineState> pipeline(MTLPixelFormat fmt, bool solid, bool blend) {
    static std::mutex mu;
    static std::map<std::tuple<int, bool, bool>, id<MTLRenderPipelineState>> cache;
    std::lock_guard<std::mutex> lk(mu);
    auto key = std::make_tuple((int)fmt, solid, blend);
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
    d.vertexFunction = [g_lib newFunctionWithName:@"present_vs"];
    d.fragmentFunction = [g_lib newFunctionWithName:solid ? @"solid_fs" : @"present_fs"];
    d.colorAttachments[0].pixelFormat = fmt;
    if (blend) {
        // overlay opacity: the encoder's blend colour alpha (solid: the colour's alpha)
        auto* a = d.colorAttachments[0];
        a.blendingEnabled = YES;
        a.sourceRGBBlendFactor = a.sourceAlphaBlendFactor = solid ? MTLBlendFactorSourceAlpha : MTLBlendFactorBlendAlpha;
        a.destinationRGBBlendFactor = a.destinationAlphaBlendFactor =
            solid ? MTLBlendFactorOneMinusSourceAlpha : MTLBlendFactorOneMinusBlendAlpha;
    }
    NSError* err = nil;
    id<MTLRenderPipelineState> p = [R.device newRenderPipelineStateWithDescriptor:d error:&err];
    if (!p) fatal("present pipeline: %s", err.localizedDescription.UTF8String);
    cache[key] = p;
    return p;
}

// FXAA before the HUD (#587; render::fxaa_before_hud, hud_layout.h): at the first layout root drawn into
// the TV picture of a frame (OP_HUD_LAYOUT) its scene is complete; it is smoothed there (copied aside, FXAA
// back into it), the open encoder ends and the HUD's draws start a new one, so the HUD and text stay sharp.
// The picture is marked (Surface::smoothedFrame): its scan is not smoothed again when shown (Screen::smoothed).
// Frames without a layout on the TV picture keep FXAA when shown. Sharpening and colour saturation (#746,
// render::post_color_active) follow FXAA there (Surface::postFrame); a picture without a layout gets them
// on its scan (color_scan, metal_main.mm copy_to_scan).
static id<MTLRenderPipelineState> filter_pipeline(MTLPixelFormat fmt, NSString* fragment) {
    static std::map<std::pair<int, bool>, id<MTLRenderPipelineState>> cache;
    const auto key = std::make_pair((int)fmt, [fragment isEqualToString:@"fxaa_fs"]);
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
    d.vertexFunction = [g_lib newFunctionWithName:@"present_vs"];
    d.fragmentFunction = [g_lib newFunctionWithName:fragment];
    d.colorAttachments[0].pixelFormat = fmt;
    NSError* err = nil;
    id<MTLRenderPipelineState> p = [R.device newRenderPipelineStateWithDescriptor:d error:&err];
    if (!p) LOG("[gfx] %s: no pipeline for format %d: %s", fragment.UTF8String, (int)fmt, err.localizedDescription.UTF8String);
    cache[key] = p;  // (nil: not tried again; FXAA stays at the present)
    return p;
}
// `tex` filtered in place by `fragment`: copied aside, drawn back (k: the fragment's buffer 0, or none)
static bool filter_in_place(id<MTLTexture> tex, NSString* fragment, const float* k, size_t kSize) {
    if (!g_lib || !(tex.usage & MTLTextureUsageRenderTarget)) return false;
    id<MTLRenderPipelineState> pipe = filter_pipeline(tex.pixelFormat, fragment);
    if (!pipe) return false;
    static id<MTLTexture> src = nil;
    if (!src || src.width != tex.width || src.height != tex.height || src.pixelFormat != tex.pixelFormat) {
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:tex.pixelFormat width:tex.width
                                                                                    height:tex.height mipmapped:NO];
        d.usage = MTLTextureUsageShaderRead;
        d.storageMode = MTLStorageModePrivate;
        src = [R.device newTextureWithDescriptor:d];
        if (!src) return false;
    }
    end_encoder();
    id<MTLBlitCommandEncoder> b = [command_buffer() blitCommandEncoder];
    [b copyFromTexture:tex sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
            sourceSize:MTLSizeMake(tex.width, tex.height, 1) toTexture:src destinationSlice:0 destinationLevel:0
     destinationOrigin:MTLOriginMake(0, 0, 0)];
    [b endEncoding];
    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = tex;
    rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;  // (every pixel is written)
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = [command_buffer() renderCommandEncoderWithDescriptor:rp];
    const float rect[4] = {0, 0, 1, 1};
    [e setRenderPipelineState:pipe];
    [e setVertexBytes:rect length:sizeof rect atIndex:0];
    [e setFragmentTexture:src atIndex:0];
    [e setFragmentSamplerState:R.linearClamp atIndex:0];
    if (k) [e setFragmentBytes:k length:kSize atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
    [e endEncoding];
    return true;
}
// SMAA (#1033, gfx/smaa.h) on `tex`, in place: copied aside, edges, blending weights, blended back into it (alpha
// kept). Its library is compiled for the picture's size (SMAA_RT_METRICS), again when that changes.
static bool smaa_in_place(id<MTLTexture> tex) {
    static int why = 0;  // (the first reasons it could not run, in the log)
    auto no = [&](const char* reason) {
        if (why++ < 3) LOG("[gfx] SMAA not applied: %s (%lux%lu format %d)", reason, (unsigned long)tex.width, (unsigned long)tex.height, (int)tex.pixelFormat);
        return false;
    };
    if (!(tex.usage & MTLTextureUsageRenderTarget)) return no("not a render target");
    const uint32_t w = (uint32_t)tex.width, h = (uint32_t)tex.height;
    static uint32_t libW = 0, libH = 0;
    static id<MTLLibrary> lib = nil;
    static bool failed = false;
    static id<MTLRenderPipelineState> edgesPipe = nil, weightsPipe = nil, blendPipe = nil;
    static MTLPixelFormat blendFormat = MTLPixelFormatInvalid;
    if (!lib || libW != w || libH != h) {
        if (failed && libW == w && libH == h) return false;
        libW = w, libH = h;
        edgesPipe = weightsPipe = blendPipe = nil;
        NSError* err = nil;
        const std::string src = smaa::msl_source(w, h);
        lib = [R.device newLibraryWithSource:[NSString stringWithUTF8String:src.c_str()] options:nil error:&err];
        failed = !lib;
        if (!lib) {
            LOG("[gfx] SMAA: shader library failed: %s", err.localizedDescription.UTF8String);
            return false;
        }
    }
    auto pipeline = [&](NSString* fragment, MTLPixelFormat fmt) -> id<MTLRenderPipelineState> {
        MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = [lib newFunctionWithName:@"smaa_vs"];
        d.fragmentFunction = [lib newFunctionWithName:fragment];
        d.colorAttachments[0].pixelFormat = fmt;
        NSError* err = nil;
        id<MTLRenderPipelineState> p = [R.device newRenderPipelineStateWithDescriptor:d error:&err];
        if (!p) LOG("[gfx] SMAA: %s: no pipeline: %s", fragment.UTF8String, err.localizedDescription.UTF8String);
        return p;
    };
    if (!edgesPipe) edgesPipe = pipeline(@"smaa_edges_fs", MTLPixelFormatRG8Unorm);
    if (!weightsPipe) weightsPipe = pipeline(@"smaa_weights_fs", MTLPixelFormatRGBA8Unorm);
    if (!blendPipe || blendFormat != tex.pixelFormat) blendPipe = pipeline(@"smaa_blend_fs", tex.pixelFormat), blendFormat = tex.pixelFormat;
    if (!edgesPipe || !weightsPipe || !blendPipe) return no("no pipeline");
    auto texture = [](__strong id<MTLTexture>& t, MTLPixelFormat fmt, NSUInteger tw, NSUInteger th, MTLTextureUsage use, MTLStorageMode mode) {
        if (t && t.width == tw && t.height == th && t.pixelFormat == fmt) return true;
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fmt width:tw height:th mipmapped:NO];
        d.usage = use;
        d.storageMode = mode;
        t = [R.device newTextureWithDescriptor:d];
        return t != nil;
    };
    static id<MTLTexture> src = nil, edges = nil, weights = nil, area = nil, search = nil;
    const MTLTextureUsage target = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    if (!texture(src, tex.pixelFormat, w, h, MTLTextureUsageShaderRead, MTLStorageModePrivate) ||
        !texture(edges, MTLPixelFormatRG8Unorm, w, h, target, MTLStorageModePrivate) ||
        !texture(weights, MTLPixelFormatRGBA8Unorm, w, h, target, MTLStorageModePrivate))
        return no("no working textures");
    if (!area) {  // (uploaded once, as they are: rows top to bottom)
        if (!texture(area, MTLPixelFormatRG8Unorm, smaa::kAreaWidth, smaa::kAreaHeight, MTLTextureUsageShaderRead, MTLStorageModeShared) ||
            !texture(search, MTLPixelFormatR8Unorm, smaa::kSearchWidth, smaa::kSearchHeight, MTLTextureUsageShaderRead, MTLStorageModeShared)) {
            area = search = nil;
            return no("no area or search texture");
        }
        [area replaceRegion:MTLRegionMake2D(0, 0, smaa::kAreaWidth, smaa::kAreaHeight) mipmapLevel:0
                  withBytes:smaa::area_texture() bytesPerRow:smaa::kAreaWidth * 2];
        [search replaceRegion:MTLRegionMake2D(0, 0, smaa::kSearchWidth, smaa::kSearchHeight) mipmapLevel:0
                    withBytes:smaa::search_texture() bytesPerRow:smaa::kSearchWidth];
    }
    end_encoder();
    id<MTLBlitCommandEncoder> b = [command_buffer() blitCommandEncoder];
    [b copyFromTexture:tex sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(w, h, 1)
             toTexture:src destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
    [b endEncoding];
    auto pass = [&](id<MTLTexture> out, id<MTLRenderPipelineState> pipe, std::initializer_list<id<MTLTexture>> in) {
        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = out;
        rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;  // (every pixel is written)
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> e = [command_buffer() renderCommandEncoderWithDescriptor:rp];
        [e setRenderPipelineState:pipe];
        NSUInteger i = 0;
        for (id<MTLTexture> t : in) [e setFragmentTexture:t atIndex:i++];
        [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
        [e endEncoding];
    };
    pass(edges, edgesPipe, {src});
    pass(weights, weightsPipe, {edges, area, search});
    pass(tex, blendPipe, {src, weights});
    return true;
}
// ---- temporal anti-aliasing (experimental, gfx/taa.h): camera-only motion vectors from the scene's depth, then
// MetalFX's temporal scaler at the picture's own size (native anti-aliasing), its result copied back into the picture
void note_camera(const uint32_t* words, uint32_t n) { taa::note_camera(words, n, R.frame); }
bool taa_available() {
    if (@available(macOS 13.0, *)) return R.device && [MTLFXTemporalScalerDescriptor supportsDevice:R.device];
    return false;
}
// the motion vectors (pixels to where each pixel was in the previous frame, RG16F): k.cur the inverse of this frame's
// jittered view-projection, k.prev the previous frame's view-projection, k.now this frame's without jitter
static const char* kTaaMotionShader = R"msl(
#include <metal_stdlib>
using namespace metal;
struct TaaK { float4x4 cur, prev, now; float2 size; float2 pad; };
struct TaaOut { float4 pos [[position]]; float2 uv; };
vertex TaaOut taa_vs(uint vid [[vertex_id]]) {
    float2 p = float2((vid << 1) & 2, vid & 2);
    TaaOut o; o.uv = p; o.pos = float4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0); return o;
}
fragment float2 taa_motion_fs(TaaOut in [[stage_in]], depth2d<float> depth [[texture(0)]], constant TaaK& k [[buffer(0)]]) {
    const float2 px = in.pos.xy;
    const float d = depth.read(uint2(px)) * 2.0 - 1.0;  // (the game's clip z: -1..1)
    const float2 ndc = float2(px.x / k.size.x * 2.0 - 1.0, 1.0 - px.y / k.size.y * 2.0);
    float4 w = k.cur * float4(ndc, d, 1.0);
    w /= w.w;
    const float4 p = k.prev * w, n = k.now * w;
    if (p.w <= 0.0 || n.w <= 0.0) return float2(0.0);
    const float2 pp = float2(p.x / p.w * 0.5 + 0.5, 0.5 - p.y / p.w * 0.5) * k.size;
    const float2 np = float2(n.x / n.w * 0.5 + 0.5, 0.5 - n.y / n.w * 0.5) * k.size;
    return pp - np;
}
)msl";
static bool taa_in_place(Surface* color, uint32_t depthBase) {
    if (@available(macOS 13.0, *)) {
        static int why = 0;
        auto no = [&](const char* reason) {
            if (why++ < 3) LOG("[gfx] temporal anti-aliasing not applied: %s", reason);
            return false;
        };
        // the scene's depth: the newest depth surface of the picture's guest size at depthBase
        Surface* depth = nullptr;
        auto range = R.surfaces.equal_range(depthBase);
        for (auto it = range.first; it != range.second; ++it) {
            Surface* c = it->second.get();
            if (!c->isDepth || !c->tex || c->width != color->width || c->height != color->height) continue;
            if (!depth || c->writeSeq > depth->writeSeq) depth = c;
        }
        id<MTLTexture> tex = color->tex;
        if (!depth || depth->tex.width != tex.width || depth->tex.height != tex.height) return no("no depth buffer of the picture's size");
        const uint32_t w = (uint32_t)tex.width, h = (uint32_t)tex.height;
        static id<MTLFXTemporalScaler> scaler = nil;
        static id<MTLTexture> motion = nil, output = nil;
        static id<MTLRenderPipelineState> motionPipe = nil;
        static uint32_t sw = 0, sh = 0;
        static MTLPixelFormat scf = MTLPixelFormatInvalid, sdf = MTLPixelFormatInvalid;
        bool reset = taa::reset(R.frame);
        if (!scaler || sw != w || sh != h || scf != tex.pixelFormat || sdf != depth->tex.pixelFormat) {
            MTLFXTemporalScalerDescriptor* d = [MTLFXTemporalScalerDescriptor new];
            d.colorTextureFormat = tex.pixelFormat;
            d.depthTextureFormat = depth->tex.pixelFormat;
            d.motionTextureFormat = MTLPixelFormatRG16Float;
            d.outputTextureFormat = tex.pixelFormat;
            d.inputWidth = d.outputWidth = w;
            d.inputHeight = d.outputHeight = h;
            scaler = [d newTemporalScalerWithDevice:R.device];
            if (!scaler) return no("MetalFX has no temporal scaler for this picture");
            MTLTextureDescriptor* t = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRG16Float width:w height:h mipmapped:NO];
            t.usage = MTLTextureUsageRenderTarget | scaler.motionTextureUsage;
            t.storageMode = MTLStorageModePrivate;
            motion = [R.device newTextureWithDescriptor:t];
            t = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:tex.pixelFormat width:w height:h mipmapped:NO];
            t.usage = scaler.outputTextureUsage;
            t.storageMode = MTLStorageModePrivate;
            output = [R.device newTextureWithDescriptor:t];
            sw = w, sh = h, scf = tex.pixelFormat, sdf = depth->tex.pixelFormat;
            reset = true;
            LOG("[gfx] temporal anti-aliasing (MetalFX): %ux%u, colour format %d, depth format %d", w, h, (int)scf, (int)sdf);
        }
        if (!motionPipe) {
            NSError* err = nil;
            id<MTLLibrary> lib = [R.device newLibraryWithSource:@(kTaaMotionShader) options:nil error:&err];
            if (!lib) return no(err.localizedDescription.UTF8String);
            MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
            d.vertexFunction = [lib newFunctionWithName:@"taa_vs"];
            d.fragmentFunction = [lib newFunctionWithName:@"taa_motion_fs"];
            d.colorAttachments[0].pixelFormat = MTLPixelFormatRG16Float;
            motionPipe = [R.device newRenderPipelineStateWithDescriptor:d error:&err];
            if (!motionPipe) return no(err.localizedDescription.UTF8String);
        }
        if (!(tex.usage & MTLTextureUsageShaderRead) || !(depth->tex.usage & MTLTextureUsageShaderRead)) return no("the picture or its depth can't be read");
        // the matrices (column major): this frame's jittered inverse, the previous frame's, this frame's
        const taa::Camera& cur = taa::current();
        const taa::Camera& prev = taa::previous().valid ? taa::previous() : cur;
        const float aspect = float(w) / float(h);
        struct { float cur[16], prev[16], now[16], size[2], pad[2]; } k{};
        float jit[16];
        taa::view_projection(cur, aspect, k.now);
        taa::view_projection(prev, aspect, k.prev);
        // the jitter as drawn: NDC x moved by 2 jx (right), y by -2 jy (the content moved down)
        std::memcpy(jit, k.now, sizeof jit);
        for (int col = 0; col < 4; col++) {
            jit[col * 4 + 0] += 2.0f * cur.jx * jit[col * 4 + 3];
            jit[col * 4 + 1] -= 2.0f * cur.jy * jit[col * 4 + 3];
        }
        if (!taa::invert(jit, k.cur)) return no("no inverse of the camera");
        k.size[0] = float(w), k.size[1] = float(h);
        end_encoder();
        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = motion;
        rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> e = [command_buffer() renderCommandEncoderWithDescriptor:rp];
        [e setRenderPipelineState:motionPipe];
        [e setFragmentTexture:depth->tex atIndex:0];
        [e setFragmentBytes:&k length:sizeof k atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
        [e endEncoding];
        // MetalFX's jitter: where the jittered sample lies seen from the reference frame, the content's move reversed
        static const float sign = getenv("WWHD_TAA_JITTER_SIGN") ? (float)atof(getenv("WWHD_TAA_JITTER_SIGN")) : -1.0f;
        scaler.colorTexture = tex;
        scaler.depthTexture = depth->tex;
        scaler.motionTexture = motion;
        scaler.outputTexture = output;
        scaler.inputContentWidth = w;
        scaler.inputContentHeight = h;
        scaler.jitterOffsetX = sign * cur.jx * float(w);
        scaler.jitterOffsetY = sign * cur.jy * float(h);
        scaler.motionVectorScaleX = scaler.motionVectorScaleY = 1.0f;
        scaler.reset = reset;
        scaler.depthReversed = NO;
        [scaler encodeToCommandBuffer:command_buffer()];
        id<MTLBlitCommandEncoder> b = [command_buffer() blitCommandEncoder];
        [b copyFromTexture:output sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(w, h, 1)
                 toTexture:tex destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
        [b endEncoding];
        static uint64_t resets = 0, frames = 0;
        frames++, resets += reset;
        if (frames <= 2 || (getenv("WWHD_TAA_LOG") && frames % 60 == 0))
            LOG("[gfx] temporal anti-aliasing: frame %llu jitter %.3f %.3f px, history %s (%llu resets in %llu frames)",
                (unsigned long long)R.frame, cur.jx * w, cur.jy * h, reset ? "reset" : "kept", (unsigned long long)resets, (unsigned long long)frames);
        return true;
    }
    return false;
}
// FXAA or SMAA (the Anti-aliasing setting, #1033) on `tex`, in place
static bool smooth_in_place(id<MTLTexture> tex) { return render::smaa() ? smaa_in_place(tex) : filter_in_place(tex, @"fxaa_fs", nullptr, 0); }
// sharpening and colour saturation on `tex` (render::post_color_active), after FXAA; `what` (a string literal)
// names the picture in the log
static bool color_in_place(id<MTLTexture> tex, const char* what) {
    const float k[2] = {post_color::sharpen_on(render::sharpen()) ? render::sharpen() : 0.0f,
                        post_color::vibrance_on(render::vibrance()) ? render::vibrance() : 1.0f};
    if (!filter_in_place(tex, @"post_color_fs", k, sizeof k)) return false;
    // logged the first time at each place and whenever the strengths change (#988)
    static const char* places[4] = {};
    bool newPlace = false;
    for (const char*& p : places) {
        if (p == what) break;
        if (!p) { p = what, newPlace = true; break; }
    }
    static float last[2] = {-1.0f, -1.0f};
    if (newPlace || k[0] != last[0] || k[1] != last[1]) {
        last[0] = k[0], last[1] = k[1];
        LOG("[gfx] sharpening %.0f%%, colour saturation %.0f%% (%s): %lux%lu format %d", k[0] * 100.0f, k[1] * 100.0f, what,
            (unsigned long)tex.width, (unsigned long)tex.height, (int)tex.pixelFormat);
    }
    return true;
}
bool color_scan(id<MTLTexture> tex, bool fxaa, const char* what) {
    const bool smoothed = fxaa && smooth_in_place(tex);
    if (render::post_color_active()) color_in_place(tex, what);
    return smoothed;
}
// Off-TV Play (#988, hud_layout.h): the GamePad scan's source (metal_main.mm copy_to_scan)
static hud_layout::Picture g_gamepadSource;
void gamepad_scan_source(uint32_t addr, uint32_t width, uint32_t height) { g_gamepadSource = {addr, width, height}; }
void hud_layout(uint32_t colorBase, uint32_t width, uint32_t height, uint32_t depthBase) {
    static uint64_t seenFrame = ~0ull, gamepadFrame = ~0ull;
    const bool taa = render::taa();
    const bool aa = render::fxaa_before_hud() || render::smaa_before_hud() || taa, color = render::post_color_active();
    if (!hud_layout::tv_picture(width, height) || !(aa || color) || !g_lib) return;
    // Off-TV Play (#988, hud_layout.h): the frame's HUD point went to the TV's "playing on the GamePad" screen; the
    // game picture shown on the GamePad gets sharpening and colour saturation at its own first layout
    const bool gamepad = seenFrame == R.frame;
    if (gamepad && (!color || gamepadFrame == R.frame || !hud_layout::on_gamepad_picture(g_gamepadSource, colorBase, width, height)))
        return;
    // the picture: the newest colour surface of that guest size at that address
    Surface* s = nullptr;
    auto range = R.surfaces.equal_range(colorBase);
    for (auto it = range.first; it != range.second; ++it) {
        Surface* c = it->second.get();
        if (c->isDepth || !c->tex || c->width != width || c->height != height || c->tex.textureType != MTLTextureType2D) continue;
        if (!s || c->writeSeq > s->writeSeq) s = c;
    }
    if (!s || s->fmt.depth || s->fmt.kind != FormatInfo::FLOAT || s->fmt.compressed || !(s->tex.usage & MTLTextureUsageRenderTarget)) return;
    if (gamepad) {
        if (s->postFrame == R.frame) return;
        gamepadFrame = R.frame;
        if (color_in_place(s->tex, "the GamePad picture, before the HUD")) s->postFrame = R.frame;
        mark_gpu_written(s);
        return;
    }
    seenFrame = R.frame;
    if (aa && (taa ? taa_in_place(s, depthBase) : smooth_in_place(s->tex))) {
        s->smoothedFrame = R.frame;
        static int logged = 0;
        if (logged < 2) {
            logged++;
            LOG("[gfx] %s before the HUD: TV picture %08X %ux%u (%lux%lu) format %d", render::smaa() ? "SMAA" : "FXAA", s->addr, s->width, s->height,
                (unsigned long)s->tex.width, (unsigned long)s->tex.height, (int)s->tex.pixelFormat);
        }
    }
    if (color && color_in_place(s->tex, "before the HUD")) s->postFrame = R.frame;
    mark_gpu_written(s);
}

static void create_present_pipeline() {
    NSError* err = nil;
    g_lib = [R.device newLibraryWithSource:[NSString stringWithUTF8String:kPresentShader] options:nil error:&err];
    if (!g_lib) fatal("present shader: %s", err.localizedDescription.UTF8String);
    R.presentPipeline = pipeline(MTLPixelFormatBGRA8Unorm, false, false);
    R.presentPipelineSRGB = pipeline(MTLPixelFormatBGRA8Unorm_sRGB, false, false);
    MTLSamplerDescriptor* sd = [MTLSamplerDescriptor new];
    sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear;
    sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
    R.linearClamp = [R.device newSamplerStateWithDescriptor:sd];
}

// keyboard events and controller polling, after AppKit/window setup (once)
void display_start_input() {
    static bool done = false;
    if (done) return;
    done = true;
    input::init();
}

// Metal renderer start-up (metal_main.mm)
void display_init() {
    create_windows();
    attach_metal_layers();
    display_start_input();
    create_present_pipeline();
    remote_video::load_boot_image(config::game_dir + "/meta/bootDrcTex.tga");  // (the iPhone GamePad's background)
}

// Vulkan renderer start-up (gfx/vulkan/backend_table.cpp): windows, then a layer per view for its
// VK_EXT_metal_surface; display_detach() takes them away again if Vulkan cannot start
void display_create_windows() { create_windows(); }
void display_attach_vulkan(void** tv, void** drc) {
    *tv = (__bridge void*)attach_layer(0);
    *drc = (__bridge void*)attach_layer(1);
}
// after the Vulkan renderer started: windows that are never shown get no presentation
void display_vulkan_started() {
#ifdef WWHD_HAS_VULKAN
    if (!gfx::hidden::mode().presents())
        for (int i = 0; i < 2; i++) gfxvk::screen_changed(i, false);
    else if (hidden_windows())  // proof runs (WWHD_TEST_PRESENT_HIDDEN): the hidden TV window presents
        gfxvk::screen_changed(0, true);
#endif
}
void display_detach() {
    for (int i = 0; i < 2; i++) {
        if (g_windows[i]) [g_windows[i].contentView setLayer:nil];
        g_layers[i] = nil;
    }
}

// the main thread's event loop, for either renderer
void run_appkit_loop() {
    // orderly exit (Quit, Cmd+Q): the renderer writes its caches (Vulkan pipeline / SPIR-V caches)
    [[NSNotificationCenter defaultCenter] addObserverForName:NSApplicationWillTerminateNotification object:nil queue:nil
                                                  usingBlock:^(NSNotification*) {
        input::shutdown_rumble();
        ss::save_last_session(1500);  // the "Last session" state (a few KB; skipped outside gameplay)
        render::shutdown();
        // leave without running static destructors: the GX2 render thread and the game threads may
        // still be using them (exit() here crashed in the renderer's caches, Metal and Vulkan alike)
        fflush(stdout);
        log_flush();
        fflush(stderr);
        std::_Exit(0);
    }];
    // test runs: WWHD_EXIT_AT_FRAME=n quits (orderly) once the renderer reached frame n
    if (const char* e = getenv("WWHD_EXIT_AT_FRAME")) {
        uint64_t at = strtoull(e, nullptr, 10);
        if (at)
            [NSTimer scheduledTimerWithTimeInterval:0.1 repeats:YES block:^(NSTimer* t) {
                if (render::frame_count() < at) return;
                [t invalidate];
                LOG("[display] WWHD_EXIT_AT_FRAME: quitting at frame %llu", (unsigned long long)render::frame_count());
                [NSApp terminate:nil];
            }];
    }
    // D-sweep (WWHD_DSWEEP_EXIT): quits (orderly, caches saved) once the sweep is done
    if (getenv("WWHD_DSWEEP_EXIT"))
        [NSTimer scheduledTimerWithTimeInterval:0.25 repeats:YES block:^(NSTimer* t) {
            if (!dsweep::exit_requested()) return;
            [t invalidate];
            LOG("[display] D-sweep done: quitting");
            [NSApp terminate:nil];
        }];
    // test runs: WWHD_TEST_RENDERER_SWITCH=frame:metal|vulkan does what Graphics > Renderer > Restart Now does
    if (const char* e = getenv("WWHD_TEST_RENDERER_SWITCH")) {
        uint64_t at = strtoull(e, nullptr, 10);
        const char* c = strchr(e, ':');
        render::Api a = c && !strcasecmp(c + 1, "vulkan") ? render::Api::Vulkan : render::Api::Metal;
        [NSTimer scheduledTimerWithTimeInterval:0.1 repeats:YES block:^(NSTimer* t) {
            if (render::frame_count() < at) return;
            [t invalidate];
            LOG("[display] test: renderer %s, restart at frame %llu", render::api_name(a), (unsigned long long)render::frame_count());
            unsetenv("WWHD_TEST_RENDERER_SWITCH");  // once
            render::set_preferred(a);
            render::restart();
        }];
    }
    [NSApp run];
}

// a message on the TV window that does not stop the game (renderer fallback); test runs only log it
void show_startup_notice(const std::string& title, const std::string& text) {
    LOG("[display] %s: %s", title.c_str(), text.c_str());
    if (getenv("WWHD_NO_HOST_INPUT")) return;
    NSString* t = @(title.c_str()), *m = @(text.c_str());
    dispatch_async(dispatch_get_main_queue(), ^{
        NSAlert* a = [NSAlert new];
        a.messageText = t;
        a.informativeText = m;
        a.alertStyle = NSAlertStyleWarning;
        [a addButtonWithTitle:@"OK"];
        if (g_tv_window) [a beginSheetModalForWindow:g_tv_window completionHandler:nil];
        else [a runModal];
    });
}

// ---------------------------------------------------------------- composition
static bool is_srgb(MTLPixelFormat f) { return f == MTLPixelFormatBGRA8Unorm_sRGB || f == MTLPixelFormatRGBA8Unorm_sRGB; }

// draw `tex` into the target rectangle (pixels); src_linear: the image holds linear values (sRGB scan buffer)
// dyn: the picture's dynamic resolution factor (Screen::dyn; below 1: always scaled filtered, as the Vulkan
// presentation: integer scaling becomes smooth, sharp scaling takes its sharpness from the full size)
// smoothed: the picture's scene was smoothed at its HUD point already (FXAA before the HUD): no FXAA here
static void draw_image(id<MTLRenderCommandEncoder> e, MTLPixelFormat fmt, float dw, float dh, id<MTLTexture> tex,
                       bool src_linear, Box b, float alpha, float dyn = 1.0f, bool smoothed = false) {
    if (!tex || b.w <= 0 || b.h <= 0) return;
    float rect[4] = {b.x / dw, b.y / dh, b.w / dw, b.h / dh};
    bool blend = alpha < 0.999f;
    [e setRenderPipelineState:pipeline(fmt, false, blend)];
    if (blend) [e setBlendColorRed:0 green:0 blue:0 alpha:alpha];
    struct { int aa, conv; float sharp, foot; } p;
    p.aa = fxaa_enabled() && !smoothed ? 1 : 0;
    bool dst_linear = is_srgb(fmt);
    p.conv = src_linear == dst_linear ? 0 : dst_linear ? 1 : 2;
    float scale = std::min(b.w / tex.width, b.h / tex.height);  // target pixels per source texel
    int filter = g_filter;
    float sharpScale = scale;
    if (dyn < 1.0f) {
        if (filter == kInteger) filter = kSmooth;
        else if (filter == kSharp) sharpScale = std::min(b.w / (tex.width / dyn), b.h / (tex.height / dyn));
    }
    p.sharp = filter == kSmooth || sharpScale <= 1.0f ? 1.0f : filter == kSharp ? sharpScale : 1e4f;
    p.foot = scale < 1.0f ? 1.0f / scale : 1.0f;
    [e setVertexBytes:rect length:sizeof rect atIndex:0];
    [e setFragmentTexture:tex atIndex:0];
    [e setFragmentBytes:&p length:sizeof p atIndex:0];
    [e setFragmentSamplerState:R.linearClamp atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
}

static void draw_solid(id<MTLRenderCommandEncoder> e, MTLPixelFormat fmt, float dw, float dh, Box b, const float rgba[4]) {
    float rect[4] = {b.x / dw, b.y / dh, b.w / dw, b.h / dh};
    [e setRenderPipelineState:pipeline(fmt, true, true)];
    [e setVertexBytes:rect length:sizeof rect atIndex:0];
    [e setFragmentBytes:rgba length:16 atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
}

// this frame's settings overlay (null: nothing shown)
static ImDrawData* g_overlay_draw = nullptr;
static void overlay_metal_init() { ImGui_ImplMetal_Init(R.device); }

// the TV window's picture: TV image scaled to fit, GamePad overlay on top
static void compose_tv(id<MTLTexture> target, const Layout& L) {
    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = target;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = [command_buffer() renderCommandEncoderWithDescriptor:rp];
    float dw = target.width, dh = target.height;
    MTLPixelFormat fmt = target.pixelFormat;
    draw_image(e, fmt, dw, dh, R.tv.tex, R.tv.srgb, L.tv, 1.0f, R.tv.dyn, R.tv.smoothed);
    if (L.pip_on && R.drc.tex) {
        float op = L.drc_only ? 1.0f : g_pip_opacity.load(), bw = std::max(1.0f, roundf(L.pip.w / 200.0f));
        float frame[4] = {0, 0, 0, 0.6f * op};
        draw_solid(e, fmt, dw, dh, {L.pip.x - bw, L.pip.y - bw, L.pip.w + 2 * bw, L.pip.h + 2 * bw}, frame);
        if (L.drc_only)
            gamepad_draw_bars(R.device, e, fmt, unsigned(dw), unsigned(dh), {0,0,dw,dh},
                             {L.pip.x,L.pip.y,L.pip.w,L.pip.h}, R.drc.tex, R.drc.backdrop, R.drc.srgb, op);
        draw_image(e, fmt, dw, dh, R.drc.tex, R.drc.srgb, L.pip, op, R.drc.dyn);
        if(auto* draw=overlay::guesthud::gamepad_region(dw,dh,L.pip.x,L.pip.y,L.pip.w,L.pip.h,op)) {
            if(is_srgb(fmt))overlay::linearize_colors(draw,true);
            ImGui_ImplMetal_NewFrame(rp);
            ImGui_ImplMetal_RenderDrawData(draw,command_buffer(),e);
        }
    }
    // settings overlay (overlay/overlay.h) on top: Dear ImGui's Metal backend in the same pass
    if (g_overlay_draw) {
        if (is_srgb(fmt)) overlay::linearize_colors(g_overlay_draw);
        ImGui_ImplMetal_NewFrame(rp);
        ImGui_ImplMetal_RenderDrawData(g_overlay_draw, command_buffer(), e);
    }
    [e endEncoding];
}

static void compose_drc(id<MTLTexture> target) {
    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = target;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = [command_buffer() renderCommandEncoderWithDescriptor:rp];
    Layout L = layout(target.width, target.height, nominal_w(R.drc), nominal_h(R.drc), 0, 0, false);
    gamepad_draw_bars(R.device,e,target.pixelFormat,unsigned(target.width),unsigned(target.height),
                     {0,0,float(target.width),float(target.height)}, {L.tv.x,L.tv.y,L.tv.w,L.tv.h},
                     R.drc.tex,R.drc.backdrop,R.drc.srgb,1);
    draw_image(e, target.pixelFormat, target.width, target.height, R.drc.tex, R.drc.srgb, L.tv, 1.0f, R.drc.dyn);
    if (auto* draw = overlay::guesthud::gamepad_region(target.width,target.height,L.tv.x,L.tv.y,L.tv.w,L.tv.h,1)) {
        if (is_srgb(target.pixelFormat)) overlay::linearize_colors(draw, true);
        ImGui_ImplMetal_NewFrame(rp);
        ImGui_ImplMetal_RenderDrawData(draw, command_buffer(), e);
    }
    [e endEncoding];
}

// ---------------------------------------------------------------- present
static id<MTLTexture> offscreen(NSUInteger w, NSUInteger h, bool srgb) {
    MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:srgb ? MTLPixelFormatRGBA8Unorm_sRGB : MTLPixelFormatRGBA8Unorm
                                                                                 width:w height:h mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    d.storageMode = MTLStorageModePrivate;
    return [R.device newTextureWithDescriptor:d];
}

// Even frame delivery on Metal (interp::frame_interval_ns, render::set_present_interval; 90 fps on every platform,
// other rates with WWHD_INTERP_EVEN_PACING=1): the game flips 90 fps frames on the 120 fps virtual vsync (8.3, 8.3
// and 16.7 ms apart); the TV drawable is presented at least the frame interval after the previous one
// (presentDrawable:afterMinimumDuration:), so a variable-refresh screen (one the player says has it) shows them 11.1 ms
// apart. On a fixed screen
// faster than the frames (180 Hz) half a refresh less, so the present lands on the refresh at the interval; on one
// at the frame rate (90 Hz) or slower its vsync paces them already. Render thread.
static std::atomic<uint32_t> g_tv_present_interval{0};
void set_present_interval(uint32_t ns, bool) { g_tv_present_interval.store(ns, std::memory_order_relaxed); }
static double tv_minimum_duration() {
    const uint32_t ns = g_tv_present_interval.load(std::memory_order_relaxed);
    if (!ns || present_observer::enabled()) return 0;
    const double interval = ns / 1e9;
    if (interp::display_vrr()) return interval;
    const int hz = interp::display_hz();
    if (hz <= 0 || 1.0 / hz > interval * 0.9) return 0;
    return interval - 0.5 / hz;
}
// WWHD_INTERP_PASS_STATS=1 / WWHD_LOG_FLIP_PACING=1: every 5 s the TV frames' intervals on screen (MTLDrawable
// presentedTime): mean, spread and a histogram, for checking 90 fps on a ProMotion screen (11.1 ms each)
static void note_tv_present(id<CAMetalDrawable> drawable, double minimum) {
    static const bool on = getenv("WWHD_INTERP_PASS_STATS") || getenv("WWHD_LOG_FLIP_PACING");
    if (!on) return;
    [drawable addPresentedHandler:^(id<MTLDrawable> d) {
        static std::mutex mu;
        static double last = 0, start = 0, sum = 0, sum2 = 0, lo = 1e9, hi = 0;
        static unsigned n = 0, missed = 0, buckets[6] = {};  // <7, <10, <12.5, <15, <20, >=20 ms
        const double t = d.presentedTime;
        std::lock_guard<std::mutex> lk(mu);
        if (t <= 0) {
            missed++;
            return;
        }
        if (last > 0 && t > last) {
            const double ms = (t - last) * 1e3;
            sum += ms, sum2 += ms * ms, lo = std::min(lo, ms), hi = std::max(hi, ms), n++;
            buckets[ms < 7 ? 0 : ms < 10 ? 1 : ms < 12.5 ? 2 : ms < 15 ? 3 : ms < 20 ? 4 : 5]++;
        }
        last = t;
        if (start <= 0) start = t;
        if (t - start >= 5 && n) {
            const double mean = sum / n, sd = std::sqrt(std::max(0.0, sum2 / n - mean * mean));
            LOG("[display] TV presents on screen: %.1f/s, interval mean %.2f ms, sd %.2f, %.2f-%.2f ms; <7 %u, 7-10 %u, "
                "10-12.5 %u, 12.5-15 %u, 15-20 %u, >=20 %u; not shown %u (minimum duration %.2f ms, %d Hz%s)",
                n / (t - start), mean, sd, lo, hi, buckets[0], buckets[1], buckets[2], buckets[3], buckets[4], buckets[5], missed,
                minimum * 1e3, interp::display_hz(), interp::display_vrr() ? ", VRR" : "");
            start = t, sum = sum2 = 0, lo = 1e9, hi = 0, n = missed = 0;
            for (unsigned& b : buckets) b = 0;
        }
    }];
}

static void present_to_layer(Screen& scr, void (^draw)(id<MTLTexture>)) {
    if (!scr.layer || !scr.tex) return;
    MTLPixelFormat want = scr.srgb ? MTLPixelFormatBGRA8Unorm_sRGB : MTLPixelFormatBGRA8Unorm;
    if (scr.layer.pixelFormat != want) scr.layer.pixelFormat = want;
    // Fast Forward retains the accelerated guest-vsync schedule, but must not also
    // wait for the physical display (90/120 logic frames/s on a 60 Hz display).
    const bool sync = !gx2::uncapped() && !mods::fast_forward_active();
    if (scr.layer.displaySyncEnabled != sync) {
        scr.layer.displaySyncEnabled = sync;
        if (&scr == &R.tv) interp::set_present_vsync(sync);
    }
    id<CAMetalDrawable> drawable = nil;
    if (scr.visible) {
        const uint64_t t0 = rprof::enabled() ? rprof::now_ns() : 0;
        drawable = [scr.layer nextDrawable];
        if (t0) rprof::add_wait(rprof::kWaitAcquire, rprof::now_ns() - t0);
    }
    if (!drawable) return;
    draw(drawable.texture);
    const double minimum = &scr == &R.tv && sync ? tv_minimum_duration() : 0;
    if (&scr == &R.tv) note_tv_present(drawable, minimum);
    // debug WWHD_METAL_EVEN_PRESENT=0 (plain presents), 1 (afterMinimumDuration, the default), 2 (atTime: the previous
    // present + the interval)
    static const int how = [] { const char* e = getenv("WWHD_METAL_EVEN_PRESENT"); return e && *e ? atoi(e) : 1; }();
    static double lastAt = 0;
    if (minimum > 0 && how == 2) {
        const double now = CACurrentMediaTime(), at = std::max(now, lastAt + minimum);
        lastAt = at;
        [command_buffer() presentDrawable:drawable atTime:at];
    } else if (minimum > 0 && how == 1) [command_buffer() presentDrawable:drawable afterMinimumDuration:minimum];
    else [command_buffer() presentDrawable:drawable];
}

// Screenshot (screenshot.h): the picture at its own size, drawn as compose_tv draws it (FXAA, sRGB
// encoding) into an 8-bit image of the window's pixel format (its pipelines exist already) without the
// settings overlay, copied to a shared buffer in this frame's command buffer; the completion handler
// hands the buffer to the encoding thread (no wait here)
static void screenshot_screen(Screen& scr, const std::string& path, bool tv) {
    const NSUInteger w = scr.tex.width, h = scr.tex.height;
    // the TV window's pixel format for both pictures: its pipelines exist (the GamePad window's do not
    // while the GamePad picture is only shown as the overlay)
    const MTLPixelFormat pf = R.tv.layer ? R.tv.layer.pixelFormat : MTLPixelFormatRGBA8Unorm;
    const bool bgra = pf == MTLPixelFormatBGRA8Unorm || pf == MTLPixelFormatBGRA8Unorm_sRGB;
    MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:
                                   bgra || pf == MTLPixelFormatRGBA8Unorm_sRGB ? pf : MTLPixelFormatRGBA8Unorm
                                                                         width:w height:h mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    d.storageMode = MTLStorageModePrivate;
    id<MTLTexture> t = [R.device newTextureWithDescriptor:d];
    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = t;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = [command_buffer() renderCommandEncoderWithDescriptor:rp];
    draw_image(e, t.pixelFormat, w, h, scr.tex, scr.srgb, Box{0, 0, (float)w, (float)h}, 1.0f, scr.dyn, scr.smoothed);
    [e endEncoding];
    id<MTLBuffer> buf = [R.device newBufferWithLength:w * h * 4 options:MTLResourceStorageModeShared];
    id<MTLBlitCommandEncoder> b = [command_buffer() blitCommandEncoder];
    [b copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(w, h, 1)
              toBuffer:buf destinationOffset:0 destinationBytesPerRow:w * 4 destinationBytesPerImage:w * h * 4];
    [b endEncoding];
    const uint64_t frame = R.frame;
    const std::string file = path;
    [command_buffer() addCompletedHandler:^(id<MTLCommandBuffer> cb) {
        const bool ok = cb.status == MTLCommandBufferStatusCompleted;
        std::shared_ptr<const void> owner(nullptr, [buf](const void*) {});  // keeps the buffer until written
        screenshot::write_async(file, (uint32_t)w, (uint32_t)h, w * 4, ok ? (const uint8_t*)buf.contents : nullptr, owner, frame, tv,
                                bgra);
    }];
}
static void take_screenshot(const PresentPlan& P) {
    std::string tvPath, drcPath;
    if (!R.tv.tex || !screenshot::take(R.frame, tvPath, drcPath)) return;
    const CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent();
    screenshot_screen(R.tv, tvPath, true);
    // the GamePad picture while it is shown (GamePad window, picture-in-picture, GamePad only)
    if (!drcPath.empty() && R.drc.tex && (P.drc_window || P.pip_on || P.drc_only)) {
        screenshot_screen(R.drc, drcPath, false);
    } else if (!drcPath.empty()) {
        LOG("[screenshot] GamePad picture not shown: only the TV picture saved");
        screenshot::write_async(drcPath, 0, 0, 0, nullptr, nullptr, R.frame, false);
    }
    LOG("[screenshot] frame %llu: recorded in %.2f ms (render thread)", (unsigned long long)R.frame, (CFAbsoluteTimeGetCurrent() - t0) * 1000.0);
}

// Metal, called from swap(): compose and present the TV window (with the GamePad overlay) and the GamePad window
void present_screens() {
    // the iPhone GamePad picture's time: remote_pad::clock_ns's clock (not its header: this file is one of the
    // inputs of the prepared shaders' identity, cmake/pipeline_identity_inputs.txt)
    const uint64_t present_ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
    CGSize ls = R.tv.layer ? R.tv.layer.drawableSize : CGSizeMake(0, 0);
    PresentPlan P = display_plan(R.tv.tex != nil, nominal_w(R.tv), nominal_h(R.tv), R.drc.tex != nil, nominal_w(R.drc), nominal_h(R.drc),
                                 ls.width, ls.height, R.frame);
    bool backdropNeeded = false;
    if (P.drc_only && P.pip_on && R.drc.tex && R.tv.layer && R.tv.visible) {
        if (P.sim) {
            const auto actual = layout(ls.width,ls.height,nominal_w(R.tv),nominal_h(R.tv),
                                       nominal_w(R.drc),nominal_h(R.drc),P.pip_wanted,P.drc_only);
            backdropNeeded = gamepad_backdrop::has_bars(ls.width,ls.height,
                {actual.pip.x,actual.pip.y,actual.pip.w,actual.pip.h});
        } else backdropNeeded = gamepad_backdrop::has_bars(P.dw,P.dh,{P.pip.x,P.pip.y,P.pip.w,P.pip.h});
    }
    if (P.drc_window && R.drc.tex && R.drc.layer && R.drc.visible) {
        const CGSize size = R.drc.layer.drawableSize;
        const auto drcLayout = layout(size.width,size.height,nominal_w(R.drc),nominal_h(R.drc),0,0,false);
        backdropNeeded |= gamepad_backdrop::has_bars(size.width,size.height,
            {drcLayout.tv.x,drcLayout.tv.y,drcLayout.tv.w,drcLayout.tv.h});
    }
    gamepad_backdrop::set_capture_requested(gamepad_backdrop::enabled.load(std::memory_order_relaxed) && backdropNeeded);
    Layout L;
    L.tv = P.tv;
    L.pip = P.pip;
    L.pip_on = P.pip_on;
    L.drc_only = P.drc_only;
    L.scale = P.scale;
    float dw = P.dw, dh = P.dh;
    bool pip = P.pip_wanted, drc_only = P.drc_only;
    Box game_box;
    const bool game_shown = game_picture_box(P, &game_box);
    overlay::guesthud::set_regions(P.tv.x,P.tv.y,P.tv.w,P.tv.h,!P.drc_only,game_box.x,game_box.y,game_box.w,game_box.h,game_shown);
    g_overlay_draw = overlay::frame(dw, dh, overlay_metal_init);  // settings overlay, drawn by compose_tv
    // The iPhone GamePad's screen (remote_video.h), the same picture whatever the GamePad screen mode here,
    // before anything for the windows and in a command buffer of its own: the encoder starts as soon as
    // it is drawn, not after the TV's composition and its wait for a drawable.
    if (R.drc.tex)
        if (id<MTLTexture> t = remote_video::begin_frame(R.device, R.drc.srgb, nominal_w(R.drc), nominal_h(R.drc))) {
            flush();  // the frame so far (the GamePad picture among it)
            compose_drc(t);
            remote_video::end_frame(command_buffer(), present_ns);
            flush();
        }
    // Hidden test-only composition: one reused GPU target, no drawable/readback/disk.
    // Like Metal's other resources this target is process-lifetime; replace on device/format change.
    const auto& diagnostic=headless_compose::policy();
    if(diagnostic.enabled()&&R.tv.tex) {
        static id<MTLTexture> target=nil;
        static headless_compose::Counter counter;
        counter.require_capacity(diagnostic);
        if(dw!=headless_compose::width||dh!=headless_compose::height)
            exception_report::raise("headless composition diagnostic requires WWHD_SIM_SCREEN=1280x720");
        const auto format=R.tv.srgb?MTLPixelFormatRGBA8Unorm_sRGB:MTLPixelFormatRGBA8Unorm;
        if(!target||target.device!=R.device||target.pixelFormat!=format)
            target=offscreen(headless_compose::width,headless_compose::height,R.tv.srgb);
        if(!target)exception_report::raise("headless Metal composition target allocation failed");
        compose_tv(target,L);
        unsigned commands=0;
        if(g_overlay_draw)for(const auto* list:g_overlay_draw->CmdLists)commands+=list->CmdBuffer.Size;
        const unsigned vertices=g_overlay_draw?g_overlay_draw->TotalVtxCount:0,indices=g_overlay_draw?g_overlay_draw->TotalIdxCount:0;
        if(counter.encoded(diagnostic,vertices,indices,commands))
            LOG("[headless-compose] Metal encoded_frames=%u last_vertices=%u last_indices=%u last_commands=%u total_vertices=%llu total_indices=%llu total_commands=%llu",counter.frames,vertices,indices,commands,
                (unsigned long long)counter.vertices,(unsigned long long)counter.indices,(unsigned long long)counter.commands);
    }
    take_screenshot(P);
    if (P.sim) {
        present_to_layer(R.tv, ^(id<MTLTexture> t) {
            CGSize ds = R.tv.layer.drawableSize;
            compose_tv(t, layout(ds.width, ds.height, nominal_w(R.tv), nominal_h(R.tv), nominal_w(R.drc), nominal_h(R.drc), pip, drc_only));
        });
    } else {
        present_to_layer(R.tv, ^(id<MTLTexture> t) { compose_tv(t, L); });
    }
    bool drc_win = P.drc_window;
    if (drc_win) present_to_layer(R.drc, ^(id<MTLTexture> t) { compose_drc(t); });

    for (auto& path : display_take_present_dumps()) {
        if (!R.tv.tex || dw < 1 || dh < 1) continue;
        id<MTLTexture> t = offscreen((NSUInteger)dw, (NSUInteger)dh, R.tv.srgb);
        compose_tv(t, L);
        dump_texture(t, path.c_str(), true, false);
        if (drc_win && R.drc.tex && R.drc.layer) {
            CGSize ds = R.drc.layer.drawableSize;
            id<MTLTexture> d = offscreen((NSUInteger)ds.width, (NSUInteger)ds.height, R.drc.srgb);
            compose_drc(d);
            std::string p = path;
            size_t dot = p.rfind(".png");
            p.insert(dot == std::string::npos ? p.size() : dot, "_drc");
            dump_texture(d, p.c_str(), true, false);
        }
        display_log_present_dump(path, P, nominal_w(R.tv), nominal_h(R.tv));
    }
}

// settings overlay (overlay_appkit.mm): the Display menu's options
int display_filter() { return g_filter; }
void display_set_filter(int f) {
    g_filter = std::clamp(f, 0, 2);
    save_options();
}
int display_drc_mode() { return g_mode; }
// settings overlay: the Display menu's picture-in-picture choices
void display_set_pip(int anchor, float size, float opacity) {
    g_pip_anchor = std::clamp(anchor, 0, int(kPipCustom));
    g_pip_size = pip_clamp_size(size);
    g_pip_opacity = pip_clamp_opacity(opacity);
    save_options();
}
void display_set_tv_fullscreen(bool on) {
    if (g_tv_window && is_fullscreen(g_tv_window) != on) [g_tv_window toggleFullScreen:nil];
}
// ---------------------------------------------------------------- "Play on this computer" (mods/coop_local.cpp)
// every screen's area with y downwards from the first screen's top (below a notch; the menu bar and Dock hide)
static std::vector<local_coop::Rect> screen_areas() {
    std::vector<local_coop::Rect> out;
    const CGFloat top = NSMaxY(NSScreen.screens.firstObject.frame);
    for (NSScreen* s in NSScreen.screens) {
        const NSRect f = s.frame;
        CGFloat notch = 0;
        if (@available(macOS 12.0, *)) notch = s.safeAreaInsets.top;
        out.push_back({(int)NSMinX(f), (int)(top - NSMaxY(f) + notch), (int)NSWidth(f), (int)(NSHeight(f) - notch)});
    }
    return out;
}
int display_screen_count() { return (int)NSScreen.screens.count; }
int display_window_screen() {
    const NSUInteger i = g_tv_window.screen ? [NSScreen.screens indexOfObject:g_tv_window.screen] : NSNotFound;
    return i == NSNotFound ? 0 : (int)i;
}
void display_split_window(int layout, int slot, int screen) {
    NSWindow* win = g_tv_window;
    if (!win) return;
    static NSRect back;
    static NSWindowStyleMask style;
    static bool was_full = false;
    const bool test = getenv("WWHD_NO_HOST_INPUT") != nullptr;
    if (layout < 0) {
        if (!g_split) return;
        win.styleMask = style;
        [win setFrame:back display:YES];
        g_split = false;
        if (!test) NSApp.presentationOptions = NSApplicationPresentationDefault;
        if (was_full) [win toggleFullScreen:nil];
        return;
    }
    if (is_fullscreen(win)) {  // leave it first
        was_full = true;
        [win toggleFullScreen:nil];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.5 * NSEC_PER_SEC)), dispatch_get_main_queue(),
                       ^{ if (!is_fullscreen(g_tv_window)) display_split_window(layout, slot, screen); });
        return;
    }
    const local_coop::Rect r = local_coop::place(layout, slot, screen, screen_areas());
    if (r.w <= 0) return;
    if (!g_split) back = win.frame, style = win.styleMask;
    g_split = true;
    win.styleMask = NSWindowStyleMaskBorderless | NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable;
    if (!test) NSApp.presentationOptions = NSApplicationPresentationAutoHideDock | NSApplicationPresentationAutoHideMenuBar;
    const CGFloat top = NSMaxY(NSScreen.screens.firstObject.frame);
    [win setFrame:NSMakeRect(r.x, top - r.y - r.h, r.w, r.h) display:YES];
    LOG("[display] window at %d,%d %dx%d (play on this computer)", r.x, r.y, r.w, r.h);
}
void display_set_drc_mode_for_session(int m) {
    display_set_mode(m);
    apply_drc_window();
}

void* display_tv_window() { return (__bridge void*)g_tv_window; }

// mouse camera (mods/mouse.mm): a click that is a GamePad touch (gamepad_click_hit), or in One screen's Off-TV
// Play a talk's (WWTvView mouseDown hands it there first, touch_talk.h), is not a capture
bool drc_overlay_hit(void* window, double wx, double wy) {
    NSWindow* w = (__bridge NSWindow*)window;
    if (!w || w != g_tv_window) return false;
    NSView* v = w.contentView;
    NSPoint p = [v convertPoint:NSMakePoint(wx, wy) fromView:nil];
    NSSize sz = v.bounds.size;
    if (sz.width <= 0 || sz.height <= 0) return false;
    const float nx = p.x / sz.width, ny = 1.0f - p.y / sz.height;
    float tx, ty, aspect;
    if (gamepad_click_hit(nx, ny, &tx, &ty, mods::mouse_camera())) return true;
    return g_one_screen_off_tv.load() && tv_pointer::wanted(tv_pointer::kOwnerTalk) &&
           tv_pointer::picture_takes_click(tv_pointer::left_button_bound(), mods::mouse_camera()) && game_picture_hit(nx, ny, &tx, &ty, &aspect);
}

// ---------------------------------------------------------------- Display menu
}  // namespace gfx

@interface WWDisplayMenu : NSObject <NSMenuItemValidation, NSMenuDelegate>
@end
@implementation WWDisplayMenu
- (void)fullScreen:(NSMenuItem*)item { [gfx::g_tv_window toggleFullScreen:nil]; }
- (void)setFilter:(NSMenuItem*)item { gfx::g_filter = (int)item.tag; gfx::save_options(); }
- (void)setMode:(NSMenuItem*)item { gfx::set_drc_mode((int)item.tag); }
- (void)toggleDrc:(NSMenuItem*)item { gfx::toggle_drc_screen(); }
- (void)toggleSongList:(NSMenuItem*)item { gfx::auto_pip_options::set_option(!gfx::g_auto_song_list); }
- (void)setAnchor:(NSMenuItem*)item { gfx::g_pip_anchor = (int)item.tag; gfx::save_options(); }
- (void)setSize:(NSMenuItem*)item { gfx::g_pip_size = gfx::pip_clamp_size(item.tag / 100.0f); gfx::save_options(); }
- (void)setOpacity:(NSMenuItem*)item { gfx::g_pip_opacity = gfx::pip_clamp_opacity(item.tag / 100.0f); gfx::save_options(); }
- (void)drcScreen:(NSMenuItem*)item {
    NSArray<NSScreen*>* s = NSScreen.screens;
    if (item.tag < 0 || item.tag >= (NSInteger)s.count) return;
    if (gfx::g_mode != gfx::kDrcWindow) gfx::set_drc_mode(gfx::kDrcWindow);
    gfx::show_drc_window(true);
    if (gfx::is_fullscreen(gfx::g_drc_window)) [gfx::g_drc_window toggleFullScreen:nil];
    else gfx::move_drc_to_screen(s[item.tag]);
}
- (void)drcFullScreen:(NSMenuItem*)item {
    if (!gfx::g_drc_window) return;
    if (gfx::g_mode != gfx::kDrcWindow) gfx::set_drc_mode(gfx::kDrcWindow);
    gfx::show_drc_window(true);
    [gfx::g_drc_window toggleFullScreen:nil];
}
- (void)menuNeedsUpdate:(NSMenu*)m {
    [m removeAllItems];
    NSArray<NSScreen*>* s = NSScreen.screens;
    for (NSUInteger i = 0; i < s.count; i++) {
        NSString* t = [NSString stringWithFormat:@"%@%@", s[i].localizedName, s[i] == gfx::g_tv_window.screen ? @" (TV window)" : @""];
        NSMenuItem* it = [m addItemWithTitle:t action:@selector(drcScreen:) keyEquivalent:@""];
        it.target = self;
        it.tag = (NSInteger)i;
    }
}
- (BOOL)validateMenuItem:(NSMenuItem*)item {
    auto on = [&](bool b) { item.state = b ? NSControlStateValueOn : NSControlStateValueOff; };
    SEL a = item.action;
    if (a == @selector(fullScreen:)) item.title = gfx::tv_fullscreen() ? @"Exit Full Screen" : @"Enter Full Screen";
    if (a == @selector(setFilter:)) on(gfx::g_filter == item.tag);
    if (a == @selector(setMode:)) {
        on(gfx::g_mode == item.tag);
        if (item.tag == gfx::kDrcWindow) return gfx::g_drc_window != nil;
    }
    if (a == @selector(toggleDrc:)) {
        item.title = gfx::g_mode == gfx::kDrcAuto ? @"Pin GamePad Picture-in-Picture" : @"Show GamePad Screen";
        on(gfx::drc_window_shown());
        return gfx::g_mode != gfx::kDrcOff && gfx::drc_window_available();
    }
    if (a == @selector(toggleSongList:)) {  // #694: Automatic only
        on(gfx::g_auto_song_list);
        return gfx::g_mode == gfx::kDrcAuto;
    }
    if (a == @selector(setAnchor:)) on(gfx::g_pip_anchor == item.tag);
    if (a == @selector(setSize:)) on(fabsf(gfx::g_pip_size * 100 - item.tag) < 0.5f);
    if (a == @selector(setOpacity:)) on(fabsf(gfx::g_pip_opacity * 100 - item.tag) < 0.5f);
    if (a == @selector(drcScreen:)) {
        NSArray<NSScreen*>* s = NSScreen.screens;
        on(gfx::g_drc_window && item.tag < (NSInteger)s.count && gfx::g_drc_window.screen == s[item.tag] &&
           gfx::g_mode == gfx::kDrcWindow);
        return gfx::g_drc_window != nil;
    }
    if (a == @selector(drcFullScreen:)) {
        on(gfx::is_fullscreen(gfx::g_drc_window));
        return gfx::g_drc_window != nil;
    }
    return YES;
}
@end

namespace gfx {

static WWDisplayMenu* g_display_menu;

// the Display menu, added to the menu bar by install_menu (menu.mm)
void install_display_menu(NSMenu* bar) {
    g_display_menu = [WWDisplayMenu new];
    NSMenuItem* top = [bar addItemWithTitle:@"Display" action:nil keyEquivalent:@""];
    NSMenu* m = [[NSMenu alloc] initWithTitle:@"Display"];
    auto add = [&](NSMenu* menu, NSString* title, SEL sel, NSInteger tag = 0, NSString* key = @"",
                   NSEventModifierFlags mods = NSEventModifierFlagCommand) {
        NSMenuItem* it = [menu addItemWithTitle:title action:sel keyEquivalent:key];
        it.keyEquivalentModifierMask = mods;
        it.target = g_display_menu;
        it.tag = tag;
        return it;
    };
    auto header = [&](NSMenu* menu, NSString* title) { [menu addItemWithTitle:title action:nil keyEquivalent:@""].enabled = NO; };
    add(m, @"Enter Full Screen", @selector(fullScreen:), 0, @"f");
    NSMenuItem* alt = add(m, @"Enter Full Screen", @selector(fullScreen:), 0, @"f", NSEventModifierFlagCommand | NSEventModifierFlagControl);
    alt.alternate = YES;  // Ctrl+Cmd+F, the system's full-screen shortcut, does the same
    [m addItem:[NSMenuItem separatorItem]];
    header(m, @"Picture scaling");
    add(m, @"    Smooth (bilinear)", @selector(setFilter:), kSmooth).toolTip = @"Bilinear filtering, box-filtered when the picture is shrunk";
    add(m, @"    Sharp", @selector(setFilter:), kSharp).toolTip =
        @"Pixel perfect: each rendered pixel shows as a crisp block of the same size, at any window size (sharp bilinear)";
    add(m, @"    Integer scale (pixel exact)", @selector(setFilter:), kInteger).toolTip =
        @"Whole-number scale with a border; falls back to Smooth when the picture is larger than the window";
    [m addItem:[NSMenuItem separatorItem]];
    header(m, @"GamePad screen");
    add(m, @"    Separate window", @selector(setMode:), kDrcWindow);
    add(m, @"    Picture-in-picture in the TV window", @selector(setMode:), kDrcPip).toolTip = @"Click the overlay to touch";
    add(m, @"    Automatic picture-in-picture", @selector(setMode:), kDrcAuto).toolTip =
        @"Shows GamePad menus and the Wind Waker song list while open; follows Off-TV Play. Cmd+G pins the overlay";
    add(m, @"        Song list while conducting", @selector(toggleSongList:)).toolTip =
        @"Automatic: the Wind Waker song list in picture-in-picture while Link conducts. Off: only menus open it; Cmd+G shows or hides it while you conduct";
    add(m, @"    Off", @selector(setMode:), kDrcOff).toolTip = @"Not shown; the game keeps drawing it";
    add(m, @"    GamePad only", @selector(setMode:), kDrcGamePad).toolTip =
        @"Only the GamePad picture in the TV window (click it to touch); in the game, Minus switches to Off-TV Play";
    add(m, @"Show GamePad screen", @selector(toggleDrc:), 0, @"g");
    NSMenuItem* pipItem = [m addItemWithTitle:@"Picture-in-picture" action:nil keyEquivalent:@""];
    NSMenu* pm = [[NSMenu alloc] initWithTitle:@"Picture-in-picture"];
    header(pm, @"Position");
    NSArray* positions = @[@"Top left", @"Top centre", @"Top right", @"Centre left", @"Centre", @"Centre right",
                           @"Bottom left", @"Bottom centre", @"Bottom right"];
    for (int i = 0; i < 9; ++i) add(pm, positions[i], @selector(setAnchor:), i);
    header(pm, @"Size (of the TV picture's width)");
    for (int s : {20, 25, 33, 40}) add(pm, [NSString stringWithFormat:@"    %d%%", s], @selector(setSize:), s);
    header(pm, @"Opacity");
    for (int o : {100, 85, 70, 50}) add(pm, [NSString stringWithFormat:@"    %d%%", o], @selector(setOpacity:), o);
    pipItem.submenu = pm;
    NSMenuItem* scrItem = [m addItemWithTitle:@"GamePad window on display" action:nil keyEquivalent:@""];
    NSMenu* sm = [[NSMenu alloc] initWithTitle:@"GamePad window on display"];
    sm.delegate = g_display_menu;
    scrItem.submenu = sm;
    add(m, @"GamePad window full screen", @selector(drcFullScreen:));
    top.submenu = m;
}

}  // namespace gfx
