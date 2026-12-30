#include "dve/stylized_fx_recipes.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <algorithm>
#include <cstddef>

namespace {

bool fail(const char* msg) {
    std::cerr << "[stylized_fx_recipes_test] FAIL: " << msg << "\n";
    return false;
}

bool test_fireworks_shell_burst_and_lights() {
    dve::FireworksEffectSystem fw(99U);
    fw.launch_shell({0.0F, 0.0F, 0.0F}, {0.0F, 22.0F, 0.0F}, {1.0F, 0.35F, 0.15F}, 0.8F, dve::FireworkBurstStyle::PeonySphere);
    if (fw.particles().size() != 1U) return fail("expected 1 launched shell");

    bool sawBurstLight = false;
    std::size_t peakSparks = 0U;
    for (int i = 0; i < 120; ++i) {
        fw.step(1.0F / 60.0F);
        peakSparks = std::max(peakSparks, fw.particles().size());
        if (!fw.active_lights().empty() && fw.active_lights()[0].intensity > 5.0F) sawBurstLight = true;
    }
    if (peakSparks < 50U || !sawBurstLight) {
        return fail("firework shell did not burst into sparks and point light emitter");
    }
    return true;
}

bool test_snow_sparkle_and_pond_caustics() {
    const dve::Float3 N{0.0F, 1.0F, 0.0F};
    const dve::Float3 V{0.0F, 0.7071F, 0.7071F};
    const dve::Float3 L{0.0F, 0.7071F, -0.7071F};

    float peakFresh = 0.0F;
    float peakCrushed = 0.0F;
    for (int i = 0; i < 500; ++i) {
        const dve::Float3 p{static_cast<float>(i) * 0.037F, 0.0F, static_cast<float>(i % 19) * 0.041F};
        peakFresh = std::max(peakFresh, dve::evaluate_snow_sparkle_glint(p, N, V, L, 48.0F, 0.0F, 1337U));
        peakCrushed = std::max(peakCrushed, dve::evaluate_snow_sparkle_glint(p, N, V, L, 48.0F, 1.0F, 1337U));
    }
    if (peakFresh < 0.25F || peakCrushed >= peakFresh * 0.4F) {
        return fail("fresh snow glints or track crushing attenuation failed");
    }

    const float shallow = dve::evaluate_pond_caustics_and_ripples(0.25F, 0.35F, 0.1F, 1.2F);
    const float deep = dve::evaluate_pond_caustics_and_ripples(0.25F, 0.35F, 8.0F, 1.2F);
    if (shallow <= deep) return fail("pond caustics should attenuate with water depth");

    const float qnan = std::numeric_limits<float>::quiet_NaN();
    if (!std::isfinite(dve::evaluate_snow_sparkle_glint({qnan, 0, 0}, N, V, L)) ||
        !std::isfinite(dve::evaluate_pond_caustics_and_ripples(qnan, qnan, qnan, qnan))) {
        return fail("NaN input produced non-finite VFX sample");
    }
    return true;
}

}  // namespace

int main() {
    if (!test_fireworks_shell_burst_and_lights()) return 1;
    if (!test_snow_sparkle_and_pond_caustics()) return 1;
    std::cout << "[stylized_fx_recipes_test] All 2 tests passed.\n";
    return 0;
}
