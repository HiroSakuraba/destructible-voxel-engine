#pragma once
// Tools that made plants are put together with.
#include <array>
#include <atomic>
#include <cstdlib>
#include <functional>
#include <map>
#include <numbers>
#include <optional>
#include <thread>
#include <vector>

#include "plant_common.hpp"

namespace dve::vegetation {
inline constexpr float kTurn = 2.0F * std::numbers::pi_v<float>;

struct Rolls { std::uint32_t code; float operator()() { return chance(code += 0x9E3779B9U); } float operator()(float a, float b) { return a + (b - a) * (*this)(); } };

struct Frame { Float3 at{}, x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1}; };   // of a blade: x across, y to the tip, z up from the upper side
inline Float3 in(const Frame& f, Float3 p) { return f.at + f.x * p.x + f.y * p.y + f.z * p.z; }
inline Frame facing(Float3 at, Float3 along, Float3 up) {
    Frame f; f.at = at; f.y = unit3(along); f.x = unit3(cross3(f.y, up)); f.z = cross3(f.x, f.y); return f;
}

struct Builder {
    struct Part { std::vector<PlantVertex> vertices; std::vector<std::uint32_t> indices; };
    std::vector<Part> parts;
    explicit Builder(std::size_t count) : parts(count) {}
    PlantLevel take() {
        PlantLevel level;
        for (std::uint32_t m = 0; m < parts.size(); ++m) {
            if (parts[m].indices.empty()) continue;
            const auto base = static_cast<std::uint32_t>(level.vertices.size());
            level.draws.push_back({static_cast<std::uint32_t>(level.indices.size()), static_cast<std::uint32_t>(parts[m].indices.size()), m});
            level.vertices.insert(level.vertices.end(), parts[m].vertices.begin(), parts[m].vertices.end());
            for (const auto i : parts[m].indices) level.indices.push_back(base + i);
        }
        return level;
    }
    // A sheet of (nu+1) x (nv+1) points; normals follow from the points. `open`: place() goes on beyond v 0..1.
    template <class Place, class Color>
    void sheet(std::uint32_t part, int nu, int nv, std::uint32_t phase, const Place& place, const Color& color) { sheet(part, nu, nv, phase, place, color, [](float u, float v) { return std::array<float, 2>{u, v}; }); }
    template <class Place, class Color, class Uv>
    void sheet(std::uint32_t part, int nu, int nv, std::uint32_t phase, const Place& place, const Color& color, const Uv& uv, bool open = false, float e = 0.004F) {
        Part& p = parts[part]; const auto first = static_cast<std::uint32_t>(p.vertices.size());
        const std::size_t across = static_cast<std::size_t>(nu) + 1U; p.vertices.resize(first + across * (static_cast<std::size_t>(nv) + 1U));
        const auto row = [&](int j) { for (int i = 0; i <= nu; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(nu), v = static_cast<float>(j) / static_cast<float>(nv), high = open ? v + e : std::min(v + e, 1.0F), low = open ? v - e : std::max(v - e, 0.0F);
            const Float3 at = place(u, v);
            Float3 n = cross3(place(u + e, v) - place(u - e, v), place(u, high) - place(u, low));
            if (length3(n) < 1.0e-14F) { // a pole
                const float inner = v < 0.5F ? v + 0.02F : v - 0.02F; Float3 sum{};
                for (int k = 0; k < 6; ++k) { const float a = static_cast<float>(k) / 6.0F; const Float3 m = cross3(place(a + 0.02F, inner) - place(a - 0.02F, inner), place(a, inner + 0.01F) - place(a, inner - 0.01F)); if (length3(m) > 0.0F) sum = sum + unit3(m); }
                n = sum;
            }
            const std::array<float, 2> q = uv(u, v);
            p.vertices[first + static_cast<std::size_t>(j) * across + static_cast<std::size_t>(i)] = {at.x, at.y, at.z, pack_normal(unit3(n)), q[0], q[1], color(u, v), 255U | phase << 24U};
        } };
        if (across * static_cast<std::size_t>(nv) > 20000U) { // large ones on several threads
            std::atomic<int> next{0}; const auto work = [&] { for (int j = next++; j <= nv; j = next++) row(j); }; std::vector<std::jthread> workers; for (int i = 0; i < 5; ++i) workers.emplace_back(work); work();
        } else for (int j = 0; j <= nv; ++j) row(j);
        for (int j = 0; j < nv; ++j) for (int i = 0; i < nu; ++i) {
            const std::uint32_t a = first + static_cast<std::uint32_t>(j * (nu + 1) + i), b = a + 1U, c = a + static_cast<std::uint32_t>(nu) + 1U, d = c + 1U;
            p.indices.insert(p.indices.end(), {a, b, d, a, d, c});
        }
    }
    void tube(std::uint32_t part, const std::function<Float3(float)>& path, float r0, float r1, int sides, int steps, std::uint32_t phase, const std::function<std::uint32_t(float, float)>& color) {
        const Float3 way = unit3(path(1.0F) - path(0.0F)), other = std::abs(way.y) < 0.9F ? Float3{0, 1, 0} : Float3{1, 0, 0}, a = unit3(cross3(way, other));
        sheet(part, sides, steps, phase, [&](float u, float v) {
            const Float3 t = unit3(path(std::min(v + 0.02F, 1.0F)) - path(std::max(v - 0.02F, 0.0F))), x = unit3(a - t * dot3(a, t)), y = cross3(t, x);
            const float r = std::lerp(r0, r1, v);
            return path(v) + (x * std::cos(kTurn * u) + y * std::sin(kTurn * u)) * r;
        }, color);
    }
    // A hair: one thin triangle that ends in a point.
    void hair(std::uint32_t part, Float3 at, Float3 way, float length, float width, std::uint32_t color, std::uint32_t phase, float turn) {
        Part& p = parts[part]; const auto first = static_cast<std::uint32_t>(p.vertices.size());
        const Float3 other = std::abs(way.y) < 0.9F ? Float3{0, 1, 0} : Float3{1, 0, 0}, a = unit3(cross3(way, other)), b = cross3(way, a), side = a * std::cos(turn) + b * std::sin(turn);
        const std::uint32_t n = pack_normal(cross3(side, way));
        for (const Float3& q : {at - side * (width * 0.5F), at + side * (width * 0.5F), at + way * length + side * (0.15F * length * (std::cos(turn * 3.0F)))})
            p.vertices.push_back({q.x, q.y, q.z, n, 0.0F, 0.0F, color, 255U | phase << 24U});
        p.indices.insert(p.indices.end(), {first, first + 1U, first + 2U});
    }
    // A hair that lies over: it leaves the skin along `way` and curls towards `over`
    void curl(std::uint32_t part, Float3 at, Float3 way, Float3 over, float length, float width, std::uint32_t color, std::uint32_t phase, float turn, int steps) {
        Part& p = parts[part]; const auto first = static_cast<std::uint32_t>(p.vertices.size()); const Float3 side = unit3(cross3(way, over)); Float3 here = at;
        for (int i = 0; i <= steps; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(steps), a = turn * t; const Float3 to = way * std::cos(a) + over * std::sin(a), n = over * std::cos(a) - way * std::sin(a); const std::uint32_t up = pack_normal(n * -1.0F); const auto put = [&](Float3 q) { p.vertices.push_back({q.x, q.y, q.z, up, 0.0F, 0.0F, color, 255U | phase << 24U}); };
            if (i == steps) put(here); else { const Float3 half = side * (0.5F * width * (1.0F - 0.55F * t)); put(here - half); put(here + half); }
            here = here + to * (length / static_cast<float>(steps)) + side * (0.10F * length * std::sin(turn * 7.0F + 3.0F * t));
        }
        for (std::uint32_t i = 0; i + 1U < static_cast<std::uint32_t>(steps); ++i) { const std::uint32_t q = first + 2U * i; p.indices.insert(p.indices.end(), {q, q + 1U, q + 2U, q + 1U, q + 3U, q + 2U}); }
        const std::uint32_t q = first + 2U * static_cast<std::uint32_t>(steps - 1); p.indices.insert(p.indices.end(), {q, q + 1U, q + 2U});
    }
};

