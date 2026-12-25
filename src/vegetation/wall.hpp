#pragma once
// Great faces of granite and limestone, metres to a hundred metres high: smooth walls whose shells fell off in arches, corners and
// pillars, ribs that weather has rounded, lying sheets, splinters. One height for every place of the face says how far it stands out.
#include "granite.hpp"
#include "hollow.hpp"

namespace dve::vegetation {
class Wall {
public:
    struct Dials {
        float width{30}, tall{26}, deep{8}, lean{0.04F}, round{0.25F}, slope{0.3F}, top{0.10F}, edge{0.8F};
        float bays{0.3F}, foot{0}, buttress{0.4F}, buttressSize{9}, gullies{0.3F}, corners{0.4F}, cornerSize{4};
        float arches{0}, archSize{9}, shells{3}, shell{0.35F}, pillars{0}, pillarSize{2.4F};
        float ribs{0}, ribSize{2.2F}, ribTops{0.5F}, joints{0.5F}, sheets{0}, sheet{0.7F}, sheetDip{3}, waves{0.5F};
        float splinters{0}, splinter{0.8F}, splinterAngle{60}, cracks{0.4F}, crackSize{3}, net{0}, scars{0.4F}, rough{0.5F};
        float streaks{0.6F}, streakSize{0.35F}, white{0.3F}, rusty{0.2F}, gold{0.2F}, grey{0.5F}, crust{0.3F}, lichen{0.1F}, soil{0.5F}, plants{0}, topPlants{0}, detail{1};
        Float3 streak{}, goldTone{}, rust{}, greyTone{}, lichenTone{}, soilTone{};
    };
    [[nodiscard]] static bool knows(const std::string& name);
    [[nodiscard]] static std::vector<std::string> names();
    [[nodiscard]] static const char* stone(const std::string& name); // that it is cut from when nothing is said
    [[nodiscard]] bool take(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error); // settings that are used are removed
    [[nodiscard]] bool finish(std::shared_ptr<const Granite> stone, std::string* error);                                                              // after the stone is known: its shape, light and plants
    void build(Builder& b, int level) const;
    [[nodiscard]] Float3 color(Float3 p, Float3 n) const;
    [[nodiscard]] Float3 bare(Float3 p) const { return stone_->broad(p - middle()) * (0.85F + 0.3F * noise3(p * 7.0F, salt_ + 5U)); }
    [[nodiscard]] bool rock(Float3 p) const noexcept { return air(p) < 0.5F * step(0); } // not so where only plants are
    [[nodiscard]] std::vector<PlantMaterial> guests() const;
    [[nodiscard]] const Dials& dials() const noexcept { return d_; }
    [[nodiscard]] Float3 middle() const noexcept { return {0, 0.5F * d_.tall, 0}; }
    static constexpr std::uint32_t kGuests = 3U; // the first material of the plants
private:
    struct Arch { float x{}, y{}, wide{}, rise{}, power{2}, tilt{}, fade{}; int shells{}; std::uint32_t code{}; };
    struct Pillar { float x{}, low{}, high{}, wide{}, out{}, lean{}, side{1}; std::uint32_t code{}; };
    struct Guest { std::vector<PlantLevel> levels; std::vector<PlantMaterial> materials; float scale{1}; bool tall{}; };
    struct Plant { std::size_t guest{}; Float3 at; float turn{}, scale{1}, lean{}; };
    [[nodiscard]] float stands(float x, float y) const noexcept; // how far the face stands out, worked out
    [[nodiscard]] float front(float x, float y) const noexcept;  // the same, looked up
    [[nodiscard]] float top(float x, float z) const noexcept;
    [[nodiscard]] float air(Float3 p) const noexcept;            // about metres to the rock, below 0 in it
    [[nodiscard]] float under(float x, float y) const noexcept;  // 1 below a roof or an arch, 0 in the open
    [[nodiscard]] float step(int level) const noexcept;
    [[nodiscard]] bool plant(std::string* error);
    Dials d_; bool film_{}; std::uint32_t salt_{}, seed_{}; std::vector<Arch> arches_; std::vector<Pillar> pillars_; std::string kinds_, topKinds_;
    float g_{0.1F}, x0_{}, y0_{}; int nx_{}, ny_{}; std::vector<float> front_, under_; Float3 low_{}, high_{};
    std::shared_ptr<const Granite> stone_; std::shared_ptr<const RoomLight> light_; std::vector<std::shared_ptr<const Guest>> guests_; std::vector<Plant> plants_;
};
} // namespace dve::vegetation
