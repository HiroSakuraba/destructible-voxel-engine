#ifndef DVE_SAND_GRAINS_3D_HLSLI
#define DVE_SAND_GRAINS_3D_HLSLI
// ============================================================================
// DVE-ProceduralGeology — 3D Biogenic & Mineral Sand Shaders (MIT, HLSL)
// Matches C++ dve::geo::sand_collections.hpp (24 world sand collections +
// creature-derived biogenic grain morphologies + aeolian ripples & swash wetness).
// ============================================================================

#include "mineral_patterns_3d.hlsli"

struct SandCollectionGPU {
    float4 meanAlbedoRgbF0;     // xyz = mixture linear RGB, w = dielectric F0
    float4 roughMetalGlintSss;  // x = roughness, y = metallic, z = glint density, w = SSS
    float4 grainSortRipple;     // x = meanGrainMm, y = sortingSigmaPhi, z = rippleWavelengthM, w = rippleAmplitudeM
    float4 bioPlacerNacreIor;   // x = biogenicFraction, y = placerStriping, z = nacreWeight, w = meanIor
};

struct SandRippleGPU {
    float  heightM;
    float3 normal;
    float  crestMask;
};

SandRippleGPU EvalSandRipplesGPU(float3 worldPosM, float3 windDirXZ, float wavelengthM, float amplitudeM, uint seed) {
    SandRippleGPU o;
    float wl = max(0.04F, wavelengthM);
    float3 wd = normalize(float3(windDirXZ.x, 0.0F, windDirXZ.z));
    float3 perp = float3(-wd.z, 0.0F, wd.x);

    float u = dot(worldPosM, wd);
    float v = dot(worldPosM, perp);
    float warp = 0.35F * wl * GeoFbm3D(float3(u * 0.45F, 0.0F, v * 0.85F), 2, seed);
    float phase = (2.0F * kGeoPi) * (u + warp) / wl;

    float hNorm = 0.78F * sin(phase) + 0.22F * sin(2.0F * phase - 0.45F);
    float dhDu = (2.0F * kGeoPi / wl) * amplitudeM * (0.78F * cos(phase) + 0.44F * cos(2.0F * phase - 0.45F));

    o.heightM = amplitudeM * hNorm;
    o.normal = normalize(float3(-wd.x * dhDu, 1.0F, -wd.z * dhDu));
    o.crestMask = smoothstep(0.35F, 0.92F, hNorm);
    return o;
}

// One entry per grain species in the mixture (matches dve::geo::SandSpeciesSetGPU)
struct SandSpeciesSetGPU {
    float4 rgbWeight[6];           // w = share of the mixture
    float4 roughMetalFormGlint[6]; // z = BiogenicForm
    float4 filmSssRoundDense[6];   // x = nacre film (nm), y = SSS (m), z = roundness, w = density (g/cm3)
    float4 spreadSpeckIor[6];      // x = colour spread, y = speckle, z = refractive index
    float4 info;                   // x = component count, y = wear, z = collection id
};

struct BiogenicDetailGPU { float relief; float poreAo; float3 normalOffset; };

