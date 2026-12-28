// A driver that refuses a crystal shader while it compiles beside the game must be learned
// of in CrystalPass::prepare(), where the object can still be drawn opaque — not at submit,
// where the frame simply fails, every frame. The fake device below models the Vulkan one:
// pipelines are made in the background and a refusal only shows when the build is answered
// for (graphics_pipeline_state / wait_graphics_pipeline), never at creation.
#include "crystal_pass.hpp"

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include "dve/geology/mineral_specimens.hpp"

using namespace dve;
namespace {

void check(bool value, const char* why) { if (!value) throw std::runtime_error(why); }

class FakeDevice final : public rhi::IDevice {
public:
    std::unordered_set<std::string> refused; // debug names the "driver" will not make

    void build_pipelines_in_background(bool on) noexcept override { background_ = on; }

    [[nodiscard]] rhi::GraphicsPipelineHandle create_graphics_pipeline(
        const rhi::GraphicsPipelineDesc& desc, std::string*) override {
        return start(desc);
    }
    [[nodiscard]] rhi::GraphicsPipelineHandle create_graphics_pipeline_async(
        const rhi::GraphicsPipelineDesc& desc, std::string*) override {
        return start(desc);
    }
    [[nodiscard]] rhi::PipelineBuildState graphics_pipeline_state(
        rhi::GraphicsPipelineHandle handle, std::string* error) override {
        Build& build = builds_.at(handle.index);
        if (build.polls++ == 0U) return rhi::PipelineBuildState::Building;
        return finish(build, error);
    }
    [[nodiscard]] rhi::PipelineBuildState wait_graphics_pipeline(
        rhi::GraphicsPipelineHandle handle, std::string* error) override {
        return finish(builds_.at(handle.index), error);
    }
    bool destroy_graphics_pipeline(rhi::GraphicsPipelineHandle, std::string*) override { return true; }

