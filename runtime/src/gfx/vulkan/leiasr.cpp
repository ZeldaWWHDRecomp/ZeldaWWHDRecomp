// The runtime's C++ classes are called through their exported functions (by decorated name): no SDK, import
// library or virtual table is needed, and a runtime without one of them is refused instead of crashing.
#include "leiasr.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_6.h>

#include <cstdlib>
#include <cstring>
#include <string>

#include "runtime.h"

namespace leiasr {
namespace {

void set_status(Status s) { currentStatus.store(s, std::memory_order_relaxed); }

template <class T> void release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

// The runtime throws C++ exceptions of the Microsoft ABI (no service, display unplugged), which this
// compiler's catch does not see. They are structured exceptions underneath; only those are caught here, so
// a real crash inside the runtime still reaches the crash report.
constexpr DWORD kMsvcException = 0xE06D7363;  // ('msc')
DWORD guarded(void (*call)(void*), void* arg) {
    __try {
        call(arg);
    } __except (GetExceptionCode() == kMsvcException ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return kMsvcException;
    }
    return 0;
}
template <class F> DWORD guarded(F&& f) {
    return guarded([](void* p) { (*static_cast<F*>(p))(); }, &f);
}

// ---------------------------------------------------------------- the runtime
struct Runtime {
    using Context = void;
    // SR::SRContext (SimulatedRealityCore.dll)
    Context* (*create)(bool lens, int mode) = nullptr;
    void (*initialize)(Context*) = nullptr;
    void (*destroy)(Context*) = nullptr;
    // SR::PredictingDX11Weaver (SimulatedRealityDirectX.dll)
    void* (*construct)(void* self, Context*, ID3D11Device*, ID3D11DeviceContext*, unsigned w, unsigned h, HWND) = nullptr;
    void (*destruct)(void* self) = nullptr;
    void (*setInput)(void* self, ID3D11ShaderResourceView*) = nullptr;
    void (*setSrgb)(void* self, bool read, bool write) = nullptr;
    void (*setLatency)(void* self, uint64_t frames) = nullptr;
    void (*lateLatching)(void* self, bool on) = nullptr;
    bool (*canWeave)(void* self, unsigned w, unsigned h) = nullptr;
    void (*weave)(void* self, unsigned w, unsigned h) = nullptr;
    // the switchable lens (SimulatedRealityDisplays.dll, its C interface); optional
    void* (*createLens)(Context*) = nullptr;
    void (*lensOn)(void*) = nullptr;
    void (*lensOff)(void*) = nullptr;
    bool loaded = false;
};
constexpr int kNonBlockingClient = 5;  // SRContext::NetworkMode: one attempt to reach the service
constexpr wchar_t kCore[] = L"SimulatedRealityCore.dll", kDirectX[] = L"SimulatedRealityDirectX.dll";

bool has_runtime(const std::wstring& dir) {
    return GetFileAttributesW((dir + L"\\" + kCore).c_str()) != INVALID_FILE_ATTRIBUTES &&
           GetFileAttributesW((dir + L"\\" + kDirectX).c_str()) != INVALID_FILE_ATTRIBUTES;
}
std::wstring registry_string(const wchar_t* key, const wchar_t* value) {
    wchar_t text[1024];
    DWORD size = sizeof text;
    // (a service's ImagePath is usually REG_EXPAND_SZ: RegGetValue expands it)
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | 0x00010000 /* RRF_SUBKEY_WOW6464KEY */,
                     nullptr, text, &size))
        return {};
    return text;
}
// The folder of the runtime: what its installer registered, then the usual places (all only an administrator can
// write; the search path is not used).
std::wstring find_runtime() {
    std::wstring dir = registry_string(L"SOFTWARE\\Dimenco\\Simulated Reality", nullptr);
    if (!dir.empty() && has_runtime(dir + L"\\bin")) return dir + L"\\bin";
    dir = registry_string(L"SYSTEM\\CurrentControlSet\\Services\\SR Service", L"ImagePath");
    if (!dir.empty() && dir[0] == L'"') dir = dir.substr(1, dir.find(L'"', 1) - 1);
    if (const size_t slash = dir.find_last_of(L'\\'); slash != std::wstring::npos && has_runtime(dir.substr(0, slash)))
        return dir.substr(0, slash);
    wchar_t files[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"ProgramW6432", files, MAX_PATH);
    if (!n || n >= MAX_PATH) return {};
    for (const wchar_t* sub : {L"\\LeiaSR\\Platform\\bin", L"\\Acer\\SpatialLabs\\Platform\\bin", L"\\Simulated Reality\\Platform\\bin"})
        if (has_runtime(std::wstring(files) + sub)) return std::wstring(files) + sub;
    return {};
}
const std::wstring& runtime_dir() {
    static const std::wstring dir = find_runtime();
    return dir;
}

