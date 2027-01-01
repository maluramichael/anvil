// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/win32/present_d3d9.h"

#include <windows.h>

#include <d3d9.h>

#include <cstddef>
#include <cstring>
#include <utility>

#include "d3d9_calls.h"
#include "re/com_ptr.h"
#include "re/log.h"
#include "re/viewport.h"

namespace re::win32 {
namespace {

// The DLL stays loaded until the program ends.
IDirect3D9* create_direct3d() {
    const HMODULE dll = LoadLibraryW(L"d3d9.dll");
    if (!dll) return nullptr;
    // Through void*: the compiler warns about a cast between function types.
    void* const address = reinterpret_cast<void*>(GetProcAddress(dll, "Direct3DCreate9"));
    return address ? reinterpret_cast<IDirect3D9*(WINAPI*)(UINT)>(address)(D3D_SDK_VERSION) : nullptr;
}

HRESULT device_state(IDirect3DDevice9* device) {
    return device->TestCooperativeLevel();
}

HRESULT reset_device(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters) {
    return device->Reset(parameters);
}

D3d9Calls calls = {create_direct3d, device_state, reset_device};

// The size make_backdrop() averages to; the graphics card stretches it.
constexpr int kBackdropW = 32, kBackdropH = 24;

// In pixels of the window, not transformed any more.
struct Vertex {
    float x, y, z, rhw, u, v;
};
constexpr DWORD kVertexFormat = D3DFVF_XYZRHW | D3DFVF_TEX1;

// An image on the graphics card. In the managed pool, so it outlives a Reset.
struct Layer {
    ComPtr<IDirect3DTexture9> texture;
    int w = 0, h = 0;                   // of the image
    UINT texture_w = 0, texture_h = 0;  // not smaller
};

UINT power_of_two(UINT at_least) {
    UINT size = 1;
    while (size < at_least) size *= 2;
    return size;
}

bool is_lost(HRESULT hr) {
    return hr == D3DERR_DEVICELOST || hr == D3DERR_DEVICENOTRESET;
}

}  // namespace

D3d9Calls exchange_d3d9_calls(const D3d9Calls& replacement) {
    return std::exchange(calls, replacement);
}

struct D3d9Presenter::Impl {
    HWND window = nullptr;
    D3d9PresentOptions options;
    ComPtr<IDirect3DDevice9> device;
    D3DPRESENT_PARAMETERS parameters = {};
    bool only_powers_of_two = false;  // texture sizes of old graphics cards
    bool shown = false;               // the back buffer holds what present() showed last
    Layer picture, borders, overlay;
    std::vector<std::uint32_t> backdrop;

    void open();
    void give_up(const char* what, HRESULT hr);
    bool succeeded(HRESULT hr, const char* what);
    void set_parameters(int client_w, int client_h);
    bool ready(int client_w, int client_h);
    bool upload(Layer& layer, const std::uint32_t* pixels, int w, int h);
    void set_states();
    HRESULT draw(const Layer& layer, const ViewRect& to, bool smooth);
    bool draw_scene(const ViewRect& to, bool with_borders, bool with_overlay);
};

void D3d9Presenter::Impl::open() {
    const ComPtr<IDirect3D9> direct3d(calls.create());
    if (!direct3d) return re::log_line("Picture: no Direct3D 9, DirectX 9 is missing");
    RECT client = {};
    GetClientRect(window, &client);
    set_parameters(client.right, client.bottom);
    // FPU_PRESERVE: otherwise Direct3D sets the x87 to single precision, and double in the game calculates differently.
    const HRESULT hr =
        direct3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
                               D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &parameters, device.put());
    if (FAILED(hr)) return give_up("CreateDevice", hr);
    D3DCAPS9 caps = {};
    device->GetDeviceCaps(&caps);
    only_powers_of_two =
        (caps.TextureCaps & D3DPTEXTURECAPS_POW2) && !(caps.TextureCaps & D3DPTEXTURECAPS_NONPOW2CONDITIONAL);
    D3DADAPTER_IDENTIFIER9 adapter = {};
    direct3d->GetAdapterIdentifier(D3DADAPTER_DEFAULT, 0, &adapter);
    re::log_line("Picture: Direct3D 9, %s", adapter.Description);
}

void D3d9Presenter::Impl::give_up(const char* what, HRESULT hr) {
    re::log_line("Picture: no Direct3D 9, %s failed (0x%08lX)", what, static_cast<unsigned long>(hr));
    for (Layer* const layer : {&picture, &borders, &overlay}) layer->texture.reset();
    device.reset();
}

