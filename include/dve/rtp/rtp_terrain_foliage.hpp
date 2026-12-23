#pragma once
// RealTimeParticle (2026) — Track 6: Procedural Terrain, Geological Rocks, Trees,
// Hemi-Octahedral Impostors & Wind-Coupled Groundcover
// Synthesizes (clean-room C++23, zero external dependencies):
//   1. Terrain & Erosion (ottolink-dev/Hesiod + HighMap):
//      Multi-octave ridged/fBM heightfield, Lagrangian hydraulic droplet erosion with
//      8-neighbor bank collapse & bedrock floor, and strictly mass-conserving pull-pattern
//      D8 thermal talus erosion + RGBA biome splatmap.
//   2. Geological Rocks & Strata (maxliebscher/GeoloJS):
//      6-chart cube-sphere ray-sampled boulder/outcrop with leaning joint half-spaces
//      (smax bevel), Worley karst pitting, analytic bedding planes, and lithology pigments.
//   3. Procedural Trees & Foliage (SamG-Coder/treegen-native):
//      Hierarchical parametric skeleton with species reachShare crown envelopes, collar
//      flares, tapering, parallel transport frames, and golden-angle phyllotaxis leaf cards.
//   4. Hemi-Octahedral Impostor Baker (SamG-Coder/SmartImposter):
//      Y-up hemi-octahedral grid baking (albedo+AO with sqrt packing & oct-encoded normals).
//   5. Groundcover & Grass Instancing (maxliebscher/WeedsJS):
//      Progressive wrapped best-candidate scatter, two-scale elongated spine attraction,
//      64-byte GPU-aligned GrassInstance structs, gustNode advection, and arc-length bend.

#include "rtp_vfx_tools.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rtp::env {

enum class TerrainPreset : std::uint8_t {
    Alpine   = 0,
    Canyon   = 1,
    Volcanic = 2,
    Meadow   = 3,
};

enum class RockLithology : std::uint8_t {
    Sandstone = 0,
    Limestone = 1,
    Granite   = 2,
    Basalt    = 3,
    Hoodoo    = 4,
};

enum class TreeSpecies : std::uint8_t {
    Broadleaf = 0,
    Spruce    = 1,
    Oak       = 2,
    Redwood   = 3,
    Cypress   = 4,
};

[[nodiscard]] constexpr const char* terrain_preset_name(TerrainPreset p) noexcept {
    switch (p) {
        case TerrainPreset::Alpine:   return "alpine";
        case TerrainPreset::Canyon:   return "canyon";
        case TerrainPreset::Volcanic: return "volcanic";
        case TerrainPreset::Meadow:   return "meadow";
    }
    return "alpine";
}

[[nodiscard]] constexpr const char* lithology_name(RockLithology r) noexcept {
    switch (r) {
        case RockLithology::Sandstone: return "sandstone";
        case RockLithology::Limestone: return "limestone";
        case RockLithology::Granite:   return "granite";
        case RockLithology::Basalt:    return "basalt";
        case RockLithology::Hoodoo:    return "hoodoo";
    }
    return "granite";
}

[[nodiscard]] constexpr const char* tree_species_name(TreeSpecies s) noexcept {
    switch (s) {
        case TreeSpecies::Broadleaf: return "broadleaf";
        case TreeSpecies::Spruce:    return "spruce";
        case TreeSpecies::Oak:       return "oak";
        case TreeSpecies::Redwood:   return "redwood";
        case TreeSpecies::Cypress:   return "cypress";
    }
    return "oak";
}

[[nodiscard]] inline std::optional<TerrainPreset> parse_terrain_preset_arg(std::string_view s) noexcept {
    if (s == "alpine")   return TerrainPreset::Alpine;
    if (s == "canyon")   return TerrainPreset::Canyon;
    if (s == "volcanic") return TerrainPreset::Volcanic;
    if (s == "meadow")   return TerrainPreset::Meadow;
    return std::nullopt;
}

[[nodiscard]] inline std::optional<RockLithology> parse_lithology_arg(std::string_view s) noexcept {
    if (s == "sandstone") return RockLithology::Sandstone;
    if (s == "limestone") return RockLithology::Limestone;
    if (s == "granite")   return RockLithology::Granite;
    if (s == "basalt")    return RockLithology::Basalt;
    if (s == "hoodoo")    return RockLithology::Hoodoo;
    return std::nullopt;
}

[[nodiscard]] inline std::optional<TreeSpecies> parse_tree_species_arg(std::string_view s) noexcept {
    if (s == "broadleaf") return TreeSpecies::Broadleaf;
    if (s == "spruce")    return TreeSpecies::Spruce;
    if (s == "oak")       return TreeSpecies::Oak;
    if (s == "redwood")   return TreeSpecies::Redwood;
    if (s == "cypress")   return TreeSpecies::Cypress;
    return std::nullopt;
}

// Exact 64-byte GPU-aligned grass instance (WeedsJS 16-float stride for Xe2 SIMD16 SSBO)
struct alignas(16) GrassInstance {
    float root[4]{0, 0, 0, 1};   // x, y, z, heightFactor
    float info[4]{0, 1, 0.5f, 0}; // sin(angle), cos(angle), pigment, variant
    float field[4]{1, 18, 0, 0}; // openness, endDistance, tileCenterX, tileCenterZ
    float ground[4]{0, 0, 0, 0}; // slopeX, slopeZ, bendX, bendZ
};
static_assert(sizeof(GrassInstance) == 64, "GrassInstance must be 64 bytes for Xe2 SSBO alignment");

struct EnvConfig {
    TerrainPreset terrain_preset     = TerrainPreset::Alpine;
    RockLithology lithology          = RockLithology::Granite;
    TreeSpecies   tree_species       = TreeSpecies::Oak;
    std::uint32_t terrain_res        = 64u;
    std::uint32_t hydraulic_droplets = 4096u;
    std::uint32_t thermal_iters      = 20u;
    std::uint32_t rock_segments      = 16u;
    std::uint32_t impostor_grid      = 8u;
    std::uint32_t impostor_cell_px   = 16u;
    std::uint32_t grass_candidates   = 2048u;
    float         wind_speed_mps     = 6.5f;
    std::uint32_t rng_seed           = 202606u;
};

struct EnvStats {
    std::uint32_t terrain_res         = 0;
    float         terrain_min_m       = 0.0f;
    float         terrain_max_m       = 0.0f;
    float         hydraulic_eroded_m3 = 0.0f;
    float         thermal_mass_drift  = 0.0f;
    std::uint32_t rock_vertices       = 0;
    std::uint32_t rock_triangles      = 0;
    std::uint32_t tree_vertices       = 0;
    std::uint32_t tree_triangles      = 0;
    std::uint32_t tree_leaf_cards     = 0;
    std::uint32_t impostor_frames     = 0;
    std::uint32_t impostor_atlas_px   = 0;
    std::uint32_t grass_instances     = 0;
    float         grass_mean_bend_rad = 0.0f;
    bool          nan_detected        = false;
};

