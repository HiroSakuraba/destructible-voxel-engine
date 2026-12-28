#include "screen_shadow_pass.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>

#include "dve/vegetation.hpp"
#include "player_shader_blobs.hpp"

namespace dve::player {
namespace {
constexpr std::size_t kMostBlobs = 128U;
std::uint64_t mix(std::uint64_t h, std::uint64_t v) noexcept { h ^= v + 0x9E3779B97F4A7C15ULL + (h << 6U) + (h >> 2U); return h * 0xFF51AFD7ED558CCDULL; }
std::uint64_t bits(float v) noexcept { return std::bit_cast<std::uint32_t>(v); }
Float3 placed(const std::array<float, 12>& m, Float3 p) noexcept { return {m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7], m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11]}; }
float largest_scale(const std::array<float, 12>& m) noexcept { float most = 0.0F; for (std::size_t c = 0; c < 3U; ++c) most = std::max(most, m[c] * m[c] + m[c + 4U] * m[c + 4U] + m[c + 8U] * m[c + 8U]); return std::sqrt(most); }
std::array<float, 12> rows_of(const std::array<float, 16>& columns) noexcept { std::array<float, 12> r{}; for (std::size_t i = 0; i < 3U; ++i) for (std::size_t j = 0; j < 4U; ++j) r[i * 4U + j] = columns[j * 4U + i]; return r; }
std::array<float, 12> rows_of(const vegetation::PlantInstance& i) noexcept {
    const float x = i.qx, y = i.qy, z = i.qz, w = i.qw, s = i.scale;
    return {s * (1 - 2 * (y * y + z * z)), s * 2 * (x * y - z * w), s * 2 * (x * z + y * w), i.x, s * 2 * (x * y + z * w), s * (1 - 2 * (x * x + z * z)), s * 2 * (y * z - x * w), i.y, s * 2 * (x * z - y * w), s * 2 * (y * z + x * w), s * (1 - 2 * (x * x + y * y)), i.z};
}
float linear(std::uint8_t v) noexcept { const float s = static_cast<float>(v) / 255.0F; return s <= 0.04045F ? s / 12.92F : std::pow((s + 0.055F) / 1.055F, 2.4F); }
// Mean linear colour of what is not cut out of an sRGB picture
Float3 mean_color(std::span<const std::uint8_t> rgba) noexcept {
    double r = 0, g = 0, b = 0, w = 0; const std::size_t texels = rgba.size() / 4U, step = std::max<std::size_t>(texels / 4096U, 1U) | 1U;
    for (std::size_t i = 0; i < texels; i += step) { const std::uint8_t* t = rgba.data() + 4U * i; const double a = t[3]; r += a * linear(t[0]); g += a * linear(t[1]); b += a * linear(t[2]); w += a; }
    return w > 0.0 ? Float3{static_cast<float>(r / w), static_cast<float>(g / w), static_cast<float>(b / w)} : Float3{0.5F, 0.5F, 0.5F};
}
Float3 mean_color(const vegetation::PlantMaterial& m) noexcept {
    if (!m.plain.color.empty()) return mean_color(m.plain.color);
    const vegetation::PlantMap& map = m.baseColor; if (map.empty()) return {1.0F, 1.0F, 1.0F};
    if (map.format == vegetation::PlantMapFormat::Rgba8Srgb) return mean_color(std::span(map.texels).first(std::min<std::size_t>(map.texels.size(), static_cast<std::size_t>(map.width) * map.height * 4U)));
    if (map.format != vegetation::PlantMapFormat::Bc3Srgb) return {0.5F, 0.5F, 0.5F};
    // The two end colours of each compressed block stand for it
    double r = 0, g = 0, b = 0, n = 0; const std::size_t blocks = static_cast<std::size_t>((map.width + 3U) / 4U) * ((map.height + 3U) / 4U), step = std::max<std::size_t>(blocks / 2048U, 1U) | 1U;
    for (std::size_t i = 0; i < blocks && 16U * i + 16U <= map.texels.size(); i += step) for (std::size_t e = 0; e < 2U; ++e) {
        const std::uint8_t* t = map.texels.data() + 16U * i + 8U + 2U * e; const unsigned c = t[0] | static_cast<unsigned>(t[1]) << 8U;
        r += linear(static_cast<std::uint8_t>((c >> 11U) * 255U / 31U)); g += linear(static_cast<std::uint8_t>(((c >> 5U) & 63U) * 255U / 63U)); b += linear(static_cast<std::uint8_t>((c & 31U) * 255U / 31U)); n += 1.0;
    }
    return n > 0.0 ? Float3{static_cast<float>(r / n), static_cast<float>(g / n), static_cast<float>(b / n)} : Float3{0.5F, 0.5F, 0.5F};
}
} // namespace

