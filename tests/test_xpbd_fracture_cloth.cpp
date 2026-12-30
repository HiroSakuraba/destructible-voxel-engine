#include "dve/xpbd_fracture_cloth.hpp"

#include <cmath>
#include <limits>
#include <iostream>
#include <cstdint>

namespace {

bool fail(const char* msg) {
    std::cerr << "[xpbd_fracture_cloth_test] FAIL: " << msg << "\n";
    return false;
}

bool test_cloth_wind_hold_and_tearing() {
    // 1. Soft spring-held cotton flag blowing in wind stays finite and displaces in +Z
    auto flag = dve::XpbdClothMesh::make_grid(8U, 6U, 1.4F, 1.0F, {0.0F, 2.0F, 0.0F}, dve::ClothFabricPreset::Silk);
    for (std::uint32_t row = 0U; row < 6U; ++row) {
        flag.set_vertex_hold(row * 8U, -1.0F, flag.positions()[row * 8U]);  // hard pin left edge
    }
    for (int i = 0; i < 60; ++i) {
        (void)flag.step(1.0F / 60.0F, {0.0F, -9.81F, 0.0F}, {0.0F, 0.0F, 8.0F});
    }
    const auto& freeTip = flag.positions()[7U];
    if (!std::isfinite(freeTip.z) || freeTip.z < 0.15F) {
        std::cerr << "freeTip.z=" << freeTip.z << "\n";
        return fail("silk cloth did not billow downwind under aerodynamic drag");
    }

    // 2. Pulling opposite edges past silk's tear strain threshold snaps edges cleanly
    auto strip = dve::XpbdClothMesh::make_grid(6U, 3U, 1.0F, 0.4F, {0.0F, 1.0F, 0.0F}, dve::ClothFabricPreset::Silk);
    for (std::uint32_t r = 0U; r < 3U; ++r) {
        strip.set_vertex_hold(r * 6U, -1.0F, {0.0F, 1.0F - static_cast<float>(r) * 0.2F, 0.0F});
        strip.set_vertex_hold(r * 6U + 5U, -1.0F, {2.5F, 1.0F - static_cast<float>(r) * 0.2F, 0.0F});
    }
    const auto stats = strip.step(1.0F / 60.0F, {0.0F, 0.0F, 0.0F});
    if (stats.totalTornEdges == 0U) {
        return fail("over-strained silk cloth failed to tear");
    }
    return true;
}

bool test_brittle_fracture_shards() {
    dve::BrittleFractureRequest req{};
    req.impactPoint = {0.0F, 0.5F, 0.5F};
    req.impactImpulseNs = 45.0F;
    req.materialToughness = 15.0F;
    req.cellCount = 32U;

    const auto shards = dve::compute_brittle_fracture_shards(req);
    if (shards.size() != 32U) return fail("expected 32 generated shards");
    std::uint32_t detachedCount = 0U;
    for (const auto& s : shards) {
        if (!std::isfinite(s.linearVelocity.x) || s.massKg <= 0.0F) {
            return fail("invalid shard kinematics or mass");
        }
        if (s.detached) ++detachedCount;
    }
    if (detachedCount == 0U) return fail("high-energy impact detached zero brittle shards");
    return true;
}


// Regression (#312 review): NaN fabric spec via set_fabric stays finite.
bool test_nan_fabric_spec() {
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    auto cloth = dve::XpbdClothMesh::make_grid(6U, 5U, 1.0F, 0.8F, {0.0F, 2.0F, 0.0F},
                                               dve::ClothFabricPreset::Cotton);
    dve::ClothFabricSpec spec{};
    spec.damping = qnan;
    spec.stretchCompliance = qnan;
    spec.bendCompliance = qnan;
    spec.airDragCoeff = qnan;
    spec.tearStrainThreshold = qnan;
    cloth.set_fabric(spec);
    for (int i = 0; i < 30; ++i) {
        (void)cloth.step(1.0F / 60.0F, {0.0F, -9.81F, 0.0F}, {0.0F, 0.0F, 5.0F});
    }
    for (const auto& p : cloth.positions()) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) {
            return fail("NaN fabric spec poisoned cloth positions");
        }
    }
    return true;
}

}  // namespace

int main() {
    if (!test_cloth_wind_hold_and_tearing()) return 1;
    if (!test_brittle_fracture_shards()) return 1;
    if (!test_nan_fabric_spec()) return 1;
    std::cout << "[xpbd_fracture_cloth_test] All 3 tests passed.\n";
    return 0;
}
