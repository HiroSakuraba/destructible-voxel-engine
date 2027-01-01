#include "dve/render/terrain_erosion_gpu.hpp"

#include <algorithm>
#include <cstddef>

namespace dve::render {
namespace {
struct alignas(16) TerrainErosionConstantsGpu {
    std::uint32_t width{};
    std::uint32_t height{};
    float dt{};
    float rainRate{};
    float evaporation{};
    float erosionRate{};
    float depositionRate{};
    float capacityFactor{};
    float talusAngle{};
    float thermalRate{};
    float cellSize{};
    std::uint32_t stepIndex{};
};
} // namespace

TerrainErosionGpuExecutor::~TerrainErosionGpuExecutor() { shutdown(); }

void TerrainErosionGpuExecutor::shutdown() noexcept {
    std::string ignored;
    device_.before_reuse();
    for (auto& g : groups_) if (g) { (void)device_.destroy_bind_group(g, &ignored); g = {}; }
    for (auto& b : ping_) if (b) { (void)device_.destroy_buffer(b, &ignored); b = {}; }
    if (constants_) { (void)device_.destroy_buffer(constants_, &ignored); constants_ = {}; }
    if (pipeline_) { (void)device_.destroy_compute_pipeline(pipeline_, &ignored); pipeline_ = {}; }
    if (layout_) { (void)device_.destroy_bind_group_layout(layout_, &ignored); layout_ = {}; }
    width_ = height_ = 0U;
}

bool TerrainErosionGpuExecutor::initialize(std::uint32_t width, std::uint32_t height,
                                           std::span<const std::byte> shaderSpirv,
                                           std::string* error) {
    shutdown();
    if (width < 2U || height < 2U || shaderSpirv.empty()) {
        if (error) *error = "TerrainErosionGpuExecutor: invalid dimensions or empty SPIR-V";
        return false;
    }
    width_ = width;
    height_ = height;
    const std::size_t cellBytes = static_cast<std::size_t>(width) * height * 16U;

    rhi::BindGroupLayoutDesc ld;
    ld.debugName = "terrain erosion gpu layout";
    ld.bindings = {
        {0U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Compute},
        {1U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Compute},
        {2U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
    };
    if (!(layout_ = device_.create_bind_group_layout(ld, error))) return false;

    rhi::ComputePipelineDesc pd;
    pd.debugName = "terrain erosion gpu";
    pd.bytecode.assign(shaderSpirv.begin(), shaderSpirv.end());
    pd.bindGroupLayouts = {layout_};
    pd.threadsX = 8U;
    pd.threadsY = 8U;
    if (!(pipeline_ = device_.create_compute_pipeline(pd, error))) return false;

    if (!(constants_ = device_.create_buffer({sizeof(TerrainErosionConstantsGpu), rhi::BufferUsage::Constant,
                                              rhi::MemoryDomain::Upload, "terrain erosion constants",
                                              rhi::ResourceState::ShaderRead}, error))) return false;

    const auto storage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopySource | rhi::BufferUsage::CopyDestination;
    for (int i = 0; i < 2; ++i) {
        if (!(ping_[i] = device_.create_buffer({cellBytes, storage, rhi::MemoryDomain::Readback,
                                                i == 0 ? "terrain erosion A" : "terrain erosion B",
                                                rhi::ResourceState::ShaderRead}, error))) return false;
    }
    for (int i = 0; i < 2; ++i) {
        rhi::BindGroupDesc gd;
        gd.layout = layout_;
        gd.debugName = i == 0 ? "terrain erosion A->B" : "terrain erosion B->A";
        gd.entries = {
            {0U, constants_, {}, 0U, sizeof(TerrainErosionConstantsGpu), {}},
            {1U, ping_[i], {}, 0U, cellBytes, {}},
            {2U, ping_[1 - i], {}, 0U, cellBytes, {}},
        };
        if (!(groups_[i] = device_.create_bind_group(gd, error))) return false;
    }
    return true;
}

bool TerrainErosionGpuExecutor::execute(std::span<const std::array<float, 4>> initialCells,
                                        std::uint32_t steps,
                                        const TerrainErosionGpuParams& params,
                                        std::vector<std::array<float, 4>>* outCells,
                                        std::string* error) {
    if (!ready() || initialCells.size() != static_cast<std::size_t>(width_) * height_) {
        if (error) *error = "TerrainErosionGpuExecutor: not initialized or size mismatch";
        return false;
    }
    if (steps == 0U) {
        if (outCells) outCells->assign(initialCells.begin(), initialCells.end());
        return true;
    }
    if (!device_.write_buffer(ping_[0], 0U, std::as_bytes(initialCells), error)) return false;

    TerrainErosionConstantsGpu c{};
    c.width = width_;
    c.height = height_;
    c.dt = params.dt;
    c.rainRate = params.rainRate;
    c.evaporation = params.evaporation;
    c.erosionRate = params.erosionRate;
    c.depositionRate = params.depositionRate;
    c.capacityFactor = params.capacityFactor;
    c.talusAngle = params.talusAngle;
    c.thermalRate = params.thermalRate;
    c.cellSize = params.cellSize;
    if (!device_.write_buffer(constants_, 0U, std::as_bytes(std::span(&c, 1U)), error)) return false;

    const auto cmd = device_.begin_commands(rhi::QueueKind::Compute, "terrain erosion gpu", error);
    if (!cmd) return false;
    const std::uint32_t gx = (width_ + 7U) / 8U;
    const std::uint32_t gy = (height_ + 7U) / 8U;

    int cur = 0;
    for (std::uint32_t s = 0U; s < steps; ++s) {
        const int next = 1 - cur;
        if (!device_.transition_buffer(cmd, ping_[next], rhi::ResourceState::ShaderRead, rhi::ResourceState::ShaderWrite, error) ||
            !device_.bind_compute_bind_group(cmd, 0U, groups_[cur], error) ||
            !device_.dispatch(cmd, pipeline_, gx, gy, 1U, error) ||
            !device_.transition_buffer(cmd, ping_[next], rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderRead, error)) {
            return false;
        }
        cur = next;
    }
    const auto fence = device_.submit(cmd, error);
    if (!fence || !device_.wait(fence, error)) return false;

    if (outCells) {
        outCells->resize(initialCells.size());
        if (!device_.read_buffer(ping_[cur], 0U, std::as_writable_bytes(std::span(*outCells)), error)) return false;
    }
    return true;
}

} // namespace dve::render
