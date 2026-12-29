#include "land_shape.hpp"

#include <array>
#include <map>
#include <utility>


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

struct FallPoint { Float3 at; float run; }; // the middle of the water, and how far it has come
constexpr float kPatch = 8.0F, kPatchRun = 24.0F; // the metres one picture of falling water covers, across and down

// Streaks of falling water, drawn out along the fall. The picture repeats in both directions.
std::vector<std::uint8_t> streaks(std::uint32_t wide, std::uint32_t tall, std::uint64_t seed) {
    const auto noise = [&](float x, float y, int nx, int ny) {
        const auto lattice = [&](int i, int j) { std::uint32_t h = static_cast<std::uint32_t>(seed) * 977U + static_cast<std::uint32_t>(i % nx) * 374761393U + static_cast<std::uint32_t>(j % ny) * 668265263U; h = (h ^ (h >> 13U)) * 1274126177U; return static_cast<float>((h ^ (h >> 16U)) & 0xFFFFU) / 65535.0F; };
        const float fx = x * static_cast<float>(nx), fy = y * static_cast<float>(ny); const int i = static_cast<int>(fx), j = static_cast<int>(fy);
        const auto smooth = [](float t) { return t * t * (3.0F - 2.0F * t); }; const float u = smooth(fx - static_cast<float>(i)), v = smooth(fy - static_cast<float>(j));
        return mix(mix(lattice(i, j), lattice(i + 1, j), u), mix(lattice(i, j + 1), lattice(i + 1, j + 1), u), v);
    };
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(wide) * tall * 4U, 255U);
    for (std::uint32_t y = 0; y < tall; ++y) for (std::uint32_t x = 0; x < wide; ++x) {
        const float u = static_cast<float>(x) / static_cast<float>(wide), v = static_cast<float>(y) / static_cast<float>(tall);
        const float thread = 0.5F * noise(u, v, 24, 5) + 0.3F * noise(u, v, 61, 17) + 0.2F * noise(u, v, 128, 64);
        const float white = std::clamp((thread - 0.5F) * 3.0F + 0.5F, 0.0F, 1.0F);
        auto* p = &rgba[(static_cast<std::size_t>(y) * wide + x) * 4U];
        p[0] = static_cast<std::uint8_t>(mix(200.0F, 255.0F, white)); p[1] = static_cast<std::uint8_t>(mix(220.0F, 255.0F, white)); p[2] = static_cast<std::uint8_t>(mix(232.0F, 255.0F, white));
    }
    return rgba;
}

// Over the top, over the lip, and down along the face until the ground is level again.
std::vector<FallPoint> fall_course(const LandFall& f, const std::function<float(float, float)>& ground) {
    const float dx = std::sin(f.toward / 57.29578F), dz = std::cos(f.toward / 57.29578F);
    const auto land = [&](float r) { return ground(f.x + dx * r, f.z + dz * r); };
    const float top = land(0.0F); float lip = 0.0F;
    while (lip < 500.0F && land(lip + 0.5F) > top - 5.0F) lip += 0.5F;   // bumps on the top are not the drop
    if (lip < 500.0F) while (lip > 0.0F && land(lip) < top - 2.0F) lip -= 0.5F;
    std::vector<FallPoint> course; if (lip >= 500.0F) return course;
    float run = 0.0F;
    const auto add = [&](float r, float y) {
        const Float3 p{f.x + dx * r, y, f.z + dz * r};
        if (!course.empty()) { const Float3 q = course.back().at; run += std::sqrt((p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y) + (p.z - q.z) * (p.z - q.z)); }
        course.push_back({p, run});
    };
    for (float r = std::max(0.0F, lip - 7.0F); r < lip; r += 1.0F) add(r, land(r) + 0.25F);
    const float brink = land(lip) + 0.35F; float y = brink;
    for (float s = 0.0F; s < 220.0F; s += 0.4F) {
        const float r = lip + s, under = land(r);
        y = std::min(y, std::max(under + 0.6F, brink - 0.55F * s * s));
        add(r, y);
        if (s > 3.0F && y - under < 0.8F && land(r + 3.0F) > under - 0.8F) break;
    }
    return course;
}

