#ifndef DVE_VIRTUAL_SHADOW_HLSLI
#define DVE_VIRTUAL_SHADOW_HLSLI
// Virtual shadow maps of the sun (include/dve/render/virtual_shadow_map.hpp). The including file sets
// DVE_VIRTUAL_CONSTANTS(binding) before; places are relative to the camera, across x to the right and y down on a map.
DVE_LIVE_BIND(DVE_VIRTUAL_CONSTANTS,0) cbuffer PlayerVirtualShadowConstants : register(b7) {
    float4 gVirtualView;      // x metres that a shadow texel may cover one metre away, y levels, z how much coarser than that (levels), w 1: they are used
    float4 gVirtualLight;     // x tangent of the sun's radius (0: edges are equally narrow), y looks into the maps, z metres along the light before the camera, w that depths cover
    float4 gVirtualRight, gVirtualDown, gVirtualForward; // w: pages across the pool, pages down it, 0
    float4 gVirtualPlace[12]; // xy metres from the level's corner to the camera, z metres of a page
};
static const float kVirtualTexels = 256.0F, kVirtualPages = 64.0F, kVirtualReach = 64.0F; // reach: how far blockers can be for the blur to be right (m)
float3 VirtualSide(float3 fromCamera) { return float3(dot(fromCamera, gVirtualRight.xyz), dot(fromCamera, gVirtualDown.xyz), dot(fromCamera, gVirtualForward.xyz)); }
bool VirtualSpot(uint level, float2 side, out float2 spot) { spot = (side + gVirtualPlace[level].xy) / gVirtualPlace[level].z; return all(spot >= 0.0F) && all(spot < kVirtualPages); }
uint VirtualEntry(uint level, float2 spot) { return level * 4096u + (uint)spot.y * 64u + (uint)spot.x; }
// The level whose texels are as wide as a pixel; a little uncertain where it changes, so that no line shows there
uint VirtualLevel(float away, float jitter) {
    const float wanted = log2(max(away * gVirtualView.x, 1.0e-9F) * kVirtualTexels / gVirtualPlace[0].z);
    return (uint)clamp(floor(max(wanted, 0.0F) + gVirtualView.z + 0.5F + 0.12F * (jitter - 0.5F)), 0.0F, gVirtualView.y - 1.0F);
}
uint VirtualCoarse(uint level) { return min(level + 3u, (uint)gVirtualView.y - 1u); }
// Where blockers are looked for: no farther than half a page of the coarse level
float VirtualSearch(uint level) { return min(gVirtualLight.x * kVirtualReach, 0.5F * gVirtualPlace[VirtualCoarse(level)].z); }
#endif
