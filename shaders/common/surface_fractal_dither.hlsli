#ifndef DVE_SURFACE_FRACTAL_DITHER_HLSLI
#define DVE_SURFACE_FRACTAL_DITHER_HLSLI

#include "compiler.hlsli"

// Clean-room MIT surface-stable 3D fractal halftone/stipple dithering.
// Anchors dots to 2D surface UVs or 3D object-space coordinates while dynamically
// selecting and blending adjacent power-of-two octaves from screen-space derivatives
// so perceived dot size stays invariant under camera zoom without screen-space swimming.

static const uint DVE_FRACTAL_DITHER_HALFTONE = 0U;
static const uint DVE_FRACTAL_DITHER_STIPPLE = 1U;
static const uint DVE_FRACTAL_DITHER_CROSSHATCH = 2U;

struct SurfaceFractalDitherParams {
    float targetDotPixels;  // Desired screen-space spacing between dots in pixels (e.g. 5.0)
    float baseScale;        // Reference surface units per base octave cell (e.g. 1.0)
    float aaSoftness;       // Anti-aliasing edge width multiplier (0 = binary 1-bit, 0.75 = crisp AA)
    float contrast;         // Optional tone contrast around 0.5 (1.0 = neutral)
    float triplanarSharp;   // Triplanar projection exponent for 3D mode (e.g. 4.0)
    uint pattern;           // DVE_FRACTAL_DITHER_*
    uint seed;              // Deterministic jitter seed for stipple mode
    uint invert;            // 0 = bright dots on dark at low tone; 1 = inverted
};

SurfaceFractalDitherParams DefaultSurfaceFractalDitherParams() {
    SurfaceFractalDitherParams p;
    p.targetDotPixels = 5.0F;
    p.baseScale = 1.0F;
    p.aaSoftness = 0.75F;
    p.contrast = 1.0F;
    p.triplanarSharp = 4.0F;
    p.pattern = DVE_FRACTAL_DITHER_HALFTONE;
    p.seed = 0x51A7E3U;
    p.invert = 0U;
    return p;
}

uint FractalDitherHash2D(int2 cell, uint seed) {
    uint h = uint(cell.x) * 0x8da6b343U ^ uint(cell.y) * 0xd8163841U ^ seed;
    h ^= h >> 16;
    h *= 0x7feb352dU;
    h ^= h >> 15;
    h *= 0x846ca68bU;
    h ^= h >> 16;
    return h;
}

float FractalDitherUnit(uint h) {
    return float(h >> 8) * (1.0F / 16777215.0F);
}

// Minimum of c(t) = (1 - a)*cos(t) + a*cos(2*t) on t in [0, 2*pi].
float FractalHalftoneMin(float a) {
    if (a < 0.2F) {
        return 2.0F * a - 1.0F;
    }
    float om = 1.0F - a;
    return -a - (om * om) / (8.0F * a);
}

// Evaluates C^1 octave-continuous Euclidean fractal halftone threshold in [0, 1].
// At f = 0, matches coarse frequency; at f = 1, matches 2x fine frequency identically.
float FractalHalftoneThreshold(float2 pCoarse, float fracOctave) {
    float f = saturate(fracOctave);
    float a = f * f * (3.0F - 2.0F * f);
    const float kTwoPi = 6.28318530718F;
    float2 t0 = pCoarse * kTwoPi;
    float2 t1 = t0 * 2.0F;
    float2 c = (1.0F - a) * cos(t0) + a * cos(t1);
    float h = 0.5F * (c.x + c.y);
    float cMin = FractalHalftoneMin(a);
    float denom = max(1.0F - cMin, 1e-4F);
    float u = saturate((h - cMin) / denom);
    // Keep median/mean invariant across fractional octave transition.
    float mu = clamp(-cMin / denom, 0.05F, 0.95F);
    float gamma = -0.69314718F / log(mu);
    return pow(max(u, 0.0F), gamma);
}

