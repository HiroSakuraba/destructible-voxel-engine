#ifndef DVE_OPENPBR_SURFACE_HLSLI
#define DVE_OPENPBR_SURFACE_HLSLI

#include "compiler.hlsli"

// Academy Software Foundation OpenPBR Surface v1.0 physically-based layered BSDF
// (Apache-2.0 specification). Supports:
//   - Fujii-Oren-Nayar (EON) energy-conserving diffuse
//   - F82-tint conductor Fresnel metallic lobe
//   - Anisotropic GGX dielectric specular with IOR modulation
//   - Airy thin-film iridescence interference
//   - Clearcoat slab with color absorption and internal-reflection darkening
//   - Charlie/microfiber grazing fuzz (sheen) with substrate attenuation

static const float DVE_OPENPBR_PI = 3.14159265359F;
static const float DVE_OPENPBR_INV_PI = 0.31830988618F;

struct OpenPbrSurfaceParams {
    float baseWeight;
    float3 baseColor;
    float baseMetalness;
    float baseDiffuseRoughness;

    float specularWeight;
    float3 specularColor;
    float specularRoughness;
    float specularRoughnessAnisotropy;
    float specularIor;
    float specularIorLevel;

    float thinFilmWeight;
    float thinFilmThicknessNm;
    float thinFilmIor;

    float coatWeight;
    float3 coatColor;
    float coatRoughness;
    float coatRoughnessAnisotropy;
    float coatIor;
    float coatDarkening;

    float fuzzWeight;
    float3 fuzzColor;
    float fuzzRoughness;

    float transmissionWeight;
    float3 transmissionColor;

    float emissionLuminance;
    float3 emissionColor;
};

OpenPbrSurfaceParams DefaultOpenPbrSurfaceParams() {
    OpenPbrSurfaceParams p;
    p.baseWeight = 1.0F;
    p.baseColor = float3(0.8F, 0.8F, 0.8F);
    p.baseMetalness = 0.0F;
    p.baseDiffuseRoughness = 0.0F;

    p.specularWeight = 1.0F;
    p.specularColor = float3(1.0F, 1.0F, 1.0F);
    p.specularRoughness = 0.3F;
    p.specularRoughnessAnisotropy = 0.0F;
    p.specularIor = 1.5F;
    p.specularIorLevel = 0.5F;

    p.thinFilmWeight = 0.0F;
    p.thinFilmThicknessNm = 400.0F;
    p.thinFilmIor = 1.5F;

    p.coatWeight = 0.0F;
    p.coatColor = float3(1.0F, 1.0F, 1.0F);
    p.coatRoughness = 0.0F;
    p.coatRoughnessAnisotropy = 0.0F;
    p.coatIor = 1.6F;
    p.coatDarkening = 1.0F;

    p.fuzzWeight = 0.0F;
    p.fuzzColor = float3(1.0F, 1.0F, 1.0F);
    p.fuzzRoughness = 0.5F;

    p.transmissionWeight = 0.0F;
    p.transmissionColor = float3(1.0F, 1.0F, 1.0F);

    p.emissionLuminance = 0.0F;
    p.emissionColor = float3(1.0F, 1.0F, 1.0F);
    return p;
}

float OpenPbrSqr(float x) { return x * x; }

float OpenPbrPow5(float x) {
    float x2 = x * x;
    return x2 * x2 * x;
}

float OpenPbrDielectricF0(float ior, float iorLevel) {
    float safeIor = max(ior, 1.0001F);
    float r = (safeIor - 1.0F) / (safeIor + 1.0F);
    float f0 = r * r;
    // OpenPBR specular_ior_level modulates F0 linearly around default 0.5 -> 1.0x.
    return saturate(f0 * clamp(2.0F * iorLevel, 0.0F, 2.0F));
}

float OpenPbrFresnelSchlickScalar(float f0, float cosTheta) {
    return f0 + (1.0F - f0) * OpenPbrPow5(saturate(1.0F - cosTheta));
}

