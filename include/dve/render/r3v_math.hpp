#pragma once
// R3V ("ray-ray, ray-voxel") volumetric beam lighting: the closed forms.
//
// Method: Mykhailo Moroz, "Fast real-time volumetric fog caustics: R3V" (X article, Dec 2026).
// Light scattered once off a thin beam reaches a point at distance h with a 1/h falloff. That falloff is
// split as 1/h = K(h) + (1/h - K(h)): K is smooth and goes into a world-space voxel grid; the remainder is
// zero beyond the blur radius R and is integrated analytically along each view ray. The beam itself is a
// Gaussian tube integrated with erf.
//
// Everything here is plain float/double maths with no engine types, so the HLSL twin
// (shaders/common/r3v_common.hlsli) can be checked against it line by line. Notes marked "DVE choice" are
// not in the article.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dve::r3v {

inline constexpr double kPi = 3.14159265358979323846;

// --- The kernel ---------------------------------------------------------------------------------------
// K(h) = (1/R)(15/4 - 5 h^2/R^2 + 9/4 h^4/R^4) for h < R, 1/h beyond. Same value and slope as 1/h at R, and
// the same integral over the disc of radius R (2 pi R), so the grid carries all of the energy.
template <class T> T kernel(T h, T R) noexcept {
    if (h >= R) return T(1) / h;
    const T q = (h * h) / (R * R);
    return (T(15) / T(4) - T(5) * q + T(9) / T(4) * q * q) / R;
}

// --- The correction along a view ray -------------------------------------------------------------------
// The view ray passes the beam's line at closest distance d with angle alpha between them; x = s sin(alpha)
// with s the distance along the view ray from its closest point. h(x) = sqrt(d^2 + x^2).
//   F0 = integral of (1/h - K) dx,   F1 = integral of x (1/h - K) dx    (article, both verified to 1e-13)
// Valid only while h < R. Outside it 1/h - K is exactly zero, so the x range MUST be clamped to
// |x| <= sqrt(R^2 - d^2) before evaluating (the article leaves this implicit; unclamped F0 is badly wrong).
template <class T> T correction_f0(T x, T d, T R) noexcept {
    const T e = (d * d) / (R * R), y = (x * x) / (R * R);
    const T poly = T(15) / T(4) - T(5) * (e + y / T(3)) + T(9) / T(4) * (e * e + T(2) * e * y / T(3) + y * y / T(5));
    return std::asinh(x / d) - x / R * poly;
}
template <class T> T correction_f1(T x, T d, T R) noexcept {
    const T u = (d * d + x * x) / (R * R);
    return std::sqrt(d * d + x * x) - R * u * (T(15) / T(8) - T(5) / T(4) * u + T(3) / T(8) * u * u);
}

// Integral over the view ray of (A + B x)(1/h - K(h)) ds, for s in [s0, s1] (metres along the view ray,
// measured from the closest point), with the beam's squared width added to d^2 so the line never becomes
// infinite (article). Divides by sin(alpha), but goes to the exact parallel limit instead of dividing by
// zero (DVE choice): when the x span is tiny the integrand is constant across it.
template <class T> T correction_along_view(T d, T width, T sinAlpha, T s0, T s1, T A, T B, T R) noexcept {
    const T dd = std::sqrt(d * d + width * width);
    if (dd >= R || s1 <= s0) return T(0);
    const T xLimit = std::sqrt(R * R - dd * dd);
    const T sa = std::max(sinAlpha, T(0));
    const T x0 = std::clamp(s0 * sa, -xLimit, xLimit), x1 = std::clamp(s1 * sa, -xLimit, xLimit);
    if (x1 <= x0 && sa > T(0)) return T(0);
    if (x1 - x0 < T(1e-4) * R) { // parallel limit: (A + B xm)(1/h - K)(xm) times the length in s
        const T xm = T(0.5) * (x0 + x1), h = std::sqrt(dd * dd + xm * xm);
        const T ds = sa > T(0) ? (x1 - x0) / sa : (s1 - s0);
        return (A + B * xm) * (T(1) / h - kernel(h, R)) * ds;
    }
    const T f0 = correction_f0(x1, dd, R) - correction_f0(x0, dd, R);
    const T f1 = correction_f1(x1, dd, R) - correction_f1(x0, dd, R);
    return (A * f0 + B * f1) / sa;
}

// --- The beam itself ------------------------------------------------------------------------------------
// Abramowitz-Stegun 7.1.26 erf, |error| < 1.5e-7: the HLSL twin uses the same so CPU and GPU agree.
template <class T> T erf_as(T x) noexcept {
    const T s = x < T(0) ? T(-1) : T(1), a = std::abs(x), t = T(1) / (T(1) + T(0.3275911) * a);
    const T y = T(1) - (((((T(1.061405429) * t - T(1.453152027)) * t) + T(1.421413741)) * t - T(0.284496736)) * t + T(0.254829592)) * t * std::exp(-a * a);
    return s * y;
}

