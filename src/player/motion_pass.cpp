#include "motion_pass.hpp"

#include <algorithm>
#include <cassert>

#include "player_shader_blobs.hpp"

namespace dve::player {

MotionPass::~MotionPass() {
    for (auto& slot : slots_) release(slot);
    if (pipeline_) device_.destroy_graphics_pipeline(pipeline_, nullptr);
    if (layout_) device_.destroy_bind_group_layout(layout_, nullptr);
}

void MotionPass::release(Slot& slot) {
    if (slot.group) device_.destroy_bind_group(slot.group, nullptr);
    if (slot.positions) device_.destroy_buffer(slot.positions, nullptr);
    if (slot.records) device_.destroy_buffer(slot.records, nullptr);
    slot = {};
}

bool MotionPass::initialize(std::string* error) {
    rhi::BindGroupLayoutDesc layout;
    layout.debugName = "Previous mesh poses";
    layout.bindings = {
        {0U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Vertex},
        {1U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Vertex}
    };
    layout_ = device_.create_bind_group_layout(layout, error);
    if (!layout_) return false;
    rhi::GraphicsPipelineDesc pipeline;
    pipeline.debugName = "Motion of visible meshes";
    const auto vs = shader_blobs::player_motion_vs();
    const auto ps = shader_blobs::player_motion_ps();
    pipeline.vertexBytecode.assign(vs.begin(), vs.end());
    pipeline.fragmentBytecode.assign(ps.begin(), ps.end());
    pipeline.bindGroupLayouts = {layout_};
    pipeline.vertexBuffer = rhi::VertexBufferLayoutDesc{sizeof(render::GpuPolygonVertex), false};
    pipeline.vertexAttributes = {{0U, rhi::VertexFormat::Float3, 0U}};
    pipeline.colorFormat = rhi::TextureFormat::RGBA16Float;
    pipeline.depthFormat = rhi::TextureFormat::D32Float;
    pipeline.depthTest = true;
    pipeline.depthWrite = false;
    pipeline.depthCompare = rhi::CompareOp::Equal;
    pipeline.cullMode = rhi::CullMode::Disabled;
    pipeline_ = device_.create_graphics_pipeline(pipeline, error);
    return static_cast<bool>(pipeline_);
}

bool MotionPass::prepare(std::span<const render::LivePolygonDraw> draws,
                         std::span<const EffectsInstance> instances, const Matrix& view,
                         const Matrix& previousView, std::uint64_t frame, std::string* error) {
    static_assert(sizeof(Record) == 272);
    assert(draws.size() == instances.size());
    records_.clear();
    previousPositions_.clear();
    meshes_.clear();
    for (std::size_t i = 0; i < draws.size(); ++i) {
        const auto& draw = draws[i];
        if (draw.shadowOnly || !draw.asset || !draw.mirror || draw.asset->indices.empty()) continue;
        const auto& mesh = *draw.asset;
        auto& old = history_[instances[i].objectId];
        const auto hash = mesh.contentHash ? mesh.contentHash : polygon_asset_content_hash(mesh);
        const bool consecutive = old.frame != 0 && old.frame + 1 == frame;
        const bool same = consecutive && hash == old.hash;
        const bool bent = old.deformation != mesh.deformation;
        const bool moved = !same || bent || old.transform != draw.objectToWorld;
        if (moved && frame > 1) {
            const bool valid = same && (!bent || old.positions.size() == mesh.vertices.size());
            const bool saved = valid && bent;
            const auto offset = static_cast<std::uint32_t>(previousPositions_.size());
            if (saved) previousPositions_.insert(previousPositions_.end(), old.positions.begin(), old.positions.end());
            records_.push_back({view, draw.objectToWorld, previousView, old.transform, {offset, saved, valid, 0U}});
            meshes_.push_back(&draw);
        }
        if (mesh.deformation && (bent || !same)) {
            old.positions.resize(mesh.vertices.size());
            for (std::size_t v = 0; v < mesh.vertices.size(); ++v) {
                const auto p = mesh.vertices[v].position;
                old.positions[v] = {p.x, p.y, p.z, 1.0F};
            }
        } else if (!mesh.deformation) {
            old.positions.clear();
        }
        old.transform = draw.objectToWorld;
        old.deformation = mesh.deformation;
        old.hash = hash;
        old.frame = frame;
    }
    std::erase_if(history_, [frame](const auto& entry) { return entry.second.frame != frame; });
    if (!active()) return true;
    current_ = frame % slots_.size();
    return upload(error);
}

bool MotionPass::upload(std::string* error) {
    auto& slot = slots_[current_];
    if (previousPositions_.empty()) previousPositions_.push_back({});
    const auto records = std::as_bytes(std::span(records_));
    const auto positions = std::as_bytes(std::span(previousPositions_));
    if (!slot.group || records.size() > slot.recordBytes || positions.size() > slot.positionBytes) {
        release(slot);
        slot.recordBytes = records.size() * 2;
        slot.positionBytes = positions.size() * 2;
        const auto create = [&](std::size_t bytes, const char* label) {
            return device_.create_buffer({bytes, rhi::BufferUsage::Storage, rhi::MemoryDomain::Upload,
                                         label, rhi::ResourceState::ShaderRead}, error);
        };
        slot.records = create(slot.recordBytes, "Motion transforms");
        slot.positions = create(slot.positionBytes, "Motion positions");
        if (!slot.records || !slot.positions) return false;
        rhi::BindGroupDesc group;
        group.layout = layout_;
        group.entries = {{0U, slot.records, {}, 0U, slot.recordBytes, {}},
                         {1U, slot.positions, {}, 0U, slot.positionBytes, {}}};
        slot.group = device_.create_bind_group(group, error);
        if (!slot.group) return false;
    }
    return device_.write_buffer(slot.records, 0U, records, error) &&
           device_.write_buffer(slot.positions, 0U, positions, error);
}

bool MotionPass::record(rhi::CommandListHandle commands, rhi::TextureHandle motion, rhi::TextureHandle depth,
                        std::uint32_t width, std::uint32_t height, std::string* error) {
    if (!active()) return true;
    using rhi::ResourceState;
    rhi::RenderPassDesc pass;
    pass.debugName = "Previous screen coordinates";
    pass.colors.push_back({motion, true, 0, 0, 0, 0});
    pass.depth = rhi::RenderPassDepthAttachment{depth, false, 1.0F};
    if (!device_.transition_texture(commands, motion, ResourceState::ShaderRead, ResourceState::RenderTarget, error) ||
        !device_.begin_render_pass(commands, pass, error) ||
        !device_.bind_graphics_pipeline(commands, pipeline_, error) ||
        !device_.bind_graphics_bind_group(commands, 0U, slots_[current_].group, error) ||
        !device_.set_viewport(commands, {0, 0, float(width), float(height), 0, 1}, error) ||
        !device_.set_scissor(commands, {0, 0, width, height}, error)) return false;
    for (std::size_t i = 0; i < meshes_.size(); ++i) {
        const auto& draw = *meshes_[i];
        if (!device_.bind_vertex_buffer(commands, 0U, draw.mirror->vertex_buffer(), 0U, sizeof(render::GpuPolygonVertex), error) ||
            !device_.bind_index_buffer(commands, draw.mirror->index_buffer(), 0U, rhi::IndexFormat::Uint32, error) ||
            !device_.draw_indexed(commands, static_cast<std::uint32_t>(draw.asset->indices.size()), 1U, 0U, 0,
                                  static_cast<std::uint32_t>(i), error)) return false;
    }
    return device_.end_render_pass(commands, error) &&
           device_.transition_texture(commands, motion, ResourceState::RenderTarget, ResourceState::ShaderRead, error);
}

} // namespace dve::player