bool ScreenShadowPass::wanted(const RenderEnvironment& e) noexcept {
    return e.shadowMode != ShadowMode::Off && !e.vision.heat() && (e.stencilShadows || e.rayTracedShadows || e.virtualShadows || e.bakedShadowMeters > 0.0F || e.fieldShadowMeters > 0.0F || e.blobShadows > 0.0F || e.planarShadows > 0.0F);
}

ScreenShadowPass::~ScreenShadowPass() {
    std::string ignored; if (next_.valid()) next_.wait(); release_targets();
    for (Slot& s : slots_) for (const rhi::BufferHandle b : {s.constants, s.cells, s.blobs}) if (b) (void)device_->destroy_buffer(b, &ignored);
    if (whiteView_) (void)device_->destroy_texture_view(whiteView_, &ignored);
    if (noDepthView_) (void)device_->destroy_texture_view(noDepthView_, &ignored);
    if (none_) (void)device_->destroy_buffer(none_, &ignored);
    if (noneSampler_) (void)device_->destroy_sampler(noneSampler_, &ignored);
    if (white_) (void)device_->destroy_texture(white_, &ignored);
    if (noDepth_) (void)device_->destroy_texture(noDepth_, &ignored);
    if (pipeline_) (void)device_->destroy_graphics_pipeline(pipeline_, &ignored);
    if (layout_) (void)device_->destroy_bind_group_layout(layout_, &ignored);
}

void ScreenShadowPass::release_targets() {
    std::string ignored;
    for (Slot& s : slots_) if (s.group) { (void)device_->destroy_bind_group(s.group, &ignored); s.group = {}; }
    if (view_) (void)device_->destroy_texture_view(view_, &ignored);
    if (texture_) (void)device_->destroy_texture(texture_, &ignored);
    view_ = {}; texture_ = {};
}

bool ScreenShadowPass::resize(std::uint32_t width, std::uint32_t height, std::string* error) {
    if (texture_ && width == width_ && height == height_) return true;
    if (texture_) device_->before_reuse();
    release_targets();
    rhi::TextureDesc desc; desc.format = rhi::TextureFormat::RGBA8Unorm; desc.width = width; desc.height = height;
    desc.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled; desc.initialState = rhi::ResourceState::ShaderRead; desc.debugName = "player screen shadows";
    texture_ = device_->create_texture(desc, error); if (!texture_) return false;
    view_ = device_->create_texture_view({texture_, 0U, 1U, 0U, 1U, "player screen shadow view"}, error); width_ = width; height_ = height;
    return static_cast<bool>(view_);
}