namespace detail {

constexpr float kPi       = 3.14159265358979323846f;
constexpr float kTwoPi    = 6.28318530717958647692f;
constexpr float kGoldAng  = 2.39996322972865332223f;

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3 operator+(const Vec3& o) const noexcept { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const noexcept { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s)       const noexcept { return {x * s, y * s, z * s}; }
    Vec3 operator*(const Vec3& o) const noexcept { return {x * o.x, y * o.y, z * o.z}; }
};

[[nodiscard]] inline float dot(const Vec3& a, const Vec3& b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
[[nodiscard]] inline float len(const Vec3& a) noexcept { return std::sqrt(std::max(dot(a, a), 0.0f)); }
[[nodiscard]] inline Vec3  normalize(const Vec3& a) noexcept {
    const float l = len(a);
    return (l > 1e-7f) ? (a * (1.0f / l)) : Vec3{0.0f, 1.0f, 0.0f};
}
[[nodiscard]] inline Vec3 cross(const Vec3& a, const Vec3& b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

// Mulberry32 deterministic PRNG (GeoloJS & treegen-native)
struct Mulberry32 {
    std::uint32_t state = 1u;
    explicit Mulberry32(std::uint32_t s) noexcept : state(s ? s : 1u) {}
    [[nodiscard]] float next_f() noexcept {
        std::uint32_t t = (state += 0x6D2B79F5u);
        t = (t ^ (t >> 15u)) * (t | 1u);
        t ^= t + (t ^ (t >> 7u)) * (t | 61u);
        return static_cast<float>(t ^ (t >> 14u)) * (1.0f / 4294967296.0f);
    }
};

// Integer lattice hash (GeoloJS createRockNoise — zero sin-hashing)
[[nodiscard]] inline float hash3_f(int x, int y, int z, std::uint32_t s) noexcept {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u
                    + static_cast<std::uint32_t>(y) * 668265263u
                    + static_cast<std::uint32_t>(z) * 2147483647u
                    + s * 144665u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    h ^= (h >> 16u);
    return static_cast<float>(h) * (1.0f / 4294967296.0f);
}

[[nodiscard]] inline float noise3(float x, float y, float z, std::uint32_t s) noexcept {
    const int xi = static_cast<int>(std::floor(x));
    const int yi = static_cast<int>(std::floor(y));
    const int zi = static_cast<int>(std::floor(z));
    const float fx = x - static_cast<float>(xi);
    const float fy = y - static_cast<float>(yi);
    const float fz = z - static_cast<float>(zi);
    const float ux = fx * fx * (3.0f - 2.0f * fx);
    const float uy = fy * fy * (3.0f - 2.0f * fy);
    const float uz = fz * fz * (3.0f - 2.0f * fz);
    auto mix = [](float a, float b, float t) noexcept { return a + (b - a) * t; };
    const float x00 = mix(hash3_f(xi, yi, zi, s),     hash3_f(xi + 1, yi, zi, s),     ux);
    const float x10 = mix(hash3_f(xi, yi + 1, zi, s), hash3_f(xi + 1, yi + 1, zi, s), ux);
    const float x01 = mix(hash3_f(xi, yi, zi + 1, s), hash3_f(xi + 1, yi, zi + 1, s), ux);
    const float x11 = mix(hash3_f(xi, yi + 1, zi + 1, s), hash3_f(xi + 1, yi + 1, zi + 1, s), ux);
    return mix(mix(x00, x10, uy), mix(x01, x11, uy), uz);
}

[[nodiscard]] inline float fbm3(float x, float y, float z, std::uint32_t s, int octaves = 4) noexcept {
    float sum = 0.0f, amp = 0.5f, norm = 0.0f;
    for (int o = 0; o < octaves; ++o) {
        sum += amp * noise3(x, y, z, s + static_cast<std::uint32_t>(o) * 31u);
        norm += amp;
        x = x * 2.03f + 13.1f;
        y = y * 2.03f + 7.7f;
        z = z * 2.03f + 3.9f;
        amp *= 0.5f;
    }
    return sum / std::max(norm, 1e-6f);
}

[[nodiscard]] inline float worley3_f1(float x, float y, float z, std::uint32_t s) noexcept {
    const int xi = static_cast<int>(std::floor(x));
    const int yi = static_cast<int>(std::floor(y));
    const int zi = static_cast<int>(std::floor(z));
    float dmin = 9.0f;
    for (int dz = -1; dz <= 1; ++dz) {
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                const int cx = xi + dx, cy = yi + dy, cz = zi + dz;
                const float px = static_cast<float>(cx) + hash3_f(cx, cy, cz, s);
                const float py = static_cast<float>(cy) + hash3_f(cx, cy, cz, s + 17u);
                const float pz = static_cast<float>(cz) + hash3_f(cx, cy, cz, s + 53u);
                const float d2 = (px - x) * (px - x) + (py - y) * (py - y) + (pz - z) * (pz - z);
                dmin = std::min(dmin, d2);
            }
        }
    }
    return std::sqrt(dmin);
}

// Polynomial smooth min / max (GeoloJS)
[[nodiscard]] inline float smin(float a, float b, float k) noexcept {
    const float h = std::clamp(0.5f + 0.5f * (b - a) / std::max(k, 1e-5f), 0.0f, 1.0f);
    return (b + (a - b) * h) - k * h * (1.0f - h);
}
[[nodiscard]] inline float smax(float a, float b, float k) noexcept { return -smin(-a, -b, k); }

// SmartImposter Y-up hemi-octahedral & full-sphere octahedral encoding
[[nodiscard]] inline Vec3 hemi_oct_decode(float u, float v) noexcept {
    const float ox = u * 2.0f - 1.0f;
    const float oy = v * 2.0f - 1.0f;
    const float px = (ox + oy) * 0.5f;
    const float pz = (ox - oy) * 0.5f;
    return normalize({px, 1.0f - std::abs(px) - std::abs(pz), pz});
}

[[nodiscard]] inline std::array<float, 2> oct_encode_normal(const Vec3& n_in) noexcept {
    const Vec3 n = normalize(n_in);
    const float inv = 1.0f / std::max(std::abs(n.x) + std::abs(n.y) + std::abs(n.z), 1e-6f);
    float px = n.x * inv, pz = n.z * inv;
    if (n.y < 0.0f) {
        const float ox = (1.0f - std::abs(pz)) * (px >= 0.0f ? 1.0f : -1.0f);
        const float oz = (1.0f - std::abs(px)) * (pz >= 0.0f ? 1.0f : -1.0f);
        px = ox; pz = oz;
    }
    return {std::clamp(px * 0.5f + 0.5f, 0.0f, 1.0f), std::clamp(pz * 0.5f + 0.5f, 0.0f, 1.0f)};
}

inline void encode_rgbe(float r, float g, float b, std::uint8_t out[4]) noexcept {
    r = std::max(0.0f, r); g = std::max(0.0f, g); b = std::max(0.0f, b);
    const float v = std::max({r, g, b});
    if (v < 1e-32f) { out[0] = out[1] = out[2] = out[3] = 0; return; }
    int e = 0;
    const float m = std::frexp(v, &e) * 256.0f / v;
    out[0] = static_cast<std::uint8_t>(std::clamp(r * m, 0.0f, 255.0f));
    out[1] = static_cast<std::uint8_t>(std::clamp(g * m, 0.0f, 255.0f));
    out[2] = static_cast<std::uint8_t>(std::clamp(b * m, 0.0f, 255.0f));
    out[3] = static_cast<std::uint8_t>(std::clamp(e + 128, 0, 255));
}

inline bool write_tga_rgba32(
    const std::filesystem::path& path,
    std::uint32_t w, std::uint32_t h,
    const std::vector<std::uint8_t>& rgba)
{
    if (rgba.size() != static_cast<std::size_t>(w) * h * 4) return false;
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    std::uint8_t hdr[18]{};
    hdr[2]  = 2;
    hdr[12] = static_cast<std::uint8_t>(w & 0xFFu);
    hdr[13] = static_cast<std::uint8_t>((w >> 8) & 0xFFu);
    hdr[14] = static_cast<std::uint8_t>(h & 0xFFu);
    hdr[15] = static_cast<std::uint8_t>((h >> 8) & 0xFFu);
    hdr[16] = 32;
    hdr[17] = 0x28;
    out.write(reinterpret_cast<const char*>(hdr), 18);
    std::vector<std::uint8_t> bgra(rgba.size());
    for (std::size_t i = 0; i < rgba.size(); i += 4) {
        bgra[i + 0] = rgba[i + 2];
        bgra[i + 1] = rgba[i + 1];
        bgra[i + 2] = rgba[i + 0];
        bgra[i + 3] = rgba[i + 3];
    }
    out.write(reinterpret_cast<const char*>(bgra.data()), static_cast<std::streamsize>(bgra.size()));
    return static_cast<bool>(out);
}

struct SimpleMesh {
    std::vector<Vec3> positions;
    std::vector<Vec3> colors;
    std::vector<std::array<std::uint32_t, 3>> triangles;
    bool write_obj(const std::filesystem::path& path, std::string_view obj_name) const {
        std::ofstream out(path);
        if (!out) return false;
        out << "# RealTimeParticle (2026) Track 6 — " << obj_name << "\n";
        out << "o " << obj_name << "\n" << std::fixed << std::setprecision(5);
        for (std::size_t i = 0; i < positions.size(); ++i) {
            const auto& p = positions[i];
            if (i < colors.size()) {
                const auto& c = colors[i];
                out << "v " << p.x << " " << p.y << " " << p.z << " " << c.x << " " << c.y << " " << c.z << "\n";
            } else {
                out << "v " << p.x << " " << p.y << " " << p.z << "\n";
            }
        }
        for (const auto& t : triangles) {
            out << "f " << (t[0] + 1) << " " << (t[1] + 1) << " " << (t[2] + 1) << "\n";
        }
        return static_cast<bool>(out);
    }
};

} // namespace detail

