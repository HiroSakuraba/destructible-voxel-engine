#include "lightning_pass.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "dve/game_world.hpp"
#include "dve/transform.hpp"
#include "dve/vegetation.hpp"
#include "dve/voxel_object.hpp"
#include "player_shader_blobs.hpp"

namespace dve::player {

LightningTargets lightning_targets(const PlayerRenderView& view) {
    std::unordered_map<std::uint64_t, Float3> highest; // of each square half a metre wide
    const auto add = [&](Float3 p) {
        if (!(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z)) || std::abs(p.x) > 1.0e6F || std::abs(p.z) > 1.0e6F) return;
        const auto x = static_cast<std::uint32_t>(static_cast<std::int32_t>(std::floor(p.x * 2.0F))), z = static_cast<std::uint32_t>(static_cast<std::int32_t>(std::floor(p.z * 2.0F)));
        const auto [at, isNew] = highest.try_emplace(static_cast<std::uint64_t>(x) << 32U | z, p); if (!isNew && p.y > at->second.y) at->second = p;
    };
    for (const GameRenderObject& o : view.objects) {
        if (!o.enabled) continue;
        if (o.polygon != nullptr) { const auto& v = o.polygon->vertices; const std::size_t step = std::max<std::size_t>(v.size() / 200000U, 1U); for (std::size_t i = 0; i < v.size(); i += step) add(transform_point(o.transform, v[i].position)); }
        if (o.voxels != nullptr) {
            const float side = o.voxelSizeMeters > 0.0F ? o.voxelSizeMeters : kDefaultMetersPerVoxel; std::unordered_map<std::uint64_t, BrickKey> tops;
            for (const auto& entry : o.voxels->bricks()) { const BrickKey k = entry.first; const auto [at, isNew] = tops.try_emplace(static_cast<std::uint64_t>(static_cast<std::uint32_t>(k.x)) << 32U | static_cast<std::uint32_t>(k.z), k); if (!isNew && k.y > at->second.y) at->second = k; }
            for (const auto& top : tops) {
                const BrickKey& k = top.second; bool found = false;
                for (std::int32_t y = kBrickDim - 1; y >= 0 && !found; --y) for (std::int32_t n = 0; n < kBrickDim * kBrickDim && !found; ++n) {
                    const Int3 cell{k.x * kBrickDim + n % kBrickDim, k.y * kBrickDim + y, k.z * kBrickDim + n / kBrickDim}; if (!o.voxels->occupied_at(cell)) continue;
                    found = true; add(transform_point(o.transform, {(static_cast<float>(cell.x) + 0.5F) * side * o.voxelScale.x, static_cast<float>(cell.y + 1) * side * o.voxelScale.y, (static_cast<float>(cell.z) + 0.5F) * side * o.voxelScale.z}));
                }
            }
        }
    }
    if (view.vegetation != nullptr) {
        const auto& field = *view.vegetation;
        if (field.ground) for (const auto& v : field.ground->vertices) add(v.position);
        for (const auto& group : field.groups) {
            if (!group.plant || group.plant->levels.empty()) continue;
            Float3 top{0.0F, -1.0e9F, 0.0F}; for (const auto& v : group.plant->levels.front().vertices) if (v.y > top.y) top = {v.x, v.y, v.z};
            if (top.y <= 0.0F) continue;
            for (const auto& i : group.instances) add(transform_point(RigidTransform{{i.x, i.y, i.z}, {i.qx, i.qy, i.qz, i.qw}}, {top.x * i.scale, top.y * i.scale, top.z * i.scale}));
        }
    }
    LightningTargets targets; targets.points.reserve(highest.size()); float least = 1.0e9F;
    for (const auto& p : highest) { targets.points.push_back(p.second); least = std::min(least, p.second.y); }
    std::sort(targets.points.begin(), targets.points.end(), [](const Float3& a, const Float3& b) { return a.y != b.y ? a.y > b.y : a.x != b.x ? a.x < b.x : a.z < b.z; }); // the same however they were found
    targets.ground = highest.empty() ? std::min(view.camera.position.y - 2.0F, 0.0F) : least; return targets;
}

