#include "foliage_pass.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>

#include "player_shader_blobs.hpp"

namespace dve::player {
namespace {

using vegetation::PlantInstance;
using Row = std::array<float, 4>;
constexpr std::uint32_t kChosenFrames = 3U;   // frames that may still be drawn while the next is written
constexpr float kDripDistance = 14.0F;
constexpr float kCaveDripDistance = 24.0F;   // of drops in caves, which fall where nothing else moves
constexpr std::uint32_t kDroplets = 10U;     // that fly up where one lands
// What the corners of a drip carry: x phase, y light, z size, w seconds between two drops as a power of two; then the number of
// the droplet (0 the drop itself), 1 in water and 2 out of sight, how much it splashes, a chance of its own
struct DripCode { std::uint32_t trait{}, shade{}; };
std::uint32_t drip_byte(float v) { return static_cast<std::uint32_t>(std::clamp(v, 0.0F, 1.0F) * 255.0F + 0.5F); }
DripCode drip_code(const vegetation::PlantDrip& d, std::uint32_t chance) {
    return {chance >> 24U | drip_byte(d.light) << 8U | drip_byte(d.size / 4.0F) << 16U | drip_byte((std::log2(std::max(d.period, 0.25F)) + 2.0F) / 12.0F) << 24U, (d.pool ? 256U : 0U) | (d.hidden ? 512U : 0U) | drip_byte(d.splash * 0.5F) << 16U | (chance >> 16U & 255U) << 24U};
}
constexpr float kPicturePixels = 72.0F, kSmallestPixels = 1.6F, kFade = 1.15F;

struct FrameConstants { Row view, wind, light; };
struct LevelConstants { Row range, picture, season, colors, leaf, heat, glowBody, glowShort, glowSeam, glowSpot; };
struct MaterialConstants { Row material, surface; };

rhi::TextureFormat format_of(vegetation::PlantMapFormat f) noexcept {
    switch (f) {
    case vegetation::PlantMapFormat::Rgba8Srgb: return rhi::TextureFormat::RGBA8Srgb;
    case vegetation::PlantMapFormat::Bc3Srgb: return rhi::TextureFormat::BC3RGBASrgb;
    case vegetation::PlantMapFormat::Bc3: return rhi::TextureFormat::BC3RGBAUnorm;
    case vegetation::PlantMapFormat::Bc5: return rhi::TextureFormat::BC5RGUnorm;
    default: return rhi::TextureFormat::RGBA8Unorm;
    }
}

} // namespace

float drawn_size(const vegetation::PlantAsset& plant) noexcept { return std::max({plant.heightMeters, 2.0F * plant.picture.halfWidth, 0.01F}); }
std::vector<DrawnLevel> drawn_levels(const vegetation::PlantAsset& plant, bool film, float detail) {
    std::vector<DrawnLevel> levels; const float near = std::max(detail, 0.05F), pictures = plant.picture.color.empty() ? kSmallestPixels : kPicturePixels * (film ? 0.55F : 1.0F) * near; float largest = 1.0e9F;
    for (std::size_t l = 0; l < plant.levels.size(); ++l) {
        const bool last = l + 1U == plant.levels.size(); const float smallest = last ? pictures : std::max(plant.levels[l].minimumPixels / near, pictures * 1.3F);
        if (!last && smallest * kFade >= largest) continue;  // this level would never be seen alone
        levels.push_back({l, smallest}); largest = smallest;
    }
    return levels;
}

FoliagePass::~FoliagePass() {
    device_->before_reuse();
    drop_field(); drop_pipelines();
    std::string ignored;
    if (frameConstants_) (void)device_->destroy_buffer(frameConstants_, &ignored);
    if (sampler_) (void)device_->destroy_sampler(sampler_, &ignored);
    if (clampSampler_) (void)device_->destroy_sampler(clampSampler_, &ignored);
    if (plantLayout_) (void)device_->destroy_bind_group_layout(plantLayout_, &ignored);
    if (materialLayout_) (void)device_->destroy_bind_group_layout(materialLayout_, &ignored);
}

void FoliagePass::drop_pipelines() noexcept {
    std::string ignored;
    for (auto* p : {&depthPipeline_, &mainPipeline_, &shadowPipeline_, &dropPipeline_}) { if (*p) (void)device_->destroy_graphics_pipeline(*p, &ignored); *p = {}; }
    for (Plant& plant : plants_) for (Material& m : plant.materials) { if (m.group) (void)device_->destroy_bind_group(m.group, &ignored); m.group = {}; }
    builtFrameLayout_ = {};
}

void FoliagePass::drop_field() noexcept {
    std::string ignored;
    for (Plant& plant : plants_) {
        for (Level& level : plant.levels) {
            for (auto g : level.groups) if (g) (void)device_->destroy_bind_group(g, &ignored);
            for (auto b : {level.vertices, level.indices, level.constants}) if (b) (void)device_->destroy_buffer(b, &ignored);
        }
        for (Material& m : plant.materials) {
            if (m.group) (void)device_->destroy_bind_group(m.group, &ignored);
            if (m.constants) (void)device_->destroy_buffer(m.constants, &ignored);
            for (Map& map : m.maps) { if (map.view) (void)device_->destroy_texture_view(map.view, &ignored); if (map.texture) (void)device_->destroy_texture(map.texture, &ignored); }
        }
    }
    plants_.clear();
    for (auto* b : {&instances_, &chosenBuffer_}) { if (*b) (void)device_->destroy_buffer(*b, &ignored); *b = {}; }
    chosenCapacity_ = 0U; field_ = nullptr;
}

rhi::BufferHandle FoliagePass::make_buffer(std::span<const std::byte> bytes, rhi::BufferUsage usage, const char* name, std::string* error) {
    const bool constant = rhi::has_usage(usage, rhi::BufferUsage::Constant);
    const auto buffer = device_->create_buffer({bytes.size(), usage | rhi::BufferUsage::CopyDestination,
        constant ? rhi::MemoryDomain::Upload : rhi::MemoryDomain::DeviceLocal, name, rhi::ResourceState::ShaderRead}, error);
    return buffer && device_->write_buffer(buffer, 0U, bytes, error) ? buffer : rhi::BufferHandle{};
}

bool FoliagePass::make_map(const vegetation::PlantMap* map, std::array<std::uint8_t, 4> plain, Map& out, std::string* error) {
    rhi::TextureDesc desc;
    desc.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination;
    desc.initialState = rhi::ResourceState::ShaderRead; desc.debugName = "plant map";
    const bool real = map != nullptr && !map->empty();
    if (real) { desc.format = format_of(map->format); desc.width = map->width; desc.height = map->height; desc.mipLevels = std::max(map->levels, 1U); }
    out.texture = device_->create_texture(desc, error);
    if (!out.texture) return false;
    if (!real) { if (!device_->write_texture(out.texture, 0U, 0U, std::as_bytes(std::span(plain)), 4U, error)) return false; }
    else {
        std::size_t at = 0U; std::uint32_t w = map->width, h = map->height;
        for (std::uint32_t mip = 0; mip < desc.mipLevels; ++mip, w = std::max(w / 2U, 1U), h = std::max(h / 2U, 1U)) {
            const std::size_t row = rhi::texture_row_bytes(desc.format, w), bytes = row * rhi::texture_rows(desc.format, h);
            if (at + bytes > map->texels.size()) { if (error) *error = "a plant map is shorter than its levels"; return false; }
            if (!device_->write_texture(out.texture, mip, 0U, std::as_bytes(std::span(map->texels).subspan(at, bytes)), row, error)) return false;
            at += bytes;
        }
    }
    out.view = device_->create_texture_view({out.texture, 0U, desc.mipLevels, 0U, 1U, "plant map view"}, error);
    return static_cast<bool>(out.view);
}

bool FoliagePass::upload(const vegetation::VegetationField& field, std::string* error) {
    device_->before_reuse();
    drop_field();
    const auto wanted = rhi::BufferUsage::Storage;
    std::vector<PlantInstance> all;
    const bool film = field.quality == vegetation::PlantQuality::Film;
    for (const auto& group : field.groups) {
        Plant& plant = plants_.emplace_back();
        const vegetation::PlantAsset& asset = *group.plant;
        plant.firstInstance = static_cast<std::uint32_t>(all.size());
        all.insert(all.end(), group.instances.begin(), group.instances.end());
        plant.size = drawn_size(asset);
        plant.reach = std::sqrt(asset.heightMeters * asset.heightMeters + asset.picture.halfWidth * asset.picture.halfWidth);
        for (const auto& cell : group.cells) {
            std::array<float, 2> scales{1.0e9F, 0.0F};
            for (std::uint32_t i = 0; i < cell.count; ++i) { const float s = group.instances[cell.first + i].scale; scales = {std::min(scales[0], s), std::max(scales[1], s)}; }
            plant.cellScales.push_back(scales);
        }
        for (const auto& from : asset.materials) {
            Material& m = plant.materials.emplace_back();
            const bool maps = !from.baseColor.empty();
            if (!make_map(&from.baseColor, {255U, 255U, 255U, 255U}, m.maps[0], error) || !make_map(&from.normal, {128U, 128U, 255U, 255U}, m.maps[1], error) ||
                !make_map(&from.mask, {static_cast<std::uint8_t>(from.roughness * 255.0F), 255U, 0U, 128U}, m.maps[2], error) || !make_map(&from.scatter, {255U, 255U, 255U, 255U}, m.maps[3], error)) return false;
            const MaterialConstants c{{from.leaf ? 1.0F : from.gathered ? -1.0F : 0.0F, from.roughness, maps ? 1.0F : 0.0F, from.scatter.empty() ? -from.thin : 1.0F}, {from.wax, from.leaf ? from.translucence : from.soak + (from.skin ? 2.0F : 0.0F), from.leaf ? (from.ages ? 1.0F : 0.0F) : from.skin && !from.scatter.empty() ? from.depth : from.relief, from.metal ? -1.0F : from.fuzz}};
            if (!(m.constants = make_buffer(std::as_bytes(std::span(&c, 1U)), rhi::BufferUsage::Constant, "plant material", error))) return false;
        }
        // The far pictures are one more material and one more level
        const auto pictureMaterial = static_cast<std::uint32_t>(plant.materials.size());
        if (!asset.picture.color.empty()) {
            Material& m = plant.materials.emplace_back();
            float wax = 0.0F, light = 0.0F, leaves = 0.0F;
            for (const auto& from : asset.materials) if (from.leaf) { wax += from.wax; light += from.translucence; leaves += 1.0F; }
            if (!make_map(&asset.picture.color, {}, m.maps[0], error) || !make_map(&asset.picture.normal, {}, m.maps[1], error) ||
                !make_map(nullptr, {200U, 255U, 0U, 128U}, m.maps[2], error) || !make_map(&asset.picture.scatter, {}, m.maps[3], error)) return false;
            const MaterialConstants c{{1.0F, 0.8F, 1.0F, 1.0F}, {leaves > 0.0F ? wax / leaves : 0.0F, leaves > 0.0F ? light / leaves : 1.0F, 1.0F, 0.0F}};
            if (!(m.constants = make_buffer(std::as_bytes(std::span(&c, 1U)), rhi::BufferUsage::Constant, "plant picture material", error))) return false;
        }
        float largest = 1.0e9F;
        for (const auto [l, smallest] : drawn_levels(asset, film, field.detail)) {
            const auto& from = asset.levels[l];
            Level& level = plant.levels.emplace_back();
            level.largest = largest; level.smallest = smallest; largest = smallest;
            level.draws = from.draws; level.triangles = static_cast<std::uint32_t>(from.indices.size() / 3U);
            level.vertexBytes = from.vertices.size() * sizeof(vegetation::PlantVertex);
            if (!(level.vertices = make_buffer(std::as_bytes(std::span(from.vertices)), wanted, "plant vertices", error)) ||
                !(level.indices = make_buffer(std::as_bytes(std::span(from.indices)), rhi::BufferUsage::Index, "plant indices", error))) return false;
        }
        if (!asset.picture.color.empty()) {
            Level& level = plant.levels.emplace_back();
            plant.pictured = true; level.largest = largest; level.smallest = kSmallestPixels; level.triangles = 2U; level.draws = {{0U, 6U, pictureMaterial}};
            const std::array<vegetation::PlantVertex, 4> corners{}; const std::array<std::uint32_t, 6> indices{0U, 1U, 2U, 0U, 2U, 3U};
            level.vertexBytes = sizeof(corners);
            if (!(level.vertices = make_buffer(std::as_bytes(std::span(corners)), wanted, "plant picture vertices", error)) ||
                !(level.indices = make_buffer(std::as_bytes(std::span(indices)), rhi::BufferUsage::Index, "plant picture indices", error))) return false;
        }
        const std::size_t looks = plant.levels.size();
        if (!asset.tips.empty() || !asset.drips.empty()) {
            // Four corners for every tip; what they carry is read by ExpandDrop in common/foliage.hlsli
            std::vector<vegetation::PlantVertex> corners; std::vector<std::uint32_t> indices;
            float wax = 0.3F; for (const auto& m : asset.materials) if (m.leaf) wax = m.wax;
            std::uint32_t code = 12345U;
            for (const Float3& tip : asset.tips) {
                const auto next = [&] { code = code * 1664525U + 1013904223U; return code >> 24U; };
                const std::uint32_t trait = next() | static_cast<std::uint32_t>(wax * 255.0F) << 8U | next() << 16U | next() << 24U;
                const float up = std::clamp((tip.y - asset.minimum.y) / std::max(asset.heightMeters, 0.001F), 0.0F, 1.0F);
                const auto first = static_cast<std::uint32_t>(corners.size());
                for (std::uint32_t k = 0; k < 4U; ++k) corners.push_back({tip.x, tip.y, tip.z, 0U, k == 1U || k == 2U ? 1.0F : 0.0F, k >= 2U ? 1.0F : 0.0F, trait, static_cast<std::uint32_t>(up * up * 255.0F) << 16U});
                indices.insert(indices.end(), {first, first + 1U, first + 2U, first, first + 2U, first + 3U});
            }
            for (const vegetation::PlantDrip& drip : asset.drips) { // a drop, then the droplets that fly up where it lands: ExpandDrip
                const DripCode own = drip_code(drip, code); code = code * 1664525U + 1013904223U;
                for (std::uint32_t piece = 0; piece < (drip.splash > 0.0F ? 1U + kDroplets : 1U); ++piece) {
                    const auto first = static_cast<std::uint32_t>(corners.size());
                    for (std::uint32_t k = 0; k < 4U; ++k) corners.push_back({drip.tip.x, drip.tip.y, drip.tip.z, std::bit_cast<std::uint32_t>(std::max(drip.tip.y - drip.land, 0.01F)), k == 1U || k == 2U ? 1.0F : 0.0F, k >= 2U ? 1.0F : 0.0F, own.trait, own.shade | piece});
                    indices.insert(indices.end(), {first, first + 1U, first + 2U, first, first + 2U, first + 3U});
                }
            }
            plant.always = !asset.drips.empty();
            plant.drips = static_cast<std::int32_t>(looks);
            Level& level = plant.levels.emplace_back();
            level.triangles = static_cast<std::uint32_t>(indices.size() / 3U); level.draws = {{0U, static_cast<std::uint32_t>(indices.size()), 0U}};
            level.vertexBytes = corners.size() * sizeof(vegetation::PlantVertex);
            if (!(level.vertices = make_buffer(std::as_bytes(std::span(corners)), wanted, "plant drops", error)) ||
                !(level.indices = make_buffer(std::as_bytes(std::span(indices)), rhi::BufferUsage::Index, "plant drop indices", error))) return false;
        }
        for (std::size_t l = 0; l < plant.levels.size(); ++l) {
            Level& level = plant.levels[l];
            const bool drips = l == looks, picture = !drips && !asset.picture.color.empty() && l + 1U == looks;
            const auto lit = [&](Float3 v, float w) { const float k = group.glow.strength; return Row{v.x * k, v.y * k, v.z * k, w}; };
            const LevelConstants c{{level.smallest, level.largest, plant.size, group.drawDistance},
                                   {asset.picture.halfWidth, asset.picture.bottom, asset.picture.top, drips ? -1.0F : picture ? static_cast<float>(asset.picture.views) : 0.0F},
                                   {asset.autumn.season, asset.autumn.spread, asset.autumn.wear, asset.autumn.curl}, {asset.autumn.yellow, asset.autumn.orange, asset.autumn.red, asset.autumn.purple},
                                   {asset.autumn.tiles, asset.autumn.brown, asset.autumn.sized ? 1.0F : 0.0F, asset.autumn.shed},
                                   {group.heatCelsius, group.emissivity, group.infrared, (asset.drips.empty() && asset.damp <= 0.35F) || asset.autumn.tiles < 0.0F ? 0.0F : 1.0F},
                                   lit(group.glow.color, group.glow.afterSeconds), lit(group.glow.shortColor, group.glow.paleOnly ? 1.0F : 0.0F), lit(group.glow.seam, group.glow.patchMeters), lit(group.glow.spot, group.glow.share)};
            if (!(level.constants = make_buffer(std::as_bytes(std::span(&c, 1U)), rhi::BufferUsage::Constant, "plant level", error))) return false;
        }
    }
    if (all.empty()) all.resize(1U);
    instanceBytes_ = all.size() * sizeof(PlantInstance);
    if (!(instances_ = make_buffer(std::as_bytes(std::span(all)), wanted, "plant copies", error))) return false;
    field_ = &field; revision_ = field.revision;
    return true;
}

bool FoliagePass::make_level_groups(std::string* error) {
    std::string ignored;
    for (Plant& plant : plants_) for (Level& level : plant.levels) for (std::size_t k = 0; k < 2U; ++k) {
        if (level.groups[k]) { if (k == 0U) continue; (void)device_->destroy_bind_group(level.groups[k], &ignored); }
        rhi::BindGroupDesc desc; desc.layout = plantLayout_; desc.debugName = "plant level group";
        desc.entries = {{4U, level.vertices, {}, 0U, level.vertexBytes, {}},
                        {5U, k == 0U ? instances_ : chosenBuffer_, {}, 0U, k == 0U ? instanceBytes_ : chosenCapacity_ * sizeof(PlantInstance), {}},
                        {6U, frameConstants_, {}, 0U, sizeof(FrameConstants), {}}, {7U, level.constants, {}, 0U, sizeof(LevelConstants), {}}};
        if (!(level.groups[k] = device_->create_bind_group(desc, error))) return false;
    }
    return true;
}

bool FoliagePass::make_pipelines(const render::LiveEnvironmentRendererResources& live, const render::EnvironmentLightingGpuResources& lighting,
                                 const render::CascadedShadowAtlasResources& atlas, std::string* error) {
    using rhi::BindingType; using rhi::ShaderStage;
    if (!plantLayout_) {
        rhi::SamplerDesc s; s.anisotropy = device_->capabilities().maxSamplerAnisotropy > 1.0F;
        s.maximumAnisotropy = std::min(8.0F, device_->capabilities().maxSamplerAnisotropy); s.debugName = "plant sampler";
        if (!(sampler_ = device_->create_sampler(s, error))) return false;
        const auto both = ShaderStage::Vertex | ShaderStage::Fragment;
        if (!(plantLayout_ = device_->create_bind_group_layout({{{4U, BindingType::StorageBufferReadOnly, ShaderStage::Vertex}, {5U, BindingType::StorageBufferReadOnly, ShaderStage::Vertex},
                {6U, BindingType::UniformBuffer, both}, {7U, BindingType::UniformBuffer, both}}, "plant level layout"}, error)) ||
            !(materialLayout_ = device_->create_bind_group_layout({{{11U, BindingType::SampledTexture, ShaderStage::Fragment}, {12U, BindingType::SampledTexture, ShaderStage::Fragment},
                {20U, BindingType::SampledTexture, ShaderStage::Fragment}, {21U, BindingType::SampledTexture, ShaderStage::Fragment}, {22U, BindingType::SampledTexture, ShaderStage::Fragment},
                {23U, BindingType::SampledTexture, ShaderStage::Fragment}, {24U, BindingType::UniformBuffer, ShaderStage::Fragment}}, "plant material layout"}, error)) ||
            !(frameConstants_ = device_->create_buffer({sizeof(FrameConstants), rhi::BufferUsage::Constant | rhi::BufferUsage::CopyDestination, rhi::MemoryDomain::Upload, "plant frame", rhi::ResourceState::ShaderRead}, error))) return false;
    }
    const bool fresh = !(builtFrameLayout_ == live.frameLayout && builtLightingLayout_ == lighting.bindGroupLayout && builtAtlas_ == atlas.depthAtlasView && mainPipeline_);
    if (fresh) {
        device_->before_reuse(); drop_pipelines();
        const auto make = [&](const char* name, std::span<const std::byte> vs, std::span<const std::byte> ps, rhi::BindGroupLayoutHandle middle, bool color, bool drops = false) {
            rhi::GraphicsPipelineDesc d; d.debugName = name;
            d.vertexBytecode.assign(vs.begin(), vs.end()); d.fragmentBytecode.assign(ps.begin(), ps.end());
            d.bindGroupLayouts = {live.frameLayout, plantLayout_, middle, materialLayout_};
            if (color) d.colorFormat = rhi::TextureFormat::RGBA16Float; else d.colorFormat = std::nullopt;
            d.cullMode = rhi::CullMode::Disabled; d.depthWrite = !color || drops; d.depthCompare = color && !drops ? rhi::CompareOp::Equal : rhi::CompareOp::LessEqual;
            return device_->create_graphics_pipeline(d, error);
        };
        if (!(depthPipeline_ = make("plant depth", shader_blobs::player_foliage_vs(), shader_blobs::player_foliage_depth_ps(), lighting.bindGroupLayout, false)) ||
            !(mainPipeline_ = make("plant colour", shader_blobs::player_foliage_vs(), shader_blobs::player_foliage_ps(), lighting.bindGroupLayout, true)) ||
            !(dropPipeline_ = make("water drops", shader_blobs::player_foliage_vs(), shader_blobs::player_foliage_ps(), lighting.bindGroupLayout, true, true)) ||
            !(shadowPipeline_ = make("plant shadow", shader_blobs::player_foliage_shadow_vs(), shader_blobs::player_foliage_depth_ps(), live.cascadeLayout, false))) return false;
        builtFrameLayout_ = live.frameLayout; builtLightingLayout_ = lighting.bindGroupLayout; builtAtlas_ = atlas.depthAtlasView;
    }
    for (Plant& plant : plants_) for (Material& m : plant.materials) {
        if (m.group) continue;
        rhi::BindGroupDesc g; g.layout = materialLayout_; g.debugName = "plant material group";
        g.entries = {{11U, {}, atlas.depthAtlasView, 0U, 0U, atlas.comparisonSampler}, {12U, {}, atlas.dynamicDepthAtlasView, 0U, 0U, atlas.comparisonSampler},
                     {20U, {}, m.maps[0].view, 0U, 0U, sampler_}, {21U, {}, m.maps[1].view, 0U, 0U, sampler_}, {22U, {}, m.maps[2].view, 0U, 0U, sampler_},
                     {23U, {}, m.maps[3].view, 0U, 0U, sampler_}, {24U, m.constants, {}, 0U, sizeof(MaterialConstants), {}}};
        if (!(m.group = device_->create_bind_group(g, error))) return false;
    }
    return true;
}

void FoliagePass::select(const vegetation::VegetationField& field, const FoliageView& view, const render::CascadedShadowPlan* plan) {
    cameraDraws_.clear(); chosen_.clear();
    for (auto& d : shadowDraws_) d.clear();
    // Planes of the view: left, right, top, bottom, near; inside is positive
    std::array<Row, 5> planes{};
    const auto& m = view.viewProjection;
    const auto row = [&](std::size_t r) { return Row{m[r], m[4U + r], m[8U + r], m[12U + r]}; };
    const Row x = row(0U), y = row(1U), z = row(2U), w = row(3U);
    for (std::size_t i = 0; i < 4U; ++i) { planes[0][i] = w[i] + x[i]; planes[1][i] = w[i] - x[i]; planes[2][i] = w[i] + y[i]; planes[3][i] = w[i] - y[i]; planes[4][i] = z[i]; }
    for (Row& p : planes) { const float l = std::max(std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]), 1.0e-12F); for (float& v : p) v /= l; }

    for (std::uint32_t p = 0; p < plants_.size(); ++p) {
        const Plant& plant = plants_[p]; const auto& group = field.groups[p];
        const float measure = view.pixelsPerMeter * plant.size;
        const auto looks = static_cast<std::uint32_t>(plant.drips >= 0 ? static_cast<std::size_t>(plant.drips) : plant.levels.size());
        const bool dripping = plant.drips >= 0 && (plant.always || std::max(field.rain, view.rain) > 0.0F || std::max(field.wetness, view.wetness) > 0.15F);
        const auto seen = [&](const Level& l, float pixels) { return pixels >= l.smallest && pixels < l.largest * kFade; };
        for (std::size_t c = 0; c < group.cells.size(); ++c) {
            const auto& cell = group.cells[c];
            bool outside = false;
            for (const Row& q : planes) {
                const float far = q[0] * (q[0] > 0.0F ? cell.maximum.x : cell.minimum.x) + q[1] * (q[1] > 0.0F ? cell.maximum.y : cell.minimum.y) + q[2] * (q[2] > 0.0F ? cell.maximum.z : cell.minimum.z) + q[3];
                if (far < 0.0F) { outside = true; break; }
            }
            if (outside) continue;
            const auto gap = [](float v, float a, float b) { return std::max({a - v, v - b, 0.0F}); };
            const auto span = [](float v, float a, float b) { return std::max(std::abs(v - a), std::abs(v - b)); };
            const Float3 e = view.position;
            const float gx = gap(e.x, cell.minimum.x, cell.maximum.x), gy = gap(e.y, cell.minimum.y, cell.maximum.y), gz = gap(e.z, cell.minimum.z, cell.maximum.z);
            const float sx = span(e.x, cell.minimum.x, cell.maximum.x), sy = span(e.y, cell.minimum.y, cell.maximum.y), sz = span(e.z, cell.minimum.z, cell.maximum.z);
            const float nearest = std::sqrt(gx * gx + gy * gy + gz * gz), farthest = std::sqrt(sx * sx + sy * sy + sz * sz);
            if (nearest > group.drawDistance) continue;
            const float most = measure * plant.cellScales[c][1] / std::max(nearest, 0.01F), least = measure * plant.cellScales[c][0] / std::max(farthest, 0.01F);
            std::uint32_t only = ~0U, levels = 0U;
            for (std::uint32_t l = 0; l < looks; ++l) if (most >= plant.levels[l].smallest && least < plant.levels[l].largest * kFade) { only = l; ++levels; }
            if (levels == 0U) continue;
            const std::uint32_t first = plant.firstInstance + cell.first;
            if (dripping && nearest < (plant.always ? kCaveDripDistance : kDripDistance)) cameraDraws_.push_back({p, static_cast<std::uint32_t>(plant.drips), first, cell.count, false, nearest, true});
            // The whole square is at one level: its copies are drawn where they are stored
            if (levels == 1U && (nearest > 0.0F || cell.count < 8U)) {
                if (!cameraDraws_.empty()) if (Draw& last = cameraDraws_.back(); !last.chosen && last.plant == p && last.level == only && last.first + last.count == first) { last.count += cell.count; continue; }
                cameraDraws_.push_back({p, only, first, cell.count, false, nearest}); continue;
            }
            for (std::uint32_t l = 0; l < looks; ++l) {
                const Level& level = plant.levels[l];
                const auto start = static_cast<std::uint32_t>(chosen_.size());
                for (std::uint32_t i = 0; i < cell.count; ++i) {
                    const PlantInstance& copy = group.instances[cell.first + i];
                    const float dx = copy.x - e.x, dy = copy.y - e.y, dz = copy.z - e.z;
                    if (!seen(level, measure * copy.scale / std::max(std::sqrt(dx * dx + dy * dy + dz * dz), 0.01F))) continue;
                    const float r = plant.reach * copy.scale;
                    bool hidden = false;
                    for (const Row& q : planes) if (q[0] * copy.x + q[1] * copy.y + q[2] * copy.z + q[3] < -r) { hidden = true; break; }
                    if (!hidden) chosen_.push_back(copy);
                }
                if (const auto count = static_cast<std::uint32_t>(chosen_.size()) - start; count > 0U) cameraDraws_.push_back({p, l, start, count, true, nearest});
            }
        }
    }
    // Near plants first: they hide what is behind them
    std::stable_sort(cameraDraws_.begin(), cameraDraws_.end(), [](const Draw& a, const Draw& b) { return a.distance < b.distance; });

    if (plan != nullptr) select_shadows(field, *plan);
}