// Everything that can cast a shadow, as points on its surface. Plants and rocks go in as their own polygons, also when they are drawn as cubes.
ScreenShadowPass::Scene ScreenShadowPass::gather(const PlayerRenderView& view, const ScreenShadowFrame& frame, const render::DistanceFieldSettings& s) {
    Scene scene; ++frame_;
    const auto strew = [&](const void* what, std::uint64_t stamp, std::size_t triangles, float size, const auto& triangle, const auto& color) -> const Strewn& {
        auto [at, fresh] = strewn_.try_emplace(std::pair{what, mix(stamp, triangles)}); at->second.used = frame_;
        if (fresh) for (std::uint32_t l = 0; l < s.levels; ++l) {
            // Large ground is strewn more thinly than its cells: hills in the distance matter, not every pebble on them
            const float spacing = std::max(0.6F * s.cell(l), size / 700.0F);
            at->second.levels.push_back(std::make_shared<const std::vector<render::SurfacePoint>>(render::strew_surface(triangles, triangle, spacing, color)));
        }
        return at->second;
    };
    const float least = 2.0F * s.cellMeters;
    const auto add = [&](const Strewn& points, const std::array<float, 12>& m, Float3 lo, Float3 hi) {
        render::DistanceFieldItem item; item.toWorld = m; item.middle = placed(m, {0.5F * (lo.x + hi.x), 0.5F * (lo.y + hi.y), 0.5F * (lo.z + hi.z)});
        item.radius = 0.5F * largest_scale(m) * std::sqrt((hi.x - lo.x) * (hi.x - lo.x) + (hi.y - lo.y) * (hi.y - lo.y) + (hi.z - lo.z) * (hi.z - lo.z)); if (item.radius < least) return;
        for (std::size_t l = 0; l < points.levels.size(); ++l) item.points[l] = points.levels[l].get();
        scene.items.push_back(item); if (scene.held.empty() || scene.held.back() != points.levels.front()) for (const auto& p : points.levels) scene.held.push_back(p);
        scene.key = mix(scene.key, reinterpret_cast<std::uintptr_t>(points.levels.front().get())); for (const float v : m) scene.key = mix(scene.key, bits(v));
    };
    for (const auto& draw : frame.draws) {
        if (!draw.castsShadow || draw.asset == nullptr || draw.asset->vertices.empty() || draw.instanceCount != 1U) continue;
        const auto& a = *draw.asset; Float3 lo{1.0e30F, 1.0e30F, 1.0e30F}, hi{-1.0e30F, -1.0e30F, -1.0e30F};
        for (const auto& v : a.vertices) { lo = {std::min(lo.x, v.position.x), std::min(lo.y, v.position.y), std::min(lo.z, v.position.z)}; hi = {std::max(hi.x, v.position.x), std::max(hi.y, v.position.y), std::max(hi.z, v.position.z)}; }
        const float size = std::max({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z});
        add(strew(&a, a.contentHash != 0U ? polygon_geometry_key(a) : a.vertices.size(), a.indices.size() / 3U, size, [&](std::size_t t) { std::array<Float3, 3> c; for (std::size_t k = 0; k < 3U; ++k) c[k] = a.vertices[a.indices[3U * t + k]].position; return c; },
            [&, parts = std::vector<Float3>{}, thin = std::vector<bool>{}](std::size_t t) mutable {
                if (parts.empty()) for (const auto& sub : a.submeshes) {
                    const auto& m = a.materials[sub.materialIndex]; Float3 c{m.baseColor.x, m.baseColor.y, m.baseColor.z}; bool both = false;
                    if (sub.materialIndex < a.materialBindings.size()) {
                        const auto& binding = a.materialBindings[sub.materialIndex]; both = binding.doubleSided;
                        if (binding.baseColor.texture && *binding.baseColor.texture < a.textures.size() && a.textures[*binding.baseColor.texture].imageIndex < a.images.size()) { const Float3 mean = mean_color(a.images[a.textures[*binding.baseColor.texture].imageIndex].rgba8); c = {c.x * mean.x, c.y * mean.y, c.z * mean.z}; }
                    }
                    parts.push_back(c); thin.push_back(both);
                }
                std::size_t p = 0; while (p + 1U < a.submeshes.size() && !(3U * t >= a.submeshes[p].firstIndex && 3U * t < a.submeshes[p].firstIndex + a.submeshes[p].indexCount)) ++p;
                const auto& v = a.vertices[a.indices[3U * t]].color; return render::pack_surface_color({parts[p].x * v.x, parts[p].y * v.y, parts[p].z * v.z}, thin[p]);
            }), rows_of(draw.objectToWorld), lo, hi);
    }
    if (view.vegetation != nullptr) for (const auto& group : view.vegetation->groups) {
        if (!group.castsShadow || group.plant == nullptr || group.plant->levels.empty()) continue;
        const auto& plant = *group.plant; const float size = std::max({plant.maximum.x - plant.minimum.x, plant.maximum.y - plant.minimum.y, plant.maximum.z - plant.minimum.z});
        float scale = 0.0F; for (const auto& i : group.instances) scale = std::max(scale, i.scale); if (size * scale < least) continue;
        const auto& level = plant.levels[std::min<std::size_t>(1U, plant.levels.size() - 1U)]; // a coarser one has all that such cells can hold
        const Strewn& points = strew(&plant, level.vertices.size(), level.indices.size() / 3U, size, [&](std::size_t t) { std::array<Float3, 3> c; for (std::size_t k = 0; k < 3U; ++k) { const auto& v = level.vertices[level.indices[3U * t + k]]; c[k] = {v.x, v.y, v.z}; } return c; },
            [&, means = std::vector<Float3>{}](std::size_t t) mutable {
                if (means.empty()) for (const auto& m : plant.materials) means.push_back(mean_color(m));
                std::size_t d = 0; while (d + 1U < level.draws.size() && !(3U * t >= level.draws[d].firstIndex && 3U * t < level.draws[d].firstIndex + level.draws[d].indexCount)) ++d;
                const std::uint32_t c = level.vertices[level.indices[3U * t]].color; const auto own = [&](int k) { const float v = static_cast<float>((c >> (8 * k)) & 0xFFU) / 255.0F; return 2.0F * v * v; };
                const std::size_t m = d < level.draws.size() ? level.draws[d].material : 0U; const Float3 mean = m < means.size() ? means[m] : Float3{0.5F, 0.5F, 0.5F};
                return render::pack_surface_color({mean.x * own(0), mean.y * own(1), mean.z * own(2)}, m < plant.materials.size() && plant.materials[m].leaf);
            });
        for (const auto& i : group.instances) add(points, rows_of(i), plant.minimum, plant.maximum);
    }
    std::erase_if(strewn_, [&](const auto& s_) { return s_.second.used + 120U < frame_; });
    return scene;
}

