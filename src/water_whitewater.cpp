#include "dve/water_whitewater.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace dve {
namespace {

constexpr float kTwoPi = 6.28318530717958647692F;

[[nodiscard]] float finite_or(float x, float fb) noexcept { return std::isfinite(x) ? x : fb; }
[[nodiscard]] float saturate(float x) noexcept { return std::clamp(finite_or(x, 0.0F), 0.0F, 1.0F); }

[[nodiscard]] float next_rand(std::uint32_t& state) noexcept {
    state ^= state << 13U;
    state ^= state >> 17U;
    state ^= state << 5U;
    return static_cast<float>(state >> 8U) * (1.0F / 16777216.0F);
}

}  // namespace

WhitewaterSystem::WhitewaterSystem(WhitewaterConfig config) noexcept
    : config_(config), rngState_(config.seed ? config.seed : 1U) {
    config_.maxParticles = std::clamp(config_.maxParticles, 64U, 262144U);
    config_.gravity = std::clamp(finite_or(config_.gravity, 9.81F), 0.1F, 50.0F);
    config_.crestEmitThreshold = saturate(config_.crestEmitThreshold);
    config_.sprayDrag = std::clamp(finite_or(config_.sprayDrag, 0.35F), 0.0F, 100.0F);
    config_.bubbleBuoyancyAccel = std::clamp(finite_or(config_.bubbleBuoyancyAccel, 3.8F), -50.0F, 50.0F);
    config_.foamDecayRate = std::clamp(finite_or(config_.foamDecayRate, 0.35F), 0.0F, 100.0F);
    config_.wetRockDryRate = std::clamp(finite_or(config_.wetRockDryRate, 0.08F), 0.0F, 100.0F);
}

std::uint32_t WhitewaterSystem::emit_breaking_zone(
    const Float3& center,
    const Float3& waveVelocity,
    float radiusMeters,
    float energy01,
    std::uint32_t count) {
    const float e = saturate(energy01);
    if (e < config_.crestEmitThreshold || count == 0U) return 0U;
    const float rad = std::clamp(finite_or(radiusMeters, 0.5F), 0.05F, 100.0F);
    const std::uint32_t safeCount = std::min(count, 2048U);
    std::uint32_t emitted = 0U;

    for (std::uint32_t i = 0U; i < safeCount; ++i) {
        if (particles_.size() >= config_.maxParticles) break;
        const float ang = next_rand(rngState_) * kTwoPi;
        const float r = std::sqrt(next_rand(rngState_)) * rad;
        const float uKind = next_rand(rngState_);

        WhitewaterParticle p{};
        p.position = {
            finite_or(center.x, 0.0F) + std::cos(ang) * r,
            finite_or(center.y, 0.0F),
            finite_or(center.z, 0.0F) + std::sin(ang) * r,
        };
        if (uKind < 0.35F) {
            p.kind = WhitewaterParticleKind::Spray;
            p.position.y += 0.05F + 0.12F * next_rand(rngState_);
            p.velocity = {
                finite_or(waveVelocity.x, 0.0F) + (next_rand(rngState_) - 0.5F) * 2.2F * e,
                (1.8F + 3.2F * next_rand(rngState_)) * e,
                finite_or(waveVelocity.z, 0.0F) + (next_rand(rngState_) - 0.5F) * 2.2F * e,
            };
            p.lifetimeSeconds = 0.8F + 1.1F * next_rand(rngState_);
            p.radiusMeters = 0.04F + 0.04F * next_rand(rngState_);
        } else if (uKind < 0.68F) {
            p.kind = WhitewaterParticleKind::Bubble;
            p.position.y -= 0.15F + 0.65F * next_rand(rngState_) * e;
            p.velocity = {
                finite_or(waveVelocity.x, 0.0F) * 0.6F + (next_rand(rngState_) - 0.5F) * 0.8F,
                -0.6F * e,
                finite_or(waveVelocity.z, 0.0F) * 0.6F + (next_rand(rngState_) - 0.5F) * 0.8F,
            };
            p.lifetimeSeconds = 2.0F + 2.5F * next_rand(rngState_);
            p.radiusMeters = 0.03F + 0.03F * next_rand(rngState_);
        } else {
            p.kind = WhitewaterParticleKind::Foam;
            p.velocity = {
                finite_or(waveVelocity.x, 0.0F) * 0.85F,
                0.0F,
                finite_or(waveVelocity.z, 0.0F) * 0.85F,
            };
            p.lifetimeSeconds = 2.2F + 3.0F * next_rand(rngState_);
            p.radiusMeters = 0.08F + 0.09F * next_rand(rngState_);
        }
        particles_.push_back(p);
        ++emitted;
    }
    return emitted;
}

