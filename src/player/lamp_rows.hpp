#pragma once
#include "dve/render_environment.hpp"
#include <array>
#include <algorithm>
#include <cmath>
#include <optional>

namespace dve::player {
// A lamp as shaders/live_ibl_material_ps.hlsl reads it: place and strength, way and cone, colour and reach.
inline std::array<float, 12> lamp_rows(const RenderEnvironment::Lamp& l, Float3 eye, Float3 forward) noexcept {
    const float d = 0.017453293F, flat = std::sqrt(forward.x * forward.x + forward.z * forward.z), facing = flat > 1.0e-5F ? std::atan2(forward.x, -forward.z) : 0.0F, nod = std::atan2(forward.y, flat);
    const Float3 right{std::cos(facing), 0.0F, std::sin(facing)}, up{-std::sin(facing) * std::sin(nod), std::cos(nod), std::cos(facing) * std::sin(nod)};
    const Float3 at = l.atEye ? Float3{eye.x + right.x * l.beside.x + up.x * l.beside.y + forward.x * l.beside.z, eye.y + right.y * l.beside.x + up.y * l.beside.y + forward.y * l.beside.z, eye.z + right.z * l.beside.x + up.z * l.beside.y + forward.z * l.beside.z} : l.place;
    float yaw = l.turnDegrees * d, pitch = l.tiltDegrees * d;
    if (l.atEye) { // it shines at what the eye looks at, a few metres away
        const float far = std::max(l.reachMeters, 1.0F); const Float3 to{eye.x + forward.x * far - at.x, eye.y + forward.y * far - at.y, eye.z + forward.z * far - at.z}; const float level = std::sqrt(to.x * to.x + to.z * to.z);
        yaw += level > 1.0e-5F ? std::atan2(to.x, -to.z) : 0.0F; pitch += std::atan2(to.y, level);
    }
    pitch = std::clamp(pitch, -1.5707F, 1.5707F);
    return {at.x, at.y, at.z, l.strength, std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch), l.coneDegrees >= 179.0F ? -1.0F : std::cos(l.coneDegrees * d), l.color.x, l.color.y, l.color.z, std::max(l.reachMeters, 0.05F)};
}
// Full spot angle for a lamp row's cos(cone half-angle), or nothing for the
// omni sentinel (exactly -1, cone >= 179 degrees). A wide cone past 90
// degrees has cos <= 0 but is still a spot; spot angles stop at a
// hemisphere, so clamp there instead of collapsing the lamp to a point.
inline std::optional<float> lamp_spot_angle(float cosCone) noexcept {
    if (!(cosCone > -1.0F)) return std::nullopt;
    return 2.0F * std::acos(std::clamp(cosCone, 0.0F, 1.0F));
}
} // namespace dve::player
