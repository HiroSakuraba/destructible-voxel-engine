#ifndef DVE_MINERAL_PATTERNS_3D_HLSLI
#define DVE_MINERAL_PATTERNS_3D_HLSLI

// ============================================================================
// DVE-ProceduralGeology — 3D Solid Mineral Pattern Evaluators (MIT)
// Companion to shaders/common/material_surface_detail.hlsli.
// World-space solid evaluation: carving/blasting voxels reveals continuous
// internal laminae, mica flakes, granite crystal mosaics, and schiller cells.
// ============================================================================

#include "mineral_micro_optics.hlsli"

struct Voronoi3DGpu {
    float  f1;
    float  f2;
    uint   cellId;
    float3 cellAxis;
    float  edgeDistance; // true distance to the shared cell wall (cell units)
    float3 cellCenter;
};

float3 GeoHash3f(int3 p, uint seed) {
    uint h0 = GeoHash3i(p, seed);
    uint h1 = GeoPcgU32(h0 ^ 0xA511E9B3u);
    uint h2 = GeoPcgU32(h1 ^ 0x63D83595u);
    return float3(GeoU32ToUnit(h0), GeoU32ToUnit(h1), GeoU32ToUnit(h2));
}

float3 GeoHashUnitDir(uint id) {
    float u = GeoU32ToUnit(GeoPcgU32(id ^ 0x27D4EB2Du));
    float v = GeoU32ToUnit(GeoPcgU32(id ^ 0x165667B1u));
    float z = 2.0F * u - 1.0F;
    float r = sqrt(max(0.0F, 1.0F - z * z));
    float phi = 2.0F * kGeoPi * v;
    return float3(r * cos(phi), z, r * sin(phi));
}

Voronoi3DGpu GeoVoronoi3D(float3 p, float jitter, uint seed) {
    int3 ip = int3(floor(p));
    float d1 = 1.0e9F;
    float d2 = 1.0e9F;
    uint bestId = 0u;
    float3 bestPt = float3(0.0F, 0.0F, 0.0F);
    float3 secondPt = float3(0.0F, 0.0F, 0.0F);

    [unroll]
    for (int dz = -1; dz <= 1; ++dz) {
        [unroll]
        for (int dy = -1; dy <= 1; ++dy) {
            [unroll]
            for (int dx = -1; dx <= 1; ++dx) {
                int3 c = ip + int3(dx, dy, dz);
                float3 rnd = GeoHash3f(c, seed);
                float3 pt = float3(c) + 0.5F + (rnd - 0.5F) * jitter;
                float3 diff = pt - p;
                float dist2 = dot(diff, diff);
                if (dist2 < d1) {
                    d2 = d1;
                    secondPt = bestPt;
                    d1 = dist2;
                    bestPt = pt;
                    bestId = GeoHash3i(c, seed ^ 0x517CC1B7u);
                } else if (dist2 < d2) {
                    d2 = dist2;
                    secondPt = pt;
                }
            }
        }
    }
    Voronoi3DGpu outV;
    outV.f1 = sqrt(d1);
    outV.f2 = sqrt(d2);
    outV.cellId = bestId;
    outV.cellCenter = bestPt;
    outV.cellAxis = GeoHashUnitDir(bestId);
    outV.edgeDistance = (d2 - d1) / (2.0F * max(length(secondPt - bestPt), 1.0e-6F));
    return outV;
}

// Mirrors dve::geo::value_noise_3d / fbm_3d
float GeoValueNoise3D(float3 p, uint seed) {
    int3 i = int3(floor(p));
    float3 f = p - float3(i);
    float3 u = f * f * (3.0F - 2.0F * f);
    float c000 = GeoU32ToUnit(GeoHash3i(i, seed));
    float c100 = GeoU32ToUnit(GeoHash3i(i + int3(1, 0, 0), seed));
    float c010 = GeoU32ToUnit(GeoHash3i(i + int3(0, 1, 0), seed));
    float c110 = GeoU32ToUnit(GeoHash3i(i + int3(1, 1, 0), seed));
    float c001 = GeoU32ToUnit(GeoHash3i(i + int3(0, 0, 1), seed));
    float c101 = GeoU32ToUnit(GeoHash3i(i + int3(1, 0, 1), seed));
    float c011 = GeoU32ToUnit(GeoHash3i(i + int3(0, 1, 1), seed));
    float c111 = GeoU32ToUnit(GeoHash3i(i + int3(1, 1, 1), seed));
    return lerp(lerp(lerp(c000, c100, u.x), lerp(c010, c110, u.x), u.y),
                lerp(lerp(c001, c101, u.x), lerp(c011, c111, u.x), u.y), u.z);
}

