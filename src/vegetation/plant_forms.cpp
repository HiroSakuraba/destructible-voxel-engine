// What a grown plant is turned into: far-away pictures, voxels and an ordinary polygon asset.
#include "plant_common.hpp"
#include "dve/inverse_lod.hpp"
#include "dve/geology/shape_builders.hpp"

#include <algorithm>
#include <atomic>
#include <thread>
#include <array>
#include <functional>
#include <numbers>
#include <unordered_map>

namespace dve::vegetation {
namespace {

struct Surface { Float3 color{}, normal{}, scatter{}; float alpha{}, light{}, sky{}; };

Surface sample(const PlantAsset& plant, const PlantDraw& draw, const PlantVertex& a, const PlantVertex& b, const PlantVertex& c, float wa, float wb, float wc) {
    const PlantMaterial& material = plant.materials[draw.material];
    const PlantTexel t = material.plain.at(a.u * wa + b.u * wb + c.u * wc, a.v * wa + b.v * wb + c.v * wc);
    const Float3 tint = unpack_color(a.color) * wa + unpack_color(b.color) * wb + unpack_color(c.color) * wc;
    Surface s;
    s.color = {t.color.x * tint.x, t.color.y * tint.y, t.color.z * tint.z};
    s.alpha = material.leaf ? t.alpha : 1.0F;
    s.normal = unit3(unpack_normal(a.normal) * wa + unpack_normal(b.normal) * wb + unpack_normal(c.normal) * wc);
    s.light = part_of(a.color, 3U) * wa + part_of(b.color, 3U) * wb + part_of(c.color, 3U) * wc;
    if (material.plain.scatter.empty()) { s.scatter = s.color; if (material.thin > 0.0F) { // ThinLight in player_foliage_ps.hlsl
        const float most = std::max({s.color.x, s.color.y, s.color.z, 1.0e-3F}), green = std::min(1.0F, material.thin) * std::clamp((s.color.y - std::max(s.color.x, s.color.z)) / most * 2.0F, 0.0F, 1.0F), power = 1.0F / (1.0F + 0.85F * material.thin);
        const auto lift = [&](float c, float tone) { return std::min(1.0F, std::pow(std::max(c, 1.0e-4F), power) * std::lerp(1.0F, tone, green)); }; s.scatter = {lift(s.color.x, 1.22F), lift(s.color.y, 1.18F), lift(s.color.z, 0.45F)}; } }
    else { s.scatter = {t.scatter.x * tint.x, t.scatter.y * tint.y, t.scatter.z * tint.z}; s.light *= t.light; }
    s.sky = part_of(a.shade, 0U) * wa + part_of(b.shade, 0U) * wb + part_of(c.shade, 0U) * wc;
    return s;
}

// Halves a picture; empty texels take no part in the colour, and coverage is kept so that crowns do not dissolve.
std::uint32_t add_levels(PlantMap& map, const PlantMap* coverage, bool srgb) {
    std::uint32_t w = map.width, h = map.height, levels = 1U;
    struct FitLevel { std::size_t from,to; unsigned width,height; };
    std::vector<FitLevel> targets;
    std::size_t from = 0U;
    const auto kept = [&](std::size_t at, std::uint32_t lw, std::uint32_t lh, float scale) {
        std::size_t n = 0U; for (std::size_t i = 0; i < static_cast<std::size_t>(lw) * lh; ++i) if (static_cast<float>(map.texels[at + 4U * i + 3U]) * scale >= 127.5F) ++n;
        return static_cast<float>(n) / static_cast<float>(static_cast<std::size_t>(lw) * lh);
    };
    const float wanted = coverage == nullptr ? kept(0U, w, h, 1.0F) : 0.0F;
    while (h > 1U) {
        const std::uint32_t nw = std::max(w / 2U, 1U), nh = h / 2U;
        const std::size_t to = map.texels.size();
        map.texels.resize(to + static_cast<std::size_t>(nw) * nh * 4U);
        for (std::uint32_t y = 0; y < nh; ++y) for (std::uint32_t x = 0; x < nw; ++x) {
            std::array<float, 4> sum{}; float weight = 0.0F, alpha = 0.0F;
            for (std::uint32_t k = 0; k < 4U; ++k) {
                const std::uint8_t* t = map.texels.data() + from + (static_cast<std::size_t>(y * 2U + (k >> 1U)) * w + std::min(x * 2U + (k & 1U), w - 1U)) * 4U;
                const float a = coverage == nullptr ? static_cast<float>(t[3]) / 255.0F + 1.0e-3F : 1.0F;
                for (std::size_t c = 0; c < 3U; ++c) { const float v = static_cast<float>(t[c]) / 255.0F; sum[c] += a * (srgb ? srgb_to_linear(v) : v); }
                weight += a; alpha += static_cast<float>(t[3]) / 255.0F;
            }
            std::uint8_t* t = map.texels.data() + to + (static_cast<std::size_t>(y) * nw + x) * 4U;
            for (std::size_t c = 0; c < 3U; ++c) { const float v = sum[c] / weight; t[c] = static_cast<std::uint8_t>(byte_of(srgb ? linear_to_srgb(v) : v)); }
            t[3] = static_cast<std::uint8_t>(byte_of(alpha * 0.25F));
        }
        if (coverage == nullptr && wanted > 0.0F) {
            float low = 0.5F, high = 4.0F;
            for (int i = 0; i < 9; ++i) { const float middle = 0.5F * (low + high); (kept(to, nw, nh, middle) < wanted ? low : high) = middle; }
            for (std::size_t i = to + 3U; i < map.texels.size(); i += 4U) map.texels[i] = static_cast<std::uint8_t>(std::min(255.0F, static_cast<float>(map.texels[i]) * high));
        }
        if (!coverage) targets.push_back({from,to,w,h});
        from = to; w = nw; h = nh; ++levels;
    }
    // Walk back up the atlas so a fitted level never changes the next target.
    auto bytes=std::span(map.texels);
    for (auto it=targets.rbegin();it!=targets.rend();++it) {
        const auto& t=*it;
        fit_lod_alpha(bytes.subspan(t.from,t.to-t.from),t.width,t.height,
                      bytes.subspan(t.to,std::size_t(t.width/2)*(t.height/2)*4),map.width/map.height);
    }
    return levels;
}

// Colours next to the outline continue outwards, so that filtering finds no black.
void bleed(PlantMap& color, PlantMap& other, PlantMap& third, std::uint32_t view, std::uint32_t views) {
    const std::uint32_t size = color.height, stride = size * views;
    std::vector<std::uint8_t> filled(static_cast<std::size_t>(size) * size);
    const auto at = [&](std::uint32_t x, std::uint32_t y) { return (static_cast<std::size_t>(y) * stride + view * size + x) * 4U; };
    for (std::uint32_t y = 0; y < size; ++y) for (std::uint32_t x = 0; x < size; ++x) filled[y * size + x] = color.texels[at(x, y) + 3U] > 0U;
    for (int pass = 0; pass < 6; ++pass) {
        const auto before = filled;
        for (std::uint32_t y = 0; y < size; ++y) for (std::uint32_t x = 0; x < size; ++x) {
            if (before[y * size + x] != 0U) continue;
            for (int k = 0; k < 4; ++k) {
                const int nx = static_cast<int>(x) + (k == 0) - (k == 1), ny = static_cast<int>(y) + (k == 2) - (k == 3);
                if (nx < 0 || ny < 0 || nx >= static_cast<int>(size) || ny >= static_cast<int>(size) || before[static_cast<std::size_t>(ny) * size + static_cast<std::size_t>(nx)] == 0U) continue;
                const std::size_t s = at(static_cast<std::uint32_t>(nx), static_cast<std::uint32_t>(ny)), d = at(x, y);
                for (std::size_t c = 0; c < 3U; ++c) { color.texels[d + c] = color.texels[s + c]; third.texels[d + c] = third.texels[s + c]; }
                for (std::size_t c = 0; c < 4U; ++c) other.texels[d + c] = other.texels[s + c];
                third.texels[d + 3U] = third.texels[s + 3U];
                filled[y * size + x] = 1U;
                break;
            }
        }
    }
}

} // namespace

bool make_picture(const PlantAsset& plant, std::uint32_t size, PlantPicture& out) {
    constexpr std::uint32_t kViews = 8U;
    out = {};
    // Seen from far away: the finest level that is not wasted on that
    std::size_t use = 0U; while (use + 2U < plant.levels.size() && plant.levels[use].indices.size() > 750000U) ++use;
    const PlantLevel& level = plant.levels[use];
    float radius = 0.0F;
    for (const auto i : level.indices) { const PlantVertex& v = level.vertices[i]; radius = std::max(radius, v.x * v.x + v.z * v.z); }
    radius = std::sqrt(radius);
    out.views = kViews; out.halfWidth = std::max(radius, 1.0e-3F) * 1.02F; out.bottom = std::min(plant.minimum.y, 0.0F); out.top = plant.maximum.y + 0.02F * plant.heightMeters;
    constexpr std::uint32_t kFine = 2U; // samples along a texel
    const std::uint32_t fine = size * kFine;
    struct Sample { float depth{1.0e30F}; Float3 color{}, normal{}, scatter{}; float light{}, sky{}; };
    for (PlantMap* map : {&out.color, &out.normal, &out.scatter}) {
        map->width = size * kViews; map->height = size; map->texels.assign(static_cast<std::size_t>(size) * size * kViews * 4U, 0U);
        map->format = map == &out.normal ? PlantMapFormat::Rgba8 : PlantMapFormat::Rgba8Srgb;
    }
    const auto picture = [&](std::uint32_t view, std::vector<Sample>& samples) {
        std::fill(samples.begin(), samples.end(), Sample{});
        const float angle = 2.0F * std::numbers::pi_v<float> * static_cast<float>(view) / static_cast<float>(kViews);
        const Float3 toEye{std::sin(angle), 0.0F, std::cos(angle)}, right{std::cos(angle), 0.0F, -std::sin(angle)};
        const auto place = [&](const PlantVertex& v) {
            return Float3{(dot3({v.x, v.y, v.z}, right) / out.halfWidth * 0.5F + 0.5F) * static_cast<float>(fine), (out.top - v.y) / (out.top - out.bottom) * static_cast<float>(fine), -dot3({v.x, v.y, v.z}, toEye)};
        };
        for (const PlantDraw& draw : level.draws) for (std::uint32_t t = draw.firstIndex; t + 2U < draw.firstIndex + draw.indexCount; t += 3U) {
            const PlantVertex &a = level.vertices[level.indices[t]], &b = level.vertices[level.indices[t + 1U]], &c = level.vertices[level.indices[t + 2U]];
            const Float3 pa = place(a), pb = place(b), pc = place(c);
            const float area = (pb.x - pa.x) * (pc.y - pa.y) - (pc.x - pa.x) * (pb.y - pa.y);
            if (std::abs(area) < 1.0e-6F) continue;
            const int x0 = std::max(0, static_cast<int>(std::floor(std::min({pa.x, pb.x, pc.x})))), x1 = std::min(static_cast<int>(fine) - 1, static_cast<int>(std::ceil(std::max({pa.x, pb.x, pc.x}))));
            const int y0 = std::max(0, static_cast<int>(std::floor(std::min({pa.y, pb.y, pc.y})))), y1 = std::min(static_cast<int>(fine) - 1, static_cast<int>(std::ceil(std::max({pa.y, pb.y, pc.y}))));
            for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) {
                const float px = static_cast<float>(x) + 0.5F, py = static_cast<float>(y) + 0.5F;
                const float wa = ((pb.x - px) * (pc.y - py) - (pc.x - px) * (pb.y - py)) / area, wb = ((pc.x - px) * (pa.y - py) - (pa.x - px) * (pc.y - py)) / area, wc = 1.0F - wa - wb;
                if (wa < 0.0F || wb < 0.0F || wc < 0.0F) continue;
                Sample& s = samples[static_cast<std::size_t>(y) * fine + static_cast<std::size_t>(x)];
                const float depth = pa.z * wa + pb.z * wb + pc.z * wc;
                if (depth >= s.depth) continue;
                const Surface found = sample(plant, draw, a, b, c, wa, wb, wc);
                if (found.alpha < 0.5F) continue;
                const Float3 facing = dot3(found.normal, toEye) < 0.0F && plant.materials[draw.material].leaf ? found.normal * -1.0F : found.normal;
                s = {depth, found.color, facing, found.scatter, found.light, found.sky};
            }
        }
        for (std::uint32_t y = 0; y < size; ++y) for (std::uint32_t x = 0; x < size; ++x) {
            Sample sum{0.0F}; float count = 0.0F;
            for (std::uint32_t k = 0; k < kFine * kFine; ++k) {
                const Sample& s = samples[static_cast<std::size_t>(y * kFine + k / kFine) * fine + x * kFine + k % kFine];
                if (s.depth > 1.0e29F) continue;
                sum.color = sum.color + s.color; sum.normal = sum.normal + s.normal; sum.scatter = sum.scatter + s.scatter; sum.light += s.light; sum.sky += s.sky; count += 1.0F;
            }
            if (count == 0.0F) continue;
            const std::size_t at = (static_cast<std::size_t>(y) * size * kViews + view * size + x) * 4U;
            const auto put = [&](PlantMap& map, Float3 v, float w, bool srgb) {
                const std::array<float, 4> c{v.x, v.y, v.z, w};
                for (std::size_t k = 0; k < 4U; ++k) map.texels[at + k] = static_cast<std::uint8_t>(byte_of(srgb && k < 3U ? linear_to_srgb(std::clamp(c[k], 0.0F, 1.0F)) : c[k]));
            };
            const float f = 1.0F / count; const Float3 n = unit3(sum.normal);
            put(out.color, sum.color * f, count / static_cast<float>(kFine * kFine), true);
            put(out.normal, n * 0.5F + Float3{0.5F, 0.5F, 0.5F}, sum.sky * f, false);
            put(out.scatter, sum.scatter * f, sum.light * f, true);
        }
        bleed(out.color, out.normal, out.scatter, view, kViews);
    };
    {
        std::atomic<std::uint32_t> next{0}; const auto work = [&] { std::vector<Sample> samples(static_cast<std::size_t>(fine) * fine); for (std::uint32_t v = next++; v < kViews; v = next++) picture(v, samples); };
        std::vector<std::jthread> workers; for (int i = 0; i < 3; ++i) workers.emplace_back(work); work();
    }
    out.normal.levels = add_levels(out.normal, &out.color, false);
    out.scatter.levels = add_levels(out.scatter, &out.color, true);
    out.color.levels = add_levels(out.color, nullptr, true);
    return true;
}

