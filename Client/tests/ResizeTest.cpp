// Hidden real swap chain, production render device, no game account or data.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <bgfx/bgfx.h>
#include <cstdio>
#include <map>
#include <vector>
#include "TD3DXMath.h"
#include "TRenderDevice.h"
#include "TWorldEffects.h"
#include "TThread.h"
class CTWindow;
class CD3DCamera;
#include "D3DDevice.h"

#define CHECK(expr) do { if(!(expr)) { fprintf(stderr, "Line %d failed: %s\n", __LINE__, #expr); return 1; } } while(0)

int main(int argc, char** argv)
{
    const bool gpu = argc == 2 && !strcmp(argv[1], "--gpu");
    CHECK(argc == 1 || gpu);
    _putenv_s("TCLIENT_RENDERER", gpu ? "D3D12" : "WARP12");
    _putenv_s("TCLIENT_AA_BENCH", "");
    _putenv_s("TCLIENT_AA_CHECK", "");
    ID3D12Debug* debug = nullptr;
    CHECK(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))));
    debug->EnableDebugLayer();
    debug->Release();
    HWND window = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"ResizeTest", WS_POPUP,
        0, 0, 3440, 1440, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(window);
    D3DPRESENT_PARAMETERS params = {};
    params.Windowed = TRUE;
    params.BackBufferWidth = 3440;
    params.BackBufferHeight = 1440;
    params.BackBufferFormat = D3DFMT_X8R8G8B8;
    params.AutoDepthStencilFormat = D3DFMT_D24S8;
    params.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    D3DCAPS9 caps = {};
    auto* renderer = CreateRenderDeviceBGFX(window, &params, &caps);
    CHECK(renderer && GraphicsDevice().activeDX == 12 && GraphicsDevice().activeCPU != gpu);
    CD3DDevice output;
    output.m_pDevice = renderer;
    output.m_vPRESENT = params;
    output.m_option.m_dwScreenX = params.BackBufferWidth;
    output.m_option.m_dwScreenY = params.BackBufferHeight;
    printf("D3D12 vendor=%04x device=%04x\n", bgfx::getCaps()->vendorId, bgfx::getCaps()->deviceId);
    auto* device = static_cast<ID3D12Device*>(bgfx::getInternalData()->context);
    ID3D12InfoQueue* info = nullptr;
    CHECK(SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&info))));
    CHECK(!output.ResizeOutput(0, 1080));
    CHECK(!output.ResizeOutput(bgfx::getCaps()->limits.maxTextureSize + 1, 1080));
    CHECK(output.m_option.m_dwScreenX == 3440 && output.m_vPRESENT.BackBufferHeight == 1440);

    D3DXMATRIX view, projection;
    D3DXMatrixIdentity(&view);
    unsigned errors = 0, warnings = 0, resizes = 0;
    std::map<int, unsigned> warningCounts;
    for(unsigned mode = 0; mode < 4; ++mode)
    {
        GraphicsOptions().modern = mode != 0;
        GraphicsOptions().Edit().aa = mode ? mode - 1 : 0;
        // Four normal transitions per mode, then a burst on the last mode.
        const unsigned transitions = mode == 3 ? 12 : 4;
        for(unsigned pass = 0; pass <= transitions; ++pass)
        {
            const UINT w = pass % 2 ? 1920 : 3440;
            const UINT h = pass % 2 ? 1080 : 1440;
            if(pass)
            {
                if(pass == 5)
                {
                    // Pending work on an offscreen surface when Present was skipped.
                    renderer->SetRenderTarget(0, output.m_pBACKBUF);
                    renderer->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1, 0);
                }
                CTSurface* oldDepth = nullptr;
                CHECK(SUCCEEDED(renderer->GetDepthStencilSurface(&oldDepth)));
                CHECK(output.ResizeOutput(w, h));
                CHECK(output.m_pZBUF != oldDepth);
                oldDepth->Release();
                CHECK(output.m_option.m_dwScreenX == w && output.m_option.m_dwScreenY == h);
                CHECK(output.m_pBACKBUF && output.m_pRTARGET && output.m_pZBUF);
                CHECK(SetWindowPos(window, nullptr, 0, 0, w, h, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOZORDER));
                ++resizes;
            }
            // Force allocation of the lazy depth texture at each size, including
            // before the first resize. A stale texture would mismatch this RTV.
            CTSurface *back = nullptr, *depth = nullptr, *target = nullptr;
            CTTexture* color = nullptr;
            CHECK(SUCCEEDED(renderer->GetRenderTarget(0, &back)));
            CHECK(SUCCEEDED(renderer->GetDepthStencilSurface(&depth)));
            D3DSURFACE_DESC desc = {};
            CHECK(SUCCEEDED(depth->GetDesc(&desc)) && desc.Width == w && desc.Height == h);
            CHECK(SUCCEEDED(back->GetDesc(&desc)) && desc.Width == w && desc.Height == h);
            CHECK(SUCCEEDED(renderer->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET,
                D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &color, nullptr)));
            CHECK(SUCCEEDED(color->GetSurfaceLevel(0, &target)));
            renderer->SetRenderTarget(0, target);
            renderer->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1, 0);
            renderer->SetRenderTarget(0, back);
            target->Release();
            color->Release();
            back->Release();
            depth->Release();
            D3DXMatrixPerspectiveFovLH(&projection, 1.0f, float(w)/h, 0.1f, 500.0f);
            for(int frame = 0; frame < (pass > 4 ? 1 : 3); ++frame)
            {
                renderer->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1, 0);
                if(mode)
                {
                    auto* fx = WorldEffects();
                    CHECK(fx && fx->BeginWorldFX(view, projection, {0,0,0}, {0,1,0}));
                    fx->EndDistant();
                    fx->SnapshotWater();
                    fx->FinishWorldFX();
                }
                CHECK(SUCCEEDED(renderer->Present(nullptr, nullptr, nullptr, nullptr)));
            }
            CHECK(bgfx::getStats()->width == w && bgfx::getStats()->height == h);
            CHECK(SUCCEEDED(device->GetDeviceRemovedReason()));
            for(UINT64 i = 0; i < info->GetNumStoredMessages(); ++i)
            {
                SIZE_T size = 0;
                info->GetMessage(i, nullptr, &size);
                std::vector<char> buffer(size);
                auto* msg = reinterpret_cast<D3D12_MESSAGE*>(buffer.data());
                CHECK(SUCCEEDED(info->GetMessage(i, msg, &size)));
                if(msg->Severity <= D3D12_MESSAGE_SEVERITY_ERROR)
                {
                    fprintf(stderr, "%s\n", msg->pDescription);
                    ++errors;
                }
                else if(msg->Severity == D3D12_MESSAGE_SEVERITY_WARNING)
                {
                    if(++warningCounts[msg->ID] == 1)
                        fprintf(stderr, "Warning %d: %s\n", int(msg->ID), msg->pDescription);
                    ++warnings;
                }
            }
            info->ClearStoredMessages();
        }
        printf("mode=%u resizes=%u errors=%u warnings=%u\n", mode, resizes, errors, warnings);
        fflush(stdout);
    }
    info->Release();
    output.ReleaseDevice();
    DestroyWindow(window);
    for(auto [id, count] : warningCounts)
        printf("D3D12 warning %d x%u\n", id, count);
    return errors ? 1 : 0;
}
