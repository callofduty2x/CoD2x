#pragma once

#include <string>
#include <string_view>

namespace v_smoke {
inline constexpr char policy_dvar[] = "sv_v_smoke_policy";

// Only the replicated configstring can enable smoke. Reject duplicate and oversized values.
inline std::string policy_from_info(std::string_view info, std::string_view field = policy_dvar) {
    std::string_view result;
    bool found = false;
    if (!info.empty() && info.front() == '\\')
        info.remove_prefix(1);
    while (!info.empty()) {
        const auto split = info.find('\\');
        if (split == std::string_view::npos)
            return {};
        const auto key = info.substr(0, split);
        info.remove_prefix(split + 1);
        const auto next = info.find('\\');
        if (key == field) {
            result = info.substr(0, next);
            if (found || result.size() > 1024)
                return {};
            found = true;
        }
        if (next == std::string_view::npos)
            break;
        info.remove_prefix(next + 1);
    }
    return std::string(result);
}
} // namespace v_smoke
