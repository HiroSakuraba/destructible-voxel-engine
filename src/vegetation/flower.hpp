#pragma once
// What flowers are put together with: petals, bells, cones, stamens, leaves, stems. Any plant that bears flowers can use them.
#include "bend.hpp"
#include "leaf_blade.hpp"
#include "plant_builder.hpp"

#include <memory>

namespace dve::vegetation {
// The five materials of a flowering plant
enum : std::uint32_t { kPetalSkin, kNetLeaf, kLineLeaf, kPlainSkin, kGlossSkin, kFlowerSkins };

struct FlowerDials {
    float flowers{1}, size{1}, open{1}, stems{1}, leaves{1}, leafSize{1}, leafWidth{1}, tall{1}, spread{1}, droop{1}, ruffle{1}, buds{1}, vary{1}, veins{1}, hairs{1}, pale{0}, dark{0}, wilt{0};
    std::array<Float3, 4> color{}; std::array<bool, 4> own{}; // petal_color, second_color, centre_color, leaf_color
    Bends bends;
};

// How the skin of leaves is made: one set of blades for each plant, shaped after the first broad leaf that it draws.
struct LeafLook {
    LeafDials dials; float down{0.3F}, hairLength{1}, young{1}; // down: how hairy this kind is, with the hairs dial in it; young: how much the newest leaves differ
    std::uint32_t seed{}, texels{512}; float share{1};           // share: of the hairs, so that a crown of ten thousand leaves stays within reason
    std::shared_ptr<LeafBlades> blades; Float3 color{};
    void take(const BladeForm& form);                            // makes the blades if there are none
    [[nodiscard]] bool read(std::map<std::string, std::string>& settings, const FlowerDials& d, float usual, std::string* error);
    void dress(std::vector<PlantMaterial>& skins, PlantAutumn& autumn, float wax) const;
};

// How a petal is coloured. Shares run from 0 to 1.
struct Tint {
    Float3 low{}, mid{}, high{};                     // foot, middle, tip
    float light{0.60F};                              // how much light shines through
    Float3 line{}; float lines{}, lineCount{5}, lineTo{1.0F}; // drawn veins, up to a share of the length
    Float3 rib{}; float ribs{}, ribWidth{0.16F};     // the middle
    Float3 edge{}; float edges{};
    Float3 spot{}; float spots{}, spotSize{0.12F}, spotTo{1.0F};
    float checks{};                                  // a chequered pattern of the line's colour
    static Tint plain(std::uint32_t low, std::uint32_t mid, std::uint32_t high, float light = 0.60F) { Tint t; t.low = hex(low); t.mid = hex(mid); t.high = hex(high); t.light = light; return t; }
};
struct Petal {
    float length{0.03F}, width{0.015F};
    float foot{0.35F}, widest{0.6F}, round{0.7F};    // width of the foot; where it is widest; 0 a sharp point, 1 a round end
    float rise{1.2F}, bend{0.2F}, bendAt{1.3F};      // angle to the axis at the foot, what is added towards the tip, and how late
    float cup{0.5F}, cupTip{0.3F};                   // how far the sides curl up, in radians; below 0: down
    float ruffle{}, waves{5}, twist{}, sway{};
    float notch{}, teeth{}, toothCount{3};           // of the end
    float radius{}, lift{};                          // where the foot stands
    float claw{};                                    // up to here it is a narrow stalk
    float detail{1.0F}; bool gloss{};
    Tint tint;
};
struct Bell {
    float length{0.03F}; std::array<float, 6> r{};   // radii from the foot to the mouth
    int lobes{5}; float lobe{0.15F}, curl{0.0F};     // of the mouth: how deep, how far it rolls out
    float ruffle{}, slant{}, bend{}, flat{};         // slant: the lower side is longer; bend: along its length
    Tint tint; Tint inner; bool lined{};             // another colour inside
    float detail{1.0F}; bool gloss{};
};
struct Blade {                                       // a leaf
    float length{0.1F}, width{0.04F}, foot{0.2F}, widest{0.4F}, round{0.2F};
    float bend{0.5F}, fold{0.3F}, wave{}, waves{4}, twist{}, teeth{}, toothCount{12}, lobes{}, lobeCount{3}, heart{};
    Float3 color{}, back{}; float light{0.45F}; std::uint32_t skin{kNetLeaf};
    Float3 rib{}; float ribs{}; Float3 edge{}; float edges{}; float detail{1.0F};
    int ribPairs{6}; float ribAngle{48.0F}, net{1.0F}, quilt{1.0F}; // of the veins; quilt: how much the skin bulges between them
};

// A line through space
struct Line {
    std::vector<Float3> points;
    [[nodiscard]] Float3 at(float t) const { const float x = std::clamp(t, 0.0F, 1.0F) * static_cast<float>(points.size() - 1U); const auto i = std::min(static_cast<std::size_t>(x), points.size() - 2U); return mix(points[i], points[i + 1U], x - static_cast<float>(i)); }
    [[nodiscard]] Float3 way(float t) const { return unit3(at(std::min(t + 0.03F, 1.0F)) - at(std::max(t - 0.03F, 0.0F))); }
};

// Of a flower: y is where it looks, x its upper side
[[nodiscard]] Frame looking(Float3 at, Float3 axis, Float3 up = {0, 1, 0});

class FlowerKit {
public:
    Builder& b; Rolls r; FlowerDials d; int tier{}; bool film{}; std::uint32_t phase{}; std::shared_ptr<LeafLook> look; bool freshen{}; float limber{1}; // limber: how easily its stems bend; freshen: some leaves are new ones; bushes see to that themselves
    FlowerKit(Builder& to, std::uint32_t seed, const FlowerDials& dials, int level, bool fine) : b(to), r{seed * 7919U + 17U}, d(dials), tier(level), film(fine) {}

