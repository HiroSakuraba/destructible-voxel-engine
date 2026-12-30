// src/ground_query.cpp
#include "dve/ground_query.hpp"

#include <algorithm>
#include <array>

#include "dve/ground_fields.hpp"

namespace dve {
namespace {
// Defaults per kind. E and L0 are estimates to tune on the desktop, not measurements.
constexpr std::array<StepData, static_cast<std::size_t>(StepKind::Count)> kDefaults{{
    {StepKind::Stone,    1.00F, 0.0F,    0.0F,  0.30F, 0.10F, 1.00F},
    {StepKind::Concrete, 0.95F, 0.0F,    0.0F,  0.30F, 0.20F, 1.00F},
    {StepKind::Wood,     0.60F, 0.0F,    0.0F,  0.30F, 0.15F, 0.90F},
    {StepKind::Metal,    1.00F, 0.0F,    0.0F,  0.30F, 0.00F, 0.80F},
    {StepKind::Asphalt,  0.85F, 0.0F,    0.0F,  0.30F, 0.05F, 1.00F},
    {StepKind::Gravel,   0.70F, 3.0e6F,  0.03F, 0.20F, 0.40F, 0.90F},
    {StepKind::Grass,    0.25F, 4.0e5F,  0.03F, 0.30F, 0.50F, 0.85F},
    {StepKind::Soil,     0.35F, 6.0e5F,  0.05F, 0.30F, 0.45F, 0.90F},
    {StepKind::Mud,      0.10F, 8.0e4F,  0.12F, 0.45F, 0.60F, 0.50F},
    {StepKind::Sand,     0.30F, 3.0e5F,  0.08F, 0.35F, 0.35F, 0.80F},
    {StepKind::Snow,     0.20F, 1.5e5F,  0.30F, 0.10F, 0.30F, 0.60F},
    {StepKind::Ice,      1.00F, 0.0F,    0.0F,  0.30F, 0.00F, 0.15F},
    {StepKind::Glass,    1.00F, 0.0F,    0.0F,  0.30F, 0.00F, 0.70F},
    {StepKind::Carpet,   0.15F, 0.0F,    0.0F,  0.30F, 0.70F, 1.00F},
    {StepKind::Leaves,   0.20F, 2.0e5F,  0.04F, 0.30F, 0.55F, 0.80F},
    {StepKind::Water,    0.05F, 0.0F,    0.0F,  0.50F, 1.00F, 0.70F},
}};
bool has(std::string_view s, std::string_view part) { return s.find(part) != std::string_view::npos; }
} // namespace

const StepData& step_data_default(StepKind kind) noexcept {
    const auto i = static_cast<std::size_t>(kind);
    return kDefaults[i < kDefaults.size() ? i : 0U];
}

// Earth kinds derive their step data from the soil mix earth.cpp already authors, so a 32nd earth
// kind gets sensible footsteps and prints without anyone writing a record; names only override.
StepData step_data_from_soil(std::string_view name, const SoilMix& m) noexcept {
    StepKind kind = StepKind::Soil;
    if (has(name, "bedrock")) kind = StepKind::Stone;
    else if (has(name, "asphalt")) kind = StepKind::Asphalt;
    else if (has(name, "mud") || m.wet >= 0.5F) kind = StepKind::Mud;
    else if (has(name, "sand") || m.sand >= 0.6F) kind = StepKind::Sand;
    else if (has(name, "gravel") || has(name, "stone") || has(name, "pebble") || has(name, "road-base") || m.pebbles + m.stones >= 0.6F) kind = StepKind::Gravel;
    StepData d = step_data_default(kind);
    if (kind == StepKind::Soil || kind == StepKind::Mud || kind == StepKind::Sand) {
        d.porosity = std::clamp(0.25F + 0.35F * m.humus + 0.25F * m.sand - 0.15F * m.clay + 0.2F * m.wet, 0.05F, 0.9F);
        d.youngModulusPa *= 0.6F + 0.8F * m.clay - 0.4F * m.humus;   // clay stiffens, humus softens
        d.youngModulusPa = std::max(d.youngModulusPa, 2.0e4F);
    }
    return d;
}

GroundSample ground_at(const GroundWorld& world, const GroundFields* fields, Float3 p, Float3 dir, float probe) {
    GroundSample s;
    const Float3 origin{p.x - dir.x * 0.25F * probe, p.y - dir.y * 0.25F * probe, p.z - dir.z * 0.25F * probe};
    const auto hit = world.ground_ray(origin, dir, probe);
    if (!hit) return s;
    s.hit = true;
    s.position = hit->worldPosition; s.normal = hit->worldNormal; s.material = hit->material;
    const Int3 n = hit->voxelNormal;
    const std::uint8_t face = n.x > 0 ? 0U : n.x < 0 ? 1U : n.y > 0 ? 2U : n.y < 0 ? 3U : n.z > 0 ? 4U : 5U;
    s.cell = GroundCellKey{hit->objectId, hit->voxel, face};
    s.step = world.step_data(hit->objectId, hit->material);
    if (fields) fields->fill_sample(world, s, hit->worldPosition);
    else s.snowDepthMeters = world.authored_snow_meters(hit->objectId, hit->voxel);
    return s;
}

// Kind comes from the base material, except where a layer is deeper than a foot sinks through:
// 3 cm of snow or 2 cm of standing water IS the ground the foot meets. Thinner layers modulate.
StepAudio step_audio_for(const GroundSample& s, float intensity, float heel) noexcept {
    StepAudio a;
    a.family = s.step.kind; a.blendFamily = s.step.kind;
    a.weight = std::clamp(intensity * (1.0F + 4.0F * s.sinkMeters), 0.0F, 1.0F);
    a.heel = std::clamp(heel, 0.0F, 1.0F);
    a.wet = std::clamp(s.wet, 0.0F, 2.0F);
    a.decayScale = 0.5F + s.step.hardness;
    if (s.snowDepthMeters >= 0.03F) {
        a.family = StepKind::Snow;
        a.blendFamily = s.step.kind;
        a.blend = std::clamp(1.0F - (s.snowDepthMeters - 0.03F) / 0.05F, 0.0F, 1.0F) * 0.5F; // crunch through to the ground below
        a.squeak = s.snow == SnowState::Fresh ? 1.2F : s.snow == SnowState::Settled ? 0.7F : s.snow == SnowState::Compacted ? 0.4F : 0.0F;
        if (s.snow == SnowState::Icy) { a.family = StepKind::Ice; a.decayScale = 1.5F; }
    } else if (s.puddleMeters >= 0.02F) {
        a.family = StepKind::Water; a.blendFamily = s.step.kind; a.blend = 0.3F;
    } else if ((s.step.kind == StepKind::Soil || s.step.kind == StepKind::Grass) && s.soak > 0.5F) {
        a.blendFamily = StepKind::Mud;                       // a trodden wet path turns to mud
        a.blend = std::clamp((s.soak - 0.5F) * 2.0F * (0.5F + 0.5F * s.traffic), 0.0F, 1.0F);
    }
    return a;
}

} // namespace dve
