// All of the engine's fog for the Vulkan player renderer, in one pass over the scene depth: sun-lit volumetric
// fog with light shafts, distance fog with height falloff, and local fog volumes (Gabor primitives). Writes rgb
// light, a transmittance; player_present_ps composites it over the scene and the sky.
// The CPU twins, with the same terms in the same order, are apply_volumetric_fog (src/render/volumetric_fog.cpp),
// apply_distance_fog (src/render/polygon_renderer.cpp) and trace_cpu_fog (src/render/cpu_fog.cpp). Shadows differ
// in kind: the sun's come from the shadow maps, and from the scene voxel grid beyond them; other rays walk the grid.
#include "common/live_bindings.hlsli"

DVE_LIVE_IMAGE(0,0) Texture2D<float> gSceneDepth : register(t0);
DVE_LIVE_IMAGE(0,0) SamplerState gDepthSampler : register(s0);
DVE_LIVE_BIND(1,0) cbuffer PlayerFogConstants : register(b0) {
    float4x4 gInverseViewProjection;
    float4 gCameraPosition;          // xyz, w frame seed (bits)
    float4 gCameraForwardFar;        // xyz, w far plane
    float4 gViewport;                // xy pixels, z 1: scene grid present, w 1: shadows on
    float4 gSunDirection;            // xyz, w how far a shadow ray looks (m)
    float4 gVolumetricSun;           // rgb light at the ground, w shadow strength
    float4 gVolumetricAmbient;       // rgb light from the sky, w steps
    float4 gVolumetricAlbedo;        // rgb, w anisotropy
    float4 gVolumetric;              // x density (0 off), y falloff, z base height, w farthest distance
    float4 gDistance;                // x density (0 off), y start, z falloff, w base height
    float4 gDistanceColor;           // rgb
    float4 gLocal;                   // x volumes, y most steps, z step (m), w lowest transmittance
    float4 gLocalOptions;            // x bits: 1 lit, 2 volumes shade, 4 jitter; y shadow steps, z shadow distance, w lights
    float4 gLocalSky;                // rgb
    float4 gLocalSun;                // rgb
    float4 gGridOrigin;              // xyz, w cell size
    float4 gGridSize;                // xyz cells, w word offset of the coarse occupancy
    // GpuLiveSunConstants from its camera forward on
    float4 gShadowForwardCount;
    float4 gCascadeSplitFar;
    float4 gShadowAtlasTexelBias;
    float4 gCascadeCenterRadius[4];
    float4 gCascadeRight[4];
    float4 gCascadeUp[4];
    float4 gCascadeForward[4];
    float4 gCascadeDepth[4];
    float4 gCascadeAtlasScaleOffset[4];
    float4 gLamp[16], gUvShadow, gShadowGrid; // four lamps of four rows (place and strength, way and cone, colour and reach, shadow maps); the black light's maps; common/lamp_maps.hlsli
    float4 gUvPlace, gUvWay, gUvMore;                     // the black light: common/black_light.hlsli
    float4 gCloudShade, gCloudField;                      // shadows of the clouds: common/cloud_shade.hlsli
    float4 gProjector[4];
};
#include "common/cloud_shade.hlsli"
#include "common/black_light.hlsli"
#include "common/lamp_maps.hlsli"
#include "common/scene_voxel_trace.hlsli"
// Volumes (8 each), lights (2 each), then trees and primitives; see pack_fog_volumes in fog_pass.cpp.
DVE_LIVE_BIND(4,0) StructuredBuffer<float4> gFogData : register(t4);
DVE_LIVE_IMAGE(5,0) Texture2D<float> gStaticShadowDepth : register(t5);
DVE_LIVE_IMAGE(5,0) SamplerComparisonState gStaticShadowSampler : register(s5);
DVE_LIVE_IMAGE(6,0) Texture2D<float> gDynamicShadowDepth : register(t6);
DVE_LIVE_IMAGE(6,0) SamplerComparisonState gDynamicShadowSampler : register(s6);