std::optional<CookedVoxelAsset> voxelize_plant(const PlantAsset& plant, float voxel, std::uint64_t objectId, std::string* error) {
    if (plant.levels.empty() || !(voxel >= 0.0001F)) { set_error(error, "voxels of a plant must be at least 0.1 mm"); return std::nullopt; }
    const Float3 size = plant.maximum - plant.minimum;
    if (size.x * size.y * size.z / (voxel * voxel * voxel) > 1.0e10F) { set_error(error, "these voxels are too small for a plant of this size"); return std::nullopt; }
    struct Cell { Float3 color{}; float count{}, tries{}, metal{}, ice{}; bool wood{}; Float3 green{}; float greens{}, leaves{}, firm{}; }; // the last: what leaves cover, and the rest, in square metres
    std::unordered_map<std::uint64_t, Cell> cells;
    const auto key = [](Int3 v) { const auto p = [](std::int32_t i) { return static_cast<std::uint64_t>(i + 0x100000) & 0x1FFFFFU; }; return p(v.x) | p(v.y) << 21U | p(v.z) << 42U; };
    const auto place = [](std::uint64_t k) { const auto p = [&](unsigned s) { return static_cast<std::int32_t>(k >> s & 0x1FFFFFU) - 0x100000; }; return Int3{p(0U), p(21U), p(42U)}; };
    const bool icy = plant.autumn.tiles < 0.0F; // a cave in ice: its vertices say what is ice and what is stone
    const PlantLevel& level = plant.levels.front();
    const bool guests = plant.stone && plant.inside && std::any_of(plant.materials.begin(), plant.materials.end(), [](const PlantMaterial& m) { return m.leaf; }); // plants may stand on this rock
    for (const PlantDraw& draw : level.draws) {
        const bool leaf = plant.materials[draw.material].leaf;
        for (std::uint32_t t = draw.firstIndex; t + 2U < draw.firstIndex + draw.indexCount; t += 3U) {
            const PlantVertex &a = level.vertices[level.indices[t]], &b = level.vertices[level.indices[t + 1U]], &c = level.vertices[level.indices[t + 2U]];
            const Float3 pa{a.x, a.y, a.z}, pb{b.x, b.y, b.z}, pc{c.x, c.y, c.z};
            const float edge = std::max({length3(pb - pa), length3(pc - pa), length3(pc - pb)});
            if (plant.drawn && !leaf && a.shade >> 24U == 255U && length3(cross3(pb - pa, pc - pa)) < 0.5F * voxel * edge) continue;
            // A tiny hair is one thin triangle by itself: it has no part in the colour of a cube
            if (level.indices[t + 1U] == level.indices[t] + 1U && level.indices[t + 2U] == level.indices[t] + 2U && a.u == 0.0F && b.u == 0.0F && c.u == 0.0F && a.v == 0.0F && c.v == 0.0F && length3(pb - pa) < 0.0005F && edge < std::max(voxel, 0.004F)) continue;
            // The corners of a leaf's picture are empty: however small it is, look at its middle too
            const int steps = std::clamp(static_cast<int>(std::ceil(edge / (0.4F * voxel))), leaf ? 5 : 1, voxel < 0.002F ? 1600 : 400);
            for (int i = 0; i <= steps; ++i) for (int j = 0; i + j <= steps; ++j) {
                const float wb = static_cast<float>(i) / static_cast<float>(steps), wc = static_cast<float>(j) / static_cast<float>(steps), wa = 1.0F - wb - wc;
                const Float3 p = pa * wa + pb * wb + pc * wc;
                const Surface s = sample(plant, draw, a, b, c, wa, wb, wc);
                const float share = guests ? length3(cross3(pb - pa, pc - pa)) / static_cast<float>((steps + 1) * (steps + 2)) : 0.0F;
                Cell& cell = cells[key({static_cast<std::int32_t>(std::floor(p.x / voxel)), static_cast<std::int32_t>(std::floor(p.y / voxel)), static_cast<std::int32_t>(std::floor(p.z / voxel))})];
                if (guests && !leaf) cell.firm += share; else if (guests && s.alpha >= 0.5F) { cell.green = cell.green + s.color; cell.greens += 1.0F; cell.leaves += share; }
                if (cell.wood && leaf) continue;
                if (!leaf && !cell.wood) { cell.color = {}; cell.count = cell.tries = cell.metal = cell.ice = 0.0F; cell.wood = true; }
                cell.tries += 1.0F;
                if (s.alpha >= 0.5F) { cell.color = cell.color + s.color * (plant.crevices > 0.0F ? 1.0F - plant.crevices * (1.0F - std::min(1.0F, 1.5F * (static_cast<float>(a.shade & 255U) * wa + static_cast<float>(b.shade & 255U) * wb + static_cast<float>(c.shade & 255U) * wc) / 255.0F)) : 1.0F); cell.count += 1.0F; cell.metal += plant.materials[draw.material].metal ? 1.0F : 0.0F; cell.ice += icy && ((a.shade >> 12U & 15U) != 0U) ? 1.0F : 0.0F; }
            }
        }
    }
    // Twigs do not hide the leaves of what grows on a rock
    if (guests) for (auto& [k, c] : cells) if (c.wood && c.leaves > c.firm) { const Int3 v = place(k); if (plant.inside({(static_cast<float>(v.x) + 0.5F) * voxel, (static_cast<float>(v.y) + 0.5F) * voxel, (static_cast<float>(v.z) + 0.5F) * voxel}).air) { c.wood = false; c.color = c.green; c.count = c.tries = c.greens; c.metal = c.ice = 0.0F; } }
    CookedVoxelAsset asset(objectId);
    asset.voxelSizeMeters = voxel;
    // Colours: the 5-bit-per-channel shades that are used most, others go to the nearest of them
    // kind: 0 leaf, 1 wood, 2 stone, 3 bare metal, 4 ice
    const auto shade_of = [](Float3 c, std::uint32_t kind) { const auto q = [](float v) { return std::min(31U, static_cast<std::uint32_t>(linear_to_srgb(std::clamp(v, 0.0F, 1.0F)) * 31.0F + 0.5F)); }; return q(c.x) | q(c.y) << 5U | q(c.z) << 10U | kind << 15U; };
    const std::uint32_t firm = plant.stone ? 2U : 1U; const auto kind_of = [&](const Cell& c) { return !c.wood ? 0U : c.metal * 2.0F > c.count ? 3U : c.ice * 2.0F > c.count ? 4U : firm; }; const auto core_kind = [](const PlantInside& i) { return i.metal ? 3U : i.ice ? 4U : i.stone ? 2U : 1U; };
    std::unordered_map<std::uint32_t, std::uint32_t> uses;
    for (auto it = cells.begin(); it != cells.end();) {
        if (it->second.count < std::max(1.0F, 0.2F * it->second.tries)) { it = cells.erase(it); continue; }
        it->second.color = it->second.color * (1.0F / it->second.count);
        ++uses[shade_of(it->second.color, kind_of(it->second))]; ++it;
    }
    if (cells.empty()) { set_error(error, "these voxels are too large for this plant"); return std::nullopt; }
    // Trunks are solid: what outside air cannot reach within a slice is wood
    std::map<std::int32_t, std::vector<Int3>> slices;
    for (const auto& [k, cell] : cells) if (cell.wood) slices[place(k).y].push_back(place(k));
    struct Core { Int3 at; PlantInside of; }; std::vector<Core> cores;
    for (const auto& [y, ring] : slices) {
        std::int32_t x0 = ring.front().x, x1 = x0, z0 = ring.front().z, z1 = z0;
        for (const Int3& v : ring) { x0 = std::min(x0, v.x); x1 = std::max(x1, v.x); z0 = std::min(z0, v.z); z1 = std::max(z1, v.z); }
        const std::int64_t w = x1 - x0 + 3, d = z1 - z0 + 3;
        if (w * d > 4'000'000) continue;
        std::vector<std::uint8_t> state(static_cast<std::size_t>(w * d));
        const auto at = [&](std::int64_t x, std::int64_t z) -> std::uint8_t& { return state[static_cast<std::size_t>(z * w + x)]; };
        for (const Int3& v : ring) at(v.x - x0 + 1, v.z - z0 + 1) = 1U;
        std::vector<std::pair<std::int64_t, std::int64_t>> open{{0, 0}}; at(0, 0) = 2U;
        while (!open.empty()) {
            const auto [x, z] = open.back(); open.pop_back();
            for (int k = 0; k < 4; ++k) { const auto nx = x + (k == 0) - (k == 1), nz = z + (k == 2) - (k == 3); if (nx >= 0 && nz >= 0 && nx < w && nz < d && at(nx, nz) == 0U) { at(nx, nz) = 2U; open.emplace_back(nx, nz); } }
        }
        for (std::int64_t z = 0; z < d; ++z) for (std::int64_t x = 0; x < w; ++x) if (at(x, z) == 0U)
{
            const Int3 v{static_cast<std::int32_t>(x) + x0 - 1, y, static_cast<std::int32_t>(z) + z0 - 1}; Core core{v, {}};
            cores.push_back(core);
        }
    }
    if (plant.inside) { // what is in there, by several threads for very small cubes
        const std::size_t team = voxel < 0.002F && cores.size() > 1'000'000U ? std::clamp<std::size_t>(std::thread::hardware_concurrency() / 2U, 1U, 6U) : 1U;
        const auto ask = [&](std::size_t from) { for (std::size_t i = cores.size() * from / team, end = cores.size() * (from + 1U) / team; i < end; ++i) { const Int3 v = cores[i].at; cores[i].of = plant.inside({(static_cast<float>(v.x) + 0.5F) * voxel, (static_cast<float>(v.y) + 0.5F) * voxel, (static_cast<float>(v.z) + 0.5F) * voxel}); } };
        { std::vector<std::jthread> others; for (std::size_t t = 1U; t < team; ++t) others.emplace_back(ask, t); ask(0U); }
        std::erase_if(cores, [](const Core& c) { return c.of.air; }); // the room of a cave
    }
    for (const Core& core : cores) ++uses[shade_of(core.of.color, core_kind(core.of))];
    std::vector<std::pair<std::uint32_t, std::uint32_t>> order(uses.begin(), uses.end());
    std::sort(order.begin(), order.end(), [](const auto& l, const auto& r) { return l.second != r.second ? l.second > r.second : l.first < r.first; });
    if (order.size() > 250U) { // every kind keeps its commonest shades: a bush on a great wall stays green
        std::array<int, 8> of{}; std::vector<std::pair<std::uint32_t, std::uint32_t>> first, rest; for (const auto& o : order) (of[o.first >> 15U & 7U]++ < 24 ? first : rest).push_back(o); first.insert(first.end(), rest.begin(), rest.end()); order = std::move(first); order.resize(250U);
    }
    VoxelMaterialDefinition air; air.name = "unused"; asset.materials.push_back(air);
    std::vector<Float3> shades;
    for (const auto& [code, n] : order) {
        VoxelMaterialDefinition m;
        const std::uint32_t what = code >> 15U; const bool wood = what == 1U, metal = what == 3U, ice = what == 4U, stone = what == 2U || metal || ice;
        const Float3 c{srgb_to_linear(static_cast<float>(code & 31U) / 31.0F), srgb_to_linear(static_cast<float>(code >> 5U & 31U) / 31.0F), srgb_to_linear(static_cast<float>(code >> 10U & 31U) / 31.0F)};
        m.name = (ice ? "ice " : metal ? "metal " : stone ? "stone " : wood ? "wood " : "leaf ") + std::to_string(shades.size());
        m.baseColor = {c.x, c.y, c.z, 1.0F}; m.roughness = wood ? 0.9F : 0.65F;
        m.densityKilogramsPerCubicMeter = wood ? 650.0F : 120.0F; m.structuralStrength = wood ? 1.2F : 0.15F; m.fractureResistance = wood ? 1.5F : 0.2F; m.flammability = wood ? 0.6F : 0.8F; m.structural = wood;
        if (stone) { m.roughness = 0.8F; m.densityKilogramsPerCubicMeter = 2650.0F; m.structuralStrength = 6.0F; m.fractureResistance = 5.0F; m.flammability = 0.0F; m.structural = true; }
        if (metal) { m.metallic = 1.0F; m.roughness = 0.32F; m.densityKilogramsPerCubicMeter = 7000.0F; m.structuralStrength = 12.0F; m.fractureResistance = 14.0F; }
        if (ice) { m.roughness = 0.2F; m.densityKilogramsPerCubicMeter = 917.0F; m.structuralStrength = 1.0F; m.fractureResistance = 0.3F; }
        asset.materials.push_back(std::move(m)); shades.push_back(c);
    }
    std::unordered_map<std::uint32_t, MaterialId> chosen;
    const auto material = [&](Float3 c, std::uint32_t kind) {
        const auto [it, fresh] = chosen.try_emplace(shade_of(c, kind), MaterialId{1});
        if (fresh) {
            float best = 1.0e30F;
            for (std::size_t i = 0; i < shades.size(); ++i) {
                const Float3 d = shades[i] - c; const float far = dot3(d, d) + (order[i].first >> 15U != kind ? 10.0F : 0.0F);
                if (far < best) { best = far; it->second = static_cast<MaterialId>(i + 1U); }
            }
        }
        return it->second;
    };
    for (const auto& [k, cell] : cells) (void)asset.object.set_voxel(place(k), material(cell.color, kind_of(cell)));
    for (const Core& core : cores) (void)asset.object.set_voxel(core.at, material(core.of.color, core_kind(core.of)));
    return asset;
}

