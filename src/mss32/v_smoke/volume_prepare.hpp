#pragma once
#include "policy.hpp"
#include "world_lightgrid.hpp"
#include "light_cache.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <condition_variable>
#include <climits>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

namespace cod2_smoke {
constexpr int shadow_update_ticks = 8; // 125 ms at 64 Hz; density is prepared independently.
struct VolumeLayout {
    // Eight extra slices keep the original upper dome's spacing and filter padding.
    static constexpr float lower_height = .5f, vertical_span = 2.f, base_offset = .7f;
    static constexpr float profile(float h) {
        return h < 0 ? h / lower_height : h * (.65f + .35f * h);
    }
    int dims[3]{32, 32, 40};
    float minimum[3]{}, extent[3]{};
    bool operator==(const VolumeLayout& other) const {
        return std::equal(dims, dims + 3, other.dims) && std::equal(minimum, minimum + 3, other.minimum)
            && std::equal(extent, extent + 3, other.extent);
    }
    size_t cells() const { return size_t(dims[0]) * dims[1] * dims[2]; }
};
// Each detonation owns a fixed grid in game units. Anchoring the grid at spawn
// keeps the noise and lighting stable as the cloud grows.
struct LocalCloud {
    VolumeLayout layout;
    float origin[3]{}, radius = 0, height = 0;
    float bloom = 0, thicken = 0, duration = 0, fade = 0;
    int start = 0;

