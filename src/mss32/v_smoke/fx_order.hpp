#pragma once
#include <algorithm>
#include <string_view>

namespace cod2_smoke {
// Inspected stock grenadeexp_*, grenade_flash and grenade_smoke EFX shader lists.
// Ground crater decals deliberately do not identify the particle boundary.
inline bool grenade_particle_material(std::string_view material) {
    constexpr std::string_view names[]{
        "gfx_dirtchunks", "gfx_exp_fireball_atlas", "gfx_fire_ball", "gfx_fire_whisp",
        "gfx_mud_splash01", "gfx_mud_splash02",
        "gfx_rockdebri_01", "gfx_rockdebri_02", "gfx_rockdebri_03", "gfx_rockdebri_04",
        "gfx_smokepuff_atlas",
        "gfx_water_splash", "gfx_water_splash_ring", "gfx_water_splash_ring_green", "gfx_whisp_spiral"
    };
    return std::find(std::begin(names), std::end(names), material) != std::end(names);
}
}