// OpenPBR F82-tint conductor Fresnel (Hoffman 2019 / OpenPBR v1.0).
float3 OpenPbrFresnelF82Tint(float3 f0, float3 f82Tint, float cosTheta) {
    const float muBar = 1.0F / 7.0F; // cos(~81.8 deg)
    float mu = saturate(cosTheta);
    float3 schlick = f0 + (1.0F - f0) * OpenPbrPow5(1.0F - mu);
    float3 schlickBar = f0 + (1.0F - f0) * OpenPbrPow5(1.0F - muBar);
    float3 b = (1.0F - f82Tint) * schlickBar / (muBar * OpenPbrPow5(1.0F - muBar) * (1.0F - muBar));
    float3 f = schlick - b * mu * OpenPbrPow5(1.0F - mu) * (1.0F - mu);
    return saturate(f);
}

// Airy thin-film RGB interference reflectance approximation.
float3 OpenPbrThinFilmFresnel(float3 baseF, float cosThetaI, float thicknessNm, float filmIor) {
    float nFilm = max(filmIor, 1.01F);
    float sin2T = max(0.0F, (1.0F - cosThetaI * cosThetaI) / (nFilm * nFilm));
    float cosThetaT = sqrt(max(1.0F - sin2T, 1e-4F));
    float opd = 2.0F * nFilm * max(thicknessNm, 0.0F) * cosThetaT;

    // Reference RGB wavelengths in nm (R=650, G=510, B=475).
    const float3 lambdas = float3(650.0F, 510.0F, 475.0F);
    float3 phase = (2.0F * DVE_OPENPBR_PI * opd) / lambdas;

    float r01 = (1.0F - nFilm) / (1.0F + nFilm);
    float R01 = OpenPbrFresnelSchlickScalar(r01 * r01, cosThetaI);
    float3 r12 = sqrt(saturate(baseF));
    float r01Amp = sqrt(saturate(R01));

    // Constructive/destructive Airy interference across RGB channels.
    float3 num = r01Amp * r01Amp + r12 * r12 + 2.0F * r01Amp * r12 * cos(phase);
    float3 den = 1.0F + r01Amp * r01Amp * r12 * r12 + 2.0F * r01Amp * r12 * cos(phase);
    return saturate(num / max(den, float3(1e-4F, 1e-4F, 1e-4F)));
}

void OpenPbrRoughnessToAlpha(float roughness, float anisotropy, out float ax, out float ay) {
    // HLSL clamp() NaN behaviour is undefined; guard NaN dials explicitly.
    float r = (roughness == roughness) ? clamp(roughness, 0.0F, 1.0F) : 0.3F;
    float r2 = max(r * r, 1e-4F);
    float aniso = (anisotropy == anisotropy) ? clamp(anisotropy, 0.0F, 0.99F) : 0.0F;
    float aspect = sqrt(max(1.0F - 0.9F * aniso, 1e-4F));
    ax = clamp(r2 / aspect, 1e-4F, 1.0F);
    ay = clamp(r2 * aspect, 1e-4F, 1.0F);
}

float OpenPbrD_GGX_Aniso(float3 H, float3 N, float3 T, float3 B, float ax, float ay) {
    float NoH = max(dot(N, H), 0.0F);
    float ToH = dot(T, H);
    float BoH = dot(B, H);
    float d = OpenPbrSqr(ToH / ax) + OpenPbrSqr(BoH / ay) + NoH * NoH;
    return 1.0F / max(DVE_OPENPBR_PI * ax * ay * d * d, 1e-7F);
}

float OpenPbrV_SmithGGX_Aniso(float3 V, float3 L, float3 N, float3 T, float3 B, float ax, float ay) {
    float NoV = max(dot(N, V), 1e-5F);
    float NoL = max(dot(N, L), 1e-5F);
    float ToV = dot(T, V), BoV = dot(B, V);
    float ToL = dot(T, L), BoL = dot(B, L);
    float lambdaV = NoL * sqrt(OpenPbrSqr(ax * ToV) + OpenPbrSqr(ay * BoV) + NoV * NoV);
    float lambdaL = NoV * sqrt(OpenPbrSqr(ax * ToL) + OpenPbrSqr(ay * BoL) + NoL * NoL);
    return 0.5F / max(lambdaV + lambdaL, 1e-6F);
}