// Everything but a lost device is final once the device was ready: without giving up the window would stay frozen.
bool D3d9Presenter::Impl::succeeded(HRESULT hr, const char* what) {
    if (SUCCEEDED(hr)) return true;
    if (!is_lost(hr)) give_up(what, hr);
    return false;
}

void D3d9Presenter::Impl::set_parameters(int client_w, int client_h) {
    parameters = {};
    parameters.Windowed = TRUE;
    parameters.hDeviceWindow = window;
    parameters.BackBufferFormat = D3DFMT_X8R8G8B8;
    parameters.BackBufferCount = 1;
    parameters.BackBufferWidth = client_w > 0 ? UINT(client_w) : 1;
    parameters.BackBufferHeight = client_h > 0 ? UINT(client_h) : 1;
    parameters.SwapEffect = D3DSWAPEFFECT_COPY;  // the only one that keeps the back buffer for read_back()
    parameters.PresentationInterval = options.vsync ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
}

// A lost device first cannot be used at all and then wants a Reset, as do a new size and another vertical sync.
bool D3d9Presenter::Impl::ready(int client_w, int client_h) {
    const HRESULT state = calls.state(device.get());
    if (state != D3DERR_DEVICENOTRESET && !succeeded(state, "TestCooperativeLevel")) return false;
    const D3DPRESENT_PARAMETERS before = parameters;
    set_parameters(client_w, client_h);
    if (state == D3D_OK && parameters.BackBufferWidth == before.BackBufferWidth &&
        parameters.BackBufferHeight == before.BackBufferHeight &&
        parameters.PresentationInterval == before.PresentationInterval)
        return true;
    shown = false;
    return succeeded(calls.reset(device.get(), &parameters), "Reset");
}

bool D3d9Presenter::Impl::upload(Layer& layer, const std::uint32_t* pixels, int w, int h) {
    if (!layer.texture || layer.w != w || layer.h != h) {
        layer.w = w, layer.h = h;
        layer.texture_w = only_powers_of_two ? power_of_two(UINT(w)) : UINT(w);
        layer.texture_h = only_powers_of_two ? power_of_two(UINT(h)) : UINT(h);
        if (!succeeded(device->CreateTexture(layer.texture_w, layer.texture_h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED,
                                             layer.texture.put(), nullptr),
                       "CreateTexture"))
            return false;
    }
    D3DLOCKED_RECT locked = {};
    if (!succeeded(layer.texture->LockRect(0, &locked, nullptr, 0), "LockRect")) return false;
    const std::size_t row = std::size_t(w) * 4, pitch = std::size_t(locked.Pitch);
    char* const bits = static_cast<char*>(locked.pBits);
    // In a larger texture the last column and row go on for one pixel: smooth drawing reads them at the edge.
    const bool wider = layer.texture_w > UINT(w);
    for (int y = 0; y < h; ++y) {
        char* const to = bits + std::size_t(y) * pitch;
        std::memcpy(to, pixels + std::size_t(y) * std::size_t(w), row);
        if (wider) std::memcpy(to + row, to + row - 4, 4);
    }
    if (layer.texture_h > UINT(h))
        std::memcpy(bits + std::size_t(h) * pitch, bits + std::size_t(h - 1) * pitch, row + (wider ? 4 : 0));
    return succeeded(layer.texture->UnlockRect(0), "UnlockRect");
}

// For every picture, because a Reset puts them back.
void D3d9Presenter::Impl::set_states() {
    device->SetFVF(kVertexFormat);
    device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
    device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    device->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    device->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
}

HRESULT D3d9Presenter::Impl::draw(const Layer& layer, const ViewRect& to, bool smooth) {
    // Direct3D 9 counts from the middle of the first pixel: half a pixel back, so that pixels and texels meet.
    const float left = float(to.x) - 0.5f, top = float(to.y) - 0.5f;
    const float right = left + float(to.w), bottom = top + float(to.h);
    // A pixel whose middle is exactly between two texels takes the right or lower one, as in re::window_to_image().
    // Left to the graphics card, the two triangles choose differently, and half a line shows the wrong texels.
    const float tie = smooth ? 0.0f : 1.0f / 512;
    const float u0 = tie / float(layer.texture_w), v0 = tie / float(layer.texture_h);
    const float u1 = u0 + float(layer.w) / float(layer.texture_w), v1 = v0 + float(layer.h) / float(layer.texture_h);
    const Vertex corners[4] = {{left, top, 0, 1, u0, v0},
                               {right, top, 0, 1, u1, v0},
                               {left, bottom, 0, 1, u0, v1},
                               {right, bottom, 0, 1, u1, v1}};
    const DWORD filter = smooth ? D3DTEXF_LINEAR : D3DTEXF_POINT;
    device->SetSamplerState(0, D3DSAMP_MINFILTER, filter);
    device->SetSamplerState(0, D3DSAMP_MAGFILTER, filter);
    device->SetTexture(0, layer.texture.get());
    return device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, corners, sizeof(Vertex));
}

