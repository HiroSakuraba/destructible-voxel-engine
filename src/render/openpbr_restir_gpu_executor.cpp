#include "dve/profiling.hpp"
#include "dve/render/openpbr_restir_gpu_executor.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <cstddef>
#include <cstdint>

namespace dve::render {
namespace {

struct alignas(16) GpuOpenPbrRestirConstants {
    float cameraPosCellSize[4]{};
    float sunDirIntensity[4]{};
    std::uint32_t count{};
    std::uint32_t enableDither{};
    std::uint32_t minSpp{};
    std::uint32_t maxSpp{};
};
static_assert(sizeof(GpuOpenPbrRestirConstants) == 48U);

bool fail(std::string* error, std::string msg) {
    if (error) *error = std::move(msg);
    return false;
}

bool is_finite3(const Float3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

}  // namespace

OpenPbrRestirGpuExecutor::OpenPbrRestirGpuExecutor(rhi::IDevice& device) : device_(device) {}
OpenPbrRestirGpuExecutor::~OpenPbrRestirGpuExecutor() { shutdown(); }

void OpenPbrRestirGpuExecutor::shutdown() noexcept {
    for (auto& g : groups_) {
        if (g) { (void)device_.destroy_bind_group(g); g = {}; }
    }
    if (pipeline_) { (void)device_.destroy_compute_pipeline(pipeline_); pipeline_ = {}; }
    if (layout_) { (void)device_.destroy_bind_group_layout(layout_); layout_ = {}; }
    if (constants_) { (void)device_.destroy_buffer(constants_); constants_ = {}; }
    if (surfaceInputs_) { (void)device_.destroy_buffer(surfaceInputs_); surfaceInputs_ = {}; }
    for (auto& b : reservoirs_) {
        if (b) { (void)device_.destroy_buffer(b); b = {}; }
    }
    if (radianceOut_) { (void)device_.destroy_buffer(radianceOut_); radianceOut_ = {}; }
    if (hashKeysOut_) { (void)device_.destroy_buffer(hashKeysOut_); hashKeysOut_ = {}; }
    capacity_ = 0U;
    pingPong_ = 0U;
}

bool OpenPbrRestirGpuExecutor::initialize(std::uint32_t maxElements,
                                          std::span<const std::byte> shaderSpirv,
                                          std::string* error) {
    shutdown();
    if (maxElements == 0U || maxElements > 1048576U) {
        return fail(error, "OpenPbrRestirGpuExecutor maxElements out of range (1..1048576)");
    }
    if (shaderSpirv.empty()) {
        return fail(error, "OpenPbrRestirGpuExecutor requires non-empty SPIR-V shader bytes");
    }
    capacity_ = maxElements;
    pingPong_ = 0U;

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
    const std::size_t inputBytes = static_cast<std::size_t>(capacity_) * sizeof(OpenPbrShadeInputGpu);
    const std::size_t resBytes = static_cast<std::size_t>(capacity_) * sizeof(ReSTIRReservoirGpu);
    const std::size_t radBytes = static_cast<std::size_t>(capacity_) * 16U;
    const std::size_t keyBytes = static_cast<std::size_t>(capacity_) * 8U;

    constants_ = make_buf(sizeof(GpuOpenPbrRestirConstants), BU::Constant | BU::CopyDestination,
                          rhi::MemoryDomain::Upload, rhi::ResourceState::ShaderRead, "openpbr_restir_constants");
    surfaceInputs_ = make_buf(inputBytes, storageRW, rhi::MemoryDomain::DeviceLocal,
                              rhi::ResourceState::ShaderRead, "openpbr_surface_inputs");
    reservoirs_[0] = make_buf(resBytes, storageRW, rhi::MemoryDomain::DeviceLocal,
                              rhi::ResourceState::ShaderRead, "restir_reservoirs_a");
    reservoirs_[1] = make_buf(resBytes, storageRW, rhi::MemoryDomain::DeviceLocal,
                              rhi::ResourceState::ShaderWrite, "restir_reservoirs_b");
    radianceOut_ = make_buf(radBytes, storageRW, rhi::MemoryDomain::DeviceLocal,
                            rhi::ResourceState::ShaderWrite, "openpbr_radiance_out");
    hashKeysOut_ = make_buf(keyBytes, storageRW, rhi::MemoryDomain::DeviceLocal,
                            rhi::ResourceState::ShaderWrite, "restir_hash_keys_out");

    if (!constants_ || !surfaceInputs_ || !reservoirs_[0] || !reservoirs_[1] || !radianceOut_ || !hashKeysOut_) {
        shutdown();
        return false;
    }

    // Zero-initialize ping-pong reservoirs
    const std::vector<std::byte> zeros(std::min<std::size_t>(resBytes, 1024U * 1024U));
    for (std::uint32_t slot = 0U; slot < 2U; ++slot) {
        for (std::size_t off = 0U; off < resBytes; off += zeros.size()) {
            const std::size_t slice = std::min(zeros.size(), resBytes - off);
            if (!device_.write_buffer(reservoirs_[slot], off, std::span(zeros).first(slice), error)) {
                shutdown();
                return false;
            }
        }
    }

    rhi::BindGroupLayoutDesc ld{};
    ld.debugName = "openpbr_restir_layout";
    ld.bindings = {
        {0U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Compute},
        {1U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Compute},
        {2U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Compute},
        {3U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
        {4U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
        {5U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
    };
    layout_ = device_.create_bind_group_layout(ld, error);
    if (!layout_) { shutdown(); return false; }

    rhi::ComputePipelineDesc pd{};
    pd.debugName = "openpbr_restir_pipeline";
    pd.entryPoint = "main";
    pd.bytecode.assign(shaderSpirv.begin(), shaderSpirv.end());
    pd.bindGroupLayouts = {layout_};
    pd.threadsX = 64U;
    pd.threadsY = 1U;
    pd.threadsZ = 1U;
    pipeline_ = device_.create_compute_pipeline(pd, error);
    if (!pipeline_) { shutdown(); return false; }

    for (std::uint32_t p = 0U; p < 2U; ++p) {
        rhi::BindGroupDesc gd{};
        gd.layout = layout_;
        gd.debugName = p == 0U ? "openpbr_restir_group_a" : "openpbr_restir_group_b";
        gd.entries = {
            {0U, constants_, {}, 0U, sizeof(GpuOpenPbrRestirConstants), {}},
            {1U, surfaceInputs_, {}, 0U, inputBytes, {}},
            {2U, reservoirs_[p], {}, 0U, resBytes, {}},
            {3U, radianceOut_, {}, 0U, radBytes, {}},
            {4U, reservoirs_[p ^ 1U], {}, 0U, resBytes, {}},
            {5U, hashKeysOut_, {}, 0U, keyBytes, {}},
        };
        groups_[p] = device_.create_bind_group(gd, error);
        if (!groups_[p]) { shutdown(); return false; }
    }
    return true;
}

bool OpenPbrRestirGpuExecutor::seed_reservoirs(std::span<const ReSTIRReservoirGpu> initialReservoirs,
                                               std::string* error) {
    if (!ready()) return fail(error, "OpenPbrRestirGpuExecutor is not initialized");
    const std::size_t n = std::min<std::size_t>(initialReservoirs.size(), capacity_);
    if (n == 0U) return true;
    return device_.write_buffer(reservoirs_[pingPong_], 0U,
                                std::as_bytes(initialReservoirs.first(n)), error);
}

bool OpenPbrRestirGpuExecutor::execute(std::span<const OpenPbrShadeInputGpu> inputs,
                                       const OpenPbrRestirGpuParams& params,
                                       OpenPbrRestirGpuReadback* outReadback,
                                       std::string* error) {
    DVE_PROFILE_ZONE_N("OpenPbrRestirGpuExecutor::execute");
    if (!ready()) return fail(error, "OpenPbrRestirGpuExecutor is not initialized");
    if (inputs.empty() || inputs.size() > capacity_) {
        return fail(error, "OpenPbrRestirGpuExecutor input count out of range");
    }
    if (!is_finite3(params.cameraPosition) || !is_finite3(params.sunDirection) ||
        !std::isfinite(params.radianceCacheCellSize) || params.radianceCacheCellSize <= 0.0F ||
        !std::isfinite(params.sunIntensity) || params.sunIntensity < 0.0F) {
        return fail(error, "OpenPbrRestirGpuParams contains non-finite or invalid values");
    }

    const auto count = static_cast<std::uint32_t>(inputs.size());
    GpuOpenPbrRestirConstants c{};
    c.cameraPosCellSize[0] = params.cameraPosition.x;
    c.cameraPosCellSize[1] = params.cameraPosition.y;
    c.cameraPosCellSize[2] = params.cameraPosition.z;
    c.cameraPosCellSize[3] = std::clamp(params.radianceCacheCellSize, 0.05F, 64.0F);
    c.sunDirIntensity[0] = params.sunDirection.x;
    c.sunDirIntensity[1] = params.sunDirection.y;
    c.sunDirIntensity[2] = params.sunDirection.z;
    c.sunDirIntensity[3] = params.sunIntensity;
    c.count = count;
    c.enableDither = params.enableFractalDither ? 1U : 0U;
    c.minSpp = std::clamp(params.minSpp, 1U, 64U);
    c.maxSpp = std::clamp(std::max(params.maxSpp, c.minSpp), 1U, 64U);

    if (!device_.write_buffer(constants_, 0U, std::as_bytes(std::span(&c, 1U)), error) ||
        !device_.write_buffer(surfaceInputs_, 0U, std::as_bytes(inputs), error)) {
        return false;
    }

    auto cmd = device_.begin_commands(rhi::QueueKind::Compute, "openpbr_restir_shade", error);
    if (!cmd) return false;
    const std::uint32_t groupsX = (count + 63U) / 64U;
    if (!device_.bind_compute_bind_group(cmd, 0U, groups_[pingPong_], error) ||
        !device_.dispatch(cmd, pipeline_, groupsX, 1U, 1U, error)) {
        return false;
    }

    // Prepare written reservoir buffer to become ShaderRead on next frame's ping-pong swap
    const rhi::BufferHandle writtenRes = reservoirs_[pingPong_ ^ 1U];
    const rhi::BufferHandle readRes = reservoirs_[pingPong_];
    if (!device_.transition_buffer(cmd, writtenRes, rhi::ResourceState::ShaderWrite,
                                   rhi::ResourceState::ShaderRead, error) ||
        !device_.transition_buffer(cmd, readRes, rhi::ResourceState::ShaderRead,
                                   rhi::ResourceState::ShaderWrite, error)) {
        return false;
    }

    const auto fence = device_.submit(cmd, error);
    if (!fence || !device_.wait(fence, error)) return false;

    if (outReadback) {
        outReadback->radianceAndDither.resize(count);
        outReadback->reservoirs.resize(count);
        outReadback->radianceHashKeys.resize(count);
        if (!device_.read_buffer(radianceOut_, 0U,
                                 std::as_writable_bytes(std::span(outReadback->radianceAndDither)), error) ||
            !device_.read_buffer(writtenRes, 0U,
                                 std::as_writable_bytes(std::span(outReadback->reservoirs)), error) ||
            !device_.read_buffer(hashKeysOut_, 0U,
                                 std::as_writable_bytes(std::span(outReadback->radianceHashKeys)), error)) {
            return false;
        }
    }

    pingPong_ ^= 1U;
    return true;
}

}  // namespace dve::render
