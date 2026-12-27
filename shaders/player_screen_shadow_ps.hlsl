// Shadows that are worked out once for each pixel of the screen, after ambient occlusion and contact shadows and into
// the same picture: from distance fields, virtual shadow maps, soft spots under things, and flat shadows on a floor.
// Red: ambient occlusion. Green, blue, alpha: what is left of the sun, the lamp and the black light.
#include "common/player_screen_geometry.hlsli"
DVE_LIVE_BIND(2,0) cbuffer PlayerScreenShadowConstants : register(b2) {
    float4 gField;          // x cells along a side, y grids, z metres a ray looks (0: no field), w 1: ambient occlusion and contact shadows are there
    float4 gFieldPlace[8];  // origin and cell size of each grid
    float4 gFieldSun;       // x 1: the sun is asked, y tangent of its radius, z metres from the camera where its shadow maps end (0: it has none)
    float4 gFieldLamps;     // x, y 1: the lamp, the black light are asked; z, w their radii (m)
    float4 gBlobs;          // x how many spots, y strength
    float4 gPlanar;         // x 1: there are flat shadows, y strength, z height of the floor
    float4 gBaked;          // x width of a baked cell (0: none), y cells in the table, z darkness of corners, w strength
    float4 gBakedAirPlace, gBakedAirStep, gBakedAirSize;
    float4 gExact;          // x 1: there are stencil or ray-traced shadows, y strength
};
DVE_LIVE_BIND(3,0) StructuredBuffer<uint> gFieldCells : register(t2);
DVE_LIVE_BIND(4,0) StructuredBuffer<float4> gBlobData : register(t3); // two rows each: foot and radius; height
DVE_LIVE_IMAGE(5,0) Texture2D<float4> gBefore : register(t4);
DVE_LIVE_IMAGE(5,0) SamplerState gBeforeSampler : register(s4);
DVE_LIVE_IMAGE(6,0) Texture2D<float> gPlanarDepth : register(t5);
DVE_LIVE_IMAGE(6,0) SamplerState gPlanarSampler : register(s5);
#include "common/distance_field.hlsli"
#define DVE_VIRTUAL_CONSTANTS 7
DVE_LIVE_BIND(8,0) StructuredBuffer<uint> gVirtualTable : register(t20);
DVE_LIVE_IMAGE(9,0) Texture2D<float> gVirtualStill : register(t21);
DVE_LIVE_IMAGE(9,0) SamplerComparisonState gVirtualStillSampler : register(s21);
DVE_LIVE_IMAGE(10,0) Texture2D<float> gVirtualMoving : register(t22);
DVE_LIVE_IMAGE(10,0) SamplerComparisonState gVirtualMovingSampler : register(s22);
#include "common/virtual_look.hlsli"
DVE_LIVE_BIND(11,0) StructuredBuffer<uint2> gBakedCells : register(t23);
DVE_LIVE_BIND(12,0) StructuredBuffer<uint> gBakedAir : register(t24);
#include "common/baked_shadow.hlsli"
DVE_LIVE_IMAGE(13,0) Texture2D<float4> gExactShadows : register(t25);
DVE_LIVE_IMAGE(13,0) SamplerState gExactSampler : register(s25);

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const int2 pixel = int2(position.xy); const float2 at = (float2(pixel) + 0.5F) * gTarget.zw;
    float4 lit = gField.w > 0.5F ? gBefore.SampleLevel(gBeforeSampler, at, 0.0F) : 1.0F.xxxx;
    float3 p, n; if (!SurfaceAtPixel(pixel, p, n)) return lit;
    const float seen = length(p - gCameraPosition.xyz), jitter = frac(52.9829189F * frac(dot(float2(pixel), float2(0.06711056F, 0.00583715F))));
    if (gField.z > 0.0F) {
        if (gFieldSun.x > 0.5F) {
            const float share = gFieldSun.z > 0.0F ? smoothstep(0.85F * gFieldSun.z, gFieldSun.z, seen) : 1.0F; // where the maps end
            if (share > 0.0F) lit.g = min(lit.g, lerp(1.0F, FieldShadow(p, n, gSunDirection.xyz, gField.z, gFieldSun.y, jitter), share));
        }
        if (gFieldLamps.x > 0.5F) { const float3 way = gContactLamp.xyz - p; const float away = max(length(way), 1.0e-3F); lit.b = min(lit.b, FieldShadow(p, n, way / away, min(gField.z, away), max(gFieldLamps.z, 0.005F) / away, jitter)); }
        if (gFieldLamps.y > 0.5F) { const float3 way = gContactBlackLight.xyz - p; const float away = max(length(way), 1.0e-3F); lit.a = min(lit.a, FieldShadow(p, n, way / away, min(gField.z, away), max(gFieldLamps.w, 0.005F) / away, jitter)); }
    }
    if (gVirtualView.w > 0.5F) lit.g = min(lit.g, VirtualShadow(p, n, jitter));
    if (gBaked.x > 0.0F) { const float4 baked = BakedShadow(p, n); lit = min(lit, lerp(1.0F.xxxx, baked, float4(gBaked.z, gBaked.www))); }
    if (gExact.x > 0.5F) lit.gba = min(lit.gba, lerp(1.0F.xxx, gExactShadows.SampleLevel(gExactSampler, at, 0.0F).rgb, gExact.y));
    float left = 1.0F;
    [loop] for (uint i = 0u; i < (uint)gBlobs.x; ++i) {
        const float4 foot = gBlobData[2u * i]; const float tall = gBlobData[2u * i + 1u].x, above = foot.y - p.y; // how high it hangs over this point
        const float wide = foot.w * (1.0F + 0.25F * saturate(above / max(tall, 1.0e-3F))), aside = length(p.xz - foot.xz) / wide;
        if (aside >= 1.0F || above < -(0.03F + 0.06F * tall) || above > 3.0F * tall || n.y < 0.2F) continue;
        left *= 1.0F - gBlobs.y * (1.0F - smoothstep(0.25F, 1.0F, aside)) * (1.0F - saturate(above / (3.0F * tall)));
    }
    if (gPlanar.x > 0.5F && n.y > 0.5F) {
        const float flat = gPlanarDepth.SampleLevel(gPlanarSampler, at, 0.0F);
        if (flat < 1.0F && abs(p.y - gPlanar.z) < 0.02F + 0.01F * seen) lit.g = min(lit.g, 1.0F - gPlanar.y);
    }
    return float4(lit.r * lerp(1.0F, left, 0.6F), lit.gba * left);
}