// Grids are worked out beside the game while it runs; the old ones serve until the new ones are ready. Stills wait for them.
void ScreenShadowPass::update_field(const PlayerRenderView& view, const ScreenShadowFrame& frame) {
    render::DistanceFieldSettings s; s.cellMeters = view.environment.fieldCellMeters; s.surface = view.environment.lightProbeMeters > 0.0F;
    if (!(s == settings_)) { strewn_.clear(); settings_ = s; fieldKey_ = 0U; }
    if (next_.valid() && next_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) { field_ = std::make_shared<const render::DistanceField>(next_.get()); fieldKey_ = nextKey_; ++revision_; }
    if (next_.valid() && !view.averageFrames) return;
    Scene scene = gather(view, frame, s); items_ = scene.items.size();
    std::uint64_t key = mix(scene.key, scene.items.size()); for (const auto& l : render::place_distance_field(s, frame.cameraPosition)) key = mix(mix(mix(mix(key, bits(l.origin.x)), bits(l.origin.y)), bits(l.origin.z)), bits(l.cell));
    if (key == fieldKey_ && field_) return;
    auto work = [scene = std::move(scene), s, focus = frame.cameraPosition] { return render::build_distance_field(scene.items, s, focus); };
    if (!field_ || view.averageFrames) { if (next_.valid()) next_.wait(), next_ = {}; field_ = std::make_shared<const render::DistanceField>(work()); fieldKey_ = key; ++revision_; return; }
    nextKey_ = key; next_ = std::async(std::launch::async, std::move(work));
}