namespace {
// The faces of a set of cubes that touch air; runs of one colour become one rectangle.
PlantLevel mesh_cubes(const std::unordered_map<std::uint64_t, std::uint8_t>& cubes, float side, const std::vector<std::array<std::uint32_t, 2>>& looks,
                      const std::function<Int3(std::uint64_t)>& place, const std::function<std::uint64_t(Int3)>& key, std::int32_t longest) {
    PlantLevel level;
    std::array<std::vector<std::uint32_t>, 3> parts;
    static constexpr std::array<Int3, 6> kWays{Int3{1, 0, 0}, Int3{-1, 0, 0}, Int3{0, 1, 0}, Int3{0, -1, 0}, Int3{0, 0, 1}, Int3{0, 0, -1}};
    for (const auto& [code, material] : cubes) {
        const Int3 c = place(code);
        for (std::size_t w = 0; w < 6U; ++w) {
            const Int3 n = kWays[w], run = n.y == 0 ? Int3{0, 1, 0} : Int3{1, 0, 0};
            const auto open = [&](Int3 at) { const auto it = cubes.find(key(at)); return it != cubes.end() && it->second == material && !cubes.contains(key({at.x + n.x, at.y + n.y, at.z + n.z})); };
            if (!open(c)) continue;
            // A run longer than `longest` starts a fresh rectangle every that many voxels
            std::int32_t behind = 0;
            while (open({c.x - run.x * (behind + 1), c.y - run.y * (behind + 1), c.z - run.z * (behind + 1)})) ++behind;
            if (behind % longest != 0) continue;
            std::int32_t length = 1;
            while (length < longest && open({c.x + run.x * length, c.y + run.y * length, c.z + run.z * length})) ++length;
            const Float3 normal{static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z)}, along{static_cast<float>(run.x), static_cast<float>(run.y), static_cast<float>(run.z)}, across = cross3(normal, along);
            const Float3 middle = Float3{static_cast<float>(c.x) + 0.5F, static_cast<float>(c.y) + 0.5F, static_cast<float>(c.z) + 0.5F} + normal * 0.5F + along * (0.5F * static_cast<float>(length - 1));
            const auto first = static_cast<std::uint32_t>(level.vertices.size());
            // Six ways are too few for mirrors: metal takes the slope that the cubes around it form together
            std::array<std::uint32_t, 2> ends{pack_normal(normal), pack_normal(normal)};
            if (looks[material][1] == 2U) for (std::int32_t e = 0; e < 2; ++e) { const std::int32_t s = e * (length - 1); const Int3 at{c.x + run.x * s, c.y + run.y * s, c.z + run.z * s}; Float3 out{0, 0, 0}; for (std::int32_t z = -2; z <= 2; ++z) for (std::int32_t y = -2; y <= 2; ++y) for (std::int32_t x = -2; x <= 2; ++x) if (!cubes.contains(key({at.x + x, at.y + y, at.z + z}))) out = out + Float3{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)}; ends[static_cast<std::size_t>(e)] = pack_normal(unit3(out * 0.04F + normal * 0.35F)); }
            for (std::uint32_t k = 0; k < 4U; ++k) {
                const Float3 p = (middle + along * (0.5F * static_cast<float>(length) * (k == 1U || k == 2U ? 1.0F : -1.0F)) + across * (k >= 2U ? 0.5F : -0.5F)) * side;
                level.vertices.push_back({p.x, p.y, p.z, ends[k == 1U || k == 2U ? 1U : 0U], 0.0F, 0.0F, looks[material][0], looks[material][1] == 4U ? 254U : 255U});
            }
            auto& part = parts[looks[material][1] & 3U];
            part.insert(part.end(), {first, first + 1U, first + 2U, first, first + 2U, first + 3U});
        }
    }
    for (std::uint32_t m = 0; m < 3U; ++m) if (!parts[m].empty()) {
        level.draws.push_back({static_cast<std::uint32_t>(level.indices.size()), static_cast<std::uint32_t>(parts[m].size()), m});
        level.indices.insert(level.indices.end(), parts[m].begin(), parts[m].end());
    }
    return level;
}
} // namespace

