#include "dve/point_cloud_sdf.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace dve {
namespace {

float dot3(Float3 a, Float3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }

Float3 sub3(Float3 a, Float3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

float coord(Float3 p, std::uint8_t axis) noexcept {
    return axis == 0U ? p.x : (axis == 1U ? p.y : p.z);
}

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
    if (!points_.empty()) {
        std::vector<std::uint32_t> order(points_.size());
        std::iota(order.begin(), order.end(), 0U);
        nodes_.reserve(points_.size());
        root_ = build_kd(order, 0U, order.size(), 0);
    }
}

std::int32_t PointCloudSdf::build_kd(std::vector<std::uint32_t>& indices,
                                     std::size_t begin, std::size_t end, int depth) {
    if (begin >= end) return -1;
    const auto axis = static_cast<std::uint8_t>(depth % 3);
    const std::size_t mid = begin + (end - begin) / 2U;
    std::nth_element(indices.begin() + static_cast<std::ptrdiff_t>(begin),
                     indices.begin() + static_cast<std::ptrdiff_t>(mid),
                     indices.begin() + static_cast<std::ptrdiff_t>(end),
                     [&](std::uint32_t a, std::uint32_t b) {
                         return coord(points_[a].position, axis) < coord(points_[b].position, axis);
                     });
    const auto nodeIdx = static_cast<std::int32_t>(nodes_.size());
    nodes_.push_back({indices[mid], axis, -1, -1});
    const std::int32_t left = build_kd(indices, begin, mid, depth + 1);
    const std::int32_t right = build_kd(indices, mid + 1U, end, depth + 1);
    nodes_[static_cast<std::size_t>(nodeIdx)].left = left;
    nodes_[static_cast<std::size_t>(nodeIdx)].right = right;
    return nodeIdx;
}

float PointCloudSdf::signed_distance(Float3 query, std::uint32_t kNeighbors) const noexcept {
    if (points_.empty() || root_ < 0 || !std::isfinite(query.x) || !std::isfinite(query.y) || !std::isfinite(query.z)) {
        return 0.0F;
    }
    const std::size_t k = std::min<std::size_t>(std::max(kNeighbors, 1U), points_.size());

    struct Cand {
        float distSq;
        std::uint32_t idx;
    };
    const auto maxCmp = [](const Cand& a, const Cand& b) noexcept { return a.distSq < b.distSq; };

    // Thread-local max-heap & explicit traversal stack: zero per-query heap allocations after warmup.
    thread_local std::vector<Cand> heap;
    thread_local std::vector<std::int32_t> stack;
    heap.clear();
    if (heap.capacity() < k) heap.reserve(k);
    stack.clear();
    if (stack.capacity() < 64U) stack.reserve(64U);
    stack.push_back(root_);

    while (!stack.empty()) {
        const std::int32_t ni = stack.back();
        stack.pop_back();
        if (ni < 0) continue;
        const KdNode& node = nodes_[static_cast<std::size_t>(ni)];
        const Float3& pos = points_[node.pointIndex].position;
        const Float3 d = sub3(query, pos);
        const float distSq = dot3(d, d);

        if (heap.size() < k) {
            heap.push_back({distSq, node.pointIndex});
            std::push_heap(heap.begin(), heap.end(), maxCmp);
        } else if (distSq < heap.front().distSq) {
            std::pop_heap(heap.begin(), heap.end(), maxCmp);
            heap.back() = {distSq, node.pointIndex};
            std::push_heap(heap.begin(), heap.end(), maxCmp);
        }

        const float planeDelta = coord(query, node.axis) - coord(pos, node.axis);
        const std::int32_t nearChild = planeDelta <= 0.0F ? node.left : node.right;
        const std::int32_t farChild = planeDelta <= 0.0F ? node.right : node.left;

        // Visit far branch only when the splitting plane intersects the current k-NN sphere.
        if (farChild >= 0 && (heap.size() < k || planeDelta * planeDelta < heap.front().distSq)) {
            stack.push_back(farChild);
        }
        if (nearChild >= 0) {
            stack.push_back(nearChild);
        }
    }

    float maxDistSq = 1e-12F;
    for (const Cand& c : heap) maxDistSq = std::max(maxDistSq, c.distSq);
    const float sigma2 = std::max(0.25F * maxDistSq, 1e-8F);

    float wSum = 0.0F;
    float dSum = 0.0F;
    for (const Cand& c : heap) {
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
