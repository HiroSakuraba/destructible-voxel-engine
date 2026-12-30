#include "dve/ppf_contact_solver.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

namespace {

int gFailures = 0;
void check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << '\n';
        ++gFailures;
    }
}

void test_barriers() {
    using namespace dve;
    // Cubic barrier finite-difference gradient & curvature check.
    const float ghat = 0.02F;
    const float offset = 0.002F;
    const float g = 0.01F;
    const float h = 1.0e-4F;
    const auto e0 = ppf_evaluate_barrier(PpfBarrierKind::Cubic, g, ghat, offset);
    const auto ePlus = ppf_evaluate_barrier(PpfBarrierKind::Cubic, g + h, ghat, offset);
    const auto eMinus = ppf_evaluate_barrier(PpfBarrierKind::Cubic, g - h, ghat, offset);
    const float fdGrad = (ePlus.energy - eMinus.energy) / (2.0F * h);
    const float fdCurv = (ePlus.gradient - eMinus.gradient) / (2.0F * h);
    check(e0.energy > 0.0F && e0.gradient < 0.0F && e0.curvature > 0.0F, "cubic barrier signs");
    check(std::abs(e0.gradient - fdGrad) < 1.0e-3F, "cubic barrier gradient matches FD");
    check(std::abs(e0.curvature - fdCurv) < 2.0e-2F, "cubic barrier curvature matches FD");

    // Outside ghat + offset -> zero.
    const auto outside = ppf_evaluate_barrier(PpfBarrierKind::Cubic, ghat + offset + 1.0e-3F, ghat, offset);
    check(outside.energy == 0.0F && outside.gradient == 0.0F && outside.curvature == 0.0F,
          "cubic barrier vanishes past ghat");

    // Quadratic & log barriers active inside gap.
    const auto q = ppf_evaluate_barrier(PpfBarrierKind::Quadratic, g, ghat, offset);
    const auto l = ppf_evaluate_barrier(PpfBarrierKind::Logarithm, g, ghat, offset);
    check(q.energy > 0.0F && q.gradient < 0.0F && q.curvature == 2.0F, "quadratic barrier");
    check(l.energy > 0.0F && l.gradient < 0.0F && l.curvature > 0.0F, "log barrier");
}

void test_closest_points() {
    using namespace dve;
    // Point-Triangle interior hit.
    const auto pt = ppf_point_triangle_closest(
        {0.25F, 0.5F, 0.25F}, {0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 1.0F});
    check(std::abs(pt.distance - 0.5F) < 1.0e-5F, "PT distance");
    check(std::abs(pt.normal.y - 1.0F) < 1.0e-5F, "PT normal");

    // Skew Edge-Edge hit at crossing point (0.5, 0, 0.5) vs (0.5, 0.25, 0.5).
    const auto ee = ppf_edge_edge_closest(
        {0.0F, 0.25F, 0.5F}, {1.0F, 0.25F, 0.5F},
        {0.5F, 0.0F, 0.0F}, {0.5F, 0.0F, 1.0F});
    check(std::abs(ee.distance - 0.25F) < 1.0e-5F, "EE distance");
    check(std::abs(ee.weights[0] - 0.5F) < 1.0e-4F && std::abs(ee.weights[2] - 0.5F) < 1.0e-4F,
          "EE barycentric weights");
}

void test_accd_and_friction() {
    using namespace dve;
    // Fast vertex moving from y=0.5 down to y=-0.5 through a static floor triangle at y=0.
    // Exact impact at t = 0.5; ACCD must return strictly conservative toi in (0, 0.5).
    const float toi = ppf_point_triangle_ccd(
        {0.25F, 0.5F, 0.25F}, {0.25F, -0.5F, 0.25F},
        {0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 1.0F},
        {0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 1.0F},
        0.0F);
    check(toi > 0.35F && toi < 0.5F, "PT ACCD conservative TOI < 0.5");

    // Skew edges passing through each other at t = 0.5.
    const float eeToi = ppf_edge_edge_ccd(
        {0.0F, 0.5F, 0.5F}, {1.0F, 0.5F, 0.5F},
        {0.5F, 0.0F, 0.0F}, {0.5F, 0.0F, 1.0F},
        {0.0F, -0.5F, 0.5F}, {1.0F, -0.5F, 0.5F},
        {0.5F, 0.0F, 0.0F}, {0.5F, 0.0F, 1.0F},
        0.0F);
    check(eeToi > 0.35F && eeToi < 0.5F, "EE ACCD conservative TOI < 0.5");

    // Friction opposes tangential motion along X when normal is +Y and contact pushes -Y.
    const auto fr = ppf_friction_response({0.0F, -10.0F, 0.0F}, {0.05F, -0.01F, 0.0F},
                                          {0.0F, 1.0F, 0.0F}, 0.5F, 1.0e-4F);
    check(fr.normalForce > 9.9F && fr.gradient.x > 4.9F && std::abs(fr.gradient.y) < 1.0e-4F,
          "Coulomb friction opposes tangent slip with zero normal component");
}