std::uint32_t WhitewaterSystem::emit_hull_wake(const HullWakeEmitter& hull, float dtSeconds) {
    const float dt = std::clamp(finite_or(dtSeconds, 0.0F), 0.0F, 0.1F);
    const float vx = std::clamp(finite_or(hull.velocity.x, 0.0F), -1e4F, 1e4F);
    const float vz = std::clamp(finite_or(hull.velocity.z, 0.0F), -1e4F, 1e4F);
    const float speed = std::sqrt(vx * vx + vz * vz);
    if (speed < 0.4F || dt <= 0.0F) return 0U;

    const float dirX = vx / speed;
    const float dirZ = vz / speed;
    const float rightX = -dirZ;
    const float rightZ = dirX;
    const float halfBeam = std::clamp(finite_or(hull.beamWidthMeters, 2.0F) * 0.5F, 0.1F, 40.0F);
    const std::uint32_t count = static_cast<std::uint32_t>(
        std::clamp(std::ceil(speed * dt * 18.0F), 0.0F, 64.0F));

    std::uint32_t emitted = 0U;
    for (std::uint32_t i = 0U; i < count; ++i) {
        if (particles_.size() >= config_.maxParticles) break;
        const float side = (i & 1U) ? 1.0F : -1.0F;
        WhitewaterParticle p{};
        p.kind = (i % 3U == 0U) ? WhitewaterParticleKind::Bubble : WhitewaterParticleKind::Foam;
        p.position = {
            finite_or(hull.position.x, 0.0F) + rightX * (side * halfBeam * (0.7F + 0.3F * next_rand(rngState_))),
            finite_or(hull.position.y, 0.0F) - (p.kind == WhitewaterParticleKind::Bubble ? 0.35F * std::clamp(finite_or(hull.draftMeters, 0.8F), 0.0F, 100.0F) : 0.0F),
            finite_or(hull.position.z, 0.0F) + rightZ * (side * halfBeam * (0.7F + 0.3F * next_rand(rngState_))),
        };
        // Kelvin wake angle spreads outward ~19.5 deg
        p.velocity = {
            rightX * side * speed * 0.35F - dirX * speed * 0.15F,
            0.0F,
            rightZ * side * speed * 0.35F - dirZ * speed * 0.15F,
        };
        p.lifetimeSeconds = 2.5F + 2.0F * next_rand(rngState_);
        p.radiusMeters = 0.10F + 0.08F * next_rand(rngState_);
        particles_.push_back(p);
        ++emitted;
    }
    return emitted;
}

