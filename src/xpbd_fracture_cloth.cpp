#include "dve/xpbd_fracture_cloth.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace dve {
namespace {

[[nodiscard]] float finite_or(float x, float fb) noexcept { return std::isfinite(x) ? x : fb; }
[[nodiscard]] float clamp_finite(float x, float lo, float hi, float fb) noexcept {
    return std::clamp(finite_or(x, fb), lo, hi);
}
[[nodiscard]] ClothFabricSpec sanitize_fabric(ClothFabricSpec spec) noexcept {
    spec.arealDensityKgPerM2 = clamp_finite(spec.arealDensityKgPerM2, 0.01F, 10.0F, 0.18F);
    spec.stretchCompliance = clamp_finite(spec.stretchCompliance, 0.0F, 1.0F, 1e-5F);
    spec.bendCompliance = clamp_finite(spec.bendCompliance, 0.0F, 1.0F, 2e-3F);
    spec.airDragCoeff = clamp_finite(spec.airDragCoeff, 0.0F, 10.0F, 0.45F);
    spec.airLiftCoeff = clamp_finite(spec.airLiftCoeff, 0.0F, 10.0F, 0.15F);
    spec.tearStrainThreshold = clamp_finite(spec.tearStrainThreshold, 0.0F, 100.0F, 0.35F);
    spec.damping = clamp_finite(spec.damping, 0.0F, 10.0F, 0.02F);
    return spec;
}
[[nodiscard]] Float3 add3(const Float3& a, const Float3& b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
[[nodiscard]] Float3 sub3(const Float3& a, const Float3& b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
[[nodiscard]] Float3 scale3(const Float3& a, float s) noexcept { return {a.x * s, a.y * s, a.z * s}; }
[[nodiscard]] float dot3(const Float3& a, const Float3& b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
[[nodiscard]] Float3 cross3(const Float3& a, const Float3& b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
[[nodiscard]] float len3(const Float3& v) noexcept { return std::sqrt(std::max(dot3(v, v), 0.0F)); }
[[nodiscard]] Float3 normalize_or(const Float3& v, const Float3& fb) noexcept {
    const float l = len3(v);
    return (l > 1e-6F) ? scale3(v, 1.0F / l) : fb;
}

[[nodiscard]] float next_rand(std::uint32_t& state) noexcept {
    state ^= state << 13U;
    state ^= state >> 17U;
    state ^= state << 5U;
    return static_cast<float>(state >> 8U) * (1.0F / 16777216.0F);
}

}  // namespace

ClothFabricSpec cloth_fabric_spec(ClothFabricPreset preset) noexcept {
    switch (preset) {
        case ClothFabricPreset::Silk:    return {preset, 0.07F, 3e-5F, 1.5e-2F, 0.55F, 0.22F, 0.25F, 0.015F};
        case ClothFabricPreset::Cotton:  return {preset, 0.18F, 1e-5F, 4.0e-3F, 0.45F, 0.15F, 0.35F, 0.020F};
        case ClothFabricPreset::Denim:   return {preset, 0.42F, 3e-6F, 6.0e-4F, 0.38F, 0.10F, 0.55F, 0.030F};
        case ClothFabricPreset::Canvas:  return {preset, 0.36F, 4e-6F, 9.0e-4F, 0.42F, 0.12F, 0.50F, 0.025F};
        case ClothFabricPreset::Leather: return {preset, 0.95F, 1e-6F, 2.0e-4F, 0.28F, 0.06F, 0.70F, 0.045F};
        case ClothFabricPreset::Wool:    return {preset, 0.32F, 2e-5F, 2.0e-3F, 0.50F, 0.14F, 0.40F, 0.035F};
        case ClothFabricPreset::Nylon:   return {preset, 0.11F, 8e-6F, 8.0e-3F, 0.60F, 0.25F, 0.45F, 0.015F};
    }
    return {};
}

XpbdClothMesh XpbdClothMesh::make_grid(
    std::uint32_t cols,
    std::uint32_t rows,
    float widthMeters,
    float heightMeters,
    const Float3& topLeftOrigin,
    ClothFabricPreset fabric) {
    XpbdClothMesh m{};
    m.fabric_ = cloth_fabric_spec(fabric);
    const std::uint32_t c = std::clamp(cols, 2U, 128U);
    const std::uint32_t r = std::clamp(rows, 2U, 128U);
    const float w = std::clamp(finite_or(widthMeters, 1.0F), 0.05F, 50.0F);
    const float h = std::clamp(finite_or(heightMeters, 1.0F), 0.05F, 50.0F);
    const std::size_t nVerts = static_cast<std::size_t>(c) * r;

    m.pos_.resize(nVerts);
    m.prevPos_.resize(nVerts);
    m.vel_.assign(nVerts, {});
    m.holdStiffness_.assign(nVerts, 0.0F);
    m.holdTarget_.resize(nVerts);

    const float totalMass = m.fabric_.arealDensityKgPerM2 * w * h;
    const float vertMass = std::max(totalMass / static_cast<float>(nVerts), 1e-4F);
    m.invMass_.assign(nVerts, 1.0F / vertMass);

    const float dx = w / static_cast<float>(c - 1U);
    const float dy = h / static_cast<float>(r - 1U);
    for (std::uint32_t j = 0U; j < r; ++j) {
        for (std::uint32_t i = 0U; i < c; ++i) {
            const std::size_t idx = static_cast<std::size_t>(j) * c + i;
            m.pos_[idx] = {
                finite_or(topLeftOrigin.x, 0.0F) + static_cast<float>(i) * dx,
                finite_or(topLeftOrigin.y, 1.0F) - static_cast<float>(j) * dy,
                finite_or(topLeftOrigin.z, 0.0F),
            };
            m.prevPos_[idx] = m.pos_[idx];
            m.holdTarget_[idx] = m.pos_[idx];
        }
    }

    auto vIdx = [c](std::uint32_t x, std::uint32_t y) { return y * c + x; };
    const float diag = std::sqrt(dx * dx + dy * dy);
    for (std::uint32_t j = 0U; j < r; ++j) {
        for (std::uint32_t i = 0U; i < c; ++i) {
            if (i + 1U < c) m.edges_.push_back({vIdx(i, j), vIdx(i + 1U, j), dx, false});
            if (j + 1U < r) m.edges_.push_back({vIdx(i, j), vIdx(i, j + 1U), dy, false});
            if (i + 1U < c && j + 1U < r) {
                m.edges_.push_back({vIdx(i, j), vIdx(i + 1U, j + 1U), diag, false});
                m.edges_.push_back({vIdx(i + 1U, j), vIdx(i, j + 1U), diag, false});
                m.tris_.insert(m.tris_.end(), {vIdx(i, j), vIdx(i + 1U, j), vIdx(i + 1U, j + 1U),
                                               vIdx(i, j), vIdx(i + 1U, j + 1U), vIdx(i, j + 1U)});
            }
            if (i + 2U < c) m.bends_.push_back({vIdx(i, j), vIdx(i + 2U, j), 2.0F * dx});
            if (j + 2U < r) m.bends_.push_back({vIdx(i, j), vIdx(i, j + 2U), 2.0F * dy});
        }
    }
    return m;
}

void XpbdClothMesh::set_fabric(const ClothFabricSpec& spec) noexcept {
    fabric_ = sanitize_fabric(spec);
}

void XpbdClothMesh::set_vertex_hold(std::uint32_t vertexIndex, float holdStiffness, const Float3& targetPos) noexcept {
    if (vertexIndex >= pos_.size()) return;
    holdStiffness_[vertexIndex] = finite_or(holdStiffness, 0.0F);
    holdTarget_[vertexIndex] = {finite_or(targetPos.x, 0.0F), finite_or(targetPos.y, 0.0F), finite_or(targetPos.z, 0.0F)};
}

ClothStepStats XpbdClothMesh::step(
    float dtSeconds,
    const Float3& gravity,
    const Float3& windVelocity,
    std::span<const ClothColliderSphere> spheres,
    float groundPlaneY,
    std::uint32_t substeps) {
    ClothStepStats stats{};
    const float totalDt = std::clamp(finite_or(dtSeconds, 0.0F), 0.0F, 0.05F);
    if (totalDt <= 0.0F || pos_.empty()) return stats;

    const std::uint32_t steps = std::clamp(substeps, 1U, 16U);
    const float dt = totalDt / static_cast<float>(steps);
    const float invDt2 = 1.0F / (dt * dt);
    const Float3 g{finite_or(gravity.x, 0.0F), finite_or(gravity.y, -9.81F), finite_or(gravity.z, 0.0F)};
    const Float3 wind{finite_or(windVelocity.x, 0.0F), finite_or(windVelocity.y, 0.0F), finite_or(windVelocity.z, 0.0F)};
    const float groundY = finite_or(groundPlaneY, -1e6F);

    std::vector<Float3> aeroForce(pos_.size());

    for (std::uint32_t s = 0U; s < steps; ++s) {
        std::fill(aeroForce.begin(), aeroForce.end(), Float3{});
        // Aerodynamic triangle drag & lift from wind
        const std::size_t nTri = tris_.size() / 3U;
        for (std::size_t t = 0U; t < nTri; ++t) {
            const std::uint32_t i0 = tris_[t * 3U + 0U];
            const std::uint32_t i1 = tris_[t * 3U + 1U];
            const std::uint32_t i2 = tris_[t * 3U + 2U];
            const Float3 vTri = scale3(add3(add3(vel_[i0], vel_[i1]), vel_[i2]), 1.0F / 3.0F);
            const Float3 vRel = sub3(wind, vTri);
            const float vSpeed = len3(vRel);
            if (vSpeed < 1e-4F) continue;
            const Float3 crossN = cross3(sub3(pos_[i1], pos_[i0]), sub3(pos_[i2], pos_[i0]));
            const float area2 = len3(crossN);
            if (area2 < 1e-6F) continue;
            const Float3 n = scale3(crossN, 1.0F / area2);
            const float area = 0.5F * area2;
            const float vn = dot3(vRel, n);
            // Air density ~1.225 kg/m^3 -> 0.5 * rho * area * vRel * |vn|
            const float dragMag = 0.6125F * area * fabric_.airDragCoeff * vn * std::abs(vn);
            const Float3 f = scale3(n, dragMag / 3.0F);
            aeroForce[i0] = add3(aeroForce[i0], f);
            aeroForce[i1] = add3(aeroForce[i1], f);
            aeroForce[i2] = add3(aeroForce[i2], f);
        }

        // Predict positions
        const float damp = std::clamp(1.0F - fabric_.damping * dt * 10.0F, 0.5F, 1.0F);
        for (std::size_t i = 0U; i < pos_.size(); ++i) {
            prevPos_[i] = pos_[i];
            if (holdStiffness_[i] < 0.0F) {
                pos_[i] = holdTarget_[i];
                vel_[i] = {};
                continue;
            }
            Float3 acc = add3(g, scale3(aeroForce[i], invMass_[i]));
            if (holdStiffness_[i] > 0.0F) {
                // Physika-style spring hold in N/m
                const Float3 springF = scale3(sub3(holdTarget_[i], pos_[i]), holdStiffness_[i]);
                acc = add3(acc, scale3(springF, invMass_[i]));
            }
            vel_[i] = scale3(add3(vel_[i], scale3(acc, dt)), damp);
            pos_[i] = add3(pos_[i], scale3(vel_[i], dt));
        }

        // XPBD stretch constraints + strain-driven tearing
        const float alphaStretch = std::max(fabric_.stretchCompliance, 0.0F) * invDt2;
        for (auto& e : edges_) {
            if (e.torn) continue;
            const float wA = (holdStiffness_[e.a] < 0.0F) ? 0.0F : invMass_[e.a];
            const float wB = (holdStiffness_[e.b] < 0.0F) ? 0.0F : invMass_[e.b];
            const float wSum = wA + wB;
            if (wSum <= 0.0F) continue;
            const Float3 d = sub3(pos_[e.b], pos_[e.a]);
            const float dist = len3(d);
            if (dist <= 1e-6F) continue;
            const float strain = (dist - e.restLength) / std::max(e.restLength, 1e-5F);
            stats.maxStrain = std::max(stats.maxStrain, strain);
            if (fabric_.tearStrainThreshold > 0.0F && strain > fabric_.tearStrainThreshold) {
                e.torn = true;
                ++stats.tornEdgesThisStep;
                ++totalTorn_;
                continue;
            }
            const float C = dist - e.restLength;
            const float lambda = -C / (wSum + alphaStretch);
            const Float3 corr = scale3(d, lambda / dist);
            if (wA > 0.0F) pos_[e.a] = sub3(pos_[e.a], scale3(corr, wA));
            if (wB > 0.0F) pos_[e.b] = add3(pos_[e.b], scale3(corr, wB));
        }

        // XPBD bending constraints
        const float alphaBend = std::max(fabric_.bendCompliance, 1e-6F) * invDt2;
        for (const auto& b : bends_) {
            const float wA = (holdStiffness_[b.a] < 0.0F) ? 0.0F : invMass_[b.a];
            const float wB = (holdStiffness_[b.b] < 0.0F) ? 0.0F : invMass_[b.b];
            const float wSum = wA + wB;
            if (wSum <= 0.0F) continue;
            const Float3 d = sub3(pos_[b.b], pos_[b.a]);
            const float dist = len3(d);
            if (dist <= 1e-6F) continue;
            const float C = dist - b.restLength;
            const float lambda = -C / (wSum + alphaBend);
            const Float3 corr = scale3(d, lambda / dist);
            if (wA > 0.0F) pos_[b.a] = sub3(pos_[b.a], scale3(corr, wA));
            if (wB > 0.0F) pos_[b.b] = add3(pos_[b.b], scale3(corr, wB));
        }

        // Sphere & ground plane collisions
        for (std::size_t i = 0U; i < pos_.size(); ++i) {
            if (holdStiffness_[i] < 0.0F) continue;
            if (pos_[i].y < groundY) pos_[i].y = groundY;
            for (const auto& sp : spheres) {
                const Float3 rel = sub3(pos_[i], sp.center);
                const float dist = len3(rel);
                const float safeR = std::max(sp.radius, 1e-4F);
                if (dist < safeR) {
                    const Float3 dir = (dist > 1e-6F) ? scale3(rel, 1.0F / dist) : Float3{0.0F, 1.0F, 0.0F};
                    pos_[i] = add3(sp.center, scale3(dir, safeR));
                }
            }
            vel_[i] = scale3(sub3(pos_[i], prevPos_[i]), 1.0F / dt);
        }
    }

    for (const auto& e : edges_) {
        if (!e.torn) ++stats.activeEdges;
    }
    stats.totalTornEdges = totalTorn_;
    return stats;
}

std::vector<FractureShard> compute_brittle_fracture_shards(const BrittleFractureRequest& req) {
    const std::uint32_t count = std::clamp(req.cellCount, 2U, 512U);
    const Float3 bMin{
        std::min(finite_or(req.bodyMin.x, -0.5F), finite_or(req.bodyMax.x, 0.5F)),
        std::min(finite_or(req.bodyMin.y, 0.0F), finite_or(req.bodyMax.y, 1.0F)),
        std::min(finite_or(req.bodyMin.z, -0.5F), finite_or(req.bodyMax.z, 0.5F)),
    };
    const Float3 bMax{
        std::max(finite_or(req.bodyMin.x, -0.5F), finite_or(req.bodyMax.x, 0.5F)),
        std::max(finite_or(req.bodyMin.y, 0.0F), finite_or(req.bodyMax.y, 1.0F)),
        std::max(finite_or(req.bodyMin.z, -0.5F), finite_or(req.bodyMax.z, 0.5F)),
    };
    const Float3 span{
        std::clamp(bMax.x - bMin.x, 0.02F, 1e4F),
        std::clamp(bMax.y - bMin.y, 0.02F, 1e4F),
        std::clamp(bMax.z - bMin.z, 0.02F, 1e4F),
    };
    const Float3 impactPoint{finite_or(req.impactPoint.x, 0.0F), finite_or(req.impactPoint.y, 0.0F),
                             finite_or(req.impactPoint.z, 0.0F)};
    const float totalVol = span.x * span.y * span.z;
    const float shardVol = totalVol / static_cast<float>(count);
    const float density = std::clamp(finite_or(req.densityKgPerM3, 2400.0F), 10.0F, 25000.0F);
    const float baseRadius = std::cbrt(shardVol) * 0.5F;
    const float impulse = clamp_finite(req.impactImpulseNs, 0.0F, 1e9F, 0.0F);
    const float toughness = clamp_finite(req.materialToughness, 0.01F, 1e9F, 1.0F);
    const Float3 impDir = normalize_or(req.impactDirection, {0.0F, 0.0F, -1.0F});

    std::uint32_t rng = req.seed ? req.seed : 1U;
    std::vector<FractureShard> shards;
    shards.reserve(count);

    for (std::uint32_t i = 0U; i < count; ++i) {
        FractureShard sh{};
        sh.cellIndex = i;
        sh.center = {
            bMin.x + next_rand(rng) * span.x,
            bMin.y + next_rand(rng) * span.y,
            bMin.z + next_rand(rng) * span.z,
        };
        sh.halfExtents = {
            baseRadius * (0.7F + 0.6F * next_rand(rng)),
            baseRadius * (0.7F + 0.6F * next_rand(rng)),
            baseRadius * (0.7F + 0.6F * next_rand(rng)),
        };
        sh.massKg = std::max(density * shardVol * (0.75F + 0.5F * next_rand(rng)), 0.02F);

        const Float3 fromImp = sub3(sh.center, impactPoint);
        const float dist = len3(fromImp);
        const float localStress = impulse / (dist * dist + 0.15F);
        sh.stressRatio = localStress / toughness;
        sh.detached = (sh.stressRatio > 1.0F);
        if (sh.detached) {
            const Float3 radial = normalize_or(fromImp, impDir);
            const Float3 ejectDir = normalize_or(add3(scale3(radial, 0.65F), scale3(impDir, 0.35F)), impDir);
            const float speed = std::clamp((sh.stressRatio - 1.0F) * 2.2F / std::cbrt(sh.massKg), 0.4F, 25.0F);
            sh.linearVelocity = scale3(ejectDir, speed);
            sh.angularVelocity = {
                (next_rand(rng) - 0.5F) * 8.0F,
                (next_rand(rng) - 0.5F) * 8.0F,
                (next_rand(rng) - 0.5F) * 8.0F,
            };
        }
        shards.push_back(sh);
    }
    return shards;
}

}  // namespace dve
