#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace cod2_smoke {
struct PixelRect {
    int left = 0, top = 0, right = 0, bottom = 0;
    int width() const { return right - left; }
    int height() const { return bottom - top; }
    bool operator==(const PixelRect&) const = default;
};
struct ScissorViewport { unsigned x, y, width, height; };
struct ScissorCamera {
    float eye[3], forward[3], right[3], up[3];
    float tan_x, tan_y, near_z;
    // Nonzero when approximate weapon-probe rays can affect pixels outside the
    // world's projected box. Keep the whole weapon silhouette in that case.
    float eye_radius = 0;
};
enum class ScissorReason { projected, disabled, debug, invalid, near_plane, near_eye, offscreen };
inline const char* scissor_reason_name(ScissorReason reason) {
    switch (reason) {
    case ScissorReason::projected: return "projected";
    case ScissorReason::disabled: return "disabled";
    case ScissorReason::debug: return "debug";
    case ScissorReason::near_plane: return "near-plane";
    case ScissorReason::near_eye: return "near-eye";
    case ScissorReason::offscreen: return "offscreen";
    default: return "invalid";
    }
}
struct ScissorPlan {
    PixelRect full, reduced;
    ScissorReason reason = ScissorReason::invalid;
};
inline bool scissor_viewport_valid(const ScissorViewport& viewport, unsigned w, unsigned h) {
    constexpr auto limit = unsigned(std::numeric_limits<int>::max());
    return viewport.width && viewport.height && w && h && w <= limit && h <= limit
        && viewport.x <= limit && viewport.width <= limit - viewport.x
        && viewport.y <= limit && viewport.height <= limit - viewport.y;
}
inline ScissorPlan full_scissors(const ScissorViewport& viewport, unsigned w, unsigned h,
    ScissorReason reason) {
    if (!scissor_viewport_valid(viewport, w, h)) return {};
    return {{int(viewport.x), int(viewport.y), int(viewport.x + viewport.width), int(viewport.y + viewport.height)},
        {0, 0, int(w), int(h)}, reason};
}

// Project the volume corners in game units. Keep the full viewport if the box
// crosses the near plane or projection fails.
inline ScissorPlan projected_scissors(const float (&minimum)[3], const float (&maximum)[3],
    const ScissorCamera& camera, const ScissorViewport& viewport, unsigned reduced_w, unsigned reduced_h) {
    if (!scissor_viewport_valid(viewport, reduced_w, reduced_h)) return {};
    auto result = full_scissors(viewport, reduced_w, reduced_h, ScissorReason::invalid);
    if (!std::isfinite(camera.tan_x) || !std::isfinite(camera.tan_y)
        || camera.tan_x <= 0 || camera.tan_y <= 0 || !std::isfinite(camera.near_z)
        || !std::isfinite(camera.eye_radius) || camera.eye_radius < 0) return result;
    double eye_distance2 = 0;
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(minimum[i]) || !std::isfinite(maximum[i]) || minimum[i] >= maximum[i]
            || !std::isfinite(camera.eye[i]) || !std::isfinite(camera.forward[i])
            || !std::isfinite(camera.right[i]) || !std::isfinite(camera.up[i])) return result;
        const double d = std::max({double(minimum[i]) - camera.eye[i], double(camera.eye[i]) - maximum[i], 0.});
        eye_distance2 += d * d;
    }
    if (eye_distance2 <= double(camera.eye_radius) * camera.eye_radius) {
        result.reason = ScissorReason::near_eye; return result;
    }
    const float* axes[]{camera.forward, camera.right, camera.up};
    for (unsigned a = 0; a < 3; ++a) for (unsigned b = a; b < 3; ++b) {
        double dot = 0;
        for (unsigned i = 0; i < 3; ++i) dot += double(axes[a][i]) * axes[b][i];
        if (std::abs(dot - (a == b ? 1. : 0.)) > .01) return result;
    }
    double lo_x = std::numeric_limits<double>::infinity(), lo_y = lo_x;
    double hi_x = -lo_x, hi_y = hi_x;
    for (unsigned corner = 0; corner < 8; ++corner) {
        double x = 0, y = 0, z = 0;
        for (unsigned i = 0; i < 3; ++i) {
            const double p = ((corner & (1u << i)) ? maximum[i] : minimum[i]) - double(camera.eye[i]);
            x += p * camera.right[i]; y += p * camera.up[i]; z += p * camera.forward[i];
        }
        if (!std::isfinite(z) || z <= std::max(double(camera.near_z), .001)) {
            result.reason = ScissorReason::near_plane; return result;
        }
        const double u = .5 + .5 * x / (z * camera.tan_x), v = .5 - .5 * y / (z * camera.tan_y);
        if (!std::isfinite(u) || !std::isfinite(v)) return result;
        lo_x = std::min(lo_x, u); hi_x = std::max(hi_x, u);
        lo_y = std::min(lo_y, v); hi_y = std::max(hi_y, v);
    }
    // Two reduced texels plus a full pixel conservatively contain the entire
    // four-tap reconstruction fringe, including fractional/odd target sizes.
    const double pad_x = 2. * viewport.width / reduced_w + 1;
    const double pad_y = 2. * viewport.height / reduced_h + 1;
    const auto low = [](double p, double pad, unsigned size) { return int(std::floor(std::clamp(p - pad, 0., double(size)))); };
    const auto high = [](double p, double pad, unsigned size) { return int(std::ceil(std::clamp(p + pad, 0., double(size)))); };
    const PixelRect local{low(lo_x * viewport.width, pad_x, viewport.width), low(lo_y * viewport.height, pad_y, viewport.height),
        high(hi_x * viewport.width, pad_x, viewport.width), high(hi_y * viewport.height, pad_y, viewport.height)};
    if (local.width() <= 0 || local.height() <= 0) {
        result.reason = ScissorReason::offscreen; return result;
    }
    result.full = {int(viewport.x) + local.left, int(viewport.y) + local.top,
        int(viewport.x) + local.right, int(viewport.y) + local.bottom};
    // Every composite tap must be produced this frame. Otherwise a moving box
    // could read stale half targets outside its previous scissor. Scale from the
    // *padded composite rectangle*, then add two more reduced pixels for taps.
    result.reduced = {low(double(local.left) * reduced_w / viewport.width, 2, reduced_w),
        low(double(local.top) * reduced_h / viewport.height, 2, reduced_h),
        high(double(local.right) * reduced_w / viewport.width, 2, reduced_w),
        high(double(local.bottom) * reduced_h / viewport.height, 2, reduced_h)};
    result.reason = ScissorReason::projected;
    return result;
}
}
