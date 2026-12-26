#pragma once
#include <array>

#include "plant_common.hpp"

namespace dve::vegetation {
constexpr int kBladeTiles = 2;   // a map holds 2 x 2 different leaves

struct LeafDials {
    float veins{1.0F}, net{1.0F}, relief{1.0F}, mottle{1.0F};
    // Galls. Lengths are shares of the leaf's tile.
    int galls{}, galledTiles{};
    float gallSpacing{0.06F}, gallClusters{0.5F}, gallRadius{0.03F};
    float spots{}, down{};   // brown specks that insects and fungi leave; soft hairs that lie on the skin
};
// A leaf told by its measures. Lengths are shares of the leaf's length.
struct BladeForm {
    std::string like;        // "hand": lobes like fingers; empty: one blade
    float width{0.45F}, foot{0.25F}, widest{0.42F}, round{0.1F}, teeth{}, toothCount{12}, heart{};
    int ribs{6}; float ribAngle{48}; int fingers{5};
    float net{1}, relief{1}, mottle{0.35F};
    Float3 color{0.05F, 0.14F, 0.02F};
};
struct LeafBlades {
    struct Tile {
        float span{1.0F}, baseX{0.5F}, baseY{};              // blade lengths across the tile; where the stalk joins, v upwards
        std::vector<std::uint8_t> cover;                     // 64 x 64, 1 where there is leaf
        std::vector<std::array<float, 4>> galls;             // x, y upwards, size, chance
    };
    PlantMaterial material;
    std::array<Tile, kBladeTiles * kBladeTiles> tiles;
    float meters{0.1F}, wax{0.4F}, petiole{0.5F};
    Float3 color{};
    std::array<float, 5> autumn{};                           // yellow, orange, red, purple, brown
};
[[nodiscard]] std::vector<std::string> leaf_blades();
[[nodiscard]] bool make_leaf_blades(const std::string& name, const LeafDials& dials, std::uint32_t seed, std::uint32_t size, LeafBlades& out, std::string* error);
void make_leaf_blades(const BladeForm& form, const LeafDials& dials, std::uint32_t seed, std::uint32_t size, LeafBlades& out);

// leaf:NAME, sprig:NAME, litter:NAME, aroid:NAME
[[nodiscard]] bool is_leaf_plant(const std::string& species) noexcept;
[[nodiscard]] bool grow_leaf_plant(const PlantSpec& spec, std::map<std::string, std::string>& settings, PlantAsset& out, std::string* error);
} // namespace dve::vegetation
