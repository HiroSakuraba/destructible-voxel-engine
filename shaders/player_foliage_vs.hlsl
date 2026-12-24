// Plants as the camera sees them: the depth pass and the main pass share this shader, so their depths are equal.
#include "common/foliage.hlsli"
DVE_LIVE_BIND(0,0) cbuffer LiveEnvironmentFrameConstants : register(b8) {
    float4x4 gViewProjection; float4 gEnvironmentParameters; float4 gCameraWorldPosition;
};
FoliageVertex main(uint vertexId : SV_VertexID, uint instanceId : SV_InstanceID) {
    FoliageVertex o = ExpandPlant(vertexId, instanceId, gCameraWorldPosition.xyz, false, true);
    const float3 p = o.worldPosition;
    precise float4 position = gViewProjection._m00_m10_m20_m30 * p.x + gViewProjection._m01_m11_m21_m31 * p.y + gViewProjection._m02_m12_m22_m32 * p.z + gViewProjection._m03_m13_m23_m33;
    o.position = position;
    return o;
}
