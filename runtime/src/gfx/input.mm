#include "../test_input.h"
#include "file_select_quit.h"
#include "platform/process_peak_rss.h"
#include "platform/present_observer.h"
#include "../mods/fast_forward.h"
#include "../mods/mods.h"
#ifdef WWHD_HAS_VULKAN
#include "gfx/vulkan/stutter_trace.h"
#include "gfx/vulkan/headstart.h"
namespace gx2 { void checkpoint_vulkan_caches(); void checkpoint_present_observer(); }
#endif
// Keyboard and GameController input, merged into one GamePad state.
//
// Which key or controller input drives which GamePad input is the controls mapping (input_map.h,
// edited in Input > Controls…). Defaults: WASD move, arrows camera, K/Space = A, J = B, L = X, I = Y,
// Q = L, E = R, Left Shift = ZL, C = ZR, Enter = +, Tab = -, H = Home, 1-4 = D-pad up/down/left/right,
// X = L-stick click, V = R-stick click; controllers use button positions (Xbox "A" = Wii U B),
// switchable to by-label with input_map::FaceLayout (issue #78).
#import <AppKit/AppKit.h>
#import <GameController/GameController.h>
#import <CoreHaptics/CoreHaptics.h>
#import <QuartzCore/QuartzCore.h>  // CACurrentMediaTime
#include <Carbon/Carbon.h>  // kVK_* key codes

#include <cmath>
#include <cstdio>
#include <cstring>
#include <atomic>
#include <cstdlib>
#include <mutex>

#include "input.h"
#include "input_map.h"
#include "mouse_bindings.h"
#include "mods/mods.h"
#include "renderer.h"
#include "../runtime.h"
#include "../savestate.h"
#include "../screenshot.h"
#include "../game_hooks.h"
#include "../rumble.h"
#include "../motion/motion.h"
#include "../remote_pad/remote_pad.h"
#include "../overlay/overlay.h"
#include "../overlay/release_gate.h"
#include "../fixed_seed.h"
#include "../dsweep.h"
#include "../platform/pad_choice.h"

#include <memory>
#include <optional>
#include <set>
#include <map>
#include <string>
#include <vector>

#ifdef WWHD_HAS_IOKIT
#import <IOKit/hid/IOHIDManager.h>
#import <IOKit/hid/IOHIDKeys.h>
#include "platform/gc_adapter_hid.h"
#include "platform/hid_gamepad.h"
#endif

namespace gfx { void request_capture(); bool menu_hotkey(uint16_t keyCode); bool controls_window_is_key(); bool text_input_key(void* event); }
namespace mods { void filter_pad(input::PadState& s); bool host_key_down(uint16_t code); void update_mouse(); void note_controller_input(bool active); }  // mods/

namespace input {

static std::mutex g_mu;
static MouseBindings g_mouse_bindings;
void release_mouse_bindings() { std::lock_guard lk(g_mu); g_mouse_bindings.consume(); }
void mouse_binding_button(uint64_t device, int button, bool down, bool eligible) {
    std::lock_guard lk(g_mu); g_mouse_bindings.button(device, button, down, eligible);
}
void mouse_binding_wheel(float delta, bool eligible) {
    std::lock_guard lk(g_mu); g_mouse_bindings.wheel(delta, eligible);
}
static bool g_keys[256];
static std::atomic<bool> g_gameplay_focus{false}, g_window_focus{false};
bool gameplay_focused() { return g_gameplay_focus.load(std::memory_order_relaxed); }
bool window_focused() { return g_window_focus.load(std::memory_order_relaxed); }
// ---- controllers in the background (issue #267)
// GameController.framework stops sending controller input to an app that is not in front unless
// GCController.shouldMonitorBackgroundEvents is set (macOS 11.3+); Controls > "Controller input in the
// background" sets it. Keyboard and mouse are released on focus loss either way. Any window of the app in
// front counts as focused (the TV window, the GamePad window, the controls window: issue #406).
bool background_controllers() { return input_map::background_controllers(); }
// The controllers are read without a window in front: the option above, or one controller chosen for this
// copy (platform/pad_choice.h: it is meant for this game wherever the focus is)
static bool background_live() { return background_controllers() || pad_choice::restricted(); }
static bool pad_mine(uintptr_t id) { return pad_choice::process().selector.uses(id); }  // main thread
static std::atomic<bool> g_phone_mine{true};
static void apply_background_controllers() {  // main thread
    static int applied = -1;
    const bool on = background_live();
    if (applied == (int)on) return;
    if (@available(macOS 11.3, *)) GCController.shouldMonitorBackgroundEvents = on;
    else if (on) LOG("[input] controller input in the background needs macOS 11.3 or later");
    if (applied >= 0 || on) LOG("[input] controller input in the background: %s", on ? "on" : "off");
    applied = on;
}
static PadState g_pad;  // controller part, refreshed on the main thread
static bool g_touch;
static float g_tx, g_ty;

void set_touch(bool down, float x, float y) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_touch = down;
    g_tx = x;
    g_ty = y;
}
void set_touch_virtual(uint32_t) {}  // no on-screen controls on this host

// Controller details and per-controller bindings (input_map profiles): GameController has no SDL GUID,
// so a pad is known by its name (input_map falls back to the name)
static std::vector<ControllerInfo> g_infos;
std::vector<ControllerInfo> controllers() {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_infos;
}

// keys held by WWHD_KEYS (debug), merged with the real keyboard before the mapping is applied
static bool g_script_keys[256];

static PadState keyboard_state(bool use_host) {
    bool keys[256];
    for (int i = 0; i < 256; i++) keys[i] = (use_host && g_keys[i]) || g_script_keys[i];
    // (a test run's posted mouse events, WWHD_TEST_POST_MOUSE, take the real path: their bound buttons press too)
    static const bool posted_mouse = getenv("WWHD_TEST_POST_MOUSE") != nullptr;
    return g_mouse_bindings.read(input_map::current(), (use_host || posted_mouse) && mods::mouse_bindings_on() && !overlay::captures(), keys, screenshot::key_down, !mods::mouse_wheel_owned());
}

static input_map::AppleFaceLayout controller_face_layout(GCController* c) {
    return input_map::apple_face_layout(c.productCategory.UTF8String, c.vendorName.UTF8String);
}

static bool gamecube_controller(GCController* c) {
    return input_map::gamecube_named(c.vendorName.UTF8String, c.productCategory.UTF8String);
}

// A pad macOS lists without the extended gamepad profile (issue #556: a GameCube adapter showed in the
// Controls window, which lists every GCController, but not in the settings overlay or the game). Its
// inputs are read by element name from the physical input profile every GCController has (macOS 11),
// else from the micro gamepad profile. Elements with names we don't know stay unread; the connect log
// (log_controller) lists them.
static bool profile_values(GCController* c, float* v) {
    using namespace input_map;
    auto put = [&](int p, float x) { if (p != kPadNone && x > v[p]) v[p] = x; };
    auto press = [](GCControllerButtonInput* in) { return in.isPressed ? std::max(in.value, 0.51f) : std::min(in.value, 0.5f); };
    auto pad4 = [&](GCControllerDirectionPad* d, int up, int down, int left, int right) {
        const float x = d.xAxis.value, y = d.yAxis.value;
        put(right, std::max(x, 0.f)); put(left, std::max(-x, 0.f));
        put(up, std::max(y, 0.f)); put(down, std::max(-y, 0.f));
    };
    if (@available(macOS 11.0, *)) {
        GCPhysicalInputProfile* prof = c.physicalInputProfile;
        if (!prof) return false;
        const auto layout = controller_face_layout(c);
        for (NSString* name in prof.buttons) {
            const int p = apple_button_input(name.UTF8String);
            if (p != kPadNone) put(apple_face_input(layout, p), press(prof.buttons[name]));
        }
        for (NSString* name in prof.dpads) {
            GCControllerDirectionPad* d = prof.dpads[name];
            switch (apple_dpad_kind(name.UTF8String)) {
                case AppleDpad::kDpad: pad4(d, kPadDUp, kPadDDown, kPadDLeft, kPadDRight); break;
                case AppleDpad::kLeftStick: pad4(d, kPadLSUp, kPadLSDown, kPadLSLeft, kPadLSRight); break;
                case AppleDpad::kRightStick: pad4(d, kPadRSUp, kPadRSDown, kPadRSLeft, kPadRSRight); break;
                case AppleDpad::kNone: break;
            }
        }
        return true;
    }
    GCMicroGamepad* m = c.microGamepad;
    if (!m) return false;
    put(kPadA, press(m.buttonA)); put(kPadX, press(m.buttonX));
    if (m.buttonMenu) put(kPadMenu, press(m.buttonMenu));
    pad4(m.dpad, kPadDUp, kPadDDown, kPadDLeft, kPadDRight);
    return true;
}

// once per connect: what macOS reports about a controller, for bug reports (which profile it has, and
// the element names of one without the extended gamepad profile)
static void log_controller(GCController* c) {
    if (!c) return;
    NSString* kind = c.extendedGamepad ? @"extended gamepad" : c.microGamepad ? @"micro gamepad" : @"physical input profile only";
    NSMutableArray* names = [NSMutableArray array];
    if (@available(macOS 11.0, *)) {
        if (!c.extendedGamepad && c.physicalInputProfile) {
            for (NSString* n in c.physicalInputProfile.buttons) [names addObject:n];
            for (NSString* n in c.physicalInputProfile.dpads) [names addObject:n];
            for (NSString* n in c.physicalInputProfile.axes) [names addObject:n];
        }
    }
    LOG("[input] controller connected: \"%s\" (category \"%s\", %s)%s%s", c.vendorName.UTF8String ?: "",
        c.productCategory.UTF8String ?: "", kind.UTF8String, names.count ? ", elements: " : "",
        names.count ? [names componentsJoinedByString:@", "].UTF8String : "");
}

// every mappable controller input of one controller, 0..1; false: not a gamepad
static bool device_values(GCController* c, float* v) {
    using namespace input_map;
    for (int i = 0; i < kPadCount; i++) v[i] = 0;
    auto put = [&](int p, float x) { if (x > v[p]) v[p] = x; };
    GCExtendedGamepad* g = c.extendedGamepad;
    if (!g) return profile_values(c, v);
    {
        const auto layout = controller_face_layout(c);
        auto b = [&](GCControllerButtonInput* in, int p) {
            if (in) put(apple_face_input(layout, p), in.isPressed ? std::max(in.value, 0.51f) : std::min(in.value, 0.5f));
        };
        b(g.buttonA, kPadA); b(g.buttonB, kPadB); b(g.buttonX, kPadX); b(g.buttonY, kPadY);
        b(g.leftShoulder, kPadLB); b(g.rightShoulder, kPadRB);
        b(g.leftTrigger, kPadLT); b(g.rightTrigger, kPadRT);
        b(g.buttonMenu, kPadMenu); b(g.buttonOptions, kPadOptions); if (input_map::home_button() != input_map::Mapping::HomeButton::kOff) b(g.buttonHome, kPadHome);  // #757: no Gaming Mode here
        if (@available(macOS 12.0, *)) b(c.physicalInputProfile.buttons[GCInputButtonShare], kPadCapture);
        if (@available(macOS 11.0, *)) {
            b(c.physicalInputProfile.buttons[GCInputXboxPaddleOne], kPadRightPaddle1);
            b(c.physicalInputProfile.buttons[GCInputXboxPaddleTwo], kPadRightPaddle2);
            b(c.physicalInputProfile.buttons[GCInputXboxPaddleThree], kPadLeftPaddle1);
            b(c.physicalInputProfile.buttons[GCInputXboxPaddleFour], kPadLeftPaddle2);
            b(c.physicalInputProfile.buttons[GCInputDualShockTouchpadButton], kPadTouchpad);
        }
        b(g.leftThumbstickButton, kPadL3); b(g.rightThumbstickButton, kPadR3);
        b(g.dpad.up, kPadDUp); b(g.dpad.down, kPadDDown); b(g.dpad.left, kPadDLeft); b(g.dpad.right, kPadDRight);
        auto stick = [&](GCControllerDirectionPad* d, int up, int down, int left, int right) {
            float x = d.xAxis.value, y = d.yAxis.value;
            put(right, std::max(x, 0.f)); put(left, std::max(-x, 0.f));
            put(up, std::max(y, 0.f)); put(down, std::max(-y, 0.f));
        };
        stick(g.leftThumbstick, kPadLSUp, kPadLSDown, kPadLSLeft, kPadLSRight);
        stick(g.rightThumbstick, kPadRSUp, kPadRSDown, kPadRSLeft, kPadRSRight);
    }
    return true;
}

