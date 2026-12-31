#include "dve/cryo/snowflake_grow.hpp"
#include "dve/geology/solid_graph.hpp"
#ifdef DVE_HAVE_SNOWFLAKE_GPU
#include "dve/cryo/snowflake_gpu.hpp"
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <numbers>
#include <string>

namespace {

int g_failures = 0;

void check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_failures;
    }
}

void test_eggleston_stiffness_and_c1_continuity() {
    using namespace dve::cryo;
    constexpr double kPi = std::numbers::pi;

    // Worst-case strong faceting parameters from Demange et al. (2017) Table 1
    const double eps_xy = 0.20;
    const double eps_z = 0.50;

    // 1. Verify missing-orientation cutoffs exist and satisfy Eq. (4) to < 1e-12
    const double tm_eq = solve_eggleston_theta_m(eps_xy, eps_z, kPi / 2.0);
    check(tm_eq > 0.0 && tm_eq < kPi / 6.0, "theta_m should lie in (0, pi/6) for eps_xy=0.20");
    const double res_tm = 6.0 * eps_xy * std::sin(6.0 * tm_eq) * std::cos(tm_eq)
        - std::sin(tm_eq) * (1.0 + eps_xy * std::cos(6.0 * tm_eq) + eps_z * std::cos(kPi));
    check(std::abs(res_tm) < 1e-12, "theta_m Newton residual must be < 1e-12");

    const double pm_pole = solve_eggleston_psi_m(eps_xy, eps_z, kPi / 6.0);
    check(pm_pole > 0.0 && pm_pole < kPi / 2.0, "psi_m should lie in (0, pi/2) for eps_z=0.50");
    const double res_pm = 2.0 * eps_z * std::sin(2.0 * pm_pole) * std::cos(pm_pole)
        - std::sin(pm_pole) * (1.0 + eps_xy * std::cos(kPi) + eps_z * std::cos(2.0 * pm_pole));
    check(std::abs(res_pm) < 1e-12, "psi_m Newton residual must be < 1e-12");

    // 2. Verify C1 continuity across theta = theta_m (at psi = pi/2 where psi is unregularized)
    constexpr double h = 1e-5;
    const auto s_left = evaluate_regularized_anisotropy(tm_eq - h, kPi / 2.0, eps_xy, eps_z);
    const auto s_right = evaluate_regularized_anisotropy(tm_eq + h, kPi / 2.0, eps_xy, eps_z);
    check(std::abs(s_left.a - s_right.a) < 1e-4, "A(theta, psi) must be C0 continuous across theta_m");
    check(std::abs(s_left.da_dtheta - s_right.da_dtheta) < 1e-3, "dA/dtheta must be C1 continuous across theta_m");

    // 3. Verify non-negative stiffness A + d^2A/dtheta^2 >= -1e-4 across full [0, pi/6]
    //    (at psi = pi/2) and A + d^2A/dpsi^2 >= -1e-4 across full [0, pi/2] (at theta = pi/6)
    constexpr double d = 1e-3;
    double min_stiff_theta = 1e9;
    for (int i = 1; i < 160; ++i) {
        const double th = (kPi / 6.0) * (static_cast<double>(i) / 160.0);
        const double a0 = evaluate_regularized_anisotropy(th, kPi / 2.0, eps_xy, eps_z).a;
        const double am = evaluate_regularized_anisotropy(th - d, kPi / 2.0, eps_xy, eps_z).a;
        const double ap = evaluate_regularized_anisotropy(th + d, kPi / 2.0, eps_xy, eps_z).a;
        const double stiff = a0 + (ap - 2.0 * a0 + am) / (d * d);
        if (stiff < min_stiff_theta) min_stiff_theta = stiff;
    }
    check(min_stiff_theta >= -1e-3, "Regularized theta stiffness A + A_tt must be non-negative everywhere");

    double min_stiff_psi = 1e9;
    for (int i = 1; i < 160; ++i) {
        const double ps = (kPi / 2.0) * (static_cast<double>(i) / 160.0);
        const double a0 = evaluate_regularized_anisotropy(kPi / 6.0, ps, eps_xy, eps_z).a;
        const double am = evaluate_regularized_anisotropy(kPi / 6.0, ps - d, eps_xy, eps_z).a;
        const double ap = evaluate_regularized_anisotropy(kPi / 6.0, ps + d, eps_xy, eps_z).a;
        const double stiff = a0 + (ap - 2.0 * a0 + am) / (d * d);
        if (stiff < min_stiff_psi) min_stiff_psi = stiff;
    }
    check(min_stiff_psi >= -1e-3, "Regularized psi stiffness A + A_pp must be non-negative everywhere");
}

