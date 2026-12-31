// Dead stumps, logs, twigs and stones, and what grows on them (fungus.cpp, moss_lichen.cpp).
#include <atomic>
#include <memory>
#include <thread>

#include "bark.hpp"
#include "burl.hpp"
#include "cave.hpp"
#include "crystal.hpp"
#include "hollow.hpp"
#include "cliff.hpp"
#include "quarry.hpp"
#include "bank.hpp"
#include "earth.hpp"
#include "roots.hpp"
#include "specimen.hpp"
#include "native_metal.hpp"
#include "ore.hpp"
#include "rock.hpp"
#include "slab.hpp"
#include "snow.hpp"

namespace dve::vegetation {

void add_mips(PlantMap& map, bool srgb) {
    std::uint32_t w = map.width; std::size_t from = 0U; map.levels = 1U;
    static const std::array<float, 256> kLinear = [] { std::array<float, 256> a{}; for (std::size_t i = 0; i < 256U; ++i) a[i] = srgb_to_linear(static_cast<float>(i) / 255.0F); return a; }();
    while (w > 4U) {
        const std::uint32_t n = w / 2U; const std::size_t to = map.texels.size(); map.texels.resize(to + static_cast<std::size_t>(n) * n * 4U);
        for (std::uint32_t y = 0; y < n; ++y) for (std::uint32_t x = 0; x < n; ++x) for (std::size_t c = 0; c < 4U; ++c) {
            float sum = 0.0F;
            for (std::uint32_t k = 0; k < 4U; ++k) { const std::uint8_t b = map.texels[from + (static_cast<std::size_t>(y * 2U + (k >> 1U)) * w + x * 2U + (k & 1U)) * 4U + c]; sum += srgb && c < 3U ? kLinear[b] : static_cast<float>(b) / 255.0F; }
            sum *= 0.25F;
            map.texels[to + (static_cast<std::size_t>(y) * n + x) * 4U + c] = static_cast<std::uint8_t>(byte_of(srgb && c < 3U ? linear_to_srgb(sum) : sum));
        }
        from = to; w = n; ++map.levels;
    }
}

void fill_mips(PlantMap& map) {
    std::uint32_t w = map.width; std::size_t from = 0U;
    for (std::uint32_t level = 1U; level < map.levels; ++level) {
        const std::uint32_t n = w / 2U; const std::size_t to = from + static_cast<std::size_t>(w) * w * 4U;
        if (level > 2U) for (std::uint32_t y = 0; y < n; ++y) for (std::uint32_t x = 0; x < n; ++x) { std::uint8_t most = 0U; for (std::uint32_t k = 0; k < 4U; ++k) most = std::max(most, map.texels[from + (static_cast<std::size_t>(y * 2U + (k >> 1U)) * w + x * 2U + (k & 1U)) * 4U + 3U]); map.texels[to + (static_cast<std::size_t>(y) * n + x) * 4U + 3U] = most; }
        from = to; w = n;
    }
}

PlantMaterial paint_material(std::uint32_t size, float occlusionReach, const std::function<SurfaceTexel(float, float)>& paint, float wide, float tall) {
    const std::size_t n = size; std::vector<SurfaceTexel> texels(n * n);
    const auto rows = [&](const std::function<void(std::size_t)>& row) {
        std::atomic<std::size_t> next{0}; const auto work = [&] { for (std::size_t y = next++; y < n; y = next++) row(y); };
        std::vector<std::jthread> workers; for (int i = 0; i < 6; ++i) workers.emplace_back(work);
        work();
    };
    const float side = static_cast<float>(size);
    rows([&](std::size_t y) { for (std::size_t x = 0; x < n; ++x) texels[y * n + x] = paint((static_cast<float>(x) + 0.5F) / side, (static_cast<float>(y) + 0.5F) / side); });
    PlantMaterial m; m.leaf = true; m.ages = false; m.wax = 0.0F;
    float lowest = 0.0F, highest = 1.0F; if (wide != 1.0F || tall != 1.0F) { lowest = 1.0e9F; highest = -1.0e9F; for (const SurfaceTexel& t : texels) { lowest = std::min(lowest, t.height); highest = std::max(highest, t.height); } m.relief = highest - lowest; }
    for (PlantMap* map : {&m.baseColor, &m.normal, &m.mask}) { map->width = map->height = size; map->texels.resize(n * n * 4U); map->format = map == &m.baseColor ? PlantMapFormat::Rgba8Srgb : PlantMapFormat::Rgba8; }
    const auto reach = std::max<std::size_t>(1U, static_cast<std::size_t>(occlusionReach * side));
    rows([&](std::size_t y) {
        for (std::size_t x = 0; x < n; ++x) {
            const auto h = [&](std::size_t a, std::size_t b) { return texels[(b % n) * n + a % n].height; };
            const SurfaceTexel& t = texels[y * n + x]; const std::size_t i = (y * n + x) * 4U;
            const Float3 normal = unit3({-(h(x + 1U, y) - h(x + n - 1U, y)) * 0.5F * side / wide, (h(x, y + 1U) - h(x, y + n - 1U)) * 0.5F * side / tall, 1.0F});
            // Light reaches a hollow only past what stands around it
            float shut = 0.0F;
            for (std::size_t k = 1U; k <= 2U; ++k) for (const auto& [dx, dy] : {std::pair{0U, 1U}, {1U, 0U}, {1U, 1U}}) {
                const std::size_t a = dx * reach * k, b = std::max<std::size_t>(dy * reach * k > 0U ? 1U : 0U, static_cast<std::size_t>(static_cast<float>(dy * reach * k) * wide / tall)); const float away = static_cast<float>(reach * k) / side * wide;
                for (const float o : {h(x + a, y + b), h(x + n - a % n, y + n - b % n)}) shut += std::clamp((o - t.height) / away, 0.0F, 1.5F);
            }
            const auto put = [&](PlantMap& map, Float3 v, float w, bool srgb) {
                const std::array<float, 4> c{v.x, v.y, v.z, w};
                for (std::size_t k = 0; k < 4U; ++k) map.texels[i + k] = static_cast<std::uint8_t>(byte_of(srgb && k < 3U ? linear_to_srgb(std::clamp(c[k], 0.0F, 1.0F)) : c[k]));
            };
            put(m.baseColor, t.color, t.alpha, true); put(m.normal, normal * 0.5F + Float3{0.5F, 0.5F, 0.5F}, 1.0F, false);
            put(m.mask, {t.roughness, t.occlusion / (1.0F + 0.35F * shut), t.metal}, m.relief > 0.0F ? (t.height - lowest) / m.relief : 0.5F, false);
        }
    });
    add_mips(m.baseColor, true); add_mips(m.normal, false); add_mips(m.mask, false);
    std::size_t from = 0U; std::uint32_t w = size;
    while (w > 512U) { from += static_cast<std::size_t>(w) * w * 4U; w /= 2U; }
    m.plain.width = m.plain.height = w; m.plain.color.assign(m.baseColor.texels.begin() + static_cast<std::ptrdiff_t>(from), m.baseColor.texels.begin() + static_cast<std::ptrdiff_t>(from + static_cast<std::size_t>(w) * w * 4U));
    return m;
}

HostSurface::HostSurface(const Builder& from, std::size_t parts) {
    Float3 high{-1.0e9F, -1.0e9F, -1.0e9F}; low_ = {1.0e9F, 1.0e9F, 1.0e9F}; float sum = 0.0F;
    for (std::size_t part = 0; part < parts; ++part) {
        const auto& p = from.parts[part];
        for (std::size_t i = 0; i + 2U < p.indices.size(); i += 3U) {
            Triangle t; for (std::size_t k = 0; k < 3U; ++k) { const PlantVertex& v = p.vertices[p.indices[i + k]]; t.p[k] = {v.x, v.y, v.z}; t.n[k] = unpack_normal(v.normal); }
            const float area = 0.5F * length3(cross3(t.p[1] - t.p[0], t.p[2] - t.p[0])); if (area <= 0.0F) continue;
            for (const Float3& q : t.p) { low_ = {std::min(low_.x, q.x), std::min(low_.y, q.y), std::min(low_.z, q.z)}; high = {std::max(high.x, q.x), std::max(high.y, q.y), std::max(high.z, q.z)}; }
            triangles_.push_back(t); sums_.push_back(sum += area);
        }
    }
    if (triangles_.empty()) return;
    const Float3 size = high - low_; cell_ = std::max({size.x, size.y, size.z, 1.0e-3F}) / 56.0F;
    nx_ = static_cast<int>(size.x / cell_) + 1; ny_ = static_cast<int>(size.y / cell_) + 1; nz_ = static_cast<int>(size.z / cell_) + 1;
    starts_.assign(static_cast<std::size_t>(nx_ * ny_ * nz_) + 1U, 0U);
    const auto each = [&](const Triangle& t, const auto& take) {
        const auto lo = [&](float Float3::*m, float base, int n) { return std::clamp(static_cast<int>((std::min({t.p[0].*m, t.p[1].*m, t.p[2].*m}) - base) / cell_), 0, n - 1); };
        const auto hi = [&](float Float3::*m, float base, int n) { return std::clamp(static_cast<int>((std::max({t.p[0].*m, t.p[1].*m, t.p[2].*m}) - base) / cell_), 0, n - 1); };
        for (int z = lo(&Float3::z, low_.z, nz_); z <= hi(&Float3::z, low_.z, nz_); ++z) for (int y = lo(&Float3::y, low_.y, ny_); y <= hi(&Float3::y, low_.y, ny_); ++y) for (int x = lo(&Float3::x, low_.x, nx_); x <= hi(&Float3::x, low_.x, nx_); ++x) take(static_cast<std::size_t>((z * ny_ + y) * nx_ + x));
    };
    for (const Triangle& t : triangles_) each(t, [&](std::size_t c) { ++starts_[c + 1U]; });
    for (std::size_t i = 1; i < starts_.size(); ++i) starts_[i] += starts_[i - 1U];
    list_.resize(starts_.back()); std::vector<std::uint32_t> at(starts_.begin(), starts_.end() - 1);
    for (std::uint32_t i = 0; i < triangles_.size(); ++i) each(triangles_[i], [&](std::size_t c) { list_[at[c]++] = i; });
}
Seat HostSurface::sample(Rolls& roll) const {
    const auto i = static_cast<std::size_t>(std::lower_bound(sums_.begin(), sums_.end(), roll() * sums_.back()) - sums_.begin());
    const Triangle& t = triangles_[std::min(i, triangles_.size() - 1U)]; float a = roll(), b = roll(); if (a + b > 1.0F) { a = 1.0F - a; b = 1.0F - b; }
    const float c = 1.0F - a - b;
    return {t.p[0] * c + t.p[1] * a + t.p[2] * b, unit3(t.n[0] * c + t.n[1] * a + t.n[2] * b)};
}
bool HostSurface::meet(Float3 from, Float3 way, float reach, Seat& out) const {
    float best = reach; bool found = false; const int steps = static_cast<int>(reach / (cell_ * 0.5F)) + 2; std::size_t before = static_cast<std::size_t>(-1);
    for (int s = 0; s < steps && !(found && best < (static_cast<float>(s) - 2.0F) * cell_ * 0.5F); ++s) {
        const Float3 p = from + way * (static_cast<float>(s) * cell_ * 0.5F); const int x = static_cast<int>(std::floor((p.x - low_.x) / cell_)), y = static_cast<int>(std::floor((p.y - low_.y) / cell_)), z = static_cast<int>(std::floor((p.z - low_.z) / cell_));
        if (x < 0 || y < 0 || z < 0 || x >= nx_ || y >= ny_ || z >= nz_) continue;
        const auto c = static_cast<std::size_t>((z * ny_ + y) * nx_ + x); if (c == before) continue; before = c;
        for (std::uint32_t k = starts_[c]; k < starts_[c + 1U]; ++k) {
            const Triangle& t = triangles_[list_[k]]; const Float3 e1 = t.p[1] - t.p[0], e2 = t.p[2] - t.p[0], h = cross3(way, e2); const float d = dot3(e1, h);
            if (std::abs(d) < 1.0e-14F) continue;
            const Float3 o = from - t.p[0], q = cross3(o, e1); const float u = dot3(o, h) / d, v = dot3(way, q) / d, far = dot3(e2, q) / d;
            if (u < -1.0e-4F || v < -1.0e-4F || u + v > 1.0001F || far < 0.0F || far >= best) continue;
            best = far; found = true; out = {from + way * far, unit3(t.n[0] * (1.0F - u - v) + t.n[1] * u + t.n[2] * v)};
        }
    }
    return found;
}

namespace {
enum : std::uint32_t { kSide, kCut, kLoose, kThorn, kBurl };
constexpr bool hasMap(int) { return true; }

// ---- Bark ----------------------------------------------------------------------------------------------------------
PlantMaterial make_cut(Float3 wood, Float3 core, std::uint32_t size, float rot, std::uint32_t salt) {
    PlantMaterial m = paint_material(size, 0.006F, [&, salt, rot](float u, float v) {
        SurfaceTexel t; const float x = (u - 0.5F) * 2.0F, y = (v - 0.5F) * 2.0F, warp = 0.07F * (tile_clouds(u, v, 5, 5, salt) - 0.5F), r = std::sqrt(x * x + y * y) + warp, a = std::atan2(y, x) / kTurn + 0.5F;
        const float ring = r * 34.0F + 2.0F * tile_noise(r * 9.0F, 0.5F, 64, 1, salt + 3U), f = ring - std::floor(ring), late = soft(0.45F, 0.95F, f) * soft(1.0F, 0.96F, f);
        float crack = 1.0F; for (int i = 0; i < 9; ++i) { const float b = tile_hash(i, 1, 9, 9, salt + 5U), d = std::abs(a - b - std::round(a - b)) * kTurn * r, from = 0.6F * tile_hash(i, 2, 9, 9, salt + 6U), to = from + 0.3F + 0.6F * tile_hash(i, 4, 9, 9, salt + 8U); if (r > from && r < to) crack = std::min(crack, (d + 0.012F * (tile_noise(u * 50.0F, v * 50.0F, 50, 50, salt + 7U) - 0.5F)) / (0.018F * std::sin(std::numbers::pi_v<float> * (r - from) / (to - from)) + 1.0e-4F)); }
        const float open = soft(1.0F, 0.4F, crack), decay = rot * soft(0.35F, 0.75F, tile_clouds(u, v, 4, 4, salt + 11U) + 0.35F * (0.55F - r) + 0.25F * rot), saw = tile_noise(u * 220.0F + v * 30.0F, v * 6.0F, 4096, 6, salt + 13U);
        const float weather = 0.45F + 0.55F * tile_clouds(u, v, 3, 3, salt + 15U);
        t.color = mix(mix(wood, core, 0.75F * soft(0.75F, 0.25F, r)), wood * 0.45F, 0.6F * late) * (0.80F + 0.3F * saw); const float gray = dot3(t.color, {0.3F, 0.5F, 0.2F}); t.color = mix(t.color, Float3{gray, gray * 0.95F, gray * 0.86F}, 0.55F * weather);
        t.color = mix(t.color, core * 0.35F, decay); t.color = t.color * (1.0F - 0.85F * open);
        t.height = 0.0016F * late + 0.0010F * saw - 0.012F * open - 0.020F * decay * tile_clouds(u, v, 14, 14, salt + 17U); t.roughness = 0.82F; t.occlusion = 1.0F - 0.6F * open;
        return t;
    });
    m.leaf = false; return m;
}

// ---- Stone ---------------------------------------------------------------------------------------------------------
struct StoneKind { const char* name; std::uint32_t base, other, grain; float speckle, layers, flat, sharp; };
constexpr std::array<StoneKind, 6> kStones{{
    {"granite", 0x8F8A84, 0x6A655F, 0x2C2A29, 0.55F, 0, 0.72F, 0.35F},
    {"basalt", 0x3F3A38, 0x5A4238, 0x1E1B1A, 0.25F, 0, 0.75F, 0.75F},
    {"slate", 0x565B63, 0x74777A, 0x35383E, 0.06F, 1.0F, 0.34F, 0.95F},
    {"sandstone", 0xA8845C, 0x8A6340, 0x6E4E33, 0.28F, 0.45F, 0.62F, 0.5F},
    {"limestone", 0xA9A595, 0x8B8676, 0x6F6B5E, 0.12F, 0.2F, 0.68F, 0.45F},
    {"river", 0x7C7A74, 0x9A948A, 0x55534F, 0.2F, 0, 0.55F, 0.0F}}};
PlantMaterial make_stone(const StoneKind& k, std::uint32_t size, std::uint32_t salt) {
    const Float3 base = hex(k.base), other = hex(k.other), grain = hex(k.grain);
    PlantMaterial m = paint_material(size, 0.008F, [&, salt](float u, float v) {
        SurfaceTexel t; const float large = tile_clouds(u, v, 4, 4, salt), rough = tile_clouds(u, v, 22, 22, salt + 3U), pit = tile_noise(u * 90.0F, v * 90.0F, 90, 90, salt + 5U);
        const Cells c = tile_cells(u * 120.0F, v * 120.0F, 120, 120, salt + 7U); const float line = tile_clouds(u, v, 3, 40, salt + 9U);
        t.color = mix(base, other, soft(0.35F, 0.65F, std::lerp(large, line, k.layers)));
        if (c.code < k.speckle) t.color = mix(t.color, c.code < 0.4F * k.speckle ? grain : t.color * 1.5F, soft(0.02F, 0.2F, c.second - c.first));
        t.color = t.color * (0.70F + 0.45F * rough + 0.2F * (pit - 0.5F)); t.height = 0.012F * rough + 0.0022F * pit + 0.010F * k.layers * line; t.roughness = 0.80F + 0.1F * pit; t.occlusion = 0.7F + 0.3F * soft(0.25F, 0.5F, rough);
        return t;
    });
    m.leaf = false; return m;
}

bool one_of(const std::string& s, std::initializer_list<const char*> forms) { for (const char* f : forms) if (s.starts_with(f)) return true; return false; }
template <class List> std::string names_of(const List& list) { std::string s; for (const auto& k : list) s += std::string(s.empty() ? "" : ", ") + k.name; return s; }
std::vector<std::string> split_names(const std::string& s) { std::vector<std::string> out; std::size_t at = 0; while (at <= s.size()) { const auto end = std::min(s.find(',', at), s.size()); if (end > at) out.push_back(s.substr(at, end - at)); at = end + 1U; } return out; }
} // namespace

bool is_growth(const std::string& s) noexcept { return one_of(s, {"fungus:", "moss:", "lichen:", "trunk:", "stump:", "log:", "twig:", "stone:", "slab:", "cliff:", "quarry:", "cave:", "specimen:", "metal:", "ore:", "crystal:", "gem:", "soil:", "bank:", "root:", "vessel:", "glass:", "studio:", "snow:"}); }
std::vector<SpeciesInfo> growths() {
    std::vector<SpeciesInfo> list;
    for (const auto& n : fungus_names()) list.push_back({"fungus:" + n, "fungus"});
    for (const auto& n : moss_names()) list.push_back({"moss:" + n, "moss"});
    for (const auto& n : lichen_names()) list.push_back({"lichen:" + n, "lichen"});
    for (const char* f : {"trunk:", "stump:", "log:", "twig:"}) for (const auto& b : bark_names()) list.push_back({f + b, "wood"});
    for (const auto& s : rock_names()) list.push_back({"stone:" + s, "stone"});
    for (const auto& s : granite_names()) list.push_back({"slab:" + s, "stone"});
    for (const auto& s : ore_names()) list.push_back({"ore:" + s, "stone"});
    for (const auto& s : native_metal_names()) list.push_back({"metal:" + s, "stone"});
    for (const auto& s : crystal_names()) list.push_back({"crystal:" + s, "stone"});
    for (const auto& s : gem_names()) list.push_back({"gem:" + s, "stone"});
    for (const auto& s : vessel_names()) list.push_back({"vessel:" + s, "stone"});
    for (const auto& s : caustic_glass_names()) list.push_back({"glass:" + s, "stone"});
    for (const auto& s : studio_names()) list.push_back({"studio:" + s, "stone"});
    for (const auto& s : specimen_names()) list.push_back({"specimen:" + s, "stone"});
    for (const auto& s : cave_names()) list.push_back({"cave:" + s, "cave"});
    for (const auto& s : hollow_names()) list.push_back({"cave:" + s, "cave"});
    for (const auto& s : cliff_names()) list.push_back({"cliff:" + s, "cliff"});
    for (const auto& s : quarry_names()) list.push_back({"quarry:" + s, "quarry"});
    for (const auto& s : snow_names()) list.push_back({"snow:" + s, "snow"});
    for (const auto& s : earth_names()) list.push_back({"soil:" + s, "ground"});
    for (const auto& s : bank_names()) list.push_back({"bank:" + s, "ground"});
    for (const auto& s : root_names()) list.push_back({"root:" + s, "root"});
    return list;
}

bool grow_growth(const PlantSpec& spec, std::map<std::string, std::string>& settings, PlantAsset& out, std::string* error) {
    const bool film = spec.quality == PlantQuality::Film; const std::string form = spec.species.substr(0U, spec.species.find(':')), name = spec.species.substr(form.size() + 1U);
    const std::uint32_t salt = spec.seed * 131U + 17U;
    std::function<void(Builder&, int)> build; std::size_t hostParts = 0U;
    float map = film ? 2048.0F : 512.0F, length = -1.0F, radius = -1.0F, rot = 0.35F, lumps = 1.0F, sunk = 0.25F;
    const bool ownMap = settings.contains("map");
    if (!take_number(settings, "map", map, 128, 4096, error) || !take_number(settings, "length", length, 0.02F, 30, error) || !take_number(settings, "radius", radius, 0.002F, 5, error) || !take_number(settings, "rot", rot, 0, 1, error) || (form != "soil" && !take_number(settings, "lumps", lumps, 0, 3, error)) || !take_number(settings, "sunk", sunk, 0, 0.9F, error)) return false;
    const auto size = std::bit_floor(static_cast<std::uint32_t>(map));
    // Finer levels first: how many points around and along
    const std::array<float, 4> fine{film ? 1.0F : 0.24F, film ? 0.40F : 0.13F, film ? 0.16F : 0.07F, 0.05F};

    if (form == "stone") {
        auto rock = std::make_shared<Rock>(); if (!rock->grow(name, settings, radius > 0.0F ? radius : 0.35F, length, lumps, sunk, film, spec.seed, error)) return false;
        out.materials.push_back(rock->material(film || ownMap ? size : std::max(size, 1024U))); hostParts = 1U; out.stone = true; out.inside = [rock](Float3 p) { return PlantInside{rock->inside(p), true}; }; build = [=](Builder& b, int level) { rock->build(b, kSide, level, film); };
    } else if (form == "slab") {
        auto slab = std::make_shared<Slab>(); if (!slab->grow(name, settings, film, ownMap ? size : film ? 4096U : 2048U, spec.seed, error)) return false;
        for (auto& m : slab->materials()) out.materials.push_back(std::move(m)); hostParts = 1U; out.stone = true; out.inside = [slab](Float3 p) { return PlantInside{slab->inside(p), true}; }; build = [slab](Builder& b, int level) { slab->build(b, level); };
    } else if (form == "stump" || form == "log" || form == "twig" || form == "trunk") {
        const bool standing = form == "trunk", stump = form == "stump" || standing, twig = form == "twig"; Rolls roll{salt}; float bends = 1.0F; if (twig && !take_number(settings, "bend", bends, 0, 4, error)) return false;
        const float R = radius > 0.0F ? radius : standing ? 0.20F : stump ? 0.24F : twig ? 0.013F : 0.15F, L = length > 0.0F ? length : standing ? 1.9F : stump ? 0.42F : twig ? 0.42F : 1.6F;
        // The bark is grown over all of it; what is much longer than wide repeats, a whole number of times
        const float wide = kTurn * R, along = std::max(1.0F, std::round(L / (3.2F * wide))); auto bark = std::make_shared<Bark>();
        auto burls = std::make_shared<Burls>(); BurlDials knobs; if (!twig && !knobs.take(settings, name, error)) return false; if (knobs.count > 0.0F) burls->spread(knobs, wide, L, spec.seed); if (along == 1.0F) burls->knots(*bark);
        float fire = 0.0F, fireWide = 0.5F; if (stump && (!take_number(settings, "burnt", fire, 0, 1, error) || !take_number(settings, "burnt_width", fireWide, 0.1F, 1, error))) return false;
        if (!bark->grow(name, settings, wide, L / along, film, twig, twig ? size / 2U : size, spec.seed, error)) return false;
        const float phase = roll() * kTurn, bow = roll(-1, 1), slant = stump ? roll(0.04F, 0.16F) : 0.04F; const int roots = 4 + static_cast<int>(roll() * 2.99F);
        // A hollow that fire has eaten into the foot: how deep, 0..1; an arch that narrows to a black streak
        float ribs = standing ? usual_flutes(name) : 0.0F; if (stump && !take_number(settings, "fluted", ribs, 0, 2, error)) return false;
        const FireScar scar{fire, fireWide, 0.25F + 0.1F * roll(-1, 1), R, salt + 41U}; const auto burnt = [scar](float u, float y) { return scar.at(u, y); };
        // The wood itself, then what stands on it
        const auto trunk = [=](float u, float s, float more) { // s 0..1 along
            const float a = kTurn * u, y = s * L; float r = R; const Float3 d{std::cos(a), 0.0F, std::sin(a)};
            if (stump) { const float low = std::exp(-y / (0.45F * R)); r *= 1.0F - (standing ? 0.12F * s : 0.0F) + low * (0.18F + 0.75F * std::pow(0.5F + 0.5F * std::cos(static_cast<float>(roots) * a + phase + 1.2F * std::sin(a + phase)), 2.2F)); }
            else r *= 1.0F - (twig ? 0.35F : 0.10F) * s;
            r *= 1.0F + lumps * 0.24F * (clouds3(Float3{d.x * 1.3F, y / R * 0.45F, d.z * 1.3F}, salt + 3U) - 0.5F); { const auto hole = burnt(u, y); r *= 1.0F - 0.75F * std::sqrt(fire) * hole[0]; r += trunk_flutes(u, y, R, ribs, salt + 43U) + bark->swell(u, s * along) + burls->swell(u, s) + more * (1.0F - 0.75F * hole[0]); }
            const float t = s - 0.5F, bend = (twig ? 0.10F * bends : 0.03F) * L * bow * (std::sin(5.0F * t) + 0.4F * std::sin(13.0F * t + phase));
            if (stump) return Float3{d.x * r + (standing ? bend : 0.0F), y + slant * d.x * r * soft(0.5F, 1.0F, s) - 0.02F, d.z * r};
            return Float3{t * L, R * (1.0F - 2.0F * sunk * (twig ? 0.0F : 0.5F)) + (twig ? 0.4F : 0.3F) * bend + d.x * r, bend + d.z * r};
        };
        out.materials.push_back(bark->material()); out.materials.push_back(make_cut(bark->wood, bark->core, std::clamp(size / 2U, 128U, 1024U), rot, salt + 77U));
        PlantMaterial loose = out.materials.front(); loose.leaf = true; loose.ages = false; loose.roughness = 0.8F; out.materials.push_back(std::move(loose)); PlantMaterial thorn; thorn.leaf = true; thorn.ages = false; thorn.roughness = 0.45F; thorn.wax = 0.35F; out.materials.push_back(std::move(thorn)); hostParts = 2U;
        if (!burls->empty()) { const float side = stump ? -1.0F : 1.0F; const auto skin = [=](float u, float v) { return trunk(u, v, 0.0F); }; burls->seat(skin, [=](float u, float v) { return unit3(cross3(trunk(u + 0.01F, v, 0.0F) - trunk(u - 0.01F, v, 0.0F), trunk(u, std::min(v + 0.01F, 1.0F), 0.0F) - trunk(u, std::max(v - 0.01F, 0.0F), 0.0F))) * side; }, *bark); out.materials.push_back(burls->material(film, salt)); if (burls->of_stone() && !burls->petrify(out, R, film, spec.seed, error)) return false; }
        out.inside = [=](Float3 p) { // inner bark, pale sapwood, dark heart with its rings
            const float s = std::clamp(stump ? p.y / L : p.x / L + 0.5F, 0.0F, 1.0F); const Float3 middle = (trunk(0.0F, s, 0.0F) + trunk(0.5F, s, 0.0F) + trunk(0.25F, s, 0.0F) + trunk(0.75F, s, 0.0F)) * 0.25F; const float x = stump ? p.x - middle.x : p.y - middle.y, z = p.z - middle.z, u = std::atan2(z, x) / kTurn, r = std::sqrt(x * x + z * z); const Float3 rim = trunk(u, s, 0.0F) - middle; const float whole = std::max(1.0e-4F, stump ? std::sqrt(rim.x * rim.x + rim.z * rim.z) : std::sqrt(rim.y * rim.y + rim.z * rim.z)), q = r / whole;
            if (q > 0.93F) return PlantInside{bark->inside * 0.85F}; const float ring = 0.86F + 0.18F * std::sin(q * 70.0F + 2.0F * noise3({x / R, s * 3.0F, z / R}, salt + 91U)); return PlantInside{mix(bark->core, bark->wood, soft(0.38F, 0.55F, q)) * ring};
        };
        const float turnsOut = stump ? -1.0F : 1.0F; // which way round is outwards
        build = [=](Builder& b, int level) {
            const float f = fine[static_cast<std::size_t>(level)]; const int nu = std::max(8, static_cast<int>((twig ? 72.0F : film ? 520.0F : 340.0F) * f)), nv = std::max(3, static_cast<int>((twig ? 160.0F : film ? 520.0F : 340.0F) * std::clamp(L / wide, 0.35F, 1.6F) * f));
            const auto white = [](float, float) { return pack_color({1, 1, 1}, 0.0F); };
            const auto stained = [&](float u, float v) { const Float3 p = trunk(stump ? 1.0F - u : u, v, 0.0F); const float s = (0.80F + 0.36F * clouds3(p * (0.9F / R), salt + 61U)) * (0.60F + 0.40F * soft(-0.1F * R, 0.8F * R, p.y)), warm = 0.08F * (clouds3(p * (1.7F / R), salt + 63U) - 0.5F); const float char0 = burnt(stump ? 1.0F - u : u, v * L)[1] * (0.93F + 0.05F * noise3(p * (22.0F / R), salt + 65U)), k = s * (1.0F - char0); return pack_color({k * (1.0F + warm), k, k * (1.0F - warm)}, 0.0F); };
            const auto uv = [&](float u, float v) { return std::array<float, 2>{stump ? 1.0F - u : u, v * along}; };
            // Points follow the relief; the light comes from the map, which has all of it
            Builder smooth{1U}; const auto first = b.parts[kSide].vertices.size(); (void)first;
            b.sheet(kSide, nu, nv, 0U, [&](float u, float v) { const float q = stump ? 1.0F - u : u; return trunk(q, v, bark->height(q, v * along)); }, stained, uv, true, 0.0025F);
            smooth.sheet(0U, nu, nv, 0U, [&](float u, float v) { return trunk(stump ? 1.0F - u : u, v, 0.0F); }, white, uv, true, 0.0025F);
            if (hasMap(level)) for (std::size_t i = 0; i < smooth.parts[0].vertices.size(); ++i) b.parts[kSide].vertices[i].normal = smooth.parts[0].vertices[i].normal;
            const int rings = std::max(2, static_cast<int>(26.0F * f));
            for (int end = stump ? 1 : 0; end < 2; ++end) {
                Float3 middle{}; for (int i = 0; i < 24; ++i) middle = middle + trunk(static_cast<float>(i) / 24.0F, static_cast<float>(end), 0.0F) * (1.0F / 24.0F);
                const Float3 out0 = stump ? Float3{0, 1, 0} : Float3{end == 1 ? 1.0F : -1.0F, 0, 0};
                b.sheet(kCut, nu, rings, 0U, [&](float u, float v) {
                    const float q = (end == 1) != stump ? 1.0F - u : u; const Float3 rim = trunk(q, static_cast<float>(end), bark->height(q, static_cast<float>(end) * along)); const Float3 p = middle + (rim - middle) * v;
                    const float worn = rot * R * (0.30F * soft(0.62F, 0.15F, v + 0.5F * (clouds3(p * (3.0F / R), salt + 21U) - 0.5F)) * (0.6F + 0.8F * clouds3(p * (9.0F / R), salt + 23U)) + 0.05F * (clouds3(p * (14.0F / R), salt + 25U) - 0.5F) * soft(1.0F, 0.9F, v));
                    return p - out0 * worn;
                }, white, [&](float u, float v) { const float q = (end == 1) != stump ? 1.0F - u : u; return std::array<float, 2>{0.5F + 0.485F * v * std::cos(kTurn * q), 0.5F + 0.485F * v * std::sin(kTurn * q)}; });
            }
            if (!burls->of_stone()) burls->build(b, kBurl, level, film);
            if (level == 3) return;
            // Loose pieces: each holds along one edge, rises and rolls. Both faces and the edge between them are made.
            const std::size_t step = level == 0 ? 1U : level == 1 ? 1U : 3U; const int pu = level == 0 ? (film ? 18 : 6) : level == 1 ? 6 : 3, pv = level == 0 ? (film ? 12 : 4) : level == 1 ? 4 : 1;
            for (int copy = 0; copy < static_cast<int>(along); ++copy) {
                const auto hang = [&](float x, float y) { // the trunk round one place
                    BarkPlace p; const float u0 = x / wide, v0 = (y + static_cast<float>(copy) * bark->tall) / L; p.u = u0; p.v = v0 * along; p.across = unit3(trunk(u0 + 0.004F, v0, 0.0F) - trunk(u0 - 0.004F, v0, 0.0F)); p.up = unit3(trunk(u0, std::min(v0 + 0.004F, 1.0F), 0.0F) - trunk(u0, std::max(v0 - 0.004F, 0.0F), 0.0F)); p.normal = unit3(cross3(p.across, p.up)) * turnsOut;
                    p.ground = [=](float dx, float dy, float lift) { return trunk(u0 + dx / wide, std::clamp(v0 + dy / L, 0.0F, 1.0F), lift); }; return p; };
                const auto good = [&](const auto& p, float room) { const float y = p.y + static_cast<float>(copy) * bark->tall; return y > room * L && y < (1.0F - room) * L && burnt(p.x / wide, y)[1] < 0.2F; };
                for (std::size_t i = 0; i < bark->peels.size(); i += step) if (const BarkPeel& p = bark->peels[i]; good(p, 0.02F)) bark->loose(b, kLoose, kThorn, p, hang(p.x, p.y), pu, pv);
                for (const BarkThorn& t : bark->thorns) if (good(t, 0.0F)) bark->thorn(b, kThorn, t, hang(t.x, t.y), level);
            }
        };
    } else if (form == "moss" || form == "lichen") {
        // By itself: on a low cushion of earth that nobody sees for moss, on a slab for lichen
        const float R = radius > 0.0F ? radius : 0.14F; Rolls roll{salt}; const float high = (form == "moss" ? 0.22F : 0.05F) * R * lumps;
        out.materials.push_back(form == "moss" ? make_cut(hex(0x6B4A2E), hex(0x24180F), 256U, 1.0F, salt) : make_stone(kStones[1], size, salt)); hostParts = 1U;
        build = [=](Builder& b, int level) {
            const float f = fine[static_cast<std::size_t>(level)];
            b.sheet(kSide, std::max(8, static_cast<int>(96.0F * f)), std::max(3, static_cast<int>(40.0F * f)), 0U, [&](float u, float v) {
                const float a = kTurn * u, r = R * v * (1.0F + 0.25F * (noise3({std::cos(a) * 1.5F, 0.0F, std::sin(a) * 1.5F}, salt + 5U) - 0.5F) * v); const Float3 p{std::cos(a) * r, 0.0F, std::sin(a) * r};
                return Float3{p.x, high * (1.0F - v * v) * (0.7F + 0.6F * clouds3(p * (2.2F / R), salt + 7U)) - 0.25F * high * soft(0.9F, 1.0F, v), p.z};
            }, [](float, float) { return pack_color({1, 1, 1}, 0.0F); }, [&](float u, float v) { return std::array<float, 2>{0.5F + 0.45F * v * std::cos(kTurn * u), 0.5F + 0.45F * v * std::sin(kTurn * u)}; });
        };
    }

    if (form == "studio") { if (!grow_studio(name, settings, spec.quality == PlantQuality::Film, out, error)) return false; out.autumn.still = true; return true; }
    if (form == "vessel") { if (!grow_vessel(name, settings, spec.seed, spec.heightMeters, spec.quality == PlantQuality::Film, out, error)) return false; out.autumn.still = true; return true; }
    if (form == "glass") { if (!grow_caustic_glass(name, settings, spec.heightMeters, spec.quality == PlantQuality::Film, out, error)) return false; out.autumn.still = true; return true; }
    if (form == "gem") { if (!grow_gem(name, settings, spec.seed, spec.heightMeters, spec.quality == PlantQuality::Film, out, error)) return false; out.autumn.still = true; return true; }
    if (form == "snow") return grow_snow(name, settings, spec.seed, spec.heightMeters, film, out, error);
    if (form == "crystal") { if (!grow_crystal(name, settings, spec.seed, spec.heightMeters, out, error)) return false; out.autumn.still = true; return true; }

    if (form == "metal") {
        auto made = std::make_shared<NativeMetal>(); if (!made->grow(name, settings, film, spec.seed, error)) return false;
        for (auto& m : made->materials(film || ownMap ? size : std::max(size, 1024U))) out.materials.push_back(std::move(m));
        hostParts = 3U; out.stone = true; out.inside = [made](Float3 p) { return made->inside(p); }; build = [made](Builder& b, int level) { made->build(b, level); };
    }

    if (form == "ore") {
        auto made = std::make_shared<Ore>(); if (!made->grow(name, settings, film, spec.seed, error)) return false;
        for (auto& m : made->materials(film || ownMap ? size : std::max(size, 1024U))) out.materials.push_back(std::move(m));
        hostParts = 5U; out.crystals = made->crystals(); out.stone = true; out.inside = [made](Float3 p) { return made->inside(p); }; build = [made](Builder& b, int level) { made->build(b, level); };
    }

    if (form == "specimen") {
        auto made = std::make_shared<Specimen>(); if (!made->grow(name, settings, film, spec.seed, error)) return false;
        for (auto& m : made->materials(film || ownMap ? size : std::max(size, 1024U))) out.materials.push_back(std::move(m));
        hostParts = 1U; out.crystals = made->crystals(); out.stone = true; out.inside = [made](Float3 p) { return PlantInside{made->inside(p), true}; }; build = [made](Builder& b, int level) { made->build(b, level); };
    }

    if (form == "cave" && is_hollow(name)) {
        auto made = std::make_shared<Hollow>(); if (!made->grow(name, settings, film, spec.seed, error)) return false;
        if (made->icy()) { for (const char* k : {"moss", "lichen", "fungus"}) if (settings.contains(k)) { set_error(error, std::string("no ") + k + " grows on ice"); return false; } out.autumn = {}; out.autumn.season = 0.0F; out.autumn.shed = 0.0F; out.autumn.still = true; out.autumn.tiles = -1.0F; }
        for (auto& m : made->materials(film || ownMap ? size : std::max(size, 1024U))) out.materials.push_back(std::move(m));
        out.crystals = made->clear(made); out.sunk = made->sunk(); out.drips = made->drips(); out.damp = made->icy() ? 0.0F : made->damp();
        hostParts = 3U; out.stone = true; out.light = [made](Float3 p, Float3 n) { return made->light(p, n); }; out.inside = [made](Float3 p) { return made->inside(p); }; build = [made](Builder& b, int level) { made->build(b, level); };
    } else if (form == "cave") {
        auto made = std::make_shared<Cave>(); if (!made->grow(name, settings, film, spec.seed, error)) return false;
        for (auto& m : made->materials(film || ownMap ? size : std::max(size, 1024U))) out.materials.push_back(std::move(m));
        out.crystals = Cave::water(made); out.crevices = 0.75F; out.drips = made->drips(); out.damp = made->damp();
        hostParts = 1U; out.stone = true; out.inside = [made](Float3 p) { return made->inside(p); }; build = [made](Builder& b, int level) { made->build(b, level); };
    }

    if (form == "soil") {
        auto made = std::make_shared<Earth>(); if (!made->grow(name, settings, film, spec.seed, error)) return false;
        for (auto& m : made->materials(film || ownMap ? size : std::max(size, 1024U))) out.materials.push_back(std::move(m));
        out.crystals = Earth::water(made); out.sunk = made->sunk(); out.square = made->size(); out.autumn = made->autumn(); out.crevices = 0.4F;
        hostParts = 2U; out.inside = [made](Float3 p) { return made->inside(p); }; build = [made](Builder& b, int level) { made->build(b, level); };
    }

    if (form == "bank") {
        auto made = std::make_shared<Bank>(); if (!made->grow(name, settings, spec.heightMeters, film, spec.seed, error)) return false;
        for (auto& m : made->materials(film || ownMap ? size : std::max(size, 1024U))) out.materials.push_back(std::move(m));
        out.square = made->width(); out.sunk = 0.035F; out.crevices = 0.4F; hostParts = 1U; out.inside = [made](Float3 p) { return made->inside(p); }; build = [made](Builder& b, int level) { made->build(b, level); };
    }

    if (form == "root") { // by itself: washed clean and stood on the ground, a fallen one in its pit; `buried=1` leaves it below
        auto made = std::make_shared<RootSystem>(); float buried = 0.0F, big = 1.0F; if (!take_number(settings, "buried", buried, 0, 1, error) || !take_number(settings, "size", big, 0.05F, 20, error)) return false; if (length > 0.0F) settings["length"] = std::to_string(length); if (radius > 0.0F) settings["radius"] = std::to_string(radius);
        if (!made->make(name, settings, big, spec.seed, buried < 0.5F, film, error)) return false; if (buried < 0.5F) made->lift(-made->lowest() * (made->tipped() ? 0.62F : 1.0F)); for (auto& m : made->materials(film, salt)) out.materials.push_back(std::move(m)); build = [made, film](Builder& b, int level) { made->build(b, 0U, level, film); };
    }

    if (form == "cliff") {
        auto cliff = std::make_shared<Cliff>(); if (!cliff->grow(name, settings, film, spec.seed, error)) return false;
        for (auto& m : cliff->materials(film || ownMap ? size : std::max(size, 1024U))) out.materials.push_back(std::move(m));
        hostParts = 3U; out.crystals = cliff->crystals(); out.stone = true; out.inside = [cliff](Float3 p) { return cliff->inside(p); }; build = [cliff](Builder& b, int level) { cliff->build(b, level); };
    }

    if (form == "quarry") {
        auto made = std::make_shared<Quarry>(); if (!made->grow(name, settings, film, spec.seed, error)) return false;
        for (auto& m : made->materials(film || ownMap ? size : std::max(size, 1024U))) out.materials.push_back(std::move(m));
        hostParts = 3U; out.crystals = Quarry::pond(made); out.sunk = made->sunk(); out.stone = true; out.drawn = true; out.inside = [made](Float3 p) { return made->inside(p); }; build = [made](Builder& b, int level) { made->build(b, level); };
    }

    HostSurface host;
    if (build && (form == "moss" || form == "lichen" || settings.contains("fungus") || settings.contains("moss") || settings.contains("lichen"))) { Builder finest{std::max(hostParts, out.materials.size())}; build(finest, 0); host = HostSurface(finest, hostParts); }
    const GrowthContext context{build ? &host : nullptr, film, spec.seed, form};
    std::vector<GrowthLevel> levels;
    const auto add = [&](const auto& plan, const std::string& names) {
        // Several kinds share the settings that are written once
        const auto kinds = split_names(names); const auto written = settings;
        for (std::size_t i = 0; i < kinds.size(); ++i) {
            auto copy = written; GrowthLevel level;
            if (!plan(kinds[i], context, i == 0U ? settings : copy, out, level, error)) return false;
            levels.push_back(std::move(level));
        }
        return true;
    };
    const auto take = [&](const char* key) { std::string v; if (const auto it = settings.find(key); it != settings.end()) { v = it->second; settings.erase(it); } return v == "none" ? std::string{} : v; };
    if (form == "fungus" ? !add(plan_fungus, name) : !add(plan_fungus, take("fungus"))) return false;
    if (form == "moss" ? !add(plan_moss, name) : !add(plan_moss, take("moss"))) return false;
    if (form == "lichen" ? !add(plan_lichen, name) : !add(plan_lichen, take("lichen"))) return false;
    for (int l = 0; l < 4; ++l) {
        Builder b{out.materials.size()};
        if (build) build(b, l);
        for (const GrowthLevel& level : levels) level(b, l);
        out.levels.push_back(b.take());
    }
    out.autumn.still = form != "moss" && form != "fungus";
    return true;
}

} // namespace dve::vegetation
