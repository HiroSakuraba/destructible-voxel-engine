#include "dve/render/deformable_ground_gpu.hpp"

#include <algorithm>
#include <cstddef>

namespace dve::render {
namespace {
struct alignas(16) DeformableGroundGpuCB {
    std::uint32_t gridCounts[4]{};
    float originStep[4]{};
    float profile0[4]{};
    float profile1[4]{};
};
} // namespace

DeformableGroundGpuExecutor::~DeformableGroundGpuExecutor() { shutdown(); }

void DeformableGroundGpuExecutor::shutdown() noexcept {
    std::string ignored;
    device_.before_reuse();
    for (auto& g : groups_) if (g) { (void)device_.destroy_bind_group(g, &ignored); g = {}; }
    for (auto& c : constants_) if (c) { (void)device_.destroy_buffer(c, &ignored); c = {}; }
    if (stateA_) { (void)device_.destroy_buffer(stateA_, &ignored); stateA_ = {}; }
    if (stateB_) { (void)device_.destroy_buffer(stateB_, &ignored); stateB_ = {}; }
    if (stamps_) { (void)device_.destroy_buffer(stamps_, &ignored); stamps_ = {}; }
    if (normalsImprint_) { (void)device_.destroy_buffer(normalsImprint_, &ignored); normalsImprint_ = {}; }
    if (pipeline_) { (void)device_.destroy_compute_pipeline(pipeline_, &ignored); pipeline_ = {}; }
    if (layout_) { (void)device_.destroy_bind_group_layout(layout_, &ignored); layout_ = {}; }
    cols_ = rows_ = maxStamps_ = 0U;
}

bool DeformableGroundGpuExecutor::initialize(std::uint32_t columns, std::uint32_t rows,
                                             float sizeX, float sizeZ,
                                             float centerX, float centerZ,
                                             GroundMaterial material,
                                             std::uint32_t maxStampsPerDispatch,
                                             std::span<const std::byte> shaderSpirv,
                                             std::string* error) {
    shutdown();
    if (columns < 2U || rows < 2U || shaderSpirv.empty()) {
        if (error) *error = "DeformableGroundGpuExecutor: invalid grid size or empty SPIR-V";
        return false;
    }
    cols_ = columns;
    rows_ = rows;
    const float sx = std::max(sizeX, 1.0e-4F);
    const float sz = std::max(sizeZ, 1.0e-4F);
    x0_ = centerX - sx * 0.5F;
    z0_ = centerZ - sz * 0.5F;
    dx_ = sx / static_cast<float>(cols_ - 1U);
    dz_ = sz / static_cast<float>(rows_ - 1U);
    profile_ = ground_material_profile(material);
    maxStamps_ = std::max(1U, maxStampsPerDispatch);

    const std::size_t cellBytes = static_cast<std::size_t>(cols_) * rows_ * 16U;
    const std::size_t stampBytes = static_cast<std::size_t>(maxStamps_) * sizeof(GroundStampGpu);

    rhi::BindGroupLayoutDesc ld;
    ld.debugName = "deformable ground gpu layout";
    ld.bindings = {
        {0U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Compute},
        {1U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
        {2U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
        {3U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Compute},
        {4U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
    };
    if (!(layout_ = device_.create_bind_group_layout(ld, error))) return false;

    rhi::ComputePipelineDesc pd;
    pd.debugName = "deformable ground gpu";
    pd.bytecode.assign(shaderSpirv.begin(), shaderSpirv.end());
    pd.bindGroupLayouts = {layout_};
    pd.threadsX = 8U;
    pd.threadsY = 8U;
    if (!(pipeline_ = device_.create_compute_pipeline(pd, error))) return false;

    const auto rwStorage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopySource | rhi::BufferUsage::CopyDestination;
    for (int k = 0; k < 2; ++k) {
        if (!(constants_[k] = device_.create_buffer({sizeof(DeformableGroundGpuCB), rhi::BufferUsage::Constant,
                                                     rhi::MemoryDomain::Upload, "deformable ground cb",
                                                     rhi::ResourceState::ShaderRead}, error))) return false;
    }
    if (!(stateA_ = device_.create_buffer({cellBytes, rwStorage, rhi::MemoryDomain::Readback,
                                           "deformable ground A", rhi::ResourceState::ShaderWrite}, error)) ||
        !(stateB_ = device_.create_buffer({cellBytes, rwStorage, rhi::MemoryDomain::Readback,
                                           "deformable ground B", rhi::ResourceState::ShaderWrite}, error)) ||
        !(stamps_ = device_.create_buffer({stampBytes, rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDestination,
                                           rhi::MemoryDomain::Upload, "deformable ground stamps",
                                           rhi::ResourceState::ShaderRead}, error)) ||
        !(normalsImprint_ = device_.create_buffer({cellBytes, rwStorage, rhi::MemoryDomain::Readback,
                                                   "deformable ground normals", rhi::ResourceState::ShaderWrite}, error))) {
        return false;
    }
    for (int k = 0; k < 2; ++k) {
        rhi::BindGroupDesc gd;
        gd.layout = layout_;
        gd.debugName = k == 0 ? "deformable ground stamp group" : "deformable ground normal group";
        gd.entries = {
            {0U, constants_[k], {}, 0U, sizeof(DeformableGroundGpuCB), {}},
            {1U, stateA_, {}, 0U, cellBytes, {}},
            {2U, stateB_, {}, 0U, cellBytes, {}},
            {3U, stamps_, {}, 0U, stampBytes, {}},
            {4U, normalsImprint_, {}, 0U, cellBytes, {}},
        };
        if (!(groups_[k] = device_.create_bind_group(gd, error))) return false;
    }
    return reset_flat(0.0F, error);
}

bool DeformableGroundGpuExecutor::reset_flat(float baseHeight, std::string* error) {
    if (!ready()) {
        if (error) *error = "DeformableGroundGpuExecutor: not initialized";
        return false;
    }
    const std::size_t n = static_cast<std::size_t>(cols_) * rows_;
    std::vector<std::array<float, 4>> initA(n, {baseHeight, 0.0F, 0.0F, 0.0F});
    std::vector<std::array<float, 4>> initB(n, {0.0F, 0.0F, 0.0F, 0.0F});
    return device_.write_buffer(stateA_, 0U, std::as_bytes(std::span(initA)), error) &&
           device_.write_buffer(stateB_, 0U, std::as_bytes(std::span(initB)), error);
}

bool DeformableGroundGpuExecutor::dispatch_stamps(std::span<const GroundStampGpu> stamps,
                                                  float recoveryDtSeconds,
                                                  float infillRate,
                                                  std::vector<std::array<float, 4>>* outStateA,
                                                  std::vector<std::array<float, 4>>* outNormalsImprint,
                                                  std::string* error) {
    if (!ready()) {
        if (error) *error = "DeformableGroundGpuExecutor: not initialized";
        return false;
    }
    const std::uint32_t count = static_cast<std::uint32_t>(std::min<std::size_t>(stamps.size(), maxStamps_));
    if (count > 0U) {
        if (!device_.write_buffer(stamps_, 0U, std::as_bytes(stamps.first(count)), error)) return false;
    }

    for (std::uint32_t k = 0U; k < 2U; ++k) {
        DeformableGroundGpuCB cb{};
        cb.gridCounts[0] = cols_;
        cb.gridCounts[1] = rows_;
        cb.gridCounts[2] = count;
        cb.gridCounts[3] = k;
        cb.originStep[0] = x0_;
        cb.originStep[1] = z0_;
        cb.originStep[2] = dx_;
        cb.originStep[3] = dz_;
        cb.profile0[0] = profile_.maxDepthMeters;
        cb.profile0[1] = profile_.rimRatio;
        cb.profile0[2] = profile_.rimWidthScale;
        cb.profile0[3] = profile_.compactionGain;
        cb.profile1[0] = profile_.wetnessGain;
        cb.profile1[1] = profile_.relaxationRate;
        cb.profile1[2] = recoveryDtSeconds;
        cb.profile1[3] = infillRate;
        if (!device_.write_buffer(constants_[k], 0U, std::as_bytes(std::span(&cb, 1U)), error)) return false;
    }

    const auto cmd = device_.begin_commands(rhi::QueueKind::Compute, "deformable ground gpu", error);
    if (!cmd) return false;
    const std::uint32_t gx = (cols_ + 7U) / 8U;
    const std::uint32_t gy = (rows_ + 7U) / 8U;

    // Pass 0: Apply stamps + recovery -> barrier -> Pass 1: Reconstruct normals & imprint mask
    if (!device_.bind_compute_bind_group(cmd, 0U, groups_[0], error) ||
        !device_.dispatch(cmd, pipeline_, gx, gy, 1U, error) ||
        !device_.transition_buffer(cmd, stateA_, rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderWrite, error) ||
        !device_.transition_buffer(cmd, stateB_, rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderWrite, error) ||
        !device_.bind_compute_bind_group(cmd, 0U, groups_[1], error) ||
        !device_.dispatch(cmd, pipeline_, gx, gy, 1U, error)) {
        return false;
    }

    const auto fence = device_.submit(cmd, error);
    if (!fence || !device_.wait(fence, error)) return false;

    const std::size_t n = static_cast<std::size_t>(cols_) * rows_;
    if (outStateA) {
        outStateA->resize(n);
        if (!device_.read_buffer(stateA_, 0U, std::as_writable_bytes(std::span(*outStateA)), error)) return false;
    }
    if (outNormalsImprint) {
        outNormalsImprint->resize(n);
        if (!device_.read_buffer(normalsImprint_, 0U, std::as_writable_bytes(std::span(*outNormalsImprint)), error)) return false;
    }
    return true;
}

} // namespace dve::render
