#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

class OsdRenderer {
public:
    ~OsdRenderer() { destroy(); }

    bool init(ID3D11Device* dev, ID3D11DeviceContext* ctx) {
        dev_ = dev;
        ctx_ = ctx;
        if (!dev_ || !ctx_) return false;

        if (!createShadersAndStates()) return false;
        if (!createWhiteTexture()) return false;
        if (!createFontTexture()) return false;
        return true;
    }

    void destroy() {
        if (vb_) { vb_->Release(); vb_ = nullptr; }
        if (cb_) { cb_->Release(); cb_ = nullptr; }
        if (layout_) { layout_->Release(); layout_ = nullptr; }
        if (vs_) { vs_->Release(); vs_ = nullptr; }
        if (ps_) { ps_->Release(); ps_ = nullptr; }
        if (blend_) { blend_->Release(); blend_ = nullptr; }
        if (sampler_) { sampler_->Release(); sampler_ = nullptr; }
        if (raster_) { raster_->Release(); raster_ = nullptr; }
        if (whiteSrv_) { whiteSrv_->Release(); whiteSrv_ = nullptr; }
        if (fontSrv_) { fontSrv_->Release(); fontSrv_ = nullptr; }
        dev_ = nullptr;
        ctx_ = nullptr;
    }

    void beginOverlay(int width, int height) {
        viewW_ = static_cast<float>(std::max(1, width));
        viewH_ = static_cast<float>(std::max(1, height));
        verts_.clear();
        curSrv_ = nullptr;

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(ctx_->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            float* f = static_cast<float*>(mapped.pData);
            f[0] = viewW_;
            f[1] = viewH_;
            f[2] = 0.0f;
            f[3] = 0.0f;
            ctx_->Unmap(cb_, 0);
        }
    }

    void endOverlay() {
        flush();
    }

    void drawBox(float x, float y, float w, float h, float r, float g, float b, float a) {
        if (a <= 0.002f || w <= 0.0f || h <= 0.0f) return;
        setTexture(whiteSrv_);
        pushQuad(x, y, x + w, y + h, 0.0f, 0.0f, 1.0f, 1.0f, packColor(r, g, b, a));
    }

    void drawBorderBox(float x, float y, float w, float h,
                       float r, float g, float b, float a,
                       float br, float bg, float bb, float ba) {
        if (a > 0.002f) {
            drawBox(x, y, w, h, r, g, b, a);
        }
        if (ba > 0.002f && w > 2.0f && h > 2.0f) {
            setTexture(whiteSrv_);
            uint32_t col = packColor(br, bg, bb, ba);
            pushQuad(x, y, x + w, y + 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, col);
            pushQuad(x, y + h - 1.0f, x + w, y + h, 0.0f, 0.0f, 1.0f, 1.0f, col);
            pushQuad(x, y + 1.0f, x + 1.0f, y + h - 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, col);
            pushQuad(x + w - 1.0f, y + 1.0f, x + w, y + h - 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, col);
        }
    }

    void drawTexturedRect(float x, float y, float w, float h, ID3D11ShaderResourceView* srv, float alpha = 1.0f, bool flipY = false) {
        if (!srv || alpha <= 0.002f) return;
        setTexture(srv);
        float vTop = flipY ? 1.0f : 0.0f;
        float vBot = flipY ? 0.0f : 1.0f;
        pushQuad(x, y, x + w, y + h, 0.0f, vTop, 1.0f, vBot, packColor(1.0f, 1.0f, 1.0f, alpha));
    }

