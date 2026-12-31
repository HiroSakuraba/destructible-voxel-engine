#include "dve/material_painter_core.hpp"

#include <cmath>
#include <algorithm>
#include <limits>
#include <iostream>
#include <vector>
#include <cstddef>
#include <cstdint>

namespace {

bool fail(const char* msg) {
    std::cerr << "[material_painter_core_test] FAIL: " << msg << "\n";
    return false;
}

// Builds a unit cube with beveled/smooth vertex normals and clean non-overlapping UV islands.
struct CubeMesh {
    std::vector<dve::Float3> pos;
    std::vector<dve::Float3> norm;
    std::vector<dve::Float2> uv;
    std::vector<std::uint32_t> idx;

    dve::PainterMeshView view() const {
        return {pos, norm, uv, idx, {}};
    }
};

CubeMesh make_uv_cube() {
    CubeMesh m;
    // Two UV islands split across X=0 on the top face (testing seam-free 3D brush projection!),
    // plus side walls and an L-shaped overhang to test ray-traced AO & thickness.
    auto push_quad = [&](dve::Float3 p0, dve::Float3 p1, dve::Float3 p2, dve::Float3 p3,
                         dve::Float3 n0, dve::Float3 n1, dve::Float3 n2, dve::Float3 n3,
                         dve::Float2 u0, dve::Float2 u1, dve::Float2 u2, dve::Float2 u3) {
        const auto base = static_cast<std::uint32_t>(m.pos.size());
        m.pos.insert(m.pos.end(), {p0, p1, p2, p3});
        m.norm.insert(m.norm.end(), {n0, n1, n2, n3});
        m.uv.insert(m.uv.end(), {u0, u1, u2, u3});
        m.idx.insert(m.idx.end(), {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
    };

    auto nrm = [](float x, float y, float z) {
        const float l = std::sqrt(x * x + y * y + z * z);
        return dve::Float3{x / l, y / l, z / l};
    };

    // Left half of top face: x in [-0.5, 0], placed in UV [0.05..0.42, 0.05..0.45]
    push_quad({-0.5F, 0.5F, -0.5F}, {0.0F, 0.5F, -0.5F}, {0.0F, 0.5F, 0.5F}, {-0.5F, 0.5F, 0.5F},
              nrm(-0.6F, 0.8F, -0.6F), {0.0F, 1.0F, 0.0F}, {0.0F, 1.0F, 0.0F}, nrm(-0.6F, 0.8F, 0.6F),
              {0.05F, 0.05F}, {0.42F, 0.05F}, {0.42F, 0.45F}, {0.05F, 0.45F});

    // Right half of top face: x in [0, 0.5], placed in SEPARATE UV island [0.58..0.95, 0.05..0.45]
    push_quad({0.0F, 0.5F, -0.5F}, {0.5F, 0.5F, -0.5F}, {0.5F, 0.5F, 0.5F}, {0.0F, 0.5F, 0.5F},
              {0.0F, 1.0F, 0.0F}, nrm(0.6F, 0.8F, -0.6F), nrm(0.6F, 0.8F, 0.6F), {0.0F, 1.0F, 0.0F},
              {0.58F, 0.05F}, {0.95F, 0.05F}, {0.95F, 0.45F}, {0.58F, 0.45F});

    // Bottom face (for thickness rays) in UV [0.05..0.45, 0.55..0.95]
    push_quad({-0.5F, -0.5F, 0.5F}, {0.5F, -0.5F, 0.5F}, {0.5F, -0.5F, -0.5F}, {-0.5F, -0.5F, -0.5F},
              {0.0F, -1.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, {0.0F, -1.0F, 0.0F}, {0.0F, -1.0F, 0.0F},
              {0.05F, 0.55F}, {0.45F, 0.55F}, {0.45F, 0.95F}, {0.05F, 0.95F});

    // Overhead occluder quad above right half (casts AO shadow onto right island)
    push_quad({0.15F, 0.85F, -0.35F}, {0.55F, 0.85F, -0.35F}, {0.55F, 0.85F, 0.35F}, {0.15F, 0.85F, 0.35F},
              {0.0F, 1.0F, 0.0F}, {0.0F, 1.0F, 0.0F}, {0.0F, 1.0F, 0.0F}, {0.0F, 1.0F, 0.0F},
              {0.58F, 0.58F}, {0.92F, 0.58F}, {0.92F, 0.92F}, {0.58F, 0.92F});
    return m;
}

bool test_mesh_bake_and_smart_masks() {
    const auto mesh = make_uv_cube();
    dve::MeshBakeConfig cfg{};
    cfg.width = 48U;
    cfg.height = 48U;
    cfg.aoRays = 16U;
    cfg.thicknessRays = 12U;
    cfg.gutterDilationPixels = 3U;

    const auto maps = dve::bake_mesh_maps(mesh.view(), cfg);

    // Verify AO is darker under the overhead occluder (right island) than exposed left island
    auto sample_avg = [&](const std::vector<float>& buf, int x0, int x1, int y0, int y1) {
        double s = 0.0;
        int c = 0;
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const std::size_t idx = static_cast<std::size_t>(y) * maps.width + static_cast<std::size_t>(x);
                if (maps.coverage[idx]) { s += buf[idx]; ++c; }
            }
        }
        return c > 0 ? static_cast<float>(s / c) : 0.0F;
    };

    const float aoExposed = sample_avg(maps.ambientOcclusion, 6, 16, 6, 18);
    const float aoOccluded = sample_avg(maps.ambientOcclusion, 32, 42, 6, 18);
    if (aoOccluded >= aoExposed - 0.05F) {
        std::cerr << "aoExposed=" << aoExposed << " aoOccluded=" << aoOccluded << "\n";
        return fail("ray-traced AO did not darken region beneath occluder");
    }

    // Verify convex outer edge has higher curvature than flat center
    const float curvEdge = sample_avg(maps.curvature, 3, 5, 6, 18);
    const float curvCenter = sample_avg(maps.curvature, 16, 19, 8, 16);
    if (curvEdge <= curvCenter + 0.02F) {
        std::cerr << "curvEdge=" << curvEdge << " curvCenter=" << curvCenter << "\n";
        return fail("baked curvature did not distinguish convex edges from flat center");
    }

    // Verify MetalEdgeWear & TopDownDustOrMoss smart masks produce meaningful separation
    dve::SmartMaskConfig wearCfg{};
    wearCfg.preset = dve::SmartMaskPreset::MetalEdgeWear;
    wearCfg.balance = 0.65F;
    wearCfg.grungeAmount = 0.25F;
    const auto wearMask = dve::evaluate_smart_mask(maps, wearCfg);
    const float wearAtEdge = sample_avg(wearMask, 3, 5, 6, 18);
    const float wearAtCenter = sample_avg(wearMask, 16, 19, 8, 16);
    if (wearAtEdge <= wearAtCenter) {
        return fail("MetalEdgeWear smart mask did not emphasize convex edges");
    }
    return true;
}

bool test_layer_stack_and_seam_free_3d_brush() {
    const auto mesh = make_uv_cube();
    dve::MeshBakeConfig cfg{};
    cfg.width = 48U;
    cfg.height = 48U;
    cfg.aoRays = 8U;
    cfg.thicknessRays = 6U;
    const auto maps = dve::bake_mesh_maps(mesh.view(), cfg);

    dve::MaterialPainterDocument doc(maps);
    // Base painted steel fill layer
    (void)doc.add_fill_layer("PaintedSteel", {0.15F, 0.25F, 0.45F}, 0.55F, 0.1F, 0.5F);
    // Exposed chrome edge-wear fill layer driven by Smart Mask
    dve::SmartMaskConfig wear{};
    wear.preset = dve::SmartMaskPreset::MetalEdgeWear;
    wear.balance = 0.6F;
    (void)doc.add_fill_layer("EdgeChrome", {0.88F, 0.88F, 0.90F}, 0.20F, 0.95F, 0.45F, wear);
    // Paint layer for 3D brush stroke right on the UV seam (x = 0, y = 0.5, z = 0)
    const auto paintId = doc.add_paint_layer("RedDecalStripe");

    dve::PainterBrushStroke stroke{};
    stroke.worldCenter = {0.0F, 0.5F, 0.0F};  // straddles the UV seam between left & right islands!
    stroke.worldNormal = {0.0F, 1.0F, 0.0F};
    stroke.radius = 0.22F;
    stroke.hardness = 0.5F;
    stroke.albedo = {0.95F, 0.1F, 0.1F};
    stroke.roughness = 0.25F;
    stroke.height = 0.85F;

    const std::uint32_t stamped = doc.stamp_brush_3d(paintId, stroke);
    if (stamped < 10U) return fail("3D brush stroke affected too few texels");

    const auto flat = doc.flatten(2.0F);
    // Confirm BOTH sides of the split UV seam (left island x~19 and right island x~28, y~12) got red paint!
    const std::size_t idxLeftSeam = 12U * maps.width + 19U;
    const std::size_t idxRightSeam = 12U * maps.width + 28U;
    if (flat.albedo[idxLeftSeam].x < 0.75F || flat.albedo[idxRightSeam].x < 0.75F) {
        std::cerr << "leftR=" << flat.albedo[idxLeftSeam].x << " rightR=" << flat.albedo[idxRightSeam].x << "\n";
        return fail("3D brush did not project seamlessly across split UV seam");
    }
    return true;
}


// Regression (#312 review): bad mesh indices, NaN brush, per-channel stroke mask.
bool test_bad_indices_nan_brush_and_channel_mask() {
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    auto mesh = make_uv_cube();
    mesh.idx.push_back(999999U);
    mesh.idx.push_back(0U);
    mesh.idx.push_back(1U);
    dve::MeshBakeConfig cfg{};
    cfg.width = 48U;
    cfg.height = 48U;
    cfg.aoRays = 4U;
    cfg.thicknessRays = 4U;
    const auto maps = dve::bake_mesh_maps(mesh.view(), cfg);
    std::size_t covered = 0U;
    for (auto c : maps.coverage) covered += c ? 1U : 0U;
    if (covered == 0U) return fail("bake with one bad triangle lost all coverage");

    dve::MaterialPainterDocument doc(maps);
    const auto paintId = doc.add_paint_layer("Masked");
    dve::PainterBrushStroke nanStroke{};
    nanStroke.worldCenter = {0.0F, 0.5F, 0.0F};
    nanStroke.radius = qnan;
    if (doc.stamp_brush_3d(paintId, nanStroke) != 0U) return fail("NaN brush stamped texels");
    nanStroke.radius = 0.3F;
    nanStroke.worldCenter = {qnan, qnan, qnan};
    if (doc.stamp_brush_3d(paintId, nanStroke) != 0U) return fail("NaN brush center stamped texels");

    // Roughness-only stroke: albedo must stay at the flatten default (0.5),
    // roughness must move toward the stroke value somewhere covered.
    dve::PainterBrushStroke roughOnly{};
    roughOnly.worldCenter = {0.0F, 0.5F, 0.0F};
    roughOnly.worldNormal = {0.0F, 1.0F, 0.0F};
    roughOnly.radius = 0.3F;
    roughOnly.hardness = 1.0F;
    roughOnly.albedo = {1.0F, 0.0F, 0.0F};
    roughOnly.roughness = 0.05F;
    roughOnly.channelMask = dve::kPaintRoughness;
    if (doc.stamp_brush_3d(paintId, roughOnly) == 0U) return fail("roughness-only stroke stamped nothing");
    const auto flat = doc.flatten();
    float minRough = 1.0F;
    for (std::size_t i = 0; i < flat.albedo.size(); ++i) {
        if (std::abs(flat.albedo[i].x - 0.5F) > 1e-4F) {
            return fail("roughness-only stroke leaked into albedo channel");
        }
        minRough = std::min(minRough, flat.roughness[i]);
    }
    if (minRough > 0.3F) return fail("roughness-only stroke did not change roughness");
    return true;
}

}  // namespace

int main() {
    if (!test_mesh_bake_and_smart_masks()) return 1;
    if (!test_layer_stack_and_seam_free_3d_brush()) return 1;
    if (!test_bad_indices_nan_brush_and_channel_mask()) return 1;
    std::cout << "[material_painter_core_test] All 3 tests passed.\n";
    return 0;
}