// Integral over s in [s0, s1] of the beam's cross-section density e^{-(d^2+x^2)/2w^2}/(2 pi w^2), x = s sin(alpha):
//   e^{-d^2/2w^2} / (sqrt(2 pi) w sin(alpha)) * 1/2 [erf(x1/sqrt2 w) - erf(x0/sqrt2 w)]          (article)
// with the parallel limit e^{-d^2/2w^2}/(2 pi w^2) (s1 - s0) when sin(alpha) (s1 - s0) << w (DVE choice).
// Multiply by sigma_s * Phi * T * phase to get radiance; the article's 1/(4 pi) is the isotropic phase.
template <class T> T beam_crossing(T d, T width, T sinAlpha, T s0, T s1) noexcept {
    if (s1 <= s0) return T(0);
    const T w = width, across = std::exp(-(d * d) / (T(2) * w * w));
    const T sa = std::max(sinAlpha, T(0));
    if (sa * (s1 - s0) < T(1e-3) * w) return across / (T(2) * T(kPi) * w * w) * (s1 - s0);
    const T k = T(1) / (std::sqrt(T(2)) * w);
    return across / (std::sqrt(T(2) * T(kPi)) * w * sa) * T(0.5) * (erf_as(s1 * sa * k) - erf_as(s0 * sa * k));
}

// Light spread evenly between two neighbouring rays at signed offsets d1 and d2 (measured along the same
// axis; using |d| is wrong by ~20% when the view ray passes between them): the average of the 1D Gaussian
// over [d2, d1]. Symmetric in d1, d2, so the article's "d1 - d2" sign does not matter, but d1 == d2 is 0/0:
// fall back to the plain Gaussian (DVE choice). Replaces e^{-d^2/2w^2}/(sqrt(2 pi) w) in beam_crossing.
template <class T> T ribbon_profile(T d1, T d2, T width) noexcept {
    const T span = d1 - d2;
    if (std::abs(span) < T(1e-3) * width) {
        const T m = T(0.5) * (d1 + d2);
        return std::exp(-(m * m) / (T(2) * width * width)) / (std::sqrt(T(2) * T(kPi)) * width);
    }
    const T k = T(1) / (std::sqrt(T(2)) * width);
    return T(0.5) * (erf_as(d1 * k) - erf_as(d2 * k)) / span;
}

// Angle a finite segment [0, L] subtends at a point at perpendicular distance h whose foot is at z:
// integral of dt / (h^2 + (t - z)^2) = theta / h  (article). pi for an infinite line.
template <class T> T subtended(T h, T z, T L) noexcept {
    return std::atan2(L - z, h) + std::atan2(z, h);
}

// Simpson's 3/8 over one 3-interval panel: exact for cubics (article's grid integral).
template <class T> T simpson38(T delta, T f0, T f1, T f2, T f3) noexcept {
    return T(3) * delta / T(8) * (f0 + T(3) * f1 + T(3) * f2 + f3);
}

// --- Geometry of a view ray against a beam segment -----------------------------------------------------
struct Vec3 { double x{}, y{}, z{}; };
inline Vec3 operator-(Vec3 a, Vec3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator+(Vec3 a, Vec3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator*(Vec3 a, double s) noexcept { return {a.x * s, a.y * s, a.z * s}; }
inline double dot(Vec3 a, Vec3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) noexcept { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double length(Vec3 a) noexcept { return std::sqrt(dot(a, a)); }

struct ViewBeam {
    double d{};        // closest distance between the two lines (signed along cross(view, beam))
    double sinAlpha{}; // sine of the angle between them
    double cosAlpha{}; // cosine (beam parameter t advances by cosAlpha per metre of view ray)
    double sClosest{}; // distance along the view ray of its closest point
    double tClosest{}; // distance along the beam (from its start) of its closest point
};
// view: origin o, unit direction v. beam: start a, unit direction b. Parallel lines get sinAlpha 0 and the
// closest point of the view ray to the beam start.
inline ViewBeam view_beam(Vec3 o, Vec3 v, Vec3 a, Vec3 b) noexcept {
    ViewBeam r;
    const Vec3 n = cross(v, b), w0 = o - a;
    const double nn = dot(n, n), c = dot(v, b);
    r.cosAlpha = c;
    r.sinAlpha = std::sqrt(nn);
    if (nn < 1e-12) {
        r.tClosest = dot(w0, b);
        r.sClosest = 0.0;
        r.d = length(w0 - b * r.tClosest);
        return r;
    }
    const double inv = 1.0 / nn, vw = dot(v, w0), bw = dot(b, w0);
    r.sClosest = (c * bw - vw) * inv;
    r.tClosest = (bw - c * vw) * inv;
    r.d = dot(w0, n) / r.sinAlpha;
    return r;
}

} // namespace dve::r3v