static const float kFogPi = 3.14159265358979F;
static const uint kMaximumFogVolumes = 32u;

uint Hash32(uint v) {
    v = v * 747796405u + 2891336453u;
    const uint word = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u;
    return (word >> 22u) ^ word;
}

bool GridBlocks(float3 p, float3 direction, float reach) {
    if (gViewport.z < 0.5F) return false;
    GridHit hit;
    return TraceSceneGrid(p, direction, reach, hit);
}

// Share of the sun that reaches a point in the air: 1 lit, 1 - strength in shadow.
float SunPastThings(float3 p) {
    if (gViewport.w < 0.5F) return 1.0F;
    const uint count = min((uint)gShadowForwardCount.w, 4u);
    const float viewDepth = dot(p - gCameraPosition.xyz, gShadowForwardCount.xyz);
    if (count > 0u && viewDepth >= 0.0F && viewDepth <= gCascadeSplitFar[count - 1u]) {
        uint c = 0u;
        [unroll] for (uint i = 0u; i < 3u; ++i) if (c == i && c + 1u < count && viewDepth > gCascadeSplitFar[i]) ++c;
        const float radius = max(gCascadeCenterRadius[c].w, 1.0e-5F);
        const float3 relative = p - gCascadeCenterRadius[c].xyz;
        const float2 tile = float2(dot(relative, gCascadeRight[c].xyz), -dot(relative, gCascadeUp[c].xyz)) / radius * 0.5F + 0.5F;
        const float depth = (dot(p, gCascadeForward[c].xyz) - gCascadeDepth[c].x) / max(gCascadeDepth[c].y - gCascadeDepth[c].x, 1.0e-5F);
        if (all(tile >= 0.0F) && all(tile <= 1.0F) && depth <= 1.0F) {
            const float4 place = gCascadeAtlasScaleOffset[c];
            const float2 texel = gShadowAtlasTexelBias.xy;
            const float2 uv = clamp(tile * place.xy + place.zw, place.zw + 0.5F * texel, place.zw + place.xy - 0.5F * texel);
            const float lit = min(gStaticShadowDepth.SampleCmpLevelZero(gStaticShadowSampler, uv, depth),
                                  gDynamicShadowDepth.SampleCmpLevelZero(gDynamicShadowSampler, uv, depth));
            return lerp(1.0F, lit, gVolumetricSun.w);
        }
    }
    return GridBlocks(p, gSunDirection.xyz, gSunDirection.w) ? 1.0F - gVolumetricSun.w : 1.0F;
}
float SunVisibility(float3 p) { return SunPastThings(p) * (gViewport.w < 0.5F ? 1.0F : lerp(1.0F, CloudShade(p, gCloudShade, gCloudField), gVolumetricSun.w)); }

float HenyeyGreenstein(float cosine, float g) {
    const float denominator = max(1.0e-6F, 1.0F + g * g - 2.0F * g * cosine);
    return (1.0F - g * g) / (4.0F * kFogPi * denominator * sqrt(denominator));
}

// (1 - exp(-z)) / z, accurate through z = 0
float MeanFalloff(float z) { return abs(z) < 0.01F ? 1.0F - z * (0.5F - z / 6.0F) : (1.0F - exp(-z)) / z; }

// Optical depth from `from` to `to` along a ray that starts at height0 and climbs `slope` a metre: constant
// density up to the base height, exponential falloff above it.
float FogOpticalDepth(float from, float to, float height0, float slope, float density, float falloff, float base) {
    if (to <= from) return 0.0F;
    const float a = height0 + slope * from - base, b = height0 + slope * to - base, span = to - from;
    if (a <= 0.0F && b <= 0.0F) return density * span;
    if (a >= 0.0F && b >= 0.0F) return density * exp(-falloff * a) * span * MeanFalloff(falloff * slope * span);
    const float cross = clamp(-a / slope, 0.0F, span);   // from `from` to the base height
    if (slope > 0.0F) return density * (cross + (span - cross) * MeanFalloff(falloff * slope * (span - cross)));
    return density * (exp(-falloff * a) * cross * MeanFalloff(falloff * slope * cross) + span - cross);
}

