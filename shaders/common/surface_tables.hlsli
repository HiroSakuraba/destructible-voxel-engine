#ifndef DVE_SURFACE_TABLES_HLSLI
#define DVE_SURFACE_TABLES_HLSLI
// Rows that src/player/effects_scene.cpp packs. The includer declares, before this file,
//   StructuredBuffer<uint4> gEffectsFrame   (rebuilt every frame) and
//   StructuredBuffer<uint4> gEffectsBulk    (trees, triangles, pictures, voxel grids).
static const uint kSurfaceRows = 16u;
static const uint kNoRow = 0xFFFFFFFFu;

uint4 FrameRow(uint i) { return gEffectsFrame[i]; }
float4 FrameFloat(uint i) { return asfloat(gEffectsFrame[i]); }
float4 BulkFloat(uint i) { return asfloat(gEffectsBulk[i]); }
uint SurfaceRow(uint surface) { return gEffectsFrame[0].x + surface * kSurfaceRows; }

float3 PictureSrgb(float3 c) { return float3(c.x <= 0.04045F ? c.x / 12.92F : pow((c.x + 0.055F) / 1.055F, 2.4F), c.y <= 0.04045F ? c.y / 12.92F : pow((c.y + 0.055F) / 1.055F, 2.4F),
                                             c.z <= 0.04045F ? c.z / 12.92F : pow((c.z + 0.055F) / 1.055F, 2.4F)); }
int WrapTexel(int v, int n) { v %= n; return v < 0 ? v + n : v; }

float HeightTexel(uint row, int2 p, int2 size) {
    const uint at = uint(WrapTexel(p.y, size.y)) * uint(size.x) + uint(WrapTexel(p.x, size.x));
    return float((gEffectsBulk[row + (at >> 4u)][(at >> 2u) & 3u] >> (8u * (at & 3u))) & 255u) / 255.0F;
}
static float gHeightLevel = 0.0F;   // which halved copy heights are read from, for relief that is only shading
float HeightPicture(uint row, uint packedSize, float2 uv) {
    int2 size = int2(packedSize & 65535u, packedSize >> 16u);
    const float level = min(gHeightLevel, float(firstbithigh(uint(max(size.x, size.y)))));
    const uint first = uint(level);
    const float part = level - float(first);
    float sum = 0.0F;
    [loop] for (uint k = 0u; k <= first + (part > 0.0F ? 1u : 0u); ++k) {
        if (k >= first) {
            const float2 p = frac(uv) * float2(size) - 0.5F, f = frac(p);
            const int2 i = int2(floor(p));
            sum += (k == first ? 1.0F - part : part) * lerp(lerp(HeightTexel(row, i, size), HeightTexel(row, i + int2(1, 0), size), f.x),
                                                            lerp(HeightTexel(row, i + int2(0, 1), size), HeightTexel(row, i + int2(1, 1), size), f.x), f.y);
        }
        row += (uint(size.x) * uint(size.y) + 15u) / 16u;
        size = max(size / 2, int2(1, 1));
    }
    return sum;
}
float4 ColorTexel(uint row, int2 p, int2 size) {
    const uint at = uint(WrapTexel(p.y, size.y)) * uint(size.x) + uint(WrapTexel(p.x, size.x));
#ifdef DVE_VIRTUAL_PAGES
    const uint v = PicturePage(row,at>>2u,(uint(size.x*size.y)+3u)/4u)[at&3u];
#else
    const uint v = gEffectsBulk[row + (at >> 2u)][at & 3u];
#endif
    return float4(v & 255u, (v >> 8u) & 255u, (v >> 16u) & 255u, v >> 24u) / 255.0F;
}
float4 ColorPicture(uint row, uint packedSize, float2 uv, bool srgb) {
    const int2 size = int2(packedSize & 65535u, packedSize >> 16u);
    const float2 p = frac(uv) * float2(size) - 0.5F, f = frac(p);
    const int2 i = int2(floor(p));
    float4 c[4];
    c[0] = ColorTexel(row, i, size); c[1] = ColorTexel(row, i + int2(1, 0), size); c[2] = ColorTexel(row, i + int2(0, 1), size); c[3] = ColorTexel(row, i + int2(1, 1), size);
    if (srgb) { [unroll] for (uint k = 0u; k < 4u; ++k) c[k].rgb = PictureSrgb(c[k].rgb); }
    return lerp(lerp(c[0], c[1], f.x), lerp(c[2], c[3], f.x), f.y);
}

