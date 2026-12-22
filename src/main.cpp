#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <mmsystem.h>
#include <d3d11.h>
#include <dxgi.h>
#include <d3dcompiler.h>

#include "audio.hpp"
#include "config.hpp"
#include "osd.hpp"
#include "settings_ui.hpp"
#include "shaders.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

namespace {

constexpr int kIntervalSteps[] = { 5, 10, 15, 20, 30, 45, 60, 90, 120, 180 };
constexpr int kIntervalStepCount = static_cast<int>(sizeof(kIntervalSteps) / sizeof(kIntervalSteps[0]));

struct alignas(16) SceneCBData {
    float uRes[2];
    float uTime;
    float uAudioTime;
    float uAudio[4];
    float uMeta[4];
};

struct AppState {
    HWND hwnd = nullptr;

    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    IDXGISwapChain* swapChain = nullptr;
    ID3D11RenderTargetView* backRtv = nullptr;

    ID3D11VertexShader* sceneVs = nullptr;
    std::vector<ID3D11PixelShader*> scenePs;
    ID3D11Buffer* sceneCb = nullptr;
    ID3D11SamplerState* sceneSamp = nullptr;
    ID3D11RasterizerState* sceneRaster = nullptr;

    ID3D11Texture2D* audioTex = nullptr;
    ID3D11ShaderResourceView* audioSrv = nullptr;
    uint8_t audioTexData[128 * 2 * 4]{};
    float slowBands[AudioSnapshot::NUM_BANDS]{};

    ID3D11ShaderResourceView* thumbSrvs[kSceneCount]{};

    OsdRenderer osd;
    AudioEngine audio;
    VizConfig cfg;
    SettingsMenu settings;

    int width = 1280;
    int height = 720;
    bool needResize = false;
    bool occluded = false;
    int recoveryAttempts = 0;
    bool running = true;
    bool fullscreen = false;
    bool wantFullscreen = false;
    bool toggleFullscreenPending = false;
    bool showHelp = false;

    WINDOWPLACEMENT savedPlacement{};
    DWORD savedStyle = WS_OVERLAPPEDWINDOW;

    float sceneTimer = 0.0f;
    float transitionFade = 1.0f;
    float silenceFade = 1.0f;

    float totalTime = 0.0f;
    float audioTime = 0.0f;

    float osdAlpha = 1.0f;
    uint64_t lastInputTick = 0;
    POINT lastMousePt{ -1, -1 };
    bool cursorHidden = false;

