// Batch coverage for the render settings wiring: render.exposure,
// render.tonemap, render.shadow_quality, render.shadow_strength,
// render.shadow_softness, render.texture_filter, render.anisotropy, and the
// environment completion batch (bloom, GI mode/quality/intensity/distance,
// shadow mode, contact shadow distance, material subsurface).
#include "dve/render/linear_resolve.hpp"
#include "dve/editor_runtime_settings.hpp"
#include "dve/game_script.hpp"
#include "dve/render/material_resource_residency.hpp"
#include "dve/render/polygon_renderer.hpp"
#include "dve/rhi/null_device.hpp"
#include "dve/scene_looks.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace dve;
using namespace dve::editor;
using namespace dve::render;

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
bool near(float a, float b, float eps = 1.0e-5F) { return std::abs(a - b) <= eps; }

void set(EditorSettingsRegistry& settings, std::string_view id, SettingValue value) {
    std::string error;
    if (!settings.set(SettingScope::Session, id, std::move(value), &error))
        throw std::runtime_error(error);
}

void test_environment_resolver() {
    {
        auto prefs=EditorSettingsRegistry::make_default();
        ui::GameSettings original;
        original.renderScale=.8F;
        require(near(polygon_game_settings(prefs,original).renderScale,.8F),"default overwrote game scale");
        set(prefs,"render.resolution_profile",std::string{"uwqhd"});
        set(prefs,"render.resolution_scale",.75);
        set(prefs,"render.texture_budget_mb",std::int64_t{128});
        set(prefs,"voxel.brick_budget",std::int64_t{2048});
        set(prefs,"accessibility.subtitles",false);
        set(prefs,"accessibility.color_vision",std::string{"tritanopia"});
        set(prefs,"camera.accessibility_reduce_blur",true);
        set(prefs,"camera.accessibility_disable_grain",true);
        const auto saved=ui::GameSettings::parse(polygon_game_settings(prefs).serialize());
        require(saved && saved->width==3440 && saved->height==1440 && saved->scaleToWindow &&
            near(saved->renderScale,.75F) && saved->textureBudgetMiB==128 && saved->brickBudget==2048 &&
            saved->cameraLimits==3 && !saved->subtitles && saved->colorVisionMode=="tritanopia","profile round trip");
        auto invalid=*saved;
        invalid.textureBudgetMiB=1;
        require(!invalid.validate(),"accepted undersized texture budget");
    }
    auto registry = EditorSettingsRegistry::make_default();
    const auto defaults = render_environment_settings(registry);
    require(near(defaults.exposure, 1.0F), "default exposure changed");
    require(defaults.tonemapOperator == TonemapOperator::ACES, "default tonemap changed");
    require(near(defaults.shadowStrength, 0.85F), "default shadow strength changed");
    require(near(defaults.shadowSoftnessRadians, 0.012F), "default shadow softness changed");
    require(defaults.shadowSamples == 4U, "high quality preset must keep the default sample count");

    set(registry, "render.exposure", 2.0);
    set(registry, "render.tonemap", std::string{"reinhard"});
    set(registry, "render.shadow_strength", 0.5);
    set(registry, "render.shadow_softness", 0.05);
    set(registry, "render.shadow_quality", std::string{"low"});
    const auto resolved = render_environment_settings(registry);
    require(near(resolved.exposure, 2.0F), "exposure override ignored");
    require(resolved.tonemapOperator == TonemapOperator::Reinhard, "tonemap override ignored");
    require(near(resolved.shadowStrength, 0.5F), "shadow strength override ignored");
    require(near(resolved.shadowSoftnessRadians, 0.05F), "shadow softness override ignored");
    require(resolved.shadowSamples == 1U, "low quality preset must select one shadow sample");

    set(registry, "render.shadow_quality", std::string{"medium"});
    require(render_environment_settings(registry).shadowSamples == 2U, "medium preset wrong");
    set(registry, "render.shadow_quality", std::string{"ultra"});
    require(render_environment_settings(registry).shadowSamples == 8U, "ultra preset wrong");
    set(registry, "render.tonemap", std::string{"clamp"});
    require(render_environment_settings(registry).tonemapOperator == TonemapOperator::Clamp,
            "clamp tonemap override ignored");

    // The play session config carries the same resolved environment.
    const auto config = play_session_settings(registry);
    require(near(config.environment.exposure, 2.0F) &&
            config.environment.tonemapOperator == TonemapOperator::Clamp &&
            config.environment.shadowSamples == 8U,
            "play session config did not inherit the render environment settings");

    // Fields outside the batch survive from the base environment.
    RenderEnvironment base;
    base.sunIntensity = 3.25F;
    const auto merged = render_environment_settings(registry, base);
    require(near(merged.sunIntensity, 3.25F), "resolver clobbered an unrelated field");
    require(merged.validate(nullptr), "resolved environment must validate");
}

