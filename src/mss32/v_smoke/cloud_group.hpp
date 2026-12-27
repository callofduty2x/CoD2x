#pragma once
#include <algorithm>
#include <array>
#include <vector>

namespace cod2_smoke {
// SM3 has room for four density/light pairs alongside the scene and noise textures.
template<class Volume> struct CloudGroup {
    std::array<const Volume*, 4> members{};
    unsigned count = 0;
    float minimum[3]{}, maximum[3]{};

    void add(const Volume* slot) {
        const auto& box = slot->cloud.layout;
        for (int i = 0; i < 3; ++i) {
            const float lo = box.minimum[i], hi = lo + box.extent[i];
            minimum[i] = count ? std::min(minimum[i], lo) : lo;
            maximum[i] = count ? std::max(maximum[i], hi) : hi;
        }
        members[count++] = slot;
    }

    bool overlaps(const Volume* slot) const {
        const auto& box = slot->cloud.layout;
        for (unsigned n = 0; n < count; ++n) {
            const auto& other = members[n]->cloud.layout;
            bool intersects = true;
            for (int i = 0; i < 3; ++i)
                if (box.minimum[i] >= other.minimum[i] + other.extent[i]
                    || other.minimum[i] >= box.minimum[i] + box.extent[i]) intersects = false;
            if (intersects) return true;
        }
        return false;
    }

    float distance_squared(const float* eye) const {
        float total = 0;
        for (int i = 0; i < 3; ++i) {
            const float d = eye[i] - std::clamp(eye[i], minimum[i], maximum[i]);
            total += d * d;
        }
        return total;
    }
};

// Keep membership independent of camera direction and preserve spawn order on ties.
template<class Volume>
std::vector<CloudGroup<Volume>> group_clouds(std::vector<const Volume*> slots, const float* eye, bool merge) {
    std::vector<CloudGroup<Volume>> groups;
    for (auto& seed : slots) {
        if (!seed) continue;
        auto& group = groups.emplace_back();
        group.add(seed);
        seed = nullptr;
        while (merge && group.count < group.members.size()) {
            auto next = std::find_if(slots.begin(), slots.end(), [&](auto* s) { return s && group.overlaps(s); });
            if (next == slots.end()) break;
            group.add(*next);
            *next = nullptr;
        }
    }
    std::stable_sort(groups.begin(), groups.end(), [eye](const auto& a, const auto& b) {
        return a.distance_squared(eye) > b.distance_squared(eye);
    });
    return groups;
}
}