LightningPass::~LightningPass() {
    std::string ignored; device_->before_reuse(); release_targets();
    for (auto& frame : slots_) for (Slot& s : frame) { if (s.group) (void)device_->destroy_bind_group(s.group, &ignored); if (s.constants) (void)device_->destroy_buffer(s.constants, &ignored); if (s.pieces) (void)device_->destroy_buffer(s.pieces, &ignored); }
    if (indices_) (void)device_->destroy_buffer(indices_, &ignored);
    if (pipeline_) (void)device_->destroy_graphics_pipeline(pipeline_, &ignored);
    if (layout_) (void)device_->destroy_bind_group_layout(layout_, &ignored);
}

void LightningPass::release_targets() {
    std::string ignored; if (view_) (void)device_->destroy_texture_view(view_, &ignored); if (texture_) (void)device_->destroy_texture(texture_, &ignored);
    view_ = {}; texture_ = {}; width_ = height_ = 0U; drawn_ = false;
}

void LightningPass::begin(LightningFlash flash, const LightningStorm& storm, Float3 eye) {
    Live l; l.begun = ++begun_; l.base = storm.base; l.meters = lightning_distance(flash, eye); l.pieces = lightning_bolt(flash, storm.forks); lightning_finer(l.pieces, flash, eye); l.flash = std::move(flash); live_.push_back(std::move(l));
}

LightningNow LightningPass::follow(const LightningStorm& storm, double seconds, const PlayerRenderView& view) {
    const double passed = seconds - seconds_; if (passed < 0.0 || passed > 5.0) live_.clear(); // the clock was set
    if (passed > 0.0) open_ = passed < 0.5 ? std::clamp(passed, 1.0 / 240.0, 1.0 / 24.0) : 1.0 / 60.0;
    seconds_ = seconds; const Float3 eye = view.camera.position; std::optional<LightningTargets> targets;
    const auto scene = [&]() -> const LightningTargets& { if (!targets) targets = lightning_targets(view); return *targets; };
    std::erase_if(live_, [&](const Live& l) { return seconds > l.flash.start + static_cast<double>(lightning_lasts(l.flash)); });
    if (storm.every > 0.0F) {
        const auto last = static_cast<std::int64_t>(std::floor((seconds + kLightningLeader) / storm.every));
        for (std::int64_t stretch = static_cast<std::int64_t>(std::floor((seconds - 2.5) / storm.every)); stretch <= last; ++stretch) for (std::uint32_t which = 0; which < 2U; ++which) {
            auto f = lightning_flash(storm, stretch, which, eye); if (!f || f->start - kLightningLeader > seconds || seconds > f->start + static_cast<double>(lightning_lasts(*f))) continue;
            if (std::any_of(live_.begin(), live_.end(), [&](const Live& l) { return l.flash.id == f->id; })) continue;
            if (f->kind != LightningKind::Cloud) f = lightning_flash(storm, stretch, which, eye, &scene());
            begin(std::move(*f), storm, eye);
        }
    }
    const auto& call = view.environment.calledLightning; // one that a script asked for
    if (call.count > called_) { // a count that falls is a save loaded, not a call
        LightningStorm near = storm; near.every = 1.0F; near.ground = 1.0F; near.kilometers = 0.0F; near.places.reset(); if (near.base < 100.0F) near.base = 900.0F;
        near.seed += 7919U * call.count; const LightningTargets& t = scene(); std::optional<LightningFlash> f; for (std::int64_t k = 0; !f; ++k) f = lightning_flash(near, k, 0U, {call.x, 0.0F, call.z}, &t);
        f->start = seconds; f->id = ~static_cast<std::uint64_t>(call.count); begin(std::move(*f), near, eye);
    }
    called_ = call.count;
    LightningNow now; float brightest = 0.0F; heard_.clear();
    for (const Live& l : live_) {
        const LightningFlash& f = l.flash; heard_.push_back(f); const double since = seconds - f.start; const float shine = lightning_shine(f, since - open_, since); if (shine <= 0.0F) continue;
        const Float3 foot = f.feet.empty() ? f.top : f.feet.front(); const float up = f.kind == LightningKind::Cloud ? 0.0F : std::clamp(0.12F + l.meters / 3000.0F, 0.12F, 0.95F);
        Float3 to{std::lerp(foot.x, f.top.x, up) - eye.x, std::lerp(foot.y, f.top.y, up) - eye.y, std::lerp(foot.z, f.top.z, up) - eye.z}; if (f.kind == LightningKind::Cloud) to = {f.top.x - eye.x, f.top.y + 600.0F - eye.y, f.top.z - eye.z};
        const float far = std::max(std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z), 1.0F), power = shine * std::sqrt(f.kiloamperes / 30.0F) * (f.kind == LightningKind::Cloud ? 0.45F : 1.0F);
        const float light = std::min(8.0F * power / (1.0F + far / 400.0F), 5.0F); now.light += light;
        if (light <= brightest) continue;
        brightest = light; now.from = {to.x / far, to.y / far, to.z / far}; now.glow = std::min(0.9F * power / (1.0F + far / 9000.0F), 1.5F); now.wide = std::clamp(450.0F / far, 0.02F, 0.3F);
        if (storm.places) { const auto& p = *storm.places; const float x = f.top.x - eye.x, z = f.top.z - eye.z; now.storm = std::hypot(p[0] - x, p[1] - z) <= std::hypot(p[2] - x, p[3] - z) ? 0.0F : 1.0F; }
    }
    return now;
}

