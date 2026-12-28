#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d9.h>

#include <wrl/client.h>

#include <sstream>
#include <mutex>
#include <deque>
#include <atomic>
#include <cstdarg>
#include <cstddef>
#include <cstring>
#include <span>
#include <string_view>
#include <streambuf>
#include <iomanip>
#include <cstdlib>
#include <unordered_map>
#include <array>
#include "light_cache.hpp"
#include "resolution.hpp"
#include "shader_bundle.hpp"
#include "projected_scissor.hpp"
#include "split_resolve.hpp"
#include "weapon_mask.hpp"
#include "depth_resolve.hpp"
#include "policy.hpp"
#include "volume_prepare.hpp"
#include "cloud_group.hpp"
#include "preparation_retry.hpp"
#include "fx_order.hpp"
#include "particle_state.hpp"
#include "particle_vertices.hpp"
#include <optional>

using Microsoft::WRL::ComPtr;
#include "smoke_backend.h"

extern "C" {
    extern const unsigned char binary_smoke_shaders_start[], binary_smoke_shaders_end[];
    extern const unsigned char binary_noise128_rgba_start[], binary_noise128_rgba_end[];
}

namespace cod2_smoke {
inline bool smoke_grenade_effect(std::string_view name) {
    // Every team's stock smoke grenade uses the American effect. zPAM's scr_smoke_type
    // 2 ("consistent") and 3 ("new") swap in its own c_/c2_ copies of it.
    constexpr std::string_view effects[]{
        "props/american_smoke_grenade", "props/c_american_smoke_grenade", "props/c2_american_smoke_grenade"
    };
    return std::find(std::begin(effects), std::end(effects), name) != std::end(effects);
}}
namespace
{
    struct Refdef {
        unsigned x, y, width, height;
        float tan_x, tan_y, eye[3], axis[3][3], offset[3];
        int time;
        float near_z;
    };
    struct PassView {
        float view_matrix[16], projection[16], view_projection[16], inverse_view_projection[16];
        float eye[4], axis[3][3], depth_hack_near, near_z, far_z;
        int time;
        float float_time, offset[3];
        unsigned x, y, width, height;
    };
    static_assert(offsetof(PassView, eye) == 0x100 && offsetof(PassView, time) == 0x140
        && offsetof(PassView, x) == 0x154);
    struct Event { float p[3]; int time; };
    std::mutex event_mutex;
    std::mutex camera_mutex;
    std::string requested_map, requested_policy, applied_policy = "uninitialized";
    unsigned requested_resolution = 0; // auto
    std::atomic<bool> policy_valid{false};
    std::atomic<int> submitted_time{0};
    Refdef backend_view{};
    unsigned backend_serial = 0;
    bool occlusion_ready = false;
    bool gpu_failed = false, multisample_announced = false;
    std::deque<Event> events;
    std::deque<Event> known_events;
    std::atomic<bool> replacement_ready{false}, policy_requested{false};
    bool enabled = true, use_depth = true, debug_depth = false;