static std::string pad_name(GCController* c);
#ifdef WWHD_HAS_IOKIT
// ---- Generic HID gamepads on the AppKit host.
//
// GameController.framework only surfaces the pad families Apple supports (MFi, Xbox One/Series,
// DualShock/DualSense, Switch). Steam Input's virtual pad (a virtual "GamePad-<n>" with the Xbox 360
// IDs 045E:028E, an Xbox-style HID device) is not among them, so it never reaches the game
// (SDL ignores Steam's virtual pad too). It is read here through IOKit and folded into the same
// per-device pad positions as the GCController pads; a pad GameController supports is skipped (see
// io_add), so nothing is read twice. The mapping lives in platform/hid_gamepad.h so it is testable.
//
// PC-mode GameCube adapters (0079:1843/1844/1846, issue #556) are read here too, from their raw input
// reports in SDL's layout (platform/gc_adapter_hid.h), one pad per adapter port: GameController
// supports them only as a bare HID pad with the wrong buttons and stick ranges, so that GCController
// is left out (io_shadowed) and the adapter is not read twice. WWHD_HID_DUMP=1 logs each matched
// device's HID elements once and its raw values on change, for reports from hardware we don't have.
//
// Values arrive through the input-value callback, and the whole reader runs on the main run loop
// (the manager is scheduled there, the pad is polled from the main-thread timer), so no lock is
// needed for the pads.
struct IokitPad {
    IOHIDDeviceRef dev = nullptr;
    uint16_t vendor = 0, product = 0;
    hid_gamepad::Layout layout = hid_gamepad::Layout::kStandard;
    std::string name;                      // the HID product string, for per-controller details
    uint32_t buttons = 0;                  // usage page 0x09, bit usage-1
    float lx = 0, ly = 0, rx = 0, ry = 0;  // -1..1; +x right, +y down (the HID axes' convention)
    float lt = 0, rt = 0;                  // 0..1
    hid_gamepad::Hat hat;
    bool input_seen = false;
    bool virtualPad = false;               // "HIDVirtualDevice": a software pad that may duplicate a real one
    // PC-mode GameCube adapter (issue #556): read from its input reports, one pad per port
    bool gc_adapter = false;
    std::string product_name;              // the HID product string as it is (GameController names its pad so)
    gc_adapter_hid::Adapter gc;
    std::vector<uint8_t> report;           // the input report buffer IOKit fills
    bool odd_report_logged = false;
    // WWHD_HID_DUMP
    std::vector<uint8_t> dumped;           // the report last logged
    gc_adapter_hid::DumpLimiter dump_reports, dump_values{0, 3000};
    std::map<uint32_t, long> dumped_values;  // per element cookie: the value last logged
};
static std::vector<IokitPad*> g_io_pads;
static IOHIDManagerRef g_io_manager = nullptr;  // process lifetime: the reader lives until the app exits
static void note_dominant_labels();

// Activity belongs to the virtual device and is discarded when it disconnects.
static bool steam_controller(GCController* c) {
    NSString* name = [NSString stringWithFormat:@"%@ %@", c.vendorName ?: @"", c.productCategory ?: @""].lowercaseString;
    return [name containsString:@"steam controller"];
}

static bool hid_dump() {
    static const bool on = [] { const char* v = getenv("WWHD_HID_DUMP"); return v && *v && strcmp(v, "0"); }();
    return on;
}
static uint64_t now_ms() { return uint64_t(CACurrentMediaTime() * 1000.0); }
static const char* element_type(IOHIDElementType t) {
    switch (t) {
        case kIOHIDElementTypeInput_Misc: return "misc";
        case kIOHIDElementTypeInput_Button: return "button";
        case kIOHIDElementTypeInput_Axis: return "axis";
        case kIOHIDElementTypeInput_ScanCodes: return "scancodes";
        case kIOHIDElementTypeOutput: return "output";
        case kIOHIDElementTypeFeature: return "feature";
        case kIOHIDElementTypeCollection: return "collection";
        default: return "other";
    }
}
// WWHD_HID_DUMP: every element of one matched device, once (usage page/usage, logical range, which report)
static void io_dump_elements(IOHIDDeviceRef dev, const std::string& name, int vendor, int product) {
    long max_report = 0;
    if (CFNumberRef n = (CFNumberRef)IOHIDDeviceGetProperty(dev, CFSTR(kIOHIDMaxInputReportSizeKey))) CFNumberGetValue(n, kCFNumberLongType, &max_report);
    CFArrayRef els = IOHIDDeviceCopyMatchingElements(dev, nullptr, 0);
    LOG("[input] HID dump: \"%s\" vendor %04X product %04X, max input report %ld bytes, %ld elements", name.c_str(),
        vendor, product, max_report, els ? (long)CFArrayGetCount(els) : 0L);
    if (!els) return;
    for (CFIndex i = 0; i < CFArrayGetCount(els); i++) {
        IOHIDElementRef e = (IOHIDElementRef)CFArrayGetValueAtIndex(els, i);
        LOG("[input] HID dump element %ld: %s page 0x%02X usage 0x%02X logical %ld..%ld report ID %u, %u x %u bits, cookie %u",
            (long)i, element_type(IOHIDElementGetType(e)), (unsigned)IOHIDElementGetUsagePage(e), (unsigned)IOHIDElementGetUsage(e),
            (long)IOHIDElementGetLogicalMin(e), (long)IOHIDElementGetLogicalMax(e), (unsigned)IOHIDElementGetReportID(e),
            (unsigned)IOHIDElementGetReportCount(e), (unsigned)IOHIDElementGetReportSize(e), (unsigned)IOHIDElementGetCookie(e));
    }
    CFRelease(els);
}
// WWHD_HID_DUMP: one element's new value (IOKit reports changes only): every button change, an axis
// once it moved 8 counts from the value last logged or reached an end of its range; 3000 lines at most
static void io_dump_value(IokitPad* p, IOHIDValueRef value) {
    if (!hid_dump()) return;
    IOHIDElementRef e = IOHIDValueGetElement(value);
    const long v = (long)IOHIDValueGetIntegerValue(value);
    const long mn = (long)IOHIDElementGetLogicalMin(e), mx = (long)IOHIDElementGetLogicalMax(e);
    const auto [it, first] = p->dumped_values.try_emplace((uint32_t)IOHIDElementGetCookie(e), v);
    if (!first) {
        const bool small = mx - mn > 1 && std::labs(v - it->second) < 8 && v != mn && v != mx;
        if (v == it->second || small) return;
        it->second = v;
    }
    if (!p->dump_values.allow(now_ms())) return;
    LOG("[input] HID dump value: %s page 0x%02X usage 0x%02X (cookie %u) = %ld (logical %ld..%ld)%s", p->name.c_str(),
        (unsigned)IOHIDElementGetUsagePage(e), (unsigned)IOHIDElementGetUsage(e), (unsigned)IOHIDElementGetCookie(e), v, mn, mx,
        p->dump_values.exhausted() ? " (dump limit reached)" : "");
}
static void io_dump_value_cb(void* ctx, IOReturn r, void*, IOHIDValueRef value) {
    if (r == kIOReturnSuccess && value) io_dump_value((IokitPad*)ctx, value);
}