void FoliagePass::select_pages(const vegetation::VegetationField& field, const render::CascadedShadowPlan& pages) {
    if (!paging_) { std::swap(keptDraws_, shadowDraws_); paging_ = true; }
    for (auto& d : shadowDraws_) d.clear();
    select_shadows(field, pages);
}
void FoliagePass::end_pages() { if (paging_) std::swap(keptDraws_, shadowDraws_); paging_ = false; }

void FoliagePass::select_shadows(const vegetation::VegetationField& field, const render::CascadedShadowPlan& plan) {
    std::vector<std::uint32_t> finest(plants_.size(), ~0U);  // that the camera sees
    for (const Draw& d : cameraDraws_) finest[d.plant] = std::min(finest[d.plant], d.level);
    for (const auto& cascade : plan.cascades) {
        if (cascade.index >= shadowDraws_.size()) continue;
        auto& draws = shadowDraws_[cascade.index];
        const Float3 center = cascade.snappedCenter;
        for (std::uint32_t p = 0; p < plants_.size(); ++p) {
            const Plant& plant = plants_[p]; const auto& group = field.groups[p];
            if (!group.castsShadow) continue;
            // Shadows are softened, so a coarser level does
            const float pixels = (field.quality == vegetation::PlantQuality::Film || plan.keepOtherMaps ? 0.55F : 0.30F) * plant.size / std::max(cascade.texelSizeMeters, 1.0e-5F);
            if (pixels < 2.0F) continue;
            const auto looks = static_cast<std::uint32_t>(plant.drips >= 0 ? static_cast<std::size_t>(plant.drips) : plant.levels.size());
            if (looks == 0U) continue;
            std::uint32_t level = looks - 1U;
            for (std::uint32_t l = 0; l < looks; ++l) if (pixels >= plant.levels[l].smallest) { level = l; break; }
            // Larger cubes stand out in front of the small ones and would shade them in bands
            if (group.voxels != nullptr) level = std::min(level, finest[p]);
            // Another shape than the one that is seen stands out in front of it in places: near a lamp both are the same, and none is finer
            else if (finest[p] < looks) level = cascade.lampTangent > 0.0F ? finest[p] : std::max(level, finest[p]);
            // The far picture is a card through the middle: of a fruit on a table it would shade the half behind it
            if (plant.pictured && finest[p] + 1U < looks && level + 1U == looks && plant.size < 1.0F) level = looks - 2U;
            for (const auto& cell : group.cells) {
                const Float3 middle{0.5F * (cell.minimum.x + cell.maximum.x) - center.x, 0.5F * (cell.minimum.y + cell.maximum.y) - center.y, 0.5F * (cell.minimum.z + cell.maximum.z) - center.z};
                const Float3 half{0.5F * (cell.maximum.x - cell.minimum.x), 0.5F * (cell.maximum.y - cell.minimum.y), 0.5F * (cell.maximum.z - cell.minimum.z)};
                const auto beside = [&](Float3 axis) {
                    return std::abs(middle.x * axis.x + middle.y * axis.y + middle.z * axis.z) > cascade.radiusMeters + half.x * std::abs(axis.x) + half.y * std::abs(axis.y) + half.z * std::abs(axis.z);
                };
                if (beside(cascade.lightRight) || beside(cascade.lightUp)) continue;
                const std::uint32_t first = plant.firstInstance + cell.first;
                if (!draws.empty()) if (Draw& last = draws.back(); last.plant == p && last.first + last.count == first) { last.count += cell.count; continue; }
                draws.push_back({p, level, first, cell.count, false, 0.0F});
            }
        }
    }
}