    float osdBtnX = 0.0f, osdBtnY = 0.0f, osdBtnW = 0.0f, osdBtnH = 0.0f;
};

void setCursorHidden(AppState* app, bool hide) {
    if (hide == app->cursorHidden) return;
    app->cursorHidden = hide;
    ShowCursor(hide ? FALSE : TRUE);
}

void triggerOsd(AppState* app) {
    app->lastInputTick = GetTickCount64();
    app->osdAlpha = 1.0f;
    setCursorHidden(app, false);
}

void updateWindowTopmost(AppState* app) {
    SetWindowPos(app->hwnd,
                 app->cfg.alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST,
                 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void applyFullscreen(AppState* app, bool enable) {
    if (enable == app->fullscreen) return;
    app->fullscreen = enable;
    if (enable) {
        app->savedPlacement.length = sizeof(WINDOWPLACEMENT);
        GetWindowPlacement(app->hwnd, &app->savedPlacement);
        app->savedStyle = static_cast<DWORD>(GetWindowLongPtrW(app->hwnd, GWL_STYLE));

        MONITORINFO mi{};
        mi.cbSize = sizeof(MONITORINFO);
        GetMonitorInfoW(MonitorFromWindow(app->hwnd, MONITOR_DEFAULTTONEAREST), &mi);

        SetWindowLongPtrW(app->hwnd, GWL_STYLE, WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_VISIBLE);
        SetWindowPos(app->hwnd,
                     app->cfg.alwaysOnTop ? HWND_TOPMOST : HWND_TOP,
                     mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    } else {
        DWORD restoreStyle = app->cfg.borderless ? (WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_VISIBLE | WS_THICKFRAME)
                                                 : (WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_VISIBLE);
        SetWindowLongPtrW(app->hwnd, GWL_STYLE, restoreStyle);
        SetWindowPlacement(app->hwnd, &app->savedPlacement);
        SetWindowPos(app->hwnd,
                     app->cfg.alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST,
                     0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
}

void applyBorderless(AppState* app, bool enable) {
    if (app->fullscreen) applyFullscreen(app, false);
    app->cfg.borderless = enable;
    DWORD style = enable ? (WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_VISIBLE | WS_THICKFRAME)
                         : (WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_VISIBLE);
    SetWindowLongPtrW(app->hwnd, GWL_STYLE, style);
    SetWindowPos(app->hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
}

void syncAudioAndSystemFromConfig(AppState* app) {
    app->audio.setSmoothMode(app->cfg.smoothMode);
    app->audio.setAutoGain(app->cfg.autoGain);
    app->audio.setSensitivity(app->cfg.sensitivity);
    SetThreadExecutionState(ES_CONTINUOUS | (app->cfg.keepAwake ? (ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED) : 0));
    updateWindowTopmost(app);
}

void selectScene(AppState* app, int idx, bool allowOsd = true) {
    if (kSceneCount <= 0) return;
    int wrapped = ((idx % kSceneCount) + kSceneCount) % kSceneCount;
    if (wrapped != app->cfg.sceneIdx) {
        app->cfg.sceneIdx = wrapped;
        app->sceneTimer = 0.0f;
        app->transitionFade = app->cfg.fadeTransitions ? 0.15f : 1.0f;
    }
    if (allowOsd) triggerOsd(app);
}

void executeSettingsAction(AppState* app, SettingsActions::Type action, int param) {
    switch (action) {
    case SettingsActions::Close:
        app->settings.open = false;
        triggerOsd(app);
        return;
    case SettingsActions::SwitchTab:
        app->settings.setTab(param);
        return;
    case SettingsActions::ScrollRows:
        app->settings.scrollBy(param);
        return;
    case SettingsActions::ToggleAutoScene:
        if (param >= 0 && param < kSceneCount) {
            bool nextVal = !app->cfg.autoScenes[param];
            if (!nextVal && app->cfg.enabledAutoCount(kSceneCount) <= 1) return;
            app->cfg.autoScenes[param] = nextVal;
        }
        break;
    case SettingsActions::PreviewScene:
        if (param >= 0 && param < kSceneCount) {
            selectScene(app, param, false);
        }
        break;
    case SettingsActions::SelectAllAuto:
        for (int i = 0; i < kSceneCount; ++i) app->cfg.autoScenes[i] = true;
        break;
    case SettingsActions::SelectOnlyCurrentAuto:
        for (int i = 0; i < kSceneCount; ++i) app->cfg.autoScenes[i] = (i == app->cfg.sceneIdx);
        break;
    case SettingsActions::ToggleAutoCycle:
        app->cfg.autoCycle = !app->cfg.autoCycle;
        app->sceneTimer = 0.0f;
        break;
    case SettingsActions::ToggleShuffle:
        app->cfg.shuffle = !app->cfg.shuffle;
        app->sceneTimer = 0.0f;
        break;
    case SettingsActions::RandomizeNow: {
        bool respectMask = (app->cfg.enabledAutoCount(kSceneCount) >= 2);
        int randIdx = app->cfg.randomScene(app->cfg.sceneIdx, kSceneCount, respectMask);
        selectScene(app, randIdx, false);
        break;
    }
    case SettingsActions::StepInterval: {
        int curIdx = 4;
        for (int i = 0; i < kIntervalStepCount; ++i) {
            if (kIntervalSteps[i] >= app->cfg.cycleSeconds) { curIdx = i; break; }
        }
        int nextIdx = std::clamp(curIdx + (param >= 0 ? 1 : -1), 0, kIntervalStepCount - 1);
        app->cfg.cycleSeconds = kIntervalSteps[nextIdx];
        app->sceneTimer = 0.0f;
        break;
    }
    case SettingsActions::ToggleTransition:
        app->cfg.fadeTransitions = !app->cfg.fadeTransitions;
        break;
    case SettingsActions::ToggleSmoothMode:
        app->cfg.smoothMode = !app->cfg.smoothMode;
        app->audio.setSmoothMode(app->cfg.smoothMode);
        break;
    case SettingsActions::ToggleAutoGain:
        app->cfg.autoGain = !app->cfg.autoGain;
        app->audio.setAutoGain(app->cfg.autoGain);
        break;
    case SettingsActions::StepSensitivity:
        app->audio.adjustSensitivity(param >= 0 ? 0.15f : -0.15f);
        app->cfg.sensitivity = app->audio.getSensitivity();
        break;
    case SettingsActions::ToggleBlackOnSilence:
        app->cfg.blackOnSilence = !app->cfg.blackOnSilence;
        if (!app->cfg.blackOnSilence) app->silenceFade = 1.0f;
        break;
    case SettingsActions::CycleDisplayMode:
        if (app->fullscreen) {
            app->wantFullscreen = false;
            app->toggleFullscreenPending = true;
            app->cfg.borderless = false;
        } else if (!app->cfg.borderless) {
            applyBorderless(app, true);
        } else {
            app->wantFullscreen = true;
            app->toggleFullscreenPending = true;
        }
        break;
    case SettingsActions::ToggleAlwaysOnTop:
        app->cfg.alwaysOnTop = !app->cfg.alwaysOnTop;
        updateWindowTopmost(app);
        break;
    case SettingsActions::ToggleEcoMode:
        app->cfg.ecoMode = !app->cfg.ecoMode;
        break;
    case SettingsActions::ToggleKeepAwake:
        app->cfg.keepAwake = !app->cfg.keepAwake;
        SetThreadExecutionState(ES_CONTINUOUS | (app->cfg.keepAwake ? (ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED) : 0));
        break;
    case SettingsActions::ToggleOsdToast:
        app->cfg.showOsdToast = !app->cfg.showOsdToast;
        break;
    case SettingsActions::ResetDefaults: {
        int curScene = app->cfg.sceneIdx;
        app->cfg = VizConfig{};
        app->cfg.sceneIdx = curScene;
        if (app->fullscreen) applyFullscreen(app, false);
        applyBorderless(app, false);
        syncAudioAndSystemFromConfig(app);
        break;
    }
    case SettingsActions::None:
        return;
    }
    saveConfig(app->cfg, kSceneCount);
}

bool createBackbufferRtv(AppState* app) {
    ID3D11Texture2D* backBuf = nullptr;
    if (FAILED(app->swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&backBuf)))) {
        return false;
    }
    HRESULT hr = app->dev->CreateRenderTargetView(backBuf, nullptr, &app->backRtv);
    backBuf->Release();
    return SUCCEEDED(hr);
}

bool resizeBackbuffer(AppState* app) {
    if (!app->swapChain || app->width <= 0 || app->height <= 0) return false;
    if (app->backRtv) {
        app->ctx->OMSetRenderTargets(0, nullptr, nullptr);
        app->backRtv->Release();
        app->backRtv = nullptr;
    }
    HRESULT hr = app->swapChain->ResizeBuffers(0, static_cast<UINT>(app->width), static_cast<UINT>(app->height),
                                               DXGI_FORMAT_UNKNOWN, 0);
    if (FAILED(hr)) return false;
    return createBackbufferRtv(app);
}

bool initD3D11(AppState* app, std::string& err) {
    DXGI_SWAP_CHAIN_DESC scd{};
    scd.BufferCount = 2;
    scd.BufferDesc.Width = static_cast<UINT>(std::max(1, app->width));
    scd.BufferDesc.Height = static_cast<UINT>(std::max(1, app->height));
    scd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.OutputWindow = app->hwnd;
    scd.SampleDesc.Count = 1;
    scd.Windowed = TRUE;
    scd.SwapEffect = static_cast<DXGI_SWAP_EFFECT>(4); // DXGI_SWAP_EFFECT_FLIP_DISCARD

    D3D_FEATURE_LEVEL flOut = D3D_FEATURE_LEVEL_10_0;
    const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        levels, 3, D3D11_SDK_VERSION,
        &scd, &app->swapChain, &app->dev, &flOut, &app->ctx
    );
    if (FAILED(hr)) {
        scd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
            levels, 3, D3D11_SDK_VERSION,
            &scd, &app->swapChain, &app->dev, &flOut, &app->ctx
        );
    }
    if (FAILED(hr)) {
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
            levels, 3, D3D11_SDK_VERSION,
            &scd, &app->swapChain, &app->dev, &flOut, &app->ctx
        );
    }
    if (FAILED(hr) || !app->swapChain || !app->dev || !app->ctx) {
        err = "Failed to initialize Direct3D 11 device and swapchain.";
        return false;
    }

    // Disable DXGI's automatic Alt+Enter mode switch and limit queued GPU frames to 1 (prevents TDR timeouts)
    IDXGIDevice1* dxgiDev1 = nullptr;
    if (SUCCEEDED(app->dev->QueryInterface(__uuidof(IDXGIDevice1), reinterpret_cast<void**>(&dxgiDev1)))) {
        dxgiDev1->SetMaximumFrameLatency(1);
        dxgiDev1->Release();
    }
    IDXGIDevice* dxgiDev = nullptr;
    if (SUCCEEDED(app->dev->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(&dxgiDev)))) {
        IDXGIAdapter* adapter = nullptr;
        if (SUCCEEDED(dxgiDev->GetAdapter(&adapter))) {
            IDXGIFactory* factory = nullptr;
            if (SUCCEEDED(adapter->GetParent(__uuidof(IDXGIFactory), reinterpret_cast<void**>(&factory)))) {
                factory->MakeWindowAssociation(app->hwnd, DXGI_MWA_NO_ALT_ENTER);
                factory->Release();
            }
            adapter->Release();
        }
        dxgiDev->Release();
    }

    if (!createBackbufferRtv(app)) {
        err = "Failed to create backbuffer render target.";
        return false;
    }

    // Compile shared fullscreen triangle vertex shader
    ID3DBlob* vsBlob = nullptr;
    ID3DBlob* errBlob = nullptr;
    hr = D3DCompile(kSceneVertexShaderHLSL, std::strlen(kSceneVertexShaderHLSL),
                    nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, &vsBlob, &errBlob);
    if (FAILED(hr) || !vsBlob) {
        err = errBlob ? std::string(static_cast<const char*>(errBlob->GetBufferPointer()), errBlob->GetBufferSize())
                      : "Scene vertex shader compile failed.";
        if (errBlob) errBlob->Release();
        return false;
    }
    hr = app->dev->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &app->sceneVs);
    vsBlob->Release();
    if (FAILED(hr)) {
        err = "Failed to create scene vertex shader.";
        return false;
    }

