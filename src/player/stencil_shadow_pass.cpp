#include "stencil_shadow_pass.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <future>

#include "player_shader_blobs.hpp"

namespace dve::player {
namespace {
std::uint64_t mix(std::uint64_t h, std::uint64_t v) noexcept { h ^= v + 0x9E3779B97F4A7C15ULL + (h << 6U) + (h >> 2U); return h * 0xFF51AFD7ED558CCDULL; }
std::uint64_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }
std::vector<std::byte> bytes(std::span<const std::byte> s) { return {s.begin(), s.end()}; }
}

bool StencilShadowPass::supported(const rhi::IDevice& device) { return device.capabilities().depthClamp && device.texture_format_capabilities(rhi::TextureFormat::D32FloatS8Uint).depthStencil && !shader_blobs::player_stencil_volume_vs().empty(); }

StencilShadowPass::~StencilShadowPass() {
    device_->before_reuse(); std::string ignored; release_targets();
    for (Slot& s : slots_) { if (s.group) (void)device_->destroy_bind_group(s.group, &ignored); for (const rhi::BufferHandle b : {s.corners, s.indices, s.constants}) if (b) (void)device_->destroy_buffer(b, &ignored); }
    for (const rhi::BindGroupHandle g : marks_) if (g) (void)device_->destroy_bind_group(g, &ignored);
    for (const rhi::BufferHandle b : keeps_) if (b) (void)device_->destroy_buffer(b, &ignored);
    for (const rhi::GraphicsPipelineHandle p : {depthPipeline_, volumePipeline_, markPipeline_}) if (p) (void)device_->destroy_graphics_pipeline(p, &ignored);
    for (const rhi::BindGroupLayoutHandle l : {depthLayout_, volumeLayout_, markLayout_}) if (l) (void)device_->destroy_bind_group_layout(l, &ignored);
}

void StencilShadowPass::release_targets() {
    std::string ignored; if (depthGroup_) (void)device_->destroy_bind_group(depthGroup_, &ignored); depthGroup_ = {}; depthGroupFor_ = {};
    if (maskView_) (void)device_->destroy_texture_view(maskView_, &ignored); if (mask_) (void)device_->destroy_texture(mask_, &ignored); if (depth_) (void)device_->destroy_texture(depth_, &ignored);
    maskView_ = {}; mask_ = {}; depth_ = {};
}