bool LightningPass::ready(const Frame& frame, std::string* error) {
    const auto bytes = [](std::span<const std::byte> from) { return std::vector<std::byte>(from.begin(), from.end()); };
    if (!pipeline_) {
        rhi::BindGroupLayoutDesc layout; layout.debugName = "player lightning layout";
        layout.bindings = {{0U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Vertex}, {1U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Vertex | rhi::ShaderStage::Fragment}};
        if (!layout_ && !(layout_ = device_->create_bind_group_layout(layout, error))) return false;
        rhi::GraphicsPipelineDesc desc; desc.debugName = "player lightning"; desc.vertexBytecode = bytes(shader_blobs::player_lightning_vs()); desc.fragmentBytecode = bytes(shader_blobs::player_lightning_ps());
        desc.bindGroupLayouts = {layout_}; desc.colorFormat = rhi::TextureFormat::RGBA16Float; desc.depthFormat = rhi::TextureFormat::D32Float; desc.cullMode = rhi::CullMode::Disabled; desc.depthWrite = false; desc.blend = rhi::BlendMode::Additive;
        if (!(pipeline_ = device_->create_graphics_pipeline(desc, error))) return false;
    }
    if (!texture_ || width_ != frame.width || height_ != frame.height) {
        device_->before_reuse(); release_targets(); rhi::TextureDesc d; d.format = rhi::TextureFormat::RGBA16Float; d.width = frame.width; d.height = frame.height; d.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
        d.initialState = rhi::ResourceState::ShaderRead; d.debugName = "player lightning";
        if (!(texture_ = device_->create_texture(d, error)) || !(view_ = device_->create_texture_view({texture_, 0U, 1U, 0U, 1U, "player lightning"}, error))) return false;
        width_ = frame.width; height_ = frame.height;
    }
    return true;
}

