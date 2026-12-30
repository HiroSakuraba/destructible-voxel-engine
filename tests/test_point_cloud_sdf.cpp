#include "dve/point_cloud_sdf.hpp"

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

    if (failures == 0) std::cout << "point cloud SDF tests passed\n";
    return failures == 0 ? 0 : 1;
}
