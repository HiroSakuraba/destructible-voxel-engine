#include "dve/render/spatiotemporal_noise.hpp"

#include <cmath>
#include <cstddef>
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
    using namespace dve::render;

    SpatiotemporalNoiseConfig cfg;
    cfg.width = 16;
    cfg.height = 16;
    cfg.depth = 8;
    cfg.spatialFilter = SpatiotemporalSpatialFilter::Gaussian;
    cfg.spatialSigma = 1.0F;
    cfg.temporalFilter = SpatiotemporalTemporalFilter::Exponential;
    cfg.temporalAlpha = 0.25F;
    cfg.combine = SpatiotemporalCombine::Separate;
    cfg.spatialWeight = 0.5F;
    cfg.annealingSteps = 0;
    cfg.seed = 12345ULL;

    const auto baseline = generate_spatiotemporal_noise(cfg);
    const double baselineEnergy = spatiotemporal_filter_energy(baseline, cfg);

    cfg.annealingSteps = 12000;
    const auto opt = generate_spatiotemporal_noise(cfg);
    const double optEnergy = spatiotemporal_filter_energy(opt, cfg);
    check(optEnergy < baselineEnergy, "annealing reduces spatiotemporal filter energy");

    // Histogram mean remains 0.5 (stratified uniform per slice).
    double mean = 0.0;
    for (float v : opt.values) {
        check(v >= 0.0F && v < 1.0F, "sample in [0,1)");
        mean += v;
    }
    mean /= static_cast<double>(opt.values.size());
    check(std::abs(mean - 0.5) < 1e-4, "uniform mean preserved");

    // Determinism across repeated runs with identical seed.
    const auto opt2 = generate_spatiotemporal_noise(cfg);
    check(opt.values == opt2.values, "deterministic output for identical seed");

    // Product combination with Binomial spatial filter also reduces energy.
    cfg.spatialFilter = SpatiotemporalSpatialFilter::Binomial;
    cfg.combine = SpatiotemporalCombine::Product;
    cfg.annealingSteps = 0;
    const auto prodBase = generate_spatiotemporal_noise(cfg);
    cfg.annealingSteps = 6000;
    const auto prodOpt = generate_spatiotemporal_noise(cfg);
    check(spatiotemporal_filter_energy(prodOpt, cfg) < spatiotemporal_filter_energy(prodBase, cfg),
          "product + binomial annealing reduces energy");

    // R2 sequence stays in [0,1) and wraps cleanly.
    const auto r0 = r2_sequence_2d(0U);
    const auto r1 = r2_sequence_2d(1U);
    check(r0[0] >= 0.0F && r0[0] < 1.0F && r0[1] >= 0.0F && r0[1] < 1.0F, "r2 bounds");
    check(r0[0] != r1[0] && r0[1] != r1[1], "r2 advances");
    const float sr = opt.sample_r2(3U, 5U, 2U, 4U);
    const float se = opt.sample_extended(3U, 5U, 19U);
    check(sr >= 0.0F && sr < 1.0F && se >= 0.0F && se < 1.0F, "sampling helpers in range");
    check(opt.to_unorm8().size() == opt.values.size(), "unorm8 conversion size");

    // Inconsistent public aggregate must not read out of bounds.
    {
        SpatiotemporalNoiseVolume bad;
        bad.width = 32; bad.height = 32; bad.depth = 16;
        bad.values.assign(10, 0.25F);
        check(bad.sample(31U, 31U, 15U) == 0.5F, "inconsistent volume samples safely");
        check(spatiotemporal_filter_energy(bad, cfg) == 0.0, "inconsistent volume energy is 0");
        SpatiotemporalNoiseVolume empty;
        check(empty.index(1U, 2U, 3U) == 0U && empty.sample(0U, 0U, 0U) == 0.5F,
              "default volume is safe");
        SpatiotemporalNoiseConfig hugeCfg;
        hugeCfg.width = 0xFFFFFFFFU; hugeCfg.height = 0xFFFFFFFFU; hugeCfg.depth = 0xFFFFFFFFU;
        hugeCfg.spatialBoxWidth = 0xFFFFFFFFU;
        hugeCfg.spatialFilter = SpatiotemporalSpatialFilter::Box;
        hugeCfg.annealingSteps = 0U;
        const auto hugeVol = generate_spatiotemporal_noise(hugeCfg);
        check(hugeVol.consistent() && hugeVol.values.size() <= (std::size_t{1} << 24U),
              "huge noise config capped");
    }
    if (failures == 0) std::cout << "spatiotemporal noise tests passed\n";
    return failures == 0 ? 0 : 1;
}
