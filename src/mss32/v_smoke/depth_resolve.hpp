#pragma once
#include <d3d9.h>
#include <wrl/client.h>
#include "nvidia_depth.hpp"

namespace cod2_smoke {
// AMD Graphics Products Group, "Advanced DX9 Capabilities for ATI Radeon Cards",
// RESZ section: capability-check both formats; bind INTZ at s0, dummy draw, then
// trigger POINTSIZE 0x7fa05000. Resolves native depth without replaying geometry.
//
// NVIDIA: NVAPI StretchRectEx copies the game's MSAA depth into our own INTZ texture
// without changing the game's AA surfaces. Bound INTZ remains the single-sample fallback.
struct DepthResolve {
    enum class Mode { none, resz, bound, nvidia };
    NvidiaDepthCopy nvidia; // declared before the external copy reference below
    Microsoft::WRL::ComPtr<IDirect3DTexture9> texture;
    Microsoft::WRL::ComPtr<IDirect3DPixelShader9> resolve_shader;
    unsigned width = 0, height = 0;
    bool supported = false;
    bool intz_supported = false, resz_supported = false;
    Mode mode = Mode::none;
    Microsoft::WRL::ComPtr<IDirect3DSurface9> bound_surface; // level 0 of texture, bound mode only
    Microsoft::WRL::ComPtr<IDirect3DSurface9> replaced;      // the game's own depth-stencil it displaced
    bool multisampled = false; // bound mode refused: an INTZ surface cannot be multisampled
    D3DMULTISAMPLE_TYPE sample_type = D3DMULTISAMPLE_NONE;
    DWORD sample_quality = 0;

    const char* mode_name() const { return mode == Mode::resz ? "resz" : mode == Mode::bound ? "intz-bound" : mode == Mode::nvidia ? "nvapi-copy" : "none"; }
    bool sampled_depth_must_unbind() const { return mode == Mode::bound; }
    void initialize(IDirect3DDevice9* device, bool force_bound = false) {
        Microsoft::WRL::ComPtr<IDirect3D9> api;
        D3DDEVICE_CREATION_PARAMETERS creation{}; D3DDISPLAYMODE display{};
        supported = intz_supported = resz_supported = false; mode = Mode::none;
        if (FAILED(device->GetDirect3D(&api)) || FAILED(device->GetCreationParameters(&creation))
            || FAILED(api->GetAdapterDisplayMode(creation.AdapterOrdinal, &display))) return;
        intz_supported = SUCCEEDED(api->CheckDeviceFormat(creation.AdapterOrdinal, creation.DeviceType, display.Format,
            D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_TEXTURE, D3DFORMAT(MAKEFOURCC('I','N','T','Z'))));
        resz_supported = SUCCEEDED(api->CheckDeviceFormat(creation.AdapterOrdinal, creation.DeviceType, display.Format,
            D3DUSAGE_RENDERTARGET, D3DRTYPE_SURFACE, D3DFORMAT(MAKEFOURCC('R','E','S','Z'))));
        D3DADAPTER_IDENTIFIER9 adapter{};
        const bool is_nvidia = SUCCEEDED(api->GetAdapterIdentifier(creation.AdapterOrdinal, 0, &adapter)) && adapter.VendorId == 0x10de;
        mode = !force_bound && is_nvidia && nvidia.initialize() ? Mode::nvidia
            : !intz_supported ? Mode::none : (resz_supported && !force_bound) ? Mode::resz : Mode::bound;
        supported = mode != Mode::none;
    }

    // Gives the game its own depth-stencil back before the INTZ surface goes away.
    void reset(IDirect3DDevice9* device = nullptr) {
        if (replaced) {
            auto original = std::move(replaced); replaced.Reset(); // cleared first: the setter hook redirects `replaced`
            if (device) device->SetDepthStencilSurface(original.Get());
        }
        bound_surface.Reset(); texture.Reset(); resolve_shader.Reset(); nvidia.reset(); width = height = 0; multisampled = false;
        sample_type = D3DMULTISAMPLE_NONE; sample_quality = 0;
    }

