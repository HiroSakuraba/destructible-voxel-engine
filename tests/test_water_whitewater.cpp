#include "dve/water_whitewater.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <algorithm>
#include <cstddef>

namespace {

bool fail(const char* msg) {
    std::cerr << "[water_whitewater_test] FAIL: " << msg << "\n";
    return false;
}

bool test_spray_bubble_foam_lifecycle() {
    dve::WhitewaterSystem ww{};
    const auto emitted = ww.emit_breaking_zone({0.0F, 0.0F, 0.0F}, {2.0F, 0.0F, 0.0F}, 0.5F, 0.9F, 120U);
    if (emitted != 120U) return fail("expected 120 emitted breaking-zone particles");

    auto riverField = [](float, float) {
        return dve::WaterFieldSample{0.0F, {3.0F, 0.0F, 0.0F}, 0.5F, -2.0F};
    };

    const auto s0 = ww.step(1.0F / 60.0F, riverField);
    if (s0.sprayCount == 0U || s0.bubbleCount == 0U || s0.foamCount == 0U) {
        return fail("breaking wave should produce spray, bubbles, and foam");
    }

    // After 1.5s, ballistic spray lands and buoyant bubbles rise -> foam dominates and advects downstream (+X)
    dve::WhitewaterStepStats sLate{};
    for (int i = 0; i < 90; ++i) {
        sLate = ww.step(1.0F / 60.0F, riverField);
    }
    if (sLate.foamCount <= s0.foamCount) {
        return fail("spray re-entry and bubble buoyancy should increase foam population");
    }
    float avgX = 0.0F;
    for (const auto& p : ww.particles()) avgX += p.position.x;
    avgX /= static_cast<float>(std::max<std::size_t>(ww.particles().size(), 1U));
    if (avgX < 2.0F) return fail("foam particles did not advect downstream with river flow");
    return true;
}

bool test_hull_wake_and_wet_rock() {
    dve::WhitewaterSystem ww{};
    dve::HullWakeEmitter boat{{0.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 6.0F}, 2.5F, 0.9F};
    const auto wakeCount = ww.emit_hull_wake(boat, 0.05F);
    if (wakeCount == 0U) return fail("moving hull emitted no Kelvin wake particles");

    float foam01 = 0.0F, bubble01 = 0.0F;
    ww.sample_density(0.0F, 0.0F, 2.5F, foam01, bubble01);
    if (foam01 <= 0.05F) return fail("expected non-zero sampled foam density in hull wake");

    // Wet rock saturates during wave splash and dries gradually afterward
    float w = dve::WhitewaterSystem::update_rock_wetness(0.0F, 0.4F, 0.2F, 0.35F, 0.5F);
    if (w < 0.95F) return fail("splashed rock did not wet quickly");
    const float wDried = dve::WhitewaterSystem::update_rock_wetness(w, 0.4F, 0.0F, 0.0F, 5.0F, 0.1F);
    if (wDried >= w - 0.3F) return fail("exposed rock did not dry over time");

    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const float wSafe = dve::WhitewaterSystem::update_rock_wetness(qnan, qnan, qnan, qnan, qnan);
    if (!std::isfinite(wSafe)) return fail("NaN wet-rock input produced non-finite result");
    return true;
}

}  // namespace

int main() {
    if (!test_spray_bubble_foam_lifecycle()) return 1;
    if (!test_hull_wake_and_wet_rock()) return 1;
    std::cout << "[water_whitewater_test] All 2 tests passed.\n";
    return 0;
}
