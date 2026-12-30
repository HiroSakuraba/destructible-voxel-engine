#include "dve/render/octahedral_impostor.hpp"

#include <algorithm>
#include <cmath>

namespace dve::render {
namespace {

float sign_nz(float v) noexcept { return v >= 0.0F ? 1.0F : -1.0F; }

float dot3(Float3 a, Float3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }

Float3 cross3(Float3 a, Float3 b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

Float3 normalize3(Float3 v) noexcept {
    const double lenSq = static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y +
                         static_cast<double>(v.z) * v.z;
    if (!(lenSq > 1e-20) || !std::isfinite(lenSq)) return {0.0F, 1.0F, 0.0F};
    const double inv = 1.0 / std::sqrt(lenSq);
    return {static_cast<float>(v.x * inv), static_cast<float>(v.y * inv),
            static_cast<float>(v.z * inv)};
}

float frac01(float x) noexcept { return x - std::floor(x); }

bool in_unit_uv(Float2 uv) noexcept {
    return uv.x >= 0.0F && uv.x <= 1.0F && uv.y >= 0.0F && uv.y <= 1.0F;
}

} // namespace

ImpostorLodDecision select_impostor_lod(float distanceMeters,
                                         const ImpostorLodConfig& config) noexcept {
    ImpostorLodDecision d{};
    if (!config.enabled || !std::isfinite(distanceMeters) || distanceMeters < 0.0F) {
        d.tier = ImpostorLodTier::RealMesh;
        d.meshFade01 = 1.0F;
        d.highTierFade01 = 1.0F;
        return d;
    }
    const auto finite_or = [](float v, float fallback) noexcept {
        return std::isfinite(v) ? v : fallback;
    };
    const float halfBand = std::max(finite_or(config.transitionBandMeters, 0.0F), 0.0F) * 0.5F;
    const float sw = std::max(finite_or(config.switchDistanceMeters, 50.0F), 1.0F);
    const float stdDist = std::max(finite_or(config.standardDistanceMeters, sw + halfBand),
                                   sw + halfBand);

    if (distanceMeters <= sw - halfBand) {
        d.tier = ImpostorLodTier::RealMesh;
        d.meshFade01 = 1.0F;
        d.highTierFade01 = 1.0F;
        return d;
    }
    if (distanceMeters >= stdDist + halfBand) {
        d.tier = ImpostorLodTier::StandardImpostor;
        d.meshFade01 = 0.0F;
        d.highTierFade01 = 0.0F;
        return d;
    }
    if (distanceMeters < sw + halfBand) {
        const float t = halfBand > 1e-5F ? std::clamp((distanceMeters - (sw - halfBand)) / (2.0F * halfBand), 0.0F, 1.0F) : 1.0F;
        d.meshFade01 = 1.0F - t;
        d.highTierFade01 = 1.0F;
        d.tier = t < 0.5F ? ImpostorLodTier::RealMesh : ImpostorLodTier::HighImpostor;
        return d;
    }
    if (distanceMeters <= stdDist - halfBand) {
        d.tier = ImpostorLodTier::HighImpostor;
        d.meshFade01 = 0.0F;
        d.highTierFade01 = 1.0F;
        return d;
    }
    const float t = halfBand > 1e-5F ? std::clamp((distanceMeters - (stdDist - halfBand)) / (2.0F * halfBand), 0.0F, 1.0F) : 1.0F;
    d.meshFade01 = 0.0F;
    d.highTierFade01 = 1.0F - t;
    d.tier = t < 0.5F ? ImpostorLodTier::HighImpostor : ImpostorLodTier::StandardImpostor;
    return d;
}

Float2 oct_encode(Float3 n) noexcept {
    const float l1 = std::abs(n.x) + std::abs(n.y) + std::abs(n.z);
    if (!(l1 > 1e-20F) || !std::isfinite(l1)) return {0.0F, 0.0F};
    n.x /= l1;
    n.y /= l1;
    n.z /= l1;
    Float2 p{n.x, n.z};
    if (n.y < 0.0F) {
        const float px = (1.0F - std::abs(p.y)) * sign_nz(p.x);
        const float py = (1.0F - std::abs(p.x)) * sign_nz(p.y);
        p = {px, py};
    }
    return p;
}

Float3 oct_decode(Float2 e) noexcept {
    Float3 v{e.x, 1.0F - std::abs(e.x) - std::abs(e.y), e.y};
    if (v.y < 0.0F) {
        const float vx = (1.0F - std::abs(v.z)) * sign_nz(v.x);
        const float vz = (1.0F - std::abs(v.x)) * sign_nz(v.z);
        v.x = vx;
        v.z = vz;
    }
    return normalize3(v);
}

Float2 hemi_oct_encode(Float3 d) noexcept {
    if (!std::isfinite(d.x) || !std::isfinite(d.y) || !std::isfinite(d.z)) return {0.5F, 0.5F};
    d.y = std::max(d.y, 0.0F);
    const float l1 = std::abs(d.x) + d.y + std::abs(d.z);
    if (!(l1 > 1e-20F) || !std::isfinite(l1)) return {0.5F, 0.5F};
    d.x /= l1;
    d.y /= l1;
    d.z /= l1;
    return {(d.x + d.z) * 0.5F + 0.5F, (d.x - d.z) * 0.5F + 0.5F};
}

Float3 hemi_oct_decode(Float2 uv) noexcept {
    const float ox = uv.x * 2.0F - 1.0F;
    const float oy = uv.y * 2.0F - 1.0F;
    const float px = (ox + oy) * 0.5F;
    const float pz = (ox - oy) * 0.5F;
    return normalize3({px, 1.0F - std::abs(px) - std::abs(pz), pz});
}

Float3 impostor_frame_direction(std::uint32_t cellX, std::uint32_t cellY,
                                std::uint32_t gridSize) noexcept {
    const std::uint32_t n = std::clamp(gridSize, 2U, 4096U);
    const float denom = static_cast<float>(n - 1U);
    return hemi_oct_decode({static_cast<float>(std::min(cellX, n - 1U)) / denom,
                            static_cast<float>(std::min(cellY, n - 1U)) / denom});
}

ImpostorBasis impostor_frame_basis(Float3 forward) noexcept {
    const Float3 f = normalize3(forward);
    const Float3 refUp = std::abs(f.y) > 0.999F ? Float3{0.0F, 0.0F, -1.0F} : Float3{0.0F, 1.0F, 0.0F};
    const Float3 r = normalize3(cross3(refUp, f));
    const Float3 u = cross3(f, r);
    return {f, r, u};
}

ImpostorFrameSelection select_impostor_frames(Float3 viewDir, std::uint32_t gridSize) noexcept {
    const std::uint32_t n = std::clamp(gridSize, 2U, 4096U);
    const float scale = static_cast<float>(n - 1U);
    const Float2 enc = hemi_oct_encode(viewDir);
    const float gx = std::clamp(enc.x * scale, 0.0F, scale);
    const float gy = std::clamp(enc.y * scale, 0.0F, scale);
    const std::uint32_t bx = std::min(static_cast<std::uint32_t>(std::floor(gx)), n - 2U);
    const std::uint32_t by = std::min(static_cast<std::uint32_t>(std::floor(gy)), n - 2U);
    const float fx = gx - static_cast<float>(bx);
    const float fy = gy - static_cast<float>(by);

    ImpostorFrameSelection sel{};
    if (fx + fy < 1.0F) {
        sel.cells = {{{bx, by}, {bx + 1U, by}, {bx, by + 1U}}};
        sel.weights = {1.0F - fx - fy, fx, fy};
    } else {
        sel.cells = {{{bx + 1U, by + 1U}, {bx + 1U, by}, {bx, by + 1U}}};
        sel.weights = {fx + fy - 1.0F, 1.0F - fy, 1.0F - fx};
    }
    return sel;
}

std::array<std::uint32_t, 2> pick_impostor_frame(Float3 viewDir,
                                                 std::uint32_t gridSize,
                                                 float xi) noexcept {
    const ImpostorFrameSelection sel = select_impostor_frames(viewDir, gridSize);
    float w0 = sel.weights[0] * sel.weights[0];
    float w1 = sel.weights[1] * sel.weights[1];
    float w2 = sel.weights[2] * sel.weights[2];
    w0 *= w0;
    w1 *= w1;
    w2 *= w2;
    const float sum = w0 + w1 + w2;
    if (sum <= 1e-20F) return sel.cells[0];
    w0 /= sum;
    w1 /= sum;
    const float u = std::clamp(xi, 0.0F, 1.0F);
    if (u < w0) return sel.cells[0];
    if (u < w0 + w1) return sel.cells[1];
    return sel.cells[2];
}

float evaluate_impostor_visibility(float a, Float3 b, Float3 lightDir) noexcept {
    const Float3 l = normalize3(lightDir);
    return std::clamp(a + dot3(b, l), 0.0F, 1.0F);
}

ImpostorMarchHit march_impostor_frame(const ImpostorMarchParams& params,
                                      std::uint32_t cellX,
                                      std::uint32_t cellY,
                                      Float3 rayOrigin,
                                      Float3 rayDir,
                                      const ImpostorDepthSampler& sampler) {
    ImpostorMarchHit miss{};
    if (!sampler || !std::isfinite(params.radius) || !(params.radius > 0.0F) ||
        !std::isfinite(params.tMin) || !std::isfinite(params.tMax) ||
        !(params.tMax > params.tMin) ||
        !std::isfinite(rayOrigin.x) || !std::isfinite(rayOrigin.y) || !std::isfinite(rayOrigin.z) ||
        !std::isfinite(rayDir.x) || !std::isfinite(rayDir.y) || !std::isfinite(rayDir.z) ||
        !std::isfinite(params.center.x) || !std::isfinite(params.center.y) ||
        !std::isfinite(params.center.z) || !std::isfinite(params.bias) ||
        !std::isfinite(params.threshold)) return miss;

    const Float3 f = impostor_frame_direction(cellX, cellY, params.gridSize);
    const ImpostorBasis basis = impostor_frame_basis(f);
    const float invR = 1.0F / params.radius;
    const float s = 0.5F * invR;
    const Float3 q0{rayOrigin.x - params.center.x, rayOrigin.y - params.center.y, rayOrigin.z - params.center.z};

    const Float3 a{dot3(q0, basis.right) * s + 0.5F, dot3(q0, basis.up) * s + 0.5F, dot3(q0, basis.forward) * invR};
    const Float3 b{dot3(rayDir, basis.right) * s, dot3(rayDir, basis.up) * s, dot3(rayDir, basis.forward) * invR};

    const float shell = (std::isfinite(params.shellThickness) && params.shellThickness > 0.0F)
                            ? params.shellThickness : 0.12F;
    const float thick = (params.frontOnly && !params.layered && std::isfinite(params.shellThickness))
                            ? params.shellThickness : 0.0F;
    int steps = std::clamp(params.steps, 1, 100000);
    if (params.frontOnly) {
        const double depthSpan = std::abs(static_cast<double>(b.z)) *
                                 (static_cast<double>(params.tMax) - params.tMin);
        const double neededD = std::ceil(depthSpan / (0.8 * shell));
        const int needed = static_cast<int>(std::clamp(neededD, 0.0, 100000.0));
        steps = std::clamp(needed, std::min(6, steps), steps);
    }

    const auto is_solid = [&](Float3 p) -> bool {
        const Float2 uv{p.x, p.y};
        if (!in_unit_uv(uv)) return false;
        const ImpostorSample smp = sampler(cellX, cellY, uv);
        return smp.coverage > 0.02F && p.z <= smp.depth - params.bias &&
               (thick <= 0.0F || p.z >= smp.depth - thick);
    };

    const auto eval_at = [&](float t) -> Float3 {
        return {a.x + b.x * t, a.y + b.y * t, a.z + b.z * t};
    };

    const float dt = (params.tMax - params.tMin) / static_cast<float>(steps);
    float tPrev = params.tMin;
    bool inside = false;
    float thr = std::clamp(params.threshold, 0.0F, 0.999999F);
    float nextLayerZ = -1e9F;

    for (int i = 0; i <= steps; ++i) {
        const float t = params.tMin + dt * static_cast<float>(i);
        const Float3 sp = eval_at(t);
        const bool solid = is_solid(sp);
        if (params.layered && inside && solid && sp.z <= nextLayerZ) {
            thr = frac01(thr + 0.6180339887F);
            const ImpostorSample smp = sampler(cellX, cellY, {sp.x, sp.y});
            if (smp.coverage > thr) {
                return {true, t, {sp.x, sp.y}, {cellX, cellY}};
            }
            nextLayerZ = sp.z - shell;
            continue;
        }
        if (params.frontOnly && (inside || i == 0)) {
            inside = solid;
            if (params.layered && solid && i == 0) nextLayerZ = sp.z - shell;
            tPrev = t;
            continue;
        }
        if (solid) {
            float lo = tPrev;
            float hi = t;
            if (i > 0) {
                for (int k = 0; k < 6; ++k) {
                    const float mid = 0.5F * (lo + hi);
                    if (is_solid(eval_at(mid))) hi = mid;
                    else lo = mid;
                }
            }
            const Float3 sc = eval_at(hi);
            const ImpostorSample smp = sampler(cellX, cellY, {sc.x, sc.y});
            if (smp.coverage > thr) {
                return {true, hi, {sc.x, sc.y}, {cellX, cellY}};
            }
            if (!params.frontOnly) return miss;
            inside = true;
            nextLayerZ = sc.z - shell;
        }
        tPrev = t;
    }
    return miss;
}

} // namespace dve::render
