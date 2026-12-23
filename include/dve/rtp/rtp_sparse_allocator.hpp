#pragma once
// RealTimeParticle (2026) — Sparse 8^3 Brick Allocator, TLAS AABB Builder & Planckian LUT
// Target: Intel Arc B580 (Xe2-HPG) | Vulkan 1.4 + Slang SPIR-V

#include "rtp_preset_loader.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace rtp {

inline constexpr std::uint32_t kInvalidBrickIndex = 0xFFFFFFFFu;
inline constexpr std::uint32_t kAtlasTileDim      = 10u; // 8^3 interior + 1-voxel apron per side

// Matches BrickMeta in rtp_shaders.slang (32 bytes, std430-aligned)
struct alignas(16) SparseBrickMeta {
    std::uint32_t atlas_origin[3]{0, 0, 0}; // Voxel origin in 3D 10^3-apron brick atlas
    std::uint32_t flags{0};                 // Bit 0: active, Bit 1: cut-cell solid, Bit 2: emitting
    std::uint32_t brick_coord[3]{0, 0, 0};  // Coarse grid brick coordinate (bx, by, bz)
    std::uint32_t pad{0};
};
static_assert(sizeof(SparseBrickMeta) == 32, "SparseBrickMeta must be 32 bytes");

// Bit-identical to VkAabbPositionsKHR (24 bytes) for hardware RT-unit BLAS/TLAS
struct BrickAabb {
    float min_x{0.0f}, min_y{0.0f}, min_z{0.0f};
    float max_x{0.0f}, max_y{0.0f}, max_z{0.0f};
};
static_assert(sizeof(BrickAabb) == 24, "BrickAabb must match 24-byte VkAabbPositionsKHR");

// Bit-identical to VkDispatchIndirectCommand (12 bytes)
struct DispatchIndirectCmd {
    std::uint32_t x{0};
    std::uint32_t y{1};
    std::uint32_t z{1};
};
static_assert(sizeof(DispatchIndirectCmd) == 12, "DispatchIndirectCmd must be 12 bytes");

struct AtlasLayout {
    std::uint32_t bricks_per_axis{1};
    std::uint32_t atlas_voxels_x{10};
    std::uint32_t atlas_voxels_y{10};
    std::uint32_t atlas_voxels_z{10};
    std::uint32_t max_bricks{1};
};

[[nodiscard]] inline AtlasLayout compute_atlas_layout(std::uint32_t max_active_bricks) noexcept {
    const std::uint32_t clamped = std::max(1u, max_active_bricks);
    const auto per_axis = static_cast<std::uint32_t>(
        std::ceil(std::cbrt(static_cast<double>(clamped))));
    const std::uint32_t dim = std::max(1u, per_axis) * kAtlasTileDim;
    return AtlasLayout{
        .bricks_per_axis = std::max(1u, per_axis),
        .atlas_voxels_x  = dim,
        .atlas_voxels_y  = dim,
        .atlas_voxels_z  = dim,
        .max_bricks      = per_axis * per_axis * per_axis,
    };
}

// -----------------------------------------------------------------------------
// 256-Entry Physically Integrated Planckian Blackbody LUT (800 K .. 5000 K)
// -----------------------------------------------------------------------------

