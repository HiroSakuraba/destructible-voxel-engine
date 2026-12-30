#include "dve/terrain_erosion.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <iostream>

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

    TerrainHeightfield field;
    field.size = 48;
    field.cellMeters = 1.0F;
    field.heights.resize(static_cast<std::size_t>(field.size) * field.size);
    for (std::uint32_t z = 0; z < field.size; ++z) {
        for (std::uint32_t x = 0; x < field.size; ++x) {
            const float dx = (static_cast<float>(x) - 23.5F) / 24.0F;
            const float dz = (static_cast<float>(z) - 23.5F) / 24.0F;
            field.at(x, z) = std::max(0.0F, 18.0F * (1.0F - dx * dx - dz * dz));
        }
    }

    const auto flow = compute_terrain_flow(field, 0.1F, 7U);
    check(flow.order.size() == field.heights.size(), "flow covers all cells");
    float maxArea = 0.0F;
    for (float a : flow.area) maxArea = std::max(maxArea, a);
    check(maxArea > 10.0F, "drainage area accumulates downhill");

    const float peakBefore = field.at(24, 24);
    StreamPowerParams sp;
    sp.iterations = 5;
    sp.wearRate = 0.04F;
    erode_stream_power(field, sp);
    check(field.at(24, 24) < peakBefore, "stream-power erosion lowers ridge");

    DropletErosionParams dp;
    dp.droplets = 1500;
    dp.seed = 99ULL;
    erode_droplets(field, dp);
    bool finite = true;
    for (float h : field.heights) if (!std::isfinite(h)) finite = false;
    check(finite, "droplet erosion stays finite");

    slump_thermal(field, 0.65F, 6);
    apply_bedded_strata(field, {2.0F, 0.5F, 0.3F});
    for (float h : field.heights) if (!std::isfinite(h)) finite = false;
    check(finite, "thermal slump and bedded strata stay finite");

    // NaN parameters/heights are rejected, not UB.
    {
        TerrainHeightfield nanField;
        nanField.size = 16;
        nanField.heights.assign(256, 1.0F);
        DropletErosionParams dp;
        dp.inertia = std::numeric_limits<float>::quiet_NaN();
        erode_droplets(nanField, dp);
        check(nanField.heights[0] == 1.0F, "NaN droplet inertia rejected");
        nanField.heights[5] = std::numeric_limits<float>::quiet_NaN();
        check(compute_terrain_flow(nanField).order.empty(), "NaN heights rejected by flow");
        StreamPowerParams sp;
        sp.dt = -1.0F;
        erode_stream_power(nanField, sp);
        slump_thermal(nanField, std::numeric_limits<float>::quiet_NaN(), 4);
        apply_bedded_strata(nanField, {std::numeric_limits<float>::infinity(), 0.5F, 0.3F});
        check(std::isnan(nanField.heights[5]), "invalid erosion params leave field untouched");
    }
    if (failures == 0) std::cout << "terrain erosion tests passed\n";
    return failures == 0 ? 0 : 1;
}