std::array<float, 32> FoliagePass::rings(const vegetation::VegetationField& field, Float3 eye, double seconds) const {
    std::array<float, 32> out{}; std::array<float, 8> far; far.fill(400.0F); const auto time = static_cast<float>(std::fmod(seconds, 3600.0));
    for (const auto& group : field.groups) {
        std::uint32_t code = 12345U; for (std::size_t i = 0; i < 3U * group.plant->tips.size(); ++i) code = code * 1664525U + 1013904223U; // as in upload()
        for (const vegetation::PlantDrip& d : group.plant->drips) {
            const DripCode own = drip_code(d, code); code = code * 1664525U + 1013904223U; if (!d.pool || d.splash <= 0.0F) continue;
            for (const vegetation::PlantInstance& copy : group.instances) {
                const float fall = (d.tip.y - d.land) * copy.scale, falling = vegetation::drip_seconds(fall), period = std::max(std::exp2(static_cast<float>(own.trait >> 24U) / 255.0F * 12.0F - 2.0F), falling + 0.4F);
                const float turn = time / period + static_cast<float>(own.trait & 255U) / 255.0F + copy.phase, age = (turn - std::floor(turn)) * period - falling; if (age <= 0.0F || age > 3.0F) continue;
                const float x = d.tip.x * copy.scale, z = d.tip.z * copy.scale, qx = copy.qx, qy = copy.qy, qz = copy.qz, qw = copy.qw; // about any axis, but copies of caves stand upright
                const float wx = copy.x + (1.0F - 2.0F * (qy * qy + qz * qz)) * x + 2.0F * (qx * qz + qy * qw) * z, wz = copy.z + 2.0F * (qx * qz - qy * qw) * x + (1.0F - 2.0F * (qx * qx + qy * qy)) * z;
                float away = (wx - eye.x) * (wx - eye.x) + (wz - eye.z) * (wz - eye.z) + 20.0F * age; std::array<float, 4> row{wx, wz, age, std::min(1.6F, (0.4F + 0.12F * fall) * std::sqrt(d.splash) * d.size)};
                for (std::size_t k = 0; k < 8U; ++k) if (away < far[k]) { std::swap(away, far[k]); for (std::size_t c = 0; c < 4U; ++c) std::swap(row[c], out[4U * k + c]); }
            }
        }
    }
    return out;
}