[[nodiscard]] inline std::array<std::array<float, 4>, 256> generate_planck_lut() noexcept {
    std::array<std::array<float, 4>, 256> lut{};
    // Representative wavelengths (nm) for linear sRGB/Rec.709 primaries: R=650, G=535, B=460
    constexpr double kLambda[3] = {650e-9, 535e-9, 460e-9};
    constexpr double kC2        = 1.438776877e-2; // hc / k_B (m*K)

    auto planck = [&](double lam, double T) noexcept -> double {
        const double x = kC2 / (lam * std::max(T, 300.0));
        if (x > 700.0) return 0.0;
        const double inv_l5 = 1.0 / (lam * lam * lam * lam * lam);
        return inv_l5 / (std::exp(x) - 1.0);
    };

    // Normalize relative to 3800 K peak so blackbody_intensity controls physical exposure cleanly
    const double ref_peak = planck(kLambda[0], 3800.0);

    for (std::size_t i = 0; i < 256; ++i) {
        const double u = static_cast<double>(i) / 255.0;
        const double T = 800.0 + u * 4200.0;

        double r = planck(kLambda[0], T) / ref_peak;
        double g = planck(kLambda[1], T) / ref_peak;
        double b = planck(kLambda[2], T) / ref_peak;

        // Smooth threshold roll-off near 800 K so cool smoke does not glow
        const double ramp = std::clamp((T - 800.0) / 450.0, 0.0, 1.0);
        const double s    = ramp * ramp * (3.0 - 2.0 * ramp);

        lut[i] = {
            static_cast<float>(r * s),
            static_cast<float>(g * s),
            static_cast<float>(b * s),
            1.0f,
        };
    }
    return lut;
}

// -----------------------------------------------------------------------------
// Two-Level Sparse 8^3 Brick Pool (Coarse Page Table + Active List + RT AABBs)
// -----------------------------------------------------------------------------

class SparseBrickPool {
public:
    SparseBrickPool(std::uint32_t grid_x, std::uint32_t grid_y, std::uint32_t grid_z,
                    float voxel_size, std::uint32_t max_active_bricks)
        : grid_dim_{grid_x, grid_y, grid_z},
          coarse_dim_{(grid_x + kBrickDim - 1) / kBrickDim,
                      (grid_y + kBrickDim - 1) / kBrickDim,
                      (grid_z + kBrickDim - 1) / kBrickDim},
          voxel_size_{voxel_size},
          layout_{compute_atlas_layout(max_active_bricks)},
          page_table_(static_cast<std::size_t>(coarse_dim_[0]) * coarse_dim_[1] * coarse_dim_[2],
                      kInvalidBrickIndex) {
        active_bricks_.reserve(layout_.max_bricks);
        brick_aabbs_.reserve(layout_.max_bricks);
    }

    void reset() noexcept {
        std::fill(page_table_.begin(), page_table_.end(), kInvalidBrickIndex);
        active_bricks_.clear();
        brick_aabbs_.clear();
    }

    [[nodiscard]] std::uint32_t activate_brick(std::uint32_t bx, std::uint32_t by, std::uint32_t bz,
                                               std::uint32_t flags = 1u) {
        if (bx >= coarse_dim_[0] || by >= coarse_dim_[1] || bz >= coarse_dim_[2]) {
            return kInvalidBrickIndex;
        }
        const std::size_t flat = page_index(bx, by, bz);
        if (page_table_[flat] != kInvalidBrickIndex) {
            active_bricks_[page_table_[flat]].flags |= flags;
            return page_table_[flat];
        }
        if (active_bricks_.size() >= layout_.max_bricks) {
            return kInvalidBrickIndex;
        }

        const auto slot = static_cast<std::uint32_t>(active_bricks_.size());
        const std::uint32_t p = layout_.bricks_per_axis;
        const std::uint32_t ax = (slot % p) * kAtlasTileDim;
        const std::uint32_t ay = ((slot / p) % p) * kAtlasTileDim;
        const std::uint32_t az = (slot / (p * p)) * kAtlasTileDim;

        page_table_[flat] = slot;
        active_bricks_.push_back(SparseBrickMeta{
            .atlas_origin = {ax, ay, az},
            .flags        = flags | 1u,
            .brick_coord  = {bx, by, bz},
            .pad          = 0,
        });

        // World-space AABB centered on the simulation domain for RT-unit BLAS/TLAS
        const float half_x = 0.5f * static_cast<float>(grid_dim_[0]) * voxel_size_;
        const float half_y = 0.5f * static_cast<float>(grid_dim_[1]) * voxel_size_;
        const float half_z = 0.5f * static_cast<float>(grid_dim_[2]) * voxel_size_;
        const float brick_world = static_cast<float>(kBrickDim) * voxel_size_;

        brick_aabbs_.push_back(BrickAabb{
            .min_x = static_cast<float>(bx) * brick_world - half_x,
            .min_y = static_cast<float>(by) * brick_world - half_y,
            .min_z = static_cast<float>(bz) * brick_world - half_z,
            .max_x = static_cast<float>(bx + 1) * brick_world - half_x,
            .max_y = static_cast<float>(by + 1) * brick_world - half_y,
            .max_z = static_cast<float>(bz + 1) * brick_world - half_z,
        });

        return slot;
    }

