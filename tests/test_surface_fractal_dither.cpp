#include "dve/surface_fractal_dither.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>

namespace {

bool fail(const char* msg) {
    std::cerr << "[surface_fractal_dither_test] FAIL: " << msg << "\n";
    return false;
}

// 1. Halftone threshold is continuous across power-of-two octave boundaries.
bool test_octave_continuity() {
    dve::SurfaceFractalDitherParams params{};
    params.targetDotPixels = 4.0f;
    params.baseScale = 1.0f;
    params.aaSoftness = 0.0f;
    params.pattern = dve::FractalDitherPattern::Halftone;

    // desiredSpacing = footprint * 4.0; octave boundary at footprint = 0.25 (level = 0).
    const float fpBelow = 0.25f * 1.0005f;  // just below level 0 -> octave -1, frac ~0.9993
    const float fpAbove = 0.25f * 0.9995f;  // just above level 0 -> octave  0, frac ~0.0007

    float maxDiff = 0.0f;
    for (int iy = 0; iy < 16; ++iy) {
        for (int ix = 0; ix < 16; ++ix) {
            const float u = static_cast<float>(ix) * 0.137f;
            const float v = static_cast<float>(iy) * 0.193f;
            const auto a = dve::evaluate_surface_fractal_dither_2d(u, v, fpBelow, 0.0f, 0.0f, fpBelow, 0.5f, params);
            const auto b = dve::evaluate_surface_fractal_dither_2d(u, v, fpAbove, 0.0f, 0.0f, fpAbove, 0.5f, params);
            if (a.octave.octaveIndex != -1 || b.octave.octaveIndex != 0) {
                return fail("expected octave boundary crossing from -1 to 0");
            }
            maxDiff = std::max(maxDiff, std::abs(a.threshold - b.threshold));
        }
    }
    if (maxDiff > 1e-2f) {
        std::cerr << "maxDiff across octave boundary = " << maxDiff << "\n";
        return fail("halftone threshold jumped discontinuously across octave boundary");
    }
    return true;
}

// 2. Average coverage tracks input brightness monotonically across all zoom octaves.
bool test_tonal_accuracy_and_scale_invariance() {
    dve::SurfaceFractalDitherParams params{};
    params.targetDotPixels = 6.0f;
    params.baseScale = 1.0f;
    params.aaSoftness = 0.0f;
    params.pattern = dve::FractalDitherPattern::Halftone;

    const float footprints[4] = {0.02f, 0.055f, 0.17f, 0.63f};  // spans multiple octaves & fractional blends
    for (float fp : footprints) {
        float prevMean = -1.0f;
        const float tones[5] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f};
        for (float tone : tones) {
            double sum = 0.0;
            constexpr int N = 48;
            // Integrate over 4 coarse cells so sampling is exact regardless of octave.
            const auto oct = dve::compute_fractal_dither_octave(fp, params);
            const float period = 4.0f / oct.coarseFreq;
            for (int y = 0; y < N; ++y) {
                for (int x = 0; x < N; ++x) {
                    const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(N) * period;
                    const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(N) * period;
                    const auto s = dve::evaluate_surface_fractal_dither_2d(u, v, fp, 0.0f, 0.0f, fp, tone, params);
                    if (!std::isfinite(s.value) || s.value < 0.0f || s.value > 1.0f) {
                        return fail("dither value out of [0, 1] or non-finite");
                    }
                    sum += static_cast<double>(s.value);
                }
            }
            const float mean = static_cast<float>(sum / static_cast<double>(N * N));
            if (tone == 0.0f && mean > 0.02f) return fail("tone 0.0 should yield near-zero coverage");
            if (tone == 1.0f && mean < 0.98f) return fail("tone 1.0 should yield near-full coverage");
            if (tone == 0.5f && std::abs(mean - 0.5f) > 0.08f) {
                std::cerr << "midtone mean at fp=" << fp << " was " << mean << "\n";
                return fail("midtone mean drifted too far from 0.5 across zoom");
            }
            if (mean < prevMean - 1e-4f) {
                return fail("average coverage is not monotonic with brightness");
            }
            prevMean = mean;
        }
    }
    return true;
}

// 3. 3D triplanar, Stipple, Crosshatch, and NaN/zero-derivative guards.
bool test_patterns_3d_and_nan_guards() {
    dve::SurfaceFractalDitherParams params{};
    params.targetDotPixels = 5.0f;
    params.aaSoftness = 0.75f;

    const dve::FractalDitherPattern patterns[3] = {
        dve::FractalDitherPattern::Halftone,
        dve::FractalDitherPattern::Stipple,
        dve::FractalDitherPattern::Crosshatch,
    };
    for (auto pat : patterns) {
        params.pattern = pat;
        const auto s = dve::evaluate_surface_fractal_dither_3d(
            dve::Float3{1.25f, 0.5f, -2.1f},
            dve::Float3{0.3f, 0.9f, 0.2f},
            dve::Float3{0.01f, 0.0f, 0.005f},
            dve::Float3{0.0f, 0.01f, 0.004f},
            0.55f,
            params);
        if (!std::isfinite(s.value) || s.value < 0.0f || s.value > 1.0f) {
            return fail("3D triplanar sample non-finite or out of range");
        }
        if (!std::isfinite(s.threshold) || s.threshold < 0.0f || s.threshold > 1.0f) {
            return fail("3D triplanar threshold non-finite or out of range");
        }
    }

    // Degenerate zero derivatives & NaN inputs must never produce NaN.
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const auto zeroDeriv = dve::evaluate_surface_fractal_dither_2d(0.5f, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.4f, params);
    const auto nanInput = dve::evaluate_surface_fractal_dither_3d(
        dve::Float3{qnan, 0.0f, 0.0f},
        dve::Float3{0.0f, 0.0f, 0.0f},
        dve::Float3{qnan, 0.0f, 0.0f},
        dve::Float3{0.0f, 0.0f, 0.0f},
        qnan,
        params);
    if (!std::isfinite(zeroDeriv.value) || !std::isfinite(nanInput.value)) {
        return fail("degenerate or NaN inputs produced non-finite output");
    }

    // Regression: huge finite coordinates in stipple mode must not overflow
    // the float->int cell cast (px = u * coarseFreq can exceed INT_MAX).
    dve::SurfaceFractalDitherParams stipple{};
    stipple.pattern = dve::FractalDitherPattern::Stipple;
    stipple.baseScale = 1.0e-5f;
    const auto huge = dve::evaluate_surface_fractal_dither_2d(
        1.0e18f, -1.0e18f, 1.0e-7f, 0.0f, 0.0f, 1.0e-7f, 0.5f, stipple);
    if (!std::isfinite(huge.value) || huge.value < 0.0f || huge.value > 1.0f ||
        !std::isfinite(huge.threshold) || !std::isfinite(huge.aaWidth)) {
        return fail("huge stipple coordinates produced non-finite output");
    }
    return true;
}

}  // namespace

int main() {
    if (!test_octave_continuity()) return 1;
    if (!test_tonal_accuracy_and_scale_invariance()) return 1;
    if (!test_patterns_3d_and_nan_guards()) return 1;
    std::cout << "[surface_fractal_dither_test] All 3 tests passed.\n";
    return 0;
}
