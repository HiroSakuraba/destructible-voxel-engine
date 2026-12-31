#include "dve/gaussian_splat_lod.hpp"

#include <cmath>
#include <vector>
#include <limits>
#include <iostream>

namespace {

bool fail(const char* msg) {
    std::cerr << "[gaussian_splat_lod_test] FAIL: " << msg << "\n";
    return false;
}

bool test_moment_matched_merging_exactness() {
    // Two identical isotropic Gaussians at x=-1 and x=+1 with variance 0.25 each:
    // Law of total variance => merged mean = 0, merged var_x = 0.25 + 1.0^2 = 1.25!
    dve::GaussianSplat3D a{};
    a.mean = {-1.0F, 0.0F, 0.0F};
    a.cov = {{0.25F, 0.0F, 0.0F, 0.25F, 0.0F, 0.25F}};
    a.colorRgb = {1.0F, 0.0F, 0.0F};
    a.opacity = 0.8F;

    dve::GaussianSplat3D b = a;
    b.mean = {1.0F, 0.0F, 0.0F};
    b.colorRgb = {0.0F, 1.0F, 0.0F};

    const dve::GaussianSplat3D pair[2] = {a, b};
    const auto m = dve::merge_gaussians_moment_matched(pair);
    if (std::abs(m.mean.x) > 1e-4F || std::abs(m.cov[0] - 1.25F) > 1e-3F || std::abs(m.cov[3] - 0.25F) > 1e-3F) {
        std::cerr << "meanX=" << m.mean.x << " covXX=" << m.cov[0] << " covYY=" << m.cov[3] << "\n";
        return fail("moment-matched covariance merge did not match exact law of total variance");
    }
    if (std::abs(m.colorRgb.x - 0.5F) > 1e-3F || std::abs(m.colorRgb.y - 0.5F) > 1e-3F) {
        return fail("merged splat color did not match equal-weight average");
    }
    return true;
}

bool test_visibility_pruning_and_budget_reduction() {
    std::vector<dve::GaussianSplat3D> cloud;
    // 500 visible splats in front of camera (z = -5) + 100 invisible splats behind camera (z = +5)
    for (int i = 0; i < 500; ++i) {
        dve::GaussianSplat3D s{};
        s.mean = {
            static_cast<float>(i % 10) * 0.2F - 1.0F,
            static_cast<float>((i / 10) % 10) * 0.2F - 1.0F,
            -5.0F - static_cast<float>(i / 100) * 0.2F,
        };
        s.cov = {{0.02F, 0.0F, 0.0F, 0.02F, 0.0F, 0.02F}};
        s.opacity = (i % 25 == 0) ? 0.005F : 0.85F;  // some transparent splats to prune
        cloud.push_back(s);
    }
    for (int i = 0; i < 100; ++i) {
        dve::GaussianSplat3D behind{};
        behind.mean = {0.0F, 0.0F, 5.0F + static_cast<float>(i) * 0.1F};
        behind.opacity = 0.9F;
        cloud.push_back(behind);
    }

    const dve::SplatCameraView views[1] = {
        {{0.0F, 0.0F, 0.0F}, {0.0F, 0.0F, -1.0F}, 0.9F, 0.1F, 50.0F}
    };
    dve::GaussianSplatLodConfig cfg{};
    cfg.targetCount = 80U;
    cfg.minOpacity = 0.02F;
    cfg.minScreenFootprint = 1e-5F;

    dve::GaussianSplatLodStats stats{};
    const auto lod = dve::reduce_gaussian_splats_lod(cloud, views, cfg, &stats);
    if (stats.prunedCount < 110U) {
        std::cerr << "prunedCount=" << stats.prunedCount << "\n";
        return fail("visibility & opacity pruning did not remove behind-camera/transparent splats");
    }
    if (lod.size() > 80U || lod.empty()) {
        return fail("LOD reduction failed to meet targetCount budget");
    }
    if (stats.mergedGroups == 0U) {
        return fail("expected moment-matched spatial merging to occur");
    }
    return true;
}


// Regression (#312 review): NaN-mean splats are pruned, huge spread is safe.
bool test_nan_mean_and_huge_spread() {
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    std::vector<dve::GaussianSplat3D> splats;
    for (int i = 0; i < 40; ++i) {
        dve::GaussianSplat3D s{};
        s.mean = {static_cast<float>(i) * 0.1F, 0.0F, 0.0F};
        s.cov = {{0.01F, 0.0F, 0.0F, 0.01F, 0.0F, 0.01F}};
        s.opacity = 0.9F;
        splats.push_back(s);
    }
    dve::GaussianSplat3D nanSplat = splats[0];
    nanSplat.mean = {qnan, qnan, qnan};
    splats.push_back(nanSplat);
    dve::GaussianSplat3D farSplat = splats[0];
    farSplat.mean = {1e30F, 0.0F, 0.0F};
    splats.push_back(farSplat);
    dve::GaussianSplatLodConfig cfg{};
    cfg.targetCount = 8U;
    cfg.mergeCellSize = 1e-4F;
    dve::GaussianSplatLodStats stats{};
    const auto out = dve::reduce_gaussian_splats_lod(splats, {}, cfg, &stats);
    if (out.size() > 8U) return fail("LOD output exceeded target with NaN/huge splats");
    for (const auto& s : out) {
        if (!std::isfinite(s.mean.x) || !std::isfinite(s.mean.y) || !std::isfinite(s.mean.z)) {
            return fail("LOD output contains non-finite mean");
        }
    }
    return true;
}

}  // namespace

int main() {
    if (!test_moment_matched_merging_exactness()) return 1;
    if (!test_visibility_pruning_and_budget_reduction()) return 1;
    if (!test_nan_mean_and_huge_spread()) return 1;
    std::cout << "[gaussian_splat_lod_test] All 3 tests passed.\n";
    return 0;
}
