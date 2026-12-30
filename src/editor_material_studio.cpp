#include "dve/editor_material_studio.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace dve {
namespace {

[[nodiscard]] std::uint8_t to_u8(float x) noexcept {
    if (!std::isfinite(x)) return 0U;
    return static_cast<std::uint8_t>(std::round(std::clamp(x, 0.0F, 1.0F) * 255.0F));
}

[[nodiscard]] MaterialStudioExportPack pack_channels(
    std::uint32_t w,
    std::uint32_t h,
    const std::vector<Float3>& albedo,
    const std::vector<Float3>& normal,
    const std::vector<float>& ao,
    const std::vector<float>& roughness,
    const std::vector<float>& metallic,
    const std::vector<float>& heightMap) {
    MaterialStudioExportPack pack{};
    pack.width = w;
    pack.height = h;
    const std::size_t count = static_cast<std::size_t>(w) * h;
    pack.albedoRgba8.resize(count * 4U, 255U);
    pack.normalRgba8.resize(count * 4U, 255U);
    pack.ormRgba8.resize(count * 4U, 255U);

    for (std::size_t i = 0U; i < count; ++i) {
        const std::size_t o = i * 4U;
        if (i < albedo.size()) {
            pack.albedoRgba8[o + 0U] = to_u8(albedo[i].x);
            pack.albedoRgba8[o + 1U] = to_u8(albedo[i].y);
            pack.albedoRgba8[o + 2U] = to_u8(albedo[i].z);
            pack.albedoRgba8[o + 3U] = 255U;
        }
        if (i < normal.size()) {
            pack.normalRgba8[o + 0U] = to_u8(normal[i].x * 0.5F + 0.5F);
            pack.normalRgba8[o + 1U] = to_u8(normal[i].y * 0.5F + 0.5F);
            pack.normalRgba8[o + 2U] = to_u8(normal[i].z * 0.5F + 0.5F);
            pack.normalRgba8[o + 3U] = 255U;
        }
        pack.ormRgba8[o + 0U] = (i < ao.size()) ? to_u8(ao[i]) : 255U;
        pack.ormRgba8[o + 1U] = (i < roughness.size()) ? to_u8(roughness[i]) : 128U;
        pack.ormRgba8[o + 2U] = (i < metallic.size()) ? to_u8(metallic[i]) : 0U;
        pack.ormRgba8[o + 3U] = (i < heightMap.size()) ? to_u8(heightMap[i]) : 128U;
    }
    return pack;
}

}  // namespace

EditorMaterialStudio::EditorMaterialStudio() {
    load_designer_recipe(MaterialStudioRecipe::BrickWall, 101U);
}

void EditorMaterialStudio::load_designer_recipe(MaterialStudioRecipe recipe, std::uint32_t seed) {
    switch (recipe) {
        case MaterialStudioRecipe::BrushedMetal:
            designerGraph_ = MaterialDesignerGraph::make_brushed_metal_graph(seed);
            previewOpenPbr_.baseMetalness = 0.96F;
            previewOpenPbr_.specularRoughness = 0.28F;
            previewOpenPbr_.fuzzWeight = 0.0F;
            break;
        case MaterialStudioRecipe::WeatheredWood:
            designerGraph_ = MaterialDesignerGraph::make_weathered_wood_graph(seed);
            previewOpenPbr_.baseMetalness = 0.0F;
            previewOpenPbr_.specularRoughness = 0.65F;
            previewOpenPbr_.fuzzWeight = 0.0F;
            break;
        case MaterialStudioRecipe::FabricWeave:
            designerGraph_ = MaterialDesignerGraph::make_fabric_weave_graph(seed);
            previewOpenPbr_.baseMetalness = 0.0F;
            previewOpenPbr_.specularRoughness = 0.85F;
            previewOpenPbr_.fuzzWeight = 0.6F;
            break;
        case MaterialStudioRecipe::BrickWall:
        default:
            designerGraph_ = MaterialDesignerGraph::make_brick_wall_graph(seed);
            previewOpenPbr_.baseMetalness = 0.0F;
            previewOpenPbr_.specularRoughness = 0.78F;
            previewOpenPbr_.fuzzWeight = 0.0F;
            break;
    }
}

