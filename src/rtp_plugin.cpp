#include "dve/rtp_plugin.hpp"
#include "dve/rtp_resident.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <future>
#include <utility>

#include "dve/render/blackbody.hpp"

namespace dve::rtp {

namespace {

constexpr float kAmbientKelvin = 293.0F;

[[nodiscard]] float smooth(float low, float high, float value) noexcept {
    const float t = std::clamp((value - low) / (high - low), 0.0F, 1.0F);
    return t * t * (3.0F - 2.0F * t);
}

[[nodiscard]] float hash(std::int32_t x, std::int32_t y, std::int32_t z) noexcept {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 0x8DA6B343U ^ static_cast<std::uint32_t>(y) * 0xD8163841U ^
                      static_cast<std::uint32_t>(z) * 0xCB1AB31FU;
    h ^= h >> 13U; h *= 0x5BD1E995U; h ^= h >> 15U;
    return static_cast<float>(h & 0xFFFFFFU) / 16777215.0F;
}

// Smooth value noise in 0..1.
[[nodiscard]] float noise(float x, float y, float z) noexcept {
    const float fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
    const auto ix = static_cast<std::int32_t>(fx), iy = static_cast<std::int32_t>(fy), iz = static_cast<std::int32_t>(fz);
    const float tx = smooth(0.0F, 1.0F, x - fx), ty = smooth(0.0F, 1.0F, y - fy), tz = smooth(0.0F, 1.0F, z - fz);
    const auto row = [&](std::int32_t dy, std::int32_t dz) {
        return std::lerp(hash(ix, iy + dy, iz + dz), hash(ix + 1, iy + dy, iz + dz), tx);
    };
    return std::lerp(std::lerp(row(0, 0), row(1, 0), ty), std::lerp(row(0, 1), row(1, 1), ty), tz);
}

// Size, behaviour and look of an effect at its natural scale.
struct EffectStyle {
    float halfWidth{0.6F};          // metres
    float aspect{1.8F};             // height / width
    float emitterRadius{0.36F};     // in half widths
    float buoyancy{11.0F};          // m/s^2 per kilokelvin
    float weight{0.0F};             // m/s^2 downwards per unit of density
    float turbulence{5.0F};         // m/s^2 of stirring inside the gas
    float push{40.0F};              // 1/s of expansion while a beat drives gas out
    float temperatureLoss{0.7F}, densityLoss{0.35F}, flameLoss{7.0F};   // 1/s
    float smokeYield{2.0F};
    float smokeExtinction{2.0F}, flameExtinction{2.6F};   // 1/m
    float emission{0.2F};
    std::array<float, 3> albedo{0.5F, 0.48F, 0.46F};
    std::array<float, 3> glow{};
};
[[nodiscard]] EffectStyle effect_style(RtpEffectKind kind, bool burning) noexcept {
    EffectStyle style;
    switch (kind) {
    case RtpEffectKind::Explosion:
        style.halfWidth = 2.2F; style.aspect = 1.4F; style.emitterRadius = 0.3F;
        style.buoyancy = 10.0F; style.turbulence = 11.0F; style.push = 46.0F;
        style.temperatureLoss = 0.35F; style.densityLoss = 0.2F; style.flameLoss = 2.6F;
        style.smokeYield = 5.0F; style.smokeExtinction = 4.0F; style.flameExtinction = 1.5F;
        style.emission = 0.16F; style.albedo = {0.42F, 0.40F, 0.38F};
        break;
    case RtpEffectKind::Shockwave:
        style.halfWidth = 2.4F; style.aspect = 0.6F; style.emitterRadius = 0.16F;
        style.weight = 1.6F; style.turbulence = 2.5F; style.push = 60.0F;
        style.densityLoss = 0.5F; style.smokeExtinction = 2.6F; style.flameExtinction = 0.0F;
        style.emission = 0.0F; style.albedo = {0.90F, 0.95F, 0.99F};
        break;
    case RtpEffectKind::Impact:
        style.halfWidth = 0.9F; style.aspect = 1.4F; style.emitterRadius = 0.3F;
        style.turbulence = 10.0F; style.push = 45.0F; style.flameLoss = 4.0F;
        style.smokeYield = 4.0F; style.smokeExtinction = 5.0F; style.emission = 0.2F;
        break;
    case RtpEffectKind::Tendrils:
        style.halfWidth = 0.9F; style.aspect = 1.8F; style.emitterRadius = 0.42F;
        style.buoyancy = 90.0F; style.turbulence = 2.5F;
        style.temperatureLoss = 0.4F; style.densityLoss = 0.7F; style.flameLoss = 0.9F;
        style.smokeExtinction = 3.0F; style.flameExtinction = 2.4F; style.emission = 0.0F;
        style.albedo = {0.35F, 0.20F, 0.55F}; style.glow = {0.10F, 1.35F, 0.42F};
        break;
    case RtpEffectKind::Splash:
        style.halfWidth = 1.1F; style.aspect = 1.0F; style.emitterRadius = 0.24F;
        style.weight = 4.5F; style.turbulence = 2.0F; style.push = 16.0F;
        style.densityLoss = 0.35F; style.flameLoss = 2.2F;
        style.smokeExtinction = 9.0F; style.flameExtinction = 1.2F; style.emission = 0.0F;
        style.albedo = {0.85F, 0.05F, 0.09F}; style.glow = {1.6F, 0.10F, 0.35F};
        break;
    case RtpEffectKind::Steady:
        if (burning) break;
        style.halfWidth = 1.0F; style.emitterRadius = 0.32F;
        style.buoyancy = 150.0F; style.turbulence = 3.5F;   // a warm draught carries the column
        style.temperatureLoss = 0.25F; style.densityLoss = 0.22F;
        style.smokeExtinction = 5.5F; style.flameExtinction = 0.0F; style.emission = 0.0F;
        style.albedo = {0.82F, 0.83F, 0.85F};
        break;
    }
    return style;
}

} // namespace

bool RtpCollider::contains(Float3 point) const noexcept {
    if (shape == Shape::Box)
        return std::abs(point.x - center.x) <= halfExtents.x && std::abs(point.y - center.y) <= halfExtents.y &&
               std::abs(point.z - center.z) <= halfExtents.z;
    Float3 nearest = center;
    if (shape == Shape::Capsule) {
        const Float3 axis = subtract(end, center);
        const float squared = length_squared(axis);
        const Float3 offset = subtract(point, center);
        const float t = squared > 0.0F ? std::clamp((offset.x * axis.x + offset.y * axis.y + offset.z * axis.z) / squared, 0.0F, 1.0F) : 0.0F;
        nearest = add(center, multiply(axis, t));
    }
    return length_squared(subtract(point, nearest)) <= radius * radius;
}

// Everything one step touches, so it can run on a worker while the last result is on screen.
struct RtpPlugin::Simulation {
    struct Blast {
        Float3 center{};      // metres from the volume's minimum corner
        float radius{};
        float power{1.0F};
        float age{};
        float pushSeconds{0.08F};
    };

