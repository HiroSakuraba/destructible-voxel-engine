#include "dve/scene_looks.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace dve {
namespace {

void sun_height(RenderEnvironment& e, float degrees) noexcept {
    const float across = std::sqrt(e.sunDirection.x * e.sunDirection.x + e.sunDirection.z * e.sunDirection.z), a = degrees * 0.017453293F;
    const float x = across > 1.0e-4F ? e.sunDirection.x / across : 0.6F, z = across > 1.0e-4F ? e.sunDirection.z / across : 0.8F;
    e.sunDirection = {x * std::cos(a), std::sin(a), z * std::cos(a)};
}
void colors(RenderEnvironment& e, Float3 sun, float strength, Float3 sky, Float3 ground) noexcept {
    e.skyMode = SkyMode::Colors; e.sunColor = sun; e.sunIntensity = strength; e.skyColor = sky; e.groundColor = ground;
}
void physical(RenderEnvironment& e, float strength, float haze) noexcept {
    e.skyMode = SkyMode::Physical; e.sunColor = {1.0F, 1.0F, 1.0F}; e.sunIntensity = strength; e.atmosphereMieScale = haze;
}
void weather(RenderEnvironment& e, ::rtp::atmo::WeatherPreset sky) noexcept { e.weather.sky = static_cast<std::uint32_t>(sky) + 1U; }

} // namespace

std::optional<std::size_t> find_scene_look(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kSceneLooks.size(); ++i) if (name == kSceneLooks[i].name) return i;
    return std::nullopt;
}

std::string scene_look_names() {
    std::string all;
    for (const SceneLook& look : kSceneLooks) { if (!all.empty()) all += ", "; all += look.name; }
    return all;
}

bool parse_scene_look(std::string_view text, std::size_t& look, LookMake& make) noexcept {
    LookMake wanted = LookMake::Game;
    if (const auto at = text.find(':'); at != std::string_view::npos) {
        const std::string_view kind = text.substr(at + 1U);
        if (kind == "film") wanted = LookMake::Film; else if (kind != "game") return false;
        text = text.substr(0U, at);
    }
    const auto found = find_scene_look(text);
    if (!found) return false;
    look = *found; make = wanted;
    return true;
}

