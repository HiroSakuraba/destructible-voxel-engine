#include "dve/render/grid_fluid_gpu.hpp"

#include <algorithm>
#include <cstddef>

namespace dve::render {
namespace {
struct alignas(16) GridFluidGpuCB {
    std::uint32_t dimsPass[4]{};
    float stepParams[4]{};
    float smokeParams[4]{};
    float fuelParams[4]{};
    float sourcePosRad[4]{};
    float sourceAmounts[4]{};
};
} // namespace

GridFluidGpuExecutor::~GridFluidGpuExecutor() { shutdown(); }

void GridFluidGpuExecutor::shutdown() noexcept {
    std::string ignored;
    device_.before_reuse();
    for (auto& a : groups_)
        for (auto& b : a)
            for (auto& c : b)
                for (auto& g : c)
                    if (g) { (void)device_.destroy_bind_group(g, &ignored); g = {}; }
    for (auto& c : constants_) if (c) { (void)device_.destroy_buffer(c, &ignored); c = {}; }
    for (auto& b : vel_) if (b) { (void)device_.destroy_buffer(b, &ignored); b = {}; }
    for (auto& b : scalars_) if (b) { (void)device_.destroy_buffer(b, &ignored); b = {}; }
    for (auto& b : pressure_) if (b) { (void)device_.destroy_buffer(b, &ignored); b = {}; }
    if (pipeline_) { (void)device_.destroy_compute_pipeline(pipeline_, &ignored); pipeline_ = {}; }
    if (layout_) { (void)device_.destroy_bind_group_layout(layout_, &ignored); layout_ = {}; }
    nx_ = ny_ = nz_ = 0U;
    curVel_ = curScalar_ = curPress_ = 0;
}

bool GridFluidGpuExecutor::initialize(std::uint32_t nx, std::uint32_t ny, std::uint32_t nz,
                                      std::span<const std::byte> shaderSpirv,
                                      std::string* error) {
    shutdown();
    if (nx < 4U || ny < 4U || nz < 4U || shaderSpirv.empty()) {
        if (error) *error = "GridFluidGpuExecutor: invalid grid dimensions or empty SPIR-V";
        return false;
    }
    nx_ = nx;
    ny_ = ny;
    nz_ = nz;
    const std::size_t cells = static_cast<std::size_t>(nx) * ny * nz;
    const std::size_t vec4Bytes = cells * 16U;
    const std::size_t floatBytes = cells * 4U;

    rhi::BindGroupLayoutDesc ld;
    ld.debugName = "grid fluid gpu layout";
    ld.bindings = {
        {0U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Compute},
        {1U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Compute},
        {2U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
        {3U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Compute},
        {4U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
        {5U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Compute},
        {6U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
    };
    if (!(layout_ = device_.create_bind_group_layout(ld, error))) return false;

    rhi::ComputePipelineDesc pd;
    pd.debugName = "grid fluid gpu";
    pd.bytecode.assign(shaderSpirv.begin(), shaderSpirv.end());
    pd.bindGroupLayouts = {layout_};
    pd.threadsX = 4U;
    pd.threadsY = 4U;
    pd.threadsZ = 4U;
    if (!(pipeline_ = device_.create_compute_pipeline(pd, error))) return false;

    const auto storage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopySource | rhi::BufferUsage::CopyDestination;
    for (int k = 0; k < 5; ++k) {
        if (!(constants_[k] = device_.create_buffer({sizeof(GridFluidGpuCB), rhi::BufferUsage::Constant,
                                                     rhi::MemoryDomain::Upload, "grid fluid cb",
                                                     rhi::ResourceState::ShaderRead}, error))) return false;
    }
    for (int i = 0; i < 2; ++i) {
        if (!(vel_[i] = device_.create_buffer({vec4Bytes, storage, rhi::MemoryDomain::Readback,
                                               i == 0 ? "fluid vel A" : "fluid vel B",
                                               rhi::ResourceState::ShaderRead}, error)) ||
            !(scalars_[i] = device_.create_buffer({vec4Bytes, storage, rhi::MemoryDomain::Readback,
                                                   i == 0 ? "fluid scalar A" : "fluid scalar B",
                                                   rhi::ResourceState::ShaderRead}, error)) ||
            !(pressure_[i] = device_.create_buffer({floatBytes, storage, rhi::MemoryDomain::Readback,
                                                    i == 0 ? "fluid press A" : "fluid press B",
                                                    rhi::ResourceState::ShaderRead}, error))) {
            return false;
        }
    }

    for (int k = 0; k < 5; ++k) {
        for (int v = 0; v < 2; ++v) {
            for (int s = 0; s < 2; ++s) {
                for (int p = 0; p < 2; ++p) {
                    rhi::BindGroupDesc gd;
                    gd.layout = layout_;
                    gd.debugName = "grid fluid group";
                    gd.entries = {
                        {0U, constants_[k], {}, 0U, sizeof(GridFluidGpuCB), {}},
                        {1U, vel_[v], {}, 0U, vec4Bytes, {}},
                        {2U, vel_[1 - v], {}, 0U, vec4Bytes, {}},
                        {3U, scalars_[s], {}, 0U, vec4Bytes, {}},
                        {4U, scalars_[1 - s], {}, 0U, vec4Bytes, {}},
                        {5U, pressure_[p], {}, 0U, floatBytes, {}},
                        {6U, pressure_[1 - p], {}, 0U, floatBytes, {}},
                    };
                    if (!(groups_[k][v][s][p] = device_.create_bind_group(gd, error))) return false;
                }
            }
        }
    }
    return true;
}

bool GridFluidGpuExecutor::upload_state(std::span<const std::array<float, 4>> velocity,
                                        std::span<const std::array<float, 4>> scalars,
                                        std::string* error) {
    const std::size_t cells = static_cast<std::size_t>(nx_) * ny_ * nz_;
    if (!ready() || velocity.size() != cells || scalars.size() != cells) {
        if (error) *error = "GridFluidGpuExecutor: upload size mismatch";
        return false;
    }
    curVel_ = curScalar_ = curPress_ = 0;
    std::vector<float> zeroP(cells, 0.0F);
    return device_.write_buffer(vel_[0], 0U, std::as_bytes(velocity), error) &&
           device_.write_buffer(scalars_[0], 0U, std::as_bytes(scalars), error) &&
           device_.write_buffer(pressure_[0], 0U, std::as_bytes(std::span(zeroP)), error);
}

bool GridFluidGpuExecutor::step(const GridFluidGpuParams& params,
                                std::uint32_t substeps,
                                std::vector<std::array<float, 4>>* outVelocity,
                                std::vector<std::array<float, 4>>* outScalars,
                                std::string* error) {
    if (!ready()) {
        if (error) *error = "GridFluidGpuExecutor: not initialized";
        return false;
    }
    for (std::uint32_t k = 0U; k < 5U; ++k) {
        GridFluidGpuCB cb{};
        cb.dimsPass[0] = nx_;
        cb.dimsPass[1] = ny_;
        cb.dimsPass[2] = nz_;
        cb.dimsPass[3] = k;
        cb.stepParams[0] = params.cellSize;
        cb.stepParams[1] = params.dt;
        cb.stepParams[2] = params.ambientTemperature;
        cb.stepParams[3] = params.buoyancy;
        cb.smokeParams[0] = params.smokeWeight;
        cb.smokeParams[1] = params.vorticity;
        cb.smokeParams[2] = params.densityDissipation;
        cb.smokeParams[3] = params.temperatureDissipation;
        cb.fuelParams[0] = params.ignitionTemperature;
        cb.fuelParams[1] = params.burnRate;
        cb.fuelParams[2] = params.heatRelease;
        cb.fuelParams[3] = params.fuelDissipation;
        cb.sourcePosRad[0] = params.sourceCell.x;
        cb.sourcePosRad[1] = params.sourceCell.y;
        cb.sourcePosRad[2] = params.sourceCell.z;
        cb.sourcePosRad[3] = params.sourceRadiusCells;
        cb.sourceAmounts[0] = params.sourceDensity;
        cb.sourceAmounts[1] = params.sourceTempDelta;
        cb.sourceAmounts[2] = params.sourceFuel;
        cb.sourceAmounts[3] = params.sourceUpwardVel;
        if (!device_.write_buffer(constants_[k], 0U, std::as_bytes(std::span(&cb, 1U)), error)) return false;
    }

    const auto cmd = device_.begin_commands(rhi::QueueKind::Compute, "grid fluid step", error);
    if (!cmd) return false;
    const std::uint32_t gx = (nx_ + 3U) / 4U;
    const std::uint32_t gy = (ny_ + 3U) / 4U;
    const std::uint32_t gz = (nz_ + 3U) / 4U;
    const std::uint32_t pIters = std::max(1U, params.pressureIterations);

    for (std::uint32_t sub = 0U; sub < std::max(1U, substeps); ++sub) {
        // Pass 0: Advect scalars -> scalars_[1 - curScalar_]
        {
            const int nextS = 1 - curScalar_;
            if (!device_.transition_buffer(cmd, scalars_[nextS], rhi::ResourceState::ShaderRead, rhi::ResourceState::ShaderWrite, error) ||
                !device_.bind_compute_bind_group(cmd, 0U, groups_[0][curVel_][curScalar_][curPress_], error) ||
                !device_.dispatch(cmd, pipeline_, gx, gy, gz, error) ||
                !device_.transition_buffer(cmd, scalars_[nextS], rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderRead, error))
                return false;
            curScalar_ = nextS;
        }
        // Pass 1: Advect velocity + buoyancy + vorticity -> vel_[1 - curVel_]
        {
            const int nextV = 1 - curVel_;
            if (!device_.transition_buffer(cmd, vel_[nextV], rhi::ResourceState::ShaderRead, rhi::ResourceState::ShaderWrite, error) ||
                !device_.bind_compute_bind_group(cmd, 0U, groups_[1][curVel_][curScalar_][curPress_], error) ||
                !device_.dispatch(cmd, pipeline_, gx, gy, gz, error) ||
                !device_.transition_buffer(cmd, vel_[nextV], rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderRead, error))
                return false;
            curVel_ = nextV;
        }
        // Pass 2: Divergence + zero pressure -> vel_[1 - curVel_], pressure_[1 - curPress_]
        {
            const int nextV = 1 - curVel_;
            const int nextP = 1 - curPress_;
            if (!device_.transition_buffer(cmd, vel_[nextV], rhi::ResourceState::ShaderRead, rhi::ResourceState::ShaderWrite, error) ||
                !device_.transition_buffer(cmd, pressure_[nextP], rhi::ResourceState::ShaderRead, rhi::ResourceState::ShaderWrite, error) ||
                !device_.bind_compute_bind_group(cmd, 0U, groups_[2][curVel_][curScalar_][curPress_], error) ||
                !device_.dispatch(cmd, pipeline_, gx, gy, gz, error) ||
                !device_.transition_buffer(cmd, vel_[nextV], rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderRead, error) ||
                !device_.transition_buffer(cmd, pressure_[nextP], rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderRead, error))
                return false;
            curVel_ = nextV;
            curPress_ = nextP;
        }
        // Pass 3: Jacobi pressure iterations
        for (std::uint32_t it = 0U; it < pIters; ++it) {
            const int nextP = 1 - curPress_;
            if (!device_.transition_buffer(cmd, pressure_[nextP], rhi::ResourceState::ShaderRead, rhi::ResourceState::ShaderWrite, error) ||
                !device_.bind_compute_bind_group(cmd, 0U, groups_[3][curVel_][curScalar_][curPress_], error) ||
                !device_.dispatch(cmd, pipeline_, gx, gy, gz, error) ||
                !device_.transition_buffer(cmd, pressure_[nextP], rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderRead, error))
                return false;
            curPress_ = nextP;
        }
        // Pass 4: Project velocity -> vel_[1 - curVel_]
        {
            const int nextV = 1 - curVel_;
            if (!device_.transition_buffer(cmd, vel_[nextV], rhi::ResourceState::ShaderRead, rhi::ResourceState::ShaderWrite, error) ||
                !device_.bind_compute_bind_group(cmd, 0U, groups_[4][curVel_][curScalar_][curPress_], error) ||
                !device_.dispatch(cmd, pipeline_, gx, gy, gz, error) ||
                !device_.transition_buffer(cmd, vel_[nextV], rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderRead, error))
                return false;
            curVel_ = nextV;
        }
    }

    const auto fence = device_.submit(cmd, error);
    if (!fence || !device_.wait(fence, error)) return false;

    const std::size_t cells = static_cast<std::size_t>(nx_) * ny_ * nz_;
    if (outVelocity) {
        outVelocity->resize(cells);
        if (!device_.read_buffer(vel_[curVel_], 0U, std::as_writable_bytes(std::span(*outVelocity)), error)) return false;
    }
    if (outScalars) {
        outScalars->resize(cells);
        if (!device_.read_buffer(scalars_[curScalar_], 0U, std::as_writable_bytes(std::span(*outScalars)), error)) return false;
    }
    return true;
}

} // namespace dve::render
