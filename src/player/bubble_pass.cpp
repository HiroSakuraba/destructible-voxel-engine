#include "bubble_pass.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <numbers>
#include <span>

#include "player_shader_blobs.hpp"

namespace dve::player {
namespace {

struct alignas(16) BubbleFrameConstantsGpu {
    std::array<float, 16> viewProjection{};
    std::array<float, 4> cameraPosTime{};
    std::array<float, 4> sunDirIntensity{};
    std::array<float, 4> sunColorEnvGain{};
    std::array<float, 4> envParams{};
    std::array<std::uint32_t, 4> filmDims{}; // x = kFilmW, y = kFilmH, z = kMaxFilmSlots, w = filmReady
};

struct alignas(16) BubbleInstanceGpu {
    std::array<float, 4> centerRadius{};
    std::array<float, 4> velWobble{};
    std::array<float, 4> ringPosRadius{};
    std::array<float, 4> attachPinchThickAge{};
    std::array<float, 4> phaseStretchFlags{};
    std::array<float, 4> neighborCenterRadius{}; // xyz = neighbor bubble center, w = neighbor radius (<=0 none)
    std::array<std::uint32_t, 4> fluidMeta{};    // x = fluidSlot, y = isFront, z = isFlat, w = 0
};

static_assert(sizeof(BubbleInstanceGpu) == 112U);

struct alignas(16) BubbleFilmSimCB {
    std::array<std::uint32_t, 4> dimsPass{};
    std::array<float, 4> timeParams{};
    std::array<std::array<float, 4>, 32> slotSeed{};
};

std::vector<std::byte> copy_bytes(std::span<const std::byte> s) {
    return {s.begin(), s.end()};
}

Float3 safe_unit(Float3 v, Float3 fallback) noexcept {
    const float len2 = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(len2 > 1.0e-12F) || !std::isfinite(len2)) return fallback;
    const float inv = 1.0F / std::sqrt(len2);
    return {v.x * inv, v.y * inv, v.z * inv};
}

// IEEE-754 binary16 conversion for full-precision RGBA16Float spectral interference LUT.
std::uint16_t float_to_half(float f) noexcept {
    std::uint32_t bits = 0U;
    std::memcpy(&bits, &f, sizeof(bits));
    const std::uint32_t sign = (bits >> 16U) & 0x8000U;
    int exp = static_cast<int>((bits >> 23U) & 0xFFU) - 127 + 15;
    std::uint32_t mant = bits & 0x7FFFFFU;
    if (exp <= 0) {
        if (exp < -10) return static_cast<std::uint16_t>(sign);
        mant |= 0x800000U;
        const std::uint32_t shift = static_cast<std::uint32_t>(14 - exp);
        return static_cast<std::uint16_t>(sign | (mant >> shift));
    }
    if (exp >= 31) return static_cast<std::uint16_t>(sign | 0x7C00U);
    return static_cast<std::uint16_t>(sign | (static_cast<std::uint32_t>(exp) << 10U) | (mant >> 13U));
}

// Wyman, Sloan & Shirley (2013) CIE 1931 2-deg color matching functions.
double gauss_cmf(double x, double mean, double below, double above) noexcept {
    const double t = (x - mean) * (x < mean ? below : above);
    return std::exp(-0.5 * t * t);
}

// Exact white-normalized soap-film interference wave:
// R_wave(opd) = Integral[ M(lambda) * sin^2(pi * opd / lambda) d_lambda ] / Integral[ M(lambda) d_lambda ]
// Covers optical path difference opd = 2 * n_water * thickness * cos(theta_t) in [0 .. 2 * 1.333 * 1100 nm].
std::array<float, 3> soap_interference_wave_linear(double opdNm) noexcept {
    double sumX = 0.0, sumY = 0.0, sumZ = 0.0;
    double wX = 0.0, wY = 0.0, wZ = 0.0;
    for (double wl = 380.0; wl <= 780.0; wl += 5.0) {
        const double mx = 0.362 * gauss_cmf(wl, 442.0, 0.0624, 0.0374)
                        + 1.056 * gauss_cmf(wl, 599.8, 0.0264, 0.0323)
                        - 0.065 * gauss_cmf(wl, 501.1, 0.0490, 0.0382);
        const double my = 0.821 * gauss_cmf(wl, 568.8, 0.0213, 0.0247)
                        + 0.286 * gauss_cmf(wl, 530.9, 0.0613, 0.0322);
        const double mz = 1.217 * gauss_cmf(wl, 437.0, 0.0845, 0.0278)
                        + 0.681 * gauss_cmf(wl, 459.0, 0.0385, 0.0725);
        const double s = std::sin(std::numbers::pi_v<double> * opdNm / wl);
        const double r = s * s;
        sumX += mx * r; sumY += my * r; sumZ += mz * r;
        wX += mx; wY += my; wZ += mz;
    }
    const auto xyz_to_rgb = [](double x, double y, double z) -> std::array<double, 3> {
        return {
             3.2406 * x - 1.5372 * y - 0.4986 * z,
            -0.9689 * x + 1.8758 * y + 0.0415 * z,
             0.0557 * x - 0.2040 * y + 1.0570 * z,
        };
    };
    const auto num = xyz_to_rgb(sumX, sumY, sumZ);
    const auto den = xyz_to_rgb(wX, wY, wZ);
    return {
        static_cast<float>(std::clamp(num[0] / std::max(den[0], 1.0e-6), 0.0, 1.0)),
        static_cast<float>(std::clamp(num[1] / std::max(den[1], 1.0e-6), 0.0, 1.0)),
        static_cast<float>(std::clamp(num[2] / std::max(den[2], 1.0e-6), 0.0, 1.0)),
    };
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
    slot.boundFilmIndex = -1;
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
    for (auto& row : filmSimGroups_)
        for (auto& g : row)
            if (g) (void)device_->destroy_bind_group(g, &ignored);
    for (auto& c : filmSimConstants_) if (c) (void)device_->destroy_buffer(c, &ignored);
    for (auto& b : filmBuf_) if (b) (void)device_->destroy_buffer(b, &ignored);
    if (filmSimPipeline_) (void)device_->destroy_compute_pipeline(filmSimPipeline_, &ignored);
    if (filmSimLayout_) (void)device_->destroy_bind_group_layout(filmSimLayout_, &ignored);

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
        {5U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Fragment},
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

    // 2. GPU compute 2D incompressible soap-film fluid simulation buffers & pipeline.
    const std::size_t filmBytes = static_cast<std::size_t>(kMaxFilmSlots) * kFilmW * kFilmH * 16U;
    const auto filmUsage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDestination;
    for (int i = 0; i < 2; ++i) {
        if (!(filmBuf_[i] = device_->create_buffer({filmBytes, filmUsage, rhi::MemoryDomain::DeviceLocal,
                                                    i == 0 ? "bubble film fluid A" : "bubble film fluid B",
                                                    rhi::ResourceState::ShaderRead}, error))) {
            return false;
        }
    }
    if (!shader_blobs::player_bubble_film_cs().empty()) {
        rhi::BindGroupLayoutDesc simLd;
        simLd.debugName = "bubble film fluid layout";
        simLd.bindings = {
            {0U, rhi::BindingType::UniformBuffer, rhi::ShaderStage::Compute},
            {1U, rhi::BindingType::StorageBufferReadOnly, rhi::ShaderStage::Compute},
            {2U, rhi::BindingType::StorageBufferReadWrite, rhi::ShaderStage::Compute},
        };
        if (!(filmSimLayout_ = device_->create_bind_group_layout(simLd, error))) return false;

        rhi::ComputePipelineDesc simPd;
        simPd.debugName = "bubble film fluid compute";
        simPd.bytecode = copy_bytes(shader_blobs::player_bubble_film_cs());
        simPd.bindGroupLayouts = {filmSimLayout_};
        simPd.threadsX = 8U;
        simPd.threadsY = 8U;
        if (!(filmSimPipeline_ = device_->create_compute_pipeline(simPd, error))) return false;

        for (int k = 0; k < 3; ++k) {
            if (!(filmSimConstants_[k] = device_->create_buffer({sizeof(BubbleFilmSimCB), rhi::BufferUsage::Constant,
                                                                 rhi::MemoryDomain::Upload, "bubble film sim cb",
                                                                 rhi::ResourceState::ShaderRead}, error))) {
                return false;
            }
        }
        for (int k = 0; k < 3; ++k) {
            for (int i = 0; i < 2; ++i) {
                rhi::BindGroupDesc gd;
                gd.layout = filmSimLayout_;
                gd.debugName = "bubble film sim group";
                gd.entries = {
                    {0U, filmSimConstants_[k], {}, 0U, sizeof(BubbleFilmSimCB), {}},
                    {1U, filmBuf_[i], {}, 0U, filmBytes, {}},
                    {2U, filmBuf_[1 - i], {}, 0U, filmBytes, {}},
                };
                if (!(filmSimGroups_[k][i] = device_->create_bind_group(gd, error))) return false;
            }
        }
    }

    // 3. Build 64x96 high-resolution unit sphere mesh for macro-smooth silhouettes.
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

    // 4. Build 32-segment YZ-plane unit disc for glistening soap films inside wand rings.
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

    // 5. Bake full-precision 1024x1 RGBA16Float CIE 1931 380-780 nm soap interference wave strip!
    // Covers opd = 2 * 1.333 * thickness * cos(theta_t) up to 1100 nm film thickness (zero 8-bit quantization!).
    {
        constexpr std::uint32_t kSteps = 1024U;
        constexpr double kMaxOpdNm = 2.0 * 1.333 * 1100.0;
        std::vector<std::uint16_t> rgba16f(static_cast<std::size_t>(kSteps) * 4U);
        for (std::uint32_t i = 0U; i < kSteps; ++i) {
            const double opd = (static_cast<double>(i) / static_cast<double>(kSteps - 1U)) * kMaxOpdNm;
            const auto rgb = soap_interference_wave_linear(opd);
            const float lum = 0.2126F * rgb[0] + 0.7152F * rgb[1] + 0.0722F * rgb[2];
            rgba16f[i * 4U + 0U] = float_to_half(rgb[0]);
            rgba16f[i * 4U + 1U] = float_to_half(rgb[1]);
            rgba16f[i * 4U + 2U] = float_to_half(rgb[2]);
            rgba16f[i * 4U + 3U] = float_to_half(lum);
        }

        rhi::TextureDesc td;
        td.format = rhi::TextureFormat::RGBA16Float;
        td.width = kSteps;
        td.height = 1U;
        td.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination;
        td.initialState = rhi::ResourceState::ShaderRead;
        td.debugName = "soap interference wave RGBA16F";
        if (!(lutTexture_ = device_->create_texture(td, error)) ||
            !device_->write_texture(lutTexture_, 0U, 0U, std::as_bytes(std::span(rgba16f)), static_cast<std::size_t>(kSteps) * 8U, error) ||
            !(lutView_ = device_->create_texture_view({lutTexture_, 0U, 1U, 0U, 1U, "soap interference wave RGBA16F"}, error))) {
            return false;
        }
        rhi::SamplerDesc sd;
        sd.minFilter = rhi::FilterMode::Linear;
        sd.magFilter = rhi::FilterMode::Linear;
        sd.mipmapFilter = rhi::MipmapFilterMode::Linear;
        sd.addressU = rhi::AddressMode::ClampToEdge;
        sd.addressV = rhi::AddressMode::ClampToEdge;
        sd.addressW = rhi::AddressMode::ClampToEdge;
        sd.debugName = "soap interference sampler";
        if (!(lutSampler_ = device_->create_sampler(sd, error))) return false;
    }

    return true;
}

bool BubblePass::step_film_fluid(const Frame& frame,
                                 std::span<const SoapBubbleInstance> bubbles,
                                 std::string* error) {
    if (!filmSimPipeline_) return true;

    const float dt = (lastSimTime_ >= 0.0F && frame.simTimeSeconds > lastSimTime_)
        ? std::clamp(frame.simTimeSeconds - lastSimTime_, 0.004F, 0.033F)
        : (1.0F / 60.0F);
    lastSimTime_ = frame.simTimeSeconds;

    BubbleFilmSimCB base{};
    base.dimsPass = {kFilmW, kFilmH, kMaxFilmSlots, 0U};
    base.timeParams = {dt, frame.simTimeSeconds, 0.032F, 1.35F};

    std::uint32_t maxUsedSlot = 0U;
    bool anyActive = false;
    for (const SoapBubbleInstance& b : bubbles) {
        if (b.flatDisc) continue;
        const std::uint32_t slot = b.fluidSlot % kMaxFilmSlots;
        const float seed = std::max(0.1F, std::fabs(b.phase) + 1.0F);
        float ax = 0.0F, az = 0.0F;
        if (std::fabs(prevSlotSeed_[slot] - seed) < 1.0e-3F) {
            ax = std::clamp((b.velDir.x - prevSlotVel_[slot].x) / dt, -5.0F, 5.0F);
            az = std::clamp((b.velDir.z - prevSlotVel_[slot].z) / dt, -5.0F, 5.0F);
        }
        prevSlotSeed_[slot] = seed;
        prevSlotVel_[slot] = b.velDir;
        const float thickScale = std::clamp(b.baseThicknessNm / 540.0F, 0.65F, 1.35F);
        base.slotSeed[slot] = {seed, thickScale, ax, az};
        maxUsedSlot = std::max(maxUsedSlot, slot + 1U);
        anyActive = true;
    }
    if (!anyActive) return true;
    base.dimsPass[2] = maxUsedSlot;

    for (std::uint32_t k = 0U; k < 3U; ++k) {
        base.dimsPass[3] = k;
        if (!device_->write_buffer(filmSimConstants_[k], 0U, std::as_bytes(std::span(&base, 1U)), error)) {
            return false;
        }
    }

    const auto cmd = device_->begin_commands(rhi::QueueKind::Compute, "soap bubble film fluid", error);
    if (!cmd) return false;

    const std::uint32_t gx = (kFilmW + 7U) / 8U;
    const std::uint32_t gy = (kFilmH + 7U) / 8U;
    const auto dispatch_pass = [&](int passKind) -> bool {
        const int next = 1 - curFilm_;
        if (!device_->transition_buffer(cmd, filmBuf_[next], rhi::ResourceState::ShaderRead, rhi::ResourceState::ShaderWrite, error) ||
            !device_->bind_compute_bind_group(cmd, 0U, filmSimGroups_[passKind][curFilm_], error) ||
            !device_->dispatch(cmd, filmSimPipeline_, gx, gy, maxUsedSlot, error) ||
            !device_->transition_buffer(cmd, filmBuf_[next], rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderRead, error)) {
            return false;
        }
        curFilm_ = next;
        return true;
    };

    // Pass 0: Init new bubbles / baroclinic torque + stirring + vorticity diffusion
    if (!dispatch_pass(0)) return false;
    // Pass 1: 8 Jacobi iterations to solve spherical streamfunction laplacian(psi) = vorticity
    for (int it = 0; it < 8; ++it) {
        if (!dispatch_pass(1)) return false;
    }
    // Pass 2: Divergence-free MacCormack advection + Poiseuille h^3 drainage + marginal regeneration plumes
    if (!dispatch_pass(2)) return false;

    const auto fence = device_->submit(cmd, error);
    return fence && device_->wait(fence, error);
}

bool BubblePass::record(const Frame& frame,
                        std::span<const SoapBubbleInstance> bubbles,
                        std::string* error) {
    drawn_ = false;
    if (bubbles.empty() || !supported() || !frame.depth || !frame.skyCube) return true;
    if (!ensure_ready(error)) return false;

    // Step live GPU 2D soap-film fluid dynamics BEFORE rasterizing the bubbles!
    if (!step_film_fluid(frame, bubbles, error)) return false;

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

    // Separate wand discs and 3D bubbles; sort 3D bubbles back-to-front from camera for accurate alpha layering.
    std::vector<SoapBubbleInstance> discs;
    std::vector<SoapBubbleInstance> spheres;
    discs.reserve(bubbles.size());
    spheres.reserve(bubbles.size());
    for (const SoapBubbleInstance& b : bubbles) {
        if (b.radius <= 1.0e-4F) continue;
        if (b.flatDisc) discs.push_back(b);
        else spheres.push_back(b);
    }
    if (discs.empty() && spheres.empty()) return true;

    std::sort(spheres.begin(), spheres.end(), [&](const SoapBubbleInstance& a, const SoapBubbleInstance& b) {
        const auto d2 = [&](const SoapBubbleInstance& s) {
            const float dx = s.center.x - frame.cameraPosition.x;
            const float dy = s.center.y - frame.cameraPosition.y;
            const float dz = s.center.z - frame.cameraPosition.z;
            return dx * dx + dy * dy + dz * dz;
        };
        return d2(a) > d2(b);
    });

    // Pack GPU instances: [0..D-1] wand discs, [D..D+S-1] back-shell spheres, [D+S..D+2S-1] front-shell spheres.
    const std::size_t discCount = discs.size();
    const std::size_t sphereCount = spheres.size();
    const std::size_t totalInstances = discCount + sphereCount * 2U;

    std::vector<BubbleInstanceGpu> gpuInstances;
    gpuInstances.reserve(totalInstances);
    const auto pack_instance = [](const SoapBubbleInstance& b, bool isFront) {
        const Float3 velUnit = safe_unit(b.velDir, {1.0F, 0.0F, 0.0F});
        BubbleInstanceGpu g{};
        g.centerRadius = {b.center.x, b.center.y, b.center.z, b.radius};
        g.velWobble = {velUnit.x, velUnit.y, velUnit.z, b.wobble};
        g.ringPosRadius = {b.ringPos.x, b.ringPos.y, b.ringPos.z, b.ringRadius};
        g.attachPinchThickAge = {b.attach, b.pinchAge, b.baseThicknessNm, b.age01};
        g.phaseStretchFlags = {b.phase, b.stretch, b.flatDisc ? 1.0F : 0.0F, isFront ? 1.0F : 0.0F};
        g.neighborCenterRadius = {b.neighborCenter.x, b.neighborCenter.y, b.neighborCenter.z, b.neighborRadius};
        g.fluidMeta = {b.fluidSlot % kMaxFilmSlots, isFront ? 1U : 0U, b.flatDisc ? 1U : 0U, 0U};
        return g;
    };
    for (const SoapBubbleInstance& d : discs) gpuInstances.push_back(pack_instance(d, true));
    for (const SoapBubbleInstance& s : spheres) gpuInstances.push_back(pack_instance(s, false));
    for (const SoapBubbleInstance& s : spheres) gpuInstances.push_back(pack_instance(s, true));

    Slot& slot = slots_[frameIndex_++ % kFrames];
    if (!slot.constants) {
        if (!(slot.constants = device_->create_buffer({sizeof(BubbleFrameConstantsGpu), rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload, "player bubble constants", rhi::ResourceState::ShaderRead}, error))) {
            return false;
        }
    }
    const std::size_t neededBytes = totalInstances * sizeof(BubbleInstanceGpu);
    if (!slot.instances || slot.instanceCapacity < neededBytes) {
        device_->before_reuse();
        release_slot_groups(slot);
        std::string ignored;
        if (slot.instances) (void)device_->destroy_buffer(slot.instances, &ignored);
        const std::size_t allocBytes = std::max<std::size_t>(neededBytes, 64U * sizeof(BubbleInstanceGpu));
        if (!(slot.instances = device_->create_buffer({allocBytes, rhi::BufferUsage::Storage, rhi::MemoryDomain::Upload, "player bubble instances", rhi::ResourceState::ShaderRead}, error))) {
            return false;
        }
        slot.instanceCapacity = allocBytes;
    }

    BubbleFrameConstantsGpu cb{};
    cb.viewProjection = frame.viewProjection;
    cb.cameraPosTime = {frame.cameraPosition.x, frame.cameraPosition.y, frame.cameraPosition.z, frame.simTimeSeconds};
    const Float3 sunUnit = safe_unit(frame.sunDirection, {0.4F, 0.7F, 0.5F});
    cb.sunDirIntensity = {sunUnit.x, sunUnit.y, sunUnit.z, frame.sunIntensity};
    cb.sunColorEnvGain = {frame.sunColor.x, frame.sunColor.y, frame.sunColor.z, frame.environmentIntensity};
    cb.envParams = {frame.environmentRotationRadians, frame.maxSpecularLod, frame.exposureScale, 0.0F};
    cb.filmDims = {kFilmW, kFilmH, kMaxFilmSlots, filmSimPipeline_ ? 1U : 0U};

    if (!device_->write_buffer(slot.constants, 0U, std::as_bytes(std::span(&cb, 1U)), error) ||
        !device_->write_buffer(slot.instances, 0U, std::as_bytes(std::span(gpuInstances)), error)) {
        return false;
    }

    if (!slot.sphereGroup || slot.boundSkyCube != frame.skyCube || slot.boundFilmIndex != curFilm_) {
        device_->before_reuse();
        release_slot_groups(slot);
        const std::size_t filmBytes = static_cast<std::size_t>(kMaxFilmSlots) * kFilmW * kFilmH * 16U;
        const auto make_group = [&](const char* name, rhi::BufferHandle verts, std::size_t vertBytes) {
            rhi::BindGroupDesc gd;
            gd.layout = layout_;
            gd.debugName = name;
            gd.entries = {
                {0U, slot.constants, {}, 0U, sizeof(BubbleFrameConstantsGpu), {}},
                {1U, verts, {}, 0U, vertBytes, {}},
                {2U, slot.instances, {}, 0U, slot.instanceCapacity, {}},
                {3U, {}, lutView_, 0U, 0U, lutSampler_},
                {4U, {}, frame.skyCube, 0U, 0U, frame.skySampler},
                {5U, filmBuf_[curFilm_], {}, 0U, filmBytes, {}},
            };
            return device_->create_bind_group(gd, error);
        };
        const std::size_t sphereVertBytes = static_cast<std::size_t>(65U) * 97U * 16U;
        const std::size_t discVertBytes = static_cast<std::size_t>(34U) * 16U;
        if (!(slot.sphereGroup = make_group("player bubble sphere group", sphereVertices_, sphereVertBytes)) ||
            !(slot.discGroup = make_group("player bubble disc group", discVertices_, discVertBytes))) {
            return false;
        }
        slot.boundSkyCube = frame.skyCube;
        slot.boundFilmIndex = curFilm_;
    }

    const auto cmd = device_->begin_commands(rhi::QueueKind::Graphics, "player soap bubbles", error);
    if (!cmd) return false;
    if (!device_->transition_texture(cmd, texture_, rhi::ResourceState::ShaderRead, rhi::ResourceState::RenderTarget, error)) {
        return false;
    }

    rhi::RenderPassDesc pass;
    pass.debugName = "player soap bubbles";
    pass.colors.push_back({texture_, true, 0.0F, 0.0F, 0.0F, 0.0F});
    pass.depth = rhi::RenderPassDepthAttachment{frame.depth, false, 1.0F};
    if (!device_->begin_render_pass(cmd, pass, error)) return false;

    const rhi::Viewport vp{0.0F, 0.0F, static_cast<float>(frame.width), static_cast<float>(frame.height), 0.0F, 1.0F};
    const rhi::ScissorRect sc{0, 0, frame.width, frame.height};
    if (!device_->set_viewport(cmd, vp, error) || !device_->set_scissor(cmd, sc, error)) return false;

    // 1. Draw flat soap films stretched across dipped wand rings.
    if (discCount > 0U) {
        if (!device_->bind_graphics_pipeline(cmd, discPipeline_, error) ||
            !device_->bind_graphics_bind_group(cmd, 0U, slot.discGroup, error) ||
            !device_->bind_index_buffer(cmd, discIndices_, 0U, rhi::IndexFormat::Uint32, error) ||
            !device_->draw_indexed(cmd, discIndexCount_, static_cast<std::uint32_t>(discCount), 0U, 0, 0U, error)) {
            return false;
        }
    }

    // 2. Draw back-to-front soap bubbles: interior back shell then exterior front shell.
    if (sphereCount > 0U) {
        if (!device_->bind_index_buffer(cmd, sphereIndices_, 0U, rhi::IndexFormat::Uint32, error)) return false;
        for (std::size_t i = 0U; i < sphereCount; ++i) {
            const std::uint32_t backInst = static_cast<std::uint32_t>(discCount + i);
            const std::uint32_t frontInst = static_cast<std::uint32_t>(discCount + sphereCount + i);
            if (!device_->bind_graphics_pipeline(cmd, backPipeline_, error) ||
                !device_->bind_graphics_bind_group(cmd, 0U, slot.sphereGroup, error) ||
                !device_->draw_indexed(cmd, sphereIndexCount_, 1U, 0U, 0, backInst, error) ||
                !device_->bind_graphics_pipeline(cmd, frontPipeline_, error) ||
                !device_->bind_graphics_bind_group(cmd, 0U, slot.sphereGroup, error) ||
                !device_->draw_indexed(cmd, sphereIndexCount_, 1U, 0U, 0, frontInst, error)) {
                return false;
            }
        }
    }

    if (!device_->end_render_pass(cmd, error) ||
        !device_->transition_texture(cmd, texture_, rhi::ResourceState::RenderTarget, rhi::ResourceState::ShaderRead, error)) {
        return false;
    }

    if (!device_->submit(cmd, error)) return false;
    drawn_ = true;
    return true;
}

} // namespace dve::player
