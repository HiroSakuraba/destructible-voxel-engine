#pragma once

// Clean-room MIT Substance-Painter-style core for DVE:
//   1. Mesh Map Baker (Curvature, AO, World Normal, Position, Thickness, ID) + UV gutter dilation
//   2. Smart Masks (Metal Edge Wear, Cavity Dirt, Top-Down Moss/Dust, Ground Grime, Thickness)
//   3. Non-Destructive Layer Stack (Fill, Paint, Smart Masks, Height-Blend, per-channel toggles)
//   4. Seam-Free 3D World-Space Brush Projection (with hardness, flow, symmetry, mask painting)

#include "dve/types.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <vector>
#include <cstddef>

namespace dve {

struct PainterMeshView {
    std::span<const Float3> positions{};
    std::span<const Float3> normals{};
    std::span<const Float2> uvs{};
    std::span<const std::uint32_t> indices{};  // triangle list (3 indices per triangle)
    std::span<const Float3> triangleIdColors{};  // optional per-triangle ID color
};

struct MeshBakeConfig {
    std::uint32_t width{128U};
    std::uint32_t height{128U};
    std::uint32_t aoRays{16U};
    std::uint32_t thicknessRays{12U};
    float aoMaxDistance{1.5F};
    float thicknessMaxDistance{1.5F};
    float curvatureScale{1.0F};
    std::uint32_t gutterDilationPixels{4U};
    std::uint32_t seed{42U};
};

struct BakedMeshMaps {
    std::uint32_t width{};
    std::uint32_t height{};
    Float3 boundsMin{};
    Float3 boundsMax{};
    std::vector<std::uint8_t> coverage{};      // 1 = inside UV triangle, 0 = gutter/empty
    std::vector<Float3> worldPosition{};
    std::vector<Float3> position01{};          // normalized [0, 1]^3 inside mesh AABB
    std::vector<Float3> worldNormal{};
    std::vector<float> curvature{};            // [0, 1], 0.5 flat, >0.5 convex, <0.5 concave
    std::vector<float> ambientOcclusion{};     // [0, 1]
    std::vector<float> thickness{};            // [0, 1]
    std::vector<Float3> idColor{};
};

[[nodiscard]] BakedMeshMaps bake_mesh_maps(const PainterMeshView& mesh, const MeshBakeConfig& config = {});

enum class SmartMaskPreset : std::uint8_t {
    Disabled = 0,
    MetalEdgeWear,
    CavityDirt,
    TopDownDustOrMoss,
    GroundGrime,
    ThicknessMask,
};

struct SmartMaskConfig {
    SmartMaskPreset preset{SmartMaskPreset::Disabled};
    float balance{0.5F};         // [0, 1] coverage threshold
    float contrast{0.6F};        // [0, 1] edge sharpness
    float grungeAmount{0.35F};   // [0, 1] 3D procedural breakup
    float grungeScale{6.0F};     // 3D world-space frequency
    float heightLimit{0.35F};    // GroundGrime height cutoff in [0, 1]
    bool invert{false};
    std::uint32_t seed{9001U};
};

[[nodiscard]] std::vector<float> evaluate_smart_mask(
    const BakedMeshMaps& maps,
    const SmartMaskConfig& config);

enum PaintChannelMask : std::uint32_t {
    kPaintAlbedo = 1U << 0U,
    kPaintRoughness = 1U << 1U,
    kPaintMetallic = 1U << 2U,
    kPaintHeight = 1U << 3U,
    kPaintEmission = 1U << 4U,
    kPaintAll = kPaintAlbedo | kPaintRoughness | kPaintMetallic | kPaintHeight | kPaintEmission,
};

enum class PainterLayerBlend : std::uint8_t {
    Normal = 0,
    Multiply,
    Add,
    Overlay,
    HeightBlend,
};

enum class PainterLayerKind : std::uint8_t {
    Fill = 0,
    Paint = 1,
};

struct PainterLayer {
    std::uint32_t id{};
    std::string name{};
    PainterLayerKind kind{PainterLayerKind::Fill};
    PainterLayerBlend blendMode{PainterLayerBlend::Normal};
    std::uint32_t channelMask{kPaintAll};
    bool visible{true};
    float opacity{1.0F};
    float heightBlendContrast{0.15F};

