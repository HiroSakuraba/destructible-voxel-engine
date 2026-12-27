#ifndef DVE_BAKED_SHADOW_HLSLI
#define DVE_BAKED_SHADOW_HLSLI
// Shadows that were worked out beforehand (dve::render::BakedShadows): cells on the surfaces of what stands still, and a
// coarse grid of the air for all else. Include after the declarations of gBakedCells (mark and four bytes), gBakedAir,
// gBaked (x cell size, 0: none; y cells in the table; zw spare), gBakedAirPlace (origin), gBakedAirStep and gBakedAirSize.
uint BakedStir(uint h) { h ^= h >> 16u; h *= 0x85EBCA6Bu; h ^= h >> 13u; h *= 0xC2B2AE35u; return h ^ (h >> 16u); }
float4 BakedOpen(uint v) { return float4(v & 255u, (v >> 8u) & 255u, (v >> 16u) & 255u, v >> 24u) / 255.0F; }
// Sky, sun, lamp, black light: 0 dark .. 1 open
float4 BakedShadow(float3 p, float3 n) {
    float4 total = 0.0F.xxxx; float weight = 0.0F; const uint last = (uint)gBaked.y - 1u;
    const float3 q = p / gBaked.x - 0.5F, low = floor(q), f = q - low, share = n * n;
    [loop] for (uint axis = 0u; axis < 3u; ++axis) {
        if (share[axis] < 0.25F) continue;
        const uint face = 2u * axis + (n[axis] < 0.0F ? 1u : 0u);
        [loop] for (uint c = 0u; c < 8u; ++c) {
            const uint3 step = uint3(c & 1u, (c >> 1u) & 1u, c >> 2u), at = asuint(int3(low)) + step; const float3 side = lerp(1.0F - f, f, float3(step)); const float w = share[axis] * side.x * side.y * side.z; if (w <= 0.0F) continue;
            const uint mark = BakedStir(at.x * 0x8DA6B343u + at.y * 0xD8163841u + at.z * 0xCB1AB31Fu + face * 0x165667B1u) | 1u;
            uint i = BakedStir((at.x * 73856093u) ^ (at.y * 19349663u) ^ (at.z * 83492791u) ^ (face * 0x9E3779B9u)) & last;
            [loop] for (uint k = 0u; k <= 48u; ++k) { const uint2 cell = gBakedCells[i]; if (cell.x == 0u) break; if (cell.x == mark) { total += w * BakedOpen(cell.y); weight += w; break; } i = (i + 1u) & last; }
        }
    }
    if (weight > 0.02F) return total / weight;
    const float3 size = gBakedAirSize.xyz, g = (p - gBakedAirPlace.xyz) / gBakedAirStep.xyz; if (any(g < -1.0F) || any(g > size)) return 1.0F.xxxx;
    const float3 v = clamp(g, 0.0F, size - 1.0F), base = min(floor(v), size - 2.0F), r = v - base; total = 0.0F.xxxx;
    [loop] for (uint e = 0u; e < 8u; ++e) { const float3 step = float3(e & 1u, (e >> 1u) & 1u, e >> 2u), side = lerp(1.0F - r, r, step), at = base + step; total += side.x * side.y * side.z * BakedOpen(gBakedAir[uint((at.z * size.y + at.y) * size.x + at.x)]); }
    return total;
}
#endif
