// the CPU twin of ColorUntiledVP, for the reference
// renderer and the parity test. Same taps and hash as sample_voxel_image_untiled.
#include "dve/voxel_textures.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "ground_hl.hpp"

namespace dve {

Float4 sample_voxel_image_untiled_vp(const VoxelNormalMap& image, float u, float v, float level, float band, int projection,
                                     float meanLum, float sharpen) noexcept {
    if (!std::isfinite(u) || !std::isfinite(v) || std::abs(u) > 1.0e9F || std::abs(v) > 1.0e9F)
        return sample_voxel_image(image, u, v, level);
    if (!(band > 0.0F)) return sample_voxel_image(image, u, v, level);
    band = std::min(band, 0.5F);
    const float qx = u - 0.5F, qy = v - 0.5F, jx = std::floor(qx), jy = std::floor(qy);
    const auto blend = [&](float t) { const float s = std::clamp((t - 0.5F) / (2.0F * band) + 0.5F, 0.0F, 1.0F); return s * s * (3.0F - 2.0F * s); };
    const float bx = blend(qx - jx), by = blend(qy - jy);
    float w[4]; Float4 tap[4];
    for (int k = 0; k < 4; ++k) {
        const int a = k & 1, b = k >> 1;
        w[k] = (a ? bx : 1.0F - bx) * (b ? by : 1.0F - by);
        const auto tx = static_cast<std::int64_t>(jx) + a, ty = static_cast<std::int64_t>(jy) + b;
        std::uint32_t h = static_cast<std::uint32_t>(tx) * 0x8da6b343U ^ static_cast<std::uint32_t>(ty) * 0xd8163841U ^ static_cast<std::uint32_t>(projection + 1) * 0xcb1ab31fU;
        const auto next = [&] { h ^= h >> 16; h *= 0x7feb352dU; h ^= h >> 15; h *= 0x846ca68bU; h ^= h >> 16; return static_cast<float>(h >> 8) / 16777216.0F; };
        const float ox = next(), oy = next();
        tap[k] = w[k] > 0.0F ? sample_voxel_image(image, u + ox, v + oy, level) : Float4{};
    }
    const auto vp = ground_hl::UntiledVpWeights(w[0], w[1], w[2], w[3], sharpen);
    const float ws[4]{vp.w0, vp.w1, vp.w2, vp.w3};
    Float4 sum{0.0F, 0.0F, 0.0F, 0.0F};
    for (int k = 0; k < 4; ++k) { sum.x += ws[k] * tap[k].x; sum.y += ws[k] * tap[k].y; sum.z += ws[k] * tap[k].z; sum.w += ws[k] * tap[k].w; }
    const float lift = ground_hl::UntiledVpLift(0.2126F * sum.x + 0.7152F * sum.y + 0.0722F * sum.z, meanLum, vp.gain);
    return Float4{std::max(sum.x + lift, 0.0F), std::max(sum.y + lift, 0.0F), std::max(sum.z + lift, 0.0F), sum.w};
}

} // namespace dve
