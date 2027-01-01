#pragma once
// ============================================================================
// DVE-ProceduralGeology — Two ways to draw a specimen (MIT)
//
//   movie_still_preset()  shaders/crystal_specimen.hlsl. Traces light paths. For pictures.
//   game_preset()         shaders/crystal_bake.hlsl once when loading, then crystal_game.hlsl
//                         every frame. Ordinary triangles; lights and camera may move freely.
//
// Both read the same SpecimenMaterial, so a mineral is described once.
// ============================================================================

#include "mineral_specimens.hpp"

namespace dve::geo {

struct RenderPreset {
    const char*   name{""};
    bool          dispersion{true};        // colours bend by different amounts
    bool          double_refraction{true}; // two rays, and colour that depends on direction
    bool          rounded_edges{true};
    bool          fractures{true};
    std::uint32_t film_wavelengths{16U};   // tarnish colours
    std::uint32_t bounces{48U};            // whole light path (movie still)
    std::uint32_t inner_bounces{3U};       // reflections inside one crystal (game)
    std::uint32_t samples{1U};             // light paths per pixel (movie still), blended frames (game)
    float         brightest{12.0f};        // limit for a single light path; higher = truer glints, more noise
    float         mirror_scale{0.5f};      // size of the floor reflection picture (game)
};
[[nodiscard]] inline RenderPreset movie_still_preset() noexcept { return {"movie", true, true, true, true, 24U, 64U, 0U, 1536U, 24.0f, 1.0f}; }
[[nodiscard]] inline RenderPreset game_preset() noexcept { return {"game", true, false, true, true, 8U, 0U, 3U, 8U, 12.0f, 0.5f}; }

// ----------------------------------------------------------------------------
// Camera, lights and settings for both shaders
// ----------------------------------------------------------------------------
struct SpecimenLightGPU { float dir[4], up[4], color[4]; };
struct SpecimenFrameGPU {
    float eye[4], right[4], up[4], forward[4], ambient[4], options[4];
    std::uint32_t image[4], tile[4], grid[4];
    float grid_box[4];
    SpecimenLightGPU lights[8];
    float back_low[4], back_high[4], lens[4];
    std::uint32_t quality[4];
    float floor_map[4];      // corner x, z, spacing, points per side (game)
    std::uint32_t baked[4];  // first crystal probe, first floor point (game)
};
static_assert(sizeof(SpecimenFrameGPU) == 160 + 8 * 48 + 96);

[[nodiscard]] inline SpecimenFrameGPU pack_specimen_frame(const SpecimenScene& s, const RenderPreset& p, std::uint32_t width, std::uint32_t height) noexcept {
    SpecimenFrameGPU f{};
    const auto set = [](float (&d)[4], Vec3 v, float w) { d[0] = v.x; d[1] = v.y; d[2] = v.z; d[3] = w; };
    const Vec3 fwd = normalize3(s.target - s.eye), right = normalize3(cross3(fwd, {0, 1, 0})), up = cross3(right, fwd);
    const float far_away = length3(s.target - s.eye);
    set(f.eye, s.eye, 0.5f * s.view_height / far_away);
    set(f.right, right, 0);
    set(f.up, up, 0);
    set(f.forward, fwd, 0);
    set(f.ambient, s.ambient, s.floor_y);
    const std::size_t n = std::min<std::size_t>(8, s.lights.size());
    f.options[0] = s.floor_reflect;
    f.options[1] = s.ultraviolet;
    f.options[2] = static_cast<float>(n);
    f.options[3] = s.floor_blur;
    for (std::size_t i = 0; i < n; ++i) {
        const Softbox& l = s.lights[i];
        const Vec3 d = normalize3(l.direction), side = normalize3(cross3(std::abs(d.y) > 0.95f ? Vec3{0, 0, 1} : Vec3{0, 1, 0}, d));
        set(f.lights[i].dir, d, l.half_width);
        set(f.lights[i].up, cross3(d, side), l.half_height);
        set(f.lights[i].color, l.color, l.softness);
    }
    set(f.back_low, s.back_low, static_cast<float>(s.backdrop));
    set(f.back_high, s.back_high, s.back_light);
    f.lens[0] = s.aperture;
    f.lens[1] = far_away;
    f.lens[2] = 0.75f;
    f.lens[3] = p.brightest;
    f.image[0] = width;
    f.image[1] = height;
    f.tile[2] = p.bounces;
    f.tile[3] = 1234567U;
    f.quality[0] = (p.dispersion ? 1U : 0U) | (p.double_refraction ? 2U : 0U) | (p.rounded_edges ? 4U : 0U) | (p.fractures ? 8U : 0U);
    f.quality[1] = p.film_wavelengths;
    f.quality[2] = p.inner_bounces;
    return f;
}

// ----------------------------------------------------------------------------
// Triangles for the game preset
// ----------------------------------------------------------------------------
struct GameVertex {
    float p[3]; std::uint32_t crystal;   // 0xFFFFFF = host rock
    float n[3]; std::uint32_t material;  // bits 0-7 mineral, 8-15 colour mix (255 = own pattern), 16 = small, shares its crystal's bake, 17-31 own colour, five bits each
};
static_assert(sizeof(GameVertex) == 32);
struct GameMesh {
    std::vector<GameVertex>    vertices{};
    std::vector<std::uint32_t> indices{};     // solid minerals first
    std::uint32_t              solid_count{0U}; // then the clear crystals, which are drawn over them
};

namespace preset_detail {
[[nodiscard]] inline std::uint32_t color15(std::uint32_t rgb) noexcept { const auto q = [&](std::uint32_t shift) { return (((rgb >> shift) & 255U) * 31U + 127U) / 255U; }; return q(16U) << 10U | q(8U) << 5U | q(0U); }
[[nodiscard]] inline GameMesh sorted(std::vector<GameVertex> v, const std::vector<std::uint32_t>& tri, const SpecimenScene& s) {
    GameMesh m{};
    m.vertices = std::move(v);
    for (const bool clear : {false, true}) {
        for (std::size_t i = 0; i + 2 < tri.size(); i += 3)
            if ((s.materials[m.vertices[tri[i]].material & 255U].kind == OpticKind::Clear) == clear) m.indices.insert(m.indices.end(), {tri[i], tri[i + 1], tri[i + 2]});
        if (!clear) m.solid_count = static_cast<std::uint32_t>(m.indices.size());
    }
    return m;
}
} // namespace preset_detail

// Exact crystal faces and round balls. Solid grains smaller than `tiny` become eight-sided stand-ins.
[[nodiscard]] inline GameMesh specimen_game_mesh(const SpecimenScene& s, float tiny = 0.016f) {
    std::vector<GameVertex> v;
    std::vector<std::uint32_t> tri = s.host_mesh.triangles;
    const auto add = [&](Vec3 p, Vec3 n, std::uint32_t crystal, std::uint32_t material) { v.push_back({{p.x, p.y, p.z}, crystal, {n.x, n.y, n.z}, material}); };
    for (std::size_t i = 0; i < s.host_mesh.positions.size(); ++i) {
        const HostPaint paint = s.host_paint ? s.host_paint(s.host_mesh.positions[i]) : HostPaint{s.host_material};
        add(s.host_mesh.positions[i], s.host_mesh.normals[i], 0xFFFFFFU, paint.material | (paint.mix < 0.0f ? 255U : static_cast<std::uint32_t>(std::min(paint.mix, 1.0f) * 254.0f)) << 8U);
    }
    const bool own = s.materials[s.host_material].own_colors && s.host_mesh.looks.size() == s.host_mesh.positions.size();
    for (std::size_t i = 0; own && i < s.host_mesh.looks.size(); ++i) v[i].material |= preset_detail::color15(packed_color(s.host_mesh.looks[i].color)) << 17U;
    SpecimenScene one{};
    one.materials = s.materials;
    for (std::size_t i = 0; i < s.crystals.size(); ++i) {
        const SpecimenCrystal& c = s.crystals[i];
        const auto first = static_cast<std::uint32_t>(v.size()), id = static_cast<std::uint32_t>(i), look = c.material | 0xFF00U | (c.half_width < 2.0f * tiny ? 0x10000U : 0U);
        if (c.form.empty()) { // a ball: more rings when it is large
            const std::uint32_t rings = c.half_width > 0.06f ? 20U : (c.half_width > 0.03f ? 7U : (c.half_width > tiny ? 5U : 3U)), sides = rings * 2U;
            for (std::uint32_t y = 0; y <= rings; ++y)
                for (std::uint32_t x = 0; x <= sides; ++x) {
                    const float a = 3.14159265f * static_cast<float>(y) / static_cast<float>(rings), b = 6.2831853f * static_cast<float>(x) / static_cast<float>(sides);
                    const Vec3 n{std::sin(a) * std::cos(b), std::cos(a), std::sin(a) * std::sin(b)};
                    add(c.center + n * c.half_width, n, id, look);
                }
            for (std::uint32_t y = 0; y < rings; ++y)
                for (std::uint32_t x = 0; x < sides; ++x) {
                    const std::uint32_t a = first + y * (sides + 1U) + x, b = a + sides + 1U;
                    if (y > 0U) tri.insert(tri.end(), {a, a + 1U, b + 1U});
                    if (y + 1U < rings) tri.insert(tri.end(), {a, b + 1U, b});
                }
            continue;
        }
        if (c.half_width < tiny && c.half_length < 3.0f * tiny && s.materials[c.material].kind != OpticKind::Clear) {
            specimen_detail::Bounds b{};
            for (const Vec3 p : specimen_detail::corners(c.form)) b.add(p, p);
            const Vec3 mid = (b.lo + b.hi) * 0.5f, h = (b.hi - b.lo) * 0.62f;
            for (int k = 0; k < 8; ++k) {
                const Vec3 g{k & 1 ? -1.0f : 1.0f, k & 2 ? -1.0f : 1.0f, k & 4 ? -1.0f : 1.0f};
                const Vec3 n = c.frame.to_world(normalize3({g.x / h.x, g.y / h.y, g.z / h.z}));
                const auto at = static_cast<std::uint32_t>(v.size());
                for (const Vec3 p : {Vec3{g.x * h.x, 0, 0}, Vec3{0, g.y * h.y, 0}, Vec3{0, 0, g.z * h.z}}) add(c.center + c.frame.to_world(mid + p), n, id, look);
                tri.insert(tri.end(), {at, at + 1U, at + 2U});
            }
            continue;
        }
        one.crystals.assign(1, c);
        const PolygonMesh m = specimen_facet_mesh(one);
        for (std::size_t k = 0; k < m.positions.size(); ++k) add(m.positions[k], m.normals[k], id, look);
        for (const std::uint32_t k : m.triangles) tri.push_back(first + k);
    }
    return preset_detail::sorted(std::move(v), tri, s);
}

// For each clear crystal: 1 + the larger crystal of the same mineral it grows out of, or 0. Light crosses between them freely.
[[nodiscard]] inline std::vector<std::uint32_t> specimen_parents(const SpecimenScene& s) {
    std::vector<std::uint32_t> parent(s.crystals.size()), order;
    for (std::uint32_t i = 0; i < s.crystals.size(); ++i)
        if (s.materials[s.crystals[i].material].kind == OpticKind::Clear && !s.crystals[i].form.empty()) order.push_back(i);
    const auto size = [&](std::uint32_t i) { return s.crystals[i].half_width * s.crystals[i].half_width * s.crystals[i].half_length; };
    std::stable_sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) { return size(a) > size(b); });
    const std::size_t large = std::min<std::size_t>(order.size(), 64U);
    for (std::size_t i = 1; i < order.size(); ++i) {
        const SpecimenCrystal& c = s.crystals[order[i]];
        for (std::size_t k = 0; k < std::min(i, large); ++k) {
            const SpecimenCrystal& b = s.crystals[order[k]];
            const bool alike = s.materials[b.material].ior == s.materials[c.material].ior;
            if (!alike || size(order[k]) < 1.5f * size(order[i])) continue;
            const Vec3 r = b.frame.to_local(c.center - b.center);
            bool inside = true;
            for (const auto& f : b.form) inside = inside && dot3(f.n, r) <= f.d + 0.25f * std::min(c.half_width, c.half_length);
            if (inside) { parent[order[i]] = order[k] + 1U; break; }
        }
    }
    return parent;
}