    bool weapon_fog = true, weapon_probes = true, depth_cache = true, independent_rt_bits = false;
    // Reuse only depth-compatible reduced taps; retain the exact march when none exist.
    bool bilateral_resolve = true;
    bool scissor_enabled = true;
    bool split_resolve = true;
    cod2_smoke::SplitResolve split_compositor;
    uint64_t scissor_groups = 0, scissor_passes = 0, scissor_tight_passes = 0, scissor_full_passes = 0, scissor_failures = 0;
    cod2_smoke::ScissorPlan last_scissor_plan;
    cod2_smoke::PixelRect last_scissor_applied;
    bool fx_after_smoke = false, fx_attenuation = false;
    unsigned early_fx_serial = 0, composited_serial = 0;
    cod2_smoke::ParticleFog particle_fog;
    cod2_smoke::ParticleVertexBuffer particle_vertices;
    std::unordered_map<const void*, bool> particle_materials;
    cod2_smoke::DepthResolve scene_depth_resolve;
    bool model_depth = true;
    cod2_smoke::Policy cloud_policy;
    std::atomic<bool> stock{false};
    constexpr cod2_smoke::Policy default_look;
    float depth_scale = 1, extinction = default_look.density;
    float step_length = 5.f, brightness = default_look.brightness, variation = default_look.variation, shadow_strength = default_look.shadow_strength;
    float ambient_tint[4]{default_look.tint_r, default_look.tint_g, default_look.tint_b, default_look.tint_amount}, frozen_time = -1;
    float edge_softness = default_look.edge_softness;
    float height_gradient = default_look.height_gradient;
    float billow_size = default_look.billow_size, billow_strength = default_look.billow_strength, billow_speed = default_look.billow_speed;
    float wisp_size = default_look.wisp_size, wisp_strength = default_look.wisp_strength, wisp_speed = default_look.wisp_speed, rise_speed = default_look.rise_speed;
    float sun_direction[3]{-.45f, .35f, .8215838f};
    float lightgrid_strength = default_look.lightgrid_strength;
    std::string map_name;
    int scene_time = 0;
    ComPtr<IDirect3DPixelShader9> shader, composite_shader, cached_shader, cached_composite_shader, fast_composite_shader;
    ComPtr<IDirect3DPixelShader9> group_shader, group_cached_shader, group_probe_shader;
    ComPtr<IDirect3DPixelShader9> weapon_mask_shader;
    ComPtr<IDirect3DPixelShader9> merge_depth_shader;
    ComPtr<IDirect3DTexture9> merged_scene_depth;
    ComPtr<IDirect3DPixelShader9> weapon_probe_shader, weapon_integrate_shader;
    ComPtr<IDirect3DTexture9> weapon_probe_samples, weapon_probe_integral;
    bool weapon_probe_targets_failed = false;
    constexpr float weapon_forward = 30.f, weapon_right = 4.f, weapon_up = -6.f, weapon_spread = 8.f;
    // The shader integrates the weapon silhouette over this fixed eye depth (smoke_cod2.hlsl: depth = weapon ? 14).
    constexpr float weapon_depth = 14.f;
    cod2_smoke::WeaponMask weapon_mask;
    ComPtr<IDirect3DStateBlock9> weapon_state, draw_state;
    std::atomic<bool> need_weapon_mask{false};
    bool weapon_viewport = false;
    thread_local bool capturing_weapon = false;
    using DrawIndexed = HRESULT(WINAPI*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
    DrawIndexed original_draw_indexed = nullptr;
    HRESULT WINAPI indexed_hook(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
    ComPtr<IDirect3DVolumeTexture9> noise;
    // Near and distant groups can use different resolutions in the same frame.
    struct ReducedTargets {
        ComPtr<IDirect3DTexture9> colour, depth;
        unsigned width = 0, height = 0;
    };
    std::array<ReducedTargets, 2> reduced_targets;
    unsigned render_targets = 1, max_volume_extent = 0;
    bool power_of_two_volumes = false;
    IDirect3DDevice9* renderer_device{};
    using SetViewport = HRESULT(WINAPI*)(IDirect3DDevice9*, const D3DVIEWPORT9*);
    SetViewport original_set_viewport = nullptr;
    HRESULT WINAPI viewport_hook(IDirect3DDevice9*, const D3DVIEWPORT9*);
    using ResetDevice = HRESULT(WINAPI*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
    ResetDevice original_reset = nullptr;
    HRESULT WINAPI reset_device(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
    using SetDepthStencil = HRESULT(WINAPI*)(IDirect3DDevice9*, IDirect3DSurface9*);
    SetDepthStencil original_set_depth_stencil = nullptr;
    HRESULT WINAPI depth_stencil_hook(IDirect3DDevice9*, IDirect3DSurface9*);
    std::string adapter_name; // for console status; set once per device under console_mutex

    unsigned view_serial = 0;
    std::atomic<bool> map_reload_requested{false};
    int last_tick = -1;

    constexpr char safe_name_characters[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-";

    struct VolumeSlot {
        cod2_smoke::LocalCloud cloud;
        mutable bool auto_quarter = false; // render-thread resolution history
        float phase = -1.f;
        ComPtr<IDirect3DVolumeTexture9> density, light, density_back, light_back;
        uint64_t revision = 1;
        bool dirty = true;
        cod2_smoke::PreparationRetry retry;
        std::shared_ptr<cod2_smoke::VolumeJob> job;
        std::shared_ptr<const cod2_smoke::PreparedVolume> prepared;
        ~VolumeSlot() { if (job) job->cancelled.store(true); }
    };
    using CloudGroup = cod2_smoke::CloudGroup<VolumeSlot>;
    std::vector<std::shared_ptr<VolumeSlot>> volume_slots;
    std::shared_ptr<const cod2_smoke::VolumeEnvironment> volume_environment;
    // Never join worker threads in DllMain. Hot reload stops them after R_SyncRenderThread.
    cod2_smoke::VolumeWorker* worker = nullptr;
    cod2_smoke::VolumeWorker& volume_worker() {
        if (!worker) worker = new cod2_smoke::VolumeWorker;
        return *worker;
    }
    size_t preparation_cursor = 0;

    uintptr_t cod2_renderer = 0;

    // Render and FX threads queue diagnostics for the main-thread console.
    std::mutex console_mutex;
    std::deque<std::string> console_queue;
    std::string last_status, status_map;
    const char* status_depth = "inactive";
    struct DrawStatus {
        unsigned width = 0, height = 0, depth_width = 0, depth_height = 0, msaa = 0, clouds = 0;
        const char* mask = "none";
        unsigned divisor = 0;
    } last_draw;

    void console(const char* format, ...)
    {
        char buffer[512]; va_list args; va_start(args, format);
        vsnprintf(buffer, sizeof(buffer), format, args); va_end(args);
        std::lock_guard guard(console_mutex);
        last_status = buffer;
        if (console_queue.size() < 32) console_queue.emplace_back(buffer);
    }
    bool reload_shader(IDirect3DDevice9* device)
    {
        const std::span<const uint8_t> bundle(binary_smoke_shaders_start,
            size_t(binary_smoke_shaders_end - binary_smoke_shaders_start));
        const auto compile = [&](const char* entry, ComPtr<IDirect3DPixelShader9>& replacement) {
            std::vector<uint8_t> code;
            if (!cod2_smoke::load_shader_bundle(bundle, entry, shadow_strength > 0 || lightgrid_strength > 0,
                    cloud_policy.style == 1, code))
                return false;
            return SUCCEEDED(device->CreatePixelShader(reinterpret_cast<const DWORD*>(code.data()), &replacement));
        };
        ComPtr<IDirect3DPixelShader9> replacement, composite, cached, cached_composite, mask, probe, integrate, merge, fast;
        if (!compile("main", replacement) || !compile("composite", composite)
            || !compile("main_cached", cached) || !compile("composite_cached", cached_composite)
            || !compile("weapon_mask", mask) || !compile("weapon_probe", probe)
            || !compile("weapon_integrate", integrate) || !compile("merge_depth", merge)
            || !compile("composite_cached_fast", fast)) return false;
        shader = replacement; composite_shader = composite;
        cached_shader = cached; cached_composite_shader = cached_composite; fast_composite_shader = fast;
        weapon_mask_shader = mask;
        merge_depth_shader = merge;
        weapon_probe_shader = probe; weapon_integrate_shader = integrate;
        if (!compile("group_main", group_shader) || !compile("group_main_cached", group_cached_shader)
            || !compile("group_weapon_probe", group_probe_shader)) {
            group_shader.Reset(); group_cached_shader.Reset(); group_probe_shader.Reset();
            console("group shaders unavailable, drawing clouds separately");
        }
        return true;
    }

    bool load_noise(IDirect3DDevice9* device)
    {
        constexpr int size = 128;
        if (binary_noise128_rgba_end - binary_noise128_rgba_start != size * size * size * 4)
            return false;
        std::vector<uint8_t> pixels(binary_noise128_rgba_start, binary_noise128_rgba_end);
        if (FAILED(device->CreateVolumeTexture(size, size, size, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &noise, nullptr))) return false;
        int w = size;
        for (unsigned level = 0; level < noise->GetLevelCount(); ++level)
        {
            D3DLOCKED_BOX box{};
            if (FAILED(noise->LockBox(level, &box, nullptr, 0))) return false;
            for (int z = 0; z < w; ++z) for (int y = 0; y < w; ++y) for (int x = 0; x < w; ++x)
            {
                const auto* source = pixels.data() + 4 * (x + w * (y + size_t(w) * z));
                auto* dest = static_cast<uint8_t*>(box.pBits) + z * box.SlicePitch + y * box.RowPitch + x * 4;
                dest[0] = source[2]; dest[1] = source[1]; dest[2] = source[0]; dest[3] = source[3];
            }
            noise->UnlockBox(level);
            if (w == 1) break;
            const int n = w / 2;
            std::vector<uint8_t> next(size_t(n) * n * n * 4);
            for (int z = 0; z < n; ++z) for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x)
                for (int c = 0; c < 4; ++c)
                {
                    unsigned sum = 0;
                    for (int dz = 0; dz < 2; ++dz) for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx)
                        sum += pixels[4 * (2 * x + dx + w * (2 * y + dy + size_t(w) * (2 * z + dz))) + c];
                    next[4 * (x + n * (y + size_t(n) * z)) + c] = static_cast<uint8_t>(sum / 8);
                }
            pixels = std::move(next); w = n;
        }
        return true;
    }

    // D3DPOOL_DEFAULT textures, state blocks and queries: IDirect3DDevice9::Reset requires their release.
    void release_reset_resources()
    {
        replacement_ready = false; occlusion_ready = false;
        particle_vertices.reset(); early_fx_serial = composited_serial = 0;
        particle_fog.reset(); need_weapon_mask = false;
        scene_depth_resolve.reset(renderer_device); merged_scene_depth.Reset();
        reduced_targets = {}; split_compositor.reset();
        draw_state.Reset(); weapon_state.Reset();
        weapon_mask = {};
        { std::lock_guard guard(console_mutex); last_draw = {}; }
        weapon_probe_samples.Reset(); weapon_probe_integral.Reset(); weapon_probe_targets_failed = false;
    }

    // Everything created on a device, for a new device or a reloaded renderer.
    void release_device_resources()
    {
        release_reset_resources();
        volume_slots.clear(); particle_materials.clear();
        shader.Reset(); composite_shader.Reset(); cached_shader.Reset(); cached_composite_shader.Reset(); fast_composite_shader.Reset();
        weapon_mask_shader.Reset(); merge_depth_shader.Reset(); weapon_probe_shader.Reset(); weapon_integrate_shader.Reset();
        group_shader.Reset(); group_cached_shader.Reset(); group_probe_shader.Reset();
        noise.Reset();
        renderer_device = nullptr;
        gpu_failed = false;
    }

    bool initialize_gpu(IDirect3DDevice9* device)
    {
        if (renderer_device == device && gpu_failed) return false;
        if (renderer_device == device && shader && noise) return !model_depth || scene_depth_resolve.supported;
        release_device_resources();
        renderer_device = device;
        gpu_failed = true; // Cache every failed setup, not only unsupported native depth.
        D3DDEVICE_CREATION_PARAMETERS creation{}; ComPtr<IDirect3D9> api;
        D3DADAPTER_IDENTIFIER9 adapter{};
        if (FAILED(device->GetCreationParameters(&creation)) || FAILED(device->GetDirect3D(&api))
            || FAILED(api->GetAdapterIdentifier(creation.AdapterOrdinal, 0, &adapter)))
            snprintf(adapter.Description, sizeof(adapter.Description), "unknown GPU");
        scene_depth_resolve.initialize(device);
        {
            std::lock_guard guard(console_mutex);
            adapter_name = adapter.Description;
            status_depth = scene_depth_resolve.mode_name();
        }
        if (!renderer_smokeDevice(device, reset_device, depth_stencil_hook, viewport_hook, indexed_hook,
                original_reset, original_set_depth_stencil, original_set_viewport, original_draw_indexed))
            return false;
        D3DCAPS9 caps{}; device->GetDeviceCaps(&caps);
        max_volume_extent = caps.MaxVolumeExtent;
        power_of_two_volumes = (caps.TextureCaps & D3DPTEXTURECAPS_VOLUMEMAP_POW2) != 0;
        render_targets = std::min(4u, unsigned(caps.NumSimultaneousRTs));
        independent_rt_bits = (caps.PrimitiveMiscCaps & D3DPMISCCAPS_MRTINDEPENDENTBITDEPTHS) != 0;
        if (caps.PixelShaderVersion < D3DPS_VERSION(3, 0) || caps.MaxVolumeExtent < 128)
        { console("GPU lacks shader model 3.0 or 128^3 volume textures; stock smoke retained"); return false; }
        if (!reload_shader(device)) { console("embedded smoke shaders failed to load, stock smoke retained"); return false; }
        if (!load_noise(device)) { console("embedded noise texture failed to load; stock smoke retained"); return false; }
        if (model_depth && !scene_depth_resolve.supported) {
            console("%s offers no readable depth buffer (INTZ=%d RESZ=%d); normal smoke", adapter.Description,
                int(scene_depth_resolve.intz_supported), int(scene_depth_resolve.resz_supported));
            return false;
        }
        gpu_failed = false;
        return true;
    }

    struct GameFile {
        void* data = nullptr;
        int length = -1;
        explicit GameFile(const std::string& path, size_t limit = 256 * 1024 * 1024)
        {

            length = FS_ReadFile(path.c_str(), nullptr);
            if (length > 0 && size_t(length) <= limit) length = FS_ReadFile(path.c_str(), &data);
        }
        ~GameFile() { if (data) FS_FreeFile(data); }
        GameFile(const GameFile&) = delete;
        GameFile& operator=(const GameFile&) = delete;
        std::span<const unsigned char> bytes() const
        { return data && length > 0 ? std::span(static_cast<const unsigned char*>(data), size_t(length)) : std::span<const unsigned char>{}; }
    };

    bool load_map()
    {
        std::string current;
        { std::lock_guard guard(camera_mutex); current = requested_map; }
        if (current.empty()) { replacement_ready = false; return false; }
        if (current == map_name && volume_environment) return true;
        replacement_ready = false;
        map_name = current;
        { std::lock_guard guard(console_mutex); status_map = current; }
        volume_slots.clear(); volume_environment.reset();
        last_tick = -1;
        { std::lock_guard lock(event_mutex); events.clear(); known_events.clear(); }
        particle_materials.clear(); particle_fog.reset(); early_fx_serial = 0;
        auto environment = std::make_shared<cod2_smoke::VolumeEnvironment>();
        // Existing BSP lighting is optional. Cloud growth never reads map geometry.
        if (map_name.size() <= 64 && map_name.find_first_not_of(safe_name_characters) == std::string::npos) {
            const GameFile bsp("maps/mp/" + map_name + ".d3dbsp");
            environment->lightgrid.load(bsp.bytes());
        }
        volume_environment = std::move(environment);
        volume_worker();
        console("grenade-local smoke ready for %.64s", map_name.c_str());
        return true;
    }

    // Apply server settings on the render thread.
    void apply_policy() {
        std::string text;
        { std::lock_guard guard(camera_mutex); text = requested_policy; }
        if (text == applied_policy) return;
        applied_policy = text;
        cod2_smoke::Policy policy;
        if (!cod2_smoke::parse_policy(text, policy)) {
            policy_valid = false;
            console("invalid smoke settings, using stock smoke");
            return;
        }
        const bool shader_changed = !policy_valid || policy.style != cloud_policy.style ||
            (shadow_strength > 0 || lightgrid_strength > 0) != (policy.shadow_strength > 0 || policy.lightgrid_strength > 0);
        cloud_policy = policy;
        extinction = policy.density;
        brightness = policy.brightness; variation = policy.variation;
        shadow_strength = policy.shadow_strength; edge_softness = policy.edge_softness;
        lightgrid_strength = policy.lightgrid_strength;
        fx_after_smoke = policy.fx_after_smoke >= 1;
        fx_attenuation = policy.fx_after_smoke == 2;
        height_gradient = policy.height_gradient;
        billow_size = policy.billow_size; billow_strength = policy.billow_strength; billow_speed = policy.billow_speed;
        wisp_size = policy.wisp_size; wisp_strength = policy.wisp_strength; wisp_speed = policy.wisp_speed; rise_speed = policy.rise_speed;
        ambient_tint[0] = policy.tint_r; ambient_tint[1] = policy.tint_g; ambient_tint[2] = policy.tint_b; ambient_tint[3] = policy.tint_amount;
        enabled = use_depth = weapon_fog = weapon_probes = model_depth = depth_cache = true;
        debug_depth = false; stock = false;
        depth_scale = 1; frozen_time = -1;
        // With a wider translucent layer, rays travel farther before going opaque.
        // The smoother density profile lets us take longer steps through it.
        step_length = 5.f + std::clamp((edge_softness - .4f) * 25.f, 0.f, 5.f);
        bilateral_resolve = true; scissor_enabled = true; split_resolve = true;
        policy_valid = !shader_changed || !renderer_device || reload_shader(renderer_device);
        if (!policy_valid) {
            console("embedded smoke shaders failed to load, stock smoke retained");
            return;
        }
        console("server smoke policy accepted (width=%.2f height=%.2f bloom_time=%.1f style=%.0f)",
            policy.width, policy.height, policy.bloom_time, policy.style);
    }

    cod2_smoke::VolumeLook volume_look() {
        cod2_smoke::VolumeLook look{extinction, lightgrid_strength, shadow_strength > 0};
        look.particle_edge = fx_attenuation ? edge_softness : 0;
        std::copy(sun_direction, sun_direction + 3, look.sun); return look;
    }

    bool ensure_volume(IDirect3DDevice9* device, ComPtr<IDirect3DVolumeTexture9>& texture,
        int w, int h, int d, D3DFORMAT format, unsigned levels) {
        D3DVOLUME_DESC desc{};
        if (texture && SUCCEEDED(texture->GetLevelDesc(0, &desc)) && desc.Width == unsigned(w)
            && desc.Height == unsigned(h) && desc.Depth == unsigned(d) && desc.Format == format) return true;
        texture.Reset();
        return SUCCEEDED(device->CreateVolumeTexture(w, h, d, levels, 0, format, D3DPOOL_MANAGED, &texture, nullptr));
    }
    // Publish atomically on the render thread. Neither front texture is touched on failure.
    bool commit_volume(IDirect3DDevice9* device, VolumeSlot& slot,
        const std::shared_ptr<const cod2_smoke::PreparedVolume>& result) {
        const bool density_changed = !slot.density || !slot.prepared || slot.prepared->mips != result->mips;
        const bool light_changed = result->light && (!slot.light || !slot.prepared || slot.prepared->light != result->light);
        const auto& layout = result->layout;
        if (density_changed) {
            if (!ensure_volume(device, slot.density_back, layout.dims[0], layout.dims[1], layout.dims[2], D3DFMT_L8, 0)) return false;
            for (unsigned level = 0; level < result->mips->size(); ++level) {
                const auto& mip = (*result->mips)[level];
                D3DLOCKED_BOX box{};
                if (FAILED(slot.density_back->LockBox(level, &box, nullptr, 0))) return false;
                for (int z = 0; z < mip.d; ++z) for (int y = 0; y < mip.h; ++y)
                    memcpy(static_cast<uint8_t*>(box.pBits) + z * box.SlicePitch + y * box.RowPitch,
                        mip.pixels.data() + mip.w * (y + size_t(mip.h) * z), mip.w);
                if (FAILED(slot.density_back->UnlockBox(level))) return false;
            }
        }
        if (light_changed) {
            const int w = std::max(1, layout.dims[0] / 4), h = std::max(1, layout.dims[1] / 4), d = std::max(1, layout.dims[2] / 4);
            if (!ensure_volume(device, slot.light_back, w, h, d, D3DFMT_A8R8G8B8, 1)) return false;
            D3DLOCKED_BOX box{};
            if (FAILED(slot.light_back->LockBox(0, &box, nullptr, 0))) return false;
            for (int z = 0; z < d; ++z) for (int y = 0; y < h; ++y)
                memcpy(static_cast<uint8_t*>(box.pBits) + z * box.SlicePitch + y * box.RowPitch,
                    result->light->data() + 4 * w * (y + size_t(h) * z), 4 * w);
            if (FAILED(slot.light_back->UnlockBox(0))) return false;
        }
        if (density_changed) { slot.density.Swap(slot.density_back); }
        if (light_changed) { slot.light.Swap(slot.light_back); }
        if (!result->light) slot.light.Reset();
        slot.prepared = result;
        return true;
    }

    bool volume_ready(const std::shared_ptr<VolumeSlot>& slot) {
        return slot->density && (!(shadow_strength > 0 || lightgrid_strength > 0) || slot->light);
    }

    void preparation_failed(VolumeSlot& slot, uint64_t now, const char* reason) {
        slot.job.reset(); slot.dirty = true; slot.retry.failed(now);
        if (slot.retry.failures <= 3 || (slot.retry.failures & (slot.retry.failures - 1)) == 0)
            console("smoke preparation retry: %s failures=%u delay=%llu ms; retaining previous volume", reason,
                slot.retry.failures, static_cast<unsigned long long>(slot.retry.retry_after - now));
    }

    void service_volumes(IDirect3DDevice9* device) {
        const auto look = volume_look();
        const auto now = GetTickCount64();
        bool committed = false, submitted = false;
        for (size_t n = 0; n < volume_slots.size(); ++n) {
            const size_t i = (preparation_cursor + n) % volume_slots.size();
            auto& slot = *volume_slots[i];
            if (!slot.retry.ready(now)) continue;
            if (slot.job && slot.job->done.load(std::memory_order_acquire)) {
                if (slot.job->failed) {
                    preparation_failed(slot, now, "CPU worker failed");
                    continue;
                } else if (!slot.job->result || !(slot.job->result->look == look)) {
                    slot.job.reset(); slot.dirty = true;
                } else if (!committed) {
                    committed = true; // Failed upload attempts consume this frame's budget too.
                    const auto result = slot.job->result;
                    if (commit_volume(device, slot, result)) {
                        slot.dirty = result->revision != slot.revision;
                        slot.job.reset(); slot.retry.succeeded();
                    } else { preparation_failed(slot, now, "texture upload failed"); continue; }
                }
            }
            if (submitted || slot.job || !volume_environment) continue;
            const bool look_changed = !slot.prepared || !(slot.prepared->look == look);
            const bool final_light = slot.prepared && slot.prepared->lighting_stale
                && last_tick - slot.prepared->shadow_tick >= cod2_smoke::shadow_update_ticks;
            if (!slot.dirty && !look_changed && !final_light) continue;
            if (!volume_worker().available()) { submitted = true; continue; }
            const auto& layout = slot.cloud.layout;
            if (std::any_of(layout.dims, layout.dims + 3, [](int size) { return unsigned(size) > max_volume_extent; })) {
                preparation_failed(slot, now, "cloud exceeds device volume limit"); continue;
            }
            submitted = true;
            try {
                auto job = std::make_shared<cod2_smoke::VolumeJob>();
                job->input = {volume_environment, layout, look, slot.revision, last_tick, slot.cloud, slot.phase};
                job->previous = slot.prepared;
                if (volume_worker().submit(job)) { slot.job = std::move(job); }
            } catch (const std::exception&) { preparation_failed(slot, now, "snapshot allocation failed"); }
        }
        if (!volume_slots.empty()) preparation_cursor = (preparation_cursor + 1) % volume_slots.size();
    }

    HRESULT draw_quad(IDirect3DDevice9* device, const D3DVIEWPORT9& viewport)
    {
        struct Vertex { float x, y, z, rhw, u, v; };
        const float x = float(viewport.X) - .5f, y = float(viewport.Y) - .5f, w = float(viewport.Width), h = float(viewport.Height);
        // Mid-depth separates the weapon replay (MaxZ < .5) from uncovered samples (1).
        const Vertex vertices[]{{x,y,.5f,1,0,0},{x+w,y,.5f,1,1,0},{x,y+h,.5f,1,0,1},{x+w,y+h,.5f,1,1,1}};
        device->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
        device->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        device->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        return device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vertices, sizeof(Vertex));
    }

    bool merge_scene_depth(IDirect3DDevice9* device, const D3DVIEWPORT9& viewport, const D3DSURFACE_DESC& description) {
        D3DSURFACE_DESC current{};
        if (merged_scene_depth) merged_scene_depth->GetLevelDesc(0, &current);
        if (!merged_scene_depth || current.Width != description.Width || current.Height != description.Height) {
            merged_scene_depth.Reset();
            if (FAILED(device->CreateTexture(description.Width, description.Height, 1, D3DUSAGE_RENDERTARGET,
                D3DFMT_R32F, D3DPOOL_DEFAULT, &merged_scene_depth, nullptr))) return false;
        }
        std::array<ComPtr<IDirect3DSurface9>,4> saved;
        ComPtr<IDirect3DSurface9> depth, output;
        for (unsigned i=0;i<render_targets;++i) device->GetRenderTarget(i,&saved[i]);
        device->GetDepthStencilSurface(&depth);
        if (FAILED(merged_scene_depth->GetSurfaceLevel(0,&output))) return false;
        for (unsigned i=1;i<render_targets;++i) device->SetRenderTarget(i,nullptr);
        device->SetDepthStencilSurface(nullptr);
        auto status=device->SetRenderTarget(0,output.Get());
        if (SUCCEEDED(status)) {
            device->SetViewport(&viewport); device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
            device->SetPixelShader(merge_depth_shader.Get()); status=draw_quad(device,viewport);
        }
        for (unsigned i=0;i<render_targets;++i) device->SetRenderTarget(i,saved[i].Get());
        device->SetDepthStencilSurface(depth.Get()); device->SetViewport(&viewport);
        device->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
        return SUCCEEDED(status);
    }

    bool draw_weapon_probes(IDirect3DDevice9* device, const D3DVIEWPORT9& viewport, bool grouped)
    {
        if (!weapon_probes || !weapon_fog || weapon_probe_targets_failed) return false;
        if (!weapon_probe_samples || !weapon_probe_integral) {
            ComPtr<IDirect3DTexture9> samples, integral;
            for (auto format : {D3DFMT_A16B16G16R16F, D3DFMT_A8R8G8B8}) {
                samples.Reset(); integral.Reset();
                if (SUCCEEDED(device->CreateTexture(cod2_smoke::weapon_probe_texture_width, cod2_smoke::weapon_probe_texture_height, 1,
                        D3DUSAGE_RENDERTARGET, format, D3DPOOL_DEFAULT, &samples, nullptr))
                    && SUCCEEDED(device->CreateTexture(cod2_smoke::weapon_probe_texture_width, cod2_smoke::weapon_probe_texture_height, 1,
                        D3DUSAGE_RENDERTARGET, format, D3DPOOL_DEFAULT, &integral, nullptr))) break;
            }
            if (!samples || !integral) {
                weapon_probe_targets_failed = true;
                return false;
            }
            weapon_probe_samples = samples; weapon_probe_integral = integral;
        }
        std::array<ComPtr<IDirect3DSurface9>, 4> saved;
        ComPtr<IDirect3DSurface9> saved_depth, samples, integral;
        for (unsigned i = 0; i < render_targets; ++i) device->GetRenderTarget(i, &saved[i]);
        if (!saved[0] || FAILED(weapon_probe_samples->GetSurfaceLevel(0, &samples))
            || FAILED(weapon_probe_integral->GetSurfaceLevel(0, &integral))) return false;
        device->GetDepthStencilSurface(&saved_depth);
        device->SetTexture(7, nullptr); device->SetTexture(8, nullptr);
        for (unsigned i = 1; i < render_targets; ++i) device->SetRenderTarget(i, nullptr);
        device->SetDepthStencilSurface(nullptr);
        device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        const auto restore = [&] {
            device->SetTexture(7, nullptr);
            for (unsigned i = 0; i < render_targets; ++i) device->SetRenderTarget(i, saved[i].Get());
            device->SetDepthStencilSurface(saved_depth.Get()); device->SetViewport(&viewport);
            device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        };
        const D3DVIEWPORT9 probe_view{0, 0, cod2_smoke::weapon_probe_count, cod2_smoke::weapon_probe_lines, 0, 1};
        const D3DVIEWPORT9 integral_view{0, 0, cod2_smoke::weapon_probe_count + 1, cod2_smoke::weapon_probe_lines, 0, 1};
        HRESULT result = device->SetRenderTarget(0, samples.Get());
        if (SUCCEEDED(result)) result = device->SetViewport(&probe_view);
        if (SUCCEEDED(result)) result = device->SetPixelShader(grouped ? group_probe_shader.Get() : weapon_probe_shader.Get());
        if (SUCCEEDED(result)) result = draw_quad(device, probe_view);
        if (SUCCEEDED(result)) result = device->SetRenderTarget(0, integral.Get());
        if (SUCCEEDED(result)) result = device->SetTexture(7, weapon_probe_samples.Get());
        if (SUCCEEDED(result)) result = device->SetViewport(&integral_view);
        if (SUCCEEDED(result)) result = device->SetPixelShader(weapon_integrate_shader.Get());
        if (SUCCEEDED(result)) result = draw_quad(device, integral_view);
        restore();
        return SUCCEEDED(result);
    }

    HRESULT apply_smoke_scissor(IDirect3DDevice9* device, const cod2_smoke::PixelRect& requested,
        const D3DVIEWPORT9& viewport, cod2_smoke::ScissorReason reason) {
        const cod2_smoke::PixelRect full{int(viewport.X), int(viewport.Y), int(viewport.X + viewport.Width), int(viewport.Y + viewport.Height)};
        ++scissor_passes;
        last_scissor_applied = full;
        if (reason == cod2_smoke::ScissorReason::projected && !(requested == full)) {
            const RECT rect{requested.left, requested.top, requested.right, requested.bottom};
            auto result = device->SetScissorRect(&rect);
            if (SUCCEEDED(result)) result = device->SetRenderState(D3DRS_SCISSORTESTENABLE, TRUE);
            if (SUCCEEDED(result)) { last_scissor_applied = requested; ++scissor_tight_passes; return S_OK; }
            ++scissor_failures;
        }
        // A failed/unsupported scissor is a full-viewport fallback, never a
        // reason to omit smoke. The enclosing captured state restores the
        // game's original rectangle and enable state when draw_volume ends.
        ++scissor_full_passes;
        return device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    }

    HRESULT draw_reduced(IDirect3DDevice9* device, const D3DVIEWPORT9& viewport,
        const cod2_smoke::ScissorPlan& scissor, bool sample_coverage, bool grouped, unsigned render_divisor)
    {
        auto& targets = reduced_targets[render_divisor == 4 ? 1 : 0];
        const unsigned w = cod2_smoke::reduced_dimension(viewport.Width, render_divisor);
        const unsigned h = cod2_smoke::reduced_dimension(viewport.Height, render_divisor);
        if (!targets.colour || w != targets.width || h != targets.height)
        {
            targets = {}; targets.width = w; targets.height = h;
            auto result = device->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, &targets.colour, nullptr);
            if (FAILED(result)) result = device->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &targets.colour, nullptr);
            if (FAILED(result)) {
                return S_FALSE;
            }
            D3DSURFACE_DESC colour_format{}; targets.colour->GetLevelDesc(0, &colour_format);
            if (render_targets >= 2 && (independent_rt_bits || colour_format.Format == D3DFMT_A8R8G8B8))
            {
                device->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_R32F, D3DPOOL_DEFAULT, &targets.depth, nullptr);
            }
        }
        std::array<ComPtr<IDirect3DSurface9>, 4> saved;
        ComPtr<IDirect3DSurface9> saved_depth, target, depth_target;
        for (unsigned i = 0; i < render_targets; ++i) device->GetRenderTarget(i, &saved[i]);
        device->GetDepthStencilSurface(&saved_depth);
        if (!saved[0] || FAILED(targets.colour->GetSurfaceLevel(0, &target))) return S_FALSE;
        device->SetTexture(4, nullptr); device->SetTexture(5, nullptr);
        for (unsigned i = 1; i < render_targets; ++i) device->SetRenderTarget(i, nullptr);
        if (sample_coverage) device->SetRenderState(D3DRS_ZENABLE, FALSE);
        device->SetDepthStencilSurface(nullptr);
        const auto restore = [&] {
            for (unsigned i = 0; i < render_targets; ++i) device->SetRenderTarget(i, saved[i].Get());
            device->SetDepthStencilSurface(saved_depth.Get()); device->SetViewport(&viewport);
            if (sample_coverage) device->SetRenderState(D3DRS_ZENABLE, TRUE);
        };
        if (FAILED(device->SetRenderTarget(0, target.Get()))) { restore(); return S_FALSE; }
        bool cached = depth_cache && targets.depth && SUCCEEDED(targets.depth->GetSurfaceLevel(0, &depth_target));
        if (cached && FAILED(device->SetRenderTarget(1, depth_target.Get()))) cached = false;
        if (!cached && render_targets >= 2) device->SetRenderTarget(1, nullptr);
        if (grouped && (!cached || !split_resolve)) { restore(); return S_FALSE; }
        const D3DVIEWPORT9 reduced{0, 0, w, h, 0, 1};
        device->SetViewport(&reduced);
        const float half_info[4]{1.f / w, 1.f / h, float(w), float(h)};
        const float half_mode[4]{1, float(weapon_fog), float(render_divisor), float(bilateral_resolve)};
        device->SetPixelShaderConstantF(24, half_info, 1);
        device->SetPixelShaderConstantF(25, half_mode, 1);
        device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        device->SetRenderState(D3DRS_COLORWRITEENABLE1, 15);
        device->SetPixelShader(grouped ? group_cached_shader.Get() : cached ? cached_shader.Get() : shader.Get());
        auto march = apply_smoke_scissor(device, scissor.reduced, reduced, scissor.reason);
        if (SUCCEEDED(march)) march = draw_quad(device, reduced);
        restore();
        if (FAILED(march)) {
            device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
            device->SetRenderState(D3DRS_COLORWRITEENABLE1, 0);
            return S_FALSE;
        }
        device->SetTexture(4, targets.colour.Get());
        device->SetTexture(5, cached ? targets.depth.Get() : nullptr);
        device->SetPixelShader(cached ? cached_composite_shader.Get() : composite_shader.Get());
        device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        device->SetRenderState(D3DRS_COLORWRITEENABLE1, 0);
        auto composite = apply_smoke_scissor(device, scissor.full, viewport, scissor.reason);
        // A fallback that expands the composite could sample pixels outside
        // this frame's reduced march. Return before blending; draw_volume
        // will use the exact full march instead of stale cached targets.
        if (SUCCEEDED(composite) && !(last_scissor_applied == scissor.full)) {
            return S_FALSE;
        }
        if (SUCCEEDED(composite) && cached && split_resolve) {
            const float full_mode[4]{0, float(weapon_fog), float(render_divisor), float(bilateral_resolve)};
            composite = device->SetPixelShaderConstantF(25, full_mode, 1);
            if (SUCCEEDED(composite)) {
                const RECT rect{scissor.full.left, scissor.full.top, scissor.full.right, scissor.full.bottom};
                composite = split_compositor.draw(device, saved[0].Get(), rect, fast_composite_shader.Get(),
                    grouped ? group_shader.Get() : shader.Get(),
                    [&] { return draw_quad(device, viewport); });
                if (composite != S_FALSE || grouped) return composite;
                // Unsupported/setup failure before any colour write: use the
                // original cached reconstruction, with no change in opacity.
                composite = device->SetPixelShader(cached_composite_shader.Get());
            }
        }
        if (SUCCEEDED(composite)) composite = draw_quad(device, viewport);
        return composite;
    }

    bool draw_volume(IDirect3DDevice9* device, const PassView* rendered, const Refdef& view,
        IDirect3DBaseTexture9* depth, bool float_z_fresh, const CloudGroup& group, unsigned render_divisor,
        bool reuse_depth = false)
    {
            const auto* first = group.members[0];
            const auto* cloud = first ? &first->cloud : nullptr;
            const bool prewarm = !first;
            const bool grouped = group.count > 1;
            auto* march_shader = grouped ? group_shader.Get() : shader.Get();
            // One reusable full-state block; released with the other Reset-sensitive resources.
            if (!draw_state && FAILED(device->CreateStateBlock(D3DSBT_ALL, &draw_state))) { replacement_ready = false; return false; }
            if (FAILED(draw_state->Capture())) { replacement_ready = false; return false; }
            const auto& state = draw_state;
            // State blocks do not capture render targets; this pass keeps all target bindings.
            D3DVIEWPORT9 viewport{}; device->GetViewport(&viewport);
            D3DSURFACE_DESC depth_desc{};
            if (float_z_fresh && depth && depth->GetType() == D3DRTYPE_TEXTURE) {
                if (FAILED(static_cast<IDirect3DTexture9*>(depth)->GetLevelDesc(0, &depth_desc))) { replacement_ready = false; return false; }
            } else {
                ComPtr<IDirect3DSurface9> native_depth;
                if (FAILED(device->GetDepthStencilSurface(&native_depth)) || !native_depth
                    || FAILED(native_depth->GetDesc(&depth_desc))) { replacement_ready = false; return false; }
            }
            constexpr unsigned constant_count = cod2_smoke::smoke_constant_count;
            float constants[constant_count][4]{};
            constants[32][3] = float(float_z_fresh);
            std::copy(view.eye, view.eye + 3, constants[0]);
            std::copy(view.axis[0], view.axis[0] + 3, constants[1]);
            for (int i = 0; i < 3; ++i) constants[2][i] = -view.axis[1][i];
            constants[2][3] = view.tan_x;
            std::copy(view.axis[2], view.axis[2] + 3, constants[3]); constants[3][3] = view.tan_y;
            std::copy_n(group.minimum, 3, constants[6]);
            std::copy_n(group.maximum, 3, constants[7]);
            constants[8][0] = frozen_time >= 0 ? frozen_time : view.time * .001f; constants[8][1] = extinction; constants[8][2] = step_length; constants[8][3] = depth_scale;
            if (cloud) {
                std::copy_n(cloud->layout.minimum, 3, constants[4]);
                std::copy_n(cloud->layout.extent, 3, constants[5]);
                std::copy_n(cloud->origin, 3, constants[9]);
                constants[9][3] = cloud->origin[2] + cloud->height;
            }
            constants[16][0] = float(group.count);
            constants[16][1] = cod2_smoke::VolumeLayout::base_offset / cod2_smoke::VolumeLayout::vertical_span;
            constants[16][2] = cod2_smoke::VolumeLayout::lower_height;
            for (unsigned n = 1; n < group.count; ++n) {
                const auto& other = group.members[n]->cloud;
                const unsigned reg = 10 + (n - 1) * 2;
                std::copy_n(other.origin, 3, constants[reg]);
                constants[reg][3] = other.origin[2] + other.height;
                std::copy_n(other.layout.extent, 3, constants[reg + 1]);
                constants[reg + 1][3] = cod2_smoke::inverse_front(other, other.phase(view.time));
            }
            constants[17][0] = billow_size; constants[17][1] = billow_strength; constants[17][2] = edge_softness;
            constants[17][3] = cod2_smoke::VolumeLayout::vertical_span;
            constants[18][0] = wisp_size; constants[18][1] = wisp_strength; constants[18][2] = 12.f * rise_speed; constants[18][3] = 1.5f;
            constants[19][0] = 1.f / viewport.Width; constants[19][1] = 1.f / viewport.Height; constants[19][2] = use_depth; constants[19][3] = debug_depth;
            std::copy(sun_direction, sun_direction + 3, constants[20]); constants[20][3] = shadow_strength;
            constants[21][0] = .5f; constants[21][1] = .9f; constants[21][2] = .1f;
            constants[22][0] = brightness; constants[22][1] = height_gradient; constants[22][2] = variation; constants[22][3] = 255;
            constants[23][0] = float(viewport.Width) / depth_desc.Width; constants[23][1] = float(viewport.Height) / depth_desc.Height;
            constants[23][2] = float(viewport.X) / depth_desc.Width; constants[23][3] = float(viewport.Y) / depth_desc.Height;
            constants[25][1] = float(weapon_fog);
            constants[25][2] = float(render_divisor);
            constants[25][3] = float(bilateral_resolve);
            std::copy(ambient_tint, ambient_tint + 4, constants[26]);
            constants[27][0] = billow_speed; constants[27][1] = wisp_speed;
            if (cloud) {
                constants[27][2] = cod2_smoke::inverse_front(*cloud, cloud->phase(view.time));
                constants[27][3] = cod2_smoke::fringe_width(edge_softness);
            }
            constants[28][0] = 1.f / rendered->projection[10];
            constants[28][1] = -rendered->projection[14] / rendered->projection[10];
            const bool has_mask = weapon_mask.resolve(device, backend_serial);
            if (has_mask) {
                constants[29][0] = 1.f;
                constants[29][1] = float(depth_desc.Width) / weapon_mask.target.Width;
                constants[29][2] = float(depth_desc.Height) / weapon_mask.target.Height;
            }
            // Approximate eye-to-muzzle line: 30 inches forward, four right, six down.
            // Exact animated silhouette coverage is retained; only its fog is coarse.
            for (int i = 0; i < 3; ++i)
                constants[30][i] = view.axis[0][i] * weapon_forward - view.axis[1][i] * weapon_right + view.axis[2][i] * weapon_up;
            constants[30][3] = std::sqrt(weapon_forward * weapon_forward + weapon_right * weapon_right + weapon_up * weapon_up);
            constants[31][0] = weapon_spread; constants[31][1] = weapon_forward; constants[31][2] = weapon_up;
            device->SetVertexShader(nullptr); device->SetPixelShader(march_shader);
            device->SetPixelShaderConstantF(0, &constants[0][0], constant_count);
            device->SetTexture(0, first ? first->density.Get() : nullptr);
            device->SetTexture(1, noise.Get()); device->SetTexture(2, depth);
            device->SetTexture(3, first ? first->light.Get() : nullptr);
            device->SetTexture(6, has_mask ? weapon_mask.texture.Get() : nullptr);
            // Bind all declared 3D samplers, even if the game left 2D textures in unused slots.
            for (unsigned n = 1; grouped && n < group.members.size(); ++n) {
                const unsigned sampler = 10 + (n - 1) * 2;
                const auto* slot = n < group.count ? group.members[n] : first;
                device->SetTexture(sampler, slot->density.Get());
                device->SetTexture(sampler + 1, slot->light.Get());
            }
            for (unsigned sampler = 0; sampler < (grouped ? 16u : 10u); ++sampler)
            {
                for (auto axis : {D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV, D3DSAMP_ADDRESSW}) device->SetSamplerState(sampler, axis, sampler == 1 ? D3DTADDRESS_WRAP : D3DTADDRESS_CLAMP);
                const auto filter = sampler == 2 || (sampler >= 4 && sampler < 10 && sampler != 8) ? D3DTEXF_POINT : D3DTEXF_LINEAR;
                device->SetSamplerState(sampler, D3DSAMP_MINFILTER, filter);
                device->SetSamplerState(sampler, D3DSAMP_MAGFILTER, filter);
                const bool mips = sampler < 2 || (sampler >= 10 && sampler % 2 == 0);
                device->SetSamplerState(sampler, D3DSAMP_MIPFILTER, mips ? D3DTEXF_LINEAR : D3DTEXF_NONE);
                device->SetSamplerState(sampler, D3DSAMP_SRGBTEXTURE, FALSE);
                device->SetSamplerState(sampler, D3DSAMP_MAXMIPLEVEL, 0);
                device->SetSamplerState(sampler, D3DSAMP_MIPMAPLODBIAS, 0);
            }
            device->SetRenderState(D3DRS_ZENABLE, FALSE); device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
            device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE); device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
            device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE); device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
            device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD); device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
            device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
            device->SetRenderState(D3DRS_STENCILENABLE, FALSE); device->SetRenderState(D3DRS_FOGENABLE, FALSE);
            device->SetRenderState(D3DRS_COLORWRITEENABLE, 15); device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
            device->SetRenderState(D3DRS_MULTISAMPLEMASK, 0xffffffff);
            // Bound/aliased depth: a texture cannot be sampled while it is the depth-stencil, so the
            // game's binding comes back when this pass returns (state blocks do not cover it).
            struct RebindDepth { IDirect3DDevice9* device; ComPtr<IDirect3DSurface9> surface;
                IDirect3DBaseTexture9* alias = nullptr;
                ~RebindDepth() {
                    if (!surface) return;
                    ComPtr<IDirect3DBaseTexture9> current;
                    if (alias && SUCCEEDED(device->GetTexture(9, &current)) && current.Get() == alias)
                        device->SetTexture(9, nullptr);
                    device->SetDepthStencilSurface(surface.Get());
                } } rebind{device, {}};
            // All groups in this view share the same opaque scene and weapon mask.
            // Smoke never writes scene depth. Repeating the native MSAA resolve
            // after a smoke pass can stall the driver.
            if (model_depth && !reuse_depth) {
                const auto depth_status = scene_depth_resolve.capture(device, weapon_mask_shader.Get(), viewport);
                if (SUCCEEDED(depth_status)) {
                    if (scene_depth_resolve.sampled_depth_must_unbind()) {
                        device->GetDepthStencilSurface(&rebind.surface);
                        device->SetDepthStencilSurface(nullptr);
                        rebind.alias = scene_depth_resolve.texture.Get();
                    }
                    device->SetTexture(9, scene_depth_resolve.texture.Get());
                    constants[32][0] = model_depth ? 1.f : 0.f;
                    constants[32][1] = float(depth_desc.Width) / scene_depth_resolve.width;
                    constants[32][2] = float(depth_desc.Height) / scene_depth_resolve.height;

                } else {
                    if (scene_depth_resolve.multisampled && !multisample_announced) {
                        multisample_announced = true;
                        console("MSAA depth capture unavailable (mode=%s NVAPI=%d); normal smoke",
                            scene_depth_resolve.mode_name(), scene_depth_resolve.nvidia.status);
                    }
                    state->Apply(); replacement_ready = false; return false;
                }
                device->SetPixelShaderConstantF(32, constants[32], 1);
                if (!merge_scene_depth(device, viewport, depth_desc)) {
                    state->Apply(); replacement_ready = false; return false;
                }
            }
            if (model_depth && FAILED(device->SetTexture(2, merged_scene_depth.Get()))) {
                state->Apply(); replacement_ready = false; return false;
            }
            if (prewarm) {
                state->Apply();
                if (!occlusion_ready) {
                    console("volumetric smoke active");
                }
                occlusion_ready = true; replacement_ready = true;
                return false;
            }
            device->SetTexture(9, nullptr);
            constants[29][3] = constants[29][0] > .5f && draw_weapon_probes(device, viewport, grouped) ? 1.f : 0.f;
            device->SetPixelShaderConstantF(29, constants[29], 1);
            device->SetTexture(8, constants[29][3] > .5f ? weapon_probe_integral.Get() : nullptr);
            const cod2_smoke::ScissorViewport scissor_view{viewport.X, viewport.Y, viewport.Width, viewport.Height};
            const auto reduced_w = cod2_smoke::reduced_dimension(viewport.Width, render_divisor);
            const auto reduced_h = cod2_smoke::reduced_dimension(viewport.Height, render_divisor);
            auto scissor = cod2_smoke::full_scissors(scissor_view, reduced_w, reduced_h,
                debug_depth ? cod2_smoke::ScissorReason::debug : cod2_smoke::ScissorReason::disabled);
            if (scissor_enabled && !debug_depth) {
                cod2_smoke::ScissorCamera camera{};
                std::copy(view.eye, view.eye + 3, camera.eye);
                std::copy(view.axis[0], view.axis[0] + 3, camera.forward);
                for (int i = 0; i < 3; ++i) camera.right[i] = -view.axis[1][i];
                std::copy(view.axis[2], view.axis[2] + 3, camera.up);
                camera.tan_x = view.tan_x; camera.tan_y = view.tan_y; camera.near_z = view.near_z;
                // Weapon fog uses approximate eye-to-muzzle probes, then shades
                // the real silhouette. Its pixels need not project inside the
                // world box, so retain the full view if any probe can reach it.
                const float probe_radius = std::sqrt(weapon_forward * weapon_forward + weapon_right * weapon_right
                    + (std::abs(weapon_up) + weapon_spread) * (std::abs(weapon_up) + weapon_spread));
                const float fallback_radius = weapon_depth * std::sqrt(1 + view.tan_x * view.tan_x + view.tan_y * view.tan_y);
                camera.eye_radius = constants[29][0] > .5f ? std::max(probe_radius, fallback_radius) : 0;
                scissor = cod2_smoke::projected_scissors(group.minimum, group.maximum, camera, scissor_view, reduced_w, reduced_h);
            }
            last_scissor_plan = scissor; ++scissor_groups;
            // A filtered mask would blend background colour back across the gun edge.
            // Use the replay's private depth for complementary per-sample tests instead.
            ComPtr<IDirect3DSurface9> scene_surface, colour;
            D3DSURFACE_DESC target{};
            const bool sample_coverage = has_mask && weapon_mask.coverage
                && SUCCEEDED(device->GetRenderTarget(0, &colour)) && SUCCEEDED(colour->GetDesc(&target))
                && weapon_mask.matches(target) && SUCCEEDED(device->GetDepthStencilSurface(&scene_surface))
                && SUCCEEDED(device->SetDepthStencilSurface(weapon_mask.coverage.Get()));
            if (sample_coverage) {
                constants[29][0] = 0;
                device->SetPixelShaderConstantF(29, constants[29], 1);
                device->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS, TRUE);
                device->SetRenderState(D3DRS_ZENABLE, TRUE);
                device->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
                device->SetRenderState(D3DRS_DEPTHBIAS, 0);
                device->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS, 0);
            }
            HRESULT result = render_divisor == 1 || debug_depth ? S_FALSE : draw_reduced(device, viewport, scissor, sample_coverage, grouped, render_divisor);
            if (result == S_FALSE)
            {
                render_divisor = 1;
                constants[25][0] = 0;
                device->SetPixelShaderConstantF(25, constants[25], 1);
                device->SetPixelShader(march_shader);
                result = apply_smoke_scissor(device, scissor.full, viewport, scissor.reason);
                if (SUCCEEDED(result)) result = draw_quad(device, viewport);
            }
            if (sample_coverage) {
                if (SUCCEEDED(result) && weapon_fog) {
                    constants[29][0] = 2;
                    constants[25][0] = 0;
                    device->SetPixelShaderConstantF(29, constants[29], 1);
                    device->SetPixelShaderConstantF(25, constants[25], 1);
                    device->SetRenderState(D3DRS_ZFUNC, D3DCMP_GREATER);
                    result = device->SetPixelShader(march_shader);
                    if (SUCCEEDED(result)) result = draw_quad(device, viewport);
                }
                if (FAILED(device->SetDepthStencilSurface(scene_surface.Get()))) result = E_FAIL;
            }
            state->Apply();
            occlusion_ready = SUCCEEDED(result);
            replacement_ready = occlusion_ready;
            {
                std::lock_guard guard(console_mutex);
                status_depth = scene_depth_resolve.mode_name();
                last_draw = {viewport.Width, viewport.Height, depth_desc.Width, depth_desc.Height,
                    unsigned(scene_depth_resolve.sample_type), group.count, sample_coverage ? "per-sample" : has_mask ? "texture" : "none",
                    SUCCEEDED(result) ? render_divisor : 0u};
            }
        return SUCCEEDED(result);
    }

    void suspend_smoke() {
        replacement_ready = false; need_weapon_mask = false;
        early_fx_serial = composited_serial = 0; particle_fog.reset();
        volume_slots.clear();
    }

    bool draw(const PassView* rendered, const Refdef& submitted)
    {
        try
        {
            auto* device = d3d9_device;
            if (!device) return false;
            if (!rendered) return false;
            Refdef view = submitted;
            const auto unit = [](const float* v) {
                const float length = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
                return std::isfinite(length) && std::abs(length - 1) < .01f;
            };
            if (!unit(rendered->axis[0]) || !unit(rendered->axis[1]) || !unit(rendered->axis[2])
                || !std::isfinite(rendered->projection[0]) || !std::isfinite(rendered->projection[5])
                || std::abs(rendered->projection[0]) < .01f || std::abs(rendered->projection[5]) < .01f)
            { replacement_ready = false; return false; }
            std::copy(rendered->eye, rendered->eye + 3, view.eye);
            memcpy(view.axis, rendered->axis, sizeof(view.axis));
            view.tan_x = 1.f / std::abs(rendered->projection[0]);
            view.tan_y = 1.f / std::abs(rendered->projection[5]);
            view.x = rendered->x; view.y = rendered->y; view.width = rendered->width; view.height = rendered->height;
            view.time = rendered->time; view.near_z = rendered->near_z;
            if (view.width < 100 || view.height < 100 || view.tan_x <= 0 || view.tan_x > 4) return false;
            scene_time = view.time;
            apply_policy();
            if (!policy_valid) { suspend_smoke(); return false; }
            if (!initialize_gpu(device)) { replacement_ready = false; return false; }
            if (map_reload_requested.exchange(false)) map_name.clear();
            if (!load_map()) return false;

            if (!enabled) { suspend_smoke(); return false; }
            // Use the engine's float-Z sampler binding. The named RT slot is a different, empty image here.
            auto* depth_image = *reinterpret_cast<void**>(cod2_renderer + 0x1d4898);
            IDirect3DBaseTexture9* depth = depth_image ? *reinterpret_cast<IDirect3DBaseTexture9**>(static_cast<char*>(depth_image) + 4) : nullptr;
            const auto* feather = *reinterpret_cast<const unsigned char**>(cod2_renderer + 0x1ce694);
            const bool float_z_fresh = depth && feather && feather[8] != 0;
            if (!depth && !model_depth) { replacement_ready = false; return false; }

            // Use game time for both growth and fade. No simulation catch-up is needed.
            last_tick = int(int64_t(scene_time) * 64 / 1000);
            std::deque<Event> due;
            { std::lock_guard lock(event_mutex); due.swap(events); }
            for (const auto& event : due) {
                auto slot = std::make_shared<VolumeSlot>();
                slot->cloud = cod2_smoke::LocalCloud(event.p, event.time + 62, cloud_policy);
                if (power_of_two_volumes) slot->cloud.layout.dims[2] = 32;
                volume_slots.push_back(std::move(slot));
            }
            std::erase_if(volume_slots, [](const auto& slot) {
                return slot->cloud.age(scene_time) >= slot->cloud.duration;
            });
            need_weapon_mask = !volume_slots.empty();
            if (volume_slots.empty()) {
                if (!debug_depth && occlusion_ready) replacement_ready = true;
                else draw_volume(device, rendered, view, depth, float_z_fresh, {}, 2);
                return false;
            }
            for (auto& slot : volume_slots) {
                const float phase = slot->cloud.phase(scene_time);
                if (phase != slot->phase) {
                    slot->phase = phase;
                    ++slot->revision;
                    slot->dirty = true;
                }
            }
            service_volumes(device);
            std::vector<const VolumeSlot*> visible;
            for (const auto& slot : volume_slots)
                if (volume_ready(slot)) visible.push_back(slot.get());
            bool ready = true, composited = false;
            unsigned resolution;
            { std::lock_guard guard(camera_mutex); resolution = requested_resolution; }
            for (const auto& group : cod2_smoke::group_clouds(std::move(visible), view.eye, group_shader != nullptr)) {
                const unsigned divisor = cod2_smoke::group_resolution(resolution, view, group);
                composited |= draw_volume(device, rendered, view, depth, float_z_fresh, group, divisor, composited);
                ready &= replacement_ready.load();
            }
            replacement_ready = ready;
            return ready && composited;

        }
        catch (const std::exception& error) { replacement_ready = false; console("smoke failed: %s", error.what()); return false; }
    }

}

