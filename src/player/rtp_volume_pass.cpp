#include "rtp_volume_pass.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace dve::player {

namespace {

struct Vec3f {
    float x{0.0F};
    float y{0.0F};
    float z{0.0F};
};

[[nodiscard]] inline Vec3f operator+(Vec3f a, Vec3f b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
[[nodiscard]] inline Vec3f operator-(Vec3f a, Vec3f b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
[[nodiscard]] inline Vec3f operator*(Vec3f a, float s) noexcept { return {a.x * s, a.y * s, a.z * s}; }

[[nodiscard]] inline float dot3(Vec3f a, Vec3f b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }

[[nodiscard]] inline Vec3f cross3(Vec3f a, Vec3f b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

[[nodiscard]] inline Vec3f normalize3(Vec3f v) noexcept {
    const float len = std::sqrt(dot3(v, v));
    if (len <= 1e-6F) return {0.0F, 0.0F, -1.0F};
    const float inv = 1.0F / len;
    return {v.x * inv, v.y * inv, v.z * inv};
}

[[nodiscard]] inline bool intersect_aabb(Vec3f ro, Vec3f rd, Vec3f bmin, Vec3f bmax,
                                         float& tNear, float& tFar) noexcept {
    float t0 = 0.001F;
    float t1 = 1e6F;
    const float o[3] = {ro.x, ro.y, ro.z};
    const float d[3] = {rd.x, rd.y, rd.z};
    const float mn[3] = {bmin.x, bmin.y, bmin.z};
    const float mx[3] = {bmax.x, bmax.y, bmax.z};
    for (int i = 0; i < 3; ++i) {
        if (std::abs(d[i]) < 1e-7F) {
            if (o[i] < mn[i] || o[i] > mx[i]) return false;
        } else {
            const float invD = 1.0F / d[i];
            float a = (mn[i] - o[i]) * invD;
            float b = (mx[i] - o[i]) * invD;
            if (a > b) std::swap(a, b);
            t0 = std::max(t0, a);
            t1 = std::min(t1, b);
            if (t0 > t1) return false;
        }
    }
    tNear = t0;
    tFar = t1;
    return true;
}

[[nodiscard]] inline float sample_grid_trilinear(const std::vector<float>& grid,
                                                 std::uint32_t gx, std::uint32_t gy, std::uint32_t gz,
                                                 float u, float v, float w) noexcept {
    const float fx = std::clamp(u * static_cast<float>(gx - 1U), 0.0F, static_cast<float>(gx - 1U));
    const float fy = std::clamp(v * static_cast<float>(gy - 1U), 0.0F, static_cast<float>(gy - 1U));
    const float fz = std::clamp(w * static_cast<float>(gz - 1U), 0.0F, static_cast<float>(gz - 1U));

    const std::uint32_t x0 = static_cast<std::uint32_t>(fx);
    const std::uint32_t y0 = static_cast<std::uint32_t>(fy);
    const std::uint32_t z0 = static_cast<std::uint32_t>(fz);
    const std::uint32_t x1 = std::min(x0 + 1U, gx - 1U);
    const std::uint32_t y1 = std::min(y0 + 1U, gy - 1U);
    const std::uint32_t z1 = std::min(z0 + 1U, gz - 1U);

    const float tx = fx - static_cast<float>(x0);
    const float ty = fy - static_cast<float>(y0);
    const float tz = fz - static_cast<float>(z0);

    const auto at = [&](std::uint32_t x, std::uint32_t y, std::uint32_t z) noexcept -> float {
        return grid[(static_cast<std::size_t>(z) * gy + y) * gx + x];
    };

    const float c00 = at(x0, y0, z0) + (at(x1, y0, z0) - at(x0, y0, z0)) * tx;
    const float c10 = at(x0, y1, z0) + (at(x1, y1, z0) - at(x0, y1, z0)) * tx;
    const float c01 = at(x0, y0, z1) + (at(x1, y0, z1) - at(x0, y0, z1)) * tx;
    const float c11 = at(x0, y1, z1) + (at(x1, y1, z1) - at(x0, y1, z1)) * tx;
    const float c0  = c00 + (c10 - c00) * ty;
    const float c1  = c01 + (c11 - c01) * ty;
    return c0 + (c1 - c0) * tz;
}

[[nodiscard]] inline Vec3f planckian_blackbody_rgb(float tempK) noexcept {
    if (tempK <= 700.0F) return {0.0F, 0.0F, 0.0F};
    const float t = std::clamp((tempK - 700.0F) / 1750.0F, 0.0F, 1.0F);
    const float r = std::clamp(0.45F + 1.95F * t, 0.0F, 2.4F);
    const float g = std::clamp(std::pow(t, 1.45F) * 1.65F, 0.0F, 1.8F);
    const float b = std::clamp(std::pow(std::max(0.0F, t - 0.35F) / 0.65F, 2.2F) * 1.15F, 0.0F, 1.2F);
    const float intensity = t * t * 3.8F;
    return {r * intensity, g * intensity, b * intensity};
}

[[nodiscard]] inline float aces_tonemap(float x) noexcept {
    x = std::max(0.0F, x);
    const float a = 2.51F;
    const float b = 0.03F;
    const float c = 2.43F;
    const float d = 0.59F;
    const float e = 0.14F;
    return std::clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0F, 1.0F);
}

[[nodiscard]] inline float srgb_to_linear(std::uint8_t c) noexcept {
    const float x = static_cast<float>(c) / 255.0F;
    return std::pow(x, 2.2F);
}

[[nodiscard]] inline std::uint8_t linear_to_srgb8(float x) noexcept {
    if (!std::isfinite(x)) return 0U;
    const float clamped = std::clamp(x, 0.0F, 1.0F);
    return static_cast<std::uint8_t>(std::round(std::pow(clamped, 1.0F / 2.2F) * 255.0F));
}

} // namespace

void composite_rtp_volume_rgba8(const dve::rtp::RtpVolumeView& volume,
                                const dve::render::PolygonCamera& camera,
                                Rgba8Image& image) noexcept {
    if (!volume.valid() || !image.valid()) {
        return;
    }

    const Vec3f ro{camera.position.x, camera.position.y, camera.position.z};
    const Vec3f target{camera.target.x, camera.target.y, camera.target.z};
    const Vec3f upHint{camera.up.x, camera.up.y, camera.up.z};
    const Vec3f fwd = normalize3(target - ro);
    const Vec3f right = normalize3(cross3(fwd, upHint));
    const Vec3f up = normalize3(cross3(right, fwd));

    const float aspect = static_cast<float>(image.width) / static_cast<float>(image.height);
    const float tanHalfFov = std::tan(0.5F * std::clamp(camera.verticalFieldOfViewRadians, 0.15F, 2.6F));

    const Vec3f bmin{volume.worldMin[0], volume.worldMin[1], volume.worldMin[2]};
    const Vec3f bmax{volume.worldMax[0], volume.worldMax[1], volume.worldMax[2]};
    const Vec3f invExt{
        1.0F / std::max(1e-4F, bmax.x - bmin.x),
        1.0F / std::max(1e-4F, bmax.y - bmin.y),
        1.0F / std::max(1e-4F, bmax.z - bmin.z)
    };

    constexpr int kSteps = 28;
    const float bbGain = std::clamp(volume.blackbodyIntensity * 0.08F, 0.25F, 3.5F);
    const float smokeAlbedo = std::clamp(volume.smokeAlbedo, 0.2F, 0.95F);

    for (std::uint32_t py = 0; py < image.height; ++py) {
        const float ndcY = 1.0F - 2.0F * (static_cast<float>(py) + 0.5F) / static_cast<float>(image.height);
        for (std::uint32_t px = 0; px < image.width; ++px) {
            const float ndcX = 2.0F * (static_cast<float>(px) + 0.5F) / static_cast<float>(image.width) - 1.0F;
            const Vec3f rd = normalize3(fwd + right * (ndcX * aspect * tanHalfFov) + up * (ndcY * tanHalfFov));

            float tNear = 0.0F;
            float tFar = 0.0F;
            if (!intersect_aabb(ro, rd, bmin, bmax, tNear, tFar)) {
                continue;
            }

            const float dt = (tFar - tNear) / static_cast<float>(kSteps);
            float transmittance = 1.0F;
            Vec3f accum{0.0F, 0.0F, 0.0F};

            for (int s = 0; s < kSteps && transmittance > 0.01F; ++s) {
                const float t = tNear + (static_cast<float>(s) + 0.5F) * dt;
                const Vec3f p = ro + rd * t;
                const float u = (p.x - bmin.x) * invExt.x;
                const float v = (p.y - bmin.y) * invExt.y;
                const float w = (p.z - bmin.z) * invExt.z;

                const float dens = sample_grid_trilinear(volume.density, volume.gridX, volume.gridY, volume.gridZ, u, v, w);
                const float tempK = sample_grid_trilinear(volume.tempK, volume.gridX, volume.gridY, volume.gridZ, u, v, w);

                if (dens < 0.004F && tempK <= 700.0F) {
                    continue;
                }

                const float sigmaT = dens * 3.8F;
                const float stepTrans = std::exp(-sigmaT * dt);
                const float alpha = 1.0F - stepTrans;

                // Soft directional sun-lit smoke scattering
                const float sunShade = 0.42F + 0.58F * std::clamp(v * 0.85F + u * 0.25F, 0.0F, 1.0F);
                Vec3f scatter{
                    smokeAlbedo * sunShade * 0.95F,
                    smokeAlbedo * sunShade * 0.96F,
                    smokeAlbedo * sunShade * 1.00F
                };

                Vec3f emit{0.0F, 0.0F, 0.0F};
                if (volume.combustionEnabled && tempK > 700.0F) {
                    emit = planckian_blackbody_rgb(tempK) * bbGain;
                }

                accum.x += transmittance * (scatter.x * alpha + emit.x * dt);
                accum.y += transmittance * (scatter.y * alpha + emit.y * dt);
                accum.z += transmittance * (scatter.z * alpha + emit.z * dt);
                transmittance *= stepTrans;
            }

            const float coverage = 1.0F - transmittance;
            if (coverage <= 0.002F && accum.x <= 0.002F && accum.y <= 0.002F && accum.z <= 0.002F) {
                continue;
            }

            const std::size_t off = (static_cast<std::size_t>(py) * image.width + px) * 4U;
            const float bgR = srgb_to_linear(image.pixels[off + 0U]);
            const float bgG = srgb_to_linear(image.pixels[off + 1U]);
            const float bgB = srgb_to_linear(image.pixels[off + 2U]);

            const float outR = aces_tonemap(bgR * transmittance + accum.x);
            const float outG = aces_tonemap(bgG * transmittance + accum.y);
            const float outB = aces_tonemap(bgB * transmittance + accum.z);

            image.pixels[off + 0U] = linear_to_srgb8(outR);
            image.pixels[off + 1U] = linear_to_srgb8(outG);
            image.pixels[off + 2U] = linear_to_srgb8(outB);
        }
    }
}

} // namespace dve::player
