#pragma once
#include "flower.hpp"

namespace dve::vegetation {
struct FlowerKind { const char* name; float height; void (*grow)(FlowerKit&); float down{0.15F}; };
[[nodiscard]] const std::vector<FlowerKind>& spring_and_meadow();  // flower_kinds.cpp
[[nodiscard]] const std::vector<FlowerKind>& meadow_and_tropics(); // flower_tropics.cpp

namespace flowers { // what the kinds share
inline constexpr float kPi = std::numbers::pi_v<float>;
using K = FlowerKit;

inline int many(const K& k, float usual, float dial) { return std::max(dial > 0.0F ? 1 : 0, static_cast<int>(usual * dial + 0.5F)); }
inline Float3 round_(float a) { return {std::cos(a), 0.0F, std::sin(a)}; }
struct Place { Float3 at, out; float lean; };
// Where stem i of n comes out of the ground, and which way it leans
inline Place place(K& k, int i, int n, float radius) {
    const float a = static_cast<float>(i) * 2.39996F + k.r(-0.5F, 0.5F), s = n < 2 ? 0.0F : std::sqrt((static_cast<float>(i) + 0.35F) / static_cast<float>(n)); k.phase = static_cast<std::uint32_t>(k.r(0.0F, 254.0F));
    return {round_(a) * (radius * s * k.d.spread), round_(a), s};
}
inline Float3 tone(K& k, Float3 c, float by = 0.10F) { return c * k.r(1.0F - by, 1.0F + by); }
inline Tint hue(const K& k, Tint t) { // petal_color replaces the main colour and keeps the shades
    if (k.d.own[0]) { const Float3 c = k.d.color[0]; const float m = std::max({t.mid.x, t.mid.y, t.mid.z, 0.02F}); const auto as = [&](Float3 o) { return c * std::clamp(std::max({o.x, o.y, o.z}) / m, 0.25F, 1.4F); }; t.low = as(t.low); t.high = as(t.high); t.mid = c; }
    for (Float3* c : {&t.low, &t.mid, &t.high}) { *c = mix(*c, Float3{0.84F, 0.83F, 0.78F}, k.d.pale) * (1.0F - 0.75F * k.d.dark); } return t;
}
inline Float3 green(const K& k, std::uint32_t c) { return k.d.own[3] ? k.d.color[3] : hex(c); }
inline Tint tint(K& k, std::uint32_t low, std::uint32_t mid, std::uint32_t high, float light = 0.6F) { return hue(k, Tint::plain(low, mid, high, light)); }
inline Float3 other(const K& k, std::uint32_t c) { return k.d.own[1] ? k.d.color[1] : hex(c); }
inline Float3 centre(const K& k, std::uint32_t c) { return k.d.own[2] ? k.d.color[2] : hex(c); }
} // namespace flowers
} // namespace dve::vegetation