namespace {

    bool world_drawn = false;
    unsigned last_drawn_serial = 0;
    thread_local bool drawing_smoke = false;

    // Bound depth mode: the game rebinding the depth-stencil it started with would drop our INTZ surface.
    HRESULT WINAPI depth_stencil_hook(IDirect3DDevice9* device, IDirect3DSurface9* surface) {
        if (device == renderer_device && surface && surface == scene_depth_resolve.replaced.Get() && scene_depth_resolve.bound_surface)
            surface = scene_depth_resolve.bound_surface.Get();
        return original_set_depth_stencil(device, surface);
    }

    HRESULT WINAPI reset_device(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters) {
        if (device != renderer_device) return original_reset(device, parameters);
        release_reset_resources();
        const auto result = original_reset(device, parameters);
        if (SUCCEEDED(result)) gpu_failed = false;
        return result;
    }

    void draw_before_ui(bool flush_tessellation = true) {
        const unsigned serial = backend_serial;
        if (!policy_requested.load() || drawing_smoke || !serial || serial == last_drawn_serial) return;
        if (clientState != CLIENT_STATE_ACTIVE) return;
        const Refdef view = backend_view;
        if (!view.time || view.width < 100) return;
        if (flush_tessellation) renderer_flushTess();
        const GfxViewParms* params = backEnd.viewParms;
        if (!params) return;
        PassView pass{};
        std::memcpy(pass.eye, params->origin, sizeof(params->origin));
        std::memcpy(pass.axis, params->axis, sizeof(pass.axis));
        std::memcpy(pass.view_matrix, &params->viewMatrix, sizeof(pass.view_matrix));
        std::memcpy(pass.projection, &params->projectionMatrix, sizeof(pass.projection));
        std::memcpy(pass.view_projection, &params->viewProjectionMatrix, sizeof(pass.view_projection));
        std::memcpy(pass.inverse_view_projection, &params->inverseViewProjectionMatrix, sizeof(pass.inverse_view_projection));
        pass.x = params->x; pass.y = params->y; pass.width = params->width; pass.height = params->height;
        pass.time = view.time;
        pass.near_z = -pass.projection[14] / pass.projection[10];
        last_drawn_serial = serial;
        drawing_smoke = true;
        if (draw(&pass, view)) composited_serial = serial;
        drawing_smoke = false;
    }

