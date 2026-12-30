#include "live_bindings.hlsli"

// The first object uses the normal per-draw constants. Further instances read
// the following aligned records from the same buffer, including their own
// surface table offset, which can differ even for identical geometry.
DVE_LIVE_BIND(0,1) cbuffer LiveObjectConstants : register(b9) {
    float4x4 gFirstTransform;
    uint4 gObjectIdentityAndFlags;
    float4 gFirstParameters;
    float4 gFirstUvShift;
    uint4 gInstanceInfo;
    float4 gFirstTint;
};
DVE_LIVE_BIND(1,1) StructuredBuffer<float4> gInstanceRows : register(t79);

float4x4 ObjectTransform(uint instance) {
    if (instance == 0 || gInstanceInfo.x == 0) return gFirstTransform;
    const uint row = instance * gInstanceInfo.x;
    return transpose(float4x4(gInstanceRows[row], gInstanceRows[row + 1],
                              gInstanceRows[row + 2], gInstanceRows[row + 3]));
}

float4 ObjectParameters(uint instance) {
    if (instance == 0 || gInstanceInfo.x == 0) return gFirstParameters;
    return gInstanceRows[instance * gInstanceInfo.x + 5];
}

float2 ObjectUvShift(uint instance) {
    if (instance == 0 || gInstanceInfo.x == 0) return gFirstUvShift.xy;
    return gInstanceRows[instance * gInstanceInfo.x + 6].xy;
}

float4 ObjectTint(uint instance) {
    if (instance == 0 || gInstanceInfo.x == 0) return gFirstTint;
    return gInstanceRows[instance * gInstanceInfo.x + 8];
}
