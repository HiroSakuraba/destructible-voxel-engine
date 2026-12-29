#pragma once
#include <array>
#include <cmath>

#include "dve/asset_cooker.hpp"

namespace dve {
// SurfaceWear on the CPU: the same text as the GPU's (shaders/common/paint_wear.hlsli), compiled as C++.
struct SurfaceWearPoint {
    bool worn{false};
    std::array<float, 36> dials{};   // PaintWear, in the order of its fields
    std::array<float, 6> skin{};
    std::array<float, 2> at{};       // metres in the plane that the marks lie in
    float blur{0.0F};
    Float3 u{}, v{};                 // that plane's ways in the world
};
// What the marks at one point do to the material and its normal. `meters` and `face` (the geometric normal) are the
// object's own, `axes` the object's axes in the world, `blur` half a pixel in metres, `chance` 0..1 by pixel.
[[nodiscard]] SurfaceWearPoint apply_surface_wear(VoxelMaterialDefinition& material, Float4& base, Float3& worldNormal, Float3 worldFace,
                                                  Float3 meters, Float3 face, const std::array<Float3, 3>& axes, float blur, float chance) noexcept;
// Scratches, flakes and grease under one lamp, as a share of its light, cosine included.
[[nodiscard]] Float3 surface_wear_light(const SurfaceWearPoint& point, const VoxelMaterialDefinition& material, Float4 base, Float3 normal, Float3 view, Float3 light) noexcept;
// How much is left of the material's own round highlight.
[[nodiscard]] float surface_wear_keeps(const SurfaceWearPoint& point) noexcept;
// The same number 0..1 for a pixel as the live shader uses
[[nodiscard]] inline float surface_wear_chance(unsigned x, unsigned y) noexcept {
    const auto part = [](float v) { return v - std::floor(v); };
    return part(52.9829189F * part(static_cast<float>(x) * 0.06711056F + static_cast<float>(y) * 0.00583715F));
}
} // namespace dve
