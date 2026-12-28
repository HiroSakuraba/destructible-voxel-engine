#pragma once

// The weather a scene, a script, the editor or the command line asks for: one of the named skies of
// dve/rtp/weather_presets.hpp, and dials that change it. A dial at its default leaves the sky as it was drawn.
// The Vulkan player draws it (docs/WEATHER_RENDERING.md).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

#include "dve/rtp/weather_presets.hpp"

namespace dve {

struct WeatherSettings {
    std::uint32_t sky{};     // 0 none, otherwise a WeatherPreset + 1
    float cover{1.0F};       // how much of the sky is cloud: 0 none, 2 much more
    float density{1.0F};     // how solid the clouds are: below 1 thin and see-through
    float darkness{1.0F};    // 0 twice as bright, 2 half as bright
    float height{1.0F};      // times the height of the cloud base; higher clouds look smaller
    float wind{1.0F};        // times the wind that moves clouds and rain
    float haze{1.0F};        // above 1 the clouds sink into haze towards the horizon
    float rain{-1.0F};       // 0 none .. 1 pouring; below 0 what the sky was drawn with
    float ground{1.0F};      // how much the clouds dim sun and sky light on the ground (dve/weather_light.hpp): 0 not at all, 2 twice over
    float shadows{1.0F};     // how dark the shadows of single clouds are: 0 none
    float shadow_size{1.0F}; // 1: as large as the clouds that cast them, a kilometre or so; smaller ones suit small scenes
    float high{1.0F};        // ice clouds high above the others: 0 none, 2 twice as many
    float middle{1.0F};      // fields of small cloudlets at middle height
    float fade{5.0F};        // seconds in which one sky turns into another; 0 at once
    float wet{-1.0F};        // how wet the ground is, 0 dry .. 1; below 0 it follows the rain and dries afterwards
    float puddles{1.0F};     // how much water stands in hollows
    float shapes{1.0F};      // towers, storms, lenses, virga and seas of clouds: 1 as shapes that stand in the world, 0 painted
    float change{1.0F};      // how fast clouds swell and shrink: 0 they keep their shape, 1 as in nature, 20 as in a time lapse

    bool operator==(const WeatherSettings&) const = default;
};

struct WeatherDial {
    const char* name;        // weather_<name> in .veg, weather.<name> in settings, <name> in --weather-dials
    const char* scalar;      // world.set_environment_scalar
    float WeatherSettings::*value;
    float low, high;
};

// Script saves keep the dials in this order: add new ones at the end.
inline constexpr std::array<WeatherDial, 17> kWeatherDials{{
    {"cover", "WeatherCover", &WeatherSettings::cover, 0.0F, 2.0F},
    {"density", "WeatherDensity", &WeatherSettings::density, 0.1F, 4.0F},
    {"darkness", "WeatherDarkness", &WeatherSettings::darkness, 0.0F, 3.0F},
    {"height", "WeatherHeight", &WeatherSettings::height, 0.25F, 4.0F},
    {"wind", "WeatherWind", &WeatherSettings::wind, 0.0F, 8.0F},
    {"haze", "WeatherHaze", &WeatherSettings::haze, 0.0F, 8.0F},
    {"rain", "WeatherRain", &WeatherSettings::rain, -1.0F, 1.0F},
    {"ground", "WeatherGround", &WeatherSettings::ground, 0.0F, 2.0F},
    {"shadows", "WeatherShadows", &WeatherSettings::shadows, 0.0F, 2.0F},
    {"shadow_size", "WeatherShadowSize", &WeatherSettings::shadow_size, 0.01F, 4.0F},
    {"high", "WeatherHigh", &WeatherSettings::high, 0.0F, 2.0F},
    {"middle", "WeatherMiddle", &WeatherSettings::middle, 0.0F, 2.0F},
    {"fade", "WeatherFade", &WeatherSettings::fade, 0.0F, 120.0F},
    {"wet", "WeatherWet", &WeatherSettings::wet, -1.0F, 1.0F},
    {"puddles", "WeatherPuddles", &WeatherSettings::puddles, 0.0F, 2.0F},
    {"shapes", "WeatherShapes", &WeatherSettings::shapes, 0.0F, 1.0F},
    {"change", "WeatherChange", &WeatherSettings::change, 0.0F, 20.0F},
}};

inline constexpr std::uint32_t kWeatherSkies = static_cast<std::uint32_t>(::rtp::atmo::WeatherPreset::Virga) + 1U;

[[nodiscard]] inline std::optional<::rtp::atmo::WeatherPreset> weather_preset(const WeatherSettings& w) noexcept {
    if (w.sky == 0U || w.sky > kWeatherSkies) return std::nullopt;
    return static_cast<::rtp::atmo::WeatherPreset>(w.sky - 1U);
}

[[nodiscard]] inline const char* weather_sky_name(std::uint32_t sky) noexcept {
    return sky == 0U || sky > kWeatherSkies ? "none" : ::rtp::atmo::weather_preset_name(static_cast<::rtp::atmo::WeatherPreset>(sky - 1U));
}

// "none" or the name of a sky
[[nodiscard]] inline std::optional<std::uint32_t> find_weather_sky(std::string_view name) noexcept {
    if (name == "none") return 0U;
    const auto preset = ::rtp::atmo::parse_weather_preset_arg(name);
    return preset ? std::optional<std::uint32_t>(static_cast<std::uint32_t>(*preset) + 1U) : std::nullopt;
}

[[nodiscard]] inline bool validate_weather(const WeatherSettings& w, std::string* error = nullptr) {
    if (w.sky > kWeatherSkies) { if (error) *error = "unknown weather"; return false; }
    for (const WeatherDial& dial : kWeatherDials) {
        const float v = w.*dial.value;
        if (std::isfinite(v) && v >= dial.low && v <= dial.high) continue;
        const auto shown = [](float x) { std::string s = std::to_string(x); s.erase(s.find_last_not_of('0') + 1U); if (s.back() == '.') s.pop_back(); return s; };
        if (error) *error = std::string("weather ") + dial.name + " must be in [" + shown(dial.low) + "," + shown(dial.high) + "]";
        return false;
    }
    return true;
}

// "cover=0.6,rain=0.3": changes only the dials it names
[[nodiscard]] inline bool set_weather_dials(WeatherSettings& weather, std::string_view text, std::string* error = nullptr) {
    WeatherSettings next = weather;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find(','), text.size());
        const std::string_view part = text.substr(0U, end);
        text.remove_prefix(std::min(end + 1U, text.size()));
        const std::size_t equals = part.find('=');
        const auto dial = std::find_if(kWeatherDials.begin(), kWeatherDials.end(), [&](const WeatherDial& d) { return part.substr(0U, equals) == d.name; });
        const std::string number(equals == std::string_view::npos ? std::string_view{} : part.substr(equals + 1U));
        char* stop = nullptr;
        const float value = std::strtof(number.c_str(), &stop);
        if (dial == kWeatherDials.end() || number.empty() || *stop != '\0') {
            if (error) *error = "weather dials are written as cover=0.6,rain=0.3; there are cover, density, darkness, height, wind, haze, rain, ground, shadows, shadow_size, high, middle, fade, wet, puddles, shapes and change";
            return false;
        }
        next.*(dial->value) = value;
    }
    if (!validate_weather(next, error)) return false;
    weather = next;
    return true;
}

} // namespace dve