static void io_value(void* ctx, IOReturn r, void* sender, IOHIDValueRef value) {
    if (r != kIOReturnSuccess || !value) return;
    io_dump_value((IokitPad*)ctx, value);
    IOHIDElementRef e = IOHIDValueGetElement(value);
    const IOHIDElementType type = IOHIDElementGetType(e);
    if (type < kIOHIDElementTypeInput_Misc || type > kIOHIDElementTypeInput_ScanCodes) return;
    IokitPad* p = (IokitPad*)ctx;
    const uint32_t page = IOHIDElementGetUsagePage(e), usage = IOHIDElementGetUsage(e);
    const long v = (long)IOHIDValueGetIntegerValue(value);
    const long mn = (long)IOHIDElementGetLogicalMin(e), mx = (long)IOHIDElementGetLogicalMax(e);
    switch (hid_gamepad::classify(page, usage)) {
        case hid_gamepad::Kind::kButton:
            if (v) p->buttons |= 1u << (usage - 1); else p->buttons &= ~(1u << (usage - 1));
            break;
        case hid_gamepad::Kind::kLeftX: p->lx = hid_gamepad::signed_axis(v, mn, mx); break;
        case hid_gamepad::Kind::kLeftY: p->ly = hid_gamepad::signed_axis(v, mn, mx); break;
        case hid_gamepad::Kind::kRightX: p->rx = hid_gamepad::signed_axis(v, mn, mx); break;
        case hid_gamepad::Kind::kRightY: p->ry = hid_gamepad::signed_axis(v, mn, mx); break;
        case hid_gamepad::Kind::kLeftTrigger: p->lt = hid_gamepad::trigger_axis(v, mn, mx); break;
        case hid_gamepad::Kind::kRightTrigger: p->rt = hid_gamepad::trigger_axis(v, mn, mx); break;
        case hid_gamepad::Kind::kHat: p->hat = hid_gamepad::hat_directions(v, mn, mx); break;
        case hid_gamepad::Kind::kNone: return;
    }
    if (p->buttons || std::fabs(p->lx) > 0.2f || std::fabs(p->ly) > 0.2f || std::fabs(p->rx) > 0.2f ||
        std::fabs(p->ry) > 0.2f || p->lt > 0.2f || p->rt > 0.2f || p->hat.up || p->hat.down || p->hat.left || p->hat.right)
        p->input_seen = true;
}
static bool io_xbox_labels() {
    for (IokitPad* p : g_io_pads) if (hid_gamepad::xbox_labelled(p->layout)) return true;
    return false;
}
static std::string io_string(IOHIDDeviceRef dev, CFStringRef key) {
    char buf[128] = {0};
    if (CFTypeRef s = IOHIDDeviceGetProperty(dev, key); s && CFGetTypeID(s) == CFStringGetTypeID())
        CFStringGetCString((CFStringRef)s, buf, sizeof buf, kCFStringEncodingUTF8);
    return buf;
}
static std::string io_port_name(const IokitPad* p, int port) {
    return p->name + " (port " + std::to_string(port + 1) + ")";
}
// one adapter report (the report ID byte first when the descriptor numbers them): the port it is for
static void io_report(void* ctx, IOReturn r, void*, IOHIDReportType, uint32_t report_id, uint8_t* report, CFIndex len) {
    if (r != kIOReturnSuccess || !report || len <= 0) return;
    IokitPad* p = (IokitPad*)ctx;
    bool changed = false;
    const int port = p->gc.feed(report, (size_t)len, &changed);
    if (hid_dump() && !(p->dumped.size() == (size_t)len && std::equal(p->dumped.begin(), p->dumped.end(), report)) &&
        p->dump_reports.allow(now_ms())) {
        p->dumped.assign(report, report + len);
        LOG("[input] HID dump report: %s ID %u, %ld bytes: %s -> %s%s", p->name.c_str(), (unsigned)report_id, (long)len,
            gc_adapter_hid::hex(report, (size_t)len).c_str(),
            port < 0 ? "not a pad report" : ("port " + std::to_string(port + 1) + ": " + gc_adapter_hid::describe(p->gc.ports[port].raw)).c_str(),
            p->dump_reports.exhausted() ? " (dump limit reached)" : "");
    }
    if (port < 0) {
        if (!p->odd_report_logged)
            LOG("[input] GameCube adapter: a %ld-byte report (ID %u) is not a pad report this reader knows; "
                "WWHD_HID_DUMP=1 logs it", (long)len, (unsigned)report_id);
        p->odd_report_logged = true;
        return;
    }
    // the first push of each stick each way, in every log (#556: which way up reads on an adapter we don't have)
    const gc_adapter_hid::Port& pad = p->gc.ports[port];
    for (int i = 0; i < 8; i++)
        if (pad.fresh & 1 << i)
            LOG("[input] GameCube adapter (port %d): %s, report %s", port + 1, gc_adapter_hid::push_name(i),
                gc_adapter_hid::hex(report, (size_t)len).c_str());
    if (changed) {
        LOG("[input] GameCube adapter %s: %s", p->gc.ports[port].listed(port) ? "controller connected" : "controller disconnected",
            io_port_name(p, port).c_str());
        note_dominant_labels();
    }
}
// A PC-mode GameCube adapter (issue #556): read from its reports, in the layout SDL reads it with
static void io_add_gc_adapter(IOHIDDeviceRef dev, const std::string& name, const std::string& maker, int v, int pr) {
    // the axes' byte encoding from the descriptor's stick X element (0..255 on the adapters SDL knows)
    gc_adapter_hid::AxisRange range;
    if (CFArrayRef els = IOHIDDeviceCopyMatchingElements(dev, nullptr, 0)) {
        for (CFIndex i = 0; i < CFArrayGetCount(els); i++) {
            IOHIDElementRef e = (IOHIDElementRef)CFArrayGetValueAtIndex(els, i);
            if (IOHIDElementGetUsagePage(e) == 0x01 && IOHIDElementGetUsage(e) == 0x30) {
                range = gc_adapter_hid::axis_range((long)IOHIDElementGetLogicalMin(e), (long)IOHIDElementGetLogicalMax(e));
                break;
            }
        }
        CFRelease(els);
    }
    if (const IOReturn o = IOHIDDeviceOpen(dev, kIOHIDOptionsTypeNone); o != kIOReturnSuccess) {
        LOG("[input] IOKit HID device open failed: \"%s\" (vendor %04X product %04X): 0x%X", name.c_str(), v, pr, (unsigned)o);
        return;
    }
    long max_report = 0;
    if (CFNumberRef n = (CFNumberRef)IOHIDDeviceGetProperty(dev, CFSTR(kIOHIDMaxInputReportSizeKey))) CFNumberGetValue(n, kCFNumberLongType, &max_report);
    auto* p = new IokitPad();
    p->dev = (IOHIDDeviceRef)CFRetain(dev);
    p->vendor = (uint16_t)v; p->product = (uint16_t)pr;
    p->gc_adapter = true;
    p->product_name = name;
    p->name = name.empty() ? "GameCube Controller Adapter" : name;
    p->gc.range = range;
    p->report.assign((size_t)std::clamp(max_report, 64L, 4096L), 0);
    IOHIDDeviceRegisterInputReportCallback(dev, p->report.data(), (CFIndex)p->report.size(), io_report, p);
    if (hid_dump()) IOHIDDeviceRegisterInputValueCallback(dev, io_dump_value_cb, p);
    LOG("[input] IOKit HID GameCube adapter connected: \"%s\" (manufacturer \"%s\", vendor %04X product %04X, PC mode, "
        "axes %d..%d): read from its reports, GameController's copy set aside", name.c_str(), maker.c_str(), v, pr,
        range.min, range.max);
    g_io_pads.push_back(p);
    note_dominant_labels();
}
static void io_add(IOHIDDeviceRef dev) {
    for (const auto* p : g_io_pads) if (p->dev == dev) return;
    int v = 0, pr = 0;
    if (CFNumberRef n = (CFNumberRef)IOHIDDeviceGetProperty(dev, CFSTR(kIOHIDVendorIDKey))) CFNumberGetValue(n, kCFNumberIntType, &v);
    if (CFNumberRef n = (CFNumberRef)IOHIDDeviceGetProperty(dev, CFSTR(kIOHIDProductIDKey))) CFNumberGetValue(n, kCFNumberIntType, &pr);
    const std::string name = io_string(dev, CFSTR(kIOHIDProductKey));
    const std::string maker = io_string(dev, CFSTR(kIOHIDManufacturerKey));
    // A virtual HID pad ("HIDVirtualDevice", e.g. Steam Input's) is a software device.
    const bool virtualPad = IOHIDDeviceGetProperty(dev, CFSTR("HIDVirtualDevice")) == kCFBooleanTrue;
    hid_gamepad::DeviceIdentity id;
    id.virtual_device = virtualPad;
    id.vendor = (uint16_t)v; id.product = (uint16_t)pr;
    id.product_name = name;
    // Supported physical HID devices are not necessarily marked synthetic, so the framework is
    // asked too. Steam's virtual pad is recognised first (hid_gamepad::admit): GameController
    // claims its Xbox 360 IDs but never surfaces it. Without the support query (before macOS 11)
    // only that virtual pad is admitted anyway.
    id.gc_synthetic = IOHIDDeviceGetProperty(dev, CFSTR("GCSyntheticDevice")) == kCFBooleanTrue;
    if (@available(macOS 11.0, *)) id.gc_supported = [GCController supportsHIDDevice:dev];
    // A joystick's Z/Rz axes can rest at their midpoint. Reading those as Xbox triggers would
    // press LT/RT at rest. No mapping is inferred for unknown physical or software devices.
    const hid_gamepad::Admission adm = hid_gamepad::admit(id);
    if (hid_dump()) io_dump_elements(dev, name, v, pr);
    if (adm == hid_gamepad::Admission::kGameCubeAdapter) {
        io_add_gc_adapter(dev, name, maker, v, pr);
        return;
    }
    if (adm != hid_gamepad::Admission::kSteamVirtual) {
        LOG("[input] IOKit HID device ignored: \"%s\" (manufacturer \"%s\", vendor %04X product %04X, %s): %s",
            name.c_str(), maker.c_str(), v, pr, virtualPad ? "virtual" : "physical", hid_gamepad::ignore_reason(adm));
        return;
    }
    // The layout comes from the pad's own descriptors: the Steam virtual pad carries its D-pad as
    // buttons 12..15 and no hat switch; a standard pad carries a hat switch.
    bool has_hat = false, has_dpad_buttons = false;
    if (CFArrayRef els = IOHIDDeviceCopyMatchingElements(dev, nullptr, 0)) {
        for (CFIndex i = 0; i < CFArrayGetCount(els); i++) {
            IOHIDElementRef e = (IOHIDElementRef)CFArrayGetValueAtIndex(els, i);
            const IOHIDElementType t = IOHIDElementGetType(e);
            if (t < kIOHIDElementTypeInput_Misc || t > kIOHIDElementTypeInput_ScanCodes) continue;
            const uint32_t page = IOHIDElementGetUsagePage(e), use = IOHIDElementGetUsage(e);
            if (page == 0x01 && use == 0x39) has_hat = true;
            if (page == 0x09 && use >= 12 && use <= 15) has_dpad_buttons = true;
        }
        CFRelease(els);
    }
    if (const IOReturn o = IOHIDDeviceOpen(dev, kIOHIDOptionsTypeNone); o != kIOReturnSuccess) {
        LOG("[input] IOKit HID device open failed: \"%s\" (vendor %04X product %04X): 0x%X", name.c_str(), v, pr, (unsigned)o);
        return;
    }
    auto* p = new IokitPad();
    p->dev = (IOHIDDeviceRef)CFRetain(dev);
    p->virtualPad = virtualPad;
    p->vendor = (uint16_t)v; p->product = (uint16_t)pr;
    p->layout = hid_gamepad::layout_for(has_hat, has_dpad_buttons);
    IOHIDDeviceRegisterInputValueCallback(dev, io_value, p);
    p->name = name.empty() ? "HID controller" : name;
    LOG("[input] IOKit HID controller connected: %s (vendor %04X product %04X, %s layout)", name.c_str(), v, pr,
        p->layout == hid_gamepad::Layout::kSteamVirtual ? "Steam virtual" : "standard");
    g_io_pads.push_back(p);
    note_dominant_labels();
}
static void io_remove(IOHIDDeviceRef dev) {
    for (auto it = g_io_pads.begin(); it != g_io_pads.end(); ++it) {
        if ((*it)->dev != dev) continue;
        IOHIDDeviceRegisterInputValueCallback(dev, nullptr, nullptr);
        if ((*it)->gc_adapter)
            IOHIDDeviceRegisterInputReportCallback(dev, (*it)->report.data(), (CFIndex)(*it)->report.size(), nullptr, nullptr);
        IOHIDDeviceClose(dev, kIOHIDOptionsTypeNone);
        LOG("[input] IOKit HID controller disconnected: %s", (*it)->name.c_str());
        CFRelease((*it)->dev);
        delete *it;
        g_io_pads.erase(it);
        note_dominant_labels();
        break;
    }
}
// the IOKit pad behind a device id; port: the adapter port (GameCube adapters, whose ports are
// dev + 0..3: the device pointer is aligned, so these never meet another device's), else -1
static IokitPad* io_pad_for(uintptr_t id, int* port = nullptr) {
    for (IokitPad* p : g_io_pads) {
        const uintptr_t base = (uintptr_t)p->dev;
        if (!p->gc_adapter ? id == base : (id >= base && id < base + gc_adapter_hid::kPorts)) {
            if (port) *port = p->gc_adapter ? int(id - base) : -1;
            return p;
        }
    }
    return nullptr;
}
static std::string io_device_name(uintptr_t id) {
    int port = -1;
    if (IokitPad* p = io_pad_for(id, &port)) return port >= 0 ? io_port_name(p, port) : p->name;
    return "HID controller";
}
// GameController's copy of an adapter read here (issue #556), left out so it is not read twice
static bool io_shadowed(GCController* c) {
    for (const IokitPad* p : g_io_pads)
        if (p->gc_adapter && gc_adapter_hid::shadows(c.vendorName.UTF8String ?: "", c.productCategory.UTF8String ?: "",
                                                     c.extendedGamepad != nil, p->product_name))
            return true;
    return false;
}
// every IOKit pad's values, keyed by the device pointer (distinct from a GCController's pointer); a
// null goes into pads for each, so the per-device loops stay parallel with the GCController ones
static void io_devices_values(std::vector<std::pair<uintptr_t, overlay::PadValues>>& out, std::vector<GCController*>* pads) {
    using namespace input_map;
    for (IokitPad* p : g_io_pads) {
        if (p->gc_adapter) {  // one pad per adapter port in use
            for (int port = 0; port < gc_adapter_hid::kPorts; port++) {
                if (!p->gc.ports[port].listed(port)) continue;
                overlay::PadValues d;
                gc_adapter_hid::port_values(p->gc.ports[port], d.data());
                if (!NSApp.isActive && !background_live()) d.fill(0.f);
                out.emplace_back((uintptr_t)p->dev + port, d);
                if (pads) pads->push_back(nil);
            }
            continue;
        }
        overlay::PadValues d;
        float* v = d.data();
        for (int i = 0; i < kPadCount; i++) v[i] = 0;
        auto put = [&](int idx, float x) { if (x > v[idx]) v[idx] = x; };
        for (uint32_t usage = 1; usage <= 15; usage++) {
            if (!(p->buttons & (1u << (usage - 1)))) continue;
            const int pad = hid_gamepad::button_pad(p->layout, 0x09, usage);
            if (pad != kPadNone) put(pad, 1.f);
        }
        if (p->hat.up) put(kPadDUp, 1.f);     if (p->hat.down) put(kPadDDown, 1.f);
        if (p->hat.left) put(kPadDLeft, 1.f); if (p->hat.right) put(kPadDRight, 1.f);
        put(kPadLSRight, std::max(p->lx, 0.f)); put(kPadLSLeft, std::max(-p->lx, 0.f));
        put(kPadLSDown, std::max(p->ly, 0.f));  put(kPadLSUp, std::max(-p->ly, 0.f));
        put(kPadRSRight, std::max(p->rx, 0.f)); put(kPadRSLeft, std::max(-p->rx, 0.f));
        put(kPadRSDown, std::max(p->ry, 0.f));  put(kPadRSUp, std::max(-p->ry, 0.f));
        put(kPadLT, p->lt); put(kPadRT, p->rt);
        if (!NSApp.isActive && !background_live()) d.fill(0.f);
        out.emplace_back((uintptr_t)p->dev, d);
        if (pads) pads->push_back(nil);
    }
}
static void io_matched(void*, IOReturn r, void*, IOHIDDeviceRef dev) { if (r == kIOReturnSuccess && dev) io_add(dev); }
static void io_removed(void*, IOReturn r, void*, IOHIDDeviceRef dev) { if (r == kIOReturnSuccess && dev) io_remove(dev); }

static void iokit_input_init() {
    if (getenv("WWHD_NO_CONTROLLERS")) return;
    g_io_manager = IOHIDManagerCreate(kCFAllocatorDefault, kIOHIDOptionsTypeNone);
    if (!g_io_manager) { LOG("[input] IOHIDManagerCreate failed"); return; }
    NSArray* match = @[ @{@kIOHIDDeviceUsagePageKey:@(kHIDPage_GenericDesktop), @kIOHIDDeviceUsageKey:@(kHIDUsage_GD_GamePad)},
                        @{@kIOHIDDeviceUsagePageKey:@(kHIDPage_GenericDesktop), @kIOHIDDeviceUsageKey:@(kHIDUsage_GD_Joystick)} ];
    IOHIDManagerSetDeviceMatchingMultiple(g_io_manager, (__bridge CFArrayRef)match);
    IOHIDManagerRegisterDeviceMatchingCallback(g_io_manager, io_matched, nullptr);
    IOHIDManagerRegisterDeviceRemovalCallback(g_io_manager, io_removed, nullptr);
    IOHIDManagerScheduleWithRunLoop(g_io_manager, CFRunLoopGetMain(), kCFRunLoopDefaultMode);
    const IOReturn o = IOHIDManagerOpen(g_io_manager, kIOHIDOptionsTypeNone);
    if (o != kIOReturnSuccess) LOG("[input] IOHIDManagerOpen failed: 0x%X", (unsigned)o);
    LOG("[input] IOKit HID controller input ready");
}
#else
static std::string io_device_name(uintptr_t) { return "HID controller"; }
#endif

