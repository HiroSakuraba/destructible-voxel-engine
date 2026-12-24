#pragma once
// ============================================================================
// DVE-ProceduralGeology — Voxel and polygon output from one shape (MIT)
//
// Every generator in this module is described once, as a ProceduralShape. From it:
//   build_voxels()   solid voxels with colour, roughness and metalness, inside included
//   build_polygons() a closed triangle mesh that keeps sharp crystal and rock edges
// Both ask the same question ("is this point inside?"), so they always agree.
//
// The mesh uses dual contouring: one vertex per cell, placed where the surrounding faces
// meet. It is closed: anything that reaches the edge of the box is capped there.
// ============================================================================

#include "geology_math.hpp"
#include "rock_structure.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <ostream>
#include <string>
#include <thread>
#include <vector>

namespace dve::geo {

struct SurfaceLook {
    Vec3  color{0.4f, 0.4f, 0.4f}; // linear RGB
    float roughness{0.6f};
    float metallic{0.0f};
    std::uint16_t tag{0U};         // free for the caller, for example which rock this is; carried along to voxels and vertices
};

struct ProceduralShape {
    std::string name{};
    Vec3        min{};                            // box that holds the shape, metres
    Vec3        max{};
    float       detail_m{0.1f};                   // a sensible cell or voxel size
    bool        grounded{false};                  // drop loose pieces that would hang in the air
    std::function<float(Vec3)> distance{};        // < 0 inside
    std::function<SurfaceLook(Vec3, Vec3)> look{}; // colour at a point, given the surface direction
    bool        steady{false};                    // distance never changes faster than 1.5 m per metre: builders may skip empty and solid regions
};

struct Voxel {
    std::uint8_t solid{0U};
    std::uint8_t r{0U}, g{0U}, b{0U}; // sRGB
    std::uint8_t roughness{0U}, metallic{0U};
    std::uint16_t tag{0U};
};

struct VoxelGrid {
    int   nx{0}, ny{0}, nz{0};
    Vec3  origin{};
    float voxel_m{0.1f};
    std::vector<Voxel> voxels{}; // x + nx * (y + ny * z)

    [[nodiscard]] std::size_t index(int x, int y, int z) const noexcept {
        return static_cast<std::size_t>(x) + static_cast<std::size_t>(nx) * (static_cast<std::size_t>(y) + static_cast<std::size_t>(ny) * static_cast<std::size_t>(z));
    }
    [[nodiscard]] bool solid(int x, int y, int z) const noexcept {
        return x >= 0 && y >= 0 && z >= 0 && x < nx && y < ny && z < nz && voxels[index(x, y, z)].solid != 0U;
    }
    [[nodiscard]] Vec3 center(int x, int y, int z) const noexcept {
        return origin + Vec3{static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f, static_cast<float>(z) + 0.5f} * voxel_m;
    }
};

struct PolygonMesh {
    std::vector<Vec3>          positions{};
    std::vector<Vec3>          normals{};
    std::vector<SurfaceLook>   looks{};
    std::vector<std::uint32_t> triangles{}; // three indices each, counter-clockwise seen from outside
};

namespace build_detail {

[[nodiscard]] inline std::uint8_t to_srgb8(float c) noexcept {
    const float x = clamp01(c);
    const float s = x <= 0.0031308f ? 12.92f * x : 1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f;
    return static_cast<std::uint8_t>(s * 255.0f + 0.5f);
}

template <class Fn>
void for_slices(int count, unsigned threads, Fn&& fn) {
    const unsigned n = std::clamp(threads, 1U, 64U);
    if (n == 1U) {
        for (int i = 0; i < count; ++i) fn(i);
        return;
    }
    std::atomic<int> next{0};
    std::vector<std::jthread> pool;
    pool.reserve(n);
    for (unsigned t = 0; t < n; ++t)
        pool.emplace_back([&] { for (int i = next++; i < count; i = next++) fn(i); });
}

[[nodiscard]] inline int cells(float span, float cell) noexcept {
    return std::max(1, static_cast<int>(std::ceil(span / cell - 1.0e-3f)));
}

// Surface direction from small, limited differences, so sudden jumps cannot dominate
template <class D>
[[nodiscard]] Vec3 gradient(D&& dist, Vec3 p, float h) {
    const auto lim = [&](Vec3 q) { return std::clamp(dist(q), -2.0f * h, 2.0f * h); };
    const Vec3 g{lim({p.x + h, p.y, p.z}) - lim({p.x - h, p.y, p.z}),
                 lim({p.x, p.y + h, p.z}) - lim({p.x, p.y - h, p.z}),
                 lim({p.x, p.y, p.z + h}) - lim({p.x, p.y, p.z - h})};
    const float len = length3(g);
    return len > 1.0e-12f ? g * (1.0f / len) : Vec3{0.0f, 1.0f, 0.0f};
}

// Samples dist(point(x, y, z)) on a lattice. For steady shapes only blocks near the surface are worked out in full.
template <class D, class P>
void sample_lattice(std::vector<float>& d, int nx, int ny, int nz, float h, bool steady, unsigned threads, D&& dist, P&& point) {
    const auto id = [&](int x, int y, int z) { return static_cast<std::size_t>(x) + static_cast<std::size_t>(nx) * (static_cast<std::size_t>(y) + static_cast<std::size_t>(ny) * static_cast<std::size_t>(z)); };
    constexpr int b = 6;
    const float safe = 1.5f * 0.5f * static_cast<float>(b) * 1.7320508f * h;
    for_slices((nz + b - 1) / b, threads, [&](int bz) {
        const int z0 = bz * b, z1 = std::min(z0 + b, nz);
        for (int y0 = 0; y0 < ny; y0 += b)
            for (int x0 = 0; x0 < nx; x0 += b) {
                const int x1 = std::min(x0 + b, nx), y1 = std::min(y0 + b, ny);
                if (steady) {
                    const float mid = dist((point(x0, y0, z0) + point(x1 - 1, y1 - 1, z1 - 1)) * 0.5f);
                    if (std::abs(mid) > safe) {
                        for (int z = z0; z < z1; ++z) for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) d[id(x, y, z)] = mid;
                        continue;
                    }
                }
                for (int z = z0; z < z1; ++z) for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) d[id(x, y, z)] = dist(point(x, y, z));
            }
    });
}

} // namespace build_detail

