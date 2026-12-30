#include "dve/deformable_ground.hpp"

#include <algorithm>
#include <cmath>

namespace dve {
namespace {

// Clamp a grid index computed in floating point before casting: huge-but-
// finite world coordinates (e.g. from Lua) must not overflow the cast.
int clamp_index(double value, int hi) noexcept {
    if (!(value > 0.0)) return 0;
    if (value >= static_cast<double>(hi)) return hi;
    return static_cast<int>(value);
}
float finite_or(float v, float fallback) noexcept { return std::isfinite(v) ? v : fallback; }

} // namespace

GroundMaterialProfile ground_material_profile(GroundMaterial material) noexcept {
    switch (material) {
        case GroundMaterial::Snow:  return {0.22F, 0.48F, 1.60F, 0.45F, 0.08F, 0.015F};
        case GroundMaterial::Mud:   return {0.20F, 0.52F, 1.50F, 0.25F, 0.55F, 0.025F};
        case GroundMaterial::Sand:  return {0.14F, 0.44F, 1.70F, 0.20F, 0.05F, 0.030F};
        case GroundMaterial::Moss:  return {0.06F, 0.20F, 1.35F, 0.15F, 0.18F, 0.080F};
        case GroundMaterial::Earth: return {0.10F, 0.36F, 1.45F, 0.40F, 0.12F, 0.005F};
    }
    return {};
}

DeformableGround::DeformableGround(std::uint32_t columns, std::uint32_t rows,
                                   float sizeX, float sizeZ,
                                   float centerX, float centerZ,
                                   GroundMaterial material)
    : cols_(std::clamp(columns, 2U, 4096U)),
      rows_(std::clamp(rows, 2U, 4096U)),
      x0_(finite_or(centerX, 0.0F) - std::max(finite_or(sizeX, 1.0F), 1e-4F) * 0.5F),
      z0_(finite_or(centerZ, 0.0F) - std::max(finite_or(sizeZ, 1.0F), 1e-4F) * 0.5F),
      dx_(std::max(finite_or(sizeX, 1.0F), 1e-4F) / static_cast<float>(cols_ - 1U)),
      dz_(std::max(finite_or(sizeZ, 1.0F), 1e-4F) / static_cast<float>(rows_ - 1U)),
      material_(material),
      profile_(ground_material_profile(material)) {
    const std::size_t n = static_cast<std::size_t>(cols_) * rows_;
    baseHeight_.assign(n, 0.0F);
    deltaHeight_.assign(n, 0.0F);
    wetness_.assign(n, 0.0F);
    rut_.assign(n, 0.0F);
    ridge_.assign(n, 0.0F);
    footprint_.assign(n, 0.0F);
    density_.assign(n, 0.0F);
    dirX_.assign(n, 0.0F);
    dirZ_.assign(n, 0.0F);
}

void DeformableGround::set_base_height(std::uint32_t i, std::uint32_t j, float h) noexcept {
    if (i < cols_ && j < rows_ && std::isfinite(h)) baseHeight_[idx(i, j)] = h;
}

void DeformableGround::set_wetness(std::uint32_t i, std::uint32_t j, float w) noexcept {
    if (i < cols_ && j < rows_ && std::isfinite(w)) wetness_[idx(i, j)] = std::clamp(w, 0.0F, 1.0F);
}

void DeformableGround::set_material(GroundMaterial material) noexcept {
    material_ = material;
    profile_ = ground_material_profile(material);
}

void DeformableGround::stamp_footprint(float worldX, float worldZ, float yawRadians,
                                       float halfWidth, float halfLength, float pressure01) {
    if (!std::isfinite(worldX) || !std::isfinite(worldZ) || !std::isfinite(yawRadians) ||
        !std::isfinite(halfWidth) || !std::isfinite(halfLength) || !std::isfinite(pressure01)) {
        return;
    }
    const float p = std::clamp(pressure01, 0.0F, 1.0F);
    const float hw = std::max(halfWidth, 1e-3F);
    const float hl = std::max(halfLength, 1e-3F);
    const float rimScale = std::max(profile_.rimWidthScale, 1.05F);
    const float bound = std::max(hw, hl) * rimScale + std::max(dx_, dz_);

    const int i0 = clamp_index(std::floor((static_cast<double>(worldX) - bound - x0_) / dx_), static_cast<int>(cols_) - 1);
    const int i1 = clamp_index(std::ceil((static_cast<double>(worldX) + bound - x0_) / dx_), static_cast<int>(cols_) - 1);
    const int j0 = clamp_index(std::floor((static_cast<double>(worldZ) - bound - z0_) / dz_), static_cast<int>(rows_) - 1);
    const int j1 = clamp_index(std::ceil((static_cast<double>(worldZ) + bound - z0_) / dz_), static_cast<int>(rows_) - 1);

    const float cy = std::cos(yawRadians);
    const float sy = std::sin(yawRadians);
    const float maxDepth = profile_.maxDepthMeters * p;

    for (int j = j0; j <= j1; ++j) {
        const float z = z0_ + static_cast<float>(j) * dz_;
        const float vz = z - worldZ;
        for (int i = i0; i <= i1; ++i) {
            const float x = x0_ + static_cast<float>(i) * dx_;
            const float vx = x - worldX;
            const float lx = (vx * cy + vz * sy) / hw;
            const float lz = (-vx * sy + vz * cy) / hl;
            const float r = std::sqrt(lx * lx + lz * lz);
            const std::size_t k = idx(static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(j));

            if (r < 1.0F) {
                const float profile = (1.0F - r * r);
                const float softScale = 1.0F - 0.55F * density_[k];
                const float depress = maxDepth * profile * softScale;
                deltaHeight_[k] = std::max(deltaHeight_[k] - depress, -profile_.maxDepthMeters * 1.35F);
                footprint_[k] = std::max(footprint_[k], p * profile);
                density_[k] = std::min(1.0F, density_[k] + profile_.compactionGain * p * profile);
                wetness_[k] = std::min(1.0F, wetness_[k] + profile_.wetnessGain * p * profile);
            } else if (r < rimScale) {
                const float u = (r - 1.0F) / (rimScale - 1.0F);
                const float bump = std::sin(u * 3.14159265F);
                const float lift = maxDepth * profile_.rimRatio * bump * bump;
                deltaHeight_[k] = std::min(deltaHeight_[k] + lift, profile_.maxDepthMeters * 0.75F);
                ridge_[k] = std::max(ridge_[k], p * bump);
            }
        }
    }
}

void DeformableGround::stamp_wheel_segment(float ax, float az, float bx, float bz,
                                           float wheelWidth, float pressure01) {
    if (!std::isfinite(ax) || !std::isfinite(az) || !std::isfinite(bx) || !std::isfinite(bz) ||
        !std::isfinite(wheelWidth) || !std::isfinite(pressure01)) {
        return;
    }
    const float p = std::clamp(pressure01, 0.0F, 1.0F);
    const float halfW = std::max(wheelWidth * 0.5F, 1e-3F);
    const float rimScale = std::max(profile_.rimWidthScale, 1.1F);
    const float pad = halfW * rimScale + std::max(dx_, dz_);

    const float segX = bx - ax;
    const float segZ = bz - az;
    const double segLenSqD = static_cast<double>(segX) * segX + static_cast<double>(segZ) * segZ;
    const float segLenSq = static_cast<float>(std::min(segLenSqD, 1e30));
    const float segLen = static_cast<float>(std::sqrt(segLenSqD));
    const float dirX = segLen > 1e-6F ? segX / segLen : 0.0F;
    const float dirZ = segLen > 1e-6F ? segZ / segLen : 1.0F;

    const int i0 = clamp_index(std::floor((static_cast<double>(std::min(ax, bx)) - pad - x0_) / dx_), static_cast<int>(cols_) - 1);
    const int i1 = clamp_index(std::ceil((static_cast<double>(std::max(ax, bx)) + pad - x0_) / dx_), static_cast<int>(cols_) - 1);
    const int j0 = clamp_index(std::floor((static_cast<double>(std::min(az, bz)) - pad - z0_) / dz_), static_cast<int>(rows_) - 1);
    const int j1 = clamp_index(std::ceil((static_cast<double>(std::max(az, bz)) + pad - z0_) / dz_), static_cast<int>(rows_) - 1);

    const float maxDepth = profile_.maxDepthMeters * p;

    for (int j = j0; j <= j1; ++j) {
        const float z = z0_ + static_cast<float>(j) * dz_;
        for (int i = i0; i <= i1; ++i) {
            const float x = x0_ + static_cast<float>(i) * dx_;
            float t = segLenSq > 1e-10F ? ((x - ax) * segX + (z - az) * segZ) / segLenSq : 0.0F;
            t = std::clamp(t, 0.0F, 1.0F);
            const float cx = ax + t * segX;
            const float cz = az + t * segZ;
            const float dist = std::hypot(x - cx, z - cz) / halfW;
            const std::size_t k = idx(static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(j));

            if (dist < 1.0F) {
                const float prof = 1.0F - dist * dist;
                const float softScale = 1.0F - 0.55F * density_[k];
                const float depress = maxDepth * prof * softScale;
                deltaHeight_[k] = std::max(deltaHeight_[k] - depress, -profile_.maxDepthMeters * 1.35F);
                rut_[k] = std::max(rut_[k], p * prof);
                density_[k] = std::min(1.0F, density_[k] + profile_.compactionGain * p * prof);
                wetness_[k] = std::min(1.0F, wetness_[k] + profile_.wetnessGain * p * prof);
                dirX_[k] = dirX;
                dirZ_[k] = dirZ;
            } else if (dist < rimScale) {
                const float u = (dist - 1.0F) / (rimScale - 1.0F);
                const float bump = std::sin(u * 3.14159265F);
                const float lift = maxDepth * profile_.rimRatio * bump * bump;
                deltaHeight_[k] = std::min(deltaHeight_[k] + lift, profile_.maxDepthMeters * 0.75F);
                ridge_[k] = std::max(ridge_[k], p * bump);
            }
        }
    }
}

void DeformableGround::step_recovery(float dtSeconds, float infillRate) noexcept {
    if (!(dtSeconds > 0.0F)) return;
    const float rate = std::max(infillRate > 0.0F ? infillRate : profile_.relaxationRate, 0.0F);
    const float decay = std::exp(-rate * dtSeconds);
    for (std::size_t k = 0; k < deltaHeight_.size(); ++k) {
        deltaHeight_[k] *= decay;
        rut_[k] *= decay;
        ridge_[k] *= decay;
        footprint_[k] *= decay;
    }
}

bool DeformableGround::query(float worldX, float worldZ, GroundQueryResult& out) const noexcept {
    if (!std::isfinite(worldX) || !std::isfinite(worldZ)) return false;
    const float u = (worldX - x0_) / dx_;
    const float v = (worldZ - z0_) / dz_;
    const float maxU = static_cast<float>(cols_ - 1U);
    const float maxV = static_cast<float>(rows_ - 1U);
    const float epsU = std::max(1.0e-5F, maxU * 1.0e-5F);
    const float epsV = std::max(1.0e-5F, maxV * 1.0e-5F);
    if (!(u >= -epsU && v >= -epsV && u <= maxU + epsU && v <= maxV + epsV)) {
        return false;
    }
    // Clamp into the grid before flooring: u/v in the epsilon band below 0
    // would floor to -1 and wrap to the far side via the unsigned cast.
    const float uc = std::clamp(u, 0.0F, maxU);
    const float vc = std::clamp(v, 0.0F, maxV);
    const auto i = std::min(cols_ - 2U, static_cast<std::uint32_t>(std::floor(uc)));
    const auto j = std::min(rows_ - 2U, static_cast<std::uint32_t>(std::floor(vc)));
    const float a = std::clamp(uc - static_cast<float>(i), 0.0F, 1.0F);
    const float b = std::clamp(vc - static_cast<float>(j), 0.0F, 1.0F);

    const std::size_t k = idx(i, j);
    const std::size_t k1 = k + 1U;
    const std::size_t kw = k + cols_;
    const std::size_t diag = kw + 1U;
    const std::size_t third = a > b ? k1 : kw;

    const auto h = [&](std::size_t c) noexcept { return baseHeight_[c] + deltaHeight_[c]; };
    const float h0 = h(k), hDiag = h(diag), hThird = h(third);
    const float gx = (a > b ? h(k1) - h0 : hDiag - h(kw)) / dx_;
    const float gz = (a > b ? hDiag - h(k1) : h(kw) - h0) / dz_;
    const float invLen = 1.0F / std::sqrt(gx * gx + 1.0F + gz * gz);

    out.height = h0 * (1.0F - std::max(a, b)) + hDiag * std::min(a, b) + hThird * std::abs(a - b);
    out.normal = {-gx * invLen, invLen, -gz * invLen};

    const auto lerp_field = [&](const std::vector<float>& f) noexcept {
        return f[k] * (1.0F - std::max(a, b)) + f[diag] * std::min(a, b) + f[third] * std::abs(a - b);
    };
    out.rut = lerp_field(rut_);
    out.ridge = lerp_field(ridge_);
    out.footprint = lerp_field(footprint_);
    out.wetness = lerp_field(wetness_);
    out.density = lerp_field(density_);
    out.direction = {lerp_field(dirX_), lerp_field(dirZ_)};
    return true;
}

DeformableGroundMip DeformableGround::build_reduced_mip() const {
    DeformableGroundMip mip;
    mip.columns = std::max(2U, (cols_ - 1U + 1U) / 2U + 1U);
    mip.rows = std::max(2U, (rows_ - 1U + 1U) / 2U + 1U);
    const float sx = static_cast<float>(cols_ - 1U) / static_cast<float>(mip.columns - 1U);
    const float sz = static_cast<float>(rows_ - 1U) / static_cast<float>(mip.rows - 1U);
    mip.x0 = x0_;
    mip.z0 = z0_;
    mip.dx = dx_ * sx;
    mip.dz = dz_ * sz;
    const std::size_t n = static_cast<std::size_t>(mip.columns) * mip.rows;
    mip.height.assign(n, 0.0F);
    mip.rut.assign(n, 0.0F);
    mip.wetness.assign(n, 0.0F);

    for (std::uint32_t j = 0; j < mip.rows; ++j) {
        const float fv = static_cast<float>(j) * sz;
        const int v0 = std::max(0, static_cast<int>(std::floor(fv)) - 1);
        const int v1 = std::min(static_cast<int>(rows_) - 1, static_cast<int>(std::ceil(fv)) + 2);
        for (std::uint32_t i = 0; i < mip.columns; ++i) {
            const float fu = static_cast<float>(i) * sx;
            const int u0 = std::max(0, static_cast<int>(std::floor(fu)) - 1);
            const int u1 = std::min(static_cast<int>(cols_) - 1, static_cast<int>(std::ceil(fu)) + 2);
            float total = 0.0F, peakRut = 0.0F, sumH = 0.0F, sumR = 0.0F, sumW = 0.0F;
            for (int v = v0; v <= v1; ++v) {
                for (int u = u0; u <= u1; ++u) {
                    const float w = (2.0F - std::abs(static_cast<float>(u) - fu)) *
                                    (2.0F - std::abs(static_cast<float>(v) - fv));
                    if (w <= 0.0F) continue;
                    const std::size_t p = idx(static_cast<std::uint32_t>(u), static_cast<std::uint32_t>(v));
                    total += w;
                    peakRut = std::max(peakRut, rut_[p]);
                    sumH += w * (baseHeight_[p] + deltaHeight_[p]);
                    sumR += w * rut_[p];
                    sumW += w * wetness_[p];
                }
            }
            const std::size_t dst = static_cast<std::size_t>(j) * mip.columns + i;
            if (total > 0.0F) {
                mip.height[dst] = sumH / total;
                mip.wetness[dst] = sumW / total;
                // Retain narrow wheel evidence even on coarser LOD vertices (GroundsJS rule).
                mip.rut[dst] = std::max(0.58F * peakRut, sumR / total);
            }
        }
    }
    return mip;
}

std::vector<std::uint8_t> DeformableGround::pack_imprint_rgba8() const {
    const std::size_t n = static_cast<std::size_t>(cols_) * rows_;
    std::vector<std::uint8_t> rgba(n * 4U);
    const auto h = [&](std::uint32_t i, std::uint32_t j) noexcept {
        const std::size_t k = idx(i, j);
        return baseHeight_[k] + deltaHeight_[k];
    };
    for (std::uint32_t j = 0; j < rows_; ++j) {
        for (std::uint32_t i = 0; i < cols_; ++i) {
            const std::uint32_t il = i > 0 ? i - 1 : i;
            const std::uint32_t ir = i + 1 < cols_ ? i + 1 : i;
            const std::uint32_t jb = j > 0 ? j - 1 : j;
            const std::uint32_t jt = j + 1 < rows_ ? j + 1 : j;
            const float sx = (h(il, j) - h(ir, j)) / (static_cast<float>(ir - il) * dx_);
            const float sz = (h(i, jb) - h(i, jt)) / (static_cast<float>(jt - jb) * dz_);
            const float inv = 1.0F / std::sqrt(sx * sx + 1.0F + sz * sz);
            const std::size_t k = idx(i, j);
            rgba[k * 4U + 0U] = static_cast<std::uint8_t>(std::clamp(std::lround(128.0F + 127.0F * sx * inv), 0L, 255L));
            rgba[k * 4U + 1U] = static_cast<std::uint8_t>(std::clamp(std::lround(128.0F + 127.0F * sz * inv), 0L, 255L));
            const float mask = std::max({rut_[k], footprint_[k], 0.54F * density_[k]});
            rgba[k * 4U + 2U] = static_cast<std::uint8_t>(std::clamp(std::lround(mask * 255.0F), 0L, 255L));
            rgba[k * 4U + 3U] = static_cast<std::uint8_t>(std::clamp(std::lround(wetness_[k] * 255.0F), 0L, 255L));
        }
    }
    return rgba;
}

} // namespace dve
