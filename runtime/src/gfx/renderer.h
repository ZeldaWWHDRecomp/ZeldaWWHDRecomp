// Renderer selection and dispatch. One executable can contain both renderers (macOS default build:
// WWHD_RENDERER=BOTH): Metal (gfx/metal_*.mm, namespace gfx) and Vulkan (gfx/vulkan/*, namespace
// gfxvk). Each fills a Backend table; the GX2 layer and the host (windows, menus, save states) call
// the functions below, which forward to the renderer chosen once at start-up.
//
// Choice, highest priority first:
//   --renderer=metal|vulkan (or --renderer metal|vulkan)   command line
//   WWHD_RENDERER_RUNTIME=metal|vulkan                      environment (tests)
//   Graphics > Renderer                                     saved setting (display.plist, "renderer")
//   default (default_api in renderer.cpp): with both renderers Vulkan (MoltenVK), but Metal while the
//   iPhone GamePad is on (WWHD_REMOTE_PAD or "remotePad": its picture needs Metal); else the one built in
// If Vulkan cannot start (no Vulkan loader / MoltenVK / suitable device), the game starts with Metal
// and says why (log, window title, a sheet on the TV window).
// A platform port can add its own renderer as Api::Platform (renderer_ext.h).
#pragma once
#include <cstdint>
#include <string>

#include "aa_choice.h"

