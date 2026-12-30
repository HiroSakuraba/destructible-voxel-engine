#include "dve/surface_fractal_dither.hpp"

#include <algorithm>
#include <cmath>

namespace dve {
namespace {

constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kInvSqrt2 = 0.70710678118654752440f;

[[nodiscard]] float saturate(float x) noexcept {
    if (!std::isfinite(x)) return 0.0f;
    return std::clamp(x, 0.0f, 1.0f);
}

[[nodiscard]] float smoothstep_scalar(float edge0, float edge1, float x) noexcept {
    if (edge1 <= edge0) return x >= edge1 ? 1.0f : 0.0f;
    const float t = saturate((x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

[[nodiscard]] std::uint32_t hash_2d(int cx, int cy, std::uint32_t seed) noexcept {
    std::uint32_t h = (static_cast<std::uint32_t>(cx) * 0x8da6b343u) ^
                      (static_cast<std::uint32_t>(cy) * 0xd8163841u) ^ seed;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}

[[nodiscard]] float unit_from_hash(std::uint32_t h) noexcept {
    return static_cast<float>(h >> 8) * (1.0f / 16777215.0f);
}

[[nodiscard]] float halftone_min(float a) noexcept {
    if (a < 0.2f) {
        return 2.0f * a - 1.0f;
    }
    const float om = 1.0f - a;
    return -a - (om * om) / (8.0f * a);
}

[[nodiscard]] float halftone_threshold(float px, float py, float fracOctave) noexcept {
    const float f = saturate(fracOctave);
    const float a = f * f * (3.0f - 2.0f * f);
    const float tx0 = px * kTwoPi;
    const float ty0 = py * kTwoPi;
    const float cx = (1.0f - a) * std::cos(tx0) + a * std::cos(2.0f * tx0);
    const float cy = (1.0f - a) * std::cos(ty0) + a * std::cos(2.0f * ty0);
    const float h = 0.5f * (cx + cy);
    const float cMin = halftone_min(a);
    const float denom = std::max(1.0f - cMin, 1e-4f);
    const float u = saturate((h - cMin) / denom);
    const float mu = std::clamp(-cMin / denom, 0.05f, 0.95f);
    const float gamma = -0.69314718f / std::log(mu);
    return std::pow(std::max(u, 0.0f), gamma);
}

[[nodiscard]] float stipple_octave_threshold(float px, float py, std::uint32_t seed) noexcept {
    // Clamp before the float->int cast: px = u * coarseFreq can exceed INT_MAX
    // for large finite u / tiny baseScale, which would be UB.
    px = std::isfinite(px) ? std::clamp(px, -1.0e6f, 1.0e6f) : 0.0f;
    py = std::isfinite(py) ? std::clamp(py, -1.0e6f, 1.0e6f) : 0.0f;
    const int bx = static_cast<int>(std::floor(px));
    const int by = static_cast<int>(std::floor(py));
    float minDistSq = 4.0f;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            const int cx = bx + dx;
            const int cy = by + dy;
            const std::uint32_t h0 = hash_2d(cx, cy, seed);
            const std::uint32_t h1 = hash_2d(cx, cy, seed ^ 0x9e3779b9u);
            const float jx = unit_from_hash(h0);
            const float jy = unit_from_hash(h1);
            const float centerX = static_cast<float>(cx) + 0.18f + 0.64f * jx;
            const float centerY = static_cast<float>(cy) + 0.18f + 0.64f * jy;
            const float rx = px - centerX;
            const float ry = py - centerY;
            minDistSq = std::min(minDistSq, rx * rx + ry * ry);
        }
    }
    return saturate(1.0f - saturate(minDistSq * 2.95f));
}

[[nodiscard]] float stipple_threshold(
    float px,
    float py,
    int octaveIndex,
    float fracOctave,
    std::uint32_t seed) noexcept {
    const float f = saturate(fracOctave);
    const float a = f * f * (3.0f - 2.0f * f);
    const std::uint32_t s0 = seed ^ (static_cast<std::uint32_t>(octaveIndex) * 0x27d4eb2du);
    const std::uint32_t s1 = seed ^ (static_cast<std::uint32_t>(octaveIndex + 1) * 0x27d4eb2du);
    const float t0 = stipple_octave_threshold(px, py, s0);
    const float t1 = stipple_octave_threshold(px * 2.0f, py * 2.0f, s1);
    const float blended = t0 + (t1 - t0) * a;
    const float spread = 1.0f + 0.35f * (4.0f * a * (1.0f - a));
    return saturate(0.5f + (blended - 0.5f) * spread);
}

[[nodiscard]] float crosshatch_threshold(float px, float py, float fracOctave) noexcept {
    const float f = saturate(fracOctave);
    const float a = f * f * (3.0f - 2.0f * f);
    const float rx = (px + py) * kInvSqrt2;
    const float ry = (px - py) * kInvSqrt2;
    const float tx0 = rx * kTwoPi;
    const float ty0 = ry * kTwoPi;
    const float cA = (1.0f - a) * std::cos(tx0) + a * std::cos(2.0f * tx0);
    const float cB = (1.0f - a) * std::cos(ty0) + a * std::cos(2.0f * ty0);
    const float cMin = halftone_min(a);
    const float denom = std::max(1.0f - cMin, 1e-4f);
    const float lineA = saturate((cA - cMin) / denom);
    const float lineB = saturate((cB - cMin) / denom);
    return saturate(0.55f * lineA + 0.45f * std::min(lineA, lineB));
}

[[nodiscard]] float apply_tone(
    float brightness,
    float threshold,
    float aaWidth,
    const SurfaceFractalDitherParams& params) noexcept {
    const float c = std::max(std::isfinite(params.contrast) ? params.contrast : 1.0f, 0.05f);
    const float b = saturate(0.5f + (saturate(brightness) - 0.5f) * c);
    const float t = params.invert ? (1.0f - threshold) : threshold;
    if (aaWidth <= 1e-5f) {
        return (b >= t) ? 1.0f : 0.0f;
    }
    return smoothstep_scalar(t - aaWidth, t + aaWidth, b);
}

}  // namespace

FractalDitherOctave compute_fractal_dither_octave(
    float footprint,
    const SurfaceFractalDitherParams& params) noexcept {
    const float safeDotPx = std::max(std::isfinite(params.targetDotPixels) ? params.targetDotPixels : 5.0f, 1.0f);
    const float safeBase = std::max(std::isfinite(params.baseScale) ? params.baseScale : 1.0f, 1e-5f);
    const float finiteFoot = std::isfinite(footprint) ? footprint : 1e-4f;
    const float safeFoot = std::clamp(finiteFoot, 1e-7f, 1e6f);
    const float desiredSpacing = std::max(safeFoot * safeDotPx, 1e-6f);
    float level = -std::log2(desiredSpacing / safeBase);
    level = std::clamp(level, -20.0f, 20.0f);
    const float fl = std::floor(level);

    FractalDitherOctave out{};
    out.octaveIndex = static_cast<int>(fl);
    out.fracOctave = level - fl;
    out.coarseFreq = std::exp2(fl) / safeBase;
    return out;
}

SurfaceFractalDitherSample evaluate_surface_fractal_dither_2d(
    float u,
    float v,
    float duDx,
    float dvDx,
    float duDy,
    float dvDy,
    float brightness,
    const SurfaceFractalDitherParams& params) noexcept {
    const float su = std::isfinite(u) ? u : 0.0f;
    const float sv = std::isfinite(v) ? v : 0.0f;
    const float dx2 = (std::isfinite(duDx) ? duDx * duDx : 0.0f) +
                      (std::isfinite(dvDx) ? dvDx * dvDx : 0.0f);
    const float dy2 = (std::isfinite(duDy) ? duDy * duDy : 0.0f) +
                      (std::isfinite(dvDy) ? dvDy * dvDy : 0.0f);
    const float footprint = std::sqrt(std::max(0.5f * (dx2 + dy2), 1e-14f));

    SurfaceFractalDitherSample out{};
    out.octave = compute_fractal_dither_octave(footprint, params);

    const float px = su * out.octave.coarseFreq;
    const float py = sv * out.octave.coarseFreq;
    switch (params.pattern) {
        case FractalDitherPattern::Stipple:
            out.threshold = stipple_threshold(px, py, out.octave.octaveIndex, out.octave.fracOctave, params.seed);
            break;
        case FractalDitherPattern::Crosshatch:
            out.threshold = crosshatch_threshold(px, py, out.octave.fracOctave);
            break;
        case FractalDitherPattern::Halftone:
        default:
            out.threshold = halftone_threshold(px, py, out.octave.fracOctave);
            break;
    }

    const float safeAa = std::max(std::isfinite(params.aaSoftness) ? params.aaSoftness : 0.0f, 0.0f);
    const float cyclesPerPixel = footprint * out.octave.coarseFreq * (1.0f + out.octave.fracOctave);
    const float rawAa = cyclesPerPixel * 2.5f * safeAa;
    out.aaWidth = std::isfinite(rawAa) ? std::clamp(rawAa, 0.0f, 0.45f) : 0.45f;
    out.value = apply_tone(brightness, out.threshold, out.aaWidth, params);
    return out;
}

SurfaceFractalDitherSample evaluate_surface_fractal_dither_3d(
    const Float3& posObj,
    const Float3& normalObj,
    const Float3& dposDx,
    const Float3& dposDy,
    float brightness,
    const SurfaceFractalDitherParams& params) noexcept {
    const float nx = std::isfinite(normalObj.x) ? std::abs(normalObj.x) : 0.0f;
    const float ny = std::isfinite(normalObj.y) ? std::abs(normalObj.y) : 0.0f;
    const float nz = std::isfinite(normalObj.z) ? std::abs(normalObj.z) : 0.0f;
    const float nLen = std::sqrt(nx * nx + ny * ny + nz * nz);
    const float ax = (nLen > 1e-6f) ? (nx / nLen) : 0.0f;
    const float ay = (nLen > 1e-6f) ? (ny / nLen) : 1.0f;
    const float az = (nLen > 1e-6f) ? (nz / nLen) : 0.0f;

    const float sharp = std::clamp(std::isfinite(params.triplanarSharp) ? params.triplanarSharp : 4.0f, 1.0f, 16.0f);
    float wx = std::pow(std::max(ax, 1e-5f), sharp);
    float wy = std::pow(std::max(ay, 1e-5f), sharp);
    float wz = std::pow(std::max(az, 1e-5f), sharp);
    const float wSum = std::max(wx + wy + wz, 1e-6f);
    wx /= wSum;
    wy /= wSum;
    wz /= wSum;

    const auto sx = evaluate_surface_fractal_dither_2d(
        posObj.y, posObj.z, dposDx.y, dposDx.z, dposDy.y, dposDy.z, brightness, params);
    const auto sy = evaluate_surface_fractal_dither_2d(
        posObj.x, posObj.z, dposDx.x, dposDx.z, dposDy.x, dposDy.z, brightness, params);
    const auto sz = evaluate_surface_fractal_dither_2d(
        posObj.x, posObj.y, dposDx.x, dposDx.y, dposDy.x, dposDy.y, brightness, params);

    SurfaceFractalDitherSample out{};
    out.threshold = sx.threshold * wx + sy.threshold * wy + sz.threshold * wz;
    out.aaWidth = sx.aaWidth * wx + sy.aaWidth * wy + sz.aaWidth * wz;
    out.value = apply_tone(brightness, out.threshold, out.aaWidth, params);
    if (wy >= wx && wy >= wz) {
        out.octave = sy.octave;
    } else if (wx >= wz) {
        out.octave = sx.octave;
    } else {
        out.octave = sz.octave;
    }
    return out;
}

}  // namespace dve
