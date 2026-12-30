// Integrates the GPU sky-view table (192 x 128, atmosphere_sky_view.hlsl) into:
//   gSkyIrradiance[0..8] : L2 spherical harmonic irradiance coefficients (RGB in xyz)
//   gSkyIrradiance[9]    : direct upward-hemisphere cosine-weighted irradiance E(N = +Y)
// Matches the sky-view horizon-warped zenith parameterization in atmosphere_sky_view.hlsl exactly.

#include "common/atmosphere.hlsli"

StructuredBuffer<float4> gSkyView : register(t0);
RWStructuredBuffer<float4> gSkyIrradiance : register(u0);

static const uint kThreads = 64u;
groupshared float3 gsAccum[10][kThreads];

void ShEvalL2(float3 d, out float basis[9]) {
    basis[0] = 0.28209479F;
    basis[1] = 0.48860251F * d.y;
    basis[2] = 0.48860251F * d.z;
    basis[3] = 0.48860251F * d.x;
    basis[4] = 1.09254843F * d.x * d.y;
    basis[5] = 1.09254843F * d.y * d.z;
    basis[6] = 0.31539157F * (3.0F * d.z * d.z - 1.0F);
    basis[7] = 1.09254843F * d.x * d.z;
    basis[8] = 0.54627422F * (d.x * d.x - d.y * d.y);
}

[numthreads(64, 1, 1)] // kThreads
void main(uint3 tid : SV_GroupThreadID) {
    float3 localSum[10];
    [unroll] for (uint c = 0u; c < 10u; ++c) localSum[c] = 0.0F.xxx;

    const float R = BottomRadius();
    const float altitude = clamp(gView.x, 0.001F, TopRadius() - R - 0.001F);
    const float horizon = 0.5F * kAtmospherePi + atan2(sqrt(altitude * (2.0F * R + altitude)), R);
    const float dAzimuth = kAtmospherePi / float(kSkyViewWidth);
    const float invH = 1.0F / float(kSkyViewHeight);
    const uint totalCells = kSkyViewWidth * kSkyViewHeight;

    [loop] for (uint index = tid.x; index < totalCells; index += kThreads) {
        const uint i = index % kSkyViewWidth;
        const uint j = index / kSkyViewWidth;
        const float u = (float(i) + 0.5F) / float(kSkyViewWidth);
        const float v = (float(j) + 0.5F) * invH;
        float zenith, dZenithDv;
        if (v < 0.5F) {
            const float s = 1.0F - 2.0F * v;
            zenith = horizon * (1.0F - s * s);
            dZenithDv = 4.0F * horizon * s;
        } else {
            const float s = 2.0F * v - 1.0F;
            zenith = horizon + (kAtmospherePi - horizon) * s * s;
            dZenithDv = 4.0F * (kAtmospherePi - horizon) * s;
        }
        const float azimuth = u * kAtmospherePi;
        const float zc = cos(zenith);
        const float zs = sqrt(max(0.0F, 1.0F - zc * zc));
        const float dOmega = zs * dAzimuth * dZenithDv * invH; // per hemisphere
        const float3 L = gSkyView[index].rgb * dOmega;

        // Sky-view is symmetric across +sin(azimuth) and -sin(azimuth).
        const float3 dPos = float3(zs * cos(azimuth), zc, zs * sin(azimuth));
        const float3 dNeg = float3(dPos.x, dPos.y, -dPos.z);
        float bPos[9], bNeg[9];
        ShEvalL2(dPos, bPos);
        ShEvalL2(dNeg, bNeg);
        [unroll] for (uint c = 0u; c < 9u; ++c) {
            localSum[c] += L * (bPos[c] + bNeg[c]);
        }
        if (dPos.y > 0.0F) {
            localSum[9] += L * (2.0F * dPos.y);
        }
    }

    [unroll] for (uint c = 0u; c < 10u; ++c) {
        gsAccum[c][tid.x] = localSum[c];
    }
    GroupMemoryBarrierWithGroupSync();

    [unroll] for (uint stride = kThreads >> 1u; stride > 0u; stride >>= 1u) {
        if (tid.x < stride) {
            [unroll] for (uint c = 0u; c < 10u; ++c) {
                gsAccum[c][tid.x] += gsAccum[c][tid.x + stride];
            }
        }
        GroupMemoryBarrierWithGroupSync();
    }

    if (tid.x == 0u) {
        // Cosine-lobe convolution weights (Ramamoorthi & Hanrahan): l=0: pi, l=1: 2pi/3, l=2: pi/4.
        static const float kA0 = kAtmospherePi;
        static const float kA1 = (2.0F / 3.0F) * kAtmospherePi;
        static const float kA2 = 0.25F * kAtmospherePi;
        gSkyIrradiance[0] = float4(gsAccum[0][0] * kA0, 1.0F);
        gSkyIrradiance[1] = float4(gsAccum[1][0] * kA1, 1.0F);
        gSkyIrradiance[2] = float4(gsAccum[2][0] * kA1, 1.0F);
        gSkyIrradiance[3] = float4(gsAccum[3][0] * kA1, 1.0F);
        gSkyIrradiance[4] = float4(gsAccum[4][0] * kA2, 1.0F);
        gSkyIrradiance[5] = float4(gsAccum[5][0] * kA2, 1.0F);
        gSkyIrradiance[6] = float4(gsAccum[6][0] * kA2, 1.0F);
        gSkyIrradiance[7] = float4(gsAccum[7][0] * kA2, 1.0F);
        gSkyIrradiance[8] = float4(gsAccum[8][0] * kA2, 1.0F);
        gSkyIrradiance[9] = float4(gsAccum[9][0], 1.0F);
    }
}
