#pragma once
// Veins and pockets in a rock face: a coarse vein that swells and pinches, thin quartz veins beside it, and where the
// vein is widest an open pocket whose walls are covered with crystals.
#include "plant_builder.hpp"

namespace dve::vegetation {
struct PocketDials {
    float size{0}, x{0.06F}, y{0.42F}, dip{28}, width{0.17F}, veins{2}, thin{0.012F}; // pocket and widths in metres; place as a share of the face
    float crystals{1}, crystalSize{1}, blocks{1}, smoke{0.7F}, clear{0.65F}, damage{0.35F}, clay{0.45F};
    Float3 feldspar{hex(0xE9DACB)}, quartz{};
    bool tinted{};
    std::string lining{"feldspar"}; // what covers the walls: feldspar with quartz between, quartz or calcite alone, as in a geode
    float scattered{0}, stain{0.4F}, rind{0.035F}; // crystals half buried in the outer face; rust on crystals; pale band round a geode, metres
};
struct Crowd { // what stands where, by cubes of space
    struct Taken { Float3 at; float r; }; std::map<std::array<int, 3>, std::vector<Taken>> cells; float largest{0.01F}; static constexpr float kCell = 0.04F;
    [[nodiscard]] static int cell(float x) { return floor_int(x / kCell); }
    void add(Float3 at, float r) { cells[{cell(at.x), cell(at.y), cell(at.z)}].push_back({at, r}); largest = std::max(largest, r); }
    [[nodiscard]] bool room(Float3 at, float r, float share) const {
        const float far = share * (r + largest); for (int z = cell(at.z - far); z <= cell(at.z + far); ++z) for (int y = cell(at.y - far); y <= cell(at.y + far); ++y) for (int x = cell(at.x - far); x <= cell(at.x + far); ++x) if (const auto it = cells.find({x, y, z}); it != cells.end()) for (const Taken& t : it->second) if (length3(t.at - at) < share * (t.r + r)) return false;
        return true;
    }
};
struct Prism { Float3 at, axis; float w{}, l{}; std::uint32_t code{}; int kind{}; }; // a crystal, `at` its middle. 0 quartz, 1 dog-tooth calcite, 2 fluorite cube, 3 white needle, 4 sheet of mica
// The clear crystals as one scene; `unit`: metres of the scene's own scale, about the length of a large crystal.
[[nodiscard]] std::shared_ptr<const PlantCrystals> crystal_scene(const std::vector<Prism>& prisms, const PocketDials& look, std::uint32_t salt, float unit);
class Pocket {
public:
    struct Block { Float3 at, x, y, z; float w{}, t{}, l{}; std::uint32_t code{}; bool fallen{}; }; // a feldspar crystal
    using Prism = vegetation::Prism;
    using Solid = std::function<bool(Float3)>;

    Pocket(const PocketDials& d, float width, float height, std::uint32_t salt, const Solid& solid);
    // Metres to the wall of the pocket, below 0 in the open; to the edge of a vein, below 0 inside it.
    [[nodiscard]] float hollow(Float3 p) const noexcept;
    [[nodiscard]] float coarse(Float3 p) const noexcept;
    [[nodiscard]] float thin(Float3 p) const noexcept;
    [[nodiscard]] float rind(Float3 p) const noexcept;          // below 0 in the pale band
    [[nodiscard]] float pale(Float3 p) const noexcept { return std::min(thin(p), rind(p)); }
    [[nodiscard]] int rock(Float3 p) const noexcept { return coarse(p) < 0.0F ? 1 : pale(p) < 0.0F ? 2 : 0; }
    [[nodiscard]] bool near(Float3 p, float r) const noexcept { return coarse(p) < r || pale(p) < r || hollow(p) < r; }
    [[nodiscard]] bool open() const noexcept { return d_.size > 0.0F; }
    [[nodiscard]] Float3 wall(float u, float v) const noexcept; // a point on the pocket's wall; u round it, v from the back to the front
    void fill(const Solid& solid);
    [[nodiscard]] bool geode() const noexcept { return d_.lining != "feldspar"; }
    [[nodiscard]] Float3 middle() const noexcept { return Q_; }
    [[nodiscard]] float floor() const noexcept;                 // height below which clay lies
    [[nodiscard]] const PocketDials& dials() const noexcept { return d_; }
    [[nodiscard]] const std::vector<Block>& blocks() const noexcept { return blocks_; }
    [[nodiscard]] const std::vector<Prism>& prisms() const noexcept { return prisms_; }
    [[nodiscard]] std::shared_ptr<const PlantCrystals> crystals() const; // the quartz, for the renderer that looks into it
    [[nodiscard]] std::vector<PlantMaterial> materials(std::uint32_t size) const; // coarse vein, quartz vein, skin of feldspar
    static constexpr float kVeinTile = 1.6F, kSkinTile = 0.4F;
private:
    void scatter(const Solid& solid, Rolls& r);
    PocketDials d_; std::uint32_t salt_{}; float width_{}; Float3 Q_{}, A_{}, B_{}, C_{}, R_{}; float height_{};
    std::vector<Block> blocks_; std::vector<Prism> prisms_;
};
[[nodiscard]] PlantMaterial quartz_vein_material(std::uint32_t size, std::uint32_t salt); // milky, broken into glassy steps; half as bright as it should look
[[nodiscard]] bool take_pocket(std::map<std::string, std::string>& settings, PocketDials& d, std::string* error);
} // namespace dve::vegetation