bool add_fall(CookedPolygonAsset& asset, const LandFall& f, const std::vector<FallPoint>& course, std::uint64_t seed) {
    const Float3 along{std::sin(f.toward / 57.29578F), 0.0F, std::cos(f.toward / 57.29578F)}, side{along.z, 0.0F, -along.x};
    std::uint32_t state = static_cast<std::uint32_t>(seed) + 991U;
    const auto chance = [&] { state = state * 1664525U + 1013904223U; return static_cast<float>(state >> 8U) / 16777216.0F; };
    const float top = course.front().at.y, drop = std::max(1.0F, top - course.back().at.y);
    // Long threads of white in blue-grey water, whiter the further it has fallen
    const auto shade = [&](float across, float run, float fallen) {
        const float thread = sc::fbm(seed + 71U, across * f.width * 0.9F + 40.0F, run / 11.0F, 3), fine = sc::fbm(seed + 73U, across * f.width * 2.6F + 90.0F, run / 3.5F, 2);
        return std::clamp((thread - 0.5F) * 3.2F + (fine - 0.5F) * 1.6F + 0.35F + 0.45F * fallen, 0.0F, 1.0F);
    };
    const auto color = [](float white) { return Float4{mix(0.48F, 0.97F, white), mix(0.66F, 0.99F, white), mix(0.74F, 1.0F, white), 1.0F}; };
    const auto at = [&](std::size_t i, float u, float out) {
        const float fallen = (top - course[i].at.y) / drop, half = 0.5F * f.width * (1.0F + 0.7F * fallen);
        const float billow = out + (0.3F + 1.6F * fallen) * (sc::fbm(seed + 79U, u * 3.0F + 20.0F, course[i].run / 6.0F, 3) - 0.35F);
        const Float3 p = course[i].at;
        return Float3{p.x + side.x * u * half + along.x * billow, p.y, p.z + side.z * u * half + along.z * billow};
    };
    const auto vertex = [&](Float3 p, Float3 normal, float white, float run) {
        PolygonVertex v; v.position = p; v.normal = normal; v.tangent = {side.x, side.y, side.z, 1.0F}; v.color = color(white);
        v.texcoord = {((p.x - f.x) * side.x + (p.z - f.z) * side.z) / kPatch, run / kPatchRun};
        asset.indices.push_back(static_cast<std::uint32_t>(asset.vertices.size())); asset.vertices.push_back(v);
    };
    const Float3 facing{along.x * 0.8F, 0.6F, along.z * 0.8F};
    if (f.voxel > 0.0F) { // the same water as cubes on a grid
        // Cubes across times cubes down the course: past a few million the picture is not worth the wait
        const double across = 2.0 * f.width / f.voxel, down = course.back().run / f.voxel;
        if (!(across * down < 4.0e6)) return false;
        std::map<std::array<int, 3>, std::pair<float, float>> cubes; const float c = f.voxel; // whiteness and run of each cube
        for (std::size_t i = 0; i + 1U < course.size(); ++i) {
            const int steps = 1 + static_cast<int>((course[i + 1U].run - course[i].run) / (0.5F * c)), wide = 2 + static_cast<int>(2.0F * f.width / c);
            for (int s = 0; s < steps; ++s) for (int k = 0; k <= wide; ++k) {
                const float u = 2.0F * static_cast<float>(k) / static_cast<float>(wide) - 1.0F, t = static_cast<float>(s) / static_cast<float>(steps);
                const Float3 a = at(i, u, 0.0F), b = at(i + 1U, u, 0.0F); const float fallen = (top - mix(a.y, b.y, t)) / drop;
                const float white = shade(u, mix(course[i].run, course[i + 1U].run, t), fallen);
                if (std::abs(u) > 0.72F && white < 0.45F) continue;
                cubes.try_emplace({static_cast<int>(std::floor(mix(a.x, b.x, t) / c)), static_cast<int>(std::floor(mix(a.y, b.y, t) / c)), static_cast<int>(std::floor(mix(a.z, b.z, t) / c))}, white, mix(course[i].run, course[i + 1U].run, t));
            }
        }
        for (const auto& [key, held] : cubes) for (int axis = 0; axis < 3; ++axis) for (int way = -1; way <= 1; way += 2) {
            std::array<int, 3> next = key; next[static_cast<std::size_t>(axis)] += way; if (cubes.contains(next)) continue;
            float n[3]{}, corner[4][3]{}; n[axis] = static_cast<float>(way);
            const int b = (axis + 1) % 3, d = (axis + 2) % 3;
            for (int q = 0; q < 4; ++q) {
                const int i = way > 0 ? q : 3 - q; corner[q][axis] = (static_cast<float>(key[static_cast<std::size_t>(axis)]) + (way > 0 ? 1.0F : 0.0F)) * c;
                corner[q][b] = (static_cast<float>(key[static_cast<std::size_t>(b)]) + (i == 1 || i == 2 ? 1.0F : 0.0F)) * c;
                corner[q][d] = (static_cast<float>(key[static_cast<std::size_t>(d)]) + (i >= 2 ? 1.0F : 0.0F)) * c;
            }
            for (const int q : {0, 1, 2, 0, 2, 3}) vertex({corner[q][0], corner[q][1], corner[q][2]}, {n[0], n[1], n[2]}, held.first, held.second + c * static_cast<float>(key[1]) - corner[q][1]);
        }
    } else {
        constexpr int across = 16;
        for (int layer = 0; layer < 2; ++layer) for (std::size_t i = 0; i + 1U < course.size(); ++i) for (int k = 0; k < across; ++k) {
            const float u0 = 2.0F * static_cast<float>(k) / across - 1.0F, u1 = 2.0F * static_cast<float>(k + 1) / across - 1.0F, um = 0.5F * (u0 + u1);
            const float fallen = (top - course[i].at.y) / drop, white = shade(um + 0.37F * static_cast<float>(layer), course[i].run, fallen);
            if (std::abs(um) > 0.72F && white < 0.45F) continue;            // ragged edges
            if (layer == 1 && (white < 0.75F || fallen < 0.05F)) continue;   // a second sheet of spray over the thickest threads
            const float out = layer == 0 ? 0.0F : 0.7F, narrow = layer == 0 ? 1.0F : 0.5F, m0 = um + (u0 - um) * narrow, m1 = um + (u1 - um) * narrow;
            const Float3 a = at(i, m0, out), b = at(i, m1, out), c0 = at(i + 1U, m0, out), d = at(i + 1U, m1, out);
            const float w0 = shade(m0, course[i].run, fallen), w1 = shade(m1, course[i].run, fallen), w2 = shade(m0, course[i + 1U].run, fallen), w3 = shade(m1, course[i + 1U].run, fallen);
            const float lift = layer == 0 ? 0.0F : 0.25F;
            const float r0 = course[i].run, r1 = course[i + 1U].run;
            vertex(a, facing, std::min(1.0F, w0 + lift), r0); vertex(c0, facing, std::min(1.0F, w2 + lift), r1); vertex(b, facing, std::min(1.0F, w1 + lift), r0);
            vertex(b, facing, std::min(1.0F, w1 + lift), r0); vertex(c0, facing, std::min(1.0F, w2 + lift), r1); vertex(d, facing, std::min(1.0F, w3 + lift), r1);
        }
    }
    // Foam where it lands
    const Float3 foot = course.back().at; const float size = f.voxel > 0.0F ? f.voxel : 0.09F * f.width;
    for (int i = 0; i < 260; ++i) {
        const float angle = kTurn * chance(), far = chance(), r = far * far * 1.3F * f.width, s = size * (0.3F + 0.9F * chance()) * (1.2F - far);
        Float3 p{foot.x + std::cos(angle) * r, foot.y - 0.5F + 0.45F * f.width * chance() * chance() * (1.0F - far), foot.z + std::sin(angle) * r};
        if (f.voxel > 0.0F) p = {std::floor(p.x / size) * size, std::floor(p.y / size) * size, std::floor(p.z / size) * size};
        const float white = 0.75F + 0.25F * chance();
        const Float3 tips[6] = {{p.x + s, p.y, p.z}, {p.x, p.y, p.z + s}, {p.x - s, p.y, p.z}, {p.x, p.y, p.z - s}, {p.x, p.y + 0.6F * s, p.z}, {p.x, p.y - 0.6F * s, p.z}};
        for (int k = 0; k < 4; ++k) for (const int end : {4, 5}) {
            const Float3 a = tips[k], b = tips[(k + 1) % 4], t = tips[end];
            const float run = course.back().run;
            vertex(a, {0.0F, 1.0F, 0.0F}, white, run); vertex(end == 4 ? t : b, {0.0F, 1.0F, 0.0F}, white, run + 3.0F); vertex(end == 4 ? b : t, {0.0F, 1.0F, 0.0F}, white, run + 1.0F);
        }
    }
    return true;
}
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
        const float dx = x - m.x, dz = z - m.z, d = std::sqrt(dx * dx + dz * dz); if (d > m.radius * (1.0F + 1.05F * m.rough) + 2.0F * m.edge) continue; // past every rim the noise can make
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

