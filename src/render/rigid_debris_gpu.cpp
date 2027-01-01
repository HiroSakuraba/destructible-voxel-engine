#include "dve/render/rigid_debris_gpu.hpp"

#include <algorithm>
#include <cstddef>

namespace dve::render {
namespace {
struct alignas(16) RigidDebrisGpuCB {
    std::uint32_t counts[4]{};
    float gravityDt[4]{};
    float groundPlane[4]{};
    float solverParams[4]{};
};
} // namespace

RigidDebrisGpuExecutor::~RigidDebrisGpuExecutor() { shutdown(); }

void RigidDebrisGpuExecutor::shutdown() noexcept {
    std::string ignored;
    device_.before_reuse();
    for (auto& g : groups_) if (g) { (void)device_.destroy_bind_group(g, &ignored); g = {}; }
    for (auto& b : bodies_) if (b) { (void)device_.destroy_buffer(b, &ignored); b = {}; }
    if (constants_) { (void)device_.destroy_buffer(constants_, &ignored); constants_ = {}; }
    if (pipeline_) { (void)device_.destroy_compute_pipeline(pipeline_, &ignored); pipeline_ = {}; }
    if (layout_) { (void)device_.destroy_bind_group_layout(layout_, &ignored); layout_ = {}; }
    maxBodies_ = activeBodies_ = 0U;
    curBuf_ = 0;
}

bool RigidDebrisGpuExecutor::initialize(std::uint32_t maxBodies,
                                        std::span<const std::byte> shaderSpirv,
                                        std::string* error) {
    shutdown();
    if (maxBodies == 0U || shaderSpirv.empty()) {
        if (error) *error = "RigidDebrisGpuExecutor: invalid maxBodies or empty SPIR-V";
        return false;
    }
    maxBodies_ = maxBodies;
    const std::size_t bytes = static_cast<std::size_t>(maxBodies) * sizeof(RigidDebrisBodyGpu);

    rhi::BindGroupLayoutDesc ld;
    ld.debugName = "rigid debris gpu layout";
    ld.bindings = {
        {0U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Compute},
        {1U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Compute},
        {2U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
    };
    if (!(layout_ = device_.create_bind_group_layout(ld, error))) return false;

    rhi::ComputePipelineDesc pd;
    pd.debugName = "rigid debris gpu";
    pd.bytecode.assign(shaderSpirv.begin(), shaderSpirv.end());
    pd.bindGroupLayouts = {layout_};
    pd.threadsX = 64U;
    if (!(pipeline_ = device_.create_compute_pipeline(pd, error))) return false;

    if (!(constants_ = device_.create_buffer({sizeof(RigidDebrisGpuCB), rhi::BufferUsage::Constant,
                                              rhi::MemoryDomain::Upload, "rigid debris cb",
                                              rhi::ResourceState::ShaderRead}, error))) return false;

    const auto storage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopySource | rhi::BufferUsage::CopyDestination;
    for (int i = 0; i < 2; ++i) {
        if (!(bodies_[i] = device_.create_buffer({bytes, storage, rhi::MemoryDomain::Readback,
                                                  i == 0 ? "rigid bodies A" : "rigid bodies B",
                                                  rhi::ResourceState::ShaderRead}, error))) return false;
    }
    for (int i = 0; i < 2; ++i) {
        rhi::BindGroupDesc gd;
        gd.layout = layout_;
        gd.debugName = i == 0 ? "rigid debris A->B" : "rigid debris B->A";
        gd.entries = {
            {0U, constants_, {}, 0U, sizeof(RigidDebrisGpuCB), {}},
            {1U, bodies_[i], {}, 0U, bytes, {}},
            {2U, bodies_[1 - i], {}, 0U, bytes, {}},
        };
        if (!(groups_[i] = device_.create_bind_group(gd, error))) return false;
    }
    return true;
}

bool RigidDebrisGpuExecutor::upload_bodies(std::span<const RigidDebrisBodyGpu> bodies,
                                           std::string* error) {
    if (!ready() || bodies.empty() || bodies.size() > maxBodies_) {
        if (error) *error = "RigidDebrisGpuExecutor: upload body count out of range";
        return false;
    }
    curBuf_ = 0;
    activeBodies_ = static_cast<std::uint32_t>(bodies.size());
    return device_.write_buffer(bodies_[0], 0U, std::as_bytes(bodies), error);
}

bool RigidDebrisGpuExecutor::step(const RigidDebrisGpuParams& params,
                                  std::uint32_t substeps,
                                  std::vector<RigidDebrisBodyGpu>* outBodies,
                                  std::string* error) {
    if (!ready() || activeBodies_ == 0U) {
        if (error) *error = "RigidDebrisGpuExecutor: not initialized or no bodies uploaded";
        return false;
    }
    RigidDebrisGpuCB cb{};
    cb.counts[0] = activeBodies_;
    cb.counts[1] = params.enablePairwiseCollisions ? 1U : 0U;
    cb.gravityDt[0] = params.gravity.x;
    cb.gravityDt[1] = params.gravity.y;
    cb.gravityDt[2] = params.gravity.z;
    cb.gravityDt[3] = params.dt;
    cb.groundPlane[0] = params.groundNormal.x;
    cb.groundPlane[1] = params.groundNormal.y;
    cb.groundPlane[2] = params.groundNormal.z;
    cb.groundPlane[3] = params.groundOffset;
    cb.solverParams[0] = params.linearDamping;
    cb.solverParams[1] = params.angularDamping;
    cb.solverParams[2] = 0.02F;
    cb.solverParams[3] = params.baumgarte;
    if (!device_.write_buffer(constants_, 0U, std::as_bytes(std::span(&cb, 1U)), error)) return false;

    const auto cmd = device_.begin_commands(rhi::QueueKind::Compute, "rigid debris step", error);
    if (!cmd) return false;
    const std::uint32_t gx = (activeBodies_ + 63U) / 64U;

    for (std::uint32_t s = 0U; s < std::max(1U, substeps); ++s) {
        const int next = 1 - curBuf_;
        if (!device_.transition_buffer(cmd, bodies_[next], rhi::ResourceState::ShaderRead, rhi::ResourceState::ShaderWrite, error) ||
            !device_.bind_compute_bind_group(cmd, 0U, groups_[curBuf_], error) ||
            !device_.dispatch(cmd, pipeline_, gx, 1U, 1U, error) ||
            !device_.transition_buffer(cmd, bodies_[next], rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderRead, error)) {
            return false;
        }
        curBuf_ = next;
    }
    const auto fence = device_.submit(cmd, error);
    if (!fence || !device_.wait(fence, error)) return false;

    if (outBodies) {
        outBodies->resize(activeBodies_);
        if (!device_.read_buffer(bodies_[curBuf_], 0U, std::as_writable_bytes(std::span(*outBodies)), error)) return false;
    }
    return true;
}

} // namespace dve::render
