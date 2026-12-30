#pragma once

// Filter-adapted spatiotemporal blue-noise generator and sampler inspired by Electronic Arts
// SEED's FastNoise (BSD-3-Clause, i3D 2024). See third_party/fastnoise/NOTICE.md and
// shaders/common/spatiotemporal_noise.hlsli.
//
// Builds a toroidal W x H x D scalar noise volume optimized under a separable or product
// spatial/temporal low-pass filter using deterministic pairwise-swap simulated annealing.
// Useful for 1-spp stochastic shadows, ambient occlusion, GI, and volumetric ray marching.

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dve::render {

enum class SpatiotemporalSpatialFilter : std::uint8_t {
    Gaussian, // isotropic Gaussian kernel with parameter `spatialSigma`
    Box,      // box filter of odd width (3, 5, ...)
    Binomial, // 3x3 binomial filter [1, 2, 1]^2 / 16 (smooth low-worminess perceptual dither)
};

enum class SpatiotemporalTemporalFilter : std::uint8_t {
    Exponential, // exponential moving average with smoothing alpha (`temporalAlpha`)
    Gaussian,    // symmetric Gaussian across slices (`temporalSigma`)
    Box,         // uniform box across slices (`temporalBoxWidth`)
};

enum class SpatiotemporalCombine : std::uint8_t {
    Separate, // w * E_spatial + (1 - w) * E_temporal (best for temporal-only + perceptual spatial)
    Product,  // E_spatiotemporal (best when both spatial and temporal filters run)
};

struct SpatiotemporalNoiseConfig {
    std::uint32_t width{32};
    std::uint32_t height{32};
    std::uint32_t depth{16};
    SpatiotemporalSpatialFilter spatialFilter{SpatiotemporalSpatialFilter::Gaussian};
    float spatialSigma{1.0F};
    std::uint32_t spatialBoxWidth{3};
    SpatiotemporalTemporalFilter temporalFilter{SpatiotemporalTemporalFilter::Exponential};
    float temporalAlpha{0.2F};
    float temporalSigma{1.0F};
    std::uint32_t temporalBoxWidth{3};
    SpatiotemporalCombine combine{SpatiotemporalCombine::Separate};
    float spatialWeight{0.5F}; // used when combine == Separate
    std::uint32_t annealingSteps{8000};
    std::uint64_t seed{0x53454544CAFEBABEULL};
};

struct SpatiotemporalNoiseVolume {
    std::uint32_t width{};
    std::uint32_t height{};
    std::uint32_t depth{};
    std::vector<float> values; // normalized uniform [0, 1), layout: (z * height + y) * width + x

    // True when values actually holds width*height*depth entries (the
    // aggregate is public, so consumers must not trust the dims alone).
    [[nodiscard]] bool consistent() const noexcept {
        if (width == 0U || height == 0U || depth == 0U) return false;
        const std::size_t slice = static_cast<std::size_t>(width) * height;
        return slice <= values.size() / depth && values.size() >= slice * depth;
    }

    [[nodiscard]] std::size_t index(std::uint32_t x, std::uint32_t y, std::uint32_t z) const noexcept {
        if (width == 0U || height == 0U || depth == 0U) return 0U;
        return (static_cast<std::size_t>(z % depth) * height + (y % height)) * width + (x % width);
    }

    // Toroidal sample at pixel (x, y) and frame `frame`.
    [[nodiscard]] float sample(std::uint32_t x, std::uint32_t y, std::uint32_t frame) const noexcept {
        if (!consistent()) return 0.5F;
        return values[index(x, y, frame)];
    }

    // Multi-sample-per-frame lookup using Martin Roberts' R2 low-discrepancy spatial offset.
    [[nodiscard]] float sample_r2(std::uint32_t x, std::uint32_t y, std::uint32_t frame,
                                  std::uint32_t sampleIndex) const noexcept;

    // Extended temporal sequence lookup with deterministic tile shift every `depth` frames.
    [[nodiscard]] float sample_extended(std::uint32_t x, std::uint32_t y,
                                        std::uint32_t sampleIndex) const noexcept;

    // Converts scalar sample to 0..255 byte plane for texture upload (e.g. R8_UNORM).
    [[nodiscard]] std::vector<std::uint8_t> to_unorm8() const;
};

// Computes Martin Roberts' R2 2D low-discrepancy offset in [0, 1)^2.
[[nodiscard]] std::array<float, 2> r2_sequence_2d(std::uint32_t index) noexcept;

// Generates a deterministic filter-adapted spatiotemporal noise volume.
[[nodiscard]] SpatiotemporalNoiseVolume generate_spatiotemporal_noise(
    const SpatiotemporalNoiseConfig& config);

// Evaluates the toroidal filter energy of a noise volume (lower = better suppressed under the filter).
[[nodiscard]] double spatiotemporal_filter_energy(const SpatiotemporalNoiseVolume& volume,
                                                  const SpatiotemporalNoiseConfig& config);

} // namespace dve::render
