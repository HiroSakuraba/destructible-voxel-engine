#include "wet_map_pass.hpp"

#include <span>
#include <vector>

#include "player_shader_blobs.hpp"

namespace dve::player {

void WetMapPass::release_textures() {
    std::string ignored; device_->before_reuse(); ready_ = false; across_ = 0U;
    for (Slot& s : slots_) if (s.group) { (void)device_->destroy_bind_group(s.group, &ignored); s.group = {}; }
    for (auto& v : views_) if (v) { (void)device_->destroy_texture_view(v, &ignored); v = {}; }
    for (auto& t : textures_) if (t) { (void)device_->destroy_texture(t, &ignored); t = {}; }
}

WetMapPass::~WetMapPass() {
    std::string ignored; device_->before_reuse();
    for (Slot& s : slots_) { if (s.group) (void)device_->destroy_bind_group(s.group, &ignored); if (s.constants) (void)device_->destroy_buffer(s.constants, &ignored); }
    release_textures();
    if (pipeline_) (void)device_->destroy_graphics_pipeline(pipeline_, &ignored);
    if (layout_) (void)device_->destroy_bind_group_layout(layout_, &ignored);
}

bool WetMapPass::record(const WetMapFrame& frame, std::string* error) {
    struct Constants { std::array<float, 4> place, fall, wasPlace, wasFall, grid, pass; };
    if (!pipeline_) {
        constexpr auto fragment = rhi::ShaderStage::Fragment; const auto bytes = [](std::span<const std::byte> from) { return std::vector<std::byte>(from.begin(), from.end()); };
        rhi::BindGroupLayoutDesc layout; layout.debugName = "player wet map layout";
        layout.bindings = {{0U, rhi::BindingType::UniformBuffer, fragment}, {1U, rhi::BindingType::SampledTexture, fragment}, {2U, rhi::BindingType::SampledTexture, fragment}, {3U, rhi::BindingType::SampledTexture, fragment}};
        if (!layout_ && !(layout_ = device_->create_bind_group_layout(layout, error))) return false;
        rhi::GraphicsPipelineDesc desc; desc.debugName = "player wet map"; desc.vertexBytecode = bytes(shader_blobs::player_present_vs()); desc.fragmentBytecode = bytes(shader_blobs::player_wet_map_ps());
        desc.bindGroupLayouts = {layout_}; desc.colorFormat = rhi::TextureFormat::RGBA16Float; desc.depthFormat = std::nullopt; desc.cullMode = rhi::CullMode::Disabled; desc.depthTest = false; desc.depthWrite = false;
        if (!(pipeline_ = device_->create_graphics_pipeline(desc, error))) return false;
    }
    if (across_ != frame.texels) {
        release_textures();
        for (std::size_t i = 0; i < 2U; ++i) {
            rhi::TextureDesc d; d.format = rhi::TextureFormat::RGBA16Float; d.width = d.height = frame.texels; d.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
            d.initialState = rhi::ResourceState::ShaderRead; d.debugName = "player wet map";
            if (!(textures_[i] = device_->create_texture(d, error)) || !(views_[i] = device_->create_texture_view({textures_[i], 0U, 1U, 0U, 1U, "player wet map"}, error))) return false;
        }
        across_ = frame.texels;
    }
    const std::size_t next = 1U - latest_; slot_ = (slot_ + 1U) % kFrames; Slot& slot = slots_[slot_]; std::string ignored;
    if (!slot.constants && !(slot.constants = device_->create_buffer({sizeof(Constants), rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload, "player wet map constants", rhi::ResourceState::ShaderRead}, error))) return false;
    if (slot.group && !(slot.still == frame.stillView && slot.moving == frame.movingView && slot.before == views_[latest_])) { device_->before_reuse(); (void)device_->destroy_bind_group(slot.group, &ignored); slot.group = {}; }
    if (!slot.group) {
        rhi::BindGroupDesc group; group.layout = layout_; group.debugName = "player wet map group";
        group.entries = {{0U, slot.constants, {}, 0U, sizeof(Constants), {}}, {1U, {}, frame.stillView, 0U, 0U, frame.sampler}, {2U, {}, frame.movingView, 0U, 0U, frame.sampler}, {3U, {}, views_[latest_], 0U, 0U, frame.sampler}};
        if (!(slot.group = device_->create_bind_group(group, error))) return false;
        slot.still = frame.stillView; slot.moving = frame.movingView; slot.before = views_[latest_];
    }
    Constants c{frame.place, frame.fall, place_, fall_, {frame.grid[0], frame.grid[1], 0.0F, 0.0F}, {frame.most, frame.gain, frame.drying, frame.sheltered}};
    c.fall[3] = frame.unseen; c.wasFall[3] = ready_ ? 1.0F : 0.0F;
    if (!device_->write_buffer(slot.constants, 0U, std::as_bytes(std::span(&c, 1U)), error)) return false;

    using rhi::ResourceState; const auto commands = device_->begin_commands(rhi::QueueKind::Graphics, "player wet map", error); if (!commands) return false;
    const auto reading = [&](ResourceState from, ResourceState to) { return device_->transition_texture(commands, frame.still, from, to, error) && device_->transition_texture(commands, frame.moving, from, to, error); };
    rhi::RenderPassDesc pass; pass.debugName = "player wet map"; pass.colors.push_back({textures_[next], true, 0.0F, 0.0F, 0.0F, 0.0F}); const auto across = static_cast<float>(across_);
    if (!reading(ResourceState::DepthWrite, ResourceState::ShaderRead) || !device_->transition_texture(commands, textures_[next], ResourceState::ShaderRead, ResourceState::RenderTarget, error) || !device_->begin_render_pass(commands, pass, error) ||
        !device_->bind_graphics_pipeline(commands, pipeline_, error) || !device_->bind_graphics_bind_group(commands, 0U, slot.group, error) || !device_->set_viewport(commands, {0.0F, 0.0F, across, across, 0.0F, 1.0F}, error) ||
        !device_->set_scissor(commands, {0, 0, across_, across_}, error) || !device_->bind_index_buffer(commands, frame.triangleIndices, 0U, rhi::IndexFormat::Uint32, error) || !device_->draw_indexed(commands, 3U, 1U, 0U, 0, 0U, error) ||
        !device_->end_render_pass(commands, error) || !device_->transition_texture(commands, textures_[next], ResourceState::RenderTarget, ResourceState::ShaderRead, error) || !reading(ResourceState::ShaderRead, ResourceState::DepthWrite) ||
        !device_->submit(commands, error)) return false;
    latest_ = next; ready_ = true; place_ = frame.place; fall_ = frame.fall;
    return true;
}

} // namespace dve::player