static std::string other_device_name(uintptr_t id);
static void note_dominant_labels();
// One chosen controller (platform/pad_choice.h): the others read as untouched. GameController names no
// serial or path, so identical pads wait for L + R on the one meant. held: a pad's own inputs before that.
static void choose_pad(std::vector<std::pair<uintptr_t, overlay::PadValues>>& devices, const std::vector<GCController*>& pads,
                       std::set<uintptr_t>& held) {
    std::vector<pad_choice::Device> present;
    for (size_t i = 0; i < devices.size(); i++) {
        const uintptr_t id = devices[i].first;
        present.push_back({id, "", pads[i] ? pad_name(pads[i]) : other_device_name(id), "", ""});
        for (int p = 1; p < input_map::kPadCount; p++)
            if (devices[i].second[p] > 0.6f) held.insert(id);
    }
    auto& choice = pad_choice::update(input_map::current().only_controller, present);
    if (choice.state() == pad_choice::State::kAsk)
        for (const auto& [id, d] : devices)
            if (d[input_map::kPadLB] > 0.6f && d[input_map::kPadRB] > 0.6f && choice.claim(id, present)) break;
    g_phone_mine.store(pad_mine((uintptr_t)remote_pad::kDeviceId), std::memory_order_relaxed);
    for (auto& [id, d] : devices)
        if (!pad_mine(id)) d.fill(0.f);
    static std::optional<uint64_t> last;
    static bool was = false;
    if (was != choice.restricted() || last != choice.bound()) {
        was = choice.restricted();
        last = choice.bound();
        if (!was) LOG("[input] this game reads every controller");
        else if (last) LOG("[input] this game reads one controller and ignores the others, also in the background");
        else LOG("[input] the controller chosen for this game is not there yet: every controller is ignored (%s)",
                 choice.spec().name.c_str());
        note_dominant_labels();
    }
    if (const std::string m = pad_choice::message(CACurrentMediaTime()); !m.empty()) {
        LOG("[input] %s", m.c_str());
        ss::notice(m);
    }
}

// each connected controller's values, keyed by the controller: a reconnected one is a new object
static std::vector<std::pair<uintptr_t, overlay::PadValues>> devices_values(std::vector<GCController*>* pads = nullptr) {
    std::vector<std::pair<uintptr_t, overlay::PadValues>> out;
    // Only an unambiguous Steam pair may replace a physical source. A virtual pad must never
    // disable an unrelated DualSense/Xbox/Switch pad, or arbitrarily claim one of several pads.
#ifdef WWHD_HAS_IOKIT
    unsigned steam_count = 0, virtual_count = 0;
    bool virtual_input = false;
    for (GCController* c in [GCController controllers]) if (c.extendedGamepad && steam_controller(c)) ++steam_count;
    for (const auto* p : g_io_pads) if (p->virtualPad && p->layout == hid_gamepad::Layout::kSteamVirtual) {
        ++virtual_count;
        virtual_input |= p->input_seen;
    }
#endif
    for (GCController* c in [GCController controllers]) {
#ifdef WWHD_HAS_IOKIT
        if (hid_gamepad::replace_steam_source(steam_controller(c), steam_count, virtual_count, virtual_input)) continue;
        if (io_shadowed(c)) continue;  // a GameCube adapter read through IOKit (issue #556)
#endif
        overlay::PadValues d;
        if (device_values(c, d.data())) {
            auto m = input_map::current();
            auto view = input_map::view_for(m, input_map::profile_index(m, "", pad_name(c)));
            if (input_map::gamecube_settings_chord(view, d.data())) d[input_map::kPadHome] = 1;
            out.emplace_back((uintptr_t)(__bridge void*)c, d);
            if (pads) pads->push_back(c);
        }
    }
#ifdef WWHD_HAS_IOKIT
    io_devices_values(out, pads);
#endif
    // the iPhone GamePad's controller (remote_pad.h): kept while the game is in the background, since
    // the phone is played away from this computer's keyboard and window
    if (const remote_pad::Pad r = remote_pad::pad(); r.connected && r.input.controller) {
        overlay::PadValues d;
        remote_pad::pad_values(r.input, d.data());
        // the phone sends GameController's buttonA..Y as they are; positions as for a pad on this computer
        if (const auto layout = input_map::apple_face_layout(r.info.category.c_str(), r.info.vendor.c_str());
            layout != input_map::AppleFaceLayout::kStandard) {
            const overlay::PadValues raw = d;
            for (int p = input_map::kPadA; p <= input_map::kPadY; p++) d[input_map::apple_face_input(layout, p)] = raw[p];
        }
        out.emplace_back((uintptr_t)remote_pad::kDeviceId, d);
        if (pads) pads->push_back(nil);
    }
    return out;
}
// the name a controller's bindings are kept under (Controls), for the pads without a GCController
static std::string other_device_name(uintptr_t id) {
    return id == (uintptr_t)remote_pad::kDeviceId ? std::string(remote_pad::kControllerName) : io_device_name(id);
}
static std::string pad_name(GCController* c) {
    NSString* n = c.vendorName.length ? c.vendorName : c.productCategory;
    // as the Controls window names it (a pad that names nothing would otherwise be listed blank)
    return n.length ? std::string(n.UTF8String) : std::string("Controller");
}

// every mappable controller input, 0..1, the strongest over all connected controllers
void controller_values(float* v) {
    g_gameplay_focus.store(NSApp.isActive && NSApp.keyWindow && !NSApp.modalWindow &&
                          !NSApp.keyWindow.sheetParent, std::memory_order_relaxed);
    using namespace input_map;
    for (int i = 0; i < kPadCount; i++) v[i] = 0;
    for (const auto& [id, d] : devices_values()) {
        if (!pad_mine(id)) continue;
        for (int p = 0; p < kPadCount; p++) v[p] = std::max(v[p], d[p]);
    }
}

// ---- the labels printed on a pad's face buttons (issue #78's Automatic preset)

// The letter on one face button, from its SF Symbol name ("a.circle", "xmark.circle") or its
// localized name ("Button A"). The parsing is input_map's, so input_map_test can cover the names
// real pads report. kUnknown when the host does not say.
static input_map::FaceLabel button_letter(GCControllerButtonInput* in) {
    if (!in) return input_map::FaceLabel::kUnknown;
    NSString* s = nil;
    if (@available(macOS 11.0, *)) s = in.sfSymbolsName.length ? in.sfSymbolsName : in.localizedName;
    return input_map::face_label_from_text(s.UTF8String);
}

// Connect order of the pads we have seen: GameController's own list is not that order, and the
// Automatic preset follows the first pad still connected.
static NSMutableArray<GCController*>* g_connect_order;

// What a controller has printed on its face buttons, in the order kPadA, kPadB, kPadX, kPadY
static void controller_labels(GCController* c, input_map::FaceLabel labels[4]) {
    using FL = input_map::FaceLabel;
    GCExtendedGamepad* g = c.extendedGamepad;
    GCControllerButtonInput* face[4] = {g.buttonA, g.buttonB, g.buttonX, g.buttonY};  // framework element order
    bool any = false;
    for (int i = 0; i < 4; i++) {
        labels[i] = button_letter(face[i]);
        any |= labels[i] != FL::kUnknown;
    }
    input_map::apple_face_labels(controller_face_layout(c), labels);
    // nothing printed we can read: guess the family
    if (!any) input_map::family_face_labels(c.vendorName.UTF8String, c.productCategory.UTF8String, labels);
}

static void note_dominant_labels() {
    using FL = input_map::FaceLabel;
    FL labels[4] = {FL::kUnknown, FL::kUnknown, FL::kUnknown, FL::kUnknown};
    GCController* dominant = nil;
    for (GCController* c in [g_connect_order copy]) {
        if (c.extendedGamepad && pad_mine((uintptr_t)(__bridge void*)c)) { dominant = c; break; }
    }
    if (dominant) controller_labels(dominant, labels);
#ifdef WWHD_HAS_IOKIT
    // no GameController pad: claim Xbox labels for the pad we know is Xbox-labelled (Steam's)
    else if (io_xbox_labels()) {
        labels[0] = FL::kA; labels[1] = FL::kB; labels[2] = FL::kX; labels[3] = FL::kY;
    }
#endif
    input_map::note_face_labels(labels);
    auto mapping = input_map::current();
    bool changed = false;
    bool io_gamecube = false;
#ifdef WWHD_HAS_IOKIT
    // PC-mode GameCube adapter ports (issue #556): the GameCube layout for each, as for a GameCube GCController
    for (const IokitPad* p : g_io_pads) {
        if (!p->gc_adapter) continue;
        for (int port = 0; port < gc_adapter_hid::kPorts; port++) {
            if (!p->gc.ports[port].listed(port)) continue;
            io_gamecube = true;
            changed |= input_map::auto_gamecube(mapping, "", io_port_name(p, port), true, true);
        }
    }
#endif
    input_map::note_gamecube(dominant ? gamecube_controller(dominant) : io_gamecube);
    for (GCController* c in [g_connect_order copy])
        if (c.extendedGamepad)
            changed |= input_map::auto_gamecube(mapping, "", pad_name(c), gamecube_controller(c), true);
    if (changed) input_map::set_current(mapping);
    if (dominant && input_map::apple_face_workaround(input_map::current(), controller_face_layout(dominant)))
        LOG("[input] Nintendo pad with by-label bindings: if these were the old macOS workaround, "
            "select Input > Face buttons > By position (Nintendo) or Automatic (#181). Saved bindings kept.");
}

// the latest controller_values (the timer below), for the settings overlay's navigation
static float g_host_values[input_map::kPadCount];
void host_controller_values(float* v) {
    std::lock_guard<std::mutex> lk(g_mu);
    std::copy(g_host_values, g_host_values + input_map::kPadCount, v);
}

void held_keys(bool* keys) {
    std::lock_guard<std::mutex> lk(g_mu);
    for (int i = 0; i < 256; i++) keys[i] = g_keys[i] || g_script_keys[i];
}

void release_keys() {
    mods::fast_forward_reset();
    mods::lock_on_reset();
    mods::quick_use_reset();
    std::lock_guard<std::mutex> lk(g_mu);
    g_mouse_bindings.consume();
    memset(g_keys, 0, sizeof(g_keys));
}

// ---- Controller rumble (GameController haptics, through CoreHaptics).
//
// Any pad GameController reports haptics for gets a continuous haptic whose intensity follows the
// strength rumble.h asks for, so this is not tied to one controller: the Steam Controller on
// macOS 27+, a DualSense and others all work the same way. The game's requests are kept by
// rumble.h; rumble::host_level is the strength to run at (0 while the Rumble option is off).
struct HapticPad {
    __strong GCController* controller = nil;
    __strong CHHapticEngine* engine = nil;
    __strong id<CHHapticPatternPlayer> player = nil;
    float last = 0.f;
    bool ready = false;
    double retry_after = 0;
    double log_after = 0;
};
static std::vector<HapticPad> g_haptics;  // main thread only
static std::atomic<bool> g_has_haptics{false};
static bool g_haptics_shutdown = false;

static void haptic_error(HapticPad& h, const char* operation, NSError* error) {
    const double now = CACurrentMediaTime();
    if (now < h.log_after) return;
    h.log_after = now + 5.0;
    LOG("[rumble] %s: %s failed: %s", (h.controller.vendorName ?: @"controller").UTF8String,
        operation, error ? error.description.UTF8String : "no error details returned");
}

