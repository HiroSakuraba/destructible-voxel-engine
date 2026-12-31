#pragma once
// Cave formations: what dripping water leaves behind. Icicles, straws, folded sheets, tiered posts, columns, bells of
// flowstone, popcorn, flat shelves at an old water line, salt and gypsum; and what grows under still water: round
// clouds, grapes, fingers and crusts; alone, or together in a chamber.
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "open_light.hpp"
#include "pocket.hpp"

namespace dve::vegetation {
class Cave {
public:
    [[nodiscard]] bool grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error);
    [[nodiscard]] std::vector<PlantMaterial> materials(std::uint32_t size) const; // rock, flowstone, thin sheets, knobs, crystals, floor, smooth calcite
    [[nodiscard]] static std::shared_ptr<const PlantCrystals> water(const std::shared_ptr<const Cave>& cave); // null without pools
    void build(Builder& b, int level) const;
    [[nodiscard]] PlantInside inside(Float3 p) const;
    struct DripDials { float share{-1}, rate{1}, size{1}, splash{1}; }; // share of the tips that drip, below 0: as wet as the cave is
    struct Dials {
        DripDials drip;
        float size{1}, width{3}, tall{2}, deep{2}, hill{0};
        float straws{}, icicles{}, stalactites{}, draperies{}, stalagmites{}, columns{}, flowstone{}, popcorn{}, shelves{}, blades{};
        float pools{}, poolSize{1}, poolDepth{0.35F}, murk{0.1F}, ripples{0.2F}; Float3 water{};
        float wall{0}, length{1}, thick{1}, tiers{1}, flutes{1}, knobs{0.3F}, rough{1}, wet{0.6F}, stain{0.4F}, white{0.3F}, glow{0.6F};
        float clouds{}, fringe{}, ridges{}, grapes{}, grapeSize{1}, coat{}, coatLevel{1}, crust{}, pearls{}, rafts{}, cracks{}, scallops{1}, layers{}, pits{}, mud{}, joints{}, scallopSize{0.133F}, curtains{}, follow{0.6F}; Float3 silt{};
        Float3 calcite{}, calcite2{}, rust{}, rock{}, rock2{};
    };
    // Dripstone for a cave that another maker has cut: it says where water drips, and how much light there is.
    using Light = std::function<float(Float3 at, Float3 out, float lift)>;
    void visit(const Dials& d, bool film, std::uint32_t salt, float finest); // `finest`: metres between points
    void hang(Float3 roof, char form, float length, float wide, Rolls& r);
    void stand(Float3 floor, char form, float high, float wide, Rolls& r);
    void drape(Float3 roof, float turn, float wide, float drop, Rolls& r, const std::function<float(Float3)>& up); // `up`: height of the roof above a point
    struct Landing { float y{}; bool pool{}; };
    [[nodiscard]] float damp() const noexcept { return d_.wet; }
    [[nodiscard]] std::vector<PlantDrip> drips() const;                        // in the metres of the plant
    [[nodiscard]] std::vector<PlantDrip> drips(const DripDials& d, const std::function<Landing(Float3)>& floor, const std::function<Float3(Float3)>& above) const; // as a guest: the floor under a point, the roof over one
    [[nodiscard]] bool empty() const noexcept { return pieces_.empty() && sheets_.empty(); }
    void draw(Builder& b, int level, const std::function<Light(Float3 top, Float3 end, float wide)>& around) const; // to the parts of `materials`
    [[nodiscard]] bool grown(Float3 p) const noexcept;                         // in one of the pieces
    [[nodiscard]] Float3 stone(Float3 p) const noexcept { const float ring = noise3(Float3{p.x, 0.06F * p.y, p.z} * 90.0F, salt_ + 65U); return mix(d_.calcite, d_.calcite2, ring) * (0.75F + 0.3F * ring); }
private:
    // h hanging, s straw, t tiered post, d smooth dome, c rough cone, k candle, C column, b body of flowstone, p shelf on a stem, g gypsum, m round cloud
    struct Piece { char form{}; Float3 at; float l{}, r{}; std::uint32_t code{}; float flat{1}, turn{}; int flutes{}; std::vector<float> steps; };
    struct Sheet { Float3 at; float turn{}, wide{}, drop{}; std::uint32_t code{}; float folds{}; std::vector<float> roof; };
    struct Apron { float turn{}, span{}, top{}, drop{}, out{}, ribs{}; std::uint32_t code{}; bool bulbs{}; }; // ribbed flowstone on a wall, ending in teeth or in bunches of bulbs
    struct Blade { Float3 at, way, side; float l{}, w{}; std::uint32_t code{}; };
    struct Mound { float x{}, z{}, r{}, h{}; }; // where the roof swells towards what hangs from it
    struct Knob { Float3 at; float r{}; std::uint32_t code{}; char kind{}; Float3 way{0, 1, 0}; float l{}; }; // kind: 0 popcorn, g grape, f finger, c crust, e cave pearl, r raft of calcite
    struct Ridge { float x{}, z{}, dx{}, dz{}, l{}, r{}, h{}; std::uint32_t code{}; }; // a bank in or beside the water
    std::vector<Ridge> ridges_; Crowd balls_; // the larger knobs, to look up what is solid
    struct Pool { float x{}, z{}, rx{}, rz{}; std::uint32_t code{}; };
    std::vector<Pool> pools_;
    Dials d_; char room_{}; bool film_{}; std::uint32_t salt_{}; std::vector<Piece> pieces_; std::vector<Sheet> sheets_; std::vector<Apron> aprons_; std::vector<Blade> blades_; std::vector<Knob> knobs_; std::vector<Mound> mounds_; std::shared_ptr<const OpenLight> light_;
    [[nodiscard]] float round(float x, float z) const noexcept;                // 0 in the middle, 1 where floor and ceiling meet
    [[nodiscard]] float ceiling(float x, float z) const noexcept;
    [[nodiscard]] float shore(const Pool& p, float x, float z) const noexcept; // below 1 in the water
    [[nodiscard]] float level() const noexcept { return d_.poolDepth + 0.10F; } // of the water
    [[nodiscard]] bool wet(float x, float z, float far) const noexcept;
    [[nodiscard]] float ground(float x, float z) const noexcept;
    [[nodiscard]] float crusted(float x, float z) const noexcept;              // 0..1, where the floor has a white crust
    struct Joint { float far{9}, deep{}; };                                    // metres to the nearest crack of the worn floor, and how deep that one is
    [[nodiscard]] Joint joint(float x, float z) const noexcept;
    [[nodiscard]] float lichen(float x, float z) const noexcept;               // 0..1, pale patches on a worn floor
    [[nodiscard]] float mounds(float x, float z) const noexcept;               // height of the soft lumps of that crust, metres
    struct Bed { float out{}, tone{}, gap{}; };                                // a layer of the rock: how far it stands back, its shade, 1 in the joint below it
    [[nodiscard]] Bed bed(Float3 p) const noexcept;
    [[nodiscard]] float bulge(Float3 p, float k, bool high) const noexcept;     // how far the wall of a room stands back there
    [[nodiscard]] Float3 up(float x, float z) const noexcept;                  // across the floor
    [[nodiscard]] Float3 skin(float turn, float k, bool high) const noexcept;  // the rock of a room as it is drawn; k 0 in the middle, 1 at the rim
    void encrust();                                                            // clouds, fringes, grapes, fingers, crusts
    [[nodiscard]] bool rock(Float3 p) const noexcept;
    [[nodiscard]] float top_under(const Piece& p, Float3 at) const noexcept;   // height at which something that falls from there meets it; far below: never
    [[nodiscard]] Float3 on(const Piece& p, float u, float v) const noexcept;  // the surface of a piece; u round it, v from its root to its end
    [[nodiscard]] float reach(const Piece& p, float turn, float y) const noexcept; // radius `y` metres from the root
    [[nodiscard]] Float3 paint(Float3 p, float own, float fresh) const noexcept;
    [[nodiscard]] Float3 bare(Float3 p) const noexcept;                        // colour of floor and roof
    [[nodiscard]] Float3 ground_color(Float3 p) const noexcept;
    [[nodiscard]] Float3 fold(const Sheet& s, float u, float v) const noexcept;
    [[nodiscard]] Float3 apron(const Apron& q, float u, float v, float* groove = nullptr) const noexcept; // u along the wall, v from its top to its end
    void place();
    float finest_{};
    void draw_piece(Builder& to, const Piece& p, int level, const Light& light) const;
    void draw_sheet(Builder& to, const Sheet& s, int level, const Light& light) const;
    [[nodiscard]] float step(int level) const noexcept { return std::max(finest_, film_ ? 0.008F : 0.018F) * std::array<float, 4>{1, 2.0F, 5.0F, 13.0F}[static_cast<std::size_t>(level)] * (room_ == 'r' ? 1.35F : 1.0F); }
};
[[nodiscard]] std::vector<std::string> cave_names();
[[nodiscard]] inline bool falls_down(char form) { return form == 'h' || form == 's' || form == 'g' || form == 'm'; }
template <class Take> bool take_drip_dials(Cave::DripDials& d, float wet, const Take& take) { // `take(name, value, low, high)`
    const bool ok = take("drips", d.share, 0.0F, 1.0F) && take("drip_rate", d.rate, 0.05F, 20.0F) && take("drop_size", d.size, 0.3F, 3.0F) && take("splash", d.splash, 0.0F, 2.0F);
    if (d.share < 0.0F) d.share = std::clamp(0.85F * (wet - 0.12F), 0.0F, 1.0F); return ok;
}
} // namespace dve::vegetation
