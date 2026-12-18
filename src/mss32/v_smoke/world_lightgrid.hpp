#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <unordered_map>
#include <vector>

namespace cod2_smoke {
// Existing IBSP-v4 light-grid data: 8-byte packed positions/visibility/color index,
// and 24-byte RGB x 8 directional coefficients. No new bake or game ABI calls.
class WorldLightGrid {
    struct Accumulator { std::array<float, 3> rgb{}; float sun = 0; unsigned count = 0; };
    std::unordered_map<uint64_t, Accumulator> entries;
    float exposure = 1;
    static uint64_t key(int x, int y, int z) {
        return (uint64_t(x) << 26) | (uint64_t(y) << 13) | uint64_t(z);
    }
    const Accumulator* find(int x, int y, int z) const {
        if (x < 0 || x > 8191 || y < 0 || y > 8191 || z < 0 || z > 4095) return nullptr;
        const auto at = entries.find(key(x, y, z));
        return at == entries.end() ? nullptr : &at->second;
    }
public:
    struct Sample { std::array<float, 3> rgb{1, 1, 1}; float sun = 1; bool valid = false; };
    void clear() { entries.clear(); exposure = 1; }
    size_t size() const { return entries.size(); }
    bool load(std::span<const unsigned char> data) {
        clear();
        constexpr size_t header_size = 8 + 39 * 8;
        if (data.size() < header_size || std::memcmp(data.data(), "IBSP", 4)) return false;
        auto u32 = [&](size_t at) { uint32_t v; std::memcpy(&v, data.data() + at, 4); return v; };
        if (u32(4) != 4) return false;
        auto lump = [&](unsigned index, unsigned stride) -> std::span<const unsigned char> {
            const auto size = u32(8 + index * 8), offset = u32(12 + index * 8);
            if (offset < header_size || offset > data.size() || size > data.size() - offset || size % stride) return {};
            return data.subspan(offset, size);
        };
        const auto positions = lump(2, 8), colors = lump(3, 24);
        if (positions.empty() || colors.empty() || positions.size() / 8 > 500000 || colors.size() / 24 > 65535) return false;
        // Colors are heavily deduplicated by the baker. Decode each palette entry
        // once, not 24 pow() calls for every spatial probe.
        std::vector<std::array<float, 3>> palette(colors.size() / 24);
        for (size_t color = 0; color < palette.size(); ++color) for (int channel = 0; channel < 3; ++channel) {
            float mean = 0;
            for (int band = 0; band < 8; ++band)
                mean += std::pow(colors[color * 24 + channel * 8 + band] / 255.f, 2.2f);
            palette[color][channel] = std::pow(mean / 8, 1.f / 2.2f);
        }
        entries.reserve(positions.size() / 8);
        for (size_t at = 0; at < positions.size(); at += 8) {
            uint32_t packed; uint16_t color;
            std::memcpy(&packed, positions.data() + at, 4);
            std::memcpy(&color, positions.data() + at + 6, 2);
            if (color >= colors.size() / 24) { clear(); return false; }
            const auto bits = positions[at + 4];
            const auto x = ((packed >> 19) & 0x1ffc) | ((bits >> 6) & 3);
            const auto y = ((packed >> 8) & 0x1ffc) | ((bits >> 4) & 3);
            const auto z = ((packed & 0x3ff) << 2) | ((bits >> 2) & 3);
            auto& entry = entries[key(x, y, z)];
            // Average directional irradiance in linear light, then return to the
            // gamma-encoded domain used by this renderer. This is ambient lighting,
            // not a reconstruction of the engine's directional normal-map shader.
            for (int channel = 0; channel < 3; ++channel) {
                entry.rgb[channel] += palette[color][channel];
            }
            entry.sun += bits & 1; // TraceOctantSkyVisibility's baked sun-visible bit.
            ++entry.count;
        }
        std::vector<float> all, sunlit;
        all.reserve(entries.size()); sunlit.reserve(entries.size());
        for (auto& [_, entry] : entries) {
            for (auto& color : entry.rgb) color /= entry.count;
            entry.sun /= entry.count;
            const float luminance = entry.rgb[0] * .2126f + entry.rgb[1] * .7152f + entry.rgb[2] * .0722f;
            if (luminance > .001f) {
                all.push_back(luminance);
                if (entry.sun > .5f) sunlit.push_back(luminance);
            }
        }
        auto& reference = sunlit.empty() ? all : sunlit;
        if (!reference.empty()) {
            const auto index = reference.size() * 4 / 5;
            std::nth_element(reference.begin(), reference.begin() + index, reference.end());
            exposure = std::clamp(1.f / std::max(.1f, reference[index]), .5f, 4.f);
        }
        return !entries.empty();
    }

