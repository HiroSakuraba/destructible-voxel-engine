#pragma once
#include "cloud_shapes.hpp"
#include "dve/weather_light.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
namespace dve::player {
inline std::optional<CloudFormation> weather_formation(::rtp::atmo::WeatherPreset preset, const WeatherSettings& dials, float eye) noexcept {
    using ::rtp::atmo::WeatherPreset;
    if (dials.shapes <= 0.5F) return std::nullopt;
    switch (preset) {
        case WeatherPreset::SunsetTower: case WeatherPreset::SilverTower: return CloudFormation::Towers;
        case WeatherPreset::CloudSea: case WeatherPreset::GoldenCloudSea: return CloudFormation::Sea;
        case WeatherPreset::Anvil: return CloudFormation::Storm;
        case WeatherPreset::Lenticular: return CloudFormation::Lenses;
        case WeatherPreset::Virga: return CloudFormation::Banks;
        case WeatherPreset::Coastal: case WeatherPreset::Lightning: case WeatherPreset::Asperitas: case WeatherPreset::Mammatus: case WeatherPreset::Nimbostratus:
            if (eye > ::rtp::atmo::get_weather_preset(preset).cloud_base_m * dials.height - 400.0F) return CloudFormation::Sea;
            return std::nullopt;
        default: return std::nullopt;
    }
}
inline float weather_sun_height(::rtp::atmo::WeatherPreset preset, Float3 toSun) noexcept {
    using ::rtp::atmo::WeatherPreset; const float real = toSun.y / std::sqrt(std::max(toSun.x * toSun.x + toSun.z * toSun.z, 1.0e-4F));
    switch (preset) {
        case WeatherPreset::SilverTower: return 0.62F;
        case WeatherPreset::SunsetTower: return 0.24F;
        case WeatherPreset::CloudSea: case WeatherPreset::GoldenCloudSea: return 0.17F;
        case WeatherPreset::Anvil: return 0.35F;
        case WeatherPreset::Virga: return 0.20F;
        case WeatherPreset::Lenticular: return std::clamp(real, 0.12F, 2.0F);
        default: return std::clamp(real, 0.25F, 2.0F);
    }
}
// The light of these skies stands as high as suits them, wherever the scene's sun is (ShapeSun in shaders/common/sky_shapes.hlsli).
inline std::array<float, 3> weather_sun_way(Float3 toSun, float height) noexcept {
    const float flat = 1.0F / std::sqrt(std::max(toSun.x * toSun.x + toSun.z * toSun.z, 1.0e-6F)), x = toSun.x * flat, z = toSun.z * flat, one = 1.0F / std::sqrt(x * x + z * z + height * height);
    return {x * one, height * one, z * one};
}
 } // namespace dve::player