// ---- beams of a lamp and of the black light

// What fog throws from a lamp towards the eye. Samples lie at equal angles as the lamp sees them, so they crowd where the ray passes it.
float3 LampBeam(float3 origin, float3 direction, float reach, bool surface, float jitter, float4 place, float4 way, float4 more, float3 color, float4 shadow) {
    if (place.w <= 0.0F || all(color <= 0.0F)) return 0.0F.xxx;
    const float middle = dot(place.xyz - origin, direction), beside = max(length(place.xyz - origin - direction * middle), 0.02F);
    const float a = atan2(-middle, beside), b = atan2(reach - middle, beside);
    const uint steps = clamp((uint)gVolumetricAmbient.w, 32u, 96u);
    const bool mist = surface && gDistance.x > 0.0F; // it lies in front of things only, as in main
    float3 light = 0.0F.xxx;
    [loop] for (uint i = 0u; i < steps; ++i) {
        const float off = beside * tan(lerp(a, b, (float(i) + jitter) / float(steps))), t = clamp(middle + off, 0.0F, reach), stride = (b - a) * (beside * beside + off * off) / (beside * float(steps));
        const float3 p = origin + direction * t, toward = normalize(place.xyz - p);
        const float e = UltravioletAt(place, way, more, p, toward, 0.0F); if (e <= 1.0e-5F) continue;
        const float thick = gVolumetric.x > 0.0F && t <= gVolumetric.w ? gVolumetric.x * exp(-gVolumetric.y * max(p.y - gVolumetric.z, 0.0F)) : 0.0F;
        const float thin = mist && t >= gDistance.y ? gDistance.x * exp(-gDistance.z * max(p.y - gDistance.w, 0.0F)) : 0.0F; if (thick + thin <= 0.0F) continue;
        float lost = 0.0F;
        if (gVolumetric.x > 0.0F) lost += FogOpticalDepth(0.0F, min(t, gVolumetric.w), origin.y, direction.y, gVolumetric.x, gVolumetric.y, gVolumetric.z);
        if (mist) lost += gDistance.z > 0.0F ? FogOpticalDepth(gDistance.y, t, origin.y, direction.y, gDistance.x, gDistance.z, gDistance.w) : gDistance.x * max(0.0F, t - gDistance.y);
        const float g = gVolumetric.x > 0.0F ? gVolumetricAlbedo.w : 0.3F;
        light += (gVolumetricAlbedo.rgb * thick + 0.9F * thin) * (e * exp(-lost) * stride * HenyeyGreenstein(dot(direction, toward), g) * LampShadowMap(gStaticShadowDepth, gStaticShadowSampler, gDynamicShadowDepth, gDynamicShadowSampler, shadow, gShadowGrid, place.xyz, way.xyz, p, 0.0F.xxx, gShadowAtlasTexelBias.xy, 1u, 0.0F));
    }
    return light * color;
}

