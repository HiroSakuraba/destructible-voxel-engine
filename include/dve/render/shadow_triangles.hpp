#pragma once
// The exact triangles of everything that casts a shadow, with the holes of leaves, and rays through them. Baked, stencil
// and ray-traced shadows all start from these.
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "dve/types.hpp"

namespace dve::render {

struct ShadowPicture { std::uint32_t width{}, height{}; std::vector<std::uint8_t> cover; [[nodiscard]] bool solid(float u, float v) const noexcept; };  // cover: 128 and above is there
struct ShadowShape {
    std::vector<Float3> corners;
    std::vector<std::uint32_t> indices;              // three to a triangle
    std::vector<std::array<float, 2>> uvs;           // one for each corner; empty: nothing has holes
    std::vector<std::uint8_t> cut;                   // one for each triangle: 0 whole, otherwise 1 + its picture; empty: all whole
    std::vector<ShadowPicture> pictures;
    bool thin{};                                     // leaves and blades: seen from both sides, no inside
    // Worked out by finish_shadow_shape
    struct Node { Float3 low{}; std::uint32_t first{}; Float3 high{}; std::uint32_t count{}; };  // count 0: its halves are first and first + 1
    struct Side { Float3 a{}, u{}, v{}; std::uint32_t which{}; };
    std::vector<Node> nodes; std::vector<Side> sides;
    Float3 low{}, high{}; std::uint64_t stamp{};     // stamp: of all it holds, the same in every run
    std::uint64_t layout{};                          // of something that bends: what all its poses have in common, 0 for others
    [[nodiscard]] std::size_t triangles() const noexcept { return indices.size() / 3U; }
};
// Bounds, stamp and tree. False when an index points nowhere or nothing is left.
[[nodiscard]] bool finish_shadow_shape(ShadowShape& shape);
// The same for a shape that bends: its stamp depends on nothing but the pose, not on which pose came first.
[[nodiscard]] bool finish_bending_shape(ShadowShape& shape);
// After its corners have been moved: bounds, stamp and the boxes of the tree. The tree keeps its form.
[[nodiscard]] bool bend_shadow_shape(ShadowShape& shape);

struct ShadowThing {
    std::shared_ptr<const ShadowShape> shape;
    std::array<float, 12> toWorld{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};  // rows
    bool still{true}, casts{true}, receives{true}, dissolves{};   // dissolves: solid, and drawn at two levels of detail at once where one gives way to the next; receives: large and solid enough to have shade of its own baked
};
struct ShadowHit { float distance{}; bool inside{}; std::uint32_t thing{}, triangle{}; };  // inside: the back of something solid

class ShadowTriangles {
public:
    explicit ShadowTriangles(std::vector<ShadowThing> things = {});
    [[nodiscard]] const std::vector<ShadowThing>& things() const noexcept { return things_; }
    [[nodiscard]] bool blocked(Float3 from, Float3 direction, float reach) const noexcept;
    [[nodiscard]] bool first(Float3 from, Float3 direction, float reach, ShadowHit& hit) const noexcept;
    Float3 low{}, high{};
private:
    template <bool Any> bool trace(Float3 from, Float3 direction, float reach, ShadowHit& hit) const noexcept;
    std::vector<ShadowThing> things_;
    std::vector<std::array<float, 12>> inverse_;
    std::vector<ShadowShape::Node> nodes_; std::vector<std::uint32_t> order_;
};

} // namespace dve::render
