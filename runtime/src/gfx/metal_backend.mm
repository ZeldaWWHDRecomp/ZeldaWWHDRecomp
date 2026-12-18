// The Metal renderer's entry in the renderer table (renderer.h). The renderer itself is unchanged:
// metal_main.mm, metal_draw.mm, metal_surfaces.mm, display.mm (namespace gfx).
#include <string>

#include "gx2/gx2.h"
#include "renderer.h"
#include "metal_gamepad_backdrop.h"

namespace gfx {
void sky_clouds_begin(const uint32_t* regs, uint32_t seq);  // metal_clouds.mm
void peek_z(const uint32_t*, uint32_t);
void peek_retire();
void request_tv_dump(const std::string& path, int frames_ahead);
void run_appkit_loop();
uint64_t frame_count();
void ss_reset_surfaces();
void gamepad_backdrop_scope(const uint32_t*,bool);
void gamepad_backdrop_reset();
void request_capture();
float res_scale();
float requested_res_scale();
void set_res_scale(float f);
int ao_mode();
void set_ao_mode(int m);
bool ao_hires_enabled();
void set_ao_hires(bool v);
bool aniso_enabled();
void set_aniso(bool v);
bool fxaa_enabled();
void set_fxaa(bool v);
void hud_layout(uint32_t colorBase, uint32_t width, uint32_t height, uint32_t depthBase);  // display.mm (FXAA before the HUD)
void note_camera(const uint32_t* words, uint32_t n);  // display.mm (temporal anti-aliasing's camera, gfx/taa.h)
bool taa_available();                                 // display.mm (MetalFX's temporal scaler on this Mac)
std::string device_name();
void set_present_interval(uint32_t ns, bool hold);  // display.mm (even frame delivery: 90 fps)
}  // namespace gfx

namespace render {
const Backend& metal_backend() {
    static const Backend b = [] {
        Backend b{};
        b.sky_clouds_begin = gfx::sky_clouds_begin;
        b.api = Api::Metal;
        b.init = gfx::init;
        b.run_main_loop = gfx::run_appkit_loop;  // [NSApp run] plus the test hooks (display.mm)
        b.draw = gfx::draw;
        b.gamepad_backdrop_scope = gfx::gamepad_backdrop_scope;
        b.clear_color = gfx::clear_color;
        b.clear_depth_stencil = gfx::clear_depth_stencil;
        b.copy_surface = gfx::copy_surface;
        b.copy_to_scan = gfx::copy_to_scan;
        b.swap = gfx::swap;
        b.peek_z = gfx::peek_z;
        b.peek_retire = gfx::peek_retire;
        b.set_frame_aspect = gfx::set_frame_aspect;
        b.target_aspect_factors = gfx::target_aspect_factors;
        b.frames_completed = gfx::frames_completed;
        b.with_autorelease_pool = gfx::with_autorelease_pool;
        b.set_tv_format = gfx::set_tv_format;
        b.invalidate = gfx::invalidate;
        b.guest_flush = gfx::flush;
        b.wait_idle = gfx::wait_idle;
        b.write_back = gfx::write_back_linear_targets;
        b.ss_reset = [] { gfx::gamepad_backdrop_reset(); gfx::reset_gamepad_bar_pipelines(); gfx::ss_reset_surfaces(); };
        b.frame_count = gfx::frame_count;
        b.request_tv_dump = gfx::request_tv_dump;
        b.request_capture = gfx::request_capture;
        b.shutdown = [] { gfx::gamepad_backdrop_reset(); gfx::reset_gamepad_bar_pipelines(); };  // the shader cache is written as it grows
        b.res_scale = gfx::requested_res_scale;
        b.drawn_res_scale = gfx::res_scale;
        b.set_res_scale = gfx::set_res_scale;
        b.ao_mode = gfx::ao_mode;
        b.set_ao_mode = gfx::set_ao_mode;
        b.ao_hires = gfx::ao_hires_enabled;
        b.set_ao_hires = gfx::set_ao_hires;
        b.aniso = gfx::aniso_enabled;
        b.set_aniso = gfx::set_aniso;
        b.fxaa = gfx::fxaa_enabled;
        b.set_fxaa = gfx::set_fxaa;
        b.hud_layout = gfx::hud_layout;  // (OP_HUD_LAYOUT: FXAA before the HUD; hud_layout.h)
        b.framegen_camera = gfx::note_camera;
        b.feature_available = [](int f) { return f != kFeatureShadowBlur && (f != kFeatureTAA || gfx::taa_available()); };  // Shadow blur: Vulkan only
        b.device = gfx::device_name;
        b.set_present_interval = gfx::set_present_interval;
        return b;
    }();
    return b;
}
}  // namespace render