bool D3d9Presenter::Impl::draw_scene(const ViewRect& to, bool with_borders, bool with_overlay) {
    set_states();
    if (!succeeded(device->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_XRGB(0, 0, 0), 1.0f, 0), "Clear") ||
        !succeeded(device->BeginScene(), "BeginScene"))
        return false;
    const ViewRect everything = {0, 0, int(parameters.BackBufferWidth), int(parameters.BackBufferHeight)};
    HRESULT hr = with_borders ? draw(borders, everything, true) : D3D_OK;
    if (SUCCEEDED(hr)) hr = draw(picture, to, options.smooth);
    if (SUCCEEDED(hr) && with_overlay) {
        device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        hr = draw(overlay, {0, 0, overlay.w, overlay.h}, false);
    }
    // In any case: a scene that stays open makes the next BeginScene fail.
    const HRESULT end = device->EndScene();
    return succeeded(hr, "DrawPrimitiveUP") && succeeded(end, "EndScene");
}

D3d9Presenter::D3d9Presenter(void* hwnd, const D3d9PresentOptions& options) : impl_(std::make_unique<Impl>()) {
    impl_->window = static_cast<HWND>(hwnd);
    impl_->options = options;
    impl_->open();
}

D3d9Presenter::~D3d9Presenter() = default;

bool D3d9Presenter::ok() const {
    return bool(impl_->device);
}

void D3d9Presenter::set_options(const D3d9PresentOptions& options) {
    impl_->options = options;
}

// NOLINTNEXTLINE(readability-function-size): see present_d3d9.h.
bool D3d9Presenter::present(const std::uint32_t* argb, int w, int h, const std::uint32_t* overlay, int overlay_w,
                            int overlay_h) {
    Impl& d = *impl_;
    RECT client = {};
    if (!d.device || !argb || w <= 0 || h <= 0 || !GetClientRect(d.window, &client)) return false;
    if (client.right <= 0 || client.bottom <= 0 || !d.ready(client.right, client.bottom)) return false;

    const ViewRect to = re::fit_view(w, h, client.right, client.bottom, d.options.integer_scale, d.options.zoom);
    const bool covered = to.x <= 0 && to.y <= 0 && to.x + to.w >= client.right && to.y + to.h >= client.bottom;
    const bool with_borders = d.options.blur_borders && !covered;
    const bool with_overlay = overlay && overlay_w > 0 && overlay_h > 0;
    if (with_borders) {
        re::make_backdrop(argb, w, h, kBackdropW, kBackdropH, d.backdrop);
        if (!d.upload(d.borders, d.backdrop.data(), kBackdropW, kBackdropH)) return false;
    }
    if (!d.upload(d.picture, argb, w, h)) return false;
    if (with_overlay && !d.upload(d.overlay, overlay, overlay_w, overlay_h)) return false;
    d.shown = d.draw_scene(to, with_borders, with_overlay) &&
              d.succeeded(d.device->Present(nullptr, nullptr, nullptr, nullptr), "Present");
    return d.shown;
}

bool D3d9Presenter::read_back(std::vector<std::uint32_t>* argb, int* w, int* h) {
    Impl& d = *impl_;
    if (!d.device || !d.shown) return false;
    const UINT width = d.parameters.BackBufferWidth, height = d.parameters.BackBufferHeight;
    ComPtr<IDirect3DSurface9> back, copy;
    D3DLOCKED_RECT locked = {};
    if (FAILED(d.device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, back.put())) ||
        FAILED(d.device->CreateOffscreenPlainSurface(width, height, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, copy.put(),
                                                     nullptr)) ||
        FAILED(d.device->GetRenderTargetData(back.get(), copy.get())) ||
        FAILED(copy->LockRect(&locked, nullptr, D3DLOCK_READONLY)))
        return false;
    argb->resize(std::size_t(width) * height);
    for (UINT y = 0; y < height; ++y)
        std::memcpy(argb->data() + std::size_t(y) * width,
                    static_cast<const char*>(locked.pBits) + std::size_t(y) * std::size_t(locked.Pitch),
                    std::size_t(width) * 4);
    copy->UnlockRect();
    for (std::uint32_t& pixel : *argb) pixel |= 0xFF000000u;
    *w = int(width), *h = int(height);
    return true;
}

}  // namespace re::win32