float GeoFbm3D(float3 p, int octaves, uint seed) {
    float sum = 0.0F, amp = 0.5F, norm = 0.0F;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * (2.0F * GeoValueNoise3D(p, seed + uint(i) * 1013u) - 1.0F);
        norm += amp;
        p *= 2.03F;
        amp *= 0.5F;
    }
    return (norm > 0.0F) ? (sum / norm) : 0.0F;
}

struct MineralPatternOutput {
    float3 baseColor;
    float3 normalOffset;
    float3 crystalAxis;
    float  roughness;
    float  metallic;
    float  sssDistanceM;
    float  height;
    MineralOpticsParams optics;
};

// 1. Fissile Shale (2.5 mm stepped laminae + anisotropic cleavage sheen + crevice AO)
MineralPatternOutput SampleFissileShale3D(float3 worldPosM, float beddingCoord, float3 cleavageNormal, uint seed) {
    MineralPatternOutput o = (MineralPatternOutput)0;
    float lamina = (beddingCoord + 0.008F * GeoFbm3D(worldPosM * 14.0F, 3, seed)) / 0.0025F;
    float f = frac(lamina);
    float stepEdge = smoothstep(0.0F, 0.14F, f) * (1.0F - smoothstep(0.86F, 1.0F, f));
    float bedVar = GeoU32ToUnit(GeoPcgU32(uint(int(floor(lamina))) ^ seed));

    o.baseColor = lerp(float3(0.14F, 0.16F, 0.19F), float3(0.26F, 0.28F, 0.31F), bedVar * 0.7F + 0.3F * stepEdge);
    o.roughness = 0.44F + 0.24F * (1.0F - stepEdge);
    o.metallic = 0.0F;
    o.normalOffset = cleavageNormal * ((f - 0.5F) * 0.45F);
    o.crystalAxis = cleavageNormal;
    o.height = f;
    o.optics.anisotropy = 0.55F;
    o.optics.microAo = 0.42F + 0.58F * stepEdge;
    return o;
}

// 2. Mica Schist (muscovite/biotite platelets + binomial glint NDF + thin-film cleavage flash)
MineralPatternOutput SampleMicaSchist3D(float3 worldPosM, float3 foliationNormal, uint seed) {
    MineralPatternOutput o = (MineralPatternOutput)0;
    Voronoi3DGpu fl = GeoVoronoi3D(worldPosM * 140.0F, 0.90F, seed ^ 0xA1CAu);
    float h = GeoU32ToUnit(fl.cellId);
    bool musc = (h > 0.35F);

    o.baseColor = musc ? lerp(float3(0.58F, 0.54F, 0.46F), float3(0.76F, 0.72F, 0.62F), h)
                       : lerp(float3(0.07F, 0.07F, 0.08F), float3(0.15F, 0.13F, 0.11F), h);
    o.roughness = musc ? 0.14F : 0.22F;
    o.metallic = 0.0F;
    o.normalOffset = fl.cellAxis * 0.22F;
    o.crystalAxis = normalize(foliationNormal * 0.78F + fl.cellAxis * 0.22F);
    o.height = 0.5F + 0.4F * (h - 0.5F);
    o.optics.anisotropy = 0.35F;
    o.optics.glintDensity = 4.5e5F;
    o.optics.glintRoughness = 0.09F;
    o.optics.thinFilmNm = musc ? (320.0F + 160.0F * h) : 0.0F;
    o.optics.thinFilmIor = 1.58F;
    o.optics.thinFilmWeight = musc ? 0.35F : 0.0F;
    o.optics.microAo = 0.65F + 0.35F * smoothstep(0.02F, 0.15F, fl.f2 - fl.f1);
    return o;
}

