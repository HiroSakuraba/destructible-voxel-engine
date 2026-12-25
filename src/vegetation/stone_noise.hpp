#pragma once
// Noise that granite and marble share
#include "plant_builder.hpp"

namespace dve::vegetation::stone_noise {
inline std::uint32_t code3(int x, int y, int z, std::uint32_t salt) noexcept { return mix_bits(static_cast<std::uint32_t>(x) * 73856093U ^ static_cast<std::uint32_t>(y) * 19349663U ^ static_cast<std::uint32_t>(z) * 83492791U ^ salt * 2654435761U); }
// Smooth and without a grid that shows: slopes at the corners rather than values. About -0.7 .. 0.7
inline float wave(Float3 p, std::uint32_t salt) noexcept {
    const int x = floor_int(p.x), y = floor_int(p.y), z = floor_int(p.z); const float fx = p.x - static_cast<float>(x), fy = p.y - static_cast<float>(y), fz = p.z - static_cast<float>(z);
    const auto ease = [](float t) { return t * t * t * (t * (t * 6.0F - 15.0F) + 10.0F); }; const float u = ease(fx), v = ease(fy), w = ease(fz);
    const auto at = [&](int a, int b, int c) { const std::uint32_t h = code3(x + a, y + b, z + c, salt) & 15U; const float dx = fx - static_cast<float>(a), dy = fy - static_cast<float>(b), dz = fz - static_cast<float>(c); const float g = h < 8U ? dx : dy, k = h < 4U ? dy : h == 12U || h == 14U ? dx : dz; return ((h & 1U) != 0U ? -g : g) + ((h & 2U) != 0U ? -k : k); };
    return std::lerp(std::lerp(std::lerp(at(0, 0, 0), at(1, 0, 0), u), std::lerp(at(0, 1, 0), at(1, 1, 0), u), v), std::lerp(std::lerp(at(0, 0, 1), at(1, 0, 1), u), std::lerp(at(0, 1, 1), at(1, 1, 1), u), v), w);
}
inline float waves(Float3 p, std::uint32_t salt, int n, float keep = 0.5F) noexcept { float s = 0.0F, a = 1.0F; for (int i = 0; i < n; ++i) { s += a * wave(p, salt + static_cast<std::uint32_t>(i) * 7U); p = Float3{p.x * 2.03F + 5.2F, p.y * 2.03F + 1.3F, p.z * 2.03F + 8.1F}; a *= keep; } return s; }
} // namespace dve::vegetation::stone_noise