void test_environment_completion_resolver() {
    auto registry = EditorSettingsRegistry::make_default();
    const RenderEnvironment defaults;
    const auto resolvedDefaults = render_environment_settings(registry);
    require(resolvedDefaults.shadowMode == ShadowMode::Soft, "default shadow mode changed");
    require(resolvedDefaults.globalIlluminationMode == GlobalIlluminationMode::VoxelOneBounce,
            "default GI mode changed");
    require(resolvedDefaults.globalIlluminationSamples == 4U, "medium GI preset must keep 4 samples");
    require(near(resolvedDefaults.globalIlluminationIntensity, 0.65F), "default GI intensity changed");
    require(near(resolvedDefaults.globalIlluminationMaxDistanceMeters, 12.0F),
            "default GI distance changed");
    require(near(resolvedDefaults.contactShadowDistanceMeters, 2.0F),
            "default contact shadow distance changed");
    require(near(resolvedDefaults.bloomThreshold, 1.0F), "default bloom threshold changed");
    require(near(resolvedDefaults.bloomIntensity, defaults.bloomIntensity),
            "bloom on must preserve the authored intensity");
    require(near(resolvedDefaults.subsurfaceMaxDistanceMeters, 0.5F),
            "subsurface on must preserve the authored distance");

    set(registry, "render.shadow_mode", std::string{"hybrid"});
    set(registry, "render.gi_mode", std::string{"ambient"});
    set(registry, "render.gi_quality", std::string{"ultra"});
    set(registry, "render.gi_intensity", 1.5);
    set(registry, "render.gi_distance", 30.0);
    set(registry, "render.contact_shadow_distance", 5.5);
    set(registry, "render.bloom_threshold", 2.5);
    const auto resolved = render_environment_settings(registry);
    require(resolved.shadowMode == ShadowMode::Hybrid, "shadow mode override ignored");
    require(resolved.globalIlluminationMode == GlobalIlluminationMode::AmbientHemisphere,
            "GI mode override ignored");
    require(resolved.globalIlluminationSamples == 16U, "ultra GI preset must select 16 samples");
    require(near(resolved.globalIlluminationIntensity, 1.5F), "GI intensity override ignored");
    require(near(resolved.globalIlluminationMaxDistanceMeters, 30.0F), "GI distance override ignored");
    require(near(resolved.contactShadowDistanceMeters, 5.5F), "contact distance override ignored");
    require(near(resolved.bloomThreshold, 2.5F), "bloom threshold override ignored");

    // Quality presets change only the sample budget: intensity and distance
    // stay where the user put them at every preset.
    set(registry, "render.gi_quality", std::string{"low"});
    const auto low = render_environment_settings(registry);
    require(low.globalIlluminationSamples == 1U, "low GI preset must select 1 sample");
    require(near(low.globalIlluminationIntensity, 1.5F) &&
            near(low.globalIlluminationMaxDistanceMeters, 30.0F),
            "GI quality preset changed intensity or distance");
    set(registry, "render.gi_quality", std::string{"high"});
    require(render_environment_settings(registry).globalIlluminationSamples == 8U,
            "high GI preset must select 8 samples");

    // Every shadow mode string maps to its enum value.
    const std::pair<const char*, ShadowMode> modes[] = {
        {"off", ShadowMode::Off}, {"hard", ShadowMode::Hard}, {"soft", ShadowMode::Soft},
        {"contact", ShadowMode::Contact}, {"hybrid", ShadowMode::Hybrid}};
    for (const auto& [name, mode] : modes) {
        set(registry, "render.shadow_mode", std::string{name});
        require(render_environment_settings(registry).shadowMode == mode,
                "shadow mode string did not map to its enum value");
    }
    set(registry, "render.gi_mode", std::string{"off"});
    require(render_environment_settings(registry).globalIlluminationMode ==
            GlobalIlluminationMode::Off, "GI off did not map");

    // The boolean switches encode off through the field they gate.
    set(registry, "render.bloom", false);
    const auto bloomOff = render_environment_settings(registry);
    require(near(bloomOff.bloomIntensity, 0.0F), "bloom off must zero the composite intensity");
    require(near(bloomOff.bloomThreshold, 2.5F), "bloom off must not clobber the threshold");
    RenderEnvironment authored;
    authored.subsurfaceMaxDistanceMeters = 0.9F;
    require(near(render_environment_settings(registry, authored).subsurfaceMaxDistanceMeters, 0.9F),
            "subsurface on must keep an authored distance");
    set(registry, "material.subsurface", false);
    require(near(render_environment_settings(registry, authored).subsurfaceMaxDistanceMeters, 0.0F),
            "subsurface off must zero the transmission distance");
    require(render_environment_settings(registry).validate(nullptr),
            "resolved environment must validate");
    // Weather: as drawn by default, every sky can be chosen, every dial arrives, and a game's settings file keeps them.
    require(render_environment_settings(registry).weather == WeatherSettings{}, "no weather by default");
    require(ui::GameSettings{}.serialize().find("weather") == std::string::npos, "settings without weather stay as they were");
    for (std::uint32_t sky = 0; sky <= kWeatherAuto; ++sky) {
        set(registry, "weather.sky", std::string(weather_sky_name(sky)));
        require(render_environment_settings(registry).weather.sky == sky, "a sky of the editor");
    }
    for (const WeatherDial& dial : kWeatherDials) set(registry, std::string("weather.") + dial.name, static_cast<double>(std::clamp(0.75F, dial.low, dial.high)));
    set(registry, "render.cloud_steps", std::int64_t{32});
    {
        const auto chosen = render_environment_settings(registry);
        for (const WeatherDial& dial : kWeatherDials) require(chosen.weather.*dial.value == std::clamp(0.75F, dial.low, dial.high), "a weather dial of the editor");
        require(chosen.cloudSteps == 32.0F && chosen.validate(nullptr), "cloud steps of the editor");
        const auto game = polygon_game_settings(registry);
        std::string problem;
        const auto read = ui::GameSettings::parse(game.serialize(), &problem);
        require(read && read->weather == chosen.weather && read->cloudSteps == 32.0F, "a game keeps its weather");
        require(!ui::GameSettings::parse("DVE_GAME_SETTINGS=2\nweather.sky=frogs\n") && !ui::GameSettings::parse("DVE_GAME_SETTINGS=2\nweather.cover=9\n"), "wrong weather in a game's settings");
        require(game.look.empty(), "no look by default");
        for (const SceneLook& look : kSceneLooks) for (const char* make : {"", ":film"}) {
            set(registry, "render.look", std::string(look.name) + make);
            const auto looked = ui::GameSettings::parse(polygon_game_settings(registry).serialize(), &problem);
            require(looked && looked->look == std::string(look.name) + make, "a game keeps its look");
        }
        set(registry, "render.look", std::string("none"));
        ui::GameSettings had; had.look = "studio"; require(polygon_game_settings(registry, had).look.empty(), "a look that is taken off in the editor leaves the game too");
        ui::GameSettings precise; precise.weather.latitude = 45.123456F; precise.weather.storm_km = 0.1234567F;
        const auto kept = ui::GameSettings::parse(precise.serialize(), &problem);
        require(kept && kept->weather == precise.weather, "a dial keeps its value in a game's settings");
    }
    // AO quality picks the ambient-occlusion ray count; off turns it off.
    require(render_environment_settings(registry).ambientOcclusionSamples == 8U, "AO medium by default: 8 rays");
    set(registry, "render.ao_quality", std::string("off"));
    require(render_environment_settings(registry).ambientOcclusionSamples == 0U, "AO off: no rays");
    set(registry, "render.ao_quality", std::string("ultra"));
    require(render_environment_settings(registry).ambientOcclusionSamples == 32U, "AO ultra: 32 rays");
}

