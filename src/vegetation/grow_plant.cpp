#include "tree_bark.hpp"
#include "bush.hpp"
#include "flower.hpp"
#include "leaf_blade.hpp"
#include "plant_builder.hpp"
#include "produce.hpp"
#include "roots.hpp"

#include <array>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <numeric>
#include <span>
#include <unordered_map>

#include "treegen/pbr.h"
#include "treegen/treegen.h"

namespace dve::vegetation {
namespace {

// ---- WeedsJS pack ----------------------------------------------------------------------------------------------
struct PackedPlant { std::string key, label, group, latin; float roughness{0.9F}; std::vector<std::vector<PlantLevel>> variants; };
std::filesystem::path packPath;  // NOLINT
std::mutex packMutex;            // NOLINT

struct Reader {
    std::span<const char> bytes; std::size_t at{}; bool ok{true};
    template <class T> T get() {
        T value{};
        if (at + sizeof(T) > bytes.size()) { ok = false; return value; }
        std::memcpy(&value, bytes.data() + at, sizeof(T)); at += sizeof(T); return value;
    }
    std::string text() {
        const auto n = get<std::uint16_t>();
        if (at + n > bytes.size()) { ok = false; return {}; }
        std::string s(bytes.data() + at, n); at += n; return s;
    }
};

bool read_level(Reader& in, PlantLevel& level) {
    const Float3 low{in.get<float>(), in.get<float>(), in.get<float>()}, size{in.get<float>(), in.get<float>(), in.get<float>()};
    const auto vertices = in.get<std::uint32_t>(), indices = in.get<std::uint32_t>();
    if (!in.ok || static_cast<std::uint64_t>(vertices) * 14U + static_cast<std::uint64_t>(indices) * 2U > in.bytes.size() - in.at) return in.ok = false;
    level.vertices.resize(vertices);
    for (PlantVertex& v : level.vertices) {
        const auto x = in.get<std::uint16_t>(), y = in.get<std::uint16_t>(), z = in.get<std::uint16_t>();
        const auto nu = in.get<std::int8_t>(), nv = in.get<std::int8_t>();
        std::array<std::uint8_t, 6> c{};
        for (auto& b : c) b = in.get<std::uint8_t>();
        v.x = low.x + size.x * static_cast<float>(x) / 65535.0F; v.y = low.y + size.y * static_cast<float>(y) / 65535.0F; v.z = low.z + size.z * static_cast<float>(z) / 65535.0F;
        const auto wide = [](std::int8_t s) { return static_cast<std::uint32_t>(static_cast<std::uint16_t>(static_cast<std::int16_t>(std::clamp<int>(s, -127, 127) * 258))); };
        v.normal = wide(nu) | wide(nv) << 16U;
        v.color = static_cast<std::uint32_t>(c[0]) | static_cast<std::uint32_t>(c[1]) << 8U | static_cast<std::uint32_t>(c[2]) << 16U | static_cast<std::uint32_t>(c[3]) << 24U;
        v.shade = 255U | static_cast<std::uint32_t>(c[4] == 0U ? 0U : std::min<std::uint32_t>(255U, c[5] * 2U)) << 8U;
    }
    level.indices.resize(indices);
    for (auto& i : level.indices) { i = vertices > 65535U ? in.get<std::uint32_t>() : in.get<std::uint16_t>(); if (i >= vertices) in.ok = false; }
    level.draws = {{0U, indices, 0U}};
    return in.ok;
}

const std::vector<PackedPlant>& pack(std::string* error) {
    static std::vector<PackedPlant> plants;
    static std::string problem;
    static bool tried = false;
    const std::scoped_lock lock(packMutex);
    if (!tried) {
        tried = true;
        std::vector<std::filesystem::path> places{packPath, "assets/vegetation/weedsjs.dveplants", "weedsjs.dveplants"};
#ifdef DVE_VEGETATION_PACK
        places.emplace_back(DVE_VEGETATION_PACK);
#endif
        std::vector<char> data;
        for (const auto& place : places) {
            if (place.empty()) continue;
            std::ifstream file(place, std::ios::binary);
            if (!file) continue;
            data.assign(std::istreambuf_iterator<char>(file), {});
            break;
        }
        Reader in{data};
        if (data.empty()) problem = "weedsjs.dveplants was not found (tools/vegetation/bake_weedsjs.mjs makes it)";
        else if (data.size() < 12U || std::memcmp(data.data(), "DVEPLNT1", 8U) != 0) problem = "weedsjs.dveplants is not a plant pack";
        else {
            in.at = 8U;
            const auto count = in.get<std::uint32_t>();
            for (std::uint32_t p = 0; p < count && in.ok; ++p) {
                PackedPlant plant{in.text(), in.text(), in.text(), in.text(), in.get<float>(), {}};
                const auto variants = in.get<std::uint32_t>();
                for (std::uint32_t n = 0; n < variants && in.ok; ++n) {
                    auto& levels = plant.variants.emplace_back();
                    const auto depth = in.get<std::uint32_t>();
                    for (std::uint32_t l = 0; l < depth && in.ok; ++l) (void)read_level(in, levels.emplace_back());
                }
                plants.push_back(std::move(plant));
            }
            if (!in.ok) { plants.clear(); problem = "weedsjs.dveplants is damaged"; }
        }
    }
    if (plants.empty()) set_error(error, problem);
    return plants;
}

// ---- Shapes ----------------------------------------------------------------------------------------------------
void find_bounds(const PlantLevel& level, Float3& low, Float3& high) {
    low = {1.0e30F, 1.0e30F, 1.0e30F}; high = {-1.0e30F, -1.0e30F, -1.0e30F};
    for (const auto i : level.indices) {
        const PlantVertex& v = level.vertices[i];
        low = {std::min(low.x, v.x), std::min(low.y, v.y), std::min(low.z, v.z)};
        high = {std::max(high.x, v.x), std::max(high.y, v.y), std::max(high.z, v.z)};
    }
}

// Fewer leaves, each larger, so that the crown keeps its area.
void thin_leaves(const PlantLevel& from, const PlantDraw& draw, float keep, PlantLevel& to) {
    std::vector<std::uint32_t> parent(from.vertices.size());
    std::iota(parent.begin(), parent.end(), 0U);
    const auto root = [&](std::uint32_t v) { while (parent[v] != v) { parent[v] = parent[parent[v]]; v = parent[v]; } return v; };
    const std::uint32_t end = draw.firstIndex + draw.indexCount;
    for (std::uint32_t t = draw.firstIndex; t + 2U < end; t += 3U) for (std::uint32_t k = 1; k < 3U; ++k) {
        const auto a = root(from.indices[t]), b = root(from.indices[t + k]);
        if (a != b) parent[std::max(a, b)] = std::min(a, b);
    }
    struct Card { Float3 sum{}; float count{}; };
    std::unordered_map<std::uint32_t, Card> cards;
    for (std::uint32_t i = draw.firstIndex; i < end; ++i) { const PlantVertex& v = from.vertices[from.indices[i]]; Card& c = cards[root(from.indices[i])]; c.sum = c.sum + Float3{v.x, v.y, v.z}; c.count += 1.0F; }
    if (cards.size() < 24U) keep = 1.0F;
    const float grow = std::min(1.0F / std::sqrt(keep), 2.4F);
    std::vector<std::uint32_t> moved(from.vertices.size(), 0xFFFFFFFFU);
    const auto first = static_cast<std::uint32_t>(to.indices.size());
    for (std::uint32_t i = draw.firstIndex; i < end; ++i) {
        const std::uint32_t index = from.indices[i], card = root(index);
        if (chance(card * 2654435761U + 77U) >= keep) continue;
        if (moved[index] == 0xFFFFFFFFU) {
            moved[index] = static_cast<std::uint32_t>(to.vertices.size());
            PlantVertex v = from.vertices[index];
            const Card& c = cards[card]; const Float3 middle = c.sum * (1.0F / c.count);
            v.x = middle.x + (v.x - middle.x) * grow; v.y = middle.y + (v.y - middle.y) * grow; v.z = middle.z + (v.z - middle.z) * grow;
            to.vertices.push_back(v);
        }
        to.indices.push_back(moved[index]);
    }
    if (to.indices.size() > first) to.draws.push_back({first, static_cast<std::uint32_t>(to.indices.size()) - first, draw.material});
}

// Wood and stone: vertices that share a small cube and face the same way become one.
void simplify_wood(const PlantLevel& from, const PlantDraw& draw, float cell, PlantLevel& to) {
    std::unordered_map<std::uint64_t, std::uint32_t> seen;
    const auto first = static_cast<std::uint32_t>(to.indices.size());
    const auto join = [&](std::uint32_t index) {
        const PlantVertex& v = from.vertices[index];
        const Float3 n = unpack_normal(v.normal);
        const auto part = [&](float p) { return static_cast<std::uint64_t>(static_cast<std::int64_t>(std::floor(p / cell)) + 0x20000) & 0x3FFFFU; };
        const std::uint64_t facing = (n.x > 0.0F ? 1U : 0U) | (n.y > 0.7F ? 2U : 0U) | (n.z > 0.0F ? 4U : 0U);
        const auto [it, fresh] = seen.try_emplace(part(v.x) | part(v.y) << 18U | part(v.z) << 36U | facing << 54U, static_cast<std::uint32_t>(to.vertices.size()));
        if (fresh) to.vertices.push_back(v);
        return it->second;
    };
    for (std::uint32_t t = draw.firstIndex; t + 2U < draw.firstIndex + draw.indexCount; t += 3U) {
        const auto a = join(from.indices[t]), b = join(from.indices[t + 1U]), c = join(from.indices[t + 2U]);
        if (a != b && b != c && a != c) to.indices.insert(to.indices.end(), {a, b, c});
    }
    if (to.indices.size() > first) to.draws.push_back({first, static_cast<std::uint32_t>(to.indices.size()) - first, draw.material});
}

PlantLevel coarser(const PlantLevel& from, const std::vector<PlantMaterial>& materials, float keep, float cell) {
    PlantLevel level;
    for (const PlantDraw& draw : from.draws) {
        if (materials[draw.material].leaf) thin_leaves(from, draw, keep, level);
        else simplify_wood(from, draw, cell, level);
    }
    return level;
}

PlantMap take_map(const tg_pbr_map& map, bool srgb) {
    PlantMap out;
    if (map.texels == nullptr || map.width == 0U || map.bytes == 0U) return out;
    out.width = map.width; out.height = map.height; out.levels = map.levels;
    out.format = map.format == TG_PBR_FORMAT_BC5 ? PlantMapFormat::Bc5
               : map.format == TG_PBR_FORMAT_BC3 ? (srgb ? PlantMapFormat::Bc3Srgb : PlantMapFormat::Bc3)
                                                 : (srgb ? PlantMapFormat::Rgba8Srgb : PlantMapFormat::Rgba8);
    out.texels.assign(map.texels, map.texels + map.bytes);
    return out;
}
std::vector<std::uint8_t> top_level(const tg_pbr_map& map) {
    if (map.texels == nullptr || map.format != TG_PBR_FORMAT_RGBA8) return {};
    return {map.texels, map.texels + static_cast<std::size_t>(map.width) * map.height * 4U};
}

// The third number of a mask is always 0 for plants; leaves keep the distance from their outline there.
void add_edges(PlantMap& mask, const PlantTexels& color) {
    if (mask.format != PlantMapFormat::Rgba8 || color.width != mask.width || color.height != mask.height) return;
    const int w = static_cast<int>(mask.width), h = static_cast<int>(mask.height);
    std::vector<float> d(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
    const auto at = [&](int x, int y) -> float& { return d[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)]; };
    for (std::size_t i = 0; i < d.size(); ++i) d[i] = color.color[4U * i + 3U] >= 128U ? 1.0e6F : 0.0F;
    const auto pull = [&](int x, int y, int dx, int dy, float step) { const int a = x + dx, b = y + dy; at(x, y) = std::min(at(x, y), (a < 0 || b < 0 || a >= w || b >= h ? 0.0F : at(a, b)) + step); };
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { pull(x, y, -1, 0, 1.0F); pull(x, y, 0, -1, 1.0F); pull(x, y, -1, -1, 1.4142F); pull(x, y, 1, -1, 1.4142F); }
    for (int y = h - 1; y >= 0; --y) for (int x = w - 1; x >= 0; --x) { pull(x, y, 1, 0, 1.0F); pull(x, y, 0, 1, 1.0F); pull(x, y, 1, 1, 1.4142F); pull(x, y, -1, 1, 1.4142F); }
    std::vector<float> fine = d; std::size_t to = 0U; int lw = w, lh = h;
    for (std::uint32_t level = 0; level < mask.levels; ++level) {
        for (std::size_t i = 0; i < static_cast<std::size_t>(lw) * static_cast<std::size_t>(lh); ++i) mask.texels[to + 4U * i + 2U] = static_cast<std::uint8_t>(byte_of(fine[i] / (0.25F * static_cast<float>(w))));
        to += static_cast<std::size_t>(lw) * static_cast<std::size_t>(lh) * 4U;
        const int nw = std::max(lw / 2, 1), nh = std::max(lh / 2, 1); std::vector<float> next(static_cast<std::size_t>(nw) * static_cast<std::size_t>(nh));
        for (int y = 0; y < nh; ++y) for (int x = 0; x < nw; ++x) next[static_cast<std::size_t>(y * nw + x)] = fine[static_cast<std::size_t>(std::min(2 * y, lh - 1) * lw + std::min(2 * x, lw - 1))];
        fine = std::move(next); lw = nw; lh = nh;
    }
}

// Which grown bark a tree wears: the last words of its name decide. Nothing: it keeps the picture it came with.
std::string bark_of(const std::string& species, const std::string& kind) {
    if (kind != "tree" && kind != "conifer" && kind != "broadleaf") return {};
    static constexpr std::pair<const char*, const char*> kFirst[] = {{"Paperbark Maple", "paperbark-maple"}, {"River Birch", "river-birch"}, {"Yellow Birch", "yellow-birch"}, {"Sweet Birch", "black-birch"}, {"Black Birch", "black-birch"}, {"Paper Birch", "paper-birch"}, {"Gray Birch", "gray-birch"}, {"Silver Maple", "silver-maple"}, {"Sugar Maple", "sugar-maple"}, {"Red Maple", "red-maple"}, {"Norway Maple", "norway-maple"}, {"Box Elder", "box-elder"}, {"Boxelder", "box-elder"}, {"Striped Maple", "striped-maple"}, {"Snakebark", "striped-maple"}, {"Cork Oak", "cork-oak"}, {"Shagbark", "shagbark"}, {"Aleppo Pine", "aleppo-pine"}, {"Honey Locust", "honey-locust"}, {"Honeylocust", "honey-locust"}, {"Hackberry", "hackberry"}, {"Rainbow Eucalyptus", "rainbow-eucalyptus"}, {"Red Gum", "eucalyptus"}, {"Snow Gum", "eucalyptus"}, {"Eucalyptus", "eucalyptus"}, {"Black Gum", "black-gum"}, {"Tupelo", "black-gum"}, {"London Plane", "sycamore"}, {"Sycamore Maple", "norway-maple"}, {"American Sycamore", "sycamore"}, {"Horse Chestnut", "sugar-maple"}, {"Mountain Ash", "beech"}, {"Persimmon", "dogwood"},
        {"Oak", "oak"}, {"Pine", "pine"}, {"Birch", "birch"}, {"Maple", "sugar-maple"}, {"Beech", "beech"}, {"Hornbeam", "beech"}, {"Willow", "willow"}, {"Ash", "ash"}, {"Walnut", "ash"}, {"Fir", "fir"}, {"Hemlock", "fir"}, {"Larch", "pine"}, {"Spruce", "spruce"}, {"Cedar", "cedar"}, {"Redcedar", "cedar"}, {"Cypress", "cedar"}, {"Juniper", "cedar"}, {"Yew", "cedar"}, {"Redwood", "redwood"}, {"Sequoia", "sequoia"}, {"Cherry", "cherry"}, {"Plum", "cherry"}, {"Aspen", "aspen"}, {"Poplar", "aspen"}, {"Cottonwood", "oak"}, {"Elm", "oak"}, {"Chestnut", "oak"}, {"Locust", "willow"}, {"Hickory", "norway-maple"}, {"Dogwood", "dogwood"}, {"Alder", "box-elder"}, {"Lime", "norway-maple"}, {"Linden", "norway-maple"}, {"Sweetgum", "box-elder"}, {"Hawthorn", "box-elder"}, {"Apple", "sugar-maple"}, {"Pear", "dogwood"}, {"Paperbark", "paperbark-maple"}, {"Stringybark", "willow"}, {"Ironbark", "black-gum"}, {"Plane", "sycamore"}, {"Hackberry", "box-elder"}, {"Zelkova", "sycamore"}};
    std::string found; std::size_t at = 0U; for (std::size_t i = 0; i < std::size(kFirst); ++i) { const std::string word = kFirst[i].first; if (word.find(' ') != std::string::npos) { if (species.find(word) != std::string::npos) return kFirst[i].second; continue; } const auto p = species.rfind(word); if (p == std::string::npos || (p > 0U && species[p - 1U] != ' ') || (p + word.size() < species.size() && species[p + word.size()] != ' ')) continue; if (found.empty() || p >= at) { found = kFirst[i].second; at = p; } }
    return found;
}
// Metres that one repeat of the map covers across and along the lower trunk
std::array<float, 2> map_metres(const PlantLevel& level, std::uint32_t material) {
    float low = 1.0e9F, high = -1.0e9F; for (const PlantVertex& v : level.vertices) { low = std::min(low, v.y); high = std::max(high, v.y); }
    double across = 0.0, along = 0.0, weight = 0.0; for (const PlantDraw& d : level.draws) if (d.material == material) for (std::uint32_t t = d.firstIndex; t + 2U < d.firstIndex + d.indexCount; t += 3U) {
        const PlantVertex &a = level.vertices[level.indices[t]], &b = level.vertices[level.indices[t + 1U]], &c = level.vertices[level.indices[t + 2U]]; if (a.y > low + 0.25F * (high - low)) continue;
        const Float3 p{b.x - a.x, b.y - a.y, b.z - a.z}, q{c.x - a.x, c.y - a.y, c.z - a.z}; const float bu = b.u - a.u, bv = b.v - a.v, cu = c.u - a.u, cv = c.v - a.v, det = bu * cv - bv * cu; if (std::abs(det) < 1.0e-9F) continue;
        const double w = length3(cross3(p, q)); across += w * length3(p * cv - q * bv) / std::abs(det); along += w * length3(q * bu - p * cu) / std::abs(det); weight += w;
    }
    return weight > 0.0 ? std::array<float, 2>{static_cast<float>(across / weight), static_cast<float>(along / weight)} : std::array<float, 2>{};
}

struct PlantFree { void operator()(tg_plant* p) const noexcept { tg_plant_destroy(p); } };
struct RecipeFree { void operator()(tg_recipe* p) const noexcept { tg_recipe_destroy(p); } };
struct PbrFree { void operator()(tg_pbr_material* p) const noexcept { tg_pbr_destroy(p); } };
using PlantHandle = std::unique_ptr<tg_plant, PlantFree>;
using Pbr = std::unique_ptr<tg_pbr_material, PbrFree>;

// One treegen plant as a level; materials are filled in when asked for.
bool take_plant(tg_plant* plant, PlantLevel& level, std::vector<PlantMaterial>* materials, std::string* error) {
    const std::uint32_t parts = tg_plant_part_count(plant);
    for (std::uint32_t number = 0; number < parts; ++number) {
        tg_part part = TG_INIT(tg_part);
        if (tg_plant_part(plant, number, &part) != TG_OK) { set_error(error, tg_last_error()); return false; }
        if (materials != nullptr) {
            PlantMaterial material; PlantTexels plain;
            material.leaf = part.is_leaf != 0U;
            if (part.colour.texels != nullptr && part.colour.width > 0U) {
                tg_pbr_options options = TG_INIT(tg_pbr_options);
                options.encoding = TG_PBR_BLOCKS;
                tg_pbr_material* made = nullptr;
                if (tg_pbr_from_part(&part, &options, &made) != TG_OK) { set_error(error, tg_pbr_last_error()); return false; }
                const Pbr blocks(made);
                material.baseColor = take_map(blocks->base_colour, true); material.normal = take_map(blocks->normal, false);
                if (material.leaf) material.scatter = take_map(blocks->scatter, true);
                options.encoding = TG_PBR_RGBA8; options.resolution = std::min(part.colour.width, 512U);
                if (tg_pbr_from_part(&part, &options, &made) != TG_OK) { set_error(error, tg_pbr_last_error()); return false; }
                const Pbr bytes(made);
                plain.width = bytes->base_colour.width; plain.height = bytes->base_colour.height;
                plain.color = top_level(bytes->base_colour);
                if (material.leaf) plain.scatter = top_level(bytes->scatter);
                material.mask = take_map(bytes->mask, false);
                if (material.leaf) add_edges(material.mask, plain); else material.mask = take_map(blocks->mask, false);
            }
            material.plain = std::move(plain);
            materials->push_back(std::move(material));
        }
        const auto first = static_cast<std::uint32_t>(level.indices.size());
        const bool leaf = part.is_leaf != 0U, pictures = part.colour.texels != nullptr && part.colour.width > 0U;
        std::vector<std::uint32_t> moved(part.vertex_count, 0xFFFFFFFFU);
        for (std::uint32_t i = 0; i + 2U < part.index_count; i += 3U) for (std::uint32_t k = 0; k < 3U; ++k) {
            const std::uint32_t index = part.indices[i + k];
            if (index >= part.vertex_count) { set_error(error, "a grown plant has a bad index"); return false; }
            if (moved[index] == 0xFFFFFFFFU) {
                moved[index] = static_cast<std::uint32_t>(level.vertices.size());
                const float* p = part.positions + 3U * index;
                PlantVertex v{p[0], p[1], p[2]};
                if (part.normals != nullptr) { const float* n = part.normals + 3U * index; v.normal = pack_normal(unit3({n[0], n[1], n[2]})); }
                if (part.uvs != nullptr) { v.u = part.uvs[2U * index]; v.v = part.uvs[2U * index + 1U]; }
                const float* c = part.colours != nullptr ? part.colours + 3U * index : nullptr;
                // With a picture of the light that shines through, the vertex lets all of it pass
                v.color = pack_color(c != nullptr ? Float3{c[0], c[1], c[2]} : Float3{1.0F, 1.0F, 1.0F}, leaf ? (pictures ? 1.0F : 0.45F) : 0.0F);
                v.shade = 255U | (leaf ? 160U << 8U : 0U);
                level.vertices.push_back(v);
            }
            level.indices.push_back(moved[index]);
        }
        if (level.indices.size() > first) level.draws.push_back({first, static_cast<std::uint32_t>(level.indices.size()) - first, number});
    }
    return !level.indices.empty() || (set_error(error, "the plant has no surface"), false);
}

// Dials that belong to the leaf and not to the generator.
constexpr const char* kLeafDials[]{"wax", "translucence", "roughness", "autumn", "autumn_spread", "yellow", "orange", "red", "purple", "brown", "wear", "curl", "shed", "fuzz"};

// What the skin of a kind is like when the file does not say.
float natural_wax(const std::string& species, const std::string& kind) {
    const auto has = [&](std::initializer_list<const char*> words) { for (const char* w : words) if (species.find(w) != std::string::npos) return true; return false; };
    if (has({"Holly", "Magnolia", "Monstera", "Philodendron", "Elephant Ear", "Taro", "Lotus", "Camellia", "Laurel", "Ivy", "Rubber", "Cabbage", "Agave", "Lily", "Citrus", "Lemon", "Orange", "Banana", "Tulip", "Hosta"})) return 0.85F;
    if (has({"Sage", "Lavender", "Mullein", "Lamb", "Thistle", "Nettle", "Moss"})) return 0.05F;
    if (kind == "nature" || kind == "lagoon") return 0.6F;
    if (kind == "grass" || kind == "turf" || kind == "crop") return 0.4F;
    if (kind == "fern") return 0.25F;
    return kind == "tree" || kind == "shrub" ? 0.35F : 0.3F;
}

// Colours that a species turns to when the file does not say.
void natural_autumn(const std::string& species, const std::string& kind, PlantAutumn& a) {
    const auto has = [&](std::initializer_list<const char*> words) { for (const char* w : words) if (species.find(w) != std::string::npos) return true; return false; };
    const auto mix = [&](float yellow, float orange, float red, float purple, float brown) { a.yellow = yellow; a.orange = orange; a.red = red; a.purple = purple; a.brown = brown; };
    if (kind == "leaf") return;
    if (kind != "tree" && kind != "shrub") { mix(1.0F, 0.08F, 0.0F, 0.0F, 1.0F); a.wear = 0.2F; a.curl = 0.3F; if (kind == "nature" || kind == "lagoon" || kind == "rock") a.season = 0.0F; return; }
    if (has({"Pine", "Spruce", "Fir", "Cedar", "Cypress", "Yew", "Juniper", "Holly", "Eucalypt", "Gum", "Palm", "Live Oak", "Holm", "Cork Oak", "Evergreen", "Magnolia", "Laurel", "Olive", "Sequoia", "Redwood", "Hemlock", "Box", "Acacia", "Banksia"})) { a.season = 0.0F; return; }
    if (has({"Red Maple", "Sumac", "Sweetgum", "Sweet Gum", "Black Tupelo", "Scarlet Oak", "Japanese Maple"})) mix(0.3F, 0.7F, 1.5F, 0.5F, 0.6F);
    else if (has({"Sugar Maple", "Cherry", "Rowan", "Pear"})) mix(0.8F, 1.3F, 0.8F, 0.1F, 0.7F);
    else if (has({"Oak"})) mix(0.3F, 0.7F, 0.6F, 0.05F, 1.6F);
    else if (has({"Beech", "Hornbeam"})) mix(0.9F, 1.0F, 0.05F, 0.0F, 1.4F);
    else if (has({"Birch", "Ginkgo", "Aspen", "Poplar", "Larch", "Elm", "Hickory", "Maple", "Hazel", "Willow", "Linden", "Lime"})) mix(2.0F, 0.35F, 0.0F, 0.0F, 0.8F);
    a.shed = 0.6F;
}

// The lowest visible point of every leaf or spray; a few of them are kept.
std::vector<Float3> find_tips(const PlantAsset& plant) {
    const PlantLevel& level = plant.levels.front();
    std::vector<std::uint32_t> parent(level.vertices.size());
    std::iota(parent.begin(), parent.end(), 0U);
    const auto root = [&](std::uint32_t v) { while (parent[v] != v) { parent[v] = parent[parent[v]]; v = parent[v]; } return v; };
    std::unordered_map<std::uint32_t, Float3> lowest;
    for (const PlantDraw& draw : level.draws) {
        const PlantMaterial& material = plant.materials[draw.material];
        if (!material.leaf) continue;
        for (std::uint32_t t = draw.firstIndex; t + 2U < draw.firstIndex + draw.indexCount; t += 3U) for (std::uint32_t k = 1; k < 3U; ++k) {
            const auto a = root(level.indices[t]), b = root(level.indices[t + k]);
            if (a != b) parent[std::max(a, b)] = std::min(a, b);
        }
        static constexpr float kWays[7][3]{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {.5F, .5F, 0}, {0, .5F, .5F}, {.5F, 0, .5F}, {.34F, .33F, .33F}};
        for (std::uint32_t t = draw.firstIndex; t + 2U < draw.firstIndex + draw.indexCount; t += 3U) {
            const PlantVertex &a = level.vertices[level.indices[t]], &b = level.vertices[level.indices[t + 1U]], &c = level.vertices[level.indices[t + 2U]];
            for (const auto& w : kWays) {
                if (material.plain.at(a.u * w[0] + b.u * w[1] + c.u * w[2], a.v * w[0] + b.v * w[1] + c.v * w[2]).alpha < 0.5F) continue;
                const Float3 p{a.x * w[0] + b.x * w[1] + c.x * w[2], a.y * w[0] + b.y * w[1] + c.y * w[2], a.z * w[0] + b.z * w[1] + c.z * w[2]};
                const auto [it, fresh] = lowest.try_emplace(root(level.indices[t]), p);
                if (!fresh && p.y < it->second.y) it->second = p;
            }
        }
    }
    std::vector<std::pair<std::uint32_t, Float3>> order;
    for (const auto& [leaf, p] : lowest) if (p.y > plant.minimum.y + 0.15F * (plant.maximum.y - plant.minimum.y)) order.emplace_back(mix_bits(leaf), p);
    std::sort(order.begin(), order.end(), [](const auto& l, const auto& r) { return l.first < r.first; });
    if (order.size() > 160U) order.resize(160U);
    std::vector<Float3> tips;
    for (const auto& [code, p] : order) tips.push_back(p);
    return tips;
}

} // namespace

// How much sky each vertex sees through the rest of the plant: leaf area is spread over a coarse grid, and light is
// followed outwards through it (Beer-Lambert). This is what makes the inside of a crown dark.
void shade_crown(PlantLevel& level, Float3 low, Float3 high, bool own) { // own: the points bring a shade of their own, of their hollows
    constexpr int kSide = 28;
    const Float3 size = high - low;
    const float cell = std::max({size.x, size.y, size.z, 1.0e-3F}) / static_cast<float>(kSide - 2);
    const Float3 corner = (low + high) * 0.5F - Float3{1.0F, 1.0F, 1.0F} * (0.5F * cell * static_cast<float>(kSide));
    const auto slot = [](int x, int y, int z) { return static_cast<std::size_t>((z * kSide + y) * kSide + x); };
    std::vector<float> density(static_cast<std::size_t>(kSide * kSide * kSide)), sky(density.size(), 1.0F);
    const auto cell_of = [&](float p, float c) { return std::clamp(static_cast<int>((p - c) / cell), 0, kSide - 1); };
    for (std::size_t t = 0; t + 2U < level.indices.size(); t += 3U) {
        const PlantVertex &a = level.vertices[level.indices[t]], &b = level.vertices[level.indices[t + 1U]], &c = level.vertices[level.indices[t + 2U]];
        const Float3 pa{a.x, a.y, a.z}, pb{b.x, b.y, b.z}, pc{c.x, c.y, c.z}, middle = (pa + pb + pc) * (1.0F / 3.0F);
        density[slot(cell_of(middle.x, corner.x), cell_of(middle.y, corner.y), cell_of(middle.z, corner.z))] += 0.5F * length3(cross3(pb - pa, pc - pa));
    }
    // Leaves face every way: half their area blocks a ray, and cards are about half empty
    for (float& d : density) d *= 0.25F / (cell * cell);
    static const std::array<Float3, 9> kWays = [] {
        std::array<Float3, 9> ways{Float3{0.0F, 1.0F, 0.0F}};
        for (int i = 0; i < 8; ++i) { const float a = 0.7853982F * static_cast<float>(i), up = i % 2 ? 0.75F : 0.25F, flat = std::sqrt(1.0F - up * up); ways[static_cast<std::size_t>(i + 1)] = {std::cos(a) * flat, up, std::sin(a) * flat}; }
        return ways;
    }();
    for (int z = 0; z < kSide; ++z) for (int y = 0; y < kSide; ++y) for (int x = 0; x < kSide; ++x) {
        float sum = 0.0F, weight = 0.0F;
        for (const Float3& way : kWays) {
            float depth = 0.35F * density[slot(x, y, z)];
            for (int step = 1; step < kSide; ++step) {
                const int sx = static_cast<int>(std::lround(static_cast<float>(x) + way.x * static_cast<float>(step))), sy = static_cast<int>(std::lround(static_cast<float>(y) + way.y * static_cast<float>(step))), sz = static_cast<int>(std::lround(static_cast<float>(z) + way.z * static_cast<float>(step)));
                if (sx < 0 || sy < 0 || sz < 0 || sx >= kSide || sy >= kSide || sz >= kSide) break;
                depth += density[slot(sx, sy, sz)];
            }
            const float w = 0.3F + way.y; sum += w * std::exp(-depth); weight += w;
        }
        sky[slot(x, y, z)] = sum / weight;
    }
    for (PlantVertex& v : level.vertices) {
        const float fx = std::clamp((v.x - corner.x) / cell - 0.5F, 0.0F, static_cast<float>(kSide) - 1.001F), fy = std::clamp((v.y - corner.y) / cell - 0.5F, 0.0F, static_cast<float>(kSide) - 1.001F), fz = std::clamp((v.z - corner.z) / cell - 0.5F, 0.0F, static_cast<float>(kSide) - 1.001F);
        const int x = static_cast<int>(fx), y = static_cast<int>(fy), z = static_cast<int>(fz);
        float value = 0.0F;
        for (int k = 0; k < 8; ++k) {
            const int ox = k & 1, oy = k >> 1 & 1, oz = k >> 2 & 1;
            const float w = (ox ? fx - static_cast<float>(x) : 1.0F - fx + static_cast<float>(x)) * (oy ? fy - static_cast<float>(y) : 1.0F - fy + static_cast<float>(y)) * (oz ? fz - static_cast<float>(z) : 1.0F - fz + static_cast<float>(z));
            value += w * sky[slot(std::min(x + ox, kSide - 1), std::min(y + oy, kSide - 1), std::min(z + oz, kSide - 1))];
        }
        v.shade = (v.shade & 0xFFFFFF00U) | byte_of((0.12F + 0.88F * value) * (own ? static_cast<float>(v.shade & 255U) / 255.0F : 1.0F));
    }
}

// Triangles that hang together are one leaf: they share a number, by which season and flutter tell leaves apart.
void number_leaves(PlantAsset& plant) {
    if (plant.autumn.tiles < 0.0F) return; // ice: the top byte of shade is which way its sky lies, not a leaf number
    PlantLevel& level = plant.levels.front();
    std::vector<std::uint32_t> parent(level.vertices.size());
    std::iota(parent.begin(), parent.end(), 0U);
    const auto root = [&](std::uint32_t v) { while (parent[v] != v) { parent[v] = parent[parent[v]]; v = parent[v]; } return v; };
    for (const PlantDraw& draw : level.draws) if (plant.materials[draw.material].leaf)
        for (std::uint32_t t = draw.firstIndex; t + 2U < draw.firstIndex + draw.indexCount; t += 3U) for (std::uint32_t k = 1; k < 3U; ++k) {
            const auto a = root(level.indices[t]), b = root(level.indices[t + k]); if (a != b) parent[std::max(a, b)] = std::min(a, b);
        }
    for (std::uint32_t v = 0; v < level.vertices.size(); ++v) level.vertices[v].shade = (level.vertices[v].shade & 0x00FFFFFFU) | (mix_bits(root(v) + 1U) & 255U) << 24U;
}

// Sway grows with height; neighbouring leaves flutter out of step.
void add_wind(PlantLevel& level, float low, float height, bool keepPhase, bool still) {
    for (PlantVertex& v : level.vertices) {
        const float up = still ? 0.0F : std::clamp((v.y - low) / std::max(height, 1.0e-3F), 0.0F, 1.0F);
        const auto cell = [](float f) { return static_cast<std::uint32_t>(static_cast<std::int32_t>(std::floor(f * 3.0F))); }; // unsigned: these products wrap around
        const std::uint32_t phase = mix_bits(cell(v.x) * 73856093U ^ cell(v.y) * 19349663U ^ cell(v.z) * 83492791U) & 255U;
        v.shade = (v.shade & 0x0000FFFFU) | byte_of(up * up) << 16U | (keepPhase ? v.shade & 0xFF000000U : phase << 24U);
    }
}

PlantTexel PlantTexels::at(float u, float v) const noexcept {
    PlantTexel t;
    if (width == 0U || color.empty()) return t;
    const auto wrap = [](float f, std::uint32_t n) { return std::min(static_cast<std::uint32_t>((f - std::floor(f)) * static_cast<float>(n)), n - 1U); };
    const std::size_t at = (static_cast<std::size_t>(wrap(v, height)) * width + wrap(u, width)) * 4U;
    static const std::array<float, 256> kLinear = [] { std::array<float, 256> a{}; for (std::size_t i = 0; i < 256U; ++i) a[i] = srgb_to_linear(static_cast<float>(i) / 255.0F); return a; }();
    t.color = {kLinear[color[at]], kLinear[color[at + 1U]], kLinear[color[at + 2U]]}; t.alpha = static_cast<float>(color[at + 3U]) / 255.0F;
    if (!scatter.empty()) { t.scatter = {kLinear[scatter[at]], kLinear[scatter[at + 1U]], kLinear[scatter[at + 2U]]}; t.light = static_cast<float>(scatter[at + 3U]) / 255.0F; }
    return t;
}

void set_plant_pack(const std::filesystem::path& path) { const std::scoped_lock lock(packMutex); packPath = path; }

std::vector<SpeciesInfo> plant_species() {
    std::vector<SpeciesInfo> list;
    for (std::uint32_t i = 0; i < tg_species_count(); ++i) list.push_back({tg_species_name(i), tg_species_kind(i)});
    for (const auto& p : pack(nullptr)) list.push_back({"weeds:" + p.key, p.group});
    for (const char* t : {"meadow", "lawn", "pasture", "tussock", "prairie", "sedge", "woodland", "alpine"}) list.push_back({std::string("turf:") + t, "turf"});
    for (const char* form : {"leaf:", "sprig:", "litter:", "aroid:"}) for (const std::string& name : leaf_blades()) list.push_back({form + name, "leaf"});
    for (const std::string& name : grass_names()) list.push_back({"grass:" + name, "grass"});
    for (const std::string& name : flower_names()) list.push_back({"flower:" + name, "flower"});
    for (const std::string& name : bush_names()) list.push_back({name, name.substr(0U, name.find(':'))});
    for (const std::string& name : produce::names()) list.push_back({name, name.substr(0U, name.find(':'))});
    for (SpeciesInfo& g : growths()) list.push_back(std::move(g));
    return list;
}

bool grow_plant(const PlantSpec& asked, PlantAsset& out, std::string* error) {
    PlantSpec spec = asked;
    if (spec.species.starts_with("preset:")) { // what is asked for beside the name wins
        const auto preset = plant_preset(spec.species, error); if (!preset) return false;
        spec.species = preset->spec.species; if (asked.seed != 1U) spec.seed = asked.seed; else spec.seed = preset->spec.seed;
        if (!(spec.heightMeters > 0.0F)) spec.heightMeters = preset->spec.heightMeters;
        for (const auto& [key, value] : preset->spec.settings) spec.settings.try_emplace(key, value);
    }
    std::map<std::string, float> leafDials;
    for (const char* dial : kLeafDials) if (const auto it = spec.settings.find(dial); it != spec.settings.end()) {
        if (spec.species.starts_with("stone:") && std::string_view(dial) == "wear") continue; // of a rock: how far it is worn round
        if (spec.species.starts_with("crystal:") || spec.species.starts_with("gem:") || spec.species.starts_with("vessel:") || spec.species.starts_with("glass:") || spec.species.starts_with("studio:") || spec.species.starts_with("snow:")) continue; // a crystal has dials of its own by these names
        char* end = nullptr; const float v = std::strtof(it->second.c_str(), &end);
        if (end == it->second.c_str() || *end != '\0' || !(v >= 0.0F && v <= 4.0F)) { set_error(error, spec.species + ": " + dial + " must be a number from 0 to 4"); return false; }
        leafDials[dial] = v; spec.settings.erase(it);
    }
    // roots=SIZE, root=KIND: soil and banks have dials of their own by these names
    float rootSize = 0.0F; std::string rootKind; std::map<std::string, std::string> rootDials; const bool living = !is_growth(spec.species) && !produce::is_produce(spec.species);
    Bends bends; if (living) {
        if (!bends.take(spec.settings, error)) return false;
        if (const auto it = spec.settings.find("root"); it != spec.settings.end()) { rootKind = it->second; rootSize = 1.0F; spec.settings.erase(it); }
        if (!take_number(spec.settings, "roots", rootSize, 0.0F, 5.0F, error)) return false; if (rootSize > 0.0F) for (auto it = spec.settings.begin(); it != spec.settings.end();) if (it->first.starts_with("root_")) { rootDials[it->first.substr(5U)] = it->second; it = spec.settings.erase(it); } else ++it; // root_soil=.5: any dial of `root:`
    }
    std::string kind = spec.species.starts_with("turf:") ? "turf" : ""; std::optional<TreeBark> dressed; // the bark of a whole tree, as a shape
    out = {};
    out.species = spec.species;
    const bool film = spec.quality == PlantQuality::Film;

    if (spec.species.starts_with("weeds:")) {
        const std::string key = spec.species.substr(6U);
        const auto& plants = pack(error);
        const auto found = std::find_if(plants.begin(), plants.end(), [&](const PackedPlant& p) { return p.key == key; });
        if (plants.empty()) return false;
        if (found == plants.end()) { set_error(error, "no WeedsJS plant is called '" + key + "'"); return false; }
        out.levels = found->variants[spec.seed % found->variants.size()];
        PlantMaterial material; material.leaf = true; material.roughness = std::clamp(found->roughness, 0.45F, 0.95F);
        out.materials.push_back(std::move(material));
    } else if (is_leaf_plant(spec.species)) {
        if (!grow_leaf_plant(spec, spec.settings, out, error)) return false;
        kind = "leaf";
        if (!spec.settings.empty()) { set_error(error, spec.species + ": no setting is called '" + spec.settings.begin()->first + "'"); return false; }
    } else if (spec.species.starts_with("grass:")) {
        if (!grow_grass(spec, spec.settings, out, error)) return false;
        kind = "leaf";
        if (!spec.settings.empty()) { set_error(error, spec.species + ": no setting is called '" + spec.settings.begin()->first + "'"); return false; }
    } else if (spec.species.starts_with("flower:") || is_bush(spec.species)) {
        if (!(is_bush(spec.species) ? grow_bush : grow_flower)(spec, spec.settings, out, bends, error)) return false;
        kind = "leaf";
        if (!spec.settings.empty()) { set_error(error, spec.species + ": no setting is called '" + spec.settings.begin()->first + "'"); return false; }
    } else if (produce::is_produce(spec.species)) {
        if (!produce::grow(spec, spec.settings, out, bends, error)) return false;
        kind = "leaf";
        if (!spec.settings.empty()) { set_error(error, spec.species + ": no setting is called '" + spec.settings.begin()->first + "'"); return false; }
    } else if (is_growth(spec.species)) {
        if (!grow_growth(spec, spec.settings, out, error)) return false;
        kind = "leaf";
        if (!spec.settings.empty()) { set_error(error, spec.species + ": no setting is called '" + spec.settings.begin()->first + "'"); return false; }
    } else if (spec.species.starts_with("turf:")) {
        tg_ground ground = TG_INIT(tg_ground);
        if (tg_ground_preset(spec.species.substr(5U).c_str(), &ground) != TG_OK) { set_error(error, tg_last_error()); return false; }
        ground.seed = spec.seed; ground.metres = 1.2;
        const auto number = [&](const char* name, double& value) { if (const auto it = spec.settings.find(name); it != spec.settings.end()) value = std::strtod(it->second.c_str(), nullptr); };
        number("metres", ground.metres); number("density", ground.density); number("width", ground.width); number("bend", ground.bend);
        number("patchiness", ground.patchiness); number("dryness", ground.dryness); number("variation", ground.variation);
        if (spec.heightMeters > 0.0F) ground.height = spec.heightMeters;
        for (const std::uint32_t quality : film ? std::vector<std::uint32_t>{TG_TURF_FINE, TG_TURF_BALANCED, TG_TURF_LIGHT} : std::vector<std::uint32_t>{TG_TURF_BALANCED, TG_TURF_LIGHT}) {
            ground.quality = quality;
            tg_plant* grown = nullptr;
            if (tg_grow_turf(&ground, 1U, &grown) != TG_OK) { set_error(error, tg_last_error()); return false; }
            const PlantHandle plant(grown);
            const bool first = out.levels.empty();
            if (!take_plant(plant.get(), out.levels.emplace_back(), first ? &out.materials : nullptr, error)) return false;
        }
        out.materials.front().leaf = true; out.materials.front().roughness = 0.7F;
    } else {
        tg_recipe* made = nullptr;
        if (tg_recipe_create(spec.species.c_str(), &made) != TG_OK) { set_error(error, tg_last_error()); return false; }
        const std::unique_ptr<tg_recipe, RecipeFree> recipe(made);
        const auto set = [&](const char* name, double value) { return tg_recipe_set_number(recipe.get(), name, value) == TG_OK; };
        (void)set("seed", spec.seed); (void)set("resolution", film ? 2048.0 : 512.0);
        if (spec.heightMeters > 0.0F) (void)set("height", spec.heightMeters);
        // bark=KIND, bark=own (the one that treegen draws), and every dial of the bark maker
        std::string wears; std::map<std::string, std::string> barkDials, trunkDials; bool chosen = false;
        for (auto it = spec.settings.begin(); it != spec.settings.end();) {
            if (it->first == "bark") { wears = it->second; chosen = true; it = spec.settings.erase(it); }
            else if (it->first == "bark_relief" || it->first == "fluted" || it->first == "bark_high" || it->first.starts_with("burl") || it->first == "burnt" || it->first == "burnt_width" || it->first == "heart" || it->first == "splits" || it->first == "lips" || it->first == "open" || it->first.starts_with("open_") || it->first.starts_with("opal_")) { trunkDials.insert(*it); it = spec.settings.erase(it); }
            else if (it->first == "thorns" || it->first == "thorn_size") { barkDials.insert(*it); it = spec.settings.erase(it); }
            else if (it->first.starts_with("bark_") && it->first != "bark_colour") { barkDials.insert(*it); it = spec.settings.erase(it); } else ++it;
        }
        for (const auto& [name, value] : spec.settings) {
            char* end = nullptr;
            const double number = std::strtod(value.c_str(), &end);
            const bool ok = end != value.c_str() && *end == '\0' ? set(name.c_str(), number) : tg_recipe_set_text(recipe.get(), name.c_str(), value.c_str()) == TG_OK;
            if (!ok) { set_error(error, spec.species + ": " + name + "=" + value + ": " + tg_last_error()); return false; }
        }
        if (!spec.settings.contains("detail")) (void)tg_recipe_set_text(recipe.get(), "detail", film ? "closeup" : "balanced");
        tg_plant* grown = nullptr;
        if (tg_grow(recipe.get(), &grown) != TG_OK) { set_error(error, tg_last_error()); return false; }
        const PlantHandle plant(grown);
        if (!take_plant(plant.get(), out.levels.emplace_back(), &out.materials, error)) return false;
        for (std::uint32_t i = 0; i < tg_species_count(); ++i) if (spec.species == tg_species_name(i)) kind = tg_species_kind(i);
        if (!chosen) wears = bark_of(spec.species, kind);
        if (wears == "own") wears.clear();
        if (wears.empty() && !trunkDials.empty()) { set_error(error, spec.species + ": " + trunkDials.begin()->first + " needs a bark: add bark=oak, pine, birch ..."); return false; }
        TreeBark coat; if (!wears.empty() && !coat.take(trunkDials, wears, error)) return false; if (!trunkDials.empty()) { set_error(error, spec.species + ": no setting is called '" + trunkDials.begin()->first + "'"); return false; }
        if (wears.empty() && !barkDials.empty()) { set_error(error, spec.species + ": " + barkDials.begin()->first + " needs a bark: add bark=oak, pine, birch ..."); return false; }
        // Old giants have coarser bark
        float top = 0.0F; for (const PlantVertex& v : out.levels.front().vertices) top = std::max(top, v.y); const float coarse = std::round(std::clamp(top / 15.0F, 1.0F, 1.5F) * 10.0F) / 10.0F;
        if (!wears.empty()) for (std::uint32_t m = 0; m < out.materials.size(); ++m) {
            PlantMaterial& old = out.materials[m]; if (old.leaf || old.baseColor.empty()) continue;
            const auto metres = map_metres(out.levels.front(), m); if (!(metres[0] > 0.05F && metres[1] > 0.05F)) continue;
            // Trees of a kind share their bark: grown once, kept while the program runs
            static std::mutex guard; static std::map<std::string, std::pair<std::shared_ptr<const Bark>, std::shared_ptr<const PlantMaterial>>> kept;
            const float across = std::max(0.1F, std::round(metres[0] * 5.0F) / 5.0F), along = std::max(0.1F, std::round(metres[1] * 5.0F) / 5.0F);
            std::string key = wears + (film ? "|film|" : "|game|") + std::to_string(across) + '|' + std::to_string(along) + '|' + std::to_string(coarse); for (const auto& [name, value] : barkDials) key += '|' + name + '=' + value;
            const std::scoped_lock lock(guard); auto& ready = kept[key];
            if (!ready.second) {
                const auto grownBark = std::make_shared<Bark>(); Bark& bark = *grownBark; auto dials = barkDials; dials.try_emplace("bark_depth", "1.2"); if (coarse > 1.0F) dials.try_emplace("bark_spacing", std::to_string(coarse)); // higher up nothing but the map shows it
                if (!bark.grow(wears, dials, across, along, film, false, film ? 2048U : 1024U, 1U, error)) return false;
                if (!dials.empty()) { set_error(error, spec.species + ": no setting is called '" + dials.begin()->first + "'"); return false; }
                ready = {grownBark, std::make_shared<const PlantMaterial>(bark.material())};
            }
            old = *ready.second; if (!coat.bark) { coat.bark = ready.first; coat.material = m; coat.across = across; coat.along = along; }
        }
        if (coat.bark) dressed = coat;
    }
    for (PlantMaterial& m : out.materials) {
        const auto dial = [&](const char* name, float usual) { const auto it = leafDials.find(name); return it == leafDials.end() ? usual : it->second; };
        if (kind != "leaf" || m.ages) m.wax = m.leaf ? std::min(1.0F, dial("wax", kind == "leaf" ? m.wax : natural_wax(spec.species, kind))) : 0.0F;
        if (kind != "leaf" || m.ages) m.fuzz = std::min(1.0F, dial("fuzz", m.fuzz));
        m.translucence *= dial("translucence", 1.0F); m.roughness = std::min(1.0F, dial("roughness", m.roughness));
    }

    natural_autumn(spec.species, kind, out.autumn);
    {
        const auto dial = [&](const char* name, float& value) { if (const auto it = leafDials.find(name); it != leafDials.end()) value = it->second; };
        PlantAutumn& a = out.autumn;
        dial("autumn", a.season); dial("autumn_spread", a.spread); dial("yellow", a.yellow); dial("orange", a.orange); dial("red", a.red); dial("purple", a.purple);
        dial("brown", a.brown); dial("wear", a.wear); dial("curl", a.curl); dial("shed", a.shed);
    }

    if (const bool kit = spec.species.starts_with("flower:") || is_bush(spec.species), tree = living && spec.species.find(':') == std::string::npos; kit || tree || (living && bends.asked)) bend_plant(out.levels, bends, spec.seed * 97U + 13U, kit); // whole trees are never quite straight; the rest is bent when asked

    find_bounds(out.levels.front(), out.minimum, out.maximum);
    float height = std::max(out.maximum.y - std::min(out.minimum.y, 0.0F), 1.0e-3F);
    if (spec.heightMeters > 0.0F && spec.species.starts_with("weeds:")) {
        const float scale = spec.heightMeters / height;
        for (auto& level : out.levels) for (auto& v : level.vertices) { v.x *= scale; v.y *= scale; v.z *= scale; }
        find_bounds(out.levels.front(), out.minimum, out.maximum); height = spec.heightMeters;
    }
    if (spec.species.starts_with("soil:") || spec.species.starts_with("bank:")) height = std::max({height, out.maximum.x - out.minimum.x, out.maximum.z - out.minimum.z}); // flat, but no small thing
    out.heightMeters = height;
    if (kind != "leaf") number_leaves(out);
    // A cliff works out its own light, block by block
    if (!spec.species.starts_with("cliff:") && !spec.species.starts_with("quarry:") && !spec.species.starts_with("cave:") && !spec.species.starts_with("specimen:") && !spec.species.starts_with("metal:") && !spec.species.starts_with("ore:") && !spec.species.starts_with("soil:") && !spec.species.starts_with("bank:")) for (std::size_t l = 0; l < out.levels.size(); ++l) shade_crown(out.levels[l], out.minimum, out.maximum, spec.species.starts_with("cork:"));

    // Coarser levels until the last one is light. Finished ones (WeedsJS, turf) are kept and only continued.
    static constexpr std::array<float, 3> kKeep{0.42F, 0.40F, 0.42F};
    static constexpr std::array<float, 3> kCells{420.0F, 170.0F, 70.0F};
    for (std::size_t step = 0; step < 3U && kind != "leaf" && out.levels.back().indices.size() > 900U; ++step)
        if (PlantLevel next = coarser(out.levels.back(), out.materials, kKeep[step], height / kCells[step]);
            next.indices.size() * 10U < out.levels.back().indices.size() * 8U && !next.indices.empty()) out.levels.push_back(std::move(next));
    if (dressed && !dressed->dress(out, film, spec.seed, error)) return false;
    // A level is good while its smallest kept detail is about a pixel wide
    float pixels = kind == "leaf" ? (film ? 220.0F : 380.0F) : spec.species.starts_with("root:") ? (film ? 60.0F : 90.0F) : film ? 260.0F : 420.0F;
    for (std::size_t l = 0; l < out.levels.size(); ++l) { out.levels[l].minimumPixels = l + 1U == out.levels.size() ? 0.0F : pixels; pixels *= 0.42F; }
    out.tips = find_tips(out);
    if (out.autumn.tiles >= 0.0F) for (auto& level : out.levels) add_wind(level, out.minimum.y, height, kind == "leaf" || spec.species.starts_with("weeds:") == false, out.autumn.still);
    if (out.autumn.tiles >= 0.0F) wet_by_drips(out);
    bool solid = false; for (const char* f : {"stone:", "slab:", "trunk:", "stump:", "log:", "cliff:", "quarry:", "cave:", "specimen:", "metal:", "ore:", "crystal:", "gem:", "soil:", "bank:", "root:", "vessel:", "glass:", "studio:", "snow:"}) solid = solid || spec.species.starts_with(f);
    for (const PlantMaterial& m : out.materials) solid = solid || (m.skin && !m.scatter.texels.empty()); // nor does light shine through the picture of a cut fruit
    if (solid) { // a rock seen from above is no flat picture: its last few hundred triangles stay to the end
        float wide = 0.0F; for (const PlantVertex& v : out.levels.back().vertices) wide = std::max(wide, v.x * v.x + v.z * v.z);
        out.picture.halfWidth = std::sqrt(wide); out.picture.bottom = out.minimum.y; out.picture.top = out.maximum.y;
    } else (void)make_picture(out, film ? 512U : 256U, out.picture);
    if (rootSize > 0.0F && !add_roots(out, rootKind, spec.species.starts_with("grass:") ? "grass" : kind, rootSize, spec.seed, film, error, rootDials)) return false; // below the ground, so nothing above it changes
    return true;
}

} // namespace dve::vegetation
