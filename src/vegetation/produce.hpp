#pragma once
// Fruit, vegetables and nuts. Each one is a solid of its own: a shape, and a skin that is worked out for every point of it, so
// no two are alike. `fruit:NAME`, `vegetable:NAME`, `nut:NAME` lie on the ground, whole or cut; trees and shrubs can bear them too.
#include "bush_parts.hpp"

namespace dve::vegetation::produce {
using namespace parts;
using parts::kPi; using parts::kUp;

struct Cell3 { float first{9.0F}, second{9.0F}, code{}, other{}; Float3 off{}; };
[[nodiscard]] Cell3 cells3(Float3 p, std::uint32_t salt, float loose = 0.9F) noexcept; // distances to the two nearest middles

// What makes one differ from the next. All of it grows with the vary dial
struct One {
    std::uint32_t salt{}; float size{1}, longer{1}, lop{}, lopAt{}, sun{}, ripe{}, blush{1}, bend{1}, marks{1}, lean{}, tone{1};
};
struct Dials {
    float thick{0.006F}; // metres of a slice
    float ripe{0.75F}, blush{1}, streaks{1}, speckles{1}, russet{1}, bumps{1}, bloom{1}, shine{1}, marks{1}, vary{1}, ribs{1}, longer{1}, bend{1}, soil{0.0F}, stem{1}, leaves{1}, down{1};
    Float3 skin{}, blushColor{}, flesh{}; bool ownSkin{}, ownBlush{}, ownFlesh{};
};
struct Spot { Float3 d, p; float v{}, a{}, sun{}, R{}; const One* one{}; const Dials* dial{}; std::uint32_t salt{}; }; // d: from the middle, 1 long; p: metres; v: 0 stem..1 end; sun: -1..1, the side that saw it
struct Look { Float3 color{}; float height{}, rough{0.35F}; Float3 pass{-1, 0, 0}; float clear{-1}, glands{}, rim{}; }; // metres; pass, clear: colour and share of the light that crosses 6 mm of it, below 0: worked out from the colour; glands: oil in the peel; rim: on a cut face, metres to the skin
struct Cut { float x{}, y{}, a{}, r{}, rim{}, R{}; bool across{}; std::uint32_t salt{}; float ripe{}; const Dials* dial{}; }; // on a cut face: x, y as shares of the radius, r and a round the middle; rim: metres to the skin

// How a skin is coloured. Lengths in millimetres
struct Coat {
    std::uint32_t green{}, ripe{};                 // the ground, before and when ripe
    std::uint32_t light{}, dark{}; float cover{}, sunny{1}, streak{}, pale{}; // the blush over it: how much, how much on the sunny side, how striped, how much less at the end
    float dots{}, dotSize{0.4F}, dotShare{0.7F}; std::uint32_t dot{0xE8DCB0};  // spacing; 0: none
    float russet{}, crust{};                       // brown in the hollow of the stem; all over
    float pores{}, poreDeep{};                     // oil glands: spacing, depth
    float pebbles{}, pebble{4};                    // larger bumps: height, width
    float bloom{}, rough{0.30F}, seam{}, mottle{1}; // white wax; a groove from stem to end
};
struct Form {
    float length{0.07F}, radius{0.036F}; std::array<float, 7> wide{1, 1, 1, 1, 1, 1, 1}; // of the outline, as a share of a ball, from stem to end
    float round{1.0F}, pit{}, pitWide{0.20F}, end{}, endWide{0.18F}, crown{}; // below 1: fuller; hollows at the stem and at the end; five knobs round the end
    int ribs{}; float rib{}, ribSharp{1}, bend{}, lumps{0.03F}, vary{1};
};
class Ware;
enum class Slice { Whole, Half, Across, Wedge, Slice };
class Kit : public BushKit { public: using BushKit::BushKit; const Ware* ware{}; Dials dial; float unit{1}; bool onTree{}; Frame whole{}; Slice slice{Slice::Whole}; [[nodiscard]] bool gone(float a) const { return slice == Slice::Half && std::sin(a) > -0.05F; } }; // gone: cut away on that side
struct Kind {
    const char* name; char family; char pose;      // f, v, n; r round, l lies on its side, s stands
    Form form; Coat coat;
    void (*skin)(const Spot&, Look&){};            // what else is on it
    float (*swell)(const Spot&){};                 // metres that the body itself stands out there
    void (*inside)(const Cut&, Look&){};
    void (*trim)(Kit&, const Frame&, int, float){}; // stem, leaves, calyx: y points from the stem end to the other end, the number of the body, its size
    void (*make)(Kit&, const Frame&, int, float){}; // instead of one body
    float soak{0.5F}, wax{0.5F}, down{}; Float3 hair{0.80F, 0.76F, 0.66F}; float reach{1.0F}; int count{3}; float hairLong{0.0009F}; bool bunch{}; bool trimsCut{}; float fine{1.0F}, curl{}; // bunch: all lie the same way, their tops together
};
[[nodiscard]] const std::vector<Kind>& fruits();      // produce_fruit.cpp
[[nodiscard]] const std::vector<Kind>& vegetables();  // produce_vegetables.cpp
[[nodiscard]] const std::vector<Kind>& nuts();        // produce_nuts.cpp
[[nodiscard]] const Kind* find(std::string_view name, char family = 0);

class Ware {
public:
    [[nodiscard]] int bodies() const { return faces_ ? 6 : 8; } // different ones in one map; with cut faces, those have two places
    Ware(const Kind& kind, const Dials& d, std::uint32_t seed, bool faces);
    [[nodiscard]] PlantMaterial material(std::uint32_t texels, Slice slice = Slice::Whole, std::uint32_t used = ~0U) const; // used: a bit for each part of the map that is seen (8 and 9: halves of part 7; from 10: bodies that are shown whole)
    [[nodiscard]] Float3 place(int i, float a, float v, bool swell = true) const; // y from the stem end; metres
    [[nodiscard]] float outline(int i, float a, float v) const;
    [[nodiscard]] float rim(int i, float a, float v) const; // the outline with what stands out on it
    using Slice = produce::Slice;
    // y of the frame points from the stem end to the other one
    void put(Builder& b, std::uint32_t part, const Frame& f, int i, float size, int around, int along, std::uint32_t phase, Slice slice = Slice::Whole, Float3 tint = {1, 1, 1}) const;
    [[nodiscard]] Float3 color_at(int i, float a, float v) const { return look(i, a, v).color; }
    [[nodiscard]] Float3 finish(int i, Float3 color) const; // as it comes out on the skin: natural, with the tone of this one
    [[nodiscard]] const One& one(int i) const { return ones_[static_cast<std::size_t>(i % bodies())]; }
    [[nodiscard]] const Kind& kind() const { return *kind_; }
    [[nodiscard]] float length() const { return kind_->form.length * dial_.longer; }
private:
    [[nodiscard]] Spot spot(int i, float a, float v) const;
    [[nodiscard]] Look look(int i, float a, float v) const;
    [[nodiscard]] Look face(bool across, int which, float x, float y) const;
    const Kind* kind_; Dials dial_; std::uint32_t seed_{}; bool faces_{}; std::vector<One> ones_;
    std::array<std::vector<std::array<float, 2>>, 4> edge_; // outlines of the cut faces
};
[[nodiscard]] std::vector<std::string> names();       // with their families
[[nodiscard]] bool is_produce(std::string_view species);
[[nodiscard]] bool take_dials(std::map<std::string, std::string>& settings, Dials& d, std::string* error);
// One alone round the origin instead of a few on the ground: its cut face, or the end that `tip` names (0 the stem, 1 the other), towards +z
struct Single { float tip{0.25F}, turn{0.12F}; Float3 half{}; }; // turn: of a full circle about z; half: how far it reaches, metres (filled in; along z twice the half that is left)
[[nodiscard]] bool grow(const PlantSpec& spec, std::map<std::string, std::string>& settings, PlantAsset& out, const Bends& bends, std::string* error, Single* single = nullptr);

// For trees: fruit that hangs, each turned to the light
void bear(BushKit& k, Float3 at, Float3 way, Float3 light, float sun, float size, bool trim); // way: from the stem end to the other
void hang(BushKit& k, int count, int cluster, float stalk, float deepest, bool trim, Float3 low, Float3 high);

// For the kinds
float pineapple_swell(const Spot& s); void pineapple_skin(const Spot& s, Look& l); void pineapple_inside(const Cut& c, Look& l); void pineapple_trim(Kit& k, const Frame& f, int i, float s); // produce_pineapple.cpp
void dragon_fruits(std::vector<Kind>& to); // produce_dragonfruit.cpp
void kiwi_skin(const Spot& s, Look& l); void kiwi_inside(const Cut& c, Look& l); void kiwi_trim(Kit& k, const Frame& f, int i, float s); // produce_kiwi.cpp
[[nodiscard]] Look coat_look(const Spot& s, const Coat& c);
struct Dot { float first{}, second{}; int id{}; Float3 to{}; };                    // from the nearest seed of a spiral, as a share of the distance between them; to: towards the stem end is +y
[[nodiscard]] Dot spiral(Float3 d, int count);
void woody_stem(Kit& k, const Frame& f, float length, float radius, Float3 low, Float3 high, float lean = 0.35F, float knob = 1.5F); // stands on the stem end
void small_leaf(Kit& k, const Frame& f, float length, float width, Float3 color, float teeth = 0.0F, float from = 0.0F);
void star_calyx(Kit& k, const Frame& f, int count, float length, float width, Float3 color, float rise, float bend, float radius = 0.0F);
// A stiff leaf, cupped round the stem, that rolls away from it: y of the frame to the tip, z to the stem. wide, turn: along v; color: c -1..1 across, v, where
template <class Wide, class Turn, class Color> Line strap(Kit& k, const Frame& f, float length, float thick, float wrap, float sway, int across, int along, const Wide& wide, const Turn& turn, const Color& color) {
    constexpr int kSteps = 28; Line l; Float3 q = f.at; for (int i = 0; i <= kSteps; ++i) { const float t = static_cast<float>(i) / kSteps, a = turn(t); l.points.push_back(q); q = q + (f.y * std::cos(a) - f.z * std::sin(a) + f.x * (sway * t)) * (length / kSteps); }
    const auto place = [&](float a, float v) { const Float3 t = l.way(v), x = unit3(f.x - t * dot3(f.x, t)), z = cross3(x, t); const float w = wide(v), c = std::cos(a), g = wrap * c; return l.at(v) + x * (w * std::sin(g) / wrap) + z * (w * (1.0F - std::cos(g)) / wrap + 0.5F * thick * std::pow(std::max(0.0F, 1.0F - v), 0.4F) * std::sin(a)); };
    k.b.sheet(k.onTree ? kPlainSkin : kHide, k.cut(across, 5), k.cut(along, 4), k.phase, [&](float u, float v) { return place(-kTurn * u, v); }, [&](float u, float v) { const float a = -kTurn * u; return k.paint(color(std::cos(a), v, place(a, v)), 0.20F); }, [&](float u, float v) { return std::array<float, 2>{u, v * length / 0.12F}; });
    return l;
}
} // namespace dve::vegetation::produce
