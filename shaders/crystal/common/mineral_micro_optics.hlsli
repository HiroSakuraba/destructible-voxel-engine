#ifndef DVE_MINERAL_MICRO_OPTICS_HLSLI
#define DVE_MINERAL_MICRO_OPTICS_HLSLI

// ============================================================================
// DVE-ProceduralGeology — HLSL Mineral Micro-Optics Extension (MIT)
// Drop-in companion to shaders/common/pbr_lighting.hlsli:
//   - DistributionGGXAniso       : bedding/foliation sheen (shale, slate, phyllite)
//   - EvalAiryThinFilmFresnel    : Belcour & Barla (2017) iridescence (labradorite, mica)
//   - EvalBinomialGlintNDF       : Deliot & Belcour (2023) discrete mica/quartz glints
//   - EvaluateMineralDirectBRDF  : unified direct lighting evaluation
// ============================================================================

static const float kGeoPi = 3.14159265358979323846F;

struct MineralOpticsParams {
    float anisotropy;        // [-1, 1] bedding/foliation GGX stretch
    float glintDensity;      // flakes per m^2 (0 = off; ~4.5e5 for mica schist)
    float glintRoughness;    // micro-flake specular cone (e.g. 0.08..0.14)
    float thinFilmNm;        // 0 = off; 280..650 nm Airy film thickness
    float thinFilmIor;       // 1.45..1.64
    float thinFilmWeight;    // [0, 1] schiller weight
    float microAo;           // [0, 1] lamina step / cleavage crevice AO
    float pad0;
};

