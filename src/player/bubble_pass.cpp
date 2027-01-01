#include "bubble_pass.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <span>

#include "dve/render/spectral_thin_film.hpp"
#include "player_shader_blobs.hpp"

namespace dve::player {
namespace {

struct alignas(16) BubbleFrameConstantsGpu {
    std::array<float, 16> viewProjection{};
    std::array<float, 4> cameraPosTime{};
    std::array<float, 4> sunDirIntensity{};
    std::array<float, 4> sunColorEnvGain{};
    std::array<float, 4> envParams{};
};

struct alignas(16) BubbleInstanceGpu {
    std::array<float, 4> centerRadius{};
    std::array<float, 4> velWobble{};
    std::array<float, 4> ringPosRadius{};
    std::array<float, 4> attachPinchThickAge{};
    std::array<float, 4> phaseStretchFlags{};
};

static_assert(sizeof(BubbleInstanceGpu) == 80U);

std::vector<std::byte> copy_bytes(std::span<const std::byte> s) {
    return {s.begin(), s.end()};
}

Float3 safe_unit(Float3 v, Float3 fallback) noexcept {
    const float len2 = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(len2 > 1.0e-12F) || !std::isfinite(len2)) return fallback;
    const float inv = 1.0F / std::sqrt(len2);
    return {v.x * inv, v.y * inv, v.z * inv};
}

} // namespace

bool BubblePass::supported() noexcept {
    return !shader_blobs::player_bubble_vs().empty() && !shader_blobs::player_bubble_ps().empty();
}

void BubblePass::release_slot_groups(Slot& slot) noexcept {
    std::string ignored;
    if (slot.sphereGroup) (void)device_->destroy_bind_group(slot.sphereGroup, &ignored);
    if (slot.discGroup) (void)device_->destroy_bind_group(slot.discGroup, &ignored);
    slot.sphereGroup = {};
    slot.discGroup = {};
    slot.boundSkyCube = {};
}

void BubblePass::release_targets() noexcept {
    if (!device_) return;
    std::string ignored;
    if (view_) (void)device_->destroy_texture_view(view_, &ignored);
    if (texture_) (void)device_->destroy_texture(texture_, &ignored);
    view_ = {};
    texture_ = {};
    width_ = height_ = 0U;
    drawn_ = false;
}

BubblePass::~BubblePass() {
    if (!device_) return;
    std::string ignored;
    device_->before_reuse();
    release_targets();
    for (Slot& s : slots_) {
        release_slot_groups(s);
        if (s.constants) (void)device_->destroy_buffer(s.constants, &ignored);
        if (s.instances) (void)device_->destroy_buffer(s.instances, &ignored);
    }
    if (lutSampler_) (void)device_->destroy_sampler(lutSampler_, &ignored);
    if (lutView_) (void)device_->destroy_texture_view(lutView_, &ignored);
    if (lutTexture_) (void)device_->destroy_texture(lutTexture_, &ignored);
    if (sphereVertices_) (void)device_->destroy_buffer(sphereVertices_, &ignored);
    if (sphereIndices_) (void)device_->destroy_buffer(sphereIndices_, &ignored);
    if (discVertices_) (void)device_->destroy_buffer(discVertices_, &ignored);
    if (discIndices_) (void)device_->destroy_buffer(discIndices_, &ignored);
    if (backPipeline_) (void)device_->destroy_graphics_pipeline(backPipeline_, &ignored);
    if (frontPipeline_) (void)device_->destroy_graphics_pipeline(frontPipeline_, &ignored);
    if (discPipeline_) (void)device_->destroy_graphics_pipeline(discPipeline_, &ignored);
    if (layout_) (void)device_->destroy_bind_group_layout(layout_, &ignored);
}