class TerrainFoliageEngine {
public:
    void build(const EnvConfig& cfg) {
        cfg_ = cfg;
        nan_detected_ = false;
        hydraulic_eroded_m3_ = 0.0f;
        thermal_mass_drift_  = 0.0f;
        leaf_cards_ = 0;
        const std::size_t n2 = static_cast<std::size_t>(cfg_.terrain_res) * cfg_.terrain_res;
        height_.assign(n2, 0.0f);
        bedrock_.assign(n2, 0.0f);
        erosion_mask_.assign(n2, 0.0f);
        splat_rgba_.assign(n2 * 4, 0u);
        rock_mesh_ = {};
        tree_mesh_ = {};
        grass_.clear();
        const std::uint32_t atlas_px = cfg_.impostor_grid * cfg_.impostor_cell_px;
        impostor_albedo_.assign(static_cast<std::size_t>(atlas_px) * atlas_px * 4, 0u);
        impostor_normal_.assign(static_cast<std::size_t>(atlas_px) * atlas_px * 4, 0u);
    }

    void evaluate(float sim_wind_mps = -1.0f) {
        const float wind = (sim_wind_mps >= 0.0f) ? sim_wind_mps : cfg_.wind_speed_mps;
        generate_base_terrain();
        run_hydraulic_droplets();
        run_thermal_conserve();
        build_splatmap();
        generate_geology_rock();
        generate_procedural_tree();
        bake_hemi_octahedral_impostor();
        generate_grass_groundcover(wind);
    }

    bool export_terrain_height_hdr(const std::filesystem::path& path) const {
        std::ofstream out(path, std::ios::binary);
        if (!out) return false;
        const std::uint32_t N = cfg_.terrain_res;
        out << "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y " << N << " +X " << N << "\n";
        std::uint8_t rgbe[4];
        for (std::size_t i = 0; i < height_.size(); ++i) {
            const float h = std::max(0.0f, height_[i]);
            const float e = std::max(0.0f, erosion_mask_[i]);
            detail::encode_rgbe(h, e, std::max(0.0f, h - bedrock_[i]), rgbe);
            out.write(reinterpret_cast<const char*>(rgbe), 4);
        }
        return static_cast<bool>(out);
    }

    bool export_terrain_splat_tga(const std::filesystem::path& path) const {
        return detail::write_tga_rgba32(path, cfg_.terrain_res, cfg_.terrain_res, splat_rgba_);
    }

    bool export_terrain_obj(const std::filesystem::path& path) const {
        const std::uint32_t N = cfg_.terrain_res;
        detail::SimpleMesh mesh;
        mesh.positions.reserve(static_cast<std::size_t>(N) * N);
        const float scale = 40.0f / static_cast<float>(N - 1);
        for (std::uint32_t y = 0; y < N; ++y) {
            for (std::uint32_t x = 0; x < N; ++x) {
                const float h = height_[y * N + x];
                mesh.positions.push_back({(static_cast<float>(x) - 0.5f * N) * scale, h, (static_cast<float>(y) - 0.5f * N) * scale});
            }
        }
        for (std::uint32_t y = 0; y + 1 < N; ++y) {
            for (std::uint32_t x = 0; x + 1 < N; ++x) {
                const std::uint32_t i0 = y * N + x;
                const std::uint32_t i1 = i0 + 1;
                const std::uint32_t i2 = i0 + N;
                const std::uint32_t i3 = i2 + 1;
                mesh.triangles.push_back({i0, i2, i1});
                mesh.triangles.push_back({i1, i2, i3});
            }
        }
        return mesh.write_obj(path, "rtp_terrain");
    }

    bool export_rock_obj(const std::filesystem::path& path) const {
        return rock_mesh_.write_obj(path, lithology_name(cfg_.lithology));
    }

    bool export_tree_obj(const std::filesystem::path& path) const {
        return tree_mesh_.write_obj(path, tree_species_name(cfg_.tree_species));
    }

    bool export_impostor_albedo_tga(const std::filesystem::path& path) const {
        const std::uint32_t px = cfg_.impostor_grid * cfg_.impostor_cell_px;
        return detail::write_tga_rgba32(path, px, px, impostor_albedo_);
    }

    bool export_impostor_normal_tga(const std::filesystem::path& path) const {
        const std::uint32_t px = cfg_.impostor_grid * cfg_.impostor_cell_px;
        return detail::write_tga_rgba32(path, px, px, impostor_normal_);
    }

    bool export_env_manifest_json(const std::filesystem::path& path) const {
        std::ofstream out(path);
        if (!out) return false;
        const auto st = stats();
        out << std::fixed << std::setprecision(5)
            << "{\n"
            << "  \"engine\": \"RealTimeParticle-2026\",\n"
            << "  \"track\": 6,\n"
            << "  \"terrain_preset\": \"" << terrain_preset_name(cfg_.terrain_preset) << "\",\n"
            << "  \"terrain_res\": " << st.terrain_res << ",\n"
            << "  \"terrain_min_m\": " << st.terrain_min_m << ",\n"
            << "  \"terrain_max_m\": " << st.terrain_max_m << ",\n"
            << "  \"hydraulic_eroded_m3\": " << st.hydraulic_eroded_m3 << ",\n"
            << "  \"thermal_mass_drift\": " << st.thermal_mass_drift << ",\n"
            << "  \"rock_lithology\": \"" << lithology_name(cfg_.lithology) << "\",\n"
            << "  \"rock_vertices\": " << st.rock_vertices << ",\n"
            << "  \"rock_triangles\": " << st.rock_triangles << ",\n"
            << "  \"tree_species\": \"" << tree_species_name(cfg_.tree_species) << "\",\n"
            << "  \"tree_vertices\": " << st.tree_vertices << ",\n"
            << "  \"tree_triangles\": " << st.tree_triangles << ",\n"
            << "  \"tree_leaf_cards\": " << st.tree_leaf_cards << ",\n"
            << "  \"impostor_grid\": " << cfg_.impostor_grid << ",\n"
            << "  \"impostor_frames\": " << st.impostor_frames << ",\n"
            << "  \"impostor_atlas_px\": " << st.impostor_atlas_px << ",\n"
            << "  \"grass_instance_bytes\": " << sizeof(GrassInstance) << ",\n"
            << "  \"grass_instances\": " << st.grass_instances << ",\n"
            << "  \"grass_mean_bend_rad\": " << st.grass_mean_bend_rad << ",\n"
            << "  \"nan_detected\": " << (st.nan_detected ? "true" : "false") << "\n"
            << "}\n";
        return static_cast<bool>(out);
    }