bool FoliagePass::prepare(const vegetation::VegetationField& field, const FoliageView& view, const render::CascadedShadowPlan* plan,
                          const render::LiveEnvironmentRendererResources& live, const render::EnvironmentLightingGpuResources& lighting,
                          const render::CascadedShadowAtlasResources& atlas, std::string* error) {
    stats_ = {};
    if (shader_blobs::player_foliage_vs().empty()) { if (error) *error = "the plant shaders were not built"; return false; }
    const bool fresh = field_ != &field || revision_ != field.revision;
    if (fresh) { // hundreds of textures and meshes: sent together
        device_->begin_uploads();
        const bool loaded = upload(field, error);
        std::string late;
        if (!device_->end_uploads(&late) && loaded && error) *error = late;
        if (!loaded || !late.empty()) { field_ = nullptr; revision_ = 0U; return false; } // not loaded after all: send it again next time
    }
    if (!make_pipelines(live, lighting, atlas, error)) return false;
    const auto start = std::chrono::steady_clock::now();
    select(field, view, plan);
    stats_.selectMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    bool groups = fresh;
    if (const std::size_t needed = std::max<std::size_t>(chosen_.size(), 256U) * kChosenFrames; needed > chosenCapacity_) {
        device_->before_reuse();
        std::string ignored;
        if (chosenBuffer_) (void)device_->destroy_buffer(chosenBuffer_, &ignored);
        chosenCapacity_ = needed + needed / 2U; chosenCapacity_ -= chosenCapacity_ % kChosenFrames;
        chosenBuffer_ = device_->create_buffer({chosenCapacity_ * sizeof(PlantInstance), rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDestination, rhi::MemoryDomain::Upload, "plant copies chosen", rhi::ResourceState::ShaderRead}, error);
        if (!chosenBuffer_) return false;
        groups = true;
    }
    if (groups && !make_level_groups(error)) return false;
    chosenBase_ = static_cast<std::uint32_t>(chosenCapacity_ / kChosenFrames) * (view.frame % kChosenFrames);
    if (!chosen_.empty() && !device_->write_buffer(chosenBuffer_, chosenBase_ * sizeof(PlantInstance), std::as_bytes(std::span(chosen_)), error)) return false;
    const FrameConstants c{{view.pixelsPerMeter, static_cast<float>(std::fmod(view.seconds, 3600.0)), view.resolvedOverTime ? static_cast<float>(view.frame % 64U) : 0.0F, view.resolvedOverTime ? 1.0F : 0.0F},
                           {std::cos(field.wind.directionRadians), std::sin(field.wind.directionRadians), field.wind.speed, field.wind.gust},
                           {field.leafLight, std::max(field.wetness, view.wetness), std::max(field.rain, view.rain), field.season}};
    return device_->write_buffer(frameConstants_, 0U, std::as_bytes(std::span(&c, 1U)), error);
}

