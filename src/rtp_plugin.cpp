#include "dve/rtp_plugin.hpp"

#include <algorithm>
#include <cmath>

namespace dve::rtp {

namespace {

constexpr std::uint32_t kPreviewDim = 32U;

[[nodiscard]] inline std::size_t idx3(std::uint32_t x, std::uint32_t y, std::uint32_t z,
                                      std::uint32_t dim) noexcept {
    return (static_cast<std::size_t>(z) * dim + y) * dim + x;
}

[[nodiscard]] inline float hash3f(float x, float y, float z) noexcept {
    const float h = std::sin(x * 12.9898F + y * 78.233F + z * 37.719F) * 43758.5453F;
    return h - std::floor(h);
}

[[nodiscard]] inline float trilinear_sample(const std::vector<float>& grid,
                                            std::uint32_t dim,
                                            float fx, float fy, float fz) noexcept {
    const float maxCoord = static_cast<float>(dim - 1U);
    fx = std::clamp(fx, 0.0F, maxCoord);
    fy = std::clamp(fy, 0.0F, maxCoord);
    fz = std::clamp(fz, 0.0F, maxCoord);

    const std::uint32_t x0 = static_cast<std::uint32_t>(fx);
    const std::uint32_t y0 = static_cast<std::uint32_t>(fy);
    const std::uint32_t z0 = static_cast<std::uint32_t>(fz);
    const std::uint32_t x1 = std::min(x0 + 1U, dim - 1U);
    const std::uint32_t y1 = std::min(y0 + 1U, dim - 1U);
    const std::uint32_t z1 = std::min(z0 + 1U, dim - 1U);

    const float tx = fx - static_cast<float>(x0);
    const float ty = fy - static_cast<float>(y0);
    const float tz = fz - static_cast<float>(z0);

    const float c000 = grid[idx3(x0, y0, z0, dim)];
    const float c100 = grid[idx3(x1, y0, z0, dim)];
    const float c010 = grid[idx3(x0, y1, z0, dim)];
    const float c110 = grid[idx3(x1, y1, z0, dim)];
    const float c001 = grid[idx3(x0, y0, z1, dim)];
    const float c101 = grid[idx3(x1, y0, z1, dim)];
    const float c011 = grid[idx3(x0, y1, z1, dim)];
    const float c111 = grid[idx3(x1, y1, z1, dim)];

    const float c00 = c000 + (c100 - c000) * tx;
    const float c10 = c010 + (c110 - c010) * tx;
    const float c01 = c001 + (c101 - c001) * tx;
    const float c11 = c011 + (c111 - c011) * tx;
    const float c0  = c00  + (c10  - c00)  * ty;
    const float c1  = c01  + (c11  - c01)  * ty;
    return c0 + (c1 - c0) * tz;
}

} // namespace

RtpPlugin::RtpPlugin(RtpPluginConfig config)
    : config_(config) {
    const std::size_t n = static_cast<std::size_t>(kPreviewDim) * kPreviewDim * kPreviewDim;
    volumeView_.gridX = kPreviewDim;
    volumeView_.gridY = kPreviewDim;
    volumeView_.gridZ = kPreviewDim;
    volumeView_.density.assign(n, 0.0F);
    volumeView_.tempK.assign(n, 294.0F);
    scratchDensity_.assign(n, 0.0F);
    scratchTemp_.assign(n, 294.0F);
}

dve::render::ResolvedLightingOptions RtpPlugin::resolveUx1(
    const dve::render::LightingOptions& requested) const {
    const auto caps = config_.preferIntelB570Xpu
        ? dve::render::DeviceCapabilities::vulkanIntelArcB570Xpu()
        : dve::render::DeviceCapabilities::vulkanGtx1080Current();
    return dve::render::resolveLightingOptions(requested, caps);
}

void RtpPlugin::setWorldCenter(float cx, float cy, float cz, float halfExtentMeters) noexcept {
    const float h = std::max(0.25F, halfExtentMeters);
    volumeView_.worldMin = {cx - h, cy - h * 0.5F, cz - h};
    volumeView_.worldMax = {cx + h, cy + h * 1.5F, cz + h};
}

bool RtpPlugin::loadPreset(const std::filesystem::path& presetPath) {
    auto parsed = ::rtp::load_preset_file(presetPath);
    if (!parsed.has_value()) {
        return false;
    }
    profile_ = ::rtp::compile_to_2026_profile(*parsed);
    brickPool_ = ::rtp::SparseBrickPool(
        profile_.gpu.grid_dim_x, profile_.gpu.grid_dim_y, profile_.gpu.grid_dim_z,
        profile_.gpu.voxel_size, 8192U);
    brickPool_.activate_sphere_normalized(0.5F, 0.45F, 0.5F, 0.32F);

    const std::size_t n = static_cast<std::size_t>(kPreviewDim) * kPreviewDim * kPreviewDim;
    const float ambient = std::clamp(profile_.gpu.ambient_temp_k, 250.0F, 350.0F);
    volumeView_.gridX = kPreviewDim;
    volumeView_.gridY = kPreviewDim;
    volumeView_.gridZ = kPreviewDim;
    volumeView_.density.assign(n, 0.0F);
    volumeView_.tempK.assign(n, ambient);
    scratchDensity_.assign(n, 0.0F);
    scratchTemp_.assign(n, ambient);

    volumeView_.ambientTempK = ambient;
    volumeView_.maxTempK = ambient;
    volumeView_.maxSmoke = 0.0F;
    volumeView_.blackbodyIntensity = std::clamp(profile_.gpu.blackbody_intensity, 0.0F, 120.0F);
    volumeView_.combustionEnabled =
        (profile_.gpu.arrhenius_gain > 10.0F) && (profile_.gpu.blackbody_intensity > 0.05F);
    volumeView_.smokeAlbedo = volumeView_.combustionEnabled ? 0.52F : 0.84F;
    volumeView_.presetName = profile_.name;
    volumeView_.activeBricks = static_cast<std::uint32_t>(brickPool_.active_bricks().size());
    volumeView_.simFrame = 0U;
    simTimeSeconds_ = 0.0F;
    hasPreset_ = true;

    // Warm up 12 substeps so frame 1 already shows a developed physical plume.
    for (int i = 0; i < 12; ++i) {
        stepVolumeOnce(1.0F / 60.0F);
    }
    return true;
}

void RtpPlugin::stepVolumeOnce(float dtSeconds) {
    const float dt = std::clamp(dtSeconds, 1.0F / 240.0F, 1.0F / 20.0F);
    simTimeSeconds_ += dt;
    ++volumeView_.simFrame;

    const std::uint32_t dim = kPreviewDim;
    const float invDim = 1.0F / static_cast<float>(dim);
    const float ambient = volumeView_.ambientTempK;
    const bool isComb = volumeView_.combustionEnabled;
    const float buoy = std::clamp(profile_.gpu.buoyancy * 0.08F, 0.35F, 3.2F);
    const float swirl = std::clamp(profile_.gpu.vorticity_strength * 0.018F, 0.15F, 1.8F);
    const float maxPhysTempK = isComb
        ? std::clamp(1350.0F + 42.0F * std::sqrt(std::max(0.0F, profile_.gpu.arrhenius_gain)),
                     1350.0F, 2450.0F)
        : ambient;

    float maxT = ambient;
    float maxS = 0.0F;

    for (std::uint32_t z = 0; z < dim; ++z) {
        const float nz = (static_cast<float>(z) + 0.5F) * invDim;
        for (std::uint32_t y = 0; y < dim; ++y) {
            const float ny = (static_cast<float>(y) + 0.5F) * invDim;
            for (std::uint32_t x = 0; x < dim; ++x) {
                const float nx = (static_cast<float>(x) + 0.5F) * invDim;
                const std::size_t id = idx3(x, y, z, dim);

                const float prevT = volumeView_.tempK[id];
                const float thermalLift = std::clamp((prevT - ambient) / 850.0F, 0.0F, 2.5F);
                const float vy = (0.65F + buoy * (0.45F + thermalLift)) * dt * static_cast<float>(dim);
                const float phase = simTimeSeconds_ * 2.2F + ny * 6.0F;
                const float vx = std::sin(phase + nz * 7.0F) * swirl * dt * static_cast<float>(dim) * 0.35F;
                const float vz = std::cos(phase + nx * 7.0F) * swirl * dt * static_cast<float>(dim) * 0.35F;

                float d = trilinear_sample(volumeView_.density, dim,
                                           static_cast<float>(x) - vx,
                                           static_cast<float>(y) - vy,
                                           static_cast<float>(z) - vz);
                float t = trilinear_sample(volumeView_.tempK, dim,
                                           static_cast<float>(x) - vx,
                                           static_cast<float>(y) - vy,
                                           static_cast<float>(z) - vz);

                // Dissipation + Stefan-Boltzmann radiative cooling
                d *= std::exp(-0.55F * dt);
                if (isComb && t > ambient) {
                    const float excess = t - ambient;
                    const float cool = (0.85F * excess + 0.00055F * excess * excess) * dt;
                    t = std::max(ambient, t - cool);
                } else {
                    t = ambient;
                }

                // Emitter source near the lower center of the volume
                const float dx = nx - 0.5F;
                const float dy = ny - 0.22F;
                const float dz = nz - 0.5F;
                const float r2 = dx * dx + dy * dy * 1.4F + dz * dz;
                if (r2 < 0.055F) {
                    const float falloff = 1.0F - (r2 / 0.055F);
                    const float turb = 0.72F + 0.28F * hash3f(nx * 19.0F + simTimeSeconds_, ny * 17.0F, nz * 23.0F);
                    d = std::clamp(d + falloff * turb * 0.62F, 0.0F, 1.0F);
                    if (isComb) {
                        const float targetT = ambient + (maxPhysTempK - ambient) * falloff * turb;
                        t = std::clamp(std::max(t, targetT), ambient, maxPhysTempK);
                    }
                }

                scratchDensity_[id] = std::clamp(d, 0.0F, 1.0F);
                scratchTemp_[id] = std::clamp(t, ambient, maxPhysTempK);
                maxS = std::max(maxS, scratchDensity_[id]);
                maxT = std::max(maxT, scratchTemp_[id]);
            }
        }
    }

    volumeView_.density.swap(scratchDensity_);
    volumeView_.tempK.swap(scratchTemp_);
    volumeView_.maxSmoke = maxS;
    volumeView_.maxTempK = maxT;
    volumeView_.activeBricks = static_cast<std::uint32_t>(brickPool_.active_bricks().size());
}

void RtpPlugin::tick(float dtSeconds,
                     const dve::RegionDirtyDispatchStats& dirtyStats,
                     dve::render::LightRegistry* registry,
                     dve::render::AliasTable* outAliasTable) {
    if (!hasPreset_) {
        return;
    }
    stepVolumeOnce(dtSeconds);
    if (dirtyStats.forwarded > 0U || dirtyStats.gpuTickets > 0U) {
        onDirtyRegions(dirtyStats, volumeView_.maxTempK);
    }
    if (registry != nullptr && outAliasTable != nullptr) {
        (void)syncFireEmittersToLi1(*registry, *outAliasTable, 0U);
    }
}

dve::GridFluidSettings RtpPlugin::mapToDveGridFluidSettings() const {
    dve::GridFluidSettings s{};
    if (!hasPreset_) {
        return s;
    }
    const auto& g = profile_.gpu;
    s.dimensions.x = std::clamp(g.grid_dim_x, 16U, 512U);
    s.dimensions.y = std::clamp(g.grid_dim_y, 16U, 512U);
    s.dimensions.z = std::clamp(g.grid_dim_z, 16U, 512U);
    s.cellSize = std::clamp(g.voxel_size, 0.01F, 1.0F);
    s.scalarAdvection = (g.advection_mode == 0U)
        ? dve::GridFluidAdvection::MacCormack
        : dve::GridFluidAdvection::SemiLagrangian;
    s.temperatureBuoyancy = std::clamp(g.buoyancy * 0.04F, 0.05F, 25.0F);
    s.vorticityConfinement = std::clamp(g.vorticity_strength * 0.005F, 0.0F, 2.5F);
    s.ambientTemperature = g.ambient_temp_k;
    return s;
}

std::optional<dve::render::RegionalPdf> RtpPlugin::syncFireEmittersToLi1(
    dve::render::LightRegistry& registry,
    dve::render::AliasTable& outAliasTable,
    std::uint32_t regionId) const {
    const std::size_t activeBricks = brickPool_.active_bricks().size();
    const std::size_t emitterCount = std::clamp<std::size_t>(activeBricks / 24U, 16U, 96U);

    std::vector<float> visibleEnergy;
    std::vector<float> priorQ;
    visibleEnergy.reserve(emitterCount);
    priorQ.reserve(emitterCount);

    const float thermalFactor = volumeView_.combustionEnabled
        ? std::clamp((volumeView_.maxTempK - volumeView_.ambientTempK) / 1400.0F, 0.25F, 2.0F)
        : 0.15F;
    const float bbScale = std::max(1.0F, (hasPreset_ ? profile_.gpu.blackbody_intensity : 25.0F) * thermalFactor);
    const float cx = 0.5F * (volumeView_.worldMin[0] + volumeView_.worldMax[0]);
    const float cy = volumeView_.worldMin[1];
    const float cz = 0.5F * (volumeView_.worldMin[2] + volumeView_.worldMax[2]);

    for (std::size_t i = 0; i < emitterCount; ++i) {
        const float fi = static_cast<float>(i);
        const float angle = fi * 2.39996323F;
        const float rad = 0.25F + 0.14F * std::sqrt(fi + 1.0F);
        const float intensity = bbScale * (1.0F + 0.2F * std::sin(fi * 1.3F));

        dve::render::LightRecord rec{};
        rec.kind = dve::render::LightKind::EmissiveVoxelFace;
        rec.unit = dve::render::RadiometricUnit::Radiance;
        rec.position = {cx + std::cos(angle) * rad, cy + 0.4F + 0.04F * fi, cz + std::sin(angle) * rad};
        rec.normal = {0.0F, 1.0F, 0.0F};
        rec.width = 0.25F;
        rec.height = 0.25F;
        rec.emission = {intensity, intensity * 0.58F, intensity * 0.22F};
        rec.twoSided = true;
        rec.active = true;
        (void)registry.addLight(rec);

        visibleEnergy.push_back(intensity);
        priorQ.push_back(1.0F / static_cast<float>(emitterCount));
    }

    auto pdf = dve::render::buildRegionalPdf(
        visibleEnergy,
        priorQ,
        0.05F,
        registry.generation(),
        regionId);
    if (pdf.has_value() && !pdf->empty()) {
        (void)outAliasTable.build(pdf->pmf);
    }
    return pdf;
}

dve::render::WaveletEnvSampler RtpPlugin::buildWf1Environment(float peakFireTempK) const {
    const std::size_t res = std::clamp<std::size_t>(config_.wf1FaceResolution, 8U, 64U);
    dve::render::HdrCubemap cube(res);
    const double fireGlow = std::clamp((static_cast<double>(peakFireTempK) - 300.0) / 2150.0, 0.0, 1.5);

    for (std::size_t f = 0; f < 6U; ++f) {
        const auto face = static_cast<dve::render::CubeFace>(f);
        for (std::size_t y = 0; y < res; ++y) {
            for (std::size_t x = 0; x < res; ++x) {
                const double u = (2.0 * (static_cast<double>(x) + 0.5) / static_cast<double>(res)) - 1.0;
                const double v = (2.0 * (static_cast<double>(y) + 0.5) / static_cast<double>(res)) - 1.0;
                const auto dir = dve::render::cubeFaceUvToDirection(face, u, v);
                const double up = std::max(0.0, dir.y);
                const double sun = std::pow(std::max(0.0, dir.x * 0.45 + dir.y * 0.80 + dir.z * 0.39), 12.0);
                const double horizon = std::max(0.0, 1.0 - std::abs(dir.y));
                cube.at(face, x, y) = {
                    0.22 + 0.35 * up + 6.5 * sun + 0.85 * fireGlow * horizon,
                    0.28 + 0.45 * up + 5.8 * sun + 0.42 * fireGlow * horizon,
                    0.42 + 0.65 * up + 4.9 * sun + 0.14 * fireGlow * horizon
                };
            }
        }
    }

    dve::render::EnvGuideConfig cfg{};
    cfg.mode = dve::render::EnvGuideMode::HaarPositiveGuide;
    cfg.retainedHaarCoeffsPerFace = config_.wf1RetainedHaarCoeffs;
    cfg.explorationProbability = 0.05;
    return dve::render::WaveletEnvSampler(cube, cfg);
}

void RtpPlugin::onDirtyRegions(const dve::RegionDirtyDispatchStats& stats, float peakFireTempK) {
    ::rtp::destruct::DestructionPbrConfig dcfg{};
    dcfg.fracture = ::rtp::destruct::FracturePreset::Concrete;
    dcfg.material = ::rtp::destruct::MaterialPreset::CharredWood;
    dcfg.blast_impulse_ns = std::clamp(12.0F + 2.5F * static_cast<float>(stats.gpuTickets + stats.forwarded), 12.0F, 80.0F);
    dcfg.char_temp_k = std::max(peakFireTempK, 600.0F);
    dcfg.pbr_res = 64U;
    destructState_.cfg = dcfg;
    const float vort = hasPreset_ ? profile_.gpu.vorticity_strength : 45.0F;
    ::rtp::destruct::run_destruction_pbr_pipeline(destructState_, vort);
}

RtpPluginSyncReport RtpPlugin::runSynchronizedTick(
    const dve::render::LightingOptions& requestedUx1,
    dve::render::LightRegistry& registry,
    dve::render::AliasTable& outAliasTable,
    const dve::RegionDirtyDispatchStats& dirtyStats,
    float overridePeakTempK) {
    if (hasPreset_) {
        stepVolumeOnce(1.0F / 60.0F);
    }
    const float effectivePeakTempK = (overridePeakTempK > 0.0F)
        ? overridePeakTempK
        : volumeView_.maxTempK;

    RtpPluginSyncReport rep{};
    rep.presetName = hasPreset_ ? profile_.name : "default";
    rep.resolvedUx1 = resolveUx1(requestedUx1);
    rep.mappedFluidSettings = mapToDveGridFluidSettings();
    rep.activeSparseBricks = static_cast<std::uint32_t>(brickPool_.active_bricks().size());
    rep.peakTempK = effectivePeakTempK;
    rep.maxSmoke = volumeView_.maxSmoke;

    const auto pdf = syncFireEmittersToLi1(registry, outAliasTable, 0U);
    rep.li1LightsRegistered = registry.activeCount();
    rep.li1AliasTableSize = outAliasTable.size();

    const auto envSampler = buildWf1Environment(effectivePeakTempK);
    const auto envSample = envSampler.sample(0.37, 0.51, 0.29);
    rep.wf1SampledLuminance = envSample.radiance.luminance();
    rep.wf1SampledPdfOmega = envSample.pdfOmega;

    onDirtyRegions(dirtyStats, effectivePeakTempK);
    rep.dirtyRegionsHandled = static_cast<std::uint32_t>(dirtyStats.forwarded + dirtyStats.gpuTickets);
    rep.fractureShards = destructState_.metrics.shard_count;
    rep.pbrNanCount = destructState_.metrics.nan_count;

    rep.ok = rep.resolvedUx1.valid
        && pdf.has_value()
        && rep.li1AliasTableSize > 0U
        && std::isfinite(rep.wf1SampledLuminance)
        && rep.wf1SampledPdfOmega > 0.0
        && rep.fractureShards > 0U
        && rep.pbrNanCount == 0U;
    return rep;
}

} // namespace dve::rtp