inline float between(std::initializer_list<std::array<float, 2>> points, float t) {
    std::array<float, 2> before = *points.begin();
    for (const auto& p : points) { if (t <= p[0]) { const float s = p[0] > before[0] ? (t - before[0]) / (p[0] - before[0]) : 0.0F; return std::lerp(before[1], p[1], s * s * (3.0F - 2.0F * s)); } before = p; }
    return before[1];
}

inline bool take_number(std::map<std::string, std::string>& settings, const char* name, float& value, float low, float high, std::string* error) {
    const auto it = settings.find(name);
    if (it == settings.end()) return true;
    char* end = nullptr; const float v = std::strtof(it->second.c_str(), &end);
    if (end == it->second.c_str() || *end != '\0' || !(v >= low && v <= high)) { set_error(error, std::string(name) + " must be a number from " + std::to_string(low).substr(0, 5) + " to " + std::to_string(high).substr(0, 5)); return false; }
    value = v; settings.erase(it); return true;
}

// ---- Noise ---------------------------------------------------------------------------------------------------------
inline float soft(float a, float b, float v) noexcept { const float t = std::clamp((v - a) / (b - a), 0.0F, 1.0F); return t * t * (3.0F - 2.0F * t); }
inline Float3 mix(Float3 a, Float3 b, float t) noexcept { return a * (1.0F - t) + b * t; }
inline Float3 hex(std::uint32_t c) noexcept { return {srgb_to_linear(static_cast<float>(c >> 16U & 255U) / 255.0F), srgb_to_linear(static_cast<float>(c >> 8U & 255U) / 255.0F), srgb_to_linear(static_cast<float>(c & 255U) / 255.0F)}; }

