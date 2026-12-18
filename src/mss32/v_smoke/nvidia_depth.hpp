#pragma once
#include <cstring>
#include <windows.h>
#include <d3d9.h>
#include <wrl/client.h>
#include <cstdint>

namespace cod2_smoke {
// Official NVAPI ABI and interface IDs:
// https://github.com/NVIDIA/nvapi/blob/main/nvapi_interface.h
// https://github.com/NVIDIA/nvapi/blob/main/nvapi.h (D3D9_StretchRectEx)
// StretchRectEx copies the game's (possibly multisampled) depth-stencil into our own
// registered INTZ texture. The game's surface is only registered, never aliased or rebound.
// AliasSurfaceAsTexture with flag 0 is NOT used: on an RTX 5080 (driver 621.01) it reported
// success but sampled all zeros for 2x/4x MSAA depth (depth_probe.cpp reproduces this).
class NvidiaDepthCopy {
    using Query = void* (__cdecl*)(std::uint32_t);
    using Initialize = int (__cdecl*)();
    using Register = int (__cdecl*)(IDirect3DResource9*);
    using Stretch = int (__cdecl*)(IDirect3DDevice9*, IDirect3DResource9*, const RECT*, IDirect3DResource9*, const RECT*, D3DTEXTUREFILTERTYPE);
    HMODULE module = nullptr;
    Initialize unload = nullptr;
    Register register_resource = nullptr, unregister_resource = nullptr;
    Stretch stretch = nullptr;
    bool attempted = false, initialized = false, source_registered = false, texture_registered = false;
public:
    Microsoft::WRL::ComPtr<IDirect3DSurface9> source;
    Microsoft::WRL::ComPtr<IDirect3DTexture9> texture; // ours: single-sample INTZ copy
    int status = -1;
    NvidiaDepthCopy() = default;
    NvidiaDepthCopy(const NvidiaDepthCopy&) = delete;
    NvidiaDepthCopy& operator=(const NvidiaDepthCopy&) = delete;
    ~NvidiaDepthCopy() {
        reset();
        if (initialized && unload) unload();
        if (module) FreeLibrary(module);
    }
    bool initialize() {
        if (attempted) return initialized;
        attempted = true;
        // Use the installed 32-bit driver DLL, never a file next to the game.
        module = LoadLibraryExW(L"nvapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module) return false;
        auto address = GetProcAddress(module, "nvapi_QueryInterface");
        Query query{};
        static_assert(sizeof(query) == sizeof(address));
        std::memcpy(&query, &address, sizeof(query));
        if (!query) return false;
        const auto init = reinterpret_cast<Initialize>(query(0x0150e828));
        unload = reinterpret_cast<Initialize>(query(0xd22bdd7e));
        register_resource = reinterpret_cast<Register>(query(0xa064bdfc));
        unregister_resource = reinterpret_cast<Register>(query(0xbb2b17aa));
        stretch = reinterpret_cast<Stretch>(query(0x22de03aa));
        if (!init || !unload || !register_resource || !unregister_resource || !stretch) return false;
        status = init();
        initialized = status == 0;
        return initialized;
    }
    void reset() {
        // All external references to the copy must already have been released.
        if (texture_registered && texture && unregister_resource) unregister_resource(texture.Get());
        texture_registered = false; texture.Reset();
        if (source_registered && source && unregister_resource) unregister_resource(source.Get());
        source_registered = false; source.Reset();
    }
    HRESULT capture(IDirect3DDevice9* device, IDirect3DSurface9* current, unsigned width, unsigned height) {
        if (!initialized || !current) return D3DERR_NOTAVAILABLE;
        if (source.Get() != current) {
            reset();
            source = current;
            status = register_resource(current);
            if (status != 0) return D3DERR_NOTAVAILABLE;
            source_registered = true;
        } else if (!source_registered) return D3DERR_NOTAVAILABLE; // failed once for this surface: not retried every frame
        D3DSURFACE_DESC desc{};
        if (!texture || FAILED(texture->GetLevelDesc(0, &desc)) || desc.Width != width || desc.Height != height) {
            if (texture_registered) unregister_resource(texture.Get());
            texture_registered = false; texture.Reset();
            const auto created = device->CreateTexture(width, height, 1, D3DUSAGE_DEPTHSTENCIL,
                D3DFORMAT(MAKEFOURCC('I','N','T','Z')), D3DPOOL_DEFAULT, &texture, nullptr);
            if (FAILED(created)) { texture.Reset(); return created; }
            status = register_resource(texture.Get());
            if (status != 0) { texture.Reset(); return D3DERR_NOTAVAILABLE; }
            texture_registered = true;
        }
        // Copied with the source unbound, as validated on hardware; the caller's binding returns unchanged.
        Microsoft::WRL::ComPtr<IDirect3DSurface9> bound;
        device->GetDepthStencilSurface(&bound);
        if (bound) device->SetDepthStencilSurface(nullptr);
        status = stretch(device, current, nullptr, texture.Get(), nullptr, D3DTEXF_POINT);
        if (bound) device->SetDepthStencilSurface(bound.Get());
        return status == 0 ? S_OK : D3DERR_NOTAVAILABLE;
    }
};
}