bool BubblePass::ensure_ready(std::string* error) {
    if (frontPipeline_) return true;

    // 1. Bind group layout matching player_bubble_vs.hlsl / player_bubble_ps.hlsl.
    rhi::BindGroupLayoutDesc layout;
    layout.debugName = "player bubble layout";
    layout.bindings = {
        {0U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Vertex | rhi::ShaderStage::Fragment},
        {1U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Vertex},
        {2U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Vertex | rhi::ShaderStage::Fragment},
        {3U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
        {4U, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment},
    };
    if (!(layout_ = device_->create_bind_group_layout(layout, error))) return false;

    const auto make_pipeline = [&](const char* name, rhi::CullMode cull) {
        rhi::GraphicsPipelineDesc desc;
        desc.debugName = name;
        desc.vertexBytecode = copy_bytes(shader_blobs::player_bubble_vs());
        desc.fragmentBytecode = copy_bytes(shader_blobs::player_bubble_ps());
        desc.bindGroupLayouts = {layout_};
        desc.colorFormat = rhi::TextureFormat::RGBA16Float;
        desc.depthFormat = rhi::TextureFormat::D32Float;
        desc.cullMode = cull;
        desc.frontFace = rhi::FrontFace::CounterClockwise;
        desc.depthTest = true;
        desc.depthWrite = false;
        desc.blend = rhi::BlendMode::Alpha;
        return device_->create_graphics_pipeline(desc, error);
    };
    if (!(backPipeline_ = make_pipeline("player bubble back", rhi::CullMode::FrontFaces)) ||
        !(frontPipeline_ = make_pipeline("player bubble front", rhi::CullMode::BackFaces)) ||
        !(discPipeline_ = make_pipeline("player bubble wand film", rhi::CullMode::Disabled))) {
        return false;
    }

    // 2. Build 64x96 high-resolution unit sphere mesh for macro-smooth silhouettes.
    {
        constexpr std::uint32_t kLat = 64U, kLon = 96U;
        std::vector<std::array<float, 4>> verts;
        verts.reserve(static_cast<std::size_t>(kLat + 1U) * (kLon + 1U));
        for (std::uint32_t y = 0U; y <= kLat; ++y) {
            const float th = (static_cast<float>(y) / static_cast<float>(kLat)) * std::numbers::pi_v<float>;
            const float st = std::sin(th), ct = std::cos(th);
            for (std::uint32_t x = 0U; x <= kLon; ++x) {
                const float ph = (static_cast<float>(x) / static_cast<float>(kLon)) * (2.0F * std::numbers::pi_v<float>);
                verts.push_back({st * std::cos(ph), ct, st * std::sin(ph), 1.0F});
            }
        }
        std::vector<std::uint32_t> indices;
        indices.reserve(static_cast<std::size_t>(kLat) * kLon * 6U);
        for (std::uint32_t y = 0U; y < kLat; ++y) {
            for (std::uint32_t x = 0U; x < kLon; ++x) {
                const std::uint32_t a = y * (kLon + 1U) + x;
                const std::uint32_t b = a + kLon + 1U;
                indices.push_back(a); indices.push_back(a + 1U); indices.push_back(b);
                indices.push_back(b); indices.push_back(a + 1U); indices.push_back(b + 1U);
            }
        }
        sphereIndexCount_ = static_cast<std::uint32_t>(indices.size());
        if (!(sphereVertices_ = device_->create_buffer({verts.size() * 16U, rhi::BufferUsage::Storage, rhi::MemoryDomain::Upload, "player bubble sphere verts", rhi::ResourceState::ShaderRead}, error)) ||
            !device_->write_buffer(sphereVertices_, 0U, std::as_bytes(std::span(verts)), error) ||
            !(sphereIndices_ = device_->create_buffer({indices.size() * 4U, rhi::BufferUsage::Index, rhi::MemoryDomain::Upload, "player bubble sphere indices", rhi::ResourceState::ShaderRead}, error)) ||
            !device_->write_buffer(sphereIndices_, 0U, std::as_bytes(std::span(indices)), error)) {
            return false;
        }
    }

    // 3. Build 32-segment YZ-plane unit disc for glistening soap films inside wand rings.
    {
        constexpr std::uint32_t kSeg = 32U;
        std::vector<std::array<float, 4>> verts;
        verts.reserve(kSeg + 2U);
        verts.push_back({0.0F, 0.0F, 0.0F, 1.0F});
        for (std::uint32_t i = 0U; i <= kSeg; ++i) {
            const float a = (static_cast<float>(i) / static_cast<float>(kSeg)) * (2.0F * std::numbers::pi_v<float>);
            verts.push_back({0.0F, std::cos(a), std::sin(a), 1.0F});
        }
        std::vector<std::uint32_t> indices;
        indices.reserve(kSeg * 3U);
        for (std::uint32_t i = 1U; i <= kSeg; ++i) {
            indices.push_back(0U); indices.push_back(i); indices.push_back(i + 1U);
        }
        discIndexCount_ = static_cast<std::uint32_t>(indices.size());
        if (!(discVertices_ = device_->create_buffer({verts.size() * 16U, rhi::BufferUsage::Storage, rhi::MemoryDomain::Upload, "player bubble disc verts", rhi::ResourceState::ShaderRead}, error)) ||
            !device_->write_buffer(discVertices_, 0U, std::as_bytes(std::span(verts)), error) ||
            !(discIndices_ = device_->create_buffer({indices.size() * 4U, rhi::BufferUsage::Index, rhi::MemoryDomain::Upload, "player bubble disc indices", rhi::ResourceState::ShaderRead}, error)) ||
            !device_->write_buffer(discIndices_, 0U, std::as_bytes(std::span(indices)), error)) {
            return false;
        }
    }

    // 4. Bake exact 380-780 nm Air/Soap/Air 2x2 Abeles TMM LUT via dve::render::bake_thin_film_lut!
    {
        render::ThinFilmLutSettings settings;
        settings.angleSamples = 256U;
        settings.thicknessSamples = 512U;
        settings.minThicknessNm = 0.0;
        settings.maxThicknessNm = 1400.0;
        settings.wavelengthStepNm = 5.0;
        const auto lut = render::bake_thin_film_lut(render::make_thin_film_preset(render::ThinFilmPreset::SoapFilm), settings);

        std::vector<std::uint8_t> rgba(static_cast<std::size_t>(lut.width) * lut.height * 4U);
        for (std::size_t i = 0; i < lut.rgb.size(); ++i) {
            const Float3 c = lut.rgb[i];
            const float lum = 0.2126F * c.x + 0.7152F * c.y + 0.0722F * c.z;
            rgba[i * 4U + 0U] = static_cast<std::uint8_t>(std::clamp(c.x, 0.0F, 1.0F) * 255.0F + 0.5F);
            rgba[i * 4U + 1U] = static_cast<std::uint8_t>(std::clamp(c.y, 0.0F, 1.0F) * 255.0F + 0.5F);
            rgba[i * 4U + 2U] = static_cast<std::uint8_t>(std::clamp(c.z, 0.0F, 1.0F) * 255.0F + 0.5F);
            rgba[i * 4U + 3U] = static_cast<std::uint8_t>(std::clamp(lum, 0.0F, 1.0F) * 255.0F + 0.5F);
        }

        rhi::TextureDesc td;
        td.format = rhi::TextureFormat::RGBA8Unorm;
        td.width = lut.width;
        td.height = lut.height;
        td.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination;
        td.initialState = rhi::ResourceState::ShaderRead;
        td.debugName = "soap thin-film TMM LUT";
        if (!(lutTexture_ = device_->create_texture(td, error)) ||
            !device_->write_texture(lutTexture_, 0U, 0U, std::as_bytes(std::span(rgba)), static_cast<std::size_t>(lut.width) * 4U, error) ||
            !(lutView_ = device_->create_texture_view({lutTexture_, 0U, 1U, 0U, 1U, "soap thin-film TMM LUT"}, error))) {
            return false;
        }
        rhi::SamplerDesc sd;
        sd.minFilter = rhi::FilterMode::Linear;
        sd.magFilter = rhi::FilterMode::Linear;
        sd.mipmapFilter = rhi::MipmapFilterMode::Linear;
        sd.addressU = rhi::AddressMode::ClampToEdge;
        sd.addressV = rhi::AddressMode::ClampToEdge;
        sd.addressW = rhi::AddressMode::ClampToEdge;
        sd.debugName = "soap thin-film LUT sampler";
        if (!(lutSampler_ = device_->create_sampler(sd, error))) return false;
    }

    return true;
}

bool BubblePass::record(const Frame& frame,
                        std::span<const SoapBubbleInstance> bubbles,
                        std::string* error) {
    drawn_ = false;
    if (bubbles.empty() || !supported() || !frame.depth || !frame.skyCube) return true;
    if (!ensure_ready(error)) return false;
    if (!texture_ || width_ != frame.width || height_ != frame.height) {
        device_->before_reuse();
        release_targets();
        rhi::TextureDesc td;
        td.format = rhi::TextureFormat::RGBA16Float;
        td.width = frame.width;
        td.height = frame.height;
        td.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
        td.initialState = rhi::ResourceState::ShaderRead;
        td.debugName = "player soap bubbles layer";
        if (!(texture_ = device_->create_texture(td, error)) ||
            !(view_ = device_->create_texture_view({texture_, 0U, 1U, 0U, 1U, "player soap bubbles layer"}, error))) {
            return false;
        }
        width_ = frame.width;
        height_ = frame.height;
    }

    // Partition wand-ring flat discs vs 3D bubbles; sort 3D bubbles back-to-front from camera.
    std::vector<const SoapBubbleInstance*> discs;
    std::vector<const SoapBubbleInstance*> shells;
    discs.reserve(bubbles.size());
    shells.reserve(bubbles.size());
    for (const SoapBubbleInstance& b : bubbles) {
        if (b.radius <= 1.0e-4F) continue;
        if (b.flatDisc) discs.push_back(&b);
        else shells.push_back(&b);
    }
    std::sort(shells.begin(), shells.end(), [&](const SoapBubbleInstance* a, const SoapBubbleInstance* b) {
        const auto dist2 = [&](const SoapBubbleInstance* s) {
            const float dx = s->center.x - frame.cameraPosition.x;
            const float dy = s->center.y - frame.cameraPosition.y;
            const float dz = s->center.z - frame.cameraPosition.z;
            return dx * dx + dy * dy + dz * dz;
        };
        return dist2(a) > dist2(b);
    });

    // Pack instances: [discs..., shells_back..., shells_front...]
    std::vector<BubbleInstanceGpu> packed;
    packed.reserve(discs.size() + shells.size() * 2U);
    const auto pack_one = [&](const SoapBubbleInstance& b, bool isFront) {
        BubbleInstanceGpu g{};
        const Float3 vel = safe_unit(b.velDir, {1.0F, 0.0F, 0.0F});
        g.centerRadius = {b.center.x, b.center.y, b.center.z, b.radius};
        g.velWobble = {vel.x, vel.y, vel.z, b.wobble};
        g.ringPosRadius = {b.ringPos.x, b.ringPos.y, b.ringPos.z, b.ringRadius};
        g.attachPinchThickAge = {b.attach, b.pinchAge, b.baseThicknessNm, b.age01};
        g.phaseStretchFlags = {b.phase, b.stretch, b.flatDisc ? 1.0F : 0.0F, isFront ? 1.0F : 0.0F};
        packed.push_back(g);
    };
    for (const SoapBubbleInstance* d : discs) pack_one(*d, true);
    for (const SoapBubbleInstance* s : shells) {
        pack_one(*s, false); // back interior face
        pack_one(*s, true);  // front exterior face
    }
    if (packed.empty()) return true;

    frameIndex_ = (frameIndex_ + 1U) % kFrames;
    Slot& slot = slots_[frameIndex_];
    const std::size_t bytes = packed.size() * sizeof(BubbleInstanceGpu);
    std::string ignored;
    if (!slot.constants && !(slot.constants = device_->create_buffer(
            {sizeof(BubbleFrameConstantsGpu), rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload,
             "player bubble constants", rhi::ResourceState::ShaderRead}, error))) {
        return false;
    }
    if (slot.instanceCapacity < bytes || !slot.instances) {
        device_->before_reuse();
        release_slot_groups(slot);
        if (slot.instances) (void)device_->destroy_buffer(slot.instances, &ignored);
        slot.instanceCapacity = std::max<std::size_t>(bytes + bytes / 2U, 4096U);
        if (!(slot.instances = device_->create_buffer(
                {slot.instanceCapacity, rhi::BufferUsage::Storage, rhi::MemoryDomain::Upload,
                 "player bubble instances", rhi::ResourceState::ShaderRead}, error))) {
            return false;
        }
    } else if (!(slot.boundSkyCube == frame.skyCube)) {
        device_->before_reuse();
        release_slot_groups(slot);
    }

    if (!slot.sphereGroup) {
        const auto make_group = [&](rhi::BufferHandle verts, std::size_t vertBytes, const char* name) {
            rhi::BindGroupDesc desc;
            desc.layout = layout_;
            desc.debugName = name;
            desc.entries = {
                {0U, slot.constants, {}, 0U, sizeof(BubbleFrameConstantsGpu), {}},
                {1U, verts, {}, 0U, vertBytes, {}},
                {2U, slot.instances, {}, 0U, slot.instanceCapacity, {}},
                {3U, {}, lutView_, 0U, 0U, lutSampler_},
                {4U, {}, frame.skyCube, 0U, 0U, frame.skySampler},
            };
            return device_->create_bind_group(desc, error);
        };
        if (!(slot.sphereGroup = make_group(sphereVertices_, static_cast<std::size_t>(65U * 97U) * 16U, "player bubble sphere group")) ||
            !(slot.discGroup = make_group(discVertices_, static_cast<std::size_t>(34U) * 16U, "player bubble disc group"))) {
            return false;
        }
        slot.boundSkyCube = frame.skyCube;
    }

    BubbleFrameConstantsGpu c{};
    c.viewProjection = frame.viewProjection;
    c.cameraPosTime = {frame.cameraPosition.x, frame.cameraPosition.y, frame.cameraPosition.z, frame.simTimeSeconds};
    const Float3 sunDir = safe_unit(frame.sunDirection, {0.4F, 0.7F, 0.5F});
    c.sunDirIntensity = {sunDir.x, sunDir.y, sunDir.z, frame.sunIntensity};
    c.sunColorEnvGain = {frame.sunColor.x, frame.sunColor.y, frame.sunColor.z, frame.environmentIntensity};
    c.envParams = {frame.environmentRotationRadians, frame.maxSpecularLod, frame.exposureScale, 0.0F};

    if (!device_->write_buffer(slot.constants, 0U, std::as_bytes(std::span(&c, 1U)), error) ||
        !device_->write_buffer(slot.instances, 0U, std::as_bytes(std::span(packed)), error)) {
        return false;
    }

    const rhi::CommandListHandle commands = device_->begin_commands(rhi::QueueKind::Graphics, "player bubbles", error);
    if (!commands) return false;

    rhi::RenderPassDesc pass;
    pass.debugName = "player soap bubbles";
    pass.colors.push_back({texture_, true, 0.0F, 0.0F, 0.0F, 0.0F});
    pass.depth = rhi::RenderPassDepthAttachment{frame.depth, false, 1.0F};

    bool ok = device_->transition_texture(commands, texture_, rhi::ResourceState::ShaderRead, rhi::ResourceState::RenderTarget, error) &&
              device_->begin_render_pass(commands, pass, error) &&
              device_->set_viewport(commands, {0.0F, 0.0F, static_cast<float>(frame.width), static_cast<float>(frame.height), 0.0F, 1.0F}, error) &&
              device_->set_scissor(commands, {0, 0, frame.width, frame.height}, error);

    if (ok && !discs.empty()) {
        ok = device_->bind_graphics_pipeline(commands, discPipeline_, error) &&
             device_->bind_graphics_bind_group(commands, 0U, slot.discGroup, error) &&
             device_->bind_index_buffer(commands, discIndices_, 0U, rhi::IndexFormat::Uint32, error) &&
             device_->draw_indexed(commands, discIndexCount_, static_cast<std::uint32_t>(discs.size()), 0U, 0, 0U, error);
    }

    if (ok && !shells.empty()) {
        ok = device_->bind_index_buffer(commands, sphereIndices_, 0U, rhi::IndexFormat::Uint32, error);
        const std::uint32_t base = static_cast<std::uint32_t>(discs.size());
        for (std::size_t i = 0; ok && i < shells.size(); ++i) {
            const std::uint32_t backIdx = base + static_cast<std::uint32_t>(i * 2U);
            const std::uint32_t frontIdx = backIdx + 1U;
            ok = device_->bind_graphics_pipeline(commands, backPipeline_, error) &&
                 device_->bind_graphics_bind_group(commands, 0U, slot.sphereGroup, error) &&
                 device_->draw_indexed(commands, sphereIndexCount_, 1U, 0U, 0, backIdx, error) &&
                 device_->bind_graphics_pipeline(commands, frontPipeline_, error) &&
                 device_->bind_graphics_bind_group(commands, 0U, slot.sphereGroup, error) &&
                 device_->draw_indexed(commands, sphereIndexCount_, 1U, 0U, 0, frontIdx, error);
        }
    }

    if (ok) ok = device_->end_render_pass(commands, error) &&
                 device_->transition_texture(commands, texture_, rhi::ResourceState::RenderTarget, rhi::ResourceState::ShaderRead, error);
    if (!ok) return false;
    if (!device_->submit(commands, error)) return false;
    drawn_ = true;
    return true;
}

} // namespace dve::player
