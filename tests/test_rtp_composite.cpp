// Release presets define NDEBUG; keep the assertions below active in every build type.
#undef NDEBUG

#include "dve/rtp_plugin.hpp"
#include "dve/player/frame_image.hpp"
#include "dve/render/polygon_renderer.hpp"
#include "rtp_volume_pass.hpp"

#include <cassert>
#include <cmath>
#include <filesystem>
#include <iostream>

int main() {
    // 1. Fire/explosion preset produces bright blackbody + smoke delta > 2/255
    dve::rtp::RtpPlugin firePlugin{};
    const bool loadedFire = firePlugin.loadPreset("assets/rtp_presets/100_GPUP_Planet_Explosion.rtpp");
    assert(loadedFire);
    assert(firePlugin.volumeView().valid());
    assert(firePlugin.volumeView().combustionEnabled);
    assert(firePlugin.volumeView().maxTempK >= 1000.0F && firePlugin.volumeView().maxTempK <= 2450.0F);

    firePlugin.tick(1.0F / 60.0F);

    dve::player::Rgba8Image base{};
    base.width = 64U;
    base.height = 64U;
    base.pixels.resize(static_cast<std::size_t>(base.width) * base.height * 4U, 0U);
    for (std::size_t i = 0; i < base.pixels.size(); i += 4U) {
        base.pixels[i + 0U] = 28U;
        base.pixels[i + 1U] = 36U;
        base.pixels[i + 2U] = 52U;
        base.pixels[i + 3U] = 255U;
    }

    dve::player::Rgba8Image composited = base;
    dve::render::PolygonCamera cam{};
    cam.position = {0.0F, 1.1F, 3.8F};
    cam.target   = {0.0F, 1.1F, 0.0F};
    cam.up       = {0.0F, 1.0F, 0.0F};

    dve::player::composite_rtp_volume_rgba8(firePlugin.volumeView(), cam, composited);
    const auto fireDiff = dve::player::compare_images(base, composited, 1U);
    assert(fireDiff.has_value());
    assert(fireDiff->meanAbsoluteDelta > 2.0);
    assert(fireDiff->maxChannelDelta > 20U);

    // 2. Pure smoke preset stays at room temperature (~294 K) while still visibly compositing
    dve::rtp::RtpPlugin smokePlugin{};
    const bool loadedSmoke = smokePlugin.loadPreset("assets/rtp_presets/120_Billowy_Smoke.rtpp");
    assert(loadedSmoke);
    assert(!smokePlugin.volumeView().combustionEnabled);
    assert(std::abs(smokePlugin.volumeView().maxTempK - 294.0F) < 1.0F);
    smokePlugin.tick(1.0F / 60.0F);

    dve::player::Rgba8Image smokeComposited = base;
    dve::player::composite_rtp_volume_rgba8(smokePlugin.volumeView(), cam, smokeComposited);
    const auto smokeDiff = dve::player::compare_images(base, smokeComposited, 1U);
    assert(smokeDiff.has_value());
    assert(smokeDiff->meanAbsoluteDelta > 2.0);

    std::cout << "dve_rtp_composite_tests PASS"
              << " | fire_peak_k=" << firePlugin.volumeView().maxTempK
              << " | fire_mean_delta=" << fireDiff->meanAbsoluteDelta
              << " | fire_max_delta=" << fireDiff->maxChannelDelta
              << " | smoke_temp_k=" << smokePlugin.volumeView().maxTempK
              << " | smoke_mean_delta=" << smokeDiff->meanAbsoluteDelta << '\n';
    return 0;
}