double reference_aces(double x) {
    const double a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14;
    const double v = (x * (a * x + b)) / (x * (c * x + d) + e);
    return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v);
}
double reference_srgb(double v) {
    v = v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v);
    return v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055;
}
std::uint8_t expected_byte(double linear, double exposure, TonemapOperator op) {
    const double x = linear * exposure;
    double mapped = 0.0;
    if (op == TonemapOperator::ACES) mapped = reference_aces(x);
    else if (op == TonemapOperator::Reinhard) {
        mapped = x / (1.0 + x);
        mapped = mapped < 0.0 ? 0.0 : (mapped > 1.0 ? 1.0 : mapped);
    } else {
        mapped = x < 0.0 ? 0.0 : (x > 1.0 ? 1.0 : x);
    }
    const double encoded = reference_srgb(mapped) * 255.0 + 0.5;
    return static_cast<std::uint8_t>(encoded < 0.0 ? 0.0 : (encoded > 255.0 ? 255.0 : encoded));
}

void test_host_policies() {
    auto registry = EditorSettingsRegistry::make_default();
    require(render_debug_labels(registry), "GPU markers default must be on");
    require(script_error_policy(registry) == ScriptErrorPolicy::Block,
            "strict script errors default must block");
    set(registry, "diagnostics.gpu_markers", false);
    set(registry, "scripting.strict_errors", false);
    require(!render_debug_labels(registry), "GPU markers off did not resolve");
    require(script_error_policy(registry) == ScriptErrorPolicy::Warn,
            "lenient script errors must resolve to warn-and-continue");

#ifdef DVE_HAVE_LUA
    // The syntax checker compiles without executing: valid code passes, a
    // runtime error is not a compile error, malformed code fails with a
    // message from the compiler.
    std::string error;
    require(check_lua_syntax("local x = 1 + 2\nreturn x\n", &error), error.c_str());
    require(check_lua_syntax("error('runtime only')\n", &error),
            "a runtime error must not fail the compile check");
    require(!check_lua_syntax("local x = \n", &error), "malformed Lua passed the syntax check");
    require(!error.empty(), "syntax failure must carry the compiler's message");
    require(!check_lua_syntax("this is not lua(((\n", &error),
            "garbage input passed the syntax check");
#endif
}

