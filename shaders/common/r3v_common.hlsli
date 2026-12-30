#ifndef DVE_R3V_COMMON_HLSLI
#define DVE_R3V_COMMON_HLSLI
// R3V ("ray-ray, ray-voxel") volumetric beam light, after Mykhailo Moroz's article "Fast real-time volumetric
// fog caustics: R3V". The HLSL twin of r3v_math.hpp / r3v_beams.hpp: same names, same branches, float.
// 1/h = K(h) + (1/h - K(h)): K goes into the world-space field (r3v_splat_cs), the rest is integrated in closed
// form per pixel (r3v_fog.hlsli), and the beam itself is a Gaussian tube integrated with erf.

static const float kR3vPi = 3.14159265358979F;

// 64 bytes, mirrors dve::r3v::BeamGpu.
struct R3vBeam {
    float4 startWidth;       // xyz start (m), w Gaussian sigma (m)
    float4 endExtinction;    // xyz end (m), w sigma_t along the beam (1/m)
    float4 powerPhase;       // rgb power at the start (W), w Henyey-Greenstein g
    uint4 meta;              // x ribbon partner + 1, y light group, z flags (1 ends on a voxel, 2 from glass, 4 sweeping), w source id
};

// Window of field cells around the camera, in 8^3 blocks.
struct R3vWindow {
    float3 origin;   // metres, minimum corner of cell 0
    float cell;      // metres
    uint3 cells;     // per axis
    float radius;    // R, metres (3 cells in the article)
};

float R3vKernel(float h, float R) {
    if (h >= R) return 1.0F / h;
    const float q = (h * h) / (R * R);
    return (3.75F - 5.0F * q + 2.25F * q * q) / R;
}
float R3vAsinh(float x) { const float a = abs(x); return sign(x) * log(a + sqrt(a * a + 1.0F)); }
float R3vF0(float x, float d, float R) {
    const float e = (d * d) / (R * R), y = (x * x) / (R * R);
    return R3vAsinh(x / d) - x / R * (3.75F - 5.0F * (e + y / 3.0F) + 2.25F * (e * e + 2.0F * e * y / 3.0F + y * y / 5.0F));
}
float R3vF1(float x, float d, float R) {
    const float u = (d * d + x * x) / (R * R);
    return sqrt(d * d + x * x) - R * u * (1.875F - 1.25F * u + 0.375F * u * u);
}
// Integral over s in [s0, s1] of (A + B x)(1/h - K), x = s sin(alpha), clamped to the window where it is non-zero.
float R3vCorrection(float d, float width, float sinAlpha, float s0, float s1, float A, float B, float R) {
    const float dd = sqrt(d * d + width * width);
    if (dd >= R || s1 <= s0) return 0.0F;
    const float xLimit = sqrt(R * R - dd * dd), sa = max(sinAlpha, 0.0F);
    const float x0 = clamp(s0 * sa, -xLimit, xLimit), x1 = clamp(s1 * sa, -xLimit, xLimit);
    if (x1 <= x0 && sa > 0.0F) return 0.0F;
    if (x1 - x0 < 1.0e-3F * R) { // parallel limit (float: wider switch than the double CPU version)
        const float xm = 0.5F * (x0 + x1), h = sqrt(dd * dd + xm * xm);
        const float ds = sa > 0.0F ? (x1 - x0) / sa : (s1 - s0);
        return (A + B * xm) * (1.0F / h - R3vKernel(h, R)) * ds;
    }
    return (A * (R3vF0(x1, dd, R) - R3vF0(x0, dd, R)) + B * (R3vF1(x1, dd, R) - R3vF1(x0, dd, R))) / sa;
}
float R3vErf(float x) { // Abramowitz-Stegun 7.1.26
    const float a = abs(x), t = 1.0F / (1.0F + 0.3275911F * a);
    const float y = 1.0F - (((((1.061405429F * t - 1.453152027F) * t) + 1.421413741F) * t - 0.284496736F) * t + 0.254829592F) * t * exp(-a * a);
    return sign(x) * y;
}
// Integral over s in [s0, s1] of the beam's cross-section density e^{-(d^2+x^2)/2w^2} / (2 pi w^2); across is
// the 1D profile in d (Gaussian, or R3vRibbon for light spread between two rays).
float R3vGaussian(float d, float w) { return exp(-(d * d) / (2.0F * w * w)) / (2.506628275F * w); }
float R3vRibbon(float d1, float d2, float w) {
    const float span = d1 - d2;
    if (abs(span) < 1.0e-2F * w) return R3vGaussian(0.5F * (d1 + d2), w);
    const float k = 0.7071067812F / w;
    return 0.5F * (R3vErf(d1 * k) - R3vErf(d2 * k)) / span;
}
float R3vCrossing(float across, float w, float sinAlpha, float s0, float s1) {
    if (s1 <= s0) return 0.0F;
    const float sa = max(sinAlpha, 0.0F);
    if (sa * (s1 - s0) < 1.0e-3F * w) return across * (s1 - s0) / (2.506628275F * w);
    const float k = 0.7071067812F / w;
    return across / sa * 0.5F * (R3vErf(s1 * sa * k) - R3vErf(s0 * sa * k));
}
float R3vPhaseHG(float g, float cosTheta) {
    const float d = 1.0F + g * g - 2.0F * g * cosTheta;
    return (1.0F - g * g) / (4.0F * kR3vPi * d * sqrt(d));
}
float R3vSubtended(float h, float z, float L) { return atan2(L - z, h) + atan2(z, h); }

struct R3vViewBeam { float d, sinAlpha, cosAlpha, sClosest, tClosest; };
R3vViewBeam R3vGeometry(float3 o, float3 v, float3 a, float3 b) {
    R3vViewBeam r;
    const float3 n = cross(v, b), w0 = o - a;
    const float nn = dot(n, n), c = dot(v, b);
    r.cosAlpha = c; r.sinAlpha = sqrt(nn);
    if (nn < 1.0e-10F) { r.tClosest = dot(w0, b); r.sClosest = 0.0F; r.d = length(w0 - b * r.tClosest); return r; }
    const float inv = 1.0F / nn, vw = dot(v, w0), bw = dot(b, w0);
    r.sClosest = (c * bw - vw) * inv; r.tClosest = (bw - c * vw) * inv; r.d = dot(w0, n) / r.sinAlpha;
    return r;
}

// Fluence of one beam at p, with falloff K (the field) or 1/h - K (unused here; documented for tests).
float3 R3vHaloFluence(R3vBeam g, float3 p, float sigmaS, float R) {
    const float3 a = g.startWidth.xyz, ab = g.endExtinction.xyz - a;
    const float L = length(ab); const float3 dir = ab / max(L, 1.0e-6F);
    const float z = dot(p - a, dir);
    const float h = sqrt(max(dot(p - a, p - a) - z * z, 0.0F) + g.startWidth.w * g.startWidth.w);
    const float3 power = g.powerPhase.rgb * exp(-g.endExtinction.w * clamp(z, 0.0F, L));
    return sigmaS * power * (R3vSubtended(h, z, L) / (4.0F * kR3vPi)) * R3vKernel(h, R);
}

uint R3vBlockIndex(int3 b, uint3 blocks) { return ((uint)b.z * blocks.y + (uint)b.y) * blocks.x + (uint)b.x; }
#endif
