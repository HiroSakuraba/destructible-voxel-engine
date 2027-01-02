#pragma once

// ============================================================================
// Read-only snapshot of an active RealTimeParticle smoke/fire volume, consumed by the CPU and
// Vulkan player renderers.
// ============================================================================

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace dve::rtp {

// The flame's light, clustered into a few points. Intensity is linear RGB radiant intensity in
// scene units (irradiance = intensity / metres^2), the unit of SceneLight::intensity.
struct RtpFlameLight {
    std::array<float, 3> position{};
    std::array<float, 3> intensity{};
    float radius{0.1F};   // metres; softens the falloff inside the flame
};
inline constexpr std::size_t kMaximumFlameLights = 4U;

// World-space inputs to the depth-tested Vulkan volume compositor. A short
// segment models a streak. Equal endpoints describe a round particle.
enum class ParticleKind : std::uint32_t { Ember, Spark, Ash, Droplet, Mist, Liquid };
struct LitParticle {
    std::array<float,3> center{}, tail{}, color{1,1,1};
    float radius{.01F}, opacity{1}, emission{};
    ParticleKind kind{ParticleKind::Ash};
};

// Optional Vulkan lab light transport. Linear BVH nodes and primitive data
// are stored in depth-first order. The optical path lives in world space.
struct PhotonScene {
    std::vector<std::uint32_t> tree;
    std::uint32_t mode{}, bounces{6};
    float index{1.252F}, fog{.42F}, angle{};
};

enum class LabQuality : std::uint8_t { Legacy, Realtime, Movie };
struct ResidentInputs;
struct RtpVolumeView {
    std::uint32_t gridX{0U};
    std::uint32_t gridY{0U};
    std::uint32_t gridZ{0U};

    // World-space bounding box in metres
    std::array<float, 3> worldMin{-1.4F, -0.3F, -1.4F};
    std::array<float, 3> worldMax{ 1.4F,  2.5F,  1.4F};

    // Cell-centred fields, layout (z * gridY + y) * gridX + x.
    std::vector<float> density{};    // soot and smoke
    std::vector<float> flame{};      // burning soot, gone within a fraction of a second
    std::vector<float> tempK{};
    std::vector<float> sunLight{};   // share of sunlight reaching the cell through the smoke
    std::vector<float> skyLight{};   // same for light from straight above

    std::vector<RtpFlameLight> lights{};   // at most kMaximumFlameLights

    std::uint32_t activeBricks{0U};
    std::uint64_t simFrame{0U};
    std::uint64_t revision{0U};      // changes whenever the fields above do
    float         ambientTempK{294.0F};
    float         maxTempK{294.0F};
    float         maxSmoke{0.0F};
    float         smokeExtinction{6.0F};   // 1/m per unit of density
    float         flameExtinction{2.0F};   // 1/m per unit of flame
    float         emissionScale{0.0F};     // blackbody radiance -> scene radiance
    std::array<float, 3> flameGlow{};      // radiance of the flame field itself, for effects that glow cold
    std::array<float, 3> smokeAlbedo{0.78F, 0.78F, 0.78F};
    bool          combustionEnabled{false};
    std::string   presetName{};
    std::vector<LitParticle> particles{};
    bool receiveSceneLight{true};
    bool receiveFlameLight{true};
    PhotonScene photons{};
    const ResidentInputs* resident{}; // borrowed for the duration of the render call
    LabQuality quality{LabQuality::Legacy};

    [[nodiscard]] bool valid() const noexcept {
        const std::size_t expected = static_cast<std::size_t>(gridX) * gridY * gridZ;
        return expected > 0U && density.size() == expected && flame.size() == expected &&
               tempK.size() == expected && sunLight.size() == expected && skyLight.size() == expected;
    }
};

} // namespace dve::rtp