// 3. Granite Voronoi (3D interlocking quartz / orthoclase / plagioclase / biotite crystals)
MineralPatternOutput SampleGraniteVoronoi3D(float3 worldPosM, uint seed) {
    MineralPatternOutput o = (MineralPatternOutput)0;
    Voronoi3DGpu gr = GeoVoronoi3D(worldPosM * 160.0F, 0.88F, seed ^ 0x62A4u);
    float p = GeoU32ToUnit(gr.cellId);
    if (p < 0.35F) {
        o.baseColor = float3(0.64F, 0.63F, 0.60F);
        o.roughness = 0.24F;
        o.optics.glintDensity = 8.0e4F;
        o.optics.glintRoughness = 0.10F;
        o.sssDistanceM = 0.008F;
    } else if (p < 0.75F) {
        o.baseColor = lerp(float3(0.62F, 0.42F, 0.38F), float3(0.74F, 0.54F, 0.48F), (p - 0.35F) / 0.40F);
        o.roughness = 0.58F;
    } else if (p < 0.90F) {
        o.baseColor = float3(0.72F, 0.71F, 0.68F);
        o.roughness = 0.52F;
    } else {
        o.baseColor = float3(0.06F, 0.06F, 0.07F);
        o.roughness = 0.16F;
        o.optics.glintDensity = 2.5e5F;
        o.optics.glintRoughness = 0.08F;
    }
    o.metallic = 0.0F;
    o.normalOffset = gr.cellAxis * 0.18F;
    o.crystalAxis = gr.cellAxis;
    o.optics.microAo = 0.60F + 0.40F * smoothstep(0.01F, 0.10F, gr.f2 - gr.f1);
    o.height = saturate(0.5F + 0.35F * (gr.f2 - gr.f1));
    return o;
}

// 4. Labradorite Twin (lamellar Airy schiller gated per 3D Voronoi crystal)
MineralPatternOutput SampleLabradoriteTwin3D(float3 worldPosM, uint seed) {
    MineralPatternOutput o = (MineralPatternOutput)0;
    Voronoi3DGpu c = GeoVoronoi3D(worldPosM * 65.0F, 0.85F, seed ^ 0x1AB2u);
    float ch = GeoU32ToUnit(c.cellId);
    o.baseColor = float3(0.11F, 0.12F, 0.14F);
    o.roughness = 0.18F + 0.12F * ch;
    o.metallic = 0.0F;
    o.normalOffset = c.cellAxis * 0.12F;
    o.crystalAxis = c.cellAxis;
    o.optics.thinFilmNm = 340.0F + 220.0F * ch;
    o.optics.thinFilmIor = 1.56F;
    o.optics.thinFilmWeight = 0.92F;
    o.optics.microAo = 0.75F + 0.25F * smoothstep(0.01F, 0.08F, c.f2 - c.f1);
    o.height = saturate(0.5F + 0.2F * ch);
    return o;
}

// 5. Columnar basalt (vesicles + darkened cooling joints)
MineralPatternOutput SampleColumnarBasalt3D(float3 worldPosM, float columnJointMask, uint seed) {
    MineralPatternOutput o = (MineralPatternOutput)0;
    Voronoi3DGpu ves = GeoVoronoi3D(worldPosM * 95.0F, 0.92F, seed ^ 0xBA5Au);
    float pore = 1.0F - smoothstep(0.12F, 0.24F, ves.f1);
    float dark = max(pore, columnJointMask);
    o.baseColor = lerp(float3(0.14F, 0.15F, 0.16F), float3(0.06F, 0.06F, 0.07F), dark);
    o.roughness = 0.48F + 0.20F * pore;
    o.crystalAxis = ves.cellAxis;
    o.height = saturate(0.65F - 0.55F * pore - 0.35F * columnJointMask);
    o.optics.glintDensity = 4.0e4F * (1.0F - pore);
    o.optics.glintRoughness = 0.10F;
    o.optics.microAo = 1.0F - 0.65F * dark;
    return o;
}

// 6. Hydrothermal vein quartz
MineralPatternOutput SampleHydrothermalVein3D() {
    MineralPatternOutput o = (MineralPatternOutput)0;
    o.baseColor = float3(0.86F, 0.85F, 0.82F);
    o.roughness = 0.22F;
    o.crystalAxis = float3(0.0F, 1.0F, 0.0F);
    o.sssDistanceM = 0.014F;
    o.height = 0.75F;
    o.optics.glintDensity = 1.2e5F;
    o.optics.glintRoughness = 0.10F;
    o.optics.microAo = 0.90F;
    return o;
}

