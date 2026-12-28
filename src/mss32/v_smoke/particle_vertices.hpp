#pragma once
#include "particle_fog.hpp"
#include <d3d9.h>
#include <wrl/client.h>
#include <bit>

namespace cod2_smoke {
inline constexpr unsigned particle_vertex_stride = 64, particle_colour_offset = 28;
inline constexpr unsigned maximum_particle_vertices = 0x154a; // Inspected native tessellation capacity.
struct ParticleVertexStats { unsigned quads = 0, vertices = 0, changed = 0; };
inline bool particle_vertex_elements(std::span<const D3DVERTEXELEMENT9> elements) {
    bool position = false, colour = false;
    for (const auto& element : elements) {
        // CoD2 routes attributes to shader semantics separately. Verify the
        // actual field format/offset, rather than requiring a COLOR semantic.
        position |= element.Stream == 0 && element.Offset == 0
            && (element.Type == D3DDECLTYPE_FLOAT3 || element.Type == D3DDECLTYPE_FLOAT4);
        colour |= element.Stream == 0 && element.Offset == particle_colour_offset
            && (element.Type == D3DDECLTYPE_D3DCOLOR || element.Type == D3DDECLTYPE_UBYTE4N || element.Type == D3DDECLTYPE_UBYTE4);
    }
    return position && colour;
}

inline bool particle_quad_indices(std::span<const uint16_t> indices, size_t vertices) {
    if (!vertices || vertices % 4 || indices.size() != vertices / 4 * 6) return false;
    for (size_t quad = 0; quad < vertices / 4; ++quad) {
        unsigned mask = 0;
        for (unsigned i = 0; i < 6; ++i) {
            const unsigned value = indices[quad * 6 + i];
            if (value < quad * 4 || value >= quad * 4 + 4) return false;
            mask |= 1u << (value - quad * 4);
        }
        if (mask != 15) return false;
    }
    return true;
}
template<class Query> ParticleVertexStats fog_particle_vertices(std::span<uint8_t> bytes,
    std::span<const uint16_t> indices, ParticleBlend blend, Query&& query) {
    ParticleVertexStats stats;
    if (bytes.empty() || bytes.size() % particle_vertex_stride) return stats;
    const size_t count = bytes.size() / particle_vertex_stride;
    const bool quads = particle_quad_indices(indices, count);
    const unsigned group = quads ? 4 : 1;
    for (size_t vertex = 0; vertex < count; vertex += group) {
        ParticlePoint centre{};
        for (unsigned i = 0; i < group; ++i) {
            ParticlePoint point;
            std::memcpy(point.data(), bytes.data() + (vertex + i) * particle_vertex_stride, sizeof(point));
            for (unsigned axis = 0; axis < 3; ++axis) centre[axis] += point[axis] / group;
        }
        const float transmission = query(centre);
        for (unsigned i = 0; i < group; ++i) {
            auto* colour = bytes.data() + (vertex + i) * particle_vertex_stride + particle_colour_offset;
            uint32_t original; std::memcpy(&original, colour, sizeof(original));
            const auto attenuated = attenuate_particle_colour(original, transmission, blend);
            stats.changed += attenuated != original;
            std::memcpy(colour, &attenuated, sizeof(attenuated));
        }
        if (quads) ++stats.quads; else ++stats.vertices;
    }
    return stats;
}

// Always restore the native binding before falling back from a failed override.
// Draw receives true for the replacement stream, false for the original stream.
template<class Draw> HRESULT draw_particle_stream(IDirect3DDevice9* device,
    IDirect3DVertexBuffer9* replacement, IDirect3DVertexBuffer9* native,
    UINT offset, UINT stride, Draw&& draw, HRESULT& restored) {
    auto result = device->SetStreamSource(0, replacement, 0, stride);
    if (SUCCEEDED(result)) result = draw(true);
    restored = device->SetStreamSource(0, native, offset, stride);
    if (FAILED(restored)) return restored;
    return FAILED(result) ? draw(false) : result;
}

// One reusable dynamic stream replaces the pending particle batch only. Its
// original index buffer, shaders, textures and native blend state are untouched.
struct ParticleVertexBuffer {
    Microsoft::WRL::ComPtr<IDirect3DVertexBuffer9> buffer;
    unsigned capacity = 0;
    std::vector<uint8_t> scratch;
    void reset() { buffer.Reset(); capacity = 0; }
    HRESULT upload(IDirect3DDevice9* device) {
        if (scratch.empty() || scratch.size() > maximum_particle_vertices * particle_vertex_stride) return D3DERR_INVALIDCALL;
        if (!buffer || capacity < scratch.size()) {
            reset(); capacity = std::bit_ceil(unsigned(scratch.size()));
            const auto status = device->CreateVertexBuffer(capacity, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &buffer, nullptr);
            if (FAILED(status)) { reset(); return status; }
        }
        void* destination = nullptr;
        const auto status = buffer->Lock(0, unsigned(scratch.size()), &destination, D3DLOCK_DISCARD);
        if (FAILED(status)) return status;
        std::memcpy(destination, scratch.data(), scratch.size());
        return buffer->Unlock();
    }
};
}