// A spot under each thing that is neither tiny nor the ground itself
std::vector<std::array<float, 4>> ScreenShadowPass::gather_blobs(const PlayerRenderView& view, const ScreenShadowFrame& frame) {
    struct Blob { float away; std::array<float, 4> foot; float tall; }; std::vector<Blob> blobs;
    const auto add = [&](const std::array<float, 12>& m, Float3 lo, Float3 hi) {
        Float3 a{1.0e30F, 1.0e30F, 1.0e30F}, b{-1.0e30F, -1.0e30F, -1.0e30F};
        for (int c = 0; c < 8; ++c) { const Float3 p = placed(m, {(c & 1) != 0 ? hi.x : lo.x, (c & 2) != 0 ? hi.y : lo.y, (c & 4) != 0 ? hi.z : lo.z}); a = {std::min(a.x, p.x), std::min(a.y, p.y), std::min(a.z, p.z)}; b = {std::max(b.x, p.x), std::max(b.y, p.y), std::max(b.z, p.z)}; }
        const float wide = 0.5F * std::max(b.x - a.x, b.z - a.z), tall = b.y - a.y; if (wide < 0.03F || tall < 0.03F || wide > 12.0F * tall) return;
        const Float3 foot{0.5F * (a.x + b.x), a.y, 0.5F * (a.z + b.z)}; const float x = foot.x - frame.cameraPosition.x, y = foot.y - frame.cameraPosition.y, z = foot.z - frame.cameraPosition.z;
        blobs.push_back({std::sqrt(x * x + y * y + z * z) / wide, {foot.x, foot.y, foot.z, 1.6F * wide}, tall});
    };
    for (const auto& draw : frame.draws) if (draw.castsShadow && draw.asset != nullptr) add(rows_of(draw.objectToWorld), draw.asset->bounds.minimum, draw.asset->bounds.maximum);
    if (view.vegetation != nullptr) for (const auto& group : view.vegetation->groups) if (group.castsShadow && group.plant != nullptr) {
        const auto& plant = *group.plant; if (plant.levels.empty() || plant.levels.back().vertices.empty()) continue;
        const auto [foot, fresh] = feet_.try_emplace(&plant); const float tall = plant.maximum.y - plant.minimum.y;
        if (fresh) { // a tree stands on its trunk, not on its crown
            const float low = std::max(plant.minimum.y, 0.0F) + 0.15F * tall; float x0 = 1.0e30F, x1 = -1.0e30F, z0 = 1.0e30F, z1 = -1.0e30F;
            for (const auto& v : plant.levels.front().vertices) if (v.y <= low) { x0 = std::min(x0, v.x); x1 = std::max(x1, v.x); z0 = std::min(z0, v.z); z1 = std::max(z1, v.z); }
            foot->second = x1 >= x0 ? std::array<float, 3>{0.5F * (x0 + x1), 0.5F * (z0 + z1), 0.5F * std::max(x1 - x0, z1 - z0)} : std::array<float, 3>{0.0F, 0.0F, 0.05F * tall};
        }
        const auto& f = foot->second; const float wide = std::max(f[2], 0.02F * tall);
        for (const auto& i : group.instances) add(rows_of(i), {f[0] - wide, 0.0F, f[1] - wide}, {f[0] + wide, std::max(plant.maximum.y, 0.01F), f[1] + wide});
    }
    const std::size_t keep = std::min(blobs.size(), kMostBlobs); std::partial_sort(blobs.begin(), blobs.begin() + static_cast<std::ptrdiff_t>(keep), blobs.end(), [](const Blob& a, const Blob& b) { return a.away < b.away; }); // the largest on the screen
    std::vector<std::array<float, 4>> rows; for (std::size_t i = 0; i < keep; ++i) { rows.push_back(blobs[i].foot); rows.push_back({blobs[i].tall, 0.0F, 0.0F, 0.0F}); }
    if (feet_.size() > 4096U) feet_.clear();
    return rows;
}

