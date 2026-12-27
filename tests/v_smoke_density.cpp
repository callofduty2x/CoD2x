// g++ -std=c++20 tests/v_smoke_density.cpp -o build/v_smoke_density
#include "../src/mss32/v_smoke/particle_fog.hpp"
#include <cassert>

int main() {
    using namespace cod2_smoke;
    Policy policy;
    policy.bloom_time = 10;
    const float point[]{4, 8, 136};
    VolumeSnapshot input;
    const auto& c = input.cloud = LocalCloud(point, 0, policy);
    const auto& box = input.layout = c.layout;
    assert(std::abs((box.minimum[2] + box.extent[2] - point[2]) / c.height - 1.3f) < 1e-5f);
    assert(VolumeLayout::profile(-.5f) == -1 && VolumeLayout::profile(1) == 1);
    const auto sample = [&](float age, float x, float h) {
        input.age = age;
        const DensityMip density{box.dims[0], box.dims[1], box.dims[2], prepare_density(input)};
        return density.sample(.5f + x / 2.5f, .5f, (h + box.base_offset) / box.vertical_span);
    };
    const float mature = c.bloom + c.thicken;
    assert(sample(2, 0, -.35f) == 0);
    assert(sample(mature, 0, -.35f) > .7f);
    assert(sample(mature, .85f, -.35f) == 0); // rounded lower boundary
    assert(sample(mature, 0, -.56f) == 0);
    assert(sample(mature, 0, .9f) > .7f);
    assert(sample(c.duration, 0, -.35f) == 0);
    ParticleFogRegion region{};
    const float below[]{.5f, .5f, (.7f - .55f) / 2.f};
    assert(region.fringe(below, 0) == 0 && region.fringe(below, .42f) == 0);
    input.cloud.layout.dims[2] = 32;
    input.layout = input.cloud.layout;
    assert(sample(mature, 0, -.35f) > .7f);
    assert(sample(mature, 0, -.56f) == 0);
}
