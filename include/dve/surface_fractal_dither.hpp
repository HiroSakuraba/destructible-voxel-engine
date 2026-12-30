#pragma once

// Clean-room MIT CPU reference and parameter helper for DVE's surface-stable
// 3D fractal halftone/stipple dithering (matches shaders/common/surface_fractal_dither.hlsli).

#include "dve/types.hpp"

#include <cstdint>

namespace dve {

enum class FractalDitherPattern : std::uint32_t {
    Halftone = 0,
    Stipple = 1,
    Crosshatch = 2,
};

struct SurfaceFractalDitherParams {
    float targetDotPixels = 5.0f;
    float baseScale = 1.0f;
    float aaSoftness = 0.75f;
    float contrast = 1.0f;
    float triplanarSharp = 4.0f;
    FractalDitherPattern pattern = FractalDitherPattern::Halftone;
    std::uint32_t seed = 0x51A7E3u;
    bool invert = false;
};

struct FractalDitherOctave {
    int octaveIndex = 0;
    float fracOctave = 0.0f;
    float coarseFreq = 1.0f;
};

struct SurfaceFractalDitherSample {
    float value = 0.0f;      // Dithered output in [0, 1]
    float threshold = 0.5f;  // Pattern threshold in [0, 1]
    float aaWidth = 0.0f;    // Screen-space AA filter half-width
    FractalDitherOctave octave{};
};

// Computes octave selection from isotropic screen-space surface footprint.
[[nodiscard]] FractalDitherOctave compute_fractal_dither_octave(
    float footprint,
    const SurfaceFractalDitherParams& params) noexcept;

// Evaluates 2D UV-anchored fractal dithering with explicit screen-space derivatives.
[[nodiscard]] SurfaceFractalDitherSample evaluate_surface_fractal_dither_2d(
    float u,
    float v,
    float duDx,
    float dvDx,
    float duDy,
    float dvDy,
    float brightness,
    const SurfaceFractalDitherParams& params) noexcept;

// Evaluates 3D object-space triplanar fractal dithering (UV-free, surface-anchored).
[[nodiscard]] SurfaceFractalDitherSample evaluate_surface_fractal_dither_3d(
    const Float3& posObj,
    const Float3& normalObj,
    const Float3& dposDx,
    const Float3& dposDy,
    float brightness,
    const SurfaceFractalDitherParams& params) noexcept;

}  // namespace dve
