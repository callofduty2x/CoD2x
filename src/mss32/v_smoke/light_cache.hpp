#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace promod_smoke::cod4
{
    struct DensityMip
    {
        int w, h, d;
        std::vector<uint8_t> pixels;
        DensityMip reduced() const
        {
            DensityMip next{std::max(1, w / 2), std::max(1, h / 2), std::max(1, d / 2), {}};
            next.pixels.resize(size_t(next.w) * next.h * next.d);
            for (int z = 0; z < next.d; ++z) for (int y = 0; y < next.h; ++y) for (int x = 0; x < next.w; ++x)
            {
                unsigned sum = 0;
                for (int dz = 0; dz < 2; ++dz) for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx)
                    sum += pixels[std::min(w - 1, 2 * x + dx) + w * (std::min(h - 1, 2 * y + dy) + size_t(h) * std::min(d - 1, 2 * z + dz))];
                next.pixels[x + next.w * (y + size_t(next.h) * z)] = static_cast<uint8_t>(sum / 8);
            }
            return next;
        }
        float sample(float u, float v, float t) const
        {
            if (u < 0 || v < 0 || t < 0 || u > 1 || v > 1 || t > 1) return 0;
            const float p[3]{u * w - .5f, v * h - .5f, t * d - .5f};
            int i[3]; float f[3];
            for (int a = 0; a < 3; ++a) { i[a] = int(std::floor(p[a])); f[a] = p[a] - i[a]; }
            float value = 0;
            for (int dz = 0; dz < 2; ++dz) for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx)
                value += pixels[std::clamp(i[0] + dx, 0, w - 1) + w * (std::clamp(i[1] + dy, 0, h - 1) + size_t(h) * std::clamp(i[2] + dz, 0, d - 1))]
                    * (dx ? f[0] : 1 - f[0]) * (dy ? f[1] : 1 - f[1]) * (dz ? f[2] : 1 - f[2]);
            return value / 255.f;
        }
    };

    inline DensityMip bake_light_cache(const DensityMip& density, const int (&dims)[3],
        const float (&extent)[3], const float (&sun)[3], float extinction)
    {
        // The input is already blurred over several field cells; a two-metre
        // cache preserves that soft lighting without rebuilding 1 m probes.
        DensityMip result{std::max(1, dims[0] / 4), std::max(1, dims[1] / 4), std::max(1, dims[2] / 4), {}};
        result.pixels.resize(size_t(result.w) * result.h * result.d);
        for (int z = 0; z < result.d; ++z) for (int y = 0; y < result.h; ++y) for (int x = 0; x < result.w; ++x)
        {
            const float uvw[3]{(x + .5f) / result.w, (y + .5f) / result.h, (z + .5f) / result.d};
            float optical = 0, previous = 0;
            for (int k = 1; k <= 8; ++k)
            {
                const float distance = 160.f * k * k / 64;
                const float value = std::clamp(density.sample(uvw[0] + sun[0] * distance / extent[0],
                    uvw[1] + sun[1] * distance / extent[1], uvw[2] + sun[2] * distance / extent[2]) * 1.5f, 0.f, 1.f);
                optical += value * (distance - previous);
                previous = distance;
            }
            result.pixels[x + result.w * (y + size_t(result.h) * z)] = static_cast<uint8_t>(std::lround(std::exp(-optical * extinction) * 255));
        }
        return result;
    }
}
