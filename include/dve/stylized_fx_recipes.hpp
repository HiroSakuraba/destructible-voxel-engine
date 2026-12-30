#pragma once

// Procedural game VFX recipes for DVE (MIT, inspired by dxu/wobble-fx):
//   - Micro-facet sparkling snow crystal glint evaluation (pairs with DeformableGround)
//   - Fireworks shell ascent, spherical/ring burst particles, and dynamic point-light emitters
//   - Stylized pond caustics & shoreline contact ripples

#include "dve/types.hpp"

#include <cstdint>
#include <vector>

namespace dve {

enum class FireworkBurstStyle : std::uint8_t {
    PeonySphere = 0,
    WillowTrails,
    RingHalo,
    DoubleCrackle,
};

struct FireworkParticle {
    Float3 position{};
    Float3 velocity{};
    Float3 colorRgb{1.0F, 0.8F, 0.3F};
    float ageSeconds{0.0F};
    float lifetimeSeconds{1.6F};
    float drag{1.6F};
    bool isShell{false};
    FireworkBurstStyle burstStyle{FireworkBurstStyle::PeonySphere};
};

struct FireworkLightEmitter {
    Float3 position{};
    Float3 colorRgb{};
    float intensity{0.0F};
    float radiusMeters{12.0F};
};

class FireworksEffectSystem {
public:
    explicit FireworksEffectSystem(std::uint32_t seed = 4242U) noexcept;

    void launch_shell(
        const Float3& launchOrigin,
        const Float3& launchVelocity,
        const Float3& burstColor,
        float fuseSeconds = 1.1F,
        FireworkBurstStyle style = FireworkBurstStyle::PeonySphere);

    void step(float dtSeconds);

    [[nodiscard]] const std::vector<FireworkParticle>& particles() const noexcept { return particles_; }
    [[nodiscard]] const std::vector<FireworkLightEmitter>& active_lights() const noexcept { return lights_; }
    void clear() noexcept {
        particles_.clear();
        lights_.clear();
    }

private:
    void spawn_burst(const FireworkParticle& shell);

    std::vector<FireworkParticle> particles_{};
    std::vector<FireworkLightEmitter> lights_{};
    std::uint32_t rngState_{4242U};
};

// CPU reference matching shaders/common/stylized_fx_recipes.hlsli.
[[nodiscard]] float evaluate_snow_sparkle_glint(
    const Float3& worldPos,
    const Float3& surfaceNormal,
    const Float3& viewDir,
    const Float3& lightDir,
    float crystalDensity = 48.0F,
    float trackDepth01 = 0.0F,
    std::uint32_t seed = 1337U) noexcept;

[[nodiscard]] float evaluate_pond_caustics_and_ripples(
    float worldX,
    float worldZ,
    float waterDepthMeters,
    float timeSeconds,
    float rippleFreq = 2.5F) noexcept;

}  // namespace dve
