#include "dve/cryo/snowflake_gpu.hpp"

#include "dve/cryo/snowflake_grow.hpp"
#include "dve/rhi/vulkan_device.hpp"
#include "snowflake_shader_blobs.hpp"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <stdexcept>

namespace dve::cryo {
namespace {

using namespace dve::rhi;

struct Card {
    VulkanDevice device{};
    BindGroupLayoutHandle layout{};
    BindGroupLayoutHandle picture_layout{};
    ComputePipelineHandle flux{}, update{}, picture{}, photons{};
    std::recursive_mutex busy{}; // recursive: a film draws the crystal while it is still growing
    std::string error{};

    bool ready() {
        if (device.status() != DeviceStatus::Ready) { error = device.device_loss_reason(); return false; }
        BindGroupLayoutDesc l;
        l.debugName = "snowflake";
        for (std::uint32_t i = 0; i < 8U; ++i)
            l.bindings.push_back({i, i >= 3U && i <= 5U ? BindingType::StorageBufferReadWrite : BindingType::StorageBufferReadOnly, ShaderStage::Compute});
        layout = device.create_bind_group_layout(l, &error);
        if (!layout) return false;
        const auto make = [&](const char* name, const char* entry, std::span<const std::byte> code) {
            ComputePipelineDesc p;
            p.debugName = name;
            p.entryPoint = entry;
            p.bytecode.assign(code.begin(), code.end());
            p.bindGroupLayouts = {layout};
            p.threadsX = p.threadsY = 8U;
            return device.create_compute_pipeline(p, &error);
        };
        flux = make("snowflake flux", "FluxMain", shader_blobs::snowflake_flux());
        update = make("snowflake update", "UpdateMain", shader_blobs::snowflake_update());
        BindGroupLayoutDesc pl;
        pl.debugName = "snowflake picture";
        for (std::uint32_t i = 0; i < 4U; ++i) pl.bindings.push_back({i, i >= 2U ? BindingType::StorageBufferReadWrite : BindingType::StorageBufferReadOnly, ShaderStage::Compute});
        picture_layout = device.create_bind_group_layout(pl, &error);
        if (!picture_layout) return false;
        ComputePipelineDesc p;
        p.debugName = p.entryPoint = "PictureMain";
        const auto code = shader_blobs::snowflake_picture();
        p.bytecode.assign(code.begin(), code.end());
        p.bindGroupLayouts = {picture_layout};
        p.threadsX = p.threadsY = 8U;
        picture = device.create_compute_pipeline(p, &error);
        ComputePipelineDesc h = p;
        h.debugName = h.entryPoint = "PhotonMain";
        const auto beams = shader_blobs::snowflake_photons();
        h.bytecode.assign(beams.begin(), beams.end());
        photons = device.create_compute_pipeline(h, &error);
        return flux && update && picture && photons;
    }
};

static_assert(sizeof(SnowflakeStep) == 16 * 4, "the shader reads SnowflakeStep as sixteen words");

class GpuStepper final : public SnowflakeStepper {
public:
    explicit GpuStepper(Card& card) : card_(card), lock_(card.busy) {}
    ~GpuStepper() override {
        card_.device.wait_idle();
        for (auto g : groups_) if (g) card_.device.destroy_bind_group(g);
        for (auto b : {params_, phi_[0], phi_[1], u_[0], u_[1], flux_, lut_, air_}) if (b) card_.device.destroy_buffer(b);
    }