std::shared_ptr<const CookedPolygonAsset> make_river_water(const LandShape& land, float size, const std::function<float(float, float)>& ground, std::string* error) {
    if (land.rivers.empty() && land.falls.empty()) return nullptr;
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
    PolygonMaterialBinding binding; binding.normal.texture = 0U; binding.flow = {0.0F, -0.11F}; asset->materials = {material}; asset->materialBindings = {binding};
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
    const auto rivers = static_cast<std::uint32_t>(asset->indices.size());
    if (rivers > 0U) asset->submeshes = {{"river", 0U, rivers, 0U}};
    for (std::size_t i = 0; i < land.falls.size(); ++i) {
        const auto course = fall_course(land.falls[i], ground);
        if (course.size() < 4U) { if (error) *error = "waterfall " + std::to_string(i + 1U) + ": the ground does not drop away that way"; return nullptr; }
        if (!add_fall(*asset, land.falls[i], course, land.seed + 17U * i)) { if (error) *error = "waterfall " + std::to_string(i + 1U) + ": cubes that small would be millions; use larger voxels"; return nullptr; }
    }
    if (!land.falls.empty()) { // falling water is broken into drops: rough, seen from both sides
        VoxelMaterialDefinition foam; foam.name = "falling water"; foam.roughness = 0.55F; foam.specular = 0.3F;
        PolygonMaterialBinding both; both.doubleSided = true; both.flow = {0.0F, 14.0F / kPatchRun}; // the water falls 14 m a second
        both.baseColor.texture = static_cast<std::uint32_t>(asset->textures.size());
        asset->textures.push_back({"streaks", static_cast<std::uint32_t>(asset->images.size()), std::nullopt});
        asset->images.push_back({"streaks", "image/png", 256U, 512U, streaks(256U, 512U, land.seed)});
        asset->submeshes.push_back({"falls", rivers, static_cast<std::uint32_t>(asset->indices.size()) - rivers, static_cast<std::uint32_t>(asset->materials.size())});
        asset->materials.push_back(foam); asset->materialBindings.push_back(both);
    }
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