// Energy-preserving Oren-Nayar / Fujii qualitative diffuse BRDF (OpenPBR EON).
float3 OpenPbrEvaluateDiffuseEON(float3 albedo, float roughness, float3 N, float3 V, float3 L) {
    float NoV = max(dot(N, V), 1e-5F);
    float NoL = max(dot(N, L), 1e-5F);
    float LoV = dot(L, V);
    float r = saturate(roughness);
    float s = LoV - NoL * NoV;
    float tInv = (s > 0.0F) ? (1.0F / max(NoL, NoV)) : 1.0F;
    float A = 1.0F / (DVE_OPENPBR_PI + (0.5F * DVE_OPENPBR_PI - 2.0F / 3.0F) * r);
    float B = r * A;
    float fSingle = A + B * s * tInv;
    // Multi-scatter compensation term so white rough diffuse never loses energy.
    float eAvg = (1.0F - 0.14F * r);
    float3 fMulti = (albedo * albedo * (1.0F - eAvg)) / max(float3(1e-4F, 1e-4F, 1e-4F), 1.0F - albedo * (1.0F - eAvg)) * DVE_OPENPBR_INV_PI;
    return albedo * fSingle + fMulti;
}

// Charlie microfiber grazing sheen/fuzz lobe (Estevez & Kulla).
float OpenPbrD_Charlie(float roughness, float NoH) {
    float r = (roughness == roughness) ? clamp(roughness, 0.04F, 1.0F) : 0.5F;
    float invR = 1.0F / r;
    float sin2H = max(1.0F - NoH * NoH, 0.0F);
    return (2.0F + invR) * pow(sin2H, 0.5F * invR) / (2.0F * DVE_OPENPBR_PI);
}

float OpenPbrV_Charlie(float NoV, float NoL) {
    return 1.0F / max(4.0F * (NoL + NoV - NoL * NoV), 1e-4F);
}