// CoreHaptics invokes these handlers on its own queue. Resolve the controller and engine on
// the main queue; an old engine's late callback cannot invalidate a reconnected controller.
static void haptic_invalidated(GCController* controller, CHHapticEngine* engine) {
    for (auto& h : g_haptics) if (h.controller == controller && h.engine == engine) {
        if (h.player) [h.player stopAtTime:0 error:nil];
        h.player = nil;
        h.last = 0;
        h.ready = false;
        h.retry_after = CACurrentMediaTime() + 0.1;
        break;
    }
}
static void haptic_start(GCController* c) {
    if (g_haptics_shutdown || !c.haptics) return;
    for (const auto& h : g_haptics) if (h.controller == c) return;
    CHHapticEngine* engine = [c.haptics createEngineWithLocality:GCHapticsLocalityDefault];
    if (!engine) {
        LOG("[rumble] %s: create engine failed", (c.vendorName ?: @"controller").UTF8String);
        return;
    }
    __weak GCController* weakController = c;
    __weak CHHapticEngine* weakEngine = engine;
    engine.resetHandler = ^{
        dispatch_async(dispatch_get_main_queue(), ^{ haptic_invalidated(weakController, weakEngine); });
    };
    engine.stoppedHandler = ^(CHHapticEngineStoppedReason) {
        dispatch_async(dispatch_get_main_queue(), ^{ haptic_invalidated(weakController, weakEngine); });
    };
    g_haptics.push_back({c, engine, nil, 0.f, false, 0, 0});
    g_has_haptics.store(true, std::memory_order_relaxed);
    LOG("[rumble] host: %s motors ready", (c.vendorName ?: @"controller").UTF8String);
}
static void haptic_stop(GCController* c) {
    for (auto it = g_haptics.begin(); it != g_haptics.end(); ++it) {
        if (it->controller != c) continue;
        it->engine.resetHandler = ^{};
        it->engine.stoppedHandler = ^(CHHapticEngineStoppedReason) {};
        NSError* error = nil;
        if (it->player && ![it->player stopAtTime:0 error:&error]) haptic_error(*it, "stop player", error);
        [it->engine stopWithCompletionHandler:nil];
        g_haptics.erase(it);
        g_has_haptics.store(!g_haptics.empty(), std::memory_order_relaxed);
        return;
    }
}
// Keep one player while rumble is nonzero, and update its intensity in place. Zero always stops
// immediately, including a final strength change smaller than the update epsilon.
// N.B. A controller's haptics rejects the loopable advanced player
// (createAdvancedPlayerWithPattern fails with ServerInitFailed), so a long continuous event
// stands in for its loop and the plain player is used.
static void haptic_apply(HapticPad& h, float level) {
    if (!std::isfinite(level) || level <= 0.f) {
        NSError* error = nil;
        if (h.player && ![h.player stopAtTime:0 error:&error]) {
            haptic_error(h, "stop player", error);
            [h.engine stopWithCompletionHandler:nil];
            h.ready = false;
        }
        if (h.last != 0 && rumble::log_enabled()) LOG("[rumble] host: %s motor 0", (h.controller.vendorName ?: @"controller").UTF8String);
        h.player = nil;
        h.last = 0;
        return;
    }
    const double now = CACurrentMediaTime();
    if (now < h.retry_after) return;
    NSError* err = nil;
    if (!h.ready) {
        if (![h.engine startAndReturnError:&err]) {
            haptic_error(h, "start engine", err);
            h.retry_after = now + 1.0;
            return;
        }
        h.ready = true;
    }
    const char* operation = "create pattern";
    bool created = false;
    if (!h.player) {
        CHHapticEventParameter* intensity = [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity value:1.f];
        CHHapticEventParameter* sharpness = [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticSharpness value:0.5];
        CHHapticEvent* event = [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous parameters:@[intensity, sharpness] relativeTime:0 duration:3600.0];
        CHHapticPattern* pattern = [[CHHapticPattern alloc] initWithEvents:@[event] parameters:@[] error:&err];
        if (pattern) {
            operation = "create player";
            h.player = [h.engine createPlayerWithPattern:pattern error:&err];
        }
        created = true;
    }
    if (h.player && (created || std::fabs(level - h.last) >= 0.001f)) {
        CHHapticDynamicParameter* intensity = [[CHHapticDynamicParameter alloc] initWithParameterID:CHHapticDynamicParameterIDHapticIntensityControl value:level relativeTime:0];
        // CoreHaptics accepts dynamic updates on a running player. Start before the first send.
        operation = "start player";
        const bool started = !created || [h.player startAtTime:0 error:&err];
        if (started) {
            operation = "send intensity";
            if ([h.player sendParameters:@[intensity] atTime:0 error:&err]) {
                if (rumble::log_enabled()) LOG("[rumble] host: %s motor %.3f", (h.controller.vendorName ?: @"controller").UTF8String, level);
                h.last = level;
                return;
            }
        }
    } else if (h.player) return;
    haptic_error(h, operation, err);
    // A reset can race an API call. Retry at a bounded rate rather than rebuilding every tick.
    if (h.player) [h.player stopAtTime:0 error:nil];
    h.player = nil;
    h.last = 0;
    h.ready = false;
    h.retry_after = now + 1.0;
}
static void haptic_tick() {
    if (g_haptics_shutdown || g_haptics.empty()) return;
    float level = std::max(0.f, std::min(1.f, rumble::host_level(1000000 / 60)));
    // as on the SDL hosts (input_sdl.cpp): the game cannot stop the motors from there while the
    // settings overlay holds the input, and they stay still while the app is not focused, unless
    // "Controller input in the background" is on
    if (overlay::is_open() || !(window_focused() || background_live())) level = 0.f;
    for (auto& h : g_haptics) haptic_apply(h, pad_mine((uintptr_t)(__bridge void*)h.controller) ? level : 0.f);
}
bool has_rumble() { return g_has_haptics.load(std::memory_order_relaxed); }
// Ordinary AppKit termination calls this before its _Exit. std::exit from the guest thread
// uses the same main-thread cleanup through the atexit hook while the AppKit loop is alive.
void shutdown_rumble() {
    if (![NSThread isMainThread]) {
        dispatch_sync(dispatch_get_main_queue(), ^{ shutdown_rumble(); });
        return;
    }
    g_haptics_shutdown = true;
    // Submit every motor stop before waiting for engine shutdown. Completion callbacks run on
    // CoreHaptics' queue; never wait indefinitely for a disconnected or failing device.
    dispatch_group_t stopped = dispatch_group_create();
    for (auto& h : g_haptics) {
        h.engine.resetHandler = ^{};
        h.engine.stoppedHandler = ^(CHHapticEngineStoppedReason) {};
        NSError* error = nil;
        if (h.player && ![h.player stopAtTime:0 error:&error]) haptic_error(h, "stop player on quit", error);
        dispatch_group_enter(stopped);
        [h.engine stopWithCompletionHandler:^(NSError* stopError) {
            if (stopError) LOG("[rumble] stop engine on quit failed: %s", stopError.description.UTF8String);
            dispatch_group_leave(stopped);
        }];
    }
    if (dispatch_group_wait(stopped, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 2)))
        LOG("[rumble] timed out waiting for engine shutdown");
    g_haptics.clear();
    g_has_haptics.store(false, std::memory_order_relaxed);
}
// The crash handler calls this from a signal (main.cpp, issue #35) and must stay async-signal-safe,
// so it does not touch CoreHaptics; the engines stop with the process.
void stop_rumble_now() {}

// modifier keys arrive as flagsChanged; the device-dependent bits tell left from right
static bool modifier_down(uint16_t code, NSEventModifierFlags f) {
    switch (code) {
    case kVK_Shift: return f & 0x02;          // NX_DEVICELSHIFTKEYMASK
    case kVK_RightShift: return f & 0x04;     // NX_DEVICERSHIFTKEYMASK
    case kVK_Control: return f & 0x01;        // NX_DEVICELCTLKEYMASK
    case kVK_RightControl: return f & 0x2000; // NX_DEVICERCTLKEYMASK
    case kVK_Option: return f & 0x20;         // NX_DEVICELALTKEYMASK
    case kVK_RightOption: return f & 0x40;    // NX_DEVICERALTKEYMASK
    case kVK_CapsLock: return f & NSEventModifierFlagCapsLock;
    default: return false;
    }
}

// debug: WWHD_TEST_POST_KEYS=300:F1,400:Cmd+Comma,410:Down,420:Return,430:K/30 (held 30 frames) posts key presses (down, then up) at TV frames
// into the app's event queue, so they take the real path (event monitors, menu key equivalents) even
// in hidden test runs. Only the settings overlay and the menus react to them, not the game.
// 500:Text=Tetra types text (one key press per character, carrying it) into the game's text prompt.
static const NSTimeInterval kTestKeyTimestamp = 4242.0;
static void start_test_keys() {
    const char* e = getenv("WWHD_TEST_POST_KEYS");
    if (!e || !*e) return;
    struct Press { uint64_t frame; uint16_t code; NSEventModifierFlags flags; NSString* chars; uint64_t hold; };
    auto presses = std::make_shared<std::vector<Press>>();
    for (const char* p = e; *p;) {
        char* end;
        uint64_t f = strtoull(p, &end, 10);
        if (*end != ':') break;
        p = end + 1;
        size_t len = strcspn(p, ",");
        std::string k(p, len);
        p += len + (p[len] == ',');
        Press pr{f, 0, 0, @"", 0};
        if (k.rfind("Text=", 0) == 0) {  // one press per character (key code: the A key; the characters count)
            NSString* t = [NSString stringWithUTF8String:k.c_str() + 5];
            for (NSUInteger i = 0; i < t.length; i++)
                presses->push_back({f + i * 2, kVK_ANSI_A, 0, [t substringWithRange:NSMakeRange(i, 1)], 0});
            continue;
        }
        if (size_t sl = k.find('/'); sl != std::string::npos) {  // Key/<frames>: held that many frames
            pr.hold = strtoull(k.c_str() + sl + 1, nullptr, 10);
            k.resize(sl);
        }
        for (;;) {
            if (k.rfind("Cmd+",0)==0) { pr.flags |= NSEventModifierFlagCommand; k=k.substr(4); }
            else if (k.rfind("Shift+",0)==0) { pr.flags |= NSEventModifierFlagShift; k=k.substr(6); }
            else if (k.rfind("Ctrl+",0)==0) { pr.flags |= NSEventModifierFlagControl; k=k.substr(5); }
            else if (k.rfind("Alt+",0)==0) { pr.flags |= NSEventModifierFlagOption; k=k.substr(4); }
            else break;
        }
        if (k == "F1") { pr.code = kVK_F1; pr.chars = [NSString stringWithFormat:@"%C", (unichar)NSF1FunctionKey]; pr.flags |= NSEventModifierFlagFunction; }
        else if (k == "Comma") { pr.code = kVK_ANSI_Comma; pr.chars = @","; }
        else if (k == "Escape") { pr.code = kVK_Escape; pr.chars = @"\x1b"; }
        else if (int c = input_map::key_from_id(k); c != input_map::kNoKey) pr.code = (uint16_t)c;  // controls.json key names
        else { LOG("[input] WWHD_TEST_POST_KEYS: unknown key %s", k.c_str()); continue; }
        presses->push_back(pr);
    }
    // a held key: its key up as a separate entry, later
    for (size_t i = 0, n = presses->size(); i < n; i++)
        if ((*presses)[i].hold) {
            Press up = (*presses)[i];
            up.frame += up.hold;
            up.hold = ~0ull;  // marks the release
            presses->push_back(up);
        }
    std::stable_sort(presses->begin(), presses->end(), [](const Press& a, const Press& b) { return a.frame < b.frame; });
    [NSTimer scheduledTimerWithTimeInterval:1.0 / 120 repeats:YES block:^(NSTimer* t) {
        uint64_t frame = render::frame_count();
        while (!presses->empty() && frame >= presses->front().frame) {
            Press pr = presses->front();
            presses->erase(presses->begin());
            LOG("[input] test key %s%u %s at frame %llu", pr.flags & NSEventModifierFlagCommand ? "Cmd+" : "", pr.code,
                pr.hold == ~0ull ? "up" : pr.hold ? "down" : "press", (unsigned long long)frame);
            std::vector<NSEventType> types = pr.hold == ~0ull ? std::vector<NSEventType>{NSEventTypeKeyUp}
                                             : pr.hold         ? std::vector<NSEventType>{NSEventTypeKeyDown}
                                                               : std::vector<NSEventType>{NSEventTypeKeyDown, NSEventTypeKeyUp};
            for (NSEventType type : types) {
                NSEvent* ev = [NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:pr.flags timestamp:kTestKeyTimestamp
                                           windowNumber:0 context:nil characters:pr.chars charactersIgnoringModifiers:pr.chars
                                              isARepeat:NO keyCode:pr.code];
                [NSApp postEvent:ev atStart:NO];
            }
        }
        if (presses->empty()) [t invalidate];
    }];
}

