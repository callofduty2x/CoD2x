#ifndef SMOKE_SELF_SHADOW
#define SMOKE_SELF_SHADOW 0
#endif
#ifndef SMOKE_RISING_WISPS
#define SMOKE_RISING_WISPS 0
#endif
#ifndef SMOKE_WEAPON_PROBES
#define SMOKE_WEAPON_PROBES 12
#endif
#ifndef SMOKE_WEAPON_TEXTURE_WIDTH
#define SMOKE_WEAPON_TEXTURE_WIDTH 16
#endif
#ifndef SMOKE_WEAPON_LINES
#define SMOKE_WEAPON_LINES 3
#endif
#ifndef SMOKE_WEAPON_TEXTURE_HEIGHT
#define SMOKE_WEAPON_TEXTURE_HEIGHT 4
#endif
sampler3D density_volume : register(s0);
sampler3D noise_volume : register(s1);
sampler2D scene_depth : register(s2);
sampler3D light_volume : register(s3);
sampler2D half_colour : register(s4);
sampler2D half_depth : register(s5);
sampler2D weapon_silhouette : register(s6);
sampler2D weapon_probe_texture : register(s7);
sampler2D weapon_fog_texture : register(s8);
sampler2D native_scene_depth : register(s9);
#if SMOKE_GROUP
// The six remaining SM3 samplers hold three more density/lighting pairs.
sampler3D density1 : register(s10);
sampler3D light1 : register(s11);
sampler3D density2 : register(s12);
sampler3D light2 : register(s13);
sampler3D density3 : register(s14);
sampler3D light3 : register(s15);
float4 anchor1 : register(c10);
float4 extent1 : register(c11);
float4 anchor2 : register(c12);
float4 extent2 : register(c13);
float4 anchor3 : register(c14);
float4 extent3 : register(c15);
#endif
float4 group_info : register(c16); // cloud count, base offset in texture coordinates, lower height fraction
float4 eye : register(c0);
float4 forward : register(c1);
float4 right : register(c2);
float4 up : register(c3);
float4 field_min : register(c4);
float4 field_extent : register(c5);
float4 box_min : register(c6);
float4 box_max : register(c7);
float4 settings : register(c8); // time, extinction, world step, depth multiplier
float4 anchor : register(c9); // xy centre, z base, w top
float4 shape : register(c17); // billow tile, strength, edge softness, grid height in dome heights
float4 detail : register(c18); // wisp tile, strength, rise, body normalizer
float4 screen : register(c19); // full viewport inverse size, depth on, depth debug
float4 sun : register(c20); // direction towards sun, self-shadow blend
float4 lighting : register(c21); // ambient, sunlight, forward scattering
float4 look : register(c22); // brightness, gradient, variation, variation tile
float4 depth_uv : register(c23); // viewport scale and offset within depth texture
float4 half_info : register(c24); // inverse size, size
float4 mode : register(c25); // reduced march, inside-cloud weapon fog, divisor, bilateral resolve
float4 ambient_tint : register(c26); // optional RGB tint, blend
float4 animation : register(c27); // billow speed, wisp speed, inverse bloom fraction, inward fringe width

float4 cod2_depth : register(c28); // reciprocal projection Z scale, near plane
float4 cod2_weapon : register(c29); // 0 world, 1 texture mask, 2 weapon pass; depth-to-mask scale; probe fog ready
float4 weapon_line : register(c30); // approximate eye-to-muzzle vector, world length
float4 weapon_profile : register(c31); // vertical spread, forward distance, vertical offset
float4 native_depth_info : register(c32); // enabled, float-Z-to-native UV scale, float-Z refreshed

bool weapon_sample(float2 depth_coord)
{
    // A resolved depth sample can come from the gun even at partial coverage.
    return cod2_weapon.x > .5 && tex2Dlod(weapon_silhouette, float4(depth_coord * cod2_weapon.yz, 0, 0)).r > 0;
}

