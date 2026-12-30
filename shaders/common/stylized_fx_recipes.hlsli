#ifndef DVE_STYLIZED_FX_RECIPES_HLSLI
#define DVE_STYLIZED_FX_RECIPES_HLSLI

#include "compiler.hlsli"

// Procedural game VFX shader recipes (MIT, inspired by dxu/wobble-fx):
//   - Micro-facet sparkling snow crystal glints (pairs with DeformableGround tracks)
//   - Stylized pond caustics & concentric shoreline contact ripples

uint FxHash3(int3 p, uint seed) {
    uint h = uint(p.x) * 0x8da6b343U ^ uint(p.y) * 0xd8163841U ^ uint(p.z) * 0xcb1ab31fU ^ seed;
    h ^= h >> 16U;
    h *= 0x7feb352dU;
    h ^= h >> 15U;
    h *= 0x846ca68bU;
    h ^= h >> 16U;
    return h;
}

float FxUnit(uint h) {
    return float(h >> 8U) * (1.0F / 16777216.0F);
}

// Evaluates crisp view-dependent snow micro-crystal sparkle intensity in [0, 1].
// Compressed tracks (trackDepth01 > 0) crush crystal facets and reduce sparkle intensity.
float EvaluateSnowSparkleGlint(
    float3 worldPos,
    float3 surfaceNormal,
    float3 viewDir,
    float3 lightDir,
    float crystalDensity,
    float trackDepth01,
    uint seed
) {
    float density = (crystalDensity == crystalDensity) ? clamp(crystalDensity, 1.0F, 5000.0F) : 100.0F;
    float3 cellF = worldPos * density;
    cellF = float3((cellF.x == cellF.x) ? clamp(cellF.x, -1e8F, 1e8F) : 0.0F,
                   (cellF.y == cellF.y) ? clamp(cellF.y, -1e8F, 1e8F) : 0.0F,
                   (cellF.z == cellF.z) ? clamp(cellF.z, -1e8F, 1e8F) : 0.0F);
    int3 cell = int3(floor(cellF));
    uint h0 = FxHash3(cell, seed);
    uint h1 = FxHash3(cell, seed ^ 0x9e3779b9U);
    uint h2 = FxHash3(cell, seed ^ 0x51a7e3U);

    // Random micro-facet crystal normal perturbed around surface normal
    float3 randVec = normalize(float3(FxUnit(h0) * 2.0F - 1.0F, FxUnit(h1) * 2.0F - 1.0F, FxUnit(h2) * 2.0F - 1.0F) + float3(1e-4F, 1e-4F, 1e-4F));
    float3 facetN = normalize(surfaceNormal + randVec * 0.65F);
    float3 H = normalize(viewDir + lightDir);
    float spec = pow(saturate(dot(facetN, H)), 96.0F);
    // Gate to sparse bright facets
    float gate = step(0.68F, FxUnit(FxHash3(cell, seed ^ 0x27d4eb2dU)));
    float crush = 1.0F - saturate(trackDepth01) * 0.85F;
    return saturate(spec * gate * crush * 2.5F);
}

// Evaluates dual-layer Voronoi-like stylized pond caustics & shoreline ripples in [0, 1].
float EvaluatePondCausticsAndRipples(
    float2 worldXZ,
    float waterDepthMeters,
    float timeSeconds,
    float rippleFreq
) {
    float t = timeSeconds * 0.8F;
    float2 p0 = worldXZ * 1.4F + float2(t * 0.35F, -t * 0.25F);
    float2 p1 = worldXZ * 1.9F + float2(-t * 0.28F, t * 0.31F);
    float c0 = abs(sin(p0.x * 3.14159F) * cos(p0.y * 3.14159F));
    float c1 = abs(sin((p1.x + p1.y) * 2.4F) * cos((p1.x - p1.y) * 2.4F));
    float caustics = pow(saturate(1.0F - min(c0, c1)), 4.0F);
    float depthFade = exp(-max(waterDepthMeters, 0.0F) * 0.6F);

    float shoreBand = exp(-max(waterDepthMeters, 0.0F) * 3.2F);
    float ripple = 0.5F + 0.5F * sin(waterDepthMeters * max(rippleFreq, 1.0F) * 6.283185F - timeSeconds * 3.5F);
    return saturate(caustics * depthFade * 0.85F + shoreBand * smoothstep(0.65F, 0.95F, ripple) * 0.6F);
}

#endif // DVE_STYLIZED_FX_RECIPES_HLSLI