// Creature shapes on the grain surface. localPos is about [-1, 1] with y along cellAxis.
BiogenicDetailGPU EvalBiogenicGrainDetailGPU(int form, float3 localPos, float3 cellAxis) {
    BiogenicDetailGPU d;
    float r = max(1.0e-4F, length(localPos));
    float theta = atan2(localPos.z, localPos.x);
    if (form == 14) { // disc foraminifera
        float rings = 0.5F + 0.5F * cos(30.0F * r) * (0.6F + 0.4F * cos(40.0F * theta));
        d.relief = 0.45F + 0.40F * rings; d.poreAo = 0.70F + 0.30F * rings;
        d.normalOffset = cellAxis * ((rings - 0.5F) * 0.25F);
    } else if (form == 1 || form == 13) { // star and armed foraminifera
        float star = 0.5F + 0.5F * cos(6.0F * theta);
        float ray = smoothstep(0.15F, 0.95F, star * (1.0F - 0.65F * r));
        float pores = 0.5F + 0.5F * sin(18.0F * localPos.x) * sin(18.0F * localPos.z);
        d.relief = saturate(0.35F + 0.50F * ray + 0.15F * pores); d.poreAo = 0.65F + 0.35F * ray;
        d.normalOffset = cellAxis * ((ray - 0.5F) * 0.45F);
    } else if (form == 7) {
        float fl = 0.5F + 0.5F * cos(14.0F * theta);
        d.relief = 0.30F + 0.65F * fl; d.poreAo = 0.58F + 0.42F * fl;
        d.normalOffset = normalize(float3(cos(theta), 0.15F, sin(theta))) * ((fl - 0.5F) * 0.42F);
    } else if (form == 8) {
        float arm = smoothstep(0.45F, 0.95F, max(0.0F, cos(3.0F * theta)));
        d.relief = 0.25F + 0.72F * arm; d.poreAo = 0.85F + 0.15F * arm;
        d.normalOffset = cellAxis * (arm * 0.35F);
    } else if (form == 4 || form == 10) {
        Voronoi3DGpu pits = GeoVoronoi3D(localPos * ((form == 10) ? 14.0F : 9.0F), 0.85F, 0xC02A1u);
        float wall = smoothstep(0.18F, 0.34F, pits.f1);
        d.relief = 0.20F + 0.75F * wall; d.poreAo = 0.42F + 0.58F * wall;
        d.normalOffset = pits.cellAxis * ((1.0F - wall) * 0.38F);
    } else if (form == 3) {
        float chamber = 0.5F + 0.5F * sin(4.0F * theta - 7.0F * log(r + 0.18F));
        d.relief = 0.30F + 0.62F * chamber; d.poreAo = 0.62F + 0.38F * chamber;
        d.normalOffset = cellAxis * ((chamber - 0.5F) * 0.36F);
    } else if (form == 6 || form == 9) {
        float ribs = 0.5F + 0.5F * sin(localPos.x * ((form == 9) ? 16.0F : 11.0F));
        d.relief = 0.35F + 0.55F * ribs; d.poreAo = 0.70F + 0.30F * ribs;
        d.normalOffset = cellAxis * ((ribs - 0.5F) * 0.32F);
    } else if (form == 11) {
        float rings = 0.5F + 0.5F * cos(22.0F * r) * cos(12.0F * theta);
        d.relief = 0.35F + 0.55F * rings; d.poreAo = 0.68F + 0.32F * rings;
        d.normalOffset = cellAxis * ((rings - 0.5F) * 0.25F);
    } else if (form == 12) {
        d.relief = saturate(1.0F - 0.55F * r * r); d.poreAo = 0.90F + 0.10F * d.relief;
        d.normalOffset = normalize(localPos) * 0.20F;
    } else {
        d.relief = saturate(0.65F - 0.35F * r); d.poreAo = 0.80F + 0.20F * d.relief;
        d.normalOffset = cellAxis * 0.18F;
    }
    return d;
}

