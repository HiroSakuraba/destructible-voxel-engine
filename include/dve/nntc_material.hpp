#pragma once

// Runtime decoder for NNTC (Not Neural Texture Compression) `nntc-dds-1` assets.
// See third_party/nntc/NOTICE.md (Apache-2.0) and shaders/common/nntc_decode.hlsli.
//
// An NNTC material packs 1..6 correlated RGB PBR textures into two mipmapped latent planes
// (level 0 at decode resolution across 1 or 2 DDS files, level 1 at 1/block resolution) plus
// a JSON descriptor storing per-channel affine dequantisation ranges and a single bilinear
// matrix decoder. Decoding runs from ordinary hardware-filtered Sample() calls with zero
// runtime library dependencies.

#include "dve/compressed_texture.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dve {

inline constexpr std::uint32_t kNntcTermA  = 1U; // level-1 channels c_j
inline constexpr std::uint32_t kNntcTermB  = 2U; // level-0 channels s_i
inline constexpr std::uint32_t kNntcTermSC = 4U; // outer products s_i * c_j (i outer, j inner)
inline constexpr std::size_t   kNntcMaxChannels = 4U;
inline constexpr std::size_t   kNntcMaxTextures = 6U;
inline constexpr std::size_t   kNntcMaxOutputs  = kNntcMaxTextures * 3U; // 18
inline constexpr std::size_t   kNntcMaxInputs   = 4U + 4U + 16U;         // 24

struct NntcInputInfo {
    std::string file;
    std::string type;
    std::string filter;
    std::string edge;
    bool srgb{false};
    bool normalMap{false};
    float weight{1.0F};
    std::array<float, 3> rgbWeights{1.0F, 1.0F, 1.0F};
};

struct NntcFileEntry {
    std::string file;
    std::string dxgiFormat;
    std::uint32_t dxgiFormatId{};
    std::uint32_t channelsStored{};
};

struct NntcLevelDescriptor {
    std::uint32_t level{};
    std::uint32_t width{};
    std::uint32_t height{};
    std::uint32_t channelsUsed{};
    std::uint32_t mipCount{};
    std::vector<std::array<std::uint32_t, 2>> mipSizes;
    std::vector<NntcFileEntry> files; // 1 entry normally, or 2 entries for 3/4-ch BC4/BC5 level 0
    std::vector<std::uint32_t> bitsPerChannel;
    std::array<float, kNntcMaxChannels> lo{};
    std::array<float, kNntcMaxChannels> hi{1.0F, 1.0F, 1.0F, 1.0F};
    bool blockCompressed{false};
};

struct NntcMaterialDescriptor {
    std::string format; // "nntc-dds-1" (or legacy "ntc-dds-1")
    bool legacyFormatName{false};
    std::uint32_t sourceWidth{};
    std::uint32_t sourceHeight{};
    std::uint32_t decodeWidth{};
    std::uint32_t decodeHeight{};
    std::uint32_t texturesOut{1};
    std::uint32_t block{4};
    float lodBiasLevel1{2.0F};
    std::vector<NntcInputInfo> inputs;
    std::array<NntcLevelDescriptor, 2> levels{};
    std::uint32_t c0{};
    std::uint32_t c1{};
    std::uint32_t termsMask{};
    std::uint32_t nin{};
    std::uint32_t nout{};
    std::vector<float> weights; // row-major nout x nin
    std::vector<float> bias;    // nout
};

// Constant-buffer layout matching `cbuffer DveNntcConstants` in shaders/common/nntc_decode.hlsli.
struct NntcGpuConstants {
    std::array<float, 4> lo0{};
    std::array<float, 4> hi0{};
    std::array<float, 4> lo1{};
    std::array<float, 4> hi1{};
    std::array<std::int32_t, 4> dims{}; // x=C0, y=C1, z=nin, w=nout
    std::array<std::int32_t, 4> sel{};  // x=termsMask, y=textureIndex, z=lat0Mode (0:single, 1:bc4/5, 2:split), w=0
    std::array<std::array<float, 4>, 108> weights{}; // W[r * 6 + c / 4][c % 4]
    std::array<std::array<float, 4>, 5> bias{};
};

// Parses and validates an `nntc-dds-1` (or legacy `ntc-dds-1`) JSON descriptor.
[[nodiscard]] bool parse_nntc_descriptor(std::string_view jsonText,
                                         NntcMaterialDescriptor& out,
                                         std::string* error = nullptr);

// Loads a descriptor from disk and resolves relative `.dds` file names against its directory.
[[nodiscard]] bool load_nntc_descriptor(const std::filesystem::path& path,
                                        NntcMaterialDescriptor& out,
                                        std::string* error = nullptr);

// Complete NNTC runtime asset loaded from `*_nntc.json` plus its latent `.dds` planes.
struct NntcMaterialBundle {
    NntcMaterialDescriptor descriptor;
    NntcGpuConstants gpuConstants{};
    std::vector<CompressedTextureAsset> level0Textures; // 1 or 2 DDS textures
    CompressedTextureAsset level1Texture;
};

// Loads an NNTC descriptor and every referenced latent `.dds` plane via DVE's compressed loader.
[[nodiscard]] bool load_nntc_material_bundle(const std::filesystem::path& descriptorPath,
                                             NntcMaterialBundle& out,
                                             std::string* error = nullptr);

// Packs a parsed descriptor into GPU shader constants for `shaders/common/nntc_decode.hlsli`.
[[nodiscard]] NntcGpuConstants pack_nntc_gpu_constants(const NntcMaterialDescriptor& desc,
                                                       std::uint32_t defaultTextureIndex = 0) noexcept;

// Builds the feature vector phi(z0, z1) in the order specified by NNTC:
//   [a] c_j (j < C1), [b] s_i (i < C0), [sc] s_i * c_j (i outer, j inner)
// Returns the number of entries written (equal to desc.nin).
[[nodiscard]] std::size_t build_nntc_features(const NntcMaterialDescriptor& desc,
                                              const std::array<float, kNntcMaxChannels>& z0,
                                              const std::array<float, kNntcMaxChannels>& z1,
                                              std::span<float> phi) noexcept;

// Evaluates the full bilinear decoder from normalised [0,1] sampled latent values (dequantisation
// is applied AFTER sampling, matching GPU hardware filtering). Writes desc.nout floats clamped
// to [0, 1]. If `renormalizeNormals` is true, output textures flagged `normalMap` are unpacked
// from [0,1] to [-1,1], normalised when length > 0.5 and z > 0, and repacked.
[[nodiscard]] bool evaluate_nntc_pixel(const NntcMaterialDescriptor& desc,
                                       const std::array<float, kNntcMaxChannels>& lat0Sample,
                                       const std::array<float, kNntcMaxChannels>& lat1Sample,
                                       std::span<float> outValues,
                                       bool renormalizeNormals = false,
                                       std::string* error = nullptr);

} // namespace dve
