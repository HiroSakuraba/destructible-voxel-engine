#pragma once

// Interactive Substance Designer + 3D Substance Painter Studio controller for DVE Editor.
// Bridges MaterialDesignerGraph, MaterialPainterDocument, OpenPbrSurfaceParams,
// Undo/Redo history, and RGBA8/ORM texture packing for BC7/KTX2/NNTC export.

#include "dve/material_graph_designer.hpp"
#include "dve/material_painter_core.hpp"
#include "dve/openpbr_surface.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <cstddef>

namespace dve {

enum class MaterialStudioRecipe : std::uint8_t {
    BrickWall = 0,
    BrushedMetal,
    WeatheredWood,
    FabricWeave,
};

struct MaterialStudioExportPack {
    std::uint32_t width{};
    std::uint32_t height{};
    std::vector<std::uint8_t> albedoRgba8{};   // R, G, B, 255 (sRGB-ready or linear)
    std::vector<std::uint8_t> normalRgba8{};   // tangent-space normal packed to [0, 255]
    std::vector<std::uint8_t> ormRgba8{};      // R=AO, G=Roughness, B=Metallic, A=Height
};

class EditorMaterialStudio {
public:
    EditorMaterialStudio();

    // --- Designer Mode ---
    void load_designer_recipe(MaterialStudioRecipe recipe, std::uint32_t seed = 101U);
    [[nodiscard]] MaterialDesignerGraph& designer_graph() noexcept { return designerGraph_; }
    [[nodiscard]] const MaterialDesignerGraph& designer_graph() const noexcept { return designerGraph_; }
    [[nodiscard]] const MaterialDesignerOutputs& evaluate_designer(std::uint32_t resolution = 128U);
    [[nodiscard]] MaterialFitResult match_designer_to_reference(
        const DesignerTexture2D& targetAlbedo,
        const std::vector<DesignerTunableParam>& tunables,
        std::uint32_t evalRes = 32U,
        std::uint32_t maxIters = 18U);

    // --- 3D Painter Mode (with full Undo/Redo) ---
    bool bake_painter_mesh(const PainterMeshView& mesh, const MeshBakeConfig& cfg = {});
    [[nodiscard]] bool has_painter_document() const noexcept { return painterDoc_.has_value(); }
    [[nodiscard]] MaterialPainterDocument* painter_document() noexcept {
        return painterDoc_ ? &(*painterDoc_) : nullptr;
    }

    std::uint32_t add_fill_layer_undoable(
        std::string name,
        const Float3& albedo,
        float roughness,
        float metallic,
        float height = 0.5F,
        SmartMaskConfig smartMask = {});

    std::uint32_t add_paint_layer_undoable(
        std::string name,
        PainterLayerBlend blend = PainterLayerBlend::Normal);

    std::uint32_t stamp_brush_3d_undoable(
        std::uint32_t layerId,
        const PainterBrushStroke& stroke);

    [[nodiscard]] bool can_undo() const noexcept { return !undoStack_.empty(); }
    [[nodiscard]] bool can_redo() const noexcept { return !redoStack_.empty(); }
    bool undo();
    bool redo();

    // --- Export Bridge (for BC7/KTX2/NNTC & OpenPBR Preview) ---
    [[nodiscard]] MaterialStudioExportPack pack_designer_rgba8(std::uint32_t resolution = 128U);
    [[nodiscard]] std::optional<MaterialStudioExportPack> pack_painter_rgba8(float normalHeightStrength = 1.5F) const;

    [[nodiscard]] OpenPbrSurfaceParams& preview_openpbr() noexcept { return previewOpenPbr_; }
    [[nodiscard]] const OpenPbrSurfaceParams& preview_openpbr() const noexcept { return previewOpenPbr_; }

private:
    void push_undo_snapshot();

    MaterialDesignerGraph designerGraph_{};
    MaterialDesignerOutputs lastDesignerOutputs_{};
    std::optional<MaterialPainterDocument> painterDoc_{};
    std::vector<MaterialPainterDocument> undoStack_{};
    std::vector<MaterialPainterDocument> redoStack_{};
    OpenPbrSurfaceParams previewOpenPbr_{};
    static constexpr std::size_t kMaxUndoDepth = 32U;
};

}  // namespace dve