bool is_weapon(float2 uv)
{
    return cod2_weapon.x > 1.5 || weapon_sample(uv * depth_uv.xy + depth_uv.zw);
}

float combined_raw_z(float2 p)
{
    // r_zFeather can disable updates while leaving the old texture bound.
    // Native depth remains authoritative; never take the minimum with stale float-Z.
    float raw = 908066.816;
    [branch] if (native_depth_info.w > .5) raw = tex2Dlod(scene_depth, float4(p, 0, 0)).r;
    [branch] if (native_depth_info.x > .5)
    {
        // Native depth includes opaque rigid/skinned meshes and alpha-tested
        // cutouts. Exclude the depth-hacked weapon; it has its own near-eye fog.
        bool weapon = weapon_sample(p);
        float z = tex2Dlod(native_scene_depth, float4(p * native_depth_info.yz, 0, 0)).r;
        float a = 1 / cod2_depth.x, b = -cod2_depth.y * a;
        if (!weapon && z >= 0 && z < a - 1e-7)
            raw = min(raw, max(0, a * b / (z - a) + b));
    }
    return raw;
}

float scene_raw_z(float2 p) { return tex2Dlod(scene_depth, float4(p, 0, 0)).r; }

float scene_z(float2 uv, bool reduced)
{
    float2 p = uv * depth_uv.xy + depth_uv.zw;
    float d;
    if (reduced)
    {
        [branch] if (mode.z > 2.5)
        {
            d = 3.402823e38;
            float2 pixel = screen.xy * depth_uv.xy;
            [loop] for (int y = 0; y < 4; ++y)
            {
                [unroll] for (int x = 0; x < 4; ++x)
                    d = min(d, scene_raw_z(p + (float2(x, y) - 1.5) * pixel));
            }
        }
        else
        {
        float2 o = screen.xy * depth_uv.xy * .5;
        d = min(min(scene_raw_z(p - o), scene_raw_z(p + float2(o.x, -o.y))),
                min(scene_raw_z(p + float2(-o.x, o.y)), scene_raw_z(p + o)));
        }
    }
    else d = scene_raw_z(p);
    return (d * cod2_depth.x + cod2_depth.y) * settings.w;
}

float density_sample(int index, float4 coord)
{
#if SMOKE_GROUP
    [branch] if (index == 1) return tex3Dlod(density1, coord).r;
    [branch] if (index == 2) return tex3Dlod(density2, coord).r;
    [branch] if (index == 3) return tex3Dlod(density3, coord).r;
#endif
    return tex3Dlod(density_volume, coord).r;
}

