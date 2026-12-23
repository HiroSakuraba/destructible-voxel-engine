#pragma once
// RealTimeParticle (2026) — Zero-Dependency Native C++23 OpenVDB (v224) Binary Writer
// & Standard 3D Gaussian Splatting (.ply) Exporter
//
// Directly maps RealTimeParticle's sparse 8^3 voxel bricks (rtp_sparse_allocator.hpp)
// 1:1 onto OpenVDB's canonical Tree4 (5-4-3) hierarchy:
//   RootNode -> InternalNode<5> (32^3 = 4096^3) -> InternalNode<4> (16^3 = 128^3) -> LeafNode<3> (8^3)
//
// Uses COMPRESS_ACTIVE_MASK (0x2) with metadata=0 on InternalNodes (0-byte internal value buffers,
// saving ~156 KB per 128^3 region with zero Zlib/Blosc dependency) and metadata=6 on LeafNodes,
// with optional IEEE 754 binary16 (_HalfFloat) storage for Blender 5.x, UE5.9 SVT, and Houdini.

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace rtp::vdb {

inline constexpr std::uint64_t kVdbMagic            = 0x0000000056444220ULL; // " VDB\0\0\0\0"
inline constexpr std::uint32_t kVdbFileVersion      = 224u;
inline constexpr std::uint32_t kVdbLibMajor         = 11u;
inline constexpr std::uint32_t kVdbLibMinor         = 0u;
inline constexpr std::uint32_t kCompressNone        = 0x0u;
inline constexpr std::uint32_t kCompressActiveMask  = 0x2u;

inline constexpr std::uint8_t kMaskNoInactiveVals   = 0u; // NO_MASK_OR_INACTIVE_VALS
inline constexpr std::uint8_t kMaskAllVals          = 6u; // NO_MASK_AND_ALL_VALS

// Portable IEEE 754 binary32 -> binary16 (round-to-nearest-even)
[[nodiscard]] inline std::uint16_t float_to_half(float f) noexcept {
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(f);
    const std::uint32_t sign = (bits >> 16) & 0x8000u;
    const std::int32_t  exp  = static_cast<std::int32_t>((bits >> 23) & 0xFFu) - 127 + 15;
    std::uint32_t       mant = bits & 0x007FFFFFu;

    if (exp <= 0) {
        if (exp < -10) return static_cast<std::uint16_t>(sign);
        mant |= 0x00800000u;
        const std::uint32_t shift = static_cast<std::uint32_t>(14 - exp);
        const std::uint32_t half_m = (mant + ((1u << (shift - 1u)) - 1u) + ((mant >> shift) & 1u)) >> shift;
        return static_cast<std::uint16_t>(sign | half_m);
    }
    if (exp >= 31) {
        if (exp == 143 && mant != 0) return static_cast<std::uint16_t>(sign | 0x7E00u); // NaN
        return static_cast<std::uint16_t>(sign | 0x7C00u); // Inf
    }
    // Round to nearest even
    const std::uint32_t rounded = mant + 0x00000FFFu + ((mant >> 13) & 1u);
    if (rounded & 0x00800000u) {
        if (exp + 1 >= 31) return static_cast<std::uint16_t>(sign | 0x7C00u);
        return static_cast<std::uint16_t>(sign | static_cast<std::uint32_t>((exp + 1) << 10));
    }
    return static_cast<std::uint16_t>(sign | static_cast<std::uint32_t>(exp << 10) | (rounded >> 13));
}

namespace detail {

template <typename T>
inline void write_pod(std::ostream& os, const T& val) {
    os.write(reinterpret_cast<const char*>(&val), static_cast<std::streamsize>(sizeof(T)));
}

inline void write_vdb_string(std::ostream& os, std::string_view s) {
    const auto len = static_cast<std::uint32_t>(s.size());
    write_pod(os, len);
    if (len > 0) os.write(s.data(), static_cast<std::streamsize>(len));
}

inline void write_meta_string(std::ostream& os, std::string_view key, std::string_view val) {
    write_vdb_string(os, key);
    write_vdb_string(os, "string");
    write_vdb_string(os, val);
}

inline void write_meta_bool(std::ostream& os, std::string_view key, bool val) {
    write_vdb_string(os, key);
    write_vdb_string(os, "bool");
    const std::uint32_t len = 1u;
    const std::uint8_t  b   = val ? 1u : 0u;
    write_pod(os, len);
    write_pod(os, b);
}

inline void write_meta_vec3i(std::ostream& os, std::string_view key, const std::array<std::int32_t, 3>& v) {
    write_vdb_string(os, key);
    write_vdb_string(os, "vec3i");
    const std::uint32_t len = 12u;
    write_pod(os, len);
    write_pod(os, v[0]);
    write_pod(os, v[1]);
    write_pod(os, v[2]);
}

inline void write_meta_vec3s(std::ostream& os, std::string_view key, const std::array<float, 3>& v) {
    write_vdb_string(os, key);
    write_vdb_string(os, "vec3s");
    const std::uint32_t len = 12u;
    write_pod(os, len);
    write_pod(os, v[0]);
    write_pod(os, v[1]);
    write_pod(os, v[2]);
}

// Writes OpenVDB UniformScaleTranslateMap (version >= 219)
inline void write_uniform_scale_translate_map(std::ostream& os,
                                              double voxel_size,
                                              const std::array<double, 3>& translation) {
    const double s     = std::max(voxel_size, 1e-6);
    const double inv   = 1.0 / s;
    const double inv2  = inv * inv;
    const double inv2x = 2.0 * inv;

    write_vdb_string(os, "UniformScaleTranslateMap");
    // Order verified against mjurczyk/openvdb GridTransform.js:
    // translation, scale, voxelSize, scaleInverse, scaleInverseSq, scaleInverseDouble
    auto write_v3d = [&](double x, double y, double z) {
        write_pod(os, x);
        write_pod(os, y);
        write_pod(os, z);
    };
    write_v3d(translation[0], translation[1], translation[2]);
    write_v3d(s, s, s);
    write_v3d(s, s, s);
    write_v3d(inv, inv, inv);
    write_v3d(inv2, inv2, inv2);
    write_v3d(inv2x, inv2x, inv2x);
}

[[nodiscard]] inline std::int32_t floor_div_pow2(std::int32_t v, int shift) noexcept {
    // Arithmetic right shift for two's complement signed integers
    return v >> shift;
}

template <typename T>
struct ValueTraits;

template <>
struct ValueTraits<float> {
    static constexpr const char* tree_name_fp32 = "Tree_float_5_4_3";
    static constexpr const char* tree_name_fp16 = "Tree_float_5_4_3_HalfFloat";
    static float zero() noexcept { return 0.0f; }
    static float magnitude(float v) noexcept { return std::abs(v); }
    static void write_full(std::ostream& os, float v) { write_pod(os, v); }
    static void write_storage(std::ostream& os, float v, bool half_float) {
        if (half_float) {
            write_pod(os, float_to_half(v));
        } else {
            write_pod(os, v);
        }
    }
};

template <>
struct ValueTraits<std::array<float, 3>> {
    static constexpr const char* tree_name_fp32 = "Tree_vec3s_5_4_3";
    static constexpr const char* tree_name_fp16 = "Tree_vec3s_5_4_3_HalfFloat";
    static std::array<float, 3> zero() noexcept { return {0.0f, 0.0f, 0.0f}; }
    static float magnitude(const std::array<float, 3>& v) noexcept {
        return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    }
    static void write_full(std::ostream& os, const std::array<float, 3>& v) {
        write_pod(os, v[0]);
        write_pod(os, v[1]);
        write_pod(os, v[2]);
    }
    static void write_storage(std::ostream& os, const std::array<float, 3>& v, bool half_float) {
        if (half_float) {
            write_pod(os, float_to_half(v[0]));
            write_pod(os, float_to_half(v[1]));
            write_pod(os, float_to_half(v[2]));
        } else {
            write_full(os, v);
        }
    }
};

} // namespace detail

// Sparse Tree4 (5-4-3) grid builder accepting RTP's 8^3 Z-major bricks directly
template <typename T>
class SparseVdbGrid {
public:
    struct LeafNode {
        std::array<std::uint64_t, 8> value_mask{}; // 512 bits, X-major Z-fastest
        std::array<T, 512>           values{};     // X-major Z-fastest: (x << 6) | (y << 3) | z
    };

    struct InternalNode4 { // 16^3 = 4096 children, each covers 8^3 (total 128^3)
        std::array<std::uint64_t, 64> child_mask{};
        std::map<std::uint32_t, LeafNode> children;
    };

    struct InternalNode5 { // 32^3 = 32768 children, each covers 128^3 (total 4096^3)
        std::array<std::uint64_t, 512> child_mask{};
        std::map<std::uint32_t, InternalNode4> children;
    };

    using RootKey = std::tuple<std::int32_t, std::int32_t, std::int32_t>;

    SparseVdbGrid(std::string name,
                  T background,
                  double voxel_size,
                  std::array<double, 3> world_origin,
                  bool save_as_half_float = true,
                  std::string grid_class = "fog volume")
        : name_{std::move(name)},
          background_{background},
          voxel_size_{voxel_size},
          world_origin_{world_origin},
          save_as_half_float_{save_as_half_float},
          grid_class_{std::move(grid_class)} {}

    // Adds an RTP 8^3 brick stored in Z-major order: src_zmajor[(lz * 8 + ly) * 8 + lx].
    // Automatically transposes to OpenVDB's X-major Z-fastest leaf layout: (lx << 6) | (ly << 3) | lz.
    void add_brick_zmajor(std::int32_t bx,
                          std::int32_t by,
                          std::int32_t bz,
                          const T* src_zmajor,
                          float active_epsilon = 1e-4f) {
        const std::int32_t vx0 = bx * 8;
        const std::int32_t vy0 = by * 8;
        const std::int32_t vz0 = bz * 8;

        LeafNode leaf{};
        bool any_active = false;
        for (std::int32_t lx = 0; lx < 8; ++lx) {
            for (std::int32_t ly = 0; ly < 8; ++ly) {
                for (std::int32_t lz = 0; lz < 8; ++lz) {
                    const T& val = src_zmajor[(lz * 8 + ly) * 8 + lx];
                    const std::uint32_t vdb_off = static_cast<std::uint32_t>((lx << 6) | (ly << 3) | lz);
                    leaf.values[vdb_off] = val;

                    const bool is_active =
                        std::abs(detail::ValueTraits<T>::magnitude(val) -
                                 detail::ValueTraits<T>::magnitude(background_)) > active_epsilon;
                    if (is_active) {
                        leaf.value_mask[vdb_off >> 6] |= (1ULL << (vdb_off & 63u));
                        any_active = true;
                        update_bbox(vx0 + lx, vy0 + ly, vz0 + lz);
                    }
                }
            }
        }
        if (!any_active) return;

        const std::int32_t rx = detail::floor_div_pow2(vx0, 12) * 4096;
        const std::int32_t ry = detail::floor_div_pow2(vy0, 12) * 4096;
        const std::int32_t rz = detail::floor_div_pow2(vz0, 12) * 4096;

        const std::uint32_t l5x = static_cast<std::uint32_t>((vx0 - rx) >> 7) & 31u;
        const std::uint32_t l5y = static_cast<std::uint32_t>((vy0 - ry) >> 7) & 31u;
        const std::uint32_t l5z = static_cast<std::uint32_t>((vz0 - rz) >> 7) & 31u;
        const std::uint32_t l5_off = (l5x << 10) | (l5y << 5) | l5z;

        const std::uint32_t l4x = static_cast<std::uint32_t>((vx0 - rx) >> 3) & 15u;
        const std::uint32_t l4y = static_cast<std::uint32_t>((vy0 - ry) >> 3) & 15u;
        const std::uint32_t l4z = static_cast<std::uint32_t>((vz0 - rz) >> 3) & 15u;
        const std::uint32_t l4_off = (l4x << 8) | (l4y << 4) | l4z;

        auto& n5 = root_children_[RootKey{rx, ry, rz}];
        n5.child_mask[l5_off >> 6] |= (1ULL << (l5_off & 63u));

        auto& n4 = n5.children[l5_off];
        n4.child_mask[l4_off >> 6] |= (1ULL << (l4_off & 63u));
        n4.children[l4_off] = std::move(leaf);
        ++leaf_count_;
    }

    [[nodiscard]] std::uint32_t leaf_count() const noexcept { return leaf_count_; }

    void write_to_stream(std::ostream& os) const {
        // 1. GridDescriptor header
        detail::write_vdb_string(os, name_);
        detail::write_vdb_string(os, save_as_half_float_
            ? detail::ValueTraits<T>::tree_name_fp16
            : detail::ValueTraits<T>::tree_name_fp32);
        detail::write_vdb_string(os, ""); // instanceParentName (v >= 216)

        const auto offsets_pos = os.tellp();
        const std::int64_t zero64 = 0;
        detail::write_pod(os, zero64); // gridBufferPosition
        detail::write_pod(os, zero64); // blockBufferPosition
        detail::write_pod(os, zero64); // endBufferPosition

        const auto grid_buf_pos = static_cast<std::int64_t>(os.tellp());

        // 2. Compression flags (v >= 222): COMPRESS_ACTIVE_MASK allows 0-byte InternalNode buffers
        detail::write_pod(os, kCompressActiveMask);

        // 3. Grid metadata (exact tree-derived bounding boxes)
        const std::array<std::int32_t, 3> bmin = has_bbox_ ? bbox_min_ : std::array<std::int32_t, 3>{0, 0, 0};
        const std::array<std::int32_t, 3> bmax = has_bbox_ ? bbox_max_ : std::array<std::int32_t, 3>{0, 0, 0};
        const std::array<float, 3> wmin{
            static_cast<float>(world_origin_[0] + static_cast<double>(bmin[0]) * voxel_size_),
            static_cast<float>(world_origin_[1] + static_cast<double>(bmin[1]) * voxel_size_),
            static_cast<float>(world_origin_[2] + static_cast<double>(bmin[2]) * voxel_size_),
        };
        const std::array<float, 3> wmax{
            static_cast<float>(world_origin_[0] + static_cast<double>(bmax[0] + 1) * voxel_size_),
            static_cast<float>(world_origin_[1] + static_cast<double>(bmax[1] + 1) * voxel_size_),
            static_cast<float>(world_origin_[2] + static_cast<double>(bmax[2] + 1) * voxel_size_),
        };

        const std::uint32_t meta_count = 8u;
        detail::write_pod(os, meta_count);
        detail::write_meta_string(os, "class", grid_class_);
        detail::write_meta_vec3i(os, "file_bbox_max", bmax);
        detail::write_meta_vec3i(os, "file_bbox_min", bmin);
        detail::write_meta_string(os, "file_compression", "none");
        detail::write_meta_bool(os, "is_saved_as_half_float", save_as_half_float_);
        detail::write_meta_string(os, "name", name_);
        detail::write_meta_vec3s(os, "world_bbox_max", wmax);
        detail::write_meta_vec3s(os, "world_bbox_min", wmin);

        // 4. GridTransform
        detail::write_uniform_scale_translate_map(os, voxel_size_, world_origin_);

        // 5. Tree topology pass
        const std::uint32_t topology_buffer_count = 1u;
        detail::write_pod(os, topology_buffer_count);

        // RootNode: background (always full precision), numTiles=0, numChildren
        detail::ValueTraits<T>::write_full(os, background_);
        const std::uint32_t num_tiles = 0u;
        const auto num_children = static_cast<std::uint32_t>(root_children_.size());
        detail::write_pod(os, num_tiles);
        detail::write_pod(os, num_children);

        static const std::array<std::uint64_t, 512> kZeroMask5{};
        static const std::array<std::uint64_t, 64>  kZeroMask4{};

        for (const auto& [rkey, n5] : root_children_) {
            detail::write_pod(os, std::get<0>(rkey));
            detail::write_pod(os, std::get<1>(rkey));
            detail::write_pod(os, std::get<2>(rkey));

            // InternalNode<5>: childMask (4096 B), valueMask (4096 B, all 0), metadata=0, 0 value bytes
            os.write(reinterpret_cast<const char*>(n5.child_mask.data()), 4096);
            os.write(reinterpret_cast<const char*>(kZeroMask5.data()), 4096);
            detail::write_pod(os, kMaskNoInactiveVals);

            // Children in ascending bit-offset order (std::map guarantees ascending key order)
            for (const auto& [l5_off, n4] : n5.children) {
                (void)l5_off;
                // InternalNode<4>: childMask (512 B), valueMask (512 B, all 0), metadata=0, 0 value bytes
                os.write(reinterpret_cast<const char*>(n4.child_mask.data()), 512);
                os.write(reinterpret_cast<const char*>(kZeroMask4.data()), 512);
                detail::write_pod(os, kMaskNoInactiveVals);

                for (const auto& [l4_off, leaf] : n4.children) {
                    (void)l4_off;
                    // LeafNode<3> topology pass: 64-byte valueMask only
                    os.write(reinterpret_cast<const char*>(leaf.value_mask.data()), 64);
                }
            }
        }

        // 6. Leaf value buffers pass (exact same depth-first ascending traversal)
        const auto block_buf_pos = static_cast<std::int64_t>(os.tellp());
        for (const auto& [rkey, n5] : root_children_) {
            (void)rkey;
            for (const auto& [l5_off, n4] : n5.children) {
                (void)l5_off;
                for (const auto& [l4_off, leaf] : n4.children) {
                    (void)l4_off;
                    os.write(reinterpret_cast<const char*>(leaf.value_mask.data()), 64);
                    detail::write_pod(os, kMaskAllVals);
                    for (std::size_t i = 0; i < 512u; ++i) {
                        detail::ValueTraits<T>::write_storage(os, leaf.values[i], save_as_half_float_);
                    }
                }
            }
        }

        const auto end_buf_pos = static_cast<std::int64_t>(os.tellp());

        // 7. Backpatch the three 64-bit grid offsets
        os.seekp(offsets_pos);
        detail::write_pod(os, grid_buf_pos);
        detail::write_pod(os, block_buf_pos);
        detail::write_pod(os, end_buf_pos);
        os.seekp(end_buf_pos);
    }

private:
    void update_bbox(std::int32_t x, std::int32_t y, std::int32_t z) noexcept {
        if (!has_bbox_) {
            bbox_min_ = {x, y, z};
            bbox_max_ = {x, y, z};
            has_bbox_ = true;
        } else {
            bbox_min_[0] = std::min(bbox_min_[0], x);
            bbox_min_[1] = std::min(bbox_min_[1], y);
            bbox_min_[2] = std::min(bbox_min_[2], z);
            bbox_max_[0] = std::max(bbox_max_[0], x);
            bbox_max_[1] = std::max(bbox_max_[1], y);
            bbox_max_[2] = std::max(bbox_max_[2], z);
        }
    }

    std::string                 name_;
    T                           background_;
    double                      voxel_size_{0.05};
    std::array<double, 3>       world_origin_{0.0, 0.0, 0.0};
    bool                        save_as_half_float_{true};
    std::string                 grid_class_{"fog volume"};
    bool                        has_bbox_{false};
    std::array<std::int32_t, 3> bbox_min_{0, 0, 0};
    std::array<std::int32_t, 3> bbox_max_{0, 0, 0};
    std::uint32_t               leaf_count_{0};
    std::map<RootKey, InternalNode5> root_children_;
};

// Multi-grid OpenVDB (.vdb) file writer
class VdbFileWriter {
public:
    static bool write(const std::filesystem::path& path,
                      const std::vector<const SparseVdbGrid<float>*>& float_grids,
                      const std::vector<const SparseVdbGrid<std::array<float, 3>>*>& vec3_grids,
                      std::string_view uuid_36 = "52545032-3032-4630-8000-000000000001") {
        std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
        if (!ofs) return false;

        // OpenVDB v224 file header
        detail::write_pod(ofs, kVdbMagic);
        detail::write_pod(ofs, kVdbFileVersion);
        detail::write_pod(ofs, kVdbLibMajor);
        detail::write_pod(ofs, kVdbLibMinor);
        const std::uint8_t has_grid_offsets = 1u;
        detail::write_pod(ofs, has_grid_offsets);

        // Exactly 36 ASCII bytes, no length prefix
        char uuid_buf[36]{};
        for (std::size_t i = 0; i < 36u; ++i) {
            uuid_buf[i] = (i < uuid_36.size()) ? uuid_36[i] : '0';
        }
        ofs.write(uuid_buf, 36);

        // File metadata count = 1 ("creator")
        const std::uint32_t file_meta_count = 1u;
        detail::write_pod(ofs, file_meta_count);
        detail::write_meta_string(ofs, "creator", "RealTimeParticle (2026)");

        // Grid count
        const auto total_grids = static_cast<std::uint32_t>(float_grids.size() + vec3_grids.size());
        detail::write_pod(ofs, total_grids);

        for (const auto* g : float_grids) {
            if (g) g->write_to_stream(ofs);
        }
        for (const auto* g : vec3_grids) {
            if (g) g->write_to_stream(ofs);
        }
        return ofs.good();
    }
};

// -----------------------------------------------------------------------------
// Standard 3D Gaussian Splatting (.ply) Binary Exporter (inspired by 3merillon/mote)
// -----------------------------------------------------------------------------

struct GaussianSplatRecord {
    float px{0.0f}, py{0.0f}, pz{0.0f};
    float nx{0.0f}, ny{1.0f}, nz{0.0f};
    float rgb_r{0.8f}, rgb_g{0.8f}, rgb_b{0.8f}; // Linear color + emission
    float opacity{0.5f};                          // [0.01 .. 0.99]
    float sx{0.05f}, sy{0.05f}, sz{0.05f};       // World-space Gaussian radii
    float rw{1.0f}, rx{0.0f}, ry{0.0f}, rz{0.0f}; // Unit quaternion
};

inline bool write_3dgs_ply(const std::filesystem::path& path,
                           const std::vector<GaussianSplatRecord>& splats) {
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;

    ofs << "ply\n"
        << "format binary_little_endian 1.0\n"
        << "comment RealTimeParticle (2026) Density-Field 3D Gaussian Splats\n"
        << "element vertex " << splats.size() << "\n"
        << "property float x\nproperty float y\nproperty float z\n"
        << "property float nx\nproperty float ny\nproperty float nz\n"
        << "property float f_dc_0\nproperty float f_dc_1\nproperty float f_dc_2\n"
        << "property float opacity\n"
        << "property float scale_0\nproperty float scale_1\nproperty float scale_2\n"
        << "property float rot_0\nproperty float rot_1\nproperty float rot_2\nproperty float rot_3\n"
        << "end_header\n";

    constexpr float kInvC0 = 1.0f / 0.28209479177387814f;
    for (const auto& s : splats) {
        const float op = std::clamp(s.opacity, 0.005f, 0.995f);
        const float logit_op = std::log(op / (1.0f - op));
        const float rec[17] = {
            s.px, s.py, s.pz,
            s.nx, s.ny, s.nz,
            (s.rgb_r - 0.5f) * kInvC0,
            (s.rgb_g - 0.5f) * kInvC0,
            (s.rgb_b - 0.5f) * kInvC0,
            logit_op,
            std::log(std::max(s.sx, 1e-4f)),
            std::log(std::max(s.sy, 1e-4f)),
            std::log(std::max(s.sz, 1e-4f)),
            s.rw, s.rx, s.ry, s.rz
        };
        ofs.write(reinterpret_cast<const char*>(rec), static_cast<std::streamsize>(sizeof(rec)));
    }
    return ofs.good();
}

} // namespace rtp::vdb
