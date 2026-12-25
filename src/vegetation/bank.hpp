#pragma once
// Layered earth: a bank that was cut or washed open. Every layer is a soil of earth.cpp stood upright; turf hangs over
// the edge, roots come out of the face, and what has fallen lies at the foot.
#include "earth.hpp"
#include "roots.hpp"

namespace dve::vegetation {
class Bank {
public:
    [[nodiscard]] bool grow(const std::string& name, std::map<std::string, std::string>& settings, float tall, bool film, std::uint32_t seed, std::string* error); // settings that are used are removed
    [[nodiscard]] std::vector<PlantMaterial> materials(std::uint32_t size) const;
    void build(Builder& b, int level) const;
    [[nodiscard]] PlantInside inside(Float3 p) const;
    [[nodiscard]] float width() const noexcept { return S_; } // it repeats sideways
private:
    struct Dials {
        float tall{1.3F}, top{0.55F}, foot{0.65F}, lean{0.12F}, ragged{0.13F}, overhang{0.07F}, runnels{0.0F}, wash{0.35F}, runnelSize{0.22F}, slump{0.22F}, wavy{0.5F}, blur{0.25F}, steps{1.0F};
        float grass{0.7F}, grassHeight{0.16F}, grassDensity{380.0F}, dry{0.2F}, thatch{0.4F}, thatchLength{0.22F}, hair{0.6F}, hairLength{0.16F}, wood{0.3F}, woodSize{0.010F}, plants{0.0F}, relief{1.0F}, wet{0.0F};
        Float3 straw{0.50F, 0.38F, 0.20F};
    } d_;
    struct Layer { bool hard{}; std::size_t earth{}; float from{}, to{}, out{}, blur{}, wavy{}; }; // shares of the height; metres that it stands out
    struct Pick { std::size_t a{}, b{}; float share{}; };                      // of b
    struct Spot { Float3 at, x, n, t; };
    struct Guest { std::vector<PlantLevel> levels; std::vector<PlantMaterial> materials; };
    struct Plant { std::size_t guest{}; float x{}, back{}, turn{}, scale{1}, lean{}; bool lawn{}; std::uint32_t code{}; };
    [[nodiscard]] float cloud(float x, float y, float metres, std::uint32_t salt) const noexcept;  // repeats over the square
    [[nodiscard]] float wave(float x, float metres, std::uint32_t salt) const noexcept { return cloud(x, 0.37F * S_, metres, salt); }
    template <class T> [[nodiscard]] T sample(const std::vector<T>& map, float x, float s) const noexcept;
    [[nodiscard]] float column(const std::vector<float>& line, float x) const noexcept;
    [[nodiscard]] Pick pick(float x, float s) const noexcept;
    [[nodiscard]] float relief(float x, float s) const noexcept;
    [[nodiscard]] Spot spot(float x, float s) const noexcept;
    [[nodiscard]] float front(float x, float y) const noexcept;  // how far the face stands out at this height
    [[nodiscard]] float down(float x, float y) const noexcept;   // place on the map at this height of the face
    float S_{}, H_{}, half_{}; int nx_{256}, ns_{768}; bool film_{}; std::uint32_t salt_{};
    std::vector<Float3> at_, normal_; std::vector<float> sky_; // of the smooth shape; x along, s from the back of the top to the end of the foot
    std::vector<float> edge_, toe_, front_;                     // where the top ends and the foot begins; the face by height
    std::vector<std::unique_ptr<Earth>> earths_; std::vector<float> base_; std::vector<Layer> layers_; std::size_t topEarth_{}, footEarth_{};
    RootSystem roots_, straw_; std::vector<std::shared_ptr<const Guest>> guests_; std::vector<Plant> plants_;
};
[[nodiscard]] std::vector<std::string> bank_names();
[[nodiscard]] float bank_height(const std::string& name); // metres, when nothing is asked for
} // namespace dve::vegetation
