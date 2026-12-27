#ifndef DVE_LAMP_MAPS_HLSLI
#define DVE_LAMP_MAPS_HLSLI
#include "soft_shadow.hlsli"
// Shadow maps of lamps and of a standing black light. They lie in the sun's atlas behind the sun's own.
// shadow: x 0 none, above 0 the number of its one map + 1, below 0 the first of four that together see all around;
//         y tangent of half of what a map sees, z how far they reach (m), w radius of the lamp (m)
// grid:   xy maps across and down the atlas, z nearest metres
// taps:   0 a small even blur, 1 one look, 4 and more soft with distance (SoftShadow)
float LampShadowMap(Texture2D<float> still, SamplerComparisonState stillSampler, Texture2D<float> moving, SamplerComparisonState movingSampler,
                    float4 shadow, float4 grid, float3 lamp, float3 coneWay, float3 p, float3 n, float2 texel, uint taps, float turn) {
    if (shadow.x == 0.0F) return 1.0F;
    const float3 way = p - lamp; float3 f = coneWay; uint map = uint(abs(shadow.x) + 0.5F) - 1u;
    if (shadow.x < 0.0F) {
        const float3 corners[4] = {float3(1, 1, 1), float3(1, -1, -1), float3(-1, 1, -1), float3(-1, -1, 1)}; float most = -1.0e9F; uint best = 0u;
        [unroll] for (uint k = 0u; k < 4u; ++k) { const float d = dot(way, corners[k]); if (d > most) { most = d; best = k; } }
        f = corners[best] * 0.57735027F; map += best;
    }
    const float nearest = grid.z, farthest = shadow.z, wide = shadow.y, ahead = dot(way, f); if (ahead <= nearest || ahead >= farthest) return 1.0F;
    const float3 r = normalize(cross(f, abs(f.y) > 0.98F ? float3(1, 0, 0) : float3(0, 1, 0))), u = cross(r, f); // aim_lamp_maps in vulkan_player_renderer.cpp
    const float4 place = float4(1.0F / grid.xy, float2(map % uint(grid.x), map / uint(grid.x)) / grid.xy);
    const float3 q = way + n * (0.0015F + 3.6F * wide * texel.x / place.x * ahead); const float away = dot(q, f) * 0.998F; if (away <= nearest) return 1.0F;
    const float2 at = float2(dot(q, r), -dot(q, u)) / (dot(q, f) * wide) * 0.5F + 0.5F; if (any(at < 0.0F) || any(at > 1.0F)) return 1.0F;
    ShadowLens l; l.wide = wide; l.nearest = nearest; l.farthest = farthest; l.lamp = 1.0F; l.size = shadow.w;
    if (taps >= 4u) return SoftShadow(still, stillSampler, moving, movingSampler, l, at, away, float3(dot(n, r), dot(n, u), dot(n, f)), place, texel, taps, turn);
    const float2 lo = place.zw + 0.5F * texel, hi = place.zw + place.xy - 0.5F * texel, middle = at * place.xy + place.zw; const float depth = ShadowStored(l, away);
    if (taps == 1u) { const float2 uv = clamp(middle, lo, hi); return min(still.SampleCmpLevelZero(stillSampler, uv, depth), moving.SampleCmpLevelZero(movingSampler, uv, depth)); }
    float sum = 0.0F;
    [unroll] for (int y = -1; y <= 1; ++y) [unroll] for (int x = -1; x <= 1; ++x) {
        const float2 uv = clamp(middle + float2(x, y) * texel, lo, hi); sum += min(still.SampleCmpLevelZero(stillSampler, uv, depth), moving.SampleCmpLevelZero(movingSampler, uv, depth));
    }
    return sum / 9.0F;
}
#endif