    // Compile all 10 pixel shaders
    for (int i = 0; i < kSceneCount; ++i) {
        std::string fullPs = std::string(kHlslPreamble) + "\n" + kScenes[i].fragSrc;
        ID3DBlob* psBlob = nullptr;
        ID3DBlob* psErr = nullptr;
        hr = D3DCompile(fullPs.c_str(), fullPs.size(), nullptr, nullptr, nullptr,
                        "main", "ps_4_0", 0, 0, &psBlob, &psErr);
        if (FAILED(hr) || !psBlob) {
            std::string msg = psErr ? std::string(static_cast<const char*>(psErr->GetBufferPointer()), psErr->GetBufferSize())
                                    : "Unknown error";
            if (psErr) psErr->Release();
            err = std::string("HLSL compile error (") + kScenes[i].name + "):\n" + msg;
            return false;
        }
        ID3D11PixelShader* ps = nullptr;
        hr = app->dev->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps);
        psBlob->Release();
        if (FAILED(hr) || !ps) {
            err = std::string("Failed to create pixel shader (") + kScenes[i].name + ").";
            return false;
        }
        app->scenePs.push_back(ps);
    }

    D3D11_BUFFER_DESC cbd{};
    cbd.ByteWidth = sizeof(SceneCBData);
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(app->dev->CreateBuffer(&cbd, nullptr, &app->sceneCb))) {
        err = "Failed to create scene constant buffer.";
        return false;
    }

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    if (FAILED(app->dev->CreateSamplerState(&sd, &app->sceneSamp))) {
        err = "Failed to create scene sampler.";
        return false;
    }

    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    if (FAILED(app->dev->CreateRasterizerState(&rd, &app->sceneRaster))) {
        err = "Failed to create scene rasterizer state.";
        return false;
    }

    D3D11_TEXTURE2D_DESC td{};
    td.Width = 128;
    td.Height = 2;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DYNAMIC;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(app->dev->CreateTexture2D(&td, nullptr, &app->audioTex)) ||
        FAILED(app->dev->CreateShaderResourceView(app->audioTex, nullptr, &app->audioSrv))) {
        err = "Failed to create audio texture.";
        return false;
    }

    return true;
}

