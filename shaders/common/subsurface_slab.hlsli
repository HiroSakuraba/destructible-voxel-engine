#ifndef DVE_SUBSURFACE_SLAB_HLSLI
#define DVE_SUBSURFACE_SLAB_HLSLI

#include "subsurface_transmission_table.hlsli"

// The share of light arriving at cosine mu that scatters through a slab x = t / d thick, for
// albedo A: the random-walk table (CPU: subsurface_slab_transmission in
// src/render/subsurface_transmission.cpp). Grid mu = 0.2..1 (9), A = 0..1 (21),
// x = 16 (k/32)^2 (33); trilinear in (mu, A, sqrt(x)); exponential continuation past x = 16.
float SubsurfaceTransmissionAt(float fm, float fa, uint k) {
    uint m0 = min(uint(fm), 7u);
    uint a0 = min(uint(fa), 19u);
    float tm = fm - float(m0);
    float ta = fa - float(a0);
    float v00 = kSubsurfaceTransmissionTable[(m0 * 21u + a0) * 33u + k];
    float v01 = kSubsurfaceTransmissionTable[(m0 * 21u + a0 + 1u) * 33u + k];
    float v10 = kSubsurfaceTransmissionTable[((m0 + 1u) * 21u + a0) * 33u + k];
    float v11 = kSubsurfaceTransmissionTable[((m0 + 1u) * 21u + a0 + 1u) * 33u + k];
    float low = v00 + (v01 - v00) * ta;
    float high = v10 + (v11 - v10) * ta;
    return low + (high - low) * tm;
}

float SubsurfaceSlabTransmission(float albedo, float x, float mu) {
    if (!(x > 0.0F) || !(albedo > 0.0F)) return 0.0F;
    float fm = (clamp(mu, 0.2F, 1.0F) - 0.2F) * 10.0F;
    float fa = saturate(albedo) * 20.0F;
    if (x <= 16.0F) {
        float fu = sqrt(x / 16.0F) * 32.0F;
        uint k0 = min(uint(fu), 31u);
        float tk = fu - float(k0);
        float a = SubsurfaceTransmissionAt(fm, fa, k0);
        float b = SubsurfaceTransmissionAt(fm, fa, k0 + 1u);
        return max(0.0F, a + (b - a) * tk);
    }
    float v16 = SubsurfaceTransmissionAt(fm, fa, 32u);
    float v15 = SubsurfaceTransmissionAt(fm, fa, 31u);
    if (!(v16 > 0.0F)) return 0.0F;
    float decay = v15 > v16 ? log(v15 / v16) / (16.0F - 15.015625F) : 0.25F;
    return v16 * exp(-decay * (x - 16.0F));
}

#endif // DVE_SUBSURFACE_SLAB_HLSLI
