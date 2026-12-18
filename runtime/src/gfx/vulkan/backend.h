#pragma once
#include "draw_thread_state.h"
#include "vertex_format_policy.h"
#include "loader.h"
#include "barrier_state.h"
#ifdef WWHD_SDL_HOST
#include <SDL3/SDL.h>
#endif
#include <atomic>
#include <array>
#include <deque>
#include <cstdint>
#include <memory>
#include <functional>
#include <mutex>
#include <unordered_map>
#include <vector>
#include "formats.h"
#include "api.h"
#include "buffer_cache_core.h"
#include "../target_size.h"
namespace gfxvk {
class DeferredCommands;
bool begin_exact_preparation();
void drain_pending_guest_pipelines();
struct Buffer { ResourceUse use; VkBuffer buffer=VK_NULL_HANDLE; VkDeviceMemory memory=VK_NULL_HANDLE; void* mapped=nullptr; VkDeviceSize size=0;
                VkMemoryPropertyFlags properties=0; /* of the memory type create_buffer chose */ };
struct UploadSlice { VkBuffer buffer=VK_NULL_HANDLE; VkDeviceSize offset=0,size=0; void* mapped=nullptr; };
struct CachedGuestLayout;
struct Surface {
 ResourceUse use;
    std::shared_ptr<Surface> mipChain; // sampled companion assembled from GPU-rendered levels
    uint64_t mipChainKey[16] = {}; // per level of mipChain: what it was built from (with_mip_chain)
    uint32_t mipChainLevels = 0;   // ... and how many of its levels are valid
 VkImage image=VK_NULL_HANDLE; VkDeviceMemory memory=VK_NULL_HANDLE; VkImageView view=VK_NULL_HANDLE;
 VkDeviceSize allocationBytes=0; // tracked image allocation, excludes retired/driver memory
 VkImageType imageType=VK_IMAGE_TYPE_2D; VkImageViewType viewType=VK_IMAGE_VIEW_TYPE_2D;
 VkExtent3D extent{}; VkImageLayout layout=VK_IMAGE_LAYOUT_UNDEFINED; VkImageAspectFlags aspect=VK_IMAGE_ASPECT_COLOR_BIT; VkImageUsageFlags usage=0; VkImageCreateFlags createFlags=0;
 uint32_t arrayLayers=1; std::vector<VkImageView> layerViews;
 std::unordered_map<uint32_t,VkImageView> sampledViews;
 uint32_t addr=0,mipAddr=0,width=0,height=0,slices=1,pitch=0,mips=1,format=0,dim=1,tileMode=0,swizzle=0;
 bool isDepth=false,gpuWritten=false,dirty=true,bcDecoded=false;
 gfx::SizeClaim sizeClaim; // a size other than the internal resolution, claimed by a pass (target_scale, gfx/target_size.h)
 bool linearFiltering=false; // device capability for the actual optimal-tiling image format
 uint64_t writeSeq=0,contentHash=0,lastCheckedFrame=~0ull,sparseHash=0;
 bool formatViews=false; // another surface at this address has the same texel bits in another format (adopt_newer_alias)
 uint64_t writtenBackSeq=0; // writeSeq when last written back to guest memory (linear surfaces, write_back_linear_targets)
 // CPU textures: write stamp (write_watch.h) of all levels' pages at the last full check
 uint64_t watchStamp=0; bool watched=false;
 // stereo: eye 1's held commands of this flush generation sample this eye 0 texture (stereo.h)
 uint64_t eyeHeld=0;
 // texture budget (surfaces.cpp texture_budget_step): the frame the texture was last looked up, and whether its image
 // was released to stay within the budget (made again, and uploaded from guest memory, at its next lookup)
 uint64_t lastUsedFrame=0; bool evicted=false;
 bool artisticMips=false; // hand-drawn mip levels (gfx/artistic_mips.h): resolution-aware bias, no forced anisotropy
 uint64_t passReadyFor=0; // made ready before render pass number N (draw.cpp prefetch_pass_reads, pass_reuse.h)
 uint32_t dataSize=0; FormatInfo fmt;
 // FXAA before the HUD (#587, reproj.cpp smooth_scene): the frame whose scene was smoothed in this TV picture;
 // smoothed: a scan (or in-between picture) made from such a picture, which the composition does not smooth again
 uint64_t smoothedFrame=~0ull; bool smoothed=false;
 // sharpening and colour saturation (#746, reproj.cpp color_scene): the frame they were applied in to this picture
 uint64_t postFrame=~0ull;
 mutable std::shared_ptr<CachedGuestLayout> guestLayout;
 float scale=1,sx=1,sy=1;
 float ax=1,ay=1; // aspect-ratio factors of screen-shaped targets (surfaces.cpp)
 // dynamic resolution (dynres.h): the factor of the internal resolution this image was made at (1: off), and
 // images of other recent scales kept for the next change (only their image fields are used; surfaces.cpp)
 float dyn=1;
 std::vector<std::shared_ptr<Surface>> spares;
};
struct SurfaceDesc { uint32_t addr=0,mipAddr=0,width=0,height=0,slices=1,pitch=0,mips=1,format=0,dim=1,tileMode=0,swizzle=0; bool isDepth=false;
                     gfx::SizeRequest sizeRequest; /* from the drawing pass (Surface::sizeClaim) */ };
struct Screen {
#ifdef WWHD_SDL_HOST
 std::atomic<SDL_Window*> window{nullptr};
#else
 void* window=nullptr; // CAMetalLayer of the AppKit view (display.mm)
#endif
 VkSurfaceKHR surface=VK_NULL_HANDLE; VkSwapchainKHR swapchain=VK_NULL_HANDLE;
 VkFormat swapFormat=VK_FORMAT_UNDEFINED; VkExtent2D swapExtent{};
 bool hdrOutput=false;
 bool hdrPq=false; // hdrOutput as HDR10 PQ: composed in FP16 scRGB, then encoded (present.cpp)
 bool hdrCompositionReady=false; // defer metadata until the first actual composition
 bool hdrScanBounded=false; // all guest image quads in the last composition use normalized formats
 // VK_EXT_hdr_metadata: a new swapchain has none; queue_present sends it, and again when the sliders change
 std::atomic<bool> hdrMetadataStale{true};
 std::array<float,4> hdrMetadataSent{};
 std::vector<VkImage> images; std::vector<VkImageLayout> layouts;
 std::vector<ResourceUse> imageUses;
 VkSemaphore acquired=VK_NULL_HANDLE,finished=VK_NULL_HANDLE;
 std::unique_ptr<Surface> scan;
 // Never overwrite the published scan while the next guest frame is being
 // built. Publish at swap; reuse the former published allocation next time.
 std::unique_ptr<Surface> buildingScan;
 // dynamic resolution: scan images of other sizes, kept for the next change (copy_to_scan)
 std::vector<std::unique_ptr<Surface>> scanSpares;
 bool buildingScanDirty=false,buildingScanSrgb=false,scanSrgb=false;
 // Display shape is separate from storage: Half SBS/TAB scans keep eye-sized
 // pixels until final composition, avoiding an upsample followed by a squeeze.
 VkExtent2D scanDisplayExtent{},buildingScanDisplayExtent{};
 std::atomic<bool> visible{true},srgb{false},resize{false};
 int presentMode=-1,presentWanted=-1; // present mode of the swapchain, and the setting it was made for
 std::atomic<int> width{1280},height{720};
 uint64_t swapchainGeneration=0; // renderer-thread lifecycle diagnostics
 std::atomic<uint64_t> presented{0}; // successful queue presentations, for display diagnostics
};
inline VkExtent3D scan_display_extent(const Screen& screen) {
 if(!screen.scan)return {};
 return screen.scanDisplayExtent.width && screen.scanDisplayExtent.height
     ? VkExtent3D{screen.scanDisplayExtent.width,screen.scanDisplayExtent.height,1}
     : screen.scan->extent;
}
struct GpuScopeMetadata {
 uint32_t kind=0; // 0 render pass, 1 feedback copy.
 std::array<VkFormat,8> colors{};
 VkFormat depth=VK_FORMAT_UNDEFINED;
 VkExtent3D extent{};
 uint32_t mips=0,layers=0,aspects=0,colorCount=0;
 std::array<uint32_t,8> slices{};
 uint32_t depthSlice=0;
 bool depthOnly=false;
};
struct GpuScopeToken { uint64_t generation=0; uint32_t index=UINT32_MAX; };
inline constexpr std::array<const char*,9> secondaryStageNames{
 "acquire", "acquire_wait", "ready_fd", "record", "submit", "draw_wait", "returned_fd", "present", "primary_snapshot_record"};
// The draw path's statistics. The render thread's are R.counters; a draw thread counts into its own (draw_counters()),
// added to the renderer's when it joins, so counting stays a plain increment (VR-WakerHD's DrawCounters, MPL in their
// backend.h)
struct DrawCounters {
 uint64_t vertexBindCalls=0,vertexBindSkips=0;
 uint64_t descriptorLookups=0,descriptorCacheHits=0,descriptorAllocations=0,descriptorFastHits=0;
 uint64_t uploadAllocations=0,uploadBytes=0;
 uint64_t vertexHistoryReuseChecks=0,vertexHistoryReuseHits=0,vertexHistoryReuseBytes=0;
 uint64_t vertexHistoryRequests=0,vertexHistoryMatches=0,vertexHistoryBytes=0;
 std::array<uint64_t,7> vertexHistoryDistances{};
 uint64_t vertexDeclaredBytes=0,vertexCopiedBytes=0;
 uint64_t vertexReuseChecks=0,vertexReuseHits=0,vertexReuseBytes=0,vertexReuseCompareNs=0;
 struct CpuPreparationStats {
  uint64_t packCalls=0,packBytes=0,packCapacityGrowths=0,packCapacityGrowthBytes=0;
  uint64_t uniformSnapshotCalls=0,uniformSnapshotBytes=0;
  uint64_t samplerRequests=0,samplerMemoHits=0,samplerMapLookups=0;
  uint64_t uniformReuseChecks=0,uniformReuseComparisons=0,uniformReuseHits=0,uniformReuseBytes=0;
  uint64_t descriptorBindCandidates=0,descriptorWholeMatches=0;
  uint64_t descriptorBindCalls=0,descriptorSkippedSets=0;
  uint64_t pipelineLookups=0,pipelineLastHits=0,pipelineLookasideHits=0,pipelineMapLookups=0;
  std::array<uint64_t,2> descriptorStageMatches{};
 } cpuPreparation;
};
// An open render pass: whether one is open, its attachments and size. The render thread's is R.pass; a draw thread
// records with its own (pass_state(); VR-WakerHD's PassState, MPL in their backend.h)
struct PassState {
 bool rendering=false, tracked=false;
 std::array<Surface*,8> colors{};
 std::array<uint32_t,8> slices{};
 Surface* depth=nullptr;
 uint32_t depthSlice=0, width=0, height=0;
};
struct Renderer {
 vk::VertexFormatPolicy vertexFormats;
 vk::VertexDiagnostics vertexDiagnostics; // issue #207 driver troubleshooting (vertex_format_policy.h)
 VkInstance instance=VK_NULL_HANDLE; VkPhysicalDevice physicalDevice=VK_NULL_HANDLE; VkDevice device=VK_NULL_HANDLE;
 std::unordered_map<VkFormat,VkFormatProperties> formatProperties;
 VkPhysicalDeviceFeatures enabledFeatures{};
 bool computeQueue=false;
 bool bcCpuDecode=false; // BC uploads without BC textures: CPU decoder instead of compute (bc_decoder_choice.h)
 bool clipEmulation=false; // depth clipping in shaders instead of panvk's per-fragment culls (shaders.cpp)
 std::atomic<bool> secondaryPresentHeld{false}; // game-free blocked-present diagnostic
 std::atomic<bool> secondaryInjectAcquireLoss{false},secondaryInjectPresentLoss{false}; // authored WSI diagnostics
 std::atomic<bool> secondaryInjectQueryLoss{false};
 std::atomic<uint64_t> secondarySurfaceLosses{0};
 std::atomic<bool> secondaryAcquireWaiting{false}; // worker acknowledged the acquisition hold
 std::atomic<uint64_t> primarySurfaceLosses{0};
 std::atomic<bool> primaryInjectQueryLoss{false}; // game-free primary recovery diagnostic
 std::atomic<bool> secondaryAcquireHeld{false}; // game-free blocked-acquisition diagnostic
 uint32_t primaryRequestedQueues=1;
 std::atomic<uint32_t> secondaryDeviceSwapchains{0},secondarySharedSnapshots{0};
 std::atomic<uint64_t> secondaryLocalQueueWaits{0};
 // Opt-in diagnostic CPU wall times, including driver waits; not GPU busy times.
 std::atomic<bool> secondaryProfile{false};
 std::array<std::atomic<uint64_t>,secondaryStageNames.size()> secondaryStageNs{},secondaryStageCalls{};
 bool secondaryIsolated=false; // separate logical-device WSI worker
 bool secondaryAcquirePending=false;
 bool secondaryPresentPending=false; // renderer-thread mailbox ownership
 std::atomic<uint64_t> secondaryPresentSkipped{0};
 VkQueue secondaryQueue=VK_NULL_HANDLE;
 uint32_t secondaryQueueFamily=0;
 bool secondaryRetirementHeld=false; // game-free diagnostic loop only
 bool secondaryPresentFences=false; // Android: optional swapchain-maintenance presentation retirement
 std::atomic<uint64_t> secondaryIdleWaits{0},secondaryRetired{0},secondaryRetirementPending{0};
 bool dynamicRenderingKHR=false; // VK_KHR_dynamic_rendering (device older than Vulkan 1.3)
 bool renderPasses=false;
 const char* renderingReason="not initialized";
 bool portabilitySubset=false,imageViewSwizzle=true,imageViewReinterpretation=true;
 PFN_vkSetHdrMetadataEXT setHdrMetadata=nullptr; // VK_EXT_hdr_metadata, when the device offers it
 bool attachmentViewUsage=false; // attachment views name their usage (issue #144: Intel; WWHD_VK_ATTACHMENT_VIEW_USAGE)
 bool imageView2DOn3DImage=true; // 2D views of volume slices (render targets); core Vulkan 1.1, optional in the portability subset
 bool samplerMipLodBias=true,separateStencilMaskRef=true,constantAlphaColorBlendFactors=true,vertexAttributeAccessBeyondStride=true,samplerMirrorClampToEdge=false;
 VkPhysicalDeviceProperties properties{}; VkQueue queue=VK_NULL_HANDLE; uint32_t queueFamily=0;
 bool gpuTimestampsEnabled=false,gpuPassTimestampsEnabled=false;
 uint32_t gpuTimestampValidBits=0;
 struct GpuTimestampStats {
  double intervalNs=0,maxIntervalNs=0;
  uint64_t submissions=0,unavailable=0,zeroIntervals=0;
 } gpuTimestampStats, gpuTimestampLifetimeStats;
 VkPipelineCache pipelineCache=VK_NULL_HANDLE;
 bool pipelineCacheDirty=false;
 uint64_t pipelineCacheChangedFrame=0;
 VkCommandPool commandPool=VK_NULL_HANDLE; VkCommandBuffer cmd=VK_NULL_HANDLE; VkFence fence=VK_NULL_HANDLE;
 VkDescriptorPool descriptorPool=VK_NULL_HANDLE; bool recording=false;
 // Descriptor reuse must include this epoch: pool handles repeat after reset.
 uint64_t submissionGeneration=0;
 // the draw path's counters: the render thread's (draw_counters(): a draw thread's own while it records)
 DrawCounters counters;
 uint64_t pipelineCreates=0,pipelineCreateNs=0;
 // pipelines the game asked for that were not made yet this run, and how many of them the recipe database knew
 uint64_t pipelineKeysNew=0,pipelineKeysKnown=0;
 // the render thread's open render pass (pass_state(): a draw thread's own while it records)
 PassState pass;
 uint32_t mainDepthAddr=0;
 uint64_t renderPassCount=0;
 // pass_reuse.h: draws kept in the open pass with a subset of its colour targets; textures made ready before
 // their pass, and how many of those the pass then read; sampled textures whose first read ended a pass
 uint64_t passSubsetKept=0,passPrefetched=0,passPrefetchUsed=0,passSplitsSeen=0;
 uint64_t frame=0,drawCount=0; std::atomic<uint64_t> completed{0};
 struct UploadBlock { Buffer buffer; VkDeviceSize used=0; };
 std::vector<UploadBlock> uploadBlocks;
 // texture staging taken from the arena in the recording submission (reset when a submission is activated)
 VkDeviceSize textureStagingBytes=0;
 // Upload arena memory is HOST_CACHED|HOST_COHERENT (every block so far): CPU reads of it are as fast as
 // heap reads (Apple silicon/MoltenVK, many UMA drivers). uploadReadsDirect: the snapshot reuse caches
 // and the native index scan may read mapped upload slices instead of keeping CPU copies (auto: when
 // uploadCached; WWHD_VK_UPLOAD_READS=shadow|direct forces a mode). Set by allocate_upload.
 bool uploadCached=false,uploadReadsDirect=false;
 std::vector<std::function<void()>> completions;
 std::vector<Buffer> garbageBuffers;
 std::vector<VkFramebuffer> garbageFramebuffers;
 std::vector<bufcache::Region> garbageCacheRegions; // buffer cache regions replaced while recording
 struct RetiredImage { VkImage image;VkDeviceMemory memory;std::vector<VkImageView> views; }; std::vector<RetiredImage> garbageImages;
 // Each submission retains its pools, upload bytes and deferred objects until
 // its fence completes. The fields above alias the active recording slot.
 struct Submission {
  VkCommandPool commandPool=VK_NULL_HANDLE;
  VkCommandBuffer cmd=VK_NULL_HANDLE;
  VkFence fence=VK_NULL_HANDLE;
  VkDescriptorPool descriptorPool=VK_NULL_HANDLE;
  VkQueryPool timestampQueries=VK_NULL_HANDLE;
  bool timestampRecorded=false;
  bool dynresTiming=false; // the two timestamps were recorded for dynamic resolution (dynres.h)
  uint64_t timestampFrame=0;
  uint32_t perfQuery=UINT32_MAX;
  static constexpr uint32_t maxGpuScopes=256;
  struct GpuScope { GpuScopeMetadata metadata{}; uint64_t draws=0,generation=0; bool ended=false; };
  std::array<GpuScope,maxGpuScopes> gpuScopes{};
  uint32_t gpuScopeCount=0,activeRenderScope=UINT32_MAX;
  bool pending=false;
  bool retainedUnsubmitted=false;
  DeferredCommands* deferredOwner=nullptr;
  uint64_t serial=0; // Submission order on the single graphics queue.
  uint64_t recordedFrame=0; // R.frame when sealed: frames in flight (WWHD_VK_STATS)
  uint64_t recordWorkerSerial=0; // CPU acknowledgment before ANY fence query or pool reuse.
  uint64_t activation=0; // R.submissionGeneration at this slot's last activation (cheapib b1's hold users)
  std::vector<UploadBlock> uploadBlocks;
  std::vector<std::function<void()>> completions;
  std::vector<Buffer> garbageBuffers;
  std::vector<VkFramebuffer> garbageFramebuffers;
  std::vector<RetiredImage> garbageImages;
  std::vector<bufcache::Region> garbageCacheRegions;
 };
 // The submission ring (submission_pool.h): sized at device creation, WWHD_VK_SUBMISSION_POOL.
 std::deque<Submission> submissions=std::deque<Submission>(4);
 size_t activeSubmission=0;
 Screen tv,drc;
 std::unordered_multimap<uint32_t,std::unique_ptr<Surface>> surfaces;
 std::vector<Surface*> linearTargets; // linear-aligned colour surfaces (never removed, like surfaces): GX2DrawDone write-back
};
extern Renderer R;
// the calling thread's render pass: R.pass unless set_thread_pass_state gave it its own (draw_thread_state.h: a plain
// global while no draw thread is possible this session)
namespace thread_state {
DRAW_THREAD_VAR(pass, PassState*)
}  // namespace thread_state
inline PassState& pass_state() { PassState* p = thread_state::pass(); return p ? *p : R.pass; }
namespace thread_state {
DRAW_THREAD_VAR(counters, DrawCounters*)
}  // namespace thread_state
inline DrawCounters& draw_counters() { DrawCounters* c = thread_state::counters(); return c ? *c : R.counters; }
inline void set_thread_draw_counters(DrawCounters* c) { thread_state::counters() = c; }  // null: R.counters again
namespace thread_state {
DRAW_THREAD_VAR(uploadBlocks, std::vector<Renderer::UploadBlock>*)
DRAW_THREAD_VAR(descriptorPool, VkDescriptorPool*)
}  // namespace thread_state
// the calling thread's upload arena and descriptor pool: the active submission's (R.uploadBlocks, R.descriptorPool)
// unless a draw thread set its own
inline std::vector<Renderer::UploadBlock>& upload_blocks() { auto* b = thread_state::uploadBlocks(); return b ? *b : R.uploadBlocks; }
inline VkDescriptorPool& descriptor_pool() { auto* p = thread_state::descriptorPool(); return p ? *p : R.descriptorPool; }
inline void set_thread_upload_blocks(std::vector<Renderer::UploadBlock>* b) { thread_state::uploadBlocks() = b; }
inline void set_thread_descriptor_pool(VkDescriptorPool* p) { thread_state::descriptorPool() = p; }
inline void set_thread_pass_state(PassState* pass) { thread_state::pass() = pass; }  // null: R.pass again
void invalidate_surface_cache(decltype(Renderer::surfaces)& surfaces,
                              uint32_t flags, uint32_t addr, uint32_t size);
// Render-thread checkpoint; failures leave the cache dirty for a later retry.
void save_pipeline_cache(bool shutdown = true);
void present_completed_frame_while_pipeline_pending();
// Held while a draw resolves and binds its descriptor sets (issue #1091): a pipeline or shader that compiles in
// the middle of that (the full-resolution shadow stand-in's helper passes, a scaled copy, ...) waits without the
// repeated presentation above. That presentation submits the command buffer and activates the next submission slot,
// so the vertex stage's set (and its uniform slices), made in the old slot, would be bound in the new one: with
// descriptor tokens a stale token (abort), without them a set whose pool is reset while the new slot still uses it
// (device lost). Per thread (draw_thread_state.h), nests.
namespace thread_state {
DRAW_THREAD_VAR(presentHolds, unsigned)
}  // namespace thread_state
struct PendingPresentHold {
  PendingPresentHold() { ++thread_state::presentHolds(); }
  ~PendingPresentHold() { --thread_state::presentHolds(); }
  PendingPresentHold(const PendingPresentHold&) = delete;
  PendingPresentHold& operator=(const PendingPresentHold&) = delete;
};
// test switch WWHD_TEST_1091_NO_HOLD: 1 the hold is ignored (draw() then leaves out a draw whose sets crossed a slot),
// 2 also without draw()'s check (the behaviour before the fix)
int pending_present_hold_test();
inline bool pending_present_held() { return thread_state::presentHolds() != 0 && !pending_present_hold_test(); }
void begin_pipeline_pending_frame();
// Only guest GX2Flush uses this asynchronous path. flush() remains a drain for
// readbacks and renderer tools; final presentation also waits synchronously.
void flush_async();
void reset_pipeline_lookup_cache();
void reset_thread_lookup_memos();
uint64_t draw_batch_submissions();
void vk_check(VkResult result,const char* operation);
// Immutable physical-device capabilities, cached on the renderer thread.
const VkFormatProperties& format_properties(VkFormat format);
uint32_t memory_type(uint32_t bits,VkMemoryPropertyFlags properties);
// preferred: extra property flags used when a memory type has them (else the required ones only)
Buffer create_buffer(VkDeviceSize size,VkBufferUsageFlags usage,VkMemoryPropertyFlags properties,
                     VkMemoryPropertyFlags preferred=0);
// host-visible TRANSFER_DST buffer the CPU reads back, host-cached where available
Buffer create_readback_buffer(VkDeviceSize size);
UploadSlice allocate_upload(VkDeviceSize size,VkDeviceSize alignment);
// WWHD_VK_WARM_PRUNE=1 during the setup's preparation (--warm-shaders): the driver cache is rebuilt from the recipes
bool warm_prune_enabled();
// A slice of the current submission's upload arena only if it fits in a block it already has (no new block);
// an empty slice otherwise. Texture staging (surfaces.cpp upload_surface, WWHD_VK_TEXTURE_STAGING).
UploadSlice allocate_upload_no_grow(VkDeviceSize size,VkDeviceSize alignment);
// Renderer smoke tests exercise the production snapshot helper with host data.
UploadSlice vertex_window_smoke_snapshot(uint32_t binding,uint32_t address,
    uint32_t reservation,uint32_t windowOffset,uint32_t windowLength,
    const void* data,bool poisonUnused);
// Synthetic shader metadata drives the production texture-binding path.
// the game's pipelines, those still compiling and the failed ones (draw.cpp; the memory log)
void guest_pipeline_counts(size_t& total, size_t& compiling, size_t& failed);
VkDescriptorSet texture_stage_smoke_bind(const uint32_t* registers,
    VkDescriptorSetLayout layout, uint32_t textureCount);
void defer_buffer(Buffer buffer);
void defer_surface_image(VkImage image,VkDeviceMemory memory,std::vector<VkImageView> views);
VkCommandBuffer command_buffer();
void end_encoder();
void gpu_begin_render_scope(const std::array<Surface*,8>&,Surface*,const uint32_t*,uint32_t,uint32_t,uint32_t);
void gpu_count_render_draw();
GpuScopeToken gpu_begin_feedback_scope(const Surface&);
void gpu_end_feedback_scope(GpuScopeToken);
bool narrow_barriers();
void transition_buffer(Buffer&, VkPipelineStageFlags, VkAccessFlags);
// true: a barrier was recorded
bool transition_image(Surface*,VkImageLayout,VkPipelineStageFlags stage=VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VkAccessFlags access=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT);
void forget_texture_views();
void service_captures();
void request_tv_dump(const std::string&, int);
void create_surface_image(Surface*,bool forRendering,VkExtent3D explicitExtent = {},
                          uint32_t sharedQueueFamily = VK_QUEUE_FAMILY_IGNORED);
void reset_ao_private_cache();
// depth-aware shadow softening (draw.cpp shadow_twin): G and B of a step of the sun shadow mask's chain from its
// twin, averaged over each pixel of the game's target; its R and A stay (surfaces.cpp). When orig and guide are
// provided (Hybrid), composites untouched Original orig with the depth-aware merge using the cached front pyramid.
void draw_shadow_merge(Surface* twin, Surface* dst, uint32_t dstSlice, Surface* orig = nullptr,
                       Surface* guide = nullptr, bool sharpLevel = false, uint64_t frontKey = 0);
// the full-resolution shadow read's stand-in (draw.cpp full_shadow_image): src (the chain's 240x135 twin) per pixel
// of dst from dstX on, guided by the light buffer's twin's key and the scene depth; in Hybrid mode (hybridMode > 0),
// composites untouched Original shadows (origSoft, and origL0 when available) with depth-aware softening where a
// nearer foreground silhouette of matching sign would cast an outer halo.
void draw_shadow_upsample(Surface* src, Surface* guide, Surface* dst, uint32_t dstSlice, uint32_t dstX = 0,
                          float hybridMode = 0.0f, Surface* depth = nullptr, Surface* origSoft = nullptr,
                          Surface* origL0 = nullptr, uint64_t frontKey = 0);
void release_shadow_upsample_scratch(int eye = -1);
void destroy_surface_image(Surface*);
// once per frame (swap): the texture budget's sweep (WWHD_VK_TEXTURE_BUDGET)
void texture_budget_step();
// low memory (platform/memory_trim.h): releases the CPU textures not looked up within `idle` frames; bytes released
uint64_t trim_textures(uint64_t idle, uint64_t& released);
// releases one texture's image as the budget does (smoke test); its next lookup makes it again
void release_texture_image(Surface* s);
// texture staging (surfaces.cpp): -1 as WWHD_VK_TEXTURE_STAGING says, 0 own buffers, 1 the upload arena (smoke test)
extern int g_texture_staging_override;
VkImageView layer_view(Surface*,uint32_t slice);
VkImageView make_sampled_view(Surface*,uint32_t key); // a sampled view by its key (surfaces.cpp sampled_texture_view)
// whether a Surface::sampledViews key is one make_sampled_view stands for (view type << 12 | four 3-bit selectors).
// The map also holds views of other kinds under keys with high bits set (depth_copy_source_view, the cloud
// shadows' depth_view): copying a surface's views to another image (dynamic resolution's kept images) takes only
// these; the others are made at their first use (issue #728: a cloud key read as a view type crashed NVIDIA)
inline bool texture_view_key(uint32_t key) { return (key >> 12) <= uint32_t(VK_IMAGE_VIEW_TYPE_CUBE_ARRAY); }
void touch_image(Surface*); // dynamic resolution: clear an image made ahead once (surfaces.cpp)
VkImageView sampled_texture_view(Surface*,const uint32_t* texWords);
Surface* find_or_create_surface(const SurfaceDesc&,bool forRendering);
Surface* color_target(const uint32_t*,int,uint32_t* slice=nullptr,gfx::SizeRequest claim={});
Surface* depth_target(const uint32_t*,uint32_t* slice=nullptr);
Surface* surface_from_color_buffer(uint32_t,uint32_t* firstSlice=nullptr,uint32_t* numSlices=nullptr);
Surface* surface_from_depth_buffer(uint32_t,uint32_t* firstSlice=nullptr,uint32_t* numSlices=nullptr);
// maxLevels: the mip levels the sampler can reach; a rendered picture's mip chain is built that far
Surface* sampled_texture(const uint32_t*,bool,uint32_t maxLevels=16);
// read-only check for console-grid shaders: true only when every cached surface at this texture
// descriptor's address has exact whole k x k host texels per guest texel
bool sampled_texture_whole_grid(const uint32_t*);
void upload_surface(Surface*);
void resample(Surface*,Surface*,uint32_t slices,float uMax=1,float vMax=1,uint32_t dstW=0,uint32_t dstH=0);
// scaled depth copies: blitted where the device can, else drawn (surfaces.cpp, issue #72);
// WWHD_VK_DEPTH_COPY=draw / =none override this for tests
enum class DepthCopyOverride { None, Draw, Unsupported };
extern DepthCopyOverride g_depthCopyOverride;
float res_scale();void set_res_scale(float);void latch_res_scale();
// dynamic resolution: the picture size the layout uses (the scan at the full internal resolution)
float nominal_width(const Surface*);float nominal_height(const Surface*);
uint64_t next_write_seq();
// Surface epoch (surfaces.cpp): bumped whenever the result of a texture or render-target lookup
// (find_or_create_surface, sampled views, sampler choice) or the content of a sampled CPU texture can
// change without a register write: surfaces created or their images destroyed/replaced, CPU texture
// uploads, GPU writes outside the draw's own targets (clears, copies), CPU copies, save-state resets.
// The continued-draw fast path (draw.cpp) reuses resolved state only within one epoch.
extern uint64_t g_surface_epoch;
// bumped whenever a surface cache gains, loses or swaps surfaces (texture invalidation's footprint index)
extern uint64_t g_surface_set_gen;
#ifdef WWHD_NATIVE_DRAW
// surfaces.cpp: bumped with g_surface_epoch wherever a surface's image, size or place in the cache changes (made,
// image destroyed or replaced, rescaled, restored, eye size, CPU copy, save-state reset); not by content uploads and
// GPU writes. The J3D material cache (draw.cpp) holds its entries while it is unchanged.
extern uint64_t g_surface_struct_gen;
#endif
#ifdef WWHD_DECOMP_FAST
}  // namespace gfxvk
namespace cheapib { extern bool g_b1_capturing; void b1_note_written(void* surface); void b1_note_alloc(uint64_t buffer, uint64_t offset, uint64_t size, void* mapped); }  // (cheapib b1: replayed calls mark them again; WWHD_CHEAPIB_B1_CHECK's upload list)
namespace gfxvk {
#define CHEAPIB_NOTE_WRITTEN(s) if (cheapib::g_b1_capturing) cheapib::b1_note_written(s);
#else
#define CHEAPIB_NOTE_WRITTEN(s)
#endif
inline void mark_gpu_written(Surface* s){CHEAPIB_NOTE_WRITTEN(s) s->gpuWritten=true;s->writeSeq=next_write_seq();++g_surface_epoch;}
// A draw's own attachments: their newer writeSeq can only change lookups at their own addresses,
// which the fast path excludes (draw.cpp); a surface becoming GPU-written still ends the epoch.
inline void mark_draw_target_written(Surface* s){CHEAPIB_NOTE_WRITTEN(s) if(!s->gpuWritten)++g_surface_epoch;s->gpuWritten=true;s->writeSeq=next_write_seq();}
}

namespace gfxvk { void reset_feedback_images(); } // Call before device teardown, then drain retirements.

#ifdef WWHD_SDL_HOST
namespace gfxvk { SDL_Window* ensure_gamepad_window(bool create = true); bool gamepad_window_available(); }
#endif
namespace gfxvk {
// Renderer-thread/execution-mutex only; opt-in diagnostic endpoints.
void poll_present_observer();
void flush_present_observer();
}
