// Direct3D 11 renderer. Every frame is a single instanced draw call.
#include "internal.h"
#include <d3d11_1.h>
#include <dxgi1_3.h>
#include <dcomp.h>
#include "ui_vs.h"
#include "ui_ps.h"

namespace haft {

static struct {
    ID3D11Device* dev;
    ID3D11DeviceContext* ctx;
    IDXGISwapChain2* sc;
    HANDLE waitable;
    bool waited;
    ID3D11RenderTargetView* rtv;
    ID3D11VertexShader* vs;
    ID3D11PixelShader* ps;
    ID3D11InputLayout* layout;
    ID3D11Buffer *vb, *cb;
    int vb_cap;
    ID3D11BlendState* blend;
    ID3D11RasterizerState* raster;
    ID3D11Texture2D* atlas;
    ID3D11ShaderResourceView* atlas_srv;
    ID3D11Texture2D* images;
    ID3D11ShaderResourceView* images_srv;
    ID3D11SamplerState* sampler;
    int images_size;
    IDCompositionDevice* dcomp;
    IDCompositionTarget* target;
    IDCompositionVisual* visual;
    HWND hwnd;
    int w, h;
    HANDLE device_thread;
} g;

static DWORD WINAPI CreateDevice(void*) {
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED |
                 D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS;
    D3D_FEATURE_LEVEL want[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    for (D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP})
        if (SUCCEEDED(D3D11CreateDevice(nullptr, type, nullptr, flags, want, ARRAYSIZE(want), D3D11_SDK_VERSION,
                                        &g.dev, nullptr, &g.ctx)))
            break;
    return 0;
}

bool GfxFits(int w, int h) { return g.w == w && g.h == h; }
void GfxBeginDevice() { if (!g.device_thread && !g.dev) g.device_thread = CreateThread(nullptr, 0, CreateDevice, nullptr, 0, nullptr); }

static bool CreateTarget() {
    ID3D11Texture2D* back = nullptr;
    if (FAILED(g.sc->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
    HRESULT hr = g.dev->CreateRenderTargetView(back, nullptr, &g.rtv);
    back->Release();
    return SUCCEEDED(hr);
}

bool GfxInit(HWND hwnd, int w, int h) {
    if (g.device_thread) {
        WaitForSingleObject(g.device_thread, INFINITE);
        CloseHandle(g.device_thread);
        g.device_thread = nullptr;
    } else if (!g.dev) {
        CreateDevice(nullptr);
    }
    if (!g.dev) return false;
    g.hwnd = hwnd;
    g.w = Max(w, 1);
    g.h = Max(h, 1);

    // A composition swap chain gives per-pixel alpha, which lets the Mica backdrop show through.
    IDXGIDevice1* dxgi = nullptr;
    IDXGIAdapter* adapter = nullptr;
    IDXGIFactory2* factory = nullptr;
    IDXGISwapChain1* sc1 = nullptr;
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = g.w;
    sd.Height = g.h;
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.Scaling = DXGI_SCALING_STRETCH;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    bool ok = SUCCEEDED(g.dev->QueryInterface(IID_PPV_ARGS(&dxgi))) &&
              SUCCEEDED(dxgi->GetAdapter(&adapter)) &&
              SUCCEEDED(adapter->GetParent(IID_PPV_ARGS(&factory))) &&
              SUCCEEDED(factory->CreateSwapChainForComposition(g.dev, &sd, nullptr, &sc1)) &&
              SUCCEEDED(sc1->QueryInterface(IID_PPV_ARGS(&g.sc))) &&
              SUCCEEDED(DCompositionCreateDevice(dxgi, IID_PPV_ARGS(&g.dcomp))) &&
              SUCCEEDED(g.dcomp->CreateTargetForHwnd(hwnd, TRUE, &g.target)) &&
              SUCCEEDED(g.dcomp->CreateVisual(&g.visual)) &&
              SUCCEEDED(g.visual->SetContent(g.sc)) &&
              SUCCEEDED(g.target->SetRoot(g.visual)) &&
              SUCCEEDED(g.dcomp->Commit());
    Release(sc1);
    Release(factory);
    Release(adapter);
    Release(dxgi);
    if (!ok) return false;
    g.sc->SetMaximumFrameLatency(1);
    g.waitable = g.sc->GetFrameLatencyWaitableObject();
    g.waited = false;

    D3D11_INPUT_ELEMENT_DESC el[] = {
        {"RECT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"TEXUV", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"CLIPR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"PARAM", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"COLA", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 64, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"COLB", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 68, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"COLC", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 72, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    };
    static_assert(sizeof(Quad) == 76);

    D3D11_BUFFER_DESC cbd{16, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
    D3D11_BLEND_DESC bd{};
    auto& rt = bd.RenderTarget[0];
    rt.BlendEnable = TRUE;
    rt.SrcBlend = rt.SrcBlendAlpha = D3D11_BLEND_ONE;
    rt.DestBlend = rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    rt.BlendOp = rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;

    D3D11_SAMPLER_DESC smp{};
    smp.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    smp.ComparisonFunc = D3D11_COMPARISON_NEVER;
    smp.MaxLOD = D3D11_FLOAT32_MAX;

    return SUCCEEDED(g.dev->CreateVertexShader(g_vs, sizeof g_vs, nullptr, &g.vs)) &&
           SUCCEEDED(g.dev->CreatePixelShader(g_ps, sizeof g_ps, nullptr, &g.ps)) &&
           SUCCEEDED(g.dev->CreateInputLayout(el, ARRAYSIZE(el), g_vs, sizeof g_vs, &g.layout)) &&
           SUCCEEDED(g.dev->CreateBuffer(&cbd, nullptr, &g.cb)) &&
           SUCCEEDED(g.dev->CreateBlendState(&bd, &g.blend)) &&
           SUCCEEDED(g.dev->CreateSamplerState(&smp, &g.sampler)) &&
           SUCCEEDED(g.dev->CreateRasterizerState(&rd, &g.raster)) && CreateTarget();
}

static void Shutdown() {
    if (g.ctx) g.ctx->ClearState();
    Release(g.atlas_srv); Release(g.atlas);
    Release(g.images_srv); Release(g.images); Release(g.sampler);
    g.images_size = 0;
    Release(g.raster); Release(g.blend); Release(g.cb); Release(g.vb);
    Release(g.layout); Release(g.ps); Release(g.vs); Release(g.rtv);
    Release(g.visual); Release(g.target); Release(g.dcomp);
    if (g.waitable) CloseHandle(g.waitable);
    g.waitable = nullptr;
    Release(g.sc); Release(g.ctx); Release(g.dev);
    g.vb_cap = 0;
}

// Driver update, GPU reset, or adapter removal: rebuild everything from scratch.
static void Recover() {
    HWND hwnd = g.hwnd;
    int w = g.w, h = g.h;
    Shutdown();
    if (!GfxInit(hwnd, w, h)) {
        MessageBoxW(hwnd, L"The graphics device was lost and could not be restored.", L"Graphics error", MB_ICONERROR);
        ExitProcess(1);
    }
    AtlasReset();
    ImagesReset();
}

void GfxResize(int w, int h) {
    w = Max(w, 1);
    h = Max(h, 1);
    if (!g.sc || (w == g.w && h == g.h)) return;
    g.w = w;
    g.h = h;
    g.ctx->OMSetRenderTargets(0, nullptr, nullptr);
    Release(g.rtv);
    if (FAILED(g.sc->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)) ||
        !CreateTarget())
        Recover();
}

void GfxWait() {
    if (g.waited) return;
    WaitForSingleObject(g.waitable, 100);
    g.waited = true;
}

void GfxAtlasCreate(int size) {
    Release(g.atlas_srv);
    Release(g.atlas);
    D3D11_TEXTURE2D_DESC td{};
    td.Width = td.Height = size;
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8_UNORM;
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (SUCCEEDED(g.dev->CreateTexture2D(&td, nullptr, &g.atlas)))
        g.dev->CreateShaderResourceView(g.atlas, nullptr, &g.atlas_srv);
}

void GfxAtlasUpload(int x, int y, int w, int h, const u8* px) {
    if (!g.atlas) return;
    D3D11_BOX box{(UINT)x, (UINT)y, 0, UINT(x + w), UINT(y + h), 1};
    g.ctx->UpdateSubresource(g.atlas, 0, &box, px, w, 0);
}

// Grows the image texture, keeping its contents.
bool GfxImagesResize(int size) {
    D3D11_TEXTURE2D_DESC td{};
    td.Width = td.Height = size;
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D* tex = nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    if (FAILED(g.dev->CreateTexture2D(&td, nullptr, &tex))) return false;
    if (FAILED(g.dev->CreateShaderResourceView(tex, nullptr, &srv))) { tex->Release(); return false; }
    if (g.images) g.ctx->CopySubresourceRegion(tex, 0, 0, 0, 0, g.images, 0, nullptr);
    Release(g.images_srv);
    Release(g.images);
    g.images = tex;
    g.images_srv = srv;
    g.images_size = size;
    return true;
}

void GfxImageUpload(int x, int y, int w, int h, const u32* px) {
    D3D11_BOX box{(UINT)x, (UINT)y, 0, UINT(x + w), UINT(y + h), 1};
    g.ctx->UpdateSubresource(g.images, 0, &box, px, w * 4, 0);
}

bool GfxDraw(const Arr<Quad>* layers, int n) {
    int total = 0;
    for (int i = 0; i < n; i++) total += layers[i].n;

    if (total > g.vb_cap) {
        Release(g.vb);
        g.vb_cap = Max(total + total / 2, 4096);
        D3D11_BUFFER_DESC d{UINT(g.vb_cap * sizeof(Quad)), D3D11_USAGE_DYNAMIC, D3D11_BIND_VERTEX_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
        if (FAILED(g.dev->CreateBuffer(&d, nullptr, &g.vb))) { g.vb_cap = 0; Recover(); return false; }
    }
    D3D11_MAPPED_SUBRESOURCE m;
    if (total) {
        if (FAILED(g.ctx->Map(g.vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) { Recover(); return false; }
        Quad* out = (Quad*)m.pData;
        for (int i = 0; i < n; i++) {
            if (layers[i].n) memcpy(out, layers[i].data, layers[i].n * sizeof(Quad));
            out += layers[i].n;
        }
        g.ctx->Unmap(g.vb, 0);
    }
    if (FAILED(g.ctx->Map(g.cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) { Recover(); return false; }
    float inv = g.images_size ? 1.0f / g.images_size : 0;
    float cb[4] = {1.0f / g.w, 1.0f / g.h, inv, inv};
    memcpy(m.pData, cb, sizeof cb);
    g.ctx->Unmap(g.cb, 0);

    UINT stride = sizeof(Quad), offset = 0;
    D3D11_VIEWPORT vp{0, 0, (float)g.w, (float)g.h, 0, 1};
    float clear[4] = {};
    g.ctx->OMSetRenderTargets(1, &g.rtv, nullptr);
    g.ctx->ClearRenderTargetView(g.rtv, clear);
    g.ctx->OMSetBlendState(g.blend, nullptr, ~0u);
    g.ctx->RSSetState(g.raster);
    g.ctx->RSSetViewports(1, &vp);
    g.ctx->IASetInputLayout(g.layout);
    g.ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    g.ctx->IASetVertexBuffers(0, 1, &g.vb, &stride, &offset);
    g.ctx->VSSetShader(g.vs, nullptr, 0);
    g.ctx->VSSetConstantBuffers(0, 1, &g.cb);
    g.ctx->PSSetShader(g.ps, nullptr, 0);
    ID3D11ShaderResourceView* srvs[] = {g.atlas_srv, g.images_srv};
    g.ctx->PSSetConstantBuffers(0, 1, &g.cb);
    g.ctx->PSSetShaderResources(0, 2, srvs);
    g.ctx->PSSetSamplers(0, 1, &g.sampler);
    if (total) g.ctx->DrawInstanced(4, total, 0, 0);
    return true;
}

bool GfxPresent() {
    HRESULT hr = g.sc->Present(1, 0);
    g.waited = false;
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) { Recover(); return false; }
    return true;
}

} // namespace haft
