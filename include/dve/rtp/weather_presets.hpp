#pragma once

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string_view>

namespace rtp::atmo {

enum class WeatherPreset : std::uint8_t {
    Calm   = 0,
    Breeze = 1,
    Rain   = 2,
    Storm  = 3,
    Cirrus = 4,
    Dusk = 5,
    Highlands = 6,
    Coastal = 7,
    Cumulus = 8,
    Anvil = 9,
    Lightning = 10,
    Altocumulus = 11,
    Iridescent = 12,
    Nacreous = 13,
    SunsetTower = 14,
    SilverTower = 15,
    CloudSea = 16,
    GoldenCloudSea = 17,
    Asperitas = 18,
    Mammatus = 19,
    Lenticular = 20,
    Nimbostratus = 21,
    Cirrostratus = 22,
    Virga = 23,
};

[[nodiscard]] constexpr const char* weather_preset_name(WeatherPreset w) noexcept {
    switch (w) {
        case WeatherPreset::Calm:   return "calm";
        case WeatherPreset::Breeze: return "breeze";
        case WeatherPreset::Rain:   return "rain";
        case WeatherPreset::Storm:  return "storm";
        case WeatherPreset::Cirrus: return "cirrus";
        case WeatherPreset::Dusk: return "dusk";
        case WeatherPreset::Highlands: return "highlands";
        case WeatherPreset::Coastal: return "coastal";
        case WeatherPreset::Cumulus: return "cumulus";
        case WeatherPreset::Anvil: return "anvil";
        case WeatherPreset::Lightning: return "lightning";
        case WeatherPreset::Altocumulus: return "altocumulus";
        case WeatherPreset::Iridescent: return "iridescent";
        case WeatherPreset::Nacreous: return "nacreous";
        case WeatherPreset::SunsetTower: return "sunset-tower";
        case WeatherPreset::SilverTower: return "silver-tower";
        case WeatherPreset::CloudSea: return "cloud-sea";
        case WeatherPreset::GoldenCloudSea: return "golden-cloud-sea";
        case WeatherPreset::Asperitas: return "asperitas";
        case WeatherPreset::Mammatus: return "mammatus";
        case WeatherPreset::Lenticular: return "lenticular";
        case WeatherPreset::Nimbostratus: return "nimbostratus";
        case WeatherPreset::Cirrostratus: return "cirrostratus";
        case WeatherPreset::Virga: return "virga";
    }
    return "breeze";
}

[[nodiscard]] inline std::optional<WeatherPreset> parse_weather_preset_arg(std::string_view s) noexcept {
    for (auto preset : {WeatherPreset::Calm, WeatherPreset::Breeze, WeatherPreset::Rain, WeatherPreset::Storm,
                        WeatherPreset::Cirrus, WeatherPreset::Dusk, WeatherPreset::Highlands, WeatherPreset::Coastal,
                        WeatherPreset::Cumulus, WeatherPreset::Anvil, WeatherPreset::Lightning,
                        WeatherPreset::Altocumulus, WeatherPreset::Iridescent, WeatherPreset::Nacreous,
                        WeatherPreset::SunsetTower, WeatherPreset::SilverTower, WeatherPreset::CloudSea,
                        WeatherPreset::GoldenCloudSea, WeatherPreset::Asperitas, WeatherPreset::Mammatus,
                        WeatherPreset::Lenticular, WeatherPreset::Nimbostratus, WeatherPreset::Cirrostratus, WeatherPreset::Virga}) {
        if (s == weather_preset_name(preset)) return preset;
    }
    return std::nullopt;
}

struct WeatherParams {
    float wind_mps       = 8.5f;
    float cloud_coverage = 0.38f;
    float cloud_darkness = 0.05f;
    float cloud_base_m   = 1200.0f;
    float rain_intensity = 0.0f;
    float lightning_rate = 0.0f;
    float haze           = 1.3f;
    float mist           = 0.0f;
};

[[nodiscard]] constexpr WeatherParams get_weather_preset(WeatherPreset w) noexcept {
    switch (w) {
        case WeatherPreset::Calm:   return { 3.2f, 0.18f, 0.00f, 1400.0f, 0.00f, 0.00f, 1.0f, 0.00f};
        case WeatherPreset::Breeze: return { 8.5f, 0.38f, 0.05f, 1200.0f, 0.00f, 0.00f, 1.3f, 0.00f};
        case WeatherPreset::Rain:   return {11.0f, 0.92f, 0.55f,  800.0f, 0.65f, 0.10f, 1.6f, 0.05f};
        case WeatherPreset::Storm:  return {21.0f, 0.95f, 0.85f,  650.0f, 0.85f, 0.70f, 1.6f, 0.05f};
        case WeatherPreset::Cirrus:    return {18.0f, 0.35f, 0.05f, 6400.0f, 0, 0, 1.1f, 0};
        case WeatherPreset::Dusk:      return { 6.0f, 0.58f, 0.60f, 1700.0f, 0, 0, 1.4f, 0};
        case WeatherPreset::Highlands: return { 9.0f, 0.70f, 0.22f, 1350.0f, 0, 0, 1.2f, 0};
        case WeatherPreset::Coastal:   return {12.0f, 0.98f, 0.30f,  700.0f, 0, 0, 1.8f, 0};
        case WeatherPreset::Cumulus:   return { 5.5f, 0.40f, 0.00f, 1500.0f, 0, 0, 1.0f, 0};
        case WeatherPreset::Anvil:     return {13.0f, 0.74f, 0.42f, 1200.0f, 0, 0.15f, 1.6f, 0};
        case WeatherPreset::Lightning: return {21.0f, 0.97f, 0.88f,  950.0f, 0, 0.30f, 1.9f, 0};
        case WeatherPreset::Altocumulus: return {9.0f, 0.62f, 0.10f, 3500.0f, 0, 0, 1.0f, 0};
        case WeatherPreset::Iridescent: return {7.0f, 0.41f, 0.15f, 5600.0f, 0, 0, 1.1f, 0};
        case WeatherPreset::Nacreous:  return {24.0f, 0.25f, 0.08f, 20000.0f, 0, 0, 1.2f, 0};
        case WeatherPreset::SunsetTower: return {9.0f, 0.65f, 0.18f, 1800.0f, 0, 0, 1.3f, 0};
        case WeatherPreset::SilverTower: return {9.0f, 0.65f, 0.18f, 1500.0f, 0, 0, 1.3f, 0};
        case WeatherPreset::CloudSea: return {9.0f, 0.65f, 0.18f, 2700.0f, 0, 0, 1.3f, 0};
        case WeatherPreset::GoldenCloudSea: return {9.0f, 0.65f, 0.18f, 2900.0f, 0, 0, 1.3f, 0};
        case WeatherPreset::Asperitas: return {9.0f, 0.65f, 0.18f, 1100.0f, 0, 0, 1.3f, 0};
        case WeatherPreset::Mammatus: return {12.0f, 0.88f, 0.48f, 1550.0f, 0, 0, 1.4f, 0};
        case WeatherPreset::Lenticular: return {22.0f, 0.37f, 0.13f, 4200.0f, 0, 0, 1.0f, 0};
        case WeatherPreset::Nimbostratus: return {7.0f, 0.98f, 0.52f, 680.0f, 0.47f, 0, 2.0f, 0.09f};
        case WeatherPreset::Cirrostratus: return {17.0f, 0.70f, 0.05f, 8300.0f, 0, 0, 1.0f, 0};
        case WeatherPreset::Virga: return {14.0f, 0.44f, 0.20f, 2600.0f, 0, 0, 1.2f, 0};
    }
    return {8.5f, 0.38f, 0.05f, 1200.0f, 0.00f, 0.00f, 1.3f, 0.00f};
}

} // namespace rtp::atmo
