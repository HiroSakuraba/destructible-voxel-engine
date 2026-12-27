#include "dve/render/light_probe_bake.hpp"

#include <algorithm>
#include <cmath>
#include <future>

#include "dve/transform.hpp"

namespace dve::render {
namespace {
constexpr float kPi = 3.14159265F;
Float3 scaled(Float3 a, float s) noexcept { return {a.x * s, a.y * s, a.z * s}; }
Float3 tinted(Float3 a, Float3 b) noexcept { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
struct Hit { bool sky{true}, back{}; Float3 place{}, normal{}, color{}, direct{}; };
// What the lamps and the sun give a surface at p
Float3 direct_light(const DistanceField& field, const LightProbeScene& scene, Float3 p, Float3 n) {
    Float3 sum{};
    const float up = dot(n, scene.sunDirection);
    if (up > 0.0F && scene.sun.x + scene.sun.y + scene.sun.z > 0.0F) sum = scaled(scene.sun, up * field.visibility(p, scene.sunDirection, 1.0e4F, scene.sunSpread));
    for (const LightProbeLamp& l : scene.lamps) { // as shaders/common/black_light.hlsli, UltravioletAt
        const Float3 to{l.place.x - p.x, l.place.y - p.y, l.place.z - p.z}; const float d2 = dot(to, to), away = std::sqrt(std::max(d2, 1.0e-6F)), far = l.reach * l.reach; const Float3 d = scaled(to, 1.0F / away); const float facing = dot(n, d);
        if (!(facing > 0.0F) || !(l.strength > 0.0F)) continue;
        float cone = 1.0F; if (l.cosCone > -0.99F) { const float inner = l.cosCone + (1.0F - l.cosCone) * 0.45F, t = std::clamp((-dot(d, l.way) - l.cosCone) / std::max(inner - l.cosCone, 1.0e-5F), 0.0F, 1.0F); cone = t * t * (3.0F - 2.0F * t); }
        const float e = l.strength * cone * far / (d2 + 0.12F * far) * facing / kPi; if (e <= 1.0e-5F) continue;
        sum = add(sum, scaled(l.color, e * field.visibility(p, d, away, 0.02F)));
    }
    return sum;
}
} // namespace

Float3 probe_direction(std::uint32_t i, std::uint32_t n) noexcept { const float y = 1.0F - 2.0F * (static_cast<float>(i) + 0.5F) / static_cast<float>(n), r = std::sqrt(std::max(0.0F, 1.0F - y * y)), a = 2.39996323F * static_cast<float>(i); return {r * std::cos(a), y, r * std::sin(a)}; }

bool LightProbeSettings::validate() const noexcept {
    std::uint64_t n = 1; for (const auto d : dimensions) { if (d < 3U || d > 256U) return false; n *= d; }
    return n <= 1024U && spacing >= 0.05F && spacing <= 1000.0F && rays >= 16U && rays <= 4096U && bounces >= 1U && bounces <= 16U;
}

IrradianceProbeGrid place_light_probes(const LightProbeSettings& s, Float3 focus) {
    IrradianceProbeGrid grid; if (!s.validate()) return grid;
    grid.dimensions = s.dimensions; grid.cellSize = {s.spacing, s.spacing, s.spacing}; grid.probes.resize(static_cast<std::size_t>(s.dimensions[0]) * s.dimensions[1] * s.dimensions[2]);
    const auto first = [&](float v, std::uint32_t n) { return (std::floor(v / s.spacing + 0.5F) - static_cast<float>(n / 2U)) * s.spacing; }; // whole steps: probes keep their places
    grid.origin = {first(focus.x, s.dimensions[0]), first(focus.y, s.dimensions[1]), first(focus.z, s.dimensions[2])};
    return grid;
}

IrradianceProbeGrid bake_light_probes(const DistanceField& field, const LightProbeScene& scene, const LightProbeSettings& settings, Float3 focus) {
    IrradianceProbeGrid grid = place_light_probes(settings, focus); if (grid.probes.empty() || field.empty() || field.paint.size() != field.distance.size() || field.facing.size() != field.distance.size() || scene.sky.size() != settings.rays) return {};
    const std::size_t count = grid.probes.size(), rays = settings.rays; const auto dims = grid.dimensions;
    std::vector<Float3> ways(rays); const std::vector<Float3>& sky = scene.sky; std::vector<std::array<float, 9>> basis(rays); constexpr std::array<float, 9> kernel{kPi, 2.0F * kPi / 3.0F, 2.0F * kPi / 3.0F, 2.0F * kPi / 3.0F, kPi / 4.0F, kPi / 4.0F, kPi / 4.0F, kPi / 4.0F, kPi / 4.0F};
    for (std::size_t r = 0; r < rays; ++r) { ways[r] = probe_direction(static_cast<std::uint32_t>(r), settings.rays); basis[r] = irradiance_sh9_basis(ways[r]); }
    const auto place = [&](std::size_t i) { const std::size_t x = i % dims[0], y = i / dims[0] % dims[1], z = i / dims[0] / dims[1]; return Float3{grid.origin.x + grid.cellSize.x * static_cast<float>(x), grid.origin.y + grid.cellSize.y * static_cast<float>(y), grid.origin.z + grid.cellSize.z * static_cast<float>(z)}; };
    const auto everywhere = [&](const auto& work) { // in a few threads, so that a game beside it keeps its own
        std::vector<std::future<void>> threads; constexpr std::size_t lanes = 4U;
        for (std::size_t t = 1; t < lanes; ++t) threads.push_back(std::async(std::launch::async, [&, t] { for (std::size_t i = t; i < count; i += lanes) work(i); }));
        for (std::size_t i = 0; i < count; i += lanes) work(i);
        for (auto& t : threads) t.get();
    };
    std::vector<Hit> hits(count * rays); std::vector<std::uint8_t> buried(count);
    everywhere([&](std::size_t i) {
        const Float3 from = place(i); std::size_t back = 0;
        for (std::size_t r = 0; r < rays; ++r) {
            Hit& h = hits[i * rays + r]; const DistanceField::Surface s = field.first_surface(from, ways[r], 1.0e4F); if (!s.found) continue;
            h.sky = false; h.normal = s.normal; h.color = s.color;
            if (dot(s.normal, ways[r]) > 0.0F) { if (s.thin) h.normal = scaled(s.normal, -1.0F); else { h.back = true; ++back; continue; } }
            h.place = add(add(s.place, scaled(ways[r], -s.cell)), scaled(h.normal, s.cell)); h.direct = direct_light(field, scene, h.place, h.normal);
        }
        buried[i] = back * 4U > rays ? 1U : 0U;
    });
    IrradianceProbeGrid before = grid;
    for (std::uint32_t round = 0; round < settings.bounces; ++round) {
        everywhere([&](std::size_t i) {
            IrradianceProbe probe; probe.confidence = 1.0F;
            if (buried[i] == 0U) for (std::size_t r = 0; r < rays; ++r) {
                const Hit& h = hits[i * rays + r]; Float3 light = sky[r];
                if (!h.sky) {
                    if (h.back) continue;
                    light = h.direct;
                    if (round > 0U) { const auto more = sample_irradiance_probe_grid_visible(before, h.place, h.normal, [](Float3, Float3) { return true; }); light = add(light, scaled({std::max(more.irradiance.x, 0.0F), std::max(more.irradiance.y, 0.0F), std::max(more.irradiance.z, 0.0F)}, 1.0F / kPi)); }
                    light = tinted(light, h.color);
                }
                for (std::size_t k = 0; k < 9U; ++k) probe.sh[k] = add(probe.sh[k], scaled(light, basis[r][k] * kernel[k] * 4.0F * kPi / static_cast<float>(rays)));
            }
            grid.probes[i] = probe;
        });
        // Probes inside rock take after their neighbours, so that light neither leaks in nor out through them
        std::vector<std::uint8_t> known(count); for (std::size_t i = 0; i < count; ++i) known[i] = buried[i] == 0U ? 1U : 0U;
        for (int pass = 0; pass < 4; ++pass) {
            auto now = known;
            for (std::size_t i = 0; i < count; ++i) if (known[i] == 0U) {
                const int x = static_cast<int>(i % dims[0]), y = static_cast<int>(i / dims[0] % dims[1]), z = static_cast<int>(i / dims[0] / dims[1]); IrradianceProbe sum; float n = 0.0F;
                for (const auto& o : {std::array{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}}) {
                    const int a = x + o[0], b = y + o[1], c = z + o[2]; if (a < 0 || b < 0 || c < 0 || a >= static_cast<int>(dims[0]) || b >= static_cast<int>(dims[1]) || c >= static_cast<int>(dims[2])) continue;
                    const std::size_t j = (static_cast<std::size_t>(c) * dims[1] + static_cast<std::size_t>(b)) * dims[0] + static_cast<std::size_t>(a); if (known[j] == 0U) continue;
                    for (std::size_t k = 0; k < 9U; ++k) sum.sh[k] = add(sum.sh[k], grid.probes[j].sh[k]);
                    n += 1.0F;
                }
                if (n > 0.0F) { for (auto& v : sum.sh) v = scaled(v, 1.0F / n); grid.probes[i] = sum; now[i] = 1U; }
            }
            known = std::move(now);
        }
        before = grid;
    }
    // At the rim the sky takes over
    for (std::size_t i = 0; i < count; ++i) { const std::size_t x = i % dims[0], y = i / dims[0] % dims[1], z = i / dims[0] / dims[1]; if (x == 0U || y == 0U || z == 0U || x + 1U == dims[0] || y + 1U == dims[1] || z + 1U == dims[2]) grid.probes[i].confidence = 0.0F; }
    return grid;
}

} // namespace dve::render