bool StencilShadowPass::prepare(const StencilShadowFrame& frame, std::string* error) {
    using namespace rhi;
    if (!depthPipeline_) {
        const auto layout = [&](BindGroupLayoutHandle& to, BindingType type, ShaderStage stage, const char* name) { if (to) return true; BindGroupLayoutDesc d; d.debugName = name; d.bindings = {{0U, type, stage}}; to = device_->create_bind_group_layout(d, error); return static_cast<bool>(to); };
        if (!layout(depthLayout_, BindingType::SampledTexture, ShaderStage::Fragment, "stencil shadows: depth") || !layout(volumeLayout_, BindingType::UniformBuffer, ShaderStage::Vertex, "stencil shadows: volumes") || !layout(markLayout_, BindingType::UniformBuffer, ShaderStage::Fragment, "stencil shadows: mark")) return false;
        GraphicsPipelineDesc d; d.debugName = "stencil shadow volumes"; d.vertexBytecode = bytes(shader_blobs::player_stencil_volume_vs()); d.fragmentEntryPoint.clear(); d.bindGroupLayouts = {volumeLayout_};
        VertexBufferLayoutDesc stream; stream.stride = sizeof(Float3); d.vertexBuffer = stream; d.vertexAttributes = {{0U, VertexFormat::Float3, 0U}};
        d.colorFormat = std::nullopt; d.depthFormat = TextureFormat::D32FloatS8Uint; d.cullMode = CullMode::Disabled; d.depthWrite = false; d.depthCompare = CompareOp::LessEqual; d.depthClamp = true;
        StencilDesc count; count.front.depthFail = StencilOp::DecrementWrap; count.back.depthFail = StencilOp::IncrementWrap; d.stencil = count; // also right when the eye is inside
        volumePipeline_ = device_->create_graphics_pipeline(d, error); if (!volumePipeline_) return false;
        GraphicsPipelineDesc m; m.debugName = "stencil shadow marks"; m.vertexBytecode = bytes(shader_blobs::player_present_vs()); m.fragmentBytecode = bytes(shader_blobs::player_stencil_mark_ps()); m.bindGroupLayouts = {markLayout_};
        m.colorFormat = TextureFormat::RGBA8Unorm; m.depthFormat = TextureFormat::D32FloatS8Uint; m.cullMode = CullMode::Disabled; m.depthTest = false; m.depthWrite = false; m.blend = BlendMode::Multiply;
        StencilDesc marked; marked.front = marked.back = {StencilOp::Keep, StencilOp::Zero, StencilOp::Zero, CompareOp::Less}; m.stencil = marked; // 0 less than the count; and the next light finds zeros
        markPipeline_ = device_->create_graphics_pipeline(m, error); if (!markPipeline_) return false;
        GraphicsPipelineDesc c; c.debugName = "stencil shadow depth"; c.vertexBytecode = m.vertexBytecode; c.fragmentBytecode = bytes(shader_blobs::player_stencil_depth_ps()); c.bindGroupLayouts = {depthLayout_};
        c.colorFormat = std::nullopt; c.depthFormat = TextureFormat::D32FloatS8Uint; c.cullMode = CullMode::Disabled; c.depthCompare = CompareOp::AlwaysPass;
        depthPipeline_ = device_->create_graphics_pipeline(c, error); if (!depthPipeline_) return false;
    }
    for (std::size_t i = 0; i < 3U; ++i) if (!marks_[i]) {
        std::array<float, 4> keeps{1.0F, 1.0F, 1.0F, 1.0F}; keeps[i] = 0.0F; if (!keeps_[i]) keeps_[i] = device_->create_buffer({sizeof(keeps), BufferUsage::Constant, MemoryDomain::Upload, "stencil shadow mark", ResourceState::ShaderRead}, error);
        if (!keeps_[i] || !device_->write_buffer(keeps_[i], 0U, std::as_bytes(std::span(keeps)), error)) return false;
        BindGroupDesc g; g.layout = markLayout_; g.debugName = "stencil shadow mark"; g.entries = {{0U, keeps_[i], {}, 0U, sizeof(keeps), {}}}; if (!(marks_[i] = device_->create_bind_group(g, error))) return false;
    }
    if (!mask_ || width_ != frame.width || height_ != frame.height) {
        if (mask_) device_->before_reuse(); release_targets(); width_ = frame.width; height_ = frame.height;
        TextureDesc d; d.format = TextureFormat::D32FloatS8Uint; d.width = width_; d.height = height_; d.usage = TextureUsage::DepthStencil; d.initialState = ResourceState::DepthWrite; d.debugName = "stencil shadow counts"; if (!(depth_ = device_->create_texture(d, error))) return false;
        TextureDesc m; m.format = TextureFormat::RGBA8Unorm; m.width = width_; m.height = height_; m.usage = TextureUsage::RenderTarget | TextureUsage::Sampled; m.initialState = ResourceState::ShaderRead; m.debugName = "stencil shadows"; if (!(mask_ = device_->create_texture(m, error))) return false;
        if (!(maskView_ = device_->create_texture_view({mask_, 0U, 1U, 0U, 1U, "stencil shadow view"}, error))) return false;
    }
    if (!depthGroup_ || !(depthGroupFor_ == frame.depthView)) {
        std::string ignored; if (depthGroup_) { device_->before_reuse(); (void)device_->destroy_bind_group(depthGroup_, &ignored); }
        BindGroupDesc g; g.layout = depthLayout_; g.debugName = "stencil shadow depth"; g.entries = {{0U, {}, frame.depthView, 0U, 0U, frame.sampler}}; if (!(depthGroup_ = device_->create_bind_group(g, error))) return false;
        depthGroupFor_ = frame.depthView;
    }
    return true;
}

