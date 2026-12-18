#pragma once
#include <d3d9.h>
#include <wrl/client.h>
#include <array>
#include <cstring>
#include "smoke_limits.hpp"

namespace cod2_smoke {
// An insertion inside DrawIndexedPrimitive must restore the pending draw's
// bindings explicitly, in addition to the smoke pass's ordinary state block.
// No engine state-cache functions are called while this guard is active.
struct ParticleDrawState {
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    static constexpr unsigned constants_count = smoke_constant_count;
    static constexpr D3DRENDERSTATETYPE render_keys[]{
        D3DRS_ZENABLE, D3DRS_ZWRITEENABLE, D3DRS_ZFUNC,
        D3DRS_ALPHATESTENABLE, D3DRS_ALPHAFUNC, D3DRS_ALPHAREF,
        D3DRS_ALPHABLENDENABLE, D3DRS_SRCBLEND, D3DRS_DESTBLEND, D3DRS_BLENDOP,
        D3DRS_SEPARATEALPHABLENDENABLE, D3DRS_SRCBLENDALPHA, D3DRS_DESTBLENDALPHA, D3DRS_BLENDOPALPHA,
        D3DRS_CULLMODE, D3DRS_SCISSORTESTENABLE, D3DRS_STENCILENABLE,
        D3DRS_FOGENABLE, D3DRS_COLORWRITEENABLE, D3DRS_COLORWRITEENABLE1,
        D3DRS_COLORWRITEENABLE2, D3DRS_COLORWRITEENABLE3, D3DRS_SRGBWRITEENABLE,
        D3DRS_POINTSIZE, D3DRS_CLIPPLANEENABLE, D3DRS_FILLMODE, D3DRS_MULTISAMPLEMASK
    };
    static constexpr D3DSAMPLERSTATETYPE sampler_keys[]{
        D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV, D3DSAMP_ADDRESSW,
        D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER, D3DSAMP_MIPFILTER, D3DSAMP_SRGBTEXTURE
    };
    static constexpr D3DTEXTURESTAGESTATETYPE stage_keys[]{D3DTSS_TEXCOORDINDEX, D3DTSS_TEXTURETRANSFORMFLAGS};
    Ptr<IDirect3DVertexShader9> vertex_shader;
    Ptr<IDirect3DPixelShader9> pixel_shader;
    Ptr<IDirect3DVertexDeclaration9> declaration;
    Ptr<IDirect3DIndexBuffer9> indices;
    struct Stream { Ptr<IDirect3DVertexBuffer9> buffer; UINT offset = 0, stride = 0, frequency = 1; };
    std::array<Stream, 16> streams;
    std::array<Ptr<IDirect3DBaseTexture9>, 16> textures;
    std::array<Ptr<IDirect3DSurface9>, 4> targets;
    Ptr<IDirect3DSurface9> depth;
    DWORD fvf = 0;
    D3DVIEWPORT9 viewport{};
    RECT scissor{};
    float constants[constants_count][4]{};
    DWORD renders[std::size(render_keys)]{};
    DWORD samplers[10][std::size(sampler_keys)]{};
    DWORD stages[8][std::size(stage_keys)]{};
    bool capture(IDirect3DDevice9* device) {
        bool ok = true;
        const auto check = [&](HRESULT status) { ok &= SUCCEEDED(status); };
        check(device->GetVertexShader(&vertex_shader)); check(device->GetPixelShader(&pixel_shader));
        check(device->GetVertexDeclaration(&declaration)); check(device->GetFVF(&fvf));
        check(device->GetIndices(&indices)); check(device->GetViewport(&viewport)); check(device->GetScissorRect(&scissor));
        check(device->GetPixelShaderConstantF(0, constants[0], constants_count));
        for (unsigned i = 0; i < streams.size(); ++i) {
            auto& stream = streams[i]; check(device->GetStreamSource(i, &stream.buffer, &stream.offset, &stream.stride));
            check(device->GetStreamSourceFreq(i, &stream.frequency)); check(device->GetTexture(i, &textures[i]));
        }
        for (unsigned i = 0; i < targets.size(); ++i) {
            const auto status = device->GetRenderTarget(i, &targets[i]);
            if (i == 0) check(status);
        }
        // A draw can legally have no depth target.
        device->GetDepthStencilSurface(&depth);
        for (unsigned i = 0; i < std::size(render_keys); ++i) check(device->GetRenderState(render_keys[i], &renders[i]));
        for (unsigned sampler = 0; sampler < 10; ++sampler) for (unsigned i = 0; i < std::size(sampler_keys); ++i)
            check(device->GetSamplerState(sampler, sampler_keys[i], &samplers[sampler][i]));
        for (unsigned stage = 0; stage < 8; ++stage) for (unsigned i = 0; i < std::size(stage_keys); ++i)
            check(device->GetTextureStageState(stage, stage_keys[i], &stages[stage][i]));
        return ok;
    }
    bool restore(IDirect3DDevice9* device) const {
        bool ok = true;
        const auto check = [&](HRESULT status) { ok &= SUCCEEDED(status); };
        // SetRenderTarget resets the viewport. Restore targets first, viewport last.
        for (unsigned i = 1; i < targets.size(); ++i) device->SetRenderTarget(i, nullptr);
        check(device->SetDepthStencilSurface(nullptr)); check(device->SetRenderTarget(0, targets[0].Get()));
        for (unsigned i = 1; i < targets.size(); ++i) if (targets[i]) check(device->SetRenderTarget(i, targets[i].Get()));
        check(device->SetDepthStencilSurface(depth.Get()));
        check(device->SetVertexShader(vertex_shader.Get())); check(device->SetPixelShader(pixel_shader.Get()));
        if (fvf) check(device->SetFVF(fvf)); else check(device->SetVertexDeclaration(declaration.Get()));
        check(device->SetIndices(indices.Get()));
        for (unsigned i = 0; i < streams.size(); ++i) {
            const auto& stream = streams[i];
            check(device->SetStreamSource(i, stream.buffer.Get(), stream.offset, stream.stride));
            check(device->SetStreamSourceFreq(i, stream.frequency)); check(device->SetTexture(i, textures[i].Get()));
        }
        check(device->SetPixelShaderConstantF(0, constants[0], constants_count));
        for (unsigned i = 0; i < std::size(render_keys); ++i) check(device->SetRenderState(render_keys[i], renders[i]));
        for (unsigned sampler = 0; sampler < 10; ++sampler) for (unsigned i = 0; i < std::size(sampler_keys); ++i)
            check(device->SetSamplerState(sampler, sampler_keys[i], samplers[sampler][i]));
        for (unsigned stage = 0; stage < 8; ++stage) for (unsigned i = 0; i < std::size(stage_keys); ++i)
            check(device->SetTextureStageState(stage, stage_keys[i], stages[stage][i]));
        check(device->SetViewport(&viewport)); check(device->SetScissorRect(&scissor));
        return ok;
    }
    // Bit groups identify what the normal smoke state block failed to restore.
    unsigned differences(const ParticleDrawState& other) const {
        unsigned bits = 0;
        if (pixel_shader != other.pixel_shader || vertex_shader != other.vertex_shader) bits |= 1;
        if (fvf != other.fvf || (!fvf && declaration != other.declaration) || indices != other.indices) bits |= 2;
        for (unsigned i = 0; i < streams.size(); ++i) {
            const auto& a = streams[i]; const auto& b = other.streams[i];
            if (a.buffer != b.buffer || a.offset != b.offset || a.stride != b.stride || a.frequency != b.frequency) bits |= 4;
            if (textures[i] != other.textures[i]) bits |= 8;
        }
        if (std::memcmp(constants, other.constants, sizeof(constants))) bits |= 16;
        if (std::memcmp(samplers, other.samplers, sizeof(samplers)) || std::memcmp(stages, other.stages, sizeof(stages))) bits |= 32;
        if (std::memcmp(renders, other.renders, sizeof(renders))) bits |= 64;
        for (unsigned i = 0; i < targets.size(); ++i) if (targets[i] != other.targets[i]) bits |= 128;
        if (depth != other.depth || std::memcmp(&viewport, &other.viewport, sizeof(viewport)) || std::memcmp(&scissor, &other.scissor, sizeof(scissor))) bits |= 128;
        return bits;
    }
};
}
