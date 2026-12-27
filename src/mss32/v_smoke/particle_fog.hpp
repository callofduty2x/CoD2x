#pragma once
#include "volume_prepare.hpp"
#include <array>
#include <span>

namespace cod2_smoke {
using ParticlePoint = std::array<float, 3>;
struct ParticleFogRegion {
    std::shared_ptr<const PreparedVolume> volume;
    float inverse_front = 1.f;

    // Match the shader's inward taper at the probe, without the animated noise.
    float fringe(const float (&uvw)[3], float width) const {
        const float h = uvw[2] * VolumeLayout::vertical_span - VolumeLayout::base_offset;
        const float base = std::clamp(4.f * (1.f + h / VolumeLayout::lower_height), 0.f, 1.f);
        const float taper = base * base * (3.f - 2.f * base);
        if (width <= 0 || !taper) return taper;
        const float x = (uvw[0] - .5f) * 2.5f, y = (uvw[1] - .5f) * 2.5f;
        const float z = VolumeLayout::profile(h);
        const float inward = 1.f - (x*x + y*y + z*z) * inverse_front;
        const float t = std::clamp(inward / width, 0.f, 1.f);
        return taper * std::lerp(1.f, .018f + .982f * t*t*t, std::min(1.f, width * 5.f));
    }
};
struct ParticleFog {
    static constexpr unsigned normal_probes = 12;
    static constexpr int cache_milliseconds = 32;
    static constexpr float position_quantum = 2.f; // game inches, about 5 cm
    static constexpr float camera_jump_units = 32.f;
    static_assert((cache_milliseconds & (cache_milliseconds - 1)) == 0);
    std::vector<ParticleFogRegion> regions;
    ParticlePoint eye{};
    float extinction = .07f, edge_softness = Policy{}.edge_softness;
    unsigned queries = 0, probes = 0, hits = 0;
    struct Interval { float a, b; unsigned count = 1; };
    std::vector<Interval> intervals;
    struct Entry {
        std::array<int, 3> point{};
        unsigned generation = 0;
        int64_t updated = 0, accessed = 0, refresh = 0;
        float from = 1, to = 1;
    };
    std::array<Entry, 8192> cache{}; // Four-way buckets avoid repeated collision misses.
    unsigned generation = 1;
    int64_t time = 0;
    void invalidate() { if (++generation == 0) { for (auto& entry : cache) entry.generation = 0; generation = 1; } }
    void reset() { invalidate(); regions.clear(); }
    void begin(const ParticlePoint& next_eye, int milliseconds) {
        float motion = 0;
        for (unsigned i = 0; i < 3; ++i) motion += (next_eye[i] - eye[i]) * (next_eye[i] - eye[i]);
        // Normal walking shares the 32 ms cache/interpolation; large camera
        // jumps invalidate it immediately rather than carrying a stale ray.
        if (motion > camera_jump_units * camera_jump_units || milliseconds < time) invalidate();
        eye = next_eye; time = milliseconds;
        queries = probes = hits = 0;
    }
    static bool clip(const ParticlePoint& from, const ParticlePoint& delta, const VolumeLayout& box, float& enter, float& leave) {
        enter = 0; leave = 1;
        for (unsigned axis = 0; axis < 3; ++axis) {
            const float lo = box.minimum[axis], hi = lo + box.extent[axis];
            if (std::abs(delta[axis]) < 1e-8f) { if (from[axis] < lo || from[axis] > hi) return false; continue; }
            float a = (lo - from[axis]) / delta[axis], b = (hi - from[axis]) / delta[axis];
            if (a > b) std::swap(a, b);
            enter = std::max(enter, a); leave = std::min(leave, b);
            if (leave <= enter) return false;
        }
        return leave > enter;
    }
    static float saturate(float x) { return std::clamp(x, 0.f, 1.f); }
    float density(const ParticlePoint& point) const {
        float value = 0;
        for (const auto& region : regions) {
            const auto& volume = *region.volume;
            const auto& layout = volume.layout;
            float uvw[3]; bool inside = true;
            for (int i = 0; i < 3; ++i) { uvw[i] = (point[i] - layout.minimum[i]) / layout.extent[i]; inside &= uvw[i] >= 0 && uvw[i] <= 1; }
            if (!inside) continue;
            const float fringe = region.fringe(uvw, fringe_width(edge_softness));
            if (volume.particle_density) {
                value = std::max(value, fringe * volume.particle_density->sample(uvw[0], uvw[1], uvw[2]));
                continue;
            }
            const auto sample = [&](unsigned level) { const auto& mip = (*volume.mips)[std::min(size_t(level), volume.mips->size() - 1)]; return mip.sample(uvw[0], uvw[1], uvw[2]); };
            // Coarse mean-shape approximation to the world shader's body at LOD
            // 1.5. No second procedural-noise evaluation or map bake is needed.
            const float body = saturate((sample(1) + sample(2)) * .75f);
            value = std::max(value, fringe * particle_opacity(body, edge_softness));
        }
        return value;
    }
    float evaluate(const ParticlePoint& point) {
        const ParticlePoint delta{point[0]-eye[0], point[1]-eye[1], point[2]-eye[2]};
        const float length_world = std::sqrt(delta[0]*delta[0] + delta[1]*delta[1] + delta[2]*delta[2]);
        if (length_world < .01f || regions.empty()) return 1;
        intervals.clear();
        intervals.reserve(regions.size());
        for (const auto& region : regions) {
            float a, b;
            if (clip(eye, delta, region.volume->layout, a, b)) intervals.push_back({a, b});
        }
        if (intervals.empty()) return 1; // Includes particles in front of every smoke.
        std::sort(intervals.begin(), intervals.end(), [](const auto& a, const auto& b) { return a.a < b.a; });
        size_t merged = 0;
        for (const auto& interval : intervals) {
            if (merged && interval.a <= intervals[merged - 1].b) intervals[merged - 1].b = std::max(intervals[merged - 1].b, interval.b);
            else intervals[merged++] = interval;
        }
        intervals.resize(merged);
        // Give each disjoint interval at least one probe.
        const unsigned budget = std::max(normal_probes, unsigned(intervals.size()));
        for (unsigned assigned = unsigned(intervals.size()); assigned < budget; ++assigned) {
            auto longest = std::max_element(intervals.begin(), intervals.end(), [](const auto& a, const auto& b) { return (a.b - a.a) / a.count < (b.b - b.a) / b.count; });
            ++longest->count;
        }
        float optical = 0;
        for (const auto& interval : intervals) {
            const float step = (interval.b - interval.a) / interval.count;
            for (unsigned i = 0; i < interval.count; ++i) {
                const float distance = interval.a + (i + .5f) * step;
                const ParticlePoint sample{eye[0]+delta[0]*distance, eye[1]+delta[1]*distance, eye[2]+delta[2]*distance};
                optical += density(sample) * step * length_world * extinction;
                ++probes;
                if (optical > 5.3f) return 0;
            }
        }
        return saturate((std::exp(-optical) - .01f) / .99f);
    }
    float transmission(const ParticlePoint& point) {
        ++queries;
        std::array<int, 3> key{};
        for (unsigned i = 0; i < 3; ++i) {
            if (!std::isfinite(point[i]) || std::abs(point[i]) >= 131000) return 1;
            key[i] = int(std::floor(point[i] / position_quantum));
        }
        const uint32_t hash = uint32_t(key[0]) * 73856093u ^ uint32_t(key[1]) * 19349663u ^ uint32_t(key[2]) * 83492791u;
        const auto bucket = hash % (cache.size() / 4) * 4;
        Entry* selected = nullptr;
        for (unsigned i = 0; i < 4; ++i) {
            auto& candidate = cache[bucket + i];
            if (candidate.generation == generation && candidate.point == key) { selected = &candidate; break; }
            if (!selected || (selected->generation == generation && candidate.generation != generation)
                || ((candidate.generation == generation) == (selected->generation == generation) && candidate.accessed < selected->accessed)) selected = &candidate;
        }
        auto& entry = *selected;
        const bool same = entry.generation == generation && entry.point == key && time >= entry.updated;
        const auto interpolated = [&] { return entry.from + (entry.to - entry.from) * saturate(float(time - entry.updated) / cache_milliseconds); };
        if (same && time < entry.refresh) { ++hits; entry.accessed = time; return interpolated(); }
        const float target = evaluate(point);
        const bool smooth = same && time - entry.accessed < cache_milliseconds * 4;
        const float previous = smooth ? interpolated() : target;
        const int64_t refresh = time + cache_milliseconds - int((uint32_t(time) + hash) & (cache_milliseconds - 1));
        if (smooth && target == entry.to) { entry.accessed = time; entry.refresh = refresh; return previous; }
        entry = {key, generation, time, time, refresh, previous, target};
        return previous;
    }
};

enum class ParticleBlend { alpha, additive, premultiplied };
inline uint32_t attenuate_particle_colour(uint32_t colour, float transmission, ParticleBlend blend) {
    const float value = ParticleFog::saturate(transmission);
    uint32_t result = 0;
    for (unsigned component = 0; component < 4; ++component) {
        const bool scale = blend == ParticleBlend::premultiplied || (blend == ParticleBlend::alpha ? component == 3 : component != 3);
        const auto original = (colour >> (component * 8)) & 255u;
        const auto changed = scale ? unsigned(std::lround(original * value)) : original;
        result |= changed << (component * 8);
    }
    return result;
}
}