    void refresh_particle_fog() {
        if (particle_fog.extinction != extinction || particle_fog.edge_softness != edge_softness) particle_fog.reset();
        particle_fog.begin({backend_view.eye[0], backend_view.eye[1], backend_view.eye[2]}, backend_view.time);
        particle_fog.extinction = extinction; particle_fog.edge_softness = edge_softness;
        particle_fog.regions.clear();
        for (const auto& slot : volume_slots)
            if (slot->prepared) particle_fog.regions.push_back({
                slot->prepared, cod2_smoke::inverse_front(slot->cloud, slot->phase)
            });
    }

    bool draw_before_particle(IDirect3DDevice9* device) {
        if (!fx_after_smoke || drawing_smoke || capturing_weapon || !cod2_renderer
            || !backend_serial || !need_weapon_mask || !world_drawn) return false;
        const bool pending = world_drawn && backend_serial != last_drawn_serial;
        if (!pending && early_fx_serial != backend_serial) return false;
        // Verified RB_EndTessSurface / RB_DrawSingleTechnique material binding.
        // FX poly surfaces reach the backend through the world draw lists, not
        // the generic command-32 triangle submission used by the first attempt.
        const void* material = *reinterpret_cast<const void**>(cod2_renderer + 0x9817bc);
        if (!material) return false;
        auto found = particle_materials.find(material);
        if (found == particle_materials.end()) {
            const char* name = nullptr; SIZE_T copied = 0; char text[128]{};
            const bool readable = ReadProcessMemory(GetCurrentProcess(), material, &name, sizeof(name), &copied)
                && name && ReadProcessMemory(GetCurrentProcess(), name, text, sizeof(text) - 1, &copied);
            found = particle_materials.emplace(material, readable && cod2_smoke::grenade_particle_material(text)).first;
        }
        if (pending && !found->second) return false;
        D3DVIEWPORT9 viewport{}; ComPtr<IDirect3DSurface9> target; D3DSURFACE_DESC description{};
        if (FAILED(device->GetViewport(&viewport)) || viewport.MaxZ < .5f
            || FAILED(device->GetRenderTarget(0, &target)) || !target || FAILED(target->GetDesc(&description))
            || description.Format == D3DFMT_R32F || description.Format == D3DFMT_A32B32G32R32F) return false;
        const bool weapon_ready = weapon_mask.current(backend_serial);
        if (!pending) {
            if (early_fx_serial != backend_serial) return false;
            DWORD blend = FALSE;
            if (FAILED(device->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend)) || !blend) return false;
            // Once smoke is composited, all compatible blended world batches need attenuation.
            return fx_attenuation;
        }
        if (!weapon_ready) return false;
        // The FX's own tessellation is already uploaded and about to draw. Do
        // not flush it recursively. The smoke pass captures/restores all D3D
        // state, including vertex/index buffers, before the original FX draw.
        cod2_smoke::ParticleDrawState pending_state;
        if (!pending_state.capture(device)) {
            return false;
        }
        draw_before_ui(false);
        const bool restored = pending_state.restore(device);
        if (!restored) {
            fx_after_smoke = false;
        }
        if (restored && composited_serial == backend_serial) {
            early_fx_serial = backend_serial;
            refresh_particle_fog();
        }
        return fx_attenuation && early_fx_serial == backend_serial;
    }

    std::optional<HRESULT> draw_fogged_particle(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, INT base,
        UINT minimum_vertex, UINT vertices, UINT start, UINT primitives) {
        DWORD blend_enabled = 0, writes_depth = 1, source = 0, destination = 0;
        device->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend_enabled); device->GetRenderState(D3DRS_ZWRITEENABLE, &writes_depth);
        device->GetRenderState(D3DRS_SRCBLEND, &source); device->GetRenderState(D3DRS_DESTBLEND, &destination);
        if (!blend_enabled || writes_depth) return {};
        cod2_smoke::ParticleBlend blend;
        if (source == D3DBLEND_SRCALPHA && (destination == D3DBLEND_INVSRCALPHA || destination == D3DBLEND_ONE)) blend = cod2_smoke::ParticleBlend::alpha;
        else if (source == D3DBLEND_ONE && destination == D3DBLEND_ONE) blend = cod2_smoke::ParticleBlend::additive;
        else if (source == D3DBLEND_ONE && destination == D3DBLEND_INVSRCALPHA) blend = cod2_smoke::ParticleBlend::premultiplied;
        else return {};
        // RB_DrawTessSurface's normal path uploads this interleaved CPU tessellation
        // to a dynamic GPU stream. Only override a draw that exactly matches it.
        const auto count = *reinterpret_cast<const unsigned*>(cod2_renderer + 0x9817d4);
        const auto index_count = *reinterpret_cast<const unsigned*>(cod2_renderer + 0x9817d0);
        if (type != D3DPT_TRIANGLELIST || minimum_vertex || vertices != count || count > cod2_smoke::maximum_particle_vertices || !count
            || index_count != primitives * 3 || index_count > count * 6) return {};
        ComPtr<IDirect3DVertexBuffer9> native_buffer; UINT offset = 0, stride = 0;
        ComPtr<IDirect3DVertexDeclaration9> declaration;
        D3DVERTEXELEMENT9 elements[MAXD3DDECLLENGTH + 1]{}; UINT element_count = std::size(elements);
        if (FAILED(device->GetStreamSource(0, &native_buffer, &offset, &stride)) || !native_buffer
            || stride != cod2_smoke::particle_vertex_stride || FAILED(device->GetVertexDeclaration(&declaration)) || !declaration
            || FAILED(declaration->GetDeclaration(elements, &element_count))) return {};
        if (!cod2_smoke::particle_vertex_elements(std::span(elements, element_count))) return {};
        const auto* indices = *reinterpret_cast<const uint16_t**>(cod2_renderer + 0x9817b0);
        if (!indices) return {};
        particle_vertices.scratch.resize(size_t(count) * stride);
        std::memcpy(particle_vertices.scratch.data(), reinterpret_cast<const void*>(cod2_renderer + 0x927000), particle_vertices.scratch.size());
        const auto stats = cod2_smoke::fog_particle_vertices(particle_vertices.scratch, std::span(indices, index_count), blend,
            [](const auto& centre) { return particle_fog.transmission(centre); });
        if (!stats.changed) { return {}; }
        if (FAILED(particle_vertices.upload(device))) { return {}; }
        // Native indices refer to the CPU batch's 0..N-1 vertices. Its original
        // BaseVertexIndex was just the allocation offset in the engine GPU ring.
        HRESULT restored = S_OK;
        const auto result = cod2_smoke::draw_particle_stream(device, particle_vertices.buffer.Get(), native_buffer.Get(), offset, stride,
            [&](bool replacement) { return original_draw_indexed(device, type, replacement ? 0 : base, minimum_vertex, vertices, start, primitives); }, restored);
        if (FAILED(restored)) fx_after_smoke = false;
        return result;
    }

    HRESULT WINAPI viewport_hook(IDirect3DDevice9* device, const D3DVIEWPORT9* viewport) {
        if (device == renderer_device && !capturing_weapon && !drawing_smoke && viewport)
            weapon_viewport = viewport->MaxZ > viewport->MinZ && viewport->MaxZ < .5f;
        return original_set_viewport(device, viewport);
    }

    HRESULT WINAPI indexed_hook(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, INT base,
        UINT minimum_vertex, UINT vertices, UINT start, UINT primitives) {
        if (device != renderer_device || !policy_requested || !need_weapon_mask)
            return original_draw_indexed(device, type, base, minimum_vertex, vertices, start, primitives);
        const bool fog = draw_before_particle(device);
        const auto fogged = fog ? draw_fogged_particle(device, type, base, minimum_vertex, vertices, start, primitives) : std::nullopt;
        const HRESULT original_result = fogged ? *fogged : original_draw_indexed(device, type, base, minimum_vertex, vertices, start, primitives);
        if (FAILED(original_result) || !need_weapon_mask || !weapon_viewport || drawing_smoke || capturing_weapon
            || !weapon_mask_shader) return original_result;
        D3DVIEWPORT9 viewport{};
        if (FAILED(device->GetViewport(&viewport)) || viewport.MaxZ >= .5f || viewport.MaxZ <= viewport.MinZ) {
            weapon_viewport = false;
            return original_result;
        }
        std::array<ComPtr<IDirect3DSurface9>, 4> saved_targets;
        ComPtr<IDirect3DSurface9> saved_depth;
        for (unsigned i = 0; i < render_targets; ++i) device->GetRenderTarget(i, &saved_targets[i]);
        if (!saved_targets[0]) return original_result;
        D3DSURFACE_DESC description{};
        if (FAILED(saved_targets[0]->GetDesc(&description))) return original_result;
        if (description.Format == D3DFMT_R32F) return original_result;
        if (!weapon_mask.ensure(device, description, split_compositor)) return original_result;
        if (!weapon_state && FAILED(device->CreateStateBlock(D3DSBT_ALL, &weapon_state))) return original_result;
        if (FAILED(weapon_state->Capture())) return original_result;
        device->GetDepthStencilSurface(&saved_depth);
        capturing_weapon = true;
        device->SetTexture(6, nullptr);
        for (unsigned i = 1; i < render_targets; ++i) device->SetRenderTarget(i, nullptr);
        device->SetDepthStencilSurface(nullptr);
        const bool msaa = weapon_mask.msaa != nullptr;
        HRESULT bound = device->SetRenderTarget(0, msaa ? weapon_mask.msaa.Get() : weapon_mask.surface.Get());
        if (SUCCEEDED(bound) && msaa) bound = device->SetDepthStencilSurface(weapon_mask.coverage.Get());
        if (SUCCEEDED(bound) && !weapon_mask.current(backend_serial)) {
            device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
            bound = device->Clear(0, nullptr, D3DCLEAR_TARGET | (msaa ? D3DCLEAR_ZBUFFER : 0), 0, 1, 0);
        }
        if (SUCCEEDED(bound)) {
            device->SetViewport(&viewport);
            device->SetPixelShader(weapon_mask_shader.Get());
            device->SetRenderState(D3DRS_ZENABLE, msaa);
            device->SetRenderState(D3DRS_ZWRITEENABLE, msaa);
            device->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
            device->SetRenderState(D3DRS_DEPTHBIAS, 0);
            device->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS, 0);
            device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
            device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
            device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
            device->SetRenderState(D3DRS_FOGENABLE, FALSE);
            device->SetRenderState(D3DRS_COLORWRITEENABLE, 15);
            device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
            device->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
            device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
            device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
            device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
            bound = original_draw_indexed(device, type, base, minimum_vertex, vertices, start, primitives);
        }
        weapon_mask.serial = SUCCEEDED(bound) ? backend_serial : 0;
        weapon_mask.dirty = msaa;
        if (msaa) device->SetDepthStencilSurface(nullptr);
        for (unsigned i = 0; i < render_targets; ++i) device->SetRenderTarget(i, saved_targets[i].Get());
        device->SetDepthStencilSurface(saved_depth.Get());
        weapon_state->Apply();
        capturing_weapon = false;
        return original_result;
    }

}
extern "C" int __cdecl v_smoke_effect(const char* const* definition, const float* position) {

    if (!policy_requested || !replacement_ready || !definition || !*definition || !position) return 0;
    const char* text = *definition;
    if (!cod2_smoke::smoke_grenade_effect(text)) return 0;
    std::lock_guard guard(event_mutex);
    if (!replacement_ready || events.size() >= 128) return 0;
    for (int axis = 0; axis < 3; ++axis)
        if (!std::isfinite(position[axis]) || std::abs(position[axis]) >= 131000) return 0;
    const int time = submitted_time.load();
    for (const auto& known : known_events) {
        float distance = 0;
        for (int axis = 0; axis < 3; ++axis) distance += (position[axis] - known.p[axis]) * (position[axis] - known.p[axis]);
        if (std::abs(int64_t(time) - known.time) <= 500 && distance <= 64) return stock ? 0 : 1;
    }
    events.push_back({{position[0], position[1], position[2]}, time});
    known_events.push_back({{position[0], position[1], position[2]}, time});
    if (known_events.size() > 128) known_events.pop_front();
    return stock ? 0 : 1;
}