    void start(int nx, int ny, int nz, const std::vector<float>& phi, const std::vector<float>& u) override {
        cells_ = static_cast<std::size_t>(nx) * ny * nz;
        const std::size_t one = cells_ * sizeof(float);
        params_ = buffer(sizeof(SnowflakeStep), "params");
        for (int i = 0; i < 2; ++i) {
            phi_[i] = buffer(one, "phi");
            u_[i] = buffer(one, "u");
            write(phi_[i], phi);
            write(u_[i], u);
        }
        flux_ = buffer(4U * one, "flux");
        write(flux_, std::vector<float>(4U * cells_, 0.0f));
        lut_ = buffer(96U * 64U * sizeof(AnisotropyLutTexel), "lut");
        air_ = buffer(static_cast<std::size_t>(nx) * ny * sizeof(float), "air");
        for (int i = 0; i < 2; ++i) {
            BindGroupDesc g;
            g.layout = card_.layout;
            g.debugName = "snowflake";
            const BufferHandle all[8]{params_, phi_[i], u_[i], phi_[1 - i], u_[1 - i], flux_, lut_, air_};
            const std::size_t bytes[8]{sizeof(SnowflakeStep), one, one, one, one, 4U * one, 96U * 64U * sizeof(AnisotropyLutTexel), static_cast<std::size_t>(nx) * ny * sizeof(float)};
            for (std::uint32_t b = 0; b < 8U; ++b) g.entries.push_back({b, all[b], {}, 0U, bytes[b]});
            groups_[i] = card_.device.create_bind_group(g, &card_.error);
            need(static_cast<bool>(groups_[i]));
        }
    }
    void set_surface(const AnisotropyLut& lut) override { write(lut_, lut.texels); }
    void set_air(const std::vector<float>& air) override { write(air_, air); }

    void run(const SnowflakeStep& s, int steps) override {
        write(params_, std::vector<SnowflakeStep>{s});
        auto& d = card_.device;
        const auto commands = d.begin_commands(QueueKind::Compute, "snowflake growth", &card_.error);
        need(static_cast<bool>(commands));
        const auto gx = static_cast<std::uint32_t>((s.x1 - s.x0 + 7) / 8), gy = static_cast<std::uint32_t>((s.y1 - s.y0 + 7) / 8), gz = static_cast<std::uint32_t>(s.z1 - s.z0);
        const auto settle = [&](BufferHandle b) { need(d.transition_buffer(commands, b, ResourceState::ShaderWrite, ResourceState::ShaderWrite, &card_.error)); };
        for (int i = 0; i < steps; ++i) {
            const int now = i & 1;
            need(d.bind_compute_bind_group(commands, 0U, groups_[now], &card_.error));
            need(d.dispatch(commands, card_.flux, gx, gy, gz, &card_.error));
            settle(flux_);
            need(d.dispatch(commands, card_.update, gx, gy, gz, &card_.error));
            settle(phi_[1 - now]);
            settle(u_[1 - now]);
        }
        const auto fence = d.submit(commands, &card_.error);
        need(static_cast<bool>(fence) && d.wait(fence, &card_.error));
    }
    void read(std::vector<float>& phi) override {
        phi.resize(cells_);
        need(card_.device.read_buffer(phi_[0], 0U, std::as_writable_bytes(std::span(phi)), &card_.error));
    }

private:
    Card& card_;
    std::unique_lock<std::recursive_mutex> lock_;
    std::size_t cells_{0};
    BufferHandle params_{}, phi_[2]{}, u_[2]{}, flux_{}, lut_{}, air_{};
    BindGroupHandle groups_[2]{};

