// Final gather of the radiance cascades: each pixel blends the four nearest level-0 probes
// (bilateral weights) and integrates each probe's direction map with the cosine around the
// pixel's own normal. The result is what a white diffuse surface would draw, like
// player_traced_gi_ps.
#include "common/player_rc.hlsli"

float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const int2 pixel = int2(position.xy);
    float3 centre, normal;
    if (gGridOrigin.w <= 0.0F || !SurfaceAtPixel(pixel, centre, normal)) return float4(0.0F, 0.0F, 0.0F, 0.0F);
    const float spacing = gRcLevel.z;
    const float2 probeUv = (float2(pixel) + 0.5F) / spacing - 0.5F;
    const int2 base = int2(floor(probeUv));
    const float2 frac = probeUv - float2(base);
    const float sigma = 2.0F * spacing * PixelFootprint(centre);
    const int dirRes = (int)gRcLevel.y;
    const float invDirRes = 1.0F / float(max(dirRes, 1));

    int2 probeCoords[4];
    RcProbe probeInfo[4];
    float probeBilinear[4];
    float probeBilateral[4];
    bool probeActive[4];
    bool anyActive = false;
    [unroll] for (int k = 0; k < 4; ++k) {
        const int2 offset = int2(k & 1, k >> 1);
        const int2 probe = base + offset;
        probeCoords[k] = probe;
        probeBilinear[k] = (offset.x != 0 ? frac.x : 1.0F - frac.x) * (offset.y != 0 ? frac.y : 1.0F - frac.y);
        probeActive[k] = false;
        probeBilateral[k] = 0.0F;
        if (any(probe < 0) || any(probe >= int2(gRcProbes.xy))) continue;
        probeInfo[k] = LoadProbe(probe, spacing);
        if (!probeInfo[k].valid) continue;
        probeActive[k] = true;
        probeBilateral[k] = probeBilinear[k] * ProbeCompatibility(centre, normal, probeInfo[k], sigma);
        anyActive = true;
    }
    if (!anyActive) return float4(SkyBlend(normal), 1.0F);

    // Compute each octahedral direction and cosine solid-angle weight once across all four probes
    // instead of repeating 4x inside a per-probe inner loop.
    float3 probeSum[4] = { 0.0F.xxx, 0.0F.xxx, 0.0F.xxx, 0.0F.xxx };
    float probeWeight[4] = { 0.0F, 0.0F, 0.0F, 0.0F };
    for (int y = 0; y < dirRes; ++y) {
        for (int x = 0; x < dirRes; ++x) {
            const float2 dirUv = (float2(int2(x, y)) + 0.5F) * invDirRes;
            const float3 d = OctahedralDirection(dirUv);
            const float cosine = max(dot(d, normal), 0.0F);
            if (cosine <= 0.0F) continue;
            const float cw = cosine * OctahedralTexelWeight(dirUv, float(dirRes));
            [unroll] for (int k = 0; k < 4; ++k) {
                if (!probeActive[k] || dot(d, probeInfo[k].normal) <= 0.0F) continue;
                const float3 radiance = gRcUpper.Load(int3(probeCoords[k] * dirRes + int2(x, y), 0)).rgb;
                probeSum[k] += radiance * cw;
                probeWeight[k] += cw;
            }
        }
    }

    float3 sum = 0.0F.xxx;
    float totalWeight = 0.0F;
    float3 plainSum = 0.0F.xxx;
    float plainWeight = 0.0F;
    [unroll] for (int k = 0; k < 4; ++k) {
        if (!probeActive[k]) continue;
        const float3 radiance = probeWeight[k] > 1.0e-5F ? probeSum[k] / probeWeight[k] : 0.0F.xxx;
        sum += radiance * probeBilateral[k];
        totalWeight += probeBilateral[k];
        plainSum += radiance * probeBilinear[k];
        plainWeight += probeBilinear[k];
    }
    if (totalWeight > 1.0e-4F) return float4(sum / totalWeight, 1.0F);
    if (plainWeight > 1.0e-4F) return float4(plainSum / plainWeight, 1.0F);
    return float4(SkyBlend(normal), 1.0F);
}