// 7. Calcite cleavage
MineralPatternOutput SampleCalciteCleavage3D() {
    MineralPatternOutput o = (MineralPatternOutput)0;
    o.baseColor = float3(0.88F, 0.85F, 0.79F);
    o.roughness = 0.20F;
    o.crystalAxis = float3(0.0F, 1.0F, 0.0F);
    o.sssDistanceM = 0.018F;
    o.height = 0.60F;
    o.optics.glintRoughness = 0.10F;
    o.optics.microAo = 0.92F;
    return o;
}

// 8. Pyrite (striated cube faces)
MineralPatternOutput SamplePyriteCubic3D(float3 worldPosM) {
    MineralPatternOutput o = (MineralPatternOutput)0;
    float stria = 0.5F + 0.5F * sin(worldPosM.x * 900.0F);
    o.baseColor = float3(0.82F, 0.74F, 0.45F);
    o.roughness = 0.22F + 0.12F * stria;
    o.metallic = 0.92F;
    o.crystalAxis = float3(0.0F, 1.0F, 0.0F);
    o.height = 0.80F;
    o.optics.anisotropy = 0.40F;
    o.optics.glintRoughness = 0.10F;
    o.optics.microAo = 0.85F + 0.15F * stria;
    return o;
}

// 9. Data-driven 90-preset GPU lookup (matches C++ dve::geo::MineralPresetGPU)
struct MineralPresetGPU {
    float4 albedoRgbF0;            // xyz = chemistry-synthesized linear RGB, w = dielectric F0
    float4 roughMetalAnisoSss;     // x = roughness, y = metallic, z = anisotropy, w = sssDistanceM
    float4 glintFilm;              // x = glintDensity, y = thinFilmNm, z = thinFilmIor, w = thinFilmWeight
    float4 grainPatternMohsCleav;  // x = grainSizeMm, y = patternId, z = mohsHardness, w = cleavageAnisotropy
};

// Grains of a multi-mineral rock (matches C++ dve::geo::MineralPhaseSetGPU, 96 bytes)
struct MineralPhaseSetGPU {
    float4 rgbCumulative[4];   // xyz = linear RGB, w = cumulative fraction
    float4 roughness;
    float4 grainBandActive;    // x = grain size (mm), y = banding, z = 1 when this preset has grains
};

// baseSeed is the material seed; this mixes in the preset id exactly as the C++ version does.
MineralPatternOutput EvalMineralPreset3D(
    MineralPresetGPU preset,
    uint presetId,
    float3 worldPosM,
    float beddingCoord,
    float3 cleavageNormal,
    float columnJointMask,
    uint baseSeed) {
    uint seed = baseSeed ^ (presetId * 2654435761u);
    float grainScale = clamp(2.0F / max(0.05F, preset.grainPatternMohsCleav.x), 0.15F, 8.0F);
    float3 p = worldPosM * grainScale;
    int patId = int(preset.grainPatternMohsCleav.y + 0.5F);

    MineralPatternOutput o;
    if (patId == 0) {
        o = SampleFissileShale3D(p, beddingCoord, cleavageNormal, seed);
    } else if (patId == 1) {
        o = SampleMicaSchist3D(p, cleavageNormal, seed);
    } else if (patId == 2) {
        o = SampleGraniteVoronoi3D(p, seed);
    } else if (patId == 3) {
        o = SampleLabradoriteTwin3D(p, seed);
    } else if (patId == 4) {
        o = SampleColumnarBasalt3D(p, columnJointMask, seed);
    } else if (patId == 5) {
        o = SampleHydrothermalVein3D();
    } else if (patId == 6) {
        o = SampleCalciteCleavage3D();
    } else {
        o = SamplePyriteCubic3D(p);
    }

    float patLum = max(0.08F, dot(o.baseColor, float3(0.2126F, 0.7152F, 0.0722F)));
    float microMod = clamp(0.75F + 0.50F * patLum, 0.65F, 1.35F);
    o.baseColor = saturate(preset.albedoRgbF0.xyz * microMod);
    o.roughness = clamp(0.55F * preset.roughMetalAnisoSss.x + 0.45F * o.roughness, 0.06F, 0.96F);
    o.metallic = preset.roughMetalAnisoSss.y;
    o.optics.anisotropy = clamp(preset.roughMetalAnisoSss.z, -1.0F, 1.0F);
    o.sssDistanceM = preset.roughMetalAnisoSss.w;
    o.optics.glintDensity = preset.glintFilm.x;
    o.optics.thinFilmNm = preset.glintFilm.y;
    o.optics.thinFilmIor = preset.glintFilm.z;
    o.optics.thinFilmWeight = preset.glintFilm.w;
    return o;
}

