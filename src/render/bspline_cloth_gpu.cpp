#include "dve/render/bspline_cloth_gpu.hpp"

#include <cstddef>

namespace dve::render {
namespace {
struct alignas(16) BSplineClothEvalCB {
    std::uint32_t dims[4]{};
};
} // namespace

BSplineClothGpuExecutor::~BSplineClothGpuExecutor() { shutdown(); }

void BSplineClothGpuExecutor::shutdown() noexcept {
    std::string ignored;
    device_.before_reuse();
    if (group_) { (void)device_.destroy_bind_group(group_, &ignored); group_ = {}; }
    if (constants_) { (void)device_.destroy_buffer(constants_, &ignored); constants_ = {}; }
    if (ctrlBuffer_) { (void)device_.destroy_buffer(ctrlBuffer_, &ignored); ctrlBuffer_ = {}; }
    if (outPos_) { (void)device_.destroy_buffer(outPos_, &ignored); outPos_ = {}; }
    if (outNormal_) { (void)device_.destroy_buffer(outNormal_, &ignored); outNormal_ = {}; }
    if (pipeline_) { (void)device_.destroy_compute_pipeline(pipeline_, &ignored); pipeline_ = {}; }
    if (layout_) { (void)device_.destroy_bind_group_layout(layout_, &ignored); layout_ = {}; }
    ctrlCols_ = ctrlRows_ = outCols_ = outRows_ = 0U;
}

bool BSplineClothGpuExecutor::initialize(std::uint32_t ctrlCols, std::uint32_t ctrlRows,
                                         std::uint32_t outCols, std::uint32_t outRows,
                                         std::span<const std::byte> shaderSpirv,
                                         std::string* error) {
    shutdown();
    if (ctrlCols < 3U || ctrlRows < 3U || outCols < 2U || outRows < 2U || shaderSpirv.empty()) {
        if (error) *error = "BSplineClothGpuExecutor: invalid control/output dimensions or empty SPIR-V";
        return false;
    }
    ctrlCols_ = ctrlCols;
    ctrlRows_ = ctrlRows;
    outCols_ = outCols;
    outRows_ = outRows;
    const std::size_t ctrlBytes = static_cast<std::size_t>(ctrlCols) * ctrlRows * 16U;
    const std::size_t outBytes = static_cast<std::size_t>(outCols) * outRows * 16U;

    rhi::BindGroupLayoutDesc ld;
    ld.debugName = "bspline cloth gpu layout";
    ld.bindings = {
        {0U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Compute},
        {1U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Compute},
        {2U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
        {3U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
    };
    if (!(layout_ = device_.create_bind_group_layout(ld, error))) return false;

    rhi::ComputePipelineDesc pd;
    pd.debugName = "bspline cloth gpu";
    pd.bytecode.assign(shaderSpirv.begin(), shaderSpirv.end());
    pd.bindGroupLayouts = {layout_};
    pd.threadsX = 8U;
    pd.threadsY = 8U;
    if (!(pipeline_ = device_.create_compute_pipeline(pd, error))) return false;

    const auto outStorage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopySource | rhi::BufferUsage::CopyDestination;
    if (!(constants_ = device_.create_buffer({sizeof(BSplineClothEvalCB), rhi::BufferUsage::Constant,
                                              rhi::MemoryDomain::Upload, "bspline cb",
                                              rhi::ResourceState::ShaderRead}, error)) ||
        !(ctrlBuffer_ = device_.create_buffer({ctrlBytes, rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDestination,
                                               rhi::MemoryDomain::Upload, "bspline ctrl",
                                               rhi::ResourceState::ShaderRead}, error)) ||
        !(outPos_ = device_.create_buffer({outBytes, outStorage, rhi::MemoryDomain::Readback,
                                           "bspline out pos", rhi::ResourceState::ShaderWrite}, error)) ||
        !(outNormal_ = device_.create_buffer({outBytes, outStorage, rhi::MemoryDomain::Readback,
                                              "bspline out nrm", rhi::ResourceState::ShaderWrite}, error))) {
        return false;
    }

    BSplineClothEvalCB cb{{ctrlCols_, ctrlRows_, outCols_, outRows_}};
    if (!device_.write_buffer(constants_, 0U, std::as_bytes(std::span(&cb, 1U)), error)) return false;

    rhi::BindGroupDesc gd;
    gd.layout = layout_;
    gd.debugName = "bspline cloth group";
    gd.entries = {
        {0U, constants_, {}, 0U, sizeof(BSplineClothEvalCB), {}},
        {1U, ctrlBuffer_, {}, 0U, ctrlBytes, {}},
        {2U, outPos_, {}, 0U, outBytes, {}},
        {3U, outNormal_, {}, 0U, outBytes, {}},
    };
    if (!(group_ = device_.create_bind_group(gd, error))) return false;
    return true;
}

bool BSplineClothGpuExecutor::evaluate(std::span<const std::array<float, 4>> controlPoints,
                                       std::vector<std::array<float, 4>>* outPositions,
                                       std::vector<std::array<float, 4>>* outNormals,
                                       std::string* error) {
    const std::size_t ctrlCount = static_cast<std::size_t>(ctrlCols_) * ctrlRows_;
    if (!ready() || controlPoints.size() != ctrlCount) {
        if (error) *error = "BSplineClothGpuExecutor: control point size mismatch";
        return false;
    }
    if (!device_.write_buffer(ctrlBuffer_, 0U, std::as_bytes(controlPoints), error)) return false;

    const auto cmd = device_.begin_commands(rhi::QueueKind::Compute, "bspline cloth eval", error);
    if (!cmd) return false;
    const std::uint32_t gx = (outCols_ + 7U) / 8U;
    const std::uint32_t gy = (outRows_ + 7U) / 8U;
    if (!device_.bind_compute_bind_group(cmd, 0U, group_, error) ||
        !device_.dispatch(cmd, pipeline_, gx, gy, 1U, error)) {
        return false;
    }
    const auto fence = device_.submit(cmd, error);
    if (!fence || !device_.wait(fence, error)) return false;

    const std::size_t outCount = static_cast<std::size_t>(outCols_) * outRows_;
    if (outPositions) {
        outPositions->resize(outCount);
        if (!device_.read_buffer(outPos_, 0U, std::as_writable_bytes(std::span(*outPositions)), error)) return false;
    }
    if (outNormals) {
        outNormals->resize(outCount);
        if (!device_.read_buffer(outNormal_, 0U, std::as_writable_bytes(std::span(*outNormals)), error)) return false;
    }
    return true;
}

} // namespace dve::render
