#pragma once

// What the weather does to the light on the ground: a closed deck of clouds takes most of the sun and greys the sky's
// light; single clouds draw shadows that wander with the wind. The shader's half is shaders/common/cloud_shade.hlsli.

#include <algorithm>
#include <array>
#include <cmath>

#include "dve/types.hpp"
#include "dve/weather_settings.hpp"

namespace dve {

struct WeatherLight {
    float sun{1.0F};    // share of the sun's light that reaches the ground between the single clouds
    float sky{1.0F};    // the sky's light, against a clear sky
    float grey{};       // how much of its colour that light loses
    std::array<float, 4> shade{};  // gCloudShade: metres aside for each metre down (x, z), height of the clouds, how much light they take (0: no shadows)
    std::array<float, 4> field{};  // gCloudField: metres the wind has carried them, metres to a unit of the pattern, how much of it is cloud, which pattern
};

// toSun has length 1; driftMeters is how far the wind has carried the clouds.
[[nodiscard]] inline WeatherLight weather_light(::rtp::atmo::WeatherPreset preset, const WeatherSettings& dials, Float3 toSun, double driftMeters) noexcept {
    enum Pattern { Heaps, Cumulus, Highlands, Patches, Streaks };
    // deck: how closed the sky is, evenly. through: what of the sun gets through a cloud. sky: the light of the sky itself; a
    // white deck shines brighter than a blue sky, a storm far darker.
    // unit: metres to a unit of the pattern, for those that do not follow the clouds as they are drawn.
    struct Ground { float deck, through, sky, grey; Pattern pattern; float unit; };
    static constexpr std::array<Ground, kWeatherSkies> kGround{{
        {0.00F, 0.25F, 1.05F, 0.05F, Heaps, 0},         // calm
        {0.00F, 0.18F, 1.08F, 0.10F, Heaps, 0},         // breeze
        {0.92F, 0.06F, 1.15F, 0.70F, Heaps, 0},         // rain
        {0.98F, 0.02F, 0.85F, 0.75F, Heaps, 0},         // storm
        {0.00F, 0.72F, 1.00F, 0.05F, Streaks, 2600},    // cirrus
        {0.30F, 0.30F, 0.75F, 0.15F, Patches, 1500},    // dusk
        {0.08F, 0.14F, 1.12F, 0.20F, Highlands, 0},     // highlands
        {0.94F, 0.10F, 1.70F, 0.65F, Patches, 1400},    // coastal
        {0.00F, 0.15F, 1.10F, 0.05F, Cumulus, 0},       // cumulus
        {0.45F, 0.06F, 0.85F, 0.40F, Patches, 2400},    // anvil
        {0.98F, 0.02F, 0.62F, 0.65F, Patches, 1800},    // lightning
        {0.10F, 0.45F, 1.18F, 0.20F, Patches, 620},     // altocumulus
        {0.00F, 0.60F, 1.05F, 0.05F, Patches, 1500},    // iridescent
        {0.00F, 0.85F, 0.80F, 0.00F, Streaks, 5000},    // nacreous
        {0.10F, 0.16F, 0.95F, 0.15F, Patches, 2200},    // sunset-tower
        {0.10F, 0.16F, 1.05F, 0.20F, Patches, 2200},    // silver-tower
        {0.00F, 0.90F, 1.00F, 0.05F, Streaks, 3000},    // cloud-sea: the clouds lie below
        {0.00F, 0.90F, 1.00F, 0.05F, Streaks, 3000},    // golden-cloud-sea
        {0.88F, 0.10F, 1.25F, 0.55F, Patches, 1300},    // asperitas
        {0.85F, 0.10F, 1.10F, 0.45F, Patches, 1500},    // mammatus
        {0.00F, 0.22F, 1.00F, 0.05F, Patches, 2600},    // lenticular
        {0.99F, 0.04F, 1.05F, 0.75F, Patches, 1600},    // nimbostratus
        {0.92F, 0.55F, 1.25F, 0.30F, Streaks, 3200},    // cirrostratus
        {0.22F, 0.20F, 1.00F, 0.25F, Patches, 1900},    // virga
    }};
    const auto index = static_cast<std::size_t>(preset);
    if (index >= kGround.size()) return {};
    const Ground& g = kGround[index];
    const ::rtp::atmo::WeatherParams w = ::rtp::atmo::get_weather_preset(preset);
    const float more = dials.cover - 1.0F, solid = std::min(dials.density * std::exp2(0.6F * (dials.darkness - 1.0F)), 4.0F);
    const float left = std::clamp(5.0F + 5.0F * more, 0.0F, 1.0F); // the last clouds fade away, as they do in the sky
    const float deck = more <= 0.0F ? g.deck * (1.0F + more) : std::lerp(g.deck, 1.0F, 0.85F * more), through = std::pow(g.through, solid);
    WeatherLight light;
    const float open = std::lerp(1.0F, through, deck);
    light.sun = std::pow(open, dials.ground);
    // Steps, so that a dial that a script turns does not rebuild the sky's light every frame
    const auto step = [](float v) { return std::round(v * 64.0F) / 64.0F; };
    const float closed = std::min(dials.cover, 1.0F);
    const float shines = solid >= 1.0F ? g.sky * std::pow(solid, -0.6F) : std::lerp(1.0F, g.sky, solid);
    light.sky = std::max(step(std::pow(std::lerp(1.0F, shines, closed) * (more > 0.0F ? 1.0F - 0.35F * more * (1.0F - g.deck) : 1.0F), dials.ground)), 1.0F / 64.0F);
    light.grey = step(std::clamp((g.grey * closed + 0.5F * std::max(more, 0.0F) * (1.0F - g.grey)) * std::min(dials.ground, 1.0F), 0.0F, 1.0F));

    // Close to the horizon the shadows run together
    const float low = std::clamp((toSun.y - 0.03F) / 0.15F, 0.0F, 1.0F), size = std::max(dials.shadow_size, 1.0e-3F);
    light.shade[3] = (1.0F - std::pow(std::min(through / open, 1.0F), dials.shadows)) * left * low * low * (3.0F - 2.0F * low);
    if (!(light.shade[3] > 0.0F)) { light.shade = {}; return light; }
    float height = w.cloud_base_m * dials.height, unit = g.unit, level = 0.0F, carried = 1.0F;
    const float share = std::clamp(w.cloud_coverage + 0.5F * more, 0.0F, 1.0F);
    switch (g.pattern) {
        case Heaps: // CloudBody at its widest
            height += 0.42F * (740.0F + 360.0F * w.cloud_darkness); unit = 1000.0F; carried = 1.0F + 0.16F * 0.42F;
            level = 0.42F * w.cloud_coverage + 0.095F * w.cloud_darkness * w.cloud_darkness - 0.635F + 0.40F * more;
            break;
        case Cumulus: case Highlands: { // FairSky, a quarter of the way up
            const bool hills = g.pattern == Highlands; unit = w.cloud_base_m; height += 0.25F * (hills ? 0.34F : 0.55F) * unit;
            level = 0.011F + 0.44F * w.cloud_coverage + (hills ? 0.046F : -0.008F) + 0.26F * more;
            break;
        }
        case Patches: case Streaks: level = 0.48F + 0.5F * (0.5F - share); break;
    }
    const float down = std::max(toSun.y, 0.06F);
    light.shade[0] = toSun.x / down; light.shade[1] = toSun.z / down; light.shade[2] = height * size;
    light.field = {static_cast<float>(driftMeters * carried), unit * size, level, static_cast<float>(g.pattern)};
    return light;
}

// Between two skies: `t` 0 the first .. 1 the second. Shadows of the first go before those of the second come.
[[nodiscard]] inline WeatherLight between(const WeatherLight& a, const WeatherLight& b, float t) noexcept {
    const auto step = [](float v) { return std::round(v * 32.0F) / 32.0F; }; // the sky's light is built anew at every step
    WeatherLight mixed = t < 0.5F ? a : b;
    mixed.shade[3] *= std::abs(2.0F * t - 1.0F);
    mixed.sun = std::lerp(a.sun, b.sun, t); mixed.sky = std::max(step(std::lerp(a.sky, b.sky, t)), 1.0F / 32.0F); mixed.grey = step(std::lerp(a.grey, b.grey, t));
    return mixed;
}

// The clouds above the clouds of each sky, for shaders/common/sky_high.hlsli: how much ice, how many cloudlets,
// how far their wind has carried them, how bright they stand in this sky.
[[nodiscard]] inline std::array<float, 4> high_clouds(::rtp::atmo::WeatherPreset preset, const WeatherSettings& dials, double driftMeters) noexcept {
    struct Above { float ice, middle, bright; };
    static constexpr std::array<Above, kWeatherSkies> kAbove{{
        {0.80F, 0.30F, 0.78F},  // calm
        {0.95F, 0.55F, 0.80F},  // breeze
        {0.50F, 0.70F, 0.45F},  // rain
        {0.40F, 0.60F, 0.35F},  // storm
        {0.00F, 0.45F, 0.62F},  // cirrus: is ice itself
        {0.85F, 0.30F, 0.42F},  // dusk
        {0.70F, 0.75F, 0.85F},  // highlands
        {0.60F, 0.50F, 0.70F},  // coastal
        {1.05F, 0.60F, 0.92F},  // cumulus
        {0.60F, 0.35F, 0.26F},  // anvil
        {0.30F, 0.30F, 0.12F},  // lightning
        {0.85F, 0.00F, 0.42F},  // altocumulus: is of cloudlets itself
        {0.60F, 0.00F, 0.35F},  // iridescent
        {0.00F, 0.00F, 0.00F},  // nacreous: higher than all others
        {0.90F, 0.40F, 0.42F},  // sunset-tower
        {0.80F, 0.35F, 0.11F},  // silver-tower
        {0.90F, 0.35F, 0.40F},  // cloud-sea
        {0.90F, 0.35F, 0.45F},  // golden-cloud-sea
        {0.40F, 0.40F, 0.60F},  // asperitas
        {0.40F, 0.40F, 0.50F},  // mammatus
        {0.85F, 0.25F, 0.62F},  // lenticular
        {0.40F, 0.50F, 0.40F},  // nimbostratus
        {0.00F, 0.45F, 0.72F},  // cirrostratus
        {0.80F, 0.40F, 0.40F},  // virga
    }};
    const auto index = static_cast<std::size_t>(preset);
    if (index >= kAbove.size()) return {};
    const Above& a = kAbove[index]; const float wind = std::max(::rtp::atmo::get_weather_preset(preset).wind_mps, 1.0F);
    return {a.ice * dials.high, a.middle * dials.middle, static_cast<float>(driftMeters * std::clamp(17.0F / wind, 1.0F, 5.0F)), a.bright};
}

// How bright a bolt lights what lies below it, against the light of the sky; the timing is that of the sky's shader.
[[nodiscard]] inline float lightning_flash(::rtp::atmo::WeatherPreset preset, const WeatherSettings& dials, double seconds) noexcept {
    const bool far = preset == ::rtp::atmo::WeatherPreset::Anvil;
    if (!far && preset != ::rtp::atmo::WeatherPreset::Lightning) return 0.0F;
    const double period = far ? 8.0 : 6.0, since = seconds - period * std::floor(seconds / period);
    return static_cast<float>(std::exp(-6.5 * since)) * (far ? 0.4F : 1.8F) * dials.ground;
}

} // namespace dve
