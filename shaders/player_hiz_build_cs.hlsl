// A workgroup owns one 64x64 tile. Store the max depth for 4, 8, 16,
// 32 and 64 pixel cells consecutively (341 floats per tile). No global
// synchronization or out-of-bounds reads at non-power-of-two resolutions.
#include "common/live_bindings.hlsli"
DVE_LIVE_IMAGE(0,0) Texture2D<float> depthInput : register(t0);
DVE_LIVE_IMAGE(0,0) SamplerState depthSampler : register(s0);
DVE_LIVE_BIND(1,0) RWStructuredBuffer<float> hierarchy : register(u0);

groupshared float tile[256];

[numthreads(16,16,1)]
void main(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    uint w, h;
    depthInput.GetDimensions(w, h);
    uint2 origin = group.xy * 64 + thread.xy * 4;
    uint offset = 341 * (group.y * ((w + 63) / 64) + group.x);
    float z = 0;
    [unroll] for (uint y = 0; y < 4; ++y)
        [unroll] for (uint x = 0; x < 4; ++x) {
            uint2 p = origin + uint2(x, y);
            float d = depthInput.SampleLevel(depthSampler, (float2(p) + 0.5) / float2(w,h), 0);
            z = max(z, all(p < uint2(w,h)) ? d : 1.0);
        }
    hierarchy[offset + lane] = z;
    tile[lane] = z;
    [unroll] for (uint size = 8; size > 0; size >>= 1) {
        offset += 4 * size * size;
        GroupMemoryBarrierWithGroupSync();
        if (lane < size * size) {
            uint i = 2 * (lane % size) + 4 * size * (lane / size);
            z = max(max(tile[i], tile[i+1]), max(tile[i+2*size], tile[i+2*size+1]));
            hierarchy[offset + lane] = z;
        }
        GroupMemoryBarrierWithGroupSync();
        if (lane < size * size) tile[lane] = z;
    }
}
