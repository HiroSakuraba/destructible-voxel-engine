#pragma once

// Hemi-octahedral parallax impostor math adapted from SmartImposter (MIT).
// See third_party/smart_imposter/NOTICE.md and shaders/common/octahedral_impostor.hlsli.
//
// Maps distant vegetation / props onto an N x N hemi-octahedral grid of baked orthographic
// views (albedo + normal/depth/coverage + directional visibility) and marches rays through
// the baked height field with stochastic single-crossing coverage and optional foliage shells.

#include <array>
#include <cstdint>
#include <functional>

#include "dve/types.hpp"

namespace dve::render {

struct ImpostorBasis {
    Float3 forward{}; // points from object centre towards the camera / light
    Float3 right{};
    Float3 up{};
};

struct ImpostorFrameSelection {
    std::array<std::array<std::uint32_t, 2>, 3> cells{};
    std::array<float, 3> weights{}; // barycentric weights summing to 1
};

struct ImpostorSample {
    float depth{};    // height in [-1, 1] along frame forward (scaled by object radius R)
    float coverage{}; // 0..1 fraction of sub-samples hit
};

struct ImpostorMarchParams {
    Float3 center{};
    float radius{1.0F};
    std::uint32_t gridSize{12}; // N x N frames at grid vertices (N >= 2)
    float tMin{0.0F};
    float tMax{1.0F};
    int steps{24};
    float bias{0.01F};
    float shellThickness{0.12F}; // in units of radius; <= 0 means solid to back
    bool frontOnly{true};        // primary rays require empty -> solid crossing
    bool layered{false};         // shadow rays re-test coverage every shell layer
    float threshold{0.5F};       // stochastic coverage threshold in [0, 1)
};

struct ImpostorMarchHit {
    bool hit{false};
    float t{};
    Float2 uv{};
    std::array<std::uint32_t, 2> cell{};
};

enum class ImpostorLodTier : std::uint8_t {
    RealMesh,
    HighImpostor,
    StandardImpostor,
};

struct ImpostorLodConfig {
    bool enabled{true};
    std::uint32_t gridSize{12U};
    float switchDistanceMeters{50.0F}; // mesh -> high-detail impostor
    float standardDistanceMeters{100.0F}; // high-detail -> standard impostor
    float transitionBandMeters{8.0F};  // stochastic cross-fade band width
};

struct ImpostorLodDecision {
    ImpostorLodTier tier{ImpostorLodTier::RealMesh};
    float meshFade01{};     // 1 = full real mesh, 0 = full impostor
    float highTierFade01{}; // 1 = high-detail impostor, 0 = standard impostor
};

// Evaluates the 3-tier vegetation impostor LOD chain (driven by render.impostor.* settings).
[[nodiscard]] ImpostorLodDecision select_impostor_lod(float distanceMeters,
                                                      const ImpostorLodConfig& config) noexcept;

// Full-sphere octahedral encode/decode (Y pole axis). Encode returns [-1, 1]^2.
[[nodiscard]] Float2 oct_encode(Float3 n) noexcept;
[[nodiscard]] Float3 oct_decode(Float2 e) noexcept;

// Upper-hemisphere (Y >= 0) hemi-octahedral encode/decode. Encode returns [0, 1]^2.
[[nodiscard]] Float2 hemi_oct_encode(Float3 d) noexcept;
[[nodiscard]] Float3 hemi_oct_decode(Float2 uv) noexcept;

// Direction and orthographic basis of frame `cell` in an N x N hemi-octahedral grid.
[[nodiscard]] Float3 impostor_frame_direction(std::uint32_t cellX, std::uint32_t cellY,
                                              std::uint32_t gridSize) noexcept;
[[nodiscard]] ImpostorBasis impostor_frame_basis(Float3 forward) noexcept;

// Finds the 3 hemi-octahedral frames surrounding direction `viewDir` (pointing from object
// centre towards viewer) and their barycentric weights.
[[nodiscard]] ImpostorFrameSelection select_impostor_frames(Float3 viewDir,
                                                            std::uint32_t gridSize) noexcept;

// Picks one frame stochastically with sharpened (w^4) barycentric probability to avoid
// ghosting across misaligned views (for TAA / path-traced accumulation).
[[nodiscard]] std::array<std::uint32_t, 2> pick_impostor_frame(Float3 viewDir,
                                                               std::uint32_t gridSize,
                                                               float xi) noexcept;

// Evaluates linear directional self-visibility V(L) = clamp(a + b * L, 0, 1).
[[nodiscard]] float evaluate_impostor_visibility(float a, Float3 b, Float3 lightDir) noexcept;

// CPU reference parallax depth-march against a baked impostor height field.
using ImpostorDepthSampler = std::function<ImpostorSample(std::uint32_t cellX, std::uint32_t cellY, Float2 uv)>;
[[nodiscard]] ImpostorMarchHit march_impostor_frame(const ImpostorMarchParams& params,
                                                    std::uint32_t cellX,
                                                    std::uint32_t cellY,
                                                    Float3 rayOrigin,
                                                    Float3 rayDir,
                                                    const ImpostorDepthSampler& sampler);

} // namespace dve::render
