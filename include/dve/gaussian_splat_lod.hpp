#pragma once

// Training-free 3D Gaussian Splatting visibility pruning and moment-matched covariance merging
// for DVE LOD cooking (Apache-2.0, inspired by LDenninger/sparse-gs).

#include "dve/types.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace dve {

struct GaussianSplat3D {
    Float3 mean{};
    // Symmetric 3x3 covariance stored as [c00, c01, c02, c11, c12, c22]
    std::array<float, 6> cov{{0.01F, 0.0F, 0.0F, 0.01F, 0.0F, 0.01F}};
    Float3 colorRgb{0.8F, 0.8F, 0.8F};  // DC SH0 linear color
    float opacity{0.9F};                // [0, 1]
};

struct SplatCameraView {
    Float3 position{};
    Float3 forward{0.0F, 0.0F, -1.0F};
    float verticalFovRadians{0.78539816F};
    float nearPlane{0.1F};
    float farPlane{200.0F};
};

struct GaussianSplatLodConfig {
    std::uint32_t targetCount{1000U};
    float minOpacity{0.02F};
    float minScreenFootprint{1e-4F};
    float spatialErrorThreshold{0.15F};  // max merge distance relative to splat scale
    float mergeCellSize{0.0F};           // <= 0 auto-estimates from scene bounds & targetCount
};

struct GaussianSplatLodStats {
    std::uint32_t inputCount{};
    std::uint32_t prunedCount{};
    std::uint32_t mergedGroups{};
    std::uint32_t outputCount{};
    float meanMomentError{};
};

// Computes ray-visibility & spatial importance score for each splat across target views.
[[nodiscard]] std::vector<float> compute_splat_visibility_importance(
    std::span<const GaussianSplat3D> splats,
    std::span<const SplatCameraView> views);

// Merges a cluster of 3D Gaussians by exact first- and second-moment matching:
//   mu'  = sum(w_i * mu_i) / W
//   Cov' = sum(w_i * (Cov_i + (mu_i - mu')(mu_i - mu')^T)) / W
//   alpha' = 1 - prod(1 - alpha_i) (or bounded equivalent opacity)
[[nodiscard]] GaussianSplat3D merge_gaussians_moment_matched(
    std::span<const GaussianSplat3D> cluster) noexcept;

// Reduces a 3D Gaussian Splatting cloud to <= config.targetCount via visibility pruning
// followed by moment-matched spatial-hash merging (zero training required).
[[nodiscard]] std::vector<GaussianSplat3D> reduce_gaussian_splats_lod(
    std::span<const GaussianSplat3D> splats,
    std::span<const SplatCameraView> views,
    const GaussianSplatLodConfig& config,
    GaussianSplatLodStats* outStats = nullptr);

}  // namespace dve