inline bool take_color(std::map<std::string, std::string>& settings, const char* key, Float3& color, std::string* error) {
    const auto it = settings.find(key); if (it == settings.end()) return true; const std::string& s = it->second; const std::size_t from = s.starts_with("#") ? 1U : 0U; char* end = nullptr; const auto v = std::strtoul(s.c_str() + from, &end, 16);
    if (*end != '\0' || s.size() != from + 6U) { set_error(error, std::string(key) + " must look like #8a7c60"); return false; } color = hex(static_cast<std::uint32_t>(v)); settings.erase(it); return true;
}
inline int floor_int(float v) noexcept { const int i = static_cast<int>(v); return i - (static_cast<float>(i) > v ? 1 : 0); }
// In space; for shapes without a seam.
inline float noise3(Float3 p, std::uint32_t salt) noexcept {
    const int x = floor_int(p.x), y = floor_int(p.y), z = floor_int(p.z); const float fx = static_cast<float>(x), fy = static_cast<float>(y), fz = static_cast<float>(z);
    const auto at = [&](int a, int b, int c) { return chance(static_cast<std::uint32_t>(x + a) * 73856093U ^ static_cast<std::uint32_t>(y + b) * 19349663U ^ static_cast<std::uint32_t>(z + c) * 83492791U ^ salt * 2654435761U); };
    float u = p.x - fx, v = p.y - fy, w = p.z - fz; u = u * u * (3.0F - 2.0F * u); v = v * v * (3.0F - 2.0F * v); w = w * w * (3.0F - 2.0F * w);
    return std::lerp(std::lerp(std::lerp(at(0, 0, 0), at(1, 0, 0), u), std::lerp(at(0, 1, 0), at(1, 1, 0), u), v), std::lerp(std::lerp(at(0, 0, 1), at(1, 0, 1), u), std::lerp(at(0, 1, 1), at(1, 1, 1), u), v), w);
}
inline float clouds3(Float3 p, std::uint32_t salt) noexcept { return 0.55F * noise3(p, salt) + 0.30F * noise3(p * 2.13F, salt + 1U) + 0.15F * noise3(p * 4.37F, salt + 2U); }

// On a map that repeats: `x`, `y` run from 0 to `nx`, `ny` across it.
inline float tile_hash(int x, int y, int nx, int ny, std::uint32_t salt) noexcept { x = (x % nx + nx) % nx; y = (y % ny + ny) % ny; return chance(static_cast<std::uint32_t>(x) * 73856093U ^ static_cast<std::uint32_t>(y) * 19349663U ^ salt * 83492791U); }
inline float tile_noise(float x, float y, int nx, int ny, std::uint32_t salt) noexcept {
    const int ix = floor_int(x), iy = floor_int(y); const float fx = static_cast<float>(ix), fy = static_cast<float>(iy);
    float u = x - fx, v = y - fy; u = u * u * (3.0F - 2.0F * u); v = v * v * (3.0F - 2.0F * v);
    return std::lerp(std::lerp(tile_hash(ix, iy, nx, ny, salt), tile_hash(ix + 1, iy, nx, ny, salt), u), std::lerp(tile_hash(ix, iy + 1, nx, ny, salt), tile_hash(ix + 1, iy + 1, nx, ny, salt), u), v);
}
// u, v 0..1 over the map
inline float tile_clouds(float u, float v, int nx, int ny, std::uint32_t salt) noexcept {
    return 0.55F * tile_noise(u * static_cast<float>(nx), v * static_cast<float>(ny), nx, ny, salt) + 0.30F * tile_noise(u * static_cast<float>(nx * 2), v * static_cast<float>(ny * 2), nx * 2, ny * 2, salt + 1U) + 0.15F * tile_noise(u * static_cast<float>(nx * 4), v * static_cast<float>(ny * 4), nx * 4, ny * 4, salt + 2U);
}
struct Cells { float first{9.0F}, second{9.0F}, code{}; }; // distances to the two nearest middles, a number of the cell
inline Cells tile_cells(float x, float y, int nx, int ny, std::uint32_t salt, float loose = 0.8F) noexcept {
    const int cx = floor_int(x), cy = floor_int(y); Cells c;
    for (int j = cy - 1; j <= cy + 1; ++j) for (int i = cx - 1; i <= cx + 1; ++i) {
        const float dx = x - static_cast<float>(i) - 0.5F - loose * (tile_hash(i, j, nx, ny, salt) - 0.5F), dy = y - static_cast<float>(j) - 0.5F - loose * (tile_hash(i, j, nx, ny, salt + 7U) - 0.5F), d = std::sqrt(dx * dx + dy * dy);
        if (d < c.first) { c.second = c.first; c.first = d; c.code = tile_hash(i, j, nx, ny, salt + 13U); } else c.second = std::min(c.second, d);
    }
    return c;
}