bool ScreenShadowPass::record(const PlayerRenderView& view, const ScreenShadowFrame& frame, std::string* error) {
    const RenderEnvironment& e = view.environment; const auto bytes = [](std::span<const std::byte> from) { return std::vector<std::byte>(from.begin(), from.end()); };
    if (!pipeline_) {
        constexpr auto fragment = rhi::ShaderStage::Fragment; rhi::BindGroupLayoutDesc layout; layout.debugName = "player screen shadow layout";
        layout.bindings = {{0U, rhi::BindingType::SampledTexture, fragment}, {1U, rhi::BindingType::UniformBuffer, fragment}, {2U, rhi::BindingType::UniformBuffer, fragment}, {3U, rhi::BindingType::StorageBufferReadOnly, fragment},
                           {4U, rhi::BindingType::StorageBufferReadOnly, fragment}, {5U, rhi::BindingType::SampledTexture, fragment}, {6U, rhi::BindingType::SampledTexture, fragment},
                           {7U, rhi::BindingType::UniformBuffer, fragment}, {8U, rhi::BindingType::StorageBufferReadOnly, fragment}, {9U, rhi::BindingType::SampledTexture, fragment}, {10U, rhi::BindingType::SampledTexture, fragment},
                           {11U, rhi::BindingType::StorageBufferReadOnly, fragment}, {12U, rhi::BindingType::StorageBufferReadOnly, fragment}, {13U, rhi::BindingType::SampledTexture, fragment}};
        if (!layout_) layout_ = device_->create_bind_group_layout(layout, error);
        if (!layout_) return false;
        rhi::GraphicsPipelineDesc desc; desc.debugName = "player screen shadows"; desc.vertexBytecode = bytes(shader_blobs::player_present_vs()); desc.fragmentBytecode = bytes(shader_blobs::player_screen_shadow_ps());
        desc.bindGroupLayouts = {layout_}; desc.colorFormat = rhi::TextureFormat::RGBA8Unorm; desc.depthFormat = std::nullopt; desc.cullMode = rhi::CullMode::Disabled; desc.depthTest = false; desc.depthWrite = false;
        pipeline_ = device_->create_graphics_pipeline(desc, error); if (!pipeline_) return false;
        rhi::TextureDesc white; white.format = rhi::TextureFormat::RGBA8Unorm; white.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination; white.initialState = rhi::ResourceState::ShaderRead; white.debugName = "player screen shadows: nothing before";
        white_ = device_->create_texture(white, error); if (!white_) return false;
        const std::array<std::uint8_t, 4> one{255U, 255U, 255U, 255U}; if (!device_->write_texture(white_, 0U, 0U, std::as_bytes(std::span(one)), 4U, error)) return false;
        whiteView_ = device_->create_texture_view({white_, 0U, 1U, 0U, 1U, "player screen shadows: nothing before"}, error); if (!whiteView_) return false;
    }
    if (!none_) { // what stands for virtual shadow maps while there are none
        rhi::TextureDesc d; d.format = rhi::TextureFormat::D32Float; d.width = d.height = 1U; d.usage = rhi::TextureUsage::DepthStencil | rhi::TextureUsage::Sampled; d.initialState = rhi::ResourceState::ShaderRead; d.debugName = "no virtual shadows";
        if (!noDepth_ && !(noDepth_ = device_->create_texture(d, error))) return false;
        if (!noDepthView_ && !(noDepthView_ = device_->create_texture_view({noDepth_, 0U, 1U, 0U, 1U, "no virtual shadows"}, error))) return false;
        const std::vector<std::byte> zeros(512U); none_ = device_->create_buffer({zeros.size(), rhi::BufferUsage::Constant | rhi::BufferUsage::Storage, rhi::MemoryDomain::Upload, "no virtual shadows", rhi::ResourceState::ShaderRead}, error);
        if (!none_ || !device_->write_buffer(none_, 0U, zeros, error)) return false;
        rhi::SamplerDesc s; s.addressU = s.addressV = s.addressW = rhi::AddressMode::ClampToEdge; s.debugName = "no virtual shadows"; if (!(noneSampler_ = device_->create_sampler(s, error))) return false;
    }
    const bool field = e.fieldShadowMeters > 0.0F; if (field && !frame.fieldReady) update_field(view, frame);
    const auto blobs = e.blobShadows > 0.0F ? gather_blobs(view, frame) : std::vector<std::array<float, 4>>{};

    slot_ = (slot_ + 1U) % kFrames; Slot& slot = slots_[slot_]; std::string ignored;
    const auto room = [&](rhi::BufferHandle& buffer, std::size_t& has, std::size_t wants, const char* name) {
        if (buffer && has >= wants) return true;
        if (slot.group) { device_->before_reuse(); (void)device_->destroy_bind_group(slot.group, &ignored); slot.group = {}; }
        if (buffer) { device_->before_reuse(); (void)device_->destroy_buffer(buffer, &ignored); buffer = {}; }
        buffer = device_->create_buffer({wants, rhi::BufferUsage::Storage, rhi::MemoryDomain::Upload, name, rhi::ResourceState::ShaderRead}, error); has = buffer ? wants : 0U; slot.revision = 0U;
        return static_cast<bool>(buffer);
    };
    if (!slot.constants) { slot.constants = device_->create_buffer({sizeof(ScreenShadowConstants), rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload, "player screen shadow constants", rhi::ResourceState::ShaderRead}, error); if (!slot.constants) return false; }
    if (!room(slot.cells, slot.cellBytes, std::max<std::size_t>(field && field_ ? field_->distance.size() : 0U, 256U), "player distance field") || !room(slot.blobs, slot.blobBytes, kMostBlobs * 32U, "player shadow spots")) return false;
    const rhi::TextureViewHandle before = frame.before ? frame.before : whiteView_, planar = frame.planarView ? frame.planarView : whiteView_;
    const render::CascadedShadowAtlasResources* pool = frame.virtualMaps != nullptr ? &frame.virtualMaps->pool() : nullptr; const rhi::BufferHandle pages = pool ? frame.virtualMaps->constants() : none_;
    const rhi::TextureViewHandle still = pool ? pool->depthAtlasView : noDepthView_;
    const bool baked = frame.baked != nullptr && frame.baked->ready(); const rhi::BufferHandle bakedCells = baked ? frame.baked->cells() : none_;
    const rhi::TextureViewHandle exact = frame.exact ? frame.exact : whiteView_;
    if (slot.group && !(slot.exact == exact && slot.bakedCells == bakedCells && slot.before == before && slot.planar == planar && slot.depth == frame.depthView && slot.virtualStill == still && slot.virtualConstants == pages)) { device_->before_reuse(); (void)device_->destroy_bind_group(slot.group, &ignored); slot.group = {}; }
    if (!slot.group) {
        rhi::BindGroupDesc group; group.layout = layout_; group.debugName = "player screen shadow group";
        group.entries = {{0U, {}, frame.depthView, 0U, 0U, frame.sampler}, {1U, frame.screenConstants, {}, 0U, frame.screenConstantBytes, {}}, {2U, slot.constants, {}, 0U, sizeof(ScreenShadowConstants), {}}, {3U, slot.cells, {}, 0U, slot.cellBytes, {}},
                         {4U, slot.blobs, {}, 0U, slot.blobBytes, {}}, {5U, {}, before, 0U, 0U, frame.sampler}, {6U, {}, planar, 0U, 0U, frame.sampler},
                         {7U, pages, {}, 0U, sizeof(VirtualShadowConstants), {}}, {8U, pool ? frame.virtualMaps->table() : none_, {}, 0U, pool ? render::kVirtualShadowEntries * 4U : 256U, {}},
                         {9U, {}, still, 0U, 0U, pool ? pool->comparisonSampler : noneSampler_}, {10U, {}, pool ? pool->dynamicDepthAtlasView : noDepthView_, 0U, 0U, pool ? pool->comparisonSampler : noneSampler_},
                         {11U, bakedCells, {}, 0U, baked ? frame.baked->cell_bytes() : 256U, {}}, {12U, baked ? frame.baked->air() : none_, {}, 0U, baked ? frame.baked->air_bytes() : 256U, {}}, {13U, {}, exact, 0U, 0U, frame.sampler}};
        slot.group = device_->create_bind_group(group, error); if (!slot.group) return false;
        slot.before = before; slot.planar = planar; slot.depth = frame.depthView; slot.virtualStill = still; slot.virtualConstants = pages; slot.bakedCells = bakedCells; slot.exact = exact;
    }
    if (field && slot.revision != revision_ && field_) { if (!device_->write_buffer(slot.cells, 0U, std::as_bytes(std::span(field_->distance)), error)) return false; slot.revision = revision_; }
    if (!blobs.empty() && !device_->write_buffer(slot.blobs, 0U, std::as_bytes(std::span(blobs)), error)) return false;
    ScreenShadowConstants c;
    c.field = {field_ ? static_cast<float>(field_->size) : 0.0F, field && field_ ? static_cast<float>(field_->levels.size()) : 0.0F, field && field_ ? e.fieldShadowMeters : 0.0F, frame.before ? 1.0F : 0.0F};
    if (field_) for (std::size_t l = 0; l < std::min<std::size_t>(field_->levels.size(), 8U); ++l) c.fieldPlace[l] = {field_->levels[l].origin.x, field_->levels[l].origin.y, field_->levels[l].origin.z, field_->levels[l].cell};
    c.fieldSun = {frame.sun ? 1.0F : 0.0F, std::max(frame.sunSpread, 0.004F), frame.sunMapsEnd, 0.0F}; c.fieldLamps = {frame.lamp ? 1.0F : 0.0F, frame.blackLight ? 1.0F : 0.0F, frame.lampRadius, frame.blackRadius};
    c.blobs = {static_cast<float>(blobs.size() / 2U), std::clamp(e.blobShadows, 0.0F, 1.0F), 0.0F, 0.0F}; c.planar = {frame.planarView ? 1.0F : 0.0F, std::clamp(e.planarShadows, 0.0F, 1.0F), e.planarShadowHeight, 0.0F};
    // The materials weaken the sun's shadow by the strength dial themselves, for every way to shadow; doing it here too would let sun into the shade twice
    if (frame.exact) c.exact = {1.0F, 1.0F, 0.0F, 0.0F};
    if (baked) { const BakedShadowRows rows = frame.baked->rows(); c.baked = {rows.table[0], rows.table[1], std::clamp(e.bakedCorners, 0.0F, 1.0F), 1.0F}; c.bakedAirPlace = rows.airPlace; c.bakedAirStep = rows.airStep; c.bakedAirSize = rows.airSize; }
    if (!device_->write_buffer(slot.constants, 0U, std::as_bytes(std::span(&c, 1U)), error)) return false;

    using rhi::ResourceState; const rhi::CommandListHandle commands = device_->begin_commands(rhi::QueueKind::Graphics, "player screen shadows", error); if (!commands) return false;
    const auto reading = [&](bool begin) {
        const ResourceState from = begin ? ResourceState::DepthWrite : ResourceState::ShaderRead, to = begin ? ResourceState::ShaderRead : ResourceState::DepthWrite;
        return device_->transition_texture(commands, frame.depth, from, to, error) && (!frame.planar || device_->transition_texture(commands, frame.planar, from, to, error)) &&
               (pool == nullptr || (device_->transition_texture(commands, pool->depthAtlas, from, to, error) && device_->transition_texture(commands, pool->dynamicDepthAtlas, from, to, error)));
    };
    rhi::RenderPassDesc pass; pass.debugName = "player screen shadows"; pass.colors.push_back({texture_, true, 1.0F, 1.0F, 1.0F, 1.0F});
    return reading(true) && device_->transition_texture(commands, texture_, ResourceState::ShaderRead, ResourceState::RenderTarget, error) && device_->begin_render_pass(commands, pass, error) && device_->bind_graphics_pipeline(commands, pipeline_, error) &&
           device_->bind_graphics_bind_group(commands, 0U, slot.group, error) && device_->set_viewport(commands, {0.0F, 0.0F, static_cast<float>(width_), static_cast<float>(height_), 0.0F, 1.0F}, error) &&
           device_->set_scissor(commands, {0, 0, width_, height_}, error) && device_->bind_index_buffer(commands, frame.triangleIndices, 0U, rhi::IndexFormat::Uint32, error) && device_->draw_indexed(commands, 3U, 1U, 0U, 0, 0U, error) &&
           device_->end_render_pass(commands, error) && device_->transition_texture(commands, texture_, ResourceState::RenderTarget, ResourceState::ShaderRead, error) && reading(false) && static_cast<bool>(device_->submit(commands, error));
}

} // namespace dve::player
