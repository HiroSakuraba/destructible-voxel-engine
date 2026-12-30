#pragma once

// Dependency-free pointwise signed distance & gradient estimator for oriented point clouds,
// inspired by Points as Tori (MIT, SIGGRAPH 2026). See third_party/points_as_tori/NOTICE.md.
//
// Accelerated with an internal balanced KD-tree (zero external deps, O(log N) typical queries)
// and thread-local traversal scratch so repeated queries allocate zero heap memory after warmup.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "dve/types.hpp"

namespace dve {

struct OrientedPoint {
    Float3 position{};
    Float3 normal{0.0F, 1.0F, 0.0F}; // unit outward normal
    float meanCurvature{};           // optional principal curvature estimate (0 = flat plane)
};

struct PointCloudSdfResult {
    float distance{};
    Float3 gradient{0.0F, 1.0F, 0.0F};
};

class PointCloudSdf {
public:
    explicit PointCloudSdf(std::vector<OrientedPoint> points);

    [[nodiscard]] std::size_t size() const noexcept { return points_.size(); }

    // Evaluates smooth blended signed distance from the k nearest oriented points (using a
    // local osculating sphere/torus correction when curvature is nonzero).
    [[nodiscard]] float signed_distance(Float3 query, std::uint32_t kNeighbors = 12U) const;

    // Evaluates signed distance and normalized gradient.
    [[nodiscard]] PointCloudSdfResult query(Float3 query, std::uint32_t kNeighbors = 12U) const;

private:
    struct KdNode {
        std::uint32_t pointIndex{};
        std::uint8_t axis{}; // 0=x, 1=y, 2=z
        std::int32_t left{-1};
        std::int32_t right{-1};
    };

    [[nodiscard]] std::int32_t build_kd(std::vector<std::uint32_t>& indices, std::size_t begin, std::size_t end, int depth);

    std::vector<OrientedPoint> points_;
    std::vector<KdNode> nodes_;
    std::int32_t root_{-1};
};

} // namespace dve
