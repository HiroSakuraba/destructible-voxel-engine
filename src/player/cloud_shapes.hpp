#pragma once
// Clouds as fields: for every place of a block of air that repeats itself, how far it is to the nearest cloud, how dense
// the cloud is there, and how much cloud lies between it and the sun. Rays leap through empty air by the first, noise eats
// into the second, and the third lights it. Read by shaders/common/sky_shapes.hlsli.

#include <array>
#include <cstdint>
#include <vector>

namespace dve::player {

inline constexpr std::uint32_t kCloudFieldAcross = 128U, kCloudFieldHigh = 64U;  // of each of the two formations; they stand on top of each other in the texture
inline constexpr std::uint32_t kCloudSunAcross = 64U, kCloudSunHigh = 32U;
inline constexpr float kCloudFieldKilometres = 24.0F; // across; half of it high

// Four numbers per place, x fastest, then y (upwards), then z. All repeat in x and z.
struct CloudFields {
    // Below the towers, above them the sea of clouds. Kilometres to the nearest cloud (below 0 inside), density (0 at the rim
    // .. 1 in the core), kind of its edges (0 wispy .. 1 cauliflower), nothing.
    std::vector<float> field;
    // Noise to eat into it: large and small wisps, large and small creases between round heads (0 .. 1). Repeats upwards, too.
    std::vector<float> noise;
};
// The same on every machine and for every number of threads.
[[nodiscard]] CloudFields make_cloud_fields(std::uint32_t threads = 0U);
// Kilometres of dense cloud towards the sun, for each of both formations and its own direction (of length 1), in the first of four numbers.
[[nodiscard]] std::vector<float> make_cloud_sun(const std::vector<float>& field, const std::array<std::array<float, 3>, 2>& toSun, std::uint32_t threads = 0U);

} // namespace dve::player
