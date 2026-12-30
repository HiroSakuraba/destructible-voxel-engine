#include "dve/lightweight_rigid_solver.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

namespace dve {
namespace {

constexpr float kEps = 1e-6F;

struct Mat3 {
    // Column-major 3x3: cols[0], cols[1], cols[2]
    Float3 c[3]{{1.0F, 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F}, {0.0F, 0.0F, 1.0F}};
};

[[nodiscard]] Float3 operator+(const Float3& a, const Float3& b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
[[nodiscard]] Float3 operator-(const Float3& a, const Float3& b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
[[nodiscard]] Float3 operator-(const Float3& a) noexcept {
    return {-a.x, -a.y, -a.z};
}
[[nodiscard]] Float3 operator*(const Float3& a, float s) noexcept {
    return {a.x * s, a.y * s, a.z * s};
}
[[nodiscard]] Float3 operator*(float s, const Float3& a) noexcept {
    return {a.x * s, a.y * s, a.z * s};
}

[[nodiscard]] float dot(const Float3& a, const Float3& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

[[nodiscard]] Float3 cross(const Float3& a, const Float3& b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

[[nodiscard]] float length_sq(const Float3& v) noexcept { return dot(v, v); }
[[nodiscard]] float length(const Float3& v) noexcept { return std::sqrt(std::max(length_sq(v), 0.0F)); }

[[nodiscard]] Float3 normalize_or(const Float3& v, const Float3& fallback) noexcept {
    const float len = length(v);
    if (!std::isfinite(len) || len <= kEps) return fallback;
    const float inv = 1.0F / len;
    return {v.x * inv, v.y * inv, v.z * inv};
}

[[nodiscard]] Quaternion normalize_quat(const Quaternion& q) noexcept {
    const float n2 = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    if (!std::isfinite(n2) || n2 <= 1e-12F) {
        return {0.0F, 0.0F, 0.0F, 1.0F};
    }
    const float inv = 1.0F / std::sqrt(n2);
    return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}

[[nodiscard]] float finite_or(float v, float fallback) noexcept {
    return std::isfinite(v) ? v : fallback;
}
[[nodiscard]] Float3 finite3_or(const Float3& v, const Float3& fallback) noexcept {
    return {finite_or(v.x, fallback.x), finite_or(v.y, fallback.y), finite_or(v.z, fallback.z)};
}

[[nodiscard]] Float3 quat_rotate(const Quaternion& q, const Float3& v) noexcept {
    const Float3 qv{q.x, q.y, q.z};
    const Float3 t = 2.0F * cross(qv, v);
    return v + q.w * t + cross(qv, t);
}

[[nodiscard]] Float3 quat_inv_rotate(const Quaternion& q, const Float3& v) noexcept {
    const Quaternion conj{-q.x, -q.y, -q.z, q.w};
    return quat_rotate(conj, v);
}

[[nodiscard]] Mat3 mat3_from_quat(const Quaternion& q) noexcept {
    const float xx = q.x * q.x;
    const float yy = q.y * q.y;
    const float zz = q.z * q.z;
    const float xy = q.x * q.y;
    const float xz = q.x * q.z;
    const float yz = q.y * q.z;
    const float wx = q.w * q.x;
    const float wy = q.w * q.y;
    const float wz = q.w * q.z;
    Mat3 m{};
    m.c[0] = {1.0F - 2.0F * (yy + zz), 2.0F * (xy + wz), 2.0F * (xz - wy)};
    m.c[1] = {2.0F * (xy - wz), 1.0F - 2.0F * (xx + zz), 2.0F * (yz + wx)};
    m.c[2] = {2.0F * (xz + wy), 2.0F * (yz - wx), 1.0F - 2.0F * (xx + yy)};
    return m;
}

[[nodiscard]] Float3 mat3_mul(const Mat3& m, const Float3& v) noexcept {
    return m.c[0] * v.x + m.c[1] * v.y + m.c[2] * v.z;
}

[[nodiscard]] Mat3 compute_world_inv_inertia(const RigidBodyState& b) noexcept {
    Mat3 out{};
    out.c[0] = {0.0F, 0.0F, 0.0F};
    out.c[1] = {0.0F, 0.0F, 0.0F};
    out.c[2] = {0.0F, 0.0F, 0.0F};
    if (b.is_static()) return out;
    const Mat3 R = mat3_from_quat(b.orientation);
    // R * diag(invInertiaLocal) * R^T
    const Float3 d = b.invInertiaLocal;
    for (int col = 0; col < 3; ++col) {
        const float r0 = col == 0 ? R.c[0].x : (col == 1 ? R.c[0].y : R.c[0].z);
        const float r1 = col == 0 ? R.c[1].x : (col == 1 ? R.c[1].y : R.c[1].z);
        const float r2 = col == 0 ? R.c[2].x : (col == 1 ? R.c[2].y : R.c[2].z);
        out.c[col] = R.c[0] * (d.x * r0) + R.c[1] * (d.y * r1) + R.c[2] * (d.z * r2);
    }
    return out;
}

void build_tangent_basis(const Float3& n, Float3& t0, Float3& t1) noexcept {
    // Pick axis least aligned with n for an unconditionally stable basis.
    const Float3 ref = (std::abs(n.x) < 0.7F) ? Float3{1.0F, 0.0F, 0.0F} : Float3{0.0F, 1.0F, 0.0F};
    t0 = normalize_or(cross(n, ref), Float3{1.0F, 0.0F, 0.0F});
    t1 = normalize_or(cross(n, t0), Float3{0.0F, 0.0F, 1.0F});
}

[[nodiscard]] std::uint64_t pair_key(std::uint32_t a, std::uint32_t b) noexcept {
    const std::uint32_t lo = std::min(a, b);
    const std::uint32_t hi = std::max(a, b);
    return (static_cast<std::uint64_t>(lo) << 32U) | static_cast<std::uint64_t>(hi);
}

struct Aabb {
    Float3 min{};
    Float3 max{};
};

[[nodiscard]] Aabb compute_aabb(const RigidBodyState& b) noexcept {
    if (b.shape.type == RigidShapeType::Sphere) {
        const float r = b.shape.radius;
        return {{b.position.x - r, b.position.y - r, b.position.z - r},
                {b.position.x + r, b.position.y + r, b.position.z + r}};
    }
    if (b.shape.type == RigidShapeType::Box) {
        const Mat3 R = mat3_from_quat(b.orientation);
        const Float3 h = b.shape.halfExtents;
        const Float3 ext{
            std::abs(R.c[0].x) * h.x + std::abs(R.c[1].x) * h.y + std::abs(R.c[2].x) * h.z,
            std::abs(R.c[0].y) * h.x + std::abs(R.c[1].y) * h.y + std::abs(R.c[2].y) * h.z,
            std::abs(R.c[0].z) * h.x + std::abs(R.c[1].z) * h.y + std::abs(R.c[2].z) * h.z,
        };
        return {b.position - ext, b.position + ext};
    }
    const float inf = 1e18F;
    return {{-inf, -inf, -inf}, {inf, inf, inf}};
}

[[nodiscard]] bool aabb_overlap(const Aabb& a, const Aabb& b) noexcept {
    return a.min.x <= b.max.x && a.max.x >= b.min.x &&
           a.min.y <= b.max.y && a.max.y >= b.min.y &&
           a.min.z <= b.max.z && a.max.z >= b.min.z;
}

[[nodiscard]] Float3 world_to_local(const RigidBodyState& b, const Float3& worldPt) noexcept {
    return quat_inv_rotate(b.orientation, worldPt - b.position);
}

void push_contact(
    std::vector<RigidContactPoint>& out,
    const RigidBodyState& a,
    const RigidBodyState& b,
    const Float3& worldPt,
    const Float3& normalAtoB,
    float penetration) {
    if (!std::isfinite(penetration) || penetration <= 0.0F) return;
    RigidContactPoint cp{};
    cp.bodyA = a.id;
    cp.bodyB = b.id;
    cp.worldPoint = worldPt;
    cp.localA = world_to_local(a, worldPt);
    cp.localB = world_to_local(b, worldPt);
    cp.normal = normalize_or(normalAtoB, Float3{0.0F, 1.0F, 0.0F});
    cp.penetration = penetration;
    out.push_back(cp);
}

// --- Narrowphase primitives ---

void collide_sphere_sphere(
    const RigidBodyState& a,
    const RigidBodyState& b,
    std::vector<RigidContactPoint>& out) {
    const Float3 d = b.position - a.position;
    const float distSq = length_sq(d);
    const float rSum = a.shape.radius + b.shape.radius;
    if (distSq >= rSum * rSum) return;
    const float dist = std::sqrt(std::max(distSq, 0.0F));
    const Float3 n = (dist > kEps) ? (d * (1.0F / dist)) : Float3{0.0F, 1.0F, 0.0F};
    const float pen = rSum - dist;
    const Float3 pt = a.position + n * (a.shape.radius - 0.5F * pen);
    push_contact(out, a, b, pt, n, pen);
}

void collide_plane_sphere(
    const RigidBodyState& plane,
    const RigidBodyState& sphere,
    bool flipped,
    std::vector<RigidContactPoint>& out) {
    const Float3 pn = normalize_or(plane.shape.planeNormal, Float3{0.0F, 1.0F, 0.0F});
    const float s = dot(pn, sphere.position) - plane.shape.planeDistance;
    const float pen = sphere.shape.radius - s;
    if (pen <= 0.0F) return;
    const Float3 pt = sphere.position - pn * (sphere.shape.radius - 0.5F * pen);
    if (!flipped) {
        push_contact(out, plane, sphere, pt, pn, pen);
    } else {
        push_contact(out, sphere, plane, pt, -pn, pen);
    }
}

void collide_plane_box(
    const RigidBodyState& plane,
    const RigidBodyState& box,
    bool flipped,
    std::vector<RigidContactPoint>& out) {
    const Float3 pn = normalize_or(plane.shape.planeNormal, Float3{0.0F, 1.0F, 0.0F});
    const Mat3 R = mat3_from_quat(box.orientation);
    const Float3 h = box.shape.halfExtents;

    struct CornerHit {
        Float3 pt{};
        float pen{};
    };
    std::array<CornerHit, 8> hits{};
    std::size_t count = 0;

    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sy = -1; sy <= 1; sy += 2) {
            for (int sz = -1; sz <= 1; sz += 2) {
                const Float3 corner = box.position +
                    R.c[0] * (static_cast<float>(sx) * h.x) +
                    R.c[1] * (static_cast<float>(sy) * h.y) +
                    R.c[2] * (static_cast<float>(sz) * h.z);
                const float s = dot(pn, corner) - plane.shape.planeDistance;
                const float pen = -s;
                if (pen > 0.0F) {
                    hits[count++] = {corner + pn * (0.5F * pen), pen};
                }
            }
        }
    }
    if (count == 0) return;
    std::sort(hits.begin(), hits.begin() + static_cast<std::ptrdiff_t>(count),
              [](const CornerHit& x, const CornerHit& y) { return x.pen > y.pen; });
    const std::size_t keep = std::min<std::size_t>(count, 4U);
    for (std::size_t i = 0; i < keep; ++i) {
        if (!flipped) {
            push_contact(out, plane, box, hits[i].pt, pn, hits[i].pen);
        } else {
            push_contact(out, box, plane, hits[i].pt, -pn, hits[i].pen);
        }
    }
}

void collide_box_sphere(
    const RigidBodyState& box,
    const RigidBodyState& sphere,
    bool flipped,
    std::vector<RigidContactPoint>& out) {
    const Float3 localCenter = world_to_local(box, sphere.position);
    const Float3 h = box.shape.halfExtents;
    const Float3 clamped{
        std::clamp(localCenter.x, -h.x, h.x),
        std::clamp(localCenter.y, -h.y, h.y),
        std::clamp(localCenter.z, -h.z, h.z),
    };
    const Float3 diff = localCenter - clamped;
    const float distSq = length_sq(diff);
    const float r = sphere.shape.radius;
    if (distSq >= r * r) return;

    Float3 localNormal{};
    Float3 localPt{};
    float pen = 0.0F;
    if (distSq > 1e-10F) {
        const float dist = std::sqrt(distSq);
        localNormal = diff * (1.0F / dist);
        pen = r - dist;
        localPt = clamped;
    } else {
        // Sphere center is inside box: push out along shallowest face axis.
        const float dx = h.x - std::abs(localCenter.x);
        const float dy = h.y - std::abs(localCenter.y);
        const float dz = h.z - std::abs(localCenter.z);
        if (dx <= dy && dx <= dz) {
            const float sgn = localCenter.x >= 0.0F ? 1.0F : -1.0F;
            localNormal = {sgn, 0.0F, 0.0F};
            localPt = {sgn * h.x, localCenter.y, localCenter.z};
            pen = dx + r;
        } else if (dy <= dz) {
            const float sgn = localCenter.y >= 0.0F ? 1.0F : -1.0F;
            localNormal = {0.0F, sgn, 0.0F};
            localPt = {localCenter.x, sgn * h.y, localCenter.z};
            pen = dy + r;
        } else {
            const float sgn = localCenter.z >= 0.0F ? 1.0F : -1.0F;
            localNormal = {0.0F, 0.0F, sgn};
            localPt = {localCenter.x, localCenter.y, sgn * h.z};
            pen = dz + r;
        }
    }
    const Float3 worldNormal = quat_rotate(box.orientation, localNormal);
    const Float3 worldPt = box.position + quat_rotate(box.orientation, localPt);
    if (!flipped) {
        push_contact(out, box, sphere, worldPt, worldNormal, pen);
    } else {
        push_contact(out, sphere, box, worldPt, -worldNormal, pen);
    }
}

[[nodiscard]] float box_project_radius(const Mat3& R, const Float3& h, const Float3& axis) noexcept {
    return std::abs(dot(R.c[0], axis)) * h.x +
           std::abs(dot(R.c[1], axis)) * h.y +
           std::abs(dot(R.c[2], axis)) * h.z;
}

[[nodiscard]] float get_comp(const Float3& v, int idx) noexcept {
    return idx == 0 ? v.x : (idx == 1 ? v.y : v.z);
}

// Clips polygon against half-space dot(p, planeNormal) <= planeOffset.
void clip_polygon_against_plane(
    std::vector<Float3>& poly,
    const Float3& planeNormal,
    float planeOffset) {
    if (poly.empty()) return;
    std::vector<Float3> next;
    next.reserve(poly.size() + 2);
    Float3 prev = poly.back();
    float prevDist = dot(prev, planeNormal) - planeOffset;
    for (const Float3& curr : poly) {
        const float currDist = dot(curr, planeNormal) - planeOffset;
        const bool prevIn = prevDist <= 1e-5F;
        const bool currIn = currDist <= 1e-5F;
        if (prevIn != currIn) {
            const float denom = prevDist - currDist;
            const float t = (std::abs(denom) > 1e-8F) ? std::clamp(prevDist / denom, 0.0F, 1.0F) : 0.0F;
            next.push_back(prev + (curr - prev) * t);
        }
        if (currIn) {
            next.push_back(curr);
        }
        prev = curr;
        prevDist = currDist;
    }
    poly.swap(next);
}

// Reduces >4 manifold points down to 4 well-spread points (preserving deepest + widest hull).
void reduce_manifold_to_4(std::vector<std::pair<Float3, float>>& pts, const Float3& normal) {
    if (pts.size() <= 4) return;
    std::array<std::size_t, 4> chosen{};
    // 0: deepest point
    std::size_t i0 = 0;
    for (std::size_t i = 1; i < pts.size(); ++i) {
        if (pts[i].second > pts[i0].second) i0 = i;
    }
    chosen[0] = i0;

    // 1: furthest from i0
    std::size_t i1 = i0;
    float maxD2 = -1.0F;
    for (std::size_t i = 0; i < pts.size(); ++i) {
        const float d2 = length_sq(pts[i].first - pts[i0].first);
        if (d2 > maxD2) {
            maxD2 = d2;
            i1 = i;
        }
    }
    chosen[1] = i1;

    // 2: largest triangle area with (i0, i1)
    std::size_t i2 = i0;
    float maxTri = -1.0F;
    const Float3 e01 = pts[i1].first - pts[i0].first;
    for (std::size_t i = 0; i < pts.size(); ++i) {
        const float area = std::abs(dot(cross(e01, pts[i].first - pts[i0].first), normal));
        if (area > maxTri) {
            maxTri = area;
            i2 = i;
        }
    }
    chosen[2] = i2;

    // 3: furthest outside triangle (or max signed area opposite side)
    std::size_t i3 = i0;
    float maxQuad = -1.0F;
    const Float3 triSigned = cross(pts[i1].first - pts[i0].first, pts[i2].first - pts[i0].first);
    const float triSign = dot(triSigned, normal) >= 0.0F ? 1.0F : -1.0F;
    for (std::size_t i = 0; i < pts.size(); ++i) {
        if (i == i0 || i == i1 || i == i2) continue;
        const float a1 = dot(cross(pts[i1].first - pts[i0].first, pts[i].first - pts[i0].first), normal) * (-triSign);
        const float a2 = dot(cross(pts[i2].first - pts[i1].first, pts[i].first - pts[i1].first), normal) * (-triSign);
        const float a3 = dot(cross(pts[i0].first - pts[i2].first, pts[i].first - pts[i2].first), normal) * (-triSign);
        const float score = std::max({a1, a2, a3, 0.0F}) + 0.01F * pts[i].second;
        if (score > maxQuad) {
            maxQuad = score;
            i3 = i;
        }
    }
    chosen[3] = i3;

    std::vector<std::pair<Float3, float>> reduced;
    reduced.reserve(4);
    for (std::size_t idx : chosen) {
        bool dup = false;
        for (const auto& existing : reduced) {
            if (length_sq(existing.first - pts[idx].first) < 1e-8F) {
                dup = true;
                break;
            }
        }
        if (!dup) reduced.push_back(pts[idx]);
    }
    pts.swap(reduced);
}

void closest_points_segments(
    const Float3& p1,
    const Float3& q1,
    const Float3& p2,
    const Float3& q2,
    Float3& c1,
    Float3& c2) noexcept {
    const Float3 d1 = q1 - p1;
    const Float3 d2 = q2 - p2;
    const Float3 r = p1 - p2;
    const float a = dot(d1, d1);
    const float e = dot(d2, d2);
    const float f = dot(d2, r);
    float s = 0.0F;
    float t = 0.0F;
    if (a <= 1e-8F && e <= 1e-8F) {
        c1 = p1;
        c2 = p2;
        return;
    }
    if (a <= 1e-8F) {
        t = std::clamp(f / e, 0.0F, 1.0F);
    } else {
        const float c = dot(d1, r);
        if (e <= 1e-8F) {
            s = std::clamp(-c / a, 0.0F, 1.0F);
        } else {
            const float b = dot(d1, d2);
            const float denom = a * e - b * b;
            s = (denom > 1e-8F) ? std::clamp((b * f - c * e) / denom, 0.0F, 1.0F) : 0.0F;
            t = (b * s + f) / e;
            if (t < 0.0F) {
                t = 0.0F;
                s = std::clamp(-c / a, 0.0F, 1.0F);
            } else if (t > 1.0F) {
                t = 1.0F;
                s = std::clamp((b - c) / a, 0.0F, 1.0F);
            }
        }
    }
    c1 = p1 + d1 * s;
    c2 = p2 + d2 * t;
}

void collide_box_box(
    const RigidBodyState& a,
    const RigidBodyState& b,
    std::vector<RigidContactPoint>& out) {
    const Mat3 Ra = mat3_from_quat(a.orientation);
    const Mat3 Rb = mat3_from_quat(b.orientation);
    const Float3 ha = a.shape.halfExtents;
    const Float3 hb = b.shape.halfExtents;
    const Float3 centerDelta = b.position - a.position;

    float minOverlap = std::numeric_limits<float>::infinity();
    int bestAxisType = -1;  // 0..2: A faces, 3..5: B faces, 6..14: edge-edge
    Float3 bestNormal{0.0F, 1.0F, 0.0F};

    auto test_axis = [&](const Float3& rawAxis, int axisType, float bias) -> bool {
        const float len2 = length_sq(rawAxis);
        if (len2 < 1e-8F) return true;  // parallel edges: skip
        Float3 axis = rawAxis * (1.0F / std::sqrt(len2));
        if (dot(axis, centerDelta) < 0.0F) axis = -axis;
        const float projA = box_project_radius(Ra, ha, axis);
        const float projB = box_project_radius(Rb, hb, axis);
        const float dist = dot(centerDelta, axis);
        const float overlap = (projA + projB) - dist;
        if (overlap <= 0.0F) return false;
        if (overlap * bias < minOverlap) {
            minOverlap = overlap;
            bestAxisType = axisType;
            bestNormal = axis;
        }
        return true;
    };

    // 3 face axes of A, 3 face axes of B (preferred over edge axes via slight bias).
    for (int i = 0; i < 3; ++i) {
        if (!test_axis(Ra.c[i], i, 1.0F)) return;
    }
    for (int i = 0; i < 3; ++i) {
        if (!test_axis(Rb.c[i], 3 + i, 1.0F)) return;
    }
    // 9 edge-edge cross axes (require 2% tighter overlap to win over a face axis).
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            if (!test_axis(cross(Ra.c[i], Rb.c[j]), 6 + i * 3 + j, 1.02F)) return;
        }
    }
    if (bestAxisType < 0) return;

    // Edge-edge contact
    if (bestAxisType >= 6) {
        const int edgeIdx = bestAxisType - 6;
        const int ia = edgeIdx / 3;
        const int ib = edgeIdx % 3;

        // Supporting edge on A along Ra.c[ia] closest toward +bestNormal
        Float3 centerA = a.position;
        for (int k = 0; k < 3; ++k) {
            if (k == ia) continue;
            const float sgn = dot(Ra.c[k], bestNormal) >= 0.0F ? 1.0F : -1.0F;
            centerA = centerA + Ra.c[k] * (sgn * get_comp(ha, k));
        }
        const Float3 extA = Ra.c[ia] * get_comp(ha, ia);

        // Supporting edge on B along Rb.c[ib] closest toward -bestNormal
        Float3 centerB = b.position;
        for (int k = 0; k < 3; ++k) {
            if (k == ib) continue;
            const float sgn = dot(Rb.c[k], bestNormal) <= 0.0F ? 1.0F : -1.0F;
            centerB = centerB + Rb.c[k] * (sgn * get_comp(hb, k));
        }
        const Float3 extB = Rb.c[ib] * get_comp(hb, ib);

        Float3 cA{}, cB{};
        closest_points_segments(centerA - extA, centerA + extA, centerB - extB, centerB + extB, cA, cB);
        push_contact(out, a, b, (cA + cB) * 0.5F, bestNormal, minOverlap);
        return;
    }

    // Face-face contact via Sutherland-Hodgman clipping
    const bool refIsA = (bestAxisType < 3);
    const RigidBodyState& refBox = refIsA ? a : b;
    const RigidBodyState& incBox = refIsA ? b : a;
    const Mat3& Rref = refIsA ? Ra : Rb;
    const Mat3& Rinc = refIsA ? Rb : Ra;
    const Float3 href = refIsA ? ha : hb;
    const Float3 hinc = refIsA ? hb : ha;
    const int refAxisIdx = refIsA ? bestAxisType : (bestAxisType - 3);

    // Outward normal of reference face (points from refBox toward incBox)
    const Float3 refNormal = refIsA ? bestNormal : -bestNormal;
    const Float3 refFaceCenter = refBox.position + refNormal * get_comp(href, refAxisIdx);
    const float refFaceOffset = dot(refNormal, refFaceCenter);

    // Find incident face on incBox most anti-parallel to refNormal
    int incAxisIdx = 0;
    float minDot = std::numeric_limits<float>::infinity();
    float incSign = 1.0F;
    for (int k = 0; k < 3; ++k) {
        const float d = dot(Rinc.c[k], refNormal);
        if (d < minDot) {
            minDot = d;
            incAxisIdx = k;
            incSign = 1.0F;
        }
        if (-d < minDot) {
            minDot = -d;
            incAxisIdx = k;
            incSign = -1.0F;
        }
    }

    // Build 4 vertices of the incident face quad
    const int uInc = (incAxisIdx + 1) % 3;
    const int vInc = (incAxisIdx + 2) % 3;
    const Float3 incCenter = incBox.position + Rinc.c[incAxisIdx] * (incSign * get_comp(hinc, incAxisIdx));
    const Float3 du = Rinc.c[uInc] * get_comp(hinc, uInc);
    const Float3 dv = Rinc.c[vInc] * get_comp(hinc, vInc);
    std::vector<Float3> poly = {
        incCenter - du - dv,
        incCenter + du - dv,
        incCenter + du + dv,
        incCenter - du + dv,
    };

    // Clip incident quad against the 4 side planes of the reference face
    const int uRef = (refAxisIdx + 1) % 3;
    const int vRef = (refAxisIdx + 2) % 3;
    const Float3 axisU = Rref.c[uRef];
    const Float3 axisV = Rref.c[vRef];
    const float extU = get_comp(href, uRef);
    const float extV = get_comp(href, vRef);
    clip_polygon_against_plane(poly, axisU, dot(refBox.position, axisU) + extU);
    clip_polygon_against_plane(poly, -axisU, -dot(refBox.position, axisU) + extU);
    clip_polygon_against_plane(poly, axisV, dot(refBox.position, axisV) + extV);
    clip_polygon_against_plane(poly, -axisV, -dot(refBox.position, axisV) + extV);

    std::vector<std::pair<Float3, float>> manifold;
    manifold.reserve(poly.size());
    for (const Float3& v : poly) {
        const float pen = refFaceOffset - dot(refNormal, v);
        if (pen > 0.0F) {
            // Project contact point halfway between faces
            manifold.emplace_back(v + refNormal * (0.5F * pen), pen);
        }
    }
    if (manifold.empty()) return;
    reduce_manifold_to_4(manifold, bestNormal);
    for (const auto& [pt, pen] : manifold) {
        push_contact(out, a, b, pt, bestNormal, pen);
    }
}

void collide_pair(
    const RigidBodyState& a,
    const RigidBodyState& b,
    std::vector<RigidContactPoint>& out) {
    const auto ta = a.shape.type;
    const auto tb = b.shape.type;
    if (ta == RigidShapeType::Sphere && tb == RigidShapeType::Sphere) {
        collide_sphere_sphere(a, b, out);
    } else if (ta == RigidShapeType::Plane && tb == RigidShapeType::Sphere) {
        collide_plane_sphere(a, b, false, out);
    } else if (ta == RigidShapeType::Sphere && tb == RigidShapeType::Plane) {
        collide_plane_sphere(b, a, true, out);
    } else if (ta == RigidShapeType::Plane && tb == RigidShapeType::Box) {
        collide_plane_box(a, b, false, out);
    } else if (ta == RigidShapeType::Box && tb == RigidShapeType::Plane) {
        collide_plane_box(b, a, true, out);
    } else if (ta == RigidShapeType::Box && tb == RigidShapeType::Sphere) {
        collide_box_sphere(a, b, false, out);
    } else if (ta == RigidShapeType::Sphere && tb == RigidShapeType::Box) {
        collide_box_sphere(b, a, true, out);
    } else if (ta == RigidShapeType::Box && tb == RigidShapeType::Box) {
        collide_box_box(a, b, out);
    }
}

[[nodiscard]] float effective_mass(
    float invMassA,
    const Mat3& invIA,
    const Float3& rA,
    float invMassB,
    const Mat3& invIB,
    const Float3& rB,
    const Float3& dir) noexcept {
    const Float3 rnA = cross(rA, dir);
    const Float3 rnB = cross(rB, dir);
    const float angA = dot(cross(mat3_mul(invIA, rnA), rA), dir);
    const float angB = dot(cross(mat3_mul(invIB, rnB), rB), dir);
    const float k = invMassA + invMassB + angA + angB;
    return (k > 1e-10F) ? (1.0F / k) : 0.0F;
}

}  // namespace

LightweightRigidWorld::LightweightRigidWorld(RigidSolverConfig config) noexcept
    : config_(config) {}

std::uint32_t LightweightRigidWorld::add_body(const RigidBodyDesc& desc) {
    RigidBodyState b{};
    b.id = static_cast<std::uint32_t>(bodies_.size());
    b.shape = desc.shape;
    // Sanitize shapes built directly (bypassing make_sphere/make_box clamps):
    // negative half-extents would invert std::clamp bounds in narrowphase.
    b.shape.radius = std::max(finite_or(b.shape.radius, 0.5F), 1e-4F);
    b.shape.halfExtents = {
        std::max(finite_or(b.shape.halfExtents.x, 0.5F), 1e-4F),
        std::max(finite_or(b.shape.halfExtents.y, 0.5F), 1e-4F),
        std::max(finite_or(b.shape.halfExtents.z, 0.5F), 1e-4F),
    };
    b.shape.planeDistance = finite_or(b.shape.planeDistance, 0.0F);
    if (b.shape.type == RigidShapeType::Plane) {
        b.shape.planeNormal = normalize_or(b.shape.planeNormal, Float3{0.0F, 1.0F, 0.0F});
    }
    b.position = finite3_or(desc.position, {});
    b.orientation = normalize_quat(desc.orientation);
    b.linearVelocity = finite3_or(desc.linearVelocity, {});
    b.angularVelocity = finite3_or(desc.angularVelocity, {});
    b.restitution = std::clamp(finite_or(desc.restitution, 0.15F), 0.0F, 1.0F);
    b.friction = std::max(finite_or(desc.friction, 0.5F), 0.0F);
    b.linearDamping = std::clamp(finite_or(desc.linearDamping, 0.01F), 0.0F, 1.0F);
    b.angularDamping = std::clamp(finite_or(desc.angularDamping, 0.02F), 0.0F, 1.0F);
    b.allowSleep = desc.allowSleep;

    const float mass = finite_or(desc.mass, 0.0F);
    const bool isStatic = (mass <= 0.0F) || (b.shape.type == RigidShapeType::Plane);
    if (!isStatic) {
        b.invMass = std::min(1.0F / mass, 1.0e6F);
        if (b.shape.type == RigidShapeType::Sphere) {
            const float i = 0.4F * mass * b.shape.radius * b.shape.radius;
            const float invI = i > 1e-8F ? (1.0F / i) : 0.0F;
            b.invInertiaLocal = {invI, invI, invI};
        } else if (b.shape.type == RigidShapeType::Box) {
            const float hx = b.shape.halfExtents.x;
            const float hy = b.shape.halfExtents.y;
            const float hz = b.shape.halfExtents.z;
            // Solid box inertia: I_x = (1/3) * m * (hy^2 + hz^2)
            const float ix = (mass / 3.0F) * (hy * hy + hz * hz);
            const float iy = (mass / 3.0F) * (hx * hx + hz * hz);
            const float iz = (mass / 3.0F) * (hx * hx + hy * hy);
            b.invInertiaLocal = {
                ix > 1e-8F ? (1.0F / ix) : 0.0F,
                iy > 1e-8F ? (1.0F / iy) : 0.0F,
                iz > 1e-8F ? (1.0F / iz) : 0.0F,
            };
        }
    }
    bodies_.push_back(b);
    return b.id;
}

RigidBodyState* LightweightRigidWorld::body(std::uint32_t id) noexcept {
    return id < bodies_.size() ? &bodies_[id] : nullptr;
}

const RigidBodyState* LightweightRigidWorld::body(std::uint32_t id) const noexcept {
    return id < bodies_.size() ? &bodies_[id] : nullptr;
}

void LightweightRigidWorld::apply_force(std::uint32_t id, const Float3& force) noexcept {
    if (id >= bodies_.size() || bodies_[id].is_static()) return;
    bodies_[id].forceAccum = bodies_[id].forceAccum + force;
    wake_body(id);
}

void LightweightRigidWorld::apply_impulse(
    std::uint32_t id,
    const Float3& impulse,
    const Float3& worldPoint) noexcept {
    if (id >= bodies_.size() || bodies_[id].is_static()) return;
    auto& b = bodies_[id];
    wake_body(id);
    b.linearVelocity = b.linearVelocity + impulse * b.invMass;
    const Mat3 invI = compute_world_inv_inertia(b);
    b.angularVelocity = b.angularVelocity + mat3_mul(invI, cross(worldPoint - b.position, impulse));
}

void LightweightRigidWorld::wake_body(std::uint32_t id) noexcept {
    if (id >= bodies_.size()) return;
    bodies_[id].sleeping = false;
    bodies_[id].sleepTimer = 0.0F;
}

void LightweightRigidWorld::clear() noexcept {
    bodies_.clear();
    lastContacts_.clear();
    manifoldCache_.clear();
}

RigidStepStats LightweightRigidWorld::step(float dt) {
    RigidStepStats stats{};
    if (!std::isfinite(dt) || dt <= 0.0F) return stats;
    const float safeDt = std::min(dt, 0.05F);
    const std::size_t nBodies = bodies_.size();

    // 1. Integrate forces & gravity into velocities for awake dynamic bodies.
    const float linDamp = std::max(0.0F, 1.0F - safeDt);
    (void)linDamp;
    for (auto& b : bodies_) {
        if (b.is_static() || b.sleeping) {
            b.forceAccum = {};
            b.torqueAccum = {};
            continue;
        }
        b.linearVelocity = b.linearVelocity +
                           (finite3_or(config_.gravity, {}) + b.forceAccum * b.invMass) * safeDt;
        const Mat3 invI = compute_world_inv_inertia(b);
        b.angularVelocity = b.angularVelocity + mat3_mul(invI, b.torqueAccum) * safeDt;
        b.linearVelocity = b.linearVelocity * std::clamp(1.0F - b.linearDamping * safeDt, 0.0F, 1.0F);
        b.angularVelocity = b.angularVelocity * std::clamp(1.0F - b.angularDamping * safeDt, 0.0F, 1.0F);
        b.forceAccum = {};
        b.torqueAccum = {};
    }

    // 2. Broadphase AABBs + Narrowphase contact generation.
    std::vector<Aabb> aabbs(nBodies);
    for (std::size_t i = 0; i < nBodies; ++i) {
        aabbs[i] = compute_aabb(bodies_[i]);
    }

    lastContacts_.clear();
    for (std::size_t i = 0; i < nBodies; ++i) {
        for (std::size_t j = i + 1; j < nBodies; ++j) {
            auto& a = bodies_[i];
            auto& b = bodies_[j];
            if (a.is_static() && b.is_static()) continue;
            if ((a.is_static() || a.sleeping) && (b.is_static() || b.sleeping)) continue;
            if (!aabb_overlap(aabbs[i], aabbs[j])) continue;
            const std::size_t before = lastContacts_.size();
            collide_pair(a, b, lastContacts_);
            if (lastContacts_.size() > before) {
                // Wake sleeping dynamic partner when touched by an awake body.
                if (!a.is_static() && a.sleeping && !b.is_static() && !b.sleeping) {
                    a.sleeping = false;
                    a.sleepTimer = 0.0F;
                }
                if (!b.is_static() && b.sleeping && !a.is_static() && !a.sleeping) {
                    b.sleeping = false;
                    b.sleepTimer = 0.0F;
                }
            }
        }
    }

    // 3. Precompute world inverse inertias and solver constraints, matching warm-start cache.
    std::vector<Mat3> worldInvI(nBodies);
    for (std::size_t i = 0; i < nBodies; ++i) {
        worldInvI[i] = compute_world_inv_inertia(bodies_[i]);
    }

    struct ContactConstraint {
        std::size_t contactIndex{};
        std::uint32_t a{};
        std::uint32_t b{};
        Float3 rA{};
        Float3 rB{};
        Float3 n{};
        Float3 t0{};
        Float3 t1{};
        float invMassA{};
        float invMassB{};
        float normalMass{};
        float tangentMass0{};
        float tangentMass1{};
        float restitutionBias{};
        float friction{};
        float penetration{};
        float normalImpulse{};
        float tangentImpulse0{};
        float tangentImpulse1{};
        float pseudoImpulse{};
    };

    std::vector<ContactConstraint> constraints;
    constraints.reserve(lastContacts_.size());
    const float matchDistSq = config_.warmStartMatchDistance * config_.warmStartMatchDistance;

    for (std::size_t idx = 0; idx < lastContacts_.size(); ++idx) {
        auto& cp = lastContacts_[idx];
        const auto& a = bodies_[cp.bodyA];
        const auto& b = bodies_[cp.bodyB];

        ContactConstraint c{};
        c.contactIndex = idx;
        c.a = cp.bodyA;
        c.b = cp.bodyB;
        c.rA = cp.worldPoint - a.position;
        c.rB = cp.worldPoint - b.position;
        c.n = cp.normal;
        build_tangent_basis(c.n, c.t0, c.t1);
        c.invMassA = a.is_static() ? 0.0F : a.invMass;
        c.invMassB = b.is_static() ? 0.0F : b.invMass;
        c.normalMass = effective_mass(c.invMassA, worldInvI[c.a], c.rA, c.invMassB, worldInvI[c.b], c.rB, c.n);
        c.tangentMass0 = effective_mass(c.invMassA, worldInvI[c.a], c.rA, c.invMassB, worldInvI[c.b], c.rB, c.t0);
        c.tangentMass1 = effective_mass(c.invMassA, worldInvI[c.a], c.rA, c.invMassB, worldInvI[c.b], c.rB, c.t1);
        c.friction = std::sqrt(std::max(a.friction * b.friction, 0.0F));
        c.penetration = cp.penetration;

        const Float3 vRel = (b.linearVelocity + cross(b.angularVelocity, c.rB)) -
                            (a.linearVelocity + cross(a.angularVelocity, c.rA));
        const float vn = dot(vRel, c.n);
        const float e = std::max(a.restitution, b.restitution);
        c.restitutionBias = (vn < -config_.restitutionVelocityThreshold) ? (e * vn) : 0.0F;

        // Warm-start match from previous step's manifold cache.
        if (config_.warmStartFactor > 0.0F) {
            const auto it = manifoldCache_.find(pair_key(c.a, c.b));
            if (it != manifoldCache_.end()) {
                float bestD2 = matchDistSq;
                const CachedContact* match = nullptr;
                for (const auto& prev : it->second) {
                    const float d2 = length_sq(prev.localA - cp.localA) + length_sq(prev.localB - cp.localB);
                    if (d2 < bestD2) {
                        bestD2 = d2;
                        match = &prev;
                    }
                }
                if (match != nullptr) {
                    c.normalImpulse = match->normalImpulse * config_.warmStartFactor;
                    c.tangentImpulse0 = match->tangentImpulse0 * config_.warmStartFactor;
                    c.tangentImpulse1 = match->tangentImpulse1 * config_.warmStartFactor;
                    ++stats.warmStartedContacts;
                }
            }
        }
        constraints.push_back(c);
    }

    auto apply_velocity_impulse = [&](const ContactConstraint& c, const Float3& impulse) {
        if (c.invMassA > 0.0F) {
            bodies_[c.a].linearVelocity = bodies_[c.a].linearVelocity - impulse * c.invMassA;
            bodies_[c.a].angularVelocity =
                bodies_[c.a].angularVelocity - mat3_mul(worldInvI[c.a], cross(c.rA, impulse));
        }
        if (c.invMassB > 0.0F) {
            bodies_[c.b].linearVelocity = bodies_[c.b].linearVelocity + impulse * c.invMassB;
            bodies_[c.b].angularVelocity =
                bodies_[c.b].angularVelocity + mat3_mul(worldInvI[c.b], cross(c.rB, impulse));
        }
    };

    // 4. Apply warm-start impulses.
    for (const auto& c : constraints) {
        if (c.normalImpulse > 0.0F || c.tangentImpulse0 != 0.0F || c.tangentImpulse1 != 0.0F) {
            const Float3 p = c.n * c.normalImpulse + c.t0 * c.tangentImpulse0 + c.t1 * c.tangentImpulse1;
            apply_velocity_impulse(c, p);
        }
    }

    // 5. Projected Gauss-Seidel velocity iterations (normal + isotropic Coulomb friction).
    const std::uint32_t velocityIters = std::min(config_.velocityIterations, 256U);
    for (std::uint32_t iter = 0; iter < velocityIters; ++iter) {
        for (auto& c : constraints) {
            const auto& a = bodies_[c.a];
            const auto& b = bodies_[c.b];

            // Normal impulse
            {
                const Float3 vRel = (b.linearVelocity + cross(b.angularVelocity, c.rB)) -
                                    (a.linearVelocity + cross(a.angularVelocity, c.rA));
                const float vn = dot(vRel, c.n);
                const float delta = -(vn + c.restitutionBias) * c.normalMass;
                const float oldImp = c.normalImpulse;
                c.normalImpulse = std::max(oldImp + delta, 0.0F);
                const float applied = c.normalImpulse - oldImp;
                apply_velocity_impulse(c, c.n * applied);
            }

            // Isotropic Coulomb friction cone clamp
            if (c.friction > 0.0F && c.normalImpulse > 0.0F) {
                const Float3 vRel = (b.linearVelocity + cross(b.angularVelocity, c.rB)) -
                                    (a.linearVelocity + cross(a.angularVelocity, c.rA));
                const float d0 = -dot(vRel, c.t0) * c.tangentMass0;
                const float d1 = -dot(vRel, c.t1) * c.tangentMass1;
                float newT0 = c.tangentImpulse0 + d0;
                float newT1 = c.tangentImpulse1 + d1;
                const float maxF = c.friction * c.normalImpulse;
                const float magSq = newT0 * newT0 + newT1 * newT1;
                if (magSq > maxF * maxF && magSq > 1e-12F) {
                    const float scale = maxF / std::sqrt(magSq);
                    newT0 *= scale;
                    newT1 *= scale;
                }
                const float app0 = newT0 - c.tangentImpulse0;
                const float app1 = newT1 - c.tangentImpulse1;
                c.tangentImpulse0 = newT0;
                c.tangentImpulse1 = newT1;
                apply_velocity_impulse(c, c.t0 * app0 + c.t1 * app1);
            }
        }
    }

    // 6. Split-impulse position stabilization (pseudo-velocities avoid phantom restitution bounce).
    std::vector<Float3> pseudoLin(nBodies, Float3{});
    std::vector<Float3> pseudoAng(nBodies, Float3{});
    const float invDt = 1.0F / safeDt;

    const std::uint32_t positionIters = std::min(config_.positionIterations, 256U);
    for (std::uint32_t iter = 0; iter < positionIters; ++iter) {
        for (auto& c : constraints) {
            const float excess =
                std::max(c.penetration - std::max(0.0F, finite_or(config_.penetrationSlop, 0.004F)), 0.0F);
            if (excess <= 0.0F) continue;
            const Float3 vpRel = (pseudoLin[c.b] + cross(pseudoAng[c.b], c.rB)) -
                                 (pseudoLin[c.a] + cross(pseudoAng[c.a], c.rA));
            const float vpn = dot(vpRel, c.n);
            const float targetSpeed =
                std::clamp(finite_or(config_.baumgarteBeta, 0.35F), 0.0F, 1.0F) * invDt * excess;
            const float delta = (targetSpeed - vpn) * c.normalMass;
            const float oldP = c.pseudoImpulse;
            c.pseudoImpulse = std::max(oldP + delta, 0.0F);
            const float applied = c.pseudoImpulse - oldP;
            const Float3 imp = c.n * applied;
            if (c.invMassA > 0.0F) {
                pseudoLin[c.a] = pseudoLin[c.a] - imp * c.invMassA;
                pseudoAng[c.a] = pseudoAng[c.a] - mat3_mul(worldInvI[c.a], cross(c.rA, imp));
            }
            if (c.invMassB > 0.0F) {
                pseudoLin[c.b] = pseudoLin[c.b] + imp * c.invMassB;
                pseudoAng[c.b] = pseudoAng[c.b] + mat3_mul(worldInvI[c.b], cross(c.rB, imp));
            }
        }
    }

    // 7. Integrate positions & orientations, and update per-body sleep timers.
    const float linSleepSq = config_.sleepLinearSpeed * config_.sleepLinearSpeed;
    const float angSleepSq = config_.sleepAngularSpeed * config_.sleepAngularSpeed;

    for (std::size_t i = 0; i < nBodies; ++i) {
        auto& b = bodies_[i];
        if (b.is_static() || b.sleeping) continue;
        const Float3 vPos = b.linearVelocity + pseudoLin[i];
        const Float3 wPos = b.angularVelocity + pseudoAng[i];
        b.position = b.position + vPos * safeDt;

        // Quaternion exponential derivative: dq = 0.5 * (w, 0) * q * dt
        const Quaternion q = b.orientation;
        const Quaternion dq{
            0.5F * (wPos.x * q.w + wPos.y * q.z - wPos.z * q.y),
            0.5F * (-wPos.x * q.z + wPos.y * q.w + wPos.z * q.x),
            0.5F * (wPos.x * q.y - wPos.y * q.x + wPos.z * q.w),
            0.5F * (-wPos.x * q.x - wPos.y * q.y - wPos.z * q.z),
        };
        b.orientation = normalize_quat({
            q.x + dq.x * safeDt,
            q.y + dq.y * safeDt,
            q.z + dq.z * safeDt,
            q.w + dq.w * safeDt,
        });

        if (b.allowSleep &&
            length_sq(b.linearVelocity) < linSleepSq &&
            length_sq(b.angularVelocity) < angSleepSq) {
            b.sleepTimer += safeDt;
        } else {
            b.sleepTimer = 0.0F;
        }
    }

    // Island-wide sleeping via union-find over active dynamic-dynamic contacts:
    // an island sleeps only when every dynamic member is below the sleep threshold
    // for sleepDelaySeconds, preventing premature sleeping or ping-pong waking in stacks.
    std::vector<std::uint32_t> parent(nBodies);
    for (std::size_t i = 0; i < nBodies; ++i) parent[i] = static_cast<std::uint32_t>(i);
    auto find_root = [&](std::uint32_t x) {
        while (parent[x] != x) {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    };
    for (const auto& c : constraints) {
        if (!bodies_[c.a].is_static() && !bodies_[c.b].is_static()) {
            const std::uint32_t ra = find_root(c.a);
            const std::uint32_t rb = find_root(c.b);
            if (ra != rb) parent[rb] = ra;
        }
    }
    std::vector<bool> islandCanSleep(nBodies, true);
    for (std::size_t i = 0; i < nBodies; ++i) {
        const auto& b = bodies_[i];
        if (b.is_static() || b.sleeping) continue;
        const std::uint32_t r = find_root(static_cast<std::uint32_t>(i));
        if (!b.allowSleep ||
            b.sleepTimer < std::max(0.0F, finite_or(config_.sleepDelaySeconds, 0.5F))) {
            islandCanSleep[r] = false;
        }
    }
    for (std::size_t i = 0; i < nBodies; ++i) {
        auto& b = bodies_[i];
        if (b.is_static()) continue;
        if (!b.sleeping) {
            const std::uint32_t r = find_root(static_cast<std::uint32_t>(i));
            if (islandCanSleep[r]) {
                b.sleeping = true;
                b.linearVelocity = {};
                b.angularVelocity = {};
            }
        }
        if (b.sleeping) {
            ++stats.sleepingBodies;
        } else {
            ++stats.activeBodies;
        }
    }

    // 8. Refresh persistent manifold cache for next frame's warm-starting.
    manifoldCache_.clear();
    for (const auto& c : constraints) {
        auto& cp = lastContacts_[c.contactIndex];
        cp.normalImpulse = c.normalImpulse;
        cp.tangentImpulse0 = c.tangentImpulse0;
        cp.tangentImpulse1 = c.tangentImpulse1;
        manifoldCache_[pair_key(c.a, c.b)].push_back({
            cp.localA,
            cp.localB,
            c.normalImpulse,
            c.tangentImpulse0,
            c.tangentImpulse1,
        });
    }

    stats.contactCount = static_cast<std::uint32_t>(lastContacts_.size());
    return stats;
}

}  // namespace dve
