#pragma once
// Bakes light probes by itself: rays from every probe through the distance field find the sky or a surface, which sends on
// what the sun, the lamps and, after the first round, the probes give it. Units: what a white surface would be drawn as.
#include <array>
#include <cstdint>
#include <vector>

#include "dve/irradiance_probe_grid.hpp"
#include "dve/render/distance_field.hpp"

namespace dve::render {

struct LightProbeSettings {
    std::array<std::uint32_t, 3> dimensions{12, 7, 12};  // at most 1024 together, which is what the card takes
    float spacing{2.0F};                                  // metres
    std::uint32_t rays{160}, bounces{3};
    [[nodiscard]] bool validate() const noexcept;
};
struct LightProbeLamp { Float3 place{}, way{0, -1, 0}, color{1, 1, 1}; float strength{}, cosCone{-1}, reach{1}; };
struct LightProbeScene {
    std::vector<Float3> sky;                              // along probe_direction(0 .. rays - 1, rays)
    Float3 sunDirection{0, 1, 0}, sun{}; float sunSpread{0.01F};
    std::vector<LightProbeLamp> lamps;
};
// Directions spread evenly over the sphere
[[nodiscard]] Float3 probe_direction(std::uint32_t i, std::uint32_t n) noexcept;
[[nodiscard]] IrradianceProbeGrid place_light_probes(const LightProbeSettings& settings, Float3 focus);
// The field must have been built with its surface (DistanceFieldSettings::surface). Empty when something is wrong.
[[nodiscard]] IrradianceProbeGrid bake_light_probes(const DistanceField& field, const LightProbeScene& scene, const LightProbeSettings& settings, Float3 focus);

} // namespace dve::render