    LocalCloud() = default;
    LocalCloud(const float* point, int time, const Policy& policy) : start(time) {
        std::copy_n(point, 3, origin);
        radius = 4.5f * policy.width / .0254f;
        height = 5.2f * policy.height / .0254f;
        // Preserve the bloom rate in nominal 50 cm cells per second.
        const float cells = 3.141593f * .72f * std::pow(9.9f * policy.width, 2.f) * 7.2f * policy.height;
        bloom = policy.bloom_time > 0 ? policy.bloom_time : cells / policy.bloom_rate;
        thicken = policy.thicken;
        duration = policy.duration;
        fade = policy.fade_time;
        for (int i = 0; i < 3; ++i) {
            layout.extent[i] = i == 2 ? height * VolumeLayout::vertical_span : radius * 2.5f;
            layout.minimum[i] = origin[i] - (i == 2 ? height * VolumeLayout::base_offset : layout.extent[i] * .5f);
        }
    }
    float age(int time) const { return float(int64_t(time) - start) * .001f; }
    // A mature cloud only needs shader animation until it starts to fade.
    float phase(int time) const {
        const float t = std::max(0.f, age(time));
        return t < duration - fade ? std::min(t, bloom + thicken) : t;
    }
};
// The bloom front advances in squared radius. Keep a dense seed as it starts.
inline float inverse_front(const LocalCloud& cloud, float age) {
    return age >= cloud.bloom ? 1.f : cloud.bloom / std::max(age, .08f * cloud.bloom);
}
inline float fringe_width(float softness) {
    return std::max(0.f, (softness - .4f) * 2.1f);
}
struct VolumeEnvironment {
    WorldLightGrid lightgrid;
};
struct VolumeLook {
    float extinction = 0, grid_strength = 0;
    bool shadow = false;
    float sun[3]{};
    float particle_edge = 0; // Zero disables the optional CPU particle-opacity cache.
    bool operator==(const VolumeLook& other) const {
        return extinction == other.extinction && grid_strength == other.grid_strength
            && shadow == other.shadow && particle_edge == other.particle_edge && std::equal(sun, sun + 3, other.sun);
    }
};
struct VolumeSnapshot {
    std::shared_ptr<const VolumeEnvironment> environment;
    VolumeLayout layout;
    VolumeLook look;
    uint64_t revision = 0;
    int tick = 0;
    LocalCloud cloud;
    float age = 0;
};
inline std::vector<uint8_t> prepare_density(const VolumeSnapshot& input) {
    const auto& c = input.cloud;
    const auto& grid = c.layout;
    std::vector<uint8_t> pixels(grid.cells());
    const float fade = c.fade > 0 ? std::clamp((c.duration - input.age) / c.fade, 0.f, 1.f) : 1.f;
    // The lower ellipsoid fills downwards on the same bloom clock as the upper dome.
    size_t index = 0;
    for (int z = 0; z < grid.dims[2]; ++z) {
        const float h = (z + .5f) / grid.dims[2] * grid.vertical_span - grid.base_offset;
        const float dz = grid.profile(h);
        for (int y = 0; y < grid.dims[1]; ++y) {
            const float dy = ((y + .5f) / grid.dims[1] - .5f) * 2.5f;
            for (int x = 0; x < grid.dims[0]; ++x, ++index) {
                const float dx = ((x + .5f) / grid.dims[0] - .5f) * 2.5f;
                const float r2 = dx*dx + dy*dy + dz*dz;
                if (r2 >= 1.f) continue;
                // Grow the footprint at a steady rate through bloom.
                const float arrival = c.bloom * r2;
                const float body = std::clamp((input.age - arrival) / c.thicken, 0.f, 1.f);
                pixels[index] = uint8_t(std::lround(200.f * body * fade));
            }
        }
    }
    return pixels;
}
// Approximate the shader's smooth fringe for particles without sampling the animated noise.
inline float particle_opacity(float body, float softness) {
    const float t = std::clamp(((body - .5f) * 4 + softness) / (2.5f * softness), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}
using DensityMip = promod_smoke::cod4::DensityMip;
struct PreparedVolume {
    VolumeLayout layout;
    VolumeLook look;
    uint64_t revision = 0;
    int tick = 0, shadow_tick = 0;
    bool lighting_stale = false;
    std::shared_ptr<const std::vector<DensityMip>> mips;
    std::shared_ptr<const DensityMip> particle_density;
    std::shared_ptr<const std::vector<uint8_t>> light; // BGRA, same cached texture fetch as before.
    WorldLightCache world_cache;
};
inline std::shared_ptr<PreparedVolume> prepare_volume(const VolumeSnapshot& input,
    const std::shared_ptr<const PreparedVolume>& previous) {
    auto result = std::make_shared<PreparedVolume>();
    result->layout = input.layout; result->look = input.look; result->revision = input.revision; result->tick = input.tick;
    const bool same_layout = previous && previous->layout == input.layout;
    const bool same_look = previous && previous->look == input.look;
    auto pixels = prepare_density(input);
    const bool changed = !same_layout || pixels != previous->mips->front().pixels;
    if (!changed) result->mips = previous->mips;
    else {
        auto mips = std::make_shared<std::vector<DensityMip>>();
        mips->push_back({input.layout.dims[0], input.layout.dims[1], input.layout.dims[2], std::move(pixels)});
        while (mips->back().w > 1 || mips->back().h > 1 || mips->back().d > 1) mips->push_back(mips->back().reduced());
        result->mips = std::move(mips);
    }
    const bool needs_light = input.look.shadow || input.look.grid_strength > 0;
    if (input.look.particle_edge > 0) {
        if (!changed && previous && previous->particle_density && previous->look.particle_edge == input.look.particle_edge)
            result->particle_density = previous->particle_density;
        else {
            auto opacity = std::make_shared<DensityMip>((*result->mips)[std::min(size_t(1), result->mips->size() - 1)]);
            const auto& coarse = (*result->mips)[std::min(size_t(2), result->mips->size() - 1)];
            for (int z = 0; z < opacity->d; ++z) for (int y = 0; y < opacity->h; ++y) for (int x = 0; x < opacity->w; ++x) {
                const auto i = x + opacity->w * (y + size_t(opacity->h) * z);
                const float density = .5f * (opacity->pixels[i] / 255.f + coarse.sample((x + .5f)/opacity->w, (y + .5f)/opacity->h, (z + .5f)/opacity->d));
                const float body = std::clamp(density * 1.5f, 0.f, 1.f);
                opacity->pixels[i] = uint8_t(std::lround(particle_opacity(body, input.look.particle_edge) * 255));
            }
            result->particle_density = std::move(opacity);
        }
    }
    const bool relight = needs_light && (!same_layout || !same_look || !previous->light
        || ((changed || previous->lighting_stale) && input.tick - previous->shadow_tick >= shadow_update_ticks));
    if (previous) result->world_cache = previous->world_cache;
    if (relight) {
        const auto& layout = input.layout;
        const auto& density = (*result->mips)[std::min(size_t(2), result->mips->size() - 1)];
        auto light = input.look.shadow
            ? promod_smoke::cod4::bake_light_cache(density, layout.dims, layout.extent, input.look.sun, input.look.extinction)
            : DensityMip{std::max(1, layout.dims[0] / 4), std::max(1, layout.dims[1] / 4), std::max(1, layout.dims[2] / 4), {}};
        if (light.pixels.empty()) light.pixels.assign(size_t(light.w) * light.h * light.d, 255);
        result->world_cache.update(input.environment->lightgrid, light.w, light.h, light.d, layout.minimum, layout.extent, input.look.grid_strength);
        auto bgra = std::make_shared<std::vector<uint8_t>>(light.pixels.size() * 4);
        for (size_t i = 0; i < light.pixels.size(); ++i) {
            const auto& rgb = result->world_cache.rgb[i];
            (*bgra)[i * 4] = rgb[2]; (*bgra)[i * 4 + 1] = rgb[1]; (*bgra)[i * 4 + 2] = rgb[0]; (*bgra)[i * 4 + 3] = light.pixels[i];
        }
        result->light = std::move(bgra); result->shadow_tick = input.tick;
    } else if (needs_light) {
        result->light = previous->light; result->shadow_tick = previous->shadow_tick;
        result->lighting_stale = changed || previous->lighting_stale;
    }
    return result;
}

struct VolumeJob {
    VolumeSnapshot input;
    std::shared_ptr<const PreparedVolume> previous;
    std::atomic<bool> cancelled{false}, done{false};
    std::shared_ptr<PreparedVolume> result;
    bool failed = false;
};
// One CPU worker, at most four waiting jobs, one outstanding job per grenade. No D3D/engine calls.
class VolumeWorker {
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::shared_ptr<VolumeJob>> queue;
    bool stopping = false;
    std::thread thread;
    void run() {
        for (;;) {
            std::shared_ptr<VolumeJob> job;
            { std::unique_lock lock(mutex); wake.wait(lock, [&] { return stopping || !queue.empty(); });
                if (stopping) return;
                job = std::move(queue.front()); queue.pop_front(); }
            if (!job->cancelled.load()) {
                try { job->result = prepare_volume(job->input, job->previous); }
                catch (...) { job->failed = true; }
            }
            job->input = {}; job->previous.reset();
            job->done.store(true, std::memory_order_release);
        }
    }
public:
    VolumeWorker() : thread([this] { run(); }) {}
    ~VolumeWorker() {
        { std::lock_guard lock(mutex); stopping = true; queue.clear(); }
        wake.notify_one(); thread.join();
    }
    bool available() {
        std::lock_guard lock(mutex);
        std::erase_if(queue, [](const auto& item) { return item->cancelled.load(); });
        return !stopping && queue.size() < 4;
    }
    bool submit(const std::shared_ptr<VolumeJob>& job) {
        std::lock_guard lock(mutex);
        std::erase_if(queue, [](const auto& item) { return item->cancelled.load(); });
        if (stopping || queue.size() >= 4) return false;
        queue.push_back(job); wake.notify_one(); return true;
    }
};
}
