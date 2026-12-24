// Ground made here: stones lying on stones, sand blown into ripples, clods, dried mud. The map repeats.
#include "plant_builder.hpp"

namespace dve::vegetation {
namespace {
constexpr std::uint32_t kStones[]{0x8E8A82, 0x6F6C66, 0xA79C8C, 0x57565A, 0x9A8470, 0xB8B0A4, 0x7C6A5C, 0x4A4A48, 0x8A7466, 0xC9C2B6};
struct Lying { float height{}, in{}, code{}, other{}, edge{}; };
// Stones of one size, each its own outline; `share` of the places taken
Lying stones(float u, float v, int n, float share, std::uint32_t salt, float size) {
    const float x = u * static_cast<float>(n), y = v * static_cast<float>(n); const int cx = floor_int(x), cy = floor_int(y); Lying best;
    for (int j = cy - 1; j <= cy + 1; ++j) for (int i = cx - 1; i <= cx + 1; ++i) {
        const float code = tile_hash(i, j, n, n, salt); if (code > share) continue; const float a = kTurn * tile_hash(i, j, n, n, salt + 1U), long0 = 0.72F + 0.55F * tile_hash(i, j, n, n, salt + 2U), r = 0.32F + 0.26F * tile_hash(i, j, n, n, salt + 3U);
        const float dx = x - static_cast<float>(i) - 0.5F - 0.7F * (tile_hash(i, j, n, n, salt + 4U) - 0.5F), dy = y - static_cast<float>(j) - 0.5F - 0.7F * (tile_hash(i, j, n, n, salt + 5U) - 0.5F), p = (dx * std::cos(a) + dy * std::sin(a)) / long0, q = (dy * std::cos(a) - dx * std::sin(a)) * long0; const float turn = std::atan2(q, p), lump = 0.10F * std::sin(2.0F * turn + 20.0F * code) + 0.06F * std::sin(3.0F * turn + 45.0F * code) + 0.03F * std::sin(5.0F * turn + 70.0F * code);
        const float d = std::pow(std::pow(std::abs(p), 2.4F) + std::pow(std::abs(q), 2.4F), 1.0F / 2.4F) / (r * (1.0F + lump)); if (d >= 1.0F) continue; const float other = tile_hash(i, j, n, n, salt + 6U), h = size * r * (0.55F + 0.5F * other) * (std::sqrt(1.0F - d * d) * (0.8F + 0.25F * (p * std::cos(9.0F * code) + q * std::sin(9.0F * code)) / r)) + size * 0.25F * tile_hash(i, j, n, n, salt + 7U);
        if (h > best.height) best = {h, 1.0F, tile_hash(i, j, n, n, salt + 8U), other, soft(1.0F, 0.75F, d)};
    }
    return best;
}
} // namespace

std::optional<PlantMaterial> make_soil(const std::string& kind, std::uint32_t texels, float tile, std::uint32_t salt) {
    const bool pebbles = kind == "pebbles", gravel = kind == "gravel", sand = kind == "sand", mud = kind == "mud", dirt = kind == "dirt"; if (!pebbles && !gravel && !sand && !mud && !dirt) return std::nullopt;
    const auto count = [&](float metres) { return std::max(2, static_cast<int>(std::lround(tile / metres))); };
    const int patchN = count(0.9F), handN = count(0.16F), crumbN = count(0.022F), grainN = std::min(count(0.0035F), static_cast<int>(texels / 3U)), dotN = static_cast<int>(texels / 2U);
    const Float3 bed = hex(sand ? 0xC9B48C : pebbles ? 0x8C7C64 : gravel ? 0x7E7362 : mud ? 0x8B7A66 : 0x5E4A38), dark = hex(sand ? 0x9A825C : pebbles ? 0x54493A : gravel ? 0x4C4438 : mud ? 0x4A3D31 : 0x33271D);
    return paint_material(texels, 0.004F, [&](float u, float v) {
        SurfaceTexel t; const float patch = tile_clouds(u, v, patchN, patchN, salt), hand = tile_clouds(u, v, handN, handN, salt + 3U), crumb = tile_clouds(u, v, crumbN, crumbN, salt + 5U), grain = tile_noise(u * static_cast<float>(grainN), v * static_cast<float>(grainN), grainN, grainN, salt + 7U), dot = tile_noise(u * static_cast<float>(dotN), v * static_cast<float>(dotN), dotN, dotN, salt + 9U);
        t.color = mix(dark, bed, std::clamp(0.35F + 0.9F * (patch - 0.5F) + 0.7F * crumb + 0.3F * (grain - 0.5F), 0.0F, 1.0F)) * (0.85F + 0.3F * dot); t.height = 0.020F * hand + 0.004F * crumb + 0.0013F * grain; t.roughness = 0.94F;
        if (sand) { // ripples run across the wind, fork and fade
            const int across = count(0.085F), along = std::max(1, count(1.3F)); const float bend = 1.7F * patch + 0.55F * hand, f = v * static_cast<float>(across) + bend + 0.6F * tile_noise(u * static_cast<float>(along * 3), v * static_cast<float>(across) / 3.0F, along * 3, std::max(1, across / 3), salt + 11U), w = f - std::floor(f), rise = w < 0.68F ? soft(0.0F, 0.68F, w) : 1.0F - soft(0.68F, 1.0F, w), strong = soft(0.25F, 0.6F, tile_clouds(u, v, count(1.5F), count(1.5F), salt + 13U));
            t.height = 0.0075F * rise * strong + 0.009F * hand + 0.0009F * grain; t.color = mix(dark, bed, 0.45F + 0.35F * rise * strong + 0.35F * (patch - 0.5F) + 0.35F * (grain - 0.5F)) * (0.86F + 0.28F * dot);
        }
        if (mud) { // it shrank as it dried: plates with raised rims, smaller cracks inside
            const int n = count(0.13F); const Cells a = tile_cells(u * static_cast<float>(n) + 0.35F * (hand - 0.5F), v * static_cast<float>(n) + 0.35F * (crumb - 0.5F), n, n, salt + 15U, 0.8F), b = tile_cells(u * static_cast<float>(n * 3) + 0.3F * crumb, v * static_cast<float>(n * 3), n * 3, n * 3, salt + 17U, 0.8F); const float gap = a.second - a.first + 0.05F * (crumb - 0.5F), open = soft(0.09F, 0.03F, gap), small = 0.55F * soft(0.06F, 0.015F, b.second - b.first) * soft(0.4F, 0.6F, patch);
            t.height = 0.006F * soft(0.65F, 0.12F, gap) + 0.004F * a.code + 0.0012F * crumb + 0.0004F * grain - 0.022F * open - 0.005F * small; t.color = mix(t.color, bed * (0.85F + 0.35F * a.code + 0.2F * (crumb - 0.5F)), 0.75F) * (1.0F - 0.80F * open - 0.45F * small); t.roughness = 0.88F;
        }
        if (dirt) { const int n = count(0.030F); const Lying clod = stones(u + 0.004F * hand, v, n, 0.55F, salt + 19U, 0.030F), bit = stones(u, v, n * 2, 0.5F, salt + 21U, 0.015F); const float h = std::max(0.55F * clod.height * (0.7F + 0.6F * crumb), 0.7F * bit.height); t.height += h + 0.0022F * tile_clouds(u, v, count(0.009F), count(0.009F), salt + 25U); t.color = t.color * (0.80F + 7.0F * h * (0.6F + 0.8F * clod.other) + 0.12F * bit.in); }
        const auto lay = [&](float metres, float share, float buried) {
            const Lying s = stones(u, v, count(metres), share, salt + static_cast<std::uint32_t>(metres * 9000.0F), metres); if (s.in <= 0.0F || s.height - buried * metres <= t.height - 0.020F * hand * (pebbles || gravel ? 1.0F : 0.0F)) return;
            const float base = pebbles || gravel ? 0.020F * hand : 0.0F, fine = tile_noise(u * static_cast<float>(crumbN * 3) + 9.0F * s.code, v * static_cast<float>(crumbN * 3), crumbN * 3, crumbN * 3, salt + 23U); const Float3 own = hex(kStones[static_cast<std::size_t>(s.code * 9.99F)]); const float warm = s.other - 0.5F;
            t.height = base + s.height - buried * metres + 0.0004F * grain * (gravel ? 2.0F : 0.6F); t.color = Float3{own.x * (1.0F + 0.16F * warm), own.y, own.z * (1.0F - 0.16F * warm)} * ((0.62F + 0.38F * s.other) * (0.86F + 0.20F * fine + 0.18F * (dot - 0.5F))); const float pick = s.code * 37.0F - std::floor(s.code * 37.0F), a = kTurn * s.other, line = (u * std::cos(a) + v * std::sin(a)) * tile / (metres * 0.55F) + 0.25F * fine + 7.0F * s.code, off = std::abs(line - std::round(line));
            if (pick < 0.14F) t.color = mix(t.color, hex(0xD8D2C8), 0.85F * soft(0.10F, 0.05F, off)); else if (pick < 0.32F) t.color = t.color * (0.72F + 0.5F * soft(0.1F, 0.4F, off)); else if (pick < 0.55F) t.color = t.color * (dot < 0.28F ? 0.45F : 1.08F); // a vein, bands, grains
            t.color = mix(t.color, bed * 0.55F, 0.35F * (1.0F - s.edge)); t.roughness = gravel ? 0.86F : 0.66F + 0.2F * s.other;
        };
        if (pebbles) { lay(0.016F, 0.9F, 0.15F); lay(0.034F, 0.85F, 0.12F); lay(0.075F, 0.42F, 0.06F); }
        if (gravel) { lay(0.008F, 0.9F, 0.1F); lay(0.017F, 0.85F, 0.1F); lay(0.030F, 0.40F, 0.05F); }
        if (dirt) { lay(0.022F, 0.05F, 0.10F); lay(0.050F, 0.03F, 0.14F); }
        if (sand) lay(0.012F, 0.012F, 0.1F);
        if (mud) lay(0.020F, 0.02F, 0.1F);
        return t;
    }, tile, tile);
}
} // namespace dve::vegetation
