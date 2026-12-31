#include "dve/profiling.hpp"
#include "dve/render/water_whitewater_gpu_executor.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <cstddef>
#include <cstdint>

namespace dve::render {
namespace {

struct alignas(16) GpuWaterWhitewaterConstants {
    float sunIrradianceTime[4]{};
    float viewDirFlowSpeed[4]{};
    float lightDirDensity[4]{};
    std::uint32_t count{};
    std::uint32_t mode{};
    std::uint32_t seed{};
    float rippleFreq{};
};
static_assert(sizeof(GpuWaterWhitewaterConstants) == 64U);

bool fail(std::string* error, std::string msg) {
    if (error) *error = std::move(msg);
    return false;
}

bool is_finite3(const Float3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

}  // namespace

std::vector<WaterFxSampleGpu> pack_deformable_ground_snow_samples(
    const DeformableGround& ground,
    std::uint32_t stride) {
    const std::uint32_t step = std::max(stride, 1U);
    std::vector<WaterFxSampleGpu> samples;
    samples.reserve((ground.columns() / step + 1U) * (ground.rows() / step + 1U));
    for (std::uint32_t j = 0U; j < ground.rows(); j += step) {
        const float wz = ground.z0() + (static_cast<float>(j) + 0.5F) * ground.dz();
        for (std::uint32_t i = 0U; i < ground.columns(); i += step) {
            const float wx = ground.x0() + (static_cast<float>(i) + 0.5F) * ground.dx();
            GroundQueryResult q{};
            if (!ground.query(wx, wz, q)) continue;
            WaterFxSampleGpu s{};
            s.worldPosDepth[0] = wx;
            s.worldPosDepth[1] = q.height;
            s.worldPosDepth[2] = wz;
            s.worldPosDepth[3] = std::clamp(std::max(q.footprint, q.rut), 0.0F, 1.0F);
            s.baseColorWetness[0] = 0.88F;
            s.baseColorWetness[1] = 0.91F;
            s.baseColorWetness[2] = 0.96F;
            s.baseColorWetness[3] = std::clamp(q.wetness, 0.0F, 1.0F);
            samples.push_back(s);
        }
    }
    return samples;
}

WaterWhitewaterGpuExecutor::WaterWhitewaterGpuExecutor(rhi::IDevice& device) : device_(device) {}
WaterWhitewaterGpuExecutor::~WaterWhitewaterGpuExecutor() { shutdown(); }

void WaterWhitewaterGpuExecutor::shutdown() noexcept {
    if (group_) { (void)device_.destroy_bind_group(group_); group_ = {}; }
    if (pipeline_) { (void)device_.destroy_compute_pipeline(pipeline_); pipeline_ = {}; }
    if (layout_) { (void)device_.destroy_bind_group_layout(layout_); layout_ = {}; }
    if (constants_) { (void)device_.destroy_buffer(constants_); constants_ = {}; }
    if (samplesIn_) { (void)device_.destroy_buffer(samplesIn_); samplesIn_ = {}; }
    if (shadedOut_) { (void)device_.destroy_buffer(shadedOut_); shadedOut_ = {}; }
    capacity_ = 0U;
}

bool WaterWhitewaterGpuExecutor::initialize(std::uint32_t maxSamples,
                                            std::span<const std::byte> shaderSpirv,
                                            std::string* error) {
    shutdown();
    if (maxSamples == 0U || maxSamples > 1048576U) {
        return fail(error, "WaterWhitewaterGpuExecutor maxSamples out of range (1..1048576)");
    }
    if (shaderSpirv.empty()) {
        return fail(error, "WaterWhitewaterGpuExecutor requires non-empty SPIR-V bytes");
    }
    capacity_ = maxSamples;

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
    const std::size_t inBytes = static_cast<std::size_t>(capacity_) * sizeof(WaterFxSampleGpu);
    const std::size_t outBytes = static_cast<std::size_t>(capacity_) * 16U;

    constants_ = make_buf(sizeof(GpuWaterWhitewaterConstants), BU::Constant | BU::CopyDestination,
                          rhi::MemoryDomain::Upload, rhi::ResourceState::ShaderRead, "whitewater_fx_constants");
    samplesIn_ = make_buf(inBytes, storageRW, rhi::MemoryDomain::DeviceLocal,
                          rhi::ResourceState::ShaderRead, "whitewater_fx_samples");
    shadedOut_ = make_buf(outBytes, storageRW, rhi::MemoryDomain::DeviceLocal,
                          rhi::ResourceState::ShaderWrite, "whitewater_fx_out");
    if (!constants_ || !samplesIn_ || !shadedOut_) { shutdown(); return false; }

    rhi::BindGroupLayoutDesc ld{};
    ld.debugName = "whitewater_fx_layout";
    ld.bindings = {
        {0U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Compute},
        {1U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Compute},
        {2U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
    };
    layout_ = device_.create_bind_group_layout(ld, error);
    if (!layout_) { shutdown(); return false; }

    rhi::ComputePipelineDesc pd{};
    pd.debugName = "whitewater_fx_pipeline";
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
    gd.debugName = "whitewater_fx_group";
    gd.entries = {
        {0U, constants_, {}, 0U, sizeof(GpuWaterWhitewaterConstants), {}},
        {1U, samplesIn_, {}, 0U, inBytes, {}},
        {2U, shadedOut_, {}, 0U, outBytes, {}},
    };
    group_ = device_.create_bind_group(gd, error);
    if (!group_) { shutdown(); return false; }
    return true;
}

bool WaterWhitewaterGpuExecutor::execute(std::span<const WaterFxSampleGpu> samples,
                                         const WaterWhitewaterGpuParams& params,
                                         std::vector<std::array<float, 4>>* outShaded,
                                         std::string* error) {
    DVE_PROFILE_ZONE_N("WaterWhitewaterGpuExecutor::execute");
    if (!ready()) return fail(error, "WaterWhitewaterGpuExecutor is not initialized");
    if (samples.empty() || samples.size() > capacity_) {
        return fail(error, "WaterWhitewaterGpuExecutor sample count out of range");
    }
    if (!is_finite3(params.sunIrradiance) || !is_finite3(params.viewDirection) || !is_finite3(params.lightDirection) ||
        !std::isfinite(params.timeSeconds) || !std::isfinite(params.flowSpeed) ||
        !std::isfinite(params.snowCrystalDensity) || !std::isfinite(params.rippleFreq)) {
        return fail(error, "WaterWhitewaterGpuParams contains non-finite values");
    }

    const auto count = static_cast<std::uint32_t>(samples.size());
    GpuWaterWhitewaterConstants c{};
    c.sunIrradianceTime[0] = params.sunIrradiance.x;
    c.sunIrradianceTime[1] = params.sunIrradiance.y;
    c.sunIrradianceTime[2] = params.sunIrradiance.z;
    c.sunIrradianceTime[3] = params.timeSeconds;
    c.viewDirFlowSpeed[0] = params.viewDirection.x;
    c.viewDirFlowSpeed[1] = params.viewDirection.y;
    c.viewDirFlowSpeed[2] = params.viewDirection.z;
    c.viewDirFlowSpeed[3] = std::max(params.flowSpeed, 0.0F);
    c.lightDirDensity[0] = params.lightDirection.x;
    c.lightDirDensity[1] = params.lightDirection.y;
    c.lightDirDensity[2] = params.lightDirection.z;
    c.lightDirDensity[3] = std::clamp(params.snowCrystalDensity, 8.0F, 5000.0F);
    c.count = count;
    c.mode = static_cast<std::uint32_t>(params.mode);
    c.seed = params.seed;
    c.rippleFreq = std::clamp(params.rippleFreq, 0.5F, 50.0F);

    if (!device_.write_buffer(constants_, 0U, std::as_bytes(std::span(&c, 1U)), error) ||
        !device_.write_buffer(samplesIn_, 0U, std::as_bytes(samples), error)) {
        return false;
    }

    auto cmd = device_.begin_commands(rhi::QueueKind::Compute, "water_whitewater_fx", error);
    if (!cmd) return false;
    const std::uint32_t groupsX = (count + 63U) / 64U;
    if (!device_.bind_compute_bind_group(cmd, 0U, group_, error) ||
        !device_.dispatch(cmd, pipeline_, groupsX, 1U, 1U, error)) {
        return false;
    }
    const auto fence = device_.submit(cmd, error);
    if (!fence || !device_.wait(fence, error)) return false;

    if (outShaded) {
        outShaded->resize(count);
        if (!device_.read_buffer(shadedOut_, 0U,
                                 std::as_writable_bytes(std::span(*outShaded)), error)) {
            return false;
        }
    }
    return true;
}

}  // namespace dve::render