    dve::GridFluidState fluid;
    std::function<GridFluidTelemetry(GridFluidState&,float)> gridStep;
    RtpEffectTimeline timeline;
    std::vector<Blast> blasts;
    float seconds{};          // since the effect was triggered
    float clock{};            // never rewinds; drives the emitter noise
    bool burning{};
    float emitterRadius{};
    float turbulence{};
    float push{};
    std::uint32_t warmSteps{};
    RtpVolumeView view;
    std::vector<float> arriving;   // scratch for the light sweeps
    dve::GridFluidTelemetry telemetry;
    std::future<void> job;

    [[nodiscard]] Float3 emitter() const noexcept {
        const auto& s = fluid.settings;
        return {0.5F * static_cast<float>(s.dimensions.x) * s.cellSize, 0.0F,
                0.5F * static_cast<float>(s.dimensions.z) * s.cellSize};
    }

    template <class Body>
    void each_cell(const Body& body) const {
        const auto& s = fluid.settings;
        dve::run_grid_fluid_slabs(s.workerSlabs, s.dimensions.z, [&](std::uint32_t begin, std::uint32_t end) {
            for (std::uint32_t z = begin; z < end; ++z) {
                std::size_t index = static_cast<std::size_t>(z) * s.dimensions.y * s.dimensions.x;
                for (std::uint32_t y = 0U; y < s.dimensions.y; ++y)
                    for (std::uint32_t x = 0U; x < s.dimensions.x; ++x, ++index)
                        body(index, Float3{(static_cast<float>(x) + 0.5F) * s.cellSize, (static_cast<float>(y) + 0.5F) * s.cellSize,
                                           (static_cast<float>(z) + 0.5F) * s.cellSize});
            }
        });
    }

    void accelerate(std::size_t index, Float3 change) noexcept {
        // Half to each face of the cell; neighbours add the other half.
        const auto [nx, ny, nz] = fluid.settings.dimensions;
        const std::size_t x = index % nx, y = index / nx % ny, z = index / (static_cast<std::size_t>(nx) * ny);
        const std::size_t u = x + (nx + 1U) * (y + ny * z), v = x + nx * (y + (ny + 1U) * z);
        const std::size_t plane = static_cast<std::size_t>(nx) * ny;
        fluid.velocity.u[u] += 0.5F * change.x; fluid.velocity.u[u + 1U] += 0.5F * change.x;
        fluid.velocity.v[v] += 0.5F * change.y; fluid.velocity.v[v + nx] += 0.5F * change.y;
        fluid.velocity.w[index] += 0.5F * change.z; fluid.velocity.w[index + plane] += 0.5F * change.z;
    }