float density_at(float3 p, float footprint, out float2 drift, int index, float4 cloud, float3 uvw, float front)
{
    drift = 0;
    if (any(uvw < 0) || any(uvw > 1)) return -1;
    float near_density = density_sample(index, float4(uvw, 2.5));
    if (near_density <= 0) return -1;
    float gate = saturate(near_density * detail.w * 4);
    float3 local = p - cloud.xyz;
    float billow_time = settings.x * animation.x, wisp_time = settings.x * animation.y;
    float s, c; sincos(billow_time * .1, s, c);
    float3 q = float3(c * local.x - s * local.y, s * local.x + c * local.y, local.z - detail.z * billow_time);
#if SMOKE_RISING_WISPS
    float z = local.z / max(1, cloud.w - cloud.z);
    // Limit lateral drift to the upper part of the cloud.
    float lift = saturate(z);
    q *= float3(.44, .44, .31);
    float lod = max(0, log2(max(footprint * 56 / shape.x, 1)));
    float4 n = tex3Dlod(noise_volume, float4(q / shape.x, lod));
    float3 flow = n.bag - .5;
    // Narrow edges expose the full displacement, so keep their outline tighter.
    float strength = shape.y * lerp(.34, 1, saturate(animation.w * 2.5));
    drift = flow.zx;
    float3 warp = clamp(flow * float3(.075, .075, -.16) * strength, -.105, .085);
    warp.xy = clamp(warp.xy, -.04, .04) - float2(c, s) * (.02 * shape.y * lift * lift);
    warp.z *= saturate(abs(z) * 2);
#else
    float lod = max(0, log2(max(footprint * 128 / shape.x, 1)));
    float4 n = tex3Dlod(noise_volume, float4(q / shape.x, lod));
    // Bend the density boundary with the same moving billows that shade the rim.
    // Clamp the offset so the opaque core and the contact with the ground stay intact.
    float3 warp = clamp(n.gba - .5, -.4, .4) * float3(.035, .035, .051) * shape.y;
    warp.z *= saturate(abs(local.z) / max(1, cloud.w - cloud.z) * 4);
#endif
    // Keep the original world-space displacement as the grid grows downwards.
    warp.z *= 1.6 / shape.w;
    float body = saturate(density_sample(index, float4(uvw + warp, 1.5)) * detail.w);
    float base_surface = (body - .5) * 4;
    float softness = clamp(footprint * .12, shape.z, 1.5);
    if (base_surface + (abs(shape.y) + abs(detail.y)) * gate < -softness) return 0;
    float billow = (dot(n.gba, float3(.55, .3, .15)) - .5) * 2 * shape.y;
#if SMOKE_RISING_WISPS
    // Stretch fine strands upward and advect them with the broader flow.
    float3 wisp_p = local + flow * detail.x * .95 - float3(0, 0, detail.z * wisp_time * 2.3);
    wisp_p.xy += wisp_p.z * float2(.24, -.18);
    wisp_p.z *= .55;
    float wisp_lod = max(0, log2(max(footprint * 128 / detail.x, 1)));
    float4 fine = tex3Dlod(noise_volume, float4(wisp_p / detail.x, wisp_lod));
    float wisp = dot(fine.rgb - .5, float3(.55, .30, .15));
    float displacement = billow + wisp * 2.4 * detail.y;
#else
    float3 wisp_p = local + (n.gba - .5) * detail.x * .5 - float3(0, 0, detail.z * wisp_time * 2.3);
    float wisp_lod = max(0, log2(max(footprint * 128 / detail.x, 1)));
    float wisp = tex3Dlod(noise_volume, float4(wisp_p / detail.x, wisp_lod)).r;
    float displacement = billow + (wisp - .5) * 2 * detail.y;
#endif
    // Keep erosion in the outer density band, including at high artist strengths.
    float erosion = saturate((.95 - body) / .3);
    displacement = max(displacement, displacement * erosion);
    float surface = base_surface + displacement * gate;
    // Spread the transition across the low-density fringe without thinning the core.
    float density = smoothstep(-softness, 1.5 * softness, surface);
#if !SMOKE_RISING_WISPS
    float z = local.z / max(1, cloud.w - cloud.z);
#endif
    // A grazing ray can cross dozens of samples. Thin the whole outer layer
    // so the accumulated opacity builds gradually toward the dense center.
    [branch] if (animation.w > 0) {
        float3 dome = float3((uvw.xy + warp.xy - .5) * 2.5, z + warp.z * shape.w);
        dome.z *= dome.z < 0 ? 1 / group_info.z : .65 + .35 * dome.z;
        float inward = 1 - dot(dome, dome) * front + .12 * displacement * gate;
        float t = saturate(inward / animation.w);
        density *= lerp(1, .018 + .982 * t * t * t, saturate(animation.w * 5));
    }
    // Keep filtering inside the rounded underside, including for high noise strengths.
    return density * smoothstep(-group_info.z, -.75 * group_info.z, z);
}