// ----------------------------------------------------------------------------
// 10. How each mineral grows and colours itself (matches dve::geo::mineral_habits.hpp)
// ----------------------------------------------------------------------------
struct MineralHabitGPU {
    float4 aStyle;       // xyz = main colour, w = HabitStyle (0 = none)
    float4 bScale;       // xyz = pale colour, w = pattern scale (m)
    float4 cRelief;      // xyz = dark colour, w = relief
    float4 meanMetal;    // average colour and metalness, used far away
    float4 metalAbcStri; // xyz = metalness of the three colours, w = striation
    float4 facetsPad;    // x = FacetSet
};

struct CrystalFrameGpu { float3 u; float3 axis; float3 v; };

CrystalFrameGpu GeoCrystalFrame(float3 axis) {
    CrystalFrameGpu f;
    float3 up = (abs(axis.y) < 0.9F) ? float3(0.0F, 1.0F, 0.0F) : float3(1.0F, 0.0F, 0.0F);
    f.u = normalize(cross(up, axis));
    f.axis = axis;
    f.v = cross(axis, f.u);
    return f;
}
float3 GeoToLocal(CrystalFrameGpu f, float3 p) { return float3(dot(p, f.u), dot(p, f.axis), dot(p, f.v)); }
float3 GeoToWorld(CrystalFrameGpu f, float3 p) { return f.u * p.x + f.axis * p.y + f.v * p.z; }

int GeoFacetCount(int s) { return (s == 1) ? 4 : (s == 2) ? 6 : (s == 4) ? 9 : (s == 8) ? 4 : 3; }

float3 GeoFacetPlane(int s, int i) {
    const float r2 = 0.70710678F, r3 = 0.57735027F, h = 0.8660254F;
    float sx = (i == 1 || i == 3) ? -1.0F : 1.0F;
    if (s == 1) return float3(sx * r3, r3, (i >= 2) ? -r3 : r3);
    if (s == 2) {
        if (i < 2) return float3(r2, sx * r2, 0.0F);
        if (i < 4) return float3(0.0F, r2, sx * r2);
        return float3(r2, 0.0F, (i == 5) ? -r2 : r2);
    }
    if (s == 3) return float3((i == 0) ? 0.702F : -0.351F, 0.712F, (i == 0) ? 0.0F : ((i == 1) ? h * 0.702F : -h * 0.702F));
    if (s == 4 || s == 8) {
        if (s == 8 && i == 3) return float3(0.0F, 1.0F, 0.0F);
        int k = i % 3;
        float3 side = float3((k == 0) ? 1.0F : ((k == 1) ? 0.5F : -0.5F), 0.0F, (k == 0) ? 0.0F : h);
        if (i < 3) return side;
        return float3(side.x * 0.786F, (i < 6) ? 0.618F : -0.618F, side.z * 0.786F);
    }
    if (s == 6) return (i == 2) ? float3(0.0F, 1.0F, 0.0F) : float3(0.4695F, 0.0F, (i == 0) ? 0.8829F : -0.8829F);
    return float3((i == 0) ? 1.0F : 0.0F, (i == 1) ? 1.0F : 0.0F, (i == 2) ? 1.0F : 0.0F);
}

float GeoBandLevel(float r, uint seed) {
    float k = floor(r);
    int i = int(k);
    float lo = GeoU32ToUnit(GeoHash3i(int3(i, 5, 9), seed));
    float hi = GeoU32ToUnit(GeoHash3i(int3(i + 1, 5, 9), seed));
    return lo + (hi - lo) * smoothstep(0.7F, 1.0F, r - k);
}
float GeoStripe(float x, uint seed) { return GeoU32ToUnit(GeoHash3i(int3(int(floor(x)), 3, 1), seed)); }

