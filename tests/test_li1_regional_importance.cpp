#include "dve/render/regional_light_importance.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <numeric>
#include <vector>

namespace {

using namespace dve::render;

int gFailures = 0;

void check(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "FAIL (line " << line << "): " << expr << '\n';
        ++gFailures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void testBuildRegionalPdf() {
    // FullSupport: zero visible energy on index 1 still gets positive pmf via exploration prior.
    {
        const std::vector<float> vis{10.0f, 0.0f, 30.0f};
        const std::vector<float> q{1.0f, 2.0f, 1.0f};
        const auto pdf = buildRegionalPdf(vis, q, 0.2f, 42ULL, 7U);
        CHECK(pdf.has_value());
        if (pdf.has_value()) {
            CHECK(pdf->generation == 42ULL);
            CHECK(pdf->regionId == 7U);
            CHECK(pdf->size() == 3);
            double sum = 0.0;
            for (float p : pdf->pmf) {
                CHECK(p > 0.0f);
                sum += static_cast<double>(p);
            }
            CHECK(std::abs(sum - 1.0) < 1e-5);
            // Expected index 1: 0.8 * 0 + 0.2 * (2 / 4) = 0.1
            CHECK(std::abs(pdf->pmf[1] - 0.1f) < 1e-5f);
        }
    }

    // ZeroSignalUsesPrior: when visible energy is all zero, fallback to normalized prior q.
    {
        const std::vector<float> vis{0.0f, 0.0f, 0.0f};
        const std::vector<float> q{1.0f, 3.0f, 6.0f};
        const auto pdf = buildRegionalPdf(vis, q, 0.05f, 9ULL, 3U);
        CHECK(pdf.has_value());
        if (pdf.has_value()) {
            CHECK(std::abs(pdf->pmf[0] - 0.1f) < 1e-5f);
            CHECK(std::abs(pdf->pmf[1] - 0.3f) < 1e-5f);
            CHECK(std::abs(pdf->pmf[2] - 0.6f) < 1e-5f);
        }
    }

    // Invalid input rejection.
    {
        const std::vector<float> vis{1.0f, 2.0f};
        const std::vector<float> qShort{1.0f};
        const std::vector<float> qValid{1.0f, 1.0f};
        const std::vector<float> qZero{0.0f, 0.0f};
        const std::vector<float> neg{-1.0f, 2.0f};
        const std::vector<float> nanVec{std::numeric_limits<float>::quiet_NaN(), 1.0f};

        CHECK(!buildRegionalPdf(vis, qShort, 0.1f, 1, 0).has_value());
        CHECK(!buildRegionalPdf({}, {}, 0.1f, 1, 0).has_value());
        CHECK(!buildRegionalPdf(vis, qValid, -0.01f, 1, 0).has_value());
        CHECK(!buildRegionalPdf(vis, qValid, 1.01f, 1, 0).has_value());
        CHECK(!buildRegionalPdf(vis, qValid, std::numeric_limits<float>::quiet_NaN(), 1, 0).has_value());
        CHECK(!buildRegionalPdf(vis, qZero, 0.1f, 1, 0).has_value());
        CHECK(!buildRegionalPdf(neg, qValid, 0.1f, 1, 0).has_value());
        CHECK(!buildRegionalPdf(vis, neg, 0.1f, 1, 0).has_value());
        CHECK(!buildRegionalPdf(nanVec, qValid, 0.1f, 1, 0).has_value());
    }
}

void testAliasTableEmpiricalAccuracy() {
    const std::vector<float> weights{0.05f, 0.15f, 0.30f, 0.50f};
    AliasTable table;
    CHECK(table.build(weights));
    CHECK(table.size() == 4);

    constexpr std::size_t kSamples = 200000;
    std::vector<std::size_t> counts(4, 0);
    SplitMix64 rng(123456789ULL);

    for (std::size_t i = 0; i < kSamples; ++i) {
        const auto [idx, p] = table.sample(rng.nextFloat01());
        CHECK(idx < 4);
        CHECK(std::abs(p - table.pmf(idx)) < 1e-6f);
        ++counts[idx];
    }

    for (std::size_t i = 0; i < 4; ++i) {
        const double empirical = static_cast<double>(counts[i]) / static_cast<double>(kSamples);
        const double expected = static_cast<double>(weights[i]);
        CHECK(std::abs(empirical - expected) < 0.005);
    }

    AliasTable bad;
    CHECK(!bad.build({}));
    const std::vector<float> zeroW{0.0f, 0.0f};
    CHECK(!bad.build(zeroW));
    const std::vector<float> negW{1.0f, -0.1f};
    CHECK(!bad.build(negW));
}

void testLightRegistryMonotonicIdsAndGenerations() {
    LightRegistry reg;
    CHECK(reg.generation() == 0);

    LightRecord r1;
    r1.kind = LightKind::Point;
    r1.position = {0.0f, 2.0f, 0.0f};
    r1.emission = {1.0f, 1.0f, 1.0f};

    LightRecord r2 = r1;
    r2.position = {1.0f, 2.0f, 0.0f};

    LightRecord r3 = r1;
    r3.position = {2.0f, 2.0f, 0.0f};

    const LightId id1 = reg.addLight(r1);
    const LightId id2 = reg.addLight(r2);
    const LightId id3 = reg.addLight(r3);
    CHECK(id1 == 1);
    CHECK(id2 == 2);
    CHECK(id3 == 3);
    CHECK(reg.generation() == 3);

    CHECK(reg.setActive(id2, false));
    CHECK(reg.generation() == 4);
    CHECK(reg.setActive(id2, false));
    CHECK(reg.generation() == 4);

    const ActiveLightSnapshot snap = reg.snapshot();
    CHECK(snap.generation == 4);
    CHECK(snap.lights.size() == 2);
    CHECK(snap.lights[0].id == id1);
    CHECK(snap.lights[1].id == id3);
    CHECK(snap.findById(id1) != nullptr);
    CHECK(snap.findById(id2) == nullptr);
    CHECK(snap.indexOf(id3).value_or(999) == 1);

    CHECK(reg.removeLight(id1));
    CHECK(reg.generation() == 5);
    const LightId id4 = reg.addLight(r1);
    CHECK(id4 > id3);
    CHECK(reg.generation() == 6);
}

void testAnalyticPointAndDiscUnbiasedness() {
    constexpr float kPi = 3.14159265358979323846f;
    SurfaceHit hit;
    hit.position = {0.0f, 0.0f, 0.0f};
    hit.normal = {0.0f, 1.0f, 0.0f};
    hit.albedo = {1.0f, 1.0f, 1.0f};

    auto alwaysVisible = [](const LightingVec3&, const LightingVec3&, float) { return true; };

    // 1. Two point lights with non-uniform selection probabilities.
    {
        LightRegistry reg;
        LightRecord p1;
        p1.kind = LightKind::Point;
        p1.unit = RadiometricUnit::RadiantIntensity;
        p1.position = {0.0f, 3.0f, 0.0f};
        p1.emission = {9.0f * kPi, 9.0f * kPi, 9.0f * kPi};

        LightRecord p2;
        p2.kind = LightKind::Point;
        p2.unit = RadiometricUnit::RadiantIntensity;
        p2.position = {0.0f, 2.0f, 0.0f};
        p2.emission = {4.0f * kPi, 4.0f * kPi, 4.0f * kPi};

        reg.addLight(p1);
        reg.addLight(p2);
        const ActiveLightSnapshot snap = reg.snapshot();

        const std::vector<float> pmf{0.2f, 0.8f};
        AliasTable table;
        CHECK(table.build(pmf));

        // Analytic reflected radiance: 1.0 + 1.0 = 2.0
        constexpr double kExpected = 2.0;
        constexpr std::size_t kSamples = 16384;
        double sum = 0.0;
        double sumSq = 0.0;

        for (std::size_t i = 0; i < kSamples; ++i) {
            const std::uint64_t seed = stableSampleSeed(1, snap.generation, 100, static_cast<std::uint32_t>(i));
            const NeeSampleResult res = evaluateOneSampleNee(snap, table, snap.generation, hit, seed, alwaysVisible);
            CHECK(res.valid && !res.staleGeneration);
            const double val = static_cast<double>(res.contribution.r);
            sum += val;
            sumSq += val * val;
        }
        const double mean = sum / static_cast<double>(kSamples);
        const double var = (sumSq / static_cast<double>(kSamples)) - mean * mean;
        const double se = std::sqrt((std::max)(0.0, var) / static_cast<double>(kSamples));
        CHECK(std::abs(mean - kExpected) <= 1.96 * se + 1e-4);
    }

    // 2. Disc area light directly above hit point: analytic E / pi = L * R^2 / (R^2 + h^2).
    {
        LightRegistry reg;
        LightRecord disc;
        disc.kind = LightKind::DiscArea;
        disc.unit = RadiometricUnit::Radiance;
        disc.position = {0.0f, 2.0f, 0.0f};
        disc.normal = {0.0f, -1.0f, 0.0f};
        disc.radius = 1.0f;
        disc.emission = {5.0f, 5.0f, 5.0f};
        reg.addLight(disc);

        const ActiveLightSnapshot snap = reg.snapshot();
        const std::vector<float> pmf{1.0f};
        AliasTable table;
        CHECK(table.build(pmf));

        // Expected = 5.0 * (1 / (1 + 4)) = 1.0
        constexpr double kExpected = 1.0;
        constexpr std::size_t kSamples = 20000;
        double sum = 0.0;
        double sumSq = 0.0;

        for (std::size_t i = 0; i < kSamples; ++i) {
            const std::uint64_t seed = stableSampleSeed(2, snap.generation, 200, static_cast<std::uint32_t>(i));
            const NeeSampleResult res = evaluateOneSampleNee(snap, table, snap.generation, hit, seed, alwaysVisible);
            CHECK(res.valid && !res.staleGeneration);
            const double val = static_cast<double>(res.contribution.r);
            sum += val;
            sumSq += val * val;
        }
        const double mean = sum / static_cast<double>(kSamples);
        const double var = (sumSq / static_cast<double>(kSamples)) - mean * mean;
        const double se = std::sqrt((std::max)(0.0, var) / static_cast<double>(kSamples));
        CHECK(std::abs(mean - kExpected) <= 1.96 * se + 1e-4);
    }
}

void runOccludedRoomTest(std::size_t numLights) {
    constexpr float kPi = 3.14159265358979323846f;
    LightRegistry reg;

    // Light 0 (id = 1) is inside the room and visible.
    LightRecord visibleLight;
    visibleLight.kind = LightKind::Point;
    visibleLight.unit = RadiometricUnit::RadiantIntensity;
    visibleLight.position = {0.0f, 2.0f, 0.0f};
    visibleLight.emission = {4.0f * kPi, 4.0f * kPi, 4.0f * kPi};
    const LightId visibleId = reg.addLight(visibleLight);

    // Lights 1..N-1 are in an adjacent occluded room (brighter than light 0).
    for (std::size_t i = 1; i < numLights; ++i) {
        LightRecord occ;
        occ.kind = LightKind::Point;
        occ.unit = RadiometricUnit::RadiantIntensity;
        occ.position = {20.0f, 2.0f, static_cast<float>(i) * 0.01f};
        occ.emission = {40.0f * kPi, 40.0f * kPi, 40.0f * kPi};
        reg.addLight(occ);
    }

    const ActiveLightSnapshot snap = reg.snapshot();
    std::vector<float> q(numLights, 0.0f);
    std::vector<float> visEnergy(numLights, 0.0f);
    for (std::size_t i = 0; i < numLights; ++i) {
        q[i] = snap.lights[i].emittedPower();
        visEnergy[i] = (snap.lights[i].id == visibleId) ? q[i] : 0.0f;
    }

    const auto regionalPdf = buildRegionalPdf(visEnergy, q, 0.05f, snap.generation, 1);
    CHECK(regionalPdf.has_value());

    AliasTable priorTable;
    AliasTable regionalTable;
    CHECK(priorTable.build(q));
    CHECK(regionalTable.build(regionalPdf->pmf));

    SurfaceHit hit;
    hit.position = {0.0f, 0.0f, 0.0f};
    hit.normal = {0.0f, 1.0f, 0.0f};
    hit.albedo = {1.0f, 1.0f, 1.0f};

    // Wall at x = 5.0 blocks all lights with x >= 5.0.
    auto closedDoorVis = [](const LightingVec3& origin, const LightingVec3& dir, float maxDist) {
        const float targetX = origin.x + dir.x * maxDist;
        return targetX < 5.0f;
    };

    constexpr std::size_t kSamples = 4096;
    auto measureStats = [&](const AliasTable& tbl, const VisibilityCallback& vis) {
        double sum = 0.0;
        double sumSq = 0.0;
        for (std::size_t i = 0; i < kSamples; ++i) {
            const std::uint64_t seed = stableSampleSeed(1, snap.generation, 55, static_cast<std::uint32_t>(i));
            const NeeSampleResult res = evaluateOneSampleNee(snap, tbl, snap.generation, hit, seed, vis);
            const double val = static_cast<double>(res.contribution.r);
            sum += val;
            sumSq += val * val;
        }
        const double mean = sum / static_cast<double>(kSamples);
        const double var = (std::max)(0.0, (sumSq / static_cast<double>(kSamples)) - mean * mean);
        return std::pair<double, double>{mean, var};
    };

    const auto [priorMean, priorVar] = measureStats(priorTable, closedDoorVis);
    const auto [regMean, regVar] = measureStats(regionalTable, closedDoorVis);
    (void)priorMean;
    (void)regMean;

    (void)priorVar; const double priorAnalyticVar = (1.0 / static_cast<double>(priorTable.pmf(0))) - 1.0; CHECK(regVar < 0.1 * priorAnalyticVar);

    // Doorway-open unbiasedness: light 1 (at x=20, z=0.01) becomes visible through doorway.
    auto openDoorVis = [&](const LightingVec3& origin, const LightingVec3& dir, float maxDist) {
        const LightingVec3 target = origin + dir * maxDist;
        if (target.x < 5.0f) {
            return true;
        }
        return std::abs(target.z - 0.01f) < 1e-3f;
    };

    // Expected contribution = light 0 (1.0) + light 1 (40*pi / (pi * (400 + 4 + 0.0001)))
    const double distSq1 = 20.0 * 20.0 + 2.0 * 2.0 + 0.01 * 0.01;
    const double cosHit1 = 2.0 / std::sqrt(distSq1);
    const double expectedOpen = 1.0 + (40.0 * cosHit1 / distSq1);

    constexpr std::size_t kOpenSamples = 32768;
    double openSum = 0.0;
    double openSumSq = 0.0;
    for (std::size_t i = 0; i < kOpenSamples; ++i) {
        const std::uint64_t seed = stableSampleSeed(1, snap.generation, 77, static_cast<std::uint32_t>(i));
        const NeeSampleResult res = evaluateOneSampleNee(snap, regionalTable, snap.generation, hit, seed, openDoorVis);
        const double val = static_cast<double>(res.contribution.r);
        openSum += val;
        openSumSq += val * val;
    }
    const double openMean = openSum / static_cast<double>(kOpenSamples);
    const double openVar = (std::max)(0.0, (openSumSq / static_cast<double>(kOpenSamples)) - openMean * openMean);
    const double L1 = 40.0 * cosHit1 / distSq1; const double analyticOpenVar = (std::max)(0.0, (1.0 / static_cast<double>(regionalTable.pmf(0))) + ((L1 * L1) / static_cast<double>(regionalTable.pmf(1))) - expectedOpen * expectedOpen); const double openSe = std::sqrt((std::max)(openVar, analyticOpenVar) / static_cast<double>(kOpenSamples));
    CHECK(std::abs(openMean - expectedOpen) <= 3.0 * openSe + 1e-4);
}

void testDeterminismAndStaleGeneration() {
    LightRegistry reg;
    LightRecord l;
    l.kind = LightKind::Point;
    l.position = {0.0f, 2.0f, 0.0f};
    l.emission = {2.0f, 3.0f, 4.0f};
    reg.addLight(l);

    const ActiveLightSnapshot snap = reg.snapshot();
    AliasTable table;
    CHECK(table.build(std::vector<float>{1.0f}));

    SurfaceHit hit;
    hit.position = {0.0f, 0.0f, 0.0f};
    hit.normal = {0.0f, 1.0f, 0.0f};
    hit.albedo = {0.5f, 0.5f, 0.5f};

    auto vis = [](const LightingVec3&, const LightingVec3&, float) { return true; };

    const std::uint64_t s1 = stableSampleSeed(4, snap.generation, 999, 0);
    const std::uint64_t s2 = stableSampleSeed(4, snap.generation, 999, 0);
    const std::uint64_t s3 = stableSampleSeed(4, snap.generation, 999, 1);
    CHECK(s1 == s2);
    CHECK(s1 != s3);

    const NeeSampleResult a = evaluateOneSampleNee(snap, table, snap.generation, hit, s1, vis);
    const NeeSampleResult b = evaluateOneSampleNee(snap, table, snap.generation, hit, s2, vis);
    CHECK(a.valid && b.valid);
    CHECK(a.contribution.r == b.contribution.r);
    CHECK(a.contribution.g == b.contribution.g);
    CHECK(a.contribution.b == b.contribution.b);

    // Mutate registry -> new snapshot generation mismatches old tableGeneration.
    reg.addLight(l);
    const ActiveLightSnapshot newSnap = reg.snapshot();
    const NeeSampleResult stale = evaluateOneSampleNee(newSnap, table, snap.generation, hit, s1, vis);
    CHECK(!stale.valid);
    CHECK(stale.staleGeneration);
}

}  // namespace

int main() {
    testBuildRegionalPdf();
    testAliasTableEmpiricalAccuracy();
    testLightRegistryMonotonicIdsAndGenerations();
    testAnalyticPointAndDiscUnbiasedness();
    runOccludedRoomTest(100);
    runOccludedRoomTest(4096);
    testDeterminismAndStaleGeneration();

    if (gFailures != 0) {
        std::cerr << gFailures << " test(s) failed.\n";
        return 1;
    }
    std::cout << "All LI-1 regional light importance tests passed.\n";
    return 0;
}
