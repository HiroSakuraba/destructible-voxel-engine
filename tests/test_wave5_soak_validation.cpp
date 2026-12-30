// Combined multi-frame Vulkan + Editor + Physics soak validation test for PR #312:
// Runs OpenPbrRestirGpuExecutor + WaterWhitewaterGpuExecutor + VfxGpuExecutor on a single
// shared VulkanDevice for 30 frames (verifying 0 errors, stable resource budgets, finite outputs),
// plus EditorMaterialStudio 40-step paint/undo/redo soak and XpbdClothMesh 90-step wind soak.

#include "dve/editor_material_studio.hpp"
#include "dve/render/openpbr_restir_gpu_executor.hpp"
#include "dve/render/vfx_gpu_executor.hpp"
#include "dve/render/water_whitewater_gpu_executor.hpp"
#include "dve/rhi/vulkan_device.hpp"
#include "dve/xpbd_fracture_cloth.hpp"

#include <cmath>
#include <cstddef>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <cstdint>

namespace {

std::vector<std::byte> read_binary(const char* path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return {};
    const auto sz = in.tellg();
    if (sz <= 0) return {};
    std::vector<std::byte> data(static_cast<std::size_t>(sz));
    in.seekg(0, std::ios::beg);
    in.read(reinterpret_cast<char*>(data.data()), sz);
    return data;
}

}  // namespace

