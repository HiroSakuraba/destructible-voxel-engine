#include "dve/editor_native.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace dve;
using namespace dve::editor;

namespace {

void check(bool cond, const char* msg) {
    if (!cond) throw std::runtime_error(msg);
}

std::size_t count_red_texels(const MaterialStudioExportPack& pack) {
    std::size_t count = 0U;
    const std::size_t pixels = static_cast<std::size_t>(pack.width) * static_cast<std::size_t>(pack.height);
    for (std::size_t i = 0U; i < pixels; ++i) {
        const std::uint8_t r = pack.albedoRgba8[i * 4U + 0U];
        const std::uint8_t g = pack.albedoRgba8[i * 4U + 1U];
        const std::uint8_t b = pack.albedoRgba8[i * 4U + 2U];
        if (r > 195U && g < 140U && b < 140U) ++count;
    }
    return count;
}

}  // namespace

int main() {
    try {
        EditorDocument document("Material Studio 3D Viewport Paint Test");
        EditorObject cube(1, "PaintedCube");
        cube.polygon = make_editor_polygon_cube(1.0F);
        // Painting binds through UV0: give each face its own atlas tile instead of the
        // cube's overlapping 0..1 UVs, which would paint shared texels across faces.
        for (std::size_t face = 0; face < 6U; ++face) {
            const float u0 = static_cast<float>(face % 3U) / 3.0F + 0.02F;
            const float v0 = static_cast<float>(face / 3U) / 2.0F + 0.02F;
            for (std::size_t j = 0; j < 4U; ++j) {
                auto& uv = cube.polygon->vertices[face * 4U + j].texcoord;
                uv = {u0 + uv.x * (1.0F / 3.0F - 0.04F), v0 + uv.y * (0.5F - 0.04F)};
            }
        }
        document.add_object(std::move(cube));

        auto owner = std::make_unique<NativeEditorController>(EditorWorkspace(std::move(document)));
        auto& c = *owner;
        c.resize(1600, 900);
        c.workspace().select_object(1);
        c.camera().position = {0.5F, 0.5F, 4.5F};
        c.camera().target = {0.5F, 0.5F, 0.5F};

        check(!c.material_painter_mode(), "painter mode starts off");
        check(c.dispatch_action("material.studio_painter_mode"), "toggle 3D painter mode on");
        check(c.material_painter_mode(), "painter mode is now on");
        check(c.material_studio().has_painter_document(), "auto-baked painter document on toggle");
        check(c.material_painter_target().has_value() && *c.material_painter_target() == 1U, "target object baked");
        check(c.material_painter_last_pack().has_value(), "initial pack exists");
        const std::size_t baselineRed = count_red_texels(*c.material_painter_last_pack());
        check(baselineRed == 0U, "baseline grey material has zero red texels");

        // Configure bright crimson 3D brush and paint directly in viewport (click + drag).
        c.material_painter_brush().albedo = {0.95F, 0.10F, 0.08F};
        c.material_painter_brush().radius = 0.45F;
        c.material_painter_brush().hardness = 0.7F;
        c.material_painter_brush().flow = 1.0F;
        c.material_painter_brush().opacity = 1.0F;

        const ScreenPoint p0 = project_world_to_screen(c.camera(), c.layout().viewport, {0.40F, 0.50F, 1.0F});
        const ScreenPoint p1 = project_world_to_screen(c.camera(), c.layout().viewport, {0.62F, 0.55F, 1.0F});
        check(p0.visible && p1.visible, "front face points visible");

        c.pointer_down(PointerButton::Primary, static_cast<int>(p0.x), static_cast<int>(p0.y), 0U);
        c.pointer_move(static_cast<int>(p1.x), static_cast<int>(p1.y), 0U);
        c.pointer_up(PointerButton::Primary, static_cast<int>(p1.x), static_cast<int>(p1.y), 0U);

        check(c.material_painter_last_pack().has_value(), "painted pack exists");
        const std::size_t paintedRed = count_red_texels(*c.material_painter_last_pack());
        check(paintedRed > 20U, "3D viewport brush painted crimson texels onto mesh");

        // Mirror X toggle and explicit pack action.
        check(!c.material_painter_brush().mirrorX, "mirror X starts off");
        check(c.dispatch_action("material.studio_painter_mirror_x"), "toggle mirror X on");
        check(c.material_painter_brush().mirrorX, "mirror X is now on");
        check(c.dispatch_action("material.studio_painter_pack_maps"), "explicit pack maps succeeds");

        // Undo both dabs and verify red texel count drops, then redo restores it.
        check(c.material_studio().can_undo(), "can undo after viewport stroke");
        check(c.dispatch_action("material.studio_painter_undo"), "undo stroke 2");
        const std::size_t afterUndo1 = count_red_texels(*c.material_painter_last_pack());
        check(c.dispatch_action("material.studio_painter_undo"), "undo stroke 1");
        const std::size_t afterUndo2 = count_red_texels(*c.material_painter_last_pack());
        check(afterUndo2 < paintedRed && afterUndo2 <= afterUndo1, "undo removed painted texels");

        check(c.dispatch_action("material.studio_painter_redo"), "redo stroke 1");
        check(c.dispatch_action("material.studio_painter_redo"), "redo stroke 2");
        const std::size_t afterRedo = count_red_texels(*c.material_painter_last_pack());
        check(afterRedo == paintedRed, "redo restored exact painted texels");

        // Toggle 3D paint mode back off.
        check(c.dispatch_action("material.studio_painter_mode"), "toggle 3D painter mode off");
        check(!c.material_painter_mode(), "painter mode is now off");

        // Brush controls: erase, radius +/-, color preset cycle.
        const float rBefore = c.material_painter_brush().radius;
        check(c.dispatch_action("material.studio_brush_larger"), "brush larger");
        check(c.material_painter_brush().radius > rBefore, "radius increased");
        check(c.dispatch_action("material.studio_brush_smaller"), "brush smaller");
        check(c.dispatch_action("material.studio_brush_erase"), "brush erase toggle");
        check(c.material_painter_brush().erase, "erase enabled");
        check(c.dispatch_action("material.studio_brush_color_next"), "brush color preset next");

        // Smart Mask layers (Metal Edge Wear + Cavity Dirt + Top-Down Moss + Ground Grime).
        const std::size_t layersBeforeMasks = c.material_studio().painter_document()->layer_count();
        check(c.dispatch_action("material.studio_mask_edge_wear"), "add edge wear smart mask");
        check(c.dispatch_action("material.studio_mask_cavity_dirt"), "add cavity dirt smart mask");
        check(c.dispatch_action("material.studio_mask_top_moss"), "add top-down moss smart mask");
        check(c.dispatch_action("material.studio_mask_ground_grime"), "add ground grime smart mask");
        check(c.material_studio().painter_document()->layer_count() == layersBeforeMasks + 4U,
              "4 smart mask layers added");

        // Export & bind PNGs to temp folder and verify files on disk + material panel draft slots.
        const std::filesystem::path exportDir =
            std::filesystem::temp_directory_path() / "dve_test_material_studio_viewport_export";
        check(c.export_and_apply_material_studio_maps(exportDir), "export and apply PNG maps");
        for (const auto& pngPath : c.material_painter_exported_paths()) {
            check(std::filesystem::exists(pngPath) && std::filesystem::file_size(pngPath) > 64U,
                  "exported PNG exists and is non-empty");
        }
        check(c.material_panel().draft.baseColorMap != nullptr, "albedo PNG bound to material panel draft");
        check(c.material_panel().draft.ormMap != nullptr, "ORM PNG bound to material panel draft");
        std::error_code cleanupEc;
        std::filesystem::remove_all(exportDir, cleanupEc);

        // Non-box regression: a tetrahedron's slanted face (x+y+z=1) must be what gets
        // baked, with no covered texel near the empty AABB corner (1,1,1) that a
        // bounding-box bake would produce.
        {
            EditorDocument tetraDoc("Painter Tetrahedron");
            EditorObject tetra(1, "Tetra");
            CookedPolygonAsset mesh;
            mesh.objectId = 1;
            mesh.materials.resize(1);
            mesh.materialBindings.resize(1);
            const Float3 corners[4] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
            const int faces[4][3] = {{0, 2, 1}, {0, 1, 3}, {0, 3, 2}, {1, 2, 3}};
            const Float3 normals[4] = {{0, 0, -1}, {0, -1, 0}, {-1, 0, 0}, {0.577F, 0.577F, 0.577F}};
            for (int face = 0; face < 4; ++face) {
                const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
                const float u0 = static_cast<float>(face % 2) * 0.5F + 0.02F;
                const float v0 = static_cast<float>(face / 2) * 0.5F + 0.02F;
                const Float2 uvs[3] = {{u0, v0}, {u0 + 0.46F, v0}, {u0, v0 + 0.46F}};
                for (int j = 0; j < 3; ++j) {
                    PolygonVertex vertex;
                    vertex.position = corners[faces[face][j]];
                    vertex.normal = normals[face];
                    vertex.texcoord = uvs[j];
                    mesh.vertices.push_back(vertex);
                }
                mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U});
            }
            mesh.submeshes = {{"Tetra", 0, 12, 0}};
            refresh_editor_polygon(mesh, true);
            tetra.polygon = std::move(mesh);
            tetraDoc.add_object(std::move(tetra));
            NativeEditorController tetraController(EditorWorkspace(std::move(tetraDoc)));
            tetraController.workspace().select_object(1);
            check(tetraController.dispatch_action("material.studio_painter_bake_selected"),
                  "tetrahedron bake succeeds");
            const auto& maps = tetraController.material_studio().painter_document()->baked_maps();
            std::size_t slanted = 0U;
            for (std::size_t i = 0; i < maps.coverage.size(); ++i) {
                if (!maps.coverage[i]) continue;
                const Float3 p = maps.worldPosition[i];
                check(p.x + p.y + p.z < 1.05F, "no baked texel outside the tetrahedron surface");
                if (p.x + p.y + p.z > 0.95F) ++slanted;
            }
            check(slanted > 20U, "slanted tetrahedron face was baked");
        }

        // Voxel objects have no UV surface to paint: bake must refuse honestly and
        // painter mode must not stay on after the refused auto-bake.
        {
            EditorDocument voxelDoc("Painter Voxel Refusal");
            EditorObject voxels(1, "Voxels");
            voxelDoc.add_object(std::move(voxels));
            NativeEditorController voxelController(EditorWorkspace(std::move(voxelDoc)));
            voxelController.workspace().select_object(1);
            check(!voxelController.dispatch_action("material.studio_painter_bake_selected"),
                  "voxel bake refused");
            check(!voxelController.material_studio().has_painter_document(),
                  "no painter document after voxel refusal");
            check(!voxelController.dispatch_action("material.studio_painter_mode"),
                  "painter mode refused for voxel selection");
            check(!voxelController.material_painter_mode(), "painter mode stays off after refusal");
        }

        std::cout << "PASS: dve_editor_material_studio_viewport_tests (painted_texels=" << paintedRed << ")\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << "\n";
        return 1;
    }
}
