#pragma once

// Weather that chooses itself, for planets like the Earth: which clouds a place is likely to have, how high they are and
// how much of the sky they cover, from its latitude, height above the sea, day of the year, distance from the sea, humidity
// and temperature. `weather=auto` (docs/WEATHER_RENDERING.md, "Weather that chooses itself").
//
// Measured, and used as it is:
//  - how much of the sky each kind of cloud covers over land and over sea, how often it is clear, how high the bases of
//    low clouds are: Eastman, Warren and Hahn, "Clouds: Climatology" (Encyclopedia of Atmospheric Sciences, 2014), table 3
//  - how high the levels of middle and high clouds reach in the tropics, in temperate and polar regions: WMO, International Cloud Atlas, table 6
//  - mean temperature of each latitude in January and July: P. Dutta, Lecture Notes on Climatology, table 1
//  - 6.5 degrees colder for each kilometre up: ICAO standard atmosphere. Dew point: Alduchov and Eskridge (1996). Height at which rising
//    air makes a cloud: 125 m for each degree between temperature and dew point (Espy; Lawrence 2005)
//  - cover from humidity: Sundqvist et al. (1989), with the constants for the ground of appendix A in arXiv:2408.02161 (2024)
//  - humidity: 75 to 80 % over the sea, 70 to 80 % over most land, 30 to 60 % over deserts and high terrain (Dai 2006)
// Told in words by these sources, and put into numbers here: that rain clouds are rare in the tropics and common beyond 40
// degrees, thunderstorms strongest near the equator and on land in the afternoon, low decks thickest over the sea before dawn,
// that the driest belts lie at 25 degrees; lens clouds need mountains, virga dry air, mother-of-pearl clouds a polar winter.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

#include "dve/weather_settings.hpp"