float4 VolumetricFog(float3 origin, float3 direction, float reach, uint pixel) {
    const uint steps = max((uint)gVolumetricAmbient.w, 1u);
    const float jitter = float(Hash32(pixel ^ (asuint(gCameraPosition.w) * 0x9E3779B9u)) >> 8u) / 16777216.0F;
    const float stride = reach / float(steps);
    const float3 sun = gVolumetricSun.rgb * (kFogPi * HenyeyGreenstein(dot(direction, gSunDirection.xyz), gVolumetricAlbedo.w));
    const bool sunny = any(gVolumetricSun.rgb > 0.0F), ambient = any(gVolumetricAmbient.rgb > 0.0F);
    float transmittance = 1.0F;
    float3 light = 0.0F.xxx;
    [loop] for (uint i = 0u; i < steps; ++i) {
        const float start = stride * float(i);
        const float keep = exp(-FogOpticalDepth(0.0F, stride, origin.y + direction.y * start, direction.y, gVolumetric.x, gVolumetric.y, gVolumetric.z));
        const float scattered = transmittance * (1.0F - keep);
        if (scattered > 1.0e-6F) {
            const float3 p = origin + direction * (start + stride * jitter);
            float3 here = 0.0F.xxx;
            if (sunny) here += sun * SunVisibility(p);
            if (ambient && !GridBlocks(p, float3(0.0F, 1.0F, 0.0F), gSunDirection.w)) here += gVolumetricAmbient.rgb;
            light += gVolumetricAlbedo.rgb * here * scattered;
        }
        transmittance *= keep;
    }
    return float4(light, transmittance);
}

// ---- local fog volumes

float3 ToVolume(uint volume, float3 p) {
    const uint at = volume * 8u;
    const float4 q = float4(p, 1.0F);
    return float3(dot(gFogData[at], q), dot(gFogData[at + 1u], q), dot(gFogData[at + 2u], q));
}

float VolumeDensity(uint volume, float3 world) {
    const float3 p = ToVolume(volume, world);
    const uint tree = asuint(gFogData[volume * 8u + 7u].x), primitives = asuint(gFogData[volume * 8u + 7u].y);
    float density = 0.0F;
    uint stack[32];
    uint size = 1u;
    stack[0] = 0u;
    [loop] while (size > 0u) {
        --size;
        const float4 low = gFogData[tree + stack[size] * 2u], high = gFogData[tree + stack[size] * 2u + 1u];
        if (any(p < low.xyz) || any(p > high.xyz)) continue;
        const uint first = asuint(low.w), more = asuint(high.w);
        if ((more & 0x80000000u) != 0u) {   // two more boxes
            if (size < 31u) { stack[size++] = first; stack[size++] = more & 0x7FFFFFFFu; }
            continue;
        }
        [loop] for (uint i = first; i < first + more; ++i) {
            const uint at = primitives + i * 4u;
            const float4 q = float4(p, 1.0F);
            const float3 local = float3(dot(gFogData[at], q), dot(gFogData[at + 1u], q), dot(gFogData[at + 2u], q));
            const float4 shape = gFogData[at + 3u];   // opacity, frequency, extent squared
            const float r = dot(local, local);
            if (r > shape.z) continue;
            density += shape.x * exp(-0.5F * r) * (shape.y == 0.0F ? 1.0F : max(0.0F, cos(shape.y * local.x)));
        }
    }
    return max(0.0F, density * gFogData[volume * 8u + 6u].w);
}

bool VolumeInterval(uint volume, float3 origin, float3 direction, inout float low, inout float high) {
    const uint at = volume * 8u;
    const float3 o = ToVolume(volume, origin);
    const float3 d = float3(dot(gFogData[at].xyz, direction), dot(gFogData[at + 1u].xyz, direction), dot(gFogData[at + 2u].xyz, direction));
    const float3 safe = float3(abs(d.x) < 1.0e-12F ? 1.0e-12F : d.x, abs(d.y) < 1.0e-12F ? 1.0e-12F : d.y, abs(d.z) < 1.0e-12F ? 1.0e-12F : d.z);
    const float3 a = (gFogData[at + 3u].xyz - o) / safe, b = (gFogData[at + 4u].xyz - o) / safe;
    const float3 nearest = min(a, b), farthest = max(a, b);
    low = max(low, max(nearest.x, max(nearest.y, nearest.z)));
    high = min(high, min(farthest.x, min(farthest.y, farthest.z)));
    return high > low;
}

