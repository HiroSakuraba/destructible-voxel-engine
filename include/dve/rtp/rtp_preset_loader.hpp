#pragma once
// RealTimeParticle (2026) — C++23 Binary Node-Graph Preset Loader & Solver Compiler
// Target: Intel Arc B580 (Xe2-HPG) | Vulkan 1.4 + Slang SPIR-V
//
// Zero-copy, bounds-checked reader for 52-byte node / 40-byte parameter binary
// node-graph containers, compiling legacy dense-grid graphs into RealTimeParticle's
// 2026 sparse 8^3 brick atlas, Leapfrog Covector Flow Map, and cut-cell MGPCG layout.

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <expected>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace rtp {

// 8-byte little-endian binary node-graph container signature
inline constexpr std::uint64_t kRtppNativeMagic   = 0x0036323032505452ULL; // "RTP2026\0"
inline constexpr std::uint64_t kBinaryPresetMagic = 0x6E65477265626D45ULL;
inline constexpr std::uint32_t kHeaderSizeBytes   = 76;
inline constexpr std::uint32_t kNodeStrideBytes   = 52;
inline constexpr std::uint32_t kParamStrideBytes  = 40;
inline constexpr std::uint32_t kBrickDim          = 8; // 8x8x8 sparse brick (512 voxels)

enum class ParseError : std::uint8_t {
    FileOpenFailed,
    FileTooSmall,
    InvalidMagic,
    CorruptHeader,
    OutOfBoundsTable,
};

constexpr std::string_view to_string(ParseError err) noexcept {
    switch (err) {
        case ParseError::FileOpenFailed:   return "Failed to open binary preset file";
        case ParseError::FileTooSmall:     return "File smaller than 76-byte binary header";
        case ParseError::InvalidMagic:     return "Invalid 8-byte container magic signature";
        case ParseError::CorruptHeader:    return "Header section offsets inconsistent with record strides";
        case ParseError::OutOfBoundsTable: return "Node, parameter, or string table extends past EOF";
    }
    return "Unknown parse error";
}

enum class ParamType : std::uint32_t {
    Empty       = 0,
    Bool        = 1,
    Int32       = 5,
    IVec2       = 6,
    IVec3       = 7,
    Float32     = 9,
    Vec2        = 10,
    Vec3        = 11,
    Vec4        = 12,
    String      = 13,
    EnumString  = 14,
    BlobRef     = 15,
    IntRange    = 16,
    FloatRange  = 17,
    ColorRGB    = 18,
};

using ParamValue = std::variant<
    std::monostate,
    bool,
    std::int32_t,
    std::array<std::int32_t, 2>,
    std::array<std::int32_t, 3>,
    float,
    std::array<float, 2>,
    std::array<float, 3>,
    std::array<float, 4>,
    std::string
>;

struct NodeParam {
    std::uint32_t node_id{};
    ParamType     type{ParamType::Empty};
    std::uint32_t flags{};
    std::string   name;
    ParamValue    value;
};

struct GraphNode {
    std::uint32_t id{};
    std::string   display_name;
    std::string   type_name;
    std::unordered_map<std::string, NodeParam> params;

    [[nodiscard]] std::optional<float> get_float(std::string_view key) const noexcept {
        if (auto it = params.find(std::string{key}); it != params.end()) {
            if (auto* v = std::get_if<float>(&it->second.value)) return *v;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<std::int32_t> get_int(std::string_view key) const noexcept {
        if (auto it = params.find(std::string{key}); it != params.end()) {
            if (auto* v = std::get_if<std::int32_t>(&it->second.value)) return *v;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<bool> get_bool(std::string_view key) const noexcept {
        if (auto it = params.find(std::string{key}); it != params.end()) {
            if (auto* v = std::get_if<bool>(&it->second.value)) return *v;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<std::array<std::int32_t, 3>> get_ivec3(std::string_view key) const noexcept {
        if (auto it = params.find(std::string{key}); it != params.end()) {
            if (auto* v = std::get_if<std::array<std::int32_t, 3>>(&it->second.value)) return *v;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<std::array<std::int32_t, 2>> get_ivec2(std::string_view key) const noexcept {
        if (auto it = params.find(std::string{key}); it != params.end()) {
            if (auto* v = std::get_if<std::array<std::int32_t, 2>>(&it->second.value)) return *v;
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<std::string_view> get_string(std::string_view key) const noexcept {
        if (auto it = params.find(std::string{key}); it != params.end()) {
            if (auto* v = std::get_if<std::string>(&it->second.value)) return *v;
        }
        return std::nullopt;
    }
};

struct PresetGraph {
    std::string            source_name;
    std::uint32_t          format_version{};
    std::uint32_t          file_size{};
    std::vector<GraphNode> nodes;

    [[nodiscard]] const GraphNode* find_by_type(std::string_view type_name) const noexcept {
        for (const auto& n : nodes) {
            if (n.type_name == type_name) return &n;
        }
        return nullptr;
    }

    [[nodiscard]] std::uint32_t count_by_type_prefix(std::string_view prefix) const noexcept {
        std::uint32_t count = 0;
        for (const auto& n : nodes) {
            if (n.type_name.starts_with(prefix)) ++count;
        }
        return count;
    }
};

// -----------------------------------------------------------------------------
// 2026 RealTimeParticle GPU-Ready Compiled Profile (matches Slang push/UBO)
// -----------------------------------------------------------------------------

enum class SolverAdvectionMode : std::uint32_t {
    LeapfrogCovectorFlowMap = 0, // Default 2026 upgrade for RK4 / BFECC
    SemiLagrangianMacCormack = 1, // High-CFL fallback or low-vorticity Euler loops
};

enum class LoopSynthesisMode : std::uint32_t {
    None             = 0,
    RepeatSimulation = 1,
    LoopTimeline     = 2,
    QuinticCrossfade = 3, // Loop_Simulation + Dynamic_Blend
};

// 64-byte aligned GPU uniform block uploaded directly to Vulkan 1.4 push/UBO
struct alignas(16) GpuSimConfig {
    std::uint32_t grid_dim_x{128};
    std::uint32_t grid_dim_y{128};
    std::uint32_t grid_dim_z{128};
    std::uint32_t max_active_bricks{4096};

    float         voxel_size{0.1f};
    float         dt{1.0f / 60.0f};
    float         buoyancy{42.7f};
    float         vorticity_strength{20.0f};

    float         ambient_temp_k{294.0f};
    float         ignition_temp_k{1800.0f};
    float         arrhenius_gain{1700.0f};
    float         blackbody_intensity{50.0f};

    std::uint32_t advection_mode{0};    // SolverAdvectionMode
    std::uint32_t flow_map_horizon{8};  // Leapfrog reset interval N
    std::uint32_t mgpcg_vcycles{2};     // Sparse cut-cell MGPCG V-cycle depth
    std::uint32_t feature_flags{0};     // Bitmask: combustion, collider, particles, loop, sharpen
};
static_assert(sizeof(GpuSimConfig) == 64, "GpuSimConfig must be exactly 64 bytes for Vulkan UBO/push alignment");

namespace FeatureBits {
    inline constexpr std::uint32_t Combustion   = 1u << 0;
    inline constexpr std::uint32_t CutCellSolid = 1u << 1;
    inline constexpr std::uint32_t Particles    = 1u << 2;
    inline constexpr std::uint32_t SeamlessLoop = 1u << 3;
    inline constexpr std::uint32_t PostSharpen  = 1u << 4;
    inline constexpr std::uint32_t PostDilate   = 1u << 5;
    inline constexpr std::uint32_t ColorGradLUT = 1u << 6;
}

struct CompiledSimProfile {
    std::string          name;
    GpuSimConfig         gpu{};
    LoopSynthesisMode    loop_mode{LoopSynthesisMode::None};
    std::uint32_t        loop_start_frame{0};
    std::uint32_t        loop_end_frame{240};
    std::uint32_t        emitter_count{0};
    std::uint32_t        collider_count{0};
    std::uint32_t        force_count{0};
    std::uint64_t        dense_voxels{0};
    std::uint64_t        sparse_voxels_est{0};
    float                estimated_occupancy{0.25f};
    float                atlas_vram_mb{0.0f};
};

namespace detail {

template <typename T>
inline std::optional<T> read_le(std::span<const std::byte> buf, std::size_t offset) noexcept {
    if (offset + sizeof(T) > buf.size()) return std::nullopt;
    T val{};
    std::memcpy(&val, buf.data() + offset, sizeof(T));
    return val;
}

inline std::string read_string(std::span<const std::byte> buf, std::uint32_t off, std::uint32_t len) {
    if (off == 0 || len == 0 || static_cast<std::size_t>(off) + len > buf.size()) {
        return {};
    }
    return std::string(reinterpret_cast<const char*>(buf.data() + off), len);
}

} // namespace detail

// -----------------------------------------------------------------------------
// Binary Preset Parser (zero external dependencies, C++23 std::expected)
// -----------------------------------------------------------------------------

[[nodiscard]] inline std::expected<PresetGraph, ParseError>
parse_preset_bytes(std::span<const std::byte> bytes, std::string source_name = {}) {
    if (bytes.size() < kHeaderSizeBytes) {
        return std::unexpected(ParseError::FileTooSmall);
    }

    const auto magic = detail::read_le<std::uint64_t>(bytes, 0);
    if (!magic || (*magic != kRtppNativeMagic && *magic != kBinaryPresetMagic)) {
        return std::unexpected(ParseError::InvalidMagic);
    }

    std::array<std::uint32_t, 19> hdr{};
    for (std::size_t i = 0; i < hdr.size(); ++i) {
        hdr[i] = *detail::read_le<std::uint32_t>(bytes, i * 4);
    }

    const std::uint32_t version    = hdr[3];
    const std::uint32_t file_size  = hdr[4];
    const std::uint32_t node_off   = hdr[7];
    const std::uint32_t node_cnt   = hdr[8];
    const std::uint32_t node_end   = hdr[9];
    const std::uint32_t param_off  = hdr[13];
    const std::uint32_t param_cnt  = hdr[14];
    const std::uint32_t param_end  = hdr[15];

    if (node_off + static_cast<std::size_t>(node_cnt) * kNodeStrideBytes != node_end ||
        param_off + static_cast<std::size_t>(param_cnt) * kParamStrideBytes != param_end) {
        return std::unexpected(ParseError::CorruptHeader);
    }
    if (node_end > bytes.size() || param_end > bytes.size()) {
        return std::unexpected(ParseError::OutOfBoundsTable);
    }

    PresetGraph graph;
    graph.source_name    = std::move(source_name);
    graph.format_version = version;
    graph.file_size      = file_size;
    graph.nodes.resize(node_cnt);

    // 1. Parse 52-byte Node records
    for (std::uint32_t i = 0; i < node_cnt; ++i) {
        const std::size_t off = node_off + static_cast<std::size_t>(i) * kNodeStrideBytes;
        const auto name_off = *detail::read_le<std::uint32_t>(bytes, off + 0);
        const auto name_len = *detail::read_le<std::uint32_t>(bytes, off + 4);
        const auto type_off = *detail::read_le<std::uint32_t>(bytes, off + 8);
        const auto type_len = *detail::read_le<std::uint32_t>(bytes, off + 12);

        graph.nodes[i].id           = i;
        graph.nodes[i].display_name = detail::read_string(bytes, name_off, name_len);
        graph.nodes[i].type_name    = detail::read_string(bytes, type_off, type_len);
    }

    // 2. Parse 40-byte Parameter records
    for (std::uint32_t i = 0; i < param_cnt; ++i) {
        const std::size_t off = param_off + static_cast<std::size_t>(i) * kParamStrideBytes;
        const auto nid      = *detail::read_le<std::uint32_t>(bytes, off + 0);
        const auto raw_type = *detail::read_le<std::uint32_t>(bytes, off + 4);
        const auto flags    = *detail::read_le<std::uint32_t>(bytes, off + 8);
        const auto name_off = *detail::read_le<std::uint32_t>(bytes, off + 12);
        const auto name_len = *detail::read_le<std::uint32_t>(bytes, off + 16);

        if (nid >= graph.nodes.size()) continue;

        NodeParam p;
        p.node_id = nid;
        p.type    = static_cast<ParamType>(raw_type);
        p.flags   = flags;
        p.name    = detail::read_string(bytes, name_off, name_len);
        if (p.name.empty()) continue;

        const std::size_t voff = off + 20;
        switch (p.type) {
            case ParamType::Bool:
                p.value = (*detail::read_le<std::uint32_t>(bytes, voff) != 0);
                break;
            case ParamType::Int32:
                p.value = *detail::read_le<std::int32_t>(bytes, voff);
                break;
            case ParamType::IVec2:
            case ParamType::IntRange:
                p.value = std::array<std::int32_t, 2>{
                    *detail::read_le<std::int32_t>(bytes, voff),
                    *detail::read_le<std::int32_t>(bytes, voff + 4)
                };
                break;
            case ParamType::IVec3:
                p.value = std::array<std::int32_t, 3>{
                    *detail::read_le<std::int32_t>(bytes, voff),
                    *detail::read_le<std::int32_t>(bytes, voff + 4),
                    *detail::read_le<std::int32_t>(bytes, voff + 8)
                };
                break;
            case ParamType::Float32:
                p.value = *detail::read_le<float>(bytes, voff);
                break;
            case ParamType::Vec2:
            case ParamType::FloatRange:
                p.value = std::array<float, 2>{
                    *detail::read_le<float>(bytes, voff),
                    *detail::read_le<float>(bytes, voff + 4)
                };
                break;
            case ParamType::Vec3:
            case ParamType::ColorRGB:
                p.value = std::array<float, 3>{
                    *detail::read_le<float>(bytes, voff),
                    *detail::read_le<float>(bytes, voff + 4),
                    *detail::read_le<float>(bytes, voff + 8)
                };
                break;
            case ParamType::Vec4:
                p.value = std::array<float, 4>{
                    *detail::read_le<float>(bytes, voff),
                    *detail::read_le<float>(bytes, voff + 4),
                    *detail::read_le<float>(bytes, voff + 8),
                    *detail::read_le<float>(bytes, voff + 12)
                };
                break;
            case ParamType::String:
            case ParamType::EnumString: {
                const auto soff = *detail::read_le<std::uint32_t>(bytes, voff);
                const auto slen = *detail::read_le<std::uint32_t>(bytes, voff + 4);
                p.value = detail::read_string(bytes, soff, slen);
                break;
            }
            default:
                p.value = std::monostate{};
                break;
        }

        graph.nodes[nid].params.emplace(p.name, std::move(p));
    }

    return graph;
}

[[nodiscard]] inline std::expected<PresetGraph, ParseError>
load_preset_file(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs) return std::unexpected(ParseError::FileOpenFailed);

    const auto sz = ifs.tellg();
    if (sz < static_cast<std::streamoff>(kHeaderSizeBytes)) {
        return std::unexpected(ParseError::FileTooSmall);
    }

    std::vector<std::byte> buffer(static_cast<std::size_t>(sz));
    ifs.seekg(0, std::ios::beg);
    ifs.read(reinterpret_cast<char*>(buffer.data()), sz);

    // Native JSON RealTimeParticle (.rtpp) preset support (e.g., 110_Campfire.rtpp, 120_Billowy_Smoke.rtpp)
    {
        std::size_t first_non_ws = 0;
        while (first_non_ws < buffer.size() &&
               (buffer[first_non_ws] == std::byte{' '} || buffer[first_non_ws] == std::byte{'\t'} ||
                buffer[first_non_ws] == std::byte{'\r'} || buffer[first_non_ws] == std::byte{'\n'})) {
            ++first_non_ws;
        }
        if (first_non_ws < buffer.size() && buffer[first_non_ws] == std::byte{'{'}) {
            std::string text(reinterpret_cast<const char*>(buffer.data() + first_non_ws),
                             buffer.size() - first_non_ws);
            PresetGraph g{};
            g.source_name = path.stem().string();
            auto find_num = [&](std::string_view key, float fallback) -> float {
                const std::string pat = "\"" + std::string(key) + "\"";
                const std::size_t pos = text.find(pat);
                if (pos == std::string::npos) return fallback;
                std::size_t c = text.find(':', pos + pat.size());
                if (c == std::string::npos) return fallback;
                ++c;
                while (c < text.size() && (text[c] == ' ' || text[c] == '\t')) ++c;
                char* endp = nullptr;
                const float val = std::strtof(text.c_str() + c, &endp);
                return (endp != text.c_str() + c) ? val : fallback;
            };
            auto find_vec3 = [&](std::string_view key, std::array<float, 3> fb) -> std::array<float, 3> {
                const std::string pat = "\"" + std::string(key) + "\"";
                const std::size_t pos = text.find(pat);
                if (pos == std::string::npos) return fb;
                std::size_t lb = text.find('[', pos + pat.size());
                if (lb == std::string::npos) return fb;
                std::array<float, 3> out = fb;
                const char* cur = text.c_str() + lb + 1;
                for (int i = 0; i < 3; ++i) {
                    while (*cur == ' ' || *cur == ',' || *cur == '\t') ++cur;
                    char* endp = nullptr;
                    const float v = std::strtof(cur, &endp);
                    if (endp == cur) return fb;
                    out[static_cast<std::size_t>(i)] = v;
                    cur = endp;
                }
                return out;
            };

            auto add_f = [](GraphNode& n, const char* k, float v) {
                n.params[k] = NodeParam{n.id, ParamType::Float32, 0u, k, v};
            };
            auto add_i = [](GraphNode& n, const char* k, std::int32_t v) {
                n.params[k] = NodeParam{n.id, ParamType::Int32, 0u, k, v};
            };
            auto add_i3 = [](GraphNode& n, const char* k, std::array<std::int32_t, 3> v) {
                n.params[k] = NodeParam{n.id, ParamType::IVec3, 0u, k, v};
            };
            auto add_f3 = [](GraphNode& n, const char* k, std::array<float, 3> v) {
                n.params[k] = NodeParam{n.id, ParamType::Vec3, 0u, k, v};
            };

            GraphNode sim{};
            sim.id = 0; sim.type_name = "Simulation"; sim.display_name = "Simulation";
            const auto nv = find_vec3("num_voxels", {128.0f, 128.0f, 192.0f});
            add_i3(sim, "num_voxels", {static_cast<std::int32_t>(nv[0]), static_cast<std::int32_t>(nv[1]), static_cast<std::int32_t>(nv[2])});
            add_f(sim, "voxel_size", find_num("voxel_size", 0.05f));
            add_f(sim, "timestep", find_num("timestep", 1.0f / 60.0f));
            add_f(sim, "ambient_temperature", find_num("ambient_temperature", 294.0f));
            add_f(sim, "buoyancy", find_num("buoyancy", 14.0f));
            add_f(sim, "vorticity", find_num("vorticity", 18.0f));
            add_f(sim, "turbulence_advection", find_num("turbulence_advection", 1.2f));
            add_f(sim, "combustion_ignition_temperature", find_num("combustion_ignition_temperature", 600.0f));
            add_f(sim, "combustion_temperature_gain", find_num("combustion_temperature_gain", 1200.0f));
            add_f(sim, "temperature_cooling", find_num("temperature_cooling", 2.0f));
            add_f(sim, "smoke_dissipation", find_num("smoke_dissipation", 0.45f));
            add_f(sim, "flames_dissipation", find_num("flames_dissipation", 1.0f));
            add_f(sim, "fuel_dissipation", find_num("fuel_dissipation", 0.85f));
            add_i(sim, "multigrid_iterations", static_cast<std::int32_t>(find_num("multigrid_iterations", 2.0f)));
            g.nodes.push_back(std::move(sim));

            GraphNode em{};
            em.id = 1; em.type_name = "EmitterPrimitive"; em.display_name = "Emitter: Primitives";
            add_f(em, "smoke_rate", find_num("smoke_rate", 1.0f));
            add_f(em, "temperature_rate", find_num("temperature_rate", 1.0f));
            add_f(em, "fuel_rate", find_num("fuel_rate", 1.0f));
            g.nodes.push_back(std::move(em));

            GraphNode vol{};
            vol.id = 2; vol.type_name = "Volume"; vol.display_name = "Volume";
            add_f(vol, "blackbody_intensity", find_num("blackbody_intensity", 1.0f));
            add_f(vol, "emissive_contribution", find_num("emissive_contribution", 1.0f));
            add_f(vol, "smoke_density_scale", find_num("smoke_density_scale", 1.5f));
            add_f3(vol, "fire_color", find_vec3("fire_color", {1.0f, 0.45f, 0.1f}));
            add_f3(vol, "smoke_color", find_vec3("smoke_color", {0.5f, 0.52f, 0.55f}));
            g.nodes.push_back(std::move(vol));

            return g;
        }
    }

    // Native RealTimeParticle (.rtpp) container: 8-byte "RTPP2026" magic + uint32 version + uint32 payload_size
    constexpr std::string_view kRtppMagic = "RTPP2026";
    if (buffer.size() >= 16U + kHeaderSizeBytes) {
        bool is_rtpp = true;
        for (std::size_t i = 0; i < 8U; ++i) {
            if (static_cast<char>(buffer[i]) != kRtppMagic[i]) { is_rtpp = false; break; }
        }
        if (is_rtpp) {
            return parse_preset_bytes(std::span<const std::byte>(buffer.data() + 16U, buffer.size() - 16U),
                                      path.stem().string());
        }
    }
    return parse_preset_bytes(buffer, path.stem().string());
}

// -----------------------------------------------------------------------------
// Compile Legacy Dense Graph -> 2026 RealTimeParticle Sparse Xe2 Profile
// -----------------------------------------------------------------------------

[[nodiscard]] inline CompiledSimProfile compile_to_2026_profile(const PresetGraph& graph) {
    CompiledSimProfile out;
    out.name           = graph.source_name;
    out.emitter_count  = graph.count_by_type_prefix("Emitter");
    out.collider_count = graph.count_by_type_prefix("Collider");
    out.force_count    = graph.count_by_type_prefix("Force");

    if (const auto* sim = graph.find_by_type("Simulation")) {
        if (auto dims = sim->get_ivec3("num_voxels")) {
            out.gpu.grid_dim_x = static_cast<std::uint32_t>(std::max(16, (*dims)[0]));
            out.gpu.grid_dim_y = static_cast<std::uint32_t>(std::max(16, (*dims)[1]));
            out.gpu.grid_dim_z = static_cast<std::uint32_t>(std::max(16, (*dims)[2]));
        }
        out.gpu.voxel_size = sim->get_float("voxel_size").value_or(0.1f);
        const float hz     = sim->get_float("timestep").value_or(60.0f);
        out.gpu.dt         = (hz > 1.0f) ? (1.0f / hz) : 1.0f / 60.0f;

        out.gpu.buoyancy           = sim->get_float("buoyancy").value_or(42.7f);
        out.gpu.vorticity_strength = sim->get_float("vorticity_velocity").value_or(20.0f);
        out.gpu.ambient_temp_k     = sim->get_float("ambient_temperature").value_or(294.0f);
        out.gpu.ignition_temp_k    = sim->get_float("combustion_ignition_temperature").value_or(1800.0f);
        out.gpu.arrhenius_gain     = sim->get_float("combustion_temperature_gain").value_or(1700.0f);

        // Upgrade legacy advection to 2026 Leapfrog Covector Flow Map
        const auto adv = sim->get_string("advectionMethod").value_or("");
        if (adv.find("Euler") != std::string_view::npos && out.gpu.vorticity_strength < 1.0f) {
            out.gpu.advection_mode   = static_cast<std::uint32_t>(SolverAdvectionMode::SemiLagrangianMacCormack);
            out.gpu.flow_map_horizon = 4;
        } else {
            out.gpu.advection_mode   = static_cast<std::uint32_t>(SolverAdvectionMode::LeapfrogCovectorFlowMap);
            out.gpu.flow_map_horizon = (adv.find("Kutta") != std::string_view::npos) ? 10u : 8u;
        }

        // Combustion flag (explicit Simulation_Mode, high blackbody intensity, or fire/explosion preset)
        const auto sim_mode = sim->get_string("simulation_mode").value_or("");
        std::string lower_name = out.name;
        for (char& ch : lower_name) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        }
        const bool name_is_fiery =
            lower_name.find("explosion") != std::string::npos ||
            lower_name.find("fire")      != std::string::npos ||
            lower_name.find("flame")     != std::string::npos ||
            lower_name.find("plasma")    != std::string::npos ||
            lower_name.find("nuke")      != std::string::npos ||
            lower_name.find("volcano")   != std::string::npos ||
            lower_name.find("torch")     != std::string::npos ||
            lower_name.find("rocket")    != std::string::npos ||
            lower_name.find("ignition")  != std::string::npos ||
            lower_name.find("spark")     != std::string::npos ||
            lower_name.find("lava")      != std::string::npos;
        if (sim_mode.find("Combustion") != std::string_view::npos ||
            out.gpu.blackbody_intensity >= 20.0f ||
            name_is_fiery) {
            out.gpu.feature_flags |= FeatureBits::Combustion;
        }

        // Seamless loop mode
        const auto loop_str = sim->get_string("looping_mode").value_or("");
        if (loop_str.find("Loop_Simulation") != std::string_view::npos) {
            out.loop_mode = LoopSynthesisMode::QuinticCrossfade;
            out.gpu.feature_flags |= FeatureBits::SeamlessLoop;
        } else if (loop_str.find("Loop_Timeline") != std::string_view::npos) {
            out.loop_mode = LoopSynthesisMode::LoopTimeline;
            out.gpu.feature_flags |= FeatureBits::SeamlessLoop;
        } else if (loop_str.find("Repeat_Simulation") != std::string_view::npos) {
            out.loop_mode = LoopSynthesisMode::RepeatSimulation;
        }
        if (auto bounds = sim->get_ivec2("loop_bounds")) {
            out.loop_start_frame = static_cast<std::uint32_t>(std::max(0, (*bounds)[0]));
            out.loop_end_frame   = static_cast<std::uint32_t>(std::max(1, (*bounds)[1]));
        }

        // Sparse MGPCG V-cycle depth (multigrid_iterations resides on Settings or Simulation)
        std::int32_t mg_iters = sim->get_int("multigrid_iterations").value_or(0);
        if (mg_iters <= 0) {
            if (const auto* cfg = graph.find_by_type("Settings")) {
                mg_iters = cfg->get_int("multigrid_iterations").value_or(1);
            }
        }
        out.gpu.mgpcg_vcycles = static_cast<std::uint32_t>(std::clamp(mg_iters, 1, 4));
    }

    if (const auto* vol = graph.find_by_type("Volume")) {
        out.gpu.blackbody_intensity = vol->get_float("blackbody_intensity").value_or(50.0f);
    }

    if (out.collider_count > 0)                           out.gpu.feature_flags |= FeatureBits::CutCellSolid;
    if (graph.find_by_type("ShapeParticles") != nullptr)  out.gpu.feature_flags |= FeatureBits::Particles;
    if (graph.find_by_type("VolumePostSharpen") != nullptr) out.gpu.feature_flags |= FeatureBits::PostSharpen;
    if (graph.find_by_type("VolumePostDilate") != nullptr)  out.gpu.feature_flags |= FeatureBits::PostDilate;
    if (graph.find_by_type("ColorGradient") != nullptr)     out.gpu.feature_flags |= FeatureBits::ColorGradLUT;

    // Estimate 2026 2-level sparse 8^3 brick occupancy & VRAM footprint (B580 12 GB budget)
    out.dense_voxels = static_cast<std::uint64_t>(out.gpu.grid_dim_x) *
                       static_cast<std::uint64_t>(out.gpu.grid_dim_y) *
                       static_cast<std::uint64_t>(out.gpu.grid_dim_z);

    // Tall/elongated plumes and particle-driven jets have lower active occupancy (~22-28%)
    const float aspect = static_cast<float>(std::max({out.gpu.grid_dim_x, out.gpu.grid_dim_y, out.gpu.grid_dim_z})) /
                         static_cast<float>(std::min({out.gpu.grid_dim_x, out.gpu.grid_dim_y, out.gpu.grid_dim_z}));
    out.estimated_occupancy = std::clamp(0.32f - 0.04f * (aspect - 1.0f), 0.18f, 0.36f);
    out.sparse_voxels_est   = static_cast<std::uint64_t>(static_cast<double>(out.dense_voxels) * out.estimated_occupancy);

    const std::uint64_t total_bricks =
        ((out.gpu.grid_dim_x + kBrickDim - 1) / kBrickDim) *
        ((out.gpu.grid_dim_y + kBrickDim - 1) / kBrickDim) *
        ((out.gpu.grid_dim_z + kBrickDim - 1) / kBrickDim);
    out.gpu.max_active_bricks = static_cast<std::uint32_t>(
        std::max<std::uint64_t>(256, static_cast<std::uint64_t>(static_cast<double>(total_bricks) * (out.estimated_occupancy + 0.10f))));

    // Per-brick memory (with 10^3 apron = 1,000 voxels):
    //   velocity/impulse RGBA16F (8 B) + flowMap RGBA16F (8 B) + fields RGBA16F (8 B)
    //   + pressure R16F (2 B) + cutWeights RGBA16F (8 B) = 34 B/voxel -> 34 KB/brick
    constexpr double kBytesPerActiveBrick = 1000.0 * 34.0;
    out.atlas_vram_mb = static_cast<float>((static_cast<double>(out.gpu.max_active_bricks) * kBytesPerActiveBrick) / (1024.0 * 1024.0));

    return out;
}

} // namespace rtp
