#pragma once
#include <d3d9.h>
#include <wrl/client.h>

namespace cod2_smoke {
// The caller owns the full render-state snapshot and starts with stencil off.
// Only this private surface is cleared; the game's depth/stencil is preserved.
struct SplitResolve {
    Microsoft::WRL::ComPtr<IDirect3DSurface9> stencil;
    D3DSURFACE_DESC description{};
    bool unavailable = false;
    unsigned completed = 0, fallbacks = 0, failures = 0;

    void reset() { stencil.Reset(); description = {}; unavailable = false; }

    bool ensure(IDirect3DDevice9* device, const D3DSURFACE_DESC& desc) {
        if (description.Width != desc.Width || description.Height != desc.Height
            || description.MultiSampleType != desc.MultiSampleType
            || description.MultiSampleQuality != desc.MultiSampleQuality || description.Format != desc.Format) {
            reset(); description = desc;
        }
        if (!stencil && !unavailable) {
            // With MSAA the depth plane holds weapon samples across target changes.
            unavailable = FAILED(device->CreateDepthStencilSurface(desc.Width, desc.Height, D3DFMT_D24S8,
                desc.MultiSampleType, desc.MultiSampleQuality, desc.MultiSampleType == D3DMULTISAMPLE_NONE, &stencil, nullptr));
        }
        return stencil != nullptr;
    }

    template<class Draw> HRESULT draw(IDirect3DDevice9* device, IDirect3DSurface9* target,
        const RECT& rectangle, IDirect3DPixelShader9* fast, IDirect3DPixelShader9* repair, Draw&& draw_quad) {
        D3DSURFACE_DESC desc{};
        if (FAILED(target->GetDesc(&desc))) return E_FAIL;
        if (!ensure(device, desc)) { ++fallbacks; return S_FALSE; }
        Microsoft::WRL::ComPtr<IDirect3DSurface9> saved;
        const auto original = device->GetDepthStencilSurface(&saved);
        if (FAILED(original) && original != D3DERR_NOTFOUND) return original;
        auto finish = [&](HRESULT result) {
            const auto disabled = device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
            const auto restored = device->SetDepthStencilSurface(saved.Get());
            if (FAILED(disabled)) result = disabled;
            if (FAILED(restored)) result = restored;
            if (FAILED(result)) ++failures;
            return result;
        };
        HRESULT status = device->SetDepthStencilSurface(stencil.Get());
        const auto state = [&](D3DRENDERSTATETYPE name, DWORD value) {
            if (SUCCEEDED(status)) status = device->SetRenderState(name, value);
        };
        state(D3DRS_TWOSIDEDSTENCILMODE, FALSE);
        state(D3DRS_STENCILENABLE, TRUE);
        state(D3DRS_STENCILREF, 1);
        state(D3DRS_STENCILMASK, 255);
        state(D3DRS_STENCILWRITEMASK, 255);
        state(D3DRS_STENCILFUNC, D3DCMP_ALWAYS);
        state(D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP);
        state(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP);
        state(D3DRS_STENCILPASS, D3DSTENCILOP_REPLACE);
        const D3DRECT clear{rectangle.left, rectangle.top, rectangle.right, rectangle.bottom};
        if (SUCCEEDED(status)) status = device->Clear(1, &clear, D3DCLEAR_STENCIL, 0, 1, 0);
        if (SUCCEEDED(status)) status = device->SetPixelShader(fast);
        if (FAILED(status)) { ++fallbacks; return finish(S_FALSE); }
        // Discarded (incompatible) fast pixels retain stencil zero. Their exact
        // full march follows; accepted pixels are never composited twice.
        status = draw_quad();
        if (FAILED(status)) return finish(status);
        state(D3DRS_STENCILFUNC, D3DCMP_NOTEQUAL);
        state(D3DRS_STENCILWRITEMASK, 0);
        state(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP);
        if (SUCCEEDED(status)) status = device->SetPixelShader(repair);
        if (SUCCEEDED(status)) status = draw_quad();
        if (SUCCEEDED(status)) ++completed;
        return finish(status);
    }
};
}