    void need(bool ok) const {
        if (!ok) throw std::runtime_error("the graphics card could not grow the snowflake: " + card_.error);
    }
    BufferHandle buffer(std::size_t bytes, const char* name) {
        const auto b = card_.device.create_buffer({bytes, BufferUsage::Storage | BufferUsage::CopyDestination | BufferUsage::CopySource, MemoryDomain::DeviceLocal, name, ResourceState::ShaderWrite}, &card_.error);
        need(static_cast<bool>(b));
        return b;
    }
    template <class T> void write(BufferHandle b, const std::vector<T>& v) { need(card_.device.write_buffer(b, 0U, std::as_bytes(std::span(v)), &card_.error)); }
};

Card& the_card() {
    static Card card;
    return card;
}
bool card_ready() {
    static const bool ok = the_card().ready();
    return ok;
}

struct PictureParams {
    std::int32_t n[3]{}, width{}, height{}, row0{}, sample{}, samples{};
    float right[3]{}, view_height{}, up[3]{}, pad0{}, back[3]{}, pad1{}, backdrop[3]{}, pad2{};
    std::int32_t gem{};
    float fire{}, floor_z{}, floor_half{};
};
static_assert(sizeof(PictureParams) == 28 * 4);

} // namespace

void picture_snowflake(const SnowflakeField& f, const IcePicture& v, std::vector<std::uint8_t>& rgb) {
    if (!card_ready()) throw std::runtime_error("no graphics card to draw the snowflake with: " + the_card().error);
    Card& card = the_card();
    const std::lock_guard lock(card.busy);
    auto& d = card.device;
    const auto need = [&](bool ok) { if (!ok) throw std::runtime_error("the graphics card could not draw the snowflake: " + card.error); };
    PictureParams q;
    q.n[0] = f.nx; q.n[1] = f.ny; q.n[2] = f.nz;
    q.width = std::clamp(v.width, 16, 2048);
    q.height = std::clamp(v.height, 16, 2048);
    q.samples = std::clamp(v.gem ? 6 : v.samples, 1, 6);
    q.gem = v.gem ? 1 : 0;
    const auto finite_or = [](float x, float fallback) { return std::isfinite(x) ? x : fallback; };
    q.fire = std::clamp(finite_or(v.fire, 0.5f), 0.0f, 1.0f);
    const float frame_radius = finite_or(v.frame_radius, 0.0f), frame_half = finite_or(v.frame_half, 0.0f);
    const float wide = std::max(frame_radius > 0.0f ? frame_radius : f.radius / f.dx, 8.0f);
    q.floor_z = -((frame_half > 0.0f ? frame_half : f.half_height / f.dx) + 0.75f * wide);
    q.floor_half = 1.9f * wide;
    q.view_height = std::clamp(finite_or(v.view_height, 100.0f), 1.0f, 100000.0f);
    q.pad0 = finite_or(v.pan_right, 0.0f);
    q.pad1 = finite_or(v.pan_down, 0.0f);
    for (int i = 0; i < 3; ++i) q.backdrop[i] = std::clamp(finite_or(v.backdrop[i], 0.0f), 0.0f, 4.0f);
    const auto unit = [](float* a) {
        const float m = std::max({std::fabs(a[0]), std::fabs(a[1]), std::fabs(a[2]), 1.0e-6f});
        for (int i = 0; i < 3; ++i) a[i] /= m;
        const float l = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
        for (int i = 0; i < 3; ++i) a[i] /= std::max(l, 1.0e-6f);
    };
    const float toward[3] = {finite_or(v.toward_camera[0], 0.0f), finite_or(v.toward_camera[1], 0.0f), finite_or(v.toward_camera[2], 1.0f)};
    for (int i = 0; i < 3; ++i) q.back[i] = toward[i];
    unit(q.back);
    // right = world up (y) x back; fall back to z-axis up when viewing nearly along ±Y (e.g. upright columns).
    if (std::fabs(q.back[1]) > 0.999f) {
        q.right[0] = 1.0f; q.right[1] = 0.0f; q.right[2] = 0.0f;
    } else {
        q.right[0] = q.back[2]; q.right[1] = 0.0f; q.right[2] = -q.back[0];
        unit(q.right);
    }
    q.up[0] = q.back[1] * q.right[2] - q.back[2] * q.right[1];
    q.up[1] = q.back[2] * q.right[0] - q.back[0] * q.right[2];
    q.up[2] = q.back[0] * q.right[1] - q.back[1] * q.right[0];
    unit(q.up);
    const std::size_t pixels = static_cast<std::size_t>(q.width) * static_cast<std::size_t>(q.height);
    struct PictureCleanup {
        dve::rhi::VulkanDevice& dev;
        BindGroupHandle group{};
        BufferHandle params{}, phi{}, sum{}, caustic{};
        ~PictureCleanup() {
            dev.wait_idle();
            if (group) dev.destroy_bind_group(group);
            for (const auto b : {params, phi, sum, caustic})
                if (b) dev.destroy_buffer(b);
        }
    } res{d};
    const auto make = [&](std::size_t bytes) {
        const auto b = d.create_buffer({bytes, BufferUsage::Storage | BufferUsage::CopyDestination | BufferUsage::CopySource, MemoryDomain::DeviceLocal, "snowflake picture", ResourceState::ShaderWrite}, &card.error);
        need(static_cast<bool>(b));
        return b;
    };
    res.params = make(sizeof q);
    res.phi = make(f.phi.size() * sizeof(float));
    res.sum = make(pixels * 4U * sizeof(float));
    need(d.write_buffer(res.phi, 0U, std::as_bytes(std::span(f.phi)), &card.error));
    constexpr std::size_t floor_cells = 512U * 512U * 3U;
    res.caustic = make(floor_cells * sizeof(std::uint32_t));
    const std::vector<std::uint32_t> none(floor_cells, 0U);
    need(d.write_buffer(res.caustic, 0U, std::as_bytes(std::span(none)), &card.error));
    BindGroupDesc g;
    g.layout = card.picture_layout;
    g.entries = {{0U, res.params, {}, 0U, sizeof q}, {1U, res.phi, {}, 0U, f.phi.size() * sizeof(float)}, {2U, res.sum, {}, 0U, pixels * 4U * sizeof(float)}, {3U, res.caustic, {}, 0U, floor_cells * sizeof(std::uint32_t)}};
    res.group = d.create_bind_group(g, &card.error);
    need(static_cast<bool>(res.group));
    // a strip at a time, so that the card is never held for long
    const auto strip = [&](ComputePipelineHandle what, std::uint32_t groups_across, BufferHandle written) {
        need(d.write_buffer(res.params, 0U, std::as_bytes(std::span(&q, 1U)), &card.error));
        const auto commands = d.begin_commands(QueueKind::Compute, "snowflake picture", &card.error);
        need(static_cast<bool>(commands));
        need(d.bind_compute_bind_group(commands, 0U, res.group, &card.error));
        need(d.dispatch(commands, what, groups_across, 8U, 1U, &card.error));
        need(d.transition_buffer(commands, written, ResourceState::ShaderWrite, ResourceState::ShaderWrite, &card.error));
        const auto fence = d.submit(commands, &card.error);
        need(static_cast<bool>(fence) && d.wait(fence, &card.error));
    };
    if (v.gem) // first the lamp's light on the velvet, one colour after another
        for (q.sample = 0; q.sample < 3; ++q.sample)
            for (q.row0 = 0; q.row0 < 2048; q.row0 += 64) strip(card.photons, 2048U / 8U, res.caustic);
    for (q.sample = 0; q.sample < q.samples * q.samples; ++q.sample)
        for (q.row0 = 0; q.row0 < q.height; q.row0 += 64) strip(card.picture, static_cast<std::uint32_t>((q.width + 7) / 8), res.sum);
    std::vector<float> light(pixels * 4U);
    need(d.read_buffer(res.sum, 0U, std::as_writable_bytes(std::span(light)), &card.error));
    rgb.resize(pixels * 3U);
    for (std::size_t i = 0; i < pixels; ++i)
        for (std::size_t c = 0; c < 3U; ++c) {
            float x = light[4U * i + c] / std::max(light[4U * i + 3U], 1.0f);
            if (!std::isfinite(x)) x = 0.0f; // a NaN cast to a byte would be undefined
            if (x > 0.7f) x = 0.7f + 0.3f * std::tanh((x - 0.7f) / 0.3f); // bright glints roll off and do not clip
            x = x <= 0.0031308f ? 12.92f * x : 1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f;
            rgb[3U * i + c] = static_cast<std::uint8_t>(std::clamp(x, 0.0f, 1.0f) * 255.0f + 0.5f);
        }
}

bool use_snowflake_gpu(std::string* why) {
    Card& card = the_card();
    const bool ok = card_ready();
    if (!ok) {
        if (why != nullptr) *why = card.error;
        return false;
    }
    set_snowflake_stepper_factory([] { return std::unique_ptr<SnowflakeStepper>(new GpuStepper(the_card())); });
    return true;
}

} // namespace dve::cryo