// ---- Maps ----------------------------------------------------------------------------------------------------------
struct SurfaceTexel { Float3 color{}; float height{}, roughness{0.7F}, occlusion{1.0F}, alpha{1.0F}, metal{1.0F}; }; // height as a share of the map's side
void add_mips(PlantMap& map, bool srgb);
void fill_mips(PlantMap& map); // for leaves whose mesh follows their outline: far away the mesh alone says where the leaf ends, or it would be thinned twice
// Colour, relief and roughness from one function of (u, v), v downwards. The map repeats.
[[nodiscard]] PlantMaterial paint_material(std::uint32_t size, float occlusionReach, const std::function<SurfaceTexel(float, float)>& paint, float wide = 1.0F, float tall = 1.0F); // metres, where heights are in metres

// Ground: pebbles, gravel, sand, dirt, mud. Nothing for any other name.
[[nodiscard]] std::optional<PlantMaterial> make_soil(const std::string& kind, std::uint32_t texels, float tile, std::uint32_t salt);

// ---- What things grow on -------------------------------------------------------------------------------------------
struct Seat { Float3 at{}, normal{0, 1, 0}; };
class HostSurface {
public:
    HostSurface() = default;
    explicit HostSurface(const Builder& from, std::size_t parts);
    [[nodiscard]] bool empty() const noexcept { return triangles_.empty(); }
    [[nodiscard]] float area() const noexcept { return empty() ? 0.0F : sums_.back(); }
    [[nodiscard]] Seat sample(Rolls& roll) const;
    // The first surface that is met on the way from a point.
    [[nodiscard]] bool meet(Float3 from, Float3 way, float reach, Seat& out) const;
private:
    struct Triangle { std::array<Float3, 3> p, n; };
    std::vector<Triangle> triangles_; std::vector<float> sums_;
    std::vector<std::uint32_t> starts_, list_; Float3 low_{}; float cell_{1.0F}; int nx_{1}, ny_{1}, nz_{1};
};

// Where something grows: patches of a size, up to a share of the surface, that favour the upper side.
struct Cover {
    float amount{0.4F}, patch{0.12F}, up{0.5F}; std::uint32_t salt{1U};
    [[nodiscard]] float at(const Seat& s) const noexcept { return clouds3(s.at * (1.0F / patch), salt) + 0.16F * up * s.normal.y - std::lerp(0.86F, 0.12F, amount); } // above 0: covered
};

// growth.cpp: fungus:NAME, moss:NAME, lichen:NAME, and stump:, log:, twig:, stone: with any of them on it
[[nodiscard]] bool is_growth(const std::string& species) noexcept;
[[nodiscard]] std::vector<SpeciesInfo> growths();
[[nodiscard]] bool grow_growth(const PlantSpec& spec, std::map<std::string, std::string>& settings, PlantAsset& out, std::string* error);

// grass.cpp: grass:NAME
[[nodiscard]] std::vector<std::string> grass_names();
[[nodiscard]] bool grow_grass(const PlantSpec& spec, std::map<std::string, std::string>& settings, PlantAsset& out, std::string* error);

// Each adds its materials to `out` and returns a function that builds one level (0 finest).
struct GrowthContext { const HostSurface* host{}; bool film{}; std::uint32_t seed{}; std::string form; };
using GrowthLevel = std::function<void(Builder&, int level)>;
[[nodiscard]] bool plan_fungus(const std::string& name, const GrowthContext& context, std::map<std::string, std::string>& settings, PlantAsset& out, GrowthLevel& level, std::string* error);
[[nodiscard]] bool plan_moss(const std::string& name, const GrowthContext& context, std::map<std::string, std::string>& settings, PlantAsset& out, GrowthLevel& level, std::string* error);
[[nodiscard]] bool plan_lichen(const std::string& name, const GrowthContext& context, std::map<std::string, std::string>& settings, PlantAsset& out, GrowthLevel& level, std::string* error);
[[nodiscard]] std::vector<std::string> fungus_names();
[[nodiscard]] std::vector<std::string> moss_names();
[[nodiscard]] std::vector<std::string> lichen_names();
} // namespace dve::vegetation