bool FoliagePass::record(rhi::CommandListHandle commands, const std::vector<Draw>& draws, rhi::GraphicsPipelineHandle pipeline,
                         rhi::BindGroupHandle frameGroup, rhi::BindGroupHandle middleGroup, std::uint64_t& triangles, bool drops, std::string* error) {
    if (std::none_of(draws.begin(), draws.end(), [&](const Draw& d) { return d.drops == drops; })) return true;
    if (!device_->bind_graphics_pipeline(commands, pipeline, error) || !device_->bind_graphics_bind_group(commands, 0U, frameGroup, error) ||
        (middleGroup && !device_->bind_graphics_bind_group(commands, 2U, middleGroup, error))) return false;
    for (const Draw& draw : draws) {
        if (draw.drops != drops) continue;
        const Plant& plant = plants_[draw.plant]; const Level& level = plant.levels[draw.level];
        if (!device_->bind_graphics_bind_group(commands, 1U, level.groups[draw.chosen ? 1U : 0U], error) ||
            !device_->bind_index_buffer(commands, level.indices, 0U, rhi::IndexFormat::Uint32, error)) return false;
        for (const auto& part : level.draws)
            if (!device_->bind_graphics_bind_group(commands, 3U, plant.materials[part.material].group, error) ||
                !device_->draw_indexed(commands, part.indexCount, draw.count, part.firstIndex, 0, draw.first + (draw.chosen ? chosenBase_ : 0U), error)) return false;
        triangles += static_cast<std::uint64_t>(level.triangles) * draw.count;
    }
    return true;
}

