#include "land_shape.hpp"


#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include "scatter_core.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace dve::vegetation {
namespace {
constexpr float kTurn = 6.2831853F;
float ease(float t) { t = std::clamp(t, 0.0F, 1.0F); return t * t * (3.0F - 2.0F * t); }
float mix(float a, float b, float t) { return a + (b - a) * t; }
}

float river_center(const LandRiver& r, float z) noexcept {
    return r.x + r.bend * (std::sin(kTurn * z / r.wave) + 0.35F * std::sin(kTurn * z / (r.wave * 0.43F) + 1.3F));
}
float river_half_width(const LandRiver& r, float z) noexcept {
    return 0.5F * r.width * (1.0F + 0.28F * std::sin(kTurn * z / (r.wave * 0.31F) + 0.7F) + 0.12F * std::sin(kTurn * z / (r.wave * 0.11F)));
}

float LandShape::height(float x, float z, float hills) const noexcept {
    float h = hills;
    for (const LandValley& v : valleys) {
        const float off = std::abs(x - v.x - v.bend * std::sin(kTurn * z / v.wave)), away = ease((off - 0.5F * v.width) / std::max(v.slope, 1.0F));
        h = mix(v.floor + h * v.bumps, v.floor + v.rise * away + h, away);
    }
    for (const LandMesa& m : mesas) {
        const float dx = x - m.x, dz = z - m.z, d = std::sqrt(dx * dx + dz * dz); if (d > m.radius * (1.0F + m.rough) + 2.0F * m.edge) continue;
        // The rim goes in and out, coarsely and finely
        const float rim = m.radius * (1.0F + m.rough * (1.6F * (sc::fbm(seed + 41U, (x + 900.0F) / (0.8F * m.radius), (z + 900.0F) / (0.8F * m.radius), 3) - 0.5F) + 0.5F * (sc::fbm(seed + 43U, x / (0.16F * m.radius), z / (0.16F * m.radius), 3) - 0.5F)));
        h = mix(h, m.height + 0.12F * hills, ease((rim - d) / std::max(m.edge, 0.5F) + 0.5F));
    }
    for (const LandRiver& r : rivers) {
        const float off = std::abs(x - river_center(r, z)), half = river_half_width(r, z);
        const float bed = r.level - r.depth * std::max(0.0F, 1.0F - (off / half) * (off / half));
        // The shore comes down to the water, but no hill is raised to it
        h = std::min(h, mix(std::max(bed, off < half ? bed : r.level + 0.25F * (off - half) / std::max(r.bank, 0.1F)), h, ease((off - half) / std::max(r.bank, 0.1F))));
    }
    return h;
}

std::shared_ptr<const CookedPolygonAsset> make_river_water(const LandShape& land, float size, std::string* error) {
    if (land.rivers.empty()) return nullptr;
    auto asset = std::make_shared<CookedPolygonAsset>(); asset->objectId = 0x56454700000002ULL;
    // Ripples: many small waves whose lengths fit the square, as a map of normals
    constexpr std::uint32_t n = 512U; std::vector<std::uint8_t> normal(static_cast<std::size_t>(n) * n * 4U);
    struct Wave { float kx, ky, phase, height; }; std::vector<Wave> waves;
    std::uint32_t state = 77U; const auto chance = [&] { state = state * 1664525U + 1013904223U; return static_cast<float>(state >> 8U) / 16777216.0F; };
    for (int i = 0; i < 26; ++i) { const float k = 3.0F + 34.0F * chance() * chance(), a = 0.9F * (chance() - 0.5F) + 1.5707963F; waves.push_back({std::round(k * std::cos(a)), std::round(k * std::sin(a)), kTurn * chance(), 0.34F / (1.0F + 0.10F * k)}); }
    for (std::uint32_t y = 0; y < n; ++y) for (std::uint32_t x = 0; x < n; ++x) {
        float gx = 0.0F, gy = 0.0F;
        for (const Wave& w : waves) { const float c = w.height * std::cos(kTurn * (w.kx * static_cast<float>(x) + w.ky * static_cast<float>(y)) / static_cast<float>(n) + w.phase), k = std::hypot(w.kx, w.ky); gx += c * w.kx / k; gy += c * w.ky / k; }
        const float l = 1.0F / std::sqrt(1.0F + 0.10F * (gx * gx + gy * gy)); const auto byte = [](float v) { return static_cast<std::uint8_t>(std::clamp(v * 127.5F + 127.5F, 0.0F, 255.0F)); };
        auto* p = &normal[(static_cast<std::size_t>(y) * n + x) * 4U]; p[0] = byte(-0.316F * gx * l); p[1] = byte(-0.316F * gy * l); p[2] = byte(l); p[3] = 255U;
    }
    asset->images = {{"ripples", "image/png", n, n, std::move(normal)}}; asset->textures = {{"ripples", 0U, std::nullopt}};
    VoxelMaterialDefinition material; material.name = "river"; material.roughness = 0.07F; material.specular = 0.32F; // water sends back 2 percent
    PolygonMaterialBinding binding; binding.normal.texture = 0U; asset->materials = {material}; asset->materialBindings = {binding};
    constexpr int across = 10; const float step = 2.0F; const int rows = static_cast<int>(size / step);
    for (const LandRiver& r : land.rivers) {
        const auto first = static_cast<std::uint32_t>(asset->vertices.size());
        for (int i = 0; i <= rows; ++i) for (int k = 0; k <= across; ++k) {
            const float z = -0.5F * size + static_cast<float>(i) * step, half = river_half_width(r, z), u = 2.4F * static_cast<float>(k) / across - 1.2F, x = river_center(r, z) + u * half;
            PolygonVertex v; v.position = {x, r.level, z}; v.normal = {0, 1, 0}; v.tangent = {1, 0, 0, 1}; v.texcoord = {x / 9.0F, z / 9.0F};
            const float deep = std::clamp((1.0F - u * u) * 1.25F, 0.0F, 1.0F), patch = 0.75F + 0.5F * sc::fbm(land.seed + 61U, (x + 2000.0F) / 23.0F, (z + 2000.0F) / 37.0F, 3);
            v.color = {mix(r.shallow.x, r.deep.x, deep) * patch, mix(r.shallow.y, r.deep.y, deep) * patch, mix(r.shallow.z, r.deep.z, deep) * patch, 1.0F};
            asset->vertices.push_back(v);
        }
        for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(rows); ++i) for (std::uint32_t k = 0; k < across; ++k) {
            const std::uint32_t a = first + i * (across + 1U) + k, b = a + 1U, c = a + across + 1U, d = c + 1U; asset->indices.insert(asset->indices.end(), {a, c, b, b, c, d});
        }
    }
    asset->submeshes = {{"river", 0U, static_cast<std::uint32_t>(asset->indices.size()), 0U}};
    asset->bounds = {asset->vertices.front().position, asset->vertices.front().position};
    for (const auto& v : asset->vertices) {
        auto& b = asset->bounds; const Float3 p = v.position;
        b.minimum = {std::min(b.minimum.x, p.x), std::min(b.minimum.y, p.y), std::min(b.minimum.z, p.z)}; b.maximum = {std::max(b.maximum.x, p.x), std::max(b.maximum.y, p.y), std::max(b.maximum.z, p.z)};
    }
    asset->contentHash = polygon_asset_content_hash(*asset);
    if (const auto valid = validate_polygon_asset(*asset); !valid) { if (error) *error = "river: " + valid.message; return nullptr; }
    return asset;
}

} // namespace dve::vegetation
