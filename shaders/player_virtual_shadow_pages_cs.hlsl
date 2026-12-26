// Marks the pages of the virtual shadow maps that the pixels of this picture look at.
#include "common/player_screen_geometry.hlsli"
#define DVE_VIRTUAL_CONSTANTS 2
#include "common/virtual_shadow.hlsli"
DVE_LIVE_BIND(3,0) RWStructuredBuffer<uint> gAsked : register(u0);
void Ask(uint level, float2 side) {
    float2 spot; if (!VirtualSpot(level, side, spot)) return;
    const uint entry = VirtualEntry(level, spot); uint before; InterlockedOr(gAsked[entry >> 5u], 1u << (entry & 31u), before);
}
[numthreads(8,8,1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= (uint2)gTarget.xy)) return;
    const float2 uv = (float2(id.xy) + 0.5F) * gTarget.zw; const float depth = gDepth.SampleLevel(gDepthSampler, uv, 0.0F); if (depth >= 1.0F) return;
    const float3 r = WorldFromUv(uv, depth) - gCameraPosition.xyz; const float2 side = VirtualSide(r).xy;
    const uint level = VirtualLevel(length(r), frac(52.9829189F * frac(dot(float2(id.xy), float2(0.06711056F, 0.00583715F))))), coarse = VirtualCoarse(level);
    const float near = 2.5F * gVirtualPlace[level].z / kVirtualTexels, far = max(VirtualSearch(level), 2.5F * gVirtualPlace[coarse].z / kVirtualTexels);
    [unroll] for (uint i = 0u; i < 4u; ++i) { const float2 way = float2((i & 1u) != 0u ? 1.0F : -1.0F, (i & 2u) != 0u ? 1.0F : -1.0F); Ask(level, side + near * way); Ask(coarse, side + far * way); }
}
