#pragma once

// Clean-room MIT Substance-Designer-style tileable procedural PBR material node graph
// and derivative-free Photo-to-Material parameter matcher for DVE.

#include "dve/types.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include <cstddef>

namespace dve {

enum class DesignerNodeKind : std::uint8_t {
    Uniform = 0,
    PerlinFbm,
    WorleyCellular,
    BrickTile,
    Scratches,
    WoodGrain,
    Weave,
    Splatter,
    DirectionalWarp,
    SlopeBlur,
    HistogramScan,
    Levels,
    Invert,
    Blur,
    Blend,
    GradientMap,
    HeightToNormal,
    HeightToAO,
    HeightToCurvature,
};

enum class DesignerBlendMode : std::uint8_t {
    Lerp = 0,
    Add,
    Subtract,
    Multiply,
    Screen,
    Overlay,
    Max,
    Min,
    HeightBlend,
};

struct DesignerGradientStop {
    float position{0.0F};
    Float3 color{1.0F, 1.0F, 1.0F};
};

struct DesignerNode {
    std::uint32_t id{};
    DesignerNodeKind kind{DesignerNodeKind::Uniform};
    std::string label{};

    // Input node IDs (UINT32_MAX = unconnected)
    static constexpr std::uint32_t kNone = 0xFFFFFFFFU;
    std::uint32_t inputA{kNone};
    std::uint32_t inputB{kNone};
    std::uint32_t inputMask{kNone};

    // Common scalar/color parameters
    Float3 colorA{0.5F, 0.5F, 0.5F};
    Float3 colorB{1.0F, 1.0F, 1.0F};
    float scaleX{4.0F};
    float scaleY{4.0F};
    float param0{0.5F};      // e.g. octaves / position / mortarWidth / intensity / radius / opacity
    float param1{0.5F};      // e.g. persistence / contrast / bevel / angle / gamma
    float param2{0.0F};      // e.g. worleyMode (0=F1,1=F2-F1,2=ID) / rowOffset / inLow / samples
    float param3{1.0F};      // e.g. inHigh / heightContrast / spread
    std::uint32_t seed{1337U};
    DesignerBlendMode blendMode{DesignerBlendMode::Lerp};
    std::vector<DesignerGradientStop> gradientStops{};
};

struct DesignerTexture2D {
    std::uint32_t width{};
    std::uint32_t height{};
    std::vector<Float3> rgb{};  // width * height linear RGB (grayscale stored replicated in x,y,z)

    [[nodiscard]] Float3 sample_periodic(float u, float v) const noexcept;
    [[nodiscard]] float sample_scalar_periodic(float u, float v) const noexcept;
};

struct MaterialDesignerOutputs {
    std::uint32_t width{};
    std::uint32_t height{};
    DesignerTexture2D albedo{};
    DesignerTexture2D normal{};     // tangent-space normal encoded in [-1, 1]
    std::vector<float> roughness{}; // [0, 1]
    std::vector<float> metallic{};  // [0, 1]
    std::vector<float> heightMap{}; // [0, 1]
    std::vector<float> ao{};        // [0, 1]
};

class MaterialDesignerGraph {
public:
    std::uint32_t add_node(DesignerNode node);
    [[nodiscard]] DesignerNode* node(std::uint32_t id) noexcept;
    [[nodiscard]] const DesignerNode* node(std::uint32_t id) const noexcept;
    [[nodiscard]] std::size_t node_count() const noexcept { return nodes_.size(); }

    void set_outputs(
        std::uint32_t albedoNode,
        std::uint32_t heightNode,
        std::uint32_t roughnessNode,
        std::uint32_t metallicNode = DesignerNode::kNone,
        std::uint32_t normalNode = DesignerNode::kNone,
        std::uint32_t aoNode = DesignerNode::kNone) noexcept;

    [[nodiscard]] MaterialDesignerOutputs evaluate(std::uint32_t width, std::uint32_t height) const;

    // Built-in Substance-Designer-style starter recipes
    [[nodiscard]] static MaterialDesignerGraph make_brick_wall_graph(std::uint32_t seed = 101U);
    [[nodiscard]] static MaterialDesignerGraph make_brushed_metal_graph(std::uint32_t seed = 202U);
    [[nodiscard]] static MaterialDesignerGraph make_weathered_wood_graph(std::uint32_t seed = 303U);
    [[nodiscard]] static MaterialDesignerGraph make_fabric_weave_graph(std::uint32_t seed = 404U);

private:
    std::vector<DesignerNode> nodes_{};
    std::uint32_t albedoOut_{DesignerNode::kNone};
    std::uint32_t heightOut_{DesignerNode::kNone};
    std::uint32_t roughnessOut_{DesignerNode::kNone};
    std::uint32_t metallicOut_{DesignerNode::kNone};
    std::uint32_t normalOut_{DesignerNode::kNone};
    std::uint32_t aoOut_{DesignerNode::kNone};
};

// Photo-to-Material parameter matcher: adjusts exposed scalar/color node parameters
// so the evaluated procedural graph matches a reference texture's color & texture statistics.
enum class DesignerParamSlot : std::uint8_t {
    ColorAR = 0,
    ColorAG,
    ColorAB,
    ColorBR,
    ColorBG,
    ColorBB,
    ScaleX,
    ScaleY,
    Param0,
    Param1,
    Param2,
    Param3,
};

struct DesignerTunableParam {
    std::uint32_t nodeId{};
    DesignerParamSlot slot{DesignerParamSlot::Param0};
    float minVal{0.0F};
    float maxVal{1.0F};
};

struct MaterialFitResult {
    float initialLoss{};
    float finalLoss{};
    std::uint32_t evaluations{};
};

[[nodiscard]] MaterialFitResult fit_material_graph_to_target(
    MaterialDesignerGraph& graph,
    const DesignerTexture2D& targetAlbedo,
    const std::vector<DesignerTunableParam>& tunables,
    std::uint32_t evalResolution = 32U,
    std::uint32_t maxIterations = 24U);

}  // namespace dve