    // Bound mode: the game's current depth-stencil must be our INTZ surface.
    // S_OK: it already is. S_FALSE: installed just now, so this frame's depth went elsewhere.
    HRESULT bind(IDirect3DDevice9* device) {
        Microsoft::WRL::ComPtr<IDirect3DSurface9> current;
        auto result = device->GetDepthStencilSurface(&current);
        if (FAILED(result) || !current) return D3DERR_NOTFOUND;
        if (bound_surface && current.Get() == bound_surface.Get()) return S_OK;
        D3DSURFACE_DESC desc{};
        if (FAILED(current->GetDesc(&desc))) return D3DERR_INVALIDCALL;
        sample_type = desc.MultiSampleType; sample_quality = desc.MultiSampleQuality;
        multisampled = desc.MultiSampleType != D3DMULTISAMPLE_NONE;
        if (multisampled) return D3DERR_NOTAVAILABLE;
        if (!texture || width != desc.Width || height != desc.Height) {
            bound_surface.Reset(); texture.Reset(); width = height = 0;
            result = device->CreateTexture(desc.Width, desc.Height, 1, D3DUSAGE_DEPTHSTENCIL,
                D3DFORMAT(MAKEFOURCC('I','N','T','Z')), D3DPOOL_DEFAULT, &texture, nullptr);
            if (SUCCEEDED(result)) result = texture->GetSurfaceLevel(0, &bound_surface);
            if (FAILED(result)) { bound_surface.Reset(); texture.Reset(); return result; }
            width = desc.Width; height = desc.Height;
        }
        replaced = current;
        result = device->SetDepthStencilSurface(bound_surface.Get());
        if (FAILED(result)) { replaced.Reset(); return result; }
        return S_FALSE;
    }

