#pragma once
// A square of ground that repeats: earth of clay, sand and humus, the clods and crumbs that it breaks into, what lies
// on it, what was pressed into it, and water, which turns it from dust to mud.
#include "plant_builder.hpp"

namespace dve::vegetation {
class Earth {
public:
    // Settings that are used are removed
    [[nodiscard]] bool grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error);
    [[nodiscard]] std::vector<PlantMaterial> materials(std::uint32_t size) const;
    struct Run { std::uint32_t part, from, to; float x, z, r; }; // the points of one clod or stone
    void build(Builder& b, int level, const std::function<bool(const Float3&)>& keep = {}, std::vector<Run>* runs = nullptr) const; // with `keep`: only the loose things for whose place it says yes
    [[nodiscard]] PlantInside inside(Float3 p) const;
    [[nodiscard]] static std::shared_ptr<const PlantCrystals> water(const std::shared_ptr<const Earth>& earth); // null: none
    [[nodiscard]] float size() const noexcept { return d_.size; }
    [[nodiscard]] float sunk() const noexcept { return 0.004F - lowest_; } // so that all of it lies above the ground it is put on
    [[nodiscard]] const PlantAutumn& autumn() const noexcept { return autumn_; }
private:
    friend class Bank;
    struct Dials {
        float size{2.4F}, clay{0.5F}, sand{0.3F}, humus{0.1F};
        float lumps{0.5F}, bumps{0.05F}, bumpSize{0.6F}, crumbs{0.6F}, crumbSize{0.008F}, crust{0.3F}, clods{0.3F}, clodSize{0.09F}, round{0.4F};
        float pebbles{}, pebbleSize{0.018F}, stones{}, stoneSize{0.07F}, buried{0.3F}, laid{0.5F}, dust{0.3F};
        float twigs{}, twigSize{0.16F}, straw{}, strawLength{0.09F}, roots{}, leaves{}, leafSize{0.05F}, chips{};
        float wet{}, puddles{-1}, dried{}, crackSize{0.14F}, murk{0.75F}, ripples{};
        float tracks{}, footprints{}, fingers{}, combed{};
        float mix{0.2F}, mixSize{0.5F}, bedrock{}, slabSize{0.22F}, tone{1}, rough{1};
        Float3 color{}, color2{}, water{};
    } d_;
    struct Piece { char kind{}; std::uint32_t code{}; int guest{}; Float3 at{}; float r{}, flat{1}, turn{}, tilt{}, lean{}, tint{1}, wet{}, second{}; float melt{}; };
    struct Guest { std::vector<PlantLevel> levels; std::vector<PlantMaterial> materials; Float3 middle{}; float radius{1}, low{}; PlantAutumn autumn; };
    [[nodiscard]] float at(const std::vector<float>& map, float x, float z) const noexcept; // metres; wraps
    [[nodiscard]] float open(Float3 p, Float3 n) const noexcept;   // sky seen past everything that lies about
    [[nodiscard]] float damp(float height, float noise) const noexcept; // 0 dry .. 1 full of water
    [[nodiscard]] Float3 soil(float second, float tone) const noexcept;
    [[nodiscard]] static Float3 soaked(Float3 c, float wet) noexcept;
    [[nodiscard]] Float3 lump(const Piece& p, Float3 way, float least = 0.08F) const noexcept;
    [[nodiscard]] Float3 stick(const Piece& p, float t) const noexcept;
    [[nodiscard]] float patch(float x, float z, float metres, std::uint32_t salt) const noexcept; // clouds that repeat
    [[nodiscard]] SurfaceTexel texel(float x, float z) const; // metres
    [[nodiscard]] std::vector<PlantMaterial> loose_materials() const;
    bool wall_{}; float from_{0}, to_{1}; // it stands upright, as a layer of a bank; the strip of it that is seen
    bool film_{}; std::uint32_t salt_{}; int n_{}; float lowest_{}, low_{}, high_{}, mud_{-9}, pool_{-9}, run_{}, melt_{};
    std::vector<float> h_, top_, tone_, second_, slick_; // relief of the earth, with everything on it, light and dark, share of the other earth, runny mud
    std::vector<Piece> pieces_; std::vector<std::shared_ptr<const Guest>> guests_; PlantAutumn autumn_;
};
[[nodiscard]] std::vector<std::string> earth_names();
} // namespace dve::vegetation