void updateAudioTexture(AppState* app, const AudioSnapshot& snap, float dt) {
    float slowDecay = 1.0f - std::exp(-dt * 2.2f);
    for (int b = 0; b < AudioSnapshot::NUM_BANDS; ++b) {
        if (snap.bands[b] > app->slowBands[b]) {
            app->slowBands[b] = snap.bands[b];
        } else {
            app->slowBands[b] += (snap.bands[b] - app->slowBands[b]) * slowDecay;
        }
    }

    for (int x = 0; x < 128; ++x) {
        float bf = (static_cast<float>(x) / 127.0f) * static_cast<float>(AudioSnapshot::NUM_BANDS - 1);
        int b0 = static_cast<int>(bf);
        int b1 = std::min(b0 + 1, AudioSnapshot::NUM_BANDS - 1);
        float f = bf - static_cast<float>(b0);

        float vInst = snap.bands[b0] * (1.0f - f) + snap.bands[b1] * f;
        float vSlow = app->slowBands[b0] * (1.0f - f) + app->slowBands[b1] * f;

        uint8_t r = static_cast<uint8_t>(std::clamp(vInst / 1.25f, 0.0f, 1.0f) * 255.0f);
        uint8_t g = static_cast<uint8_t>(std::clamp(vSlow / 1.25f, 0.0f, 1.0f) * 255.0f);

        int idx = x * 4;
        app->audioTexData[idx + 0] = r;
        app->audioTexData[idx + 1] = g;
        app->audioTexData[idx + 2] = 0;
        app->audioTexData[idx + 3] = 255;
    }

    for (int x = 0; x < 128; ++x) {
        uint8_t w = static_cast<uint8_t>(std::clamp(snap.wave[x] * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f);
        int idx = (128 + x) * 4;
        app->audioTexData[idx + 0] = w;
        app->audioTexData[idx + 1] = w;
        app->audioTexData[idx + 2] = w;
        app->audioTexData[idx + 3] = 255;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(app->ctx->Map(app->audioTex, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        auto* dst = static_cast<uint8_t*>(mapped.pData);
        std::memcpy(dst, app->audioTexData, 128 * 4);
        std::memcpy(dst + mapped.RowPitch, app->audioTexData + 128 * 4, 128 * 4);
        app->ctx->Unmap(app->audioTex, 0);
    }
}

void drawSceneToRtv(AppState* app, int sceneIdx, ID3D11RenderTargetView* rtv, int w, int h,
                    float totalTime, float audioTime, const AudioSnapshot& snap) {
    D3D11_VIEWPORT vp{ 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), 0.0f, 1.0f };
    app->ctx->RSSetViewports(1, &vp);
    app->ctx->OMSetRenderTargets(1, &rtv, nullptr);
    const float clearCol[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    app->ctx->ClearRenderTargetView(rtv, clearCol);

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(app->ctx->Map(app->sceneCb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        auto* cb = static_cast<SceneCBData*>(mapped.pData);
        cb->uRes[0] = static_cast<float>(w);
        cb->uRes[1] = static_cast<float>(h);
        cb->uTime = totalTime;
        cb->uAudioTime = audioTime;
        cb->uAudio[0] = snap.bass;
        cb->uAudio[1] = snap.mid;
        cb->uAudio[2] = snap.treble;
        cb->uAudio[3] = snap.beat;
        cb->uMeta[0] = snap.energy;
        cb->uMeta[1] = snap.centroid;
        cb->uMeta[2] = snap.signalLevel;
        cb->uMeta[3] = 0.0f;
        app->ctx->Unmap(app->sceneCb, 0);
    }

    app->ctx->IASetInputLayout(nullptr);
    app->ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    app->ctx->VSSetShader(app->sceneVs, nullptr, 0);
    app->ctx->PSSetShader(app->scenePs[sceneIdx], nullptr, 0);
    app->ctx->PSSetConstantBuffers(0, 1, &app->sceneCb);
    app->ctx->PSSetShaderResources(0, 1, &app->audioSrv);
    app->ctx->PSSetSamplers(0, 1, &app->sceneSamp);
    app->ctx->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    app->ctx->RSSetState(app->sceneRaster);
    app->ctx->Draw(3, 0);
}

void generateThumbnails(AppState* app) {
    AudioSnapshot demoSnap{};
    demoSnap.bass = 0.72f;
    demoSnap.mid = 0.60f;
    demoSnap.treble = 0.65f;
    demoSnap.energy = 0.68f;
    demoSnap.beat = 0.45f;
    demoSnap.centroid = 0.48f;
    demoSnap.signalLevel = 1.0f;
    for (int b = 0; b < AudioSnapshot::NUM_BANDS; ++b) {
        float u = static_cast<float>(b) / static_cast<float>(AudioSnapshot::NUM_BANDS - 1);
        float peaks = 0.45f + 0.35f * std::sin(u * 11.0f + 0.7f) + 0.22f * std::cos(u * 23.0f);
        demoSnap.bands[b] = std::clamp(peaks * (1.05f - 0.30f * u), 0.12f, 1.05f);
        app->slowBands[b] = std::min(1.15f, demoSnap.bands[b] + 0.10f);
    }
    for (int x = 0; x < AudioSnapshot::WAVE_SIZE; ++x) {
        float u = static_cast<float>(x) / static_cast<float>(AudioSnapshot::WAVE_SIZE - 1);
        demoSnap.wave[x] = 0.55f * std::sin(u * 18.8f) + 0.25f * std::cos(u * 43.0f);
    }
    updateAudioTexture(app, demoSnap, 0.016f);

    constexpr int tw = 192;
    constexpr int th = 108;
    D3D11_TEXTURE2D_DESC td{};
    td.Width = tw;
    td.Height = th;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    for (int i = 0; i < kSceneCount; ++i) {
        ID3D11Texture2D* tex = nullptr;
        ID3D11RenderTargetView* rtv = nullptr;
        if (SUCCEEDED(app->dev->CreateTexture2D(&td, nullptr, &tex)) && tex) {
            if (SUCCEEDED(app->dev->CreateRenderTargetView(tex, nullptr, &rtv)) && rtv) {
                drawSceneToRtv(app, i, rtv, tw, th, 4.2f + i * 0.7f, 3.6f + i * 0.5f, demoSnap);
                app->dev->CreateShaderResourceView(tex, nullptr, &app->thumbSrvs[i]);
                rtv->Release();
            }
            tex->Release();
        }
        if ((i % 8) == 7) app->ctx->Flush();
    }
    std::memset(app->slowBands, 0, sizeof(app->slowBands));
}

void cleanupD3D11(AppState* app);

void recoverD3D11Device(AppState* app) {
    if (app->recoveryAttempts >= 3) {
        app->running = false;
        PostQuitMessage(1);
        return;
    }
    ++app->recoveryAttempts;
    cleanupD3D11(app);
    Sleep(300);
    std::string recoverErr;
    if (initD3D11(app, recoverErr) && app->osd.init(app->dev, app->ctx)) {
        generateThumbnails(app);
        app->occluded = false;
    } else {
        app->running = false;
        PostQuitMessage(1);
    }
}

void renderFrame(AppState* app, float dt) {
    if (app->occluded) {
        HRESULT testHr = app->swapChain ? app->swapChain->Present(0, DXGI_PRESENT_TEST) : E_FAIL;
        if (testHr == DXGI_STATUS_OCCLUDED) {
            Sleep(100);
            return;
        }
        if (testHr == DXGI_ERROR_DEVICE_REMOVED || testHr == DXGI_ERROR_DEVICE_RESET) {
            recoverD3D11Device(app);
            return;
        }
        app->occluded = false;
    }
    if (app->needResize) {
        app->needResize = false;
        if (!resizeBackbuffer(app)) {
            HRESULT rem = app->dev ? app->dev->GetDeviceRemovedReason() : S_OK;
            if (FAILED(rem)) recoverD3D11Device(app);
            return;
        }
    }
    if (!app->backRtv) return;

    AudioSnapshot snap;
    app->audio.updateAndGetSnapshot(dt, snap);

    app->totalTime += dt;
    float audioSpeed = 0.28f + 1.45f * snap.energy + 0.95f * snap.beat;
    app->audioTime += dt * audioSpeed;

    if (app->cfg.autoCycle && !app->settings.open) {
        app->sceneTimer += dt;
        if (app->sceneTimer >= static_cast<float>(app->cfg.cycleSeconds)) {
            int nextIdx = app->cfg.nextAutoScene(app->cfg.sceneIdx, kSceneCount);
            if (nextIdx != app->cfg.sceneIdx) {
                selectScene(app, nextIdx, app->cfg.showOsdToast);
            } else {
                app->sceneTimer = 0.0f;
            }
        }
    }

    if (app->transitionFade < 1.0f) {
        app->transitionFade = std::min(1.0f, app->transitionFade + dt * 2.2f);
    }

    if (app->cfg.blackOnSilence && !app->settings.open) {
        float target = (snap.signalLevel > 0.02f) ? 1.0f : 0.0f;
        float rate = (target > app->silenceFade) ? 5.0f : 0.9f;
        app->silenceFade += (target - app->silenceFade) * (1.0f - std::exp(-dt * rate));
    } else {
        app->silenceFade = 1.0f;
    }

    uint64_t now = GetTickCount64();
    uint64_t idleMs = now - app->lastInputTick;
    if (!app->showHelp && !app->settings.open && idleMs > 2500) {
        app->osdAlpha = std::max(0.0f, app->osdAlpha - dt * 2.5f);
        if (app->osdAlpha <= 0.01f && app->hwnd == GetForegroundWindow()) {
            POINT pt;
            if (GetCursorPos(&pt) && WindowFromPoint(pt) == app->hwnd) {
                setCursorHidden(app, true);
            }
        }
    } else {
        app->osdAlpha = std::min(1.0f, app->osdAlpha + dt * 6.0f);
        setCursorHidden(app, false);
    }

    updateAudioTexture(app, snap, dt);
    drawSceneToRtv(app, app->cfg.sceneIdx, app->backRtv, app->width, app->height,
                   app->totalTime, app->audioTime, snap);

    bool needOverlay = (app->transitionFade < 1.0f) || (app->silenceFade < 0.995f)
                    || (app->osdAlpha > 0.01f) || app->showHelp || app->settings.open;
    if (needOverlay) {
        app->osd.beginOverlay(app->width, app->height);

        float visMult = app->transitionFade * app->silenceFade;
        if (visMult < 0.995f) {
            app->osd.drawBox(0.0f, 0.0f, static_cast<float>(app->width), static_cast<float>(app->height),
                             0.0f, 0.0f, 0.0f, 1.0f - visMult);
        }

        if (app->osdAlpha > 0.01f && !app->settings.open) {
            char line[256];
            std::snprintf(
                line, sizeof(line),
                "%s [%d/%d]  |  Auto:%s (%ds%s)  %s  Sens:%.2fx%s%s",
                kScenes[app->cfg.sceneIdx].name,
                app->cfg.sceneIdx + 1, kSceneCount,
                app->cfg.autoCycle ? "ON" : "OFF",
                app->cfg.cycleSeconds,
                app->cfg.shuffle ? ", Shuf" : "",
                app->cfg.smoothMode ? "Chill" : "Punch",
                app->cfg.sensitivity,
                app->cfg.ecoMode ? "  ECO" : "",
                (snap.signalLevel < 0.05f) ? "  (Idle)" : ""
            );
            float scale = 0.85f;
            float tw = app->osd.measureWidth(line, scale);
            float th = app->osd.lineHeight(scale);
            float padX = 14.0f;
            float padY = 8.0f;
            float bx = 18.0f;
            float by = static_cast<float>(app->height) - th - padY * 2.0f - 18.0f;
            app->osd.drawBox(bx, by, tw + padX * 2.0f, th + padY * 2.0f, 0.04f, 0.05f, 0.09f, 0.72f * app->osdAlpha);
            app->osd.drawText(bx + padX, by + padY, line, 0.90f, 0.95f, 1.0f, 0.95f * app->osdAlpha, scale);

            const char* btnLabel = "Settings [M]  |  [H] Help";
            float btw = app->osd.measureWidth(btnLabel, scale);
            app->osdBtnW = btw + padX * 2.0f;
            app->osdBtnH = th + padY * 2.0f;
            app->osdBtnX = static_cast<float>(app->width) - app->osdBtnW - 18.0f;
            app->osdBtnY = by;
            if (app->osdBtnX > bx + tw + padX * 2.0f + 12.0f) {
                app->osd.drawBorderBox(app->osdBtnX, app->osdBtnY, app->osdBtnW, app->osdBtnH,
                                       0.06f, 0.08f, 0.14f, 0.78f * app->osdAlpha,
                                       0.28f, 0.42f, 0.65f, 0.75f * app->osdAlpha);
                app->osd.drawText(app->osdBtnX + padX, app->osdBtnY + padY, btnLabel,
                                  0.78f, 0.90f, 1.0f, 0.95f * app->osdAlpha, scale);
            } else {
                app->osdBtnW = 0.0f;
            }
        } else {
            app->osdBtnW = 0.0f;
        }

        if (app->showHelp && !app->settings.open) {
            const char* helpText =
                "LiteViz - Lightweight System Audio Visualizer\n"
                "----------------------------------------------\n"
                "M / Tab / Right-Click : Open Settings Menu\n"
                "Space / Right / Left  : Next / Previous scene\n"
                "1 - 9, 0, -, =        : Jump directly to scene (1-12)\n"
                "F / F11 / Dbl-Click   : Toggle Fullscreen\n"
                "B                     : Toggle Borderless window\n"
                "T                     : Toggle Always-on-Top\n"
                "A                     : Toggle Auto-cycle\n"
                "R                     : Toggle Random / Shuffle mode\n"
                "S                     : Toggle Punchy / Chill mode\n"
                "G                     : Toggle Auto-Gain (AGC)\n"
                "Up / Down             : Adjust sensitivity\n"
                "E                     : Toggle Eco mode (30 FPS)\n"
                "K                     : Toggle Keep-Screen-Awake\n"
                "H                     : Toggle this help\n"
                "Esc / Q               : Exit Fullscreen / Quit";
            float scale = 0.88f;
            float tw = app->osd.measureWidth(helpText, scale);
            float lineCount = 17.0f;
            float th = lineCount * (app->osd.lineHeight(scale) + 4.0f * scale);
            float pad = 22.0f;
            float bx = (static_cast<float>(app->width) - (tw + pad * 2.0f)) * 0.5f;
            float by = (static_cast<float>(app->height) - (th + pad * 2.0f)) * 0.5f;
            app->osd.drawBorderBox(bx, by, tw + pad * 2.0f, th + pad * 2.0f,
                                   0.03f, 0.04f, 0.08f, 0.90f,
                                   0.25f, 0.35f, 0.55f, 0.80f);
            app->osd.drawText(bx + pad, by + pad, helpText, 0.92f, 0.96f, 1.0f, 0.98f, scale);
        }

        if (app->settings.open) {
            app->settings.render(app->osd, app->width, app->height, app->cfg, app->fullscreen, app->thumbSrvs);
        }

        app->osd.endOverlay();
    }

    HRESULT hr = app->swapChain->Present(1, 0);
    if (hr == DXGI_STATUS_OCCLUDED) {
        app->occluded = true;
    } else if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        recoverD3D11Device(app);
    } else if (SUCCEEDED(hr)) {
        app->recoveryAttempts = 0;
    }
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* app = reinterpret_cast<AppState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
    case WM_NCCREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE: {
        if (app && wp != SIZE_MINIMIZED) {
            int nw = std::max<int>(1, LOWORD(lp));
            int nh = std::max<int>(1, HIWORD(lp));
            if (nw != app->width || nh != app->height) {
                app->width = nw;
                app->height = nh;
                app->needResize = true;
            }
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (app) {
            float mx = static_cast<float>(GET_X_LPARAM(lp));
            float my = static_cast<float>(GET_Y_LPARAM(lp));
            POINT pt{ static_cast<LONG>(mx), static_cast<LONG>(my) };
            if (std::abs(pt.x - app->lastMousePt.x) > 2 || std::abs(pt.y - app->lastMousePt.y) > 2) {
                app->lastMousePt = pt;
                triggerOsd(app);
                if (app->settings.open) {
                    app->settings.updateHover(mx, my);
                }
            }
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        if (app) {
            float mx = static_cast<float>(GET_X_LPARAM(lp));
            float my = static_cast<float>(GET_Y_LPARAM(lp));
            triggerOsd(app);
            if (app->settings.open) {
                SettingsActions::Type act = SettingsActions::None;
                int param = 0;
                if (app->settings.hitTest(mx, my, act, param)) {
                    executeSettingsAction(app, act, param);
                }
                return 0;
            }
            if (app->osdAlpha > 0.05f && app->osdBtnW > 0.0f &&
                mx >= app->osdBtnX && mx <= app->osdBtnX + app->osdBtnW &&
                my >= app->osdBtnY && my <= app->osdBtnY + app->osdBtnH) {
                app->settings.onOpen(app->cfg.sceneIdx);
                app->showHelp = false;
                return 0;
            }
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        if (app && app->settings.open) {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            if (delta != 0) {
                int step = (delta > 0) ? -1 : 1;
                app->settings.scrollBy(step);
                triggerOsd(app);
            }
            return 0;
        }
        break;
    }
    case WM_RBUTTONUP: {
        if (app) {
            if (app->settings.open) {
                app->settings.open = false;
            } else {
                app->settings.onOpen(app->cfg.sceneIdx);
                app->showHelp = false;
            }
            triggerOsd(app);
        }
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        if (app && !app->settings.open) {
            float mx = static_cast<float>(GET_X_LPARAM(lp));
            float my = static_cast<float>(GET_Y_LPARAM(lp));
            if (app->osdBtnW > 0.0f &&
                mx >= app->osdBtnX && mx <= app->osdBtnX + app->osdBtnW &&
                my >= app->osdBtnY && my <= app->osdBtnY + app->osdBtnH) {
                return 0;
            }
            app->wantFullscreen = !app->fullscreen;
            app->toggleFullscreenPending = true;
            triggerOsd(app);
        }
        return 0;
    }
    case WM_SETCURSOR: {
        if (app && LOWORD(lp) == HTCLIENT && app->cursorHidden) {
            SetCursor(nullptr);
            return TRUE;
        }
        break;
    }
    case WM_KEYDOWN: {
        if (!app) break;
        triggerOsd(app);

        if (wp == 'M' || wp == VK_TAB) {
            if (app->settings.open) {
                app->settings.open = false;
            } else {
                app->settings.onOpen(app->cfg.sceneIdx);
                app->showHelp = false;
            }
            return 0;
        }

        if (app->settings.open) {
            SettingsActions::Type act = SettingsActions::None;
            int param = 0;
            switch (wp) {
            case VK_ESCAPE:
                app->settings.open = false;
                return 0;
            case VK_PRIOR:
                app->settings.scrollBy(-3);
                return 0;
            case VK_NEXT:
                app->settings.scrollBy(3);
                return 0;
            case VK_UP:
                app->settings.moveSelectionVertical(-1);
                return 0;
            case VK_DOWN:
                app->settings.moveSelectionVertical(1);
                return 0;
            case VK_LEFT:
                if (app->settings.handleHorizontal(-1, act, param)) {
                    executeSettingsAction(app, act, param);
                }
                return 0;
            case VK_RIGHT:
                if (app->settings.handleHorizontal(1, act, param)) {
                    executeSettingsAction(app, act, param);
                }
                return 0;
            case VK_RETURN:
                app->settings.getSelectedAction(1, false, act, param);
                executeSettingsAction(app, act, param);
                return 0;
            case VK_SPACE:
                app->settings.getSelectedAction(1, true, act, param);
                executeSettingsAction(app, act, param);
                return 0;
            case 'P':
                app->settings.getSelectedAction(0, false, act, param);
                executeSettingsAction(app, act, param);
                return 0;
            default:
                break;
            }
            return 0;
        }

        switch (wp) {
        case VK_ESCAPE:
            if (app->showHelp) {
                app->showHelp = false;
            } else if (app->fullscreen) {
                app->wantFullscreen = false;
                app->toggleFullscreenPending = true;
            } else {
                app->running = false;
                PostQuitMessage(0);
            }
            return 0;
        case 'Q':
            app->running = false;
            PostQuitMessage(0);
            return 0;
        case VK_SPACE:
        case VK_RIGHT:
            if (app->cfg.shuffle) {
                bool respectMask = (app->cfg.enabledAutoCount(kSceneCount) >= 2);
                selectScene(app, app->cfg.randomScene(app->cfg.sceneIdx, kSceneCount, respectMask));
            } else {
                selectScene(app, app->cfg.sceneIdx + 1);
            }
            saveConfig(app->cfg, kSceneCount);
            return 0;
        case VK_LEFT:
            selectScene(app, app->cfg.sceneIdx - 1);
            saveConfig(app->cfg, kSceneCount);
            return 0;
        case 'F':
        case VK_F11:
            app->wantFullscreen = !app->fullscreen;
            app->toggleFullscreenPending = true;
            return 0;
        case 'B':
            applyBorderless(app, !app->cfg.borderless);
            saveConfig(app->cfg, kSceneCount);
            return 0;
        case 'T':
            app->cfg.alwaysOnTop = !app->cfg.alwaysOnTop;
            updateWindowTopmost(app);
            saveConfig(app->cfg, kSceneCount);
            return 0;
        case 'A':
            app->cfg.autoCycle = !app->cfg.autoCycle;
            app->sceneTimer = 0.0f;
            triggerOsd(app);
            saveConfig(app->cfg, kSceneCount);
            return 0;
        case 'R':
            app->cfg.shuffle = !app->cfg.shuffle;
            app->sceneTimer = 0.0f;
            triggerOsd(app);
            saveConfig(app->cfg, kSceneCount);
            return 0;
        case 'S':
            app->cfg.smoothMode = !app->cfg.smoothMode;
            app->audio.setSmoothMode(app->cfg.smoothMode);
            saveConfig(app->cfg, kSceneCount);
            return 0;
        case 'G':
            app->cfg.autoGain = !app->cfg.autoGain;
            app->audio.setAutoGain(app->cfg.autoGain);
            saveConfig(app->cfg, kSceneCount);
            return 0;
        case 'E':
            app->cfg.ecoMode = !app->cfg.ecoMode;
            saveConfig(app->cfg, kSceneCount);
            return 0;
        case 'K':
            app->cfg.keepAwake = !app->cfg.keepAwake;
            SetThreadExecutionState(ES_CONTINUOUS | (app->cfg.keepAwake ? (ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED) : 0));
            saveConfig(app->cfg, kSceneCount);
            return 0;
        case 'H':
        case VK_F1:
            app->showHelp = !app->showHelp;
            return 0;
        case VK_UP:
            app->audio.adjustSensitivity(0.15f);
            app->cfg.sensitivity = app->audio.getSensitivity();
            saveConfig(app->cfg, kSceneCount);
            return 0;
        case VK_DOWN:
            app->audio.adjustSensitivity(-0.15f);
            app->cfg.sensitivity = app->audio.getSensitivity();
            saveConfig(app->cfg, kSceneCount);
            return 0;
        default:
            if (wp >= '1' && wp <= '9') {
                int idx = static_cast<int>(wp - '1');
                if (idx < kSceneCount) {
                    selectScene(app, idx);
                    saveConfig(app->cfg, kSceneCount);
                }
                return 0;
            } else if (wp == '0' && kSceneCount >= 10) {
                selectScene(app, 9);
                saveConfig(app->cfg, kSceneCount);
                return 0;
            } else if (wp == VK_OEM_MINUS && kSceneCount >= 11) {
                selectScene(app, 10);
                saveConfig(app->cfg, kSceneCount);
                return 0;
            } else if (wp == VK_OEM_PLUS && kSceneCount >= 12) {
                selectScene(app, 11);
                saveConfig(app->cfg, kSceneCount);
                return 0;
            }
            break;
        }
        break;
    }
    case WM_DISPLAYCHANGE:
        if (app) app->needResize = true;
        return 0;
    case WM_CLOSE:
    case WM_DESTROY:
        if (app) app->running = false;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void parseArgs(int argc, wchar_t** argv, AppState& app, bool& startFullscreen) {
    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"-f") == 0 || wcscmp(argv[i], L"--fullscreen") == 0) {
            startFullscreen = true;
        } else if (wcscmp(argv[i], L"-b") == 0 || wcscmp(argv[i], L"--borderless") == 0) {
            app.cfg.borderless = true;
        } else if (wcscmp(argv[i], L"-t") == 0 || wcscmp(argv[i], L"--top") == 0) {
            app.cfg.alwaysOnTop = true;
        } else if (wcscmp(argv[i], L"-e") == 0 || wcscmp(argv[i], L"--eco") == 0) {
            app.cfg.ecoMode = true;
        } else if (wcscmp(argv[i], L"--no-auto") == 0) {
            app.cfg.autoCycle = false;
        } else if (wcscmp(argv[i], L"--shuffle") == 0) {
            app.cfg.shuffle = true;
        } else if (wcscmp(argv[i], L"--no-shuffle") == 0) {
            app.cfg.shuffle = false;
        } else if ((wcscmp(argv[i], L"-s") == 0 || wcscmp(argv[i], L"--scene") == 0) && i + 1 < argc) {
            int n = _wtoi(argv[++i]);
            if (n >= 1 && n <= kSceneCount) app.cfg.sceneIdx = n - 1;
        }
    }
}

void cleanupD3D11(AppState* app) {
    if (app->ctx) {
        app->ctx->ClearState();
        app->ctx->Flush();
    }
    app->osd.destroy();
    for (int i = 0; i < kSceneCount; ++i) {
        if (app->thumbSrvs[i]) { app->thumbSrvs[i]->Release(); app->thumbSrvs[i] = nullptr; }
    }
    if (app->audioSrv) { app->audioSrv->Release(); app->audioSrv = nullptr; }
    if (app->audioTex) { app->audioTex->Release(); app->audioTex = nullptr; }
    if (app->sceneRaster) { app->sceneRaster->Release(); app->sceneRaster = nullptr; }
    if (app->sceneSamp) { app->sceneSamp->Release(); app->sceneSamp = nullptr; }
    if (app->sceneCb) { app->sceneCb->Release(); app->sceneCb = nullptr; }
    for (auto* ps : app->scenePs) {
        if (ps) ps->Release();
    }
    app->scenePs.clear();
    if (app->sceneVs) { app->sceneVs->Release(); app->sceneVs = nullptr; }
    if (app->backRtv) { app->backRtv->Release(); app->backRtv = nullptr; }
    if (app->swapChain) { app->swapChain->Release(); app->swapChain = nullptr; }
    if (app->ctx) { app->ctx->Release(); app->ctx = nullptr; }
    if (app->dev) { app->dev->Release(); app->dev = nullptr; }
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    SetProcessDPIAware();
    timeBeginPeriod(1);

    AppState app;
    loadConfig(app.cfg, kSceneCount);
    bool startFullscreen = false;

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        parseArgs(argc, argv, app, startFullscreen);
        LocalFree(argv);
    }

    HICON appIcon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInst;
    wc.hIcon = appIcon;
    wc.hIconSm = appIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"LiteVizWndClass";
    if (!RegisterClassExW(&wc)) {
        timeEndPeriod(1);
        return 1;
    }

    RECT rc{ 0, 0, app.width, app.height };
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);

    app.hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"LiteViz",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left, rc.bottom - rc.top,
        nullptr, nullptr, hInst, &app
    );
    if (!app.hwnd) {
        timeEndPeriod(1);
        return 1;
    }

    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(app.hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkMode, sizeof(darkMode));

    std::string d3dErr;
    if (!initD3D11(&app, d3dErr)) {
        MessageBoxA(nullptr, d3dErr.c_str(), "LiteViz D3D11 Error", MB_ICONERROR);
        cleanupD3D11(&app);
        timeEndPeriod(1);
        return 1;
    }

    if (!app.osd.init(app.dev, app.ctx)) {
        MessageBoxA(nullptr, "Failed to initialize OSD renderer.", "LiteViz", MB_ICONERROR);
        cleanupD3D11(&app);
        timeEndPeriod(1);
        return 1;
    }

    generateThumbnails(&app);

    ShowWindow(app.hwnd, SW_SHOW);
    UpdateWindow(app.hwnd);

    app.audio.start();

    syncAudioAndSystemFromConfig(&app);
    if (app.cfg.borderless) applyBorderless(&app, true);
    if (startFullscreen) applyFullscreen(&app, true);
    triggerOsd(&app);

    LARGE_INTEGER freq{}, prevTick{}, curTick{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&prevTick);

    MSG msg{};
    while (app.running) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                app.running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!app.running) break;

        if (app.toggleFullscreenPending) {
            app.toggleFullscreenPending = false;
            applyFullscreen(&app, app.wantFullscreen);
        }

        if (IsIconic(app.hwnd)) {
            Sleep(50);
            QueryPerformanceCounter(&prevTick);
            continue;
        }

        QueryPerformanceCounter(&curTick);
        double elapsed = static_cast<double>(curTick.QuadPart - prevTick.QuadPart) / static_cast<double>(freq.QuadPart);
        prevTick = curTick;
        float dt = std::clamp(static_cast<float>(elapsed), 0.001f, 0.1f);

        renderFrame(&app, dt);

        if (app.cfg.ecoMode) {
            LARGE_INTEGER afterTick{};
            QueryPerformanceCounter(&afterTick);
            double frameMs = static_cast<double>(afterTick.QuadPart - curTick.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
            if (frameMs < 32.0) {
                Sleep(static_cast<DWORD>(32.0 - frameMs));
            }
        } else {
            // Brief OS/GPU yield prevents starving the display driver during sustained high-load scenes
            Sleep(1);
        }
    }

    saveConfig(app.cfg, kSceneCount);
    SetThreadExecutionState(ES_CONTINUOUS);
    setCursorHidden(&app, false);
    app.audio.stop();
    cleanupD3D11(&app);
    timeEndPeriod(1);
    return 0;
}
