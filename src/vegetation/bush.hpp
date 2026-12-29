#pragma once
// Woody plants: a skeleton that fills the shape of a crown, leaves set the way each kind sets them, and the flowers and fruit of flower.hpp.
#include "flower_kinds.hpp"

namespace dve::vegetation {
enum : std::uint32_t { kBark = kFlowerSkins, kHide, kWare, kBushSkins }; // kWare: fruit of produce.hpp
enum class Hide { None, Waxy, Crinkle, Weed, Coral, Pores }; // a sixth skin: of cacti, of quilted leaves, of seaweed, of corals, of sponges

struct CorkDials; class CorkTree;
struct BushDials { float fruit{1}, fruitSize{1}, branches{1}, shoots{1}, thorns{1}, crook{1}, support{1}, bloom{}, painted{}, fallen{-1}; char training{}; std::shared_ptr<CorkDials> cork; std::shared_ptr<CorkTree> corkTree; }; // painted: white to that share of the trunk; fallen: share of the fruit on the ground, below 0: as usual
struct BushKind;
struct BushForm {
    float height{2}, reach{1}, bare{0.1F};             // metres; the crown starts at this share of the height
    float trunk{};                                      // a single trunk up to this share of the height; 0: stems from the ground
    int stems{6}; float base{0.12F}, splay{0.4F}, arch{0.2F}; // where the stems stand, how far they lean, how far they bend over
    int branches{7}; float angle{0.8F}, lift{0.25F}, longest{0.9F};
    int shoots{7}; float shoot{0.2F}, shootAngle{0.7F}, shootLift{0.2F};
    float thick{0.016F}, crook{0.03F};                  // radius of a stem
    std::uint32_t old{0x6E6254}, young{0x7C8A50};
};
struct Wood { Line line; float r0{}, r1{}; int level{}; float phase{}; };
struct Shoot { Line line; Float3 out{}; float high{}, deep{}; }; // high: 0 foot..1 top; deep: 0 at the crown's skin

enum class Set { Spiral, Pairs, Threes, Ranks, Tuft }; // how leaves stand on a shoot

class BushKit : public FlowerKit {
public:
    BushDials w; const BushKind* kind{}; std::vector<Wood> wood; std::vector<Shoot> shoots; BushForm form; int simpler{}; float coarse{1}, barkWide{0.30F}, barkTall{0.50F}; // simpler: a crown of very many leaves takes them from a lighter level; coarse: longer steps along its limbs; metres of one repeat of the bark
    using FlowerKit::FlowerKit;

    void build(const BushForm& f);                      // fills wood and shoots
    void draw_wood();
    void limb(const Line& line, float r0, float r1, Float3 low, Float3 high, bool bark = true); // bark in metres
    // Leaves along a shoot. angle: from the shoot; up: how much they turn their face to the sky
    void leaves(const Line& on, int count, Set set, const Blade& p, float from = 0.1F, float angle = 0.9F, float up = 0.5F, float stalk = 0.004F);
    void feather(Float3 at, Float3 out, Float3 up, float length, int pairs, const Blade& leaflet, float arch = 0.5F); // a leaf of many leaflets
    [[nodiscard]] std::vector<const Shoot*> pick(int count, float deepest = 0.45F, float lowest = 0.15F); // well spread over the crown
    // Random numbers of its own for what is thinned out further away
    struct Own { BushKit& k; Rolls kept; explicit Own(BushKit& to) : k(to), kept(to.r) { const Rolls q = k.aside(); kept = k.r; k.r = q; } ~Own() { k.r = kept; } Own(const Own&) = delete; Own& operator=(const Own&) = delete; };
    [[nodiscard]] bool skip(int i) const { return (tier == 2 && i % 2 != 0) || (tier == 3 && i % 5 != 0); }
    [[nodiscard]] float grown() const { return tier < 2 ? 1.0F : tier == 2 ? 1.35F : 1.95F; }
    void new_leaf() { phase = static_cast<std::uint32_t>(r(0.0F, 254.0F)); }
};

struct BushKind { const char* name; float height; const char* bark; float leaves, wax; std::array<float, 6> autumn; void (*grow)(BushKit&); float down{0.2F}; Hide hide{Hide::None}; bool still{}; const char* crop{}; PlantMaterial (*coat)(std::uint32_t texels, std::uint32_t salt){};
    // Dials, skins after kBushSkins and an inside of its own (cork.cpp)
    bool (*take)(const BushKind& kind, std::map<std::string, std::string>& settings, BushDials& w, std::string* error){}; std::vector<PlantMaterial> (*coats)(const BushDials& w, bool film, std::uint32_t texels, std::uint32_t seed){}; void (*finish)(const BushDials& w, float scale, PlantAsset& out){}; float tile{}; }; // tile: a tree whose bark has relief, with a map that covers so many metres across; // leaves: 0 bare in winter; autumn: yellow, orange, red, purple, brown, how much sheds; crop: the fruit it bears, of produce.hpp; coat: a painted skin of its own in place of the sixth one
[[nodiscard]] const std::vector<BushKind>& shrubs();                 // bush_kinds.cpp
[[nodiscard]] const std::vector<BushKind>& climbers_and_fruit();     // bush_climbers.cpp
[[nodiscard]] const std::vector<BushKind>& desert_plants();        // plants_desert.cpp
[[nodiscard]] const std::vector<BushKind>& dragon_fruit_plants();  // plants_dragonfruit.cpp
[[nodiscard]] const std::vector<BushKind>& agaves();               // plants_agave.cpp
[[nodiscard]] const std::vector<BushKind>& crop_plants();          // plants_crop.cpp
[[nodiscard]] const std::vector<BushKind>& sea_life();             // plants_sea.cpp
[[nodiscard]] const std::vector<BushKind>& orchard_trees();        // plants_orchard.cpp
[[nodiscard]] const std::vector<BushKind>& wild_trees();           // plants_orchard.cpp
[[nodiscard]] const std::vector<BushKind>& woodland_trees();       // plants_woodland.cpp
[[nodiscard]] std::vector<std::string> bush_names();                 // with their families: bush:, desert:, crop:, sea:, orchard:, wild:, woodland:, cork:
[[nodiscard]] bool is_bush(std::string_view species);
[[nodiscard]] bool grow_bush(const PlantSpec& spec, std::map<std::string, std::string>& settings, PlantAsset& out, const Bends& bends, std::string* error); // FAMILY:NAME
} // namespace dve::vegetation
