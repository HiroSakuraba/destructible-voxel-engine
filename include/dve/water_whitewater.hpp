#pragma once

// Next-gen whitewater (foam, spray, entrained bubbles), river rapids/waterfall curtains,
// wet-rock shoreline accumulation, and hull-wake buoyancy coupling for DVE
// (MIT / Apache-2.0, inspired by jeantimex/Intertidal and voyager-so/three-waterworks).

#include "dve/types.hpp"

#include <cstdint>
#include <functional>
#include <vector>

namespace dve {

enum class WhitewaterParticleKind : std::uint8_t {
    Spray = 0,   // ballistic airborne droplets above surface
    Foam = 1,    // surface-advected foam cells
    Bubble = 2,  // submerged buoyant air bubbles rising back into foam
};

struct WhitewaterParticle {
    Float3 position{};
    Float3 velocity{};
    float ageSeconds{0.0F};
    float lifetimeSeconds{2.5F};
    float radiusMeters{0.08F};
    WhitewaterParticleKind kind{WhitewaterParticleKind::Foam};
};

struct WaterFieldSample {
    float surfaceHeight{0.0F};
    Float3 flowVelocity{};        // river/ocean current (m/s)
    float waveCrestEnergy{0.0F};  // [0, 1+] breaking/turbulence intensity
    float bedHeight{-2.0F};       // seabed/riverbed elevation
};

using WaterFieldSampler = std::function<WaterFieldSample(float x, float z)>;

struct WhitewaterConfig {
    std::uint32_t maxParticles{8192U};
    float crestEmitThreshold{0.35F};
    float gravity{9.81F};
    float sprayDrag{0.35F};
    float bubbleBuoyancyAccel{3.8F};
    float foamDecayRate{0.35F};
    float wetRockDryRate{0.08F};
    std::uint32_t seed{777U};
};

struct HullWakeEmitter {
    Float3 position{};
    Float3 velocity{};
    float beamWidthMeters{2.4F};
    float draftMeters{0.8F};
};

struct WhitewaterStepStats {
    std::uint32_t sprayCount{};
    std::uint32_t foamCount{};
    std::uint32_t bubbleCount{};
    std::uint32_t emittedThisStep{};
};

class WhitewaterSystem {
public:
    explicit WhitewaterSystem(WhitewaterConfig config = {}) noexcept;

    // Emits foam/spray/bubbles along breaking wave crests, waterfalls, or fast river rapids.
    std::uint32_t emit_breaking_zone(
        const Float3& center,
        const Float3& waveVelocity,
        float radiusMeters,
        float energy01,
        std::uint32_t count);

    // Emits Kelvin V-wake foam & stern bubbles from a moving vessel hull.
    std::uint32_t emit_hull_wake(const HullWakeEmitter& hull, float dtSeconds);

    // Advances spray (ballistic), bubbles (buoyant rise -> foam conversion), and foam (surface advection).
    WhitewaterStepStats step(float dtSeconds, const WaterFieldSampler& waterField);

    // Evaluates local surface foam density [0, 1] and bubble density [0, 1] at (x, z).
    void sample_density(float x, float z, float searchRadius, float& outFoam01, float& outBubble01) const noexcept;

    // Updates rock/shoreline wetness [0, 1] from wave splash elevation.
    [[nodiscard]] static float update_rock_wetness(
        float currentWetness,
        float rockElevation,
        float waterElevation,
        float splashHeight,
        float dtSeconds,
        float dryRate = 0.08F) noexcept;

    [[nodiscard]] const std::vector<WhitewaterParticle>& particles() const noexcept { return particles_; }
    void clear() noexcept { particles_.clear(); }

private:
    WhitewaterConfig config_{};
    std::vector<WhitewaterParticle> particles_{};
    std::uint32_t rngState_{777U};
};

}  // namespace dve