void test_debris_limit_setting() {
    auto registry = EditorSettingsRegistry::make_default();
    require(debris_limit(registry) == 2048U, "debris limit default must be 2048");
    require(play_session_settings(registry).debrisLimit == 2048U,
            "play session config must carry the default debris limit");
    set(registry, "voxel.debris_limit", std::int64_t{25});
    require(debris_limit(registry) == 25U, "debris limit override ignored");
    require(play_session_settings(registry).debrisLimit == 25U,
            "play session config must carry the debris limit override");
    set(registry, "voxel.debris_limit", std::int64_t{0});
    require(debris_limit(registry) == 0U, "zero debris limit must resolve to zero");
}

void test_tonemap_reference() {
    PolygonRenderTarget target;
    target.resize(4U, 1U);
    target.hdrColor = {{0.0F, 0.0F, 0.0F, 1.0F},
                       {0.18F, 0.18F, 0.18F, 1.0F},
                       {1.0F, 0.5F, 0.25F, 1.0F},
                       {4.0F, 2.0F, 8.0F, 1.0F}};
    std::string error;
    for (const auto op : {TonemapOperator::ACES, TonemapOperator::Reinhard, TonemapOperator::Clamp}) {
        std::vector<std::uint8_t> rgba;
        require(resolve_polygon_render_rgba8(target, 1.5F, op, rgba, &error), error.c_str());
        require(rgba.size() == 16U, "resolve produced the wrong byte count");
        for (std::size_t pixel = 0; pixel < 4U; ++pixel) {
            const auto& c = target.hdrColor[pixel];
            const float channels[3] = {c.x, c.y, c.z};
            for (std::size_t channel = 0; channel < 3U; ++channel) {
                const auto expected = expected_byte(channels[channel], 1.5, op);
                const auto actual = rgba[pixel * 4U + channel];
                require(std::abs(static_cast<int>(actual) - static_cast<int>(expected)) <= 1,
                        "tonemap output disagrees with the published reference curve");
            }
            require(rgba[pixel * 4U + 3U] == 255U, "alpha must be opaque");
        }
    }
    // The Cycles readback starts on the bottom row and contains unused alpha.
    PolygonRenderTarget topDown;
    topDown.resize(2,2);
    topDown.hdrColor = target.hdrColor;
    std::vector<float> bottomUp;
    for (unsigned i : {2U,3U,0U,1U}) {
        const auto& c = topDown.hdrColor[i];
        bottomUp.insert(bottomUp.end(), {c.x,c.y,c.z,0.F});
    }
    std::vector<std::uint8_t> directPixels(16), reference;
    for (const auto op : {TonemapOperator::ACES, TonemapOperator::Reinhard, TonemapOperator::Clamp,
                          TonemapOperator::AgX, TonemapOperator::PBRNeutral}) {
        require(resolve_polygon_render_rgba8(topDown,1.5F,op,reference,&error), "reference resolve failed");
        require(resolve_bottom_up_rgba(bottomUp,2,2,1.5F,op,directPixels,&error), "direct resolve failed");
        require(reference == directPixels, "direct resolve changed pixels or orientation");
    }
    require(!resolve_bottom_up_rgba(bottomUp,1,2,1.F,TonemapOperator::ACES,directPixels,&error),
            "incorrect image size accepted");
    error.clear();
    // The legacy overload stays byte-identical to the ACES operator path.
    std::vector<std::uint8_t> legacy, aces;
    require(resolve_polygon_render_rgba8(target, 1.5F, legacy, &error), error.c_str());
    require(resolve_polygon_render_rgba8(target, 1.5F, TonemapOperator::ACES, aces, &error),
            error.c_str());
    require(legacy == aces, "legacy resolve no longer matches the ACES path");

    // Exposure scales the linear input exactly: under Clamp, value v at
    // exposure 2 resolves like value 2v at exposure 1.
    PolygonRenderTarget single;
    single.resize(1U, 1U);
    single.hdrColor = {{0.2F, 0.2F, 0.2F, 1.0F}};
    std::vector<std::uint8_t> doubled, direct;
    require(resolve_polygon_render_rgba8(single, 2.0F, TonemapOperator::Clamp, doubled, &error),
            error.c_str());
    single.hdrColor = {{0.4F, 0.4F, 0.4F, 1.0F}};
    require(resolve_polygon_render_rgba8(single, 1.0F, TonemapOperator::Clamp, direct, &error),
            error.c_str());
    require(doubled == direct, "exposure did not scale the pre-tonemap value exactly");

    // A fixed HDR ramp stays finite and monotonic under every operator.
    PolygonRenderTarget ramp;
    ramp.resize(65U, 1U);
    for (std::uint32_t i = 0; i < 65U; ++i) {
        const float v = static_cast<float>(i) * 0.125F;
        ramp.hdrColor[i] = {v, v, v, 1.0F};
    }
    for (const auto op : {TonemapOperator::ACES, TonemapOperator::Reinhard, TonemapOperator::Clamp,
                          TonemapOperator::AgX, TonemapOperator::PBRNeutral}) {
        std::vector<std::uint8_t> out;
        require(resolve_polygon_render_rgba8(ramp, 1.0F, op, out, &error), error.c_str());
        for (std::size_t i = 1; i < 65U; ++i)
            require(out[i * 4U] >= out[(i - 1U) * 4U], "tonemap ramp is not monotonic");
    }
}

