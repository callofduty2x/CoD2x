#pragma once
#include <bitset>
#include <cmath>

namespace cod2_smoke {
// Append auto so the three archived manual enum indices keep their meaning.
constexpr int auto_resolution_index = 3;
constexpr unsigned resolution_divisor(int index) {
    return index >= 0 && index < auto_resolution_index ? 1u << index : 0u;
}
constexpr const char* resolution_name(unsigned divisor) {
    return divisor == 1 ? "full" : divisor == 4 ? "quarter" : divisor == 2 ? "half" : "none";
}
constexpr unsigned reduced_dimension(unsigned full, unsigned divisor) {
    return (full + divisor - 1) / divisor;
}

// Estimate the union of the growing domes with a sparse grid of view rays.
// The padded scissor box can fill the screen even when most of it is empty.
struct SmokeCoverage {
    static constexpr int columns = 16, rows = 10;
    std::bitset<columns * rows> hits;

    template<class View, class Cloud>
    void add(const View& view, const Cloud& cloud) {
        const float age = cloud.phase(view.time);
        if (age <= 0 || cloud.radius <= 0 || cloud.height <= 0) return;
        const float growth = age < cloud.bloom ? std::sqrt(age / cloud.bloom) : 1.f;
        const float radius = cloud.radius * growth;
        const float top = cloud.height * growth, bottom = top * cloud.layout.lower_height;
        // Scale Z so the ellipsoid becomes a sphere, including its lower lobe.
        const float scale = 2 * radius / (top + bottom);
        const float x = cloud.origin[0] - view.eye[0], y = cloud.origin[1] - view.eye[1];
        const float z = (cloud.origin[2] - view.eye[2] + (top - bottom) * .5f) * scale;
        const float outside = x*x + y*y + z*z - radius*radius;
        if (outside <= 0) { hits.set(); return; }
        for (int row = 0; row < rows; ++row) {
            const float v = ((2.f * row + 1) / rows - 1) * view.tan_y;
            for (int col = 0; col < columns; ++col) {
                const int index = row * columns + col;
                if (hits[index]) continue;
                const float u = ((2.f * col + 1) / columns - 1) * view.tan_x;
                const auto ray = [&](int i) { return view.axis[0][i] - u * view.axis[1][i] + v * view.axis[2][i]; };
                const float dx = ray(0), dy = ray(1), dz = ray(2) * scale;
                const float dot = x*dx + y*dy + z*dz;
                if (dot > 0 && dot*dot >= outside * (dx*dx + dy*dy + dz*dz)) hits.set(index);
            }
        }
    }

    bool quarter(bool previous) const {
        // Enter at 55% and leave below 40% to avoid toggling during small movements.
        return hits.count() * 100 >= hits.size() * (previous ? 40 : 55);
    }
};

template<class View, class Group>
unsigned group_resolution(unsigned requested, const View& view, const Group& group) {
    SmokeCoverage coverage;
    bool previous = false;
    if (!requested) {
        for (unsigned i = 0; i < group.count; ++i) {
            const auto& slot = *group.members[i];
            previous |= slot.auto_quarter;
            if (!coverage.hits.all()) coverage.add(view, slot.cloud);
        }
    }
    // Keep history on the grenades so sorting, regrouping and expiry of the
    // oldest member do not transfer another group's choice to this one.
    const bool quarter = !requested && coverage.quarter(previous);
    for (unsigned i = 0; i < group.count; ++i) group.members[i]->auto_quarter = quarter;
    return requested ? requested : quarter ? 4u : 2u;
}
}
