// How wet each place is, remembered from frame to frame: a map that looks down along the rain, like the shadow map that
// finds roofs (common/rain_shelter.hlsli). For each ray of rain it keeps the surface that the rain hits, and one more that
// it used to hit: ground on which a roof was put, or under a branch that sways, stays wet; ground that a broken roof lays open is dry.
// Red, green: how wet the first surface is, how many metres below the middle of the map it lies. Blue, alpha: the other one.
#include "common/live_bindings.hlsli"
#include "common/rain_shelter.hlsli"
DVE_LIVE_BIND(0,0) cbuffer PlayerWetMapConstants : register(b0) {
    float4 gPlace, gFall;       // this frame's, as in rain_shelter.hlsli; gFall.w how wet open ground is by now, and a place that was not seen before
    float4 gWasPlace, gWasFall; // those of the picture before; gWasFall.w 1: there is one
    float4 gGrid;               // xy maps across and down the atlas
    float4 gPass;               // x how wet it can get, y how much it gains, z how much it dries in the open, w under a roof
};
DVE_LIVE_IMAGE(1,0) Texture2D<float> gStill : register(t0);
DVE_LIVE_IMAGE(1,0) SamplerState gStillSampler : register(s0);
DVE_LIVE_IMAGE(2,0) Texture2D<float> gMoving : register(t1);
DVE_LIVE_IMAGE(2,0) SamplerState gMovingSampler : register(s1);
DVE_LIVE_IMAGE(3,0) Texture2D<float4> gBefore : register(t2);
DVE_LIVE_IMAGE(3,0) SamplerState gBeforeSampler : register(s2);

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const uint map = uint(gFall.z + 0.5), across = max(uint(gGrid.x + 0.5), 1u); const float2 grid = max(gGrid.xy, 1.0);
    const float2 at = (float2(map % across, map / across) + uv) / grid;
    const float depth = min(gStill.SampleLevel(gStillSampler, at, 0.0), gMoving.SampleLevel(gMovingSampler, at, 0.0));
    const float deep = (depth - 0.5) * 2.0 * kRainReach; const float4 fresh = float4(gFall.w, deep, 0.0, -1000.0);
    if (gWasFall.w < 0.5) return fresh;
    const float3 f = normalize(float3(gFall.x, -1.0, gFall.y)), r = normalize(cross(f, float3(0, 0, 1))), u = cross(r, f);
    const float2 way = uv * 2.0 - 1.0; const float3 p = gPlace.xyz + (r * way.x - u * way.y) * gPlace.w + f * deep;
    float2 then; float thenDepth, edge; float4 tile;
    if (!RainSpot(p, gWasPlace, float4(gWasFall.xy, 0, 0), float2(1, 1), then, thenDepth, tile, edge)) return fresh;
    float width, height; gBefore.GetDimensions(width, height);
    float4 old = gBefore.SampleLevel(gBeforeSampler, (floor(then * float2(width, height)) + 0.5) / float2(width, height), 0.0);
    old.yw += deep - (thenDepth - 0.5) * 2.0 * kRainReach; // the map has moved
    const float2 off = abs(old.yw - deep); const bool first = off.x < 0.35, second = !first && off.y < 0.35;
    float wet = first ? old.x : second ? old.z : 0.0; float2 other = first ? old.zw : old.xy;
    if (!first && !second) { // new here. The deeper of the two is the ground, and is worth keeping
        const bool one = old.y > deep, two = old.w > deep; other = one && two ? (old.y > old.w ? old.xy : old.zw) : two ? old.zw : old.xy;
    }
    wet += clamp(gPass.x - wet, -gPass.z, gPass.y);
    return float4(saturate(wet), deep, max(0.0, min(other.x - gPass.w, gFall.w)), other.y);
}
