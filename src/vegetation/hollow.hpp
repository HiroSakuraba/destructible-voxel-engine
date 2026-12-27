#pragma once
// Caves as places: mouths and overhangs in a limestone cliff, a view out from inside, a hall with a stream, a lava
// tube whose roof has fallen in, and a room crossed by giant selenite beams.
//
// The rock is one field: metres to the nearest surface, below 0 inside. Water, frost and falling blocks each change
// that field; the polygons follow its zero, voxels ask it what is solid, and light is gathered by walking through it.
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "cave.hpp"
#include "cliff.hpp"
#include "rock.hpp"

namespace dve::vegetation {
struct HollowStyle;

// Light that reaches a place through the openings, straight or by way of the walls. Made from a coarse grid of the field.
class RoomLight {
public:
    using Field = std::function<float(Float3)>;
    RoomLight(Float3 low, Float3 high, float cell, const Field& field, float glow, float walls, const std::function<float(Float3, Float3)>& shining = {}); // shining: light that a wall gives of itself
    struct Seen { float open{}, all{}, above{}; Float3 way{}; float part{}; }; // straight from the sky; with what the walls pass on; how much of the sky overhead is free
    [[nodiscard]] Seen at(Float3 p, Float3 n, int rays) const;
    [[nodiscard]] Seen on_wall(Float3 p, Float3 n) const; // the same for a point on the rock, quickly
    // Walks from `from` until it meets rock; false: it leaves
    [[nodiscard]] bool meet(Float3 from, Float3 way, Float3& hit) const;
    [[nodiscard]] Float3 slope(Float3 p) const noexcept; // away from the rock, without its fine shape
private:
    [[nodiscard]] float field(Float3 p) const noexcept;
    [[nodiscard]] std::size_t id(Float3 p) const noexcept;
    [[nodiscard]] std::size_t cell_of(Float3 p) const noexcept;
    [[nodiscard]] std::size_t find_cell(Float3 p) const noexcept;
    Float3 low_{}; float g_{1}; int nx_{}, ny_{}, nz_{}; std::vector<float> far_, wall_; std::vector<std::int32_t> near_, spot_; struct Spot { Float3 n; Seen seen; }; std::vector<Spot> spots_;
};

class Hollow {
public:
    struct Dials {
        float size{1}, width{}, tall{}, deep{}, cliff{}, hill{}, sill{}, lean{}, holes{}, doors{}, rift{}, skylight{}, bend{}, heap{};
        float rough{1}, smooth{}, ledges{}, pits{}, ribs{}, bands{}, scallops{}, fringe{}, clumps{}, clumpSize{1}, boulders{}, rubble{}, rubbleSize{1};
        float streaks{}, white{}, stain{}, soot{}, dust{}, crusts{}, wet{}, glow{1}, stream{}, murk{0.25F}, ripples{0.3F}, solid{0.5F}, detail{1};
        float beams{}, beamSize{1}, blades{}, bladeSize{1}, milk{0.5F}, notches{0.4F}, spread{1};
        Float3 rock{}, rock2{}, inner{}, inner2{}, streak{}, dirt{}, crust{}, water{}, crystal{};
        float straws{}, stalactites{}, stalagmites{}, columns{}, draperies{}, dripSize{1}; Float3 drip{}, drip2{}; // what water has left
        Cave::DripDials drops;
        float crack{}, exit{1}, roof{3}, thin{}, cups{}, cupSize{1}, sag{}, bubbles{}, ash{}, cracks{}, scratches{}, fractures{}, inclusions{}, frosted{}, snow{}, frozen{}, chunks{}, clear{}; Float3 ice{}; // glaciers
    };
    [[nodiscard]] bool grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error);
    [[nodiscard]] std::vector<PlantMaterial> materials(std::uint32_t size); // weathered rock, sheltered rock, floor, clumps, then what other makers bring; call it before `build`
    [[nodiscard]] std::vector<PlantMaterial> own_materials(std::uint32_t size) const;
    [[nodiscard]] std::vector<PlantMaterial> ice_materials(std::uint32_t size) const;
    [[nodiscard]] std::shared_ptr<const PlantCrystals> clear(const std::shared_ptr<const Hollow>& self) const; // stream or selenite; null: none
    void build(Builder& b, int level) const;
    [[nodiscard]] PlantInside inside(Float3 p) const;
    [[nodiscard]] float damp() const noexcept { return d_.wet; }
    [[nodiscard]] std::vector<PlantDrip> drips() const;     // in the metres of the plant
    [[nodiscard]] PlantLit light(Float3 p, Float3 n) const; // for voxels, what `build` writes into its points
    [[nodiscard]] float sunk() const noexcept { return d_.clear > 0.0F && d_.stream > 0.0F ? 0.4F * (1.0F + d_.stream) : 0.0F; } // the bed of a pool in ice lies below the ground
    [[nodiscard]] bool icy() const noexcept { return d_.clear > 0.0F; }
    static constexpr float kPaint = 2.0F, kBedPaint = 1.0F / 0.30F; // how much the points brighten the maps of the makers
private:
    struct Void { Float3 c, r; float turn{}; };                                   // a rounded hole
    struct Finger { Float3 at; float l{}, r{}; std::uint32_t code{}; };           // of the fringe at the lip
    struct Stone { Float3 at, r; float turn{}; std::uint32_t code{}; std::vector<std::array<float, 4>> planes; Float3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1}; };
    struct Clump { Float3 at, way; float r{}; std::uint32_t code{}; };
    struct Beam { Float3 at, axis, side; float l{}, w{}, t{}; std::uint32_t code{}; bool blade{}, lump{}; }; // `at` its middle
    struct Place { float air{}, face{}, hole{}; };                                // metres to rock; to the old face of the cliff; to the hole, below 0 in it

    [[nodiscard]] bool cliff() const noexcept;                                    // seen from outside too
    [[nodiscard]] Place place(Float3 p) const noexcept;
    [[nodiscard]] float air(Float3 p) const noexcept { return place(p).air; }
    [[nodiscard]] float face(Float3 p) const noexcept;
    [[nodiscard]] float weathered(Float3 p) const noexcept;                       // how far the outer skin stands out
    [[nodiscard]] float worn(Float3 p) const noexcept;                            // the same for walls inside
    [[nodiscard]] float hole(Float3 p) const noexcept;
    [[nodiscard]] float ground(float x, float z) const noexcept;
    [[nodiscard]] float middle(float z) const noexcept;                           // of a tube or a stream
    [[nodiscard]] Float3 slope(Float3 p, float e) const noexcept;
    [[nodiscard]] bool throw_ray(Rolls& r, Float3 from, Float3 way, Float3& hit, Float3& normal) const;
    [[nodiscard]] float reach(const Stone& s, Float3 way) const noexcept;
    void drop_stones(Rolls& r); void hang_fringe(Rolls& r); void grow_beams(Rolls& r);
    // What other makers bring along. Their metres are those of the maps: `scale_` of them make one unit.
    std::shared_ptr<Cliff> rock_; std::shared_ptr<Lode> lode_; std::shared_ptr<Pocket> pocket_; std::shared_ptr<Cave> drip_; std::vector<std::shared_ptr<Rock>> kinds_; float scale_{1}, kindRadius_{0.35F}; Float3 lodeAt_{}, pocketAt_{}; std::uint32_t lodePart_{}, dripPart_{}, kindPart_{};
    struct Shell; mutable std::shared_ptr<const Shell> first_; // the finest skin, when ore had to look for its place on it
    [[nodiscard]] bool bring(std::map<std::string, std::string>& own, std::map<std::string, std::string>& settings, std::uint32_t seed, std::string* error); // rock, ore, pocket, stones
    void drip(Rolls& r);
    void find_ore();
    [[nodiscard]] float step(int level) const noexcept;
    [[nodiscard]] float smooth(Float3 p, float hole, float& face_) const noexcept;
    [[nodiscard]] float rocky(Float3 p, float wall) const noexcept;
    [[nodiscard]] Float3 in_lode(Float3 p) const noexcept { return p * scale_ - lodeAt_; }
    [[nodiscard]] Float3 in_pocket(Float3 p) const noexcept { return p * scale_ - pocketAt_; }
    struct Paint { Float3 color; bool sheltered{}; float ice{}; std::uint32_t part{}; Float3 at{}, turned{}; }; // ice: how clear, 0 for all that is not ice or snow; its colour is that of the light that comes through
    [[nodiscard]] Paint paint_ice(Float3 p, Float3 n, float open) const noexcept;
    [[nodiscard]] float ice_hole(Float3 p, Float3 q) const noexcept;
    [[nodiscard]] float ice_worn(Float3 p) const noexcept;
    [[nodiscard]] Float3 bent_ice(Float3 p) const noexcept;
    [[nodiscard]] float rims(Float3 p) const noexcept;
    [[nodiscard]] float front(float x, float y) const noexcept;
    [[nodiscard]] float frost(float x, float z) const noexcept;
    [[nodiscard]] float over(Float3 p, Float3 n) const noexcept;
    [[nodiscard]] static std::uint32_t ice_code(float shade, float clear, const RoomLight::Seen& s) noexcept;
    [[nodiscard]] Paint paint(Float3 p, Float3 n, Float3 wide, float above, float all) const noexcept;
    [[nodiscard]] Paint paint_lava(Float3 p, Float3 n, float all, bool loose) const noexcept;
    [[nodiscard]] float lanes(Float3 p, Float3 n, float wide, std::uint32_t salt) const noexcept; // 0..1, bands that follow falling water

    const HollowStyle* style_{}; Dials d_; bool film_{}; std::uint32_t salt_{}; float unit_{1}; // metres of one unit of the field
    Float3 low_{}, high_{}; std::vector<Void> voids_; std::vector<Finger> fringe_; std::vector<Stone> stones_; std::vector<Clump> clumps_; std::vector<Beam> beams_;
    Float3 fringeLow_{}, fringeHigh_{}; std::shared_ptr<const RoomLight> light_;
};
[[nodiscard]] std::vector<std::string> hollow_names();
[[nodiscard]] bool is_hollow(const std::string& name);
} // namespace dve::vegetation