// Visible faces of the voxels. The shader still bends light like the crystal each voxel belongs to.
[[nodiscard]] inline GameMesh specimen_voxel_mesh(const SpecimenScene& s, const SpecimenVoxels& g) {
    std::vector<GameVertex> v;
    std::vector<std::uint32_t> tri;
    const auto at = [&](int x, int y, int z) -> std::uint32_t {
        if (x < 0 || y < 0 || z < 0 || x >= static_cast<int>(g.nx) || y >= static_cast<int>(g.ny) || z >= static_cast<int>(g.nz)) return 0U;
        return g.cells[static_cast<std::size_t>(x) + static_cast<std::size_t>(g.nx) * (static_cast<std::size_t>(y) + static_cast<std::size_t>(g.ny) * static_cast<std::size_t>(z))];
    };
    const auto clear = [&](std::uint32_t c) { return c == 0U || s.materials[(c >> 24U) - 1U].kind == OpticKind::Clear; };
    for (int z = 0; z < static_cast<int>(g.nz); ++z)
        for (int y = 0; y < static_cast<int>(g.ny); ++y)
            for (int x = 0; x < static_cast<int>(g.nx); ++x) {
                const std::uint32_t c = at(x, y, z);
                if (c == 0U) continue;
                for (int k = 0; k < 6; ++k) {
                    const int a = k / 2, sign = (k & 1) != 0 ? -1 : 1;
                    const std::array<int, 3> step{a == 0 ? sign : 0, a == 1 ? sign : 0, a == 2 ? sign : 0};
                    const std::uint32_t o = at(x + step[0], y + step[1], z + step[2]);
                    if (o != 0U && (clear(c) || !clear(o))) continue; // hidden, or inside a clear crystal
                    const Vec3 n{static_cast<float>(step[0]), static_cast<float>(step[1]), static_cast<float>(step[2])};
                    const Vec3 t{a == 1 ? 1.0f : 0.0f, a == 2 ? 1.0f : 0.0f, a == 0 ? 1.0f : 0.0f}, b = cross3(n, t);
                    const Vec3 mid = g.origin + Vec3{static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f, static_cast<float>(z) + 0.5f} * g.voxel + n * (0.5f * g.voxel);
                    const auto first = static_cast<std::uint32_t>(v.size());
                    for (int q = 0; q < 4; ++q) {
                        const Vec3 p = mid + t * ((q == 0 || q == 3 ? -0.5f : 0.5f) * g.voxel) + b * ((q < 2 ? -0.5f : 0.5f) * g.voxel);
                        if (s.materials[(c >> 24U) - 1U].own_colors) v.push_back({{p.x, p.y, p.z}, 0xFFFFFFU, {n.x, n.y, n.z}, ((c >> 24U) - 1U) | 0xFF00U | preset_detail::color15(c & 0xFFFFFFU) << 17U});
                            else v.push_back({{p.x, p.y, p.z}, (c & 0xFFFFFFU) >= 0xFFFF00U ? 0xFFFFFFU : c & 0xFFFFFFU, {n.x, n.y, n.z}, ((c >> 24U) - 1U) | ((c & 0xFFFFFFU) >= 0xFFFF00U ? c & 255U : 255U) << 8U});
                    }
                    tri.insert(tri.end(), {first, first + 1U, first + 2U, first, first + 2U, first + 3U});
                }
            }
    return preset_detail::sorted(std::move(v), tri, s);
}