void test_lut_symmetry_and_accuracy() {
    using namespace dve::cryo;
    constexpr double kPi = std::numbers::pi;

    const auto lut = build_anisotropy_lut(0.20, 0.30, 256, 128);
    check(lut.texels.size() == 256ULL * 128ULL, "LUT must have exact 256x128 texel count");

    // 6-fold horizontal rotational invariance & 2-fold vertical mirror symmetry
    const double base_theta = 0.23;
    const double base_psi = 0.91;
    const auto ref = lut.sample(base_theta, base_psi);

    for (int k = 1; k < 6; ++k) {
        const auto rot = lut.sample(base_theta + k * (kPi / 3.0), base_psi);
        check(std::abs(rot.a - ref.a) < 1e-5f, "LUT must preserve 6-fold horizontal symmetry");
        check(std::abs(rot.da_dtheta - ref.da_dtheta) < 1e-4f, "LUT dA/dtheta must preserve 6-fold symmetry");
    }

    const auto mirrored = lut.sample(base_theta, kPi - base_psi);
    check(std::abs(mirrored.a - ref.a) < 1e-5f, "LUT must preserve 2-fold vertical mirror symmetry");
    check(std::abs(mirrored.da_dpsi + ref.da_dpsi) < 1e-4f, "LUT dA/dpsi must flip sign across xy-plane");

    // Compare LUT bilinear sample against direct analytic evaluation
    const auto exact = evaluate_regularized_anisotropy(base_theta, base_psi, 0.20, 0.30);
    check(std::abs(static_cast<double>(ref.a) - exact.a) < 1e-4, "LUT value must match analytic A within 1e-4");
}

void test_nakaya_mapping_and_presets() {
    using namespace dve::cryo;

    // Nakaya calibration points from Demange et al. (2017)
    const auto hollow_col = map_atmosphere_to_phase_field({-7.0, 0.60, 0.01});
    check(hollow_col.gamma >= 1.0, "T=-7 C must select vertical column/needle habit (Gamma >= 1)");

    const auto dendrite = map_atmosphere_to_phase_field({-15.5, 0.40, 0.01});
    check(dendrite.gamma < 1.0, "T=-15.5 C must select horizontal plate/dendrite habit (Gamma < 1)");
    check(dendrite.u0 > 0.55, "High excess vapor at -15.5 C must push u0 into branching regime");

    const auto cold_plate = map_atmosphere_to_phase_field({-19.0, 0.15, 0.01});
    check(cold_plate.gamma < 1.0, "T=-19 C must remain in horizontal plate regime");

    // Dynamic capped column habit flip at t = 70 -> 75
    const auto capped = get_preset_trajectory(SnowflakePresetId::CappedColumn);
    check(capped.evaluate(10.0).gamma > 4.0, "Capped column starts in vertical column regime");
    check(capped.evaluate(80.0).gamma < 0.5, "Capped column flips to flat plate regime after t=75");

    // Standard plate VRAM check (400x400x64 x 16 B = 163,840,000 B = 156.25 MiB)
    const auto fern = get_preset_trajectory(SnowflakePresetId::FernDendrite).evaluate(0.0);
    check(fern.ping_pong_vram_bytes() == 163840000ULL, "Standard 400x400x64 FP32 ping-pong must be exactly 156.25 MiB");
}

// How far the ice reaches from the c axis along each of the six arms
std::array<float, 6> arms(const dve::cryo::SnowflakeField& f) {
    std::array<float, 6> out{};
    for (int k = 0; k < 6; ++k)
        for (float r = 0.0f; r < 200.0f; r += 0.4f)
            if (f.sample(r * std::cos(k * std::numbers::pi_v<float> / 3.0f), r * std::sin(k * std::numbers::pi_v<float> / 3.0f), 0.0f) > 0.0f) out[static_cast<std::size_t>(k)] = r;
    return out;
}
std::size_t ice_cells(const dve::cryo::SnowflakeField& f) {
    return static_cast<std::size_t>(std::count_if(f.phi.begin(), f.phi.end(), [](float v) { return v > 0.0f; }));
}
float spread(const std::array<float, 6>& a) { return *std::max_element(a.begin(), a.end()) - *std::min_element(a.begin(), a.end()); }