bool plant_of_voxels(const PlantAsset& plant, const CookedVoxelAsset& voxels, PlantAsset& out, std::string* error) {
    out = {}; out.species = plant.species; out.tips = plant.tips; out.sunk = plant.sunk; out.square = plant.square; out.autumn = plant.autumn; out.autumn.sized = false; out.autumn.tiles = plant.autumn.tiles < 0.0F ? -1.0F : 0.0F;
    PlantMaterial wood, leaf; wood.roughness = 0.9F; wood.wax = 0.0F; leaf.leaf = true; leaf.roughness = 0.65F;
    for (const PlantMaterial& m : plant.materials) { if (m.leaf) { leaf.wax = m.wax; leaf.translucence = m.translucence; } wood.gathered = wood.gathered || m.gathered; }
    PlantMaterial metal = wood; metal.metal = true; metal.roughness = 0.32F; out.materials = {wood, leaf, metal};
    std::vector<std::array<std::uint32_t, 2>> looks(256U, {0U, 0U});
    for (std::size_t i = 0; i < std::min<std::size_t>(voxels.materials.size(), 256U); ++i) {
        const auto& m = voxels.materials[i]; const bool isLeaf = !m.structural;
        looks[i] = {pack_color({m.baseColor.x, m.baseColor.y, m.baseColor.z}, isLeaf ? 0.45F : wood.gathered ? 1.0F : 0.0F), isLeaf ? 1U : m.metallic > 0.5F ? 2U : m.name.starts_with("ice ") ? 4U : 0U};
    }
    const std::function<std::uint64_t(Int3)> key = [](Int3 v) { const auto p = [](std::int32_t i) { return static_cast<std::uint64_t>(i + 0x100000) & 0x1FFFFFU; }; return p(v.x) | p(v.y) << 21U | p(v.z) << 42U; };
    const std::function<Int3(std::uint64_t)> place = [](std::uint64_t k) { const auto p = [&](unsigned s) { return static_cast<std::int32_t>(k >> s & 0x1FFFFFU) - 0x100000; }; return Int3{p(0U), p(21U), p(42U)}; };
    std::unordered_map<std::uint64_t, std::uint8_t> cubes;
    for (const auto& [corner, brick] : voxels.object.bricks()) {
        if (brick.empty()) continue;
        const auto dense = brick.materials();
        for (std::uint16_t i = 0; i < dense.size(); ++i) if (dense[i] != kAirMaterial) {
            const Int3 at = local_from_index(i);
            cubes.emplace(key({corner.x * 8 + at.x, corner.y * 8 + at.y, corner.z * 8 + at.z}), dense[i]);
        }
    }
    out.damp = plant.damp; out.drips = plant.drips; drips_on_cubes(out.drips, voxels.voxelSizeMeters, [&](Int3 v) { return cubes.contains(key(v)); });
    float side = voxels.voxelSizeMeters;
    for (int l = 0; l < 4 && cubes.size() > 8U; ++l) {
        out.levels.push_back(mesh_cubes(cubes, side, looks, place, key, plant.light ? 8 : 64));
        if (out.levels.back().indices.size() < 1500U) break;
        // Two cubes a side become one of their commonest colour; empty if fewer than two were filled
        std::unordered_map<std::uint64_t, std::array<std::uint8_t, 9>> joined;
        for (const auto& [code, m] : cubes) { const Int3 c = place(code); auto& j = joined[key({c.x >> 1, c.y >> 1, c.z >> 1})]; j[1U + j[0]] = m; ++j[0]; }
        cubes.clear();
        for (auto& [code, j] : joined) {
            if (j[0] < 2U) continue;
            std::uint8_t best = j[1]; int most = 0;
            for (std::size_t a = 1; a <= j[0]; ++a) { int n = 0; for (std::size_t b = 1; b <= j[0]; ++b) n += j[a] == j[b]; if (n > most) { most = n; best = j[a]; } }
            cubes.emplace(code, best);
        }
        side *= 2.0F;
    }
    if (out.levels.empty()) { set_error(error, "the plant has too few voxels"); return false; }
    const PlantLevel& fine = out.levels.front();
    out.minimum = {1.0e30F, 1.0e30F, 1.0e30F}; out.maximum = {-1.0e30F, -1.0e30F, -1.0e30F};
    for (const PlantVertex& v : fine.vertices) {
        out.minimum = {std::min(out.minimum.x, v.x), std::min(out.minimum.y, v.y), std::min(out.minimum.z, v.z)};
        out.maximum = {std::max(out.maximum.x, v.x), std::max(out.maximum.y, v.y), std::max(out.maximum.z, v.z)};
    }
    out.heightMeters = std::max(out.maximum.y - std::min(out.minimum.y, 0.0F), 1.0e-3F);
    float cube = voxels.voxelSizeMeters;
    for (std::size_t l = 0; l < out.levels.size(); ++l, cube *= 2.0F) {
        std::vector<bool> ice(out.levels[l].vertices.size() / 4U); for (std::size_t i = 0; i < ice.size(); ++i) ice[i] = out.levels[l].vertices[4U * i].shade == 254U;
        shade_crown(out.levels[l], out.minimum, out.maximum);
        if (plant.light) { // a cave: its light comes in through its openings, whatever its outline
            auto& all = out.levels[l].vertices; std::vector<PlantLit> lit(all.size()); geo::build_detail::for_slices(static_cast<int>((all.size() + 1023U) / 1024U), 6U, [&](int k) { for (std::size_t i = static_cast<std::size_t>(k) * 1024U; i < std::min(all.size(), static_cast<std::size_t>(k + 1) * 1024U); ++i) { const PlantVertex& v = all[i]; lit[i] = plant.light({v.x, v.y, v.z}, unpack_normal(v.normal)); } });
            for (std::size_t i = 0; i + 3U < all.size(); i += 4U) { // a face is ice or stone as a whole
                std::size_t icy = 0, good = i; for (std::size_t k = i; k < i + 4U; ++k) if (lit[k].ice) { ++icy; good = k; }
                for (std::size_t k = i; k < i + 4U; ++k) { const bool clear = ice[i / 4U] && icy > 0U; const PlantLit& own = lit[k].ice || !clear ? lit[k] : lit[good]; all[k].shade = clear ? own.code : byte_of(own.all); all[k].color = (clear ? pack_color(own.glow, 0.0F) : all[k].color & 0x00FFFFFFU) | byte_of(own.sky) << 24U; }
            }
        }
        if (out.autumn.tiles >= 0.0F) add_wind(out.levels[l], out.minimum.y, out.heightMeters, false, out.autumn.still);
        // The next level's cubes are still about three pixels wide when it takes over
        out.levels[l].minimumPixels = l + 1U == out.levels.size() ? 0.0F : 1.5F * out.heightMeters / cube;
    }
    if (out.autumn.tiles >= 0.0F) wet_by_drips(out);
    return make_picture(out, 256U, out.picture);
}

