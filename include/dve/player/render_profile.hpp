#pragma once
#include "dve/player/player_renderer.hpp"
#include <array>
#include <string_view>

namespace dve::player {
// Defaults only. A scene/camera is never replaced by choosing a quality level.
// Zero budgets leave the corresponding scene settings untouched.
struct RenderProfile {
    std::string_view name, renderer;
    CpuRenderQuality quality;
    unsigned pathSamples, pathDepth;
    int cyclesSamples, cyclesDepth;
    bool denoiseCycles;
};

inline constexpr std::array<RenderProfile,4> renderProfiles{{
    {"realtime",  "vulkan", CpuRenderQuality::Fast,      0,0,    1,2,false},
    {"cinematic", "vulkan", CpuRenderQuality::Balanced,  2,2,   16,4,true},
    {"movie",     "cycles", CpuRenderQuality::Reference,32,4,  128,6,true},
    {"reference", "cycles", CpuRenderQuality::Reference,128,8,1024,8,false},
}};

[[nodiscard]] inline constexpr const RenderProfile* find_render_profile(std::string_view name) noexcept {
    for (const auto& p : renderProfiles) if (p.name==name) return &p;
    return nullptr;
}
} // namespace dve::player
