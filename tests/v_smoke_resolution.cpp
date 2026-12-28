// g++ -std=c++20 tests/v_smoke_resolution.cpp -o build/v_smoke_resolution
#include "../src/mss32/v_smoke/resolution.hpp"
#include "../src/mss32/v_smoke/cloud_group.hpp"
#include "../src/mss32/v_smoke/volume_prepare.hpp"
#include <cassert>

using namespace cod2_smoke;

struct View {
    int time = 20000;
    float eye[3]{0, 0, 80};
    float axis[3][3]{{1,0,0},{0,1,0},{0,0,1}};
    float tan_x = 1, tan_y = .5625f;
};
struct Slot {
    LocalCloud cloud;
    mutable bool auto_quarter = false;
    Slot(float x, float y = 0) {
        const float p[]{x, y, 0};
        cloud = LocalCloud(p, 0, Policy{});
    }
};

int main() {
    static_assert(resolution_divisor(0) == 1 && resolution_divisor(1) == 2 && resolution_divisor(2) == 4);
    static_assert(resolution_divisor(auto_resolution_index) == 0);
    static_assert(reduced_dimension(1441, 2) == 721 && reduced_dimension(1441, 4) == 361);
    SmokeCoverage coverage;
    for (unsigned n = 0; n <= coverage.hits.size(); ++n) {
        if (n) coverage.hits.set(n - 1);
        assert(coverage.quarter(false) == (100 * n >= 55 * coverage.hits.size()));
        assert(coverage.quarter(true) == (100 * n >= 40 * coverage.hits.size()));
    }

    View view;
    Slot close(350), far(1500), behind(-500), side(500, 1500);
    CloudGroup<Slot> a, b;
    a.add(&close); b.add(&far);
    assert(group_resolution(0, view, a) == 4);
    assert(group_resolution(0, view, b) == 2);
    assert(close.auto_quarter && !far.auto_quarter);
    for (unsigned fixed : {1u, 2u, 4u}) {
        assert(group_resolution(fixed, view, a) == fixed);
        assert(group_resolution(fixed, view, b) == fixed);
    }
    assert(!close.auto_quarter && !far.auto_quarter);
    view.time = 100;
    assert(group_resolution(0, view, a) == 2); // A new cloud has barely started to expand.
    view.time = 20000;
    SmokeCoverage invisible;
    invisible.add(view, behind.cloud); invisible.add(view, side.cloud);
    assert(invisible.hits.none());
    view.eye[0] = 350;
    assert(group_resolution(0, view, a) == 4); // Inside the cloud.

    // Approach and retreat across a stable overlap. Count each covered ray once.
    Slot left(0, -150), right(0, 150);
    CloudGroup<Slot> pair;
    pair.add(&left); pair.add(&right);
    view.eye[0] = -850;
    assert(group_resolution(0, view, pair) == 2);
    SmokeCoverage overlap;
    overlap.add(view, left.cloud);
    const auto once = overlap.hits;
    overlap.add(view, left.cloud);
    assert(once.any() && once == overlap.hits);
    overlap.add(view, right.cloud);
    assert(overlap.hits.count() > once.count());
    int enter = 0, leave = 0;
    for (int distance = 850; distance >= 350; --distance) {
        view.eye[0] = -float(distance);
        const unsigned divisor = group_resolution(0, view, pair);
        if (divisor == 4 && !enter) enter = distance;
        assert(divisor == (enter ? 4u : 2u));
    }
    assert(enter && left.auto_quarter && right.auto_quarter);
    for (int distance = 350; distance <= 850; ++distance) {
        view.eye[0] = -float(distance);
        const unsigned divisor = group_resolution(0, view, pair);
        if (divisor == 2 && !leave) leave = distance;
        assert(divisor == (leave ? 2u : 4u));
    }
    assert(leave > enter);
}