uint GeoPcgU32(uint v) {
    uint state = v * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

uint GeoHash3i(int3 p, uint seed) {
    uint hx = GeoPcgU32(asuint(p.x) ^ seed);
    uint hy = GeoPcgU32(asuint(p.y) ^ (hx + 0x9E3779B9u));
    return GeoPcgU32(asuint(p.z) ^ (hy + 0x85EBCA6Bu));
}

float GeoU32ToUnit(uint h) {
    return float(h >> 8u) * (1.0F / 16777216.0F);
}

float DistributionGGXAniso(float NdotH, float TdotH, float BdotH, float alphaT, float alphaB) {
    float at = max(alphaT, 1.0e-3F);
    float ab = max(alphaB, 1.0e-3F);
    float a2 = at * ab;
    float d = (TdotH * TdotH) / (at * at) + (BdotH * BdotH) / (ab * ab) + NdotH * NdotH;
    return 1.0F / max(kGeoPi * a2 * d * d, 1.0e-9F);
}

float DistributionGGXIso(float NdotH, float roughness) {
    float a = max(roughness * roughness, 1.0e-4F);
    float a2 = a * a;
    float d = NdotH * NdotH * (a2 - 1.0F) + 1.0F;
    return a2 / max(kGeoPi * d * d, 1.0e-9F);
}

// Belcour & Barla (2017) CIE XYZ Gaussian spectral antialiasing for thin-film Airy interference
float3 EvalAirySensitivity(float opdNm, float3 phaseShiftRad) {
    float opdUm = opdNm * 1.0e-3F;
    float3 mu = float3(1.67F, 1.85F, 2.24F);
    float3 var = float3(0.055F, 0.048F, 0.042F);
    float3 atten = exp(-2.0F * kGeoPi * kGeoPi * var * opdUm * opdUm);
    float3 xyz = atten * cos(2.0F * kGeoPi * mu * opdUm + phaseShiftRad);
    return float3(
         3.2404542F * xyz.x - 1.5371385F * xyz.y - 0.4985314F * xyz.z,
        -0.9692660F * xyz.x + 1.8760108F * xyz.y + 0.0415560F * xyz.z,
         0.0556434F * xyz.x - 0.2040259F * xyz.y + 1.0572252F * xyz.z);
}

float3 EvalAiryThinFilmFresnel(float cosTheta1, float filmThicknessNm, float filmIor, float3 baseF0, float outsideIor) {
    float c1 = saturate(cosTheta1);
    float etaRel = outsideIor / max(filmIor, 1.01F);
    float sin2T2 = etaRel * etaRel * (1.0F - c1 * c1);
    float c2 = sqrt(max(0.0F, 1.0F - sin2T2));

    float f0_12s = (outsideIor - filmIor) / (outsideIor + filmIor);
    float f0_12 = f0_12s * f0_12s;
    float m1 = 1.0F - c1;
    float R12 = f0_12 + (1.0F - f0_12) * (m1 * m1 * m1 * m1 * m1);
    float T121 = 1.0F - R12;

    float m2 = 1.0F - c2;
    float m2_5 = m2 * m2 * m2 * m2 * m2;
    float3 R23 = baseF0 + (1.0F - baseF0) * m2_5;

    float opdNm = 2.0F * filmIor * max(0.0F, filmThicknessNm) * c2;
    float phi12 = (filmIor > outsideIor) ? kGeoPi : 0.0F;
    float3 phi23 = float3(
        (baseF0.x > f0_12) ? kGeoPi : 0.0F,
        (baseF0.y > f0_12) ? kGeoPi : 0.0F,
        (baseF0.z > f0_12) ? kGeoPi : 0.0F);
    float3 phi = phi12.xxx + phi23;

    float3 I = R12.xxx + (T121 * T121 * R23) / max(1.0e-5F, 1.0F - R12 * R23);
    float3 sqrtR = sqrt(max(0.0F, R12 * R23));
    float3 rAmp = sqrtR * (T121 * T121);
    float3 s1 = EvalAirySensitivity(opdNm, phi);
    float3 s2 = EvalAirySensitivity(2.0F * opdNm, 2.0F * phi);
    I += 2.0F * (rAmp * s1 + (rAmp * sqrtR) * s2);
    return saturate(I);
}

// Deliot & Belcour (2023) real-time binomial glint NDF (converges seamlessly to smooth GGX at distance)
float EvalBinomialGlintNDF(float3 HLocal, float footprintAreaM2, float flakeDensityPerM2, float macroRoughness, uint cellSeed) {
    float ndh = saturate(HLocal.y);
    if (ndh <= 1.0e-5F) return 0.0F;
    float dSmooth = DistributionGGXIso(ndh, macroRoughness);
    float expectedN = max(1.0F, footprintAreaM2 * max(flakeDensityPerM2, 1.0F));
    if (expectedN >= 2.0e5F) return dSmooth;

    float invH = 1.0F / max(HLocal.y, 0.08F);
    float2 slope = HLocal.xz * invH;
    float binSize = clamp(macroRoughness * 0.18F, 0.015F, 0.12F);
    int2 b = int2(floor(slope / binSize));

    float pHit = saturate(dSmooth * binSize * binSize);
    float mean = expectedN * pHit;
    if (mean <= 1.0e-7F) return 0.0F;

    uint h1 = GeoHash3i(int3(b.x, b.y, int(cellSeed)), 0x61C88647u);
    uint h2 = GeoPcgU32(h1 ^ 0x9E3779B9u);
    float u1 = clamp(GeoU32ToUnit(h1), 1.0e-6F, 1.0F - 1.0e-6F);

    float sampled = 0.0F;
    if (mean < 12.0F) {
        // Exact discrete Poisson inverse-CDF preserves unbiased E[D_glint] == dSmooth
        float p = exp(-mean);
        float cdf = p;
        int k = 0;
        [loop]
        while (u1 > cdf && k < 48) {
            ++k;
            p *= mean / float(k);
            cdf += p;
        }
        sampled = float(k);
    } else {
        float stdDev = sqrt(max(0.0F, mean * (1.0F - pHit)));
        float u2 = GeoU32ToUnit(h2);
        float zNorm = sqrt(-2.0F * log(u1)) * cos(2.0F * kGeoPi * u2);
        sampled = max(0.0F, mean + stdDev * zNorm);
    }

    return dSmooth * (sampled / mean);
}

float3 EvaluateMineralDirectBRDF(
    float3 baseColor,
    float roughness,
    float metallic,
    float3 N,
    float3 T,
    float3 B,
    float3 L,
    float3 V,
    float3 lightRadiance,
    float3 crystalAxis,
    float pixelFootprintM2,
    uint cellSeed,
    MineralOpticsParams opt) {
    float NdotL = saturate(dot(N, L));
    float NdotV = max(dot(N, V), 1.0e-4F);
    if (NdotL <= 0.0F) return 0.0F.xxx;

    float3 H = normalize(L + V);
    float NdotH = saturate(dot(N, H));
    float VdotH = saturate(dot(V, H));
    float TdotH = dot(T, H);
    float BdotH = dot(B, H);

    float r2 = max(roughness * roughness, 1.0e-3F);
    float aspect = sqrt(max(0.1F, 1.0F - 0.9F * abs(opt.anisotropy)));
    float alphaT = (opt.anisotropy >= 0.0F) ? (r2 / aspect) : (r2 * aspect);
    float alphaB = (opt.anisotropy >= 0.0F) ? (r2 * aspect) : (r2 / aspect);

    float D = DistributionGGXAniso(NdotH, TdotH, BdotH, alphaT, alphaB);
    if (opt.glintDensity > 0.0F) {
        float Dglint = EvalBinomialGlintNDF(float3(TdotH, NdotH, BdotH), pixelFootprintM2, opt.glintDensity, opt.glintRoughness, cellSeed);
        D = 0.45F * D + 0.55F * Dglint;
    }

    float a2 = r2 * r2;
    float lambdaV = NdotL * sqrt(NdotV * NdotV * (1.0F - a2) + a2);
    float lambdaL = NdotV * sqrt(NdotL * NdotL * (1.0F - a2) + a2);
    float Vis = 0.5F / max(lambdaV + lambdaL, 1.0e-9F);

    float3 f0 = lerp(0.045F.xxx, baseColor, metallic);
    float om = 1.0F - VdotH;
    float3 F = f0 + (1.0F - f0) * (om * om * om * om * om);

    if (opt.thinFilmNm > 1.0F && opt.thinFilmWeight > 0.0F) {
        float axisGate = pow(saturate(abs(dot(normalize(crystalAxis), H))), 6.0F);
        float3 Fairy = EvalAiryThinFilmFresnel(VdotH, opt.thinFilmNm, opt.thinFilmIor, f0, 1.0F);
        F = lerp(F, Fairy, opt.thinFilmWeight * (0.25F + 0.75F * axisGate));
    }

    float3 spec = F * (D * Vis);
    float3 kD = (1.0F - F) * (1.0F - metallic);
    float3 diff = (kD * baseColor) * (opt.microAo / kGeoPi);
    return (diff + spec) * lightRadiance * NdotL;
}

#endif // DVE_MINERAL_MICRO_OPTICS_HLSLI
