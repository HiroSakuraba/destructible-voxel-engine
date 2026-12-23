#pragma once

// ============================================================================
// Destructible Voxel Engine (DVE) — RealTimeParticle (2026) Volume View
// Lightweight read-only snapshot of an active RTP sparse smoke/fire volume
// consumed by both CPU and Vulkan player renderers (zero heavy includes).
// ============================================================================

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace dve::rtp {

struct RtpVolumeView {
    std::uint32_t gridX{32U};
    std::uint32_t gridY{32U};
    std::uint32_t gridZ{32U};

    // World-space bounding box in metres
    std::array<float, 3> worldMin{-1.4F, -0.3F, -1.4F};
    std::array<float, 3> worldMax{ 1.4F,  2.5F,  1.4F};

    // Dense 3D preview grid (size = gridX * gridY * gridZ), layout: (z * gridY + y) * gridX + x
    std::vector<float> density{};
    std::vector<float> tempK{};

    std::uint32_t activeBricks{0U};
    std::uint64_t simFrame{0U};
    float         ambientTempK{294.0F};
    float         maxTempK{294.0F};
    float         maxSmoke{0.0F};
    float         blackbodyIntensity{1.0F};
    float         smokeAlbedo{0.78F};
    bool          combustionEnabled{false};
    std::string   presetName{};

    [[nodiscard]] bool valid() const noexcept {
        const std::size_t expected = static_cast<std::size_t>(gridX) * gridY * gridZ;
        return gridX > 0U && gridY > 0U && gridZ > 0U &&
               density.size() == expected && tempK.size() == expected;
    }
};

} // namespace dve::rtp
