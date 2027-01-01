#include "finish_pass.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <span>

#include "player_shader_blobs.hpp"

namespace dve::player {
namespace {
constexpr double kTau = 2.0 * std::numbers::pi;
[[nodiscard]] FinishFloat4 four(Float3 v, float w = 0.0F) noexcept { return {v.x, v.y, v.z, w}; }
[[nodiscard]] bool finite(Float3 v) noexcept { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
[[nodiscard]] Float3 cross3(Float3 a, Float3 b) noexcept { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
[[nodiscard]] bool has_volume(const PlayerRenderView& view) noexcept { return view.ocean != nullptr && view.waterVolume != nullptr && valid_water_volume_settings(*view.waterVolume); }
} // namespace

bool bloom_wanted(const RenderEnvironment& e) noexcept { return e.bloomIntensity > 0.0F && e.bloomRadius > 0.0F && e.bloomThreshold >= 0.0F; }

bool pack_water(const PlayerRenderView& view, std::uint32_t width, std::uint32_t height, FinishConstants& c, std::vector<FinishFloat4>& rows) {
    rows.clear();
    if (view.ocean != nullptr && std::isfinite(view.oceanTime)) {
        const OceanField& sea = *view.ocean;
        c.daylight[3] = 1.0F;
        // The time goes into the phases here, in double precision
        for (const OceanWave& w : sea.waves()) {
            const float number = static_cast<float>(kTau) / w.wavelength, turning = std::sqrt(9.81F * number);
            rows.push_back({w.direction.x, w.direction.y, w.amplitude, number});
            rows.push_back({static_cast<float>(std::remainder(static_cast<double>(w.phase) - static_cast<double>(turning) * view.oceanTime, kTau)), w.steepness, 0.0F, 0.0F});
        }
        c.counts[0] = static_cast<float>(sea.waves().size());
        std::size_t wakes = 0U;
        for (const WaterWakeEvent& w : sea.wakes()) {
            const float age = static_cast<float>(view.oceanTime - w.bornSeconds);
            if (age < 0.0F || age >= w.lifetime) continue;
            rows.push_back({w.position.x, w.position.y, w.direction.x, w.direction.y});
            rows.push_back({w.amplitude * std::exp(-age * 1.6F / w.lifetime), static_cast<float>(kTau) / w.wavelength, w.width, 0.0F});
            rows.push_back({w.speed * age + 4.0F * w.width, w.speed * age, 0.0F, 0.0F});
            ++wakes;
        }
        c.counts[1] = static_cast<float>(wakes);
        if (const WaterCoast* coast = sea.coast(); coast != nullptr && valid_water_coast(*coast)) {
            c.scattering[3] = 1.0F;
            c.coastPlace = {coast->shoreline.x, coast->shoreline.y, coast->halfWidth, coast->offshoreLength};
            c.coastWaves = {coast->slope, coast->swellHeight, coast->periodSeconds, coast->peel};
            c.coastTime[0] = static_cast<float>(std::remainder(-kTau / static_cast<double>(coast->periodSeconds) * view.oceanTime, kTau));
        }
        if (has_volume(view)) {
            // The optics do not depend on the place asked about
            const WaterVolumeSample water = sample_water_volume(sea, *view.waterVolume, view.camera.position, view.oceanTime);
            c.absorption = four(water.absorptionRGB, 1.0F);
            c.scattering = four(water.scatteringRGB, c.scattering[3]);
            c.daylight = four(water.diffuseKdRGB, view.caustics==CausticMode::VR ? 2.F : 1.F);
            const RenderEnvironment& e = view.environment;
            const auto entering = [&](float sky) { return std::max(0.0F, sky * 1.3F + e.sunIntensity * 0.09F); };
            c.sky = {entering(e.skyColor.x), entering(e.skyColor.y), entering(e.skyColor.z), 0.0F};
            if (view.sun_caustics() && e.sunDirection.z>0 && e.sunIntensity>0) {
                const auto sun=normalize(e.sunDirection);
                c.coastTime[1]=sun.x; c.coastTime[2]=sun.y; c.coastTime[3]=sun.z;
                c.sky[3]=e.sunIntensity;
            }
            std::size_t lamps = 0U;
            for (const UnderwaterLamp& l : view.underwaterLamps) {
                if (!(l.range > 0.0F) || !finite(l.position) || !finite(l.direction)) continue;
                const float power = std::clamp(l.intensity, 0.0F, 10000.0F);
                rows.push_back(four(l.position, l.range));
                rows.push_back(four(normalize(l.direction), l.innerCos));
                rows.push_back(four(multiply(l.color, power), l.outerCos));
                ++lamps;
            }
            c.counts[2] = static_cast<float>(lamps);
        }
    }
    // Drops are discs of a size in pixels, as on the CPU
    std::size_t drops = 0U;
    const Float3 forward = normalize(subtract(view.camera.target, view.camera.position));
    Float3 right = cross3(forward, view.camera.up);
    right = length_squared(right) < 1.0e-8F ? Float3{1.0F, 0.0F, 0.0F} : normalize(right);
    const Float3 up = normalize(cross3(right, forward));
    const float tangent = std::tan(view.camera.verticalFieldOfViewRadians * 0.5F), w = static_cast<float>(width), h = static_cast<float>(height);
    const float near = view.camera.nearPlane, far = view.camera.farPlane;
    for (const WaterSprayEffect& s : view.waterSpray) {
        if (s.lifetime <= 0.0F || s.age >= s.lifetime || !(tangent > 0.0F)) continue;
        const Float3 to = subtract(s.position, view.camera.position);
        const float z = dot(to, forward);
        if (!(z > near && z < far)) continue;
        const float x = (0.5F + 0.5F * dot(to, right) / (z * tangent * w / h)) * w, y = (0.5F - 0.5F * dot(to, up) / (z * tangent)) * h;
        const float radius = std::clamp(s.radius * h / (2.0F * tangent * z), 1.0F, 25.0F);
        const float cover = std::clamp(s.opacity * std::clamp(1.0F - s.age / s.lifetime, 0.0F, 1.0F), 0.0F, 0.85F);
        if (!std::isfinite(x) || !std::isfinite(y) || cover <= 0.0F || x < -radius || y < -radius || x > w + radius || y > h + radius) continue;
        rows.push_back({x, y, radius, (z - near) / (far - near)});
        rows.push_back({cover, 0.0F, 0.0F, 0.0F});
        ++drops;
    }
    c.counts[3] = static_cast<float>(drops);
    return c.daylight[3] > 0.5F || drops > 0U;
}

FinishPass::~FinishPass() {
    std::string ignored;
    release_targets();
    for (Slot& s : slots_) {
        if (s.constants) (void)device_->destroy_buffer(s.constants, &ignored);
        if (s.rows) (void)device_->destroy_buffer(s.rows, &ignored);
    }
    if (pipeline_) (void)device_->destroy_graphics_pipeline(pipeline_, &ignored);
    if (layout_) (void)device_->destroy_bind_group_layout(layout_, &ignored);
}

void FinishPass::release_targets() {
    std::string ignored;
    for (Slot& s : slots_)
        for (auto& g : s.groups) if (g) { (void)device_->destroy_bind_group(g, &ignored); g = {}; }
    for (std::size_t i = 0; i < textures_.size(); ++i) {
        if (views_[i]) (void)device_->destroy_texture_view(views_[i], &ignored);
        if (textures_[i]) (void)device_->destroy_texture(textures_[i], &ignored);
        views_[i] = {}; textures_[i] = {};
    }
    overlayDrawn_ = false;
}

bool FinishPass::wanted(const PlayerRenderView& view, const RenderEnvironment* light) const noexcept {
    return !shader_blobs::player_finish_ps().empty() && (view.ocean != nullptr || !view.waterSpray.empty() || (light != nullptr && bloom_wanted(*light)));
}

bool FinishPass::prepare(std::string* error) {
    if (!pipeline_) {
        rhi::BindGroupLayoutDesc layout;
        layout.debugName = "player finish layout";
        constexpr auto fragment = rhi::ShaderStage::Fragment;
        layout.bindings = {{0U, rhi::BindingType::UniformBuffer, fragment}, {1U, rhi::BindingType::SampledTexture, fragment}, {2U, rhi::BindingType::SampledTexture, fragment},
                           {3U, rhi::BindingType::SampledTexture, fragment}, {4U, rhi::BindingType::StorageBufferReadOnly, fragment}};
        if (!layout_ && !(layout_ = device_->create_bind_group_layout(layout, error))) return false;
        const auto bytes = [](std::span<const std::byte> from) { return std::vector<std::byte>(from.begin(), from.end()); };
        rhi::GraphicsPipelineDesc desc;
        desc.debugName = "player finish";
        desc.vertexBytecode = bytes(shader_blobs::player_present_vs());
        desc.fragmentBytecode = bytes(shader_blobs::player_finish_ps());
        desc.bindGroupLayouts = {layout_};
        desc.colorFormat = rhi::TextureFormat::RGBA16Float;
        desc.depthFormat = std::nullopt;
        desc.cullMode = rhi::CullMode::Disabled;
        desc.depthTest = false;
        desc.depthWrite = false;
        if (!(pipeline_ = device_->create_graphics_pipeline(desc, error))) return false;
    }
    if (textures_[3]) return true;
    rhi::TextureDesc desc;
    desc.format = rhi::TextureFormat::RGBA16Float;
    desc.width = width_; desc.height = height_;
    desc.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
    desc.initialState = rhi::ResourceState::ShaderRead;
    desc.debugName = "player finished light";
    for (std::size_t i = 0; i < textures_.size(); ++i) {
        if (!textures_[i] && !(textures_[i] = device_->create_texture(desc, error))) return false;
        if (!views_[i] && !(views_[i] = device_->create_texture_view({textures_[i], 0U, 1U, 0U, 1U, "player finished light view"}, error))) return false;
    }
    return true;
}

bool FinishPass::record(const PlayerRenderView& view, const FinishFrame& frame, std::string* error) {
    FinishConstants c;
    c.inverseViewProjection = frame.inverseViewProjection;
    c.eye = four(frame.eye, view.camera.nearPlane);
    c.forward = four(frame.forward, view.camera.farPlane);
    c.whitewaterFx = frame.whitewaterFx;
    const bool over = pack_water(view, width_, height_, c, rows_), under = c.absorption[3] > 0.5F;
    const bool bloom = frame.light != nullptr && bloom_wanted(*frame.light);
    if (bloom) {
        const float radius = std::min(64.0F, std::ceil(frame.light->bloomRadius));
        c.bloom = {radius, std::max(0.5F, radius * 0.5F), frame.light->bloomThreshold, frame.light->bloomIntensity};
    }
    slot_ = (slot_ + 1U) % kFrames;
    Slot& slot = slots_[slot_];
    std::string ignored;
    const std::size_t bytes = rows_.size() * sizeof(FinishFloat4);
    if (!slot.constants && !(slot.constants = device_->create_buffer({kSteps * kConstantStride, rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload, "player finish constants", rhi::ResourceState::ShaderRead}, error))) return false;
    if (slot.rowBytes < bytes || !slot.rows) {
        device_->before_reuse();
        for (auto& g : slot.groups) if (g) { (void)device_->destroy_bind_group(g, &ignored); g = {}; }
        slot.boundVolumeView = {};
        if (slot.rows) (void)device_->destroy_buffer(slot.rows, &ignored);
        slot.rowBytes = std::max<std::size_t>(bytes + bytes / 2U, 4096U);
        if (!(slot.rows = device_->create_buffer({slot.rowBytes, rhi::BufferUsage::Storage, rhi::MemoryDomain::Upload, "player water rows", rhi::ResourceState::ShaderRead}, error))) return false;
    } else if (!(slot.boundVolumeView == frame.volumeView)) {
        // RTP volume view can be lazily created or recreated after FinishPass already bound rcDummyView_.
        device_->before_reuse();
        for (auto& g : slot.groups) if (g) { (void)device_->destroy_bind_group(g, &ignored); g = {}; }
    }
    slot.boundVolumeView = frame.volumeView;
    if (bytes > 0U && !device_->write_buffer(slot.rows, 0U, std::as_bytes(std::span(rows_)), error)) return false;

    using rhi::ResourceState;
    const rhi::CommandListHandle commands = device_->begin_commands(rhi::QueueKind::Graphics, "player finish", error);
    if (!commands) return false;
    const auto draw = [&](std::size_t to, rhi::GraphicsPipelineHandle pipeline, rhi::BindGroupHandle group) {
        rhi::RenderPassDesc pass;
        pass.debugName = "player finish";
        pass.colors.push_back({textures_[to], true, 0.0F, 0.0F, 0.0F, 1.0F});
        return device_->transition_texture(commands, textures_[to], ResourceState::ShaderRead, ResourceState::RenderTarget, error) &&
               device_->begin_render_pass(commands, pass, error) && device_->bind_graphics_pipeline(commands, pipeline, error) &&
               device_->bind_graphics_bind_group(commands, 0U, group, error) &&
               device_->set_viewport(commands, {0.0F, 0.0F, static_cast<float>(width_), static_cast<float>(height_), 0.0F, 1.0F}, error) &&
               device_->set_scissor(commands, {0, 0, width_, height_}, error) &&
               device_->bind_index_buffer(commands, frame.triangleIndices, 0U, rhi::IndexFormat::Uint32, error) &&
               device_->draw_indexed(commands, 3U, 1U, 0U, 0, 0U, error) && device_->end_render_pass(commands, error) &&
               device_->transition_texture(commands, textures_[to], ResourceState::RenderTarget, ResourceState::ShaderRead, error);
    };
    // `reads`: the picture a step starts from; `other`: the particle volume, or the picture that bloom is added to
    const auto step = [&](std::size_t number, std::size_t reads, std::size_t to, rhi::TextureViewHandle other, bool volume) {
        c.viewport = {static_cast<float>(width_), static_cast<float>(height_), static_cast<float>(number), volume ? 1.0F : 0.0F};
        const std::size_t at = (number - 1U) * kConstantStride;
        if (!device_->write_buffer(slot.constants, at, std::as_bytes(std::span(&c, 1U)), error)) return false;
        rhi::BindGroupHandle& group = slot.groups[(number - 1U) * 2U + (number == 3U ? 1U - to : reads)];   // what is bound is fixed by these
        if (!group) {
            rhi::BindGroupDesc desc;
            desc.layout = layout_;
            desc.debugName = "player finish group";
            desc.entries = {{0U, slot.constants, {}, at, sizeof(FinishConstants), {}}, {1U, {}, views_[reads], 0U, 0U, frame.colorSampler},
                            {2U, {}, frame.depthView, 0U, 0U, frame.depthSampler}, {3U, {}, other, 0U, 0U, frame.colorSampler}, {4U, slot.rows, {}, 0U, slot.rowBytes, {}}};
            if (!(group = device_->create_bind_group(desc, error))) return false;
        }
        return draw(to, pipeline_, group);
    };
    result_ = 0U;
    const auto maps = [&](ResourceState from, ResourceState to) {
        for (const rhi::TextureHandle map : frame.shadowMaps) if (map && !device_->transition_texture(commands, map, from, to, error)) return false;
        return true;
    };
    if (!device_->transition_texture(commands, frame.hdr, ResourceState::RenderTarget, ResourceState::ShaderRead, error) ||
        !device_->transition_texture(commands, frame.depth, ResourceState::DepthWrite, ResourceState::ShaderRead, error) ||
        !maps(ResourceState::DepthWrite, ResourceState::ShaderRead) || !draw(0U, frame.compose, frame.composeGroup) || !maps(ResourceState::ShaderRead, ResourceState::DepthWrite)) return false;
    if (under) { if (!step(1U, 0U, 1U, frame.volumeView, frame.volume)) return false; result_ = 1U; }
    if (bloom) { if (!step(2U, result_, 2U, frame.volumeView, false) || !step(3U, 2U, 1U - result_, views_[result_], false)) return false; result_ = 1U - result_; }
    overlayDrawn_ = over;
    if (over && !step(4U, 0U, 3U, frame.volumeView, false)) return false;
    return device_->transition_texture(commands, frame.hdr, ResourceState::ShaderRead, ResourceState::RenderTarget, error) &&
           device_->transition_texture(commands, frame.depth, ResourceState::ShaderRead, ResourceState::DepthWrite, error) &&
           static_cast<bool>(device_->submit(commands, error));
}

} // namespace dve::player
