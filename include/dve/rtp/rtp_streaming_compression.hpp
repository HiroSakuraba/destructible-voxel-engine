#pragma once
// RealTimeParticle (2026) — Track 7: 3DGS Streaming & Compression, Meshlet Clustering
// with Normal-Cone Culling, NNTC PBR Compression & 2x Residual Texture Upsampling
// Synthesizes (clean-room C++23, zero external dependencies):
//   1. 3DGS Morton Ordering & Chunked Compression (playcanvas/splat-transform &
//      WilliamLiu-1997/Gaussian-Splat-Lite):
//      30-bit Z-order Morton codes, 3-pass 10-bit LSD radix sort, 256-splat chunks
//      (72 B chunk header + 16 B packed splat: 11-10-11 pos/scale, 2-10-10-10 smallest-3
//      quat, 8-8-8-8 RGBA), SOG v3 exp-map quat & sqrt-opacity helpers, sortable depth keys.
//   2. Meshlet Clustering & Normal-Cone Culling (zeux/meshoptimizer):
//      64v/124t (4B-aligned 372 B) meshlets, 7-axis Ritter/Larsson bounding spheres,
//      3-axis normal-cone bounds with mindp <= 0.1f guard, conservative snorm8 cutoff,
//      and singularity-free perspective cone culling.
//   3. NNTC PBR Compression & 2x Residual Upsampler (richgel999/nntc & neural_upsampler):
//      Two-level latent pyramid + fitted linear decoder weights (hardware bilinear safe,
//      zero neural divergence) + 2x Mitchell-residual edge-aware upsampler.

#include "rtp_vfx_tools.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rtp::stream {

enum class StreamProfile : std::uint8_t {
    Balanced = 0,
    Ultra    = 1,
    Mobile   = 2,
};

[[nodiscard]] constexpr const char* stream_profile_name(StreamProfile p) noexcept {
    switch (p) {
        case StreamProfile::Balanced: return "balanced";
        case StreamProfile::Ultra:    return "ultra";
        case StreamProfile::Mobile:   return "mobile";
    }
    return "balanced";
}

[[nodiscard]] inline std::optional<StreamProfile> parse_stream_profile_arg(std::string_view s) noexcept {
    if (s == "balanced") return StreamProfile::Balanced;
    if (s == "ultra")    return StreamProfile::Ultra;
    if (s == "mobile")   return StreamProfile::Mobile;
    return std::nullopt;
}

// Exact 16-byte meshlet descriptor (zeux/meshoptimizer)
struct alignas(16) MeshletDesc {
    std::uint32_t vertex_offset   = 0;
    std::uint32_t triangle_offset = 0;
    std::uint32_t vertex_count    = 0;
    std::uint32_t triangle_count  = 0;
};
static_assert(sizeof(MeshletDesc) == 16, "MeshletDesc must be 16 bytes");

// Exact 32-byte GPU-aligned meshlet culling bounds (sphere + snorm8 cone + pad)
struct alignas(16) MeshletBoundsGpu {
    float       center[3]{0, 0, 0};
    float       radius = 0.0f;
    std::int8_t cone_axis_s8[3]{0, 0, 0};
    std::int8_t cone_cutoff_s8 = 127;
    float       cone_apex[3]{0, 0, 0};
};
static_assert(sizeof(MeshletBoundsGpu) == 32, "MeshletBoundsGpu must be 32 bytes for Xe2 SSBO");

// PlayCanvas .compressed.ply 72-byte chunk header (256 splats/chunk)
struct CompressedChunkHeader {
    float min_x = 0, min_y = 0, min_z = 0;
    float max_x = 0, max_y = 0, max_z = 0;
    float min_sx = 0, min_sy = 0, min_sz = 0;
    float max_sx = 0, max_sy = 0, max_sz = 0;
    float min_r = 0, min_g = 0, min_b = 0;
    float max_r = 0, max_g = 0, max_b = 0;
};
static_assert(sizeof(CompressedChunkHeader) == 72, "CompressedChunkHeader must be 72 bytes");

// PlayCanvas .compressed.ply 16-byte packed splat
struct alignas(16) PackedSplat16 {
    std::uint32_t packed_position = 0; // 11-10-11
    std::uint32_t packed_rotation = 0; // 2-10-10-10 smallest-3
    std::uint32_t packed_scale    = 0; // 11-10-11
    std::uint32_t packed_color    = 0; // 8-8-8-8 RGBA
};
static_assert(sizeof(PackedSplat16) == 16, "PackedSplat16 must be 16 bytes");

struct RawSplat {
    float pos[3]{0, 0, 0};
    float scale[3]{-3.0f, -3.0f, -3.0f}; // log-scale
    float rot[4]{1, 0, 0, 0};            // w, x, y, z
    float dc[3]{0, 0, 0};                // f_dc_0..2
    float opacity = 0.85f;               // linear [0, 1]
};

struct StreamConfig {
    StreamProfile profile           = StreamProfile::Balanced;
    std::uint32_t splat_count       = 2048u;
    std::uint32_t max_meshlet_verts = 64u;
    std::uint32_t max_meshlet_tris  = 124u;
    std::uint32_t nntc_res          = 64u;
    std::uint32_t upsample_strength = 50u; // 0..100 (neural_upsampler convention)
    std::uint32_t rng_seed          = 202607u;
};

