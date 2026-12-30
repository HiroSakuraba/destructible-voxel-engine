#include "dve/point_cloud_sdf.hpp"

#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}

} // namespace

int main() {
    using namespace dve;

    // Sample a unit sphere with outward normals and curvature = 1.
    std::vector<OrientedPoint> pts;
    const int stacks = 12, slices = 24;
    for (int i = 1; i < stacks; ++i) {
        const float phi = 3.14159265F * static_cast<float>(i) / static_cast<float>(stacks);
        for (int j = 0; j < slices; ++j) {
            const float th = 6.2831853F * static_cast<float>(j) / static_cast<float>(slices);
            const Float3 n{std::sin(phi) * std::cos(th), std::cos(phi), std::sin(phi) * std::sin(th)};
            pts.push_back({n, n, 1.0F});
        }
    }
    PointCloudSdf sdf(std::move(pts));
    const auto outside = sdf.query({1.5F, 0.0F, 0.0F}, 16U);
    const auto inside = sdf.query({0.5F, 0.0F, 0.0F}, 16U);
    const auto surface = sdf.query({1.0F, 0.0F, 0.0F}, 16U);

    check(std::abs(outside.distance - 0.5F) < 0.05F, "outside sphere distance ~ +0.5");
    check(std::abs(inside.distance + 0.5F) < 0.05F, "inside sphere distance ~ -0.5");
    check(std::abs(surface.distance) < 0.03F, "surface distance ~ 0");
    check(outside.gradient.x > 0.9F, "outward +X gradient");
    check(sdf.signed_distance({std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F}) == 0.0F,
          "non-finite query returns 0");

    // Larger 4,096-point cloud accuracy & KD-tree speedup check.
    std::vector<OrientedPoint> dense;
    dense.reserve(4096U);
    for (int i = 0; i < 64; ++i) {
        const float y = 1.0F - 2.0F * (static_cast<float>(i) + 0.5F) / 64.0F;
        const float r = std::sqrt(std::max(0.0F, 1.0F - y * y));
        for (int j = 0; j < 64; ++j) {
            const float th = 6.2831853F * static_cast<float>(j) / 64.0F;
            const Float3 n{r * std::cos(th), y, r * std::sin(th)};
            dense.push_back({n, n, 1.0F});
        }
    }
    PointCloudSdf denseSdf(std::move(dense));
    const auto t0 = std::chrono::steady_clock::now();
    float maxErr = 0.0F;
    for (int q = 0; q < 200; ++q) {
        const float a = static_cast<float>(q) * 0.37F;
        const float rad = 0.7F + 0.004F * static_cast<float>(q);
        const Float3 qp{rad * std::cos(a), 0.3F * std::sin(a * 1.7F), rad * std::sin(a)};
        const float exact = std::sqrt(qp.x * qp.x + qp.y * qp.y + qp.z * qp.z) - 1.0F;
        maxErr = std::max(maxErr, std::abs(denseSdf.signed_distance(qp, 12U) - exact));
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::cout << "KD-tree 4096 pts x 200 queries: maxErr=" << maxErr << ", " << ms << " ms\n";
    check(maxErr < 0.015F, "KD-tree 4096-point SDF accuracy");

    // Non-finite points are dropped; far queries stay finite.
    {
        PointCloudSdf nanCloud(std::vector<OrientedPoint>{
            {{0.0F, 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F}, 0.0F},
            {{std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F}, 0.0F},
            {{1.0F, 0.0F, 0.0F}, {std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F},
             std::numeric_limits<float>::infinity()}});
        check(nanCloud.size() == 2U, "non-finite points dropped");
        check(std::isfinite(nanCloud.signed_distance({1e30F, 1e30F, 1e30F}, 2U)),
              "far query finite");
    }
    if (failures == 0) std::cout << "point cloud SDF tests passed\n";
    return failures == 0 ? 0 : 1;
}