// threads > 1 splits the work; the result is the same for any number of threads.
[[nodiscard]] inline VoxelGrid build_voxels(const ProceduralShape& s, float voxel_m, unsigned threads = 1U) {
    VoxelGrid g{};
    g.voxel_m = voxel_m;
    g.origin = s.min;
    g.nx = build_detail::cells(s.max.x - s.min.x, voxel_m);
    g.ny = build_detail::cells(s.max.y - s.min.y, voxel_m);
    g.nz = build_detail::cells(s.max.z - s.min.z, voxel_m);
    g.voxels.resize(static_cast<std::size_t>(g.nx) * static_cast<std::size_t>(g.ny) * static_cast<std::size_t>(g.nz));
    std::vector<float> d(g.voxels.size());
    build_detail::sample_lattice(d, g.nx, g.ny, g.nz, voxel_m, s.steady, threads, s.distance, [&](int x, int y, int z) { return g.center(x, y, z); });
    build_detail::for_slices(g.nz, threads, [&](int z) {
        for (int y = 0; y < g.ny; ++y)
            for (int x = 0; x < g.nx; ++x) {
                const Vec3 p = g.center(x, y, z);
                if (d[g.index(x, y, z)] >= 0.0f) continue;
                const SurfaceLook l = s.look(p, build_detail::gradient(s.distance, p, voxel_m));
                g.voxels[g.index(x, y, z)] = {1U, build_detail::to_srgb8(l.color.x), build_detail::to_srgb8(l.color.y), build_detail::to_srgb8(l.color.z),
                                              static_cast<std::uint8_t>(clamp01(l.roughness) * 255.0f + 0.5f),
                                              static_cast<std::uint8_t>(clamp01(l.metallic) * 255.0f + 0.5f), l.tag};
            }
    });
    if (s.grounded) {
        std::vector<std::uint8_t> solid(g.voxels.size());
        for (std::size_t i = 0; i < solid.size(); ++i) solid[i] = g.voxels[i].solid;
        remove_unsupported_voxels(solid, g.nx, g.ny, g.nz);
        for (std::size_t i = 0; i < solid.size(); ++i)
            if (solid[i] == 0U) g.voxels[i] = {};
    }
    return g;
}

