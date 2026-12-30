#include "dve/ppf_contact_solver.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace dve {
namespace {

struct Vec3d {
    double x{}, y{}, z{};
};

constexpr Vec3d to_d(const Float3& v) noexcept { return {v.x, v.y, v.z}; }
constexpr Float3 to_f(const Vec3d& v) noexcept {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}
constexpr Vec3d operator+(const Vec3d& a, const Vec3d& b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Vec3d operator-(const Vec3d& a, const Vec3d& b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Vec3d operator*(double s, const Vec3d& v) noexcept { return {s * v.x, s * v.y, s * v.z}; }
constexpr double dot(const Vec3d& a, const Vec3d& b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr double norm_sq(const Vec3d& v) noexcept { return dot(v, v); }

Float3 safe_unit(const Vec3d& v) noexcept {
    const double lenSq = norm_sq(v);
    if (!(lenSq > 1.0e-24)) return {0.0F, 1.0F, 0.0F};
    const double inv = 1.0 / std::sqrt(lenSq);
    return to_f(inv * v);
}

std::array<double, 2> point_edge_coeff_raw(const Vec3d& p, const Vec3d& e0, const Vec3d& e1) noexcept {
    const Vec3d r = e1 - e0;
    const double d = norm_sq(r);
    if (d > 0.0) {
        const double t = dot(r, p - e0) / d;
        return {1.0 - t, t};
    }
    return {0.5, 0.5};
}

std::array<double, 2> point_edge_coeff_clamped(const Vec3d& p, const Vec3d& e0, const Vec3d& e1) noexcept {
    const auto c = point_edge_coeff_raw(p, e0, e1);
    if (c[0] >= 0.0 && c[0] <= 1.0) return c;
    return c[0] > 1.0 ? std::array<double, 2>{1.0, 0.0} : std::array<double, 2>{0.0, 1.0};
}

std::array<double, 3> point_triangle_coeff_raw(const Vec3d& p,
                                               const Vec3d& t0,
                                               const Vec3d& t1,
                                               const Vec3d& t2) noexcept {
    const Vec3d r0 = t1 - t0;
    const Vec3d r1 = t2 - t0;
    const Vec3d rhs = p - t0;
    const double a00 = dot(r0, r0);
    const double a01 = dot(r0, r1);
    const double a11 = dot(r1, r1);
    const double b0 = dot(r0, rhs);
    const double b1 = dot(r1, rhs);
    const double det = a00 * a11 - a01 * a01;
    if (std::abs(det) > 1.0e-24) {
        const double u = (a11 * b0 - a01 * b1) / det;
        const double v = (-a01 * b0 + a00 * b1) / det;
        return {1.0 - u - v, u, v};
    }
    const double len0 = norm_sq(t1 - t0);
    const double len1 = norm_sq(t2 - t1);
    const double len2 = norm_sq(t0 - t2);
    if (len0 >= len1 && len0 >= len2) {
        const auto w = point_edge_coeff_raw(p, t0, t1);
        return {w[0], w[1], 0.0};
    }
    if (len1 >= len2) {
        const auto w = point_edge_coeff_raw(p, t1, t2);
        return {0.0, w[0], w[1]};
    }
    const auto w = point_edge_coeff_raw(p, t2, t0);
    return {w[1], 0.0, w[0]};
}

std::array<double, 3> point_triangle_coeff_clamped(const Vec3d& p,
                                                   const Vec3d& t0,
                                                   const Vec3d& t1,
                                                   const Vec3d& t2) noexcept {
    const auto c = point_triangle_coeff_raw(p, t0, t1, t2);
    if (c[0] >= 0.0 && c[1] >= 0.0 && c[2] >= 0.0 &&
        c[0] <= 1.0 && c[1] <= 1.0 && c[2] <= 1.0) {
        return c;
    }
    if (c[0] < 0.0) {
        const auto e = point_edge_coeff_clamped(p, t1, t2);
        return {0.0, e[0], e[1]};
    }
    if (c[1] < 0.0) {
        const auto e = point_edge_coeff_clamped(p, t0, t2);
        return {e[0], 0.0, e[1]};
    }
    const auto e = point_edge_coeff_clamped(p, t0, t1);
    return {e[0], e[1], 0.0};
}

std::array<double, 4> edge_edge_coeff_raw(const Vec3d& ea0, const Vec3d& ea1,
                                          const Vec3d& eb0, const Vec3d& eb1) noexcept {
    const Vec3d r0 = ea1 - ea0;
    const Vec3d r1 = eb1 - eb0;
    const Vec3d negR1 = -1.0 * r1;
    const Vec3d rhs = eb0 - ea0;
    const double a00 = dot(r0, r0);
    const double a01 = dot(r0, negR1);
    const double a11 = dot(negR1, negR1);
    const double b0 = dot(r0, rhs);
    const double b1 = dot(negR1, rhs);
    const double det = a00 * a11 - a01 * a01;

    const auto cInit = point_edge_coeff_raw(ea0, eb0, eb1);
    std::array<double, 4> result{1.0, 0.0, cInit[0], cInit[1]};
    const Vec3d pbInit = cInit[0] * eb0 + cInit[1] * eb1;
    double minDist = norm_sq(ea0 - pbInit);

    if (std::abs(det) > 1.0e-24) {
        const double x0 = (a11 * b0 - a01 * b1) / det;
        const double x1 = (-a01 * b0 + a00 * b1) / det;
        const std::array<double, 4> direct{1.0 - x0, x0, 1.0 - x1, x1};
        const Vec3d pa = direct[0] * ea0 + direct[1] * ea1;
        const Vec3d pb = direct[2] * eb0 + direct[3] * eb1;
        const double d = norm_sq(pa - pb);
        if (d < minDist) result = direct;
    }

    double u = result[1];
    double v = result[3];
    const Vec3d q0 = eb0 - ea0;
    const Vec3d q1 = eb1 - ea0;
    const Vec3d p0 = ea0 - eb0;
    const Vec3d p1 = ea1 - eb0;
    for (int k = 0; k < 4; ++k) {
        const auto w1 = point_edge_coeff_raw(v * r1, p0, p1);
        u = w1[1];
        const auto w0 = point_edge_coeff_raw(u * r0, q0, q1);
        v = w0[1];
    }
    return {1.0 - u, u, 1.0 - v, v};
}

std::array<double, 4> edge_edge_coeff_clamped(const Vec3d& ea0, const Vec3d& ea1,
                                              const Vec3d& eb0, const Vec3d& eb1) noexcept {
    const auto c = edge_edge_coeff_raw(ea0, ea1, eb0, eb1);
    if (c[0] >= 0.0 && c[1] >= 0.0 && c[2] >= 0.0 && c[3] >= 0.0 &&
        c[0] <= 1.0 && c[1] <= 1.0 && c[2] <= 1.0 && c[3] <= 1.0) {
        return c;
    }
    const auto c1 = point_edge_coeff_clamped(ea0, eb0, eb1);
    const auto c2 = point_edge_coeff_clamped(ea1, eb0, eb1);
    const auto c3 = point_edge_coeff_clamped(eb0, ea0, ea1);
    const auto c4 = point_edge_coeff_clamped(eb1, ea0, ea1);
    const std::array<std::array<double, 4>, 4> candidates{{
        {1.0, 0.0, c1[0], c1[1]},
        {0.0, 1.0, c2[0], c2[1]},
        {c3[0], c3[1], 1.0, 0.0},
        {c4[0], c4[1], 0.0, 1.0},
    }};
    const Vec3d cog = 0.25 * (ea0 + ea1 + eb0 + eb1);
    const Vec3d la0 = ea0 - cog, la1 = ea1 - cog, lb0 = eb0 - cog, lb1 = eb1 - cog;
    std::size_t best = 0U;
    double bestDist = std::numeric_limits<double>::max();
    for (std::size_t i = 0U; i < candidates.size(); ++i) {
        const auto& w = candidates[i];
        const Vec3d x0 = w[0] * la0 + w[1] * la1;
        const Vec3d x1 = w[2] * lb0 + w[3] * lb1;
        const double d = norm_sq(x1 - x0);
        if (d < bestDist) {
            bestDist = d;
            best = i;
        }
    }
    return candidates[best];
}

template <std::size_t N>
void centerize(std::array<Vec3d, N>& x) noexcept {
    Vec3d mean{};
    const double invN = 1.0 / static_cast<double>(N);
    for (const auto& p : x) mean = mean + invN * p;
    for (auto& p : x) p = p - mean;
}

template <std::size_t N>
double max_relative_speed(const std::array<Vec3d, N>& dx) noexcept {
    double maxSq = 0.0;
    for (std::size_t i = 0U; i < N; ++i) {
        for (std::size_t j = i + 1U; j < N; ++j) {
            maxSq = std::max(maxSq, norm_sq(dx[i] - dx[j]));
        }
    }
    return std::sqrt(maxSq);
}

template <std::size_t N, class SqDistFn>
float run_accd(std::array<Vec3d, N> x0,
               std::array<Vec3d, N> dx,
               SqDistFn&& sqDistFn,
               float offset,
               const PpfCcdParams& params) noexcept {
    const double maxT = std::max(0.0, static_cast<double>(params.lineSearchMaxT));
    if (maxT <= 0.0) return 0.0F;
    centerize(x0);
    centerize(dx);
    const double uMax = max_relative_speed(dx);
    if (!(uMax > 1.0e-12)) return static_cast<float>(maxT);

    const double off = std::max(0.0, static_cast<double>(offset));
    const double d0 = std::sqrt(std::max(0.0, sqDistFn(x0)));
    if (d0 <= off) return 0.0F;

    const double reduction = std::clamp(static_cast<double>(params.reduction), 1.0e-3, 0.9);
    const double eps = reduction * (d0 - off);
    const double target = eps + off;
    const double epsSq = eps * eps;
    const double invUMax = 1.0 / uMax;

    double toi = 0.0;
    const std::uint32_t maxIter = std::clamp(params.maxIterations, 1U, 512U);
    for (std::uint32_t k = 0U; k < maxIter; ++k) {
        std::array<Vec3d, N> xt{};
        for (std::size_t i = 0U; i < N; ++i) xt[i] = x0[i] + toi * dx[i];
        const double d2 = std::max(0.0, sqDistFn(xt));
        const double d = std::sqrt(d2);
        const double denom = d + target;
        const double dMinusTarget = denom > 0.0 ? (d2 - target * target) / denom : 0.0;
        if ((maxT - toi) * uMax < dMinusTarget - eps) {
            toi = maxT;
            break;
        }
        if (toi > 0.0 && dMinusTarget * dMinusTarget < epsSq) {
            break;
        }
        const double next = toi + dMinusTarget * invUMax;
        if (!(next > toi)) break;
        toi = next;
        if (toi >= maxT) {
            toi = maxT;
            break;
        }
    }
    return static_cast<float>(std::clamp(toi, 0.0, maxT));
}

bool aabb_overlap(const Float3& minA, const Float3& maxA,
                  const Float3& minB, const Float3& maxB) noexcept {
    return minA.x <= maxB.x && maxA.x >= minB.x &&
           minA.y <= maxB.y && maxA.y >= minB.y &&
           minA.z <= maxB.z && maxA.z >= minB.z;
}

} // namespace

PpfBarrierEval ppf_evaluate_barrier(PpfBarrierKind kind,
                                    float gap,
                                    float ghat,
                                    float offset) noexcept {
    if (!std::isfinite(gap) || !std::isfinite(ghat) || !std::isfinite(offset) || ghat <= 0.0F) {
        return {};
    }
    const float g = gap - offset;
    switch (kind) {
    case PpfBarrierKind::Cubic: {
        const float y = g - ghat;
        if (y >= 0.0F) return {};
        return {
            -2.0F * (y * y * y) / (3.0F * ghat),
            -2.0F * (y * y) / ghat,
            4.0F * (1.0F - g / ghat),
        };
    }
    case PpfBarrierKind::Quadratic: {
        const float y = ghat - g;
        if (y <= 0.0F) return {};
        return {y * y, -2.0F * y, 2.0F};
    }
    case PpfBarrierKind::Logarithm: {
        if (g >= ghat) return {};
        if (g <= 0.0F) {
            const float inf = std::numeric_limits<float>::infinity();
            return {inf, -inf, inf};
        }
        const float ratio = g / ghat;
        const float logRatio = std::log(ratio);
        const float diff = g - ghat;
        return {
            -(diff * diff) * logRatio,
            (ghat - g) * (2.0F * g * logRatio + diff) / g,
            -2.0F * logRatio + ghat * (ghat + 2.0F * g) / (g * g) - 3.0F,
        };
    }
    }
    return {};
}

PpfClosestResult ppf_point_edge_closest(const Float3& p,
                                        const Float3& e0,
                                        const Float3& e1) noexcept {
    const Vec3d pd = to_d(p), a = to_d(e0), b = to_d(e1);
    const auto w = point_edge_coeff_clamped(pd, a, b);
    const Vec3d q = w[0] * a + w[1] * b;
    const Vec3d diff = pd - q;
    const double sq = std::max(0.0, norm_sq(diff));
    PpfClosestResult res{};
    res.squaredDistance = static_cast<float>(sq);
    res.distance = static_cast<float>(std::sqrt(sq));
    res.pointA = p;
    res.pointB = to_f(q);
    res.normal = safe_unit(diff);
    res.weights = {static_cast<float>(w[0]), static_cast<float>(w[1]), 0.0F, 0.0F};
    return res;
}

PpfClosestResult ppf_point_triangle_closest(const Float3& p,
                                            const Float3& t0,
                                            const Float3& t1,
                                            const Float3& t2) noexcept {
    const Vec3d pd = to_d(p), a = to_d(t0), b = to_d(t1), c = to_d(t2);
    const auto w = point_triangle_coeff_clamped(pd, a, b, c);
    const Vec3d q = w[0] * a + w[1] * b + w[2] * c;
    const Vec3d diff = pd - q;
    const double sq = std::max(0.0, norm_sq(diff));
    PpfClosestResult res{};
    res.squaredDistance = static_cast<float>(sq);
    res.distance = static_cast<float>(std::sqrt(sq));
    res.pointA = p;
    res.pointB = to_f(q);
    res.normal = safe_unit(diff);
    res.weights = {static_cast<float>(w[0]), static_cast<float>(w[1]), static_cast<float>(w[2]), 0.0F};
    return res;
}

PpfClosestResult ppf_edge_edge_closest(const Float3& ea0,
                                       const Float3& ea1,
                                       const Float3& eb0,
                                       const Float3& eb1) noexcept {
    const Vec3d a0 = to_d(ea0), a1 = to_d(ea1), b0 = to_d(eb0), b1 = to_d(eb1);
    const auto w = edge_edge_coeff_clamped(a0, a1, b0, b1);
    const Vec3d pa = w[0] * a0 + w[1] * a1;
    const Vec3d pb = w[2] * b0 + w[3] * b1;
    const Vec3d diff = pa - pb;
    const double sq = std::max(0.0, norm_sq(diff));
    PpfClosestResult res{};
    res.squaredDistance = static_cast<float>(sq);
    res.distance = static_cast<float>(std::sqrt(sq));
    res.pointA = to_f(pa);
    res.pointB = to_f(pb);
    res.normal = safe_unit(diff);
    res.weights = {static_cast<float>(w[0]), static_cast<float>(w[1]),
                   static_cast<float>(w[2]), static_cast<float>(w[3])};
    return res;
}

float ppf_point_edge_ccd(const Float3& p0, const Float3& p1,
                         const Float3& e00, const Float3& e01,
                         const Float3& e10, const Float3& e11,
                         float offset,
                         const PpfCcdParams& params) noexcept {
    const std::array<Vec3d, 3> x0{to_d(p0), to_d(e00), to_d(e01)};
    const std::array<Vec3d, 3> dx{to_d(p1) - x0[0], to_d(e10) - x0[1], to_d(e11) - x0[2]};
    return run_accd(x0, dx, [](const std::array<Vec3d, 3>& x) noexcept {
        const auto w = point_edge_coeff_clamped(x[0], x[1], x[2]);
        const Vec3d q = w[0] * x[1] + w[1] * x[2];
        return norm_sq(x[0] - q);
    }, offset, params);
}

float ppf_point_triangle_ccd(const Float3& p0, const Float3& p1,
                             const Float3& t00, const Float3& t01, const Float3& t02,
                             const Float3& t10, const Float3& t11, const Float3& t12,
                             float offset,
                             const PpfCcdParams& params) noexcept {
    const std::array<Vec3d, 4> x0{to_d(p0), to_d(t00), to_d(t01), to_d(t02)};
    const std::array<Vec3d, 4> dx{
        to_d(p1) - x0[0], to_d(t10) - x0[1], to_d(t11) - x0[2], to_d(t12) - x0[3]};
    return run_accd(x0, dx, [](const std::array<Vec3d, 4>& x) noexcept {
        const auto w = point_triangle_coeff_clamped(x[0], x[1], x[2], x[3]);
        const Vec3d q = w[0] * x[1] + w[1] * x[2] + w[2] * x[3];
        return norm_sq(x[0] - q);
    }, offset, params);
}

float ppf_edge_edge_ccd(const Float3& ea00, const Float3& ea01,
                        const Float3& eb00, const Float3& eb01,
                        const Float3& ea10, const Float3& ea11,
                        const Float3& eb10, const Float3& eb11,
                        float offset,
                        const PpfCcdParams& params) noexcept {
    const std::array<Vec3d, 4> x0{to_d(ea00), to_d(ea01), to_d(eb00), to_d(eb01)};
    const std::array<Vec3d, 4> dx{
        to_d(ea10) - x0[0], to_d(ea11) - x0[1], to_d(eb10) - x0[2], to_d(eb11) - x0[3]};
    return run_accd(x0, dx, [](const std::array<Vec3d, 4>& x) noexcept {
        const auto w = edge_edge_coeff_clamped(x[0], x[1], x[2], x[3]);
        const Vec3d pa = w[0] * x[0] + w[1] * x[1];
        const Vec3d pb = w[2] * x[2] + w[3] * x[3];
        return norm_sq(pa - pb);
    }, offset, params);
}

PpfFrictionResponse ppf_friction_response(const Float3& contactForce,
                                          const Float3& relativeDisplacement,
                                          const Float3& normal,
                                          float mu,
                                          float minDx) noexcept {
    PpfFrictionResponse out{};
    const Float3 n = safe_unit(to_d(normal));
    const float contact = -(n.x * contactForce.x + n.y * contactForce.y + n.z * contactForce.z);
    out.normalForce = contact;
    if (!std::isfinite(mu) || !(mu > 0.0F) || !(contact > 0.0F)) return out;

    const float eps = std::max(std::isfinite(minDx) ? minDx : 1.0e-4F, 1.0e-7F);
    // P = I - n * n^T
    const std::array<float, 9> P{
        1.0F - n.x * n.x, -n.x * n.y,       -n.x * n.z,
        -n.y * n.x,       1.0F - n.y * n.y, -n.y * n.z,
        -n.z * n.x,       -n.z * n.y,       1.0F - n.z * n.z,
    };
    const Float3 tDx{
        P[0] * relativeDisplacement.x + P[1] * relativeDisplacement.y + P[2] * relativeDisplacement.z,
        P[3] * relativeDisplacement.x + P[4] * relativeDisplacement.y + P[5] * relativeDisplacement.z,
        P[6] * relativeDisplacement.x + P[7] * relativeDisplacement.y + P[8] * relativeDisplacement.z,
    };
    const float tanNorm = std::sqrt(tDx.x * tDx.x + tDx.y * tDx.y + tDx.z * tDx.z);
    out.lambda = (mu * contact) / std::max(eps, tanNorm);
    out.gradient = {out.lambda * tDx.x, out.lambda * tDx.y, out.lambda * tDx.z};
    for (std::size_t i = 0U; i < 9U; ++i) out.hessian[i] = out.lambda * P[i];
    return out;
}

PpfContactStepStats ppf_resolve_mesh_contacts(
    std::span<const Float3> previousPositions,
    std::span<Float3> candidatePositions,
    std::span<const float> inverseMasses,
    std::span<const std::array<std::uint32_t, 3>> triangles,
    float deltaSeconds,
    const PpfContactSolverSettings& settings) {
    PpfContactStepStats stats{};
    const std::size_t nVerts = previousPositions.size();
    if (nVerts == 0U || candidatePositions.size() != nVerts || inverseMasses.size() != nVerts ||
        triangles.empty() || !std::isfinite(deltaSeconds) || !(deltaSeconds > 0.0F)) {
        return stats;
    }

    const float pad = std::max(0.0F, settings.contactGap + settings.contactOffset);
    std::vector<Float3> triMin(triangles.size()), triMax(triangles.size());
    for (std::size_t ti = 0U; ti < triangles.size(); ++ti) {
        const auto& tri = triangles[ti];
        if (tri[0] >= nVerts || tri[1] >= nVerts || tri[2] >= nVerts) continue;
        Float3 mn{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                  std::numeric_limits<float>::max()};
        Float3 mx{-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(),
                  -std::numeric_limits<float>::max()};
        for (std::uint32_t vi : tri) {
            for (const Float3& p : {previousPositions[vi], candidatePositions[vi]}) {
                mn.x = std::min(mn.x, p.x); mn.y = std::min(mn.y, p.y); mn.z = std::min(mn.z, p.z);
                mx.x = std::max(mx.x, p.x); mx.y = std::max(mx.y, p.y); mx.z = std::max(mx.z, p.z);
            }
        }
        triMin[ti] = {mn.x - pad, mn.y - pad, mn.z - pad};
        triMax[ti] = {mx.x + pad, mx.y + pad, mx.z + pad};
    }

    // 1. Global conservative ACCD step clamp across all non-incident vertex-triangle pairs.
    float minToi = std::max(0.0F, settings.ccd.lineSearchMaxT);
    for (std::size_t vi = 0U; vi < nVerts; ++vi) {
        const Float3& p0 = previousPositions[vi];
        const Float3& p1 = candidatePositions[vi];
        const Float3 vMin{std::min(p0.x, p1.x) - pad, std::min(p0.y, p1.y) - pad, std::min(p0.z, p1.z) - pad};
        const Float3 vMax{std::max(p0.x, p1.x) + pad, std::max(p0.y, p1.y) + pad, std::max(p0.z, p1.z) + pad};
        for (std::size_t ti = 0U; ti < triangles.size(); ++ti) {
            const auto& tri = triangles[ti];
            if (tri[0] >= nVerts || tri[1] >= nVerts || tri[2] >= nVerts) continue;
            if (tri[0] == vi || tri[1] == vi || tri[2] == vi) continue;
            if (inverseMasses[vi] <= 0.0F && inverseMasses[tri[0]] <= 0.0F &&
                inverseMasses[tri[1]] <= 0.0F && inverseMasses[tri[2]] <= 0.0F) {
                continue;
            }
            if (!aabb_overlap(vMin, vMax, triMin[ti], triMax[ti])) continue;
            const float toi = ppf_point_triangle_ccd(
                p0, p1,
                previousPositions[tri[0]], previousPositions[tri[1]], previousPositions[tri[2]],
                candidatePositions[tri[0]], candidatePositions[tri[1]], candidatePositions[tri[2]],
                settings.contactOffset, settings.ccd);
            minToi = std::min(minToi, toi);
        }
    }
    stats.minTimeOfImpact = minToi;
    // Clamp only on an actual hit inside the searched range: when no pair
    // hits, minToi stays at lineSearchMaxT, which may be < 1 and must not
    // scale every dynamic displacement.
    if (minToi < std::min(1.0F, std::max(0.0F, settings.ccd.lineSearchMaxT))) {
        const float alpha = std::clamp(minToi * std::clamp(settings.ccdSafetyScale, 0.1F, 1.0F), 0.0F, 1.0F);
        for (std::size_t vi = 0U; vi < nVerts; ++vi) {
            if (inverseMasses[vi] <= 0.0F) continue;
            candidatePositions[vi] = {
                previousPositions[vi].x + alpha * (candidatePositions[vi].x - previousPositions[vi].x),
                previousPositions[vi].y + alpha * (candidatePositions[vi].y - previousPositions[vi].y),
                previousPositions[vi].z + alpha * (candidatePositions[vi].z - previousPositions[vi].z),
            };
        }
    }

    // 2. Barrier repulsion + regularized Coulomb friction correction.
    std::vector<Float3> corr(nVerts, Float3{0.0F, 0.0F, 0.0F});
    const float dt2 = deltaSeconds * deltaSeconds;
    const float activeDist = settings.contactGap + settings.contactOffset;
    for (std::size_t vi = 0U; vi < nVerts; ++vi) {
        const Float3& p = candidatePositions[vi];
        const Float3 vMin{p.x - pad, p.y - pad, p.z - pad};
        const Float3 vMax{p.x + pad, p.y + pad, p.z + pad};
        for (std::size_t ti = 0U; ti < triangles.size(); ++ti) {
            const auto& tri = triangles[ti];
            if (tri[0] >= nVerts || tri[1] >= nVerts || tri[2] >= nVerts) continue;
            if (tri[0] == vi || tri[1] == vi || tri[2] == vi) continue;
            if (!aabb_overlap(vMin, vMax, triMin[ti], triMax[ti])) continue;
            const auto closest = ppf_point_triangle_closest(
                p, candidatePositions[tri[0]], candidatePositions[tri[1]], candidatePositions[tri[2]]);
            if (closest.distance >= activeDist) continue;
            const auto b = ppf_evaluate_barrier(
                settings.barrier, closest.distance, settings.contactGap, settings.contactOffset);
            if (!(b.energy > 0.0F) || !std::isfinite(b.gradient)) continue;
            ++stats.activePointTriangleContacts;
            stats.totalBarrierEnergy += settings.stiffness * b.energy;

            const float w0 = closest.weights[0], w1 = closest.weights[1], w2 = closest.weights[2];
            const float wSum = inverseMasses[vi] +
                               w0 * w0 * inverseMasses[tri[0]] +
                               w1 * w1 * inverseMasses[tri[1]] +
                               w2 * w2 * inverseMasses[tri[2]];
            if (!(wSum > 0.0F)) continue;

            // Barrier gradient is negative (pushes gap upward); compute Newton-damped push.
            const float pushMag = std::min(
                activeDist - closest.distance,
                (settings.stiffness * (-b.gradient) * dt2) /
                    (1.0F + settings.stiffness * std::max(0.0F, b.curvature) * dt2));
            const Float3 n = closest.normal;
            const Float3 contactForce{-settings.stiffness * (-b.gradient) * n.x,
                                      -settings.stiffness * (-b.gradient) * n.y,
                                      -settings.stiffness * (-b.gradient) * n.z};
            // Relative displacement of vertex against triangle's closest point over this step.
            const Float3 dpV{p.x - previousPositions[vi].x,
                             p.y - previousPositions[vi].y,
                             p.z - previousPositions[vi].z};
            const Float3 dpT{
                w0 * (candidatePositions[tri[0]].x - previousPositions[tri[0]].x) +
                    w1 * (candidatePositions[tri[1]].x - previousPositions[tri[1]].x) +
                    w2 * (candidatePositions[tri[2]].x - previousPositions[tri[2]].x),
                w0 * (candidatePositions[tri[0]].y - previousPositions[tri[0]].y) +
                    w1 * (candidatePositions[tri[1]].y - previousPositions[tri[1]].y) +
                    w2 * (candidatePositions[tri[2]].y - previousPositions[tri[2]].y),
                w0 * (candidatePositions[tri[0]].z - previousPositions[tri[0]].z) +
                    w1 * (candidatePositions[tri[1]].z - previousPositions[tri[1]].z) +
                    w2 * (candidatePositions[tri[2]].z - previousPositions[tri[2]].z),
            };
            const Float3 relDx{dpV.x - dpT.x, dpV.y - dpT.y, dpV.z - dpT.z};
            const auto fric = ppf_friction_response(contactForce, relDx, n,
                                                    settings.frictionMu, settings.frictionMinDx);
            // Tangential slip damping capped to not reverse tangential motion.
            const float fricScale = dt2 / (1.0F + fric.lambda * dt2);
            const Float3 impulse{
                (pushMag * n.x - fric.gradient.x * fricScale) / wSum,
                (pushMag * n.y - fric.gradient.y * fricScale) / wSum,
                (pushMag * n.z - fric.gradient.z * fricScale) / wSum,
            };
            corr[vi].x += inverseMasses[vi] * impulse.x;
            corr[vi].y += inverseMasses[vi] * impulse.y;
            corr[vi].z += inverseMasses[vi] * impulse.z;
            const std::array<float, 3> ws{w0, w1, w2};
            for (std::size_t c = 0U; c < 3U; ++c) {
                const std::uint32_t tid = tri[c];
                const float s = ws[c] * inverseMasses[tid];
                corr[tid].x -= s * impulse.x;
                corr[tid].y -= s * impulse.y;
                corr[tid].z -= s * impulse.z;
            }
        }
    }

    for (std::size_t vi = 0U; vi < nVerts; ++vi) {
        if (inverseMasses[vi] <= 0.0F) continue;
        candidatePositions[vi].x += corr[vi].x;
        candidatePositions[vi].y += corr[vi].y;
        candidatePositions[vi].z += corr[vi].z;
    }
    return stats;
}

} // namespace dve
