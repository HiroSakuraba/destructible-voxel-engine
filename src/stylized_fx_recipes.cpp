#include "dve/stylized_fx_recipes.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace dve {
namespace {

constexpr float kPi = 3.14159265358979323846F;
constexpr float kTwoPi = 6.28318530717958647692F;

[[nodiscard]] float finite_or(float x, float fb) noexcept { return std::isfinite(x) ? x : fb; }
[[nodiscard]] float saturate(float x) noexcept { return std::clamp(finite_or(x, 0.0F), 0.0F, 1.0F); }

[[nodiscard]] std::uint32_t hash_3(int x, int y, int z, std::uint32_t seed) noexcept {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 0x8da6b343U ^
                      static_cast<std::uint32_t>(y) * 0xd8163841U ^
                      static_cast<std::uint32_t>(z) * 0xcb1ab31fU ^ seed;
    h ^= h >> 16U;
    h *= 0x7feb352dU;
    h ^= h >> 15U;
    h *= 0x846ca68bU;
    h ^= h >> 16U;
    return h;
}

[[nodiscard]] float unit_u32(std::uint32_t h) noexcept {
    return static_cast<float>(h >> 8U) * (1.0F / 16777216.0F);
}

[[nodiscard]] float next_rand(std::uint32_t& state) noexcept {
    state ^= state << 13U;
    state ^= state >> 17U;
    state ^= state << 5U;
    return unit_u32(state);
}

[[nodiscard]] Float3 normalize_or(const Float3& v, const Float3& fb) noexcept {
    const float l = std::sqrt(std::max(v.x * v.x + v.y * v.y + v.z * v.z, 0.0F));
    return (l > 1e-6F) ? Float3{v.x / l, v.y / l, v.z / l} : fb;
}

}  // namespace

FireworksEffectSystem::FireworksEffectSystem(std::uint32_t seed) noexcept
    : rngState_(seed ? seed : 1U) {}

void FireworksEffectSystem::launch_shell(
    const Float3& launchOrigin,
    const Float3& launchVelocity,
    const Float3& burstColor,
    float fuseSeconds,
    FireworkBurstStyle style) {
    if (particles_.size() >= 16384U) return;
    FireworkParticle shell{};
    shell.position = {finite_or(launchOrigin.x, 0.0F), finite_or(launchOrigin.y, 0.0F), finite_or(launchOrigin.z, 0.0F)};
    shell.velocity = {finite_or(launchVelocity.x, 0.0F), finite_or(launchVelocity.y, 18.0F), finite_or(launchVelocity.z, 0.0F)};
    shell.colorRgb = {saturate(burstColor.x), saturate(burstColor.y), saturate(burstColor.z)};
    shell.lifetimeSeconds = std::clamp(finite_or(fuseSeconds, 1.1F), 0.1F, 6.0F);
    shell.drag = 0.15F;
    shell.isShell = true;
    shell.burstStyle = style;
    particles_.push_back(shell);
}

void FireworksEffectSystem::spawn_burst(const FireworkParticle& shell) {
    const std::uint32_t count = (shell.burstStyle == FireworkBurstStyle::DoubleCrackle) ? 96U : 64U;
    const float baseSpeed = (shell.burstStyle == FireworkBurstStyle::WillowTrails) ? 9.5F : 13.0F;

    // Emit dynamic point light at burst flash center (illuminating nearby bridges/voxels!)
    FireworkLightEmitter flash{};
    flash.position = shell.position;
    flash.colorRgb = shell.colorRgb;
    flash.intensity = 18.0F;
    flash.radiusMeters = 28.0F;
    lights_.push_back(flash);

    for (std::uint32_t i = 0U; i < count; ++i) {
        if (particles_.size() >= 16384U) break;
        Float3 dir{};
        if (shell.burstStyle == FireworkBurstStyle::RingHalo) {
            const float phi = (static_cast<float>(i) / static_cast<float>(count)) * kTwoPi;
            dir = {std::cos(phi), (next_rand(rngState_) - 0.5F) * 0.15F, std::sin(phi)};
        } else {
            // Fibonacci sphere burst for uniform coverage
            const float z = 1.0F - 2.0F * (static_cast<float>(i) + 0.5F) / static_cast<float>(count);
            const float r = std::sqrt(std::max(1.0F - z * z, 0.0F));
            const float phi = static_cast<float>(i) * 2.39996323F;
            dir = {r * std::cos(phi), z, r * std::sin(phi)};
        }
        const float spd = baseSpeed * (0.75F + 0.45F * next_rand(rngState_));
        FireworkParticle spark{};
        spark.position = shell.position;
        spark.velocity = {
            shell.velocity.x * 0.25F + dir.x * spd,
            shell.velocity.y * 0.25F + dir.y * spd,
            shell.velocity.z * 0.25F + dir.z * spd,
        };
        spark.colorRgb = shell.colorRgb;
        spark.lifetimeSeconds = (shell.burstStyle == FireworkBurstStyle::WillowTrails ? 2.4F : 1.4F) *
                                (0.75F + 0.45F * next_rand(rngState_));
        spark.drag = (shell.burstStyle == FireworkBurstStyle::WillowTrails) ? 2.4F : 1.6F;
        spark.isShell = false;
        particles_.push_back(spark);
    }
}