CookedPolygonAsset plant_to_polygons(const PlantAsset& plant, std::size_t index, std::uint64_t objectId) {
    CookedPolygonAsset asset;
    asset.objectId = objectId;
    const PlantLevel& level = plant.levels.at(std::min(index, plant.levels.size() - 1U));
    for (std::size_t i = 0; i < plant.materials.size(); ++i) {
        const PlantMaterial& from = plant.materials[i];
        VoxelMaterialDefinition m; PolygonMaterialBinding binding;
        m.name = from.leaf ? "leaves" : "wood"; m.roughness = from.roughness;
        if (from.leaf) {
            m.shadingModel = MaterialShadingModel::TwoSidedFoliage; m.blendMode = from.plain.color.empty() ? MaterialBlendMode::Opaque : MaterialBlendMode::Masked;
            m.foliageColor = {0.45F, 0.7F, 0.15F}; m.foliageTransmittance = 0.4F; binding.doubleSided = true;
        }
        if (!from.plain.color.empty()) {
            binding.baseColor.texture = static_cast<std::uint32_t>(asset.textures.size());
            asset.textures.push_back({m.name, static_cast<std::uint32_t>(asset.images.size()), std::nullopt});
            asset.images.push_back({m.name, "image/png", from.plain.width, from.plain.height, from.plain.color});
        }
        asset.materials.push_back(std::move(m)); asset.materialBindings.push_back(std::move(binding));
    }
    for (const PlantVertex& v : level.vertices) {
        PolygonVertex p; p.position = {v.x, v.y, v.z}; p.normal = unpack_normal(v.normal); p.texcoord = {v.u, v.v};
        const Float3 across = unit3(cross3(p.normal, std::abs(p.normal.y) < 0.9F ? Float3{0.0F, 1.0F, 0.0F} : Float3{1.0F, 0.0F, 0.0F}));
        p.tangent = {across.x, across.y, across.z, 1.0F};
        const Float3 c = unpack_color(v.color); p.color = {c.x, c.y, c.z, 1.0F};
        asset.vertices.push_back(p);
    }
    asset.indices = level.indices;
    for (const PlantDraw& d : level.draws) asset.submeshes.push_back({asset.materials[d.material].name, d.firstIndex, d.indexCount, d.material});
    asset.bounds = {plant.minimum, plant.maximum};
    for (const PolygonVertex& v : asset.vertices) {
        asset.bounds.minimum = {std::min(asset.bounds.minimum.x, v.position.x), std::min(asset.bounds.minimum.y, v.position.y), std::min(asset.bounds.minimum.z, v.position.z)};
        asset.bounds.maximum = {std::max(asset.bounds.maximum.x, v.position.x), std::max(asset.bounds.maximum.y, v.position.y), std::max(asset.bounds.maximum.z, v.position.z)};
    }
    asset.contentHash = polygon_asset_content_hash(asset);
    return asset;
}

} // namespace dve::vegetation
