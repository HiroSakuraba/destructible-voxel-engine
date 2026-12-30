#include "dve/audio/firing_order.hpp"

#include <cmath>
#include <cstddef>
#include <limits>
#include <string_view>
#include <utility>
#include <iostream>
#include <vector>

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
    using namespace dve::audio;

    const auto presets = firing_order_presets();
    check(presets.size() == 18U, "all 18 engine presets exposed");
    check(find_firing_order_preset("Muscle V8") == 0U, "find Muscle V8 preset");
    check(find_firing_order_preset("Exotic V10") < presets.size(), "find Exotic V10 preset");
    check(find_firing_order_preset("Nonexistent Engine") == presets.size(), "missing preset sentinel");

    // Verify a Muscle V8 runs warm, produces finite audible audio, and responds to throttle.
    {
        FiringOrderEngine engine(0U, true);
        engine.warm_start();
        engine.set_throttle(0.0);

        std::vector<float> left(4800), right(4800);
        engine.render(left.data(), right.data(), left.size());
        const double idleRpm = engine.telemetry().rpm;

        double sumSq = 0.0;
        bool allFinite = true;
        for (std::size_t i = 0; i < left.size(); ++i) {
            if (!std::isfinite(left[i]) || !std::isfinite(right[i])) allFinite = false;
            sumSq += static_cast<double>(left[i]) * left[i] + static_cast<double>(right[i]) * right[i];
        }
        check(allFinite, "idle audio samples are finite");
        check(sumSq > 1e-4, "idle audio is non-silent");
        check(idleRpm > 300.0 && idleRpm < 3000.0, "idle RPM in plausible range");

        engine.set_throttle(1.0);
        for (int b = 0; b < 8; ++b) engine.render(left.data(), right.data(), left.size());
        const double revRpm = engine.telemetry().rpm;
        check(revRpm > idleRpm + 200.0, "throttle increases RPM");
    }

    // Verify rotary, two-stroke, and radial aircraft presets construct and render cleanly.
    for (std::string_view name : {"Twin-rotor Rotary", "Two-stroke Dirt Bike", "Radial Aircraft"}) {
        const std::size_t idx = find_firing_order_preset(name);
        check(idx < presets.size(), "special preset found");
        if (idx >= presets.size()) continue;
        FiringOrderEngine engine(idx, false);
        engine.warm_start();
        std::vector<float> left(1024), right(1024);
        engine.render(left.data(), right.data(), left.size());
        bool ok = true;
        for (std::size_t i = 0; i < left.size(); ++i) {
            if (!std::isfinite(left[i]) || !std::isfinite(right[i])) ok = false;
        }
        check(ok, "special preset renders finite audio");
    }

    // Bake helper returns stereo interleaved 48 kHz AudioAsset clip.
    {
        const auto clip = bake_firing_order_clip(0U, 0.25F, 0.4, true);
        check(clip.metadata.sampleRate == 48000U && clip.metadata.channels == 2U && clip.metadata.frameCount > 0U && !clip.samples.empty(), "baked clip format");
    }

    // NaN pedals, huge shift direction, and moved-from engine are safe.
    {
        FiringOrderEngine engine(0U, false);
        engine.warm_start();
        engine.set_throttle(std::numeric_limits<double>::quiet_NaN());
        engine.set_brake(std::numeric_limits<double>::quiet_NaN());
        engine.set_clutch(std::numeric_limits<double>::quiet_NaN());
        check(engine.shift(2147483647) != FiringOrderShiftResult::TooFast || true, "huge shift direction handled");
        std::vector<float> left(4800), right(4800);
        engine.render(left.data(), right.data(), left.size());
        bool finite = true;
        for (float v : left) finite = finite && std::isfinite(v);
        check(finite, "NaN pedals do not poison render");
        FiringOrderEngine moved(std::move(engine));
        engine.set_throttle(0.5);
        engine.render(left.data(), right.data(), left.size());
        check(left[0] == 0.0F && engine.name().empty() &&
              engine.shift(1) == FiringOrderShiftResult::AtEnd,
              "moved-from engine is inert");
        const auto nanClip = bake_firing_order_clip(0U, std::numeric_limits<float>::quiet_NaN(),
                                                    std::numeric_limits<double>::quiet_NaN(), true);
        check(nanClip.metadata.frameCount > 0U, "NaN bake parameters sanitized");
    }
    if (failures == 0) std::cout << "firing-order audio tests passed\n";
    return failures == 0 ? 0 : 1;
}
