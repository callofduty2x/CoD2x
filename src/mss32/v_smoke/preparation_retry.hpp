#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>

namespace cod2_smoke {
struct PreparationRetry {
    unsigned failures = 0;
    uint64_t retry_after = 0;
    bool ready(uint64_t now) const { return now >= retry_after; }
    void succeeded() { failures = 0; retry_after = 0; }
    void failed(uint64_t now) {
        if (failures < std::numeric_limits<unsigned>::max()) ++failures;
        const uint64_t delay = std::min(uint64_t(2000), uint64_t(100) << std::min(failures - 1, 5u));
        retry_after = now + delay;
    }
};
}