[[nodiscard]] inline PolygonMesh build_polygons(const ProceduralShape& s, float cell_m, unsigned threads = 1U) {
    const float h = cell_m;
    // One empty layer all round, so the box always closes the mesh
    const Vec3 o = s.min - Vec3{h, h, h};
    const int nx = build_detail::cells(s.max.x - s.min.x, h) + 2, ny = build_detail::cells(s.max.y - s.min.y, h) + 2,
              nz = build_detail::cells(s.max.z - s.min.z, h) + 2;
    const auto dist = [&](Vec3 p) {
        const float box = std::max({s.min.x - p.x, p.x - s.max.x, s.min.y - p.y, p.y - s.max.y, s.min.z - p.z, p.z - s.max.z});
        return box > 0.0f ? box : std::max(box, s.distance(p));
    };
    const auto at = [&](int x, int y, int z) { return o + Vec3{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)} * h; };
    const auto sx = static_cast<std::size_t>(nx + 1), sy = static_cast<std::size_t>(ny + 1);
    const auto id = [&](int x, int y, int z) { return static_cast<std::size_t>(x) + sx * (static_cast<std::size_t>(y) + sy * static_cast<std::size_t>(z)); };

    std::vector<float> d(sx * sy * static_cast<std::size_t>(nz + 1));
    build_detail::sample_lattice(d, nx + 1, ny + 1, nz + 1, h, s.steady, threads, dist, at);

    if (s.grounded) {
        std::vector<std::uint8_t> solid(d.size());
        // The two lowest rows lie at or below the box, so treat them as the ground
        for (std::size_t i = 0; i < d.size(); ++i) solid[i] = (d[i] < 0.0f || (i / sx) % sy < 2U) ? 1U : 0U;
        remove_unsupported_voxels(solid, nx + 1, ny + 1, nz + 1);
        for (std::size_t i = 0; i < d.size(); ++i)
            if (solid[i] == 0U && d[i] < 0.0f) d[i] = h;
    }

    struct Hit { Vec3 p{}, n{}; };
    struct Vertex { Vec3 p{}, n{}; SurfaceLook look{}; bool used{false}; };
    std::vector<Vertex> verts(d.size());
    build_detail::for_slices(nz, threads, [&](int z) {
        for (int y = 0; y < ny; ++y)
            for (int x = 0; x < nx; ++x) {
                std::array<Hit, 12> hits{};
                std::size_t count = 0U;
                for (int axis = 0; axis < 3; ++axis)
                    for (int k = 0; k < 4; ++k) {
                        std::array<int, 3> a{x, y, z};
                        a[static_cast<std::size_t>((axis + 1) % 3)] += k & 1;
                        a[static_cast<std::size_t>((axis + 2) % 3)] += k >> 1;
                        std::array<int, 3> b = a;
                        ++b[static_cast<std::size_t>(axis)];
                        const float da = d[id(a[0], a[1], a[2])], db = d[id(b[0], b[1], b[2])];
                        if ((da < 0.0f) == (db < 0.0f)) continue;
                        // Close in on the crossing by halving: this also works where the distance jumps
                        Vec3 in = at(a[0], a[1], a[2]), out = at(b[0], b[1], b[2]);
                        if (da >= 0.0f) std::swap(in, out);
                        for (int i = 0; i < 9; ++i) {
                            const Vec3 mid = (in + out) * 0.5f;
                            (dist(mid) < 0.0f ? in : out) = mid;
                        }
                        const Vec3 p = (in + out) * 0.5f;
                        hits[count++] = {p, build_detail::gradient(dist, p, 0.05f * h)};
                    }
                if (count == 0U) continue;

                Vec3 mass{}, normal{};
                for (std::size_t i = 0; i < count; ++i) { mass = mass + hits[i].p; normal = normal + hits[i].n; }
                mass = mass * (1.0f / static_cast<float>(count));
                // Least squares for the point closest to every face, held gently to their average
                float xx = 0.06f, yy = 0.06f, zz = 0.06f, xy = 0.0f, xz = 0.0f, yz = 0.0f;
                Vec3 r{};
                for (std::size_t i = 0; i < count; ++i) {
                    const Vec3 n = hits[i].n;
                    const float t = dot3(n, hits[i].p - mass);
                    xx += n.x * n.x; yy += n.y * n.y; zz += n.z * n.z;
                    xy += n.x * n.y; xz += n.x * n.z; yz += n.y * n.z;
                    r = r + n * t;
                }
                const Vec3 c0{xx, xy, xz}, c1{xy, yy, yz}, c2{xz, yz, zz};
                const float inv = 1.0f / dot3(c0, cross3(c1, c2));
                const Vec3 move{dot3(r, cross3(c1, c2)) * inv, dot3(c0, cross3(r, c2)) * inv, dot3(c0, cross3(c1, r)) * inv};
                const Vec3 lo = at(x, y, z), hi = at(x + 1, y + 1, z + 1);
                Vertex& v = verts[id(x, y, z)];
                v.p = {std::clamp(mass.x + move.x, lo.x, hi.x), std::clamp(mass.y + move.y, lo.y, hi.y), std::clamp(mass.z + move.z, lo.z, hi.z)};
                v.p = {std::clamp(v.p.x, s.min.x, s.max.x), std::clamp(v.p.y, s.min.y, s.max.y), std::clamp(v.p.z, s.min.z, s.max.z)};
                v.n = length3(normal) > 1.0e-6f ? normalize3(normal) : hits[0].n;
                v.look = s.look(v.p - v.n * (0.05f * h), v.n);
                v.used = true;
            }
    });

    PolygonMesh m{};
    std::vector<std::uint32_t> remap(verts.size(), 0U);
    for (std::size_t i = 0; i < verts.size(); ++i) {
        if (!verts[i].used) continue;
        remap[i] = static_cast<std::uint32_t>(m.positions.size());
        m.positions.push_back(verts[i].p);
        m.normals.push_back(verts[i].n);
        m.looks.push_back(verts[i].look);
    }
    const auto quad = [&](std::size_t a, std::size_t b, std::size_t c, std::size_t e, bool flip) {
        if (flip) std::swap(b, e);
        for (const std::size_t i : {a, b, c, a, c, e}) m.triangles.push_back(remap[i]);
    };
    for (int z = 0; z <= nz; ++z)
        for (int y = 0; y <= ny; ++y)
            for (int x = 0; x <= nx; ++x) {
                const bool in = d[id(x, y, z)] < 0.0f;
                if (x < nx && in != (d[id(x + 1, y, z)] < 0.0f)) quad(id(x, y - 1, z - 1), id(x, y, z - 1), id(x, y, z), id(x, y - 1, z), !in);
                if (y < ny && in != (d[id(x, y + 1, z)] < 0.0f)) quad(id(x - 1, y, z - 1), id(x - 1, y, z), id(x, y, z), id(x, y, z - 1), !in);
                if (z < nz && in != (d[id(x, y, z + 1)] < 0.0f)) quad(id(x - 1, y - 1, z), id(x, y - 1, z), id(x, y, z), id(x - 1, y, z), !in);
            }
    return m;
}