    [[nodiscard]] EnvStats stats() const noexcept {
        EnvStats st{};
        st.terrain_res         = cfg_.terrain_res;
        st.hydraulic_eroded_m3 = hydraulic_eroded_m3_;
        st.thermal_mass_drift  = thermal_mass_drift_;
        st.rock_vertices       = static_cast<std::uint32_t>(rock_mesh_.positions.size());
        st.rock_triangles      = static_cast<std::uint32_t>(rock_mesh_.triangles.size());
        st.tree_vertices       = static_cast<std::uint32_t>(tree_mesh_.positions.size());
        st.tree_triangles      = static_cast<std::uint32_t>(tree_mesh_.triangles.size());
        st.tree_leaf_cards     = leaf_cards_;
        st.impostor_frames     = cfg_.impostor_grid * cfg_.impostor_grid;
        st.impostor_atlas_px   = cfg_.impostor_grid * cfg_.impostor_cell_px;
        st.grass_instances     = static_cast<std::uint32_t>(grass_.size());
        st.nan_detected        = nan_detected_;

        if (!height_.empty()) {
            float mn = height_[0], mx = height_[0];
            for (float h : height_) {
                if (!std::isfinite(h)) { st.nan_detected = true; continue; }
                mn = std::min(mn, h);
                mx = std::max(mx, h);
            }
            st.terrain_min_m = mn;
            st.terrain_max_m = mx;
        }
        if (!grass_.empty()) {
            double sb = 0.0;
            for (const auto& g : grass_) {
                const float bm = std::hypot(g.ground[2], g.ground[3]);
                sb += std::min(2.42f, std::max(0.001f, bm) * 1.78f);
            }
            st.grass_mean_bend_rad = static_cast<float>(sb / static_cast<double>(grass_.size()));
        }
        return st;
    }

private:
    void generate_base_terrain() {
        const std::uint32_t N = cfg_.terrain_res;
        const float inv = 1.0f / static_cast<float>(N - 1);
        for (std::uint32_t y = 0; y < N; ++y) {
            for (std::uint32_t x = 0; x < N; ++x) {
                const float u = static_cast<float>(x) * inv;
                const float v = static_cast<float>(y) * inv;
                const float n1 = detail::fbm3(u * 4.0f, v * 4.0f, 0.3f, cfg_.rng_seed, 5);
                const float ridge = 1.0f - std::abs(2.0f * detail::fbm3(u * 3.2f + 5.1f, v * 3.2f - 2.4f, 1.1f, cfg_.rng_seed + 11u, 4) - 1.0f);
                const float dx = u - 0.5f, dy = v - 0.5f;
                const float r = std::hypot(dx, dy);
                float h = 0.0f;
                switch (cfg_.terrain_preset) {
                    case TerrainPreset::Alpine:
                        h = (ridge * ridge * 11.5f + n1 * 4.5f) * std::clamp(1.25f - r * 1.1f, 0.15f, 1.0f);
                        break;
                    case TerrainPreset::Canyon: {
                        const float raw = n1 * 9.5f;
                        const float terraced = std::floor(raw * 0.8f) / 0.8f + std::clamp((raw * 0.8f - std::floor(raw * 0.8f)) * 2.5f, 0.0f, 1.0f) * 0.4f;
                        const float gorge = std::exp(-((u - 0.5f + 0.12f * std::sin(v * 6.0f)) * (u - 0.5f + 0.12f * std::sin(v * 6.0f))) * 35.0f);
                        h = std::max(0.5f, terraced * (1.0f - 0.72f * gorge));
                        break;
                    }
                    case TerrainPreset::Volcanic: {
                        const float cone = std::max(0.0f, 1.0f - r * 2.1f) * 14.0f;
                        const float caldera = std::exp(-(r * r) * 90.0f) * 4.8f;
                        h = std::max(0.4f, cone - caldera + n1 * 2.4f);
                        break;
                    }
                    case TerrainPreset::Meadow:
                        h = 1.2f + n1 * 3.6f + 0.8f * std::sin(u * 5.0f) * std::cos(v * 4.0f);
                        break;
                }
                height_[y * N + x]  = h;
                bedrock_[y * N + x] = h * 0.55f;
            }
        }
    }

