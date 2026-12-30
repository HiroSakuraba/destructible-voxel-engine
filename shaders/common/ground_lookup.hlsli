#ifndef DVE_GROUND_LOOKUP_HLSLI
#define DVE_GROUND_LOOKUP_HLSLI
// Offsets into the effects frame. Zero in frame row 5 means ground is inactive.
#define DVE_GROUND_PROBE 8u

struct GroundCellGpu {
    bool found;
    float traffic, film, soak, compaction;
    float2 heading;            // angle-doubled direction x coherence
    uint snow;                 // SnowState
    float puddle;
    float snowDepth;           // metres
    uint tile, flags;
};

// One hash probe sequence, one popcount prefix, one cell load: about 6 loads for a hit.
GroundCellGpu GroundCellAt(uint2 objectId, int3 voxel, uint face) {
    GroundCellGpu c = (GroundCellGpu)0; c.tile = 0xFFFFu;
    const uint4 offsets = FrameRow(FrameRow(5u).w);
    const uint size = offsets.y - offsets.x;
    if (size == 0u) return c;
    const int3 brick = voxel >> 3; // Arithmetic shift rounds down for negative coordinates.
    if (any(brick < int3(-32768,-8192,-32768)) || any(brick > int3(32767,8191,32767))) return c;
    const uint xz = GroundPackXZ(brick.x, brick.z), yf = GroundPackYFace(brick.y, face);
    uint h = GroundHash(objectId.x, xz, yf ^ objectId.y) & (size - 1u);
    [loop] for (uint probe = 0u; probe < DVE_GROUND_PROBE; ++probe, h = (h + 1u) & (size - 1u)) {
        const uint4 e = FrameRow(offsets.x + h);
        if (e.w == 0u) return c;
        if (e.x != objectId.x || e.y != objectId.y || e.z != xz || (e.w & 0x1FFFFu) != yf) continue;
        const uint page = (e.w >> 17u) - 1u;
        const int3 l = voxel & 7;
        const uint local = uint(l.x + 8 * (l.y + 8 * l.z)), word = local >> 5u, bit = local & 31u;
        uint before = 0u, mine = 0u;
        [unroll] for (uint q = 0u; q < 4u; ++q) {
            const uint4 m = FrameRow(offsets.y + page * 5u + 1u + q);
            [unroll] for (uint k = 0u; k < 4u; ++k) {
                const uint w = q * 4u + k;
                before += w < word ? countbits(m[k]) : (w == word ? countbits(m[k] & ((1u << bit) - 1u)) : 0u);
                mine = w == word ? m[k] : mine;
            }
        }
        if (((mine >> bit) & 1u) == 0u) return c;
        const uint4 v = FrameRow(offsets.z + FrameRow(offsets.y + page * 5u).x + before);
        c.found = true;
        c.puddle = asfloat(v.w);
        c.traffic = float(v.x & 0xFFu) / 255.0F; c.film = float((v.x >> 8u) & 0xFFu) / 255.0F;
        c.soak = float((v.x >> 16u) & 0xFFu) / 255.0F; c.compaction = float(v.x >> 24u) / 255.0F;
        c.heading = float2(float(int(v.y << 24u) >> 24), float(int(v.y << 16u) >> 24)) / 127.0F;
        c.snow = (v.y >> 16u) & 0xFFu; c.snowDepth = float(v.y >> 24u) * 0.004F;
        c.tile = v.z & 0xFFFFu; c.flags = (v.z >> 16u) & 0xFFu;
        return c;
    }
    return c;
}

// The print under a point of a cell's face: sink and rim in metres (the CPU's Q8 scales).
float2 GroundPrintAt(uint tile, float2 faceUv) {
    if (tile == 0xFFFFu) return float2(0.0F, 0.0F);
    const uint2 t = min(uint2(saturate(faceUv) * 4.0F), uint2(3u, 3u));
    const uint i = t.x + 4u * t.y;
    const uint base = FrameRow(FrameRow(5u).w).w + tile * 2u;
    const uint4 sink = FrameRow(base), rim = FrameRow(base + 1u);
    const uint s = (sink[i >> 2u] >> ((i & 3u) * 8u)) & 0xFFu, r = (rim[i >> 2u] >> ((i & 3u) * 8u)) & 0xFFu;
    return float2(float(s) / 255.0F * 0.32F, float(r) / 255.0F * 0.04F);
}


float GroundHeight(uint tile, float2 uv) {
    const float2 print = GroundPrintAt(tile, uv);
    return print.y - print.x;
}

void ApplyGround(inout ExtraSurface s, uint owner, float3 position, float3 normal,
                 float3x3 rotation, float footprint, out float2 trafficHeading) {
    trafficHeading = 0.0F.xx;
    const uint object = FrameRow(0u).y + owner;
    const float3 scale = FrameFloat(object + 2u).xyz;
    if (any(scale <= 0.0F)) return;
    const float3 a = abs(normal);
    const uint axis = a.x > a.y && a.x > a.z ? 0u : (a.y > a.z ? 1u : 2u);
    const uint face = axis * 2u + (normal[axis] > 0.0F ? 0u : 1u);
    const float3 v = position / scale - normal * 0.5F;
    const GroundCellGpu c = GroundCellAt(FrameRow(object + 3u).xy, int3(floor(v)), face);
    if (!c.found) return;
    const float2 uv = frac(axis == 0u ? v.zy : (axis == 1u ? v.xz : v.xy));
    const float2 imprint = GroundPrintAt(c.tile, uv);
    trafficHeading = c.heading * c.traffic;
    if (c.tile != 0xFFFFu) {
        const float2 meters = axis == 0u ? scale.zy : (axis == 1u ? scale.xz : scale.xy);
        const float2 dx = float2(0.25F, 0.0F);
        const float2 dy = dx.yx;
        float2 slope = float2(GroundHeight(c.tile, uv + dx) - GroundHeight(c.tile, uv - dx),
                              GroundHeight(c.tile, uv + dy) - GroundHeight(c.tile, uv - dy));
        slope = clamp(2.0F * slope / meters, -0.6F, 0.6F);
        const float3 tilt = axis == 0u ? float3(0, slope.y, slope.x) :
                           (axis == 1u ? float3(slope.x, 0, slope.y) : float3(slope, 0));
        const float visible = 1.0F - smoothstep(0.1F, 0.5F, footprint / min(meters.x, meters.y));
        s.normal = normalize(s.normal - visible * mul(rotation, tilt));
    }
    const GroundSnowLook snow = GroundSnowShade(c.snow, c.snowDepth);
    const float cover = saturate(c.snowDepth / 0.03F);
    s.baseColor = s.baseColor * (1.0F - cover) + snow.albedo.xxx;
    s.metallic *= 1.0F - cover;
    s.roughness = lerp(s.roughness, snow.roughness, cover);
    GroundWet water;
    water.film = c.film;
    water.soak = c.soak;
    const GroundWetLook wet = GroundWetShade(water, 1.0F - s.metallic);
    const float wear = c.traffic * (0.7F + 0.3F * length(c.heading));
    s.baseColor *= wet.darken * (1.0F - 0.22F * wear - 0.36F * saturate(imprint.x * 100.0F)
                                 + 0.14F * saturate(imprint.y * 150.0F));
    const float pool = saturate(c.puddle / 0.02F);
    s.specular = lerp(s.specular, 0.25F, pool);
    s.baseColor *= 1.0F - 0.18F * pool;
    s.roughness = lerp(max(0.04F, s.roughness * (1.0F - 0.35F * wear - 0.2F * c.compaction)), lerp(0.08F, 0.025F, pool), wet.gloss);
}
#endif
