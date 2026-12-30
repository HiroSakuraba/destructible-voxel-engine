#pragma once

// Dependency-free pointwise signed distance & gradient estimator for oriented point clouds,
// inspired by Points as Tori (MIT, SIGGRAPH 2026). See third_party/points_as_tori/NOTICE.md.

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
    [[nodiscard]] float signed_distance(Float3 query, std::uint32_t kNeighbors = 12U) const noexcept;

    // Evaluates signed distance and normalized gradient.
    [[nodiscard]] PointCloudSdfResult query(Float3 query, std::uint32_t kNeighbors = 12U) const noexcept;

private:
    std::vector<OrientedPoint> points_;
};

} // namespace dve