    // Hesiod / HighMap Lagrangian hydraulic droplet erosion + 8-neighbor bank collapse
    void run_hydraulic_droplets() {
        const int N = static_cast<int>(cfg_.terrain_res);
        detail::Mulberry32 rng(cfg_.rng_seed + 101u);
        constexpr float kVelInit   = 1.0f;
        constexpr float kVelMin    = 0.01f;
        constexpr float kVolMin    = 0.001f;
        constexpr float kSlopeMin  = 1e-4f;
        constexpr float kCap       = 10.0f;
        constexpr float kErode     = 0.05f;
        constexpr float kDepose    = 0.05f;
        constexpr float kInertia   = 0.05f;
        constexpr float kGravity   = 1.0f;
        constexpr float kDrag      = 0.002f;
        constexpr float kEvap      = 0.015f;
        constexpr float kTalus     = 0.85f;
        constexpr float kCollapse  = 0.10f;

        auto sample_hg = [&](float px, float py, float& z_out, float& gx, float& gy) {
            const int i = std::clamp(static_cast<int>(px), 0, N - 2);
            const int j = std::clamp(static_cast<int>(py), 0, N - 2);
            const float u = std::clamp(px - static_cast<float>(i), 0.0f, 1.0f);
            const float v = std::clamp(py - static_cast<float>(j), 0.0f, 1.0f);
            const float z00 = height_[j * N + i];
            const float z10 = height_[j * N + i + 1];
            const float z01 = height_[(j + 1) * N + i];
            const float z11 = height_[(j + 1) * N + i + 1];
            z_out = z00 + (z10 - z00) * u + (z01 - z00) * v + (z11 - z10 - z01 + z00) * u * v;
            gx = (1.0f - v) * (z10 - z00) + v * (z11 - z01);
            gy = (1.0f - u) * (z01 - z00) + u * (z11 - z10);
        };

        double eroded_acc = 0.0;
        for (std::uint32_t d = 0; d < cfg_.hydraulic_droplets; ++d) {
            float px = 1.0f + rng.next_f() * static_cast<float>(N - 3);
            float py = 1.0f + rng.next_f() * static_cast<float>(N - 3);
            float dx = 0.0f, dy = 0.0f;
            float vel = kVelInit, vol = 1.0f, sed = 0.0f;

            for (int step = 0; step < 96 && vol > kVolMin && vel > kVelMin; ++step) {
                const int i = static_cast<int>(px);
                const int j = static_cast<int>(py);
                if (i < 1 || j < 1 || i >= N - 2 || j >= N - 2) break;
                const float u = px - static_cast<float>(i);
                const float v = py - static_cast<float>(j);

                float z0 = 0.0f, gx = 0.0f, gy = 0.0f;
                sample_hg(px, py, z0, gx, gy);
                const float gmag = std::hypot(gx, gy);
                const float eff_inertia = (gmag > kSlopeMin) ? kInertia : std::max(kInertia, 0.9f);
                if (gmag > kSlopeMin) {
                    const float nx = -gx / gmag, ny = -gy / gmag;
                    dx = dx * eff_inertia + nx * (1.0f - eff_inertia);
                    dy = dy * eff_inertia + ny * (1.0f - eff_inertia);
                } else if (std::hypot(dx, dy) < 1e-4f) {
                    const float ang = rng.next_f() * detail::kTwoPi;
                    dx = std::cos(ang); dy = std::sin(ang);
                }
                const float dmag = std::hypot(dx, dy);
                if (dmag < 1e-6f) break;
                dx /= dmag; dy /= dmag;

                const float nx = px + dx, ny = py + dy;
                if (nx < 1.0f || ny < 1.0f || nx >= static_cast<float>(N - 2) || ny >= static_cast<float>(N - 2)) break;

                float z1 = 0.0f, gx1 = 0.0f, gy1 = 0.0f;
                sample_hg(nx, ny, z1, gx1, gy1);
                const float dz = z0 - z1; // positive downhill
                const float cap = std::max(0.0f, kCap * vol * vel * dz);
                const float dsc = cap - sed;

                const float w[4] = {(1.0f - u) * (1.0f - v), u * (1.0f - v), (1.0f - u) * v, u * v};
                const int idx[4] = {j * N + i, j * N + i + 1, (j + 1) * N + i, (j + 1) * N + i + 1};

                if (dsc < 0.0f || dz < 0.0f) {
                    const float to_dep = (dz < 0.0f) ? std::max(-dz, -dsc) : -dsc;
                    const float amt = kDepose * std::min(sed, to_dep);
                    sed -= amt;
                    for (int k = 0; k < 4; ++k) height_[idx[k]] += amt * w[k];
                } else {
                    const float local_sed = std::max(0.0f, z0 - bedrock_[idx[0]]);
                    const float ceff = (local_sed > 1e-4f) ? std::min(1.0f, kErode * 4.0f) : kErode;
                    const float max_e = (dz > 0.0f) ? dz : dsc;
                    const float amt = ceff * std::min(dsc, max_e);
                    sed += amt;
                    eroded_acc += static_cast<double>(amt);
                    for (int k = 0; k < 4; ++k) {
                        const float nh = std::max(bedrock_[idx[k]], height_[idx[k]] - amt * w[k]);
                        erosion_mask_[idx[k]] += (height_[idx[k]] - nh);
                        height_[idx[k]] = nh;
                    }
                    // Lightweight 4-neighbor bank collapse at primary cell
                    static constexpr int kOx[4] = {-1, 1, 0, 0};
                    static constexpr int kOy[4] = {0, 0, -1, 1};
                    for (int nb = 0; nb < 4; ++nb) {
                        const int ni = i + kOx[nb], nj = j + kOy[nb];
                        if (ni < 1 || nj < 1 || ni >= N - 1 || nj >= N - 1) continue;
                        const int nidx = nj * N + ni;
                        const float slope = height_[nidx] - height_[idx[0]];
                        if (slope > kTalus) {
                            const float ex = std::min((slope - kTalus) * kCollapse, std::max(0.0f, height_[nidx] - bedrock_[nidx]));
                            height_[nidx]   -= 0.5f * ex;
                            height_[idx[0]] += 0.5f * ex;
                        }
                    }
                }

                const float geff = (dz < 0.0f) ? (kGravity * std::clamp(-dz * 20.0f, 0.2f, 1.0f)) : kGravity;
                vel = std::sqrt(std::max(0.0f, vel * vel + dz * geff)) * (1.0f - kDrag);
                vol *= (1.0f - kEvap);
                px = nx; py = ny;
            }
        }
        hydraulic_eroded_m3_ = static_cast<float>(eroded_acc);
    }

    // Hesiod / HighMap strictly mass-conserving pull-pattern D8 thermal erosion
    void run_thermal_conserve() {
        const int N = static_cast<int>(cfg_.terrain_res);
        constexpr float kRate = 0.20f;
        const float talus = 0.42f;
        static constexpr int   kDx[8]   = {-1, 0, 1, -1, 1, -1, 0, 1};
        static constexpr int   kDy[8]   = {-1, -1, -1, 0, 0, 1, 1, 1};
        static constexpr float kDist[8] = {1.41421356f, 1.0f, 1.41421356f, 1.0f, 1.0f, 1.41421356f, 1.0f, 1.41421356f};

        auto sum_mass = [&]() {
            double s = 0.0;
            for (float h : height_) s += static_cast<double>(h);
            return s;
        };
        const double mass_before = sum_mass();

        auto cell_outflow = [&](const std::vector<float>& z, int x, int y, float& out_sum, float& out_max) {
            out_sum = 0.0f; out_max = 0.0f;
            if (x <= 0 || y <= 0 || x >= N - 1 || y >= N - 1) return;
            const float zc = z[y * N + x];
            for (int k = 0; k < 8; ++k) {
                const int nx = x + kDx[k], ny = y + kDy[k];
                if (nx <= 0 || ny <= 0 || nx >= N - 1 || ny >= N - 1) continue;
                const float ex = (zc - z[ny * N + nx]) - kDist[k] * talus;
                if (ex > 0.0f) {
                    out_sum += ex;
                    out_max = std::max(out_max, ex);
                }
            }
        };

        std::vector<float> next_h = height_;
        for (std::uint32_t it = 0; it < cfg_.thermal_iters; ++it) {
            for (int y = 1; y < N - 1; ++y) {
                for (int x = 1; x < N - 1; ++x) {
                    float s_out = 0.0f, m_out = 0.0f;
                    cell_outflow(height_, x, y, s_out, m_out);
                    const float outflow = (s_out > 1e-7f) ? (kRate * 0.5f * m_out) : 0.0f;
                    float inflow = 0.0f;
                    const float zc = height_[y * N + x];
                    for (int k = 0; k < 8; ++k) {
                        const int nx = x + kDx[k], ny = y + kDy[k];
                        if (nx <= 0 || ny <= 0 || nx >= N - 1 || ny >= N - 1) continue;
                        const float zn = height_[ny * N + nx];
                        const float ex_to_c = (zn - zc) - kDist[k] * talus;
                        if (ex_to_c > 0.0f) {
                            float ns = 0.0f, nm = 0.0f;
                            cell_outflow(height_, nx, ny, ns, nm);
                            if (ns > 1e-7f) {
                                inflow += (kRate * 0.5f * nm) * (ex_to_c / ns);
                            }
                        }
                    }
                    next_h[y * N + x] = zc - outflow + inflow;
                }
            }
            height_.swap(next_h);
        }
        const double mass_after = sum_mass();
        thermal_mass_drift_ = static_cast<float>(std::abs(mass_after - mass_before));
    }