// The vector operators (AgX, Khronos PBR Neutral) mix channels, so they are
// pinned against independently computed reference outputs (double-precision
// evaluation of the published curves) instead of a per-channel formula.
void test_tonemap_vector_operators() {
    PolygonRenderTarget target;
    target.resize(8U, 1U);
    target.hdrColor = {{0.0F, 0.0F, 0.0F, 1.0F}, {0.18F, 0.18F, 0.18F, 1.0F},
                       {1.0F, 1.0F, 1.0F, 1.0F}, {4.0F, 4.0F, 4.0F, 1.0F},
                       {2.0F, 0.1F, 0.05F, 1.0F}, {0.3F, 0.6F, 1.2F, 1.0F},
                       {0.7F, 0.7F, 0.7F, 1.0F}, {0.02F, 0.5F, 0.02F, 1.0F}};
    static constexpr std::uint8_t kPbr[8][3] = {{0, 0, 0},       {105, 105, 105}, {237, 237, 237},
                                               {252, 252, 252}, {249, 110, 103}, {131, 178, 242},
                                               {212, 212, 212}, {8, 185, 8}};
    static constexpr std::uint8_t kAgx[8][3] = {{0, 0, 0},       {187, 187, 187}, {229, 229, 229},
                                               {247, 247, 247}, {247, 184, 174}, {205, 220, 234},
                                               {222, 222, 222}, {141, 219, 141}};
    std::string error;
    for (const auto [op, table] : {std::pair{TonemapOperator::PBRNeutral, kPbr},
                                   std::pair{TonemapOperator::AgX, kAgx}}) {
        std::vector<std::uint8_t> rgba;
        require(resolve_polygon_render_rgba8(target, 1.0F, op, rgba, &error), error.c_str());
        for (std::size_t pixel = 0; pixel < 8U; ++pixel)
            for (std::size_t channel = 0; channel < 3U; ++channel) {
                const auto actual = rgba[pixel * 4U + channel];
                const auto expected = table[pixel][channel];
                require(std::abs(static_cast<int>(actual) - static_cast<int>(expected)) <= 2,
                        "vector tonemap output disagrees with the reference values");
            }
    }
    // PBR Neutral preserves out-of-range hue ratios less aggressively than
    // ACES by design; the saturated red must stay clearly red-dominant.
    std::vector<std::uint8_t> rgba;
    require(resolve_polygon_render_rgba8(target, 1.0F, TonemapOperator::PBRNeutral, rgba, &error),
            error.c_str());
    require(rgba[4U * 4U] > 2U * rgba[4U * 4U + 1U], "PBR Neutral washed out a saturated red");
    // The settings and script names resolve to the new operators.
    auto registry = EditorSettingsRegistry::make_default();
    set(registry, "render.tonemap", std::string{"pbr_neutral"});
    require(render_environment_settings(registry).tonemapOperator == TonemapOperator::PBRNeutral,
            "pbr_neutral setting did not resolve");
    set(registry, "render.tonemap", std::string{"agx"});
    require(render_environment_settings(registry).tonemapOperator == TonemapOperator::AgX,
            "agx setting did not resolve");
}

