#include "dve/terrain_locomotion.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>

namespace {

int gFailures = 0;
void check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << '\n';
        ++gFailures;
    }
}

float dist3(const dve::Float3& a, const dve::Float3& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

void test_two_bone_ik() {
    using namespace dve;
    const Float3 hip{0.0F, 1.0F, 0.0F};
    const Float3 target{0.0F, 0.25F, 0.1F};
    const auto ik = solve_two_bone_leg_ik(hip, target, {0.0F, 0.0F, 1.0F}, 0.5F, 0.5F);
    check(ik.reachedTarget, "IK reached valid target");
    check(std::abs(dist3(ik.hipWorld, ik.kneeWorld) - 0.5F) < 1.0e-4F, "upper bone length preserved");
    check(std::abs(dist3(ik.kneeWorld, ik.ankleWorld) - 0.5F) < 1.0e-4F, "lower bone length preserved");
    check(dist3(ik.ankleWorld, target) < 1.0e-3F, "ankle meets target");
    check(ik.kneeWorld.z > 0.05F, "knee bends toward +Z pole vector");

    // Regression: NaN/inf leg lengths must not poison the pose.
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const auto ikNan = solve_two_bone_leg_ik(hip, target, {0.0F, 0.0F, 1.0F}, qnan,
                                             std::numeric_limits<float>::infinity());
    check(std::isfinite(ikNan.kneeWorld.x) && std::isfinite(ikNan.ankleWorld.y),
          "NaN/inf leg lengths stay finite");
}

void test_biped_walk_on_slope_and_deformable_ground() {
    using namespace dve;
    DeformableGround ground(64U, 64U, 16.0F, 16.0F, 0.0F, 0.0F, GroundMaterial::Snow);
    // Ramp climbing gently along +Z: height = 0.2 * z.
    for (std::uint32_t r = 0U; r < ground.rows(); ++r) {
        const float wz = ground.z0() + static_cast<float>(r) * ground.dz();
        for (std::uint32_t c = 0U; c < ground.columns(); ++c) {
            ground.set_base_height(c, r, 0.2F * wz);
        }
    }

    auto sampler = make_deformable_ground_sampler(ground);
    auto solver = TerrainLocomotionSolver::make_biped(0.92F, 0.15F);
    LocomotionBodyInput body{};
    body.rootPosition = {0.0F, 0.0F, -2.0F};
    body.velocity = {0.0F, 0.0F, 1.5F};
    body.yawRadians = 0.0F;
    body.grounded = true;
    solver.reset(body, sampler);

    std::uint32_t touchdowns = 0U;
    bool sawAlternatingSwing = false;
    bool sawBothSwinging = false;
    const float dt = 1.0F / 60.0F;
    for (int step = 0; step < 180; ++step) {
        body.rootPosition.z += body.velocity.z * dt;
        GroundQueryResult q{};
        if (ground.query(body.rootPosition.x, body.rootPosition.z, q)) body.rootPosition.y = q.height;
        const auto& pose = solver.update(dt, body, sampler, &ground);
        if (pose.legs[0].swinging && pose.legs[1].swinging) sawBothSwinging = true;
        if (pose.legs[0].swinging != pose.legs[1].swinging) sawAlternatingSwing = true;
        for (const auto& leg : pose.legs) {
            if (leg.justPlanted) ++touchdowns;
        }
    }
    check(!sawBothSwinging, "biped never swings both feet simultaneously");
    check(sawAlternatingSwing, "biped alternates swing legs");
    check(touchdowns >= 4U, "biped planted at least 4 footsteps across 3s walk");

    // Verify footprints were actually stamped into the deformable snow along the path!
    float maxFootprint = 0.0F;
    for (float z = -1.5F; z <= 2.2F; z += 0.1F) {
        for (float x : {-0.15F, 0.15F}) {
            GroundQueryResult q{};
            if (ground.query(x, z, q)) {
                maxFootprint = std::max(maxFootprint, q.footprint);
            }
        }
    }
    check(maxFootprint > 0.2F, "locomotion touchdowns stamped footprints into DeformableGround");
}

void test_quadruped_uneven_step() {
    using namespace dve;
    auto stairSampler = [](const Float3& probe, float) -> std::optional<TerrainGroundSample> {
        const float h = probe.z > 0.5F ? 0.30F : 0.0F;
        return TerrainGroundSample{h, {0.0F, 1.0F, 0.0F}, true};
    };
    auto quad = TerrainLocomotionSolver::make_quadruped();
    LocomotionBodyInput body{};
    body.rootPosition = {0.0F, 0.0F, 0.2F};
    body.velocity = {0.0F, 0.0F, 1.2F};
    quad.reset(body, stairSampler);
    const auto& pose = quad.update(1.0F / 60.0F, body, stairSampler);
    check(pose.legs.size() == 4U, "quadruped has 4 legs");
    // Front legs (z = +0.48 + 0.2 = 0.68 > 0.5) should rest on the 0.30m step while rear legs rest at 0m.
    check(pose.legs[0].footWorld.y > 0.25F && pose.legs[2].footWorld.y < 0.05F,
          "quadruped front legs plant on elevated step while rear legs stay on lower ground");
}

void test_robustness() {
    using namespace dve;
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    TerrainLocomotionConfig cfg{};
    cfg.maxStrideLength = 0.1F;      // inverted vs 0.2 floor
    cfg.maxBankRadians = -1.0F;      // inverted clamp bounds
    cfg.maxPelvisDropMeters = -1.0F;
    cfg.pelvisSmoothRate = -5.0F;    // would diverge unclamped
    auto solver = TerrainLocomotionSolver::make_biped(0.92F, 0.14F, cfg);
    LocomotionBodyInput body{};
    body.rootPosition = {0.0F, 0.92F, 0.0F};
    body.velocity = {qnan, 0.0F, std::numeric_limits<float>::infinity()};
    body.yawRateRadiansPerSec = qnan;
    const TerrainGroundSampler flat =
        [](const Float3&, float) -> std::optional<TerrainGroundSample> {
        return TerrainGroundSample{0.0F, {0.0F, 1.0F, 0.0F}, true};
    };
    solver.reset(body, flat);
    const auto& pose = solver.update(1.0F / 60.0F, body, flat);
    check(std::isfinite(pose.pelvisOffsetY) && std::isfinite(pose.bankRollRadians) &&
              std::isfinite(pose.gaitPhase),
          "NaN velocity/yaw-rate with inverted config stays finite");
    check(std::isfinite(pose.legs[0].footWorld.y), "foot stays finite");
    // Non-finite root holds last pose instead of poisoning it.
    body.rootPosition = {qnan, 0.0F, 0.0F};
    const auto& held = solver.update(1.0F / 60.0F, body, flat);
    check(std::isfinite(held.pelvisOffsetY) && std::isfinite(held.legs[0].footWorld.y),
          "NaN root holds finite pose");
}

} // namespace

int main() {
    test_two_bone_ik();
    test_biped_walk_on_slope_and_deformable_ground();
    test_quadruped_uneven_step();
    test_robustness();
    if (gFailures != 0) {
        std::cerr << "dve_terrain_locomotion_tests: " << gFailures << " failure(s)\n";
        return 1;
    }
    std::cout << "dve_terrain_locomotion_tests: PASS\n";
    return 0;
}