// normalOffset is measured from straight up. footprintM is the pixel size on the surface:
// grains smaller than it fade to the average of the mixture.
MineralPatternOutput EvalSandSurface3D(
    SandCollectionGPU col,
    SandSpeciesSetGPU species,
    float3 worldPosM,
    float3 windDirXZ,
    float swashWetness,
    float footprintM,
    uint seed) {
    MineralPatternOutput o = (MineralPatternOutput)0;
    SandRippleGPU rip = EvalSandRipplesGPU(worldPosM, windDirXZ, col.grainSortRipple.z, col.grainSortRipple.w, seed);
    int count = int(species.info.x + 0.5F);

    float cellFreq = 1000.0F / max(0.10F, col.grainSortRipple.x * 1.45F);
    float jitter = clamp(0.50F + 0.80F * col.grainSortRipple.y, 0.55F, 0.98F);
    Voronoi3DGpu g = GeoVoronoi3D(worldPosM * cellFreq, jitter, seed ^ (uint(species.info.z + 0.5F) * 0x9E3779B9u));

    // Heavy grains gather in bands and on ripple crests
    float band = 0.5F + 0.5F * GeoFbm3D(float3(worldPosM.x * 1.4F, 0.0F, worldPosM.z * 0.35F), 2, seed ^ 0x51A7u);
    float heavy = col.bioPlacerNacreIor.y * (0.60F * band + 0.40F * rip.crestMask);
    float totalW = 0.0F;
    float effW[6];
    int i;
    for (i = 0; i < 6; ++i) {
        float dens = (species.filmSssRoundDense[i].w > 3.1F) ? (1.0F + 2.2F * heavy) : 1.0F;
        effW[i] = (i < count) ? species.rgbWeight[i].w * dens : 0.0F;
        totalW += effW[i];
    }
    totalW = max(1.0e-5F, totalW);
    float target = GeoU32ToUnit(g.cellId) * totalW;
    float accum = 0.0F;
    int k = -1;
    for (i = 0; i < count; ++i) {
        accum += effW[i];
        if (k < 0 && target <= accum) k = i;
    }
    k = max(k, 0);

    float4 rgbw = species.rgbWeight[k], rmfg = species.roughMetalFormGlint[k];
    float4 fsrd = species.filmSssRoundDense[k], ssi = species.spreadSpeckIor[k];
    int form = int(rmfg.z + 0.5F);

    float3 local = GeoToLocal(GeoCrystalFrame(g.cellAxis), worldPosM * cellFreq - g.cellCenter) * 1.8F;
    BiogenicDetailGPU bio = EvalBiogenicGrainDetailGPU(form, local, g.cellAxis);
    float fresh = 1.0F - saturate(species.info.y);
    if (form != 0) {
        float keep = 0.45F + 0.55F * fresh;
        bio.relief = 0.5F + (bio.relief - 0.5F) * keep;
        bio.poreAo = 1.0F + (bio.poreAo - 1.0F) * keep;
        bio.normalOffset *= keep;
    } else {
        bio.normalOffset = g.cellAxis * (0.08F + 0.45F * (1.0F - fsrd.z) * (0.4F + 0.6F * fresh));
    }

    // Each grain has its own shade and may hold small specks
    float uShade = GeoU32ToUnit(GeoPcgU32(g.cellId ^ 0xA5A5u));
    float uTint = GeoU32ToUnit(GeoPcgU32(g.cellId ^ 0x71F7u));
    float3 toward = (uTint < 0.65F) ? float3(0.74F, 0.52F, 0.34F) : float3(0.60F, 0.60F, 0.62F);
    float3 tint = lerp(float3(1.0F, 1.0F, 1.0F), toward, ssi.x * uShade * uShade);
    float3 color = rgbw.xyz * tint * (0.88F + 0.24F * GeoU32ToUnit(GeoPcgU32(g.cellId ^ 0x3B1Du)));
    if (ssi.y > 0.0F) {
        Voronoi3DGpu speck = GeoVoronoi3D(worldPosM * (cellFreq * 6.0F), 0.9F, seed ^ 0x5BECu);
        if (GeoU32ToUnit(speck.cellId) < ssi.y && speck.f1 < 0.45F)
            color = (color.y < 0.25F) ? float3(0.42F, 0.36F, 0.24F) : float3(0.05F, 0.045F, 0.04F);
    }

    float fade = smoothstep(0.4F, 2.0F, footprintM * cellFreq);
    float3 meanColor = float3(0.0F, 0.0F, 0.0F);
    float meanRough = 0.0F, meanMetal = 0.0F;
    for (i = 0; i < count; ++i) {
        float share = effW[i] / totalW;
        meanColor += species.rgbWeight[i].xyz * share;
        meanRough += species.roughMetalFormGlint[i].x * share;
        meanMetal += species.roughMetalFormGlint[i].y * share;
    }
    o.baseColor = lerp(saturate(color), meanColor, fade);
    o.roughness = lerp(rmfg.x, meanRough, fade);
    o.metallic = lerp(rmfg.y, meanMetal, fade);
    o.sssDistanceM = fsrd.y;
    o.normalOffset = lerp(normalize(rip.normal + bio.normalOffset), rip.normal, fade) - float3(0.0F, 1.0F, 0.0F);
    o.crystalAxis = g.cellAxis;
    o.height = saturate(0.5F * bio.relief + 0.5F * saturate(0.5F + rip.heightM * 25.0F));
    o.optics.microAo = lerp(bio.poreAo * (0.70F + 0.30F * smoothstep(0.02F, 0.14F, g.f2 - g.f1)), 1.0F, fade);
    o.optics.glintDensity = rmfg.w;
    o.optics.glintRoughness = 0.08F;
    o.optics.thinFilmNm = fsrd.x;
    o.optics.thinFilmIor = ssi.z;
    o.optics.thinFilmWeight = (fsrd.x > 1.0F) ? 0.65F : 0.0F;

    // Capillary swash-zone wetness darkening & glossy film
    float w = saturate(swashWetness);
    if (w > 0.0F) {
        o.baseColor *= (1.0F - 0.56F * w);
        o.roughness = max(0.08F, o.roughness * (1.0F - 0.78F * w));
        o.optics.glintDensity *= (1.0F - 0.85F * smoothstep(0.55F, 1.0F, w));
    }
    return o;
}

#endif // DVE_SAND_GRAINS_3D_HLSLI