    // Serial twin of each_cell for passes that touch faces shared between cells.
    template <class Body>
    void each_cell_in_order(const Body& body) const {
        const auto [nx, ny, nz] = fluid.settings.dimensions;
        const float cell = fluid.settings.cellSize;
        std::size_t index = 0U;
        for (std::uint32_t z = 0U; z < nz; ++z)
            for (std::uint32_t y = 0U; y < ny; ++y)
                for (std::uint32_t x = 0U; x < nx; ++x, ++index)
                    body(index, Float3{(static_cast<float>(x) + 0.5F) * cell, (static_cast<float>(y) + 0.5F) * cell,
                                       (static_cast<float>(z) + 0.5F) * cell});
    }

    void feed(float level, float deltaSeconds) {
        if (!(level > 0.0F)) return;
        const Float3 base = emitter();
        const float cell = fluid.settings.cellSize;
        const float depth = std::max(2.0F * cell, 0.3F * emitterRadius);
        if (timeline.kind == RtpEffectKind::Tendrils) {
            const float thread = std::max(1.6F * cell, 0.14F * emitterRadius);
            each_cell_in_order([&](std::size_t index, Float3 p) {
                if (p.y > 2.0F * depth || fluid.cellTypes[index] == dve::GridFluidCellType::Solid) return;
                for (std::uint32_t strand = 0U; strand < 5U; ++strand) {
                    const float phase = static_cast<float>(strand) * 1.2566371F + clock * (strand % 2U == 0U ? 0.9F : 1.25F);
                    const float reach = emitterRadius * (0.55F + 0.35F * std::sin(clock * 0.8F + static_cast<float>(strand) * 2.1F));
                    const float dx = p.x - base.x - reach * std::cos(phase), dz = p.z - base.z - reach * std::sin(phase);
                    const float strength = level * (1.0F - smooth(0.5F, 1.0F, std::hypot(dx, dz) / thread));
                    if (!(strength > 0.0F)) continue;
                    fluid.flame[index] = std::max(fluid.flame[index], 1.6F * strength);
                    fluid.density[index] = std::max(fluid.density[index], 0.5F * strength);
                    fluid.temperature[index] = std::max(fluid.temperature[index], 0.05F * strength);
                    accelerate(index, {-std::sin(phase) * 9.0F * deltaSeconds, 16.0F * deltaSeconds, std::cos(phase) * 9.0F * deltaSeconds});
                }
            });
            return;
        }
        const float frequency = 1.9F / emitterRadius;
        each_cell([&](std::size_t index, Float3 p) {
            if (p.y > depth || fluid.cellTypes[index] == dve::GridFluidCellType::Solid) return;
            const float distance = std::hypot(p.x - base.x, p.z - base.z) / emitterRadius;
            if (distance >= 1.0F) return;
            // Gas leaves in patches that wander, which is what splits a fire into tongues.
            const float patch = noise(p.x * frequency, clock * 1.6F, p.z * frequency);
            const float strength = level * (1.0F - smooth(0.6F, 1.0F, distance)) * (0.2F + 1.0F * smooth(0.25F, 0.7F, patch));
            if (burning) {
                fluid.fuel[index] = std::max(fluid.fuel[index], std::min(0.5F * strength, 0.6F));
                fluid.products[index] = std::max(fluid.products[index], (0.8F - fluid.fuel[index]) * std::min(strength, 1.0F));
                fluid.temperature[index] = std::max(fluid.temperature[index], 0.95F * std::min(strength * 1.5F, 1.0F));
            } else {
                fluid.density[index] = std::max(fluid.density[index], strength);
                fluid.temperature[index] = std::max(fluid.temperature[index], 0.055F * std::min(strength, 1.0F));   // 55 K warmer than the air
            }
        });
    }