void Smoke_BeginScene(const void* data) {
    const auto* camera = static_cast<const refdef_t*>(data);
    backend_view.x = camera->x; backend_view.y = camera->y;
    backend_view.width = camera->width; backend_view.height = camera->height;
    std::memcpy(backend_view.eye, camera->vieworg, sizeof(backend_view.eye));
    std::memcpy(backend_view.axis, camera->viewaxis, sizeof(backend_view.axis));
    backend_view.time = camera->time;
    backend_serial = ++view_serial;
    world_drawn = policy_requested.load();
}

bool v_smoke_earlyComposite() {
    return world_drawn && backend_serial && composited_serial == backend_serial;
}

// Release COM objects before CoD2 resets or destroys the Direct3D device.
void Smoke_ReleaseDevice() {
    world_drawn = false;
    renderer_restoreSmokeDevice();
    if (renderer_device) release_device_resources();
}

// CoD2x submits this after the world even when no HUD commands follow.
// The renderer has already flushed tessellation for its custom command.
void Smoke_EndScene() {
    if (world_drawn && policy_requested.load()) {
        world_drawn = false;
        draw_before_ui(false);
    }
}

void Smoke_Settings(const char* policy, unsigned resolution, const char* map) {
    submitted_time = cg.time;
    std::lock_guard guard(camera_mutex);
    if (requested_map != map) {
        requested_map = map;
        replacement_ready = false;
        map_reload_requested = true;
    }
    if (policy && requested_policy != policy) {
        requested_policy = policy;
        replacement_ready = false;
        policy_requested.store(!requested_policy.empty());
        if (requested_policy.empty()) need_weapon_mask = false;
        if (requested_policy.empty()) map_reload_requested.store(true);
    }
    requested_resolution = resolution == 0 || resolution == 1 || resolution == 4 ? resolution : 2;

}