bool FoliagePass::record_depth(rhi::IDevice&, rhi::CommandListHandle commands, rhi::BindGroupHandle frameGroup, std::string* error) {
    std::uint64_t ignored{};
    return record(commands, cameraDraws_, depthPipeline_, frameGroup, {}, ignored, false, error);
}
bool FoliagePass::record_shadow(rhi::IDevice&, rhi::CommandListHandle commands, rhi::BindGroupHandle frameGroup,
                                rhi::BindGroupHandle cascadeGroup, std::uint32_t cascade, std::string* error) {
    return cascade >= shadowDraws_.size() || record(commands, shadowDraws_[cascade], shadowPipeline_, frameGroup, cascadeGroup, stats_.shadowTriangles, false, error);
}
bool FoliagePass::record_main(rhi::IDevice&, rhi::CommandListHandle commands, rhi::BindGroupHandle frameGroup,
                              rhi::BindGroupHandle lightingGroup, std::string* error) {
    for (const Draw& d : cameraDraws_) { stats_.copies += d.count; ++stats_.draws; }
    // Drops come last and bring their own depth: seen by the passes between, a flying one would throw a contact shadow as if it lay on the stone
    return record(commands, cameraDraws_, mainPipeline_, frameGroup, lightingGroup, stats_.triangles, false, error) && record(commands, cameraDraws_, dropPipeline_, frameGroup, lightingGroup, stats_.triangles, true, error);
}

} // namespace dve::player
