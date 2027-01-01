// Native DVE Vulkan Bubble Blowing Machine renderer (GTX 1080 / Vulkan 1.2).
// Renders real golden-hour Physical Sky, cascaded shadows, PBR bubble machine,
// live GPU WaterSprayEffect micro-droplets, and native Vulkan BubblePass thin-shell
// soap bubbles powered by 380-780 nm Abeles TMM LUTs + 2D curl-flow advection.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numbers>
#include <string>

#include "dve/player/bubble_machine.hpp"
#include "dve/player/frame_image.hpp"
#include "dve/player/vulkan_player_renderer.hpp"

int main(int argc, char** argv) {
    using namespace dve;
    using namespace dve::player;

    bool macroMode = true;
    std::uint32_t width = 1280U, height = 720U;
    std::uint32_t frames = 120U;
    std::uint32_t fps = 24U;
    float slowmo = 0.20F;
    std::filesystem::path outDir = "out/dve_vulkan_bubbles";

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--macro") macroMode = true;
        else if (arg == "--stream") { macroMode = false; slowmo = 1.0F; }
        else if (arg == "--width" && i + 1 < argc) width = static_cast<std::uint32_t>(std::stoul(argv[++i]));
        else if (arg == "--height" && i + 1 < argc) height = static_cast<std::uint32_t>(std::stoul(argv[++i]));
        else if (arg == "--frames" && i + 1 < argc) frames = static_cast<std::uint32_t>(std::stoul(argv[++i]));
        else if (arg == "--fps" && i + 1 < argc) fps = static_cast<std::uint32_t>(std::stoul(argv[++i]));
        else if (arg == "--slowmo" && i + 1 < argc) slowmo = std::stof(argv[++i]);
        else if (arg == "--out" && i + 1 < argc) outDir = argv[++i];
    }

    if (!vulkan_player_renderer_available()) {
        std::cerr << "dve_bubble_machine: Vulkan player renderer unavailable (built without SPIR-V shaders)\n";
        return 1;
    }

    std::filesystem::create_directories(outDir);
    std::string error;
    VulkanPlayerRendererOptions options;
    options.quality = CpuRenderQuality::Balanced;
    options.shadowDistanceMeters = 14.0F;
    options.shadowCascadeResolution = 2048U;
    options.temporalAntiAliasing = false;
    auto renderer = make_vulkan_player_renderer(options, &error);
    if (!renderer) {
        std::cerr << "dve_bubble_machine: Vulkan init failed: " << error << '\n';
        return 1;
    }
    if (!renderer->resize(width, height, &error)) {
        std::cerr << "dve_bubble_machine: resize failed: " << error << '\n';
        return 1;
    }

    BubbleMachineConfig cfg;
    cfg.blowerSpeed = 1.0F;
    cfg.bubbleSize = 1.0F;
    cfg.baseThicknessNm = 500.0F;
    cfg.windStrength = 0.85F;
    cfg.autoSpawn = !macroMode;

    BubbleMachineScene machine(cfg);
    if (macroMode) {
        machine.set_wheel_angle(std::numbers::pi_v<float> * 0.5F - 0.10F);
    } else {
        machine.seed_stream();
    }

    PlayerRenderView view;
    view.camera.verticalFieldOfViewRadians = 46.0F * std::numbers::pi_v<float> / 180.0F;
    view.camera.nearPlane = 0.05F;
    view.camera.farPlane = 60.0F;
    view.weather = ::rtp::atmo::WeatherPreset::Breeze;

    RenderEnvironment& env = view.environment;
    env.skyMode = SkyMode::Physical;
    const float sunEl = 40.0F * std::numbers::pi_v<float> / 180.0F;
    const float sunAz = 0.52F;
    env.sunDirection = {std::sin(sunAz) * std::cos(sunEl), std::sin(sunEl), std::cos(sunAz) * std::cos(sunEl)};
    env.sunColor = {1.0F, 0.95F, 0.88F};
    env.sunIntensity = 6.5F;
    env.exposure = 1.05F;
    env.shadowMode = ShadowMode::Soft;
    env.shadowStrength = 0.88F;
    env.bloomIntensity = 0.30F;
    env.bloomRadius = 12.0F;
    env.bloomThreshold = 1.10F;

    const float dt = (1.0F / static_cast<float>(std::max(fps, 1U))) * slowmo;
    double totalMs = 0.0;

    for (std::uint32_t f = 0; f < frames; ++f) {
        if (macroMode && f == 3U) {
            BubbleMachineScene::HeroSpawn s;
            s.ringPos = {-0.32F, 0.895F, 0.0F};
            s.targetRadius = 0.215F;
            s.startRadius = 0.045F;
            s.pinchDuration = 0.52F;
            s.velocity = {0.92F, 0.14F, 0.03F};
            s.phase = 1.15F;
            s.thicknessScale = 1.06F;
            machine.spawn_hero_bubble(s);
        }
        if (macroMode && f == 78U) {
            BubbleMachineScene::HeroSpawn s;
            s.ringPos = {-0.32F, 0.895F, 0.0F};
            s.targetRadius = 0.175F;
            s.startRadius = 0.042F;
            s.pinchDuration = 0.44F;
            s.velocity = {0.88F, 0.24F, -0.06F};
            s.phase = 3.45F;
            s.thicknessScale = 0.92F;
            machine.spawn_hero_bubble(s);
        }

        machine.step(dt);
        machine.populate_view(view);
        view.weatherSeconds = machine.sim_time();

        const float u = frames > 1U ? static_cast<float>(f) / static_cast<float>(frames - 1U) : 0.0F;
        const float ease = u * u * (3.0F - 2.0F * u);
        if (macroMode) {
            // Look slightly downward (~22 deg) so the transparent bubbles sit against dark
            // sunlit asphalt & shadowed foliage while mirroring bright blue sky + solar disc!
            const float yaw = 0.34F - ease * 0.26F;
            const float pitch = 0.38F - std::sin(u * std::numbers::pi_v<float>) * 0.04F;
            const float dist = 0.82F + ease * 0.44F;
            const Float3 target{-0.10F + ease * 0.44F, 0.88F + ease * 0.08F, 0.0F};
            view.camera.target = target;
            view.camera.position = {
                target.x + dist * std::cos(pitch) * std::sin(yaw),
                std::max(0.32F, target.y + dist * std::sin(pitch)),
                target.z + dist * std::cos(pitch) * std::cos(yaw),
            };
        } else {
            const float yaw = 0.52F - ease * 0.24F;
            const float pitch = 0.32F;
            const float dist = 3.40F + ease * 0.55F;
            const Float3 target{0.35F + ease * 0.55F, 0.90F, 0.0F};
            view.camera.target = target;
            view.camera.position = {
                target.x + dist * std::cos(pitch) * std::sin(yaw),
                std::max(0.35F, target.y + dist * std::sin(pitch)),
                target.z + dist * std::cos(pitch) * std::cos(yaw),
            };
        }

        if (!renderer->render(view, &error) || !renderer->present(&error)) {
            std::cerr << "dve_bubble_machine: render failed at frame " << f << ": " << error << '\n';
            return 1;
        }
        const auto stats = renderer->last_stats();
        totalMs += stats.renderMilliseconds;

        const Rgba8Image* img = renderer->readback();
        if (!img) {
            std::cerr << "dve_bubble_machine: readback null at frame " << f << '\n';
            return 1;
        }
        char name[64];
        std::snprintf(name, sizeof(name), "frame_%04u.ppm", f);
        if (!dve::player::write_ppm(outDir / name, *img, &error)) {
            std::cerr << "dve_bubble_machine: failed writing " << name << ": " << error << '\n';
            return 1;
        }
        if ((f + 1U) % 24U == 0U || f == 0U || f + 1U == frames) {
            std::printf("Vulkan frame %u/%u (%.1f ms, %zu bubbles)\n",
                        f + 1U, frames, stats.renderMilliseconds, machine.active_bubble_count());
        }
    }

    std::printf("Done: %u native Vulkan frames -> %s (avg %.1f ms/frame)\n",
                frames, outDir.string().c_str(), totalMs / static_cast<double>(std::max(frames, 1U)));
    return 0;
}
