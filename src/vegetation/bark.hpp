#pragma once
// Bark that is grown over a whole stretch of trunk: it splits as the wood below widens, sheds plates, peels and weathers.
#include "plant_builder.hpp"

namespace dve::vegetation {
// A piece that has come loose. It holds on along one edge and curls away from there. Metres on the unrolled trunk.
struct BarkPeel { float x{}, y{}, turn{}, length{}, width{}, curl{}, lift{}, cone{}, thick{}; std::uint32_t code{}; };
struct BarkKnot { float x{}, y{}, radius{}, swell{}, hollow{}; };
struct BarkThorn { float x{}, y{}, size{}; std::uint32_t code{}; };

class Bark {
public:
    // Settings that are used are removed. `wide` is the way round the trunk; the pattern repeats after `wide` and `tall`.
    [[nodiscard]] bool grow(const std::string& name, std::map<std::string, std::string>& settings, float wide, float tall, bool film, bool twig, std::uint32_t size, std::uint32_t seed, std::string* error);
    [[nodiscard]] float height(float u, float v) const noexcept; // metres, 0 the skin before it split
    [[nodiscard]] float swell(float u, float v) const noexcept;  // of the wood itself round knots
    [[nodiscard]] PlantMaterial material() const;
    std::vector<BarkPeel> peels; std::vector<BarkKnot> knots; std::vector<BarkThorn> thorns;
    Float3 wood, core, outside, inside; float wide{1}, tall{1}, twist{};
private:
    std::uint32_t n_{}; float reach_{}, wax_{}, rough_{};
    std::vector<float> height_; std::vector<Float3> color_;
};
[[nodiscard]] std::vector<std::string> bark_names();
} // namespace dve::vegetation
