#include "leiasr_present.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "leiasr.h"
#include "api.h"
#include "deferred_dispatch.h"
#include "stereo.h"
#include <vulkan/vulkan_win32.h>
#include "runtime.h"
#include <cstring>

namespace gfxvk {
namespace {
bool deviceSupported = false;
struct {
    bool imported = false;
    Surface pair, woven;
    VkSemaphore fence = VK_NULL_HANDLE;  // timeline: the shared D3D11 fence
    uint64_t value = 0;                  // its last value used
    bool wovenOwned = false;             // the woven picture was taken over from Direct3D and not given back yet
    // A semaphore wait orders only the commands of its own batch. This batch is one full barrier, which orders
    // everything submitted later behind it.
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer barrier = VK_NULL_HANDLE;
} g;

HWND window() {
    SDL_Window* w = R.tv.window;
    return w ? HWND(SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr)) : nullptr;
}

bool ok(VkResult result, const char* what) {
    if (result == VK_SUCCESS) return true;
    LOG("[leiasr] %s failed (VkResult %d)", what, int(result));
    return false;
}

template <class F> F device_function(const char* name) { return reinterpret_cast<F>(vkGetDeviceProcAddr(R.device, name)); }

bool import_texture(Surface& s, HANDLE handle, uint32_t width, uint32_t height, VkImageUsageFlags usage) {
    constexpr auto kType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT;
    s.width = s.pitch = width;
    s.height = height;
    s.slices = s.mips = s.dim = 1;
    s.format = 0x1a;  // GX2 UNORM_R8_G8_B8_A8
    s.fmt = format_info(s.format, false);
    s.fmt.pixel = VK_FORMAT_R8G8B8A8_UNORM;
    s.extent = {width, height, 1};
    s.usage = usage;
    s.linearFiltering = true;
    VkExternalMemoryImageCreateInfo external{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO};
    external.handleTypes = kType;
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.pNext = &external;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = s.fmt.pixel;
    info.extent = s.extent;
    info.mipLevels = info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    if (!ok(vkCreateImage(R.device, &info, nullptr, &s.image), "shared image")) return false;
    const auto handleProperties =
        device_function<PFN_vkGetMemoryWin32HandlePropertiesKHR>("vkGetMemoryWin32HandlePropertiesKHR");
    VkMemoryWin32HandlePropertiesKHR memory{VK_STRUCTURE_TYPE_MEMORY_WIN32_HANDLE_PROPERTIES_KHR};
    if (!handleProperties || !ok(handleProperties(R.device, kType, handle, &memory), "shared memory properties")) return false;
    VkMemoryRequirements requirements;
    vkGetImageMemoryRequirements(R.device, s.image, &requirements);
    const uint32_t types = requirements.memoryTypeBits & memory.memoryTypeBits;
    if (!types) return ok(VK_ERROR_INVALID_EXTERNAL_HANDLE, "shared memory type");
    VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
    dedicated.image = s.image;
    VkImportMemoryWin32HandleInfoKHR import{VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR};
    import.pNext = &dedicated;
    import.handleType = kType;
    import.handle = handle;
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.pNext = &import;
    allocation.allocationSize = requirements.size;
    while (!(types >> allocation.memoryTypeIndex & 1)) ++allocation.memoryTypeIndex;
    if (!ok(vkAllocateMemory(R.device, &allocation, nullptr, &s.memory), "shared memory") ||
        !ok(vkBindImageMemory(R.device, s.image, s.memory, 0), "shared memory binding"))
        return false;
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = s.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = info.format;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    return ok(vkCreateImageView(R.device, &view, nullptr, &s.view), "shared image view");
}

bool import_fence(HANDLE handle) {
    VkSemaphoreTypeCreateInfo type{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
    type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    info.pNext = &type;
    if (!ok(vkCreateSemaphore(R.device, &info, nullptr, &g.fence), "timeline semaphore")) return false;
    const auto import = device_function<PFN_vkImportSemaphoreWin32HandleKHR>("vkImportSemaphoreWin32HandleKHR");
    VkImportSemaphoreWin32HandleInfoKHR from{VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_WIN32_HANDLE_INFO_KHR};
    from.semaphore = g.fence;
    from.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE_BIT;  // (D3D11 fences are the same objects)
    from.handle = handle;
    return import && ok(import(R.device, &from), "shared fence");
}

VkImageMemoryBarrier image_barrier(const Surface& s) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.image = s.image;
    b.oldLayout = b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    return b;
}

bool make_barrier() {
    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.queueFamilyIndex = R.queueFamily;
    if (!ok(vkCreateCommandPool(R.device, &pool, nullptr, &g.pool), "command pool")) return false;
    VkCommandBufferAllocateInfo allocation{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    allocation.commandPool = g.pool;
    allocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocation.commandBufferCount = 1;
    if (!ok(vkAllocateCommandBuffers(R.device, &allocation, &g.barrier), "command buffer")) return false;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT;
    if (!ok(vkBeginCommandBuffer(g.barrier, &begin), "command buffer")) return false;
    // (the driver's own entry point: this buffer is not part of the renderer's command stream)
    auto b = image_barrier(g.woven);  // taken over from Direct3D
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
    b.dstQueueFamilyIndex = R.queueFamily;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    gfxvk::vkCmdPipelineBarrier(g.barrier, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0,
                         nullptr, 1, &b);
    return ok(vkEndCommandBuffer(g.barrier), "command buffer");
}

// The renderer's images go through its deferred releases; what this file submits by itself has no fence, so the
// queue is idle first.
void release() {
    if (g.imported) {
        submit_before_external_work();
        ok(vkQueueWaitIdle(R.queue), "waiting for the GPU");
    }
    destroy_surface_image(&g.pair);
    destroy_surface_image(&g.woven);
    if (g.fence) vkDestroySemaphore(R.device, g.fence, nullptr);
    if (g.pool) vkDestroyCommandPool(R.device, g.pool, nullptr);
    flush();
    g.imported = false;
    g.pair = {};
    g.woven = {};
    g.fence = VK_NULL_HANDLE;
    g.value = 0;
    g.wovenOwned = false;
    g.pool = VK_NULL_HANDLE;
    g.barrier = VK_NULL_HANDLE;
}

bool import(const leiasr::Shared& shared) {
    constexpr VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    g.imported = import_texture(g.pair, shared.input, shared.width * 2, shared.height, usage) &&
                 import_texture(g.woven, shared.output, shared.width, shared.height, usage) && import_fence(shared.fence) &&
                 make_barrier();
    return g.imported;
}

void give_up() {
    release();
    leiasr::close();
    leiasr::currentStatus = leiasr::Status::Failed;
    deviceSupported = false;  // not tried again until the mode is chosen again
}

bool queue(const VkCommandBuffer* commands, uint64_t wait, uint64_t signal, const char* what) {
    VkTimelineSemaphoreSubmitInfo values{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO};
    VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    info.pNext = &values;
    const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    if (wait) {
        values.waitSemaphoreValueCount = info.waitSemaphoreCount = 1;
        values.pWaitSemaphoreValues = &wait;
        info.pWaitSemaphores = &g.fence;
        info.pWaitDstStageMask = &stage;
    }
    if (signal) {
        values.signalSemaphoreValueCount = info.signalSemaphoreCount = 1;
        values.pSignalSemaphoreValues = &signal;
        info.pSignalSemaphores = &g.fence;
    }
    if (commands) {
        info.commandBufferCount = 1;
        info.pCommandBuffers = commands;
    }
    return ok(vkQueueSubmit(R.queue, 1, &info, VK_NULL_HANDLE), what);
}
bool wasSupported = false;
}  // namespace

void leiasr_device_supported(bool on) { deviceSupported = wasSupported = on; }

Surface* leiasr_begin(Screen& tv) {
    const HWND hwnd = window();
    const uint32_t width = tv.swapExtent.width, height = tv.swapExtent.height;
    if (!deviceSupported) {
        leiasr::currentStatus = leiasr::Status::Failed;
        return nullptr;
    }
    // the woven pixels are the panel's: a window that is just being resized has no use for them
    RECT client{};
    if (!hwnd || !GetClientRect(hwnd, &client) || client.right != LONG(width) || client.bottom != LONG(height)) return nullptr;
    if (leiasr::session_changes(hwnd, width, height)) release();
    static const auto identity = [] {
        VkPhysicalDeviceIDProperties id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
        VkPhysicalDeviceProperties2 properties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        properties.pNext = &id;
        vkGetPhysicalDeviceProperties2(R.physicalDevice, &properties);
        if (!id.deviceLUIDValid) {
            LOG("[leiasr] not available: the Vulkan device has no LUID to find it in Direct3D");
            deviceSupported = false;
        }
        return id;
    }();
    if (!deviceSupported) return nullptr;
    const leiasr::Shared* shared = leiasr::session(hwnd, identity.deviceLUID, width, height);
    if (!shared) return nullptr;
    if (!g.imported && !import(*shared)) {
        give_up();
        return nullptr;
    }
    const bool can = leiasr::on_display();
    leiasr::lens(can);
    if (!can) return nullptr;
    g.pair.layout = VK_IMAGE_LAYOUT_UNDEFINED;  // drawn anew
    return &g.pair;
}

Surface* leiasr_weave() {
    VkImageMemoryBarrier b[2] = {image_barrier(g.pair), image_barrier(g.woven)};
    b[0].srcQueueFamilyIndex = R.queueFamily;  // the pair, handed to Direct3D
    b[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
    b[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    // the last woven picture, given back before Direct3D draws the next one into it (after the frame that showed it)
    b[1].oldLayout = g.woven.layout == VK_IMAGE_LAYOUT_UNDEFINED ? VK_IMAGE_LAYOUT_GENERAL : g.woven.layout;
    b[1].srcQueueFamilyIndex = R.queueFamily;
    b[1].dstQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
    b[1].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    record::vkCmdPipelineBarrier(command_buffer(), VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0,
                                 nullptr, 0, nullptr, g.wovenOwned ? 2 : 1, b);
    g.wovenOwned = false;
    submit_before_external_work();
    const uint64_t composed = ++g.value, woven = ++g.value;
    if (!queue(nullptr, 0, composed, "handing the picture over") || !leiasr::weave(composed, woven) ||
        !queue(&g.barrier, woven, 0, "taking the picture back")) {
        give_up();
        return nullptr;
    }
    g.wovenOwned = true;
    g.woven.layout = VK_IMAGE_LAYOUT_GENERAL;
    g.woven.use = {};
    g.woven.smoothed = true;  // no FXAA: every pixel belongs to one eye
    return &g.woven;
}

void leiasr_frame() {
    if (stereo::frame.mode == stereo::LeiaSR) {
        if (leiasr::status() == leiasr::Status::Weaving && IsIconic(window())) leiasr::lens(false);
        return;
    }
    deviceSupported = wasSupported;
    if (leiasr::status() == leiasr::Status::Idle) return;
    if (g.imported) release();
    leiasr::close();
}
}  // namespace gfxvk
#endif