// ---- motion sensors (motion/motion.h) ----
// GameController.framework reports the gyro and accelerometer of DualSense, DualShock 4, Switch Pro and
// Joy-Con controllers (macOS 11+). Its frame (as CoreMotion's, for a controller lying flat): x right, y
// towards the top (away from the player), z up out of the face; acceleration in g with gravity's sign
// (at rest flat: z = -1). motion.h takes SDL's frame (x right, y up, z towards the player, m/s^2 of
// specific force), so: sdl = (x, z, -y), acceleration negated.
// WWHD_GYRO_LOG=1 logs a raw sample twice a second (to check the axes with a new controller).
static void update_motion_sensors() API_AVAILABLE(macos(11.0)) {
    const bool want = motion::wants_controller_sensors() && !getenv("WWHD_NO_HOST_INPUT");
    static NSMutableSet* active = [NSMutableSet set];  // controllers whose handler is installed
    int n = 0;
    NSArray<GCController*>* connected = [GCController controllers];
    // controllers that went away: their handler goes with them (a reconnected controller is a new object)
    for (GCController* c in [active allObjects])
        if (![connected containsObject:c]) {
            [active removeObject:c];
            c.motion.valueChangedHandler = nil;
            motion::controller_gone((uint64_t)(uintptr_t)(__bridge void*)c);
        }
    for (GCController* c in connected) {
        GCMotion* m = c.motion;
        if (!m || !m.hasRotationRate) continue;
        const bool mine = pad_mine((uintptr_t)(__bridge void*)c), wanted = want && mine;
        if (mine) n++;
        const bool on = [active containsObject:c];
        // the system can switch a controller's sensors off (another app, sleep); while the gyro is wanted they
        // are switched on again (this runs every quarter second)
        if (wanted && on && m.sensorsRequireManualActivation && !m.sensorsActive) {
            LOG("[gyro] %s: its motion sensors were off, switching them on again", c.vendorName.UTF8String ?: "controller");
            m.sensorsActive = YES;
        }
        if (wanted == on) continue;
        if (wanted) {
            [active addObject:c];
            if (m.sensorsRequireManualActivation) m.sensorsActive = YES;
            const uint64_t id = (uint64_t)(uintptr_t)(__bridge void*)c;
            m.valueChangedHandler = ^(GCMotion* mm) {
                if (overlay::blocks_input()) return;
                GCRotationRate r = mm.rotationRate;
                GCAcceleration a = mm.hasGravityAndUserAcceleration
                                       ? GCAcceleration{mm.gravity.x + mm.userAcceleration.x, mm.gravity.y + mm.userAcceleration.y,
                                                        mm.gravity.z + mm.userAcceleration.z}
                                       : mm.acceleration;
                const float g = 9.80665f;
                float gyro[3] = {(float)r.x, (float)r.z, (float)-r.y};
                float acc[3] = {(float)-a.x * g, (float)-a.z * g, (float)a.y * g};
                static const bool log = getenv("WWHD_GYRO_LOG") != nullptr;
                static double last_log = 0;
                if (log && CACurrentMediaTime() - last_log > 0.5) {
                    last_log = CACurrentMediaTime();
                    LOG("[gyro] GameController raw: rate %.3f %.3f %.3f rad/s, acc %.3f %.3f %.3f g", r.x, r.y, r.z, a.x, a.y, a.z);
                }
                motion::controller_sample(id, 0, gyro, acc);
            };
        } else {
            [active removeObject:c];
            m.valueChangedHandler = nil;
            if (m.sensorsRequireManualActivation) m.sensorsActive = NO;
            motion::controller_gone((uint64_t)(uintptr_t)(__bridge void*)c);
        }
    }
    motion::set_gyro_controllers(n);
}

void init() {
    if (const char* v = getenv("WWHD_OVERLAY_MOUSE_HANDOFF"); v && !strcmp(v,"0"))
        LOG("[overlay] diagnostic mouse handoff disabled (WWHD_OVERLAY_MOUSE_HANDOFF=0)");
    input_map::load_startup();
    start_test_keys();
#ifdef WWHD_HAS_IOKIT
    iokit_input_init();  // HID gamepads GameController.framework does not surface (Steam Input's pad)
#endif
    remote_pad::set_host_supported();  // Settings > Controls offers the iPhone GamePad
    remote_pad::start_from_env();      // WWHD_REMOTE_PAD=1 keeps it on (else the setting decides)
    NSEventMask mask = NSEventMaskKeyDown | NSEventMaskKeyUp | NSEventMaskFlagsChanged;
    [NSEvent addLocalMonitorForEventsMatchingMask:mask handler:^NSEvent*(NSEvent* e) {
        // keep Cmd-Q etc.; in an overlay text field the editing shortcuts (Cmd+A/C/V/X/Z) go to the overlay
        if (e.modifierFlags & NSEventModifierFlagCommand) {
            const uint16_t k = e.keyCode;
            const bool editing = k == kVK_ANSI_A || k == kVK_ANSI_C || k == kVK_ANSI_V || k == kVK_ANSI_X || k == kVK_ANSI_Z;
            if (!(editing && overlay::wants_text())) return e;
            if (k == kVK_ANSI_V && e.type == NSEventTypeKeyDown) {
                NSString* s = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
                overlay::set_clipboard_text(s ? s.UTF8String : "");
            }
        }
        if (NSApp.keyWindow.sheetParent || NSApp.modalWindow) return e;  // text prompt has focus
        if (gfx::controls_window_is_key()) return e;  // Controls window: keys go to it, not the game
        uint16_t code = e.keyCode & 0xFF;
        const bool posted = e.timestamp == kTestKeyTimestamp;  // WWHD_TEST_POST_KEYS
        if (getenv("WWHD_NO_HOST_INPUT") && !posted) return e;
        {
            // settings overlay (overlay/overlay.h): the Settings key (Esc, F1) opens and closes it, Esc frees a
            // captured mouse first (before mods::host_key_down below); while open it has the keyboard
            NSEventModifierFlags f = e.modifierFlags;
            int m = (f & NSEventModifierFlagShift ? overlay::kShift : 0) | (f & NSEventModifierFlagControl ? overlay::kCtrl : 0) |
                    (f & NSEventModifierFlagOption ? overlay::kAlt : 0) | (f & NSEventModifierFlagCommand ? overlay::kSuper : 0);
            bool down = e.type == NSEventTypeKeyDown || (e.type == NSEventTypeFlagsChanged && modifier_down(code, f));
            bool repeat = e.type != NSEventTypeFlagsChanged && e.isARepeat;
            if (gfx::text_input_key((__bridge void*)e)) return nil;  // the game's text prompt: typed text
            if (overlay::key(code, down, repeat, m)) {
                // typed characters for the overlay's text fields (not shortcuts, not function/arrow keys)
                if (e.type == NSEventTypeKeyDown && !(m & (overlay::kCtrl | overlay::kSuper)) && (overlay::is_open() || overlay::wants_text())) {
                    NSString* chars = e.characters ?: @"";
                    NSMutableString* typed = [NSMutableString string];
                    for (NSUInteger i = 0; i < chars.length; ++i) {
                        unichar c = [chars characterAtIndex:i];
                        if (c < 0x20 || c == 0x7F || (c >= 0xF700 && c <= 0xF8FF)) continue;  // control, NSF*FunctionKey
                        [typed appendFormat:@"%C", c];
                    }
                    if (typed.length) overlay::text(typed.UTF8String);
                }
                return nil;
            }
            if (posted) return nil;  // test keys only reach the overlay
        }
        std::lock_guard<std::mutex> lk(g_mu);
        if (e.type == NSEventTypeKeyDown && !e.isARepeat && mods::host_key_down(code)) return nil;  // e.g. Esc releases the mouse
        if (e.type == NSEventTypeKeyDown && !e.isARepeat && gfx::menu_hotkey(code)) return nil;
        // a repeat never presses a key: one held down while the overlay or the text prompt had the keyboard
        // (Enter that confirmed a name) stays out of the game until pressed again
        if (e.type == NSEventTypeKeyDown) g_keys[code] = g_keys[code] || !e.isARepeat;
        else if (e.type == NSEventTypeKeyUp) g_keys[code] = false;
        else g_keys[code] = modifier_down(code, e.modifierFlags);
        return nil;  // swallow, no system beep
    }];
    // drop held keys when the window loses focus
    [[NSNotificationCenter defaultCenter] addObserverForName:NSApplicationDidResignActiveNotification
                                                      object:nil queue:nil usingBlock:^(NSNotification*) {
        release_keys();
    }];
    apply_background_controllers();  // before discovery; the poll below follows later changes
    [GCController startWirelessControllerDiscoveryWithCompletionHandler:nil];
    // the Automatic face preset follows the pad that was plugged in first (issue #78 follow-up)
    g_connect_order = [NSMutableArray array];
    for (GCController* c in [GCController controllers]) { [g_connect_order addObject:c]; haptic_start(c); log_controller(c); }
    NSNotificationCenter* nc = [NSNotificationCenter defaultCenter];
    [nc addObserverForName:GCControllerDidConnectNotification object:nil queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification* n) {
        GCController* c = n.object;
        if (c && ![g_connect_order containsObject:c]) [g_connect_order addObject:c];
        log_controller(c);
        haptic_start(c);
        note_dominant_labels();
    }];
    [nc addObserverForName:GCControllerDidDisconnectNotification object:nil queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification* n) {
        haptic_stop(n.object);
        [g_connect_order removeObject:n.object];
        note_dominant_labels();
    }];
    note_dominant_labels();
    std::atexit(shutdown_rumble);
    // Common modes keep motor updates running during window/menu tracking.
    NSTimer* inputTimer = [NSTimer scheduledTimerWithTimeInterval:1.0 / 240 repeats:YES block:^(NSTimer*) {
        float v[input_map::kPadCount], game[input_map::kPadCount];
        // inputs held while the overlay or the text prompt had them stay from the game until released,
        // one gate per controller as on the SDL host (overlay/release_gate.h, issue #153); the overlay
        // polls the Home / Select shortcut on its frame (and the platform shortcuts: an input one took
        // counts as captured, overlay/extensions.h)
        g_window_focus.store(NSApp.isActive, std::memory_order_relaxed);
        apply_background_controllers();
        static overlay::DeviceGates<uintptr_t> gates;
        std::vector<GCController*> pads;
        auto devices = devices_values(&pads);
        std::set<uintptr_t> held;
        choose_pad(devices, pads, held);
        std::vector<overlay::PadValues> gated;
        gates.combine(devices, overlay::captures() || overlay::shortcut_took_input(), v, game, &gated);
        static uint32_t layout_generation = 0;
        if (layout_generation != input_map::generation()) {
            note_dominant_labels(); layout_generation = input_map::generation();
        }
        const input_map::Mapping current = input_map::current();
        input_map::consume_shortcut_buttons(current, v, game);
        overlay::hold_select_for_settings(~0ull, game);
        PadState s;
        if (current.controllers.empty() && !current.preset.saved && !current.preset.gamecube) {
            s = input_map::controller_state(current, game);
        } else {  // each controller through its own bindings (by name on this host)
            static std::map<uintptr_t, input_map::StartGate> start_gates;
            std::erase_if(start_gates, [&](const auto& e) {
                return std::none_of(devices.begin(), devices.end(), [&](const auto& d) { return d.first == e.first; });
            });
            for (size_t i = 0; i < gated.size(); i++) {
                input_map::consume_shortcut_buttons(current, v, gated[i].data());
                overlay::hold_select_for_settings(uint64_t(devices[i].first), gated[i].data());
                auto& gate = start_gates[devices[i].first];
                if (overlay::captures()) gate = {};
                s = input_map::combine(s, gate.read(input_map::view_for(current,
                    input_map::profile_index(current, "", pads[i] ? pad_name(pads[i]) : other_device_name(devices[i].first))), gated[i].data()));
            }
        }
        // the one in use, the setup offer on a new controller's first press, Controller details
        static std::set<uintptr_t> known;
        static uintptr_t active = 0;
        std::vector<ControllerInfo> infos;
        for (size_t i = 0; i < devices.size(); i++) {
            GCController* c = pads[i];
            const std::string name = c ? pad_name(c) : other_device_name(devices[i].first);
            bool pressed = false;
            for (int p = 1; p < input_map::kPadCount; p++) pressed |= devices[i].second[p] > 0.6f;
            // its face labels, for Controller details and Automatic prompts (issue #459)
            input_map::FaceLabel labels[4] = {};
            bool gamecube = c && gamecube_controller(c);
            if (c) controller_labels(c, labels);
            const bool phone = devices[i].first == (uintptr_t)remote_pad::kDeviceId;
            if (phone) {  // the controller on the iPhone GamePad, as the phone describes it
                const remote_pad::Pad r = remote_pad::pad();
                const char* faces[4] = {r.info.faces[0].c_str(), r.info.faces[1].c_str(), r.info.faces[2].c_str(),
                                        r.info.faces[3].c_str()};
                if (!r.info.name.empty())
                    input_map::named_face_labels(r.info.vendor.c_str(), r.info.category.c_str(), faces, labels);
                gamecube = input_map::gamecube_named(r.info.vendor.c_str(), r.info.category.c_str());
            }
#ifdef WWHD_HAS_IOKIT
            const IokitPad* io_pad = c ? nullptr : io_pad_for(devices[i].first);
            if (io_pad && !io_pad->gc_adapter && hid_gamepad::xbox_labelled(io_pad->layout)) {
                labels[0] = input_map::FaceLabel::kA; labels[1] = input_map::FaceLabel::kB;
                labels[2] = input_map::FaceLabel::kX; labels[3] = input_map::FaceLabel::kY;
            }
            if (io_pad && io_pad->gc_adapter) gamecube = true;  // PC-mode GameCube adapter port (issue #556)
#endif
            // (the phone's labels may arrive or change while it is in use: unchanged values are no-ops)
            if ((pressed && devices[i].first != active) || (phone && devices[i].first == active)) {
                active = devices[i].first;
                input_map::set_active_controller("", name, input_map::pad_family_from_labels(labels), gamecube);
            }
            if (pressed && known.insert(devices[i].first).second && input_map::setup_offer_due(current, "", name, false))
                overlay::offer_controller_setup("", name);
            ControllerInfo info;
            info.id = devices[i].first;
            info.name = name;
            info.active = devices[i].first == active;
            info.held = held.count(devices[i].first) != 0;
            info.ignored = !pad_mine(devices[i].first);
            info.values.assign(devices[i].second.begin(), devices[i].second.end());
            if (c && c.productCategory) info.type = c.productCategory.UTF8String;
            if (gamecube) info.type = "gamecube-apple";
            if (devices[i].first == (uintptr_t)remote_pad::kDeviceId) {
                const remote_pad::Pad r = remote_pad::pad();
                info.type = r.controller.empty() ? "iPhone" : r.controller;
                info.connection = "wireless";
                info.gyro = info.accel = true;
            }
#ifdef WWHD_HAS_IOKIT
            if (io_pad) {
                // a GameCube adapter port: its letters A/B/X/Y on the A/B/X/Y inputs, the gamecube-apple table
                info.type = io_pad->gc_adapter ? "gamecube-apple" : "HID gamepad";
                info.vendor = io_pad->vendor;
                info.product = io_pad->product;
            }
#endif
            if (@available(macOS 11.0, *)) {
                info.rumble = c && c.haptics != nil;
                if (c && c.battery) {
                    info.battery = int(std::lround(c.battery.batteryLevel * 100));
                    info.power = c.battery.batteryState == GCDeviceBatteryStateCharging ? "charging"
                               : c.battery.batteryState == GCDeviceBatteryStateFull     ? "charged"
                               : c.battery.batteryState == GCDeviceBatteryStateDischarging ? "on battery" : "unknown";
                }
                info.led = c && c.light != nil;
            }
            if (c) info.gyro = info.accel = c.motion != nil;
            for (int k = 0; k < 4; k++) info.labels[k] = uint8_t(labels[k]);
            infos.push_back(std::move(info));
        }
        {
            std::lock_guard<std::mutex> lk(g_mu);
            g_pad = s;
            std::copy(v, v + input_map::kPadCount, g_host_values);
            g_infos = std::move(infos);
        }
        // gyro: sensors on or off with the source, the recalibrate binding, the mouse gyro's capture
        static int tick = 0;
        if (@available(macOS 11.0, *)) if (tick++ % 60 == 0) update_motion_sensors();
        if (!overlay::blocks_input() && !getenv("WWHD_NO_HOST_INPUT")) {
            bool keys[256];
            {
                std::lock_guard<std::mutex> lk(g_mu);
                std::copy(g_keys, g_keys + 256, keys);
            }
            motion::poll_recalibrate(game, keys);
            screenshot::poll_controller(game);  // a controller input bound to Screenshot
        }
        // a controller press names the device in use (the pointer in the game's menus, issue #733)
        mods::note_controller_input(s.buttons || std::fabs(s.lx) > 0.5f || std::fabs(s.ly) > 0.5f ||
                                    std::fabs(s.rx) > 0.5f || std::fabs(s.ry) > 0.5f);
        mods::update_mouse();  // the game's menus and the pointer, the mouse gyro's capture
        haptic_tick();  // controller motors, from rumble.h's requested strength
        // the iPhone GamePad's motor (remote_pad.h): the phone is played away from this window, so
        // window focus does not matter; the settings overlay holds the input, as for the motors above
        remote_pad::rumble(overlay::is_open() || !g_phone_mine.load() ? 0.f : std::clamp(rumble::host_level(1000000 / 60), 0.f, 1.f));
    }];
    [[NSRunLoop mainRunLoop] addTimer:inputTimer forMode:NSRunLoopCommonModes];
}