float3 smoke_colour(float3 p, float height, float2 drift)
{
#if SMOKE_RISING_WISPS
    float3 q = (p - float3(0, 0, detail.z * settings.x)) / look.w;
    q.xy = (q.xy + q.z * float2(.09, -.05)) * 1.35 + drift * .087;
    float4 noise = tex3Dlod(noise_volume, float4(q, 0));
    float n = dot(noise, float4(.68, .10, .14, .08)) * 2 - 1;
#else
    float4 noise = tex3Dlod(noise_volume, float4((p - float3(0, 0, detail.z * settings.x)) / look.w, 0));
    float n = dot(noise.rgb, float3(.80, .12, .08)) * 2 - 1;
#endif
    // Height is relative to the grenade. Tint only the lower part of the cloud.
    float ground = 1 - smoothstep(.04, .48, height);
    float shade = (1 - look.y * (.6 * (1 - height) + .4 * ground)) * max(.1, 1 + look.z * n);
    return lerp(float3(.98, .99, 1), float3(1, .95, .87), ground) * shade * look.x;
}

float smoke_phase(float3 ray)
{
#if SMOKE_SELF_SHADOW
    float g = lighting.z, cosine = dot(ray, sun.xyz);
    return (1 - g * g) / pow(max(1 + g * g - 2 * g * cosine, .001), 1.5);
#else
    return 1;
#endif
}

float3 smoke_lighting(float3 uvw, float phase, int index)
{
#if SMOKE_SELF_SHADOW
    // One cached lookup: RGB reuses the map's existing baked light grid, alpha
    // carries smoke self-transmittance. Shared by world rays and weapon probes.
    float4 cache;
#if SMOKE_GROUP
    [branch] if (index == 1) cache = tex3Dlod(light1, float4(uvw, 0));
    else if (index == 2) cache = tex3Dlod(light2, float4(uvw, 0));
    else if (index == 3) cache = tex3Dlod(light3, float4(uvw, 0));
    else
#endif
    cache = tex3Dlod(light_volume, float4(uvw, 0));
    return cache.rgb * lerp(1, lighting.x + lighting.y * cache.a * phase, sun.w);
#else
    return 1;
#endif
}

// Integrate a single medium. Use the densest cloud at each point, as for particle
// attenuation, and blend local lighting by density before applying extinction.
float4 medium(float3 p, float footprint, float phase)
{
    float3 colour = 0;
    float weight = 0, peak = -1;
#if SMOKE_GROUP
    [loop] for (int i = 0; i < int(group_info.x); ++i)
#else
    const int i = 0;
#endif
    {
        float4 cloud = anchor;
        float3 uvw = (p - field_min.xyz) / field_extent.xyz;
        float front = animation.z;
#if SMOKE_GROUP
        if (i > 0) {
            cloud = i == 1 ? anchor1 : (i == 2 ? anchor2 : anchor3);
            float4 size = i == 1 ? extent1 : (i == 2 ? extent2 : extent3);
            uvw = (p - cloud.xyz) / size.xyz + float3(.5, .5, group_info.y);
            front = size.w;
        }
#endif
        float2 drift;
        float density = density_at(p, footprint, drift, i, cloud, uvw, front);
        peak = max(peak, density);
        if (density > 0) {
            float height = saturate((p.z - cloud.z) / max(1, cloud.w - cloud.z));
            float3 lit = smoke_colour(p, height, drift) * smoke_lighting(uvw, phase, i);
#if SMOKE_GROUP
            colour += density * lit;
            weight += density;
#else
            colour = lit;
#endif
        }
    }
#if SMOKE_GROUP
    colour /= max(weight, 1e-6);
#endif
    return float4(colour, peak);
}

float weapon_line_index(float2 uv)
{
    return min(floor(uv.y * SMOKE_WEAPON_LINES), SMOKE_WEAPON_LINES - 1);
}

float3 weapon_probe_line(float index)
{
    return weapon_line.xyz + up.xyz * (1 - index * 2 / (SMOKE_WEAPON_LINES - 1)) * weapon_profile.x;
}

