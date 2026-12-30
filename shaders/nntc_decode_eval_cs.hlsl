// GPU compute conformance evaluator for shaders/common/nntc_decode.hlsli (NNTC Apache-2.0).
#include "common/live_bindings.hlsli"
#include "common/nntc_decode.hlsli"

DVE_LIVE_BIND(0,0) StructuredBuffer<float4> gInputs : register(t0);   // [2*i] = z0, [2*i+1] = z1
DVE_LIVE_BIND(2,0) RWStructuredBuffer<float4> gOutputs : register(u0); // [i] = rgb(tex0), len

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint count = 0u, stride = 0u;
    gInputs.GetDimensions(count, stride);
    const uint pairCount = count >> 1u;
    if (id.x >= pairCount) return;
    float outv[18];
    dve_nntc_decode_features(gInputs[id.x * 2u], gInputs[id.x * 2u + 1u], outv);
    const float3 rgb = dve_nntc_extract_rgb(outv, dve_nntc_sel.y);
    const float3 nrm = dve_nntc_renormalize_normal(rgb);
    gOutputs[id.x] = float4(rgb, nrm.z);
}