void test_mesh_contact_resolution() {
    using namespace dve;
    // Dynamic vertex 3 falling rapidly toward static triangle (0,1,2) at y=0.
    const std::vector<Float3> prev{
        {0.0F, 0.0F, 0.0F}, {2.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 2.0F},
        {0.4F, 0.08F, 0.4F},
    };
    std::vector<Float3> cand{
        {0.0F, 0.0F, 0.0F}, {2.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 2.0F},
        {0.5F, -0.20F, 0.4F}, // would tunnel right through y=0 without ACCD
    };
    const std::vector<float> invMass{0.0F, 0.0F, 0.0F, 1.0F};
    const std::vector<std::array<std::uint32_t, 3>> tris{{0U, 1U, 2U}};

    PpfContactSolverSettings cfg{};
    cfg.contactGap = 0.02F;
    cfg.contactOffset = 0.002F;
    cfg.stiffness = 2000.0F;
    cfg.frictionMu = 0.4F;
    const auto stats = ppf_resolve_mesh_contacts(prev, cand, invMass, tris, 1.0F / 60.0F, cfg);
    check(stats.minTimeOfImpact > 0.0F && stats.minTimeOfImpact < 0.35F,
          "mesh contact ACCD detected impending tunnel");
    check(cand[3].y > cfg.contactOffset,
          "dynamic vertex remained strictly above floor triangle (no penetration)");

    // Regression: lineSearchMaxT < 1 with no pair in range must not scale
    // dynamic displacement (minToi stays at lineSearchMaxT, not a hit).
    std::vector<Float3> prevFar{{-1.0F, 0.0F, -1.0F}, {1.0F, 0.0F, -1.0F},
                                {0.0F, 0.0F, 1.0F}, {0.0F, 5.0F, 0.0F}};
    std::vector<Float3> candFar = prevFar;
    candFar[3] = {0.0F, 4.0F, 0.0F};
    PpfContactSolverSettings farCfg{};
    farCfg.ccd.lineSearchMaxT = 0.5F;
    (void)ppf_resolve_mesh_contacts(prevFar, candFar, invMass, tris, 1.0F / 60.0F, farCfg);
    check(candFar[3].y == 4.0F, "no-contact step with lineSearchMaxT<1 leaves displacement unscaled");

    // Regression: NaN friction inputs / infinite dt must not produce NaN.
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const auto frNan = ppf_friction_response({0.0F, -10.0F, 0.0F}, {0.01F, 0.0F, 0.0F},
                                             {0.0F, 1.0F, 0.0F}, 0.5F, qnan);
    check(std::isfinite(frNan.gradient.x) && std::isfinite(frNan.lambda),
          "NaN minDx friction stays finite");
    std::vector<Float3> candInf = prevFar;
    (void)ppf_resolve_mesh_contacts(prevFar, candInf, invMass, tris,
                                    std::numeric_limits<float>::infinity(), farCfg);
    check(candInf[3].y == prevFar[3].y, "infinite dt is a no-op");
}

} // namespace

int main() {
    test_barriers();
    test_closest_points();
    test_accd_and_friction();
    test_mesh_contact_resolution();
    if (gFailures != 0) {
        std::cerr << "dve_ppf_contact_solver_tests: " << gFailures << " failure(s)\n";
        return 1;
    }
    std::cout << "dve_ppf_contact_solver_tests: PASS\n";
    return 0;
}
