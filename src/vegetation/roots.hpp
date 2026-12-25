#pragma once
// Roots: strands that wander, fork and thin out. `root:NAME` by itself, `roots=1` on any plant, and those that hang
// from the edge of a bank.
#include "bark.hpp"
#include "plant_builder.hpp"

namespace dve::vegetation {
struct RootStyle {
    float length{0.3F}, radius{0.001F}, tip{0.25F}; // metres; the end as a share of the start
    float sink{0.5F};                 // how fast it turns downwards
    float wander{0.5F}, knots{0.1F};
    float forks{12}, forkLength{0.45F}, forkRadius{0.5F}; int orders{1}; // side roots per metre of a strand
    float hair{}, hairLength{0.02F}, hairRadius{0.0003F}, hang{}; // the finest side roots: per metre; hang: 0 they stand out, 1 they drop
    float forkSink{1};                 // of that, how much its side roots do
    float sinkers{}, sinkerLength{0.4F}; // per metre: roots that go straight down from a level one
    float broken{};                      // share of the thick ones that are torn off, with splinters
    Float3 down{0, -1, 0}; float droop{}; // which way things hang now; how much the thin ones do
    float bleach{};                      // weathered to silver grey
    bool bare{};                         // no fine roots on what is above the ground
    bool rope{};                         // it leaves the trunk thick, soon thins, and then keeps its thickness
    Float3 color{0.30F, 0.19F, 0.10F}, color2{0.45F, 0.32F, 0.19F};
};
class RootSystem {
public:
    using Hold = std::function<void(Float3& at, Float3& way, float radius)>; // keeps a strand out of what is solid, or in it
    void strand(const RootStyle& style, Float3 at, Float3 way, std::uint32_t code, const Hold& hold = {}, int order = 0, float length = -1.0F, float radius = -1.0F);
    [[nodiscard]] bool make(const std::string& name, std::map<std::string, std::string>& settings, float size, std::uint32_t seed, bool alone, bool film, std::string* error); // a whole root system; the plant stands at 0. alone: with its stump or stalk
    void build(Builder& b, std::uint32_t part, int level, bool film) const;
    [[nodiscard]] float lowest() const noexcept;
    void lift(float up) noexcept { pose_.at.y += up; }
    [[nodiscard]] bool tipped() const noexcept { return pose_.y.y < 0.95F; }
    [[nodiscard]] std::vector<PlantMaterial> materials(bool film, std::uint32_t salt) const; // of the parts that build() fills from `part` on
    [[nodiscard]] static PlantMaterial material(bool film, std::uint32_t salt); // grooves along the root; the points carry the colour
    [[nodiscard]] bool empty() const noexcept { return strands_.empty(); }
private:
    struct Strand {
        std::vector<Float3> path; float r0{}, r1{}, knots{}; std::uint32_t code{}; Float3 tone{}; bool rope{}, cut{};
        bool skin{}; Float3 over{}, base{}; float split{1.0e6F}, blend{0.01F}; // smooth; its colours above and at the height `split`
        float left{1}, flat{1}, joint{}, bleach{}; bool torn{};               // torn off after this share; flat as a blade; metres between joints
    };
    struct Blob { char kind{}; Float3 at{}, way{0, 1, 0}; float r{}, longer{1}; std::uint32_t code{}; Float3 tone{}; }; // n nodule, s seed, c clod
    struct Mass { Float3 at{}, half{}; float amount{}; Float3 color{}; std::uint32_t code{}; } mass_;                     // the earth between them
    struct Trunk { float radius{}, tall{}; std::vector<std::array<float, 2>> flutes; std::shared_ptr<Bark> bark; float along{1}; std::uint32_t code{}; Float3 tone{}; } trunk_;
    [[nodiscard]] Float3 put(Float3 p) const noexcept { return in(pose_, p); }
    [[nodiscard]] Float3 mass_point(float u, float v) const noexcept;
    [[nodiscard]] Float3 trunk_point(float u, float v, float more) const noexcept;
    [[nodiscard]] std::array<int, 4> slots() const noexcept; // roots, smooth skin, earth, bark; -1: none
    void build_parts(Builder& b, std::uint32_t part, int level, bool film) const; // in root_parts.cpp
    bool dress(std::map<std::string, std::string>& settings, const RootStyle& style, const std::string& name, float size, float body, std::uint32_t seed, bool film, std::string* error);
    std::vector<Strand> strands_; std::vector<Blob> blobs_; Frame pose_{};
};
[[nodiscard]] std::vector<std::string> root_names();
// Gives a finished plant roots below the ground. `kind` empty: what such a plant has
[[nodiscard]] bool add_roots(PlantAsset& plant, std::string kind, const std::string& family, float size, std::uint32_t seed, bool film, std::string* error, std::map<std::string, std::string> dials = {});
} // namespace dve::vegetation
