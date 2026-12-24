#pragma once
// Cave formations: what dripping water leaves behind. Icicles, straws, folded sheets, tiered posts, columns, bells of
// flowstone, popcorn, flat shelves at an old water line, salt and gypsum; alone, or together in a chamber.
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "open_light.hpp"

namespace dve::vegetation {
class Cave {
public:
    [[nodiscard]] bool grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error);
    [[nodiscard]] std::vector<PlantMaterial> materials(std::uint32_t size) const; // rock, flowstone, thin sheets, knobs, crystals
    [[nodiscard]] static std::shared_ptr<const PlantCrystals> water(const std::shared_ptr<const Cave>& cave); // null without pools
    void build(Builder& b, int level) const;
    [[nodiscard]] PlantInside inside(Float3 p) const;
    struct Dials {
        float size{1}, width{3}, tall{2}, deep{2}, hill{0};
        float straws{}, icicles{}, stalactites{}, draperies{}, stalagmites{}, columns{}, flowstone{}, popcorn{}, shelves{}, blades{};
        float pools{}, poolSize{1}, poolDepth{0.35F}, murk{0.1F}, ripples{0.2F}; Float3 water{};
        float wall{0}, length{1}, thick{1}, tiers{1}, flutes{1}, knobs{0.3F}, rough{1}, wet{0.6F}, stain{0.4F}, white{0.3F}, glow{0.6F};
        Float3 calcite{}, calcite2{}, rust{}, rock{}, rock2{};
    };
private:
    // h hanging, s straw, t tiered post, d smooth dome, c rough cone, k candle, C column, b body of flowstone, p shelf on a stem, g gypsum
    struct Piece { char form{}; Float3 at; float l{}, r{}; std::uint32_t code{}; float flat{1}, turn{}; int flutes{}; std::vector<float> steps; };
    struct Sheet { Float3 at; float turn{}, wide{}, drop{}; std::uint32_t code{}; float folds{}; };
    struct Blade { Float3 at, way, side; float l{}, w{}; std::uint32_t code{}; };
    struct Mound { float x{}, z{}, r{}, h{}; }; // where the roof swells towards what hangs from it
    struct Knob { Float3 at; float r{}; std::uint32_t code{}; };
    struct Pool { float x{}, z{}, rx{}, rz{}; std::uint32_t code{}; };
    std::vector<Pool> pools_;
    Dials d_; char room_{}; bool film_{}; std::uint32_t salt_{}; std::vector<Piece> pieces_; std::vector<Sheet> sheets_; std::vector<Blade> blades_; std::vector<Knob> knobs_; std::vector<Mound> mounds_; std::shared_ptr<const OpenLight> light_;
    [[nodiscard]] float round(float x, float z) const noexcept;                // 0 in the middle, 1 where floor and ceiling meet
    [[nodiscard]] float ceiling(float x, float z) const noexcept;
    [[nodiscard]] float shore(const Pool& p, float x, float z) const noexcept; // below 1 in the water
    [[nodiscard]] float level() const noexcept { return d_.poolDepth + 0.10F; } // of the water
    [[nodiscard]] bool wet(float x, float z, float far) const noexcept;
    [[nodiscard]] float ground(float x, float z) const noexcept;
    [[nodiscard]] bool rock(Float3 p) const noexcept;
    [[nodiscard]] bool grown(Float3 p) const noexcept;                         // in one of the pieces
    [[nodiscard]] Float3 on(const Piece& p, float u, float v) const noexcept;  // the surface of a piece; u round it, v from its root to its end
    [[nodiscard]] float reach(const Piece& p, float turn, float y) const noexcept; // radius `y` metres from the root
    [[nodiscard]] Float3 paint(Float3 p, float own, float fresh) const noexcept;
    [[nodiscard]] Float3 bare(Float3 p) const noexcept;                        // colour of floor and roof
    [[nodiscard]] Float3 fold(const Sheet& s, float u, float v) const noexcept;
    void place();
};
[[nodiscard]] std::vector<std::string> cave_names();
} // namespace dve::vegetation
