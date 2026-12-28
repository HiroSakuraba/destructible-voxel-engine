#include "virtual_shadow_pass.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "player_shader_blobs.hpp"

namespace dve::player {
namespace {
constexpr std::uint32_t kMostPagesAcross = 32U, kMostPagesDown = 32U;
std::uint64_t mix(std::uint64_t h, std::uint64_t v) noexcept { h ^= v + 0x9E3779B97F4A7C15ULL + (h << 6U) + (h >> 2U); return h * 0xFF51AFD7ED558CCDULL; }
float along(Float3 a, Float3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
} // namespace

VirtualShadowPass::~VirtualShadowPass() {
    std::string ignored;
    if (group_) (void)device_->destroy_bind_group(group_, &ignored);
    for (const rhi::BufferHandle b : {constants_, table_, asked_}) if (b) (void)device_->destroy_buffer(b, &ignored);
    if (pool_.valid()) (void)render::destroy_cascaded_shadow_atlas(*device_, pool_, &ignored);
    if (pipeline_) (void)device_->destroy_compute_pipeline(pipeline_, &ignored);
    if (layout_) (void)device_->destroy_bind_group_layout(layout_, &ignored);
}

bool VirtualShadowPass::make(std::string* error) {
    if (asked_) return true;
    constexpr auto compute = rhi::ShaderStage::Compute; using rhi::BufferUsage;
    rhi::BindGroupLayoutDesc layout; layout.debugName = "virtual shadow page layout";
    layout.bindings = {{0U, rhi::BindingType::SampledTexture, compute}, {1U, rhi::BindingType::UniformBuffer, compute}, {2U, rhi::BindingType::UniformBuffer, compute}, {3U, rhi::BindingType::StorageBufferReadWrite, compute}};
    if (!layout_ && !(layout_ = device_->create_bind_group_layout(layout, error))) return false;
    const auto shader = shader_blobs::player_virtual_shadow_pages_cs(); rhi::ComputePipelineDesc desc; desc.debugName = "virtual shadow pages"; desc.bytecode.assign(shader.begin(), shader.end()); desc.bindGroupLayouts = {layout_}; desc.threadsX = 8U; desc.threadsY = 8U;
    if (!pipeline_ && !(pipeline_ = device_->create_compute_pipeline(desc, error))) return false;
    if (!constants_ && !(constants_ = device_->create_buffer({sizeof(VirtualShadowConstants), BufferUsage::Constant, rhi::MemoryDomain::Upload, "virtual shadow constants", rhi::ResourceState::ShaderRead}, error))) return false;
    if (!table_ && !(table_ = device_->create_buffer({render::kVirtualShadowEntries * 4U, BufferUsage::Storage, rhi::MemoryDomain::Upload, "virtual shadow table", rhi::ResourceState::ShaderRead}, error))) return false;
    asked_ = device_->create_buffer({render::kVirtualShadowEntries / 8U, BufferUsage::Storage | BufferUsage::CopySource | BufferUsage::CopyDestination, rhi::MemoryDomain::DeviceLocal, "virtual shadow pages asked for", rhi::ResourceState::ShaderWrite}, error);
    return static_cast<bool>(asked_);
}

bool VirtualShadowPass::make_pool(std::uint32_t across, std::uint32_t down, std::string* error) {
    if (pool_.valid()) { device_->before_reuse(); if (!render::destroy_cascaded_shadow_atlas(*device_, pool_, error)) return false; }
    pages_.resize(across, down); render::CascadedShadowPlan plan; plan.settings.cascadeResolution = render::kVirtualShadowPageTexels; plan.settings.cascadeCount = 1U;
    plan.atlasWidth = across * render::kVirtualShadowPageTexels; plan.atlasHeight = down * render::kVirtualShadowPageTexels; plan.cascades = {pages_.map({}, render::place_virtual_shadow({}, {0.0F, 1.0F, 0.0F}), 0U)}; plan.lampMaps = 1U;
    return render::create_cascaded_shadow_atlas(*device_, plan, pool_, error);
}

// Which pages the picture looks at, into bits_
bool VirtualShadowPass::ask(const VirtualShadowFrame& frame, std::string* error) {
    if (group_ && !(groupDepth_ == frame.depthView)) { std::string ignored; device_->before_reuse(); (void)device_->destroy_bind_group(group_, &ignored); group_ = {}; }
    if (!group_) {
        rhi::BindGroupDesc g; g.layout = layout_; g.debugName = "virtual shadow page group";
        g.entries = {{0U, {}, frame.depthView, 0U, 0U, frame.sampler}, {1U, frame.screenConstants, {}, 0U, frame.screenConstantBytes, {}}, {2U, constants_, {}, 0U, sizeof(VirtualShadowConstants), {}}, {3U, asked_, {}, 0U, render::kVirtualShadowEntries / 8U, {}}};
        if (!(group_ = device_->create_bind_group(g, error))) return false;
        groupDepth_ = frame.depthView;
    }
    bits_.assign(render::kVirtualShadowEntries / 32U, 0U); if (!device_->write_buffer(asked_, 0U, std::as_bytes(std::span(bits_)), error)) return false;
    using rhi::ResourceState; const auto commands = device_->begin_commands(rhi::QueueKind::Graphics, "virtual shadow pages", error);
    if (!commands || !device_->transition_texture(commands, frame.depth, ResourceState::DepthWrite, ResourceState::ShaderRead, error) || !device_->bind_compute_bind_group(commands, 0U, group_, error) ||
        !device_->dispatch(commands, pipeline_, (frame.width + 7U) / 8U, (frame.height + 7U) / 8U, 1U, error) || !device_->transition_texture(commands, frame.depth, ResourceState::ShaderRead, ResourceState::DepthWrite, error) || !device_->submit(commands, error)) return false;
    device_->before_reuse(); return device_->read_buffer(asked_, 0U, std::as_writable_bytes(std::span(bits_)), error);
}

bool VirtualShadowPass::draw(const PlayerRenderView& view, const VirtualShadowFrame& frame, std::span<const render::LivePolygonDraw> draws, std::vector<render::VirtualShadowPage> pages, bool whole, std::string* error) {
    // Neighbours together, so that things aside of them can be left out
    const auto block = [](const render::VirtualShadowPage& p) { return std::array<std::int64_t, 5>{static_cast<std::int64_t>(p.level), p.y >> 2U, p.x >> 2U, p.y, p.x}; };
    std::sort(pages.begin(), pages.end(), [&](const auto& a, const auto& b) { return block(a) < block(b); });
    std::vector<render::LivePolygonDraw> near;
    for (std::size_t from = 0; from < pages.size(); from += render::kMaximumShadowMaps) {
        render::CascadedShadowPlan plan; plan.settings.cascadeResolution = render::kVirtualShadowPageTexels; plan.settings.cascadeCount = 1U; plan.keepOtherMaps = true;
        plan.atlasWidth = pool_.width; plan.atlasHeight = pool_.height; std::array<float, 4> edge{1.0e30F, -1.0e30F, 1.0e30F, -1.0e30F};
        for (std::size_t i = from; i < std::min<std::size_t>(from + render::kMaximumShadowMaps, pages.size()); ++i) {
            plan.cascades.push_back(pages_.map(pages[i], place_, static_cast<std::uint32_t>(i - from))); const auto& c = plan.cascades.back(); const float x = along(c.center, place_.right), y = along(c.center, place_.up), r = c.radiusMeters;
            edge = {std::min(edge[0], x - r), std::max(edge[1], x + r), std::min(edge[2], y - r), std::max(edge[3], y + r)};
        }
        plan.lampMaps = static_cast<std::uint32_t>(plan.cascades.size());
        near.clear();
        for (const auto& d : draws) {
            const Float3 lo = d.asset->bounds.minimum, hi = d.asset->bounds.maximum; const auto& m = d.objectToWorld; std::array<float, 4> box{1.0e30F, -1.0e30F, 1.0e30F, -1.0e30F};
            for (int c = 0; c < 8; ++c) {
                const float x = (c & 1) != 0 ? hi.x : lo.x, y = (c & 2) != 0 ? hi.y : lo.y, z = (c & 4) != 0 ? hi.z : lo.z; const Float3 w{m[0] * x + m[4] * y + m[8] * z + m[12], m[1] * x + m[5] * y + m[9] * z + m[13], m[2] * x + m[6] * y + m[10] * z + m[14]};
                const float a = along(w, place_.right), b = along(w, place_.up); box = {std::min(box[0], a), std::max(box[1], a), std::min(box[2], b), std::max(box[3], b)};
            }
            if (d.instanceCount != 1U || (box[0] <= edge[1] && box[1] >= edge[0] && box[2] <= edge[3] && box[3] >= edge[2])) near.push_back(d);
        }
        if (frame.plants != nullptr && view.vegetation != nullptr) frame.plants->select_pages(*view.vegetation, plan);
        render::LiveEnvironmentFrameDesc pass; pass.depthTarget = frame.depth; pass.width = frame.width; pass.height = frame.height; pass.frameConstants = frame.frameConstants; pass.polygonDraws = near; pass.cameraWorldPosition = frame.cameraPosition;
        pass.drawSkybox = false; pass.drawMaterials = false; pass.shadowMapsOnly = true; pass.skipHidden = frame.skipHidden; pass.refreshStaticShadowCasters = whole; if (frame.plants != nullptr) pass.extraGeometry = frame.plants;
        render::LiveEnvironmentFrameStats unused; const bool drawn = render::record_live_environment_frame(*device_, *frame.lighting, plan, pool_, *frame.live, pass, unused, nullptr, error);
        device_->before_reuse(); // the next ones write their own values into the same buffers
        if (!drawn) return false;
    }
    return true;
}

bool VirtualShadowPass::record(const PlayerRenderView& view, const VirtualShadowFrame& frame, std::string* error) {
    const RenderEnvironment& e = view.environment; const auto start = std::chrono::steady_clock::now();
    device_->before_reuse(); if (!make(error) || (!pool_.valid() && !make_pool(16U, 16U, error))) return false;
    ++frame_;

    // What has stood still for a while is drawn once; what moves, and plants, by themselves
    std::vector<render::LivePolygonDraw> draws; std::uint64_t still = 1U, moving = 1U, sway = 1U;
    for (const auto& d : frame.draws) {
        if (!d.castsShadow || d.asset == nullptr) continue;
        std::uint64_t key = mix(reinterpret_cast<std::uintptr_t>(d.asset), d.asset->contentHash); key = mix(mix(key, d.asset->deformation), d.asset->indices.size()); for (const float v : d.objectToWorld) key = mix(key, std::bit_cast<std::uint32_t>(v));
        const auto [at, fresh] = seen_.try_emplace(key, frame_); draws.push_back(d); draws.back().staticShadowCaster = frame_ == 1U || at->second == 1U || at->second + 3U <= frame_;
        if (draws.back().staticShadowCaster) still += mix(key, 1U); else moving += mix(key, 1U);
    }
    if (seen_.size() > 4U * frame.draws.size() + 4096U) seen_.clear();
    if (frame.plants != nullptr && view.vegetation != nullptr) {
        const auto& v = *view.vegetation; moving = mix(moving, v.revision); moving = mix(moving, reinterpret_cast<std::uintptr_t>(&v));
        if (v.wind.speed > 0.0F || v.rain > 0.0F) sway = mix(sway, std::bit_cast<std::uint64_t>(view.vegetationSeconds));
    }
    const render::VirtualShadowPlace place = render::place_virtual_shadow(frame.cameraPosition, e.sunDirection);
    if (!place.same_light(place_) || still != still_) pages_.forget();
    place_ = place; still_ = still;

    render::VirtualShadowPages::Work work;
    for (int tries = 0;; ++tries) {
        VirtualShadowConstants c; c.view = {frame.pixelMeters * std::clamp(e.virtualShadowDetail, 0.25F, 16.0F), static_cast<float>(render::kVirtualShadowLevels), static_cast<float>(coarser_), 1.0F};
        c.light = {e.shadowFilter == RenderEnvironment::ShadowFilter::Pcss ? std::max(std::tan(e.shadowSoftnessRadians), 1.0e-5F) : 0.0F, static_cast<float>(e.shadowTaps), along(frame.cameraPosition, place_.forward) - place_.start, place_.range};
        c.right = {place_.right.x, place_.right.y, place_.right.z, static_cast<float>(pages_.across())}; c.down = {-place_.up.x, -place_.up.y, -place_.up.z, static_cast<float>(pages_.down())}; c.forward = {place_.forward.x, place_.forward.y, place_.forward.z, 0.0F};
        for (std::uint32_t l = 0; l < render::kVirtualShadowLevels; ++l) c.place[l] = {place_.camera[l][0], place_.camera[l][1], render::virtual_shadow_page_meters(l), 0.0F};
        if (!device_->write_buffer(constants_, 0U, std::as_bytes(std::span(&c, 1U)), error)) return false;
        if (tries == 0 || !work.fits) { if (!ask(frame, error)) return false; work = pages_.ask(bits_, place_, moving, sway, view.averageFrames ? 1U : 4U); }
        if (work.fits || tries > 12) break;
        if (pages_.across() < kMostPagesAcross || pages_.down() < kMostPagesDown) { // a larger pool, then coarser shadows
            if (!make_pool(pages_.down() == pages_.across() ? 2U * pages_.across() : pages_.across(), pages_.down() == pages_.across() ? pages_.down() : 2U * pages_.down(), error)) return false;
        } else ++coarser_;
    }
    if (!work.fits) { if (error != nullptr) *error = "virtual shadow maps have no room for this picture"; return false; }
    const bool drawn = draw(view, frame, draws, work.fresh, true, error) && draw(view, frame, draws, work.again, false, error);
    if (frame.plants != nullptr) frame.plants->end_pages();
    if (!drawn || !device_->write_buffer(table_, 0U, std::as_bytes(std::span(pages_.table())), error)) return false;
    if (const char* told = std::getenv("DVE_VIRTUAL_SHADOW_PROFILE"); told != nullptr && *told == '1') std::fprintf(stderr, "[virtual shadows] %u pages wanted, %zu new, %zu again, pool %ux%u, %u coarser, %.1f ms\n", work.wanted, work.fresh.size(), work.again.size(), pages_.across(), pages_.down(), coarser_, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    if (coarser_ > 0U && work.wanted < pages_.room() / 5U) --coarser_;
    return true;
}

} // namespace dve::player