Runtime load_runtime() {
    Runtime r;
    const std::wstring& dir = runtime_dir();
    if (dir.empty()) {
        LOG("[leiasr] the runtime is not installed");
        return r;
    }
    constexpr DWORD flags = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32;
    const HMODULE core = LoadLibraryExW((dir + L"\\" + kCore).c_str(), nullptr, flags);
    const HMODULE directx = core ? LoadLibraryExW((dir + L"\\" + kDirectX).c_str(), nullptr, flags) : nullptr;
    if (!core || !directx) {
        LOG("[leiasr] the runtime cannot be loaded from %ls (error %lu)", dir.c_str(), GetLastError());
        return r;
    }
    bool ok = true;
    auto get = [&ok](HMODULE m, auto& f, const char* name, bool required = true) {
        f = reinterpret_cast<std::decay_t<decltype(f)>>(reinterpret_cast<void*>(GetProcAddress(m, name)));
        if (!f && required) {
            LOG("[leiasr] the runtime has no %s", name);
            ok = false;
        }
    };
    get(core, r.create, "?create@SRContext@SR@@SAPEAV12@_NW4NetworkMode@12@@Z");
    get(core, r.initialize, "?initialize@SRContext@SR@@QEAAXXZ");
    get(core, r.destroy, "?deleteSRContext@SRContext@SR@@SAXPEAV12@@Z");
    get(directx, r.construct, "??0PredictingDX11Weaver@SR@@QEAA@AEAVSRContext@1@PEAUID3D11Device@@PEAUID3D11DeviceContext@@IIPEAUHWND__@@@Z");
    get(directx, r.destruct, "??1PredictingDX11Weaver@SR@@QEAA@XZ");
    get(directx, r.setInput, "?setInputFrameBuffer@DX11WeaverBase@SR@@QEAAXPEAUID3D11ShaderResourceView@@@Z");
    get(directx, r.setSrgb, "?setShaderSRGBConversion@DX11WeaverBase@SR@@QEAAX_N0@Z");
    get(directx, r.canWeave, "?canWeave@DX11WeaverBase@SR@@QEAA_NII@Z");
    get(directx, r.weave, "?weave@DX11WeaverBase@SR@@QEAAXII@Z");
    get(directx, r.setLatency, "?setLatencyInFrames@PredictingDX11Weaver@SR@@QEAAX_K@Z", false);
    get(directx, r.lateLatching, "?enableLateLatching@DX11WeaverBase@SR@@QEAAX_N@Z", false);
    if (const HMODULE displays = LoadLibraryExW((dir + L"\\SimulatedRealityDisplays.dll").c_str(), nullptr, flags)) {
        get(displays, r.createLens, "createSwitchableLensHint", false);
        get(displays, r.lensOn, "lensEnableHint", false);
        get(displays, r.lensOff, "lensDisableHint", false);
        if (!r.lensOn || !r.lensOff) r.createLens = nullptr;
    }
    r.loaded = ok;
    if (ok) LOG("[leiasr] runtime %ls", dir.c_str());
    return r;
}
const Runtime& runtime() {
    static const Runtime r = load_runtime();
    return r;
}

// ---------------------------------------------------------------- the session
struct Session {
    HWND hwnd = nullptr;
    ID3D11Device5* device = nullptr;
    ID3D11DeviceContext4* context = nullptr;
    ID3D11Fence* fence = nullptr;
    ID3D11Texture2D *input = nullptr, *output = nullptr;
    ID3D11ShaderResourceView* inputView = nullptr;
    ID3D11RenderTargetView* outputView = nullptr;
    void* sr = nullptr;
    void* lens = nullptr;  // owned by the context; null: the panel is always 3D
    bool lensOn = true;    // the context asks for it when it is made
    // SR::PredictingDX11Weaver: one pointer to its implementation; room for more in other versions, and a
    // canary at the end that tells if a version needs even more
    alignas(16) unsigned char weaver[4096]{};
    bool weaverMade = false;
    Shared shared;
    bool open = false;
} g;
uint64_t g_retry = 0;  // GetTickCount64 before which a failed session is not tried again
constexpr size_t kCanary = 256;  // the last bytes of Session::weaver
constexpr unsigned char kCanaryByte = 0xA5;
void set_canary() { std::memset(g.weaver + sizeof g.weaver - kCanary, kCanaryByte, kCanary); }
bool canary_intact() {
    for (size_t i = sizeof g.weaver - kCanary; i < sizeof g.weaver; ++i)
        if (g.weaver[i] != kCanaryByte) return false;
    return true;
}