    [[nodiscard]] const rhi::DeviceCapabilities& capabilities() const noexcept override { return capabilities_; }
    [[nodiscard]] rhi::DeviceStatistics statistics() const noexcept override { return {}; }
    [[nodiscard]] rhi::DeviceStatus status() const noexcept override { return rhi::DeviceStatus::Ready; }
    [[nodiscard]] std::string_view device_loss_reason() const noexcept override { return {}; }
    [[nodiscard]] rhi::BufferHandle create_buffer(const rhi::BufferDesc&, std::string*) override { return {next_++, 1U}; }
    bool destroy_buffer(rhi::BufferHandle, std::string*) override { return true; }
    bool write_buffer(rhi::BufferHandle, std::size_t, std::span<const std::byte>, std::string*) override { return true; }
    bool read_buffer(rhi::BufferHandle, std::size_t, std::span<std::byte>, std::string*) override { return true; }
    [[nodiscard]] rhi::TextureHandle create_texture(const rhi::TextureDesc&, std::string*) override { return {next_++, 1U}; }
    bool destroy_texture(rhi::TextureHandle, std::string*) override { return true; }
    [[nodiscard]] rhi::TextureViewHandle create_texture_view(const rhi::TextureViewDesc&, std::string*) override { return {next_++, 1U}; }
    bool destroy_texture_view(rhi::TextureViewHandle, std::string*) override { return true; }
    [[nodiscard]] rhi::SamplerHandle create_sampler(const rhi::SamplerDesc&, std::string*) override { return {next_++, 1U}; }
    bool destroy_sampler(rhi::SamplerHandle, std::string*) override { return true; }
    [[nodiscard]] rhi::SwapchainHandle create_swapchain(const rhi::SwapchainDesc&, std::string*) override { return {next_++, 1U}; }
    bool destroy_swapchain(rhi::SwapchainHandle, std::string*) override { return true; }
    [[nodiscard]] rhi::AcquiredSwapchainImage acquire_next_image(rhi::SwapchainHandle, std::string*) override { return {}; }
    [[nodiscard]] rhi::PresentResult present(rhi::SwapchainHandle, rhi::FenceHandle, std::string*) override {
        return rhi::PresentResult::Presented;
    }
    [[nodiscard]] rhi::BindGroupLayoutHandle create_bind_group_layout(const rhi::BindGroupLayoutDesc&, std::string*) override {
        return {next_++, 1U};
    }
    bool destroy_bind_group_layout(rhi::BindGroupLayoutHandle, std::string*) override { return true; }
    [[nodiscard]] rhi::BindGroupHandle create_bind_group(const rhi::BindGroupDesc&, std::string*) override { return {next_++, 1U}; }
    bool destroy_bind_group(rhi::BindGroupHandle, std::string*) override { return true; }
    [[nodiscard]] rhi::ComputePipelineHandle create_compute_pipeline(const rhi::ComputePipelineDesc&, std::string*) override {
        return {next_++, 1U};
    }
    bool destroy_compute_pipeline(rhi::ComputePipelineHandle, std::string*) override { return true; }
    [[nodiscard]] rhi::CommandListHandle begin_commands(rhi::QueueKind, std::string_view, std::string*) override {
        return {next_++, 1U};
    }
    bool copy_buffer(rhi::CommandListHandle, rhi::BufferHandle, std::size_t, rhi::BufferHandle,
                     std::size_t, std::size_t, std::string*) override { return true; }
    bool transition_buffer(rhi::CommandListHandle, rhi::BufferHandle, rhi::ResourceState,
                           rhi::ResourceState, std::string*) override { return true; }
    bool transition_texture(rhi::CommandListHandle, rhi::TextureHandle, rhi::ResourceState,
                            rhi::ResourceState, std::string*) override { return true; }
    bool dispatch(rhi::CommandListHandle, rhi::ComputePipelineHandle, std::uint32_t, std::uint32_t,
                  std::uint32_t, std::string*) override { return true; }
    bool begin_debug_label(rhi::CommandListHandle, std::string_view, std::string*) override { return true; }
    bool end_debug_label(rhi::CommandListHandle, std::string*) override { return true; }
    [[nodiscard]] rhi::TimestampQueryPoolHandle create_timestamp_query_pool(
        std::uint32_t, std::string_view, std::string*) override { return {next_++, 1U}; }
    bool destroy_timestamp_query_pool(rhi::TimestampQueryPoolHandle, std::string*) override { return true; }
    bool write_timestamp(rhi::CommandListHandle, rhi::TimestampQueryPoolHandle, std::uint32_t,
                         std::string*) override { return true; }
    bool resolve_timestamps(rhi::TimestampQueryPoolHandle, std::uint32_t, std::span<std::uint64_t>,
                            std::string*) override { return true; }
    [[nodiscard]] rhi::FenceHandle submit(rhi::CommandListHandle, std::string*) override { return {1U}; }
    [[nodiscard]] bool fence_complete(rhi::FenceHandle) const noexcept override { return true; }
    bool wait(rhi::FenceHandle, std::string*) override { return true; }
    void wait_idle() noexcept override {}

private:
    struct Build { bool refused{}; std::uint32_t polls{}; };
    [[nodiscard]] rhi::GraphicsPipelineHandle start(const rhi::GraphicsPipelineDesc& desc) {
        const std::uint32_t index = next_++;
        builds_[index] = Build{refused.contains(desc.debugName), background_ ? 0U : 1U};
        return {index, 1U};
    }
    [[nodiscard]] rhi::PipelineBuildState finish(Build& build, std::string* error) {
        if (!build.refused) return rhi::PipelineBuildState::Ready;
        if (error != nullptr) *error = "vkCreateGraphicsPipelines failed: the driver said no";
        return rhi::PipelineBuildState::Failed;
    }
    rhi::DeviceCapabilities capabilities_;
    std::unordered_map<std::uint32_t, Build> builds_;
    std::uint32_t next_{1U};
    bool background_{};
};

[[nodiscard]] CrystalOptics clear_crystals() {
    auto scene = std::make_shared<geo::SpecimenScene>();
    geo::SpecimenMaterial material;
    material.kind = geo::OpticKind::Clear; // no reflections: the "clear crystals" shader
    scene->materials.push_back(material);
    CrystalOptics optics;
    optics.placements.push_back(CrystalPlacement{scene});
    return optics;
}

using State = rhi::PipelineBuildState;

void test() {
    const CrystalOptics optics = clear_crystals();
    std::string why;

    { // Waited for (no window / a kept picture): the refusal is the answer, not Ready
        FakeDevice device;
        device.build_pipelines_in_background(true);
        device.refused = {"clear crystals"};
        player::CrystalPass pass(device);
        why.clear();
        check(pass.prepare(true, false, optics, &why) == State::Failed,
              "waited-for crystal refusal was reported Ready");
        check(!why.empty(), "waited-for crystal refusal gave no reason");
        check(pass.prepare(true, false, optics, &why) == State::Failed,
              "crystal refusal did not stay Failed");
    }
    { // Beside the game: Building while it compiles, then the refusal, for the opaque fall-back
        FakeDevice device;
        device.build_pipelines_in_background(true);
        device.refused = {"clear crystals"};
        player::CrystalPass pass(device);
        check(pass.prepare(false, false, optics, &why) == State::Building,
              "compiling crystal shader was not Building");
        why.clear();
        check(pass.prepare(false, false, optics, &why) == State::Failed,
              "background crystal refusal never surfaced");
        check(!why.empty(), "background crystal refusal gave no reason");
    }
    { // The picture-copy shader is answered for too, not only the shading ones
        FakeDevice device;
        device.build_pipelines_in_background(true);
        device.refused = {"crystal picture copy"};
        player::CrystalPass pass(device);
        check(pass.prepare(true, false, optics, &why) == State::Failed,
              "refused crystal picture copy was reported Ready");
    }
    { // The denoiser-guide shader likewise, and only when a guide is wanted
        FakeDevice device;
        device.build_pipelines_in_background(true);
        device.refused = {"clear crystals for a denoiser"};
        player::CrystalPass pass(device);
        check(pass.prepare(true, false, optics, &why) == State::Ready,
              "guide shader was made ready without being wanted");
        check(pass.prepare(true, true, optics, &why) == State::Failed,
              "refused crystal guide shader was reported Ready");
    }
    { // Nothing refused: Ready at once when waited for, Building then Ready beside the game
        FakeDevice device;
        device.build_pipelines_in_background(true);
        player::CrystalPass pass(device);
        check(pass.prepare(true, true, optics, &why) == State::Ready,
              "sound crystal shaders were not Ready when waited for");
        FakeDevice beside;
        beside.build_pipelines_in_background(true);
        player::CrystalPass later(beside);
        check(later.prepare(false, false, optics, &why) == State::Building,
              "sound crystal shaders were not Building beside the game");
        check(later.prepare(false, false, optics, &why) == State::Ready,
              "sound crystal shaders never became Ready beside the game");
    }
}

} // namespace

int main() {
    try {
        test();
        std::cout << "crystal prepare refusal PASS\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
