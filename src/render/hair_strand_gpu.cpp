#include "dve/render/hair_strand_gpu.hpp"

#include <algorithm>
#include <cstddef>

namespace dve::render {
namespace {
struct alignas(16) HairStrandGpuCB {
    std::uint32_t counts[4]{};
    float simParams[4]{};
    float gravityDrag[4]{};
    float windRadius[4]{};
    float planeCollider[4]{};
    float collisionFlags[4]{};
};
} // namespace

HairStrandGpuExecutor::~HairStrandGpuExecutor() { shutdown(); }

void HairStrandGpuExecutor::shutdown() noexcept {
    std::string ignored;
    device_.before_reuse();
    if (group_) { (void)device_.destroy_bind_group(group_, &ignored); group_ = {}; }
    if (constants_) { (void)device_.destroy_buffer(constants_, &ignored); constants_ = {}; }
    if (posInvMass_) { (void)device_.destroy_buffer(posInvMass_, &ignored); posInvMass_ = {}; }
    if (velRestLen_) { (void)device_.destroy_buffer(velRestLen_, &ignored); velRestLen_ = {}; }
    if (spheres_) { (void)device_.destroy_buffer(spheres_, &ignored); spheres_ = {}; }
    if (pipeline_) { (void)device_.destroy_compute_pipeline(pipeline_, &ignored); pipeline_ = {}; }
    if (layout_) { (void)device_.destroy_bind_group_layout(layout_, &ignored); layout_ = {}; }
    strandCount_ = pointsPerStrand_ = maxSpheres_ = 0U;
}

bool HairStrandGpuExecutor::initialize(std::uint32_t strandCount,
                                       std::uint32_t pointsPerStrand,
                                       std::uint32_t maxSphereColliders,
                                       std::span<const std::byte> shaderSpirv,
                                       std::string* error) {
    shutdown();
    if (strandCount == 0U || pointsPerStrand < 2U || pointsPerStrand > 64U || shaderSpirv.empty()) {
        if (error) *error = "HairStrandGpuExecutor: invalid strand dimensions (pointsPerStrand must be 2..64)";
        return false;
    }
    strandCount_ = strandCount;
    pointsPerStrand_ = pointsPerStrand;
    maxSpheres_ = std::max(1U, maxSphereColliders);
    const std::size_t vertBytes = static_cast<std::size_t>(strandCount) * pointsPerStrand * 16U;
    const std::size_t sphereBytes = static_cast<std::size_t>(maxSpheres_) * 16U;

    rhi::BindGroupLayoutDesc ld;
    ld.debugName = "hair strand gpu layout";
    ld.bindings = {
        {0U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Compute},
        {1U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
        {2U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
        {3U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Compute},
    };
    if (!(layout_ = device_.create_bind_group_layout(ld, error))) return false;

    rhi::ComputePipelineDesc pd;
    pd.debugName = "hair strand gpu";
    pd.bytecode.assign(shaderSpirv.begin(), shaderSpirv.end());
    pd.bindGroupLayouts = {layout_};
    pd.threadsX = 64U;
    if (!(pipeline_ = device_.create_compute_pipeline(pd, error))) return false;

    const auto rwStorage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopySource | rhi::BufferUsage::CopyDestination;
    if (!(constants_ = device_.create_buffer({sizeof(HairStrandGpuCB), rhi::BufferUsage::Constant,
                                              rhi::MemoryDomain::Upload, "hair strand cb",
                                              rhi::ResourceState::ShaderRead}, error)) ||
        !(posInvMass_ = device_.create_buffer({vertBytes, rwStorage, rhi::MemoryDomain::Readback,
                                               "hair pos invmass", rhi::ResourceState::ShaderWrite}, error)) ||
        !(velRestLen_ = device_.create_buffer({vertBytes, rwStorage, rhi::MemoryDomain::Readback,
                                               "hair vel rest", rhi::ResourceState::ShaderWrite}, error)) ||
        !(spheres_ = device_.create_buffer({sphereBytes, rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDestination,
                                            rhi::MemoryDomain::Upload, "hair spheres",
                                            rhi::ResourceState::ShaderRead}, error))) {
        return false;
    }

    rhi::BindGroupDesc gd;
    gd.layout = layout_;
    gd.debugName = "hair strand group";
    gd.entries = {
        {0U, constants_, {}, 0U, sizeof(HairStrandGpuCB), {}},
        {1U, posInvMass_, {}, 0U, vertBytes, {}},
        {2U, velRestLen_, {}, 0U, vertBytes, {}},
        {3U, spheres_, {}, 0U, sphereBytes, {}},
    };
    if (!(group_ = device_.create_bind_group(gd, error))) return false;
    return true;
}

bool HairStrandGpuExecutor::upload_strands(std::span<const std::array<float, 4>> posInvMass,
                                           std::span<const std::array<float, 4>> velRestLen,
                                           std::string* error) {
    const std::size_t total = static_cast<std::size_t>(strandCount_) * pointsPerStrand_;
    if (!ready() || posInvMass.size() != total || velRestLen.size() != total) {
        if (error) *error = "HairStrandGpuExecutor: upload size mismatch";
        return false;
    }
    return device_.write_buffer(posInvMass_, 0U, std::as_bytes(posInvMass), error) &&
           device_.write_buffer(velRestLen_, 0U, std::as_bytes(velRestLen), error);
}

bool HairStrandGpuExecutor::step(const HairStrandGpuParams& params,
                                 std::span<const std::array<float, 4>> sphereColliders,
                                 std::uint32_t substeps,
                                 std::vector<std::array<float, 4>>* outPosInvMass,
                                 std::vector<std::array<float, 4>>* outVelRestLen,
                                 std::string* error) {
    if (!ready()) {
        if (error) *error = "HairStrandGpuExecutor: not initialized";
        return false;
    }
    const std::uint32_t sc = static_cast<std::uint32_t>(std::min<std::size_t>(sphereColliders.size(), maxSpheres_));
    if (sc > 0U) {
        if (!device_.write_buffer(spheres_, 0U, std::as_bytes(sphereColliders.first(sc)), error)) return false;
    }
    HairStrandGpuCB cb{};
    cb.counts[0] = strandCount_;
    cb.counts[1] = pointsPerStrand_;
    cb.counts[2] = std::max(1U, params.solverIterations);
    cb.counts[3] = sc;
    cb.simParams[0] = params.dt;
    cb.simParams[1] = params.stretchCompliance;
    cb.simParams[2] = params.bendCompliance;
    cb.simParams[3] = params.linearDamping;
    cb.gravityDrag[0] = params.gravity.x;
    cb.gravityDrag[1] = params.gravity.y;
    cb.gravityDrag[2] = params.gravity.z;
    cb.gravityDrag[3] = params.windDrag;
    cb.windRadius[0] = params.windVelocity.x;
    cb.windRadius[1] = params.windVelocity.y;
    cb.windRadius[2] = params.windVelocity.z;
    cb.windRadius[3] = params.pointRadius;
    cb.planeCollider[0] = params.planeNormal.x;
    cb.planeCollider[1] = params.planeNormal.y;
    cb.planeCollider[2] = params.planeNormal.z;
    cb.planeCollider[3] = params.planeOffset;
    cb.collisionFlags[0] = params.planeEnabled ? 1.0F : 0.0F;
    cb.collisionFlags[1] = params.collisionFriction;
    cb.collisionFlags[2] = params.maxSpeed;
    if (!device_.write_buffer(constants_, 0U, std::as_bytes(std::span(&cb, 1U)), error)) return false;

    const auto cmd = device_.begin_commands(rhi::QueueKind::Compute, "hair strand step", error);
    if (!cmd) return false;
    const std::uint32_t gx = (strandCount_ + 63U) / 64U;
    for (std::uint32_t s = 0U; s < std::max(1U, substeps); ++s) {
        if (!device_.bind_compute_bind_group(cmd, 0U, group_, error) ||
            !device_.dispatch(cmd, pipeline_, gx, 1U, 1U, error) ||
            !device_.transition_buffer(cmd, posInvMass_, rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderWrite, error) ||
            !device_.transition_buffer(cmd, velRestLen_, rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderWrite, error)) {
            return false;
        }
    }
    const auto fence = device_.submit(cmd, error);
    if (!fence || !device_.wait(fence, error)) return false;

    const std::size_t total = static_cast<std::size_t>(strandCount_) * pointsPerStrand_;
    if (outPosInvMass) {
        outPosInvMass->resize(total);
        if (!device_.read_buffer(posInvMass_, 0U, std::as_writable_bytes(std::span(*outPosInvMass)), error)) return false;
    }
    if (outVelRestLen) {
        outVelRestLen->resize(total);
        if (!device_.read_buffer(velRestLen_, 0U, std::as_writable_bytes(std::span(*outVelRestLen)), error)) return false;
    }
    return true;
}

} // namespace dve::render
