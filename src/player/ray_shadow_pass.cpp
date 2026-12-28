#include "ray_shadow_pass.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "player_shader_blobs.hpp"

namespace dve::player {
namespace {
std::uint64_t mix(std::uint64_t h, std::uint64_t v) noexcept { h ^= v + 0x9E3779B97F4A7C15ULL + (h << 6U) + (h >> 2U); return h * 0xFF51AFD7ED558CCDULL; }
std::uint32_t half(float v) noexcept { // enough for places in a picture
    const std::uint32_t b = std::bit_cast<std::uint32_t>(v), sign = b >> 16U & 0x8000U; const auto e = static_cast<std::int32_t>(b >> 23U & 0xFFU) - 112;
    if (e <= 0) return sign; if (e >= 31) return sign | 0x7BFFU;
    return sign | std::min<std::uint32_t>((static_cast<std::uint32_t>(e) << 10U | (b >> 13U & 0x3FFU)) + (b >> 12U & 1U), 0x7BFFU);
}
// Four words for each triangle, then the pictures
std::vector<std::uint32_t> holes_of(const render::ShadowShape& s) {
    if (s.cut.empty() || std::all_of(s.cut.begin(), s.cut.end(), [](std::uint8_t c) { return c == 0U; })) return {};
    const std::size_t n = s.triangles(); std::vector<std::uint32_t> words(4U * n), at; 
    for (const auto& p : s.pictures) {
        if (p.cover.empty()) { at.push_back(0U); continue; }
        at.push_back(static_cast<std::uint32_t>(words.size())); words.push_back(p.width); words.push_back(p.height); const std::size_t first = words.size(); words.resize(first + (p.cover.size() + 31U) / 32U);
        for (std::size_t i = 0; i < p.cover.size(); ++i) if (p.cover[i] >= 128U) words[first + i / 32U] |= 1U << (i % 32U);
    }
    for (std::size_t t = 0; t < n; ++t) {
        for (std::size_t k = 0; k < 3U; ++k) { const auto& uv = s.uvs[s.indices[3U * t + k]]; words[4U * t + k] = half(uv[0]) | half(uv[1]) << 16U; }
        words[4U * t + 3U] = s.cut[t] == 0U ? 0U : at[s.cut[t] - 1U];
    }
    return words;
}
}

bool RayShadowPass::supported(const rhi::IDevice& device) { return device.capabilities().rayQueries && !shader_blobs::player_ray_shadow_ps().empty(); }

void RayShadowPass::release_groups() { std::string ignored; for (Slot& s : slots_) { if (s.group) (void)device_->destroy_bind_group(s.group, &ignored); s.group = {}; } }
void RayShadowPass::release_target() { std::string ignored; if (maskView_) (void)device_->destroy_texture_view(maskView_, &ignored); if (mask_) (void)device_->destroy_texture(mask_, &ignored); maskView_ = {}; mask_ = {}; }

RayShadowPass::~RayShadowPass() {
    device_->before_reuse(); std::string ignored; release_groups(); release_target();
    for (Slot& s : slots_) if (s.constants) (void)device_->destroy_buffer(s.constants, &ignored);
    if (holes_) (void)device_->destroy_buffer(holes_, &ignored);
    if (rays_) (void)device_->destroy_ray_structure(rays_, &ignored);
    for (auto& [key, s] : shapes_) if (s.rays) (void)device_->destroy_ray_structure(s.rays, &ignored);
    if (pipeline_) (void)device_->destroy_graphics_pipeline(pipeline_, &ignored);
    if (layout_) (void)device_->destroy_bind_group_layout(layout_, &ignored);
}

bool RayShadowPass::prepare(const RayShadowFrame& frame, std::string* error) {
    using namespace rhi;
    if (!pipeline_) {
        constexpr auto f = ShaderStage::Fragment; const auto bytes = [](std::span<const std::byte> s) { return std::vector<std::byte>(s.begin(), s.end()); };
        BindGroupLayoutDesc l; l.debugName = "ray-traced shadows"; l.bindings = {{0U, BindingType::SampledTexture, f}, {1U, BindingType::UniformBuffer, f}, {2U, BindingType::UniformBuffer, f}, {3U, BindingType::RayScene, f}, {4U, BindingType::StorageBufferReadOnly, f}};
        if (!layout_ && !(layout_ = device_->create_bind_group_layout(l, error))) return false;
        GraphicsPipelineDesc d; d.debugName = "ray-traced shadows"; d.vertexBytecode = bytes(shader_blobs::player_present_vs()); d.fragmentBytecode = bytes(shader_blobs::player_ray_shadow_ps()); d.bindGroupLayouts = {layout_};
        d.colorFormat = TextureFormat::RGBA8Unorm; d.depthFormat = std::nullopt; d.cullMode = CullMode::Disabled; d.depthTest = false; d.depthWrite = false; if (!(pipeline_ = device_->create_graphics_pipeline(d, error))) return false;
    }
    if (!mask_ || width_ != frame.width || height_ != frame.height) {
        if (mask_) device_->before_reuse(); release_target(); width_ = frame.width; height_ = frame.height;
        TextureDesc m; m.format = TextureFormat::RGBA8Unorm; m.width = width_; m.height = height_; m.usage = TextureUsage::RenderTarget | TextureUsage::Sampled; m.initialState = ResourceState::ShaderRead; m.debugName = "ray-traced shadows";
        if (!(mask_ = device_->create_texture(m, error)) || !(maskView_ = device_->create_texture_view({mask_, 0U, 1U, 0U, 1U, "ray-traced shadow view"}, error))) return false;
    }
    return true;
}

bool RayShadowPass::update_scene(const std::vector<render::ShadowThing>& things, std::string* error) {
    std::uint64_t key = 1U; for (const auto& t : things) if (t.casts) { key = mix(key, t.shape->stamp * 2U + (t.dissolves ? 1U : 0U)); for (const float v : t.toWorld) key = mix(key, std::bit_cast<std::uint32_t>(v)); }
    if (rays_ && key == key_) return true;
    device_->before_reuse(); std::string ignored; release_groups(); // they hold what changes now
    std::vector<rhi::RayInstance> instances; std::vector<std::uint32_t> table, words; std::map<std::uint64_t, std::uint32_t> placed;
    std::size_t count = 0U; for (const auto& t : things) if (t.casts) ++count; count = std::min<std::size_t>(count, 0x7FFFFFU); table.reserve(count);
    for (const auto& t : things) {
        if (!t.casts || instances.size() >= count) continue;
        const std::uint64_t which = t.shape->stamp; auto [at, fresh] = shapes_.try_emplace(which); Shape& s = at->second; s.used = call_;
        if (fresh) {
            static_assert(sizeof(Float3) == 12U); s.holes = holes_of(*t.shape);
            s.rays = device_->create_ray_shape({{reinterpret_cast<const float*>(t.shape->corners.data()), t.shape->corners.size() * 3U}, t.shape->indices, !s.holes.empty(), "shadow shape"}, error);
            if (!s.rays) { shapes_.erase(at); return false; }
        }
        std::uint32_t first = 0U;
        if (!s.holes.empty()) {
            const auto [seen, first_time] = placed.try_emplace(which, static_cast<std::uint32_t>(count + words.size()));
            if (first_time) { // places in it are counted from the start of the buffer
                const std::size_t base = words.size(), triangles = t.shape->triangles(); words.insert(words.end(), s.holes.begin(), s.holes.end());
                for (std::size_t n = 0; n < triangles; ++n) if (std::uint32_t& p = words[base + 4U * n + 3U]; p != 0U) p += seen->second;
            }
            first = seen->second;
        }
        instances.push_back({s.rays, t.toWorld, static_cast<std::uint32_t>(table.size()) | (t.dissolves ? 0x800000U : 0U)}); table.push_back(first);
    }
    if (rays_) (void)device_->destroy_ray_structure(rays_, &ignored); rays_ = {};
    rays_ = device_->create_ray_scene(instances, error); if (!rays_) return false;
    std::erase_if(shapes_, [&](auto& s) { if (s.second.used + 600U >= call_) return false; (void)device_->destroy_ray_structure(s.second.rays, &ignored); return true; });
    table.insert(table.end(), words.begin(), words.end()); if (table.empty()) table.push_back(0U); const std::size_t bytes = table.size() * 4U;
    if (!holes_ || holeBytes_ < bytes) { if (holes_) (void)device_->destroy_buffer(holes_, &ignored); holeBytes_ = bytes + bytes / 4U + 256U; holeBytes_ -= holeBytes_ % 4U; holes_ = device_->create_buffer({holeBytes_, rhi::BufferUsage::Storage, rhi::MemoryDomain::Upload, "shadow holes", rhi::ResourceState::ShaderRead}, error); if (!holes_) return false; }
    if (!device_->write_buffer(holes_, 0U, std::as_bytes(std::span(table)), error)) return false;
    key_ = key; things_ = instances.size(); return true;
}

bool RayShadowPass::record(const PlayerRenderView& view, const RayShadowFrame& frame, std::string* error) {
    using rhi::ResourceState; ++call_; static const bool profile = std::getenv("DVE_RAY_SHADOW_PROFILE") != nullptr; auto clock = std::chrono::steady_clock::now();
    const auto lap = [&](const char* what) { if (!profile) return; const auto now = std::chrono::steady_clock::now(); std::fprintf(stderr, "ray shadows: %s %.2f ms\n", what, std::chrono::duration<double, std::milli>(now - clock).count()); clock = now; };
    if (!prepare(frame, error)) return false;
    lap("pipeline and pictures");
    const ShadowLook look{frame.cameraPosition, frame.pixelsPerMeter, 1.0F}; const auto things = scene_.gather(view, frame.draws, 4'000'000U, &look); lap("finding things"); if (!update_scene(things, error)) return false;
    lap("building the scene");
    slot_ = (slot_ + 1U) % kFrames; Slot& slot = slots_[slot_]; std::string ignored;
    if (!slot.constants && !(slot.constants = device_->create_buffer({sizeof(Constants), rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload, "ray-traced shadow constants", ResourceState::ShaderRead}, error))) return false;
    Constants c; Float3 low{1.0e30F, 1.0e30F, 1.0e30F}, high{-1.0e30F, -1.0e30F, -1.0e30F};
    for (const auto& t : things) { const auto& m = t.toWorld; const float r = std::sqrt(m[0] * m[0] + m[4] * m[4] + m[8] * m[8]) * std::max({std::abs(t.shape->low.x), std::abs(t.shape->low.y), std::abs(t.shape->low.z), std::abs(t.shape->high.x), std::abs(t.shape->high.y), std::abs(t.shape->high.z)}) * 1.8F;
        low = {std::min(low.x, m[3] - r), std::min(low.y, m[7] - r), std::min(low.z, m[11] - r)}; high = {std::max(high.x, m[3] + r), std::max(high.y, m[7] + r), std::max(high.z, m[11] + r)}; }
    c.rays = {static_cast<float>(std::clamp(frame.rays, 1U, 64U)), things.empty() ? 1.0F : std::sqrt((high.x - low.x) * (high.x - low.x) + (high.y - low.y) * (high.y - low.y) + (high.z - low.z) * (high.z - low.z)) + 1.0F, 0.0F, 0.0F};
    for (std::size_t i = 0; i < 3U; ++i) { const ExactShadowLight& l = frame.lights.lights[i]; c.lights[i] = {l.at.x, l.at.y, l.at.z, l.on ? std::max(l.radius, 0.0F) : -1.0F}; }
    if (!device_->write_buffer(slot.constants, 0U, std::as_bytes(std::span(&c, 1U)), error)) return false;
    if (slot.group && !(slot.depth == frame.depthView)) { device_->before_reuse(); (void)device_->destroy_bind_group(slot.group, &ignored); slot.group = {}; }
    if (!slot.group) {
        rhi::BindGroupDesc g; g.layout = layout_; g.debugName = "ray-traced shadows"; rhi::BindGroupEntry scene; scene.binding = 3U; scene.rays = rays_;
        g.entries = {{0U, {}, frame.depthView, 0U, 0U, frame.sampler}, {1U, frame.screenConstants, {}, 0U, frame.screenConstantBytes, {}}, {2U, slot.constants, {}, 0U, sizeof(Constants), {}}, scene, {4U, holes_, {}, 0U, holeBytes_, {}}};
        if (!(slot.group = device_->create_bind_group(g, error))) return false; slot.depth = frame.depthView;
    }
    const rhi::CommandListHandle k = device_->begin_commands(rhi::QueueKind::Graphics, "player ray-traced shadows", error); if (!k) return false;
    rhi::RenderPassDesc pass; pass.debugName = "ray-traced shadows"; pass.colors.push_back({mask_, true, 1.0F, 1.0F, 1.0F, 1.0F});
    return device_->transition_texture(k, frame.depth, ResourceState::DepthWrite, ResourceState::ShaderRead, error) && device_->transition_texture(k, mask_, ResourceState::ShaderRead, ResourceState::RenderTarget, error) &&
           device_->begin_render_pass(k, pass, error) && device_->bind_graphics_pipeline(k, pipeline_, error) && device_->bind_graphics_bind_group(k, 0U, slot.group, error) &&
           device_->set_viewport(k, {0.0F, 0.0F, static_cast<float>(width_), static_cast<float>(height_), 0.0F, 1.0F}, error) && device_->set_scissor(k, {0, 0, width_, height_}, error) &&
           device_->bind_index_buffer(k, frame.triangleIndices, 0U, rhi::IndexFormat::Uint32, error) && device_->draw_indexed(k, 3U, 1U, 0U, 0, 0U, error) && device_->end_render_pass(k, error) &&
           device_->transition_texture(k, mask_, ResourceState::RenderTarget, ResourceState::ShaderRead, error) && device_->transition_texture(k, frame.depth, ResourceState::ShaderRead, ResourceState::DepthWrite, error) && static_cast<bool>(device_->submit(k, error));
}

} // namespace dve::player
