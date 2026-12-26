#ifndef DVE_DISTANCE_FIELD_HLSLI
#define DVE_DISTANCE_FIELD_HLSLI
// Soft shadows from grids of distances to the nearest surface (dve::render::DistanceField). A ray steps as far as nothing
// can be; how narrowly it slips past things tells how much of the light they hide. Include after the declarations of
// gFieldCells (four byte cells to a word), gField (x cells along a side, y grids) and gFieldPlace[8] (origin, cell size).
float FieldCell(uint start, uint3 c, uint n) { const uint i = start + (c.z * n + c.y) * n + c.x; return float((gFieldCells[i >> 2u] >> ((i & 3u) * 8u)) & 0xFFu); }
// Metres to the nearest surface; below 0 outside all grids
float FieldAt(float3 p, out float cell) {
    const uint n = (uint)gField.x, count = min((uint)gField.y, 8u); cell = 0.0F;
    [loop] for (uint l = 0u; l < count; ++l) {
        const float3 q = (p - gFieldPlace[l].xyz) / gFieldPlace[l].w - 0.5F; if (any(q < 0.0F) || any(q >= float(n) - 1.0F)) continue;
        const uint3 c = uint3(q); const float3 f = q - float3(c); const uint start = l * n * n * n; cell = gFieldPlace[l].w;
        const float4 low = float4(FieldCell(start, c, n), FieldCell(start, c + uint3(1, 0, 0), n), FieldCell(start, c + uint3(0, 1, 0), n), FieldCell(start, c + uint3(1, 1, 0), n));
        const float4 high = float4(FieldCell(start, c + uint3(0, 0, 1), n), FieldCell(start, c + uint3(1, 0, 1), n), FieldCell(start, c + uint3(0, 1, 1), n), FieldCell(start, c + uint3(1, 1, 1), n));
        const float4 e = lerp(low, high, f.z); const float2 r = lerp(e.xz, e.yw, f.x); return lerp(r.x, r.y, f.y) * (16.0F / 255.0F) * cell;
    }
    return -1.0F;
}
// 1 lit .. 0 dark. spread: tangent of the light's radius as seen from p; reach: metres to look, or to the light
float FieldShadow(float3 p, float3 n, float3 toLight, float reach, float spread, float jitter) {
    if (dot(n, toLight) <= 0.0F) return 1.0F;
    float cell; if (FieldAt(p, cell) < 0.0F) return 1.0F;
    const float3 from = p + n * (1.8F * cell); // off its own cells
    const float first = cell, climb = dot(n, toLight);
    float lit = 1.0F, t = (0.6F + 0.4F * jitter) * cell;
    [loop] for (uint i = 0u; i < 80u && t < reach; ++i) {
        const float h = FieldAt(from + toLight * t, cell); if (h < 0.0F) break;
        // Where coarser cells take over the surface itself still fills them, until the ray has climbed clear of it
        if (1.8F * first + t * climb < 1.75F * cell) { t += 0.35F * cell; continue; }
        const float clear = h - 0.5F * cell; if (clear <= 0.0F) return 0.0F;
        lit = min(lit, clear / max(spread * t, 1.0e-6F)); if (lit < 0.02F) return 0.0F;
        t += max(clear, 0.35F * cell);
    }
    return smoothstep(0.0F, 1.0F, saturate(lit));
}
#endif
