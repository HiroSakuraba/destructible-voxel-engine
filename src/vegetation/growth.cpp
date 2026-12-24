// Dead stumps, logs, twigs and stones, and what grows on them (fungus.cpp, moss_lichen.cpp).
#include <atomic>
#include <memory>
#include <thread>

#include "plant_builder.hpp"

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

PlantMaterial paint_material(std::uint32_t size, float occlusionReach, const std::function<SurfaceTexel(float, float)>& paint) {
    const std::size_t n = size; std::vector<SurfaceTexel> texels(n * n);
    const auto rows = [&](const std::function<void(std::size_t)>& row) {
        std::atomic<std::size_t> next{0}; const auto work = [&] { for (std::size_t y = next++; y < n; y = next++) row(y); };
        std::vector<std::jthread> workers; for (int i = 0; i < 3; ++i) workers.emplace_back(work);
        work();
    };
    const float side = static_cast<float>(size);
    rows([&](std::size_t y) { for (std::size_t x = 0; x < n; ++x) texels[y * n + x] = paint((static_cast<float>(x) + 0.5F) / side, (static_cast<float>(y) + 0.5F) / side); });
    PlantMaterial m; m.leaf = true; m.ages = false; m.wax = 0.0F;
    for (PlantMap* map : {&m.baseColor, &m.normal, &m.mask}) { map->width = map->height = size; map->texels.resize(n * n * 4U); map->format = map == &m.baseColor ? PlantMapFormat::Rgba8Srgb : PlantMapFormat::Rgba8; }
    const auto reach = std::max<std::size_t>(1U, static_cast<std::size_t>(occlusionReach * side));
    rows([&](std::size_t y) {
        for (std::size_t x = 0; x < n; ++x) {
            const auto h = [&](std::size_t a, std::size_t b) { return texels[(b % n) * n + a % n].height; };
            const SurfaceTexel& t = texels[y * n + x]; const std::size_t i = (y * n + x) * 4U;
            const Float3 normal = unit3({-(h(x + 1U, y) - h(x + n - 1U, y)) * 0.5F * side, (h(x, y + 1U) - h(x, y + n - 1U)) * 0.5F * side, 1.0F});
            // Light reaches a hollow only past what stands around it
            float shut = 0.0F;
            for (std::size_t k = 1U; k <= 2U; ++k) for (const auto& [dx, dy] : {std::pair{0U, 1U}, {1U, 0U}, {1U, 1U}}) {
                const std::size_t a = dx * reach * k, b = dy * reach * k; const float away = static_cast<float>(reach * k) / side;
                for (const float o : {h(x + a, y + b), h(x + n - a % n, y + n - b % n)}) shut += std::clamp((o - t.height) / away, 0.0F, 1.5F);
            }
            const auto put = [&](PlantMap& map, Float3 v, float w, bool srgb) {
                const std::array<float, 4> c{v.x, v.y, v.z, w};
                for (std::size_t k = 0; k < 4U; ++k) map.texels[i + k] = static_cast<std::uint8_t>(byte_of(srgb && k < 3U ? linear_to_srgb(std::clamp(c[k], 0.0F, 1.0F)) : c[k]));
            };
            put(m.baseColor, t.color, t.alpha, true); put(m.normal, normal * 0.5F + Float3{0.5F, 0.5F, 0.5F}, 1.0F, false);
            put(m.mask, {t.roughness, t.occlusion / (1.0F + 0.35F * shut), 1.0F}, 0.5F, false);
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
enum : std::uint32_t { kSide, kCut };

// ---- Bark ----------------------------------------------------------------------------------------------------------
struct BarkKind { const char* name; int across, along; float depth, wax; std::uint32_t ridge, furrow, tint, wood, core; char form; };
constexpr std::array<BarkKind, 7> kBarks{{
    {"oak", 9, 3, 0.042F, 0, 0x6E6153, 0x231C16, 0x7D7768, 0xA98B62, 0x5C4128, 'f'},
    {"birch", 5, 14, 0.006F, 0.15F, 0xD8D3C6, 0x37302A, 0xB9A58E, 0xC4A878, 0x7A5836, 'b'},
    {"beech", 5, 5, 0.006F, 0, 0x8A8678, 0x55524A, 0x9C988A, 0xBE9F74, 0x77573A, 's'},
    {"pine", 5, 4, 0.034F, 0, 0x8E5A3C, 0x2E1B13, 0xA5704E, 0xC49A60, 0x6E4524, 'p'},
    {"maple", 7, 3, 0.026F, 0, 0x706960, 0x2B2723, 0x86806F, 0xBD9E73, 0x6A4C31, 'f'},
    {"rotten", 7, 3, 0.036F, 0, 0x4A3B2E, 0x17110D, 0x5C4632, 0x6B4A2E, 0x24180F, 'f'},
    {"driftwood", 16, 2, 0.012F, 0, 0x8D877C, 0x4B463F, 0xA7A196, 0xA09784, 0x6B6355, 'w'}}};
// Height of the bark, 0 in the furrows to 1, over a square that repeats
float bark_height(const BarkKind& k, float u, float v, std::uint32_t salt) {
    if (k.form == 'b' || k.form == 's') return 0.35F + 0.45F * tile_clouds(u, v, k.across, k.along, salt) + 0.20F * tile_noise(u * 260.0F, v * 38.0F, 260, 38, salt + 2U);
    const float bend = 0.10F * (tile_noise(u * 4.0F, v * 5.0F, 4, 5, salt + 3U) - 0.5F) + 0.03F * (tile_noise(u * 16.0F, v * 20.0F, 16, 20, salt + 4U) - 0.5F), lift = 0.08F * (tile_noise(u * 6.0F, v * 6.0F, 6, 6, salt + 5U) - 0.5F);
    if (k.form == 'f') {
        // Long ridges that part and join: furrows run where stretched noise crosses its middle
        const float x = u + 0.35F * bend; const int wide = k.across * 2;
        const auto furrow = [&](int nx, int ny, float open, std::uint32_t s) { return soft(0.0F, open, std::abs(tile_noise(x * static_cast<float>(nx), v * static_cast<float>(ny), nx, ny, s) + 0.45F * tile_noise(x * static_cast<float>(nx * 2), v * static_cast<float>(ny * 3), nx * 2, ny * 3, s + 1U) - 0.725F)); };
        const float deep = furrow(wide, k.along, 0.20F, salt + 9U), small = furrow(wide * 2, k.along * 2, 0.16F, salt + 12U);
        const Cells across = tile_cells(x * static_cast<float>(wide), v * static_cast<float>(wide), wide, wide, salt + 15U, 0.95F); const float crack = across.code < 0.55F ? soft(0.02F, 0.12F, across.second - across.first) : 1.0F;
        const float grain = tile_noise(u * 90.0F, v * 14.0F, 90, 14, salt + 25U), body = tile_clouds(u, v, 20, 9, salt + 20U);
        return deep * (0.50F + 0.22F * small + 0.10F * crack + 0.22F * body) + 0.07F * grain;
    }
    const Cells c = tile_cells((u + bend) * static_cast<float>(k.across), (v + lift) * static_cast<float>(k.along), k.across, k.along, salt + 9U, 0.95F);
    const float plate = soft(0.02F, k.form == 'p' ? 0.22F : 0.42F, c.second - c.first);
    if (k.form == 'w') return 0.35F + 0.65F * tile_clouds(u, v, 24, 2, salt) * (0.6F + 0.4F * plate);
    const float fine = tile_clouds(u, v, 28, 9, salt + 20U), flakes = k.form == 'p' ? tile_noise(u * 40.0F, v * 30.0F, 40, 30, salt + 25U) : tile_noise(u * 60.0F, v * 12.0F, 60, 12, salt + 25U);
    return plate * (0.70F + 0.18F * c.code + 0.30F * (fine - 0.5F)) + 0.08F * flakes;
}
PlantMaterial make_bark(const BarkKind& k, std::uint32_t size, std::uint32_t salt) {
    const Float3 ridge = hex(k.ridge), furrow = hex(k.furrow), tint = hex(k.tint);
    PlantMaterial m = paint_material(size, 0.012F, [&, salt](float u, float v) {
        SurfaceTexel t; const float h = bark_height(k, u, v, salt), grain = k.form == 'b' ? tile_clouds(u, v, 120, 120, salt + 31U) : tile_noise(u * 180.0F, v * 120.0F, 180, 120, salt + 31U), large = tile_clouds(u, v, 4, 4, salt + 33U);
        t.color = mix(furrow, mix(ridge, tint, large), soft(0.12F, 0.62F, h)) * (0.78F + 0.44F * grain); t.height = k.depth * h + 0.0012F * grain; t.roughness = 0.86F;
        if (k.form == 'b') {
            // Dark lenticels lie across, and the skin splits black here and there
            const float y = v * 26.0F; const int row = static_cast<int>(std::floor(y)); const float start = tile_hash(row, 3, 26, 9, salt + 41U), len = 0.04F + 0.22F * tile_hash(row, 5, 26, 9, salt + 42U), x = u - start - std::floor(u - start);
            const float line = x < len ? soft(0.30F, 0.12F, std::abs(y - std::floor(y) - 0.5F) + 0.18F * (tile_noise(u * 60.0F, v * 60.0F, 60, 60, salt + 43U) - 0.5F)) * soft(0.0F, 0.02F, std::min(x, len - x)) : 0.0F;
            const float black = soft(0.66F, 0.74F, tile_clouds(u, v, 3, 5, salt + 45U));
            t.color = mix(t.color, furrow, std::max(0.8F * line, 0.9F * black)); t.height += 0.004F * line + 0.008F * black * tile_noise(u * 40.0F, v * 40.0F, 40, 40, salt + 46U); t.roughness = 0.62F + 0.25F * black;
        }
        return t;
    });
    m.wax = k.wax; m.leaf = false; return m;
}
PlantMaterial make_cut(const BarkKind& k, std::uint32_t size, float rot, std::uint32_t salt) {
    const Float3 wood = hex(k.wood), core = hex(k.core);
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

bool is_growth(const std::string& s) noexcept { return one_of(s, {"fungus:", "moss:", "lichen:", "stump:", "log:", "twig:", "stone:"}); }
std::vector<SpeciesInfo> growths() {
    std::vector<SpeciesInfo> list;
    for (const auto& n : fungus_names()) list.push_back({"fungus:" + n, "fungus"});
    for (const auto& n : moss_names()) list.push_back({"moss:" + n, "moss"});
    for (const auto& n : lichen_names()) list.push_back({"lichen:" + n, "lichen"});
    for (const char* f : {"stump:", "log:", "twig:"}) for (const auto& b : kBarks) list.push_back({std::string(f) + b.name, "dead wood"});
    for (const auto& s : kStones) list.push_back({std::string("stone:") + s.name, "stone"});
    return list;
}

bool grow_growth(const PlantSpec& spec, std::map<std::string, std::string>& settings, PlantAsset& out, std::string* error) {
    const bool film = spec.quality == PlantQuality::Film; const std::string form = spec.species.substr(0U, spec.species.find(':')), name = spec.species.substr(form.size() + 1U);
    const std::uint32_t salt = spec.seed * 131U + 17U;
    std::function<void(Builder&, int)> build; std::size_t hostParts = 0U;
    float map = film ? 2048.0F : 512.0F, length = -1.0F, radius = -1.0F, rot = 0.35F, lumps = 1.0F, sunk = 0.25F;
    if (!take_number(settings, "map", map, 128, 4096, error) || !take_number(settings, "length", length, 0.02F, 30, error) || !take_number(settings, "radius", radius, 0.002F, 5, error) || !take_number(settings, "rot", rot, 0, 1, error) || !take_number(settings, "lumps", lumps, 0, 3, error) || !take_number(settings, "sunk", sunk, 0, 0.9F, error)) return false;
    const auto size = std::bit_floor(static_cast<std::uint32_t>(map));
    // Finer levels first: how many points around and along
    const std::array<float, 4> fine{film ? 1.0F : 0.24F, film ? 0.40F : 0.13F, film ? 0.16F : 0.07F, 0.05F};

    if (form == "stone") {
        const auto kind = std::find_if(kStones.begin(), kStones.end(), [&](const StoneKind& k) { return name == k.name; });
        if (kind == kStones.end()) { set_error(error, "no stone is called '" + name + "'; there are " + names_of(kStones)); return false; }
        const float R = radius > 0.0F ? radius : 0.35F; const StoneKind k = *kind; Rolls roll{salt};
        struct Plane { Float3 n; float h; }; std::vector<Plane> planes;
        for (int i = 0; i < 15; ++i) planes.push_back({unit3({roll(-1, 1), roll(-0.8F, 1), roll(-1, 1)}), roll(0.62F, 0.96F)});
        const Float3 scale{R * (length > 0.0F ? length / R * 0.5F : roll(1.0F, 1.35F)), R * k.flat * roll(0.85F, 1.15F), R * roll(0.8F, 1.05F)};
        const auto shape = [=](Float3 d) {
            float r = 1.0F; for (const Plane& p : planes) { const float c = dot3(d, p.n); if (c > 0.05F) { const float cut = p.h / c; r = cut < r ? std::lerp(r, cut, k.sharp * 0.9F) : r; } }
            r *= 1.0F + lumps * (0.24F * (clouds3(d * 1.6F, salt + 3U) - 0.5F) + 0.07F * (clouds3(d * 6.0F, salt + 6U) - 0.5F));
            if (k.layers > 0.0F) { const float y = d.y * r * 9.0F + 1.6F * noise3(d * 2.0F, salt + 8U), f = y - std::floor(y); r *= 1.0F + 0.05F * k.layers * (soft(0.0F, 0.75F, f) - soft(0.8F, 1.0F, f)); }
            const Float3 p{d.x * r * scale.x, d.y * r * scale.y, d.z * r * scale.z};
            const float detail = 0.010F * R * (clouds3(p * (14.0F / R), salt + 11U) - 0.5F) + 0.0025F * R * (noise3(p * (90.0F / R), salt + 13U) - 0.5F);
            return p + d * detail + Float3{0.0F, scale.y * (1.0F - 2.0F * sunk), 0.0F};
        };
        out.materials.push_back(make_stone(k, size, salt)); hostParts = 1U; const float tiles = std::max(1.0F, std::round(R / 0.22F));
        build = [=](Builder& b, int level) {
            const int n = std::max(3, static_cast<int>(110.0F * fine[static_cast<std::size_t>(level)]));
            for (int side = 0; side < 6; ++side) {
                const auto way = [side](float u, float v) { const float a = std::tan((u - 0.5F) * 1.5707963F), c = std::tan((v - 0.5F) * 1.5707963F); switch (side) { case 0: return unit3({1, c, -a}); case 1: return unit3({-1, c, a}); case 2: return unit3({a, 1, -c}); case 3: return unit3({a, -1, c}); case 4: return unit3({a, c, 1}); default: return unit3({-a, c, -1}); } };
                b.sheet(kSide, n, n, 0U, [&](float u, float v) { return shape(way(u, v)); }, [&](float u, float v) { const Float3 p = shape(way(u, v)); const float s = (0.66F + 0.68F * clouds3(p * (1.3F / R), salt + 61U)) * (0.6F + 0.4F * soft(0.0F, 0.5F * R, p.y)); return pack_color({s, s, s}, 0.0F); }, [&](float u, float v) { return std::array<float, 2>{(u + 0.37F * static_cast<float>(side)) * tiles, v * tiles}; }, true, 0.003F);
            }
        };
    } else if (form == "stump" || form == "log" || form == "twig") {
        const auto kind = std::find_if(kBarks.begin(), kBarks.end(), [&](const BarkKind& k) { return name == k.name; });
        if (kind == kBarks.end()) { set_error(error, "no bark is called '" + name + "'; there are " + names_of(kBarks)); return false; }
        const BarkKind k = *kind; const bool stump = form == "stump", twig = form == "twig"; Rolls roll{salt};
        const float R = radius > 0.0F ? radius : stump ? 0.24F : twig ? 0.013F : 0.15F, L = length > 0.0F ? length : stump ? 0.42F : twig ? 0.42F : 1.6F;
        const float tile = twig ? 0.055F : k.form == 'b' ? kTurn * R : std::max(0.22F, R * 1.5F), around = std::max(1.0F, std::round(kTurn * R / tile)), along = L / tile; const float phase = roll() * kTurn, bow = roll(-1, 1), slant = stump ? roll(0.04F, 0.16F) : 0.04F; const int roots = 4 + static_cast<int>(roll() * 2.99F);
        const auto trunk = [=](float u, float s) { // s 0..1 along
            const float a = kTurn * u, y = s * L; float r = R;
            const Float3 d{std::cos(a), 0.0F, std::sin(a)};
            if (stump) { const float low = std::exp(-y / (0.45F * R)); r *= 1.0F + low * (0.18F + 0.75F * std::pow(0.5F + 0.5F * std::cos(static_cast<float>(roots) * a + phase + 1.2F * std::sin(a + phase)), 2.2F)); }
            else r *= 1.0F - (twig ? 0.35F : 0.10F) * s;
            r *= 1.0F + lumps * 0.28F * (clouds3(Float3{d.x * 1.3F, y / R * 0.45F, d.z * 1.3F}, salt + 3U) - 0.5F);
            const float h = bark_height(k, u * around - std::floor(u * around), s * along - std::floor(s * along), salt);
            r += (h - 0.6F) * k.depth * tile * 0.9F;
            if (stump) return Float3{d.x * r, y + slant * d.x * r * soft(0.5F, 1.0F, s) - 0.02F, d.z * r};
            const float t = s - 0.5F; const float bend = (twig ? 0.10F : 0.03F) * L * bow * (std::sin(5.0F * t) + 0.4F * std::sin(13.0F * t + phase));
            return Float3{t * L, R * (1.0F - 2.0F * sunk * (twig ? 0.0F : 0.5F)) + (twig ? 0.4F : 0.3F) * bend + d.x * r, bend + d.z * r};
        };
        out.materials.push_back(make_bark(k, size, salt)); out.materials.push_back(make_cut(k, std::max(128U, twig ? size / 4U : size), rot, salt + 77U)); hostParts = 2U;
        build = [=](Builder& b, int level) {
            const float f = fine[static_cast<std::size_t>(level)]; const int nu = std::max(8, static_cast<int>((twig ? 60.0F : 300.0F) * f)), nv = std::max(3, static_cast<int>((twig ? 160.0F : 260.0F) * f));
            const auto white = [](float, float) { return pack_color({1, 1, 1}, 0.0F); };
            // Large soft stains hide that the bark repeats; damp and dark towards the ground
            const auto stained = [&](float u, float v) { const Float3 p = trunk(stump ? 1.0F - u : u, v); const float s = (0.62F + 0.72F * clouds3(p * (0.9F / R), salt + 61U)) * (0.55F + 0.45F * soft(-0.1F * R, 0.8F * R, p.y)), warm = 0.12F * (clouds3(p * (1.7F / R), salt + 63U) - 0.5F); return pack_color({s * (1.0F + warm), s, s * (1.0F - warm)}, 0.0F); };
            b.sheet(kSide, nu, nv, 0U, [&](float u, float v) { return trunk(stump ? 1.0F - u : u, v); }, stained, [&](float u, float v) { return std::array<float, 2>{(stump ? 1.0F - u : u) * around, v * along}; }, true, 0.0025F);
            const int rings = std::max(2, static_cast<int>(26.0F * f));
            for (int end = stump ? 1 : 0; end < 2; ++end) {
                Float3 middle{}; for (int i = 0; i < 24; ++i) middle = middle + trunk(static_cast<float>(i) / 24.0F, static_cast<float>(end)) * (1.0F / 24.0F);
                const Float3 out0 = stump ? Float3{0, 1, 0} : Float3{end == 1 ? 1.0F : -1.0F, 0, 0};
                b.sheet(kCut, nu, rings, 0U, [&](float u, float v) {
                    const float q = (end == 1) != stump ? 1.0F - u : u; const Float3 rim = trunk(q, static_cast<float>(end)); const Float3 p = middle + (rim - middle) * v;
                    const float worn = rot * R * (0.30F * soft(0.62F, 0.15F, v + 0.5F * (clouds3(p * (3.0F / R), salt + 21U) - 0.5F)) * (0.6F + 0.8F * clouds3(p * (9.0F / R), salt + 23U)) + 0.05F * (clouds3(p * (14.0F / R), salt + 25U) - 0.5F) * soft(1.0F, 0.9F, v));
                    return p - out0 * worn;
                }, white, [&](float u, float v) { const float q = (end == 1) != stump ? 1.0F - u : u; return std::array<float, 2>{0.5F + 0.485F * v * std::cos(kTurn * q), 0.5F + 0.485F * v * std::sin(kTurn * q)}; });
            }
        };
    } else if (form == "moss" || form == "lichen") {
        // By itself: on a low cushion of earth that nobody sees for moss, on a slab for lichen
        const float R = radius > 0.0F ? radius : 0.14F; Rolls roll{salt}; const float high = (form == "moss" ? 0.22F : 0.05F) * R * lumps;
        out.materials.push_back(form == "moss" ? make_cut(kBarks[5], 256U, 1.0F, salt) : make_stone(kStones[1], size, salt)); hostParts = 1U;
        build = [=](Builder& b, int level) {
            const float f = fine[static_cast<std::size_t>(level)];
            b.sheet(kSide, std::max(8, static_cast<int>(96.0F * f)), std::max(3, static_cast<int>(40.0F * f)), 0U, [&](float u, float v) {
                const float a = -kTurn * u, r = R * v * (1.0F + 0.25F * (noise3({std::cos(a) * 1.5F, 0.0F, std::sin(a) * 1.5F}, salt + 5U) - 0.5F) * v); const Float3 p{std::cos(a) * r, 0.0F, std::sin(a) * r};
                return Float3{p.x, high * (1.0F - v * v) * (0.7F + 0.6F * clouds3(p * (2.2F / R), salt + 7U)) - 0.25F * high * soft(0.9F, 1.0F, v), p.z};
            }, [](float, float) { return pack_color({1, 1, 1}, 0.0F); }, [&](float u, float v) { return std::array<float, 2>{0.5F + 0.45F * v * std::cos(-kTurn * u), 0.5F + 0.45F * v * std::sin(-kTurn * u)}; });
        };
    }

    HostSurface host;
    if (build) { Builder finest{hostParts}; build(finest, 0); host = HostSurface(finest, hostParts); }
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