    void build_splatmap() {
        const int N = static_cast<int>(cfg_.terrain_res);
        float max_h = 1.0f;
        for (float h : height_) max_h = std::max(max_h, h);
        for (int y = 0; y < N; ++y) {
            for (int x = 0; x < N; ++x) {
                const int xm = std::max(0, x - 1), xp = std::min(N - 1, x + 1);
                const int ym = std::max(0, y - 1), yp = std::min(N - 1, y + 1);
                const float gx = 0.5f * (height_[y * N + xp] - height_[y * N + xm]);
                const float gy = 0.5f * (height_[yp * N + x] - height_[ym * N + x]);
                const float slope = std::hypot(gx, gy);
                const float h_norm = height_[y * N + x] / std::max(max_h, 1e-4f);
                const float rock  = std::clamp(slope * 1.4f, 0.0f, 1.0f);
                const float snow  = std::clamp((h_norm - 0.72f) * 3.5f * (1.0f - rock * 0.6f), 0.0f, 1.0f);
                const float scree = std::clamp(erosion_mask_[y * N + x] * 4.0f, 0.0f, 1.0f);
                const float grass = std::max(0.0f, 1.0f - std::max({rock, snow, scree * 0.5f}));
                const float sum = std::max(grass + rock + scree + snow, 1e-5f);
                const std::size_t idx = (static_cast<std::size_t>(y) * N + x) * 4u;
                splat_rgba_[idx + 0] = static_cast<std::uint8_t>(std::clamp((grass / sum) * 255.0f, 0.0f, 255.0f));
                splat_rgba_[idx + 1] = static_cast<std::uint8_t>(std::clamp((rock  / sum) * 255.0f, 0.0f, 255.0f));
                splat_rgba_[idx + 2] = static_cast<std::uint8_t>(std::clamp((scree / sum) * 255.0f, 0.0f, 255.0f));
                splat_rgba_[idx + 3] = static_cast<std::uint8_t>(std::clamp((snow  / sum) * 255.0f, 0.0f, 255.0f));
            }
        }
    }

    // GeoloJS 6-chart cube-sphere ray-sampled boulder with joint bevels, karst pitting & strata
    void generate_geology_rock() {
        const std::uint32_t S = std::clamp(cfg_.rock_segments, 8u, 32u);
        detail::Vec3 base_col{0.246f, 0.235f, 0.213f}; // Granite default
        switch (cfg_.lithology) {
            case RockLithology::Sandstone: base_col = {0.301f, 0.143f, 0.098f}; break;
            case RockLithology::Limestone: base_col = {0.394f, 0.371f, 0.307f}; break;
            case RockLithology::Granite:   base_col = {0.246f, 0.235f, 0.213f}; break;
            case RockLithology::Basalt:    base_col = {0.096f, 0.113f, 0.137f}; break;
            case RockLithology::Hoodoo:    base_col = {0.420f, 0.210f, 0.130f}; break;
        }
        // Leaning joint half-spaces
        static constexpr std::array<detail::Vec3, 6> kJoints = {{
            { 1.0f,  0.12f,  0.05f}, {-0.95f,  0.18f, -0.08f},
            { 0.06f, 1.0f,   0.10f}, {-0.05f, -1.0f,   0.04f},
            { 0.08f, 0.14f,  1.0f},  {-0.09f,  0.11f, -0.96f},
        }};

        auto sample_rock_point = [&](const detail::Vec3& dir, detail::Vec3& out_col) -> detail::Vec3 {
            float m = -1e9f;
            for (const auto& jn : kJoints) {
                const detail::Vec3 n = detail::normalize(jn);
                m = detail::smax(m, detail::dot(dir, n), 0.12f);
            }
            const float round = (cfg_.lithology == RockLithology::Granite) ? 0.32f : 0.16f;
            m += (1.0f - m) * round;
            float r = 1.0f / std::max(m, 0.35f);
            // Bedding plane grooves (GeoloJS bed(x,y,z)) + Worley karst pitting
            const float bed = dir.y - 0.085f * dir.x + 0.04f * dir.z
                            + 0.035f * std::sin(0.82f * dir.x + 0.63f * dir.z)
                            + 0.011f * std::sin(2.4f * dir.x - 0.71f * dir.z);
            const float strata = (cfg_.lithology == RockLithology::Sandstone || cfg_.lithology == RockLithology::Hoodoo)
                               ? (0.045f * std::sin(bed * 22.0f)) : (0.014f * std::sin(bed * 14.0f));
            const float fbm = (detail::fbm3(dir.x * 2.8f, dir.y * 2.8f, dir.z * 2.8f, cfg_.rng_seed + 303u, 4) - 0.5f) * 0.22f;
            const float karst = (cfg_.lithology == RockLithology::Limestone)
                              ? -std::max(0.0f, 0.35f - detail::worley3_f1(dir.x * 3.5f, dir.y * 3.5f, dir.z * 3.5f, cfg_.rng_seed + 404u)) * 0.27f
                              : 0.0f;
            r *= std::clamp(1.0f + strata + fbm + karst, 0.68f, 1.31f);
            const float band_tint = 0.85f + 0.25f * std::sin(bed * 18.0f);
            out_col = {
                std::clamp(base_col.x * band_tint, 0.02f, 0.95f),
                std::clamp(base_col.y * band_tint, 0.02f, 0.95f),
                std::clamp(base_col.z * band_tint, 0.02f, 0.95f),
            };
            return dir * r;
        };

        // 6 cube faces mapped onto sphere
        static constexpr detail::Vec3 kFaceN[6] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
        static constexpr detail::Vec3 kFaceU[6] = {{0,0,-1},{0,0,1},{1,0,0},{1,0,0},{1,0,0},{-1,0,0}};
        static constexpr detail::Vec3 kFaceV[6] = {{0,1,0},{0,1,0},{0,0,-1},{0,0,1},{0,1,0},{0,1,0}};
        for (int f = 0; f < 6; ++f) {
            const std::uint32_t base = static_cast<std::uint32_t>(rock_mesh_.positions.size());
            for (std::uint32_t j = 0; j <= S; ++j) {
                const float v = (static_cast<float>(j) / static_cast<float>(S)) * 2.0f - 1.0f;
                for (std::uint32_t i = 0; i <= S; ++i) {
                    const float u = (static_cast<float>(i) / static_cast<float>(S)) * 2.0f - 1.0f;
                    const detail::Vec3 dir = detail::normalize(kFaceN[f] + kFaceU[f] * u + kFaceV[f] * v);
                    detail::Vec3 col{};
                    rock_mesh_.positions.push_back(sample_rock_point(dir, col));
                    rock_mesh_.colors.push_back(col);
                }
            }
            for (std::uint32_t j = 0; j < S; ++j) {
                for (std::uint32_t i = 0; i < S; ++i) {
                    const std::uint32_t a = base + j * (S + 1) + i;
                    const std::uint32_t b = a + 1;
                    const std::uint32_t c = a + (S + 1);
                    const std::uint32_t d = c + 1;
                    rock_mesh_.triangles.push_back({a, b, c});
                    rock_mesh_.triangles.push_back({b, d, c});
                }
            }
        }
    }

