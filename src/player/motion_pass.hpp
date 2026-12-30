#pragma once

#include <array>
#include <map>
#include <span>
#include <vector>

#include "dve/render/live_environment_renderer.hpp"
#include "effects_scene.hpp"

namespace dve::player {

// Reuse the live geometry and depth. Only moving draws need a second raster
// pass. Keep a copy of positions for deforming meshes, never a pointer to a
// pose that the animation system might overwrite before the next frame.
class MotionPass {
public:
    using Matrix = std::array<float, 16>;
    explicit MotionPass(rhi::IDevice& device) : device_(device) {}
    ~MotionPass();
    MotionPass(const MotionPass&) = delete;
    MotionPass& operator=(const MotionPass&) = delete;

    bool initialize(std::string* error);
    bool prepare(std::span<const render::LivePolygonDraw> draws, std::span<const EffectsInstance> instances,
                 const Matrix& view, const Matrix& previousView, std::uint64_t frame, std::string* error);
    bool record(rhi::CommandListHandle commands, rhi::TextureHandle motion, rhi::TextureHandle depth,
                std::uint32_t width, std::uint32_t height, std::string* error);
    bool active() const { return !meshes_.empty(); }
    void reset() { history_.clear(); meshes_.clear(); }

private:
    struct Pose {
        Matrix transform{};
        std::uint64_t hash{}, deformation{}, frame{};
        std::vector<std::array<float, 4>> positions;
    };
    struct Record {
        Matrix currentView, currentObject, previousView, previousObject;
        std::array<std::uint32_t, 4> flags{};
    };
    struct Slot {
        rhi::BufferHandle records, positions;
        std::size_t recordBytes{}, positionBytes{};
        rhi::BindGroupHandle group;
    };
    void release(Slot& slot);
    bool upload(std::string* error);

    rhi::IDevice& device_;
    rhi::BindGroupLayoutHandle layout_{};
    rhi::GraphicsPipelineHandle pipeline_{};
    std::array<Slot, 3> slots_{};
    std::size_t current_{};
    std::map<std::uint64_t, Pose> history_;
    std::vector<Record> records_;
    std::vector<std::array<float, 4>> previousPositions_;
    std::vector<const render::LivePolygonDraw*> meshes_;
};

} // namespace dve::player
