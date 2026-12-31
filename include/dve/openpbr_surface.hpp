#pragma once

// Academy Software Foundation OpenPBR Surface v1.0 physically-based layered BSDF
// (Apache-2.0 specification; matches shaders/common/openpbr_surface.hlsli).
// Includes both BRDF evaluation and importance sampling for path tracing.

#include "dve/types.hpp"

namespace dve {

struct OpenPbrSurfaceParams {
    float baseWeight{1.0F};
    Float3 baseColor{0.8F, 0.8F, 0.8F};
    float baseMetalness{0.0F};
    float baseDiffuseRoughness{0.0F};

    float specularWeight{1.0F};
    Float3 specularColor{1.0F, 1.0F, 1.0F};
    float specularRoughness{0.3F};
    float specularRoughnessAnisotropy{0.0F};
    float specularIor{1.5F};
    float specularIorLevel{0.5F};

    float thinFilmWeight{0.0F};
    float thinFilmThicknessNm{400.0F};
    float thinFilmIor{1.5F};

    float coatWeight{0.0F};
    Float3 coatColor{1.0F, 1.0F, 1.0F};
    float coatRoughness{0.0F};
    float coatRoughnessAnisotropy{0.0F};
    float coatIor{1.6F};
    float coatDarkening{1.0F};

    float fuzzWeight{0.0F};
    Float3 fuzzColor{1.0F, 1.0F, 1.0F};
    float fuzzRoughness{0.5F};

    float transmissionWeight{0.0F};
    Float3 transmissionColor{1.0F, 1.0F, 1.0F};

    float emissionLuminance{0.0F};
    Float3 emissionColor{1.0F, 1.0F, 1.0F};
};

struct OpenPbrBsdfSample {
    Float3 direction{0.0F, 1.0F, 0.0F};
    Float3 throughput{};  // (BSDF * NoL) / pdf
    float pdf{0.0F};
    bool valid{false};
};

// Evaluates OpenPBR F82-tint conductor Fresnel reflectance.
[[nodiscard]] Float3 openpbr_fresnel_f82_tint(
    const Float3& f0,
    const Float3& f82Tint,
    float cosTheta) noexcept;

// Evaluates Airy thin-film RGB interference reflectance.
[[nodiscard]] Float3 openpbr_thin_film_fresnel(
    const Float3& baseF,
    float cosThetaI,
    float thicknessNm,
    float filmIor) noexcept;

// Evaluates OpenPBR Surface BRDF * NoL for view V and light L in tangent frame (N, T, B).
[[nodiscard]] Float3 evaluate_openpbr_surface(
    const OpenPbrSurfaceParams& params,
    const Float3& N,
    const Float3& T,
    const Float3& B,
    const Float3& V,
    const Float3& L) noexcept;

// Evaluates the combined importance-sampling PDF for direction L given view V.
[[nodiscard]] float pdf_openpbr_surface(
    const OpenPbrSurfaceParams& params,
    const Float3& N,
    const Float3& T,
    const Float3& B,
    const Float3& V,
    const Float3& L) noexcept;

// Importance-samples an outgoing direction L using mixture of cosine diffuse, GGX specular, and GGX coat.
[[nodiscard]] OpenPbrBsdfSample sample_openpbr_surface(
    const OpenPbrSurfaceParams& params,
    const Float3& N,
    const Float3& T,
    const Float3& B,
    const Float3& V,
    float uLobe,
    float u1,
    float u2) noexcept;

}  // namespace dve
