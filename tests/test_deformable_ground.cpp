#include "dve/deformable_ground.hpp"

#include <cmath>
#include <iostream>
#include <limits>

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

    DeformableGround snow(65, 65, 8.0F, 8.0F, 0.0F, 0.0F, GroundMaterial::Snow);
    snow.stamp_footprint(0.0F, 0.0F, 0.0F, 0.25F, 0.45F, 1.0F);

    GroundQueryResult center{}, rim{}, outside{};
    check(snow.query(0.0F, 0.0F, center), "center query in bounds");
    check(snow.query(0.32F, 0.0F, rim), "rim query in bounds");
    check(!snow.query(100.0F, 0.0F, outside), "out-of-bounds rejected");
    {
        // Epsilon-band queries just outside the west/north edge must sample the
        // near edge, not wrap to the far side of the grid.
        DeformableGround edge(65, 65, 8.0F, 8.0F, 0.0F, 0.0F, GroundMaterial::Snow);
        edge.stamp_footprint(3.9F, 3.9F, 0.0F, 0.25F, 0.45F, 1.0F);
        GroundQueryResult west{}, north{};
        check(edge.query(-4.00001F, 3.9F, west) && west.height > -0.01F,
              "west epsilon-band query samples near edge");
        check(edge.query(3.9F, -4.00001F, north) && north.height > -0.01F,
              "north epsilon-band query samples near edge");
    }
    check(center.height < -0.05F, "footprint depresses ground");
    check(center.footprint > 0.5F, "footprint mask populated");
    check(rim.height > 0.0F && rim.ridge > 0.2F, "displaced rim raised around footprint");

    // Normal should point upward on average and be unit length.
    const float nLen = std::sqrt(center.normal.x * center.normal.x + center.normal.y * center.normal.y +
                                 center.normal.z * center.normal.z);
    check(std::abs(nLen - 1.0F) < 1e-4F && center.normal.y > 0.0F, "unit upward normal");

    // Wheel track segment stamps rut and travel direction.
    snow.stamp_wheel_segment(-2.0F, 1.5F, 2.0F, 1.5F, 0.35F, 0.9F);
    GroundQueryResult track{};
    check(snow.query(0.0F, 1.5F, track), "track query in bounds");
    check(track.height < -0.05F && track.rut > 0.5F && track.direction.x > 0.9F, "wheel track state");

    // Reduced mip retains narrow wheel rut visibility.
    const auto mip = snow.build_reduced_mip();
    check(mip.columns == 33U && mip.rows == 33U, "reduced mip size");
    float maxMipRut = 0.0F;
    for (float r : mip.rut) maxMipRut = std::max(maxMipRut, r);
    check(maxMipRut >= 0.5F, "reduced mip retains wheel rut evidence");

    // RGBA8 imprint packing.
    const auto rgba = snow.pack_imprint_rgba8();
    check(rgba.size() == 65U * 65U * 4U, "imprint RGBA8 size");

    // Recovery relaxes depression towards base height.
    const float before = center.height;
    snow.step_recovery(20.0F, 0.1F);
    GroundQueryResult after{};
    check(snow.query(0.0F, 0.0F, after) && after.height > before, "recovery relaxes imprint");
    // Non-finite stamps are ignored without corrupting the grid.
    const float hBeforeNan = after.height;
    snow.stamp_footprint(std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F, 0.2F, 0.2F, 1.0F);
    snow.stamp_wheel_segment(0.0F, 0.0F, std::numeric_limits<float>::infinity(), 0.0F, 0.2F, 1.0F);
    GroundQueryResult afterNan{};
    check(snow.query(0.0F, 0.0F, afterNan) && afterNan.height == hBeforeNan, "non-finite stamps ignored");

    // Huge-but-finite coordinates must not overflow the grid-index cast.
    snow.stamp_footprint(3e38F, -3e38F, 0.0F, 3e38F, 3e38F, 1.0F);
    snow.stamp_wheel_segment(-3e38F, 0.0F, 3e38F, 0.0F, 3e38F, 1.0F);
    GroundQueryResult afterHuge{};
    check(snow.query(0.0F, 0.0F, afterHuge) && std::isfinite(afterHuge.height),
          "huge finite stamps stay finite");
    if (failures == 0) std::cout << "deformable ground tests passed\n";
    return failures == 0 ? 0 : 1;
}