// The outside faces of a voxel grid as triangles, for viewing or exporting the voxel version
[[nodiscard]] inline PolygonMesh voxels_to_block_mesh(const VoxelGrid& g) {
    PolygonMesh m{};
    const auto to_linear = [](std::uint8_t v) {
        const float s = static_cast<float>(v) / 255.0f;
        return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
    };
    for (int z = 0; z < g.nz; ++z)
        for (int y = 0; y < g.ny; ++y)
            for (int x = 0; x < g.nx; ++x) {
                if (!g.solid(x, y, z)) continue;
                const Voxel& v = g.voxels[g.index(x, y, z)];
                const SurfaceLook look{{to_linear(v.r), to_linear(v.g), to_linear(v.b)}, static_cast<float>(v.roughness) / 255.0f, static_cast<float>(v.metallic) / 255.0f};
                for (int f = 0; f < 6; ++f) {
                    const int axis = f / 2, side = (f & 1) != 0 ? 1 : -1;
                    std::array<int, 3> nb{x, y, z};
                    nb[static_cast<std::size_t>(axis)] += side;
                    if (g.solid(nb[0], nb[1], nb[2])) continue;
                    std::array<Vec3, 3> e{Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}};
                    const Vec3 n = e[static_cast<std::size_t>(axis)] * static_cast<float>(side);
                    const Vec3 u = e[static_cast<std::size_t>((axis + 1) % 3)] * (0.5f * g.voxel_m);
                    const Vec3 w = e[static_cast<std::size_t>((axis + 2) % 3)] * (0.5f * g.voxel_m * static_cast<float>(side));
                    const Vec3 c = g.center(x, y, z) + n * (0.5f * g.voxel_m);
                    const auto base = static_cast<std::uint32_t>(m.positions.size());
                    for (const Vec3 p : {c - u - w, c + u - w, c + u + w, c - u + w}) {
                        m.positions.push_back(p);
                        m.normals.push_back(n);
                        m.looks.push_back(look);
                    }
                    for (const std::uint32_t i : {0U, 1U, 2U, 0U, 2U, 3U}) m.triangles.push_back(base + i);
                }
            }
    return m;
}

// Wavefront OBJ with vertex colours (read by Blender, MeshLab and others)
inline void write_obj(std::ostream& out, const PolygonMesh& m, const std::string& name) {
    out << "# DVE-ProceduralGeology, metres, y up, linear vertex colours\no " << name << "\n";
    for (std::size_t i = 0; i < m.positions.size(); ++i) {
        const Vec3 p = m.positions[i], c = m.looks[i].color;
        out << "v " << p.x << ' ' << p.y << ' ' << p.z << ' ' << c.x << ' ' << c.y << ' ' << c.z << "\n";
    }
    for (const Vec3 n : m.normals) out << "vn " << n.x << ' ' << n.y << ' ' << n.z << "\n";
    for (std::size_t i = 0; i + 2 < m.triangles.size(); i += 3) {
        out << 'f';
        for (std::size_t k = 0; k < 3; ++k) out << ' ' << m.triangles[i + k] + 1U << "//" << m.triangles[i + k] + 1U;
        out << "\n";
    }
}

} // namespace dve::geo