void ApplyMineralHabit3D(inout MineralPatternOutput m, MineralHabitGPU habit, float3 pos, float3 n, float bedding, uint seed, float footprintM) {
    int style = int(habit.aStyle.w + 0.5F);
    if (style == 0) return;
    float inv = 1.0F / max(habit.bScale.w, 0.00005F);
    float relief = habit.cRelief.w, striation = habit.metalAbcStri.w;
    int facets = int(habit.facetsPad.x + 0.5F);
    float3 q = pos * inv;
    float wb = 0.0F, wc = 0.0F, ao = 1.0F, height = 0.5F, shade = 1.0F, filmShift = 0.0F, filmGain = 1.0F;
    float3 tilt = float3(0.0F, 0.0F, 0.0F);

    if (style == 1) { // growth bands
        Voronoi3DGpu g = GeoVoronoi3D(q, 0.85F, seed ^ 0xB07u);
        float level = GeoBandLevel(g.f1 * 13.0F + 0.9F * GeoFbm3D(q * 2.2F, 2, seed), seed ^ 0xB1u);
        wb = smoothstep(0.55F, 0.85F, level);
        wc = 1.0F - smoothstep(0.12F, 0.40F, level);
        float3 outward = q - g.cellCenter;
        tilt = (outward - n * dot(outward, n)) * (1.6F * relief);
        ao = 0.55F + 0.45F * smoothstep(0.0F, 0.10F, g.edgeDistance);
        height = saturate(1.0F - g.f1);
    } else if (style == 2) { // crystal faces
        Voronoi3DGpu g = GeoVoronoi3D(q, 0.90F, seed ^ 0xFACEu);
        CrystalFrameGpu f = GeoCrystalFrame(g.cellAxis);
        float3 local = GeoToLocal(f, q - g.cellCenter), nl = GeoToLocal(f, n);
        int best = 0;
        float bestDot = -1.0F;
        for (int i = 0; i < GeoFacetCount(facets); ++i) {
            float d = abs(dot(GeoFacetPlane(facets, i), nl));
            if (d > bestDot) { bestDot = d; best = i; }
        }
        float3 face = GeoFacetPlane(facets, best);
        if (dot(face, nl) < 0.0F) face = -face;
        float ch = GeoU32ToUnit(g.cellId);
        float3 along = float3(0.0F, 1.0F, 0.0F);
        if (facets == 0) along = GeoFacetPlane(0, (best + 1) % 3);
        else if (facets != 4) along = float3(0.7071F, 0.0F, 0.7071F);
        float level = GeoStripe(dot(local, along) * 26.0F, g.cellId);
        float core = smoothstep(0.16F, 0.36F, g.edgeDistance + 0.10F * (ch - 0.5F));
        float rim = 1.0F - smoothstep(0.015F, 0.07F, g.edgeDistance);
        wb = 0.85F * core;
        wc = saturate(max(0.55F * rim, 0.65F * smoothstep(0.50F, 1.0F, ch)) * (1.0F - 0.6F * core));
        shade = 1.0F + 0.45F * striation * (level - 0.5F);
        tilt = (GeoToWorld(f, face) - n) * relief + GeoToWorld(f, along) * (0.30F * striation * (level - 0.5F));
        ao = 0.60F + 0.40F * smoothstep(0.0F, 0.05F, g.edgeDistance);
        height = saturate(0.35F + 0.4F * ch + 0.5F * g.edgeDistance);
    } else if (style == 3) { // layers along bedding
        float level = GeoBandLevel(bedding * inv + 0.45F * GeoFbm3D(q * 0.35F, 3, seed), seed ^ 0xBEDu);
        wb = smoothstep(0.55F, 0.85F, level);
        wc = 1.0F - smoothstep(0.10F, 0.38F, level);
        shade = 1.0F + 0.16F * GeoFbm3D(q * 2.5F, 3, seed + 7u);
        height = 0.35F + 0.4F * level;
    } else if (style == 4) { // silky fibres
        float streak = GeoFbm3D(q * float3(5.0F, 0.35F, 5.0F), 3, seed);
        float wave = sin(q.y * 1.7F + 1.4F * GeoFbm3D(q * float3(0.7F, 0.2F, 0.7F), 2, seed + 5u) + 0.8F * streak);
        wb = smoothstep(0.15F, 0.95F, wave + 0.5F * streak);
        wc = 1.0F - smoothstep(-0.95F, -0.25F, wave + 0.7F * streak);
        tilt = float3(streak, 0.0F, GeoFbm3D(q * float3(5.0F, 0.35F, 5.0F), 2, seed + 9u)) * (0.5F * relief);
        shade = 1.0F + 0.35F * streak;
        height = saturate(0.5F + 0.4F * streak);
    } else if (style == 5) { // tarnish patches
        Voronoi3DGpu g = GeoVoronoi3D(q * 1.7F, 0.95F, seed ^ 0x7A2u);
        float ch = GeoU32ToUnit(g.cellId) - 0.5F;
        wb = smoothstep(-0.05F, 0.22F, GeoFbm3D(q * 0.8F, 3, seed + 1u) + 0.25F * ch);
        wc = smoothstep(0.02F, 0.25F, GeoFbm3D(q * 1.1F, 3, seed + 2u) - 0.20F * ch);
        tilt = g.cellAxis * (0.45F * relief);
        filmShift = 190.0F * GeoFbm3D(q * 0.9F, 3, seed + 3u) + 90.0F * ch;
        filmGain = 0.35F + 0.65F * max(wb, wc);
        ao = 0.75F + 0.25F * smoothstep(0.0F, 0.08F, g.edgeDistance);
        height = 0.5F + 0.6F * ch;
    } else if (style == 6) { // clouds and veins
        float3 warp = float3(GeoFbm3D(q * 0.7F, 3, seed + 1u), GeoFbm3D(q * 0.7F, 3, seed + 2u), GeoFbm3D(q * 0.7F, 3, seed + 3u));
        float vein = abs(GeoFbm3D(q * 0.6F + warp * 1.3F, 4, seed + 4u));
        float where = smoothstep(-0.15F, 0.25F, GeoFbm3D(q * 0.35F, 2, seed + 5u));
        wb = smoothstep(-0.20F, 0.35F, GeoFbm3D(q + warp, 3, seed + 6u));
        wc = (1.0F - smoothstep(0.0F, 0.055F, vein)) * where;
    } else if (style == 7) { // threads in a host
        float3 warp = float3(GeoFbm3D(q, 2, seed + 1u), GeoFbm3D(q, 2, seed + 2u), GeoFbm3D(q, 2, seed + 3u));
        float thread = abs(GeoFbm3D(q * 0.8F + warp, 3, seed + 4u));
        float where = smoothstep(-0.10F, 0.15F, GeoFbm3D(q * 0.45F, 2, seed + 5u));
        float host = 1.0F - (1.0F - smoothstep(0.05F, 0.075F, thread)) * where;
        wb = host;
        wc = host * 0.6F * smoothstep(-0.1F, 0.4F, GeoFbm3D(q * 1.3F, 3, seed + 6u));
        tilt = warp * (0.6F * relief * (1.0F - host));
        height = 0.7F - 0.3F * host;
    } else { // feldspar and mica flash
        Voronoi3DGpu g = GeoVoronoi3D(q, 0.85F, seed ^ 0x1AB2u);
        CrystalFrameGpu f = GeoCrystalFrame(g.cellAxis);
        float twin = GeoStripe(GeoToLocal(f, q - g.cellCenter).x * 22.0F, g.cellId);
        wb = 0.8F * smoothstep(0.75F, 1.0F, twin);
        wc = 1.0F - smoothstep(0.0F, 0.03F, g.edgeDistance);
        filmShift = 190.0F * (GeoU32ToUnit(g.cellId) - 0.5F) + 110.0F * GeoFbm3D(q * 1.4F, 3, seed + 3u);
        filmGain = smoothstep(-0.35F, 0.10F, GeoFbm3D(q * 1.1F, 2, seed + 4u));
        tilt = g.cellAxis * (0.25F * relief);
        ao = 0.80F + 0.20F * smoothstep(0.0F, 0.04F, g.edgeDistance);
    }

    float fade = smoothstep(0.15F, 0.9F, footprintM * inv);
    float3 color = saturate(lerp(lerp(habit.aStyle.xyz, habit.bScale.xyz, saturate(wb)), habit.cRelief.xyz, saturate(wc)) * shade);
    float metal = lerp(lerp(habit.metalAbcStri.x, habit.metalAbcStri.y, saturate(wb)), habit.metalAbcStri.z, saturate(wc));
    m.baseColor = lerp(color, habit.meanMetal.xyz, fade);
    m.metallic = lerp(metal, habit.meanMetal.w, fade);
    m.normalOffset = tilt * (1.0F - fade);
    m.optics.microAo = lerp(ao, 1.0F, fade);
    m.height = lerp(height, 0.5F, fade);
    if (m.optics.thinFilmNm > 1.0F) {
        m.optics.thinFilmNm = clamp(m.optics.thinFilmNm + filmShift * (1.0F - fade), 180.0F, 700.0F);
        m.optics.thinFilmWeight *= filmGain;
    }
}

