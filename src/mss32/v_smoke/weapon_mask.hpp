#pragma once
#include "split_resolve.hpp"

namespace cod2_smoke {
// The game can allocate depth at desktop size and colour at window size.
// Capture in colour pixels, independently of the scene depth allocation.
struct WeaponMask {
    Microsoft::WRL::ComPtr<IDirect3DTexture9> texture;
    Microsoft::WRL::ComPtr<IDirect3DSurface9> surface, msaa, coverage;
    D3DSURFACE_DESC target{};
    unsigned serial = 0;
    bool dirty = false;

    bool matches(const D3DSURFACE_DESC& desc) const {
        return target.Width == desc.Width && target.Height == desc.Height && target.Format == desc.Format
            && target.MultiSampleType == desc.MultiSampleType && target.MultiSampleQuality == desc.MultiSampleQuality;
    }
    bool ensure(IDirect3DDevice9* device, const D3DSURFACE_DESC& desc, SplitResolve& split) {
        if (matches(desc) && surface && (!msaa || coverage.Get() == split.stencil.Get())) return true;
        *this = {};
        if (FAILED(device->CreateTexture(desc.Width, desc.Height, 1, D3DUSAGE_RENDERTARGET,
                D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &texture, nullptr))
            || FAILED(texture->GetSurfaceLevel(0, &surface))) return false;
        target = desc;
        if (desc.MultiSampleType != D3DMULTISAMPLE_NONE && split.ensure(device, desc)) {
            // If this colour format cannot match the game's AA, keep the single-sample path.
            if (SUCCEEDED(device->CreateRenderTarget(desc.Width, desc.Height, D3DFMT_A8R8G8B8, desc.MultiSampleType,
                    desc.MultiSampleQuality, FALSE, &msaa, nullptr))) coverage = split.stencil;
        }
        return true;
    }
    bool current(unsigned frame) const { return frame && serial == frame && surface; }
    bool resolve(IDirect3DDevice9* device, unsigned frame) {
        if (!current(frame)) return false;
        if (dirty && FAILED(device->StretchRect(msaa.Get(), nullptr, surface.Get(), nullptr, D3DTEXF_NONE))) {
            serial = 0;
            msaa.Reset(); coverage.Reset();
            return false;
        }
        dirty = false;
        return true;
    }
};
}
