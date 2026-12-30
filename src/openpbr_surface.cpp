#include "dve/openpbr_surface.hpp"

#include <algorithm>
#include <cmath>

namespace dve {
namespace {

constexpr float kPi = 3.14159265358979323846F;
constexpr float kInvPi = 0.31830988618379067154F;

[[nodiscard]] float sqr(float x) noexcept { return x * x; }
[[nodiscard]] float pow5(float x) noexcept {
    const float x2 = x * x;
    return x2 * x2 * x;
}
[[nodiscard]] float saturate(float x) noexcept {
    if (!std::isfinite(x)) return 0.0F;
    return std::clamp(x, 0.0F, 1.0F);
}
[[nodiscard]] Float3 saturate3(const Float3& v) noexcept {
    return {saturate(v.x), saturate(v.y), saturate(v.z)};
}
[[nodiscard]] float finite_or(float x, float fallback) noexcept {
    return std::isfinite(x) ? x : fallback;
}
[[nodiscard]] float clamp_finite(float x, float lo, float hi, float fallback) noexcept {
    return std::clamp(finite_or(x, fallback), lo, hi);
}
[[nodiscard]] Float3 add3(const Float3& a, const Float3& b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
[[nodiscard]] Float3 sub3(const Float3& a, const Float3& b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
[[nodiscard]] Float3 mul3(const Float3& a, const Float3& b) noexcept {
    return {a.x * b.x, a.y * b.y, a.z * b.z};
}
[[nodiscard]] Float3 scale3(const Float3& a, float s) noexcept {
    return {a.x * s, a.y * s, a.z * s};
}
[[nodiscard]] Float3 lerp3(const Float3& a, const Float3& b, float t) noexcept {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}
[[nodiscard]] float dot3(const Float3& a, const Float3& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
[[nodiscard]] float len3(const Float3& v) noexcept {
    return std::sqrt(std::max(dot3(v, v), 0.0F));
}
[[nodiscard]] Float3 normalize3(const Float3& v) noexcept {
    const float l = len3(v);
    return (l > 1e-7F) ? scale3(v, 1.0F / l) : Float3{0.0F, 1.0F, 0.0F};
}

[[nodiscard]] float dielectric_f0(float ior, float iorLevel) noexcept {
    const float safeIor = clamp_finite(ior, 1.0001F, 4.0F, 1.5F);
    const float r = (safeIor - 1.0F) / (safeIor + 1.0F);
    return saturate(r * r * clamp_finite(2.0F * iorLevel, 0.0F, 2.0F, 1.0F));
}

[[nodiscard]] float fresnel_schlick_scalar(float f0, float cosTheta) noexcept {
    return f0 + (1.0F - f0) * pow5(saturate(1.0F - cosTheta));
}

void roughness_to_alpha(float roughness, float anisotropy, float& ax, float& ay) noexcept {
    // NaN roughness/anisotropy dials must not poison the BRDF: std::max and
    // std::clamp both pass NaN through.
    const float r = clamp_finite(roughness, 0.0F, 1.0F, 0.3F);
    const float r2 = std::max(r * r, 1e-4F);
    const float aniso = clamp_finite(anisotropy, 0.0F, 0.99F, 0.0F);
    const float aspect = std::sqrt(std::max(1.0F - 0.9F * aniso, 1e-4F));
    ax = std::clamp(r2 / aspect, 1e-4F, 1.0F);
    ay = std::clamp(r2 * aspect, 1e-4F, 1.0F);
}

[[nodiscard]] float d_ggx_aniso(
    const Float3& H,
    const Float3& N,
    const Float3& T,
    const Float3& B,
    float ax,
    float ay) noexcept {
    const float NoH = std::max(dot3(N, H), 0.0F);
    const float ToH = dot3(T, H);
    const float BoH = dot3(B, H);
    const float d = sqr(ToH / ax) + sqr(BoH / ay) + NoH * NoH;
    return 1.0F / std::max(kPi * ax * ay * d * d, 1e-7F);
}

[[nodiscard]] float v_smith_ggx_aniso(
    const Float3& V,
    const Float3& L,
    const Float3& N,
    const Float3& T,
    const Float3& B,
    float ax,
    float ay) noexcept {
    const float NoV = std::max(dot3(N, V), 1e-5F);
    const float NoL = std::max(dot3(N, L), 1e-5F);
    const float ToV = dot3(T, V);
    const float BoV = dot3(B, V);
    const float ToL = dot3(T, L);
    const float BoL = dot3(B, L);
    const float lambdaV = NoL * std::sqrt(sqr(ax * ToV) + sqr(ay * BoV) + NoV * NoV);
    const float lambdaL = NoV * std::sqrt(sqr(ax * ToL) + sqr(ay * BoL) + NoL * NoL);
    return 0.5F / std::max(lambdaV + lambdaL, 1e-6F);
}

[[nodiscard]] Float3 evaluate_diffuse_eon(
    const Float3& albedo,
    float roughness,
    const Float3& N,
    const Float3& V,
    const Float3& L) noexcept {
    const float NoV = std::max(dot3(N, V), 1e-5F);
    const float NoL = std::max(dot3(N, L), 1e-5F);
    const float LoV = dot3(L, V);
    const float r = saturate(roughness);
    const float s = LoV - NoL * NoV;
    const float tInv = (s > 0.0F) ? (1.0F / std::max(NoL, NoV)) : 1.0F;
    const float A = 1.0F / (kPi + (0.5F * kPi - 2.0F / 3.0F) * r);
    const float B = r * A;
    const float fSingle = A + B * s * tInv;
    const float eAvg = 1.0F - 0.14F * r;
    const float oneMinusE = 1.0F - eAvg;
    const Float3 fMulti{
        (albedo.x * albedo.x * oneMinusE) / std::max(1e-4F, 1.0F - albedo.x * oneMinusE) * kInvPi,
        (albedo.y * albedo.y * oneMinusE) / std::max(1e-4F, 1.0F - albedo.y * oneMinusE) * kInvPi,
        (albedo.z * albedo.z * oneMinusE) / std::max(1e-4F, 1.0F - albedo.z * oneMinusE) * kInvPi,
    };
    return add3(scale3(albedo, fSingle), fMulti);
}

[[nodiscard]] float d_charlie(float roughness, float NoH) noexcept {
    const float r = clamp_finite(roughness, 0.04F, 1.0F, 0.5F);
    const float invR = 1.0F / r;
    const float sin2H = std::max(1.0F - NoH * NoH, 0.0F);
    return (2.0F + invR) * std::pow(sin2H, 0.5F * invR) / (2.0F * kPi);
}

[[nodiscard]] float v_charlie(float NoV, float NoL) noexcept {
    return 1.0F / std::max(4.0F * (NoL + NoV - NoL * NoV), 1e-4F);
}

void compute_lobe_weights(
    const OpenPbrSurfaceParams& p,
    float& wDiff,
    float& wSpec,
    float& wCoat) noexcept {
    const float metal = saturate(p.baseMetalness);
    const float coat = saturate(p.coatWeight) * 0.25F;
    const float diff = (1.0F - metal) * (1.0F - saturate(p.transmissionWeight)) * saturate(p.baseWeight) * 0.55F;
    const float spec = std::max(metal, saturate(p.specularWeight) * 0.45F);
    const float sum = std::max(diff + spec + coat, 1e-6F);
    wDiff = diff / sum;
    wSpec = spec / sum;
    wCoat = coat / sum;
}

[[nodiscard]] Float3 sample_ggx_half_vector(float ax, float ay, float u1, float u2) noexcept {
    const float phi = std::atan2(ay * std::sin(2.0F * kPi * u2), ax * std::cos(2.0F * kPi * u2));
    const float cosPhi = std::cos(phi);
    const float sinPhi = std::sin(phi);
    const float denom = std::max(sqr(cosPhi / ax) + sqr(sinPhi / ay), 1e-6F);
    const float tan2Theta = (u1 / std::max(1.0F - u1, 1e-6F)) / denom;
    const float cosTheta = 1.0F / std::sqrt(1.0F + tan2Theta);
    const float sinTheta = std::sqrt(std::max(1.0F - cosTheta * cosTheta, 0.0F));
    return {sinTheta * cosPhi, sinTheta * sinPhi, cosTheta};
}

}  // namespace

Float3 openpbr_fresnel_f82_tint(
    const Float3& f0,
    const Float3& f82Tint,
    float cosTheta) noexcept {
    constexpr float muBar = 1.0F / 7.0F;
    const float mu = saturate(cosTheta);
    const float pMu = pow5(1.0F - mu);
    const float pBar = pow5(1.0F - muBar);
    const float denom = muBar * pBar * (1.0F - muBar);
    const float factor = mu * pMu * (1.0F - mu);

    auto eval_ch = [&](float c0, float t82) {
        const float schlick = c0 + (1.0F - c0) * pMu;
        const float schlickBar = c0 + (1.0F - c0) * pBar;
        const float b = (1.0F - t82) * schlickBar / denom;
        return saturate(schlick - b * factor);
    };
    return {
        eval_ch(saturate(f0.x), saturate(f82Tint.x)),
        eval_ch(saturate(f0.y), saturate(f82Tint.y)),
        eval_ch(saturate(f0.z), saturate(f82Tint.z)),
    };
}

Float3 openpbr_thin_film_fresnel(
    const Float3& baseF,
    float cosThetaI,
    float thicknessNm,
    float filmIor) noexcept {
    const float nFilm = clamp_finite(filmIor, 1.01F, 4.0F, 1.5F);
    const float cosI = saturate(cosThetaI);
    const float sin2T = std::max(0.0F, (1.0F - cosI * cosI) / (nFilm * nFilm));
    const float cosThetaT = std::sqrt(std::max(1.0F - sin2T, 1e-4F));
    const float opd = 2.0F * nFilm * clamp_finite(thicknessNm, 0.0F, 1e5F, 400.0F) * cosThetaT;

    const float r01 = (1.0F - nFilm) / (1.0F + nFilm);
    const float R01 = fresnel_schlick_scalar(r01 * r01, cosI);
    const float r01Amp = std::sqrt(saturate(R01));

    auto eval_ch = [&](float baseVal, float lambdaNm) {
        const float phase = (2.0F * kPi * opd) / lambdaNm;
        const float r12 = std::sqrt(saturate(baseVal));
        const float c = std::cos(phase);
        const float num = r01Amp * r01Amp + r12 * r12 + 2.0F * r01Amp * r12 * c;
        const float den = 1.0F + r01Amp * r01Amp * r12 * r12 + 2.0F * r01Amp * r12 * c;
        return saturate(num / std::max(den, 1e-4F));
    };
    return {
        eval_ch(baseF.x, 650.0F),
        eval_ch(baseF.y, 510.0F),
        eval_ch(baseF.z, 475.0F),
    };
}

Float3 evaluate_openpbr_surface(
    const OpenPbrSurfaceParams& p,
    const Float3& N,
    const Float3& T,
    const Float3& B,
    const Float3& V,
    const Float3& L) noexcept {
    const float NoV = dot3(N, V);
    const float NoL = dot3(N, L);
    if (NoV <= 1e-5F || NoL <= 1e-5F) return {};

    const Float3 Hsum = add3(V, L);
    const float hLen = len3(Hsum);
    if (hLen <= 1e-6F) return {};
    const Float3 H = scale3(Hsum, 1.0F / hLen);
    const float VoH = std::max(dot3(V, H), 1e-5F);
    const float NoH = std::max(dot3(N, H), 0.0F);

    const float metalness = saturate(p.baseMetalness);
    const float baseW = saturate(p.baseWeight);
    const float specW = saturate(p.specularWeight);
    const float coatW = saturate(p.coatWeight);
    const float fuzzW = saturate(p.fuzzWeight);
    const float transW = saturate(p.transmissionWeight);

    const Float3 baseAlb = scale3(saturate3(p.baseColor), baseW);
    const Float3 specTint = saturate3(p.specularColor);

    float ax = 0.09F, ay = 0.09F;
    roughness_to_alpha(p.specularRoughness, p.specularRoughnessAnisotropy, ax, ay);
    const float D_base = d_ggx_aniso(H, N, T, B, ax, ay);
    const float V_base = v_smith_ggx_aniso(V, L, N, T, B, ax, ay);

    // 1. Metallic conductor slab
    Float3 F_metal = openpbr_fresnel_f82_tint(baseAlb, specTint, VoH);
    if (p.thinFilmWeight > 1e-4F) {
        const Float3 F_tf = openpbr_thin_film_fresnel(F_metal, VoH, p.thinFilmThicknessNm, p.thinFilmIor);
        F_metal = lerp3(F_metal, F_tf, saturate(p.thinFilmWeight));
    }
    const Float3 metalBrdf = scale3(F_metal, D_base * V_base);

    // 2. Dielectric slab
    const float f0Diel = dielectric_f0(p.specularIor, p.specularIorLevel);
    const float fDielScalar = fresnel_schlick_scalar(f0Diel, VoH);
    Float3 F_diel{fDielScalar, fDielScalar, fDielScalar};
    if (p.thinFilmWeight > 1e-4F) {
        const Float3 F_tf = openpbr_thin_film_fresnel(F_diel, VoH, p.thinFilmThicknessNm, p.thinFilmIor);
        F_diel = lerp3(F_diel, F_tf, saturate(p.thinFilmWeight));
    }
    F_diel = saturate3(scale3(mul3(F_diel, specTint), specW));

    const Float3 specBrdf = scale3(F_diel, D_base * V_base);
    const Float3 diffBrdf = evaluate_diffuse_eon(baseAlb, p.baseDiffuseRoughness, N, V, L);
    const Float3 kd{
        saturate(1.0F - F_diel.x) * (1.0F - transW),
        saturate(1.0F - F_diel.y) * (1.0F - transW),
        saturate(1.0F - F_diel.z) * (1.0F - transW),
    };
    const Float3 dielectricBrdf = add3(specBrdf, mul3(kd, diffBrdf));
    const Float3 substrateBrdf = lerp3(dielectricBrdf, metalBrdf, metalness);

    // 3. Clearcoat slab
    Float3 coatedBrdf = substrateBrdf;
    if (coatW > 1e-4F) {
        float cax = 0.01F, cay = 0.01F;
        roughness_to_alpha(p.coatRoughness, p.coatRoughnessAnisotropy, cax, cay);
        const float f0Coat = dielectric_f0(p.coatIor, 0.5F);
        const float Fc = fresnel_schlick_scalar(f0Coat, VoH) * coatW;
        const float D_coat = d_ggx_aniso(H, N, T, B, cax, cay);
        const float V_coat = v_smith_ggx_aniso(V, L, N, T, B, cax, cay);
        const float coatS = Fc * D_coat * V_coat;

        const float K = (1.0F - f0Coat) / std::max(1.0F - f0Coat * 0.45F, 1e-3F);
        const float darkW = saturate(p.coatDarkening);
        const Float3 darken{
            saturate(1.0F + (((1.0F - coatW * f0Coat) / std::max(1e-3F, 1.0F - coatW * f0Coat * baseAlb.x) * K) - 1.0F) * darkW),
            saturate(1.0F + (((1.0F - coatW * f0Coat) / std::max(1e-3F, 1.0F - coatW * f0Coat * baseAlb.y) * K) - 1.0F) * darkW),
            saturate(1.0F + (((1.0F - coatW * f0Coat) / std::max(1e-3F, 1.0F - coatW * f0Coat * baseAlb.z) * K) - 1.0F) * darkW),
        };
        const Float3 coatTint = lerp3({1.0F, 1.0F, 1.0F}, saturate3(p.coatColor), coatW);
        const Float3 under = mul3(mul3(scale3(substrateBrdf, 1.0F - Fc), coatTint), darken);
        coatedBrdf = {coatS + under.x, coatS + under.y, coatS + under.z};
    }

    // 4. Microfiber fuzz layer
    Float3 totalBrdf = coatedBrdf;
    if (fuzzW > 1e-4F) {
        const float D_fuzz = d_charlie(p.fuzzRoughness, NoH);
        const float V_fuzz = v_charlie(NoV, NoL);
        const Float3 fuzzBrdf = scale3(saturate3(p.fuzzColor), fuzzW * D_fuzz * V_fuzz);
        const float fuzzAlb = saturate(fuzzW * (0.28F + 0.55F * pow5(1.0F - std::max(NoV, NoL))));
        totalBrdf = add3(fuzzBrdf, scale3(coatedBrdf, 1.0F - fuzzAlb));
    }

    auto finite_nonneg = [](float v) { return std::isfinite(v) ? std::max(v, 0.0F) : 0.0F; };
    return {
        finite_nonneg(totalBrdf.x * NoL),
        finite_nonneg(totalBrdf.y * NoL),
        finite_nonneg(totalBrdf.z * NoL),
    };
}

float pdf_openpbr_surface(
    const OpenPbrSurfaceParams& p,
    const Float3& N,
    const Float3& T,
    const Float3& B,
    const Float3& V,
    const Float3& L) noexcept {
    const float NoV = dot3(N, V);
    const float NoL = dot3(N, L);
    if (NoV <= 1e-5F || NoL <= 1e-5F) return 0.0F;

    const Float3 Hsum = add3(V, L);
    const float hLen = len3(Hsum);
    if (hLen <= 1e-6F) return 0.0F;
    const Float3 H = scale3(Hsum, 1.0F / hLen);
    const float NoH = std::max(dot3(N, H), 0.0F);
    const float VoH = std::max(dot3(V, H), 1e-5F);

    float wDiff = 0.0F, wSpec = 0.0F, wCoat = 0.0F;
    compute_lobe_weights(p, wDiff, wSpec, wCoat);

    const float pdfDiff = NoL * kInvPi;
    float ax = 0.09F, ay = 0.09F;
    roughness_to_alpha(p.specularRoughness, p.specularRoughnessAnisotropy, ax, ay);
    const float pdfSpec = d_ggx_aniso(H, N, T, B, ax, ay) * NoH / std::max(4.0F * VoH, 1e-6F);

    float pdfCoat = 0.0F;
    if (wCoat > 0.0F) {
        float cax = 0.01F, cay = 0.01F;
        roughness_to_alpha(p.coatRoughness, p.coatRoughnessAnisotropy, cax, cay);
        pdfCoat = d_ggx_aniso(H, N, T, B, cax, cay) * NoH / std::max(4.0F * VoH, 1e-6F);
    }

    const float pdf = wDiff * pdfDiff + wSpec * pdfSpec + wCoat * pdfCoat;
    return std::isfinite(pdf) ? std::max(pdf, 0.0F) : 0.0F;
}

OpenPbrBsdfSample sample_openpbr_surface(
    const OpenPbrSurfaceParams& p,
    const Float3& N,
    const Float3& T,
    const Float3& B,
    const Float3& V,
    float uLobe,
    float u1,
    float u2) noexcept {
    OpenPbrBsdfSample out{};
    if (dot3(N, V) <= 1e-5F) return out;

    const float s1 = clamp_finite(u1, 1e-5F, 1.0F - 1e-5F, 0.5F);
    const float s2 = clamp_finite(u2, 1e-5F, 1.0F - 1e-5F, 0.5F);
    const float lobe = clamp_finite(uLobe, 0.0F, 1.0F - 1e-6F, 0.0F);
    float wDiff = 0.0F, wSpec = 0.0F, wCoat = 0.0F;
    compute_lobe_weights(p, wDiff, wSpec, wCoat);

    Float3 L{};
    if (lobe < wDiff) {
        // Cosine-weighted hemisphere sample
        const float r = std::sqrt(s1);
        const float phi = 2.0F * kPi * s2;
        const float x = r * std::cos(phi);
        const float y = r * std::sin(phi);
        const float z = std::sqrt(std::max(1.0F - s1, 0.0F));
        L = normalize3(add3(add3(scale3(T, x), scale3(B, y)), scale3(N, z)));
    } else {
        float ax = 0.09F, ay = 0.09F;
        if (lobe < wDiff + wSpec) {
            roughness_to_alpha(p.specularRoughness, p.specularRoughnessAnisotropy, ax, ay);
        } else {
            roughness_to_alpha(p.coatRoughness, p.coatRoughnessAnisotropy, ax, ay);
        }
        const Float3 Hlocal = sample_ggx_half_vector(ax, ay, s1, s2);
        const Float3 H = normalize3(add3(add3(scale3(T, Hlocal.x), scale3(B, Hlocal.y)), scale3(N, Hlocal.z)));
        const float VoH = dot3(V, H);
        L = normalize3(sub3(scale3(H, 2.0F * VoH), V));
    }

    if (dot3(N, L) <= 1e-5F) return out;
    const float pdf = pdf_openpbr_surface(p, N, T, B, V, L);
    if (!std::isfinite(pdf) || pdf <= 1e-6F) return out;

    const Float3 fNoL = evaluate_openpbr_surface(p, N, T, B, V, L);
    out.direction = L;
    out.pdf = pdf;
    out.throughput = scale3(fNoL, 1.0F / pdf);
    out.valid = std::isfinite(out.throughput.x) && std::isfinite(out.throughput.y) && std::isfinite(out.throughput.z);
    return out;
}

}  // namespace dve