    HRESULT capture(IDirect3DDevice9* device, IDirect3DPixelShader9* /*legacy dummy_shader*/, const D3DVIEWPORT9& viewport) {
        if (!supported) return D3DERR_NOTAVAILABLE;
        if (mode == Mode::nvidia) {
            Microsoft::WRL::ComPtr<IDirect3DSurface9> source;
            D3DSURFACE_DESC desc{};
            auto result = device->GetDepthStencilSurface(&source);
            if (FAILED(result) || !source) return D3DERR_NOTFOUND;
            if (FAILED(source->GetDesc(&desc)) || desc.Width < viewport.X + viewport.Width
                || desc.Height < viewport.Y + viewport.Height) return D3DERR_INVALIDCALL;
            multisampled = desc.MultiSampleType != D3DMULTISAMPLE_NONE;
            sample_type = desc.MultiSampleType; sample_quality = desc.MultiSampleQuality;
            if (source.Get() != nvidia.source.Get()) texture.Reset();
            result = nvidia.capture(device, source.Get(), desc.Width, desc.Height);
            if (FAILED(result)) {
                // Preserve the previous single-sample NVIDIA path if the optional
                // driver API is present but cannot alias this particular format.
                if (!multisampled && intz_supported) {
                    texture.Reset(); nvidia.reset(); mode = Mode::bound;
                    const auto installed = bind(device);
                    return installed == S_FALSE ? E_PENDING : installed;
                }
                return result;
            }
            texture = nvidia.texture;
            width = desc.Width; height = desc.Height;
            return S_OK;
        }
        if (mode == Mode::bound) {
            const auto bound = bind(device);
            if (FAILED(bound)) return bound;
            if (bound == S_FALSE) return E_PENDING; // depth lands in the INTZ surface from the next frame on
            if (width < viewport.X + viewport.Width || height < viewport.Y + viewport.Height) return D3DERR_INVALIDCALL;
            return S_OK;
        }
        Microsoft::WRL::ComPtr<IDirect3DSurface9> source;
        D3DSURFACE_DESC desc{};
        auto result = device->GetDepthStencilSurface(&source);
        if (FAILED(result) || !source) return D3DERR_NOTFOUND;
        if (FAILED(source->GetDesc(&desc)) || desc.Width < viewport.X + viewport.Width
            || desc.Height < viewport.Y + viewport.Height) return D3DERR_INVALIDCALL;
        if (!texture || width != desc.Width || height != desc.Height) {
            reset();
            result = device->CreateTexture(desc.Width, desc.Height, 1, D3DUSAGE_DEPTHSTENCIL,
                D3DFORMAT(MAKEFOURCC('I','N','T','Z')), D3DPOOL_DEFAULT, &texture, nullptr);
            if (FAILED(result)) return result;
            width = desc.Width; height = desc.Height;
        }
        sample_type = desc.MultiSampleType; sample_quality = desc.MultiSampleQuality;
        if (!resolve_shader) {
            // The dummy draw must actually USE sampler 0. A constant-white shader
            // lets the D3D runtime omit its binding, so RESZ can silently copy nothing.
            // ps_2_0: sampler2D s:register(s0);float4 main():COLOR0{return tex2D(s,float2(.5,.5)).r;}
            static constexpr DWORD code[] = {
                0xffff0200, 0x001efffe, 0x42415443, 0x0000001c, 0x0000004b, 0xffff0200,
                0x00000001, 0x0000001c, 0x00000100, 0x00000044, 0x00000030, 0x00000003,
                0x00020001, 0x00000034, 0x00000000, 0xabab0073, 0x000c0004, 0x00010001,
                0x00000001, 0x00000000, 0x325f7370, 0x4d00305f, 0x6f726369, 0x74666f73,
                0x29522820, 0x534c4820, 0x6853204c, 0x72656461, 0x6d6f4320, 0x656c6970,
                0x30312072, 0xab00312e, 0x05000051, 0xa00f0000, 0x3f000000, 0x00000000,
                0x00000000, 0x00000000, 0x0200001f, 0x90000000, 0xa00f0800, 0x02000001,
                0x80030000, 0xa0000000, 0x03000042, 0x800f0000, 0x80e40000, 0xa0e40800,
                0x02000001, 0x800f0000, 0x80000000, 0x02000001, 0x800f0800, 0x80e40000,
                0x0000ffff,
            };
            result = device->CreatePixelShader(code, &resolve_shader);
            if (FAILED(result)) return result;
        }
        Microsoft::WRL::ComPtr<IDirect3DBaseTexture9> saved_texture;
        Microsoft::WRL::ComPtr<IDirect3DPixelShader9> saved_shader;
        Microsoft::WRL::ComPtr<IDirect3DVertexShader9> saved_vertex_shader;
        Microsoft::WRL::ComPtr<IDirect3DVertexDeclaration9> saved_declaration;
        DWORD point_size = 0, writes[4]{}, saved_fvf = 0;
        device->GetTexture(0, &saved_texture); device->GetPixelShader(&saved_shader);
        device->GetVertexShader(&saved_vertex_shader); device->GetVertexDeclaration(&saved_declaration); device->GetFVF(&saved_fvf);
        device->GetRenderState(D3DRS_POINTSIZE, &point_size);
        const D3DRENDERSTATETYPE masks[]{D3DRS_COLORWRITEENABLE, D3DRS_COLORWRITEENABLE1,
            D3DRS_COLORWRITEENABLE2, D3DRS_COLORWRITEENABLE3};
        for (int i = 0; i < 4; ++i) { device->GetRenderState(masks[i], &writes[i]); device->SetRenderState(masks[i], 0); }
        device->SetTexture(0, texture.Get()); device->SetPixelShader(resolve_shader.Get());
        device->SetVertexShader(nullptr); device->SetFVF(D3DFVF_XYZRHW);
        const float point[]{0, 0, 0, 1};
        result = device->DrawPrimitiveUP(D3DPT_POINTLIST, 1, point, sizeof(point));
        if (SUCCEEDED(result)) result = device->SetRenderState(D3DRS_POINTSIZE, 0x7fa05000);
        device->SetRenderState(D3DRS_POINTSIZE, point_size);
        for (int i = 0; i < 4; ++i) device->SetRenderState(masks[i], writes[i]);
        device->SetTexture(0, saved_texture.Get()); device->SetPixelShader(saved_shader.Get());
        device->SetVertexShader(saved_vertex_shader.Get());
        if (saved_fvf) device->SetFVF(saved_fvf); else device->SetVertexDeclaration(saved_declaration.Get());
        return result;
    }
};
}