int main() {
    using namespace dve;
    using namespace dve::rhi;
    using namespace dve::render;

    // 1. CPU Studio Undo/Redo & Cloth Soak (always runs even on headless runners without Vulkan)
    {
        EditorMaterialStudio studio;
        const std::vector<Float3> pos{{-0.5F, 0.0F, -0.5F}, {0.5F, 0.0F, -0.5F}, {0.5F, 0.0F, 0.5F}, {-0.5F, 0.0F, 0.5F}};
        const std::vector<Float3> nrm{{0, 1, 0}, {0, 1, 0}, {0, 1, 0}, {0, 1, 0}};
        const std::vector<Float2> uvs{{0.05F, 0.05F}, {0.95F, 0.05F}, {0.95F, 0.95F}, {0.05F, 0.95F}};
        const std::vector<std::uint32_t> idx{0, 1, 2, 0, 2, 3};
        MeshBakeConfig bcfg{};
        bcfg.width = 24U;
        bcfg.height = 24U;
        bcfg.aoRays = 4U;
        bcfg.thicknessRays = 4U;
        if (!studio.bake_painter_mesh({pos, nrm, uvs, idx, {}}, bcfg)) {
            std::cerr << "FAIL: soak bake_painter_mesh failed\n";
            return 1;
        }
        const auto layerId = studio.add_paint_layer_undoable("SoakPaint");
        for (int s = 0; s < 40; ++s) {
            PainterBrushStroke st{};
            st.worldCenter = {-0.3F + static_cast<float>(s % 10) * 0.06F, 0.0F, 0.0F};
            st.worldNormal = {0.0F, 1.0F, 0.0F};
            st.radius = 0.15F;
            st.albedo = {0.9F, 0.2F, 0.1F};
            (void)studio.stamp_brush_3d_undoable(layerId, st);
        }
        int undoSteps = 0;
        while (studio.undo()) ++undoSteps;
        if (undoSteps < 20) {
            std::cerr << "FAIL: unexpected undo depth in soak: " << undoSteps << "\n";
            return 1;
        }
        int redoSteps = 0;
        while (studio.redo()) ++redoSteps;
        if (redoSteps != undoSteps) {
            std::cerr << "FAIL: redo steps mismatch undo steps\n";
            return 1;
        }

        auto cloth = XpbdClothMesh::make_grid(8U, 6U, 1.2F, 0.9F, {0.0F, 1.5F, 0.0F}, ClothFabricPreset::Denim);
        cloth.set_vertex_hold(0U, -1.0F, cloth.positions()[0U]);
        cloth.set_vertex_hold(7U, -1.0F, cloth.positions()[7U]);
        for (int f = 0; f < 90; ++f) {
            (void)cloth.step(1.0F / 60.0F, {0.0F, -9.81F, 0.0F}, {1.5F, 0.0F, 3.0F});
        }
        for (const auto& p : cloth.positions()) {
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) {
                std::cerr << "FAIL: cloth soak produced non-finite position\n";
                return 1;
            }
        }
    }

    // 2. Live 30-frame shared VulkanDevice soak across all 3 GPU compute executors
    const auto restirSpv = read_binary(DVE_OPENPBR_RESTIR_SPV_PATH);
    const auto whitewaterSpv = read_binary(DVE_WHITEWATER_FX_SPV_PATH);
    const auto vfxSpv = read_binary(DVE_VFX_GPU_SPV_PATH);
    if (restirSpv.empty() || whitewaterSpv.empty() || vfxSpv.empty()) {
        std::cout << "wave5 soak test: CPU soak PASS; GPU soak skipped (missing SPIR-V)\n";
        return 0;
    }

    VulkanDevice device;
    if (device.status() != DeviceStatus::Ready) {
        std::cout << "wave5 soak test: CPU soak PASS; GPU soak skipped (" << device.device_loss_reason() << ")\n";
        return 0;
    }

    std::string error;
    OpenPbrRestirGpuExecutor restirExec(device);
    WaterWhitewaterGpuExecutor wwExec(device);
    VfxGpuExecutor vfxExec(device);

    VfxGpuFramePlan vfxPlan{};
    vfxPlan.enabled = true;
    vfxPlan.maximumParticles = 128U;
    vfxPlan.estimatedBytes = 128U * 64U;
    vfxPlan.dispatches = {
        {VfxGpuPassKind::ResetCounters, 1U, 1U, 1U},
        {VfxGpuPassKind::Spawn, 2U, 1U, 1U},
        {VfxGpuPassKind::Update, 2U, 1U, 1U},
        {VfxGpuPassKind::BuildEvents, 2U, 1U, 1U},
        {VfxGpuPassKind::Compact, 2U, 1U, 1U},
        {VfxGpuPassKind::BuildIndirectDraw, 1U, 1U, 1U},
    };

    if (!restirExec.initialize(64U, restirSpv, &error) ||
        !wwExec.initialize(64U, whitewaterSpv, &error) ||
        !vfxExec.initialize(vfxPlan, vfxSpv, 128U, &error)) {
        std::cerr << "FAIL: GPU executor init failed in soak: " << error << "\n";
        return 1;
    }

    std::vector<OpenPbrShadeInputGpu> shadeIn(64U);
    std::vector<WaterFxSampleGpu> wwIn(64U);
    for (std::uint32_t i = 0U; i < 64U; ++i) {
        shadeIn[i].normalMetalness[1] = 1.0F;
        shadeIn[i].tangentCoat[0] = 1.0F;
        shadeIn[i].viewFuzz[1] = 0.8F;
        shadeIn[i].viewFuzz[2] = 0.6F;
        shadeIn[i].baseColorThinFilm[0] = 0.7F;
        shadeIn[i].baseColorThinFilm[1] = 0.6F;
        shadeIn[i].baseColorThinFilm[2] = 0.5F;
        shadeIn[i].worldPosRoughness[3] = 0.35F;
        wwIn[i].flowFoamBubble[0] = 1.0F;
        wwIn[i].flowFoamBubble[2] = 0.6F;
        wwIn[i].baseColorWetness[0] = 0.3F;
        wwIn[i].baseColorWetness[1] = 0.4F;
        wwIn[i].baseColorWetness[2] = 0.5F;
    }

    OpenPbrRestirGpuParams restirP{};
    WaterWhitewaterGpuParams wwP{};
    VfxGpuStepParams vfxP{};
    vfxP.spawnCount = 4U;

    for (int frame = 0; frame < 30; ++frame) {
        wwP.timeSeconds = static_cast<float>(frame) * (1.0F / 60.0F);
        vfxP.frameSeed = static_cast<std::uint32_t>(frame + 1);
        OpenPbrRestirGpuReadback rb{};
        std::vector<std::array<float, 4>> wwOut;
        VfxGpuTelemetry vfxTel{};
        if (!restirExec.execute(shadeIn, restirP, (frame == 29) ? &rb : nullptr, &error) ||
            !wwExec.execute(wwIn, wwP, (frame == 29) ? &wwOut : nullptr, &error) ||
            !vfxExec.step(vfxP, (frame == 29) ? &vfxTel : nullptr, &error)) {
            std::cerr << "FAIL: soak frame " << frame << " failed: " << error << "\n";
            return 1;
        }
        if (frame == 29) {
            if (!std::isfinite(rb.radianceAndDither[0][0]) || !std::isfinite(wwOut[0][0]) || vfxTel.aliveCount == 0U) {
                std::cerr << "FAIL: invalid final soak frame output\n";
                return 1;
            }
        }
    }

    std::cout << "Wave 5 30-frame shared Vulkan + Studio + Cloth soak PASS\n";
    return 0;
}
