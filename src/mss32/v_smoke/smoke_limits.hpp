#pragma once
namespace cod2_smoke {
inline constexpr unsigned weapon_probe_count = 12;
inline constexpr unsigned weapon_probe_texture_width = 16;
inline constexpr unsigned weapon_probe_lines = 3;
inline constexpr unsigned weapon_probe_texture_height = 4;
inline constexpr unsigned smoke_constant_count = 33;
static_assert(weapon_probe_count + 1 <= weapon_probe_texture_width);
static_assert(weapon_probe_lines <= weapon_probe_texture_height);
}
