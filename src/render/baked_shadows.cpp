#include "dve/render/baked_shadows.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <numeric>
#include <thread>

namespace dve::render {
namespace {
constexpr float kPi = 3.14159265F, kFacing = 0.2F; // a surface is entered under each axis that has this share of its normal
constexpr std::uint32_t kPoints = 4U;
Float3 sum(Float3 a, Float3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Float3 minus(Float3 a, Float3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Float3 times(Float3 a, float s) noexcept { return {a.x * s, a.y * s, a.z * s}; }
float dotted(Float3 a, Float3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
Float3 crossed(Float3 a, Float3 b) noexcept { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float length_of(Float3 a) noexcept { return std::sqrt(dotted(a, a)); }
Float3 unit_of(Float3 a) noexcept { const float l = length_of(a); return l > 1.0e-20F ? times(a, 1.0F / l) : Float3{0, 1, 0}; }
Float3 placed(const std::array<float, 12>& m, Float3 p) noexcept { return {m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7], m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11]}; }
std::uint32_t stirred(std::uint32_t h) noexcept { h ^= h >> 16U; h *= 0x85EBCA6BU; h ^= h >> 13U; h *= 0xC2B2AE35U; return h ^ (h >> 16U); }
struct Place { std::int32_t x{}, y{}, z{}; std::uint32_t face{}; };
std::uint32_t slot_of(const Place& p) noexcept { return stirred(static_cast<std::uint32_t>(p.x) * 73856093U ^ static_cast<std::uint32_t>(p.y) * 19349663U ^ static_cast<std::uint32_t>(p.z) * 83492791U ^ p.face * 0x9E3779B9U); }
std::uint32_t mark_of(const Place& p) noexcept { return stirred(static_cast<std::uint32_t>(p.x) * 0x8DA6B343U + static_cast<std::uint32_t>(p.y) * 0xD8163841U + static_cast<std::uint32_t>(p.z) * 0xCB1AB31FU + p.face * 0x165667B1U) | 1U; }
std::uint32_t face_of(Float3 n, std::uint32_t axis) noexcept { const float v = axis == 0U ? n.x : axis == 1U ? n.y : n.z; return 2U * axis + (v < 0.0F ? 1U : 0U); }
float share_of(Float3 n, std::uint32_t axis) noexcept { const float v = axis == 0U ? n.x : axis == 1U ? n.y : n.z; return v * v; }
std::uint32_t packed(const std::array<float, 4>& v) noexcept { std::uint32_t r = 0U; for (std::size_t i = 0; i < 4U; ++i) r |= static_cast<std::uint32_t>(std::lround(std::clamp(v[i], 0.0F, 1.0F) * 255.0F)) << (8U * i); return r; }
std::array<float, 4> opened(std::uint32_t v) noexcept { return {static_cast<float>(v & 255U) / 255.0F, static_cast<float>(v >> 8U & 255U) / 255.0F, static_cast<float>(v >> 16U & 255U) / 255.0F, static_cast<float>(v >> 24U) / 255.0F}; }
std::uint64_t mix(std::uint64_t h, std::uint64_t v) noexcept { h ^= v + 0x9E3779B97F4A7C15ULL + (h << 6U) + (h >> 2U); return h * 0xFF51AFD7ED558CCDULL; }

// While baking: cells, each with a few places on the surface inside it
struct Spot { Float3 place{}, normal{}; };
struct Cell { Place where{}; std::uint32_t seen{}; bool thin{}; std::array<Spot, kPoints> spots{}; };
class Cells {
public:
    explicit Cells(std::size_t expected) { std::size_t n = 1024U; while (n < expected * 2U) n *= 2U; slots_.assign(n, 0U); list.reserve(expected); }
    Cell& at(const Place& p) {
        std::size_t i = slot_of(p) & (slots_.size() - 1U);
        while (slots_[i] != 0U) { Cell& c = list[slots_[i] - 1U]; if (c.where.x == p.x && c.where.y == p.y && c.where.z == p.z && c.where.face == p.face) return c; i = (i + 1U) & (slots_.size() - 1U); }
        list.push_back({p}); slots_[i] = static_cast<std::uint32_t>(list.size());
        if (list.size() * 2U > slots_.size()) grow();
        return list.back();
    }
    [[nodiscard]] std::uint32_t find(const Place& p) const noexcept { // 0: none, otherwise 1 + its number
        std::size_t i = slot_of(p) & (slots_.size() - 1U);
        for (; slots_[i] != 0U; i = (i + 1U) & (slots_.size() - 1U)) { const Place& c = list[slots_[i] - 1U].where; if (c.x == p.x && c.y == p.y && c.z == p.z && c.face == p.face) return slots_[i]; }
        return 0U;
    }
    std::vector<Cell> list;
private:
    void grow() { slots_.assign(slots_.size() * 2U, 0U); for (std::size_t k = 0; k < list.size(); ++k) { std::size_t i = slot_of(list[k].where) & (slots_.size() - 1U); while (slots_[i] != 0U) i = (i + 1U) & (slots_.size() - 1U); slots_[i] = static_cast<std::uint32_t>(k + 1U); } }
    std::vector<std::uint32_t> slots_;
};
template <class Work> void everywhere(std::size_t count, const Work& work) { // most threads, so that a game beside it keeps some
    const std::size_t lanes = std::clamp<std::size_t>(std::thread::hardware_concurrency(), 2U, 34U) - 1U; std::atomic<std::size_t> next{0U}; std::vector<std::jthread> threads;
    const auto run = [&] { for (;;) { const std::size_t from = next.fetch_add(256U); if (from >= count) return; for (std::size_t i = from, to = std::min(count, from + 256U); i < to; ++i) work(i); } };
    for (std::size_t t = 1; t < lanes; ++t) threads.emplace_back(run);
    run();
}
void frame_of(Float3 n, Float3& u, Float3& v) noexcept { const float s = n.z < 0.0F ? -1.0F : 1.0F, a = -1.0F / (s + n.z), b = n.x * n.y * a; u = {1.0F + s * n.x * n.x * a, s * b, -s * n.x}; v = {b, s + n.y * n.y * a, -n.y}; }
std::array<float, 2> on_disc(std::uint32_t i, std::uint32_t n) noexcept { const float r = std::sqrt((static_cast<float>(i) + 0.5F) / static_cast<float>(n)), a = 2.39996323F * static_cast<float>(i); return {r * std::cos(a), r * std::sin(a)}; }

struct Light { std::uint32_t channel; bool far; Float3 at; float size; };
// Share of a light that reaches a few places on a surface. The same rays everywhere, so that edges are smooth, not grainy.
template <class Spots> float reaches(const ShadowTriangles& scene, const Light& light, const Spots& spots, std::uint32_t count, bool thin, std::uint32_t rays, float off) {
    std::uint32_t open = 0U, asked = 0U;
    std::uint32_t stride = 7U; while (std::gcd(stride, rays) != 1U) ++stride; // a stride sharing a factor would revisit the same disc points
    for (std::uint32_t i = 0; i < rays; ++i) {
        const std::uint32_t r = i * stride % rays; const Spot& s = spots[i % count]; Float3 way = light.far ? light.at : minus(light.at, s.place); const float away = light.far ? 1.0F : std::max(length_of(way), 1.0e-4F); way = times(way, 1.0F / away);
        Float3 u, v; frame_of(way, u, v); const auto d = on_disc(r, rays); const float wide = light.far ? light.size : light.size / away;
        const Float3 to = unit_of(sum(way, sum(times(u, d[0] * wide), times(v, d[1] * wide)))); float facing = dotted(s.normal, to);
        ++asked; if (!thin && facing <= 0.0F) { ++open; } // shaded as such already
        else if (!scene.blocked(sum(s.place, times(s.normal, facing < 0.0F ? -off : off)), to, light.far ? 1.0e6F : away * 0.999F - off)) ++open;
        if (asked == std::min(rays, 6U) && (open == 0U || open == asked)) break; // all alike
    }
    return static_cast<float>(open) / static_cast<float>(asked);
}
} // namespace

bool BakedShadowSettings::validate() const noexcept { return cellMeters >= 0.002F && cellMeters <= 100.0F && rays >= 1U && rays <= 1024U && skyRays <= 1024U && skyMeters > 0.0F && skyMeters <= 1.0e4F && mostCells >= 1000U && mostCells <= 32'000'000U; }

std::uint64_t baked_shadow_key(const std::vector<ShadowThing>& things, const BakedShadowLights& l, const BakedShadowSettings& s) noexcept {
    std::uint64_t all = 0U, key = 3U; const auto add = [](std::uint64_t h, float v) { return mix(h, std::bit_cast<std::uint32_t>(v + 0.0F)); };
    for (const auto& t : things) if (t.still && t.shape) { std::uint64_t h = mix(t.shape->stamp, (t.receives ? 1U : 0U) | (t.casts ? 2U : 0U)); for (const float v : t.toWorld) h = add(h, v); all += h; } // in whatever order
    key = mix(key, all); key = mix(key, (l.sun ? 1U : 0U) | (l.lamp ? 2U : 0U) | (l.black ? 4U : 0U));
    if (l.sun) for (const float v : {l.sunDirection.x, l.sunDirection.y, l.sunDirection.z, l.sunSpread}) key = add(key, v);
    if (l.lamp) for (const float v : {l.lampPlace.x, l.lampPlace.y, l.lampPlace.z, l.lampRadius}) key = add(key, v);
    if (l.black) for (const float v : {l.blackPlace.x, l.blackPlace.y, l.blackPlace.z, l.blackRadius}) key = add(key, v);
    key = add(add(key, s.cellMeters), s.skyMeters); return mix(mix(mix(key, s.rays), s.skyRays), s.mostCells);
}

BakedShadows bake_shadows(const std::vector<ShadowThing>& things, const BakedShadowLights& l, const BakedShadowSettings& settings, const std::atomic<bool>* stop) {
    BakedShadows out; if (!settings.validate()) return out;
    const auto stopped = [&] { return stop != nullptr && stop->load(std::memory_order_relaxed); };
    std::vector<ShadowThing> casting, painted; for (const auto& t : things) if (t.still && t.shape != nullptr && !t.shape->nodes.empty()) { if (t.casts) casting.push_back(t); if (t.receives) painted.push_back(t); }
    if (painted.empty()) return out;
    const ShadowTriangles scene(casting), all([&] { auto both = casting; both.insert(both.end(), painted.begin(), painted.end()); return both; }());
    const auto corners = [](const ShadowThing& t, std::size_t i, Float3& a, Float3& b, Float3& c) { const auto& s = *t.shape; a = placed(t.toWorld, s.corners[s.indices[3U * i]]); b = placed(t.toWorld, s.corners[s.indices[3U * i + 1U]]); c = placed(t.toWorld, s.corners[s.indices[3U * i + 2U]]); };
    double area = 0.0; for (const auto& t : painted) for (std::size_t i = 0; i < t.shape->triangles(); ++i) { Float3 a, b, c; corners(t, i, a, b, c); area += 0.5 * length_of(crossed(minus(b, a), minus(c, a))); }
    // A square cell of a flat face takes one, a slanted one up to three; 1.6 is what mixed scenes need
    float cell = settings.cellMeters; if (area * 1.6 / (static_cast<double>(cell) * cell) > settings.mostCells) cell = static_cast<float>(std::sqrt(area * 1.6 / settings.mostCells));
    Cells cells(static_cast<std::size_t>(std::min(area * 1.6 / (static_cast<double>(cell) * cell), static_cast<double>(settings.mostCells))) + 64U);
    std::uint32_t dice = 1U;
    for (const auto& t : painted) {
        if (stopped()) continue;
        for (std::size_t i = 0; i < t.shape->triangles(); ++i) {
            Float3 a, b, c; corners(t, i, a, b, c); const Float3 u = minus(b, a), v = minus(c, a), cross = crossed(u, v); if (!(length_of(cross) > 1.0e-16F)) continue;
            const Float3 n = unit_of(cross); const float longest = std::max({length_of(u), length_of(v), length_of(minus(c, b))}); const auto parts = static_cast<std::uint32_t>(std::clamp(std::ceil(longest / (0.45F * cell)), 1.0F, 20000.0F));
            const auto point = [&](float x, float y) {
                const Float3 p = sum(a, sum(times(u, x), times(v, y)));
                for (std::uint32_t axis = 0; axis < 3U; ++axis) if (share_of(n, axis) >= kFacing) {
                    Cell& e = cells.at({static_cast<std::int32_t>(std::floor(p.x / cell)), static_cast<std::int32_t>(std::floor(p.y / cell)), static_cast<std::int32_t>(std::floor(p.z / cell)), face_of(n, axis)});
                    dice = dice * 1664525U + 1013904223U; const std::uint32_t k = e.seen < kPoints ? e.seen : (dice >> 8U) % (e.seen + 1U); ++e.seen; e.thin = t.shape->thin; if (k < kPoints) e.spots[k] = {p, n};
                }
            };
            for (std::uint32_t y = 0; y < parts; ++y) for (std::uint32_t x = 0; x + y < parts; ++x) {
                const float s = 1.0F / static_cast<float>(parts); point((static_cast<float>(x) + 0.3333F) * s, (static_cast<float>(y) + 0.3333F) * s);
                if (x + y + 1U < parts) point((static_cast<float>(x) + 0.6667F) * s, (static_cast<float>(y) + 0.6667F) * s);
            }
        }
    }
    if (stopped()) return out;
    std::vector<Light> lights; if (l.sun) lights.push_back({1U, true, unit_of(l.sunDirection), std::max(l.sunSpread, 0.0F)}); if (l.lamp) lights.push_back({2U, false, l.lampPlace, std::max(l.lampRadius, 0.0F)}); if (l.black) lights.push_back({3U, false, l.blackPlace, std::max(l.blackRadius, 0.0F)});
    const float off = std::clamp(0.03F * cell, 0.0005F, 0.004F); const Float3 room = minus(all.high, all.low); const float across = length_of(room);
    std::vector<std::array<float, 4>> light(cells.list.size()); std::vector<std::uint8_t> kept(cells.list.size());
    everywhere(cells.list.size(), [&](std::size_t i) {
        if (stopped()) return;
        Cell& c = cells.list[i]; std::uint32_t count = 0U;
        for (std::uint32_t k = 0; k < std::min(c.seen, kPoints); ++k) { ShadowHit hit; const Spot s = c.spots[k]; if (scene.first(sum(s.place, times(s.normal, off)), s.normal, across, hit) && hit.inside) continue; c.spots[count++] = s; } // the rest lies inside of something
        if (count == 0U) return;
        kept[i] = 1U; auto& v = light[i]; v = {1.0F, 1.0F, 1.0F, 1.0F}; for (const Light& a : lights) v[a.channel] = reaches(scene, a, c.spots, count, c.thin, settings.rays, off);
        if (settings.skyRays > 0U) {
            float open = 0.0F; std::uint32_t stride = 5U; while (std::gcd(stride, settings.skyRays) != 1U) ++stride;
            for (std::uint32_t r = 0; r < settings.skyRays; ++r) {
                const Spot& s = c.spots[r % count]; Float3 x, y; frame_of(s.normal, x, y); const auto d = on_disc(r * stride % settings.skyRays, settings.skyRays); const float up = std::sqrt(std::max(0.0F, 1.0F - d[0] * d[0] - d[1] * d[1]));
                ShadowHit hit; const bool wall = scene.first(sum(s.place, times(s.normal, off)), sum(times(s.normal, up), sum(times(x, d[0]), times(y, d[1]))), settings.skyMeters, hit); const float near = wall ? 1.0F - hit.distance / settings.skyMeters : 0.0F; open += 1.0F - near * near;
            }
            v[0] = open / static_cast<float>(settings.skyRays);
        }
    });
    if (stopped()) return out;
    // Corners are evened out with the cells beside them: too few rays would show as patches
    std::vector<float> even(cells.list.size());
    if (settings.skyRays > 0U) for (int round = 0; round < 2; ++round) {
        everywhere(cells.list.size(), [&](std::size_t i) {
            if (kept[i] == 0U) return;
            const Place p = cells.list[i].where; float total = 4.0F * light[i][0], weight = 4.0F;
            for (std::int32_t z = -1; z <= 1; ++z) for (std::int32_t y = -1; y <= 1; ++y) for (std::int32_t x = -1; x <= 1; ++x) if (x != 0 || y != 0 || z != 0) if (const std::uint32_t k = cells.find({p.x + x, p.y + y, p.z + z, p.face}); k != 0U && kept[k - 1U] != 0U) { total += light[k - 1U][0]; weight += 1.0F; }
            even[i] = total / weight;
        });
        for (std::size_t i = 0; i < even.size(); ++i) light[i][0] = even[i];
    }
    std::size_t size = 1024U; const auto used = static_cast<std::size_t>(std::count(kept.begin(), kept.end(), std::uint8_t{1U})); while (size < used * 2U) size *= 2U;
    for (bool fits = false; !fits; size *= 2U) {
        out.table.assign(size, {0U, 0U}); fits = true; out.cells = 0U;
        for (std::size_t i = 0; i < light.size() && fits; ++i) if (kept[i] != 0U) {
            const Place& p = cells.list[i].where; std::size_t at = slot_of(p) & (size - 1U), steps = 0U; while (out.table[at][0] != 0U && steps < BakedShadows::kLongestSearch) { at = (at + 1U) & (size - 1U); ++steps; }
            if (steps >= BakedShadows::kLongestSearch) { fits = false; break; }
            out.table[at] = {mark_of(p), packed(light[i])}; ++out.cells;
        }
    }
    // The air
    const auto steps = [&](float wide, float most) { return static_cast<std::uint32_t>(std::clamp(std::ceil(wide / std::max(4.0F * cell, 0.25F)) + 1.0F, 2.0F, most)); };
    out.cell = cell; out.air = {steps(room.x, 64.0F), steps(room.y, 32.0F), steps(room.z, 64.0F)}; out.airOrigin = all.low; out.airStep = {std::max(room.x, 0.01F) / static_cast<float>(out.air[0] - 1U), std::max(room.y, 0.01F) / static_cast<float>(out.air[1] - 1U), std::max(room.z, 0.01F) / static_cast<float>(out.air[2] - 1U)};
    const std::size_t points = static_cast<std::size_t>(out.air[0]) * out.air[1] * out.air[2]; std::vector<std::array<float, 4>> open(points); std::vector<std::uint8_t> good(points);
    everywhere(points, [&](std::size_t i) {
        if (stopped()) return;
        const std::size_t x = i % out.air[0], y = i / out.air[0] % out.air[1], z = i / out.air[0] / out.air[1]; const Float3 p{out.airOrigin.x + out.airStep.x * static_cast<float>(x), out.airOrigin.y + out.airStep.y * static_cast<float>(y), out.airOrigin.z + out.airStep.z * static_cast<float>(z)};
        std::uint32_t inside = 0U; for (std::uint32_t r = 0; r < 12U; ++r) { const float up = 1.0F - 2.0F * (static_cast<float>(r) + 0.5F) / 12.0F, w = std::sqrt(1.0F - up * up), a = 2.39996323F * static_cast<float>(r); ShadowHit hit; if (scene.first(p, {w * std::cos(a), up, w * std::sin(a)}, across, hit) && hit.inside) ++inside; }
        open[i] = {1.0F, 1.0F, 1.0F, 1.0F}; good[i] = inside < 4U ? 1U : 0U; const std::array<Spot, 1> spot{Spot{p, {0, 1, 0}}}; for (const Light& a : lights) open[i][a.channel] = reaches(scene, a, spot, 1U, true, 8U, 0.0F);
    });
    if (stopped()) return {};
    // Points inside of things or under the ground take what is beside them
    for (int round = 0; round < 6; ++round) {
        auto next = good; auto value = open; bool changed = false; const std::array<std::ptrdiff_t, 3> stride{1, static_cast<std::ptrdiff_t>(out.air[0]), static_cast<std::ptrdiff_t>(out.air[0]) * out.air[1]};
        for (std::size_t i = 0; i < points; ++i) if (good[i] == 0U) {
            const std::array<std::size_t, 3> at{i % out.air[0], i / out.air[0] % out.air[1], i / out.air[0] / out.air[1]}; std::array<float, 4> s{}; float n = 0.0F;
            for (std::size_t k = 0; k < 3U; ++k) for (const int d : {-1, 1}) if (d < 0 ? at[k] > 0U : at[k] + 1U < out.air[k]) { const auto j = static_cast<std::size_t>(static_cast<std::ptrdiff_t>(i) + d * stride[k]); if (good[j] != 0U) { for (std::size_t c = 0; c < 4U; ++c) s[c] += open[j][c]; n += 1.0F; } }
            if (n > 0.0F) { for (std::size_t c = 0; c < 4U; ++c) value[i][c] = s[c] / n; next[i] = 1U; changed = true; }
        }
        good = std::move(next); open = std::move(value); if (!changed) break;
    }
    out.airLight.resize(points); for (std::size_t i = 0; i < points; ++i) out.airLight[i] = packed(open[i]);
    out.key = baked_shadow_key(things, l, settings); return out;
}

std::array<float, 4> BakedShadows::at(Float3 p, Float3 n, bool* onSurface) const noexcept {
    if (onSurface != nullptr) *onSurface = false;
    std::array<float, 4> total{}; float weight = 0.0F; if (table.empty()) return {1.0F, 1.0F, 1.0F, 1.0F};
    const Float3 q{p.x / cell - 0.5F, p.y / cell - 0.5F, p.z / cell - 0.5F}, low{std::floor(q.x), std::floor(q.y), std::floor(q.z)}, f = minus(q, low);
    for (std::uint32_t axis = 0; axis < 3U; ++axis) {
        const float share = share_of(n, axis); if (share < kFacing + 0.05F) continue;
        for (std::uint32_t c = 0; c < 8U; ++c) {
            const Place where{static_cast<std::int32_t>(low.x) + static_cast<std::int32_t>(c & 1U), static_cast<std::int32_t>(low.y) + static_cast<std::int32_t>(c >> 1U & 1U), static_cast<std::int32_t>(low.z) + static_cast<std::int32_t>(c >> 2U), face_of(n, axis)};
            const float w = share * ((c & 1U) != 0U ? f.x : 1.0F - f.x) * ((c & 2U) != 0U ? f.y : 1.0F - f.y) * ((c & 4U) != 0U ? f.z : 1.0F - f.z); if (w <= 0.0F) continue;
            const std::uint32_t mark = mark_of(where); std::size_t i = slot_of(where) & (table.size() - 1U);
            for (std::uint32_t k = 0; k <= kLongestSearch && table[i][0] != 0U; ++k, i = (i + 1U) & (table.size() - 1U)) if (table[i][0] == mark) { const auto v = opened(table[i][1]); for (std::size_t e = 0; e < 4U; ++e) total[e] += w * v[e]; weight += w; break; }
        }
    }
    if (weight > 0.02F) { if (onSurface != nullptr) *onSurface = true; for (float& v : total) v /= weight; return total; }
    if (airLight.empty()) return {1.0F, 1.0F, 1.0F, 1.0F};
    const std::array<float, 3> g{(p.x - airOrigin.x) / airStep.x, (p.y - airOrigin.y) / airStep.y, (p.z - airOrigin.z) / airStep.z}; std::array<std::uint32_t, 3> base{}; std::array<float, 3> r{};
    for (std::size_t k = 0; k < 3U; ++k) { if (g[k] < -1.0F || g[k] > static_cast<float>(air[k])) return {1.0F, 1.0F, 1.0F, 1.0F}; const float v = std::clamp(g[k], 0.0F, static_cast<float>(air[k] - 1U)); base[k] = std::min(static_cast<std::uint32_t>(v), air[k] - 2U); r[k] = v - static_cast<float>(base[k]); }
    total = {};
    for (std::uint32_t c = 0; c < 8U; ++c) { const float w = ((c & 1U) != 0U ? r[0] : 1.0F - r[0]) * ((c & 2U) != 0U ? r[1] : 1.0F - r[1]) * ((c & 4U) != 0U ? r[2] : 1.0F - r[2]); const auto v = opened(airLight[((base[2] + (c >> 2U)) * air[1] + base[1] + (c >> 1U & 1U)) * air[0] + base[0] + (c & 1U)]); for (std::size_t e = 0; e < 4U; ++e) total[e] += w * v[e]; }
    return total;
}

namespace {
constexpr std::array<char, 8> kMagic{'D', 'V', 'E', 'B', 'S', 'H', '0', '1'};
struct Header { std::array<char, 8> magic; std::uint64_t key, table, check; float cell; std::uint32_t cells; std::array<std::uint32_t, 3> air; std::array<float, 6> grid; std::uint32_t spare; };
static_assert(sizeof(Header) == 80U);
template <class T> std::uint64_t sum_of(const std::vector<T>& v, std::uint64_t h) noexcept { const auto* w = reinterpret_cast<const std::uint32_t*>(v.data()); for (std::size_t i = 0; i < v.size() * sizeof(T) / 4U; ++i) h = (h ^ w[i]) * 0x100000001B3ULL; return h; }
}
bool BakedShadows::save(const std::filesystem::path& path, std::string* error) const {
    std::error_code ignored; if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ignored);
    const Header h{kMagic, key, table.size(), sum_of(airLight, sum_of(table, 0xCBF29CE484222325ULL)), cell, cells, air, {airOrigin.x, airOrigin.y, airOrigin.z, airStep.x, airStep.y, airStep.z}, 0U};
    auto part = path; part += ".part"; bool good = false; // whole or not at all
    { std::ofstream f(part, std::ios::binary | std::ios::trunc); f.write(reinterpret_cast<const char*>(&h), sizeof h); f.write(reinterpret_cast<const char*>(table.data()), static_cast<std::streamsize>(table.size() * sizeof table[0])); f.write(reinterpret_cast<const char*>(airLight.data()), static_cast<std::streamsize>(airLight.size() * 4U)); f.flush(); good = f.good(); }
    std::error_code failed; if (good) std::filesystem::rename(part, path, failed);
    if (!good || failed) { std::filesystem::remove(part, ignored); if (error != nullptr) *error = "could not write " + path.string(); return false; }
    return true;
}
bool BakedShadows::load(const std::filesystem::path& path, std::uint64_t wantedKey) {
    std::ifstream f(path, std::ios::binary); Header h{}; if (!f.read(reinterpret_cast<char*>(&h), sizeof h) || h.magic != kMagic || h.key != wantedKey) return false;
    if (h.table < 1024U || h.table > (1ULL << 28U) || !std::has_single_bit(h.table) || !(h.cell > 0.0F)) return false;
    for (const auto a : h.air) if (a < 2U || a > 256U) return false;
    for (std::size_t k = 0; k < 3U; ++k) if (!std::isfinite(h.grid[k]) || !(h.grid[3U + k] > 0.0F) || !std::isfinite(h.grid[3U + k])) return false;
    BakedShadows b; b.table.resize(h.table); b.airLight.resize(static_cast<std::size_t>(h.air[0]) * h.air[1] * h.air[2]);
    if (!f.read(reinterpret_cast<char*>(b.table.data()), static_cast<std::streamsize>(b.table.size() * sizeof b.table[0])) || !f.read(reinterpret_cast<char*>(b.airLight.data()), static_cast<std::streamsize>(b.airLight.size() * 4U))) return false;
    if (sum_of(b.airLight, sum_of(b.table, 0xCBF29CE484222325ULL)) != h.check) return false;
    b.key = h.key; b.cell = h.cell; b.cells = h.cells; b.air = h.air; b.airOrigin = {h.grid[0], h.grid[1], h.grid[2]}; b.airStep = {h.grid[3], h.grid[4], h.grid[5]}; *this = std::move(b); return true;
}

} // namespace dve::render
