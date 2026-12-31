#pragma once

// Measured-fabric XPBD tearable cloth with hold-spring attachments & aerodynamic wind,
// plus Voronoi impact brittle-fracture shard generation for DVE
// (MIT / Apache-2.0, inspired by voyager-so/physika cloth/ and engine/).

#include "dve/types.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace dve {

enum class ClothFabricPreset : std::uint8_t {
    Silk = 0,
    Cotton,
    Denim,
    Canvas,
    Leather,
    Wool,
    Nylon,
};

struct ClothFabricSpec {
    ClothFabricPreset preset{ClothFabricPreset::Cotton};
    float arealDensityKgPerM2{0.18F};
    float stretchCompliance{1e-5F};
    float bendCompliance{2e-3F};
    float airDragCoeff{0.45F};
    float airLiftCoeff{0.15F};
    float tearStrainThreshold{0.35F};  // 0 = untearable; > 0 snaps edge when strain exceeds threshold
    float damping{0.02F};
};

struct ClothColliderSphere {
    Float3 center{};
    float radius{0.5F};
};

struct ClothStepStats {
    std::uint32_t activeEdges{};
    std::uint32_t tornEdgesThisStep{};
    std::uint32_t totalTornEdges{};
    float maxStrain{};
};

[[nodiscard]] ClothFabricSpec cloth_fabric_spec(ClothFabricPreset preset) noexcept;

class XpbdClothMesh {
public:
    // Builds a regular cols x rows rectangular cloth patch in XZ/XY space.
    [[nodiscard]] static XpbdClothMesh make_grid(
        std::uint32_t cols,
        std::uint32_t rows,
        float widthMeters,
        float heightMeters,
        const Float3& topLeftOrigin,
        ClothFabricPreset fabric = ClothFabricPreset::Cotton);

    // Physika-style hold model:
    //   holdStiffness < 0  -> hard pinned (kinematic carry to target)
    //   holdStiffness == 0 -> free dynamic vertex
    //   holdStiffness > 0  -> soft spring hold (N/m) toward target position
    void set_vertex_hold(std::uint32_t vertexIndex, float holdStiffness, const Float3& targetPos) noexcept;

    void set_fabric(const ClothFabricSpec& spec) noexcept;  // sanitizes non-finite dials
    [[nodiscard]] const ClothFabricSpec& fabric() const noexcept { return fabric_; }

    ClothStepStats step(
        float dtSeconds,
        const Float3& gravity = {0.0F, -9.81F, 0.0F},
        const Float3& windVelocity = {},
        std::span<const ClothColliderSphere> spheres = {},
        float groundPlaneY = -1e6F,
        std::uint32_t substeps = 4U);

    [[nodiscard]] const std::vector<Float3>& positions() const noexcept { return pos_; }
    [[nodiscard]] const std::vector<Float3>& velocities() const noexcept { return vel_; }
    [[nodiscard]] const std::vector<std::uint32_t>& triangles() const noexcept { return tris_; }
    [[nodiscard]] std::uint32_t total_torn_edges() const noexcept { return totalTorn_; }

private:
    struct StretchEdge {
        std::uint32_t a{};
        std::uint32_t b{};
        float restLength{};
        bool torn{false};
    };
    struct BendPair {
        std::uint32_t a{};
        std::uint32_t b{};
        float restLength{};
    };

    ClothFabricSpec fabric_{};
    std::vector<Float3> pos_{};
    std::vector<Float3> prevPos_{};
    std::vector<Float3> vel_{};
    std::vector<float> invMass_{};
    std::vector<float> holdStiffness_{};
    std::vector<Float3> holdTarget_{};
    std::vector<std::uint32_t> tris_{};
    std::vector<StretchEdge> edges_{};
    std::vector<BendPair> bends_{};
    std::uint32_t totalTorn_{0U};
};

// --- Brittle Impact Fracture Shard Generator ---

struct FractureShard {
    std::uint32_t cellIndex{};
    Float3 center{};
    Float3 halfExtents{};
    Float3 linearVelocity{};
    Float3 angularVelocity{};
    float massKg{1.0F};
    float stressRatio{};  // > 1.0 indicates detached shard; <= 1.0 remained intact
    bool detached{false};
};

struct BrittleFractureRequest {
    Float3 bodyMin{-0.5F, 0.0F, -0.5F};
    Float3 bodyMax{0.5F, 1.0F, 0.5F};
    Float3 impactPoint{0.0F, 0.5F, 0.5F};
    Float3 impactDirection{0.0F, 0.0F, -1.0F};
    float impactImpulseNs{35.0F};
    float materialToughness{12.0F};  // higher = harder to shatter
    float densityKgPerM3{2400.0F};   // concrete/stone default
    std::uint32_t cellCount{24U};
    std::uint32_t seed{5150U};
};

[[nodiscard]] std::vector<FractureShard> compute_brittle_fracture_shards(
    const BrittleFractureRequest& req);

}  // namespace dve