    void push_blasts(float deltaSeconds) {
        fluid.expansionSource.clear();
        if (blasts.empty()) return;
        fluid.expansionSource.assign(fluid.density.size(), 0.0F);
        const bool ring = timeline.kind == RtpEffectKind::Shockwave, splash = timeline.kind == RtpEffectKind::Splash;
        for (Blast& blast : blasts) {
            const bool fresh = blast.age <= 0.0F;
            const float drive = push * blast.power * (1.0F - smooth(0.0F, blast.pushSeconds, blast.age));
            each_cell_in_order([&](std::size_t index, Float3 p) {
                if (fluid.cellTypes[index] == dve::GridFluidCellType::Solid) return;
                const Float3 offset = subtract(p, blast.center);
                const float distance = length(offset) / blast.radius;
                if (distance >= 1.9F || (distance >= 1.0F && !(ring && fresh))) return;
                // Ragged edge: a perfect ball of gas stays a perfect ball.
                const float ragged = noise(p.x * 3.3F / blast.radius, p.y * 3.3F / blast.radius + clock, p.z * 3.3F / blast.radius);
                const float weight = 1.0F - smooth(0.45F + 0.4F * ragged, 1.0F, distance);
                fluid.expansionSource[index] += drive * weight;
                if (!fresh) return;
                if (ring) {
                    // Frost only in a band around the clear centre; the push then drives it outwards.
                    const float band = std::hypot(offset.x, offset.z) / blast.radius;
                    fluid.density[index] += 1.5F * blast.power * smooth(0.8F, 1.1F, band) * (1.0F - smooth(1.3F, 1.75F, band)) *
                                            (1.0F - smooth(0.5F, 1.1F, p.y / blast.radius)) * (0.45F + 0.9F * ragged);
                    return;
                }
                if (splash) {
                    // A crown: up everywhere, outwards at the rim, broken into fingers.
                    const float around = std::atan2(offset.z, offset.x);
                    const float finger = 0.15F + 1.35F * smooth(0.3F, 0.7F, noise(around * 2.2F + 9.0F, blast.radius * 31.0F, 0.5F));
                    fluid.density[index] += 1.5F * blast.power * weight;
                    fluid.flame[index] += 1.2F * blast.power * weight;
                    accelerate(index, {offset.x / blast.radius * 13.0F * finger * weight, 15.0F * finger * blast.power * weight,
                                       offset.z / blast.radius * 13.0F * finger * weight});
                    return;
                }
                if (burning) {
                    fluid.fuel[index] = std::max(fluid.fuel[index], std::min(0.62F * blast.power, 0.9F) * weight);
                    fluid.temperature[index] = std::max(fluid.temperature[index], 1.7F * weight);
                    fluid.density[index] += 0.25F * weight;
                    fluid.flame[index] += 1.6F * blast.power * weight;
                } else {
                    fluid.density[index] += 1.4F * blast.power * weight;
                }
            });
            blast.age += deltaSeconds;
        }
        std::erase_if(blasts, [](const Blast& blast) { return blast.age >= blast.pushSeconds; });
    }

    // Eddies the grid is too coarse to grow by itself. Each component ignores its own axis, so the
    // field is divergence-free before it is limited to the gas.
    void stir(float deltaSeconds) {
        if (!(turbulence > 0.0F)) return;
        const float width = static_cast<float>(fluid.settings.dimensions.x) * fluid.settings.cellSize;
        const float coarse = 8.0F / width, fine = 18.0F / width, drift = clock * 0.9F;
        const auto eddy = [&](float a, float b, float seed) {
            return 2.0F * (0.65F * noise(a * coarse, b * coarse - drift, seed + clock * 0.7F) +
                           0.35F * noise(a * fine, b * fine - 2.0F * drift, seed + 40.0F + clock * 1.3F)) - 1.0F;
        };
        std::vector<Float3> kicks(fluid.density.size());
        each_cell([&](std::size_t index, Float3 p) {
            const float gas = std::min(1.0F, 2.0F * fluid.density[index] + fluid.flame[index] + 1.4F * fluid.temperature[index]);
            if (gas < 0.02F || fluid.cellTypes[index] == dve::GridFluidCellType::Solid) return;
            const float strength = 2.0F * turbulence * gas * deltaSeconds;
            kicks[index] = {strength * eddy(p.z, p.y, 3.0F), 0.6F * strength * eddy(p.x, p.z, 17.0F), strength * eddy(p.x, p.y, 29.0F)};
        });
        for (std::size_t index = 0U; index < kicks.size(); ++index)
            if (kicks[index].x != 0.0F || kicks[index].y != 0.0F || kicks[index].z != 0.0F) accelerate(index, kicks[index]);
    }

    void step(float deltaSeconds, Float3 sunDirection, bool loop) {
        if (loop && timeline.finished(seconds)) {
            dve::clear_grid_fluid(fluid);
            blasts.clear();
            seconds = 0.0F;
        }
        const Float3 base = emitter();
        for (const RtpEffectBeat& beat : timeline.beats_between(seconds, seconds + deltaSeconds))
            blasts.push_back({add(base, multiply(beat.offset, emitterRadius)), beat.radius * emitterRadius,
                              beat.power, 0.0F, timeline.pushSeconds});
        feed(timeline.feed(seconds), deltaSeconds);
        push_blasts(deltaSeconds);
        stir(deltaSeconds);
        telemetry = gridStep ? gridStep(fluid,deltaSeconds) : dve::step_grid_fluid(fluid, deltaSeconds);
        seconds += deltaSeconds;
        clock += deltaSeconds;
        shade(sunDirection);
    }