// Twelve expensive density/noise evaluations on each of three lines for the whole weapon.
float4 weapon_probe(float2 uv : TEXCOORD0) : COLOR0
{
    float index = min(floor(uv.x * SMOKE_WEAPON_PROBES), SMOKE_WEAPON_PROBES - 1);
    float3 probe_ray = weapon_probe_line(weapon_line_index(uv));
    float3 p = eye.xyz + probe_ray * ((index + .5) / SMOKE_WEAPON_PROBES);
    float4 fog = medium(p, length(probe_ray) / (2 * SMOKE_WEAPON_PROBES), smoke_phase(normalize(probe_ray)));
    return float4(fog.rgb * lerp(1, ambient_tint.rgb, ambient_tint.w), max(0, fog.a));
}

// Build thirteen cumulative values, including clear air at distance zero.
// This tiny pass reads cached RGBA probes; it never evaluates density or noise.
float4 weapon_integrate(float2 uv : TEXCOORD0) : COLOR0
{
    int count = min(int(floor(uv.x * (SMOKE_WEAPON_PROBES + 1))), SMOKE_WEAPON_PROBES);
    float row = weapon_line_index(uv);
    float step_length = length(weapon_probe_line(row)) / SMOKE_WEAPON_PROBES;
    float transmission = 1;
    float3 colour = 0;
    [loop] for (int i = 0; i < SMOKE_WEAPON_PROBES; ++i)
    {
        if (i >= count) break;
        float4 probe = tex2Dlod(weapon_probe_texture,
            float4((i + .5) / SMOKE_WEAPON_TEXTURE_WIDTH, (row + .5) / SMOKE_WEAPON_TEXTURE_HEIGHT, 0, 0));
        float opacity = 1 - exp(-probe.a * settings.y * step_length);
        colour += transmission * opacity * probe.rgb;
        transmission *= 1 - opacity;
    }
    float raw_opacity = 1 - transmission, opacity = saturate(raw_opacity / .99);
    return float4(colour * opacity / max(raw_opacity, 1e-6), opacity);
}

// Cap world integration at the same opacity used by the opaque output.
static const float opaque_transmission = .01;
static const float opaque_tolerance = .0000001;