    void drawText(float x, float y, const char* text, float r, float g, float b, float a, float scale = 1.0f) {
        if (!fontSrv_ || !text || !*text || a <= 0.005f) return;
        setTexture(fontSrv_);

        constexpr float texW = 512.0f;
        constexpr float texH = 256.0f;
        constexpr float cellW = 32.0f;
        constexpr float cellH = 32.0f;

        uint32_t col = packColor(r, g, b, a);
        float cx = x;
        float cy = y;
        float adv = advanceX_ * scale;
        float drawW = cellW * scale;
        float drawH = cellH * scale;

        for (const char* p = text; *p; ++p) {
            unsigned char ch = static_cast<unsigned char>(*p);
            if (ch == '\n') {
                cx = x;
                cy += (lineH_ + 4.0f) * scale;
                continue;
            }
            if (ch < 32 || ch >= 127) {
                cx += adv;
                continue;
            }
            int idx = ch - 32;
            int ccol = idx % 16;
            int crow = idx / 16;
            float u0 = (ccol * cellW) / texW;
            float v0 = (crow * cellH) / texH;
            float u1 = ((ccol + 1) * cellW) / texW;
            float v1 = ((crow + 1) * cellH) / texH;

            float qx = cx - 2.0f * scale;
            float qy = cy - 2.0f * scale;
            pushQuad(qx, qy, qx + drawW, qy + drawH, u0, v0, u1, v1, col);
            cx += adv;
        }
    }

    float measureWidth(const char* text, float scale = 1.0f) const {
        if (!text) return 0.0f;
        float maxW = 0.0f;
        float curW = 0.0f;
        for (const char* p = text; *p; ++p) {
            if (*p == '\n') {
                maxW = std::max(maxW, curW);
                curW = 0.0f;
            } else {
                curW += advanceX_ * scale;
            }
        }
        return std::max(maxW, curW);
    }

    float lineHeight(float scale = 1.0f) const { return lineH_ * scale; }
    float charAdvance(float scale = 1.0f) const { return advanceX_ * scale; }

private:
    struct UiVert {
        float x, y;
        float u, v;
        uint32_t rgba;
    };

    static constexpr size_t kMaxVerts = 16384;

    static uint32_t packColor(float r, float g, float b, float a) {
        auto byte = [](float v) -> uint32_t {
            return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
        };
        return byte(r) | (byte(g) << 8) | (byte(b) << 16) | (byte(a) << 24);
    }

    void setTexture(ID3D11ShaderResourceView* srv) {
        if (srv != curSrv_) {
            flush();
            curSrv_ = srv;
        }
    }

    void pushQuad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t col) {
        if (verts_.size() + 6 > kMaxVerts) {
            flush();
        }
        verts_.push_back({ x0, y0, u0, v0, col });
        verts_.push_back({ x1, y0, u1, v0, col });
        verts_.push_back({ x1, y1, u1, v1, col });
        verts_.push_back({ x0, y0, u0, v0, col });
        verts_.push_back({ x1, y1, u1, v1, col });
        verts_.push_back({ x0, y1, u0, v1, col });
    }

    void flush() {
        if (verts_.empty() || !curSrv_) return;

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(ctx_->Map(vb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            std::memcpy(mapped.pData, verts_.data(), verts_.size() * sizeof(UiVert));
            ctx_->Unmap(vb_, 0);
        }

        UINT stride = sizeof(UiVert);
        UINT offset = 0;
        ctx_->IASetInputLayout(layout_);
        ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx_->IASetVertexBuffers(0, 1, &vb_, &stride, &offset);
        ctx_->VSSetShader(vs_, nullptr, 0);
        ctx_->VSSetConstantBuffers(0, 1, &cb_);
        ctx_->PSSetShader(ps_, nullptr, 0);
        ctx_->PSSetShaderResources(0, 1, &curSrv_);
        ctx_->PSSetSamplers(0, 1, &sampler_);
        float blendFactor[4] = { 0, 0, 0, 0 };
        ctx_->OMSetBlendState(blend_, blendFactor, 0xFFFFFFFF);
        ctx_->RSSetState(raster_);

        ctx_->Draw(static_cast<UINT>(verts_.size()), 0);
        verts_.clear();
    }

    bool createShadersAndStates() {
        static constexpr const char* kUiVS = R"HLSL(
cbuffer UiCB : register(b0) { float2 viewSize; float2 pad; };
struct VSIn { float2 pos : POSITION; float2 uv : TEXCOORD0; float4 col : COLOR0; };
struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; float4 col : COLOR0; };
VSOut main(VSIn i) {
    VSOut o;
    o.pos = float4((i.pos.x / viewSize.x) * 2.0 - 1.0, 1.0 - (i.pos.y / viewSize.y) * 2.0, 0.0, 1.0);
    o.uv = i.uv;
    o.col = i.col;
    return o;
}
)HLSL";

        static constexpr const char* kUiPS = R"HLSL(
