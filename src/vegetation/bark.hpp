#pragma once
// Bark that is grown over a whole stretch of trunk: it splits as the wood below widens, sheds plates, peels and weathers.
#include "plant_builder.hpp"

namespace dve::vegetation {
// A piece that has come loose. It holds on along one edge and curls away from there. Metres on the unrolled trunk.
struct BarkPeel { float x{}, y{}, turn{}, length{}, width{}, curl{}, lift{}, cone{}, thick{}; std::uint32_t code{}; };
struct BarkKnot { float x{}, y{}, radius{}, swell{}, hollow{}; };
struct BarkThorn { float x{}, y{}, size{}; std::uint32_t code{}; };

// Where on a trunk a loose piece or a thorn sits: the place on the map, the directions there and the skin around it (metres from the place, metres above it)
struct BarkPlace { float u{}, v{}; Float3 across{1, 0, 0}, up{0, 1, 0}, normal{0, 0, 1}; std::function<Float3(float, float, float)> ground; };
// A hollow that fire has eaten into the foot of a trunk: an arch that narrows to a black streak
struct FireScar { float depth{}, wide{0.5F}, where{0.25F}, radius{0.3F}; std::uint32_t salt{}; [[nodiscard]] std::array<float, 2> at(float u, float y) const noexcept; }; // u: round the trunk; 0..1 how hollow, how black

// Ribs and valleys that run up a trunk from its roots, as on old cedars and redwoods: metres, at most a fifth of the radius each way
[[nodiscard]] float trunk_flutes(float u, float y, float radius, float amount, std::uint32_t salt) noexcept;
[[nodiscard]] float usual_flutes(const std::string& bark) noexcept;

class Bark {
public:
    // Settings that are used are removed. `wide` is the way round the trunk; the pattern repeats after `wide` and `tall`.
    [[nodiscard]] bool grow(const std::string& name, std::map<std::string, std::string>& settings, float wide, float tall, bool film, bool twig, std::uint32_t size, std::uint32_t seed, std::string* error);
    [[nodiscard]] float height(float u, float v) const noexcept; // metres, 0 the skin before it split
    [[nodiscard]] float swell(float u, float v) const noexcept;  // of the wood itself round knots
    [[nodiscard]] PlantMaterial material() const;
    // Both faces of a loose piece: the outer one with the bark's map, the back in its own colour
    void loose(Builder& b, std::uint32_t skin, std::uint32_t back, const BarkPeel& p, const BarkPlace& at, int pu, int pv) const;
    void thorn(Builder& b, std::uint32_t part, const BarkThorn& t, const BarkPlace& at, int level) const;
    std::vector<BarkPeel> peels; std::vector<BarkKnot> knots; std::vector<BarkThorn> thorns;
    Float3 wood, core, outside, inside; float wide{1}, tall{1}, twist{};
private:
    std::uint32_t n_{}; float reach_{}, wax_{}, rough_{};
    std::vector<float> height_; std::vector<Float3> color_;
};
[[nodiscard]] std::vector<std::string> bark_names();
} // namespace dve::vegetation