// As above, plus the mineral's own pattern, or separate mineral grains for rocks such as granite. footprintM is the pixel size on
// the surface: grains smaller than it fade to their average, so distant rock does not shimmer.
MineralPatternOutput EvalMineralRock3D(
    MineralPresetGPU preset,
    MineralPhaseSetGPU phases,
    MineralHabitGPU habit,
    uint presetId,
    float3 worldPosM,
    float3 macroNormal,
    float beddingCoord,
    float3 cleavageNormal,
    float columnJointMask,
    float footprintM,
    uint baseSeed) {
    MineralPatternOutput o = EvalMineralPreset3D(preset, presetId, worldPosM, beddingCoord, cleavageNormal, columnJointMask, baseSeed);
    ApplyMineralHabit3D(o, habit, worldPosM, normalize(macroNormal), beddingCoord, baseSeed, footprintM);
    if (phases.grainBandActive.z < 0.5F) return o;

    float grainM = max(phases.grainBandActive.x, 0.05F) * 0.001F;
    Voronoi3DGpu grain = GeoVoronoi3D(worldPosM * (1.0F / grainM), 0.88F, baseSeed ^ 0x62A4u);
    float pick = GeoU32ToUnit(grain.cellId);
    if (phases.grainBandActive.y > 0.0F) {
        float wave = sin(beddingCoord * (0.157F / grainM) + 2.5F * GeoFbm3D(worldPosM * 3.0F, 2, baseSeed));
        pick = saturate(pick + 0.45F * phases.grainBandActive.y * wave * pick);
    }
    int k = 3;
    if (pick < phases.rgbCumulative[0].w) k = 0;
    else if (pick < phases.rgbCumulative[1].w) k = 1;
    else if (pick < phases.rgbCumulative[2].w) k = 2;

    float4 cum = float4(phases.rgbCumulative[0].w, phases.rgbCumulative[1].w, phases.rgbCumulative[2].w, phases.rgbCumulative[3].w);
    float4 frac4 = cum - float4(0.0F, cum.x, cum.y, cum.z);
    float3 meanColor = phases.rgbCumulative[0].xyz * frac4.x + phases.rgbCumulative[1].xyz * frac4.y
                     + phases.rgbCumulative[2].xyz * frac4.z + phases.rgbCumulative[3].xyz * frac4.w;
    float meanRough = dot(phases.roughness, frac4);
    float rough = phases.roughness[k];
    float3 color = phases.rgbCumulative[k].xyz * (0.90F + 0.20F * GeoU32ToUnit(GeoPcgU32(grain.cellId ^ 0xA5A5u)));

    float fade = smoothstep(0.5F, 2.5F, footprintM / grainM);
    o.baseColor = lerp(color, meanColor, fade);
    o.roughness = lerp(rough, meanRough, fade);
    o.normalOffset = grain.cellAxis * (0.12F * (1.0F - fade));
    o.height = 0.5F + 0.2F * (GeoU32ToUnit(GeoPcgU32(grain.cellId)) - 0.5F) * (1.0F - fade);
    o.optics.microAo = 0.80F + 0.20F * max(fade, smoothstep(0.01F, 0.06F, grain.edgeDistance));
    o.optics.glintDensity = (rough < 0.30F) ? preset.glintFilm.x : 0.25F * preset.glintFilm.x;
    o.optics.thinFilmWeight = (rough < 0.20F) ? preset.glintFilm.w : 0.0F;
    return o;
}

#endif // DVE_MINERAL_PATTERNS_3D_HLSLI