// debug: WWHD_PRESS=1000-1010:8000,1500-1505:0008 holds VPAD buttons (hex) during TV frame ranges
struct Press { uint64_t from, to; uint32_t bits; };
static std::vector<Press> scripted() {
    std::vector<Press> v;
    if (const char* e = getenv("WWHD_PRESS")) {
        unsigned long long a, b; unsigned bits; int n;
        while (sscanf(e, "%llu-%llu:%x%n", &a, &b, &bits, &n) == 3) {
            v.push_back({a, b, bits});
            e += n;
            if (*e != ',') break;
            e++;
        }
    }
    return v;
}

// debug: WWHD_KEYS=1200-1210:K,1300-1305:LeftShift+J holds keyboard keys (input_map key names)
// during TV frame ranges. Unlike WWHD_PRESS they go through the controls mapping, so a test can
// check a remapped controls file (also with WWHD_NO_HOST_INPUT=1).
struct KeyPress { uint64_t from, to; std::vector<int> codes; };
static std::vector<KeyPress> scripted_keys() {
    std::vector<KeyPress> v;
    if (const char* e = getenv("WWHD_KEYS")) {
        unsigned long long a, b; int n;
        while (sscanf(e, "%llu-%llu:%n", &a, &b, &n) == 2) {
            e += n;
            KeyPress kp{a, b, {}};
            for (;;) {
                size_t len = strcspn(e, "+,");
                int code = input_map::key_from_id(std::string(e, len));
                if (code == input_map::kNoKey) LOG("[input] WWHD_KEYS: unknown key %.*s", (int)len, e);
                else kp.codes.push_back(code);
                e += len;
                if (*e != '+') break;
                e++;
            }
            v.push_back(kp);
            if (*e != ',') break;
            e++;
        }
    }
    return v;
}

// debug: WWHD_STICK=9400-9600:0:1,... holds the left stick at (x, y) during TV frame ranges
// (WWHD_RSTICK: the same for the right stick)
struct Stick { uint64_t from, to; float x, y; };
static std::vector<Stick> scripted_stick(const char* var = "WWHD_STICK") {
    std::vector<Stick> v;
    if (const char* e = getenv(var)) {
        unsigned long long a, b; float x, y; int n;
        while (sscanf(e, "%llu-%llu:%f:%f%n", &a, &b, &x, &y, &n) == 4) {
            v.push_back({a, b, x, y});
            e += n;
            if (*e != ',') break;
            e++;
        }
    }
    return v;
}

