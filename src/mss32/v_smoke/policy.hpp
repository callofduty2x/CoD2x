#pragma once
#include "../../shared/v_smoke_settings.h"
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <string>
#include <string_view>

namespace cod2_smoke {
inline constexpr char default_policy[] = "v1";

// Width and height scale the horizontal radius and dome height independently.
// A positive bloom_time overrides bloom_rate. Each new cell fills over thicken seconds.
struct Policy {
#define DECLARE_POLICY(name, value, lo, hi) float name = value;
    COD2_SMOKE_POLICY_FIELDS(DECLARE_POLICY)
#undef DECLARE_POLICY
};
struct PolicyField { const char* name; float Policy::*member; float minimum, maximum; };
inline constexpr PolicyField policy_fields[]{
#define DEFINE_POLICY_FIELD(name, value, lo, hi) {#name, &Policy::name, lo, hi},
    COD2_SMOKE_POLICY_FIELDS(DEFINE_POLICY_FIELD)
#undef DEFINE_POLICY_FIELD
};
#undef COD2_SMOKE_POLICY_FIELDS

inline bool parse_policy(std::string_view text, Policy& output) {
    if (text.empty() || text.size() > 1024) return false;
    std::istringstream stream{std::string(text)};
    std::string token;
    if (!(stream >> token) || token != default_policy) return false;
    Policy next;
    bool used[sizeof(policy_fields) / sizeof(policy_fields[0])]{};
    while (stream >> token) {
        const auto separator = token.find('=');
        if (separator == std::string::npos || separator + 1 == token.size()) return false;
        const auto name = token.substr(0, separator), number = token.substr(separator + 1);
        char* end = nullptr; const float value = std::strtof(number.c_str(), &end);
        if (end != number.c_str() + number.size() || !std::isfinite(value)) return false;
        bool found = false;
        for (unsigned i = 0; i < sizeof(used) / sizeof(used[0]); ++i) {
            const auto& field = policy_fields[i];
            if (name != field.name) continue;
            if (used[i] || value < field.minimum || value > field.maximum) return false;
            used[i] = true; found = true; next.*field.member = value; break;
        }
        if (!found) return false;
    }
    if (next.style != 0 && next.style != 1) return false;
    if (next.fade_time >= next.duration || std::floor(next.fx_after_smoke) != next.fx_after_smoke) return false;
    output = next;
    return true;
}

}