bool failed(HRESULT hr, const char* what) {
    if (SUCCEEDED(hr)) return false;
    LOG("[leiasr] %s failed (0x%08lx)", what, (unsigned long)hr);
    return true;
}

template <class F> F system_function(const wchar_t* dll, const char* name) {
    const HMODULE m = LoadLibraryExW(dll, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return m ? reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(m, name))) : nullptr;
}

bool make_device(const uint8_t luid[8]) {
    const auto createFactory = system_function<decltype(&CreateDXGIFactory1)>(L"dxgi.dll", "CreateDXGIFactory1");
    const auto createDevice = system_function<decltype(&D3D11CreateDevice)>(L"d3d11.dll", "D3D11CreateDevice");
    if (!createFactory || !createDevice) return false;
    IDXGIFactory4* factory = nullptr;
    if (failed(createFactory(IID_PPV_ARGS(&factory)), "DXGI")) return false;
    LUID id;
    std::memcpy(&id, luid, sizeof id);
    IDXGIAdapter* adapter = nullptr;
    const HRESULT found = factory->EnumAdapterByLuid(id, IID_PPV_ARGS(&adapter));
    factory->Release();
    if (failed(found, "finding the renderer's GPU")) return false;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_1;
    const HRESULT made = createDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, &level, 1,
                                      D3D11_SDK_VERSION, &device, nullptr, &context);
    adapter->Release();
    if (failed(made, "Direct3D 11 device")) return false;
    const bool ok = !failed(device->QueryInterface(IID_PPV_ARGS(&g.device)), "Direct3D 11.4 device") &&
                    !failed(context->QueryInterface(IID_PPV_ARGS(&g.context)), "Direct3D 11.4 context");
    device->Release();
    context->Release();
    return ok && !failed(g.device->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(&g.fence)), "shared fence") &&
           !failed(g.fence->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &g.shared.fence), "fence handle");
}

bool make_texture(uint32_t width, uint32_t height, ID3D11Texture2D** texture, void** handle) {
    D3D11_TEXTURE2D_DESC d{};
    d.Width = width;
    d.Height = height;
    d.MipLevels = d.ArraySize = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    d.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
    if (failed(g.device->CreateTexture2D(&d, nullptr, texture), "shared texture")) return false;
    IDXGIResource1* resource = nullptr;
    if (failed((*texture)->QueryInterface(IID_PPV_ARGS(&resource)), "shared texture")) return false;
    const HRESULT hr = resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr, handle);
    resource->Release();
    return !failed(hr, "texture handle");
}

bool make_weaver(HWND hwnd, uint32_t width, uint32_t height) {
    const Runtime& r = runtime();
    // Creating the context asks for the lens (3D on displays that can switch it); deleting it gives it back.
    DWORD error = guarded([&] { g.sr = r.create(true, kNonBlockingClient); });
    if (error || !g.sr) {
        LOG("[leiasr] no connection to the service (0x%08lx)", error);
        g.sr = nullptr;
        set_status(Status::NoService);
        return false;
    }
    set_canary();
    error = guarded([&] {
        r.construct(g.weaver, g.sr, g.device, g.context, width * 2, height, hwnd);
        g.weaverMade = true;
        r.setInput(g.weaver, g.inputView);
        r.setSrgb(g.weaver, true, true);  // display-encoded in and out; ghosting is cancelled in linear light
        const char* frames = std::getenv("WWHD_LEIASR_LATENCY");  // display frames from weaving to the picture
        if (r.setLatency) r.setLatency(g.weaver, frames ? std::strtoull(frames, nullptr, 10) : 2);
        // the eye position is updated until the GPU gets to the frame, which may be well after this call
        const char* late = std::getenv("WWHD_LEIASR_LATE_LATCH");
        if (r.lateLatching) r.lateLatching(g.weaver, !late || std::strcmp(late, "0") != 0);
        // after the weaver: this starts the eye tracking the weaver has asked for
        r.initialize(g.sr);
    });
    if (error) {
        LOG("[leiasr] the weaver cannot be made (0x%08lx)", error);
        set_status(Status::Failed);
        return false;
    }
    if (!canary_intact()) {  // still inside the buffer, but this runtime's weaver needs more room than planned: not used
        LOG("[leiasr] the runtime's weaver is larger than %zu bytes: not used", sizeof g.weaver - kCanary);
        set_status(Status::Failed);
        return false;  // (release_all destroys it)
    }
    if (r.createLens && guarded([&] { g.lens = r.createLens(g.sr); })) g.lens = nullptr;
    return true;
}