// What is left of a light after the fog volumes on its way.
float ThroughVolumes(float3 p, float3 toward, float reach) {
    if (((uint)gLocalOptions.x & 2u) == 0u) return 1.0F;
    const uint volumes = min((uint)gLocal.x, kMaximumFogVolumes), steps = max((uint)gLocalOptions.y, 1u);
    float depth = 0.0F;
    [loop] for (uint v = 0u; v < volumes; ++v) {
        float low = 0.0F, high = reach;
        if (!VolumeInterval(v, p, toward, low, high)) continue;
        const float stride = (high - low) / float(steps);
        [loop] for (uint i = 0u; i < steps; ++i) depth += VolumeDensity(v, p + toward * (low + (float(i) + 0.5F) * stride)) * stride;
    }
    return exp(-depth);
}

float3 LocalLight(float3 p, float3 ray, float g, float sunShare) {
    float3 light = gLocalSky.rgb + gLocalSun.rgb * (HenyeyGreenstein(dot(ray, gSunDirection.xyz), clamp(g, -0.95F, 0.95F)) * sunShare);
    [loop] for (uint k = 0u; k < 4u; ++k) if (gLamp[k * 4u].w > 0.0F) {
        const float4 place = gLamp[k * 4u], way = gLamp[k * 4u + 1u], color = gLamp[k * 4u + 2u];
        const float3 off = place.xyz - p; const float away = max(length(off), 1.0e-3F); const float e = UltravioletAt(place, way, float4(0.0F, 0.0F, -1.0F, color.w), p, off / away, 0.0F);
        if (e > 1.0e-4F) light += color.rgb * (e * HenyeyGreenstein(dot(ray, off / away), clamp(g, -0.95F, 0.95F)) * ThroughVolumes(p, off / away, away) *
            LampShadowMap(gStaticShadowDepth, gStaticShadowSampler, gDynamicShadowDepth, gDynamicShadowSampler, gLamp[k * 4u + 3u], gShadowGrid, place.xyz, way.xyz, p, 0.0F.xxx, gShadowAtlasTexelBias.xy, 1u, 0.0F));
    }
    const uint lamps = (uint)gLocalOptions.w, first = (uint)gLocal.x * 8u;
    [loop] for (uint i = 0u; i < lamps; ++i) {
        const float4 place = gFogData[first + i * 2u], color = gFogData[first + i * 2u + 1u];   // xyz, range; rgb x intensity
        const float3 offset = place.xyz - p;
        const float distance = length(offset);
        if (distance >= place.w || distance < 1.0e-6F) continue;
        const float3 toward = offset / distance;
        if (GridBlocks(p, toward, distance)) continue;
        const float fade = 1.0F - distance / place.w;
        light += color.rgb * (fade * fade / max(distance * distance, 0.01F) * HenyeyGreenstein(dot(ray, toward), clamp(g, -0.95F, 0.95F)) *
                              ThroughVolumes(p, toward, distance));
    }
    return light;
}

