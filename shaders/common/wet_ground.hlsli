#ifndef DVE_WET_GROUND_HLSLI
#define DVE_WET_GROUND_HLSLI
// Rain on what lies under it: pores drink water and darken, a film makes things shine, water stands in hollows and drops
// draw rings on it. For everything that live_ibl_material_ps.hlsl draws, polygons and voxels alike.
// gWet: x how wet (0 dry .. 1), y how many puddles, z how hard it rains, w seconds
#include "rain_shelter.hlsli"

float RainOpen(float3 p) {
    float2 at; float depth, edge; float4 tile;
    if (!RainSpot(p, gRainPlace, gRainFall, gShadowGrid.xy, at, depth, tile, edge)) return 1.0F;
    const float2 texel = gShadowAtlasTexelBias.xy, lo = tile.zw + 0.5F * texel, hi = tile.zw + tile.xy - 0.5F * texel, wide = 0.10F / gRainPlace.w * 0.5F * tile.xy;
    const float2 around[5] = {float2(0, 0), float2(0.9F, 0.4F), float2(-0.4F, 0.9F), float2(-0.9F, -0.4F), float2(0.4F, -0.9F)};
    float sum = 0.0F; depth -= 0.03F / kRainReach;
    [unroll] for (int i = 0; i < 5; ++i) { // splashes and drifting drops blur the edge of the dry ground
        const float2 uv = clamp(at + around[i] * wide, lo, hi);
        sum += min(gCascadedStaticShadowDepth.SampleCmpLevelZero(gCascadedShadowSampler, uv, depth), gCascadedDynamicShadowDepth.SampleCmpLevelZero(gDynamicShadowSampler, uv, depth));
    }
    return lerp(sum / 5.0F, 1.0F, edge);
}

// How wet this place is: as the map remembers it for the surface that rain hits or used to hit here
float WetHere(float3 p) {
    float width, height; gWetMap.GetDimensions(width, height);
    [branch] if (width < 2.0F) return saturate(gWet.x) * RainOpen(p);
    float2 at; float depth, edge; float4 tile;
    if (!RainSpot(p, gWetPlace, float4(gRainFall.xy, 0.0F, 0.0F), float2(1, 1), at, depth, tile, edge)) return saturate(gWet.x);
    const float2 size = float2(width, height), cell = floor(at * size), f = at * size - cell - 0.5F; // a smooth spline over nine texels
    const float2 weights[3] = {0.5F * (0.5F - f) * (0.5F - f), 0.75F - f * f, 0.5F * (0.5F + f) * (0.5F + f)};
    float sum = 0.0F, low = 0.0F;
    [unroll] for (int i = 0; i < 9; ++i) {
        const int2 k = int2(i % 3, i / 3); const float share = weights[k.x].x * weights[k.y].y;
        const float4 c = gWetMap.SampleLevel(gWetMapSampler, (cell + float2(k) - 0.5F) / size, 0.0F); const float2 off = c.yw - (depth - 0.5F) * 2.0F * kRainReach;
        if (off.x > -0.06F) sum += share * c.x; else if (off.x > -0.35F) low += share * c.x; else if (abs(off.y) < 0.35F) sum += share * c.z; // else it lay under a roof, and never got wet
    }
    [branch] if (low > 0.0F) sum += low * RainOpen(p); // on a slope, or under something low: the shadow map is finer
    return lerp(sum, saturate(gWet.x), edge);
}

// The slope of the rings that drops draw on standing water
float2 RainRings(float2 p, float seconds, float rain) {
    float2 slope = 0.0F.xx;
    [unroll] for (int layer = 0; layer < 2; ++layer) {
        const float2 q = p / 0.19F + 0.5F * layer, cell = floor(q); const uint2 key = asuint(int2(cell)); const float t = seconds * (1.35F + 0.3F * layer);
        const float4 r = WeatherFace(key.x * 31u + key.y * 1777u + 97u * layer); const float turn = t + r.z, age = frac(turn);
        const float4 now = WeatherFace(key.x * 13u + key.y * 911u + uint(floor(turn)) * 57u + 7u * layer); // every drop falls somewhere else
        if (now.z > 0.15F + 0.85F * rain) continue;
        const float2 d = (q - cell - 0.28F - 0.44F * now.xy) * 0.19F; const float far = length(d), ring = 0.052F * age, x = (far - ring) / 0.0055F;
        slope += d / max(far, 1.0e-4F) * (-x * exp(-x * x) * (1.0F - age) * (1.0F - age) * 0.55F);
    }
    return slope;
}

void WetGround(inout float3 base, inout float rough, inout float3 n, inout float specular, float metallic, float3 p, float3 face, float away) {
    const float runs = smoothstep(-0.30F, 0.45F, face.y); if (runs <= 0.0F) return;
    const float here = WetHere(p + face * 0.03F), wet = here * runs; if (wet <= 0.0F) return;
    const float pores = saturate((rough - 0.22F) / 0.5F) * (1.0F - metallic);
    base *= lerp(1.0F, 0.60F, wet * pores); base = max(lerp(dot(base, float3(0.30F, 0.59F, 0.11F)).xxx, base, 1.0F + 0.22F * wet * pores), 0.0F.xxx);
    rough = lerp(rough, min(rough, 0.13F + 0.34F * rough), 0.85F * wet);
    [branch] if (gWet.y > 0.0F && face.y > 0.94F) {
        const float hollow = 0.60F * SkyNoise(p.xz * 0.62F + 3.7F) + 0.27F * SkyNoise(p.xz * 1.9F + 9.1F) + 0.13F * SkyNoise(p.xz * 6.3F);
        const float much = here * gWet.y, brim = lerp(0.92F, 0.59F, saturate(much)) - 0.17F * saturate(much - 1.0F);
        const float water = smoothstep(brim, brim + 0.035F, hollow) * smoothstep(0.94F, 0.985F, face.y) * smoothstep(0.25F, 0.7F, wet);
        if (water > 0.0F) {
            const float near = 1.0F - smoothstep(7.0F, 16.0F, away); float2 slope = 0.0F.xx;
            if (gWet.z > 0.0F && near > 0.0F) slope = RainRings(p.xz, gWet.w, saturate(gWet.z)) * near;
            // Seen from far away the rings are only a duller mirror
            base *= lerp(1.0F, 0.58F, water); rough = lerp(rough, 0.03F + 0.09F * saturate(gWet.z) * (1.0F - near), water); specular = lerp(specular, 0.25F, water); // water reflects 2 %
            n = normalize(lerp(n, normalize(float3(slope.x, 1.0F, slope.y)), water));
        }
    }
}
#endif