// debug: timed test scenario, in real seconds from TV frame WWHD_TEST_ORIGIN (so a 30 fps and a 60 fps
// run get the same input at the same real time):
//   WWHD_TEST_STICK=2-5:0:1,...   left stick (x, y) from 2 s to 5 s
//   WWHD_TEST_RSTICK=2-5:1:0,...  right stick
//   WWHD_TEST_PRESS=3-3.1:8000    buttons (hex)
//   WWHD_TEST_MODE=1@0.5          60 fps mode at 0.5 s (0 off, 1 interpolation; 2, the retired True 60, = 1 at 60 fps)
//   WWHD_TEST_END=12              writes the file "test_done" at 12 s (the test script stops the game)
//   WWHD_TEST_PRO=2.5             the keyboard/controller act as a Pro Controller from 2.5 s (as the player's choice)
namespace {
struct TimedStick { double from, to; float x, y; };
struct TimedPress { double from, to; uint32_t bits; };
struct Scenario {
    uint64_t origin = 0;
    std::vector<TimedStick> sticks, rsticks;
    std::vector<TimedPress> presses;
    int mode = -1;
    double mode_at = 0, end = 0, pro_at = -1;
    Scenario() {
        if (const char* e = getenv("WWHD_TEST_ORIGIN")) origin = strtoull(e, nullptr, 10);
        auto timed_sticks = [](const char* e, std::vector<TimedStick>& out) {
            double a, b; float x, y; int n;
            while (e && sscanf(e, "%lf-%lf:%f:%f%n", &a, &b, &x, &y, &n) == 4) {
                out.push_back({a, b, x, y});
                e += n;
                if (*e != ',') break;
                e++;
            }
        };
        timed_sticks(getenv("WWHD_TEST_STICK"), sticks);
        timed_sticks(getenv("WWHD_TEST_RSTICK"), rsticks);
        if (const char* e = getenv("WWHD_TEST_PRESS")) {
            double a, b; unsigned bits; int n;
            while (sscanf(e, "%lf-%lf:%x%n", &a, &b, &bits, &n) == 3) {
                presses.push_back({a, b, bits});
                e += n;
                if (*e != ',') break;
                e++;
            }
        }
        if (const char* e = getenv("WWHD_TEST_MODE")) sscanf(e, "%d@%lf", &mode, &mode_at);
        if (const char* e = getenv("WWHD_TEST_END")) end = atof(e);
        if (const char* e = getenv("WWHD_TEST_PRO")) pro_at = atof(e);
    }
};
}  // namespace
}  // namespace input
namespace interp { void set_mode(int m); uint64_t logic_steps(); double input_step_offset(); }
namespace test_aids { void tick(double t, bool ended); void set_origin_step(uint64_t s); }
namespace t60 { void test_scenario_time(double t); }
namespace ss { void test_origin_reseed(); uint64_t test_scenario_paused(uint64_t now); }
namespace input {
// WWHD_TEST_TOUCH=t0-t1:x:y,...: touches the GamePad screen at (x, y) (0..1) during scenario times (seconds). This is
// the variable's meaning whenever a scenario origin is set (WWHD_TEST_ORIGIN / WWHD_TEST_ORIGIN_LOAD); without one it
// is display_modes.cpp's frame-timed press in TV window coordinates, which then skips it while a scenario is set.
// A frame-timed touch in a scenario run: WWHD_TEST_DRC_TOUCH (TV frames, GamePad coordinates).
static bool g_test_touch = false;
static float g_test_tx = 0, g_test_ty = 0;
static void apply_scenario(PadState& s) {
    static Scenario sc;
    // WWHD_TEST_ORIGIN_LOAD=n: the scenario starts n logic steps after the last save-state load (a
    // load completes asynchronously, so a fixed frame can fall a step apart between two runs)
    static const char* ol = getenv("WWHD_TEST_ORIGIN_LOAD");
    uint64_t ol_step = 0;
    // (the clock is the number of Link's executes since the load, game_hooks::link_steps: the
    // pass at which a load lands differs between runs, and the steps after it are the game's)
    if (ol) {
        if (!game_hooks::state_loaded()) return;
        static uint64_t found = 0;
        if (!found) {
            int64_t past = (int64_t)game_hooks::link_steps() - (int64_t)strtoull(ol, nullptr, 10);
            if (past < 0) return;
            found = interp::logic_steps() - (uint64_t)past;  // the logic step at which the count reached it
        }
        ol_step = found;
        sc.origin = 1;
    }
    if (!sc.origin || (!ol && fixed_seed::script_frame(render::frame_count()) < sc.origin)) return;
    // scenario time = game time: full logic steps / 30 (frame-time hitches don't shift the input)
    static const uint64_t s0 = [ol_step] {
        present_observer::scenario_origin(render::frame_count(), ol_step ? ol_step : interp::logic_steps());
        if (ol_step) {
            LOG("[test] origin at logic step %llu (load + WWHD_TEST_ORIGIN_LOAD), logic step %llu", (unsigned long long)ol_step,
                (unsigned long long)ol_step);
            test_aids::set_origin_step(ol_step);
            ss::test_origin_reseed();  // (WWHD_TEST_ORIGIN_RESEED)
            return ol_step;
        }
        LOG("[test] origin at guest time %.4f s, logic step %llu", (double)timebase::now() / timebase::kTicksPerSec,
            (unsigned long long)interp::logic_steps());
        test_aids::set_origin_step(interp::logic_steps());
        return interp::logic_steps();
    }();
    // (with WWHD_TEST_ORIGIN_LOAD: the game's own step counter, which the load restores, is the clock)
    // (true 60: the frame's input read on its first step, an in-between pass, sees the same scripted time as the 30 Hz
    // game's read of that frame on its logic pass: the step clock, not record_step, which runs one frame ahead there)
    // (minus a test warp's loading frames, WWHD_TEST_LOAD_SEED_HOLD only: savestate.cpp test_scenario_paused)
    double t = (double)(interp::logic_steps() - s0 - ss::test_scenario_paused(interp::logic_steps())) / 30.0;
#if WWHD_DECOMP
    t60::test_scenario_time(t);  // (WWHD_T60_TEST_CONVERT_FROM)
#endif
    static std::atomic<bool> mode_set{false}, ended{false};
    static std::atomic<int> dbg{0};
    if (getenv("WWHD_TEST_DEBUG") && dbg++ % 30 == 0) LOG("[test] t=%.3f frame %llu", t, (unsigned long long)render::frame_count());
    static std::atomic<bool> pro_set{false};
    if (sc.pro_at >= 0 && t >= sc.pro_at && !pro_set.exchange(true)) {
        LOG("[test] t=%.3f s: Pro Controller (frame %llu)", t, (unsigned long long)render::frame_count());
        set_pro_controller(true);
    }
    if (sc.mode >= 0 && t >= sc.mode_at && !mode_set.exchange(true)) {
        LOG("[test] t=%.3f s: 60 fps mode %d", t, sc.mode);
        interp::set_mode(sc.mode);
    }
    // WWHD_TEST_MODES=m@t,m@t,...: further mode switches (0 off, 1 interpolation)
    static std::vector<std::pair<double, int>> modes = [] {
        std::vector<std::pair<double, int>> v;
        for (const char* e = getenv("WWHD_TEST_MODES"); e && *e;) {
            int m; double at; int n;
            if (sscanf(e, "%d@%lf%n", &m, &at, &n) != 2) break;
            v.push_back({at, m});
            e += n;
            if (*e != ',') break;
            e++;
        }
        return v;
    }();
    for (auto& [at, m] : modes)
        if (m >= 0 && t >= at) {
            LOG("[test] t=%.3f s: 60 fps mode %d", t, m);
            interp::set_mode(m);
            m = -1;
        }
    test_aids::tick(t, sc.end > 0 && t >= sc.end);  // test aids (test_aids.cpp)
    if (sc.end > 0 && t >= sc.end && !ended.exchange(true)) {
        LOG("[test] t=%.3f s: end", t);
        #ifdef WWHD_HAS_VULKAN
        gfxvk::stutter::trace().flush();
        if (render::active() == render::Api::Vulkan) {
            gx2::checkpoint_vulkan_caches();
            gx2::checkpoint_present_observer();
        }
#endif
        process_peak_rss::write_endpoint(render::frame_count());
        // The headless harness stops the process as soon as it sees test_done.
        // Publish complete trace records before that marker, rather than losing
        // buffered Link/camera records or leaving a partial final line.
        fflush(nullptr);
        if (FILE* f = fopen("test_done", "w")) fclose(f);
    }
    // Opt-in raw controller fixture: exercise bindings and the dead zone before guest delivery.
    static const bool controller_stick = getenv("WWHD_TEST_CONTROLLER_STICK") != nullptr;
    for (auto& p : sc.sticks)
        if (t >= p.from && t < p.to) {
            s.lx = p.x; s.ly = p.y;
            if (controller_stick) {
                float values[input_map::kPadCount]{};
                values[p.x < 0 ? input_map::kPadLSLeft : input_map::kPadLSRight] = std::fabs(p.x);
                values[p.y < 0 ? input_map::kPadLSDown : input_map::kPadLSUp] = std::fabs(p.y);
                auto mapped = input_map::controller_state(input_map::current(), values);
                s.lx = mapped.lx; s.ly = mapped.ly;
            }
        }
    for (auto& p : sc.rsticks)
        if (t >= p.from && t < p.to) { s.rx = p.x; s.ry = p.y; }
    // test aid WWHD_T60_TEST_INPUT_STEP=d (true 60 fps input; d in 30 Hz frames, 0 < d < 1):
    // the scripted presses at step resolution. Each press window starts and ends d frames before the frame boundary at
    // which it lands at 30 Hz, and a read sees the time of its own step (the frame's time + k / N for step k of N). At
    // N = 1 every read is on a frame boundary, so the presses land exactly as without the aid; at N > 1 a press reaches
    // the step it falls in (d = 0.5 at N 2: the step before the boundary).
    static const double step_early = [] {
        const char* e = getenv("WWHD_T60_TEST_INPUT_STEP");
        double d = e ? atof(e) : 0.0;
        if (d > 0.0 && d < 1.0) {
            LOG("[test] WWHD_T60_TEST_INPUT_STEP: presses %.3f frame(s) early at step resolution", d);
            return d / 30.0;
        }
        return 0.0;
    }();
    if (step_early > 0) {
        auto grid = [](double x) { return std::ceil(x * 30.0 - 1e-6) / 30.0; };  // (the frame boundary it lands on)
        const double ts = t + interp::input_step_offset() / 30.0 + 1e-9;
        for (auto& p : sc.presses)
            if (ts >= grid(p.from) - step_early && ts < grid(p.to) - step_early) s.buttons |= p.bits;
    } else {
        for (auto& p : sc.presses)
            if (t >= p.from && t < p.to) s.buttons |= p.bits;
    }
    // debug: WWHD_TEST_INPUT_LOG=<file> writes every change of the input the game reads, at scenario
    // time, as "t buttons lx ly rx ry": played live, it becomes a WWHD_TEST_* scenario that repeats it
    // (the AppKit host's copy of platform/input_sdl.cpp's block, 48da451c7: integration builds, RENDERER=BOTH)
    static FILE* input_log = [] {
        const char* path = getenv("WWHD_TEST_INPUT_LOG");
        return path ? fopen(path, "w") : nullptr;
    }();
    if (input_log) {
        static uint32_t last_buttons = 0;
        static float last[4] = {};
        const float now[4] = {s.lx, s.ly, s.rx, s.ry};
        if (s.buttons != last_buttons || memcmp(now, last, sizeof now) != 0) {
            fprintf(input_log, "%.4f %x %.9g %.9g %.9g %.9g\n", t, (unsigned)s.buttons, s.lx, s.ly, s.rx, s.ry);  // exact floats
            fflush(input_log);
            last_buttons = s.buttons;
            memcpy(last, now, sizeof now);
        }
    }
    static std::vector<TimedStick> touches = [] {
        std::vector<TimedStick> v;
        const char* e = getenv("WWHD_TEST_TOUCH");
        double a, b; float x, y; int n;
        while (e && sscanf(e, "%lf-%lf:%f:%f%n", &a, &b, &x, &y, &n) == 4) {
            v.push_back({a, b, x, y});
            e += n;
            if (*e != ',') break;
            e++;
        }
        return v;
    }();
    g_test_touch = false;
    for (auto& p : touches)
        if (t >= p.from && t < p.to) g_test_touch = true, g_test_tx = p.x, g_test_ty = p.y;
}

static std::atomic<bool> g_pro{getenv("WWHD_PRO_CONTROLLER") != nullptr};
bool pro_controller() { return g_pro.load(std::memory_order_relaxed); }
static std::atomic<void (*)(bool)> g_controller_listener{nullptr};
void set_controller_listener(void (*fn)(bool pro)) { g_controller_listener = fn; }
void set_pro_controller(bool on) {
    const bool was = g_pro.exchange(on);
    LOG("[input] keyboard/controller act as %s", on ? "Pro Controller" : "GamePad");
    if (was != on)
        if (auto fn = g_controller_listener.load()) fn(on);
}

PadState read() {
    static const std::vector<Press> script = scripted();
    static const std::vector<Stick> sticks = scripted_stick();
    static const std::vector<KeyPress> keys = scripted_keys();
    static const std::vector<Stick> rsticks = scripted_stick("WWHD_RSTICK");
    std::lock_guard<std::mutex> lk(g_mu);
    // debug: WWHD_NO_HOST_INPUT=1 ignores keyboard and host controllers (scripted test runs)
    static const bool no_host = getenv("WWHD_NO_HOST_INPUT") != nullptr;
    const uint64_t frame = fixed_seed::script_frame(render::frame_count());  // (TV frame unless WWHD_TEST_FIXED_SEED)
    if (!keys.empty()) {
        memset(g_script_keys, 0, sizeof g_script_keys);
        for (auto& p : keys)
            if (frame >= p.from && frame <= p.to)
                for (int c : p.codes) if (c < 256) g_script_keys[c] = true;
    }
    PadState k = keyboard_state(!no_host), s = g_pad;
    if (no_host) s = PadState{};
    // debug: WWHD_TEST_PAD_GAME=1 also plays WWHD_TEST_PAD's held inputs into the game as one controller with
    // the shared bindings (scripted controller runs; WWHD_TEST_PAD alone reaches only the overlay)
    static const bool test_pad_game = getenv("WWHD_TEST_PAD_GAME") && getenv("WWHD_TEST_PAD");
    if (test_pad_game) {
        float v[input_map::kPadCount] = {};
        overlay::test_pad_values(v);
        s = input_map::combine(s, input_map::controller_state(input_map::current(), v));
    }
    for (auto& p : script)
        if (frame >= p.from && frame <= p.to) s.buttons |= p.bits;
    s.buttons |= dsweep::pad_buttons(frame);  // a title D-sweep (setup) passes the boot's notice screen
    for (auto& p : sticks)
        if (frame >= p.from && frame <= p.to) { s.lx = p.x; s.ly = p.y; }
    for (auto& p : rsticks)
        if (frame >= p.from && frame <= p.to) { s.rx = p.x; s.ry = p.y; }
    apply_scenario(s);
    test_input::queue().apply(s, render::frame_count());  // the world editor's press / walk_to (MCP play-testing)
    mods::aim_stick_filter(s);  // issue #666: Left stick (classic) aims in first person (controllers, not the keys)
    input_map::note_device_input(k, s);  // Automatic prompts follow the keyboard / mouse or the controller (#731)
    // buttons, the jumps' and the slow walk's own keys, and the menu buttons (issue #858)
    input_map::merge_buttons(s, k);
    if (k.lx || k.ly) { s.lx = k.lx; s.ly = k.ly; }
    if (k.rx || k.ry) { s.rx = k.rx; s.ry = k.ry; }
    input_map::apply_slow_walk(s, input_map::slow_walk_share());  // issue #626: held, the stick walks slowly
    s.touch = g_touch;
    s.tx = g_tx;
    s.ty = g_ty;
    // a finger on the iPhone GamePad's screen, unless the mouse holds the GamePad window's touch
    if (!s.touch && !no_host && g_phone_mine.load()) if (const remote_pad::Pad r = remote_pad::pad(); r.connected && r.input.touch) {
        s.touch = true;
        s.tx = r.input.tx;
        s.ty = r.input.ty;
    }
    if (g_test_touch) s.touch = true, s.tx = g_test_tx, s.ty = g_test_ty;
    test_input::queue().apply_touch(s, render::frame_count());  // the world editor's touch (MCP play-testing)
    // debug: WWHD_LOG_BUTTONS=1 logs every change of the merged button bits
    static const bool log_buttons = getenv("WWHD_LOG_BUTTONS") != nullptr;
    static uint32_t last_buttons = 0;
    if (log_buttons && s.buttons != last_buttons) {
        LOG("[input] frame %llu buttons %04X", (unsigned long long)render::frame_count(), s.buttons);
        last_buttons = s.buttons;
    }
    mods::filter_pad(s);  // gameplay mods: mouse camera, wheel -> R3
    if (overlay::blocks_input()) {
        mods::quick_use_reset();  // no pending item press survives menu/text capture
        s = PadState{};
    } else {
        mods::quick_use_filter_pad(s);  // final merged/polled pad, never overlay-owned input
    }
    file_select_quit::filter(s);
    return s;
}

void prompt_text(const std::u16string& initial, int max_len,
                 std::function<void(bool ok, std::u16string text)> done) {
    NSString* init = [NSString stringWithCharacters:(const unichar*)initial.data() length:initial.size()];
    dispatch_async(dispatch_get_main_queue(), ^{
        {
            std::lock_guard<std::mutex> lk(g_mu);
            g_mouse_bindings.consume();
            memset(g_keys, 0, sizeof(g_keys));  // keys pressed now belong to the prompt
        }
        NSAlert* alert = [[NSAlert alloc] init];
        alert.messageText = @"Enter text";
        alert.informativeText = [NSString stringWithFormat:@"Up to %d characters.", max_len];
        [alert addButtonWithTitle:@"OK"];
        [alert addButtonWithTitle:@"Cancel"];
        NSTextField* field = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 260, 24)];
        field.stringValue = init;
        alert.accessoryView = field;
        alert.window.initialFirstResponder = field;
        auto finish = [done, max_len, field](NSModalResponse r) {
            NSString* t = field.stringValue;
            std::u16string out(t.length, u'\0');
            [t getCharacters:(unichar*)out.data() range:NSMakeRange(0, t.length)];
            if ((int)out.size() > max_len) out.resize(max_len);
            done(r == NSAlertFirstButtonReturn, out);
        };
        NSWindow* parent = NSApp.mainWindow ?: NSApp.windows.firstObject;
        if (parent) [alert beginSheetModalForWindow:parent completionHandler:^(NSModalResponse r) { finish(r); }];
        else finish([alert runModal]);
    });
}

}  // namespace input
