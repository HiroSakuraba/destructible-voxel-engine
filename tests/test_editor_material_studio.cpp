#include "dve/editor_material_studio.hpp"

#include <iostream>
#include <vector>
#include <cstddef>
#include <cstdint>

namespace {

bool fail(const char* msg) {
    std::cerr << "[editor_material_studio_test] FAIL: " << msg << "\n";
    return false;
}

bool test_designer_pack_and_painter_undo_redo() {
    dve::EditorMaterialStudio studio;
    studio.load_designer_recipe(dve::MaterialStudioRecipe::BrushedMetal, 202U);
    const auto dPack = studio.pack_designer_rgba8(32U);
    if (dPack.albedoRgba8.size() != 32U * 32U * 4U || dPack.ormRgba8.size() != 32U * 32U * 4U) {
        return fail("designer RGBA8 export pack size mismatch");
    }
    // Brushed metal should have high metallic channel (ORM B >= 200)
    if (dPack.ormRgba8[2] < 200U) {
        return fail("brushed metal metallic channel not packed into ORM blue channel");
    }

    // Simple quad mesh for Painter baking & undo/redo 3D brush verification
    const std::vector<dve::Float3> pos{{-0.5F, 0.0F, -0.5F}, {0.5F, 0.0F, -0.5F}, {0.5F, 0.0F, 0.5F}, {-0.5F, 0.0F, 0.5F}};
    const std::vector<dve::Float3> nrm{{0, 1, 0}, {0, 1, 0}, {0, 1, 0}, {0, 1, 0}};
    const std::vector<dve::Float2> uvs{{0.05F, 0.05F}, {0.95F, 0.05F}, {0.95F, 0.95F}, {0.05F, 0.95F}};
    const std::vector<std::uint32_t> idx{0, 1, 2, 0, 2, 3};

    dve::MeshBakeConfig bcfg{};
    bcfg.width = 32U;
    bcfg.height = 32U;
    bcfg.aoRays = 4U;
    bcfg.thicknessRays = 4U;
    if (!studio.bake_painter_mesh({pos, nrm, uvs, idx, {}}, bcfg)) {
        return fail("bake_painter_mesh failed");
    }

    (void)studio.add_fill_layer_undoable("BaseBlue", {0.1F, 0.2F, 0.8F}, 0.6F, 0.0F, 0.5F);
    const auto paintId = studio.add_paint_layer_undoable("RedBrush");

    const auto beforePack = studio.pack_painter_rgba8();
    if (!beforePack) return fail("pack_painter_rgba8 returned nullopt");
    const std::size_t centerOff = (16U * 32U + 16U) * 4U;
    const std::uint8_t baseRed = beforePack->albedoRgba8[centerOff + 0U];

    dve::PainterBrushStroke stroke{};
    stroke.worldCenter = {0.0F, 0.0F, 0.0F};
    stroke.worldNormal = {0.0F, 1.0F, 0.0F};
    stroke.radius = 0.25F;
    stroke.albedo = {0.95F, 0.05F, 0.05F};
    if (studio.stamp_brush_3d_undoable(paintId, stroke) == 0U) {
        return fail("stamp_brush_3d_undoable affected zero texels");
    }

    const auto paintedPack = studio.pack_painter_rgba8();
    if (paintedPack->albedoRgba8[centerOff + 0U] < 200U) {
        return fail("stamped red brush did not appear in flattened RGBA8 pack");
    }

    // Undo brush stroke -> restores base blue cleanly; Redo -> restores red brush cleanly
    if (!studio.undo()) return fail("undo failed");
    const auto undonePack = studio.pack_painter_rgba8();
    if (undonePack->albedoRgba8[centerOff + 0U] != baseRed) {
        return fail("undo did not restore pre-stroke albedo");
    }
    if (!studio.redo()) return fail("redo failed");
    const auto redonePack = studio.pack_painter_rgba8();
    if (redonePack->albedoRgba8[centerOff + 0U] < 200U) {
        return fail("redo did not reapply stamped brush stroke");
    }
    return true;
}


// Regression (#312 review): bake_painter_mesh rejects mismatched normals/UVs
// and meshes whose triangles are all invalid, without creating a document.
bool test_bake_rejects_bad_mesh() {
    dve::EditorMaterialStudio studio;
    std::vector<dve::Float3> pos{{0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 1.0F}};
    std::vector<dve::Float3> norm{{0.0F, 1.0F, 0.0F}};
    std::vector<dve::Float2> uv{{0.0F, 0.0F}, {1.0F, 0.0F}, {0.0F, 1.0F}};
    std::vector<std::uint32_t> idx{0U, 1U, 2U};
    dve::PainterMeshView bad{pos, norm, uv, idx, {}};
    if (studio.bake_painter_mesh(bad)) return fail("bake accepted mismatched normals");
    if (studio.pack_painter_rgba8().has_value()) return fail("failed bake still created a painter document");
    std::vector<dve::Float3> norm3(3U, {0.0F, 1.0F, 0.0F});
    std::vector<std::uint32_t> badIdx{0U, 1U, 9999U};
    dve::PainterMeshView bad2{pos, norm3, uv, badIdx, {}};
    if (studio.bake_painter_mesh(bad2)) return fail("bake accepted all-invalid triangles");
    dve::PainterMeshView good{pos, norm3, uv, idx, {}};
    if (!studio.bake_painter_mesh(good)) return fail("bake rejected a valid triangle");
    return true;
}

}  // namespace

int main() {
    if (!test_designer_pack_and_painter_undo_redo()) return 1;
    if (!test_bake_rejects_bad_mesh()) return 1;
    std::cout << "[editor_material_studio_test] All 2 tests passed.\n";
    return 0;
}