    // Uniform Fill properties (used when kind == Fill)
    Float3 fillAlbedo{0.7F, 0.7F, 0.7F};
    float fillRoughness{0.5F};
    float fillMetallic{0.0F};
    float fillHeight{0.5F};
    Float3 fillEmission{};

    // Non-destructive mask stack: smart mask * paintMask
    SmartMaskConfig smartMask{};
    std::vector<float> paintMask{};  // empty = full 1.0 mask

    // Per-texel Paint buffers (used when kind == Paint)
    std::vector<Float3> paintAlbedo{};
    std::vector<float> paintRoughness{};
    std::vector<float> paintMetallic{};
    std::vector<float> paintHeight{};
    std::vector<Float3> paintEmission{};
    std::vector<float> paintAlpha{};  // [0, 1] stroke coverage (max of the per-channel alphas)
    // Per-channel stroke coverage: a stroke masked to one channel must not
    // make the other channels' default values opaque in flatten().
    std::vector<float> paintAlphaAlbedo{};
    std::vector<float> paintAlphaRoughness{};
    std::vector<float> paintAlphaMetallic{};
    std::vector<float> paintAlphaHeight{};
    std::vector<float> paintAlphaEmission{};
};

struct PainterBrushStroke {
    Float3 worldCenter{};
    Float3 worldNormal{0.0F, 1.0F, 0.0F};
    float radius{0.25F};
    float hardness{0.6F};          // [0, 1]
    float flow{1.0F};              // [0, 1]
    float opacity{1.0F};           // [0, 1]
    float normalAlignmentMin{-0.1F};
    Float3 albedo{0.85F, 0.2F, 0.15F};
    float roughness{0.45F};
    float metallic{0.0F};
    float height{0.65F};
    Float3 emission{};
    std::uint32_t channelMask{kPaintAll};
    bool erase{false};
    bool paintMaskOnly{false};     // true -> paints/erases layer.paintMask instead of color channels
    bool mirrorX{false};           // symmetry across X = 0 plane
};

struct PainterFlattenedOutput {
    std::uint32_t width{};
    std::uint32_t height{};
    std::vector<Float3> albedo{};
    std::vector<Float3> normal{};  // tangent-space normal perturbed by composited height
    std::vector<float> roughness{};
    std::vector<float> metallic{};
    std::vector<float> heightMap{};
    std::vector<Float3> emission{};
};

class MaterialPainterDocument {
public:
    explicit MaterialPainterDocument(BakedMeshMaps bakedMaps);

    [[nodiscard]] const BakedMeshMaps& baked_maps() const noexcept { return maps_; }
    [[nodiscard]] std::size_t layer_count() const noexcept { return layers_.size(); }

    std::uint32_t add_fill_layer(
        std::string name,
        const Float3& albedo,
        float roughness,
        float metallic,
        float height = 0.5F,
        SmartMaskConfig smartMask = {});

    std::uint32_t add_paint_layer(std::string name, PainterLayerBlend blend = PainterLayerBlend::Normal);

    [[nodiscard]] PainterLayer* layer(std::uint32_t id) noexcept;
    [[nodiscard]] const PainterLayer* layer(std::uint32_t id) const noexcept;

    // Projects a 3D world-space brush directly onto UV texels seamlessly across UV seams.
    // Returns number of affected texels.
    std::uint32_t stamp_brush_3d(std::uint32_t layerId, const PainterBrushStroke& stroke);

    // Flattens all visible layers into final PBR texture maps.
    [[nodiscard]] PainterFlattenedOutput flatten(float normalHeightStrength = 1.5F) const;

private:
    BakedMeshMaps maps_{};
    std::vector<PainterLayer> layers_{};
};

}  // namespace dve
