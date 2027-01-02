#pragma once
// Rock faces: beds and joints cut the rock into blocks, some have fallen out, water has run down what is left.
#include <unordered_map>

#include "cutting.hpp"
#include "granite.hpp"
#include "lode.hpp"

namespace dve::vegetation {
class Cliff {
public:
    Cliff(); ~Cliff(); Cliff(const Cliff&) = delete; Cliff& operator=(const Cliff&) = delete;
    // Settings that are used are removed.
    [[nodiscard]] bool grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error);
    [[nodiscard]] std::vector<PlantMaterial> materials(std::uint32_t size) const; // broken faces, bedding planes, thin beds; with veins also those and the skin of feldspar
    void build(Builder& b, int level) const;
    [[nodiscard]] PlantInside inside(Float3 p) const;
    [[nodiscard]] Float3 bare(Float3 p) const; // the rock without its ores
    [[nodiscard]] std::shared_ptr<const PlantCrystals> crystals() const;
    // As the rock of a cave. `walls`: metres to the smooth wall, below 0 in rock. Takes `rock` and every setting that starts with `rock_`.
    using Walls = std::function<float(Float3)>;
    [[nodiscard]] bool fill(std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, Float3 low, Float3 high, float finest, const Walls& walls, std::string* error);
    [[nodiscard]] float body(Float3 p, float wall) const noexcept;   // metres to the blocks that still stand
    struct Face { Float3 color; Float3 at; Float3 n; bool thin{}, bedding{}; }; // `at`, `n` in the frame of the beds, for the maps
    [[nodiscard]] Face face_at(Float3 p, Float3 n) const noexcept;
    [[nodiscard]] float worn() const noexcept { return worn_; }
    struct Dials {
        float width{7}, height{4}, dip{0}, face{90}, bed{0.35F}, softBed{0.03F}, soft{0.3F}, joint{0.55F}, joint2{0.45F}, loose{0.5F}, skew{0}, follow{0.75F};
        float ragged{0.35F}, recess{0.12F}, missing{0.35F}, lean{0.12F}, fold{0}, foldLength{2}, foldSharp{0}, arc{0};
        float edge{0.012F}, rough{0.012F}, gap{0.004F}, rust{0.4F}, tarnish{0}, streaks{0.3F}, white{0.4F}, algae{0.2F}, fresh{0.2F}, rubble{60}, grit{0};
        Float3 hard{}, hard2{}, softer{}, rusty{}, tint{};
        bool columns{}, polished{}, grainy{};
    };
    [[nodiscard]] const Dials& dials() const noexcept { return d_; }
private:
    struct Bed { float low{}, high{}; bool soft{}; float tone{}, stick{}; std::uint32_t code{}, mate{}; }; // beds with one mate share the joints that face the wall
    struct Cell { int l{}, i{}, k{}; };
    struct Plane { Float3 n; float h{}; char kind{}; float open{1}; };          // n.p <= h; 'b' along the bedding, 'j' a joint
    struct Block { Cell cell; Float3 middle; std::vector<Plane> sides; };
    struct Skin { int part{-1}; float edge{-1}, uv{1}; bool shade{}, cut{}; }; // of a mesh: its material, rounding, size of its map; lit by the sky it sees; cut by veins and pockets
    struct Bit { Float3 at; float size{}; Float3 x, y, z; std::uint32_t code{}; bool soft{}; };
    std::unique_ptr<Pocket> pocket_; std::unique_ptr<Lode> lode_; Dials d_; bool film_{}; std::uint32_t salt_{}; Float3 A_{}, N_{}, C_{}; std::vector<Bed> beds_; std::vector<Block> blocks_; std::unordered_map<std::uint64_t, std::uint32_t> standing_; std::vector<Bit> bits_; float keep_{}, bedsLow_{}, columnBase_{};
    [[nodiscard]] float bend(float a) const noexcept;
    [[nodiscard]] Float3 place(Float3 q) const noexcept;
    [[nodiscard]] Float3 back(Float3 p) const noexcept;
    [[nodiscard]] float roll(Cell c, std::uint32_t n) const noexcept { return chance(static_cast<std::uint32_t>(c.l + 4096) * 73856093U ^ static_cast<std::uint32_t>(c.i + 4096) * 19349663U ^ static_cast<std::uint32_t>(c.k + 4096) * 83492791U ^ (salt_ + n) * 2654435761U); }
    [[nodiscard]] bool through(const Bed& b) const noexcept { return !b.soft && (d_.bed > 0.36F || chance(b.code + 3U) < 0.3F); } // the joints run on through its neighbours
    [[nodiscard]] float spacing(const Bed& b, bool second) const noexcept;
    [[nodiscard]] float cut(const Bed& b, int i, bool second) const noexcept;
    [[nodiscard]] float open(const Bed& b, int i, bool second) const noexcept; // how far a joint gapes: most are tight
    [[nodiscard]] Float3 wander(Float3 q) const noexcept;
    [[nodiscard]] std::array<float, 2> site(int i, int k) const noexcept;
    [[nodiscard]] float drum(int i, int k, int l) const noexcept;
    [[nodiscard]] Cell cell_at(Float3 q) const noexcept;
    [[nodiscard]] Float3 middle(Cell c) const noexcept;
    [[nodiscard]] float front(float x, float y) const noexcept;
    [[nodiscard]] float top(float x) const noexcept;
    [[nodiscard]] bool stands(Cell c, Float3 worldMiddle) const noexcept;
    [[nodiscard]] static std::uint64_t key(Cell c) noexcept { return static_cast<std::uint64_t>(static_cast<std::uint32_t>(c.l + 65536)) << 40U | static_cast<std::uint64_t>(static_cast<std::uint32_t>(c.i + 65536)) << 20U | static_cast<std::uint32_t>(c.k + 65536); }
    [[nodiscard]] bool deep(Float3 p) const noexcept { return p.z < front(p.x, p.y) - keep_ - d_.recess - 0.4F && p.y < top(p.x); }
    [[nodiscard]] bool solid(Float3 p) const noexcept;
    [[nodiscard]] std::vector<Plane> planes(Cell c) const;
    [[nodiscard]] Float3 paint(Float3 p, Float3 n, Cell c, char kind, bool soft, float tone, float edge) const noexcept;
    // Clang rejects `Skin skin = {}` here: nested-class default member initializers
    // are not usable in a default argument inside the enclosing class definition.
    template <class Place, class Tint> void mesh(Builder& b, const std::vector<Plane>& sides, Float3 middle, bool soft, float step, float rough, std::uint32_t code, const Place& place, const Tint& tint, bool cull, int rays, Skin skin = Skin{-1, -1.0F, 1.0F, false, false}) const;
    [[nodiscard]] std::uint32_t vein_part() const noexcept { return pocket_ ? 6U : 3U; }
    [[nodiscard]] float sky(Float3 p, Float3 n, int rays) const;
    void line(Builder& b, float step, int rays) const; // the wall of the pocket
    void raise(Builder& b, const Three& t, std::uint32_t vein, float fine) const; // a piece of vein, broken rough
    void ores();
    [[nodiscard]] bool start(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, float& blocks, std::string* error); // dials and salt
    void turn_frame();
    void lay_beds(Float3 low, Float3 high, Rolls& r);
    [[nodiscard]] bool kept(Cell c) const noexcept;                 // of the rock of a cave
    std::unique_ptr<class Wall> wall_; // a great face instead of blocks
    // Granite, gneiss and quartz: `stone_` colours the points, `grains_` draws the crystals of the map
    std::shared_ptr<const Granite> stone_, grains_; Float3 stoneMiddle_{}; bool rusted_{}; std::array<std::string, 2> colored_{}; // colours of the rock that the user asked for
    [[nodiscard]] bool take_stone(const std::string& name, std::map<std::string, std::string>& settings, std::uint32_t seed, float metres, Float3 middle, std::string* error);
    std::vector<std::uint64_t> kept_; float worn_{}, margin_{}, reach_{};
};
[[nodiscard]] std::vector<std::string> cliff_names();
} // namespace dve::vegetation
