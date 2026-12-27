#pragma once
// How opal lies in the rock it grew in. A stone is opal through and through; the rock covers and fills it except where
// one of these patterns leaves an opening: seams, a net of cracks, pores, gas bubbles, a star in a thunderegg, wood.
#include "wood_grain.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace dve::vegetation {
struct OpalHost {
    enum class Hold : std::uint8_t { Skin, Seam, Veins, Pores, Bubbles, Egg, Wood, Shell, Rings, Blocks, Log };
    static constexpr std::array<const char*, 11> kNames{"skin", "seam", "veins", "pores", "bubbles", "egg", "wood", "shell", "rings", "blocks", "log"};
    Hold hold{Hold::Skin};
    float share{0.4F}, size{1.0F}, wave{1.0F}, dip{0.2F}, long_{1.0F}; // how much opal shows, how large its pieces, how much they wander, how steep they lie, length of the stone
    std::uint32_t salt{}; WoodGrain wood{};

    // Above 0 inside the opal, in units of the stone's half height; below 0 in the rock
    [[nodiscard]] float opal(geo::Vec3 q) const noexcept {
        const auto cloud = [&](geo::Vec3 p, int n, std::uint32_t s) { return geo::fbm_3d(p, n, salt + s); };
        switch (hold) {
        case Hold::Seam: { // bands that swell, pinch out and are bridged by rock
            const float at = q.y + dip * (0.8F * q.x + 0.5F * q.z) + wave * (0.26F * cloud(q * 1.1F, 3, 11U) + 0.05F * cloud(q * 5.0F, 2, 12U)), gap = 0.62F * size, k = std::round((at + 0.1F) / gap), code = part(k, 0.0F, 0.0F, 13U);
            const float half = 0.5F * gap * share * (0.45F + 1.1F * code) * (1.0F + 1.7F * cloud(q * 1.7F + geo::Vec3{0, k * 7.0F, 0}, 3, 14U)); return half - std::abs(at + 0.1F - k * gap);
        }
        case Hold::Veins: { // cracks between blocks of rock, wide in one place and healed in the next
            const float f = 1.25F / size; const geo::Vec3 w = q * f + geo::Vec3{cloud(q * 2.2F, 3, 21U), cloud(q * 2.2F, 3, 22U), cloud(q * 2.2F, 3, 23U)} * (0.42F * wave); const Cell c = cell(w, 24U); const float wide = share * (0.17F + 0.42F * cloud(q * 1.6F, 3, 25U)); return (wide - 0.5F * (c.second - c.first)) / f;
        }
        case Hold::Pores: { // between and in place of the grains: specks of all sizes, thicker in clouds
            const float cloudy = 0.55F + 1.5F * cloud(q * 1.4F, 3, 31U); float best = -1.0F; for (int o = 0; o < 2; ++o) { const float f = (o == 0 ? 7.0F : 13.0F) / size; const Cell c = cell(q * f + geo::Vec3{cloud(q * 9.0F, 2, 32U), cloud(q * 9.0F, 2, 33U), 0} * 0.6F, 34U + static_cast<std::uint32_t>(o)); if (c.code < share * 2.2F * cloudy) best = std::max(best, (0.24F + 0.26F * c.other - c.first) / f); } return best;
        }
        case Hold::Bubbles: { // gas bubbles, drawn out by the flow, some of them run together
            float best = -1.0F; for (int o = 0; o < 3; ++o) { const float f = (o == 0 ? 2.1F : o == 1 ? 4.2F : 8.5F) / size; const geo::Vec3 w{q.x * f * 0.72F, q.y * f * (1.0F + dip), q.z * f}; const Cell c = cell(w + geo::Vec3{0.12F * cloud(q * 4.0F, 2, 41U), 0.12F * cloud(q * 4.0F, 2, 42U), 0} * wave, 43U + static_cast<std::uint32_t>(o)); if (c.code < share * 1.5F) best = std::max(best, (0.18F + 0.27F * c.other - c.first) / f); } return best;
        }
        case Hold::Egg: { // the hollow of a thunderegg: pressed open, so its walls bulge inwards and it ends in points
            const geo::Vec3 p{q.x / long_, q.y, q.z}; const float l = std::max(geo::length3(p), 1.0e-4F); const geo::Vec3 d = p * (1.0F / l); float point = -1.0F; for (int i = 0; i < 16; ++i) { const float y = 1.0F - 2.0F * (static_cast<float>(i) + 0.5F) / 16.0F, a = 2.3999632F * static_cast<float>(i) + 0.7F * part(static_cast<float>(i), 1.0F, 0.0F, 51U), r = std::sqrt(1.0F - y * y); point = std::max(point, geo::dot3(d, geo::normalize3({r * std::cos(a), y, r * std::sin(a)})) + 0.05F * (part(static_cast<float>(i), 2.0F, 0.0F, 52U) - 0.5F)); }
            const float away = std::acos(std::clamp(point, -1.0F, 1.0F)), tip = 0.27F + 0.55F * std::exp(-3.6F * away); return 0.55F * (tip * (0.62F + 0.95F * share) * size - l + 0.05F * wave * cloud(q * 3.0F, 3, 53U));
        }
        case Hold::Wood: { // along the grain, where the wood was gone before the opal came
            const auto w = wood.at(q); const float n = cloud({w.x * 0.9F, w.ring * 0.85F / size, w.angle * w.radius * 3.0F / size}, 3, 62U), big = cloud({w.x * 0.6F, w.ring * 0.22F, w.angle * w.radius}, 3, 63U); return 0.12F * size * (n + 1.2F * big + 1.6F * (share - 0.42F));
        }
        case Hold::Rings: { // the tree dried and parted between its rings; short cracks run from one to the next
            const auto w = wood.at(q); const float k = std::round(w.ring / size), from = std::abs(w.ring / size - k) * wood.ring * size, wide = 1.0F + 2.6F * wave * cloud({w.x * 0.9F, k * 3.7F, w.angle * (1.2F + 0.8F * w.radius)}, 3, 81U), here = 0.55F + 0.9F * part(k, 0.0F, 0.0F, 82U);
            const float between = std::floor(w.ring / size), rays = std::floor(4.0F + 1.7F * between * size), t = w.angle * rays / 6.2831853F + part(between, 0.0F, 0.0F, 83U) + 0.12F * cloud(q * 6.0F, 2, 84U), side = std::abs(t - std::round(t)) * 6.2831853F / rays * w.radius, open = 1.0F + 3.2F * cloud({w.x * 1.2F, between * 1.3F, std::round(t) * 2.3F}, 2, 85U) - 0.7F;
            return std::max(wood.ring * size * (0.015F + 0.30F * share) * wide * here - from, wood.ring * size * 0.16F * share * open - side);
        }
        case Hold::Blocks: { // broken along and across the grain into short blocks
            const auto w = wood.at(q); const float group = 2.6F * size, k = std::round(w.ring / group), from = std::abs(w.ring / group - k) * group * wood.ring, inner = std::floor(w.ring / group), step = 0.46F * size, t = w.x / step + 3.0F * part(inner, 0.0F, 0.0F, 91U) + 0.10F * cloud(q * 5.0F, 2, 92U), across = std::abs(t - std::round(t)) * step;
            const float a = share * (0.10F + 0.26F * wave * cloud(q * 1.9F, 3, 93U)) * size, b = share * (0.07F + 0.30F * wave * cloud({q.x * 1.3F, inner * 2.1F, std::round(t) * 1.7F}, 2, 94U)) * size; return std::max(a - from, b - across);
        }
        case Hold::Log: { // nearly all of it is opal; black wood stays in rings, rays and scraps
            const auto w = wood.at(q); const float year = 0.24F * std::sin(6.2831853F * w.ring / size), left = 0.75F * cloud({w.x * 0.7F, w.ring * 0.5F / size, w.angle * 2.2F}, 3, 95U) + 0.55F * cloud({w.x * 0.9F, w.ring * 0.13F, w.angle * 13.0F}, 3, 96U); return 0.10F * size * (1.9F * share - 0.66F - year - wave * left);
        }
        case Hold::Shell: { // a skin of opal round a core of rock, cracked through to the middle
            const geo::Vec3 p{q.x / long_, q.y, q.z}; const float l = geo::length3(p), ring = 0.5F * share * (0.5F + 1.2F * cloud(q * 1.3F, 3, 71U)) - std::abs(l - 0.74F - 0.10F * wave * cloud(q * 1.7F, 3, 72U)); const float f = 1.5F / size; const Cell c = cell(q * f + geo::Vec3{cloud(q * 2.0F, 3, 73U), cloud(q * 2.0F, 3, 74U), 0} * 0.4F, 75U); const float crack = l < 0.8F ? (0.09F * share * (1.0F + 2.0F * cloud(q * 1.9F, 2, 76U)) - 0.5F * (c.second - c.first)) / f : -1.0F; return std::max(ring, crack);
        }
        default: return -1.0F;
        }
    }

private:
    struct Cell { float first{}, second{}, code{}, other{}; };
    [[nodiscard]] float part(float x, float y, float z, std::uint32_t s) const noexcept { const auto i = [](float v) { return static_cast<std::uint32_t>(static_cast<std::int32_t>(std::floor(v))); }; return static_cast<float>(geo::pcg_u32(i(x) * 73856093U ^ i(y) * 19349663U ^ i(z) * 83492791U ^ (salt + s) * 2654435761U) >> 8U) / 16777216.0F; }
    [[nodiscard]] Cell cell(geo::Vec3 p, std::uint32_t s) const noexcept {
        Cell c{9.0F, 9.0F, 0.0F, 0.0F}; const geo::Vec3 b{std::floor(p.x), std::floor(p.y), std::floor(p.z)};
        for (int k = -1; k <= 1; ++k) for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) {
            const geo::Vec3 n{b.x + static_cast<float>(i), b.y + static_cast<float>(j), b.z + static_cast<float>(k)}; const std::uint32_t h = geo::pcg_u32(static_cast<std::uint32_t>(static_cast<std::int32_t>(n.x)) * 73856093U ^ static_cast<std::uint32_t>(static_cast<std::int32_t>(n.y)) * 19349663U ^ static_cast<std::uint32_t>(static_cast<std::int32_t>(n.z)) * 83492791U ^ (salt + s) * 2654435761U);
            const auto bit = [&](std::uint32_t at) { return 0.05F + 0.9F * static_cast<float>(h >> at & 1023U) / 1023.0F; }; const float d = geo::length3({n.x + bit(0U) - p.x, n.y + bit(10U) - p.y, n.z + bit(20U) - p.z});
            if (d < c.first) { c.second = c.first; c.first = d; c.code = static_cast<float>(geo::pcg_u32(h + 1U) >> 8U) / 16777216.0F; c.other = static_cast<float>(geo::pcg_u32(h + 2U) >> 8U) / 16777216.0F; } else c.second = std::min(c.second, d);
        }
        return c;
    }
};
} // namespace dve::vegetation