void Smoke_MapReload() {
    map_reload_requested.store(true);
    replacement_ready = false;
}

// Console lines queued by the renderer; the bridge prints them on the engine's main thread.
int Smoke_PopConsole(char* buffer, unsigned size) {
    if (!buffer || size < 2) return 0;
    std::lock_guard guard(console_mutex);
    if (console_queue.empty()) return 0;
    const auto length = std::min<size_t>(console_queue.front().size(), size - 1);
    std::memcpy(buffer, console_queue.front().data(), length);
    buffer[length] = 0;
    console_queue.pop_front();
    return int(length);
}

// One-line state summary for the v_smoke_status console command.
int Smoke_Status(char* buffer, unsigned size) {
    if (!buffer || size == 0) return 0;
    std::lock_guard guard(console_mutex);
    return std::max(0, snprintf(buffer, size, "gpu=\"%s\" depth=%s map=%s policy=%s ready=%d "
        "last_draw=%ux%u depth_tex=%ux%u msaa=%u mask=%s group=%u rendered=%s last=\"%s\"",
        adapter_name.empty() ? "not initialised" : adapter_name.c_str(), status_depth,
        status_map.empty() ? "(none)" : status_map.c_str(),
        policy_valid ? "valid" : "inactive",
        int(replacement_ready.load()), last_draw.width, last_draw.height, last_draw.depth_width, last_draw.depth_height,
        last_draw.msaa, last_draw.mask, last_draw.clouds, cod2_smoke::resolution_name(last_draw.divisor), last_status.c_str()));
}

void Smoke_Init(uintptr_t base) {
    cod2_renderer = base;
    map_reload_requested = true;
}

void Smoke_Shutdown() {
    replacement_ready = false;
    policy_requested = false;
    volume_slots.clear();
    delete worker;
    worker = nullptr;
    volume_environment.reset();
    cod2_renderer = 0;
}
