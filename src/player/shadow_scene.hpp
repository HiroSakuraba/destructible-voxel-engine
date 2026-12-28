#pragma once
// Finds what is in the scene for baked, stencil and ray-traced shadows: exact triangles with the holes of leaves, of
// polygons, of voxels as the polygons they are drawn with, and of plants. What stays the same is kept from frame to frame.
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

#include "dve/player/player_renderer.hpp"
#include "dve/render/live_environment_renderer.hpp"
#include "dve/render/shadow_triangles.hpp"

namespace dve::player {

// Plants as finely as the camera draws them, so that no shadow falls on a shape that is not to be seen
struct ShadowLook { Float3 camera{}; float pixelsPerMeter{}; float leastPixels{}; }; // things smaller than that on the screen are left out

class ShadowScene {
public:
    // `most`: finer levels of a plant than that many triangles are not taken. Call it once in a frame.
    [[nodiscard]] std::vector<render::ShadowThing> gather(const PlayerRenderView& view, std::span<const render::LivePolygonDraw> draws, std::size_t most, const ShadowLook* look = nullptr);
    // Has it stood there for a while?
    [[nodiscard]] bool still(const render::LivePolygonDraw& draw) const;
private:
    struct Parts { std::shared_ptr<const render::ShadowShape> solid, leaves; std::uint64_t used{}; };
    [[nodiscard]] static std::uint64_t place_key(const render::LivePolygonDraw& draw) noexcept;
    struct Seen { std::uint64_t since{}, last{}; };
    // Something that bends keeps its triangles, holes and trees. Shapes nobody holds any more take the next pose.
    struct Bending { struct Part { std::vector<std::uint32_t> from; std::vector<std::shared_ptr<render::ShadowShape>> poses; }; Part solid, leaves; std::uint64_t used{}; };
    [[nodiscard]] static std::shared_ptr<const render::ShadowShape> next_pose(Bending::Part& part, const CookedPolygonAsset& asset);
    std::map<std::pair<const void*, std::uint64_t>, Parts> shapes_;
    std::map<std::pair<const void*, std::uint64_t>, Bending> bending_;
    std::unordered_map<std::uint64_t, Seen> seen_; std::uint64_t call_{};
};

} // namespace dve::player