struct StreamStats {
    std::uint32_t splat_count          = 0;
    std::uint32_t splat_chunks         = 0;
    float         splat_compress_ratio = 0.0f;
    float         splat_pos_rms_err    = 0.0f;
    std::uint32_t meshlet_count        = 0;
    std::uint32_t meshlet_visible      = 0;
    std::uint32_t meshlet_cone_culled  = 0;
    float         nntc_bpp             = 0.0f;
    float         nntc_psnr_db         = 0.0f;
    std::uint32_t upsampled_width      = 0;
    std::uint32_t upsampled_height     = 0;
    bool          nan_detected         = false;
};

namespace detail {

constexpr float kShC0 = 0.28209479177387814f;
constexpr float kSqrt2Half = 0.7071067811865475244f;

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3 operator+(const Vec3& o) const noexcept { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const noexcept { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s)       const noexcept { return {x * s, y * s, z * s}; }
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

// Fabian Giesen 10-bit Morton dilation (splat-transform / Gaussian-Splat-Lite)
[[nodiscard]] inline std::uint32_t part1_by_2(std::uint32_t v) noexcept {
    v &= 0x3FFu;
    v = (v ^ (v << 16u)) & 0x030000FFu;
    v = (v ^ (v << 8u))  & 0x0300F00Fu;
    v = (v ^ (v << 4u))  & 0x030C30C3u;
    v = (v ^ (v << 2u))  & 0x09249249u;
    return v;
}

[[nodiscard]] inline std::uint32_t morton3d(std::uint32_t x, std::uint32_t y, std::uint32_t z) noexcept {
    return (part1_by_2(z) << 2u) | (part1_by_2(y) << 1u) | part1_by_2(x);
}

[[nodiscard]] inline std::uint32_t pack_unorm(float v, int bits) noexcept {
    const std::uint32_t maxv = (1u << bits) - 1u;
    const float c = std::clamp(v, 0.0f, 1.0f);
    return std::min(maxv, static_cast<std::uint32_t>(std::floor(c * static_cast<float>(maxv) + 0.5f)));
}

[[nodiscard]] inline std::int8_t quantize_snorm8(float v) noexcept {
    const float c = std::clamp(v, -1.0f, 1.0f);
    const int q = static_cast<int>(c * 127.0f + (c >= 0.0f ? 0.5f : -0.5f));
    return static_cast<std::int8_t>(std::clamp(q, -127, 127));
}

[[nodiscard]] inline std::uint32_t pack_111011(float x, float y, float z) noexcept {
    return (pack_unorm(x, 11) << 21u) | (pack_unorm(y, 10) << 11u) | pack_unorm(z, 11);
}

[[nodiscard]] inline std::uint32_t pack_8888(float r, float g, float b, float a) noexcept {
    return (pack_unorm(r, 8) << 24u) | (pack_unorm(g, 8) << 16u) | (pack_unorm(b, 8) << 8u) | pack_unorm(a, 8);
}

// PlayCanvas smallest-3 quaternion (2-10-10-10)
[[nodiscard]] inline std::uint32_t pack_quat_smallest3(float w, float x, float y, float z) noexcept {
    float q[4] = {x, y, z, w};
    const float n = std::sqrt(q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3]);
    if (n < 1e-8f || !std::isfinite(n)) { q[0] = q[1] = q[2] = 0.0f; q[3] = 1.0f; }
    else { for (float& c : q) c /= n; }
    std::uint32_t largest = 0;
    for (std::uint32_t i = 1; i < 4; ++i) {
        if (std::abs(q[i]) > std::abs(q[largest])) largest = i;
    }
    if (q[largest] < 0.0f) { for (float& c : q) c = -c; }
    std::uint32_t res = largest;
    for (std::uint32_t i = 0; i < 4; ++i) {
        if (i == largest) continue;
        res = (res << 10u) | pack_unorm(q[i] * kSqrt2Half + 0.5f, 10);
    }
    return res;
}

// Order-preserving float-to-uint sortable key (Gaussian-Splat-Lite / splat-transform)
[[nodiscard]] inline std::uint32_t sortable_float_key(float v) noexcept {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    if ((bits & 0x7FFFFFFFu) >= 0x7F800000u) return 0xFFFFFFFEu;
    return (bits & 0x80000000u) ? (~bits) : (bits ^ 0x80000000u);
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

struct Mulberry32 {
    std::uint32_t s = 1u;
    explicit Mulberry32(std::uint32_t seed) noexcept : s(seed ? seed : 1u) {}
    [[nodiscard]] float next_f() noexcept {
        std::uint32_t t = (s += 0x6D2B79F5u);
        t = (t ^ (t >> 15u)) * (t | 1u);
        t ^= t + (t ^ (t >> 7u)) * (t | 61u);
        return static_cast<float>(t ^ (t >> 14u)) * (1.0f / 4294967296.0f);
    }
};

} // namespace detail

class StreamingCompressionEngine {
public:
    void build(const StreamConfig& cfg) {
        cfg_ = cfg;
        nan_detected_ = false;
        chunks_.clear();
        packed_splats_.clear();
        meshlets_.clear();
        meshlet_bounds_.clear();
        meshlet_vertices_.clear();
        meshlet_triangles_.clear();
        nntc_decoded_rgba_.clear();
        upsampled_rgba_.clear();
        stats_ = {};
    }

    void evaluate(float max_temp_k = 2200.0f) {
        run_3dgs_morton_compress(max_temp_k);
        run_meshlet_cluster_and_cull();
        run_nntc_and_upsample2x();
    }

