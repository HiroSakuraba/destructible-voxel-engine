#pragma once
// The large shape of a landscape: valleys, rivers with their water, and table mountains (docs/VEGETATION.md, "Land").
#include "dve/polygon_asset.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace dve::vegetation {

// A flat floor that runs along z between rising sides. Metres.
struct LandValley { float x{}, width{120.0F}, slope{220.0F}, rise{60.0F}, bend{}, wave{900.0F}, floor{}, bumps{0.15F}; };
// Water that winds along z.
struct LandRiver { float x{}, width{14.0F}, depth{2.0F}, bank{12.0F}, bend{40.0F}, wave{420.0F}, level{-1.0F}; Float3 shallow{0.30F, 0.72F, 0.66F}, deep{0.015F, 0.22F, 0.27F}; };
// A rise with a level top and steep sides; with a wide edge it is a gentle one, with a height of the floor's it levels the ground.
struct LandMesa { float x{}, z{}, radius{40.0F}, height{30.0F}, edge{10.0F}, rough{0.25F}; };

// Water pouring off a rise. It starts at (x, z) on the top, runs towards the compass angle `toward` (0 is +z, 90 is +x)
// until the ground drops away, and falls from there. With voxel > 0 it is made of cubes that wide.
struct LandFall { float x{}, z{}, toward{}, width{8.0F}, voxel{}; };

struct LandShape {
    std::vector<LandValley> valleys; std::vector<LandRiver> rivers; std::vector<LandMesa> mesas; std::vector<LandFall> falls; std::uint64_t seed{};
    [[nodiscard]] bool empty() const noexcept { return valleys.empty() && rivers.empty() && mesas.empty() && falls.empty(); }
    // The hills' own height there -> the height of the land.
    [[nodiscard]] float height(float x, float z, float hills) const noexcept;
};
[[nodiscard]] float river_center(const LandRiver& river, float z) noexcept;
[[nodiscard]] float river_half_width(const LandRiver& river, float z) noexcept;
// The surface of every river across a landscape `size` metres wide around the origin, and every waterfall; null without either.
// `ground` gives the height of the finished land at a place.
[[nodiscard]] std::shared_ptr<const CookedPolygonAsset> make_river_water(const LandShape& land, float size, const std::function<float(float, float)>& ground, std::string* error);

} // namespace dve::vegetation
