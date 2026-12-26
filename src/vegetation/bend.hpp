#pragma once
// Nothing that grows is straight. Stems turn a little as they grow, sag under their own weight, lift their tips to the light
// and change direction at every node. These dials work on all living plants.
#include "plant_builder.hpp"

namespace dve::vegetation {
struct Bends {
    float gravity{1}, rise{1};        // how far limbs sag, how far their tips turn up again; 1: as the kind usually does
    float wander{1}, size{1}, color{}; // how far the direction of growth strays; how long the bends are; -1 smooth (only long bends), 0 pink (long ones and smaller ones on them), 1 white (all alike, gnarled)
    float kink{1}, windswept{};       // a small turn at each node; how far the whole plant leans away from the wind (along +x)
    bool asked{};                     // at least one was set
    [[nodiscard]] bool take(std::map<std::string, std::string>& settings, std::string* error); // gravity, rise, wander, wander_size, wander_color, kink, windswept
};
// A stem as a row of points: keeps its foot, its first direction and its length. limber: 1 a shoot, 0.2 a thick trunk
void bend_line(std::vector<Float3>& points, const Bends& b, float limber, std::uint32_t salt);
// A whole plant, by a smooth field in space, so that a branch takes its leaves with it. Its foot stays. only_wind: the stems are bent already
void bend_plant(std::vector<PlantLevel>& levels, const Bends& b, std::uint32_t salt, bool only_wind);
} // namespace dve::vegetation