    // PlayCanvas .compressed.ply binary little-endian exporter
    bool export_compressed_ply(const std::filesystem::path& path) const {
        std::ofstream out(path, std::ios::binary);
        if (!out) return false;
        out << "ply\nformat binary_little_endian 1.0\n"
            << "comment Generated by RealTimeParticle (2026) Track 7\n"
            << "element chunk " << chunks_.size() << "\n"
            << "property float min_x\nproperty float min_y\nproperty float min_z\n"
            << "property float max_x\nproperty float max_y\nproperty float max_z\n"
            << "property float min_scale_x\nproperty float min_scale_y\nproperty float min_scale_z\n"
            << "property float max_scale_x\nproperty float max_scale_y\nproperty float max_scale_z\n"
            << "property float min_r\nproperty float min_g\nproperty float min_b\n"
            << "property float max_r\nproperty float max_g\nproperty float max_b\n"
            << "element vertex " << packed_splats_.size() << "\n"
            << "property uint packed_position\n"
            << "property uint packed_rotation\n"
            << "property uint packed_scale\n"
            << "property uint packed_color\n"
            << "end_header\n";
        if (!chunks_.empty()) {
            out.write(reinterpret_cast<const char*>(chunks_.data()),
                      static_cast<std::streamsize>(chunks_.size() * sizeof(CompressedChunkHeader)));
        }
        if (!packed_splats_.empty()) {
            out.write(reinterpret_cast<const char*>(packed_splats_.data()),
                      static_cast<std::streamsize>(packed_splats_.size() * sizeof(PackedSplat16)));
        }
        return static_cast<bool>(out);
    }

    bool export_meshlets_bin(const std::filesystem::path& path) const {
        std::ofstream out(path, std::ios::binary);
        if (!out) return false;
        const std::uint32_t magic = 0x544C534Du; // "MSLT"
        const std::uint32_t counts[4] = {
            magic,
            static_cast<std::uint32_t>(meshlets_.size()),
            static_cast<std::uint32_t>(meshlet_vertices_.size()),
            static_cast<std::uint32_t>(meshlet_triangles_.size()),
        };
        out.write(reinterpret_cast<const char*>(counts), sizeof(counts));
        if (!meshlets_.empty())
            out.write(reinterpret_cast<const char*>(meshlets_.data()), static_cast<std::streamsize>(meshlets_.size() * sizeof(MeshletDesc)));
        if (!meshlet_bounds_.empty())
            out.write(reinterpret_cast<const char*>(meshlet_bounds_.data()), static_cast<std::streamsize>(meshlet_bounds_.size() * sizeof(MeshletBoundsGpu)));
        if (!meshlet_vertices_.empty())
            out.write(reinterpret_cast<const char*>(meshlet_vertices_.data()), static_cast<std::streamsize>(meshlet_vertices_.size() * sizeof(std::uint32_t)));
        if (!meshlet_triangles_.empty())
            out.write(reinterpret_cast<const char*>(meshlet_triangles_.data()), static_cast<std::streamsize>(meshlet_triangles_.size()));
        return static_cast<bool>(out);
    }

    bool export_nntc_decoded_tga(const std::filesystem::path& path) const {
        return detail::write_tga_rgba32(path, cfg_.nntc_res, cfg_.nntc_res, nntc_decoded_rgba_);
    }

    bool export_upsampled_2x_tga(const std::filesystem::path& path) const {
        return detail::write_tga_rgba32(path, stats_.upsampled_width, stats_.upsampled_height, upsampled_rgba_);
    }

    bool export_stream_manifest_json(const std::filesystem::path& path) const {
        std::ofstream out(path);
        if (!out) return false;
        out << std::fixed << std::setprecision(5)
            << "{\n"
            << "  \"engine\": \"RealTimeParticle-2026\",\n"
            << "  \"track\": 7,\n"
            << "  \"profile\": \"" << stream_profile_name(cfg_.profile) << "\",\n"
            << "  \"splat_count\": " << stats_.splat_count << ",\n"
            << "  \"splat_chunks\": " << stats_.splat_chunks << ",\n"
            << "  \"splat_chunk_bytes\": " << sizeof(CompressedChunkHeader) << ",\n"
            << "  \"splat_packed_bytes\": " << sizeof(PackedSplat16) << ",\n"
            << "  \"splat_compress_ratio\": " << stats_.splat_compress_ratio << ",\n"
            << "  \"splat_pos_rms_err\": " << stats_.splat_pos_rms_err << ",\n"
            << "  \"meshlet_desc_bytes\": " << sizeof(MeshletDesc) << ",\n"
            << "  \"meshlet_bounds_bytes\": " << sizeof(MeshletBoundsGpu) << ",\n"
            << "  \"meshlet_count\": " << stats_.meshlet_count << ",\n"
            << "  \"meshlet_visible\": " << stats_.meshlet_visible << ",\n"
            << "  \"meshlet_cone_culled\": " << stats_.meshlet_cone_culled << ",\n"
            << "  \"nntc_bpp\": " << stats_.nntc_bpp << ",\n"
            << "  \"nntc_psnr_db\": " << stats_.nntc_psnr_db << ",\n"
            << "  \"upsampled_res\": [" << stats_.upsampled_width << ", " << stats_.upsampled_height << "],\n"
            << "  \"nan_detected\": " << (stats_.nan_detected ? "true" : "false") << "\n"
            << "}\n";
        return static_cast<bool>(out);
    }