void FireworksEffectSystem::step(float dtSeconds) {
    const float dt = std::clamp(finite_or(dtSeconds, 0.0F), 0.0F, 0.05F);
    if (dt <= 0.0F) return;

    // Decay burst lights smoothly
    std::size_t lightWrite = 0U;
    for (std::size_t i = 0U; i < lights_.size(); ++i) {
        lights_[i].intensity *= std::exp(-2.8F * dt);
        if (lights_[i].intensity > 0.1F) {
            lights_[lightWrite++] = lights_[i];
        }
    }
    lights_.resize(lightWrite);

    std::vector<FireworkParticle> burstsToSpawn;
    std::size_t writeIdx = 0U;
    for (std::size_t i = 0U; i < particles_.size(); ++i) {
        auto p = particles_[i];
        p.ageSeconds += dt;
        if (p.ageSeconds >= p.lifetimeSeconds) {
            if (p.isShell) burstsToSpawn.push_back(p);
            continue;
        }
        const float damp = std::exp(-p.drag * dt);
        p.velocity.x *= damp;
        p.velocity.y = p.velocity.y * damp - 9.81F * dt;
        p.velocity.z *= damp;
        p.position.x += p.velocity.x * dt;
        p.position.y += p.velocity.y * dt;
        p.position.z += p.velocity.z * dt;
        particles_[writeIdx++] = p;
    }
    particles_.resize(writeIdx);

    for (const auto& shell : burstsToSpawn) {
        spawn_burst(shell);
    }
}

float evaluate_snow_sparkle_glint(
    const Float3& worldPos,
    const Float3& surfaceNormal,
    const Float3& viewDir,
    const Float3& lightDir,
    float crystalDensity,
    float trackDepth01,
    std::uint32_t seed) noexcept {
    const float density = std::clamp(finite_or(crystalDensity, 48.0F), 1.0F, 10000.0F);
    const int cx = static_cast<int>(std::clamp(std::floor(finite_or(worldPos.x, 0.0F) * density), -1e8F, 1e8F));
    const int cy = static_cast<int>(std::clamp(std::floor(finite_or(worldPos.y, 0.0F) * density), -1e8F, 1e8F));
    const int cz = static_cast<int>(std::clamp(std::floor(finite_or(worldPos.z, 0.0F) * density), -1e8F, 1e8F));

    const float rx = unit_u32(hash_3(cx, cy, cz, seed)) * 2.0F - 1.0F;
    const float ry = unit_u32(hash_3(cx, cy, cz, seed ^ 0x9e3779b9U)) * 2.0F - 1.0F;
    const float rz = unit_u32(hash_3(cx, cy, cz, seed ^ 0x51a7e3U)) * 2.0F - 1.0F;
    const Float3 randVec = normalize_or({rx, ry, rz}, {0.0F, 1.0F, 0.0F});
    const Float3 n = normalize_or(surfaceNormal, {0.0F, 1.0F, 0.0F});
    const Float3 facetN = normalize_or({n.x + randVec.x * 0.65F, n.y + randVec.y * 0.65F, n.z + randVec.z * 0.65F}, n);
    const Float3 v = normalize_or(viewDir, {0.0F, 1.0F, 0.0F});
    const Float3 l = normalize_or(lightDir, {0.0F, 1.0F, 0.0F});
    const Float3 H = normalize_or({v.x + l.x, v.y + l.y, v.z + l.z}, n);

    const float spec = std::pow(saturate(facetN.x * H.x + facetN.y * H.y + facetN.z * H.z), 96.0F);
    const float gate = (unit_u32(hash_3(cx, cy, cz, seed ^ 0x27d4eb2dU)) >= 0.68F) ? 1.0F : 0.0F;
    const float crush = 1.0F - saturate(trackDepth01) * 0.85F;
    return saturate(spec * gate * crush * 2.5F);
}

float evaluate_pond_caustics_and_ripples(
    float worldX,
    float worldZ,
    float waterDepthMeters,
    float timeSeconds,
    float rippleFreq) noexcept {
    const float x = finite_or(worldX, 0.0F);
    const float z = finite_or(worldZ, 0.0F);
    const float depth = std::max(finite_or(waterDepthMeters, 0.0F), 0.0F);
    const float t = finite_or(timeSeconds, 0.0F);
    const float freq = std::clamp(finite_or(rippleFreq, 2.5F), 0.1F, 50.0F);

    const float p0x = x * 1.4F + t * 0.8F * 0.35F;
    const float p0z = z * 1.4F - t * 0.8F * 0.25F;
    const float p1x = x * 1.9F - t * 0.8F * 0.28F;
    const float p1z = z * 1.9F + t * 0.8F * 0.31F;
    const float c0 = std::abs(std::sin(p0x * kPi) * std::cos(p0z * kPi));
    const float c1 = std::abs(std::sin((p1x + p1z) * 2.4F) * std::cos((p1x - p1z) * 2.4F));
    const float caustics = std::pow(saturate(1.0F - std::min(c0, c1)), 4.0F);
    const float depthFade = std::exp(-depth * 0.6F);

    const float shoreBand = std::exp(-depth * 3.2F);
    const float ripple = 0.5F + 0.5F * std::sin(depth * freq * kTwoPi - t * 3.5F);
    const float rSmooth = saturate((ripple - 0.65F) / 0.30F);
    const float rStep = rSmooth * rSmooth * (3.0F - 2.0F * rSmooth);
    return saturate(caustics * depthFade * 0.85F + shoreBand * rStep * 0.6F);
}

}  // namespace dve
