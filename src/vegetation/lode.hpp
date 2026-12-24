#pragma once
// Veins of ore in a rock face: where they run, how rich they are, how their broken surface stands out or falls back.
#include "ore.hpp"

namespace dve::vegetation {
class Lode {
public:
    struct Dials { float width{0.26F}, veins{1}, dip{58}, x{-0.04F}, y{0.45F}, rich{0.5F}, hollows{0.6F}, relief{1}, threads{4}, scattered{0.5F}, stain{0.75F}; Float3 gangue{}; };
    // Takes `ore` and every setting that starts with `ore_`; the rest of those are the dials of ore:NAME.
    [[nodiscard]] bool take(std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, float width, float height, std::string* error);
    void place(const std::function<bool(Float3)>& solid);          // looks for the face where the vein comes out
    [[nodiscard]] float vein(Float3 p) const noexcept;             // metres to the edge, below 0 inside
    [[nodiscard]] float ore(Float3 p) const noexcept;              // below 0 where the vein is ore, not pale stone
    [[nodiscard]] float hollow(Float3 p) const noexcept;           // 0..1: crystals had room to grow
    [[nodiscard]] float lift(Float3 p, float edge) const noexcept; // metres that the broken vein stands out; `edge`: vein(p)
    [[nodiscard]] float stain(Float3 p) const noexcept;            // 0..1: iron in the rock beside and below
    [[nodiscard]] PlantInside inside(Float3 p) const;
    [[nodiscard]] const Dials& dials() const noexcept { return d_; }
    [[nodiscard]] Ore& pieces() noexcept { return ore_; }
    [[nodiscard]] const Ore& pieces() const noexcept { return ore_; }
    static constexpr float kNear = 0.45F;                          // metres beside the vein where specks of ore lie in the rock
private:
    Dials d_; Ore ore_; std::uint32_t salt_{}; float wide_{}, tall_{}; Float3 Q_{}, A_{}, B_{};
};
} // namespace dve::vegetation