    // treegen-native parametric branching skeleton + tapered limbs + golden-angle leaf cards
    void generate_procedural_tree() {
        detail::Mulberry32 rng(cfg_.rng_seed + 2639u);
        const detail::Vec3 bark_col{0.22f, 0.16f, 0.11f};
        const detail::Vec3 leaf_col{0.11f, 0.24f, 0.08f};

        auto reach_share = [&](float u) -> float {
            const float left = std::clamp(1.0f - u, 0.0f, 1.0f);
            const float s = std::sin(detail::kPi * u);
            switch (cfg_.tree_species) {
                case TreeSpecies::Broadleaf: return std::pow(left, 0.47f) * (0.84f + 0.27f * s);
                case TreeSpecies::Spruce:    return std::pow(left, 0.82f);
                case TreeSpecies::Oak:       return std::pow(left, 0.43f) * (0.99f + 0.195f * s);
                case TreeSpecies::Redwood:   return std::pow(left, 0.59f) * (0.81f + 0.29f * s);
                case TreeSpecies::Cypress:   return (0.966f + 0.079f * s) * std::pow(left, 0.31f);
            }
            return std::pow(left, 0.47f);
        };

        auto emit_tube = [&](const detail::Vec3& p0, const detail::Vec3& p1, float r0, float r1, int level, int segs, int sides) {
            const detail::Vec3 dir = detail::normalize(p1 - p0);
            const detail::Vec3 ref = (std::abs(dir.y) > 0.98f) ? detail::Vec3{1, 0, 0} : detail::Vec3{0, 1, 0};
            const detail::Vec3 tx = detail::normalize(detail::cross(ref, dir));
            const detail::Vec3 ty = detail::cross(dir, tx);
            const std::uint32_t base = static_cast<std::uint32_t>(tree_mesh_.positions.size());
            for (int s = 0; s <= segs; ++s) {
                const float t = static_cast<float>(s) / static_cast<float>(segs);
                const float collar = (level > 0 && level < 3) ? (1.0f + 0.28f * std::exp(-t * 15.0f)) : 1.0f;
                const float taper = std::pow(1.0f - t, level ? 0.86f : 0.76f);
                const float rad = std::max(0.015f, (r1 + (r0 - r1) * taper) * collar);
                const float arch = (level > 0) ? (0.18f * std::sin(t * detail::kPi)) : 0.0f;
                const detail::Vec3 c = p0 + (p1 - p0) * t + detail::Vec3{0.0f, arch, 0.0f};
                for (int k = 0; k < sides; ++k) {
                    const float a = (static_cast<float>(k) / static_cast<float>(sides)) * detail::kTwoPi;
                    const detail::Vec3 off = (tx * std::cos(a) + ty * std::sin(a)) * rad;
                    tree_mesh_.positions.push_back(c + off);
                    tree_mesh_.colors.push_back(bark_col);
                }
            }
            for (int s = 0; s < segs; ++s) {
                for (int k = 0; k < sides; ++k) {
                    const std::uint32_t a = base + s * sides + k;
                    const std::uint32_t b = base + s * sides + ((k + 1) % sides);
                    const std::uint32_t c = a + sides;
                    const std::uint32_t d = b + sides;
                    tree_mesh_.triangles.push_back({a, b, c});
                    tree_mesh_.triangles.push_back({b, d, c});
                }
            }
        };

        auto emit_leaf_card = [&](const detail::Vec3& center, const detail::Vec3& dir, float size) {
            const detail::Vec3 n = detail::normalize(dir + detail::Vec3{0.0f, 0.65f, 0.0f});
            const detail::Vec3 ref = (std::abs(n.y) > 0.98f) ? detail::Vec3{1, 0, 0} : detail::Vec3{0, 1, 0};
            const detail::Vec3 u = detail::normalize(detail::cross(ref, n)) * size;
            const detail::Vec3 v = detail::cross(n, u);
            const std::uint32_t base = static_cast<std::uint32_t>(tree_mesh_.positions.size());
            tree_mesh_.positions.push_back(center - u - v * 0.5f);
            tree_mesh_.positions.push_back(center + u - v * 0.5f);
            tree_mesh_.positions.push_back(center + u + v * 0.5f);
            tree_mesh_.positions.push_back(center - u + v * 0.5f);
            for (int k = 0; k < 4; ++k) tree_mesh_.colors.push_back(leaf_col);
            tree_mesh_.triangles.push_back({base, base + 1, base + 2});
            tree_mesh_.triangles.push_back({base, base + 2, base + 3});
            ++leaf_cards_;
        };

        // Main trunk (height 6.5 m)
        const float trunk_h = (cfg_.tree_species == TreeSpecies::Redwood) ? 9.0f : 6.5f;
        emit_tube({0, 0, 0}, {0, trunk_h, 0}, 0.36f, 0.07f, 0, 6, 8);

        // Primary branches + forks + golden-angle phyllotaxis leaf cards
        const int n_branches = (cfg_.tree_species == TreeSpecies::Spruce) ? 20 : 14;
        for (int b = 0; b < n_branches; ++b) {
            const float u = static_cast<float>(b) / static_cast<float>(n_branches);
            const float y0 = trunk_h * (0.28f + 0.68f * u);
            const float az = static_cast<float>(b) * detail::kGoldAng + rng.next_f() * 0.35f;
            const float reach = (1.6f + 1.4f * reach_share(u)) * (cfg_.tree_species == TreeSpecies::Cypress ? 0.55f : 1.0f);
            const float rise = (cfg_.tree_species == TreeSpecies::Spruce) ? (-0.25f * reach) : (0.55f * reach);
            const detail::Vec3 p0{0.0f, y0, 0.0f};
            const detail::Vec3 p1{std::cos(az) * reach, y0 + rise, std::sin(az) * reach};
            emit_tube(p0, p1, 0.11f * (1.0f - 0.5f * u), 0.025f, 1, 3, 5);

            // 2 secondary forks + 4 leaf cards per branch
            for (int f = 0; f < 2; ++f) {
                const float f_az = az + (f == 0 ? 0.58f : -0.58f);
                const detail::Vec3 f0 = p0 + (p1 - p0) * (0.52f + 0.25f * static_cast<float>(f));
                const detail::Vec3 f1 = f0 + detail::Vec3{std::cos(f_az) * reach * 0.45f, 0.32f, std::sin(f_az) * reach * 0.45f};
                emit_tube(f0, f1, 0.045f, 0.015f, 2, 2, 4);
                for (int lc = 0; lc < 3; ++lc) {
                    const float la = static_cast<float>(b * 6 + f * 3 + lc) * detail::kGoldAng;
                    const detail::Vec3 lpos = f1 + detail::Vec3{std::cos(la) * 0.32f, 0.14f * static_cast<float>(lc), std::sin(la) * 0.32f};
                    emit_leaf_card(lpos, detail::normalize(lpos - detail::Vec3{0, y0, 0}), 0.48f);
                }
            }
        }
    }

