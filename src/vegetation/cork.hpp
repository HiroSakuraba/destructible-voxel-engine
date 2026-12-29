#pragma once
// Cork oaks. Their bark is not a relief on a trunk but a solid of its own: a thick coat of cork round the wood, with
// fissures that run in under its plates, hollows, and an edge where people have cut it off and left the inner bark bare.
#include "bush.hpp"
#include "skin.hpp"

namespace dve::vegetation {
enum : std::uint32_t { kCork = kBushSkins, kInnerBark, kCorkCut, kCorkSkins };

struct CorkDials {
    float strip{}, foot{0.10F}, age{};                    // metres of trunk without cork, the cork left at its foot; age: 0 just stripped, 1 years ago
    float thick{0.050F}, trunk{0.22F};                    // metres of cork on the trunk; radius of its wood
    float furrows{1}, layers{1}, holes{1}, holeSize{1};   // of the outer bark
    float ragged{1}, overhang{1};                         // of the cut; overhang: how far its outer edge stands higher than the inner one, below 0 it hangs down
    float pits{1}, cracks{1}, stains{1}, flakes{1}, muscle{1}; // of the bared bark
    float lichen{0.5F}, silver{0.5F};                     // silver: old cork bleaches from brown to grey
    Float3 cork{}, deep{}, cut{}, inner{}, aged{}; // aged: what the inner bark turns into
    bool ownInner{};
    [[nodiscard]] bool take(std::map<std::string, std::string>& settings, std::string* error);
};

class CorkTree {
public:
    CorkTree(const CorkDials& dials, std::uint32_t seed, bool film) : d(dials), salt_(seed % 65521U + 5U), film_(film) {}
    void carve(std::vector<Wood>& wood);                  // takes the thick wood out of the skeleton and leaves its thin ends; the first limb is the trunk
    void build(Builder& b, int level) const;
    [[nodiscard]] PlantInside inside(Float3 p) const;
    [[nodiscard]] static std::vector<PlantMaterial> coats(const CorkDials& d, bool film, std::uint32_t texels, std::uint32_t seed); // cork, inner bark, cut

private:
    static constexpr float kThin = 0.024F, kCell = 0.16F, kFar = 0.24F; // wood below this radius is no solid
    struct Grain { float thick{}, phase{}, plates{}, seam{}, dent{}, crack{}; };
    struct Hollow { float a{}, s{}, e{}, wide{}, tall{}, deep{}, tilt{}; };
    struct Cut { float top{}, slope{}, loose{}, foot{}, stain{}; };
    struct Limb { std::vector<Float3> at, x, z; std::vector<float> s; float r0{}, r1{}, length{}, rounds{1}, bin{1}; std::uint32_t salt{}; int nu{}, nv{}, bu{}, bv{}; std::vector<Grain> map; std::vector<std::vector<Hollow>> bins; std::vector<Cut> edge; };
    struct Piece { std::uint32_t limb{}, piece{}; };
    struct Spot { int limb{-1}; float e{1.0e9F}, s{}, r{1}, a{}; };   // e: metres outside the wood of that limb; s: along it; a: round it
    struct Layers { float inner{1.0e9F}, cork{1.0e9F}, cut{-1.0e9F}, outer{1.0e9F}, hole{-1.0F}, e{}, usual{1}, thick{}, dent{}, crack{}, seam{}; Cut edge; Spot at; };
    [[nodiscard]] float thickness(float r) const noexcept;
    void grain(Limb& l, bool trunk) const;
    [[nodiscard]] Grain grain_at(const Limb& l, float a, float s) const noexcept;
    [[nodiscard]] Cut cut_at(float a) const noexcept;
    [[nodiscard]] Spot on(std::uint32_t k, std::uint32_t i, Float3 p) const noexcept;
    [[nodiscard]] Spot on_limb(std::uint32_t k, Float3 p) const noexcept;
    [[nodiscard]] Layers layers(Float3 p, float h) const noexcept; // h: what is smaller than that is left out
    [[nodiscard]] float field(Float3 p, float h) const noexcept { const Layers l = layers(p, h); return std::min(l.inner, l.cork); }
    [[nodiscard]] Float3 color(Float3 p, Float3 n, const Layers& l, int skin) const noexcept;
    void part(Builder& b, Float3 low, Float3 high, float h) const;

    CorkDials d; std::uint32_t salt_{}; bool film_{}; std::vector<Limb> limbs_; Float3 low_{}, high_{}; int nx_{}, ny_{}, nz_{}; std::vector<std::uint32_t> starts_; std::vector<Piece> pieces_;
};
[[nodiscard]] const std::vector<BushKind>& cork_oaks();
} // namespace dve::vegetation