// Local volumes and distance fog in one integral, so that overlapping media attenuate each other. The ray is cut
// where a volume starts or ends: a small volume cannot fall between two samples.
float4 LocalFog(float3 origin, float3 direction, float reach, bool surface, uint2 pixel) {
    const uint volumes = min((uint)gLocal.x, kMaximumFogVolumes);
    float lows[kMaximumFogVolumes], highs[kMaximumFogVolumes];
    float cuts[2u * kMaximumFogVolumes + 3u];
    uint count = 0u;
    cuts[count++] = 0.0F; cuts[count++] = reach;
    const bool distanceFog = surface && gDistance.x > 0.0F;
    if (distanceFog && gDistance.y > 0.0F && gDistance.y < reach) cuts[count++] = gDistance.y;
    float stepMeters = gLocal.z;
    [loop] for (uint v = 0u; v < volumes; ++v) {
        float low = 0.0F, high = min(reach, gFogData[v * 8u + 3u].w);
        lows[v] = 1.0F; highs[v] = 0.0F;
        if (!VolumeInterval(v, origin, direction, low, high)) continue;
        lows[v] = low; highs[v] = high;
        cuts[count++] = low; cuts[count++] = high;
        if (gFogData[v * 8u + 4u].w > 0.0F) stepMeters = min(stepMeters, gFogData[v * 8u + 4u].w);
    }
    [loop] for (uint i = 1u; i < count; ++i) {
        const float value = cuts[i];
        uint j = i;
        [loop] while (j > 0u && cuts[j - 1u] > value) { cuts[j] = cuts[j - 1u]; --j; }
        cuts[j] = value;
    }
    float occupied = 0.0F;
    uint k;
    [loop] for (k = 1u; k < count; ++k) {
        const float middle = 0.5F * (cuts[k] + cuts[k - 1u]);
        bool inside = false;
        [loop] for (uint v = 0u; v < volumes; ++v) inside = inside || (middle >= lows[v] && middle <= highs[v]);
        if (inside) occupied += cuts[k] - cuts[k - 1u];
    }
    const float stride = max(stepMeters, occupied / max(gLocal.y, 1.0F));
    const uint options = (uint)gLocalOptions.x;
    const uint frame = asuint(gCameraPosition.w) ^ (pixel.x * 19349663u) ^ (pixel.y * 83492791u);
    float transmittance = 1.0F;
    float3 light = 0.0F.xxx;
    [loop] for (k = 1u; k < count && transmittance > gLocal.w; ++k) {
        const float start = cuts[k - 1u], end = cuts[k], middle = 0.5F * (start + end);
        if (end <= start) continue;
        uint active = 0u;
        [loop] for (uint v = 0u; v < volumes; ++v) if (middle >= lows[v] && middle <= highs[v]) active |= 1u << v;
        const float global = distanceFog && middle >= gDistance.y ? gDistance.x : 0.0F;
        if (active == 0u && global <= 0.0F) continue;
        const uint parts = active == 0u ? 1u : max(1u, (uint)ceil((end - start) / stride));
        const float d = (end - start) / float(parts);
        [loop] for (uint j = 0u; j < parts && transmittance > gLocal.w; ++j) {
            float offset = 0.5F;
            if ((options & 4u) != 0u) {
                uint seed = (j + 1u) * 747796405u + k * 2891336453u + frame * 277803737u;
                seed = (seed ^ (seed >> 16u)) * 2246822519u; seed ^= seed >> 13u;
                offset = (float(seed & 0xFFFFFFu) + 0.5F) / 16777216.0F;
            }
            const float3 p = origin + direction * (start + (float(j) + offset) * d);
            float extinction = global;
            float3 source = gDistanceColor.rgb * global;
            float sunShare = -1.0F;
            [loop] for (uint v = 0u; v < volumes; ++v) {
                if ((active & (1u << v)) == 0u) continue;
                const float density = VolumeDensity(v, p);
                if (density <= 0.0F) continue;
                extinction += density;
                const float4 tint = gFogData[v * 8u + 5u];
                float3 scattered = tint.rgb;
                if ((options & 1u) != 0u) {
                    if (sunShare < 0.0F) sunShare = SunVisibility(p) * ThroughVolumes(p, gSunDirection.xyz, gLocalOptions.z);
                    scattered *= LocalLight(p, direction, tint.w, sunShare);
                }
                source += (scattered + gFogData[v * 8u + 6u].rgb) * density;
            }
            if (extinction > 0.0F) {
                const float keep = exp(-extinction * d);
                light += source * (transmittance * (1.0F - keep) / extinction);
                transmittance *= keep;
            }
        }
    }
    return float4(light, transmittance);
}

float3 WorldAt(float2 uv, float depth) {
    const float4 world = mul(gInverseViewProjection, float4(uv * 2.0F - 1.0F, depth, 1.0F));
    return world.xyz / world.w;
}