bool LightningPass::record(const Frame& frame, std::string* error) {
    drawn_ = false; if (shader_blobs::player_lightning_vs().empty() || shader_blobs::player_lightning_ps().empty()) return true;
    struct Constants { std::array<float, 16> viewProjection; std::array<float, 4> view, eye, shine, twigs, tint; };
    std::vector<std::pair<const Live*, Constants>> shown;
    for (const Live& l : live_) {
        if (l.pieces.empty() || shown.size() >= kDrawn) continue;
        const double since = seconds_ - l.flash.start; Constants c{}; c.viewProjection = frame.viewProjection; float most = 0.0F;
        for (int i = 0; i < 3; ++i) { const auto k = static_cast<std::size_t>(i); c.shine[k] = lightning_shine(l.flash, since - open_, since, i); c.twigs[k] = lightning_branches(l.flash, since - open_, since, i); most = std::max({most, c.shine[k], c.twigs[k]}); }
        c.eye[3] = since < 0.0 ? static_cast<float>((since + kLightningLeader) / kLightningLeader) * 1.25F * lightning_detail::reach_of(lightning_detail::plus(l.flash.feet.front(), l.flash.top, -1.0F)) : -1.0F;
        if (most < 0.002F && c.eye[3] < 0.0F) continue;
        c.view = {static_cast<float>(frame.width), static_cast<float>(frame.height), frame.pixelsPerMeter, l.base}; c.shine[3] = std::exp(-frame.haze * l.meters * 0.001F); c.twigs[3] = 1.0F + 2.5F * frame.haze; c.tint = {frame.tint.x, frame.tint.y, frame.tint.z, 0.0F};
        shown.emplace_back(&l, c);
    }
    if (shown.empty()) return true;
    if (!ready(frame, error)) return false;
    std::size_t most = 0; for (const auto& s : shown) most = std::max(most, s.first->pieces.size());
    std::string ignored;
    if (indexCount_ < most * 6U) {
        device_->before_reuse(); if (indices_) (void)device_->destroy_buffer(indices_, &ignored); indices_ = {}; indexCount_ = 0U;
        std::vector<std::uint32_t> numbers(std::max<std::size_t>(most * 6U + most * 3U, 36864U)); for (std::size_t i = 0; i < numbers.size(); ++i) numbers[i] = static_cast<std::uint32_t>(i);
        if (!(indices_ = device_->create_buffer({numbers.size() * 4U, rhi::BufferUsage::Index, rhi::MemoryDomain::Upload, "player lightning indices", rhi::ResourceState::ShaderRead}, error)) || !device_->write_buffer(indices_, 0U, std::as_bytes(std::span(numbers)), error)) return false;
        indexCount_ = static_cast<std::uint32_t>(numbers.size());
    }
    frame_ = (frame_ + 1U) % kFrames;
    for (std::size_t i = 0; i < shown.size(); ++i) {
        Slot& s = slots_[frame_][i]; const auto& pieces = shown[i].first->pieces; const std::size_t bytes = pieces.size() * sizeof(LightningPiece);
        if (!s.constants && !(s.constants = device_->create_buffer({sizeof(Constants), rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload, "player lightning constants", rhi::ResourceState::ShaderRead}, error))) return false;
        if (s.bytes < bytes) {
            device_->before_reuse(); if (s.group) (void)device_->destroy_bind_group(s.group, &ignored); if (s.pieces) (void)device_->destroy_buffer(s.pieces, &ignored); s.group = {}; s.pieces = {}; s.bytes = 0U; s.held = ~0ULL;
            if (!(s.pieces = device_->create_buffer({bytes + bytes / 2U, rhi::BufferUsage::Storage, rhi::MemoryDomain::Upload, "player lightning pieces", rhi::ResourceState::ShaderRead}, error))) return false;
            s.bytes = bytes + bytes / 2U;
        }
        if (!s.group) { rhi::BindGroupDesc group; group.layout = layout_; group.debugName = "player lightning group"; group.entries = {{0U, s.pieces, {}, 0U, s.bytes, {}}, {1U, s.constants, {}, 0U, sizeof(Constants), {}}}; if (!(s.group = device_->create_bind_group(group, error))) return false; }
        const std::uint64_t is = shown[i].first->begun; // a flash begun anew may have another shape, though its id is the same
        if (s.held != is) { if (!device_->write_buffer(s.pieces, 0U, std::as_bytes(std::span(pieces)), error)) return false; s.held = is; }
        if (!device_->write_buffer(s.constants, 0U, std::as_bytes(std::span(&shown[i].second, 1U)), error)) return false;
    }
    using rhi::ResourceState; const auto commands = device_->begin_commands(rhi::QueueKind::Graphics, "player lightning", error); if (!commands) return false;
    rhi::RenderPassDesc pass; pass.debugName = "player lightning"; pass.colors.push_back({texture_, true, 0.0F, 0.0F, 0.0F, 0.0F}); pass.depth = rhi::RenderPassDepthAttachment{frame.depth, false, 1.0F};
    if (!device_->transition_texture(commands, texture_, ResourceState::ShaderRead, ResourceState::RenderTarget, error) || !device_->begin_render_pass(commands, pass, error) || !device_->bind_graphics_pipeline(commands, pipeline_, error) ||
        !device_->set_viewport(commands, {0.0F, 0.0F, static_cast<float>(width_), static_cast<float>(height_), 0.0F, 1.0F}, error) || !device_->set_scissor(commands, {0, 0, width_, height_}, error) || !device_->bind_index_buffer(commands, indices_, 0U, rhi::IndexFormat::Uint32, error)) return false;
    for (std::size_t i = 0; i < shown.size(); ++i)
        if (!device_->bind_graphics_bind_group(commands, 0U, slots_[frame_][i].group, error) || !device_->draw_indexed(commands, static_cast<std::uint32_t>(shown[i].first->pieces.size() * 6U), 1U, 0U, 0, 0U, error)) return false;
    if (!device_->end_render_pass(commands, error) || !device_->transition_texture(commands, texture_, ResourceState::RenderTarget, ResourceState::ShaderRead, error) || !device_->submit(commands, error)) return false;
    drawn_ = true; return true;
}

} // namespace dve::player