float4 march(float2 uv, bool reduced, bool weapon, out float depth)
{
    // CoD2's float-Z excludes first-person geometry. Integrate only the short
    // eye-to-weapon segment on its silhouette, never the distant world cloud.
    depth = weapon ? 14 : scene_z(uv, reduced);
    if (weapon && mode.y < .5) return 0;
    if (screen.w > .5) return float4(depth / 3000, depth / 3000, depth / 3000, 1);
    float2 ndc = uv * float2(2, -2) + float2(-1, 1);
    float3 ray = normalize(forward.xyz + right.xyz * ndc.x * right.w + up.xyz * ndc.y * up.w);
    float3 inv_ray = 1 / (ray + 1e-8);
    float3 a = (box_min.xyz - eye.xyz) * inv_ray, b = (box_max.xyz - eye.xyz) * inv_ray;
    float3 lo = min(a, b), hi = max(a, b);
    float start = max(0, max(lo.x, max(lo.y, lo.z)));
    float end = min(hi.x, min(hi.y, hi.z));
#if !SMOKE_GROUP
    // Bound the march to the dome plus its soft fringe. In normalized coordinates
    // the lower lobe fits inside the same ellipsoid as the upper half.
    float3 scale = float3(2.5, 2.5, shape.w) / field_extent.xyz;
    float3 origin = (eye.xyz - anchor.xyz) * scale;
    float3 direction = ray * scale;
    float aa = dot(direction, direction);
    float bb = dot(origin, direction);
    float disc = bb * bb - aa * (dot(origin, origin) - 1.25 * 1.25);
    if (disc <= 0) return 0;
    float half_span = sqrt(disc);
    start = max(start, (-bb - half_span) / aa);
    end = min(end, (-bb + half_span) / aa);
#endif
    // Keep the world sampling grid independent of opaque scene depth. Otherwise
    // a wall changes dt, jitter and density LOD for all smoke in front of it,
    // imprinting its silhouette into the cloud's colour even at full opacity.
    float volume_span = max(0, end - start);
    if (weapon || screen.z > .5)
    {
        end = min(end, max(0, depth) / max(dot(ray, forward.xyz), .001));
    }
    if (end <= start) return 0;
    // Four midpoint samples cover the entire short weapon segment. Randomizing
    // its start would vary the sample count by one and visibly dither the gun.
    float dt = weapon ? (end - start) * .25 : max(settings.z, volume_span / 127);
    float2 pixel = floor(uv / (reduced ? half_info.xy : screen.xy));
    float jitter = frac(52.9829189 * frac(dot(pixel, float2(.06711056, .00583715))));
    // Anchor the sampling phase in world space when the eye moves along a ray.
    float distance = start + dt * (weapon ? .5 : frac(jitter - (start + dot(eye.xyz, ray)) / dt));
    float transmission = 1;
    float3 colour = 0;
    float phase = smoke_phase(ray);
    float pixel_cone = 2 * up.w * (reduced ? half_info.y : screen.y);
    // Keep the loop counter immutable in the body: FXC's SM3 lowering of the
    // previous counter += 3 / continue path emitted an immediate negative-bound exit.
    [loop] for (int sample_index = 0; sample_index < 128; ++sample_index)
    {
        if (distance >= end || transmission <= (weapon ? .004 : opaque_transmission + opaque_tolerance)) break;
        float3 p = eye.xyz + ray * distance;
        float4 fog = medium(p, max(dt * .5, distance * pixel_cone), phase);
        float density = fog.a;
        if (density < 0 && dt <= 10) { distance += dt * 4; continue; }
        if (density > 0)
        {
            float opacity = 1 - exp(-density * settings.y * min(dt, end - distance));
            if (!weapon) opacity = min(opacity, max(0, 1 - opaque_transmission / transmission));
            colour += transmission * opacity * fog.rgb;
            transmission *= 1 - opacity;
        }
        distance += dt;
    }
    const bool opaque = !weapon && transmission <= opaque_transmission + opaque_tolerance;
    if (opaque) {
        transmission = opaque_transmission;
        // Cache the depth where the ray became opaque. Geometry behind that point
        // must not change the reconstruction weights or trigger a sharper redraw.
        depth = min(depth, distance * dot(ray, forward.xyz));
    }
    float raw_opacity = 1 - transmission;
    float opacity = opaque ? 1 : saturate(raw_opacity / (1 - opaque_transmission));
    // Renormalize premultiplied colour with the opaque core; keep the fringe soft.
    colour *= opacity / max(raw_opacity, 1e-6);
    return float4(colour * lerp(1, ambient_tint.rgb, ambient_tint.w), opacity);
}

float4 cached_weapon_colour(float2 uv)
{
    // Broad hands-to-muzzle depth approximation, including ADS. The native
    // silhouette still supplies exact coverage during bob/reload animation.
    float distance = saturate(.3 + (1 - uv.y) * 1.4);
    float vertical = (1 - 2 * uv.y) * up.w * weapon_profile.y;
    float row = saturate((weapon_profile.z + weapon_profile.x - vertical) / (2 * weapon_profile.x))
        * (SMOKE_WEAPON_LINES - 1);
    return tex2Dlod(weapon_fog_texture,
        float4((distance * SMOKE_WEAPON_PROBES + .5) / SMOKE_WEAPON_TEXTURE_WIDTH,
            (row + .5) / SMOKE_WEAPON_TEXTURE_HEIGHT, 0, 0));
}

float4 weapon_colour(float2 uv)
{
    if (mode.y < .5) return 0;
    [branch] if (cod2_weapon.w > .5) return cached_weapon_colour(uv);
    float unused_depth;
    return march(uv, false, true, unused_depth);
}

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
    [branch] if (mode.x < .5 && is_weapon(uv)) return weapon_colour(uv);
    float depth;
    return march(uv, mode.x > .5, false, depth);
}