    [[nodiscard]] int cut(int fine, int least) const;            // fewer steps further away
    [[nodiscard]] Rolls aside() { return Rolls{static_cast<std::uint32_t>(r(0.0F, 16777215.0F)) * 2U + 1U}; } // for parts whose number depends on the level, so that the rest stands in the same place at each
    [[nodiscard]] float wide() const { return tier < 2 ? 1.0F : tier == 2 ? 1.5F : 2.2F; }
    [[nodiscard]] Float3 petal_color(Float3 usual, int which = 0) const;
    [[nodiscard]] std::uint32_t paint(Float3 c, float light = 0.35F) const { return pack_color(c, light); }

    // Starts along `up`, turns towards `out` by `bend` radians in all; late: how near the end
    [[nodiscard]] Line rod(Float3 from, Float3 up, Float3 out, float length, float bend, float late = 1.0F, float sway = 0.0F);
    void stem(const Line& line, float r0, float r1, Float3 low, Float3 high, std::uint32_t skin = kPlainSkin, int sides = 8);
    void petal(const Frame& f, float angle, const Petal& p);
    void whorl(const Frame& f, int count, const Petal& p, float start = 0.0F, float loose = 0.05F);
    void bell(const Frame& f, const Bell& p);
    void bead(const Frame& f, float length, float radius, Float3 low, Float3 high, float point = 0.5F, std::uint32_t skin = kPlainSkin, float light = 0.35F, float ridges = 0.0F); // buds, ovaries, berries
    void star(const Frame& f, float radius, int lobes, float depth, float cup, const Tint& tint, float detail = 1.0F, float round = 0.5F); // a small flower of one piece
    void fruit(const Frame& f, float length, float radius, float dimple, float neck, Float3 low, Float3 high, Float3 blush, float blushes, std::uint32_t skin = kGlossSkin, float light = 0.15F, float detail = 1.0F); // hangs along y
    void lobed(const Frame& f, float size, int lobes, float depth, float teeth, float fold, Float3 color, float detail = 1.0F); // a leaf like a hand: vine, maple, fig
    void stamens(const Frame& f, int count, float length, float spread, float thread, float anther, Float3 threadColor, Float3 antherColor, float radius = 0.0F, float curl = 0.0F);
    void cone(const Frame& f, float radius, float height, int count, float spike, float thick, Float3 low, Float3 high, Float3 ground); // the middle of a daisy
    Frame leaf(const Frame& f, const Blade& p);                  // y to the tip, z from the upper side; gives back the tip
    struct Card { float length{}, half{}, fold{}, bend{}, wave{}, waves{4}, twist{}, light{1}; Float3 color{}, rib{}, edge{}; float ribs{}, edges{}, detail{1}; };
    Frame card(const Frame& f, const Card& p);                   // a leaf cut out of the blades of `look`
    void paddle(const Line& rib, Float3 side, float width, float tears, float lift, float sag, Float3 color, Float3 ribColor, float ribRadius, float widest = 0.45F); // of a banana: torn between its side veins
    void pod(const Line& line, float radius, float foot, float widest, float round, Float3 low, Float3 high, std::uint32_t skin = kPlainSkin, float light = 0.3F, int ridges = 0, float ridge = 0.0F, float flat = 0.0F, int sides = 12); // a solid with a bent middle: fruit, pads, cactus
    void strap(Float3 at, Float3 out, float length, float width, float rise, float arch, Float3 color, Float3 tip, float fold = 0.35F, float mid = 0.0F, float widest = 0.35F, float point = 1.0F, Float3 midColor = {0.6F, 0.7F, 0.45F});
    void fur(const Line& line, float radius, int count, float length, Float3 color, float end = -1.0F); // end: the radius there, if it differs
};

// flower_kinds.cpp: flower:NAME
[[nodiscard]] std::vector<std::string> flower_names();
[[nodiscard]] bool grow_flower(const PlantSpec& spec, std::map<std::string, std::string>& settings, PlantAsset& out, const Bends& bends, std::string* error);
[[nodiscard]] std::vector<PlantMaterial> flower_skins(std::uint32_t texels, std::uint32_t salt, float veins);
} // namespace dve::vegetation
