#pragma once
// Light that clear crystals throw on what lies below them: the sun and the lamps are traced through the true faces
// (shaders/player_crystal_light_cs.hlsl) into squares of texels, which every material reads (common/crystal_light.hlsli).
// A square is traced once and kept until its crystal, its light or the ground below moves.

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "dve/rhi/device.hpp"
#include "dve/types.hpp"

namespace dve::player {

// One specimen that throws light
struct CrystalLightSource {
    std::array<rhi::BufferHandle, 6> buffers;   // nodes, refs, prims, planes, tris, materials
    std::array<std::size_t, 6> bytes{};
    std::uint64_t specimen{};                   // changes with the buffers
    std::uint32_t crystals{};
    bool picture{};                             // glass that throws a picture: sharp, and no further than its shadow reaches
    float floor{};                              // then the height of the ground it stands on
    bool hollow{};                              // a bowl: what lies in it is lit through its wall
    float worldRow[3][4]{}, specimenRow[3][4]{};
    std::array<Float3, 8> corners{};            // of the box around it, in the world
};
struct CrystalLightLamp { bool on{}; Float3 at{}; float radius{}; }; // at: where it stands; for the sun the direction towards it and the tangent of its radius

struct CrystalLightFrame {
    std::span<const CrystalLightSource> sources;
    std::array<CrystalLightLamp, 5> lights{};   // the sun, then the lamps
    Float3 camera{};
    float strength{1.0F};
    std::uint32_t texels{256};                  // a side of a square
};

class CrystalLightPass {
public:
    explicit CrystalLightPass(rhi::IDevice& device) : device_(device) {}
    ~CrystalLightPass();
    CrystalLightPass(const CrystalLightPass&) = delete;
    CrystalLightPass& operator=(const CrystalLightPass&) = delete;
    [[nodiscard]] static bool supported();
    [[nodiscard]] bool record(const CrystalLightFrame& frame, std::string* error);
    // For the materials; no handles when nothing throws light
    [[nodiscard]] rhi::BufferHandle squares() const noexcept { return lit_ > 0U ? tables_[slot_] : rhi::BufferHandle{}; }
    [[nodiscard]] rhi::BufferHandle light() const noexcept { return light_; }
    [[nodiscard]] std::size_t light_bytes() const noexcept { return lightBytes_; }
    [[nodiscard]] std::size_t lit() const noexcept { return lit_; }
    [[nodiscard]] std::uint64_t traced() const noexcept { return traced_; }
    static constexpr std::size_t kSquares = 64U, kTableBytes = (1U + 4U * kSquares) * 16U;

private:
    static constexpr std::size_t kFrames = 3U;
    [[nodiscard]] bool make(std::uint32_t texels, std::size_t squares, std::string* error);
    void release_groups();
    rhi::IDevice& device_;
    rhi::BindGroupLayoutHandle specimenLayout_, workLayout_;
    rhi::ComputePipelineHandle pipeline_;
    rhi::BufferHandle light_, constants_;
    std::array<rhi::BufferHandle, kFrames> tables_{};
    std::size_t lightBytes_{}, room_{}, slot_{}, lit_{};
    std::uint32_t texels_{};
    std::uint64_t traced_{}, frame_{};
    struct Held { std::uint64_t key{}, used{}; };
    std::vector<Held> held_; // what each square of the buffer shows
    std::vector<rhi::BindGroupHandle> groups_;
    rhi::FenceHandle fence_;
};

} // namespace dve::player