// ----------------------------------------------------------------------------
// Points where crystal_bake.hlsl measures how much of the surroundings is open. The result does
// not depend on the lights, so they can move. Order: mesh corners, one per crystal, table grid.
// ----------------------------------------------------------------------------
struct BakePointGPU { float p[3]; std::uint32_t crystal; float n[3]; float spread; }; // 1 = whole sphere, 0 = half sphere around n, -1 = not needed
struct BakePoints {
    std::vector<BakePointGPU> points{};
    std::uint32_t first_crystal{0U}, first_floor{0U}, floor_side{0U};
    float floor_x{0.0f}, floor_z{0.0f}, floor_step{0.0f};
};
[[nodiscard]] inline BakePoints specimen_bake_points(const SpecimenScene& s, const GameMesh& m) {
    BakePoints b{};
    for (const auto& v : m.vertices) b.points.push_back({{v.p[0], v.p[1], v.p[2]}, v.crystal, {v.n[0], v.n[1], v.n[2]}, (v.material & 0x10000U) != 0U ? -1.0f : 0.0f});
    b.first_crystal = static_cast<std::uint32_t>(b.points.size());
    for (std::size_t i = 0; i < s.crystals.size(); ++i) { const Vec3 c = s.crystals[i].center; b.points.push_back({{c.x, c.y, c.z}, static_cast<std::uint32_t>(i), {0, 1, 0}, 1.0f}); }
    b.first_floor = static_cast<std::uint32_t>(b.points.size());
    const auto [lo, hi] = specimen_bounds(s);
    const float half = 0.9f * std::max(hi.x - lo.x, hi.z - lo.z);
    b.floor_side = 96U;
    b.floor_step = 2.0f * half / static_cast<float>(b.floor_side - 1U);
    b.floor_x = 0.5f * (lo.x + hi.x) - half;
    b.floor_z = 0.5f * (lo.z + hi.z) - half;
    for (std::uint32_t z = 0; z < b.floor_side; ++z)
        for (std::uint32_t x = 0; x < b.floor_side; ++x) b.points.push_back({{b.floor_x + b.floor_step * static_cast<float>(x), s.floor_y, b.floor_z + b.floor_step * static_cast<float>(z)}, 0xFFFFFEU, {0, 1, 0}, 0.0f});
    return b;
}

} // namespace dve::geo