CookedPolygonAsset make_sampler_asset() {
    CookedPolygonAsset asset;
    asset.objectId = 91U;
    VoxelMaterialDefinition material;
    material.name = "sampler-policy";
    asset.materials.push_back(material);
    asset.materialBindings.push_back({});
    asset.images.push_back({"albedo", "image/raw", 1U, 1U, {200U, 180U, 160U, 255U}});
    asset.samplers.push_back({});
    asset.textures.push_back({"albedo", 0U, 0U});
    asset.materialBindings[0].baseColor.texture = 0U;
    asset.vertices = {{{0, 0, 0}, {0, 0, 1}, {1, 0, 0, 1}, {0, 0}, {1, 1, 1, 1}, {0, 0}},
                      {{1, 0, 0}, {0, 0, 1}, {1, 0, 0, 1}, {1, 0}, {1, 1, 1, 1}, {0, 0}},
                      {{0, 1, 0}, {0, 0, 1}, {1, 0, 0, 1}, {0, 1}, {1, 1, 1, 1}, {0, 0}}};
    asset.indices = {0U, 1U, 2U};
    asset.submeshes = {{"triangle", 0U, 3U, 0U}};
    asset.bounds = {{0, 0, 0}, {1, 1, 0}};
    asset.contentHash = polygon_asset_content_hash(asset);
    require(static_cast<bool>(validate_polygon_asset(asset)), "sampler fixture asset invalid");
    return asset;
}

