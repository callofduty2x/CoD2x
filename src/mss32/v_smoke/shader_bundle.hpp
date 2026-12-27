#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>
#include "smoke_limits.hpp"

namespace cod2_smoke {
inline uint64_t hash_bytes(const void* bytes, size_t size, uint64_t value = 14695981039346656037ull) {
    const auto* input = static_cast<const unsigned char*>(bytes);
    for (size_t i = 0; i < size; ++i) { value ^= input[i]; value *= 1099511628211ull; }
    return value;
}
inline constexpr std::array<const char*, 12> shader_entries{
    "main", "composite", "main_cached", "composite_cached", "weapon_mask", "weapon_probe", "weapon_integrate", "merge_depth", "composite_cached_fast",
    "group_main", "group_main_cached", "group_weapon_probe"};
inline constexpr uint32_t shader_bundle_magic = 0x42535350, shader_bundle_version = 3;
inline constexpr uint32_t shader_variant_count = uint32_t(shader_entries.size()) * 4; // Two styles, each with and without lighting.
inline constexpr uint32_t maximum_shader_bytes = 1024 * 1024;
#pragma pack(push, 1)
struct ShaderBundleHeader { uint32_t magic, version; uint64_t interface_hash; uint32_t count; };
struct ShaderBundleRecord { char entry[32]{}; uint32_t shadow{}, wisps{}, profile{}, size{}; uint64_t payload_hash{}; };
#pragma pack(pop)
inline uint64_t shader_interface_hash() {
    const uint32_t values[]{shader_bundle_version, weapon_probe_count, weapon_probe_texture_width, weapon_probe_lines,
        weapon_probe_texture_height, smoke_constant_count};
    return hash_bytes(values, sizeof(values));
}
inline int shader_variant(std::string_view entry, bool shadow, bool wisps) {
    for (size_t i = 0; i < shader_entries.size(); ++i)
        if (entry == shader_entries[i]) return int(i + (unsigned(shadow) + 2 * unsigned(wisps)) * shader_entries.size());
    return -1;
}
inline bool load_shader_bundle(std::span<const uint8_t> bytes, std::string_view entry, bool shadow, bool wisps,
    std::vector<uint8_t>& output) {
    output.clear();
    constexpr size_t maximum_bundle = sizeof(ShaderBundleHeader) + shader_variant_count * (sizeof(ShaderBundleRecord) + maximum_shader_bytes);
    if (bytes.size() < sizeof(ShaderBundleHeader) || bytes.size() > maximum_bundle) return false;
    ShaderBundleHeader header{}; std::memcpy(&header, bytes.data(), sizeof(header));
    if (header.magic != shader_bundle_magic || header.version != shader_bundle_version
        || header.interface_hash != shader_interface_hash() || header.count != shader_variant_count) return false;
    const int wanted = shader_variant(entry, shadow, wisps);
    if (wanted < 0) return false;
    std::array<bool, shader_variant_count> seen{};
    size_t cursor = sizeof(header), selected = 0, selected_size = 0;
    for (unsigned i = 0; i < header.count; ++i) {
        if (bytes.size() - cursor < sizeof(ShaderBundleRecord)) return false;
        ShaderBundleRecord record{}; std::memcpy(&record, bytes.data() + cursor, sizeof(record)); cursor += sizeof(record);
        const auto* end = static_cast<const char*>(std::memchr(record.entry, 0, sizeof(record.entry)));
        if (!end || record.shadow > 1 || record.wisps > 1 || record.size < 8 || record.size > maximum_shader_bytes
            || record.size % 4 || record.size > bytes.size() - cursor) return false;
        const std::string_view name(record.entry, size_t(end - record.entry));
        const int variant = shader_variant(name, record.shadow != 0, record.wisps != 0);
        if (variant < 0 || seen[size_t(variant)]) return false;
        seen[size_t(variant)] = true;
        const uint32_t profile = name == "weapon_mask" ? 0xffff0200u : 0xffff0300u;
        uint32_t first = 0, last = 0;
        std::memcpy(&first, bytes.data() + cursor, 4); std::memcpy(&last, bytes.data() + cursor + record.size - 4, 4);
        if (record.profile != profile || first != profile || last != 0xffff
            || record.payload_hash != hash_bytes(bytes.data() + cursor, record.size)) return false;
        if (variant == wanted) { selected = cursor; selected_size = record.size; }
        cursor += record.size;
    }
    if (cursor != bytes.size() || !selected_size) return false;
    output.assign(bytes.begin() + selected, bytes.begin() + selected + selected_size);
    return true;
}
}