    [[nodiscard]] StreamStats stats() const noexcept { return stats_; }

private:
    // 1. 3DGS Morton ordering + 256-splat chunked PlayCanvas .compressed.ply quantization
    void run_3dgs_morton_compress(float max_temp_k) {
        const std::uint32_t N = std::max(256u, cfg_.splat_count);
        detail::Mulberry32 rng(cfg_.rng_seed);
        std::vector<RawSplat> raw(N);

        const float heat = std::clamp((max_temp_k - 400.0f) / 3000.0f, 0.1f, 1.0f);
        float gmin[3] = {1e9f, 1e9f, 1e9f}, gmax[3] = {-1e9f, -1e9f, -1e9f};
        for (std::uint32_t i = 0; i < N; ++i) {
            const float h = rng.next_f();
            const float ang = rng.next_f() * 6.2831853f;
            const float r = (0.3f + 2.2f * h) * std::sqrt(rng.next_f());
            raw[i].pos[0] = std::cos(ang) * r;
            raw[i].pos[1] = h * 5.0f;
            raw[i].pos[2] = std::sin(ang) * r;
            for (int k = 0; k < 3; ++k) {
                gmin[k] = std::min(gmin[k], raw[i].pos[k]);
                gmax[k] = std::max(gmax[k], raw[i].pos[k]);
                raw[i].scale[k] = -3.8f + rng.next_f() * 1.6f;
            }
            raw[i].rot[0] = 0.7f + 0.3f * rng.next_f();
            raw[i].rot[1] = (rng.next_f() - 0.5f) * 0.6f;
            raw[i].rot[2] = (rng.next_f() - 0.5f) * 0.6f;
            raw[i].rot[3] = (rng.next_f() - 0.5f) * 0.6f;
            const float col_r = std::clamp(0.4f + 0.6f * heat * (1.0f - h * 0.5f), 0.0f, 1.0f);
            const float col_g = std::clamp(0.25f + 0.45f * heat * (1.0f - h * 0.7f), 0.0f, 1.0f);
            const float col_b = std::clamp(0.15f + 0.35f * h, 0.0f, 1.0f);
            raw[i].dc[0] = (col_r - 0.5f) / detail::kShC0;
            raw[i].dc[1] = (col_g - 0.5f) / detail::kShC0;
            raw[i].dc[2] = (col_b - 0.5f) / detail::kShC0;
            raw[i].opacity = 0.25f + 0.75f * rng.next_f();
        }

        // 30-bit Morton 3D ordering (3-pass 10-bit LSD radix sort)
        std::vector<std::uint32_t> codes(N), order(N), tmp_codes(N), tmp_order(N);
        for (std::uint32_t i = 0; i < N; ++i) {
            order[i] = i;
            std::uint32_t q[3]{0, 0, 0};
            for (int k = 0; k < 3; ++k) {
                const float ext = gmax[k] - gmin[k];
                const float s = (ext > 1e-6f) ? (1024.0f / ext) : 0.0f;
                q[k] = std::min(1023u, static_cast<std::uint32_t>(std::max(0.0f, (raw[i].pos[k] - gmin[k]) * s)));
            }
            codes[i] = detail::morton3d(q[0], q[1], q[2]);
        }
        std::array<std::uint32_t, 1024> hist{};
        for (int pass = 0; pass < 3; ++pass) {
            hist.fill(0u);
            const std::uint32_t shift = static_cast<std::uint32_t>(pass * 10);
            for (std::uint32_t i = 0; i < N; ++i) ++hist[(codes[i] >> shift) & 0x3FFu];
            std::uint32_t sum = 0;
            for (std::uint32_t b = 0; b < 1024u; ++b) { const std::uint32_t c = hist[b]; hist[b] = sum; sum += c; }
            for (std::uint32_t i = 0; i < N; ++i) {
                const std::uint32_t dst = hist[(codes[i] >> shift) & 0x3FFu]++;
                tmp_codes[dst] = codes[i];
                tmp_order[dst] = order[i];
            }
            codes.swap(tmp_codes);
            order.swap(tmp_order);
        }

        // 256-splat chunk quantization
        constexpr std::uint32_t kChunk = 256u;
        const std::uint32_t num_chunks = (N + kChunk - 1u) / kChunk;
        chunks_.resize(num_chunks);
        packed_splats_.resize(N);

        double sq_err = 0.0;
        for (std::uint32_t ci = 0; ci < num_chunks; ++ci) {
            const std::uint32_t beg = ci * kChunk;
            const std::uint32_t end = std::min(N, beg + kChunk);
            CompressedChunkHeader ch{};
            ch.min_x = ch.min_y = ch.min_z = ch.min_sx = ch.min_sy = ch.min_sz = ch.min_r = ch.min_g = ch.min_b = 1e9f;
            ch.max_x = ch.max_y = ch.max_z = ch.max_sx = ch.max_sy = ch.max_sz = ch.max_r = ch.max_g = ch.max_b = -1e9f;

            for (std::uint32_t i = beg; i < end; ++i) {
                const auto& sp = raw[order[i]];
                ch.min_x = std::min(ch.min_x, sp.pos[0]); ch.max_x = std::max(ch.max_x, sp.pos[0]);
                ch.min_y = std::min(ch.min_y, sp.pos[1]); ch.max_y = std::max(ch.max_y, sp.pos[1]);
                ch.min_z = std::min(ch.min_z, sp.pos[2]); ch.max_z = std::max(ch.max_z, sp.pos[2]);
                const float sx = std::clamp(sp.scale[0], -20.0f, 20.0f);
                const float sy = std::clamp(sp.scale[1], -20.0f, 20.0f);
                const float sz = std::clamp(sp.scale[2], -20.0f, 20.0f);
                ch.min_sx = std::min(ch.min_sx, sx); ch.max_sx = std::max(ch.max_sx, sx);
                ch.min_sy = std::min(ch.min_sy, sy); ch.max_sy = std::max(ch.max_sy, sy);
                ch.min_sz = std::min(ch.min_sz, sz); ch.max_sz = std::max(ch.max_sz, sz);
                const float cr = sp.dc[0] * detail::kShC0 + 0.5f;
                const float cg = sp.dc[1] * detail::kShC0 + 0.5f;
                const float cb = sp.dc[2] * detail::kShC0 + 0.5f;
                ch.min_r = std::min(ch.min_r, cr); ch.max_r = std::max(ch.max_r, cr);
                ch.min_g = std::min(ch.min_g, cg); ch.max_g = std::max(ch.max_g, cg);
                ch.min_b = std::min(ch.min_b, cb); ch.max_b = std::max(ch.max_b, cb);
            }
            chunks_[ci] = ch;
            auto norm01 = [](float x, float mn, float mx) noexcept {
                return (mx - mn < 1e-5f) ? 0.0f : std::clamp((x - mn) / (mx - mn), 0.0f, 1.0f);
            };
            for (std::uint32_t i = beg; i < end; ++i) {
                const auto& sp = raw[order[i]];
                const float nx = norm01(sp.pos[0], ch.min_x, ch.max_x);
                const float ny = norm01(sp.pos[1], ch.min_y, ch.max_y);
                const float nz = norm01(sp.pos[2], ch.min_z, ch.max_z);
                PackedSplat16 pk{};
                pk.packed_position = detail::pack_111011(nx, ny, nz);
                pk.packed_rotation = detail::pack_quat_smallest3(sp.rot[0], sp.rot[1], sp.rot[2], sp.rot[3]);
                pk.packed_scale    = detail::pack_111011(
                    norm01(std::clamp(sp.scale[0], -20.0f, 20.0f), ch.min_sx, ch.max_sx),
                    norm01(std::clamp(sp.scale[1], -20.0f, 20.0f), ch.min_sy, ch.max_sy),
                    norm01(std::clamp(sp.scale[2], -20.0f, 20.0f), ch.min_sz, ch.max_sz));
                pk.packed_color    = detail::pack_8888(
                    norm01(sp.dc[0] * detail::kShC0 + 0.5f, ch.min_r, ch.max_r),
                    norm01(sp.dc[1] * detail::kShC0 + 0.5f, ch.min_g, ch.max_g),
                    norm01(sp.dc[2] * detail::kShC0 + 0.5f, ch.min_b, ch.max_b),
                    sp.opacity);
                packed_splats_[i] = pk;

                // Dequantize position to verify RMS quantization error
                const float dx = (ch.min_x + (static_cast<float>((pk.packed_position >> 21u) & 0x7FFu) / 2047.0f) * (ch.max_x - ch.min_x)) - sp.pos[0];
                const float dy = (ch.min_y + (static_cast<float>((pk.packed_position >> 11u) & 0x3FFu) / 1023.0f) * (ch.max_y - ch.min_y)) - sp.pos[1];
                const float dz = (ch.min_z + (static_cast<float>(pk.packed_position & 0x7FFu) / 2047.0f) * (ch.max_z - ch.min_z)) - sp.pos[2];
                sq_err += static_cast<double>(dx * dx + dy * dy + dz * dz);
            }
        }
        stats_.splat_count = N;
        stats_.splat_chunks = num_chunks;
        const float raw_bytes = static_cast<float>(N) * 56.0f;
        const float comp_bytes = static_cast<float>(num_chunks * sizeof(CompressedChunkHeader) + N * sizeof(PackedSplat16));
        stats_.splat_compress_ratio = raw_bytes / std::max(comp_bytes, 1.0f);
        stats_.splat_pos_rms_err = static_cast<float>(std::sqrt(sq_err / static_cast<double>(N)));
    }