// Single-octave jittered radial stipple field in [0, 1].
float StippleOctaveThreshold(float2 p, uint seed) {
    // Clamp before the float->int cast (mirrors the CPU reference): p can
    // exceed INT_MAX for large finite uv / tiny baseScale.
    p = float2(isfinite(p.x) ? clamp(p.x, -1.0e6F, 1.0e6F) : 0.0F,
               isfinite(p.y) ? clamp(p.y, -1.0e6F, 1.0e6F) : 0.0F);
    int2 baseCell = int2(floor(p));
    float minDistSq = 4.0F;
    [unroll]
    for (int dy = -1; dy <= 1; ++dy) {
        [unroll]
        for (int dx = -1; dx <= 1; ++dx) {
            int2 c = baseCell + int2(dx, dy);
            uint h = FractalDitherHash2D(c, seed);
            float2 jitter = float2(
                FractalDitherUnit(h),
                FractalDitherUnit(FractalDitherHash2D(c, seed ^ 0x9e3779b9U))
            );
            float2 center = float2(c) + 0.18F + 0.64F * jitter;
            float2 d = p - center;
            minDistSq = min(minDistSq, dot(d, d));
        }
    }
    // Map nearest-dot squared distance (typical range [0, ~0.55]) smoothly to [0, 1].
    // Area of disk of radius r is pi * r^2, so saturate(pi * minDistSq / 1.05) stays close to uniform.
    return saturate(1.0F - saturate(minDistSq * 2.95F));
}

float FractalStippleThreshold(float2 pCoarse, int octaveIndex, float fracOctave, uint seed) {
    float f = saturate(fracOctave);
    float a = f * f * (3.0F - 2.0F * f);
    uint s0 = seed ^ (uint(octaveIndex) * 0x27d4eb2dU);
    uint s1 = seed ^ (uint(octaveIndex + 1) * 0x27d4eb2dU);
    float t0 = StippleOctaveThreshold(pCoarse, s0);
    float t1 = StippleOctaveThreshold(pCoarse * 2.0F, s1);
    // Contrast-preserving blend across octaves.
    float blended = lerp(t0, t1, a);
    float spread = 1.0F + 0.35F * (4.0F * a * (1.0F - a));
    return saturate(0.5F + (blended - 0.5F) * spread);
}

// Dual-angle engraving crosshatch threshold in [0, 1].
float FractalCrosshatchThreshold(float2 pCoarse, float fracOctave) {
    float f = saturate(fracOctave);
    float a = f * f * (3.0F - 2.0F * f);
    const float kTwoPi = 6.28318530718F;
    // Rotate coordinates by 45 degrees for classic engraving diagonals.
    float2 r = float2(pCoarse.x + pCoarse.y, pCoarse.x - pCoarse.y) * 0.70710678F;
    float2 t0 = r * kTwoPi;
    float2 t1 = t0 * 2.0F;
    float cA = (1.0F - a) * cos(t0.x) + a * cos(t1.x);
    float cB = (1.0F - a) * cos(t0.y) + a * cos(t1.y);
    float cMin = FractalHalftoneMin(a);
    float denom = max(1.0F - cMin, 1e-4F);
    float lineA = saturate((cA - cMin) / denom);
    float lineB = saturate((cB - cMin) / denom);
    // Primary hatch engages in midtones; cross-hatch adds in shadows.
    return saturate(0.55F * lineA + 0.45F * min(lineA, lineB));
}

// Computes fractal octave index, fractional blend, and coarse frequency from a screen-space footprint.
void ComputeFractalDitherOctave(
    float footprint,
    SurfaceFractalDitherParams params,
    out int octaveIndex,
    out float fracOctave,
    out float coarseFreq
) {
    float safeDotPx = max(isfinite(params.targetDotPixels) ? params.targetDotPixels : 5.0F, 1.0F);
    float safeBase = max(isfinite(params.baseScale) ? params.baseScale : 1.0F, 1e-5F);
    float safeFoot = clamp(isfinite(footprint) ? footprint : 1e-4F, 1e-7F, 1e6F);
    float desiredSpacing = max(safeFoot * safeDotPx, 1e-6F);
    float level = -log2(desiredSpacing / safeBase);
    level = clamp(level, -20.0F, 20.0F);
    float fl = floor(level);
    octaveIndex = int(fl);
    fracOctave = level - fl;
    coarseFreq = exp2(fl) / safeBase;
}