Texture2D tex : register(t0);
SamplerState samp : register(s0);
struct PSIn { float4 pos : SV_Position; float2 uv : TEXCOORD0; float4 col : COLOR0; };
float4 main(PSIn i) : SV_Target {
    return tex.Sample(samp, i.uv) * i.col;
}
)HLSL";

        ID3DBlob* vsBlob = nullptr;
        ID3DBlob* psBlob = nullptr;
        if (FAILED(D3DCompile(kUiVS, std::strlen(kUiVS), nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, &vsBlob, nullptr))) return false;
        if (FAILED(D3DCompile(kUiPS, std::strlen(kUiPS), nullptr, nullptr, nullptr, "main", "ps_4_0", 0, 0, &psBlob, nullptr))) {
            vsBlob->Release();
            return false;
        }

        HRESULT hr = dev_->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs_);
        if (SUCCEEDED(hr)) hr = dev_->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps_);

        D3D11_INPUT_ELEMENT_DESC desc[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT,   0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,   0, 8,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR",    0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        if (SUCCEEDED(hr)) hr = dev_->CreateInputLayout(desc, 3, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout_);

        vsBlob->Release();
        psBlob->Release();
        if (FAILED(hr)) return false;

        D3D11_BUFFER_DESC vbd{};
        vbd.ByteWidth = static_cast<UINT>(kMaxVerts * sizeof(UiVert));
        vbd.Usage = D3D11_USAGE_DYNAMIC;
        vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(dev_->CreateBuffer(&vbd, nullptr, &vb_))) return false;

        D3D11_BUFFER_DESC cbd{};
        cbd.ByteWidth = 16;
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(dev_->CreateBuffer(&cbd, nullptr, &cb_))) return false;

        D3D11_BLEND_DESC bd{};
        bd.RenderTarget[0].BlendEnable = TRUE;
        bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(dev_->CreateBlendState(&bd, &blend_))) return false;

        D3D11_SAMPLER_DESC sd{};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        if (FAILED(dev_->CreateSamplerState(&sd, &sampler_))) return false;

        D3D11_RASTERIZER_DESC rd{};
        rd.FillMode = D3D11_FILL_SOLID;
        rd.CullMode = D3D11_CULL_NONE;
        if (FAILED(dev_->CreateRasterizerState(&rd, &raster_))) return false;

        return true;
    }

    bool createWhiteTexture() {
        uint32_t px = 0xFFFFFFFFu;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = 1;
        td.Height = 1;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_IMMUTABLE;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA init{ &px, 4, 0 };
        ID3D11Texture2D* tex = nullptr;
        if (FAILED(dev_->CreateTexture2D(&td, &init, &tex))) return false;
        HRESULT hr = dev_->CreateShaderResourceView(tex, nullptr, &whiteSrv_);
        tex->Release();
        return SUCCEEDED(hr);
    }

    bool createFontTexture() {
        constexpr int texW = 512;
        constexpr int texH = 256;
        constexpr int cellW = 32;
        constexpr int cellH = 32;

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = texW;
        bmi.bmiHeader.biHeight = -texH;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        HDC screenDc = GetDC(nullptr);
        HDC memDc = CreateCompatibleDC(screenDc);
        void* bits = nullptr;
        HBITMAP dib = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        ReleaseDC(nullptr, screenDc);

        if (!dib || !bits) {
            if (memDc) DeleteDC(memDc);
            return false;
        }

        HGDIOBJ oldBmp = SelectObject(memDc, dib);
        std::memset(bits, 0, texW * texH * 4);

        HFONT font = CreateFontW(
            -20, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            ANTIALIASED_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas"
        );
        HGDIOBJ oldFont = SelectObject(memDc, font);
        SetBkMode(memDc, TRANSPARENT);
        SetTextColor(memDc, RGB(255, 255, 255));

        TEXTMETRICW tm{};
        GetTextMetricsW(memDc, &tm);
        advanceX_ = static_cast<float>(tm.tmAveCharWidth);
        lineH_ = static_cast<float>(tm.tmHeight);

        for (int ch = 32; ch < 127; ++ch) {
            int idx = ch - 32;
            int col = idx % 16;
            int row = idx / 16;
            wchar_t wch = static_cast<wchar_t>(ch);
            TextOutW(memDc, col * cellW + 2, row * cellH + 2, &wch, 1);
        }

        auto* px = static_cast<uint8_t*>(bits);
        for (int i = 0; i < texW * texH; ++i) {
            uint8_t lum = px[i * 4 + 1];
            px[i * 4 + 0] = 255;
            px[i * 4 + 1] = 255;
            px[i * 4 + 2] = 255;
            px[i * 4 + 3] = lum;
        }

        D3D11_TEXTURE2D_DESC td{};
        td.Width = texW;
        td.Height = texH;
        td.MipLevels = 0;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;

        ID3D11Texture2D* tex = nullptr;
        HRESULT hr = dev_->CreateTexture2D(&td, nullptr, &tex);
        if (SUCCEEDED(hr) && tex) {
            ctx_->UpdateSubresource(tex, 0, nullptr, bits, texW * 4, 0);
            hr = dev_->CreateShaderResourceView(tex, nullptr, &fontSrv_);
            tex->Release();
            if (SUCCEEDED(hr) && fontSrv_) {
                ctx_->GenerateMips(fontSrv_);
            }
        } else {
            td.MipLevels = 1;
            td.Usage = D3D11_USAGE_IMMUTABLE;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            td.MiscFlags = 0;
            D3D11_SUBRESOURCE_DATA init{ bits, texW * 4, 0 };
            hr = dev_->CreateTexture2D(&td, &init, &tex);
            if (SUCCEEDED(hr) && tex) {
                hr = dev_->CreateShaderResourceView(tex, nullptr, &fontSrv_);
                tex->Release();
            }
        }

        SelectObject(memDc, oldFont);
        SelectObject(memDc, oldBmp);
        DeleteObject(font);
        DeleteObject(dib);
        DeleteDC(memDc);
        return SUCCEEDED(hr) && fontSrv_ != nullptr;
    }

    ID3D11Device* dev_ = nullptr;
    ID3D11DeviceContext* ctx_ = nullptr;
    ID3D11Buffer* vb_ = nullptr;
    ID3D11Buffer* cb_ = nullptr;
    ID3D11InputLayout* layout_ = nullptr;
    ID3D11VertexShader* vs_ = nullptr;
    ID3D11PixelShader* ps_ = nullptr;
    ID3D11BlendState* blend_ = nullptr;
    ID3D11SamplerState* sampler_ = nullptr;
    ID3D11RasterizerState* raster_ = nullptr;
    ID3D11ShaderResourceView* whiteSrv_ = nullptr;
    ID3D11ShaderResourceView* fontSrv_ = nullptr;
    ID3D11ShaderResourceView* curSrv_ = nullptr;

    std::vector<UiVert> verts_;
    float advanceX_ = 11.0f;
    float lineH_ = 22.0f;
    float viewW_ = 1280.0f;
    float viewH_ = 720.0f;
};
