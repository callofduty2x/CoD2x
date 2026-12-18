#pragma once
#include <string_view>

namespace promod_smoke::cod4
{
    inline unsigned resolution_divisor(std::string_view value)
    {
        if (value == "full" || value == "1") return 1;
        if (value == "half" || value == "2") return 2;
        if (value == "quarter" || value == "4") return 4;
        return 0;
    }
    inline const char* resolution_name(unsigned divisor)
    {
        return divisor == 1 ? "full" : divisor == 4 ? "quarter" : "half";
    }
    inline unsigned reduced_dimension(unsigned full, unsigned divisor)
    {
        return (full + divisor - 1) / divisor;
    }
}
