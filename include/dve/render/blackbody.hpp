#pragma once

#include <array>
#include <cstddef>

#include "dve/transform.hpp"

namespace dve::render {

// Colour of a glowing body: Planck's spectrum integrated against the CIE 1931 observer (the
// multi-lobe fit of Wyman, Sloan and Shirley 2013), white-balanced from cameraWhiteKelvin to D65
// (Bradford) and converted to linear Rec.709. Values are relative to the luminance of a 1500 K
// blackbody, so 1.0 is a bright orange coal. With soot the emissivity falls as wavelength^-1.39.
[[nodiscard]] Float3 blackbody_rgb(float kelvin, bool soot = true, float cameraWhiteKelvin = 5000.0F) noexcept;

inline constexpr std::size_t kBlackbodyTableSize = 96U;
inline constexpr float kBlackbodyTableMinimumKelvin = 600.0F;
inline constexpr float kBlackbodyTableMaximumKelvin = 2600.0F;
using BlackbodyTable = std::array<Float3, kBlackbodyTableSize>;

// Evenly spaced samples of blackbody_rgb over the range above, built once.
[[nodiscard]] const BlackbodyTable& blackbody_table() noexcept;
// Linear lookup, zero below the range and clamped above it. The GPU pass uses the same rule.
[[nodiscard]] Float3 sample_blackbody_table(const BlackbodyTable& table, float kelvin) noexcept;

} // namespace dve::render
