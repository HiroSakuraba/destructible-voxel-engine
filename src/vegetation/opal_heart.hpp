#pragma once
// A tree whose wood has turned to opal inside its living bark. The trunk has split, as trunks do, and rolled its bark back
// from the gaps; what looks out is a solid core of opal that follows the trunk.
#include "plant_builder.hpp"

namespace dve::vegetation {
struct OpalHeart {
    bool on{}; float open{0.75F}, wide{0.55F}, side{0.25F}, splits{4}, lips{1}; // how high the great gap reaches, how wide it is, on which side (turns; .25 faces +z), smaller cracks beside it, how far the bark has rolled back
    std::map<std::string, std::string> stone; // the dials of the opal itself (gem.cpp), without their opal_
    [[nodiscard]] bool take(std::map<std::string, std::string>& settings, std::string* error);

    struct Gap { float middle{}, low{}, high{}, half{}, wander{}; std::uint32_t salt{}; }; // turns; metres
    struct Trunk { std::function<Float3(float)> middle; std::function<float(float)> radius; std::function<float(float, float)> skin; float reach{}, usual{1}; }; // by height; skin: how far the bark lies from the middle there
    void split(const Trunk& t, std::uint32_t seed);
    [[nodiscard]] float gap(float u, float y, float radius) const noexcept; // metres into the nearest gap, below 0 outside
    [[nodiscard]] bool fill(PlantAsset& tree, const Trunk& t, bool film, std::uint32_t seed, std::string* error) const; // puts the opal in
    [[nodiscard]] static PlantMaterial torn(Float3 wood, Float3 heart, bool film, std::uint32_t salt); // the wood in the walls of a gap, 0.4 m of it: fibres and rings both run up the trunk
    static constexpr float kCore = 0.84F; // of the way from the middle to the bark
private:
    std::vector<Gap> gaps_;
};
} // namespace dve::vegetation