float EvaluateFractalPatternThreshold2D(
    float2 uv,
    float2 duvDx,
    float2 duvDy,
    SurfaceFractalDitherParams params,
    out float aaWidth
) {
    float footSq = 0.5F * (dot(duvDx, duvDx) + dot(duvDy, duvDy));
    float footprint = sqrt(max(footSq, 1e-14F));
    int octaveIdx = 0;
    float fracOctave = 0.0F;
    float coarseFreq = 1.0F;
    ComputeFractalDitherOctave(footprint, params, octaveIdx, fracOctave, coarseFreq);

    float2 pCoarse = uv * coarseFreq;
    float threshold = 0.5F;
    if (params.pattern == DVE_FRACTAL_DITHER_STIPPLE) {
        threshold = FractalStippleThreshold(pCoarse, octaveIdx, fracOctave, params.seed);
    } else if (params.pattern == DVE_FRACTAL_DITHER_CROSSHATCH) {
        threshold = FractalCrosshatchThreshold(pCoarse, fracOctave);
    } else {
        threshold = FractalHalftoneThreshold(pCoarse, fracOctave);
    }

    // Approximate threshold change across one screen pixel for clean anti-aliasing.
    float cyclesPerPixel = footprint * coarseFreq * (1.0F + fracOctave);
    float rawAa = cyclesPerPixel * 2.5F *
                  max(isfinite(params.aaSoftness) ? params.aaSoftness : 0.0F, 0.0F);
    aaWidth = isfinite(rawAa) ? clamp(rawAa, 0.0F, 0.45F) : 0.45F;
    return threshold;
}

float ApplyFractalDitherTone(float brightness, float threshold, float aaWidth, SurfaceFractalDitherParams params) {
    float b = saturate(brightness);
    float c = max(isfinite(params.contrast) ? params.contrast : 1.0F, 0.05F);
    b = saturate(0.5F + (b - 0.5F) * c);
    if (params.invert != 0U) {
        threshold = 1.0F - threshold;
    }
    if (aaWidth <= 1e-5F) {
        return (b >= threshold) ? 1.0F : 0.0F;
    }
    return smoothstep(threshold - aaWidth, threshold + aaWidth, b);
}

// 2D UV entry point (caller supplies explicit derivatives, e.g. ddx(uv), ddy(uv)).
float EvaluateSurfaceFractalDither2D(
    float2 uv,
    float2 duvDx,
    float2 duvDy,
    float brightness,
    SurfaceFractalDitherParams params
) {
    float aaWidth = 0.0F;
    float threshold = EvaluateFractalPatternThreshold2D(uv, duvDx, duvDy, params, aaWidth);
    return ApplyFractalDitherTone(brightness, threshold, aaWidth, params);
}

// 3D object-space triplanar entry point (surface-anchored without UVs).
float EvaluateSurfaceFractalDither3D(
    float3 posObj,
    float3 normalObj,
    float3 dposDx,
    float3 dposDy,
    float brightness,
    SurfaceFractalDitherParams params
) {
    float nLen = length(normalObj);
    float3 n = (nLen > 1e-6F) ? (abs(normalObj) / nLen) : float3(0.0F, 1.0F, 0.0F);
    float sharp = clamp(isfinite(params.triplanarSharp) ? params.triplanarSharp : 4.0F, 1.0F, 16.0F);
    float3 w = pow(max(n, float3(1e-5F, 1e-5F, 1e-5F)), sharp);
    float wSum = max(w.x + w.y + w.z, 1e-6F);
    w /= wSum;

    // Project onto YZ (X-facing), XZ (Y-facing), XY (Z-facing) planes.
    float aaX = 0.0F, aaY = 0.0F, aaZ = 0.0F;
    float tX = EvaluateFractalPatternThreshold2D(posObj.yz, dposDx.yz, dposDy.yz, params, aaX);
    float tY = EvaluateFractalPatternThreshold2D(posObj.xz, dposDx.xz, dposDy.xz, params, aaY);
    float tZ = EvaluateFractalPatternThreshold2D(posObj.xy, dposDx.xy, dposDy.xy, params, aaZ);

    // Blend thresholds before binary/AA thresholding so triplanar seams remain crisp dots.
    float threshold = tX * w.x + tY * w.y + tZ * w.z;
    float aaWidth = aaX * w.x + aaY * w.y + aaZ * w.z;
    return ApplyFractalDitherTone(brightness, threshold, aaWidth, params);
}

#endif // DVE_SURFACE_FRACTAL_DITHER_HLSLI
