// The Vulkan renderer's entry points (namespace gfxvk), the counterpart of the Metal renderer's
// gfx:: functions in gx2/gx2.h. The GX2 layer reaches them through the renderer table
// (gfx/renderer.h, backend_table.cpp).
#pragma once
#include <cstdint>
#include <string>
#include <functional>

namespace native_draw { struct Packet; struct Mesh; }
namespace gfxvk {
// native draw packets (gx2/native_draw.h; defined only in WWHD_NATIVE_DRAW=ON builds), render thread: the instance
// replayed through the packet's lowered state, or drawn the full way (which lowers the packet)
void packet_draw(const uint32_t* regs, const native_draw::Packet& pk, uint32_t kind, const native_draw::Mesh* range);
void packet_mdi_flush();  // the collected multi-draw batch (native_draw::flush_mdi)
void packet_flush();  // the collected shader-rewrite batch (native_draw::flush_batch)
void deferred_batch_point();  // a deferred draw-batch submission (native_draw::batch_submit_point)
void j3d_cache_clear();   // the J3D material cache's entries (draw.cpp): shaders, pipelines or samplers are reset
void peek_z(const uint32_t*, uint32_t);
void peek_retire();  // depth peeks: retire the submission of the latest peek copy now (backend.cpp)
void init();                     // SDL host: windows + device; AppKit host: see init_appkit
void run_main_loop();            // SDL host only (the AppKit host runs [NSApp run])
void draw(const uint32_t* regs, uint32_t prim, uint32_t count, uint32_t indexType, uint32_t indexAddr,
          uint32_t baseVertex, uint32_t instances, bool* viewIndependent = nullptr);
void draw_stereo(const uint32_t* regs, uint32_t prim, uint32_t count, uint32_t indexType, uint32_t indexAddr,
                 uint32_t baseVertex, uint32_t instances);
void clear_color(const uint32_t* regs, uint32_t colorBuffer, const float rgba[4]);
void clear_depth_stencil(const uint32_t* regs, uint32_t depthBuffer, float depth, uint32_t stencil, uint32_t flags);
void copy_surface(uint32_t src, uint32_t srcMip, uint32_t srcSlice, uint32_t dst, uint32_t dstMip, uint32_t dstSlice);
void copy_to_scan(uint32_t colorBuffer, uint32_t target);  // target: 1 = TV, 4 = DRC (GamePad)
void swap();
void trim_memory_step();  // render thread, at a swap or while the game is paused
void set_frame_aspect(float a);  // aspect ratio of the TV picture from the next frame on (aspect.cpp)
bool target_aspect_factors(uint32_t w, uint32_t h, float& kx, float& ky);
uint64_t frames_completed();
// even frame delivery (backend.cpp; interp_pacing.h EvenSchedule), render thread: the next swap's
// intended frame interval (ns, 0: none) and whether it is an in-between frame; the steady-clock time
// (ns) a held TV frame is due (0: none); present it if its time has come
void set_present_interval(uint32_t ns, bool hold);
int64_t present_due();
void service_present();
void with_autorelease_pool(void (*fn)());
void set_tv_format(uint32_t gx2Format, bool tv);
void invalidate(uint32_t flags, uint32_t addr, uint32_t size);
void flush();                    // drain: submit and wait (readbacks, tools)
void flush_async();              // GX2Flush: submit without waiting
void wait_idle();
void write_back_linear_targets();  // GX2DrawDone: linear render targets to guest memory (surfaces.cpp)
uint64_t frame_count();
void request_tv_dump(const std::string& path, int frames_ahead);
void request_capture();
void ss_reset_surfaces();
void save_renderer_caches();
// Opt-in endpoint, called under the GX2 execution mutex after render_sync.
void flush_present_observer();
bool background_renderer_caches_ready(); // acquire-only; safe on lifecycle threads before init
void disable_background_renderer_caches(); // withdraw before joining the background saver
std::function<void()> background_renderer_caches(); // completion wait, outside the execution lock
void shutdown_renderer_caches();
int renderer_smoke_test();
std::string device_description();  // "<GPU>, driver <version>, Vulkan <version>" ("" before init)
namespace vk { void reset_shader_memoization(); }

#if defined(__APPLE__) && !defined(WWHD_SDL_HOST)
// AppKit host (gfx/display.mm): the TV and GamePad views' CAMetalLayers (drc may be null)
void init_appkit(void* tvLayer, void* drcLayer);
void screen_changed(int screen, bool visible);  // 0 TV, 1 GamePad: resized / occluded
#endif
}  // namespace gfxvk