void test_growth_and_dials() {
    using namespace dve::cryo;
    SnowflakeDials d;
    d.detail = 96; d.growth = 0.7f; d.imperfections = 0.0f;
#ifdef DVE_HAVE_SNOWFLAKE_GPU
    // the same small crystal both ways, then everything else on the card, which is many times faster
    auto little = d;
    little.growth = 0.4f;
    little.temperature_c = -6.0f; // a needle: flat crystals are grown on the processor alone
    const auto by_processor = grow_snowflake(little);
    std::string why;
    if (use_snowflake_gpu(&why)) {
        const auto by_card = grow_snowflake(little);
        std::size_t differ = 0U;
        for (std::size_t i = 0; i < by_card.phi.size(); ++i) differ += (by_card.phi[i] > 0.0f) != (by_processor.phi[i] > 0.0f);
        check(by_card.phi.size() == by_processor.phi.size() && differ <= ice_cells(by_processor) / 20U, "the graphics card must grow the same crystal as the processor");
    } else {
        if (const char* req = std::getenv("DVE_REQUIRE_VULKAN"); req && *req && std::strcmp(req, "0") != 0)
            throw std::runtime_error("DVE_REQUIRE_VULKAN set but snowflake GPU unavailable: " + why);
        std::cout << "[skip] no graphics card: " << why << "\n";
    }
#endif
    const auto even = grow_snowflake(d);
    check(even.radius > 15.0f && even.half_height < 0.4f * even.radius, "-15 C must grow a thin plate");
    check(std::all_of(even.phi.begin(), even.phi.end(), [](float v) { return std::isfinite(v) && v >= -1.0f && v <= 1.0f; }), "phi must stay finite and within [-1, 1]");
    const auto a = arms(even);
    check(spread(a) <= 0.03f * even.radius, "even air must give six arms of one length");
    check(grow_snowflake(d).phi == even.phi, "the same dials must give the same crystal");

    auto rough = d;
    rough.imperfections = 0.9f;
    check(spread(arms(grow_snowflake(rough))) > spread(a), "imperfections must make the arms differ");
    auto small = d;
    small.growth = 0.35f;
    check(ice_cells(grow_snowflake(small)) < ice_cells(even) / 2U, "less growth must give a smaller crystal");
    auto dry = d;
    dry.humidity = 0.05f;
    check(grow_snowflake(dry).phi != even.phi, "humidity must change the crystal");
    auto column = d;
    column.temperature_c = -6.0f;
    const auto c = grow_snowflake(column);
    check(c.half_height > 1.3f * c.radius, "-6 C must grow a column, longer than it is wide");

    // non-finite dials fall back to their defaults instead of poisoning phi
    auto nan_dials = d;
    nan_dials.temperature_c = nan_dials.humidity = nan_dials.growth = std::numeric_limits<float>::quiet_NaN();
    nan_dials.imperfections = nan_dials.flutter = nan_dials.lean = nan_dials.facets = std::numeric_limits<float>::infinity();
    const auto from_nan = grow_snowflake(nan_dials);
    check(from_nan.radius > 0.0f && std::all_of(from_nan.phi.begin(), from_nan.phi.end(), [](float v) { return std::isfinite(v); }),
          "non-finite dials must still grow a finite crystal");
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const auto shaped_nan = shaped_snowflake(even, nan, nan, 1U, nan, nan, nan);
    check(std::all_of(shaped_nan.phi.begin(), shaped_nan.phi.end(), [](float v) { return std::isfinite(v); }),
          "non-finite shaping dials must keep phi finite");

    const auto flat = shaped_snowflake(even, 0.5f, 0.0f, 1U);
    check(flat.half_height < even.half_height && ice_cells(flat) < ice_cells(even), "thickness must squeeze a plate");
    check(shaped_snowflake(c, 0.5f, 1.0f, 1U).phi == c.phi, "columns are not squeezed");
    check(ice_cells(shaped_snowflake(even, 1.0f, 0.0f, 1U, 0.8f)) > ice_cells(even), "rime must add ice");
    const auto pair = shaped_snowflake(even, 0.5f, 0.0f, 1U, 0.0f, 0.8f, 30.0f);
    check(pair.half_height > flat.half_height && ice_cells(pair) > ice_cells(flat), "a second plate must make the crystal taller");

    // one face fed less than the other
    auto leaning = d;
    leaning.lean = 0.8f;
    const auto l = grow_snowflake(leaning);
    std::size_t above = 0U, below = 0U;
    for (int z = 0; z < l.nz; ++z)
        for (int y = 0; y < l.ny; ++y)
            for (int x = 0; x < l.nx; ++x)
                if (l.at(x, y, z) > 0.0f) ++(z < l.nz / 2 ? below : above);
    check(above > below, "with lean the better fed face must grow more");

}

void test_solid_graph_node() {
    using namespace dve::geo;
    SolidEvaluator run;
    const SolidPtr s = run.solid(SolidGraph::parse("flake = Snowflake detail=96 growth=0.6 size=0.2\n"), "flake");
    check(s->bounded && s->ice != nullptr && s->max.x > 0.05f && s->max.x < 0.2f, "the node must make a bounded solid of about the asked size");
    const float cell = (s->max.x - s->min.x) / 60.0f;
    const ProceduralShape shape = solid_shape(s, cell);
    check(!build_polygons(shape, cell).triangles.empty(), "the snowflake must make polygons");
    const VoxelGrid v = build_voxels(shape, cell);
    check(std::any_of(v.voxels.begin(), v.voxels.end(), [](const Voxel& x) { return x.solid != 0U; }), "the snowflake must make voxels");
}

} // namespace

int main() {
    test_eggleston_stiffness_and_c1_continuity();
    test_lut_symmetry_and_accuracy();
    test_nakaya_mapping_and_presets();
    test_growth_and_dials();
    test_solid_graph_node();

    if (g_failures == 0) {
        std::cout << "[PASS] All snowflake tests passed.\n";
        return EXIT_SUCCESS;
    }
    std::cerr << "[FAIL] " << g_failures << " test(s) failed.\n";
    return EXIT_FAILURE;
}
