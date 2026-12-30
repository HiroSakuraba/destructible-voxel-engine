// Filter-adapted spatiotemporal noise sampling helpers (BSD-3-Clause, inspired by EA SEED FastNoise).
// See third_party/fastnoise/NOTICE.md.

#ifndef DVE_SPATIOTEMPORAL_NOISE_HLSLI
#define DVE_SPATIOTEMPORAL_NOISE_HLSLI

uint2 dve_r2_offset(uint sampleIndex, uint2 dims) {
    const float a1 = 0.7548776662466927;
    const float a2 = 0.5698402909980532;
    const float n = float(sampleIndex) + 0.5;
    float2 f = frac(float2(n * a1, n * a2));
    return uint2(f * float2(dims));
}

float dve_stbn_sample(Texture3D<float> stbn, uint2 pixel, uint frame, uint3 dims) {
    return stbn.Load(int4(int(pixel.x % dims.x), int(pixel.y % dims.y), int(frame % dims.z), 0));
}

float dve_stbn_sample_r2(Texture3D<float> stbn, uint2 pixel, uint frame, uint sampleIndex, uint3 dims) {
    const uint2 off = dve_r2_offset(sampleIndex, dims.xy);
    return dve_stbn_sample(stbn, pixel + off, frame, dims);
}

#endif // DVE_SPATIOTEMPORAL_NOISE_HLSLI
