#pragma once
// Clouds as fields: for every place of a block of air that repeats itself, how far it is to the nearest cloud, how dense
// the cloud is there, and how much cloud lies between it and the sun. Rays leap through empty air by the first, noise eats
// into the second, and the third lights it. Read by shaders/common/sky_shapes.hlsli.

#include <array>
#include <cstdint>
#include <vector>

namespace dve::player {

inline constexpr std::uint32_t kCloudFieldAcross = 128U, kCloudFieldHigh = 64U;
inline constexpr std::uint32_t kCloudSunAcross = 64U, kCloudSunHigh = 32U;
inline constexpr float kCloudFieldKilometres = 24.0F; // across; half of it high

enum class CloudFormation : std::uint32_t {
    Towers,     // heaps that rose from one height
    Sea,        // a closed deck from above, with towers in it
    Storm,      // two thunderstorms that spread out under the top of the weather
    Lenses,     // stacks of smooth lenses in the lee of mountains
    Banks       // flat banks from which rain falls that never reaches the ground
};
inline constexpr std::uint32_t kCloudFormations = 5U;

// All of these are the same on every machine and for every number of threads. Seed 0 is the arrangement the skies were composed as,
// any other one grows its own. Four numbers per place, x fastest, then y
// (upwards), then z; they repeat in x and z.

// Kilometres to the nearest cloud (below 0 inside), density (0 at the rim .. 1 in the core), kind of its edges (0 wispy .. 1 cauliflower), nothing.
[[nodiscard]] std::vector<float> make_cloud_field(CloudFormation formation, std::uint32_t threads = 0U, std::uint32_t seed = 0U);
// Where the two storms of CloudFormation::Storm stand: x and z of each, in kilometres
[[nodiscard]] std::array<float, 4> cloud_storms(std::uint32_t seed = 0U) noexcept;
// Noise to eat into it: large and small wisps, large and small creases between round heads (0 .. 1). Repeats upwards, too.
[[nodiscard]] std::vector<float> make_cloud_noise(std::uint32_t threads = 0U);
// Kilometres of dense cloud towards the sun (a direction of length 1), in the first of four numbers.
[[nodiscard]] std::vector<float> make_cloud_sun(const std::vector<float>& field, const std::array<float, 3>& toSun, std::uint32_t threads = 0U);

} // namespace dve::player