// Evaluates OpenPBR Surface BRDF * NoL (radiance throughput for a single light direction L).
float3 EvaluateOpenPbrSurface(
    OpenPbrSurfaceParams p,
    float3 N,
    float3 T,
    float3 B,
    float3 V,
    float3 L
) {
    float NoV = dot(N, V);
    float NoL = dot(N, L);
    if (NoV <= 1e-5F || NoL <= 1e-5F) {
        return float3(0.0F, 0.0F, 0.0F);
    }

    float3 H = V + L;
    float hLen = length(H);
    if (hLen <= 1e-6F) {
        return float3(0.0F, 0.0F, 0.0F);
    }
    H /= hLen;
    float VoH = max(dot(V, H), 1e-5F);
    float NoH = max(dot(N, H), 0.0F);

    float metalness = saturate(p.baseMetalness);
    float baseW = saturate(p.baseWeight);
    float specW = saturate(p.specularWeight);
    float coatW = saturate(p.coatWeight);
    float fuzzW = saturate(p.fuzzWeight);
    float transW = saturate(p.transmissionWeight);

    float3 baseAlb = saturate(p.baseColor) * baseW;
    float3 specTint = saturate(p.specularColor);

    float ax = 0.09F, ay = 0.09F;
    OpenPbrRoughnessToAlpha(p.specularRoughness, p.specularRoughnessAnisotropy, ax, ay);
    float D_base = OpenPbrD_GGX_Aniso(H, N, T, B, ax, ay);
    float V_base = OpenPbrV_SmithGGX_Aniso(V, L, N, T, B, ax, ay);

    // 1. Metallic conductor slab (F82-tint + optional thin-film interference)
    float3 F_metal = OpenPbrFresnelF82Tint(baseAlb, specTint, VoH);
    if (p.thinFilmWeight > 1e-4F) {
        float3 F_tf = OpenPbrThinFilmFresnel(F_metal, VoH, p.thinFilmThicknessNm, p.thinFilmIor);
        F_metal = lerp(F_metal, F_tf, saturate(p.thinFilmWeight));
    }
    float3 metalBrdf = F_metal * (D_base * V_base);

    // 2. Dielectric slab (glossy specular over diffuse/opaque substrate)
    float f0Dielectric = OpenPbrDielectricF0(p.specularIor, p.specularIorLevel);
    float3 F_diel = float3(1.0F, 1.0F, 1.0F) * OpenPbrFresnelSchlickScalar(f0Dielectric, VoH);
    if (p.thinFilmWeight > 1e-4F) {
        float3 F_tf = OpenPbrThinFilmFresnel(F_diel, VoH, p.thinFilmThicknessNm, p.thinFilmIor);
        F_diel = lerp(F_diel, F_tf, saturate(p.thinFilmWeight));
    }
    F_diel = saturate(F_diel * specW * specTint);

    float3 specBrdf = F_diel * (D_base * V_base);
    float3 diffBrdf = OpenPbrEvaluateDiffuseEON(baseAlb, p.baseDiffuseRoughness, N, V, L);
    float3 kd = saturate(float3(1.0F, 1.0F, 1.0F) - F_diel) * (1.0F - transW);
    float3 dielectricBrdf = specBrdf + kd * diffBrdf;

    // Combine dielectric and metallic substrates
    float3 substrateBrdf = lerp(dielectricBrdf, metalBrdf, metalness);

    // 3. Clearcoat slab (dielectric coat + color absorption + internal-reflection darkening)
    float3 coatedBrdf = substrateBrdf;
    if (coatW > 1e-4F) {
        float cax = 0.01F, cay = 0.01F;
        OpenPbrRoughnessToAlpha(p.coatRoughness, p.coatRoughnessAnisotropy, cax, cay);
        float f0Coat = OpenPbrDielectricF0(p.coatIor, 0.5F);
        float Fc = OpenPbrFresnelSchlickScalar(f0Coat, VoH) * coatW;
        float D_coat = OpenPbrD_GGX_Aniso(H, N, T, B, cax, cay);
        float V_coat = OpenPbrV_SmithGGX_Aniso(V, L, N, T, B, cax, cay);
        float3 coatSpec = float3(Fc, Fc, Fc) * (D_coat * V_coat);

        // Internal-reflection darkening factor for dielectric under clearcoat (OpenPBR spec)
        float K = (1.0F - f0Coat) / max(1.0F - f0Coat * 0.45F, 1e-3F);
        float3 darken = lerp(float3(1.0F, 1.0F, 1.0F),
                             (1.0F - coatW * f0Coat) / max(float3(1e-3F, 1e-3F, 1e-3F), 1.0F - coatW * f0Coat * baseAlb) * K,
                             saturate(p.coatDarkening));
        float3 coatTint = lerp(float3(1.0F, 1.0F, 1.0F), saturate(p.coatColor), coatW);
        coatedBrdf = coatSpec + substrateBrdf * (1.0F - Fc) * coatTint * saturate(darken);
    }

    // 4. Microfiber fuzz / sheen layer (energy-conserving grazing attenuation)
    float3 totalBrdf = coatedBrdf;
    if (fuzzW > 1e-4F) {
        float D_fuzz = OpenPbrD_Charlie(p.fuzzRoughness, NoH);
        float V_fuzz = OpenPbrV_Charlie(NoV, NoL);
        float3 fuzzBrdf = saturate(p.fuzzColor) * (fuzzW * D_fuzz * V_fuzz);
        // Approximate directional albedo of fuzz for substrate energy conservation
        float fuzzAlbedo = saturate(fuzzW * (0.28F + 0.55F * OpenPbrPow5(1.0F - max(NoV, NoL))));
        totalBrdf = fuzzBrdf + coatedBrdf * (1.0F - fuzzAlbedo);
    }

    return max(totalBrdf * NoL, float3(0.0F, 0.0F, 0.0F));
}

#endif // DVE_OPENPBR_SURFACE_HLSLI