const MaterialDesignerOutputs& EditorMaterialStudio::evaluate_designer(std::uint32_t resolution) {
    const std::uint32_t side = std::clamp(resolution, 16U, 1024U);
    lastDesignerOutputs_ = designerGraph_.evaluate(side, side);
    return lastDesignerOutputs_;
}

MaterialFitResult EditorMaterialStudio::match_designer_to_reference(
    const DesignerTexture2D& targetAlbedo,
    const std::vector<DesignerTunableParam>& tunables,
    std::uint32_t evalRes,
    std::uint32_t maxIters) {
    return fit_material_graph_to_target(designerGraph_, targetAlbedo, tunables, evalRes, maxIters);
}

bool EditorMaterialStudio::bake_painter_mesh(const PainterMeshView& mesh, const MeshBakeConfig& cfg) {
    if (mesh.positions.empty() || mesh.indices.size() < 3U ||
        mesh.normals.size() != mesh.positions.size() || mesh.uvs.size() != mesh.positions.size()) {
        return false;
    }
    auto maps = bake_mesh_maps(mesh, cfg);
    bool anyCoverage = false;
    for (const auto covered : maps.coverage) anyCoverage = anyCoverage || covered != 0U;
    if (!anyCoverage) return false;
    painterDoc_.emplace(std::move(maps));
    undoStack_.clear();
    redoStack_.clear();
    return true;
}

void EditorMaterialStudio::push_undo_snapshot() {
    if (!painterDoc_) return;
    if (undoStack_.size() >= kMaxUndoDepth) {
        undoStack_.erase(undoStack_.begin());
    }
    undoStack_.push_back(*painterDoc_);
    redoStack_.clear();
}

std::uint32_t EditorMaterialStudio::add_fill_layer_undoable(
    std::string name,
    const Float3& albedo,
    float roughness,
    float metallic,
    float height,
    SmartMaskConfig smartMask) {
    if (!painterDoc_) return 0xFFFFFFFFU;
    push_undo_snapshot();
    return painterDoc_->add_fill_layer(std::move(name), albedo, roughness, metallic, height, smartMask);
}

std::uint32_t EditorMaterialStudio::add_paint_layer_undoable(
    std::string name,
    PainterLayerBlend blend) {
    if (!painterDoc_) return 0xFFFFFFFFU;
    push_undo_snapshot();
    return painterDoc_->add_paint_layer(std::move(name), blend);
}

std::uint32_t EditorMaterialStudio::stamp_brush_3d_undoable(
    std::uint32_t layerId,
    const PainterBrushStroke& stroke) {
    if (!painterDoc_) return 0U;
    auto savedRedo = redoStack_;
    push_undo_snapshot();
    const std::uint32_t stamped = painterDoc_->stamp_brush_3d(layerId, stroke);
    if (stamped == 0U && !undoStack_.empty()) {
        undoStack_.pop_back();
        redoStack_ = std::move(savedRedo);
    }
    return stamped;
}

bool EditorMaterialStudio::undo() {
    if (!painterDoc_ || undoStack_.empty()) return false;
    redoStack_.push_back(std::move(*painterDoc_));
    painterDoc_.emplace(std::move(undoStack_.back()));
    undoStack_.pop_back();
    return true;
}

bool EditorMaterialStudio::redo() {
    if (!painterDoc_ || redoStack_.empty()) return false;
    undoStack_.push_back(std::move(*painterDoc_));
    painterDoc_.emplace(std::move(redoStack_.back()));
    redoStack_.pop_back();
    return true;
}

MaterialStudioExportPack EditorMaterialStudio::pack_designer_rgba8(std::uint32_t resolution) {
    const auto& out = evaluate_designer(resolution);
    return pack_channels(out.width, out.height, out.albedo.rgb, out.normal.rgb,
                         out.ao, out.roughness, out.metallic, out.heightMap);
}

std::optional<MaterialStudioExportPack> EditorMaterialStudio::pack_painter_rgba8(
    float normalHeightStrength) const {
    if (!painterDoc_) return std::nullopt;
    const auto flat = painterDoc_->flatten(normalHeightStrength);
    return pack_channels(flat.width, flat.height, flat.albedo, flat.normal,
                         painterDoc_->baked_maps().ambientOcclusion,
                         flat.roughness, flat.metallic, flat.heightMap);
}

}  // namespace dve
