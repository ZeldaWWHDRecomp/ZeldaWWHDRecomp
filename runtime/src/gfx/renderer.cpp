// Renderer selection, start-up with fallback, and restart (see renderer.h); the platform backend
// registry (renderer_ext.h).
#include "renderer.h"
#include "renderer_ext.h"
#include "post_color.h"
#include "../screenshot.h"
#include "../audio_out.h"
#include "../mods/save_folder_writes.h"
#include "../sky_frame.h"

#include <atomic>
#include <algorithm>
#include <cmath>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <mutex>
#include <string>
#include <vector>
#ifdef _WIN32
#define strcasecmp _stricmp
#else
#include <strings.h>
#endif
#ifndef _WIN32
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#include "runtime.h"
#ifdef WWHD_SDL_HOST
#include <SDL3/SDL_messagebox.h>
#ifdef __ANDROID__
#include <SDL3/SDL_timer.h>
#include "vulkan/android_driver.h"
#endif
#endif

#ifdef WWHD_HAS_METAL
// AppKit host (gfx/display.mm): persistent settings, start-up message on the TV window
namespace gfx {
bool host_setting(const char* key, std::string& value);
void set_host_setting(const char* key, const std::string& value);
void show_startup_notice(const std::string& title, const std::string& text);
}  // namespace gfx
#endif
// decompiler output flavour (gx2/decompiler_glue.cpp): MSL for Metal, GLSL/SPIR-V for Vulkan
void select_decompiler_api(render::Api api);