    // Fills the view: fields, light through the smoke, and the flame's own lights.
    void shade(Float3 sunDirection) {
        const auto& s = fluid.settings;
        const auto [nx, ny, nz] = s.dimensions;
        const std::size_t count = fluid.density.size();
        const float visible = timeline.visibility(seconds);
        view.density.resize(count); view.flame.resize(count); view.tempK.resize(count);
        view.sunLight.resize(count); view.skyLight.resize(count);
        const float width = static_cast<float>(nx) * s.cellSize, height = static_cast<float>(ny) * s.cellSize;
        each_cell([&](std::size_t index, Float3 p) {
            // Thins out over the last few cells before an open side, so gas never ends in a flat cut.
            const float side = std::min({p.x, p.z, width - p.x, width - p.z, height - p.y}) / s.cellSize;
            const float shown = visible * smooth(0.5F, 5.5F, side);
            view.density[index] = fluid.density[index] * shown;
            view.flame[index] = fluid.flame[index] * shown;
            view.tempK[index] = kAmbientKelvin + 1.0e3F * std::max(0.0F, fluid.temperature[index]);
        });
        const auto extinction = [&](std::size_t index) {
            return view.density[index] * view.smokeExtinction + view.flame[index] * view.flameExtinction;
        };
        // Self-shadowing in one sweep per light: walk the grid away from the light, plane by plane,
        // each cell reading what reached the plane before it. Solids block, and the interpolation
        // softens the shadow a little with distance.
        const std::array<std::int64_t, 3> size{nx, ny, nz}, step{1, nx, static_cast<std::int64_t>(nx) * ny};
        const auto sweep = [&](Float3 towards, std::vector<float>& reaching) {
            const std::array<float, 3> d{towards.x, towards.y, towards.z};
            std::size_t axis = 0U;
            for (std::size_t k = 1U; k < 3U; ++k) if (std::abs(d[k]) > std::abs(d[axis])) axis = k;
            const std::size_t a = (axis + 1U) % 3U, b = (axis + 2U) % 3U;
            const float along = std::abs(d[axis]), shiftA = d[a] / along, shiftB = d[b] / along;
            const float length = s.cellSize / along;
            const bool upwards = d[axis] > 0.0F;
            const std::int64_t to = upwards ? step[axis] : -step[axis];
            for (std::int64_t n = 0; n < size[axis]; ++n) {
                const std::int64_t plane = upwards ? size[axis] - 1 - n : n;
                for (std::int64_t j = 0; j < size[b]; ++j)
                    for (std::int64_t i = 0; i < size[a]; ++i) {
                        const std::int64_t at = plane * step[axis] + i * step[a] + j * step[b];
                        const auto cell = static_cast<std::size_t>(at);
                        if (fluid.cellTypes[cell] == dve::GridFluidCellType::Solid) { reaching[cell] = 0.0F; continue; }
                        float light = 1.0F;
                        if (n > 0) {
                            const float fa = static_cast<float>(i) + shiftA, fb = static_cast<float>(j) + shiftB;
                            const float ia = std::floor(fa), ib = std::floor(fb);
                            light = 0.0F;
                            for (std::int64_t corner = 0; corner < 4; ++corner) {
                                const std::int64_t ca = static_cast<std::int64_t>(ia) + (corner & 1), cb = static_cast<std::int64_t>(ib) + (corner >> 1);
                                const float weight = ((corner & 1) != 0 ? fa - ia : 1.0F - fa + ia) * ((corner >> 1) != 0 ? fb - ib : 1.0F - fb + ib);
                                if (!(weight > 0.0F)) continue;
                                const bool outside = ca < 0 || cb < 0 || ca >= size[a] || cb >= size[b];
                                light += weight * (outside ? 1.0F : arriving[static_cast<std::size_t>((plane * step[axis] + to) + ca * step[a] + cb * step[b])]);
                            }
                        }
                        const float half = std::exp(-0.5F * length * extinction(cell));
                        reaching[cell] = light * half;          // to the middle of the cell
                        arriving[cell] = light * half * half;   // and out of its far side
                    }
            }
        };
        arriving.assign(count, 0.0F);
        sweep(normalize(sunDirection), view.sunLight);
        std::fill(arriving.begin(), arriving.end(), 0.0F);
        sweep({0.0F, 1.0F, 0.0F}, view.skyLight);
        view.maxTempK = *std::max_element(view.tempK.begin(), view.tempK.end());
        view.maxSmoke = *std::max_element(view.density.begin(), view.density.end());
        ++view.simFrame;
        collect_flame_lights();
    }

