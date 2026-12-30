#include "dve/render/heightfield_gpu_sync.hpp"

#include <algorithm>
#include <cstddef>
#include <bit>
#include <cmath>
#include <span>

namespace dve::render {
namespace {

std::uint16_t float_to_half(float value) noexcept {
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
    const std::uint32_t sign = (bits >> 16U) & 0x8000U;
    const std::int32_t exp = static_cast<std::int32_t>((bits >> 23U) & 0xFFU) - 127 + 15;
    std::uint32_t mant = bits & 0x007FFFFFU;
    if (exp >= 31) {
        // NaN (nonzero mantissa) stays NaN; only true infinity maps to half inf.
        return static_cast<std::uint16_t>(sign | (mant != 0U ? 0x7E00U : 0x7C00U));
    }
    if (exp <= 0) {
        if (exp < -10) return static_cast<std::uint16_t>(sign);
        mant |= 0x00800000U;
        const std::uint32_t shift = static_cast<std::uint32_t>(14 - exp);
        return static_cast<std::uint16_t>(sign | (mant >> shift));
    }
    return static_cast<std::uint16_t>(sign | (static_cast<std::uint32_t>(exp) << 10U) | (mant >> 13U));
}

bool ensure_rgba16f_texture(rhi::IDevice& device, rhi::TextureHandle& texture, rhi::TextureViewHandle& view,
                            std::uint32_t& curW, std::uint32_t& curH,
                            std::uint32_t w, std::uint32_t h, const char* name, std::string* error) {
    if (texture && curW == w && curH == h) return true;
    if (view) { (void)device.destroy_texture_view(view); view = {}; }
    if (texture) { (void)device.destroy_texture(texture); texture = {}; }
    curW = 0U;
    curH = 0U;

    rhi::TextureDesc td{};
    td.width = w;
    td.height = h;
    td.format = rhi::TextureFormat::RGBA16Float;
    td.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination | rhi::TextureUsage::CopySource;
    td.initialState = rhi::ResourceState::ShaderRead;
    td.debugName = name;
    texture = device.create_texture(td, error);
    if (!texture) return false;

    rhi::TextureViewDesc vd{};
    vd.texture = texture;
    vd.debugName = name;
    view = device.create_texture_view(vd, error);
    if (!view) {
        (void)device.destroy_texture(texture);
        texture = {};
        return false;
    }
    curW = w;
    curH = h;
    return true;
}

} // namespace

GroundGpuTexture::GroundGpuTexture(rhi::IDevice& device) : device_(device) {}
GroundGpuTexture::~GroundGpuTexture() { shutdown(); }

void GroundGpuTexture::shutdown() noexcept {
    if (view_) { (void)device_.destroy_texture_view(view_); view_ = {}; }
    if (texture_) { (void)device_.destroy_texture(texture_); texture_ = {}; }
    width_ = height_ = 0U;
    std::vector<std::uint16_t>().swap(staging_);
}

bool GroundGpuTexture::upload(const DeformableGround& ground, std::string* error) {
    const std::uint32_t w = ground.columns();
    const std::uint32_t h = ground.rows();
    if (w < 2U || h < 2U) {
        if (error) *error = "GroundGpuTexture requires at least 2x2 ground grid";
        return false;
    }
    if (!ensure_rgba16f_texture(device_, texture_, view_, width_, height_, w, h,
                                "deformable_ground_rgba16f", error)) {
        return false;
    }
    staging_.resize(static_cast<std::size_t>(w) * h * 4U);
    const float dx = ground.dx();
    const float dz = ground.dz();
    const float x0 = ground.x0();
    const float z0 = ground.z0();
    const float maxX = x0 + static_cast<float>(w - 1U) * dx;
    const float maxZ = z0 + static_cast<float>(h - 1U) * dz;
    for (std::uint32_t r = 0U; r < h; ++r) {
        const float wz = (r + 1U == h) ? std::nextafter(maxZ, z0) : (z0 + static_cast<float>(r) * dz);
        for (std::uint32_t c = 0U; c < w; ++c) {
            const float wx = (c + 1U == w) ? std::nextafter(maxX, x0) : (x0 + static_cast<float>(c) * dx);
            GroundQueryResult q{};
            if (!ground.query(wx, wz, q)) {
                if (error) *error = "GroundGpuTexture: query failed at border cell";
                return false;
            }
            const std::size_t o = (static_cast<std::size_t>(r) * w + c) * 4U;
            staging_[o + 0U] = float_to_half(q.height);
            staging_[o + 1U] = float_to_half(q.normal.x);
            staging_[o + 2U] = float_to_half(q.normal.z);
            staging_[o + 3U] = float_to_half(std::max(q.rut, q.footprint));
        }
    }
    return device_.write_texture(texture_, 0U, 0U, std::as_bytes(std::span(staging_)),
                                 static_cast<std::size_t>(w) * 8U, error);
}

CarvingGpuTexture::CarvingGpuTexture(rhi::IDevice& device) : device_(device) {}
CarvingGpuTexture::~CarvingGpuTexture() { shutdown(); }

void CarvingGpuTexture::shutdown() noexcept {
    if (view_) { (void)device_.destroy_texture_view(view_); view_ = {}; }
    if (texture_) { (void)device_.destroy_texture(texture_); texture_ = {}; }
    width_ = height_ = 0U;
    std::vector<std::uint16_t>().swap(staging_);
}

bool CarvingGpuTexture::upload(const CarvingStock& stock, float referenceHeight, std::string* error) {
    const std::uint32_t w = stock.size_x();
    const std::uint32_t h = stock.size_z();
    if (w < 2U || h < 2U) {
        if (error) *error = "CarvingGpuTexture requires at least 2x2 stock grid";
        return false;
    }
    if (!std::isfinite(referenceHeight)) {
        if (error) *error = "CarvingGpuTexture referenceHeight must be finite";
        return false;
    }
    if (!ensure_rgba16f_texture(device_, texture_, view_, width_, height_, w, h,
                                "carving_stock_rgba16f", error)) {
        return false;
    }
    staging_.resize(static_cast<std::size_t>(w) * h * 4U);
    const float inv2Dx = 0.5F / std::max(stock.dx(), 1.0e-5F);
    const float inv2Dz = 0.5F / std::max(stock.dz(), 1.0e-5F);
    for (std::uint32_t z = 0U; z < h; ++z) {
        const std::uint32_t zn = z > 0U ? z - 1U : z;
        const std::uint32_t zp = z + 1U < h ? z + 1U : z;
        for (std::uint32_t x = 0U; x < w; ++x) {
            const std::uint32_t xn = x > 0U ? x - 1U : x;
            const std::uint32_t xp = x + 1U < w ? x + 1U : x;
            const float center = stock.height_at(x, z);
            const float dhdx = (stock.height_at(xp, z) - stock.height_at(xn, z)) * inv2Dx;
            const float dhdz = (stock.height_at(x, zp) - stock.height_at(x, zn)) * inv2Dz;
            const float invLen = 1.0F / std::sqrt(dhdx * dhdx + 1.0F + dhdz * dhdz);
            const std::size_t o = (static_cast<std::size_t>(z) * w + x) * 4U;
            staging_[o + 0U] = float_to_half(center);
            staging_[o + 1U] = float_to_half(-dhdx * invLen);
            staging_[o + 2U] = float_to_half(-dhdz * invLen);
            staging_[o + 3U] = float_to_half(std::max(0.0F, referenceHeight - center));
        }
    }
    return device_.write_texture(texture_, 0U, 0U, std::as_bytes(std::span(staging_)),
                                 static_cast<std::size_t>(w) * 8U, error);
}

} // namespace dve::render
