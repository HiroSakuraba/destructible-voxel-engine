// GPU compute conformance evaluator for shaders/common/octahedral_impostor.hlsli (SmartImposter MIT).
#include "common/live_bindings.hlsli"
#include "common/octahedral_impostor.hlsli"

DVE_LIVE_BIND(0,0) StructuredBuffer<float4> gDirections : register(t0); // xyz=dir, w=gridN
DVE_LIVE_BIND(1,0) RWStructuredBuffer<float4> gResults : register(u0);  // xy=hemiOctUv, z=roundtripDot, w=visibility

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint count = 0u, stride = 0u;
    gDirections.GetDimensions(count, stride);
    if (id.x >= count) return;
    const float4 inVal = gDirections[id.x];
    const float3 d = normalize(inVal.xyz);
    const float2 uv = dve_hemi_oct_encode(d);
    const float3 decoded = dve_hemi_oct_decode(uv);
    const float vis = dve_impostor_visibility(0.25F, float3(0.0F, 0.75F, 0.0F), d);
    gResults[id.x] = float4(uv, dot(d, decoded), vis);
}