WhitewaterStepStats WhitewaterSystem::step(float dtSeconds, const WaterFieldSampler& waterField) {
    WhitewaterStepStats stats{};
    const float dt = std::clamp(finite_or(dtSeconds, 0.0F), 0.0F, 0.05F);
    if (dt <= 0.0F) return stats;

    std::size_t writeIdx = 0U;
    for (std::size_t i = 0U; i < particles_.size(); ++i) {
        auto p = particles_[i];
        p.ageSeconds += dt;
        if (p.ageSeconds >= p.lifetimeSeconds) continue;

        const WaterFieldSample wf = waterField ? waterField(p.position.x, p.position.z) : WaterFieldSample{};
        const float surfY = finite_or(wf.surfaceHeight, 0.0F);
        const float flowX = finite_or(wf.flowVelocity.x, 0.0F);
        const float flowZ = finite_or(wf.flowVelocity.z, 0.0F);

        if (p.kind == WhitewaterParticleKind::Spray) {
            const float drag = std::clamp(1.0F - config_.sprayDrag * dt, 0.0F, 1.0F);
            p.velocity.x *= drag;
            p.velocity.z *= drag;
            p.velocity.y -= config_.gravity * dt;
            p.position.x += p.velocity.x * dt;
            p.position.y += p.velocity.y * dt;
            p.position.z += p.velocity.z * dt;
            // Re-entry into water converts spray droplet into surface foam
            if (p.position.y <= surfY) {
                p.position.y = surfY;
                p.kind = WhitewaterParticleKind::Foam;
                p.velocity = {flowX, 0.0F, flowZ};
                p.ageSeconds *= 0.5F;
            }
        } else if (p.kind == WhitewaterParticleKind::Bubble) {
            // Entrained underwater bubble rises buoyantly and follows subsurface flow
            const float blend = std::clamp(dt * 4.0F, 0.0F, 1.0F);
            p.velocity.x += (flowX - p.velocity.x) * blend;
            p.velocity.z += (flowZ - p.velocity.z) * blend;
            p.velocity.y = std::min(p.velocity.y + config_.bubbleBuoyancyAccel * dt, 1.6F);
            p.position.x += p.velocity.x * dt;
            p.position.y += p.velocity.y * dt;
            p.position.z += p.velocity.z * dt;
            if (p.position.y >= surfY) {
                p.position.y = surfY;
                p.kind = WhitewaterParticleKind::Foam;
                p.velocity.y = 0.0F;
            }
        } else {
            // Surface foam locks to water elevation and advects with river/wave current
            const float blend = std::clamp(dt * 6.0F, 0.0F, 1.0F);
            p.velocity.x += (flowX - p.velocity.x) * blend;
            p.velocity.z += (flowZ - p.velocity.z) * blend;
            p.position.x += p.velocity.x * dt;
            p.position.z += p.velocity.z * dt;
            p.position.y = surfY;
        }

        if (p.kind == WhitewaterParticleKind::Spray) ++stats.sprayCount;
        else if (p.kind == WhitewaterParticleKind::Bubble) ++stats.bubbleCount;
        else ++stats.foamCount;

        particles_[writeIdx++] = p;
    }
    particles_.resize(writeIdx);
    return stats;
}

void WhitewaterSystem::sample_density(
    float x,
    float z,
    float searchRadius,
    float& outFoam01,
    float& outBubble01) const noexcept {
    const float r = std::max(finite_or(searchRadius, 0.5F), 0.05F);
    const float r2 = r * r;
    float foamAcc = 0.0F;
    float bubAcc = 0.0F;
    for (const auto& p : particles_) {
        const float dx = p.position.x - x;
        const float dz = p.position.z - z;
        const float d2 = dx * dx + dz * dz;
        if (d2 >= r2) continue;
        const float w = (1.0F - std::sqrt(d2) / r) * (1.0F - p.ageSeconds / std::max(p.lifetimeSeconds, 1e-4F));
        if (p.kind == WhitewaterParticleKind::Foam) foamAcc += w * 0.25F;
        else if (p.kind == WhitewaterParticleKind::Bubble) bubAcc += w * 0.25F;
    }
    outFoam01 = saturate(foamAcc);
    outBubble01 = saturate(bubAcc);
}

float WhitewaterSystem::update_rock_wetness(
    float currentWetness,
    float rockElevation,
    float waterElevation,
    float splashHeight,
    float dtSeconds,
    float dryRate) noexcept {
    const float dt = std::clamp(finite_or(dtSeconds, 0.0F), 0.0F, 3600.0F);
    const float w0 = saturate(currentWetness);
    const float wetLine = finite_or(waterElevation, 0.0F) + std::max(finite_or(splashHeight, 0.0F), 0.0F);
    if (finite_or(rockElevation, 0.0F) <= wetLine) {
        return saturate(w0 + dt * 4.0F);
    }
    return saturate(w0 - std::max(finite_or(dryRate, 0.08F), 0.0F) * dt);
}

}  // namespace dve
