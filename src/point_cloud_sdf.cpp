#include "dve/point_cloud_sdf.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

namespace dve {
namespace {

float dot3(Float3 a, Float3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }

Float3 sub3(Float3 a, Float3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

float coord(Float3 p, std::uint8_t axis) noexcept {
    return axis == 0U ? p.x : (axis == 1U ? p.y : p.z);
}

Float3 normalize3(Float3 v) noexcept {
    const double l2 = static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y +
                      static_cast<double>(v.z) * v.z;
    if (!(l2 > 1e-20) || !std::isfinite(l2)) return {0.0F, 1.0F, 0.0F};
    const double inv = 1.0 / std::sqrt(l2);
    return {static_cast<float>(v.x * inv), static_cast<float>(v.y * inv),
            static_cast<float>(v.z * inv)};
}

// Local signed distance to an oriented point with optional mean curvature (osculating sphere/torus proxy).
float local_signed_distance(Float3 q, const OrientedPoint& p) noexcept {
    const double dx = static_cast<double>(q.x) - p.position.x;
    const double dy = static_cast<double>(q.y) - p.position.y;
    const double dz = static_cast<double>(q.z) - p.position.z;
    const double planeDist = dx * p.normal.x + dy * p.normal.y + dz * p.normal.z;
    if (!std::isfinite(p.meanCurvature) || std::abs(p.meanCurvature) < 1e-4F)
        return static_cast<float>(std::clamp(planeDist, -1e30, 1e30));
    const double r = 1.0 / static_cast<double>(p.meanCurvature);
    const double cx = dx + p.normal.x * r;
    const double cy = dy + p.normal.y * r;
    const double cz = dz + p.normal.z * r;
    const double distC = std::sqrt(cx * cx + cy * cy + cz * cz);
    const double d = p.meanCurvature > 0.0F ? (distC - r) : (std::abs(r) - distC);
    return static_cast<float>(std::clamp(d, -1e30, 1e30));
}

} // namespace

PointCloudSdf::PointCloudSdf(std::vector<OrientedPoint> points) {
    // Drop non-finite points: NaN coordinates would break the KD-tree
    // comparator's strict weak ordering.
    for (OrientedPoint& p : points) {
        if (!std::isfinite(p.position.x) || !std::isfinite(p.position.y) ||
            !std::isfinite(p.position.z)) continue;
        if (!std::isfinite(p.meanCurvature)) p.meanCurvature = 0.0F;
        p.normal = normalize3(p.normal);
        points_.push_back(p);
    }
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

float PointCloudSdf::signed_distance(Float3 query, std::uint32_t kNeighbors) const {
    if (points_.empty() || root_ < 0 || !std::isfinite(query.x) || !std::isfinite(query.y) || !std::isfinite(query.z)) {
        return 0.0F;
    }
    const std::size_t k = std::min<std::size_t>(std::max(kNeighbors, 1U), points_.size());

    struct Cand {
        double distSq;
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
        const double ddx = static_cast<double>(query.x) - pos.x;
        const double ddy = static_cast<double>(query.y) - pos.y;
        const double ddz = static_cast<double>(query.z) - pos.z;
        const double distSq = ddx * ddx + ddy * ddy + ddz * ddz;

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
        if (farChild >= 0 && (heap.size() < k || static_cast<double>(planeDelta) * planeDelta < heap.front().distSq)) {
            stack.push_back(farChild);
        }
        if (nearChild >= 0) {
            stack.push_back(nearChild);
        }
    }

    double maxDistSq = 1e-12;
    for (const Cand& c : heap) maxDistSq = std::max(maxDistSq, c.distSq);
    const double sigma2 = std::max(0.25 * maxDistSq, 1e-8);

    double wSum = 0.0;
    double dSum = 0.0;
    for (const Cand& c : heap) {
        const double w = std::exp(-c.distSq / sigma2) + 1e-6;
        wSum += w;
        dSum += w * local_signed_distance(query, points_[c.idx]);
    }
    return static_cast<float>(dSum / wSum);
}

PointCloudSdfResult PointCloudSdf::query(Float3 q, std::uint32_t kNeighbors) const {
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
