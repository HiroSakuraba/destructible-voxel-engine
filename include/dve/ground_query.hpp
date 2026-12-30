#pragma once
// include/dve/ground_query.hpp
// What is under a point, as every consumer must see it: what kind of ground (always from the base
// material), how wet, how trafficked, how sunken, what state its snow is in. No audio or render
// dependency, so footsteps, footing, shading and saves can all include it.
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "dve/types.hpp"

namespace dve {

enum class StepKind : std::uint8_t {
    Stone, Concrete, Wood, Metal, Asphalt, Gravel, Grass, Soil, Mud, Sand, Snow, Ice, Glass, Carpet, Leaves, Water,
    Count
};
// NoSnow, not "None": X11 headers macro-define that name (x11-header-compat test).
enum class SnowState : std::uint8_t { NoSnow, Fresh, Settled, Compacted, Wet, Icy, Churned, Count };

// Authored per material slot / earth kind. SI units, so the Alvarado et al. 2022 model reads them
// directly: a cell under stress sigma compresses by L0 * sigma / E, never more than L0.
struct StepData {
    StepKind kind{StepKind::Stone};
    float hardness{1.0F};          // 0 soft .. 1 hard: audio decay, scuff resistance
    float youngModulusPa{0.0F};    // E of the loose top layer; 0 = never prints
    float looseDepthMeters{0.0F};  // L0: how deep the compressible layer is; rigid below
    float poisson{0.3F};           // 0 compacts in place .. 0.5 pushes all displaced volume to a rim
    float porosity{0.0F};          // 0 sealed .. 1 sponge: soak capacity and wet darkening
    float grip{1.0F};              // dry friction multiplier for footing
    [[nodiscard]] constexpr bool printable() const noexcept { return youngModulusPa > 0.0F && looseDepthMeters > 0.0F; }
};

// One ground cell: one face of one voxel of one object, in object space. face: 0 +X, 1 -X, 2 +Y,
// 3 -Y, 4 +Z, 5 -Z. Keying by voxel face (not by world x,z) is what makes overhangs, cave floors,
// stacked storeys and moving decks work: two floors above each other are different keys.
struct GroundCellKey {
    std::uint64_t objectId{};
    Int3 voxel{};
    std::uint8_t face{2};
    friend constexpr bool operator==(const GroundCellKey&, const GroundCellKey&) = default;
};

struct GroundSample {
    bool hit{};
    Float3 position{}, normal{0.0F, 1.0F, 0.0F};
    GroundCellKey cell{};
    MaterialId material{};
    StepData step{};                    // from the BASE material, always (invariant 1)
    float film{}, soak{};               // 0..1 surface water, pore water
    float wet{};                        // 0..2, ready for the Surface preset's "wet" parameter
    float puddleMeters{};               // standing water over this point
    float traffic{};                    // 0..1 saturating footfall history
    float headingCos2{}, headingSin2{}; // mean walking direction, angle-doubled, scaled by coherence
    float sinkMeters{};                 // below the undisturbed surface at the probe point
    float compaction{};                 // 0..1
    SnowState snow{SnowState::NoSnow};
    float snowDepthMeters{};
};

// The narrow world interface ground_at needs. GameWorld implements it (src/ground_game_world.cpp);
// tests implement it over a plain voxel map, so none of this needs physics, rendering or audio.
class GroundWorld {
public:
    virtual ~GroundWorld() = default;
    struct Hit {
        std::uint64_t objectId{};
        Int3 voxel{}, voxelNormal{};
        Float3 worldPosition{}, worldNormal{};
        MaterialId material{};
    };
    [[nodiscard]] virtual std::optional<Hit> ground_ray(Float3 worldOrigin, Float3 worldDirection, float maxDistance) const = 0;
    [[nodiscard]] virtual MaterialId material_at(std::uint64_t objectId, Int3 voxel) const = 0;
    // 1 + Brick::generation() of the brick, 0 when the object or the brick is gone.
    [[nodiscard]] virtual std::uint32_t brick_stamp(std::uint64_t objectId, BrickKey brick) const = 0;
    // Continuous voxel coordinates of a world point in the object's frame (voxel v spans [v, v+1)).
    [[nodiscard]] virtual std::optional<Float3> to_voxel_space(std::uint64_t objectId, Float3 world) const = 0;
    [[nodiscard]] virtual float voxel_meters(std::uint64_t objectId) const = 0;
    [[nodiscard]] virtual const StepData& step_data(std::uint64_t objectId, MaterialId material) const = 0;
    // Is anything solid straight above (rain shelter)? Asked once per cell, cached until its brick changes.
    [[nodiscard]] virtual bool sheltered(std::uint64_t objectId, Int3 voxel) const = 0;
    // Authored snow layer (from the Snow weathering recipe), metres. 0 when none.
    [[nodiscard]] virtual float authored_snow_meters(std::uint64_t, Int3) const { return 0.0F; }
};

class GroundFields;
// Flag off: fields == nullptr and the sample carries only identity + authored step data.
[[nodiscard]] GroundSample ground_at(const GroundWorld&, const GroundFields*, Float3 worldPosition,
                                     Float3 probeDirection = {0.0F, -1.0F, 0.0F}, float probeMeters = 1.5F);

// Footstep mapping (stage 1): what the consumer copies into a Surface preset (weight 0..1,
// heel 0..1, wet 0..2, squeak 0..2) and which preset family to start from.
struct StepAudio {
    StepKind family{};
    float weight{}, heel{}, wet{}, squeak{}, decayScale{1.0F};
    StepKind blendFamily{};             // second family to morph toward (morph_procedural_patches)
    float blend{};                      // 0..1
};
[[nodiscard]] StepAudio step_audio_for(const GroundSample&, float intensity, float heel) noexcept;

// Registry. Every StepKind has a default; every earth kind derives its data from its soil mix
// (clay / sand / humus / stones / wet from src/vegetation/earth.cpp) unless overridden by name.
[[nodiscard]] const StepData& step_data_default(StepKind) noexcept;
struct SoilMix { float clay{}, sand{}, humus{}, pebbles{}, stones{}, wet{}; };
[[nodiscard]] StepData step_data_from_soil(std::string_view earthName, const SoilMix&) noexcept;

} // namespace dve