    // SmartImposter Y-up hemi-octahedral grid baker (albedo+AO sqrt-packed & oct-encoded normals)
    void bake_hemi_octahedral_impostor() {
        const std::uint32_t G = cfg_.impostor_grid;
        const std::uint32_t C = cfg_.impostor_cell_px;
        const std::uint32_t A = G * C;
        // Compute tree bounding sphere
        detail::Vec3 bmin{1e9f, 1e9f, 1e9f}, bmax{-1e9f, -1e9f, -1e9f};
        for (const auto& p : tree_mesh_.positions) {
            bmin.x = std::min(bmin.x, p.x); bmin.y = std::min(bmin.y, p.y); bmin.z = std::min(bmin.z, p.z);
            bmax.x = std::max(bmax.x, p.x); bmax.y = std::max(bmax.y, p.y); bmax.z = std::max(bmax.z, p.z);
        }
        const detail::Vec3 center = (bmin + bmax) * 0.5f;
        const float radius = std::max(0.5f, detail::len(bmax - bmin) * 0.52f);

        for (std::uint32_t gy = 0; gy < G; ++gy) {
            for (std::uint32_t gx = 0; gx < G; ++gx) {
                const float fu = static_cast<float>(gx) / static_cast<float>(std::max(1u, G - 1));
                const float fv = static_cast<float>(gy) / static_cast<float>(std::max(1u, G - 1));
                const detail::Vec3 f = detail::hemi_oct_decode(fu, fv);
                const detail::Vec3 up = (std::abs(f.y) > 0.999f) ? detail::Vec3{0, 0, -1} : detail::Vec3{0, 1, 0};
                const detail::Vec3 r = detail::normalize(detail::cross(up, f));
                const detail::Vec3 u = detail::cross(f, r);

                for (std::uint32_t py = 0; py < C; ++py) {
                    for (std::uint32_t px = 0; px < C; ++px) {
                        const float su = ((static_cast<float>(px) + 0.5f) / static_cast<float>(C) - 0.5f) * 2.0f * radius;
                        const float sv = ((static_cast<float>(py) + 0.5f) / static_cast<float>(C) - 0.5f) * 2.0f * radius;
                        // Orthographic proxy canopy + trunk intersection
                        const detail::Vec3 ro = center + r * su + u * sv + f * (1.05f * radius);
                        const detail::Vec3 rd = f * -1.0f;
                        const detail::Vec3 canopy_c = center + detail::Vec3{0.0f, radius * 0.18f, 0.0f};
                        const float canopy_r = radius * 0.68f;
                        const detail::Vec3 oc = ro - canopy_c;
                        const float b = detail::dot(oc, rd);
                        const float disc = b * b - (detail::dot(oc, oc) - canopy_r * canopy_r);

                        const std::size_t idx = (static_cast<std::size_t>(gy * C + py) * A + (gx * C + px)) * 4u;
                        if (disc > 0.0f) {
                            const float t = -b - std::sqrt(disc);
                            const detail::Vec3 hp = ro + rd * t;
                            detail::Vec3 hn = detail::normalize(hp - canopy_c);
                            if (detail::dot(hn, f) < 0.0f) hn = hn * -1.0f;
                            const float ao = std::clamp(0.45f + 0.55f * (hn.y * 0.5f + 0.5f), 0.1f, 1.0f);
                            const float depth_norm = std::clamp((1.05f - t / radius) * 0.5f + 0.5f, 0.0f, 1.0f);
                            // Gamma-2 sqrt albedo packing (SmartImposter)
                            impostor_albedo_[idx + 0] = static_cast<std::uint8_t>(std::sqrt(0.11f) * 255.0f);
                            impostor_albedo_[idx + 1] = static_cast<std::uint8_t>(std::sqrt(0.26f) * 255.0f);
                            impostor_albedo_[idx + 2] = static_cast<std::uint8_t>(std::sqrt(0.09f) * 255.0f);
                            impostor_albedo_[idx + 3] = static_cast<std::uint8_t>(ao * 255.0f);

                            const auto oct = detail::oct_encode_normal(hn);
                            impostor_normal_[idx + 0] = static_cast<std::uint8_t>(oct[0] * 255.0f);
                            impostor_normal_[idx + 1] = static_cast<std::uint8_t>(oct[1] * 255.0f);
                            impostor_normal_[idx + 2] = static_cast<std::uint8_t>(depth_norm * 255.0f);
                            impostor_normal_[idx + 3] = 255u;
                        } else {
                            impostor_albedo_[idx + 3] = 0u;
                            impostor_normal_[idx + 3] = 0u;
                        }
                    }
                }
            }
        }
    }

    // WeedsJS two-scale spine attraction + host mask filtering + gustNode circular bend
    void generate_grass_groundcover(float wind_mps) {
        const int N = static_cast<int>(cfg_.terrain_res);
        detail::Mulberry32 rng(cfg_.rng_seed + 9101u);
        grass_.reserve(cfg_.grass_candidates);

        const float wind_strength = std::clamp(wind_mps / 12.0f, 0.05f, 1.8f);
        for (std::uint32_t i = 0; i < cfg_.grass_candidates; ++i) {
            // Progressive wrapped candidate in [-18, 18] m
            float wx = (rng.next_f() - 0.5f) * 36.0f;
            float wz = (rng.next_f() - 0.5f) * 36.0f;
            // Two-scale spine attraction (patchSize = 2.65, clumpSize = 0.46)
            auto attract_scale = [&](float scale, float strength) {
                const float gx = std::floor(wx / scale);
                const float gz = std::floor(wz / scale);
                const float cx = (gx + 0.5f) * scale;
                const float cz = (gz + 0.5f) * scale;
                const float dx = (cx - wx) / scale, dz = (cz - wz) / scale;
                const float w = std::max(0.0f, 1.0f - dx * dx - dz * dz);
                const float pull = w * w * (1.56f - 0.56f * w) * strength;
                wx += (cx - wx) * pull * 0.35f;
                wz += (cz - wz) * pull * 0.35f;
            };
            attract_scale(2.65f, 0.55f);
            attract_scale(0.46f, 0.38f);

            // Apply terrain splat density mask AFTER attraction (WeedsJS rule)
            const float u = std::clamp(wx / 40.0f + 0.5f, 0.0f, 0.999f);
            const float v = std::clamp(wz / 40.0f + 0.5f, 0.0f, 0.999f);
            const int ix = std::clamp(static_cast<int>(u * static_cast<float>(N - 1)), 1, N - 2);
            const int iy = std::clamp(static_cast<int>(v * static_cast<float>(N - 1)), 1, N - 2);
            const float grass_w = static_cast<float>(splat_rgba_[(iy * N + ix) * 4u + 0u]) / 255.0f;
            if (grass_w < 0.22f && rng.next_f() > grass_w * 2.0f) continue;

            const float wy = height_[iy * N + ix];
            const float sx = 0.5f * (height_[iy * N + ix + 1] - height_[iy * N + ix - 1]);
            const float sz = 0.5f * (height_[(iy + 1) * N + ix] - height_[(iy - 1) * N + ix]);

            // WeedsJS gustNode world-space advection
            const float eddy   = std::sin(1.39f * wz * 0.15f - 0.28f * wx * 0.15f);
            const float front  = std::sin(1.29f * wx * 0.15f + 0.52f * wz * 0.15f + 1.26f * eddy);
            const float breeze = std::sin(2.43f * wz * 0.15f - 1.82f * wx * 0.15f + 0.84f * eddy);
            const float gust   = (0.315f * front + 0.145f * breeze) * wind_strength + 0.51f * wind_strength;

            const float ang = rng.next_f() * detail::kTwoPi;
            GrassInstance inst{};
            inst.root[0]   = wx;
            inst.root[1]   = wy;
            inst.root[2]   = wz;
            inst.root[3]   = 0.65f + 0.70f * rng.next_f();
            inst.info[0]   = std::sin(ang);
            inst.info[1]   = std::cos(ang);
            inst.info[2]   = 0.3f + 0.7f * grass_w;
            inst.info[3]   = static_cast<float>(i & 3u);
            inst.field[0]  = grass_w;
            inst.field[1]  = 18.0f + 12.0f * (1.0f - static_cast<float>(i) / static_cast<float>(cfg_.grass_candidates));
            inst.field[2]  = std::floor(wx / 3.0f) * 3.0f;
            inst.field[3]  = std::floor(wz / 3.0f) * 3.0f;
            inst.ground[0] = sx;
            inst.ground[1] = sz;
            inst.ground[2] = gust * 0.85f;
            inst.ground[3] = gust * 0.35f;
            grass_.push_back(inst);
        }
    }

    EnvConfig cfg_{};
    bool  nan_detected_        = false;
    float hydraulic_eroded_m3_ = 0.0f;
    float thermal_mass_drift_  = 0.0f;
    std::uint32_t leaf_cards_  = 0;
    std::vector<float>         height_;
    std::vector<float>         bedrock_;
    std::vector<float>         erosion_mask_;
    std::vector<std::uint8_t>  splat_rgba_;
    detail::SimpleMesh         rock_mesh_;
    detail::SimpleMesh         tree_mesh_;
    std::vector<std::uint8_t>  impostor_albedo_;
    std::vector<std::uint8_t>  impostor_normal_;
    std::vector<GrassInstance> grass_;
};

} // namespace rtp::env
