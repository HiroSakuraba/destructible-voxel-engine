#include "dve/render/vfx_gpu_executor.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <span>
#include <utility>
#include <vector>

namespace dve::render {
namespace {

struct alignas(16) GpuVfxConstants {
    std::uint32_t passKind{};
    std::uint32_t capacity{};
    std::uint32_t spawnCount{};
    float deltaSeconds{};

    float originRadius[4]{};
    float velocitySpread[4]{};
    float gravityDrag[4]{};
    float cameraLifetime[4]{};

    std::uint32_t frameSeed{};
    std::uint32_t eventCapacity{};
    float particleSize{};
    std::uint32_t sortCount{};
};
static_assert(sizeof(GpuVfxConstants) == 96U);

struct alignas(16) GpuVfxParticle {
    float positionAge[4]{};
    float velocityLifetime[4]{};
    float colorSize[4]{};
    std::uint32_t flagsSeed[4]{};
};
static_assert(sizeof(GpuVfxParticle) == 64U);

bool fail(std::string* error, std::string msg) {
    if (error) *error = std::move(msg);
    return false;
}

} // namespace

VfxGpuExecutor::VfxGpuExecutor(rhi::IDevice& device) : device_(device) {}
VfxGpuExecutor::~VfxGpuExecutor() { shutdown(); }

void VfxGpuExecutor::shutdown() noexcept {
    if (group_) { (void)device_.destroy_bind_group(group_); group_ = {}; }
    if (pipeline_) { (void)device_.destroy_compute_pipeline(pipeline_); pipeline_ = {}; }
    if (layout_) { (void)device_.destroy_bind_group_layout(layout_); layout_ = {}; }
    if (constants_) { (void)device_.destroy_buffer(constants_); constants_ = {}; }
    if (particles_) { (void)device_.destroy_buffer(particles_); particles_ = {}; }
    if (counters_) { (void)device_.destroy_buffer(counters_); counters_ = {}; }
    if (aliveIndices_) { (void)device_.destroy_buffer(aliveIndices_); aliveIndices_ = {}; }
    if (events_) { (void)device_.destroy_buffer(events_); events_ = {}; }
    if (indirectArgs_) { (void)device_.destroy_buffer(indirectArgs_); indirectArgs_ = {}; }
    plan_ = {};
}

bool VfxGpuExecutor::initialize(const VfxGpuFramePlan& plan,
                                std::span<const std::byte> shaderSpirv,
                                std::uint32_t eventCapacity,
                                std::string* error) {
    shutdown();
    if (!plan.enabled || !plan.validate(error)) {
        return fail(error, error && !error->empty() ? *error : "VfxGpuFramePlan is disabled or invalid");
    }
    if (shaderSpirv.empty()) {
        return fail(error, "VfxGpuExecutor requires non-empty SPIR-V shader bytes");
    }
    if (plan.maximumParticles == 0U || plan.maximumParticles > 1048576U) {
        return fail(error, "VfxGpuExecutor particle capacity out of range (1..1048576)");
    }
    if (eventCapacity > 1048576U) {
        return fail(error, "VfxGpuExecutor event capacity out of range (0..1048576)");
    }
    plan_ = plan;
    eventCapacity_ = std::max(eventCapacity, 1U);

    auto make_buf = [&](std::size_t bytes, rhi::BufferUsage usage, rhi::MemoryDomain mem,
                        rhi::ResourceState state, const char* name) {
        rhi::BufferDesc d{};
        d.bytes = bytes;
        d.usage = usage;
        d.memory = mem;
        d.initialState = state;
        d.debugName = name;
        return device_.create_buffer(d, error);
    };

    using BU = rhi::BufferUsage;
    const auto storageRW = BU::Storage | BU::CopySource | BU::CopyDestination;
    constants_ = make_buf(sizeof(GpuVfxConstants), BU::Constant | BU::CopyDestination,
                          rhi::MemoryDomain::Upload, rhi::ResourceState::ShaderRead, "vfx_constants");
    particles_ = make_buf(static_cast<std::size_t>(plan_.maximumParticles) * sizeof(GpuVfxParticle),
                          storageRW, rhi::MemoryDomain::DeviceLocal, rhi::ResourceState::ShaderWrite,
                          "vfx_particles");
    counters_ = make_buf(4U * sizeof(std::uint32_t), storageRW,
                         rhi::MemoryDomain::DeviceLocal, rhi::ResourceState::ShaderWrite, "vfx_counters");
    aliveIndices_ = make_buf(static_cast<std::size_t>(plan_.maximumParticles) * sizeof(std::uint32_t),
                             storageRW, rhi::MemoryDomain::DeviceLocal, rhi::ResourceState::ShaderWrite,
                             "vfx_alive_indices");
    events_ = make_buf(static_cast<std::size_t>(eventCapacity_) * 16U, storageRW,
                       rhi::MemoryDomain::DeviceLocal, rhi::ResourceState::ShaderWrite, "vfx_events");
    indirectArgs_ = make_buf(4U * sizeof(std::uint32_t), storageRW | BU::Indirect,
                             rhi::MemoryDomain::DeviceLocal, rhi::ResourceState::ShaderWrite,
                             "vfx_indirect_args");
    if (!constants_ || !particles_ || !counters_ || !aliveIndices_ || !events_ || !indirectArgs_) {
        shutdown();
        return false;
    }

    // Zero-initialize particle flags in bounded 1 MiB chunks to avoid a 64 MiB one-shot spike.
    const std::size_t totalBytes = static_cast<std::size_t>(plan_.maximumParticles) * sizeof(GpuVfxParticle);
    constexpr std::size_t kChunkBytes = 1024U * 1024U;
    const std::vector<std::byte> zeros(std::min(totalBytes, kChunkBytes));
    for (std::size_t offset = 0U; offset < totalBytes; offset += zeros.size()) {
        const std::size_t slice = std::min(zeros.size(), totalBytes - offset);
        if (!device_.write_buffer(particles_, offset, std::span(zeros).first(slice), error)) {
            shutdown();
            return false;
        }
    }

    rhi::BindGroupLayoutDesc ld{};
    ld.debugName = "vfx_gpu_layout";
    ld.bindings = {
        {0U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Compute},
        {1U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
        {2U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
        {3U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
        {4U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
        {5U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
    };
    layout_ = device_.create_bind_group_layout(ld, error);
    if (!layout_) { shutdown(); return false; }

    rhi::ComputePipelineDesc pd{};
    pd.debugName = "vfx_gpu_pipeline";
    pd.entryPoint = "main";
    pd.bytecode.assign(shaderSpirv.begin(), shaderSpirv.end());
    pd.bindGroupLayouts = {layout_};
    pd.threadsX = 64U;
    pd.threadsY = 1U;
    pd.threadsZ = 1U;
    pipeline_ = device_.create_compute_pipeline(pd, error);
    if (!pipeline_) { shutdown(); return false; }

    rhi::BindGroupDesc gd{};
    gd.layout = layout_;
    gd.debugName = "vfx_gpu_group";
    gd.entries = {
        {0U, constants_, {}, 0U, sizeof(GpuVfxConstants), {}},
        {1U, particles_, {}, 0U, static_cast<std::size_t>(plan_.maximumParticles) * sizeof(GpuVfxParticle), {}},
        {2U, counters_, {}, 0U, 4U * sizeof(std::uint32_t), {}},
        {3U, aliveIndices_, {}, 0U, static_cast<std::size_t>(plan_.maximumParticles) * sizeof(std::uint32_t), {}},
        {4U, events_, {}, 0U, static_cast<std::size_t>(eventCapacity_) * 16U, {}},
        {5U, indirectArgs_, {}, 0U, 4U * sizeof(std::uint32_t), {}},
    };
    group_ = device_.create_bind_group(gd, error);
    if (!group_) { shutdown(); return false; }
    return true;
}

bool VfxGpuExecutor::step(const VfxGpuStepParams& params,
                          VfxGpuTelemetry* outTelemetry,
                          std::string* error) {
    if (!ready()) return fail(error, "VfxGpuExecutor is not initialized");
    const auto finite3 = [](const Float3& v) noexcept {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    };
    if (!std::isfinite(params.deltaSeconds) || params.deltaSeconds < 0.0F ||
        !finite3(params.origin) || !finite3(params.initialVelocity) ||
        !finite3(params.gravity) || !finite3(params.cameraPosition) ||
        !std::isfinite(params.spawnRadius) || params.spawnRadius < 0.0F ||
        !std::isfinite(params.speedSpread) || params.speedSpread < 0.0F ||
        !std::isfinite(params.drag) || params.drag < 0.0F ||
        !std::isfinite(params.lifetimeSeconds) || params.lifetimeSeconds <= 0.0F ||
        !std::isfinite(params.particleSize) || params.particleSize <= 0.0F) {
        return fail(error, "VfxGpuStepParams contains non-finite or out-of-range values");
    }
    GpuVfxConstants c{};
    c.capacity = plan_.maximumParticles;
    c.spawnCount = std::min(params.spawnCount, plan_.maximumParticles);
    c.deltaSeconds = params.deltaSeconds;
    c.originRadius[0] = params.origin.x; c.originRadius[1] = params.origin.y;
    c.originRadius[2] = params.origin.z; c.originRadius[3] = params.spawnRadius;
    c.velocitySpread[0] = params.initialVelocity.x; c.velocitySpread[1] = params.initialVelocity.y;
    c.velocitySpread[2] = params.initialVelocity.z; c.velocitySpread[3] = params.speedSpread;
    c.gravityDrag[0] = params.gravity.x; c.gravityDrag[1] = params.gravity.y;
    c.gravityDrag[2] = params.gravity.z; c.gravityDrag[3] = params.drag;
    c.cameraLifetime[0] = params.cameraPosition.x; c.cameraLifetime[1] = params.cameraPosition.y;
    c.cameraLifetime[2] = params.cameraPosition.z; c.cameraLifetime[3] = params.lifetimeSeconds;
    c.frameSeed = params.frameSeed;
    c.eventCapacity = eventCapacity_;
    c.particleSize = params.particleSize;
    // The sort pass is a single-thread O(n^2) selection sort; cap it so a large
    // sortCount cannot hang the GPU (particles past the cap stay unsorted).
    c.sortCount = std::min({params.sortCount, plan_.maximumParticles, 2048U});

    for (const auto& d : plan_.dispatches) {
        c.passKind = static_cast<std::uint32_t>(d.pass);
        if (!device_.write_buffer(constants_, 0U, std::as_bytes(std::span(&c, 1U)), error)) return false;
        auto cmd = device_.begin_commands(rhi::QueueKind::Compute, "vfx_gpu_pass", error);
        if (!cmd ||
            !device_.bind_compute_bind_group(cmd, 0U, group_, error) ||
            !device_.dispatch(cmd, pipeline_, d.groupsX, d.groupsY, d.groupsZ, error)) {
            return false;
        }
        const auto fence = device_.submit(cmd, error);
        if (!fence || !device_.wait(fence, error)) return false;
    }

    if (outTelemetry) {
        std::array<std::uint32_t, 4> counters{};
        std::array<std::uint32_t, 4> indirect{};
        if (!device_.read_buffer(counters_, 0U, std::as_writable_bytes(std::span(counters)), error) ||
            !device_.read_buffer(indirectArgs_, 0U, std::as_writable_bytes(std::span(indirect)), error)) {
            return false;
        }
        outTelemetry->aliveCount = counters[0];
        outTelemetry->spawnedCount = std::min(counters[1], c.spawnCount);
        outTelemetry->eventCount = counters[2];
        outTelemetry->compactedCount = counters[3];
        outTelemetry->indirectVertexCount = indirect[0];
        outTelemetry->indirectInstanceCount = indirect[1];
    }
    return true;
}

} // namespace dve::render
