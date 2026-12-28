// Rebuild the embedded shader bundle from the repository root on Windows.
// g++ -std=c++20 tools/smoke_shaders.cpp -ld3dcompiler -o build/smoke_shaders.exe
// build/smoke_shaders.exe src/mss32/v_smoke/smoke_cod2.hlsl src/embedded/smoke.shaders
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <fstream>
#include <sstream>
#include <string>
#include "../src/mss32/v_smoke/shader_bundle.hpp"

static HRESULT compile(const char* path, const char* entry, bool shadow, bool wisps, ID3DBlob** code, ID3DBlob** errors) {
    using namespace cod2_smoke;
    std::ifstream input(path, std::ios::binary);
    if (!input) return E_FAIL;
    std::string text{std::istreambuf_iterator<char>(input), {}};
    const char* profile = std::strcmp(entry, "weapon_mask") == 0 ? "ps_2_0" : "ps_3_0";
    const auto probe_count = std::to_string(weapon_probe_count);
    const auto probe_width = std::to_string(weapon_probe_texture_width);
    const auto probe_lines = std::to_string(weapon_probe_lines);
    const auto probe_height = std::to_string(weapon_probe_texture_height);
    const bool group = std::string_view(entry).starts_with("group_");
    if (group) entry += 6;
    const D3D_SHADER_MACRO macros[]{{"SMOKE_SELF_SHADOW", shadow ? "1" : "0"},
        {"SMOKE_GROUP", group ? "1" : "0"},
        {"SMOKE_RISING_WISPS", wisps ? "1" : "0"},
        {"SMOKE_WEAPON_PROBES", probe_count.c_str()}, {"SMOKE_WEAPON_TEXTURE_WIDTH", probe_width.c_str()},
        {"SMOKE_WEAPON_LINES", probe_lines.c_str()}, {"SMOKE_WEAPON_TEXTURE_HEIGHT", probe_height.c_str()},
        {nullptr, nullptr}};
    return D3DCompile(text.data(), text.size(), path, macros, nullptr, entry, profile,
        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code, errors);
}

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    const auto bundle = argv[2];
    std::ostringstream packed(std::ios::binary | std::ios::out);
    const cod2_smoke::ShaderBundleHeader header{cod2_smoke::shader_bundle_magic, cod2_smoke::shader_bundle_version,
        cod2_smoke::shader_interface_hash(), cod2_smoke::shader_variant_count};
    packed.write(reinterpret_cast<const char*>(&header), sizeof(header));
    for (bool wisps : {false, true}) for (bool shadow : {false, true})
    for (const char* entry : cod2_smoke::shader_entries) {
        Microsoft::WRL::ComPtr<ID3DBlob> code, errors;
        const HRESULT result = compile(argv[1], entry, shadow, wisps, &code, &errors);
        if (FAILED(result)) {
            std::fprintf(stderr, "shader %s shadow=%d wisps=%d, %08lx %s\n", entry, shadow, wisps, result,
                errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
            return 1;
        }
        std::printf("CoD2 shader %s shadow=%d wisps=%d: %zu bytes\n", entry, shadow, wisps, code->GetBufferSize());
        cod2_smoke::ShaderBundleRecord record{};
        std::strcpy(record.entry, entry); record.shadow = shadow; record.wisps = wisps;
        record.profile = std::strcmp(entry, "weapon_mask") == 0 ? 0xffff0200u : 0xffff0300u;
        record.size = uint32_t(code->GetBufferSize());
        record.payload_hash = cod2_smoke::hash_bytes(code->GetBufferPointer(), code->GetBufferSize());
        packed.write(reinterpret_cast<const char*>(&record), sizeof(record));
        packed.write(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize());
    }
    const auto bytes = packed.str();
    std::ofstream output(bundle, std::ios::binary | std::ios::trunc); output.write(bytes.data(), bytes.size());
    return output ? 0 : 1;
}