namespace render {

enum class Api : int { Metal = 0, Vulkan = 1, Platform = 2 };
const char* api_name(Api a);      // "Metal", "Vulkan", the platform backend's name
const char* api_key(Api a);       // "metal", "vulkan", its key (setting / command line value)
bool compiled(Api a);             // built into this executable
bool can_choose();                // more than one renderer built in (the Graphics menu offers the choice)

struct Backend {
    Api api;
    // start-up on the main thread; throws std::exception when the renderer cannot start
    void (*init)();
    void (*run_main_loop)();
    // GX2 render thread (in submission order)
    void (*draw)(const uint32_t* regs, uint32_t prim, uint32_t count, uint32_t indexType, uint32_t indexAddr,
                 uint32_t baseVertex, uint32_t instances);
    void (*clear_color)(const uint32_t* regs, uint32_t colorBuffer, const float rgba[4]);
    void (*clear_depth_stencil)(const uint32_t* regs, uint32_t depthBuffer, float depth, uint32_t stencil, uint32_t flags);
    void (*copy_surface)(uint32_t src, uint32_t srcMip, uint32_t srcSlice, uint32_t dst, uint32_t dstMip, uint32_t dstSlice);
    void (*copy_to_scan)(uint32_t colorBuffer, uint32_t target);
    void (*swap)();
    void (*peek_z)(const uint32_t* cells, uint32_t words);
    void (*peek_retire)();         // complete submitted depth-peek copies now (render thread, while idle)
    void (*set_frame_aspect)(float a);
    bool (*target_aspect_factors)(uint32_t w, uint32_t h, float& kx, float& ky);
    uint64_t (*frames_completed)();
    void (*with_autorelease_pool)(void (*fn)());
    void (*set_tv_format)(uint32_t gx2Format, bool tv);
    void (*invalidate)(uint32_t flags, uint32_t addr, uint32_t size);
    void (*guest_flush)();         // GX2Flush
    void (*wait_idle)();           // GX2DrawDone
    void (*write_back)();          // GX2DrawDone: render results the CPU reads (linear targets) to guest memory
    void (*ss_reset)();            // a save state was loaded: forget surfaces and shader memos
    // any thread
    uint64_t (*frame_count)();
    void (*request_tv_dump)(const std::string& path, int frames_ahead);
    void (*request_capture)();     // P / F12: capture the next frame
    void (*shutdown)();            // orderly exit (main thread): write renderer caches
    // graphics options (Graphics menu, hotkeys)
    float (*res_scale)();          // requested internal resolution factor
    void (*set_res_scale)(float);
    float (*drawn_res_scale)();    // the factor drawn this frame: res_scale, or less where the device's images are smaller
    int (*ao_mode)();
    void (*set_ao_mode)(int);
    bool (*ao_hires)();
    void (*set_ao_hires)(bool);
    bool (*aniso)();
    void (*set_aniso)(bool);
    bool (*fxaa)();
    void (*set_fxaa)(bool);
    // effects this renderer offers right now (menu items are greyed out otherwise)
    bool (*feature_available)(int feature);
    // the GPU for reports (performance report header): name, and for Vulkan the driver and Vulkan
    // version; "" before the renderer started
    std::string (*device)();
    // optional, null for Metal and Vulkan (a platform backend, renderer_ext.h):
    // GX2DrawDone for a save state: a full wait for the idle GPU. Null: wait_idle does that.
    void (*gpu_idle)();
    // the bits of a register that can change this renderer's shader key (true: `mask` is set; mask 0:
    // none); false: every change of a shader-relevant register counts. Null: as Metal / Vulkan.
    bool (*shader_key_mask)(uint32_t reg, uint32_t& mask);
    // optional (null: frames are presented when they are swapped), render thread: even frame
    // delivery (interp_pacing.h EvenSchedule). The next swap's intended frame interval (ns; 0: none)
    // and whether it is an in-between frame; the steady-clock time (ns) a held frame is due (0:
    // none); present a held frame whose time has come.
    void (*set_present_interval)(uint32_t ns, bool hold);
    int64_t (*present_due)();
    void (*service_present)();
    // optional: the game starts drawing its sky clouds (drawVrkumo, cloud_proto.cpp) into the sky
    // buffer, whose pass is the open one; `seq` names the cloud snapshot. Draws the horizon-haze grade.
    void (*sky_clouds_begin)(const uint32_t* regs, uint32_t seq);
    // optional, render thread, 60 fps (generated) (framegen.h; Vulkan: gfx/vulkan/reproj.cpp): the
    // frame's camera (OP_FRAMEGEN_CAMERA payload). Called while framegen::requested() or render::taa() (gfx/taa.h).
    void (*framegen_camera)(const uint32_t* words, uint32_t n);
    // optional, render thread: a layout root about to be drawn into the colour target at `colorBase`
    // (guest width x height) with the depth buffer at `depthBase` bound (OP_HUD_LAYOUT). The first one
    // on the TV picture ends its scene: 60 fps (generated) copies it aside, FXAA smooths it there
    // (fxaa_before_hud). Only called while hud_layout::marked() (hud_layout.h).
    void (*hud_layout)(uint32_t colorBase, uint32_t width, uint32_t height, uint32_t depthBase);
    // Optional: bracket ONLY P_BgPattern_00 DrawSelf. Duplicate its original GPU
    // draws into an isolated transparent backdrop; never redirect or alter the
    // original draw. Source target recognition and texture lifetime are backend-owned.
    // Markers execute in command order, including cached display-list replay.
    void (*gamepad_backdrop_scope)(const uint32_t* regs, bool begin) = nullptr;
};
enum Feature : int { kFeatureAO, kFeatureAOHires, kFeatureAniso, kFeatureFXAA, kFeatureScaleFilter, kFeatureCapture,
                     kFeatureShaderHeadStart, kFeatureShadowBlur, kFeatureSMAA, kFeatureTAA };

extern const Backend* g_backend;
#ifdef WWHD_HAS_METAL
const Backend& metal_backend();   // gfx/metal_backend.mm
#endif
#ifdef WWHD_HAS_VULKAN
const Backend& vulkan_backend();  // gfx/vulkan/backend_table.cpp
#endif

// ---- start-up (main.cpp)
// pick the renderer from the command line, environment and saved setting (before init)
void choose(int argc, char** argv);
// argv without --renderer options (restart with the saved choice)
void set_restart_args(int argc, char** argv);
// start the chosen renderer; falls back to Metal when Vulkan cannot start
void init();
void run_main_loop();

Api active();
inline bool vulkan() { return g_backend && g_backend->api == Api::Vulkan; }
inline bool platform() { return g_backend && g_backend->api == Api::Platform; }
Api requested();                  // what was asked for at start-up (differs from active() after a fallback)
std::string fallback_reason();    // why the requested renderer did not start ("" if it did)
Api preferred();                  // saved setting: the renderer the next start uses
void set_preferred(Api a);        // save the setting (Graphics > Renderer)
bool restart_pending();           // the setting was changed this session to another renderer than the active one
// relaunch the game with the saved choice (Graphics > Renderer > Restart now); returns on failure
bool restart();
// restart() can relaunch on this platform (not on Windows, which has no exec, nor on Android,
// where the app process cannot re-exec itself)
bool can_restart();

// ---- dispatch
inline void draw(const uint32_t* regs, uint32_t prim, uint32_t count, uint32_t indexType, uint32_t indexAddr,
                 uint32_t baseVertex, uint32_t instances) {
    g_backend->draw(regs, prim, count, indexType, indexAddr, baseVertex, instances);
}
inline void clear_color(const uint32_t* regs, uint32_t cb, const float rgba[4]) { g_backend->clear_color(regs, cb, rgba); }
inline void clear_depth_stencil(const uint32_t* regs, uint32_t db, float d, uint32_t s, uint32_t f) {
    g_backend->clear_depth_stencil(regs, db, d, s, f);
}
inline void copy_surface(uint32_t src, uint32_t srcMip, uint32_t srcSlice, uint32_t dst, uint32_t dstMip, uint32_t dstSlice) {
    g_backend->copy_surface(src, srcMip, srcSlice, dst, dstMip, dstSlice);
}
inline void copy_to_scan(uint32_t cb, uint32_t target) { g_backend->copy_to_scan(cb, target); }
inline void swap() { g_backend->swap(); }
inline void set_present_interval(uint32_t ns, bool hold) { if (g_backend->set_present_interval) g_backend->set_present_interval(ns, hold); }
inline int64_t present_due() { return g_backend->present_due ? g_backend->present_due() : 0; }
inline void service_present() { if (g_backend->service_present) g_backend->service_present(); }
inline void peek_z(const uint32_t* cells, uint32_t words) { g_backend->peek_z(cells, words); }
inline void peek_retire() { if (g_backend->peek_retire) g_backend->peek_retire(); }
inline void set_frame_aspect(float a) { g_backend->set_frame_aspect(a); }
inline bool target_aspect_factors(uint32_t w, uint32_t h, float& kx, float& ky) { return g_backend->target_aspect_factors(w, h, kx, ky); }
inline uint64_t frames_completed() { return g_backend->frames_completed(); }
inline void with_autorelease_pool(void (*fn)()) { g_backend->with_autorelease_pool(fn); }
inline void set_tv_format(uint32_t f, bool tv) { g_backend->set_tv_format(f, tv); }
inline void invalidate(uint32_t flags, uint32_t addr, uint32_t size) { g_backend->invalidate(flags, addr, size); }
inline void guest_flush() { g_backend->guest_flush(); }
inline void wait_idle() { g_backend->wait_idle(); }
inline void gpu_idle() { if (g_backend->gpu_idle) g_backend->gpu_idle(); else g_backend->wait_idle(); }
inline void write_back() { if (g_backend->write_back) g_backend->write_back(); }
inline void ss_reset() { g_backend->ss_reset(); }
uint64_t frame_count();  // 0 before the renderer started
inline void request_tv_dump(const std::string& path, int frames_ahead) { g_backend->request_tv_dump(path, frames_ahead); }
inline void request_capture() { g_backend->request_capture(); }
void shutdown();         // once, on the way out (Quit, window closed, WWHD_EXIT_AT_FRAME)

inline float res_scale() { return g_backend->res_scale(); }
// the factor the picture is drawn at this frame (gfx/res_limit.h: less than res_scale where it does not fit)
inline float drawn_res_scale() { return g_backend->drawn_res_scale ? g_backend->drawn_res_scale() : g_backend->res_scale(); }
inline void set_res_scale(float f) { g_backend->set_res_scale(f); }
inline int ao_mode() { return g_backend->ao_mode(); }
inline void set_ao_mode(int m) { g_backend->set_ao_mode(m); }
inline bool ao_hires() { return g_backend->ao_hires(); }
inline void set_ao_hires(bool v) { g_backend->set_ao_hires(v); }
inline bool aniso() { return g_backend->aniso(); }
inline void set_aniso(bool v) { g_backend->set_aniso(v); }
// Bloom intensity multiplier: 0 off, 1 original, 2 double. Shared by both renderers.
float bloom_strength();
void set_bloom_strength(float strength);
// Depth of field: the game's blur of distant objects, on by default (the original game); WWHD_DOF=0 turns it
// off. Both renderers (depth_of_field.cpp).
bool depth_of_field();
void set_depth_of_field(bool on);
// Sharpening (#746): contrast-adaptive sharpening of the TV picture's scene before the HUD, 0 off (default)
// .. 1 full; WWHD_SHARPEN=0..1. Colour saturation: 1 the original (default), 0 grey, 1.3 "Vivid", 2 at most;
// WWHD_VIBRANCE=0..2. Both renderers, after FXAA (gfx/post_color.h). post_color_active: either is on.
float sharpen();
void set_sharpen(float strength);
float vibrance();
void set_vibrance(float saturation);
bool post_color_active();
// Tall grass draw distance (Vulkan): patches farther than this from the camera are not drawn; 0 draws all, as the original.
int grass_distance();
void set_grass_distance(int distance);
// Horizon haze, the pale band low in the sky: 1 original, 0 removed (a deeper blue sky). Shared by both
// renderers; below 1 the sky-cloud hook (cloud_proto.cpp) is active.
float horizon_haze();
// Cloud shadows on the sea, islands and characters (off: the original game). WWHD_CLOUD_SHADOWS=1.
bool cloud_shadows();
// Cloud style: 0 Original (the game's own clouds), 1 Toon clouds (Lite), 2 Toon clouds (High). WWHD_CLOUD_STYLE.
int cloud_style();
void set_cloud_style(int style);
void set_cloud_shadows(bool on);
// Full-size torchlight: the half-size point-light buffer at the screen's resolution, so lit objects get no
// blocky, flickering outlines (on by default, off on Android; off: the original game). WWHD_FULL_LIGHT=0|1.
// gfx/area_sample.h.
bool full_light();
void set_full_light(bool on);
// Sharper text: the game's glyphs keep crisp edges at internal resolutions above 1x instead of being
// magnified soft (on by default; no change at 1x; off: the original game). WWHD_SHARP_TEXT=0|1. gfx/sharp_text.h.
bool sharp_text();
void set_sharp_text(bool on);
// Shadow blur, the Graphics menu's original / depth-aware / hybrid. shadow_edges: the game's blur of the sun shadow
// mask skips taps at another depth, so lit foreground objects leave no unshadowed border on what is behind
// them, the outer halo (gfx/area_sample.h). Off by default, the console's blur (original);
// WWHD_SHADOW_EDGES=1 turns it on.
bool shadow_edges();
void set_shadow_edges(bool on);
// shadow_rims: with shadow edges, hybrid mode keeps the game's original blur on interiors and near sides
// of outlines (exact inner halos) while substituting depth-aware softening where a nearer silhouette would
// cast an outer halo. On by default; WWHD_SHADOW_RIMS=0 keeps every surface to its own shadow both ways
// (depth-aware).
bool shadow_rims();
void set_shadow_rims(bool on);
void set_horizon_haze(float haze);
// The bloom extract shader's remapped[2].z is cThresholdParam.z (intensity).
void scale_bloom_uniforms(void* remapped, size_t size);
inline bool fxaa() { return g_backend->fxaa(); }
inline void set_fxaa(bool v) { g_backend->set_fxaa(v); }
// FXAA (#587): with it on, the TV picture's scene is smoothed at the first HUD layout drawn into it
// (OP_HUD_LAYOUT, hud_layout.h), so the HUD and text stay sharp, and the window composition does not
// smooth that picture again; a picture without a HUD layout (cutscenes, title 2D) is smoothed when
// it is shown, as before. WWHD_FXAA_HUD=1 (read once): the old way, FXAA over the whole picture
// when it is shown.
bool fxaa_over_hud();
inline bool fxaa_before_hud() { return g_backend && g_backend->fxaa && g_backend->fxaa() && !fxaa_over_hud(); }
// Anti-aliasing (#1033, #1056; the choices and their saved form: aa_choice.h): Original (the game's own FXAA, the
// default), Off, FXAA, SMAA or Temporal. FXAA's own on/off stays the backends' (its saved setting keeps its meaning);
// the others are kept here, for both renderers; set_aa_mode keeps them exclusive. Every choice but Original
// neutralises the game's FXAA pass (game_fxaa.cpp). SMAA smooths the TV picture's scene where FXAA does (before the
// HUD, fxaa_over_hud), and a picture without a HUD layout when it is shown.
// WWHD_SMAA=1 starts with SMAA on; WWHD_AA_OFF=1 with Off.
// Temporal (experimental, gfx/taa.h): the scene jittered by a sub-pixel each presented frame and accumulated over
// frames by the renderer's temporal scaler (Metal: MetalFX; Vulkan: AMD FSR 3), the HUD drawn after it. WWHD_TAA=1
// starts with it on.
bool smaa();
bool taa();
bool aa_off();  // Off chosen (with FXAA on, FXAA is: aa_mode)
void set_smaa(bool on);
inline int aa_mode() {
    return taa()                                                     ? kAaTemporal
           : smaa()                                                  ? kAaSmaa
           : (g_backend && g_backend->fxaa && g_backend->fxaa()) ? kAaFxaa
           : aa_off()                                                ? kAaOff
                                                                     : kAaOriginal;
}
void set_aa_mode(int mode);
// key 8 and the menus' cycle: the next mode this renderer has (Original, Off, FXAA, SMAA, Temporal)
int next_aa_mode();
inline bool smaa_before_hud() { return smaa() && !fxaa_over_hud(); }
inline bool feature_available(Feature f) { return g_backend->feature_available(f); }
inline std::string device() { return g_backend && g_backend->device ? g_backend->device() : std::string(); }

}  // namespace render
