// RealTimeParticle smoke/fire volume for the Vulkan player renderer: marches the volume from the
// camera to the scene depth and writes rgb light, a transmittance. player_present_ps composites it
// over the scene and the sky before exposure and tonemapping. The CPU twin, with the same terms in
// the same order, is composite_rtp_volume_hdr in src/player/rtp_volume_pass.cpp.
#include "common/live_bindings.hlsli"

DVE_LIVE_IMAGE(0,0) Texture2D<float> gSceneDepth : register(t0);
DVE_LIVE_IMAGE(0,0) SamplerState gDepthSampler : register(s0);
DVE_LIVE_BIND(1,0) cbuffer RtpVolumeConstants : register(b0) {
    float4x4 gInverseViewProjection;
    float4 gCameraPosition;          // xyz, w largest number of march steps
    float4 gBoundsMinimumCell;       // xyz, w cell size in metres
    float4 gBoundsMaximumEmission;   // xyz, w blackbody radiance scale
    uint4 gGridLights;               // cells x, y, z, flame light count
    float4 gExtinction;              // x smoke, y flame (1/m), z table minimum K, w table range K
    float4 gSmokeAlbedo;
    float4 gFlameGlow;               // radiance of flame that glows cold
    float4 gSunRadiance;
    float4 gSkyRadiance;
    float4 gGroundRadiance;
    float4 gLightPositionRadius[4];
    float4 gLightIntensity[4];
    float4 gBlackbody[96];
};
// Two words per cell: half density | half flame << 16; unorm16 kelvin / 4096 | sun << 16 | sky << 24.
DVE_LIVE_BIND(2,0) StructuredBuffer<uint> gCells : register(t2);

struct CellSample { float density; float flame; float kelvin; float sun; float sky; };

CellSample SampleCells(float3 position) {
    const float3 p = clamp(position - 0.5F, 0.0F.xxx, float3(gGridLights.xyz) - 1.0F);
    const uint3 low = uint3(p);
    const uint3 high = min(low + 1u, gGridLights.xyz - 1u);
    const float3 t = p - float3(low);
    CellSample sum = (CellSample)0;
    [unroll] for (uint corner = 0u; corner < 8u; ++corner) {
        const bool3 upper = bool3((corner & 1u) != 0u, (corner & 2u) != 0u, (corner & 4u) != 0u);
        const float3 share = float3(upper.x ? t.x : 1.0F - t.x, upper.y ? t.y : 1.0F - t.y, upper.z ? t.z : 1.0F - t.z);
        const float weight = share.x * share.y * share.z;
        const uint3 c = uint3(upper.x ? high.x : low.x, upper.y ? high.y : low.y, upper.z ? high.z : low.z);
        const uint index = ((c.z * gGridLights.y + c.y) * gGridLights.x + c.x) * 2u;
        const uint soot = gCells[index], state = gCells[index + 1u];
        sum.density += weight * f16tof32(soot & 0xFFFFu);
        sum.flame += weight * f16tof32(soot >> 16u);
        sum.kelvin += weight * float(state & 0xFFFFu) * (4096.0F / 65535.0F);
        sum.sun += weight * float((state >> 16u) & 0xFFu) / 255.0F;
        sum.sky += weight * float(state >> 24u) / 255.0F;
    }
    return sum;
}

float3 LookupBlackbody(float kelvin) {
    if (kelvin <= gExtinction.z) return 0.0F.xxx;
    const float position = min((kelvin - gExtinction.z) / gExtinction.w, 1.0F) * 95.0F;
    const uint low = min(uint(position), 94u);
    return lerp(gBlackbody[low].rgb, gBlackbody[low + 1u].rgb, position - float(low));
}

float3 WorldAt(float2 uv, float depth) {
    const float4 world = mul(gInverseViewProjection, float4(uv * 2.0F - 1.0F, depth, 1.0F));
    return world.xyz / world.w;
}

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const float4 empty = float4(0.0F, 0.0F, 0.0F, 1.0F);
    const float3 origin = gCameraPosition.xyz;
    const float depth = gSceneDepth.SampleLevel(gDepthSampler, uv, 0.0F);
    // The near half of the depth range keeps the far plane out of the ray's direction.
    const float3 direction = normalize(WorldAt(uv, 0.5F) - origin);
    const float3 safe = float3(abs(direction.x) < 1.0e-7F ? 1.0e-7F : direction.x,
                               abs(direction.y) < 1.0e-7F ? 1.0e-7F : direction.y,
                               abs(direction.z) < 1.0e-7F ? 1.0e-7F : direction.z);
    const float3 a = (gBoundsMinimumCell.xyz - origin) / safe, b = (gBoundsMaximumEmission.xyz - origin) / safe;
    const float3 nearest = min(a, b), farthest = max(a, b);
    const float enter = max(max(nearest.x, nearest.y), max(nearest.z, 0.0F));
    float leave = min(farthest.x, min(farthest.y, farthest.z));
    if (depth < 1.0F) leave = min(leave, length(WorldAt(uv, depth) - origin));
    if (leave <= enter) return empty;

    const float cell = gBoundsMinimumCell.w;
    const float steps = clamp(ceil((leave - enter) / (0.75F * cell)), 1.0F, gCameraPosition.w);
    const float stride = (leave - enter) / steps;
    float transmittance = 1.0F;
    float3 light = 0.0F.xxx;
    [loop] for (float march = 0.5F; march < steps && transmittance > 0.004F; march += 1.0F) {
        const float3 p = origin + direction * (enter + march * stride);
        const CellSample s = SampleCells((p - gBoundsMinimumCell.xyz) / cell);
        const float smoke = s.density * gExtinction.x, flame = s.flame * gExtinction.y;
        const float extinction = smoke + flame;
        if (extinction < 1.0e-4F) continue;
        const float softSun = sqrt(s.sun);
        float3 incoming = gSunRadiance.rgb * 0.25F * (s.sun + 0.5F * softSun + 0.25F * sqrt(softSun)) +
                          gSkyRadiance.rgb * 0.5F * s.sky + gGroundRadiance.rgb * (0.25F + 0.25F * s.sky);
        [loop] for (uint i = 0u; i < min(gGridLights.w, 4u); ++i) {
            const float3 offset = p - gLightPositionRadius[i].xyz;
            incoming += gLightIntensity[i].rgb * (0.0795774715F /
                (dot(offset, offset) + gLightPositionRadius[i].w * gLightPositionRadius[i].w));
        }
        const float3 glow = LookupBlackbody(s.kelvin) * gBoundsMaximumEmission.w;
        const float keep = exp(-extinction * stride);
        light += transmittance * (1.0F - keep) / extinction *
                 (smoke * (gSmokeAlbedo.rgb * incoming + (1.0F.xxx - gSmokeAlbedo.rgb) * glow) + flame * (glow + gFlameGlow.rgb));
        transmittance *= keep;
    }
    return float4(light, transmittance);
}