    // Activate a normalized world-space sphere of bricks (e.g., initial emitter plume)
    void activate_sphere_normalized(float cx, float cy, float cz, float radius_norm,
                                    std::uint32_t flags = 5u) {
        for (std::uint32_t bz = 0; bz < coarse_dim_[2]; ++bz) {
            const float nz = (static_cast<float>(bz) + 0.5f) / static_cast<float>(coarse_dim_[2]);
            for (std::uint32_t by = 0; by < coarse_dim_[1]; ++by) {
                const float ny = (static_cast<float>(by) + 0.5f) / static_cast<float>(coarse_dim_[1]);
                for (std::uint32_t bx = 0; bx < coarse_dim_[0]; ++bx) {
                    const float nx = (static_cast<float>(bx) + 0.5f) / static_cast<float>(coarse_dim_[0]);
                    const float dx = nx - cx, dy = ny - cy, dz = nz - cz;
                    if (dx * dx + dy * dy + dz * dz <= radius_norm * radius_norm) {
                        (void)activate_brick(bx, by, bz, flags);
                    }
                }
            }
        }
    }

    [[nodiscard]] std::uint32_t lookup(std::uint32_t bx, std::uint32_t by, std::uint32_t bz) const noexcept {
        if (bx >= coarse_dim_[0] || by >= coarse_dim_[1] || bz >= coarse_dim_[2]) {
            return kInvalidBrickIndex;
        }
        return page_table_[page_index(bx, by, bz)];
    }

    [[nodiscard]] DispatchIndirectCmd make_indirect_dispatch() const noexcept {
        return DispatchIndirectCmd{
            .x = static_cast<std::uint32_t>(active_bricks_.size()),
            .y = 4u, // 4 sub-bricks of (8x4x4) = 128 threads = 8 Xe2 SIMD16 waves
            .z = 1u,
        };
    }

    [[nodiscard]] const AtlasLayout&                  layout() const noexcept { return layout_; }
    [[nodiscard]] const std::array<std::uint32_t, 3>& coarse_dim() const noexcept { return coarse_dim_; }
    [[nodiscard]] const std::vector<SparseBrickMeta>& active_bricks() const noexcept { return active_bricks_; }
    [[nodiscard]] const std::vector<BrickAabb>&       brick_aabbs() const noexcept { return brick_aabbs_; }
    [[nodiscard]] const std::vector<std::uint32_t>&   page_table() const noexcept { return page_table_; }

private:
    [[nodiscard]] std::size_t page_index(std::uint32_t bx, std::uint32_t by, std::uint32_t bz) const noexcept {
        return (static_cast<std::size_t>(bz) * coarse_dim_[1] + by) * coarse_dim_[0] + bx;
    }

    std::array<std::uint32_t, 3> grid_dim_;
    std::array<std::uint32_t, 3> coarse_dim_;
    float                        voxel_size_;
    AtlasLayout                  layout_;
    std::vector<std::uint32_t>   page_table_;
    std::vector<SparseBrickMeta> active_bricks_;
    std::vector<BrickAabb>       brick_aabbs_;
};

} // namespace rtp
