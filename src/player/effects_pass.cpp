#include "effects_pass.hpp"

#include <algorithm>
#include <cstdlib>
#include <span>
#include <vector>

#include "env_switch.hpp"
#include "player_shader_blobs.hpp"

namespace dve::player {

EffectsPass::~EffectsPass() {
    release_targets();
    std::string ignored;
    if (group_) (void)device_->destroy_bind_group(group_, &ignored);
    if (constants_) (void)device_->destroy_buffer(constants_, &ignored);
    for (const auto pipeline : pipelines_) if (pipeline) (void)device_->destroy_graphics_pipeline(pipeline, &ignored);
    if (layout_) (void)device_->destroy_bind_group_layout(layout_, &ignored);
}

void EffectsPass::release_targets() {
    transport_.reset();
    std::string ignored;
    if (group_) (void)device_->destroy_bind_group(group_, &ignored);
    group_ = {};
    for (std::size_t i = 0; i < kPictures; ++i) {
        if (views_[i]) (void)device_->destroy_texture_view(views_[i], &ignored);
        if (pictures_[i]) (void)device_->destroy_texture(pictures_[i], &ignored);
        views_[i] = {}; pictures_[i] = {};
    }
    width_ = height_ = 0U;
}

bool EffectsPass::resize(std::uint32_t width, std::uint32_t height, std::string* error) {
    if (width == width_ && height == height_ && pictures_[0]) return true;
    device_->before_reuse();
    release_targets();
    for (std::size_t i = 0; i < kPictures; ++i) {
        rhi::TextureDesc desc;
        desc.format = rhi::TextureFormat::RGBA16Float;
        desc.width = width; desc.height = height;
        desc.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
        desc.initialState = rhi::ResourceState::RenderTarget;
        desc.debugName = "player effects picture";
        pictures_[i] = device_->create_texture(desc, error);
        if (!pictures_[i]) return false;
        views_[i] = device_->create_texture_view({pictures_[i], 0U, 1U, 0U, 1U, "player effects picture view"}, error);
        if (!views_[i]) return false;
    }
    width_ = width; height_ = height;
    return true;
}

bool EffectsPass::uses_transport(bool direct, bool indirect) {
    // Strict mask parsing: garbage values count as unset, not as a path.
    return direct || (indirect && transport_env_flags().has_value());
}

bool EffectsPass::record(const EffectsFrame& frame, std::string* error) {
    using rhi::ResourceState;
    const auto mode = transport_env_flags();
    // The direct path is on by default, so a build without the transport
    // shaders must fall back to the raster effects shader, not fail.
    const bool transportBlob = !shader_blobs::player_transport_cs().empty() &&
                               !shader_blobs::player_transport_ps().empty() &&
                               !shader_blobs::player_present_vs().empty();
    if (frame.scene && transportBlob &&
        (frame.directPaths || (mode && frame.constants.viewport[2] > 0))) {
        unsigned flags = mode.value_or(0U);
        // Direct paths keep the filter bits; the GI probe bit needs
        // indirect paths and is dropped here.
        if (frame.directPaths) flags=(flags & (1U|2U|4U|8U|2048U|16384U|32768U)) | 8192U;
        lastTransportFlags_ = flags;
        const bool recorded = transport_.record(frame, flags, error);
        if (!recorded) lastTransportFlags_ = 0U;
        return recorded;
    }
    lastTransportFlags_ = 0U;
    auto& pipeline = pipelines_[(frame.hybrid ? 2U : 0U) + (frame.worn ? 1U : 0U)];
    if (!pipeline) {
        constexpr auto fragment = rhi::ShaderStage::Fragment;
        rhi::BindGroupLayoutDesc layout;
        layout.debugName = "player effects layout";
        layout.bindings.push_back({0U, rhi::BindingType::UniformBuffer, fragment});
        for (std::uint32_t i = 1U; i < 7U; ++i) layout.bindings.push_back({i, rhi::BindingType::SampledTexture, fragment});
        layout.bindings.push_back({7U, rhi::BindingType::StorageBufferReadOnly, fragment});
        layout.bindings.push_back({8U, rhi::BindingType::StorageBufferReadOnly, fragment});
        if (!layout_) layout_ = device_->create_bind_group_layout(layout, error);
        if (!layout_) return false;
        const auto bytes = [](std::span<const std::byte> from) { return std::vector<std::byte>(from.begin(), from.end()); };
        rhi::GraphicsPipelineDesc desc;
        desc.debugName = "player effects";
        desc.vertexBytecode = bytes(shader_blobs::player_present_vs());
        desc.fragmentBytecode = frame.hybrid
            ? bytes(frame.worn ? shader_blobs::player_effects_hybrid_worn_ps() : shader_blobs::player_effects_hybrid_ps())
            : bytes(frame.worn ? shader_blobs::player_effects_worn_ps() : shader_blobs::player_effects_ps());
        desc.bindGroupLayouts = {layout_};
        desc.colorFormat = rhi::TextureFormat::RGBA16Float;
        desc.depthFormat = std::nullopt;
        desc.cullMode = rhi::CullMode::Disabled;
        desc.depthTest = false;
        desc.depthWrite = false;
        pipeline = device_->create_graphics_pipeline(desc, error);
        if (!pipeline) return false;
        if (!constants_) constants_ = device_->create_buffer({sizeof(EffectsConstants), rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload, "player effects constants", ResourceState::ShaderRead}, error);
        if (!constants_) return false;
    }
    // The pictures were drawn with constants of their own, so earlier work is finished by now
    device_->before_reuse();
    std::string ignored;
    if (group_) (void)device_->destroy_bind_group(group_, &ignored);
    rhi::BindGroupDesc group;
    group.layout = layout_;
    group.debugName = "player effects group";
    group.entries = {{0U, constants_, {}, 0U, sizeof(EffectsConstants), {}}, {1U, {}, frame.depthView, 0U, 0U, frame.sampler}};
    for (std::uint32_t i = 0; i < kPictures; ++i) group.entries.push_back({2U + i, {}, views_[i], 0U, 0U, frame.sampler});
    group.entries.push_back({6U, {}, frame.skyCube, 0U, 0U, frame.skySampler});
    group.entries.push_back({7U, frame.sceneFrame, {}, 0U, frame.sceneFrameBytes, {}});
    group.entries.push_back({8U, frame.sceneBulk, {}, 0U, frame.sceneBulkBytes, {}});
    group_ = device_->create_bind_group(group, error);
    if (!group_ || !device_->write_buffer(constants_, 0U, std::as_bytes(std::span(&frame.constants, 1U)), error)) return false;

    const std::uint32_t tiles = std::clamp(frame.tiles, 1U, 64U);
    // More tiles than pixels leaves some empty; the transitions and the clear belong to the
    // first and last tiles that actually draw.
    const auto empty = [&](std::uint32_t tile) {
        return width_ * (tile % tiles + 1U) / tiles <= width_ * (tile % tiles) / tiles ||
               height_ * (tile / tiles + 1U) / tiles <= height_ * (tile / tiles) / tiles;
    };
    std::uint32_t firstTile = tiles * tiles, lastTile = 0U;
    for (std::uint32_t tile = 0; tile < tiles * tiles; ++tile)
        if (!empty(tile)) { firstTile = std::min(firstTile, tile); lastTile = tile; }
    for (std::uint32_t tile = 0; tile < tiles * tiles; ++tile) {
        const std::uint32_t x0 = width_ * (tile % tiles) / tiles, x1 = width_ * (tile % tiles + 1U) / tiles, y0 = height_ * (tile / tiles) / tiles, y1 = height_ * (tile / tiles + 1U) / tiles;
        if (x1 <= x0 || y1 <= y0) continue;
        const bool first = tile == firstTile, last = tile == lastTile;
        const rhi::CommandListHandle commands = device_->begin_commands(rhi::QueueKind::Graphics, "player effects", error);
        if (!commands) return false;
        if (frame.timing && first && !device_->write_timestamp(commands, frame.timing, 0U, error)) return false;
        const auto pictures = [&](bool begin) {
            const ResourceState drawn = ResourceState::RenderTarget, read = ResourceState::ShaderRead;
            for (const rhi::TextureHandle t : pictures_) if (!device_->transition_texture(commands, t, begin ? drawn : read, begin ? read : drawn, error)) return false;
            return device_->transition_texture(commands, frame.depth, begin ? ResourceState::DepthWrite : read, begin ? read : ResourceState::DepthWrite, error);
        };
        rhi::RenderPassDesc pass;
        pass.debugName = "player effects";
        pass.colors.push_back({frame.target, first, 0.0F, 0.0F, 0.0F, 1.0F});
        if ((first && !pictures(true)) || !device_->begin_render_pass(commands, pass, error) || !device_->bind_graphics_pipeline(commands, pipeline, error) ||
            !device_->bind_graphics_bind_group(commands, 0U, group_, error) ||
            !device_->set_viewport(commands, {0.0F, 0.0F, static_cast<float>(width_), static_cast<float>(height_), 0.0F, 1.0F}, error) ||
            !device_->set_scissor(commands, {static_cast<std::int32_t>(x0), static_cast<std::int32_t>(y0), x1 - x0, y1 - y0}, error) ||
            !device_->bind_index_buffer(commands, frame.triangleIndices, 0U, rhi::IndexFormat::Uint32, error) ||
            !device_->draw_indexed(commands, 3U, 1U, 0U, 0, 0U, error) || !device_->end_render_pass(commands, error) || (last && !pictures(false))) return false;
        if (frame.timing && last && !device_->write_timestamp(commands, frame.timing, 1U, error)) return false;
        const auto fence = device_->submit(commands, error);
        if (!fence || (frame.timing && last && !device_->wait(fence, error))) return false;
        if (!last) device_->before_reuse();
    }
    return true;
}

} // namespace dve::player