void apply_scene_look(std::size_t look, LookMake make, RenderEnvironment& e) noexcept {
    if (look >= kSceneLooks.size()) return;
    using Sky = ::rtp::atmo::WeatherPreset;
    const bool film = make == LookMake::Film;
    const RenderEnvironment fresh{};

    // What every look starts from, so that one look after another leaves nothing behind
    e.lightKind = RenderEnvironment::LightKind::Scene; e.lightLevel = 1.0F; e.lightWhiteKelvin = 0.0F; e.lightFill = 1.0F;
    e.skyMode = fresh.skyMode; e.sunColor = fresh.sunColor; e.sunIntensity = fresh.sunIntensity; e.skyColor = fresh.skyColor; e.groundColor = fresh.groundColor;
    e.volumetricFogHeightFalloffPerMeter = fresh.volumetricFogHeightFalloffPerMeter; e.volumetricFogAnisotropy = fresh.volumetricFogAnisotropy; e.volumetricFogMaxDistanceMeters = fresh.volumetricFogMaxDistanceMeters; e.fogColor = fresh.fogColor; e.volumetricFogAlbedo = fresh.volumetricFogAlbedo;
    e.studioLamps = e.jewelLamps = e.lightBox = false; e.weather = WeatherSettings{}; e.globalTint = {1.0F, 1.0F, 1.0F};
    e.fogDensityPerMeter = 0.0F; e.fogStartMeters = 0.0F; e.fogHeightFalloffPerMeter = 0.0F; e.volumetricFogDensityPerMeter = 0.0F;
    e.atmosphereMieScale = e.atmosphereRayleighScale = e.atmosphereOzoneScale = 1.0F; e.aerialPerspectiveScale = 1.0F; e.sunDisc = 1.0F;
    // Colours stay as painted up to white, where it rolls off; the usual film curve greys bright, colourful scenes
    e.tonemapOperator = TonemapOperator::PBRNeutral; e.exposure = 1.0F;
    e.bloomThreshold = 1.0F; e.bloomIntensity = 0.06F; e.bloomRadius = 4.0F;
    e.shadowStrength = 0.92F; e.shadowSoftnessRadians = 0.012F; e.shadowMode = film ? ShadowMode::Hybrid : ShadowMode::Soft;
    e.shadowFilter = film ? RenderEnvironment::ShadowFilter::Pcss : RenderEnvironment::ShadowFilter::Pcf; e.shadowTaps = film ? 32U : 16U;
    e.shadowSamples = film ? 16U : 4U; e.screenShadowMeters = film ? 0.35F : 0.0F;
    e.ambientOcclusionSamples = film ? 16U : 6U; e.ambientOcclusionMaxDistanceMeters = 1.0F;
    e.volumetricFogSamples = film ? 64U : fresh.volumetricFogSamples; e.cloudSteps = 0.0F;

    switch (look) {
        case 0: // fair-day
            sun_height(e, 42.0F); physical(e, 3.4F, 1.0F); weather(e, Sky::Cumulus); e.exposure = 1.1F; break;
        case 1: // golden-hour
            sun_height(e, 10.0F); colors(e, {1.0F, 0.66F, 0.34F}, 3.6F, {0.44F, 0.38F, 0.46F}, {0.40F, 0.27F, 0.18F}); weather(e, Sky::SunsetTower);
            e.weather.ground = 0.0F; e.weather.rain = 0.0F; e.exposure = 1.3F; e.shadowSoftnessRadians = 0.016F; e.bloomIntensity = 0.10F; break;
        case 2: // blue-hour
            sun_height(e, 2.0F); colors(e, {1.0F, 0.52F, 0.40F}, 0.25F, {0.40F, 0.54F, 0.92F}, {0.20F, 0.20F, 0.28F}); weather(e, Sky::Dusk);
            e.weather.ground = 0.0F; e.exposure = 1.35F; e.shadowSoftnessRadians = 0.06F; break;
        case 3: // pink-cloud-sea
            sun_height(e, 16.0F); colors(e, {1.0F, 0.78F, 0.72F}, 2.5F, {0.36F, 0.36F, 0.62F}, {0.42F, 0.30F, 0.40F}); weather(e, Sky::CloudSea);
            e.weather.ground = 0.0F; e.exposure = 1.25F; e.shadowSoftnessRadians = 0.02F; e.bloomIntensity = 0.10F; break;
        case 4: // golden-cloud-sea
            sun_height(e, 12.0F); colors(e, {1.0F, 0.74F, 0.42F}, 3.0F, {0.34F, 0.40F, 0.56F}, {0.46F, 0.33F, 0.20F}); weather(e, Sky::GoldenCloudSea);
            e.weather.ground = 0.0F; e.exposure = 1.2F; e.shadowSoftnessRadians = 0.02F; e.bloomIntensity = 0.12F; break;
        case 5: // soft-overcast
            sun_height(e, 50.0F); colors(e, {0.96F, 0.98F, 1.0F}, 0.5F, {0.62F, 0.66F, 0.72F}, {0.30F, 0.30F, 0.29F}); weather(e, Sky::Coastal);
            e.weather.ground = 0.0F; e.exposure = 1.15F; e.shadowSoftnessRadians = 0.10F; e.shadowStrength = 0.6F; break;
        case 6: // misty-morning
            sun_height(e, 14.0F); colors(e, {1.0F, 0.84F, 0.64F}, 2.6F, {0.56F, 0.64F, 0.72F}, {0.34F, 0.32F, 0.28F}); weather(e, Sky::Cirrostratus);
            e.weather.ground = 0.0F; e.weather.haze = 2.0F; e.exposure = 1.1F; e.bloomIntensity = 0.12F; e.shadowSoftnessRadians = 0.03F;
            e.fogDensityPerMeter = film ? 0.030F : 0.035F; e.fogStartMeters = 2.5F; e.fogColor = {0.78F, 0.83F, 0.86F}; e.fogHeightFalloffPerMeter = 0.10F;
            if (film) { e.volumetricFogDensityPerMeter = 0.004F; e.volumetricFogHeightFalloffPerMeter = 0.12F; e.volumetricFogAlbedo = {1.0F, 1.0F, 1.0F}; e.volumetricFogAnisotropy = 0.7F; e.volumetricFogMaxDistanceMeters = 160.0F; }
            break;
        case 7: // storm-light
            sun_height(e, 28.0F); colors(e, {0.86F, 0.93F, 1.0F}, 0.6F, {0.42F, 0.47F, 0.55F}, {0.22F, 0.23F, 0.24F}); weather(e, Sky::Storm);
            e.weather.ground = 0.0F; e.weather.wet = 0.8F; e.exposure = 1.25F; e.shadowSoftnessRadians = 0.05F; break;
        case 8: // moonlit-night
            sun_height(e, 38.0F); e.lightKind = RenderEnvironment::LightKind::Moonlight; e.lightLevel = 2.2F; e.exposure = 1.3F; e.shadowSoftnessRadians = 0.01F; break;
        case 9: // studio
            sun_height(e, 48.0F); colors(e, {1.0F, 0.98F, 0.95F}, 1.6F, {0.30F, 0.31F, 0.33F}, {0.15F, 0.148F, 0.145F}); e.studioLamps = true;
            e.shadowSoftnessRadians = 0.06F; e.bloomIntensity = 0.03F; break;
        default: break;
    }
}

} // namespace dve
