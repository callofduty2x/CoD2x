// g++ -std=c++20 tests/v_smoke_groups.cpp -o build/v_smoke_groups
#include "../src/mss32/v_smoke/cloud_group.hpp"
#include <cassert>

struct Slot {
    struct {
        struct {
            float minimum[3]{}, extent[3]{10, 10, 10};
        } layout;
    } cloud;
    Slot(float x, float y = 0) {
        cloud.layout.minimum[0] = x;
        cloud.layout.minimum[1] = y;
    }
};

int main() {
    const float eye[3]{0, 0, 0};
    Slot left(-8), right(8), bridge(0), far(50), behind(0, -50);
    using cod2_smoke::group_clouds;
    // The third grenade joins two earlier ones across the old angular sort boundary.
    auto groups = group_clouds<Slot>({&left, &right, &bridge, &far, &behind}, eye, true);
    assert(groups.size() == 3);
    assert(groups[0].members[0] == &far && groups[1].members[0] == &behind);
    assert(groups[2].count == 3 && groups[2].minimum[0] == -8 && groups[2].maximum[0] == 18);
    assert(groups[2].distance_squared(eye) == 0);

    Slot a(1), b(2), c(3), d(4), e(5);
    groups = group_clouds<Slot>({&a, &b, &c, &d, &e}, eye, true);
    assert(groups.size() == 2);
    for (auto* slot : {&a, &b, &c, &d, &e}) {
        int seen = 0;
        for (const auto& group : groups)
            seen += std::count(group.members.begin(), group.members.end(), slot);
        assert(seen == 1);
    }
    groups = group_clouds<Slot>({&a, &b, &c}, eye, false);
    assert(groups.size() == 3 && groups[0].members[0] == &c);
    assert(group_clouds<Slot>({}, eye, true).empty());
}