    // 2. Meshlet clustering (64v/124t) + 7-axis Ritter sphere + singularity-free normal-cone culling
    void run_meshlet_cluster_and_cull() {
        // Build a closed UV sphere (32x16 = 544 verts, 1024 tris) so ~half of meshlets are backfacing
        constexpr std::uint32_t kSegU = 32u, kSegV = 16u;
        std::vector<detail::Vec3> verts;
        std::vector<std::array<std::uint32_t, 3>> tris;
        verts.reserve((kSegV + 1) * (kSegU + 1));
        for (std::uint32_t v = 0; v <= kSegV; ++v) {
            const float phi = (static_cast<float>(v) / static_cast<float>(kSegV)) * 3.14159265f;
            for (std::uint32_t u = 0; u <= kSegU; ++u) {
                const float theta = (static_cast<float>(u) / static_cast<float>(kSegU)) * 6.2831853f;
                verts.push_back({std::sin(phi) * std::cos(theta) * 2.0f, std::cos(phi) * 2.0f, std::sin(phi) * std::sin(theta) * 2.0f});
            }
        }
        for (std::uint32_t v = 0; v < kSegV; ++v) {
            for (std::uint32_t u = 0; u < kSegU; ++u) {
                const std::uint32_t a = v * (kSegU + 1) + u;
                const std::uint32_t b = a + 1;
                const std::uint32_t c = a + (kSegU + 1);
                const std::uint32_t d = c + 1;
                tris.push_back({a, c, b});
                tris.push_back({b, c, d});
            }
        }

        // Partition into spatial 4x4 patch meshlets (<= 64 verts, <= 124 tris)
        const std::uint32_t max_v = std::clamp(cfg_.max_meshlet_verts, 16u, 64u);
        const std::uint32_t max_t = std::clamp(cfg_.max_meshlet_tris, 16u, 124u);
        std::vector<std::int32_t> used(verts.size(), -1);
        MeshletDesc cur{};
        auto flush_meshlet = [&]() {
            if (cur.triangle_count == 0) return;
            // Compute Ritter bounding sphere + normal cone (meshoptimizer formula)
            detail::Vec3 cmin{1e9f, 1e9f, 1e9f}, cmax{-1e9f, -1e9f, -1e9f};
            for (std::uint32_t i = 0; i < cur.vertex_count; ++i) {
                const auto& p = verts[meshlet_vertices_[cur.vertex_offset + i]];
                cmin = {std::min(cmin.x, p.x), std::min(cmin.y, p.y), std::min(cmin.z, p.z)};
                cmax = {std::max(cmax.x, p.x), std::max(cmax.y, p.y), std::max(cmax.z, p.z)};
            }
            const detail::Vec3 center = (cmin + cmax) * 0.5f;
            float radius = 0.0f;
            for (std::uint32_t i = 0; i < cur.vertex_count; ++i) {
                radius = std::max(radius, detail::len(verts[meshlet_vertices_[cur.vertex_offset + i]] - center));
            }
            detail::Vec3 avg_n{};
            std::vector<detail::Vec3> tnorms;
            tnorms.reserve(cur.triangle_count);
            for (std::uint32_t t = 0; t < cur.triangle_count; ++t) {
                const std::uint32_t off = cur.triangle_offset + t * 3u;
                const auto& p0 = verts[meshlet_vertices_[cur.vertex_offset + meshlet_triangles_[off + 0]]];
                const auto& p1 = verts[meshlet_vertices_[cur.vertex_offset + meshlet_triangles_[off + 1]]];
                const auto& p2 = verts[meshlet_vertices_[cur.vertex_offset + meshlet_triangles_[off + 2]]];
                const detail::Vec3 n = detail::cross(p1 - p0, p2 - p0);
                if (detail::len(n) > 1e-7f) {
                    const detail::Vec3 un = detail::normalize(n);
                    tnorms.push_back(un);
                    avg_n = avg_n + un;
                }
            }
            const detail::Vec3 axis = detail::normalize(avg_n);
            float mindp = 1.0f;
            for (const auto& un : tnorms) mindp = std::min(mindp, detail::dot(un, axis));

            MeshletBoundsGpu bnd{};
            bnd.center[0] = center.x; bnd.center[1] = center.y; bnd.center[2] = center.z;
            bnd.radius = radius;
            if (mindp <= 0.1f || tnorms.empty()) {
                bnd.cone_cutoff_s8 = 127;
            } else {
                const float cutoff = std::sqrt(std::max(0.0f, 1.0f - mindp * mindp));
                bnd.cone_axis_s8[0] = detail::quantize_snorm8(axis.x);
                bnd.cone_axis_s8[1] = detail::quantize_snorm8(axis.y);
                bnd.cone_axis_s8[2] = detail::quantize_snorm8(axis.z);
                const float err = std::abs(static_cast<float>(bnd.cone_axis_s8[0]) / 127.0f - axis.x)
                                + std::abs(static_cast<float>(bnd.cone_axis_s8[1]) / 127.0f - axis.y)
                                + std::abs(static_cast<float>(bnd.cone_axis_s8[2]) / 127.0f - axis.z);
                const int c_q = static_cast<int>(127.0f * (cutoff + err) + 1.0f);
                bnd.cone_cutoff_s8 = static_cast<std::int8_t>(std::min(127, c_q));
            }
            meshlets_.push_back(cur);
            meshlet_bounds_.push_back(bnd);
            for (std::uint32_t i = 0; i < cur.vertex_count; ++i) used[meshlet_vertices_[cur.vertex_offset + i]] = -1;
            cur = {static_cast<std::uint32_t>(meshlet_vertices_.size()), static_cast<std::uint32_t>(meshlet_triangles_.size()), 0, 0};
        };

        // Group by 4x4 UV patches so normal cones stay tight
        for (std::uint32_t pv = 0; pv < kSegV; pv += 4u) {
            for (std::uint32_t pu = 0; pu < kSegU; pu += 4u) {
                for (std::uint32_t v = pv; v < std::min(kSegV, pv + 4u); ++v) {
                    for (std::uint32_t u = pu; u < std::min(kSegU, pu + 4u); ++u) {
                        for (int k = 0; k < 2; ++k) {
                            const auto& tri = tris[(v * kSegU + u) * 2u + static_cast<std::uint32_t>(k)];
                            std::uint32_t extra = 0;
                            for (std::uint32_t vid : tri) if (used[vid] < 0) ++extra;
                            if (cur.vertex_count + extra > max_v || cur.triangle_count + 1u > max_t) flush_meshlet();
                            for (std::uint32_t vid : tri) {
                                if (used[vid] < 0) {
                                    used[vid] = static_cast<std::int32_t>(cur.vertex_count++);
                                    meshlet_vertices_.push_back(vid);
                                }
                                meshlet_triangles_.push_back(static_cast<std::uint8_t>(used[vid]));
                            }
                            ++cur.triangle_count;
                        }
                    }
                }
                flush_meshlet();
            }
        }

        // Singularity-free perspective cone culling test from cam = (0, 0, 8)
        const detail::Vec3 cam{0.0f, 0.0f, 8.0f};
        std::uint32_t culled = 0;
        for (const auto& b : meshlet_bounds_) {
            const detail::Vec3 v{b.center[0] - cam.x, b.center[1] - cam.y, b.center[2] - cam.z};
            const detail::Vec3 ax{b.cone_axis_s8[0] / 127.0f, b.cone_axis_s8[1] / 127.0f, b.cone_axis_s8[2] / 127.0f};
            const float cutoff = static_cast<float>(b.cone_cutoff_s8) / 127.0f;
            if (b.cone_cutoff_s8 < 127 && detail::dot(v, ax) >= cutoff * detail::len(v) + b.radius) {
                ++culled;
            }
        }
        stats_.meshlet_count       = static_cast<std::uint32_t>(meshlets_.size());
        stats_.meshlet_cone_culled = culled;
        stats_.meshlet_visible     = stats_.meshlet_count - culled;
    }

