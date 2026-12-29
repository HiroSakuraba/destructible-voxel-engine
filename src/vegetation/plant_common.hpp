#pragma once
#include <functional>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <string>

#include "dve/vegetation.hpp"

namespace dve::vegetation {
inline void set_error(std::string* error, std::string text) { if (error != nullptr) *error = std::move(text); }
inline Float3 operator+(Float3 a, Float3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Float3 operator-(Float3 a, Float3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Float3 operator*(Float3 a, float s) noexcept { return {a.x * s, a.y * s, a.z * s}; }
inline float dot3(Float3 a, Float3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Float3 cross3(Float3 a, Float3 b) noexcept { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length3(Float3 a) noexcept { return std::sqrt(dot3(a, a)); }
inline Float3 unit3(Float3 a) noexcept { const float l = length3(a); return l > 1.0e-12F ? a * (1.0F / l) : Float3{0.0F, 1.0F, 0.0F}; }

inline std::uint32_t byte_of(float v) noexcept { return static_cast<std::uint32_t>(std::clamp(v, 0.0F, 1.0F) * 255.0F + 0.5F); }
inline std::uint32_t pack4(float a, float b, float c, float d) noexcept { return byte_of(a) | byte_of(b) << 8U | byte_of(c) << 16U | byte_of(d) << 24U; }
inline float part_of(std::uint32_t v, unsigned index) noexcept { return static_cast<float>(v >> (8U * index) & 255U) / 255.0F; }
inline std::uint32_t pack_color(Float3 linear, float light) noexcept {
    const auto code = [](float v) { return std::sqrt(std::max(v, 0.0F) * 0.5F); };
    return pack4(code(linear.x), code(linear.y), code(linear.z), light);
}
inline Float3 unpack_color(std::uint32_t v) noexcept {
    const auto value = [&](unsigned i) { const float c = part_of(v, i); return 2.0F * c * c; };
    return {value(0U), value(1U), value(2U)};
}
inline std::uint32_t pack_normal(Float3 n) noexcept {
    const float s = std::abs(n.x) + std::abs(n.y) + std::abs(n.z);
    float u = s > 0.0F ? n.x / s : 0.0F, v = s > 0.0F ? n.y / s : 0.0F;
    if (n.z < 0.0F) {
        const float a = (1.0F - std::abs(v)) * (u >= 0.0F ? 1.0F : -1.0F), b = (1.0F - std::abs(u)) * (v >= 0.0F ? 1.0F : -1.0F);
        u = a; v = b;
    }
    const auto code = [](float f) { return static_cast<std::uint32_t>(static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(std::clamp(f, -1.0F, 1.0F) * 32767.0F)))); };
    return code(u) | code(v) << 16U;
}
inline Float3 unpack_normal(std::uint32_t p) noexcept {
    const auto value = [](std::uint32_t c) { return static_cast<float>(static_cast<std::int16_t>(static_cast<std::uint16_t>(c & 0xFFFFU))) / 32767.0F; };
    const float u = value(p), v = value(p >> 16U);
    Float3 n{u, v, 1.0F - std::abs(u) - std::abs(v)};
    if (n.z < 0.0F) { const float x = n.x; n.x = (1.0F - std::abs(n.y)) * (x >= 0.0F ? 1.0F : -1.0F); n.y = (1.0F - std::abs(x)) * (n.y >= 0.0F ? 1.0F : -1.0F); }
    return unit3(n);
}
inline float srgb_to_linear(float c) noexcept { return c <= 0.04045F ? c / 12.92F : std::pow((c + 0.055F) / 1.055F, 2.4F); }
inline float linear_to_srgb(float c) noexcept { return c <= 0.0031308F ? 12.92F * c : 1.055F * std::pow(c, 1.0F / 2.4F) - 0.055F; }
inline std::uint32_t mix_bits(std::uint32_t v) noexcept { v ^= v >> 16U; v *= 0x7FEB352DU; v ^= v >> 15U; v *= 0x846CA68BU; return v ^ v >> 16U; }
inline float chance(std::uint32_t v) noexcept { return static_cast<float>(mix_bits(v) >> 8U) / 16777216.0F; }

// Pictures of the finest level from all around, for far away.
void shade_crown(PlantLevel& level, Float3 low, Float3 high, bool own = false);
void add_wind(PlantLevel& level, float low, float height, bool keepPhase = false, bool still = false);
void number_leaves(PlantAsset& plant);
bool make_picture(const PlantAsset& plant, std::uint32_t size, PlantPicture& out);
void wet_by_drips(PlantAsset& plant); // marks the points round the tips that drip and round the places where drops land
void drips_on_cubes(std::vector<PlantDrip>& all, float side, const std::function<bool(Int3)>& full);
} // namespace dve::vegetation