#ifdef DVE_R3V
#include "common/r3v_fog.hlsli"
#endif
float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const float3 origin = gCameraPosition.xyz;
    const float depth = gSceneDepth.SampleLevel(gDepthSampler, uv, 0.0F);
    const bool surface = depth < 1.0F;
    // The near half of the depth range keeps the far plane out of the ray's direction.
    const float3 direction = normalize(WorldAt(uv, 0.5F) - origin);
    const float far = gCameraForwardFar.w / max(dot(direction, gCameraForwardFar.xyz), 1.0e-3F);
    const float reach = surface ? length(WorldAt(uv, depth) - origin) : far;
    const uint2 pixel = uint2(position.xy);
    float4 fog = float4(0.0F, 0.0F, 0.0F, 1.0F);   // light, transmittance
    if (gVolumetric.x > 0.0F) {
        const float march = surface ? min(reach, gVolumetric.w) : gVolumetric.w;
        fog = VolumetricFog(origin, direction, march, pixel.y * (uint)gViewport.x + pixel.x);
    }
    if (gLocal.x > 0.0F) {
        const float4 local = LocalFog(origin, direction, reach, surface, pixel);
        fog = float4(fog.rgb * local.a + local.rgb, fog.a * local.a);
    } else if (surface && gDistance.x > 0.0F) {
        const float keep = exp(-(gDistance.z > 0.0F
            ? FogOpticalDepth(gDistance.y, reach, origin.y, direction.y, gDistance.x, gDistance.z, gDistance.w)
            : gDistance.x * max(0.0F, reach - gDistance.y)));
        fog = float4(fog.rgb * keep + gDistanceColor.rgb * (1.0F - keep), fog.a * keep);
    }
    if (gUvPlace.w > 0.0F || max(max(gLamp[0].w, gLamp[4].w), max(gLamp[8].w, gLamp[12].w)) > 0.0F) {
        const float jitter = float(Hash32((pixel.y * (uint)gViewport.x + pixel.x) ^ (asuint(gCameraPosition.w) * 0x9E3779B9u) ^ 0x51u) >> 8u) / 16777216.0F, farthest = surface ? reach : min(reach, 200.0F);
        [loop] for (uint k = 0u; k < 4u; ++k) fog.rgb += LampBeam(origin, direction, farthest, surface, jitter, gLamp[k * 4u], gLamp[k * 4u + 1u], float4(0.0F, 0.0F, -1.0F, gLamp[k * 4u + 2u].w), gLamp[k * 4u + 2u].rgb, gLamp[k * 4u + 3u]);
        fog.rgb += LampBeam(origin, direction, farthest, surface, jitter, gUvPlace, gUvWay, gUvMore, VioletOf(gUvMore), gUvShadow);
    }
#ifdef DVE_R3V
    fog.rgb += R3vFog(origin, direction, min(reach, gVolumetric.w), surface && reach<=gVolumetric.w);
#endif
    if (surface && gProjector[0].w>0) {
        const float3 delta=WorldAt(uv,depth)-gProjector[0].xyz;
        const float z=dot(delta,gProjector[1].xyz);
        const uint side=(uint)gProjector[0].w;
        const float width=z*gProjector[2].w;
        const float2 xy=float2(dot(delta,gProjector[2].xyz),dot(delta,gProjector[3].xyz));
        if (z>0 && all(abs(xy)<width*.5) && length(delta)<=gProjector[3].w) {
            const float2 texel=(xy/width+.5)*side-.5;
            const float2 weight=frac(texel);
            // Filter each tap after the visibility test to keep shadows intact.
            [unroll] for (int j=0;j<2;++j) [unroll] for (int i=0;i<2;++i) {
                const int2 p=clamp((int2)floor(texel)+int2(i,j),0,(int)side-1);
                const uint slot=(uint)gProjector[1].w+2*(p.y*side+p.x);
                const float4 hit=gFogData[slot], plane=gFogData[slot+1];
                if (hit.w>0 && abs(dot(delta,plane.xyz)-plane.w)<.001+.00025*z)
                    fog.rgb+=hit.rgb*fog.a*(i?weight.x:1-weight.x)*(j?weight.y:1-weight.y);
            }
        }
    }
    return fog;
}