struct MarchOutput { float4 colour : COLOR0; float4 depth : COLOR1; };
MarchOutput main_cached(float2 uv : TEXCOORD0)
{
    MarchOutput result;
    result.depth = 0;
    result.colour = march(uv, true, false, result.depth.x);
    return result;
}

float4 reconstruct(float2 uv, bool cached, out float accepted, out float mismatch, out float tolerance)
{
    float2 p = uv * half_info.zw - .5;
    float2 f = frac(p), base = (floor(p) + .5) * half_info.xy;
    float2 offsets[4] = {float2(0, 0), float2(1, 0), float2(0, 1), float2(1, 1)};
    float weights[4] = {(1-f.x)*(1-f.y), f.x*(1-f.y), (1-f.x)*f.y, f.x*f.y};
    // Background surfaces beyond the volume cannot obscure any of its samples.
    float3 back = lerp(box_min.xyz, box_max.xyz, step(0, forward.xyz));
    float far_depth = dot(back - eye.xyz, forward.xyz);
    float depth = min(scene_z(uv, false), far_depth);
    tolerance = max(3, abs(depth) * .01);
    float4 colour = 0;
    mismatch = 0; accepted = 0;
    [unroll] for (int i = 0; i < 4; ++i)
    {
        float2 tap = clamp(base + offsets[i] * half_info.xy, half_info.xy * .5, 1 - half_info.xy * .5);
        float tap_depth = cached ? tex2Dlod(half_depth, float4(tap, 0, 0)).r : scene_z(tap, true);
        float4 sample_colour = tex2Dlod(half_colour, float4(tap, 0, 0));
        tap_depth = min(tap_depth, far_depth);
        float difference = abs(tap_depth - depth);
        // Reuse fully covered taps for any more distant surface. Keep rejecting
        // nearer foreground geometry, including railings and narrow cutouts.
        if (sample_colour.a >= 1 && depth >= tap_depth) difference = 0;
        mismatch = max(mismatch, difference);
        float weight = weights[i] * (mode.w > .5 ? float(difference <= tolerance) : 1);
        accepted += weight;
        colour += sample_colour * weight;
    }
    return colour;
}

float4 resolve(float2 uv, bool cached)
{
    [branch] if (is_weapon(uv)) return weapon_colour(uv);
    float accepted, mismatch, tolerance;
    float4 colour = reconstruct(uv, cached, accepted, mismatch, tolerance);
    // Reject foreign surfaces; only re-march when no depth-compatible tap remains.
    [branch] if (mode.w > .5 ? accepted < .001 : mismatch > tolerance)
    { float unused_depth; return march(uv, false, false, unused_depth); }
    return colour / max(accepted, .001);
}

float4 composite(float2 uv : TEXCOORD0) : COLOR0 { return resolve(uv, false); }
float4 composite_cached(float2 uv : TEXCOORD0) : COLOR0 { return resolve(uv, true); }
float4 weapon_mask() : COLOR0 { return 1; }
float4 merge_depth(float2 uv : TEXCOORD0) : COLOR0 { return combined_raw_z(uv * depth_uv.xy + depth_uv.zw); }

// Lightweight reconstruction contains no world/weapon raymarch. Rejected
// pixels leave stencil zero for the unchanged full shader's repair pass.
float4 composite_cached_fast(float2 uv : TEXCOORD0) : COLOR0
{
    [branch] if (is_weapon(uv)) {
        if (mode.y < .5) return 0;
        [branch] if (cod2_weapon.w <= .5) { clip(-1); return 0; }
        return cached_weapon_colour(uv);
    }
    float accepted, mismatch, tolerance;
    float4 colour = reconstruct(uv, true, accepted, mismatch, tolerance);
    clip(mode.w > .5 ? accepted - .001 : tolerance - mismatch);
    return colour / max(accepted, .001);
}
