#include "hud_pass.hpp"

#include <algorithm>
#include <span>
#include <vector>

#include "player_shader_blobs.hpp"

namespace dve::player {

HudPass::~HudPass() {
    std::string ignored; device_->before_reuse();
    for (Slot& s : slots_) {
        for (Buffers& b : s.frames) {
            if (b.group) (void)device_->destroy_bind_group(b.group, &ignored);
            if (b.quads) (void)device_->destroy_buffer(b.quads, &ignored);
            if (b.constants) (void)device_->destroy_buffer(b.constants, &ignored);
        }
        if (s.pipeline) (void)device_->destroy_graphics_pipeline(s.pipeline, &ignored);
    }
    if (indices_) (void)device_->destroy_buffer(indices_, &ignored);
    if (lettersView_) (void)device_->destroy_texture_view(lettersView_, &ignored);
    if (letters_) (void)device_->destroy_texture(letters_, &ignored);
    if (sampler_) (void)device_->destroy_sampler(sampler_, &ignored);
    if (layout_) (void)device_->destroy_bind_group_layout(layout_, &ignored);
}

bool HudPass::prepare(ui::HudPainter& painter, const ui::HudCanvas& canvas, std::uint32_t width, std::uint32_t height, rhi::TextureFormat format, std::size_t slot, std::string* error) {
    const auto bytes = [](std::span<const std::byte> from) { return std::vector<std::byte>(from.begin(), from.end()); };
    Slot& s = slots_[slot]; s.count = 0U;
    const std::span<const ui::HudQuad> quads = painter.paint(canvas, width, height);
    if (quads.empty() || shader_blobs::player_hud_vs().empty() || shader_blobs::player_hud_ps().empty()) return true;
    std::string ignored;
    if (!layout_) {
        rhi::BindGroupLayoutDesc layout; layout.debugName = "player display layout";
        layout.bindings = {{0U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Vertex}, {1U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Vertex}, {2U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment}};
        if (!(layout_ = device_->create_bind_group_layout(layout, error))) return false;
    }
    if (!sampler_) {
        rhi::SamplerDesc sampler; sampler.addressU = sampler.addressV = sampler.addressW = rhi::AddressMode::ClampToEdge; sampler.debugName = "player display letters";
        if (!(sampler_ = device_->create_sampler(sampler, error))) return false;
    }
    if (!letters_) {
        rhi::TextureDesc t; t.width = ui::HudPainter::kAtlasWidth; t.height = ui::HudPainter::kAtlasHeight; t.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination; t.initialState = rhi::ResourceState::ShaderRead; t.debugName = "player display letters";
        if (!(letters_ = device_->create_texture(t, error))) return false;
        lettersRevision_ = 0U; lettersOf_ = nullptr; // what is in it is not the painter's yet
    }
    if (!lettersView_ && !(lettersView_ = device_->create_texture_view({letters_, 0U, 1U, 0U, 1U, "player display letters"}, error))) return false;
    if (!s.pipeline || s.format != format) {
        device_->before_reuse(); if (s.pipeline) (void)device_->destroy_graphics_pipeline(s.pipeline, &ignored);
        rhi::GraphicsPipelineDesc desc; desc.debugName = "player display"; desc.vertexBytecode = bytes(shader_blobs::player_hud_vs()); desc.fragmentBytecode = bytes(shader_blobs::player_hud_ps());
        desc.bindGroupLayouts = {layout_}; desc.colorFormat = format; desc.depthFormat = std::nullopt; desc.cullMode = rhi::CullMode::Disabled; desc.depthTest = false; desc.depthWrite = false; desc.blend = rhi::BlendMode::Alpha;
        if (!(s.pipeline = device_->create_graphics_pipeline(desc, error))) return false;
        s.format = format;
    }
    if (lettersRevision_ != painter.atlas_revision() || lettersOf_ != &painter) {
        const auto atlas = painter.atlas(); std::vector<std::uint8_t> texels(atlas.size() * 4U);
        for (std::size_t i = 0; i < atlas.size(); ++i) { texels[i * 4U] = texels[i * 4U + 1U] = texels[i * 4U + 2U] = atlas[i]; texels[i * 4U + 3U] = 255U; }
        if (!device_->write_texture(letters_, 0U, 0U, std::as_bytes(std::span(texels)), static_cast<std::size_t>(ui::HudPainter::kAtlasWidth) * 4U, error)) return false;
        lettersRevision_ = painter.atlas_revision(); lettersOf_ = &painter;
    }
    if (indexCount_ < quads.size() * 6U) {
        device_->before_reuse(); if (indices_) (void)device_->destroy_buffer(indices_, &ignored); indices_ = {}; indexCount_ = 0U;
        std::vector<std::uint32_t> numbers(std::max<std::size_t>(quads.size() * 9U, 6144U)); for (std::size_t i = 0; i < numbers.size(); ++i) numbers[i] = static_cast<std::uint32_t>(i);
        if (!(indices_ = device_->create_buffer({numbers.size() * 4U, rhi::BufferUsage::Index, rhi::MemoryDomain::Upload, "player display indices", rhi::ResourceState::ShaderRead}, error)) || !device_->write_buffer(indices_, 0U, std::as_bytes(std::span(numbers)), error)) return false;
        indexCount_ = static_cast<std::uint32_t>(numbers.size() / 6U * 6U);
    }
    s.frame = (s.frame + 1U) % kFrames; Buffers& b = s.frames[s.frame];
    if (!b.constants && !(b.constants = device_->create_buffer({16U, rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload, "player display constants", rhi::ResourceState::ShaderRead}, error))) return false;
    if (b.bytes < quads.size_bytes()) {
        device_->before_reuse(); if (b.group) (void)device_->destroy_bind_group(b.group, &ignored); if (b.quads) (void)device_->destroy_buffer(b.quads, &ignored); b.group = {}; b.quads = {}; b.bytes = 0U;
        const std::size_t room = std::max<std::size_t>(quads.size_bytes() + quads.size_bytes() / 2U, 256U * sizeof(ui::HudQuad)) / sizeof(ui::HudQuad) * sizeof(ui::HudQuad);
        if (!(b.quads = device_->create_buffer({room, rhi::BufferUsage::Storage, rhi::MemoryDomain::Upload, "player display", rhi::ResourceState::ShaderRead}, error))) return false;
        b.bytes = room;
    }
    if (!b.group) {
        rhi::BindGroupDesc group; group.layout = layout_; group.debugName = "player display group";
        group.entries = {{0U, b.quads, {}, 0U, b.bytes, {}}, {1U, b.constants, {}, 0U, 16U, {}}, {2U, {}, lettersView_, 0U, 0U, sampler_}};
        if (!(b.group = device_->create_bind_group(group, error))) return false;
    }
    const std::array<float, 4> screen{static_cast<float>(width), static_cast<float>(height), 0.0F, 0.0F};
    if (!device_->write_buffer(b.quads, 0U, std::as_bytes(quads), error) || !device_->write_buffer(b.constants, 0U, std::as_bytes(std::span(screen)), error)) return false;
    s.count = static_cast<std::uint32_t>(quads.size()) * 6U;
    return true;
}

bool HudPass::draw(rhi::CommandListHandle commands, std::size_t slot, std::string* error) {
    const Slot& s = slots_[slot]; if (s.count == 0U) return true;
    return device_->bind_graphics_pipeline(commands, s.pipeline, error) && device_->bind_graphics_bind_group(commands, 0U, s.frames[s.frame].group, error) &&
           device_->bind_index_buffer(commands, indices_, 0U, rhi::IndexFormat::Uint32, error) && device_->draw_indexed(commands, s.count, 1U, 0U, 0, 0U, error);
}

} // namespace dve::player