namespace dve {

enum class CloudKind : std::uint8_t { Clear, Stratus, Stratocumulus, Cumulus, Cumulonimbus, Nimbostratus, Altostratus, Altocumulus, High };
inline constexpr std::size_t kCloudKinds = 9U;
inline constexpr std::array<const char*, kCloudKinds> kCloudKindNames{"clear", "stratus", "stratocumulus", "cumulus", "cumulonimbus", "nimbostratus", "altostratus", "altocumulus", "high"};

// What the air of a place is like. Heights in metres; those of the levels above the sea, those of the bases above the ground.
struct Air {
    float celsius{}, dewCelsius{}, humidity{};      // at the ground; humidity 0 .. 1
    float cover{};                                  // share of the sky that this humidity fills with cloud
    float heapBase{}, stratusBase{}, layerBase{};   // cumulus and thunderstorms; stratus; stratocumulus
    float middleLow{}, middleHigh{}, highLow{}, highHigh{}, ice{}; // levels of middle and high clouds; ice: where cirrus mostly is
    float tropopause{};
};

struct AutoWeather {
    WeatherSettings settings{};   // a named sky and its dials
    CloudKind kind{CloudKind::Clear};
    Air air{};
    float baseMeters{};           // of its clouds, above the ground
    std::array<float, kCloudKinds> odds{}; // of each kind here and now, together 1
};

namespace climate_detail {
[[nodiscard]] inline float smooth(float low, float high, float v) noexcept { const float t = std::clamp((v - low) / (high - low), 0.0F, 1.0F); return t * t * (3.0F - 2.0F * t); }
[[nodiscard]] inline float belt(float v, float middle, float width) noexcept { const float d = (v - middle) / width; return std::exp(-d * d); }
[[nodiscard]] inline std::uint32_t mix(std::uint32_t v) noexcept { v ^= v >> 16U; v *= 0x7FEB352DU; v ^= v >> 15U; v *= 0x846CA68BU; return v ^ (v >> 16U); }
[[nodiscard]] inline float dice(std::uint32_t seed, std::uint32_t spell, std::uint32_t what) noexcept { return static_cast<float>(mix(mix(mix(seed + 0x9E3779B9U) ^ spell) + what * 0x632BE5ABU) >> 8U) / 16777216.0F; }
[[nodiscard]] inline float share(float t, float a, float b) noexcept { return a + (b - a) * t; }

// Mean of January and July in Celsius, 90 degrees north to 90 south
[[nodiscard]] inline float sea_level_celsius(float latitude, float day, float swing) noexcept {
    static constexpr std::array<std::array<float, 2>, 19> kFahrenheit{{{-42.0F, 30.0F}, {-26.0F, 35.6F}, {-15.3F, 45.1F}, {3.0F, 57.4F}, {19.2F, 64.6F}, {41.0F, 75.2F}, {58.1F, 81.1F}, {71.2F, 82.4F}, {78.4F, 80.4F}, {79.5F, 78.1F},
        {79.3F, 75.0F}, {77.7F, 68.0F}, {71.4F, 58.5F}, {60.1F, 48.2F}, {46.6F, 38.1F}, {35.8F, 15.6F}, {25.7F, -9.4F}, {12.6F, -39.1F}, {7.7F, -54.0F}}};
    const float at = std::clamp((90.0F - latitude) / 10.0F, 0.0F, 18.0F); const auto i = std::min(static_cast<std::size_t>(at), std::size_t{17}); const float t = at - static_cast<float>(i);
    const float january = share(t, kFahrenheit[i][0], kFahrenheit[i + 1U][0]), july = share(t, kFahrenheit[i][1], kFahrenheit[i + 1U][1]);
    const float f = 0.5F * (january + july) - 0.5F * swing * (july - january) * std::cos(2.0F * std::numbers::pi_v<float> * (day - 15.0F) / 365.0F);
    return (f - 32.0F) / 1.8F;
}
// A value for polar, temperate and tropical regions
[[nodiscard]] inline float regions(float away, float polar, float temperate, float tropical) noexcept { return away > 45.0F ? share(smooth(50.0F, 70.0F, away), temperate, polar) : share(smooth(20.0F, 35.0F, away), tropical, temperate); }
} // namespace climate_detail

[[nodiscard]] inline float dew_point_celsius(float celsius, float humidity) noexcept {
    const float g = std::log(std::clamp(humidity, 0.01F, 1.0F)) + 17.625F * celsius / (243.04F + celsius); return 243.04F * g / (17.625F - g);
}
// How much of the sky is cloud when the air at the ground is as humid as that. sea 0 land .. 1
[[nodiscard]] inline float cover_of_humidity(float humidity, float sea) noexcept {
    const float full = 0.90F + 0.05F * sea, first = 0.55F; return humidity <= first ? 0.0F : 1.0F - std::sqrt((std::min(humidity, full) - full) / (first - full));
}

// sunHeight: sine of the sun's height. change: how much drier (below 0) or more humid than on average the weather of the hour is, -1 .. 1.
[[nodiscard]] inline Air air_of(const WeatherSettings& w, float sunHeight, float change) noexcept {
    using namespace climate_detail; const float away = std::abs(w.latitude), sea = std::clamp(w.sea, 0.0F, 1.0F), up = w.altitude * 0.001F; Air a;
    const float mean = w.temperature > -100.0F ? w.temperature : sea_level_celsius(w.latitude, w.day, share(sea, 1.2F, 0.7F)) - 6.5F * up; // land swings more than the sea
    const float dry = std::min(0.75F - 0.40F * belt(away, 25.0F, 8.0F), 0.75F - 0.07F * std::max(up, 0.0F));
    const float usual = w.humidity >= 0.0F ? w.humidity : share(sea, std::max(dry, 0.30F), 0.78F);
    const float humid = std::clamp(usual + (w.humidity >= 0.0F ? 0.10F : 0.18F) * change, 0.03F, 1.0F);
    a.dewCelsius = dew_point_celsius(mean, humid);
    // The day warms the ground, the water in the air stays the same
    a.celsius = mean + (w.temperature > -100.0F ? 0.0F : share(sea, 4.0F, 0.6F) * (std::clamp(sunHeight * 1.6F, -0.8F, 1.0F) - 0.1F)); a.celsius = std::max(a.celsius, a.dewCelsius);
    a.humidity = std::min(std::exp(17.625F * a.dewCelsius / (243.04F + a.dewCelsius) - 17.625F * a.celsius / (243.04F + a.celsius)), 1.0F);
    a.cover = cover_of_humidity(humid, sea);
    const float rise = 125.0F * (a.celsius - a.dewCelsius), usualRise = share(sea, 1100.0F, 600.0F), against = std::clamp(rise / usualRise, 0.35F, 2.0F);
    a.heapBase = std::max(rise, 180.0F); a.stratusBase = share(sea, 500.0F, 400.0F) * std::min(against, 1.5F); a.layerBase = share(sea, 1000.0F, 600.0F) * against;
    a.middleLow = 2000.0F; a.middleHigh = regions(away, 4000.0F, 7000.0F, 8000.0F); a.highLow = regions(away, 3000.0F, 5000.0F, 6000.0F); a.highHigh = regions(away, 8000.0F, 13000.0F, 18000.0F);
    a.tropopause = share(smooth(18.0F, 68.0F, away), 17000.0F, 9000.0F);
    // Cirrus lies at 13.5 km at 5 degrees, 9.5 at 45 and 7 at 65
    a.ice = std::clamp(away < 45.0F ? share(std::clamp((away - 5.0F) / 40.0F, 0.0F, 1.0F), 13500.0F, 9500.0F) : 9500.0F - 125.0F * (away - 45.0F), a.highLow, std::min(a.highHigh, a.tropopause));
    return a;
}

// How likely each kind of cloud is to rule the sky
[[nodiscard]] inline std::array<float, kCloudKinds> cloud_odds(const WeatherSettings& w, const Air& a, float sunHeight) noexcept {
    using namespace climate_detail; const float away = std::abs(w.latitude), sea = std::clamp(w.sea, 0.0F, 1.0F);
    static constexpr std::array<std::array<float, 2>, kCloudKinds> kMeasured{{{22.0F, 3.0F}, {5.0F, 13.0F}, {12.0F, 22.0F}, {5.0F, 13.0F}, {4.0F, 6.0F}, {5.0F, 5.0F}, {4.0F, 6.0F}, {17.0F, 18.0F}, {22.0F, 12.0F}}}; // % over land, over sea
    std::array<float, kCloudKinds> odds{}; for (std::size_t i = 0; i < kCloudKinds; ++i) odds[i] = share(sea, kMeasured[i][0], kMeasured[i][1]);
    const auto times = [&](CloudKind k, float v) { odds[static_cast<std::size_t>(k)] *= std::max(v, 0.0F); };
    const float noon = smooth(0.10F, 0.65F, sunHeight), night = 1.0F - smooth(-0.12F, 0.10F, sunHeight), warm = smooth(4.0F, 24.0F, a.celsius), land = 1.0F - sea;
    const float moist = a.cover / 0.35F, wet = std::min(moist * moist, 4.0F); // 1 in the usual air
    times(CloudKind::Clear, share(sea, 0.56F, 0.9F) * std::pow(std::max(1.0F - a.cover, 0.0F) / 0.65F, share(sea, 1.6F, 2.5F)));
    times(CloudKind::Stratus, std::min(moist, 2.5F) * (1.0F + 0.35F * night - 0.25F * noon) * (1.0F + sea * smooth(65.0F, 78.0F, away) * smooth(-4.0F, 0.0F, a.celsius)) * smooth(0.30F, 0.62F, a.humidity) * share(sea, 1.3F, 0.9F));
    times(CloudKind::Stratocumulus, std::min(0.25F + 0.75F * moist, 2.0F) * (1.0F + 0.25F * night - 0.20F * noon) * (1.0F + 0.5F * sea * belt(away, 24.0F, 9.0F)) * smooth(0.15F, 0.45F, a.humidity) * share(sea, 1.15F, 0.8F));
    times(CloudKind::Cumulus, std::min(0.20F + 0.80F * moist, 1.4F) * share(sea, share(night, 0.7F + 1.3F * noon, 0.1F), 1.0F) * (0.25F + 0.95F * warm) * (1.0F - 0.6F * smooth(55.0F, 75.0F, away)) * share(sea, 2.0F, 1.15F));
    times(CloudKind::Cumulonimbus, wet * warm * (0.45F + 2.2F * belt(away, 0.0F, 11.0F)) * share(sea, 0.8F + 2.6F * noon, 1.35F));
    times(CloudKind::Nimbostratus, wet * share(smooth(22.0F, 45.0F, away), 0.15F, 2.0F));
    times(CloudKind::Altostratus, std::min(moist, 2.0F) * share(smooth(20.0F, 45.0F, away), 0.7F, 1.8F));
    const float aloft = 0.32F + 0.75F * std::min(moist, 1.0F); // over dry belts there is little to make clouds of higher up, either
    times(CloudKind::Altocumulus, aloft * (1.0F + 1.6F * w.mountains * land));
    times(CloudKind::High, aloft * (1.2F - 0.35F * std::min(moist, 2.0F)));
    float all = 0.0F; for (const float v : odds) all += v;
    for (float& v : odds) v /= all;
    return odds;
}

// The weather at a time. Every `spell` seconds the next one comes; the humidity goes up and down over some of them, as when
// fronts pass, so that ice clouds thicken into rain and rain breaks up into heaps. The same settings always give the same weather.
[[nodiscard]] inline AutoWeather auto_weather(const WeatherSettings& w, double seconds, float sunHeight) noexcept {
    using namespace climate_detail; using ::rtp::atmo::WeatherPreset;
    // The sun counts in three steps, so that the choice does not waver as it moves
    const int light = sunHeight < -0.06F ? 0 : sunHeight < 0.24F ? 1 : 2; const float sun = light == 0 ? -0.4F : light == 1 ? 0.1F : 0.7F;
    const auto spell = static_cast<std::uint32_t>(static_cast<std::int64_t>(std::floor(seconds / std::max(w.spell, 1.0F)))); const std::uint32_t seed = weather_seed(w);
    const auto roll = [&](std::uint32_t what) { return dice(seed, spell, what); };
    const std::uint32_t front = spell / 4U; const float into = static_cast<float>(spell % 4U) / 4.0F; const float change = share(into * into * (3.0F - 2.0F * into), 2.0F * dice(seed, front, 90U) - 1.0F, 2.0F * dice(seed, front + 1U, 90U) - 1.0F);
    AutoWeather out; out.air = air_of(w, sun, change); out.odds = cloud_odds(w, out.air, sun); const Air& a = out.air;
    float left = roll(1U); std::size_t kind = 0; while (kind + 1U < kCloudKinds && left >= out.odds[kind]) left -= out.odds[kind++];
    while (kind > 0U && !(out.odds[kind] > 0.0F)) --kind;
    out.kind = static_cast<CloudKind>(kind);

    const float r = roll(2U), much = roll(3U), away = std::abs(w.latitude), warm = smooth(12.0F, 24.0F, a.celsius), ground = std::max(w.altitude, 0.0F);
    const bool winter = a.celsius < -8.0F && away > 58.0F, frost = a.celsius < 0.0F;
    float cover = 1.0F, density = 1.0F, darkness = 1.0F, rain = 0.0F, haze = 1.0F; WeatherPreset sky = light == 0 ? WeatherPreset::Calm : WeatherPreset::Cumulus; // calm has the colours of the scene, by day the sky is blue
    switch (out.kind) {
        case CloudKind::Clear: cover = 0.0F; out.baseMeters = a.heapBase; break;
        case CloudKind::Stratus: sky = WeatherPreset::Coastal; out.baseMeters = a.stratusBase * share(much, 0.6F, 1.3F); haze = share(smooth(0.80F, 0.97F, a.humidity), 1.0F, 2.6F); break;
        case CloudKind::Stratocumulus: sky = r < 0.62F ? WeatherPreset::Highlands : r < 0.94F ? WeatherPreset::Breeze : WeatherPreset::Asperitas; out.baseMeters = a.layerBase * share(much, 0.8F, 1.3F); cover = sky == WeatherPreset::Asperitas ? 1.0F : share(much, 1.05F, 1.35F); break;
        case CloudKind::Cumulus:
            out.baseMeters = a.heapBase; cover = share(much, 0.75F, 1.15F) + 0.25F * (a.cover - 0.4F);
            sky = light < 2 && r < 0.55F * warm ? (light == 1 ? WeatherPreset::SunsetTower : WeatherPreset::SilverTower) : r < 0.70F || light == 2 ? WeatherPreset::Cumulus : WeatherPreset::Calm; if (r >= 0.70F) cover *= 0.72F;
            break;
        case CloudKind::Cumulonimbus:
            sky = r < 0.42F ? WeatherPreset::Anvil : r < 0.72F ? WeatherPreset::Storm : r < 0.88F ? WeatherPreset::Lightning : WeatherPreset::Mammatus; out.baseMeters = a.heapBase; rain = sky == WeatherPreset::Storm ? share(much, 0.6F, 1.0F) : sky == WeatherPreset::Lightning ? share(much, 0.0F, 0.6F) : 0.0F;
            break;
        case CloudKind::Nimbostratus: sky = r < 0.65F ? WeatherPreset::Nimbostratus : WeatherPreset::Rain; out.baseMeters = a.layerBase * share(much, 0.55F, 0.9F); rain = share(much, 0.2F, 0.7F); break;
        case CloudKind::Altostratus: sky = WeatherPreset::Nimbostratus; out.baseMeters = share(much, a.middleLow, 0.5F * (a.middleLow + a.middleHigh)) - ground; darkness = 0.7F; density = 0.8F; break;
        case CloudKind::Altocumulus:
            out.baseMeters = share(much, a.middleLow + 400.0F, share(0.7F, a.middleLow, a.middleHigh)) - ground; sky = r < 0.02F ? WeatherPreset::Iridescent : WeatherPreset::Altocumulus;
            if (roll(4U) < 0.75F * w.mountains) sky = WeatherPreset::Lenticular;
            else if (light == 1 && roll(5U) < smooth(8.0F, 18.0F, a.celsius - a.dewCelsius)) sky = WeatherPreset::Virga; // it falls, and dries up on its way
            cover = share(roll(6U), 0.85F, 1.15F);
            break;
        case CloudKind::High:
            sky = r < 0.62F ? WeatherPreset::Cirrus : WeatherPreset::Cirrostratus; out.baseMeters = a.ice * share(much, 0.88F, 1.10F) - ground; cover = share(roll(6U), 0.7F, 1.2F);
            if (winter && light == 1 && roll(4U) < 0.12F) { sky = WeatherPreset::Nacreous; out.baseMeters = share(much, 16000.0F, 25000.0F) - ground; cover = 1.0F; }
            break;
    }
    // From high mountains one looks down on what lies low
    if (light == 1 && (out.kind == CloudKind::Stratus || out.kind == CloudKind::Stratocumulus) && roll(7U) < smooth(1200.0F, 2600.0F, ground)) { sky = r < 0.5F ? WeatherPreset::CloudSea : WeatherPreset::GoldenCloudSea; out.baseMeters = ::rtp::atmo::get_weather_preset(sky).cloud_base_m; cover = 1.0F; haze = 1.0F; }

    // What the scene, the script or the player set changes what was chosen
    WeatherSettings& s = out.settings; s = w; s.sky = static_cast<std::uint32_t>(sky) + 1U; out.baseMeters = std::max(out.baseMeters, 120.0F);
    const auto dial = [](float v, float low, float high) { return std::clamp(v, low, high); };
    s.cover = dial(cover * w.cover, 0.0F, 2.0F); s.density = dial(density * w.density, 0.1F, 4.0F); s.darkness = dial(darkness * w.darkness, 0.0F, 3.0F); s.haze = dial(haze * w.haze, 0.0F, 8.0F);
    s.height = dial(out.baseMeters / ::rtp::atmo::get_weather_preset(sky).cloud_base_m * w.height, 0.25F, 4.0F);
    out.baseMeters = ::rtp::atmo::get_weather_preset(sky).cloud_base_m * s.height / std::max(w.height, 0.25F); // where they will stand, once the dial has had its say
    s.wind = dial(w.wind * share(roll(8U), 0.6F, 1.5F), 0.0F, 8.0F); s.rain = w.rain >= 0.0F ? w.rain : frost ? 0.0F : rain; // snow is not drawn
    // Other clouds stand above them on most days, on their own account
    const float ice = std::max(a.ice - ground, 3000.0F) * 0.001F, middle = std::max(share(0.45F, a.middleLow, a.middleHigh) - ground, 2000.0F) * 0.001F;
    s.high = dial(w.high * share(roll(9U), 0.1F, 1.7F) * share(a.cover, 0.8F, 1.2F), 0.0F, 2.0F); s.middle = dial(w.middle * std::max(share(roll(10U), -0.5F, 1.7F), 0.0F) * share(a.cover, 0.7F, 1.3F), 0.0F, 2.0F);
    s.high_at = dial(ice * w.high_at / WeatherSettings{}.high_at, 3.0F, 18.0F); s.middle_at = dial(middle * w.middle_at / WeatherSettings{}.middle_at, 2.0F, 8.0F);
    s.seed = static_cast<float>(1U + mix(seed * 0x9E3779B1U + spell) % 9999U);
    s.fade = std::max(w.fade, std::min(0.12F * w.spell, 60.0F)); if (w.fade <= 0.0F) s.fade = 0.0F;
    return out;
}

// What is to be drawn: the weather as it is set, or the one that chose itself
[[nodiscard]] inline WeatherSettings weather_now(const WeatherSettings& w, double seconds, float sunHeight) noexcept { return w.sky == kWeatherAuto ? auto_weather(w, seconds, sunHeight).settings : w; }

} // namespace dve
