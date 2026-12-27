// Plants as the sun sees them. Projection as in live_csm_caster_vs.hlsl.
#include "common/foliage.hlsli"
DVE_LIVE_BIND(0,2) cbuffer LiveCascadeConstants : register(b10) {
    float4 gCascadeCenterRadius; float4 gCascadeRight; float4 gCascadeUp; float4 gCascadeForward;
    float4 gCascadeDepthAndIndex; float4 gCascadeAtlasScaleOffset;
};
FoliageVertex main(uint vertexId : SV_VertexID, uint instanceId : SV_InstanceID) {
    FoliageVertex o = ExpandPlant(vertexId, instanceId, -gCascadeForward.xyz, true, false);
    const float3 relative = o.worldPosition - gCascadeCenterRadius.xyz;
    const float radius = max(gCascadeCenterRadius.w, 1.0e-5F);
    const float range = max(gCascadeDepthAndIndex.y - gCascadeDepthAndIndex.x, 1.0e-5F);
    const float depth = (dot(o.worldPosition, gCascadeForward.xyz) - gCascadeDepthAndIndex.x) / range;
    o.position = float4(dot(relative, gCascadeRight.xyz) / radius, -dot(relative, gCascadeUp.xyz) / radius, max(depth, 0.0F), 1.0F);
    if (gCascadeDepthAndIndex.w > 0.0F) { // seen from a lamp
        const float away = dot(o.worldPosition - gCascadeCenterRadius.xyz, gCascadeForward.xyz), n = gCascadeDepthAndIndex.x, f = gCascadeDepthAndIndex.y;
        o.position = float4(dot(relative, gCascadeRight.xyz) / gCascadeDepthAndIndex.w, -dot(relative, gCascadeUp.xyz) / gCascadeDepthAndIndex.w, f / (f - n) * (away - n), away);
    }
    return o;
}
