#ifndef DVE_WATER_WHITEWATER_HLSLI
#define DVE_WATER_WHITEWATER_HLSLI

#include "compiler.hlsli"

// Whitewater foam, spray, bubble, river-rapid flow-stretching, and wet-rock shading helpers
// (MIT / Apache-2.0, inspired by jeantimex/Intertidal and voyager-so/three-waterworks).

struct WhitewaterSurfaceParams {
    float foamCoverage;       // [0, 1] accumulated surface foam density
    float bubbleDensity;      // [0, 1] entrained subsurface bubble density
    float flowSpeed;          // local current speed (m/s)
    float2 flowDir;           // unit horizontal flow direction
    float wetness;            // [0, 1] coastal rock/shoreline wetness
    float timeSeconds;
};

float WhitewaterHash(int2 p) {
    uint h = uint(p.x) * 0x8da6b343U ^ uint(p.y) * 0xd8163841U;
    h ^= h >> 16U;
    h *= 0x7feb352dU;
    h ^= h >> 15U;
    h *= 0x846ca68bU;
    h ^= h >> 16U;
    return float(h >> 8U) * (1.0F / 16777216.0F);
}

// Cellular bubble-web foam pattern stretched along river rapids / breaking wave velocity.
float EvaluateFlowStretchedFoam(float2 worldXZ, float2 flowDir, float flowSpeed, float timeSeconds) {
    float2 dir = (length(flowDir) > 1e-5F) ? normalize(flowDir) : float2(1.0F, 0.0F);
    float2 perp = float2(-dir.y, dir.x);
    float stretch = 1.0F / (1.0F + clamp(flowSpeed, 0.0F, 8.0F) * 0.45F);

    float2 advected = worldXZ - dir * (flowSpeed * timeSeconds * 0.65F);
    float2 p = float2(dot(advected, dir) * stretch, dot(advected, perp)) * 2.5F;

    int2 cell = int2(floor(p));
    float f1 = 4.0F, f2 = 4.0F;
    [unroll]
    for (int dy = -1; dy <= 1; ++dy) {
        [unroll]
        for (int dx = -1; dx <= 1; ++dx) {
            int2 c = cell + int2(dx, dy);
            float2 jitter = float2(WhitewaterHash(c), WhitewaterHash(c + int2(17, 31)));
            float2 d = p - (float2(c) + 0.15F + 0.7F * jitter);
            float dist = length(d);
            if (dist < f1) { f2 = f1; f1 = dist; }
            else if (dist < f2) { f2 = dist; }
        }
    }
    // Thin lacey foam web where f2 - f1 is small
    return saturate(1.0F - smoothstep(0.04F, 0.26F, f2 - f1));
}

// Darkens dry coastal rock albedo & drops roughness when splashed by breaking waves.
void ApplyIntertidalWetRock(
    inout float3 albedo,
    inout float roughness,
    float wetness
) {
    float w = saturate(wetness);
    albedo *= lerp(float3(1.0F, 1.0F, 1.0F), float3(0.42F, 0.44F, 0.46F), w);
    roughness = lerp(roughness, 0.10F, w * 0.85F);
}

// Composites surface foam + subsurface bubbles over base water color.
float3 ShadeWhitewaterSurface(
    float3 baseWaterColor,
    float3 sunIrradiance,
    float2 worldXZ,
    WhitewaterSurfaceParams p
) {
    float lace = EvaluateFlowStretchedFoam(worldXZ, p.flowDir, p.flowSpeed, p.timeSeconds);
    float foamMask = saturate(p.foamCoverage * (0.45F + 0.75F * lace));
    float bubbleMask = saturate(p.bubbleDensity * 0.65F);

    float3 bubbleTint = lerp(baseWaterColor, float3(0.48F, 0.76F, 0.82F) * max(sunIrradiance, float3(0.25F, 0.25F, 0.25F)), bubbleMask);
    float3 foamColor = float3(0.94F, 0.96F, 0.98F) * max(sunIrradiance, float3(0.3F, 0.3F, 0.3F));
    return lerp(bubbleTint, foamColor, foamMask);
}

#endif // DVE_WATER_WHITEWATER_HLSLI
