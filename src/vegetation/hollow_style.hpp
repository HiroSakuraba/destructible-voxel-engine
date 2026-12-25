#pragma once
// What the two halves of the hollow maker share: the table of kinds and a few small formulas.
#include "hollow.hpp"

namespace dve::vegetation {
struct HollowStyle {
    const char* name; char form; // m mouth in a cliff, t lava tube, c great hall, s room of selenite, g way through a glacier
    float unit;                  // metres of one unit: how coarse the features of the rock are
    float width, tall, deep, cliff, hill, sill, lean, holes, doors, rift, skylight, bend, heap;
    float smooth, ledges, pits, ribs, bands, scallops, fringe, clumps, boulders, rubble;
    float streaks, white, stain, soot, dust, crusts, wet, stream, beams, blades;
    std::uint32_t rock, rock2, inner, inner2, streak, dirt, crust;
};
// What only ice needs
struct IceStyle {
    const char* name; float crack, exit, roof, thin, cups, cupSize, flutes, sag, bubbles, ash, cracks, scratches, fractures, inclusions, frosted, snow, frozen, icicles, chunks, clear; std::uint32_t color;
};
[[nodiscard]] const IceStyle* ice_style(const std::string& name);
namespace hollow {
inline float hash(std::uint32_t a, int b) { return chance(mix_bits(a + static_cast<std::uint32_t>(b + 4096) * 2654435761U)); }
// The larger and the smaller of two distances, with a rounded edge `k` wide
inline float round_max(float a, float b, float k) noexcept { const float h = std::max(k - std::abs(a - b), 0.0F) / std::max(k, 1.0e-4F); return std::max(a, b) + 0.25F * h * h * k; }
inline float round_min(float a, float b, float k) noexcept { return -round_max(-a, -b, k); }
// The noise of plant_builder.hpp with its random numbers from a table: a cave asks for it hundreds of millions of times
inline const std::array<float, 4096>& numbers() { static const std::array<float, 4096> made = [] { std::array<float, 4096> t{}; for (std::uint32_t i = 0; i < 4096U; ++i) t[i] = chance(i * 7919U + 13U); return t; }(); return made; }
inline const float* const kNumbers = numbers().data();
inline float quick3(Float3 p, std::uint32_t salt) noexcept {
    const int x = floor_int(p.x), y = floor_int(p.y), z = floor_int(p.z); float u = p.x - static_cast<float>(x), v = p.y - static_cast<float>(y), w = p.z - static_cast<float>(z); u = u * u * (3.0F - 2.0F * u); v = v * v * (3.0F - 2.0F * v); w = w * w * (3.0F - 2.0F * w);
    const std::uint32_t s = salt * 2654435761U, x0 = static_cast<std::uint32_t>(x) * 73856093U, y0 = static_cast<std::uint32_t>(y) * 19349663U, z0 = static_cast<std::uint32_t>(z) * 83492791U, x1 = x0 + 73856093U, y1 = y0 + 19349663U, z1 = z0 + 83492791U; const auto at = [](std::uint32_t h) { h ^= h >> 15U; return kNumbers[(h * 0x9E3779B1U) >> 20U]; };
    const std::uint32_t a = y0 ^ z0 ^ s, b = y1 ^ z0 ^ s, c = y0 ^ z1 ^ s, d = y1 ^ z1 ^ s; const auto along = [&](std::uint32_t h) { const float l = at(x0 ^ h), r = at(x1 ^ h); return l + (r - l) * u; }; const float e = along(a), f = along(b), g = along(c), i = along(d), j = e + (f - e) * v, k = g + (i - g) * v; return j + (k - j) * w;
}
inline float quick_clouds3(Float3 p, std::uint32_t salt) noexcept { return 0.55F * quick3(p, salt) + 0.30F * quick3(p * 2.13F, salt + 1U) + 0.15F * quick3(p * 4.37F, salt + 2U); }
// 1 on a crest, 0 in the furrows between
inline float crest(float noise) noexcept { return 1.0F - 2.0F * std::abs(noise - 0.5F); }
} // namespace hollow
} // namespace dve::vegetation