void release_all() {
    g.open = false;
    const Runtime* r = g.sr || g.weaverMade ? &runtime() : nullptr;
    if (g.context) {
        g.context->ClearState();
        g.context->Flush();
    }
    if (g.lens && g.lensOn) guarded([&] { r->lensOff(g.lens); });
    if (g.weaverMade) guarded([&] { r->destruct(g.weaver); });
    if (g.sr) guarded([&] { r->destroy(g.sr); });
    release(g.inputView);
    release(g.outputView);
    release(g.input);
    release(g.output);
    release(g.fence);
    release(g.context);
    release(g.device);
    for (void* h : {g.shared.input, g.shared.output, g.shared.fence})
        if (h) CloseHandle(h);
    g = Session{};
}

}  // namespace

bool session_changes(void* hwnd, uint32_t width, uint32_t height) {
    return g.open && (g.hwnd != hwnd || g.shared.width != width || g.shared.height != height);
}

const Shared* session(void* hwnd, const uint8_t luid[8], uint32_t width, uint32_t height) {
    if (g.open && !session_changes(hwnd, width, height)) return &g.shared;
    if (!hwnd || !width || !height) return nullptr;
    if (g.open) release_all();
    else if (GetTickCount64() < g_retry) return nullptr;
    g_retry = GetTickCount64() + 10000;
    if (!runtime().loaded) {
        set_status(Status::NoRuntime);
        return nullptr;
    }
    set_status(Status::Failed);
    g.hwnd = HWND(hwnd);
    g.shared.width = width;
    g.shared.height = height;
    if (!make_device(luid) || !make_texture(width * 2, height, &g.input, &g.shared.input) ||
        !make_texture(width, height, &g.output, &g.shared.output) ||
        failed(g.device->CreateShaderResourceView(g.input, nullptr, &g.inputView), "view of the pair") ||
        failed(g.device->CreateRenderTargetView(g.output, nullptr, &g.outputView), "view of the woven picture") ||
        !make_weaver(g.hwnd, width, height)) {
        release_all();
        return nullptr;
    }
    g.open = true;
    set_status(Status::OffDisplay);
    LOG("[leiasr] weaving %ux%u from %ux%u", width, height, width * 2, height);
    return &g.shared;
}

static void bind_output() {
    const D3D11_VIEWPORT viewport{0, 0, float(g.shared.width), float(g.shared.height), 0, 1};
    const D3D11_RECT scissor{0, 0, LONG(g.shared.width), LONG(g.shared.height)};
    g.context->OMSetRenderTargets(1, &g.outputView, nullptr);
    g.context->RSSetViewports(1, &viewport);
    g.context->RSSetScissorRects(1, &scissor);
}

bool on_display() {
    if (!g.open) return false;
    bool can = false;
    bind_output();
    if (guarded([&] { can = runtime().canWeave(g.weaver, g.shared.width, g.shared.height); })) can = false;
    const Status now = can ? Status::Weaving : Status::OffDisplay;
    if (status() != now) LOG("[leiasr] %s", can ? "the window is on the 3D display" : "the window is not on the 3D display: 2D");
    set_status(now);
    return can;
}

bool weave(uint64_t waitValue, uint64_t signalValue) {
    if (!g.open) return false;
    g.context->Wait(g.fence, waitValue);
    bind_output();
    const DWORD error = guarded([&] { runtime().weave(g.weaver, g.shared.width, g.shared.height); });
    ID3D11RenderTargetView* none = nullptr;
    g.context->OMSetRenderTargets(1, &none, nullptr);
    g.context->Signal(g.fence, signalValue);
    g.context->Flush();
    if (error) LOG("[leiasr] weaving failed (0x%08lx)", error);
    return !error && SUCCEEDED(g.device->GetDeviceRemovedReason());
}

void lens(bool on) {
    if (!g.open || !g.lens || g.lensOn == on) return;
    g.lensOn = on;
    guarded([&] { (on ? runtime().lensOn : runtime().lensOff)(g.lens); });
}

void close() {
    if (g.open) {
        release_all();
        LOG("[leiasr] closed");
    }
    g_retry = 0;
    set_status(Status::Idle);
}

}  // namespace leiasr
#endif