    Sample sample(const float (&world)[3]) const {
        if (entries.empty()) return {};
        float point[3], fraction[3]; int base[3];
        for (int axis = 0; axis < 3; ++axis) {
            if (!std::isfinite(world[axis]) || std::abs(world[axis]) > 131000) return {};
            point[axis] = world[axis] / (axis == 2 ? 64.f : 32.f) + (axis == 2 ? 2048 : 4096);
            base[axis] = int(std::floor(point[axis])); fraction[axis] = point[axis] - base[axis];
        }
        Sample result{{0, 0, 0}, 0, false}; float total = 0;
        for (int z = 0; z < 2; ++z) for (int y = 0; y < 2; ++y) for (int x = 0; x < 2; ++x) {
            const auto* entry = find(base[0] + x, base[1] + y, base[2] + z);
            if (!entry) continue;
            const float weight = (x ? fraction[0] : 1 - fraction[0]) * (y ? fraction[1] : 1 - fraction[1]) * (z ? fraction[2] : 1 - fraction[2]);
            for (int c = 0; c < 3; ++c) result.rgb[c] += entry->rgb[c] * weight;
            result.sun += entry->sun * weight; total += weight;
        }
        // Stock grids are sparse around props. Search a bounded neighbourhood only
        // if none of the interpolation corners exists, then fall back to neutral.
        if (total <= 1e-6f) {
            const Accumulator* nearest = nullptr; float best = 128.f * 128.f;
            for (int z = -1; z <= 2; ++z) for (int y = -3; y <= 3; ++y) for (int x = -3; x <= 3; ++x) {
                const float dx = (base[0] + x - point[0]) * 32, dy = (base[1] + y - point[1]) * 32, dz = (base[2] + z - point[2]) * 64;
                const float distance = dx * dx + dy * dy + dz * dz;
                if (distance >= best) continue;
                if (const auto* entry = find(base[0] + x, base[1] + y, base[2] + z)) { nearest = entry; best = distance; }
            }
            if (!nearest) return {};
            result.rgb = nearest->rgb; result.sun = nearest->sun; total = 1;
        }
        for (auto& color : result.rgb) color = color / total * exposure;
        result.sun /= total; result.valid = true;
        return result;
    }
};

// The RGB factors occupy the same cached texture fetch as smoke self-shadowing.
// Re-query the static world grid only when this cropped volume or strength changes.
struct WorldLightCache {
    std::vector<std::array<uint8_t, 3>> rgb;
    std::array<int, 3> dimensions{};
    std::array<float, 3> origin{}, extent{};
    float strength = -1;
    unsigned builds = 0, missing = 0;
    void clear() { rgb.clear(); strength = -1; }
    bool update(const WorldLightGrid& grid, int w, int h, int d, const float (&lo)[3], const float (&size)[3], float blend) {
        const std::array<int, 3> next{w, h, d};
        if (dimensions == next && strength == blend && std::equal(origin.begin(), origin.end(), lo)
            && std::equal(extent.begin(), extent.end(), size) && !rgb.empty()) return false;
        dimensions = next; strength = blend; std::copy(lo, lo + 3, origin.begin()); std::copy(size, size + 3, extent.begin());
        rgb.resize(size_t(w) * h * d); ++builds; missing = 0;
        for (int z = 0; z < d; ++z) for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const float point[3]{lo[0] + size[0] * (x + .5f) / w, lo[1] + size[1] * (y + .5f) / h, lo[2] + size[2] * (z + .5f) / d};
            auto sample = blend > 0 ? grid.sample(point) : WorldLightGrid::Sample{};
            missing += !sample.valid;
            auto& output = rgb[x + w * (y + size_t(h) * z)];
            for (int c = 0; c < 3; ++c) {
                // Preserve outdoor readability; apply restrained ambient color and
                // coarse baked sun occlusion, with a competitive-friendly floor.
                const float factor = sample.valid ? std::clamp(sample.rgb[c] * (.65f + .35f * sample.sun), .35f, 1.f) : 1.f;
                output[c] = uint8_t(std::lround((1 + (factor - 1) * blend) * 255));
            }
        }
        return true;
    }
};
}
