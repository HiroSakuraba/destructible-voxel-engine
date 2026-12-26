#pragma once
// Quarries of marble, granite, quartz or slate: a plan of blocks that were taken out, course by course. What still stands is cut
// into boxes with worn edges; above them lies the old rock, on the floor lie water, silt and blocks that nobody fetched.
#include "granite.hpp"
#include "hollow.hpp"

namespace dve::vegetation {
class Quarry {
public:
    struct Dials {
        float width{24}, deep{15}, tall{15}, back{5}, left{0}, right{0}, natural{0.10F};
        float course{1.5F}, courseLoose{0.12F}, block{2.4F}, blockLoose{0.3F}, joined{0.35F}, shift{0.15F}, setback{0.05F}, uneven{0.03F};
        float bays{0.5F}, baySize{3}, benches{0}, bench{3}, steps{0.3F}, pillars{0}, niches{0};
        float hollow{0}, edge{0.025F}, chips{0.5F}, rough{0.5F}, drilled{0.5F}, broken{0.08F};
        float cracks{0.4F}, crackSize{5}, crackAngle{38}, scratches{0.4F};
        float streaks{0.55F}, brown{0.35F}, white{0.35F}, rusty{0.15F}, streakSize{0.35F}, streakLong{3}, bend{0}, wet{0};
        float tones{0.35F}, grey{0.35F}, lips{0.4F}, joints{0.6F}, soil{0.5F}, snow{0}, dust{0.6F}, silt{0.4F};
        float water{0}, pool{0.4F}, murk{0.5F}, ripples{0.1F}, bumps{0.05F};
        float blocks{6}, heap{0}, heapSize{0.7F}, plants{0}, topPlants{0}, detail{1};
        Float3 streak{}, brownTone{}, rust{}, greyTone{}, soilTone{}, siltTone{}, waterTone{};
    };
    static constexpr std::uint32_t kGuests = 4U; // sawn, drilled, broken, floor; then the plants
    [[nodiscard]] bool grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error); // settings that are used are removed
    [[nodiscard]] std::vector<PlantMaterial> materials(std::uint32_t size) const;
    void build(Builder& b, int level) const;
    [[nodiscard]] PlantInside inside(Float3 p) const;
    [[nodiscard]] static std::shared_ptr<const PlantCrystals> pond(const std::shared_ptr<const Quarry>& self); // null: dry
    [[nodiscard]] float sunk() const noexcept { return d_.water > 0.0F ? 1.2F * d_.water + d_.bumps + 0.06F : 0.02F; }
    [[nodiscard]] const Dials& dials() const noexcept { return d_; }
private:
    enum Side : std::size_t { kLeft, kRight, kDown, kUp, kBack, kFront };
    struct Box { // one block. `ends`: its corners as they stand; `line`: where the cuts run, without what stands out
        Float3 low, high; std::array<bool, 6> open{}, round{}, outer{}; std::uint32_t code{}; int course{}; float tone{1}, hollow{}, rough{}; std::uint8_t part{}; bool loose{};
        Float3 at{}, x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1}; // where a loose one lies
    };
    struct Guest { std::vector<PlantLevel> levels; std::vector<PlantMaterial> materials; float scale{1}; bool tall{}; };
    struct Plant { std::size_t guest{}; Float3 at; float turn{}, scale{1}, lean{}; };
    struct Point { Float3 p, n; float edge{}; }; // edge: 0 on a face, 1 on a worn edge
    [[nodiscard]] bool take_stone(const std::string& name, std::map<std::string, std::string>& settings, std::uint32_t seed, std::string* error);
    void plan();                 // which blocks still stand
    void cut();                  // their boxes
    void leave();                // loose blocks and rubble
    [[nodiscard]] bool plant(std::string* error);
    [[nodiscard]] bool stands(int i, int j, int k) const noexcept { return i >= 0 && j >= 0 && k >= 0 && i < nx_ && j < nz_ && k < nk_ && full_[id(i, j, k)] != 0U; }
    [[nodiscard]] std::size_t id(int i, int j, int k) const noexcept { return static_cast<std::size_t>(i) + static_cast<std::size_t>(nx_) * (static_cast<std::size_t>(j) + static_cast<std::size_t>(nz_) * static_cast<std::size_t>(k)); }
    [[nodiscard]] float air(Float3 p) const noexcept;       // about metres to the rock, below 0 in it
    [[nodiscard]] float cap(Float3 p) const noexcept;       // the same for the old rock on top
    [[nodiscard]] float over(float x, float z) const noexcept; // how far a place lies within the rock that reaches the top, metres
    [[nodiscard]] float brow(float x, float z) const noexcept; // height of the land above
    [[nodiscard]] float floor(float x, float z) const noexcept;
    [[nodiscard]] float mound(float x, float z) const noexcept;
    [[nodiscard]] float step(int level) const noexcept;
    [[nodiscard]] float bulge(const Box& b, Float3 q, Float3 n) const noexcept;
    [[nodiscard]] Point point(const Box& b, Float3 q, Float3 n, float h) const noexcept;
    [[nodiscard]] static Float3 lie(const Box& b, Float3 v) noexcept { return b.loose ? b.x * v.x + b.y * v.y + b.z * v.z : v; } // a direction of a block, in the world
    // Cracks that run through all blocks, in three families of planes: each is where `rift` is a whole number moved by `rift_line`
    [[nodiscard]] float rift(int family, Float3 p) const noexcept;
    [[nodiscard]] float rift_line(int family, int which) const noexcept;
    [[nodiscard]] float rift_open(int family, int which, Float3 p) const noexcept; // 0 closed .. 1
    [[nodiscard]] float rift_size(int family) const noexcept { return d_.crackSize * (family == 0 ? 1.0F : family == 1 ? 1.7F : 0.55F); } // metres between two
    [[nodiscard]] float seep(Float3 p) const noexcept; // how much water came out of a crack above
    void lines(Builder& out, const Box& b, std::size_t side, float h, int level) const; // cracks and scratches of a face, as thin ribbons on it
    [[nodiscard]] float run(float s, float y, std::uint32_t salt, float share, float wide, float along) const noexcept;
    [[nodiscard]] Float3 color(const Box& b, Float3 p, Float3 n, float edge, Float3 q, Float3 side) const;
    [[nodiscard]] Float3 weather(Float3 c, Float3 p, Float3 n, float own, float soften) const; // runs, soil, snow and water on any rock
    [[nodiscard]] Float3 ground(Float3 p, Float3 n) const;
    void box(Builder& out, const Box& b, float h) const;
    [[nodiscard]] Float3 rock(Float3 p) const { const Float3 c = stone_->broad(p); return {c.x * tint_.x, c.y * tint_.y, c.z * tint_.z}; } // the stone in the colour that was asked for
    Dials d_; Float3 tint_{1, 1, 1}, mean_{}; float strand_{0.05F}; bool film_{}; std::uint32_t salt_{}, seed_{}; int nx_{}, nz_{}, nk_{}; std::vector<float> xs_, zs_, ys_; std::vector<std::uint8_t> full_; std::vector<Box> boxes_, loose_; std::vector<std::int32_t> which_;
    std::vector<float> over_; float g_{0.25F}; int gx_{}, gz_{}; // `over`, looked up
    float cutTop_{}, area_{1}, ledge_{0.4F}; Float3 heap_{}, low_{}, high_{}; float heapWide_{}; std::string kinds_, topKinds_;
    std::shared_ptr<const Granite> stone_, grains_; std::shared_ptr<const RoomLight> light_; std::vector<std::shared_ptr<const Guest>> guests_; std::vector<Plant> plants_;
};
[[nodiscard]] std::vector<std::string> quarry_names();
} // namespace dve::vegetation