// Texture anti-tiling (sample_voxel_image_untiled in src/voxel_textures.cpp): which shifted copies of the picture
// meet at uv, and how strongly.
struct UntiledTaps { float2 shift[4]; float weight[4]; };
UntiledTaps UntiledAt(float2 uv, float band, int projection) {
    UntiledTaps t;
    band = min(band, 0.5F);
    const float2 q = uv - 0.5F, j = floor(q);
    float2 s = saturate((q - j - 0.5F) / (2.0F * max(band, 1.0e-6F)) + 0.5F);
    s = s * s * (3.0F - 2.0F * s);
    [unroll] for (uint k = 0u; k < 4u; ++k) {
        const int2 tile = int2(j) + int2(k & 1u, k >> 1u);
        t.weight[k] = ((k & 1u) != 0u ? s.x : 1.0F - s.x) * ((k >> 1u) != 0u ? s.y : 1.0F - s.y);
        uint h = uint(tile.x) * 0x8da6b343u ^ uint(tile.y) * 0xd8163841u ^ uint(projection + 1) * 0xcb1ab31fu;
        h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
        t.shift[k].x = float(h >> 8u) / 16777216.0F;
        h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
        t.shift[k].y = float(h >> 8u) / 16777216.0F;
    }
    return t;
}
float HeightUntiled(uint row, uint packedSize, float2 uv, float band, int projection) {
    if (!(band > 0.0F)) return HeightPicture(row, packedSize, uv);
    const UntiledTaps t = UntiledAt(uv, band, projection);
    float sum = 0.0F;
    [loop] for (uint k = 0u; k < 4u; ++k) if (t.weight[k] > 0.0F) sum += t.weight[k] * HeightPicture(row, packedSize, uv + t.shift[k]);
    return sum;
}
float4 ColorUntiled(uint row, uint packedSize, float2 uv, float band, int projection, bool srgb) {
    if (!(band > 0.0F)) return ColorPicture(row, packedSize, uv, srgb);
    const UntiledTaps t = UntiledAt(uv, band, projection);
    float4 sum = 0.0F.xxxx;
    [loop] for (uint k = 0u; k < 4u; ++k) if (t.weight[k] > 0.0F) sum += t.weight[k] * ColorPicture(row, packedSize, uv + t.shift[k], srgb);
    return sum;
}
// The optional 64-entry table follows the six fixed frame rows.
float3 StackReflection(float cosine) {
    const float t = acos(saturate(cosine)) * (126.0F / kPi);
    const uint i = min((uint)t, 62u);
    return lerp(FrameFloat(6u+i).rgb, FrameFloat(7u+i).rgb, saturate(t-i));
}
SurfaceLayers LoadSurfaceLayers(uint surface) {
    const uint at = SurfaceRow(surface);
    const float4 coat = FrameFloat(at + 4u), film = FrameFloat(at + 6u), sheen = FrameFloat(at + 8u);
    SurfaceLayers l;
    l.clearCoat = coat.x; l.clearCoatRoughness = coat.y; l.baseIor = coat.w;
    l.stack = film.w < 0 && gEffectsFrame[0].x == 70u;
    l.iridescence = film.z; l.iridescenceIor = film.w; l.iridescenceThicknessNm = asfloat(gEffectsFrame[at + 7u].x);
    l.sheenColor = sheen.rgb; l.sheenRoughness = sheen.w;
    return l;
}
#endif