namespace render {

namespace {
std::atomic<float> g_bloom{[] {
    const char* e = std::getenv("WWHD_BLOOM_STRENGTH");
    const float v = e ? std::strtof(e, nullptr) : 1.0f;
    return std::isfinite(v) ? std::clamp(v, 0.0f, 2.0f) : 1.0f;
}()};
// horizon haze (the sky's haze band): 1 = the original game, 0 = removed; WWHD_HORIZON_HAZE, or the
// research name WWHD_SKY_HAZE (the amount removed, 0..1)
std::atomic<float> g_haze{sky::haze_from_env(std::getenv("WWHD_HORIZON_HAZE"), std::getenv("WWHD_SKY_HAZE"))};
// tall grass draw distance from the camera (0 = the original game, every patch drawn); WWHD_GRASS_DISTANCE
std::atomic<int> g_grass{[] {
    const char* e = std::getenv("WWHD_GRASS_DISTANCE");
    return e ? std::clamp(std::atoi(e), 0, 100000) : 0;
}()};
// sharpening (CAS) 0..1 and colour saturation (1 original), #746: WWHD_SHARPEN, WWHD_VIBRANCE (gfx/post_color.h)
std::atomic<float> g_sharpen{[] {
    const char* e = std::getenv("WWHD_SHARPEN");
    return post_color::clamp_sharpen(e ? std::strtof(e, nullptr) : 0.0f);
}()};
std::atomic<float> g_vibrance{[] {
    const char* e = std::getenv("WWHD_VIBRANCE");
    return post_color::clamp_vibrance(e ? std::strtof(e, nullptr) : 1.0f);
}()};
}  // namespace
float sharpen() { return g_sharpen.load(std::memory_order_relaxed); }
void set_sharpen(float v) {
    const float n = post_color::clamp_sharpen(v);
    if (g_sharpen.exchange(n, std::memory_order_relaxed) != n) LOG("[gfx] sharpening set to %.0f%%", n * 100.0f);  // (#988: the step's log says where it runs)
}
float vibrance() { return g_vibrance.load(std::memory_order_relaxed); }
void set_vibrance(float v) {
    const float n = post_color::clamp_vibrance(v);
    if (g_vibrance.exchange(n, std::memory_order_relaxed) != n) LOG("[gfx] colour saturation set to %.0f%%", n * 100.0f);
}
bool post_color_active() { return post_color::sharpen_on(sharpen()) || post_color::vibrance_on(vibrance()); }
int grass_distance() { return g_grass.load(std::memory_order_relaxed); }
void set_grass_distance(int d) { g_grass.store(std::clamp(d, 0, 100000), std::memory_order_relaxed); }
std::atomic<bool> g_depth_of_field{[] {
    const char* e = std::getenv("WWHD_DOF");
    return !e || std::strcmp(e, "0") != 0;
}()};
bool depth_of_field() { return g_depth_of_field.load(std::memory_order_relaxed); }
void set_depth_of_field(bool on) { g_depth_of_field.store(on, std::memory_order_relaxed); }
std::atomic<bool> g_cloud_shadows{[] {
    const char* e = std::getenv("WWHD_CLOUD_SHADOWS");
    return e && *e && std::strcmp(e, "0") != 0;
}()};
std::atomic<int> g_cloud_style{[] {
    const char* e = std::getenv("WWHD_CLOUD_STYLE");
    return e ? std::clamp(std::atoi(e), 0, 2) : 0;
}()};
int cloud_style() { return g_cloud_style.load(std::memory_order_relaxed); }
void set_cloud_style(int style) { g_cloud_style.store(std::clamp(style, 0, 2), std::memory_order_relaxed); }
bool cloud_shadows() { return g_cloud_shadows.load(std::memory_order_relaxed); }
// Full-size torchlight: on by default, off on Android like full-size occlusion depth, where the phone GPU is the
// limit in heavy views (issue #56); a saved choice or WWHD_FULL_LIGHT wins
std::atomic<bool> g_full_light{[] {
#ifdef __ANDROID__
    constexpr bool kDefault = false;
#else
    constexpr bool kDefault = true;
#endif
    const char* e = std::getenv("WWHD_FULL_LIGHT");
    return e ? std::strcmp(e, "0") != 0 : kDefault;
}()};
bool full_light() { return g_full_light.load(std::memory_order_relaxed); }
void set_full_light(bool on) { g_full_light.store(on, std::memory_order_relaxed); }
// Sharper text: on by default; a saved choice or WWHD_SHARP_TEXT wins (gfx/sharp_text.h)
std::atomic<bool> g_sharp_text{[] {
    const char* e = std::getenv("WWHD_SHARP_TEXT");
    return e ? std::strcmp(e, "0") != 0 : true;
}()};
bool sharp_text() { return g_sharp_text.load(std::memory_order_relaxed); }
void set_sharp_text(bool on) { g_sharp_text.store(on, std::memory_order_relaxed); }
std::atomic<bool> g_shadow_edges{[] {
    const char* e = std::getenv("WWHD_SHADOW_EDGES");
    return e && std::strcmp(e, "0") != 0;  // original by default
}()};
bool shadow_edges() { return g_shadow_edges.load(std::memory_order_relaxed); }
void set_shadow_edges(bool on) { g_shadow_edges.store(on, std::memory_order_relaxed); }
std::atomic<bool> g_shadow_rims{[] {
    const char* e = std::getenv("WWHD_SHADOW_RIMS");
    return !e || std::strcmp(e, "0") != 0;
}()};
bool shadow_rims() { return g_shadow_rims.load(std::memory_order_relaxed); }
void set_shadow_rims(bool on) { g_shadow_rims.store(on, std::memory_order_relaxed); }
void set_cloud_shadows(bool on) { g_cloud_shadows.store(on, std::memory_order_relaxed); }
float horizon_haze() { return g_haze.load(std::memory_order_relaxed); }
void set_horizon_haze(float v) {
    if (!std::isfinite(v)) v = 1.0f;
    g_haze.store(std::clamp(v, 0.0f, 1.0f), std::memory_order_relaxed);
}
float bloom_strength() { return g_bloom.load(std::memory_order_relaxed); }
void set_bloom_strength(float v) {
    if (!std::isfinite(v)) v = 1.0f;
    g_bloom.store(std::clamp(v, 0.0f, 2.0f), std::memory_order_relaxed);
}
void scale_bloom_uniforms(void* remapped, size_t size) {
    constexpr size_t intensityOffset = 2 * 16 + 2 * sizeof(float);
    const float strength = bloom_strength();
    if (strength == 1.0f || size < intensityOffset + sizeof(float)) return;
    auto* dst = static_cast<unsigned char*>(remapped) + intensityOffset;
    float intensity;
    std::memcpy(&intensity, dst, sizeof intensity);
    intensity *= strength;
    std::memcpy(dst, &intensity, sizeof intensity);
}

const Backend* g_backend = nullptr;

namespace {
bool env_on(const char* name) {
    const char* e = std::getenv(name);
    return e && *e && std::atoi(e) != 0;
}
// Original, Off, SMAA or Temporal (the renderer-independent choices; FXAA's flag is the backends'; with it on this
// stays Original)
std::atomic<int> g_aa{env_on("WWHD_TAA") ? kAaTemporal : env_on("WWHD_SMAA") ? kAaSmaa : env_on("WWHD_AA_OFF") ? kAaOff : kAaOriginal};
void set_aa(int mode) {
    const int old = g_aa.exchange(mode, std::memory_order_relaxed);
    if (old == mode) return;
    if (old == kAaSmaa || mode == kAaSmaa) LOG("[gfx] edge smoothing (SMAA) %s", mode == kAaSmaa ? "on" : "off");
    if (old == kAaTemporal || mode == kAaTemporal) LOG("[gfx] temporal anti-aliasing %s", mode == kAaTemporal ? "on" : "off");
    if (old == kAaOff || mode == kAaOff) LOG("[gfx] anti-aliasing off (the game's FXAA too): %s", mode == kAaOff ? "yes" : "no");
}
}  // namespace
bool smaa() { return g_aa.load(std::memory_order_relaxed) == kAaSmaa; }
bool taa() { return g_aa.load(std::memory_order_relaxed) == kAaTemporal && g_backend && feature_available(kFeatureTAA); }
bool aa_off() { return g_aa.load(std::memory_order_relaxed) == kAaOff; }
void set_smaa(bool on) { set_aa(on ? kAaSmaa : kAaOriginal); }
void set_aa_mode(int mode) {
    if (mode < 0 || mode >= kAaModes) mode = kAaOriginal;
    if (mode == kAaTemporal && !feature_available(kFeatureTAA)) mode = kAaSmaa;  // (not on this renderer or system)
    if (mode == kAaSmaa && !feature_available(kFeatureSMAA)) mode = kAaFxaa;  // (a renderer without it: FXAA)
    set_aa(mode == kAaFxaa ? kAaOriginal : mode);
    if (g_backend && g_backend->set_fxaa) g_backend->set_fxaa(mode == kAaFxaa);
}

int next_aa_mode() {
    return aa::next(aa_mode(), feature_available(kFeatureFXAA), feature_available(kFeatureSMAA), feature_available(kFeatureTAA));
}

bool fxaa_over_hud() {
    static const bool on = [] {
        const char* e = std::getenv("WWHD_FXAA_HUD");
        const bool v = e && *e && std::atoi(e) != 0;
        if (v) LOG("[gfx] WWHD_FXAA_HUD=1: FXAA smooths the whole picture, the HUD too");
        return v;
    }();
    return on;
}

// ---------------------------------------------------------------- platform backend (renderer_ext.h)
namespace ext {
namespace {
std::atomic<bool> g_sealed{false};
PlatformBackend g_platform;
bool g_have_platform = false;
}  // namespace

void register_backend(const PlatformBackend& backend) {
    const char* name = backend.name ? backend.name : "?";
    if (g_sealed.load(std::memory_order_acquire)) {
        LOG("[gfx] renderer backend registered too late (%s): register at start-up, before render::choose()", name);
        return;
    }
    if (g_have_platform) {
        LOG("[gfx] a platform renderer backend is already registered (%s); %s ignored", g_platform.name, name);
        return;
    }
    if (!backend.name || !backend.key || !*backend.key || !backend.table || backend.table->api != Api::Platform) {
        LOG("[gfx] renderer backend %s ignored: it needs a name, a key and a table with api Api::Platform", name);
        return;
    }
    g_platform = backend;
    g_have_platform = true;
}
const PlatformBackend* registered() { return g_have_platform ? &g_platform : nullptr; }
void seal() { g_sealed.store(true, std::memory_order_release); }
bool sealed() { return g_sealed.load(std::memory_order_acquire); }
void reset_for_test() {
    g_platform = PlatformBackend{};
    g_have_platform = false;
    g_sealed.store(false, std::memory_order_release);
}
}  // namespace ext

namespace {
Api g_requested = Api::Metal;
std::string g_reason;            // why the requested renderer did not start
std::vector<std::string> g_args; // restart arguments (without --renderer)
std::atomic<bool> g_shut{false};
std::atomic<bool> g_pref_changed{false};

bool parse(const char* s, Api& out) {
    if (!s) return false;
    if (!strcasecmp(s, "metal")) { out = Api::Metal; return true; }
    if (!strcasecmp(s, "vulkan") || !strcasecmp(s, "vk") || !strcasecmp(s, "moltenvk")) { out = Api::Vulkan; return true; }
    if (const ext::PlatformBackend* p = ext::registered(); p && !strcasecmp(s, p->key)) { out = Api::Platform; return true; }
    return false;
}

const Backend* backend_for(Api a) {
#ifdef WWHD_HAS_METAL
    if (a == Api::Metal) return &metal_backend();
#endif
#ifdef WWHD_HAS_VULKAN
    if (a == Api::Vulkan) return &vulkan_backend();
#endif
    if (a == Api::Platform && ext::registered()) return ext::registered()->table;
    return nullptr;
}

#if defined(WWHD_HAS_METAL) && defined(WWHD_HAS_VULKAN)
// The iPhone GamePad is on (remote_pad.h): WWHD_REMOTE_PAD, or Settings > Controls > Phone GamePad (saved as
// "remotePad" in the same settings file as the renderer, so it is known before the renderer starts).
bool remote_pad_on() {
    const char* e = getenv("WWHD_REMOTE_PAD");
    if (e && *e && strcmp(e, "0")) return true;
    std::string v;
    return gfx::host_setting("remotePad", v) && v == "1";
}
#endif

// The renderer of a player who never chose one (a saved Graphics > Renderer choice, --renderer and
// WWHD_RENDERER_RUNTIME win over it).
Api default_api() {
    if (const ext::PlatformBackend* p = ext::registered(); p && p->make_default) return Api::Platform;
#if defined(WWHD_HAS_METAL) && defined(WWHD_HAS_VULKAN)
    // The Mac with both renderers (user decision 2026-12-14; the decomp version since 2026-11-16): Vulkan (MoltenVK),
    // whose native draw packets fast mode uses; a Vulkan start-up failure falls back to Metal (init()). Metal while
    // the iPhone GamePad is on: the phone's picture is encoded only on the Metal path (gfx/remote_video.mm).
    return remote_pad_on() ? Api::Metal : Api::Vulkan;
#elif defined(WWHD_HAS_METAL)
    return Api::Metal;
#else
    return Api::Vulkan;
#endif
}
}  // namespace

const char* api_name(Api a) {
    if (a == Api::Platform) return ext::registered() ? ext::registered()->name : "platform";
    return a == Api::Vulkan ? "Vulkan" : "Metal";
}
const char* api_key(Api a) {
    if (a == Api::Platform) return ext::registered() ? ext::registered()->key : "platform";
    return a == Api::Vulkan ? "vulkan" : "metal";
}
bool compiled(Api a) { return backend_for(a) != nullptr; }
bool can_choose() { return compiled(Api::Metal) && compiled(Api::Vulkan); }
Api active() { return g_backend ? g_backend->api : g_requested; }
Api requested() { return g_requested; }
std::string fallback_reason() { return g_reason; }
uint64_t frame_count() { return g_backend ? g_backend->frame_count() : 0; }

Api preferred() {
    Api a = default_api();
#ifdef WWHD_HAS_METAL
    std::string v;
    if (gfx::host_setting("renderer", v)) parse(v.c_str(), a);
#endif
    return compiled(a) ? a : default_api();
}

bool restart_pending() { return g_pref_changed && preferred() != active(); }

void set_preferred(Api a) {
    g_pref_changed = true;
#ifdef WWHD_HAS_METAL
    gfx::set_host_setting("renderer", api_key(a));
#endif
    LOG("[gfx] renderer for the next start: %s", api_name(a));
}

void choose(int argc, char** argv) {
    ext::seal();
    Api a = preferred();
    const char* why = "default";
#if defined(WWHD_HAS_METAL) && defined(WWHD_HAS_VULKAN)
    if (a == Api::Metal && remote_pad_on()) why = "default while the Phone GamePad is on";
#endif
#ifdef WWHD_HAS_METAL
    std::string saved;
    if (gfx::host_setting("renderer", saved)) why = "saved setting";
#endif
    if (parse(getenv("WWHD_RENDERER_RUNTIME"), a)) why = "WWHD_RENDERER_RUNTIME";
    for (int i = 1; i < argc; i++) {
        const char* v = nullptr;
        if (!strncmp(argv[i], "--renderer=", 11)) v = argv[i] + 11;
        else if (!strcmp(argv[i], "--renderer") && i + 1 < argc) v = argv[i + 1];
        if (v) {
            if (parse(v, a)) why = "command line";
            else if (ext::registered()) LOG("[gfx] unknown renderer '%s' (metal, vulkan or %s)", v, ext::registered()->key);
            else LOG("[gfx] unknown renderer '%s' (metal or vulkan)", v);
        }
    }
    if (!compiled(a)) {
        g_reason = std::string(api_name(a)) + " is not built into this executable";
        LOG("[gfx] %s; using %s", g_reason.c_str(), api_name(default_api()));
        a = default_api();
    }
    g_requested = a;
    LOG("[gfx] renderer: %s (%s)", api_name(a), why);
    set_restart_args(argc, argv);
}

void set_restart_args(int argc, char** argv) {
    g_args.clear();
    for (int i = 0; i < argc; i++) {
        if (i > 0 && !strncmp(argv[i], "--renderer=", 11)) continue;
        if (i > 0 && !strcmp(argv[i], "--renderer")) { i++; continue; }
        g_args.push_back(argv[i]);
    }
}

void init() {
    const Backend* b = backend_for(g_requested);
    select_decompiler_api(b->api);
    g_backend = b;
#ifdef __ANDROID__
    if(b->api==Api::Vulkan)gfxvk::drivers::offer_after_device_loss();
#endif
    try {
        b->init();
        LOG("[gfx] %s renderer started", api_name(b->api));
        return;
    } catch (const std::exception& e) {
        g_reason = e.what();
    } catch (...) {
        g_reason = "unknown error";
    }
    const Backend* fallback = nullptr;
#ifdef WWHD_HAS_METAL
    if (b->api != Api::Metal) fallback = &metal_backend();
#endif
    if (!fallback) {
#ifdef WWHD_SDL_HOST
        // a player starts the game from the launcher, without a terminal: say why in a message box
        // (old graphics driver, no Vulkan) and end without a crash report
        LOG("FATAL: %s renderer could not start: %s", api_name(b->api), g_reason.c_str());
        const std::string text = std::string("The ") + api_name(b->api) + " renderer could not start.\n\n" + g_reason;
        const char* hidden = getenv("WWHD_HIDDEN_WINDOWS");  // test runs: nothing pops up
#ifdef __ANDROID__
        // An Adreno GPU whose system driver is too old can run a custom driver (Mesa Turnip, for
        // example), but the settings overlay that installs one needs a running renderer: the error
        // offers it instead. The activity installs and selects it and ends the app.
        if ((!hidden || !*hidden || !strcmp(hidden, "0")) && g_reason.find("Adreno") != std::string::npos) {
            // short: the Android message box does not scroll, its buttons go below the screen
            const size_t at = g_reason.rfind("\n\n", g_reason.find("Adreno"));
            const std::string gpu = g_reason.substr(at == std::string::npos ? 0 : at + 2,
                                                    g_reason.find("\n\n", g_reason.find("Adreno")) - (at == std::string::npos ? 0 : at + 2));
            const std::string offer = "The graphics driver is too old for the game's Vulkan renderer.\n\n" + gpu +
                                      "\n\nA custom driver for Adreno GPUs (a driver ZIP package, for example Mesa "
                                      "Turnip) can replace it.";
            const SDL_MessageBoxButtonData buttons[] = {
                {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"},
                {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Install GPU driver..."}};
            const SDL_MessageBoxData box{SDL_MESSAGEBOX_ERROR, nullptr, "Wind Waker HD", offer.c_str(), 2, buttons, nullptr};
            int choice = 0;
            if (SDL_ShowMessageBox(&box, &choice) && choice == 1) {
                gfxvk::drivers::request_install(true);
                for (;;) SDL_Delay(1000);  // WwhdActivity ends the app once the driver is installed
            }
            log_flush();
            fflush(stderr);
            _Exit(1);
        }
#endif
        if (!hidden || !*hidden || !strcmp(hidden, "0"))
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Wind Waker HD", text.c_str(), nullptr);
        log_flush();
        fflush(stderr);
        _Exit(1);
#else
        fatal("%s renderer could not start: %s", api_name(b->api), g_reason.c_str());
#endif
    }
    LOG("[gfx] %s renderer could not start: %s -- falling back to %s", api_name(b->api), g_reason.c_str(),
        api_name(fallback->api));
    select_decompiler_api(fallback->api);
    g_backend = fallback;
    fallback->init();  // Metal: a failure here is fatal (no Metal device)
    LOG("[gfx] %s renderer started (fallback)", api_name(fallback->api));
#ifdef WWHD_HAS_METAL
    gfx::show_startup_notice(std::string(api_name(b->api)) + " could not start",
                             "The game is running with " + std::string(api_name(fallback->api)) + " instead.\n\n" + g_reason +
                                 "\n\nGraphics > Renderer selects the renderer for the next start.");
#endif
}

void run_main_loop() { g_backend->run_main_loop(); }

void shutdown() {
    if (g_shut.exchange(true) || !g_backend || !g_backend->shutdown) return;
    audio::finish_dump();  // hosts exit with _Exit, which bypasses atexit handlers
    screenshot::finish();  // the screenshots taken are written first (the render thread keeps going)
    save_folder::release_lock();  // a chosen save folder's lock: this computer stops playing
    g_backend->shutdown();
}

bool can_restart() {
#if defined(_WIN32) || defined(__ANDROID__)
    return false;
#else
    return !g_args.empty();
#endif
}

bool restart() {
#ifdef _WIN32
    return false;
#else
    std::string exe;
#ifdef __APPLE__
    char buf[4096];
    uint32_t size = sizeof buf;
    if (_NSGetExecutablePath(buf, &size) == 0) exe = buf;
#else
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
    if (n > 0) exe.assign(buf, (size_t)n);
#endif
    if (exe.empty() || g_args.empty()) return false;
    LOG("[gfx] restarting with the %s renderer", api_name(preferred()));
    shutdown();
    std::vector<char*> av;
    for (auto& s : g_args) av.push_back(const_cast<char*>(s.c_str()));
    av.push_back(nullptr);
    // the environment's WWHD_RENDERER_RUNTIME would override the new choice
    unsetenv("WWHD_RENDERER_RUNTIME");
    fflush(stdout);
    fflush(stderr);
    execv(exe.c_str(), av.data());
    LOG("[gfx] restart failed: %s", strerror(errno));
    return false;
#endif
}

}  // namespace render
