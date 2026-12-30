#include "dve/point_cloud_sdf.hpp"

#include <algorithm>
#include <cmath>

namespace dve {
namespace {

float dot3(Float3 a, Float3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }

Float3 sub3(Float3 a, Float3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

Float3 normalize3(Float3 v) noexcept {
    const float l2 = dot3(v, v);
    if (l2 <= 1e-20F) return {0.0F, 1.0F, 0.0F};
    const float inv = 1.0F / std::sqrt(l2);
    return {v.x * inv, v.y * inv, v.z * inv};
}

// Local signed distance to an oriented point with optional mean curvature (osculating sphere/torus proxy).
float local_signed_distance(Float3 q, const OrientedPoint& p) noexcept {
    const Float3 d = sub3(q, p.position);
    const float planeDist = dot3(d, p.normal);
    if (std::abs(p.meanCurvature) < 1e-4F) return planeDist;
    const float r = 1.0F / p.meanCurvature;
    const Float3 center{p.position.x - p.normal.x * r,
                        p.position.y - p.normal.y * r,
                        p.position.z - p.normal.z * r};
    const float distC = std::sqrt(dot3(sub3(q, center), sub3(q, center)));
    return p.meanCurvature > 0.0F ? (distC - r) : (std::abs(r) - distC);
}

} // namespace

PointCloudSdf::PointCloudSdf(std::vector<OrientedPoint> points) : points_(std::move(points)) {
    for (OrientedPoint& p : points_) p.normal = normalize3(p.normal);
}

float PointCloudSdf::signed_distance(Float3 query, std::uint32_t kNeighbors) const noexcept {
    if (points_.empty() || !std::isfinite(query.x) || !std::isfinite(query.y) || !std::isfinite(query.z)) {
        return 0.0F;
    }
    const std::size_t k = std::min<std::size_t>(std::max(kNeighbors, 1U), points_.size());

    struct Cand {
        float distSq;
        std::size_t idx;
    };
    // Thread-local scratch eliminates per-query heap allocations while remaining thread-safe.
    thread_local std::vector<Cand> cands;
    cands.clear();
    if (cands.capacity() < points_.size()) cands.reserve(points_.size());
    for (std::size_t i = 0; i < points_.size(); ++i) {
        const Float3 d = sub3(query, points_[i].position);
        cands.push_back({dot3(d, d), i});
    }
    if (k < cands.size()) {
        std::nth_element(cands.begin(), cands.begin() + static_cast<std::ptrdiff_t>(k), cands.end(),
                         [](const Cand& a, const Cand& b) { return a.distSq < b.distSq; });
        cands.resize(k);
    }

    float maxDistSq = 1e-12F;
    for (const Cand& c : cands) maxDistSq = std::max(maxDistSq, c.distSq);
    const float sigma2 = std::max(0.25F * maxDistSq, 1e-8F);

    float wSum = 0.0F;
    float dSum = 0.0F;
    for (const Cand& c : cands) {
        const float w = std::exp(-c.distSq / sigma2) + 1e-6F;
        wSum += w;
        dSum += w * local_signed_distance(query, points_[c.idx]);
    }
    return dSum / wSum;
}

PointCloudSdfResult PointCloudSdf::query(Float3 q, std::uint32_t kNeighbors) const noexcept {
    PointCloudSdfResult res{};
    res.distance = signed_distance(q, kNeighbors);
    constexpr float h = 1e-3F;
    const float gx = signed_distance({q.x + h, q.y, q.z}, kNeighbors) - signed_distance({q.x - h, q.y, q.z}, kNeighbors);
    const float gy = signed_distance({q.x, q.y + h, q.z}, kNeighbors) - signed_distance({q.x, q.y - h, q.z}, kNeighbors);
    const float gz = signed_distance({q.x, q.y, q.z + h}, kNeighbors) - signed_distance({q.x, q.y, q.z - h}, kNeighbors);
    res.gradient = normalize3({gx, gy, gz});
    return res;
}

} // namespace dve