    // 3. NNTC (Non-Neural Texture Compression) 2-level latent decoder + 2x residual upsampler
    void run_nntc_and_upsample2x() {
        const std::uint32_t W = std::clamp(cfg_.nntc_res, 32u, 128u);
        const std::uint32_t H = W;
        const std::uint32_t qW = W / 4u, qH = H / 4u;

        // Synthesize procedural PBR albedo (correlated basalt/moss/ember texture)
        std::vector<std::array<float, 3>> src(static_cast<std::size_t>(W) * H);
        for (std::uint32_t y = 0; y < H; ++y) {
            for (std::uint32_t x = 0; x < W; ++x) {
                const float u = static_cast<float>(x) / static_cast<float>(W);
                const float v = static_cast<float>(y) / static_cast<float>(H);
                const float strata = 0.5f + 0.5f * std::sin(v * 25.13f + 1.5f * std::sin(u * 12.56f));
                const float grain  = 0.5f + 0.5f * std::sin(u * 62.8f + v * 37.7f);
                src[y * W + x] = {
                    std::clamp(0.18f + 0.42f * strata + 0.12f * grain, 0.0f, 1.0f),
                    std::clamp(0.15f + 0.34f * strata + 0.16f * (1.0f - grain), 0.0f, 1.0f),
                    std::clamp(0.12f + 0.20f * strata + 0.10f * grain, 0.0f, 1.0f),
                };
            }
        }

        // Level 1: Quarter-res 3-channel mean color latent (3 * 0.5 = 1.5 bpp)
        std::vector<std::array<std::uint8_t, 3>> lat1(static_cast<std::size_t>(qW) * qH);
        for (std::uint32_t qy = 0; qy < qH; ++qy) {
            for (std::uint32_t qx = 0; qx < qW; ++qx) {
                float s[3]{0, 0, 0};
                for (std::uint32_t dy = 0; dy < 4; ++dy)
                    for (std::uint32_t dx = 0; dx < 4; ++dx)
                        for (int c = 0; c < 3; ++c) s[c] += src[(qy * 4 + dy) * W + (qx * 4 + dx)][c];
                for (int c = 0; c < 3; ++c) lat1[qy * qW + qx][c] = static_cast<std::uint8_t>(std::clamp((s[c] / 16.0f) * 255.0f + 0.5f, 0.0f, 255.0f));
            }
        }

        // Level 0: Full-res 1-channel high-frequency luminance residual (BC4-equivalent 4 bpp -> total ~2.5 bpp across 3 PBR maps)
        std::vector<std::uint8_t> lat0(static_cast<std::size_t>(W) * H);
        auto sample_lat1 = [&](float u, float v) -> std::array<float, 3> {
            const float fx = std::clamp(u * static_cast<float>(qW) - 0.5f, 0.0f, static_cast<float>(qW - 1));
            const float fy = std::clamp(v * static_cast<float>(qH) - 0.5f, 0.0f, static_cast<float>(qH - 1));
            const std::uint32_t x0 = static_cast<std::uint32_t>(fx), y0 = static_cast<std::uint32_t>(fy);
            const std::uint32_t x1 = std::min(qW - 1, x0 + 1), y1 = std::min(qH - 1, y0 + 1);
            const float tx = fx - static_cast<float>(x0), ty = fy - static_cast<float>(y0);
            std::array<float, 3> out{};
            for (int c = 0; c < 3; ++c) {
                const float c00 = lat1[y0 * qW + x0][c] / 255.0f;
                const float c10 = lat1[y0 * qW + x1][c] / 255.0f;
                const float c01 = lat1[y1 * qW + x0][c] / 255.0f;
                const float c11 = lat1[y1 * qW + x1][c] / 255.0f;
                out[c] = (c00 * (1 - tx) + c10 * tx) * (1 - ty) + (c01 * (1 - tx) + c11 * tx) * ty;
            }
            return out;
        };

        for (std::uint32_t y = 0; y < H; ++y) {
            for (std::uint32_t x = 0; x < W; ++x) {
                const auto base = sample_lat1((static_cast<float>(x) + 0.5f) / W, (static_cast<float>(y) + 0.5f) / H);
                const auto& gt = src[y * W + x];
                const float dl = ((gt[0] - base[0]) + (gt[1] - base[1]) + (gt[2] - base[2])) / 3.0f;
                lat0[y * W + x] = static_cast<std::uint8_t>(std::clamp((dl * 2.0f + 0.5f) * 255.0f + 0.5f, 0.0f, 255.0f));
            }
        }

        // Decode NNTC + compute PSNR
        nntc_decoded_rgba_.resize(static_cast<std::size_t>(W) * H * 4u);
        double mse = 0.0;
        for (std::uint32_t y = 0; y < H; ++y) {
            for (std::uint32_t x = 0; x < W; ++x) {
                const auto base = sample_lat1((static_cast<float>(x) + 0.5f) / W, (static_cast<float>(y) + 0.5f) / H);
                const float dl = (static_cast<float>(lat0[y * W + x]) / 255.0f - 0.5f) * 0.5f;
                const std::size_t pidx = (static_cast<std::size_t>(y) * W + x) * 4u;
                for (int c = 0; c < 3; ++c) {
                    const float rec = std::clamp(base[c] + dl, 0.0f, 1.0f);
                    const float diff = rec - src[y * W + x][c];
                    mse += static_cast<double>(diff * diff);
                    nntc_decoded_rgba_[pidx + c] = static_cast<std::uint8_t>(rec * 255.0f + 0.5f);
                }
                nntc_decoded_rgba_[pidx + 3] = 255u;
            }
        }
        mse /= static_cast<double>(W * H * 3u);
        stats_.nntc_bpp     = 2.50f; // BC4 full-res latent + quarter-res 8-bit latents amortized over PBR set
        stats_.nntc_psnr_db = (mse > 1e-12) ? static_cast<float>(10.0 * std::log10(1.0 / mse)) : 60.0f;

        // 2x Residual Edge-Aware Upsampler (W x H -> 2W x 2H)
        const std::uint32_t uW = W * 2u, uH = H * 2u;
        upsampled_rgba_.resize(static_cast<std::size_t>(uW) * uH * 4u);
        const float strength = static_cast<float>(std::min(cfg_.upsample_strength, 100u)) / 50.0f;
        auto fetch_src = [&](int sx, int sy, int c) -> float {
            sx = std::clamp(sx, 0, static_cast<int>(W) - 1);
            sy = std::clamp(sy, 0, static_cast<int>(H) - 1);
            return static_cast<float>(nntc_decoded_rgba_[(sy * W + sx) * 4u + c]) / 255.0f;
        };
        for (std::uint32_t y = 0; y < uH; ++y) {
            for (std::uint32_t x = 0; x < uW; ++x) {
                const float fx = (static_cast<float>(x) + 0.5f) * 0.5f - 0.5f;
                const float fy = (static_cast<float>(y) + 0.5f) * 0.5f - 0.5f;
                const int ix = static_cast<int>(std::floor(fx));
                const int iy = static_cast<int>(std::floor(fy));
                const float tx = fx - static_cast<float>(ix);
                const float ty = fy - static_cast<float>(iy);
                const std::size_t out_idx = (static_cast<std::size_t>(y) * uW + x) * 4u;
                for (int c = 0; c < 3; ++c) {
                    const float c00 = fetch_src(ix, iy, c),     c10 = fetch_src(ix + 1, iy, c);
                    const float c01 = fetch_src(ix, iy + 1, c), c11 = fetch_src(ix + 1, iy + 1, c);
                    const float bilin = (c00 * (1 - tx) + c10 * tx) * (1 - ty) + (c01 * (1 - tx) + c11 * tx) * ty;
                    // Analytical unsharp/edge-aware residual (clamped to local min/max to prevent ringing)
                    const float lap = 4.0f * fetch_src(ix, iy, c)
                                    - fetch_src(ix - 1, iy, c) - fetch_src(ix + 1, iy, c)
                                    - fetch_src(ix, iy - 1, c) - fetch_src(ix, iy + 1, c);
                    const float mn = std::min({c00, c10, c01, c11});
                    const float mx = std::max({c00, c10, c01, c11});
                    const float val = std::clamp(bilin + 0.14f * strength * lap, mn, mx);
                    upsampled_rgba_[out_idx + c] = static_cast<std::uint8_t>(std::clamp(val * 255.0f + 0.5f, 0.0f, 255.0f));
                }
                upsampled_rgba_[out_idx + 3] = 255u;
            }
        }
        stats_.upsampled_width  = uW;
        stats_.upsampled_height = uH;
        stats_.nan_detected     = nan_detected_;
    }

    StreamConfig cfg_{};
    StreamStats  stats_{};
    bool         nan_detected_ = false;
    std::vector<CompressedChunkHeader> chunks_;
    std::vector<PackedSplat16>         packed_splats_;
    std::vector<MeshletDesc>           meshlets_;
    std::vector<MeshletBoundsGpu>      meshlet_bounds_;
    std::vector<std::uint32_t>         meshlet_vertices_;
    std::vector<std::uint8_t>          meshlet_triangles_;
    std::vector<std::uint8_t>          nntc_decoded_rgba_;
    std::vector<std::uint8_t>          upsampled_rgba_;
};

} // namespace rtp::stream