std::shared_ptr<const render::ShadowEdges> StencilShadowPass::edges(const std::shared_ptr<const render::ShadowShape>& shape) {
    const std::uint64_t key = mix(shape->stamp, shape->thin ? 1U : 0U); auto& e = edges_[key]; e.second = call_;
    if (e.first) return e.first;
    if (shape->layout == 0U) { e.first = std::make_shared<const render::ShadowEdges>(render::find_shadow_edges(*shape)); return e.first; }
    // Another pose of something that bends: the edges of the last one with the corners of this one
    auto& last = bent_[mix(shape->layout, shape->thin ? 1U : 0U)]; std::shared_ptr<render::ShadowEdges> now;
    if (last.first) { if (const auto old = edges_.find(last.second); old != edges_.end() && old->second.second < call_) edges_.erase(old); now = last.first.use_count() == 1 ? std::move(last.first) : std::make_shared<render::ShadowEdges>(*last.first); }
    if (!now || !render::bend_shadow_edges(*shape, *now)) now = std::make_shared<render::ShadowEdges>(render::find_shadow_edges(*shape));
    if (bent_.size() > 256U) bent_.clear();
    bent_[mix(shape->layout, shape->thin ? 1U : 0U)] = {now, key}; e.first = now; return e.first;
}

bool StencilShadowPass::record(const PlayerRenderView& view, const StencilShadowFrame& frame, std::string* error) {
    using rhi::ResourceState; ++call_; if (!prepare(frame, error)) return false;
    const ShadowLook look{frame.cameraPosition, frame.pixelsPerMeter, 6.0F}; const auto all = scene_.gather(view, frame.draws, 1'000'000U, &look);
    // Nearest first, should there be more triangles than the card can take
    struct Placed { const render::ShadowThing* thing; Float3 low{1.0e30F, 1.0e30F, 1.0e30F}, high{-1.0e30F, -1.0e30F, -1.0e30F}; float away{}; }; std::vector<Placed> things; things.reserve(all.size());
    Float3 low{1.0e30F, 1.0e30F, 1.0e30F}, high{-1.0e30F, -1.0e30F, -1.0e30F}; const auto larger = [](Float3 a, Float3 b) { return Float3{std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }; const auto smaller = [](Float3 a, Float3 b) { return Float3{std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; };
    const auto distance = [](Float3 p, const Placed& b) { const float x = std::max({b.low.x - p.x, p.x - b.high.x, 0.0F}), y = std::max({b.low.y - p.y, p.y - b.high.y, 0.0F}), z = std::max({b.low.z - p.z, p.z - b.high.z, 0.0F}); return std::sqrt(x * x + y * y + z * z); };
    for (const render::ShadowThing& t : all) {
        Placed p{&t}; const auto& m = t.toWorld;
        for (int c = 0; c < 8; ++c) { const Float3 l = t.shape->low, h = t.shape->high, q{(c & 1) != 0 ? h.x : l.x, (c & 2) != 0 ? h.y : l.y, (c & 4) != 0 ? h.z : l.z}; const Float3 w{m[0] * q.x + m[1] * q.y + m[2] * q.z + m[3], m[4] * q.x + m[5] * q.y + m[6] * q.z + m[7], m[8] * q.x + m[9] * q.y + m[10] * q.z + m[11]}; p.low = smaller(p.low, w); p.high = larger(p.high, w); }
        low = smaller(low, p.low); high = larger(high, p.high); if (t.casts) { p.away = distance(frame.cameraPosition, p); things.push_back(p); }
    }
    std::stable_sort(things.begin(), things.end(), [](const Placed& a, const Placed& b) { return a.away < b.away; });
    // In steps, so that small movements do not change the bodies
    const auto step = [](float v, float s) { return s * std::ceil(v / s); }; const Float3 size{high.x - low.x, high.y - low.y, high.z - low.z}; const float across = step(std::sqrt(size.x * size.x + size.y * size.y + size.z * size.z) + 1.0F, 10.0F), floor = -step(-low.y + 0.2F, 5.0F);
    std::array<std::vector<std::shared_ptr<const render::ShadowVolumes>>, 3> parts; std::uint64_t key = 1U; std::size_t cornerCount = 0U, indexCount = 0U; leftOut_ = 0U;
    struct Work { const Placed* placed; std::size_t light; render::ShadowVolumeLight how; std::shared_ptr<const render::ShadowEdges> edges; std::shared_ptr<const render::ShadowVolumes> made; std::uint64_t key; }; std::vector<Work> work;
    for (std::size_t i = 0; i < 3U && !all.empty(); ++i) {
        const ExactShadowLight& light = frame.lights.lights[i]; if (!light.on) continue;
        render::ShadowVolumeLight how; how.far = i == 0U; how.at = light.at; how.floor = floor; how.reach = across;
        if (!how.far) { const float x = std::max(std::abs(light.at.x - low.x), std::abs(light.at.x - high.x)), y = std::max(std::abs(light.at.y - low.y), std::abs(light.at.y - high.y)), z = std::max(std::abs(light.at.z - low.z), std::abs(light.at.z - high.z)); how.reach = step(std::sqrt(x * x + y * y + z * z) + 1.0F, 10.0F); }
        for (const Placed& p : things) {
            how.gap = 0.0015F * std::exp2(std::ceil(std::log2(1.0F + p.away * 0.06F))); // depth grows coarser with the distance
            std::uint64_t k = mix(mix(p.thing->shape->stamp, p.thing->shape->thin ? 1U : 0U), i); for (const float v : p.thing->toWorld) k = mix(k, bits(v)); for (const float v : {how.at.x, how.at.y, how.at.z, how.far ? how.floor : 0.0F, how.reach, how.gap}) k = mix(k, bits(v));
            const auto known = bodies_.find(k); if (known != bodies_.end()) known->second.used = call_;
            work.push_back({&p, i, how, {}, known != bodies_.end() ? known->second.volumes : nullptr, k});
        }
    }
    for (Work& w : work) if (!w.made) w.edges = edges(w.placed->thing->shape); // each shape once, before several threads read it
    std::vector<std::future<void>> hands; const std::size_t threads = std::min<std::size_t>(4U, 1U + work.size() / 64U);
    const auto part = [&](std::size_t h) { for (std::size_t n = h; n < work.size(); n += threads) if (Work& w = work[n]; !w.made) { auto v = std::make_shared<render::ShadowVolumes>(); render::add_shadow_volumes(*w.placed->thing->shape, *w.edges, w.placed->thing->toWorld, w.how, *v); w.made = std::move(v); } };
    for (std::size_t h = 1; h < threads; ++h) hands.push_back(std::async(std::launch::async, part, h));
    part(0U); for (auto& h : hands) h.get();
    std::array<std::size_t, 3> most{}; std::size_t lights = 0U; for (const auto& l : frame.lights.lights) if (l.on) ++lights; for (auto& m : most) m = 3U * kMostTriangles / std::max<std::size_t>(lights, 1U);
    for (const Work& w : work) {
        bodies_[w.key] = {w.made, call_}; if (w.made->indices.empty()) continue;
        if (w.made->indices.size() > most[w.light]) { ++leftOut_; continue; }
        most[w.light] -= w.made->indices.size(); parts[w.light].push_back(w.made); key = mix(key, w.key); cornerCount += w.made->corners.size(); indexCount += w.made->indices.size();
    }
    std::erase_if(bodies_, [&](const auto& b) { return b.second.used + 8U < call_; }); std::erase_if(edges_, [&](const auto& e) { return e.second.second + 600U < call_; });
    triangles_ = indexCount / 3U;

    slot_ = (slot_ + 1U) % kFrames; Slot& slot = slots_[slot_]; std::string ignored;
    if (!slot.constants) {
        slot.constants = device_->create_buffer({64U, rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload, "stencil shadow camera", ResourceState::ShaderRead}, error); if (!slot.constants) return false;
        rhi::BindGroupDesc g; g.layout = volumeLayout_; g.debugName = "stencil shadow camera"; g.entries = {{0U, slot.constants, {}, 0U, 64U, {}}}; if (!(slot.group = device_->create_bind_group(g, error))) return false;
    }
    if (!device_->write_buffer(slot.constants, 0U, std::as_bytes(frame.viewProjection.first(16U)), error)) return false;
    if (slot.key != key) {
        const auto room = [&](rhi::BufferHandle& b, std::size_t& has, std::size_t wants, rhi::BufferUsage usage, const char* name) {
            if (b && has >= wants) return true;
            if (b) { device_->before_reuse(); (void)device_->destroy_buffer(b, &ignored); }
            has = wants + wants / 4U + 1024U; has -= has % 12U; b = device_->create_buffer({has, usage, rhi::MemoryDomain::Upload, name, ResourceState::ShaderRead}, error); return static_cast<bool>(b);
        };
        slot.key = 0U; if (!room(slot.corners, slot.cornerBytes, cornerCount * sizeof(Float3), rhi::BufferUsage::Vertex, "stencil shadow corners") || !room(slot.indices, slot.indexBytes, indexCount * 4U, rhi::BufferUsage::Index, "stencil shadow indices")) return false;
        std::vector<Float3> corners; std::vector<std::uint32_t> indices; corners.reserve(cornerCount); indices.reserve(indexCount);
        for (std::size_t i = 0; i < 3U; ++i) {
            const auto first = static_cast<std::uint32_t>(indices.size());
            for (const auto& v : parts[i]) { const auto base = static_cast<std::uint32_t>(corners.size()); corners.insert(corners.end(), v->corners.begin(), v->corners.end()); for (const std::uint32_t n : v->indices) indices.push_back(base + n); }
            slot.ranges[i] = {first, static_cast<std::uint32_t>(indices.size()) - first};
        }
        if (!indices.empty() && (!device_->write_buffer(slot.corners, 0U, std::as_bytes(std::span(corners)), error) || !device_->write_buffer(slot.indices, 0U, std::as_bytes(std::span(indices)), error))) return false;
        slot.key = key;
    }

    const rhi::CommandListHandle c = device_->begin_commands(rhi::QueueKind::Graphics, "player stencil shadows", error); if (!c) return false;
    const auto frame_all = [&] { return device_->set_viewport(c, {0.0F, 0.0F, static_cast<float>(width_), static_cast<float>(height_), 0.0F, 1.0F}, error) && device_->set_scissor(c, {0, 0, width_, height_}, error); };
    const auto whole = [&](rhi::GraphicsPipelineHandle p, rhi::BindGroupHandle g) { return device_->bind_graphics_pipeline(c, p, error) && device_->bind_graphics_bind_group(c, 0U, g, error) && frame_all() && device_->bind_index_buffer(c, frame.triangleIndices, 0U, rhi::IndexFormat::Uint32, error) && device_->draw_indexed(c, 3U, 1U, 0U, 0, 0U, error); };
    if (!device_->transition_texture(c, frame.depth, ResourceState::DepthWrite, ResourceState::ShaderRead, error) || !device_->transition_texture(c, mask_, ResourceState::ShaderRead, ResourceState::RenderTarget, error)) return false;
    rhi::RenderPassDesc copy; copy.debugName = "stencil shadow depth"; copy.depth = rhi::RenderPassDepthAttachment{depth_, true, 1.0F}; if (!device_->begin_render_pass(c, copy, error) || !whole(depthPipeline_, depthGroup_) || !device_->end_render_pass(c, error)) return false;
    bool clear = true;
    for (std::size_t i = 0; i < 3U; ++i) {
        const auto [first, count] = slot.ranges[i]; if (count == 0U && !(clear && i == 2U)) continue; // the mask is cleared in any case
        if (count > 0U) {
            rhi::RenderPassDesc pass; pass.debugName = "stencil shadow volumes"; pass.depth = rhi::RenderPassDepthAttachment{depth_, false, 1.0F};
            if (!device_->begin_render_pass(c, pass, error) || !device_->bind_graphics_pipeline(c, volumePipeline_, error) || !device_->bind_graphics_bind_group(c, 0U, slot.group, error) || !frame_all() || !device_->bind_vertex_buffer(c, 0U, slot.corners, 0U, sizeof(Float3), error) ||
                !device_->bind_index_buffer(c, slot.indices, 0U, rhi::IndexFormat::Uint32, error) || !device_->draw_indexed(c, count, 1U, first, 0, 0U, error) || !device_->end_render_pass(c, error)) return false;
        }
        rhi::RenderPassDesc mark; mark.debugName = "stencil shadow marks"; mark.colors.push_back({mask_, clear, 1.0F, 1.0F, 1.0F, 1.0F}); mark.depth = rhi::RenderPassDepthAttachment{depth_, false, 1.0F}; clear = false;
        if (!device_->begin_render_pass(c, mark, error) || !whole(markPipeline_, marks_[i]) || !device_->end_render_pass(c, error)) return false;
    }
    return device_->transition_texture(c, mask_, ResourceState::RenderTarget, ResourceState::ShaderRead, error) && device_->transition_texture(c, frame.depth, ResourceState::ShaderRead, ResourceState::DepthWrite, error) && static_cast<bool>(device_->submit(c, error));
}

} // namespace dve::player
