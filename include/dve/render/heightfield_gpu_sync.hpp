#pragma once

// Persistent GPU texture upload helpers for DVE's deformable ground (GroundsJS) and swept
// material carving (cutrail) heightfields. Reuses a single RGBA16Float texture + staging buffer
// across updates so runtime deformation allocates zero heap memory after initialization.

#include <cstdint>
#include <string>
#include <vector>

#include "dve/deformable_ground.hpp"
#include "dve/material_carving.hpp"
#include "dve/rhi/device.hpp"

namespace dve::render {

class GroundGpuTexture {
public:
    explicit GroundGpuTexture(rhi::IDevice& device);
    ~GroundGpuTexture();
    GroundGpuTexture(const GroundGpuTexture&) = delete;
    GroundGpuTexture& operator=(const GroundGpuTexture&) = delete;

    // Packs (height, normal.x, normal.z, max(rut, footprint)) per texel into RGBA16Float.
    [[nodiscard]] bool upload(const DeformableGround& ground, std::string* error = nullptr);
    void shutdown() noexcept;

    [[nodiscard]] rhi::TextureHandle texture() const noexcept { return texture_; }
    [[nodiscard]] rhi::TextureViewHandle view() const noexcept { return view_; }
    [[nodiscard]] std::uint32_t width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t height() const noexcept { return height_; }

private:
    rhi::IDevice& device_;
    rhi::TextureHandle texture_;
    rhi::TextureViewHandle view_;
    std::uint32_t width_{};
    std::uint32_t height_{};
    std::vector<std::uint16_t> staging_;
};

class CarvingGpuTexture {
public:
    explicit CarvingGpuTexture(rhi::IDevice& device);
    ~CarvingGpuTexture();
    CarvingGpuTexture(const CarvingGpuTexture&) = delete;
    CarvingGpuTexture& operator=(const CarvingGpuTexture&) = delete;

    // Packs (height, normal.x, normal.z, clamp(referenceHeight - height, 0, inf)) per texel into RGBA16Float.
    [[nodiscard]] bool upload(const CarvingStock& stock, float referenceHeight, std::string* error = nullptr);
    void shutdown() noexcept;

    [[nodiscard]] rhi::TextureHandle texture() const noexcept { return texture_; }
    [[nodiscard]] rhi::TextureViewHandle view() const noexcept { return view_; }
    [[nodiscard]] std::uint32_t width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t height() const noexcept { return height_; }

private:
    rhi::IDevice& device_;
    rhi::TextureHandle texture_;
    rhi::TextureViewHandle view_;
    std::uint32_t width_{};
    std::uint32_t height_{};
    std::vector<std::uint16_t> staging_;
};

} // namespace dve::render