void test_sampler_policy() {
    const auto asset = make_sampler_asset();
    std::string error;

    {
        rhi::NullDevice device;
        MaterialResourceResidency residency(device);
        auto textured=asset;
        textured.images={{"square","",2,2,std::vector<std::uint8_t>(16,255)}};
        textured.contentHash=polygon_asset_content_hash(textured);
        require(residency.retain_asset(textured.contentHash,&error),error.c_str());
        rhi::TextureViewHandle texture;
        require(residency.set_image_budget(16) && !residency.ensure_image(textured,0,texture,&error),
                "mip chain ignored texture budget");
        require(residency.stats().residentImageBytes==0,"failed upload left a reservation");
        require(residency.set_image_budget(20) && residency.ensure_image(textured,0,texture,&error),
                "texture rejected at exact limit");
        require(!residency.set_image_budget(19),"accepted invalid budget reduction");
        require(residency.release_asset(textured.contentHash,&error) && residency.stats().residentImageBytes==0,
                "last release did not free image budget");
        error.clear();
    }
    {   // Defaults: no override, authored sampling untouched.
        rhi::NullDevice device;
        MaterialResourceResidency residency(device);
        require(residency.retain_asset(asset.contentHash, &error), error.c_str());
        rhi::SamplerHandle sampler;
        require(residency.ensure_sampler(asset, 0U, sampler, &error), error.c_str());
        const auto stats = residency.stats();
        require(stats.samplersCreated == 1U && stats.anisotropicSamplersCreated == 0U &&
                stats.mipmapFallbackSamplersCreated == 0U, "default policy altered sampling");
        require(near(residency.effective_max_anisotropy(), 1.0F),
                "default policy must not grant anisotropy");
        residency.clear();
    }
    {   // Registry defaults retain trilinear sampling; residency supplies mip chains.
        auto registry = EditorSettingsRegistry::make_default();
        const auto policy = material_sampler_policy(registry);
        require(policy.overrideFiltering && !policy.anisotropy, "trilinear policy shape wrong");
        rhi::NullDevice device;
        MaterialResourceResidency residency(device, policy);
        require(residency.retain_asset(asset.contentHash, &error), error.c_str());
        rhi::SamplerHandle sampler;
        require(residency.ensure_sampler(asset, 0U, sampler, &error), error.c_str());
        const auto stats = residency.stats();
        require(stats.mipmapFallbackSamplersCreated == 0U,
                "mip-capable residency unexpectedly downgraded trilinear filtering");
        require(stats.anisotropicSamplersCreated == 0U, "trilinear must not enable anisotropy");
        residency.clear();
    }
    {   // Anisotropic at the registry default of 8 on a 16x-cap device.
        auto registry = EditorSettingsRegistry::make_default();
        set(registry, "render.texture_filter", std::string{"anisotropic"});
        const auto policy = material_sampler_policy(registry);
        require(policy.anisotropy && near(policy.requestedMaxAnisotropy, 8.0F),
                "anisotropic policy did not carry the registry level");
        rhi::NullDevice device;
        MaterialResourceResidency residency(device, policy);
        require(near(residency.effective_max_anisotropy(), 8.0F), "effective anisotropy wrong");
        require(residency.retain_asset(asset.contentHash, &error), error.c_str());
        rhi::SamplerHandle sampler;
        require(residency.ensure_sampler(asset, 0U, sampler, &error), error.c_str());
        require(residency.stats().anisotropicSamplersCreated == 1U,
                "anisotropic sampler was not created");
        residency.clear();
    }
    {   // Requests above the device limit clamp to the limit, visibly.
        MaterialSamplerPolicy policy;
        policy.overrideFiltering = true;
        policy.anisotropy = true;
        policy.requestedMaxAnisotropy = 32.0F;
        rhi::NullDevice device;  // NullDevice caps anisotropy at 16.
        MaterialResourceResidency residency(device, policy);
        require(near(residency.effective_max_anisotropy(), 16.0F),
                "anisotropy request was not clamped to the device limit");
        require(residency.retain_asset(asset.contentHash, &error), error.c_str());
        rhi::SamplerHandle sampler;
        require(residency.ensure_sampler(asset, 0U, sampler, &error), error.c_str());
        require(residency.stats().anisotropicSamplersCreated == 1U,
                "clamped anisotropic sampler was not created");
        residency.clear();
    }
    {   // Nearest: no mipmap request, so no fallback is recorded.
        auto registry = EditorSettingsRegistry::make_default();
        set(registry, "render.texture_filter", std::string{"nearest"});
        rhi::NullDevice device;
        MaterialResourceResidency residency(device, material_sampler_policy(registry));
        require(residency.retain_asset(asset.contentHash, &error), error.c_str());
        rhi::SamplerHandle sampler;
        require(residency.ensure_sampler(asset, 0U, sampler, &error), error.c_str());
        require(residency.stats().mipmapFallbackSamplersCreated == 0U,
                "nearest filtering must not record a mipmap fallback");
        residency.clear();
    }
}
} // namespace

int main() {
    try {
        test_environment_resolver();
        test_environment_completion_resolver();
        test_host_policies();
        test_debris_limit_setting();
        test_tonemap_reference();
        test_tonemap_vector_operators();
        test_sampler_policy();
        std::cout << "dve_settings_render_batch_tests: PASS\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "dve_settings_render_batch_tests: FAIL: " << e.what() << '\n';
        return 1;
    }
}