    void collect_flame_lights() {
        view.lights.clear();
        const Float3 cold{view.flameGlow[0], view.flameGlow[1], view.flameGlow[2]};
        const bool glows = cold.x + cold.y + cold.z > 0.0F;
        if (!glows && (!burning || !(view.emissionScale > 0.0F))) return;
        const auto [nx, ny, nz] = fluid.settings.dimensions;
        const float cell = fluid.settings.cellSize;
        const float volume = cell * cell * cell;
        struct Row { Float3 power{}; double weight{}, x{}, y{}, z{}, spread{}; };
        std::vector<Row> rows(ny);
        const auto& table = dve::render::blackbody_table();
        double total = 0.0;
        for (std::uint32_t z = 0U; z < nz; ++z)
            for (std::uint32_t y = 0U; y < ny; ++y)
                for (std::uint32_t x = 0U; x < nx; ++x) {
                    const std::size_t index = (static_cast<std::size_t>(z) * ny + y) * nx + x;
                    if (view.tempK[index] < 900.0F && !(glows && view.flame[index] > 0.01F)) continue;
                    const float absorbing = view.flame[index] * view.flameExtinction +
                                            view.density[index] * view.smokeExtinction * (1.0F - view.smokeAlbedo[1]);
                    // Light made deep inside a thick flame is partly absorbed on the way out.
                    const float extinct = view.flame[index] * view.flameExtinction + view.density[index] * view.smokeExtinction;
                    const float escaping = volume / (1.0F + extinct * 0.25F);
                    const Float3 glow = add(
                        multiply(dve::render::sample_blackbody_table(table, view.tempK[index]), absorbing * view.emissionScale * escaping),
                        multiply(cold, view.flame[index] * view.flameExtinction * escaping));
                    const double weight = static_cast<double>(glow.x) + glow.y + glow.z;
                    if (!(weight > 0.0)) continue;
                    Row& row = rows[y];
                    row.power = add(row.power, glow);
                    row.weight += weight;
                    row.x += weight * (x + 0.5); row.y += weight * (y + 0.5); row.z += weight * (z + 0.5);
                    total += weight;
                }
        if (!(total > 1.0e-5)) return;
        // Split the flame by height into bands of equal power.
        Row band{};
        double passed = 0.0;
        std::size_t made = 0U;
        for (std::uint32_t y = 0U; y < ny; ++y) {
            const Row& row = rows[y];
            band.power = add(band.power, row.power);
            band.weight += row.weight; band.x += row.x; band.y += row.y; band.z += row.z;
            band.spread += row.weight > 0.0 ? 1.0 : 0.0;
            passed += row.weight;
            const bool full = passed >= total * static_cast<double>(made + 1U) / static_cast<double>(kMaximumFlameLights) - 1.0e-9 * total;
            if (!(band.weight > 0.0) || (!full && y + 1U < ny) || made == kMaximumFlameLights) continue;
            RtpFlameLight lamp;
            lamp.position = {view.worldMin[0] + static_cast<float>(band.x / band.weight) * cell,
                             view.worldMin[1] + static_cast<float>(band.y / band.weight) * cell,
                             view.worldMin[2] + static_cast<float>(band.z / band.weight) * cell};
            lamp.intensity = {band.power.x, band.power.y, band.power.z};
            lamp.radius = std::max(2.0F * cell, 0.5F * static_cast<float>(band.spread) * cell);
            view.lights.push_back(lamp);
            band = {};
            ++made;
        }
    }
};

RtpPlugin::RtpPlugin(RtpPluginConfig config)
    : config_(config) {}

RtpPlugin::~RtpPlugin() {
    if (simulation_ && simulation_->job.valid()) simulation_->job.wait();
}

dve::render::ResolvedLightingOptions RtpPlugin::resolveUx1(
    const dve::render::LightingOptions& requested) const {
    const auto caps = config_.preferIntelB570Xpu
        ? dve::render::DeviceCapabilities::vulkanIntelArcB570Xpu()
        : dve::render::DeviceCapabilities::vulkanGtx1080Current();
    return dve::render::resolveLightingOptions(requested, caps);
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
    hasPreset_ = true;
    rebuildSimulation();
    return true;
}

void RtpPlugin::setWorldCenter(float cx, float cy, float cz, float halfExtentMeters) {
    const float half = std::max(0.0F, halfExtentMeters);
    if (cx == center_.x && cy == center_.y && cz == center_.z && half == halfExtent_) return;
    center_ = {cx, cy, cz};
    halfExtent_ = half;
    if (hasPreset_) rebuildSimulation();
}

void RtpPlugin::rebuildSimulation() {
    if (simulation_ && simulation_->job.valid()) simulation_->job.wait();
    const auto& gpu = profile_.gpu;
    auto simulation = std::make_unique<Simulation>();
    Simulation& sim = *simulation;
    const RtpEffectKind kind = effect_kind_for_preset(profile_.name);
    sim.timeline = make_effect_timeline(kind);
    // Frost, venom and blood do not burn, whatever their presets' combustion fields say.
    const bool cold = kind == RtpEffectKind::Shockwave || kind == RtpEffectKind::Tendrils || kind == RtpEffectKind::Splash;
    sim.burning = !cold && gpu.arrhenius_gain > 10.0F && gpu.blackbody_intensity > 0.05F;
    const EffectStyle style = effect_style(kind, sim.burning);
    const float half = halfExtent_ > 0.0F ? std::max(halfExtent_, 0.25F) : style.halfWidth;
    const std::uint32_t across = config_.quality == RtpVolumeQuality::Low ? 24U
                               : config_.quality == RtpVolumeQuality::Medium ? 40U : 56U;
    // Rounded to 8 so the pressure multigrid coarsens evenly.
    const auto up = std::max(16U, static_cast<std::uint32_t>(static_cast<float>(across) * style.aspect / 8.0F + 0.5F) * 8U);

    dve::GridFluidSettings settings = mapToDveGridFluidSettings();
    settings.dimensions = {across, up, across};
    settings.cellSize = 2.0F * half / static_cast<float>(across);
    settings.scalarAdvection = dve::GridFluidAdvection::MacCormack;
    settings.traceOrder = config_.quality == RtpVolumeQuality::High ? 2U : 1U;
    settings.maximumSubsteps = 3U;
    settings.maximumCfl = 3.0F;
    settings.maximumSubstepSeconds = 1.0F / 30.0F;
    settings.workerSlabs = config_.workerSlabs;
    settings.pressureSolver = dve::GridFluidPressureSolver::MultigridPcg;
    settings.pressureRelativeTolerance = 1.0e-3F;
    settings.pressureMaximumIterations = 24U;
    settings.openFaces = dve::kGridFluidOpenAllButFloor;
    settings.physicalFire = true;
    settings.combustionEnabled = sim.burning;
    settings.ambientTemperature = 0.0F;      // kilokelvin above the surrounding air
    settings.ambientKelvin = kAmbientKelvin;
    // The preset's own buoyancy leans on the effect's.
    settings.temperatureBuoyancy = style.buoyancy * std::clamp(std::pow(std::max(gpu.buoyancy, 1.0F) / 25.0F, 0.25F), 0.75F, 1.5F);
    settings.smokeWeight = style.weight;
    settings.vorticityConfinement = std::clamp(0.03F * gpu.vorticity_strength, 0.3F, 1.5F);
    settings.ignitionTemperature = 0.26F;    // ~550 K
    settings.burnRate = kind == RtpEffectKind::Explosion ? 14.0F : 30.0F;
    // Coarse cells smear the thin reaction sheet, which costs flame temperature; burning hotter
    // buys it back, still under the ceiling below.
    settings.heatRelease = 13.0F;
    settings.maximumFlameKelvin = 1950.0F;
    settings.gasExpansion = 0.7F;
    settings.radiativeCooling = 0.2F;
    settings.sootOxidation = sim.timeline.steady() ? 9.0F : 1.2F;
    settings.smokeYield = style.smokeYield;
    settings.flameYield = 26.0F;
    settings.flameDissipation = style.flameLoss;
    settings.temperatureDissipation = style.temperatureLoss;
    settings.densityDissipation = style.densityLoss;
    settings.fuelDissipation = 0.3F;
    std::string error;
    sim.gridStep=config_.gridStep;
    sim.fluid = dve::make_grid_fluid_state(settings, &error);
    if (sim.fluid.density.empty()) { hasPreset_ = false; return; }
    sim.emitterRadius = style.emitterRadius * half;
    sim.turbulence = style.turbulence;
    sim.push = style.push;
    sim.warmSteps = sim.timeline.steady() ? 30U : 0U;

    RtpVolumeView& view = sim.view;
    view.gridX = across; view.gridY = up; view.gridZ = across;
    const float height = static_cast<float>(up) * settings.cellSize;
    view.worldMin = {center_.x - half, center_.y, center_.z - half};
    view.worldMax = {center_.x + half, center_.y + height, center_.z + half};
    view.ambientTempK = kAmbientKelvin;
    view.combustionEnabled = sim.burning;
    view.presetName = profile_.name;
    view.activeBricks = static_cast<std::uint32_t>(brickPool_.active_bricks().size());
    // Optical thickness is per metre, so a larger copy of an effect needs thinner gas to look alike.
    const float scale = style.halfWidth / half;
    view.smokeExtinction = style.smokeExtinction * scale * std::clamp(config_.sootOpacity, 0.F, 64.F);
    view.flameExtinction = style.flameExtinction * scale;
    view.emissionScale = sim.burning ? style.emission : 0.0F;
    view.smokeAlbedo = style.albedo;
    view.flameGlow = style.glow;
    const std::size_t count = sim.fluid.density.size();
    view.density.assign(count, 0.0F);
    view.flame.assign(count, 0.0F);
    view.tempK.assign(count, kAmbientKelvin);
    view.sunLight.assign(count, 1.0F);
    view.skyLight.assign(count, 1.0F);

    const std::uint64_t revision = volumeView_.revision;
    simulation_ = std::move(simulation);
    volumeView_ = simulation_->view;
    volumeView_.revision = revision + 1U;
    telemetry_ = {};
    sceneSolids_.clear();
    backlogSeconds_ = 0.0F;
    maskDirty_ = !colliders_.empty();
}

float RtpPlugin::cellSize() const noexcept {
    return simulation_ ? (volumeView_.worldMax[0] - volumeView_.worldMin[0]) / static_cast<float>(volumeView_.gridX) : 0.0F;
}

RtpEffectKind RtpPlugin::effectKind() const noexcept { return effect_kind_for_preset(profile_.name); }

void RtpPlugin::setSolids(const SolidTest& solid) {
    sceneSolids_.clear();
    maskDirty_ = true;
    if (!solid || !simulation_) return;
    sceneSolids_.assign(volumeView_.density.size(), 0U);
    const float cell = cellSize();
    std::size_t index = 0U;
    for (std::uint32_t z = 0U; z < volumeView_.gridZ; ++z)
        for (std::uint32_t y = 0U; y < volumeView_.gridY; ++y)
            for (std::uint32_t x = 0U; x < volumeView_.gridX; ++x, ++index)
                // Any solid octant fills the cell, so a wall thinner than a cell still holds smoke.
                for (std::uint32_t corner = 0U; corner < 8U && sceneSolids_[index] == 0U; ++corner)
                    if (solid({volumeView_.worldMin[0] + (static_cast<float>(x) + 0.25F + 0.5F * static_cast<float>(corner & 1U)) * cell,
                               volumeView_.worldMin[1] + (static_cast<float>(y) + 0.25F + 0.5F * static_cast<float>((corner >> 1U) & 1U)) * cell,
                               volumeView_.worldMin[2] + (static_cast<float>(z) + 0.25F + 0.5F * static_cast<float>(corner >> 2U)) * cell}))
                        sceneSolids_[index] = 1U;
}

void RtpPlugin::setColliders(std::vector<RtpCollider> colliders) {
    colliders_ = std::move(colliders);
    maskDirty_ = true;
}

void RtpPlugin::triggerImpact(Float3 worldPosition, float radiusMeters) {
    if (!simulation_ || !(radiusMeters > 0.0F)) return;
    if (pendingImpacts_.size() < 16U) pendingImpacts_.push_back({worldPosition, radiusMeters});
}

void RtpPlugin::describeResident(ResidentInputs& input) const {
    if(!simulation_) return;
    input.grid=simulation_->fluid.settings;
    input.radius=simulation_->emitterRadius;
    input.turbulence=simulation_->turbulence;
    input.solid.assign(sceneSolids_.begin(),sceneSolids_.end());
    input.solid.resize(simulation_->fluid.density.size());
}

void RtpPlugin::restart() {
    if (!simulation_) return;
    finishPendingStep();
    dve::clear_grid_fluid(simulation_->fluid);
    simulation_->blasts.clear();
    simulation_->seconds = 0.0F;
}

void RtpPlugin::beginStep(float dtSeconds) {
    Simulation& sim = *simulation_;
    if (maskDirty_) {
        std::vector<std::uint8_t> mask = sceneSolids_;
        mask.resize(sim.fluid.cellTypes.size(), 0U);
        if (!colliders_.empty())
            sim.each_cell([&](std::size_t index, Float3 p) {
                const Float3 world{volumeView_.worldMin[0] + p.x, volumeView_.worldMin[1] + p.y, volumeView_.worldMin[2] + p.z};
                for (const RtpCollider& collider : colliders_)
                    if (collider.contains(world)) { mask[index] = 1U; break; }
            });
        (void)dve::set_grid_fluid_solid_mask(sim.fluid, mask);
        maskDirty_ = false;
    }
    for (const auto& [position, radius] : pendingImpacts_)
        sim.blasts.push_back({subtract(position, {volumeView_.worldMin[0], volumeView_.worldMin[1], volumeView_.worldMin[2]}),
                              std::max(radius, 1.5F * cellSize()), 0.8F, 0.0F, 0.05F});
    pendingImpacts_.clear();
    const auto work = [&sim, dtSeconds, sun = sunDirection_, loop = config_.loop] {
        for (; sim.warmSteps > 0U; --sim.warmSteps) sim.step(1.0F / 30.0F, sun, loop);
        sim.step(dtSeconds, sun, loop);
    };
    if (config_.asynchronous) sim.job = std::async(std::launch::async, work);
    else work();
}

void RtpPlugin::publishStep() {
    const std::uint64_t revision = volumeView_.revision;
    volumeView_ = simulation_->view;
    volumeView_.revision = revision + 1U;
    telemetry_ = simulation_->telemetry;
}

void RtpPlugin::finishPendingStep() {
    if (!simulation_ || !simulation_->job.valid()) return;
    simulation_->job.get();
    publishStep();
}

void RtpPlugin::tick(float dtSeconds,
                     const dve::RegionDirtyDispatchStats& dirtyStats,
                     dve::render::LightRegistry* registry,
                     dve::render::AliasTable* outAliasTable) {
    if (!hasPreset_ || !(dtSeconds > 0.0F)) {
        return;
    }
    // A slow machine drops simulated time rather than falling further behind.
    backlogSeconds_ = std::min(backlogSeconds_ + dtSeconds, 1.0F / 15.0F);
    if (simulation_->job.valid() && simulation_->job.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        finishPendingStep();
    if (!simulation_->job.valid()) {
        beginStep(std::exchange(backlogSeconds_, 0.0F));
        if (!config_.asynchronous) publishStep();
    }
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
        tick(1.0F / 60.0F);
        finishPendingStep();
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
