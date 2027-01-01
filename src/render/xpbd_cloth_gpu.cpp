#include "dve/render/xpbd_cloth_gpu.hpp"

#include <algorithm>
#include <cstddef>

namespace dve::render {
namespace {
struct alignas(16) XpbdClothConstantsGpu {
    std::uint32_t width{};
    std::uint32_t height{};
    std::uint32_t passKind{};
    float dt{};
    float gravityWind[4]{};
    float params[4]{};
};
} // namespace

XpbdClothGpuExecutor::~XpbdClothGpuExecutor() { shutdown(); }

void XpbdClothGpuExecutor::shutdown() noexcept {
    std::string ignored;
    device_.before_reuse();
    for (auto& row : groups_) for (auto& g : row) if (g) { (void)device_.destroy_bind_group(g, &ignored); g = {}; }
    for (auto& c : constants_) if (c) { (void)device_.destroy_buffer(c, &ignored); c = {}; }
    for (auto& p : pos_) if (p) { (void)device_.destroy_buffer(p, &ignored); p = {}; }
    if (prevPos_) { (void)device_.destroy_buffer(prevPos_, &ignored); prevPos_ = {}; }
    if (velocity_) { (void)device_.destroy_buffer(velocity_, &ignored); velocity_ = {}; }
    if (pipeline_) { (void)device_.destroy_compute_pipeline(pipeline_, &ignored); pipeline_ = {}; }
    if (layout_) { (void)device_.destroy_bind_group_layout(layout_, &ignored); layout_ = {}; }
    width_ = height_ = 0U;
    curPos_ = 0;
}

bool XpbdClothGpuExecutor::initialize(std::uint32_t width, std::uint32_t height,
                                      std::span<const std::byte> shaderSpirv,
                                      std::string* error) {
    shutdown();
    if (width < 2U || height < 2U || shaderSpirv.empty()) {
        if (error) *error = "XpbdClothGpuExecutor: invalid grid or empty SPIR-V";
        return false;
    }
    width_ = width;
    height_ = height;
    const std::size_t bytes = static_cast<std::size_t>(width) * height * 16U;

    rhi::BindGroupLayoutDesc ld;
    ld.debugName = "xpbd cloth gpu layout";
    ld.bindings = {
        {0U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Compute},
        {1U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Compute},
        {2U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
        {3U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
        {4U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
    };
    if (!(layout_ = device_.create_bind_group_layout(ld, error))) return false;

    rhi::ComputePipelineDesc pd;
    pd.debugName = "xpbd cloth gpu";
    pd.bytecode.assign(shaderSpirv.begin(), shaderSpirv.end());
    pd.bindGroupLayouts = {layout_};
    pd.threadsX = 8U;
    pd.threadsY = 8U;
    if (!(pipeline_ = device_.create_compute_pipeline(pd, error))) return false;

    const auto storage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopySource | rhi::BufferUsage::CopyDestination;
    for (int k = 0; k < 3; ++k) {
        if (!(constants_[k] = device_.create_buffer({sizeof(XpbdClothConstantsGpu), rhi::BufferUsage::Constant,
                                                     rhi::MemoryDomain::Upload, "xpbd cloth constants",
                                                     rhi::ResourceState::ShaderRead}, error))) return false;
    }
    for (int i = 0; i < 2; ++i) {
        if (!(pos_[i] = device_.create_buffer({bytes, storage, rhi::MemoryDomain::Readback,
                                               i == 0 ? "xpbd cloth pos A" : "xpbd cloth pos B",
                                               rhi::ResourceState::ShaderRead}, error))) return false;
    }
    if (!(prevPos_ = device_.create_buffer({bytes, storage, rhi::MemoryDomain::Readback,
                                            "xpbd cloth prev", rhi::ResourceState::ShaderWrite}, error)) ||
        !(velocity_ = device_.create_buffer({bytes, storage, rhi::MemoryDomain::Readback,
                                             "xpbd cloth vel", rhi::ResourceState::ShaderWrite}, error))) {
        return false;
    }

    for (int k = 0; k < 3; ++k) {
        for (int i = 0; i < 2; ++i) {
            rhi::BindGroupDesc gd;
            gd.layout = layout_;
            gd.debugName = "xpbd cloth group";
            gd.entries = {
                {0U, constants_[k], {}, 0U, sizeof(XpbdClothConstantsGpu), {}},
                {1U, pos_[i], {}, 0U, bytes, {}},
                {2U, pos_[1 - i], {}, 0U, bytes, {}},
                {3U, prevPos_, {}, 0U, bytes, {}},
                {4U, velocity_, {}, 0U, bytes, {}},
            };
            if (!(groups_[k][i] = device_.create_bind_group(gd, error))) return false;
        }
    }
    return true;
}

bool XpbdClothGpuExecutor::upload_state(std::span<const std::array<float, 4>> posInvMass,
                                        std::span<const std::array<float, 4>> velocity,
                                        std::string* error) {
    const std::size_t n = static_cast<std::size_t>(width_) * height_;
    if (!ready() || posInvMass.size() != n || velocity.size() != n) {
        if (error) *error = "XpbdClothGpuExecutor: state upload size mismatch";
        return false;
    }
    curPos_ = 0;
    std::vector<std::array<float, 4>> prevInit(n);
    for (std::size_t i = 0; i < n; ++i) prevInit[i] = {posInvMass[i][0], posInvMass[i][1], posInvMass[i][2], 0.0F};
    return device_.write_buffer(pos_[0], 0U, std::as_bytes(posInvMass), error) &&
           device_.write_buffer(prevPos_, 0U, std::as_bytes(std::span(prevInit)), error) &&
           device_.write_buffer(velocity_, 0U, std::as_bytes(velocity), error);
}

bool XpbdClothGpuExecutor::step(const XpbdClothGpuParams& params,
                                std::vector<std::array<float, 4>>* outPosInvMass,
                                std::vector<std::array<float, 4>>* outVelocityStrain,
                                std::string* error) {
    if (!ready()) {
        if (error) *error = "XpbdClothGpuExecutor: not initialized";
        return false;
    }
    for (std::uint32_t k = 0U; k < 3U; ++k) {
        XpbdClothConstantsGpu c{};
        c.width = width_;
        c.height = height_;
        c.passKind = k;
        c.dt = params.dt;
        c.gravityWind[0] = params.gravityAndWind.x;
        c.gravityWind[1] = params.gravityAndWind.y;
        c.gravityWind[2] = params.gravityAndWind.z;
        c.gravityWind[3] = params.damping;
        c.params[0] = params.restLength;
        c.params[1] = params.compliance;
        c.params[2] = params.tearStretchRatio;
        c.params[3] = params.floorY;
        if (!device_.write_buffer(constants_[k], 0U, std::as_bytes(std::span(&c, 1U)), error)) return false;
    }

    const auto cmd = device_.begin_commands(rhi::QueueKind::Compute, "xpbd cloth step", error);
    if (!cmd) return false;
    const std::uint32_t gx = (width_ + 7U) / 8U;
    const std::uint32_t gy = (height_ + 7U) / 8U;

    const auto dispatch_pass = [&](int passKind) {
        const int next = 1 - curPos_;
        // prevPos_/velocity_ are read and written by every pass, so they need
        // their own write-to-write barriers between dispatches; a barrier on
        // the position ping-pong buffer does not make their writes visible.
        if (!device_.transition_buffer(cmd, pos_[next], rhi::ResourceState::ShaderRead, rhi::ResourceState::ShaderWrite, error) ||
            !device_.bind_compute_bind_group(cmd, 0U, groups_[passKind][curPos_], error) ||
            !device_.dispatch(cmd, pipeline_, gx, gy, 1U, error) ||
            !device_.transition_buffer(cmd, pos_[next], rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderRead, error) ||
            !device_.transition_buffer(cmd, prevPos_, rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderWrite, error) ||
            !device_.transition_buffer(cmd, velocity_, rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderWrite, error)) {
            return false;
        }
        curPos_ = next;
        return true;
    };

    if (!dispatch_pass(0)) return false;
    const std::uint32_t iters = std::max(1U, params.solverIterations);
    for (std::uint32_t it = 0U; it < iters; ++it) {
        if (!dispatch_pass(1)) return false;
    }
    if (!dispatch_pass(2)) return false;

    const auto fence = device_.submit(cmd, error);
    if (!fence || !device_.wait(fence, error)) return false;

    const std::size_t n = static_cast<std::size_t>(width_) * height_;
    if (outPosInvMass) {
        outPosInvMass->resize(n);
        if (!device_.read_buffer(pos_[curPos_], 0U, std::as_writable_bytes(std::span(*outPosInvMass)), error)) return false;
    }
    if (outVelocityStrain) {
        outVelocityStrain->resize(n);
        if (!device_.read_buffer(velocity_, 0U, std::as_writable_bytes(std::span(*outVelocityStrain)), error)) return false;
    }
    return true;
}

} // namespace dve::render
