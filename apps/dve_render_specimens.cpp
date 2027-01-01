// Draws mineral specimens on the GPU through DVE's own Vulkan layer.
//   dve_render_specimens <crystal_specimen.spv> <out folder> <height> <samples> [name ...]
//                        [--set dial=value ...] [--tag text] [--game] [--seed n] [--uv] [--voxels size] [--aspect w/h] [--exr]
//                        [--noise simple|intel|off] [--oidn folder]
//   dve_render_specimens <crystal_specimen.spv> <out folder> <height> <samples> --graph file.graph node ...
//                        [--cell metres] [--refine 0..3] [--view x y z] [--zoom height] [--voxels metres] [--game]
// Without --game: film preset, <samples> light paths per pixel. With --game: real-time preset,
// <samples> blended frames; the other shaders are read from the same folder.
#ifdef DVE_HAVE_SNOWFLAKE_GPU
#include "dve/cryo/snowflake_gpu.hpp"
#endif
#include "dve/geology/mineral_controls.hpp"
#include "dve/geology/mineral_specimens.hpp"
#include "dve/geology/solid_graph.hpp"
#include "dve/render/image_denoiser.hpp"
#include "dve/rhi/vulkan_device.hpp"

#include <bit>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>

using namespace dve::geo;
using namespace dve::rhi;

namespace {
struct Pipeline {
    VulkanDevice device{};
    BindGroupLayoutHandle layout{};
    ComputePipelineHandle pipeline{};
    std::string error{};
    void need(bool ok, const char* what) const { if (!ok) throw std::runtime_error(std::string(what) + ": " + error); }
};

struct Uploads {
    Pipeline& g;
    std::vector<BufferHandle> all{};
    BufferHandle buffer(const void* data, std::size_t bytes, MemoryDomain where, BufferUsage extra = BufferUsage::NoUsage) {
        BufferDesc desc{};
        desc.bytes = bytes;
        desc.usage = BufferUsage::Storage | BufferUsage::CopySource | BufferUsage::CopyDestination | extra;
        desc.memory = where;
        desc.initialState = ResourceState::ShaderRead;
        const auto h = g.device.create_buffer(desc, &g.error);
        g.need(static_cast<bool>(h), "Buffer");
        if (data != nullptr) g.need(g.device.write_buffer(h, 0, {static_cast<const std::byte*>(data), bytes}, &g.error), "Upload");
        all.push_back(h);
        return h;
    }
    // Scene data belongs in video memory: fill an upload buffer, copy it across
    std::pair<BufferHandle, std::size_t> local(const auto& v, BufferUsage extra = BufferUsage::NoUsage) {
        auto& d = g.device;
        const std::size_t bytes = std::max<std::size_t>(16, v.size() * sizeof(v[0]));
        const auto staging = buffer(nullptr, bytes, MemoryDomain::Upload);
        g.need(d.write_buffer(staging, 0, std::as_bytes(std::span(v)), &g.error), "Upload");
        const auto h = buffer(nullptr, bytes, MemoryDomain::DeviceLocal, extra);
        const auto c = d.begin_commands(QueueKind::Compute, "Upload specimen", &g.error);
        g.need(d.transition_buffer(c, staging, ResourceState::ShaderRead, ResourceState::CopySource, &g.error) && d.transition_buffer(c, h, ResourceState::ShaderRead, ResourceState::CopyDestination, &g.error) &&
                   d.copy_buffer(c, staging, 0, h, 0, bytes, &g.error) && d.transition_buffer(c, h, ResourceState::CopyDestination, ResourceState::ShaderRead, &g.error), "Copy");
        g.need(d.wait(d.submit(c, &g.error), &g.error), "Copy");
        return {h, bytes};
    }
};

std::vector<std::byte> read_shader(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> code((std::istreambuf_iterator<char>(in)), {});
    if (code.empty()) throw std::runtime_error("Cannot read shader " + path.string());
    std::vector<std::byte> out(code.size());
    std::memcpy(out.data(), code.data(), code.size());
    return out;
}

// DVE's ACES curve (shaders/common/tonemap_curves.hlsli)
float tone(float x) { x = std::max(x, 0.0f); return std::clamp(x * (2.51f * x + 0.03f) / (x * (2.43f * x + 0.59f) + 0.14f), 0.0f, 1.0f); }

// Removes sampling noise: averages neighbours that face the same way and differ by no more than the measured noise
std::vector<std::array<float, 4>> clean(const std::vector<std::array<float, 4>>& in, int w, int h) {
    const std::size_t n = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    struct P { Vec3 c, n; float var; };
    std::vector<P> a(n), b(n);
    const auto bright = [](Vec3 c) { return 0.30f * c.x + 0.55f * c.y + 0.15f * c.z; };
    for (std::size_t i = 0; i < n; ++i) {
        const float k = 1.0f / std::max(in[i][3], 1.0f);
        a[i].c = Vec3{in[i][0], in[i][1], in[i][2]} * k;
        a[i].n = Vec3{in[n + i][0], in[n + i][1], in[n + i][2]} * k;
        const float m = bright(a[i].c);
        a[i].var = std::max(0.0f, in[n + i][3] * k - m * m) * k;
    }
    const std::array<float, 3> kernel{0.375f, 0.25f, 0.0625f};
    for (int step = 1; step <= 4; step *= 2) {
        build_detail::for_slices(h, 8U, [&](int y) {
            for (int x = 0; x < w; ++x) {
                const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
                const P& p = a[i];
                float var = 0.0f, count = 0.0f;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if (x + dx >= 0 && y + dy >= 0 && x + dx < w && y + dy < h) { var += a[static_cast<std::size_t>(y + dy) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x + dx)].var; count += 1.0f; }
                const float noise = 2.2f * std::sqrt(var / count) + 1.0e-4f, lp = bright(p.c);
                Vec3 sum{};
                float total = 0.0f, spread = 0.0f;
                for (int dy = -2; dy <= 2; ++dy)
                    for (int dx = -2; dx <= 2; ++dx) {
                        const int u = x + dx * step, v = y + dy * step;
                        if (u < 0 || v < 0 || u >= w || v >= h) continue;
                        const P& q = a[static_cast<std::size_t>(v) * static_cast<std::size_t>(w) + static_cast<std::size_t>(u)];
                        const Vec3 e = p.n - q.n;
                        const float k = kernel[static_cast<std::size_t>(std::abs(dx))] * kernel[static_cast<std::size_t>(std::abs(dy))] * std::exp(-24.0f * dot3(e, e) - std::abs(bright(q.c) - lp) / noise);
                        sum = sum + q.c * k;
                        total += k;
                        spread += k * k * q.var;
                    }
                b[i] = {sum * (1.0f / total), p.n, spread / (total * total)};
            }
        });
        std::swap(a, b);
    }
    std::vector<std::array<float, 4>> out(n);
    for (std::size_t i = 0; i < n; ++i) out[i] = {a[i].c.x, a[i].c.y, a[i].c.z, 1.0f};
    return out;
}

// The same with Intel's trained network, guided by the first surface's colour and direction
std::vector<std::array<float, 4>> clean_with(dve::render::ImageDenoiser& denoiser, const std::vector<std::array<float, 4>>& in, std::uint32_t w, std::uint32_t h, float exposure) {
    const std::size_t n = static_cast<std::size_t>(w) * h;
    std::array<std::vector<dve::Float3>, 3> part; // colour, normal, albedo
    for (std::size_t k = 0; k < 3U; ++k) {
        part[k].resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            const float each = 1.0f / std::max(in[i][3], 1.0f);
            const auto& v = in[k * n + i];
            part[k][i] = {v[0] * each, v[1] * each, v[2] * each};
        }
    }
    std::vector<dve::Float3> clear(n);
    std::string why;
    if (!denoiser.denoise({w, h, part[0], part[2], part[1]}, clear, exposure, &why)) throw std::runtime_error(why);
    std::vector<std::array<float, 4>> out(n);
    for (std::size_t i = 0; i < n; ++i) out[i] = {clear[i].x, clear[i].y, clear[i].z, 1.0f};
    return out;
}

// Plain 32-bit float OpenEXR, linear light, for grading in film tools
void write_exr(const std::filesystem::path& path, const std::vector<std::array<float, 4>>& px, std::uint32_t w, std::uint32_t h, float exposure) {
    std::string head("\x76\x2f\x31\x01\x02\0\0\0", 8);
    const auto num = [](auto v) { return std::string(reinterpret_cast<const char*>(&v), sizeof v); };
    const auto field = [&](const char* name, const char* type, const std::string& data) { head += std::string(name) + '\0' + type + '\0' + num(static_cast<std::int32_t>(data.size())) + data; };
    std::string channels;
    for (const char* c : {"B", "G", "R"}) channels += std::string(c) + '\0' + num(std::int32_t{2}) + num(std::int32_t{0}) + num(std::int32_t{1}) + num(std::int32_t{1});
    const std::string box = num(std::int32_t{0}) + num(std::int32_t{0}) + num(static_cast<std::int32_t>(w) - 1) + num(static_cast<std::int32_t>(h) - 1);
    field("channels", "chlist", channels + '\0');
    field("compression", "compression", std::string(1, '\0'));
    field("dataWindow", "box2i", box);
    field("displayWindow", "box2i", box);
    field("lineOrder", "lineOrder", std::string(1, '\0'));
    field("pixelAspectRatio", "float", num(1.0f));
    field("screenWindowCenter", "v2f", num(0.0f) + num(0.0f));
    field("screenWindowWidth", "float", num(1.0f));
    head += '\0';
    std::ofstream file(path, std::ios::binary);
    file << head;
    const std::uint64_t first = head.size() + 8ULL * h, row = 8ULL + 12ULL * w;
    for (std::uint32_t y = 0; y < h; ++y) file << num(first + row * y);
    std::vector<float> line(static_cast<std::size_t>(w) * 3U);
    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x)
            for (std::size_t c = 0; c < 3; ++c) line[c * w + x] = px[static_cast<std::size_t>(y) * w + x][2U - c] * exposure;
        file << num(static_cast<std::int32_t>(y)) << num(static_cast<std::int32_t>(line.size() * 4U));
        file.write(reinterpret_cast<const char*>(line.data()), static_cast<std::streamsize>(line.size() * 4U));
    }
}

void write_ppm(const std::filesystem::path& path, const std::vector<std::array<float, 4>>& px, std::uint32_t w, std::uint32_t h, float exposure) {
    std::vector<std::uint8_t> rgb;
    for (std::size_t i = 0; i < static_cast<std::size_t>(w) * h; ++i)
        for (std::size_t k = 0; k < 3; ++k) rgb.push_back(build_detail::to_srgb8(tone(px[i][k] * exposure)));
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << w << ' ' << h << "\n255\n";
    file.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
}

struct Shot { std::uint32_t width{0U}, height{0U}, samples{1U}; float voxel{0.0f}; bool exr{false}; dve::render::ImageDenoiser* denoiser{nullptr}; bool raw{false}; };

double draw(Pipeline& g, const SpecimenScene& s, const RenderPreset& preset, const Shot& shot, const std::filesystem::path& out) {
    const std::uint32_t width = shot.width, height = shot.height, samples = shot.samples;
    const float voxel = shot.voxel;
    auto& d = g.device;
    const SpecimenBuffers b = pack_specimen(s);
    std::vector<std::uint32_t> cells(1);
    SpecimenFrameGPU f = pack_specimen_frame(s, preset, width, height);
    if (voxel > 0.0f) {
        const SpecimenVoxels v = specimen_voxels(s, voxel);
        cells = v.cells;
        f.grid[0] = v.nx; f.grid[1] = v.ny; f.grid[2] = v.nz; f.grid[3] = 1;
        f.grid_box[0] = v.origin.x; f.grid_box[1] = v.origin.y; f.grid_box[2] = v.origin.z; f.grid_box[3] = voxel;
    }

    Uploads u{g, {}};
    const auto upload = [&](const void* data, std::size_t bytes, MemoryDomain where) { return u.buffer(data, bytes, where); };
    const auto scene = [&](const auto& v) { return u.local(v); };
    std::vector<BindGroupEntry> entries;
    const auto bind = [&](std::pair<BufferHandle, std::size_t> p) { entries.push_back({static_cast<std::uint32_t>(entries.size()), p.first, {}, 0, p.second, {}}); };
    bind(scene(b.nodes)); bind(scene(b.refs)); bind(scene(b.prims)); bind(scene(b.planes)); bind(scene(b.tris)); bind(scene(b.materials));
    const auto frame = upload(&f, sizeof f, MemoryDomain::Upload);
    bind({frame, sizeof f});
    bind(scene(cells));
    const std::size_t image_bytes = static_cast<std::size_t>(width) * height * 48U;
    const auto image = upload(nullptr, image_bytes, MemoryDomain::DeviceLocal);
    bind({image, image_bytes});
    BindGroupDesc gd{};
    gd.layout = g.layout;
    gd.entries = entries;
    const auto group = d.create_bind_group(gd, &g.error);
    g.need(static_cast<bool>(group), "Bind group");

    // Short dispatches keep the desktop responsive: aim for about 0.15 s each
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    std::uint32_t rows = 32;
    for (std::uint32_t done = 0; done < samples; ++done) {
        for (std::uint32_t y = 0; y < height;) {
            const std::uint32_t n = std::min(rows, height - y);
            f.image[2] = done;
            f.image[3] = 1;
            f.tile[0] = y;
            f.tile[1] = n;
            g.need(d.write_buffer(frame, 0, std::as_bytes(std::span(&f, 1)), &g.error), "Frame");
            const auto t0 = Clock::now();
            const auto c = d.begin_commands(QueueKind::Compute, "Trace specimen", &g.error);
            g.need(d.bind_compute_bind_group(c, 0, group, &g.error) && d.dispatch(c, g.pipeline, (width + 7) / 8, (n + 7) / 8, 1, &g.error), "Trace");
            g.need(d.wait(d.submit(c, &g.error), &g.error), "Trace");
            const double sec = std::chrono::duration<double>(Clock::now() - t0).count();
            y += n;
            if (n == rows) rows = static_cast<std::uint32_t>(std::clamp(0.15 / std::max(sec, 1e-4) * rows, 8.0, static_cast<double>(height)));
            rows = std::max(8U, rows / 8U * 8U);
        }
    }
    const double seconds = std::chrono::duration<double>(Clock::now() - start).count();

    std::vector<std::array<float, 4>> px(static_cast<std::size_t>(width) * height * 3U);
    const auto back = upload(nullptr, image_bytes, MemoryDomain::Readback);
    const auto c = d.begin_commands(QueueKind::Compute, "Read picture", &g.error);
    g.need(d.transition_buffer(c, image, ResourceState::ShaderRead, ResourceState::CopySource, &g.error) && d.transition_buffer(c, back, ResourceState::ShaderRead, ResourceState::CopyDestination, &g.error) && d.copy_buffer(c, image, 0, back, 0, image_bytes, &g.error), "Read");
    g.need(d.wait(d.submit(c, &g.error), &g.error) && d.read_buffer(back, 0, std::as_writable_bytes(std::span(px)), &g.error), "Read");
    if (shot.raw) {
        px.resize(static_cast<std::size_t>(width) * height);
        for (auto& p : px) p = {p[0] / std::max(p[3], 1.0f), p[1] / std::max(p[3], 1.0f), p[2] / std::max(p[3], 1.0f), 1.0f};
    } else if (shot.denoiser != nullptr) px = clean_with(*shot.denoiser, px, width, height, s.exposure);
    else px = clean(px, static_cast<int>(width), static_cast<int>(height));
    write_ppm(out, px, width, height, s.exposure);
    if (shot.exr) write_exr(std::filesystem::path(out).replace_extension(".exr"), px, width, height, s.exposure);
    d.wait_idle();
    d.destroy_bind_group(group);
    for (const auto h : u.all) d.destroy_buffer(h);
    return seconds;
}

// ---- game preset ---------------------------------------------------------------
struct GameTiming { double bake_ms{0.0}, frame_ms{0.0}, mirror_ms{0.0}; std::size_t triangles{0U}; };

class GamePreset {
public:
    GamePreset(Pipeline& g, const std::filesystem::path& folder) : g_(g) {
        auto& d = g.device;
        BindGroupLayoutDesc bake{}, draw{};
        for (std::uint32_t i = 0; i < 10; ++i) bake.bindings.push_back({i, i == 9 ? BindingType::StorageBufferReadWrite : BindingType::StorageBufferReadOnly, ShaderStage::Compute});
        for (std::uint32_t i = 0; i < 11; ++i) draw.bindings.push_back({i, i >= 9 ? BindingType::SampledImage : BindingType::StorageBufferReadOnly, ShaderStage::Vertex | ShaderStage::Fragment});
        bake_layout_ = d.create_bind_group_layout(bake, &g.error);
        layout_ = d.create_bind_group_layout(draw, &g.error);
        g.need(bake_layout_ && layout_, "Game layout");
        ComputePipelineDesc c{};
        c.bytecode = read_shader(folder / "crystal_bake.spv");
        c.bindGroupLayouts = {bake_layout_};
        c.threadsX = 64;
        bake_ = d.create_compute_pipeline(c, &g.error);
        g.need(static_cast<bool>(bake_), "Bake shader");
        const auto pipe = [&](const char* vs, const char* ps, bool mesh) {
            GraphicsPipelineDesc p{};
            p.debugName = ps;
            p.vertexEntryPoint = vs;
            p.fragmentEntryPoint = ps;
            p.vertexBytecode = read_shader(folder / (std::string("crystal_game.") + vs + ".spv"));
            p.fragmentBytecode = read_shader(folder / (std::string("crystal_game.") + ps + ".spv"));
            p.bindGroupLayouts = {layout_};
            if (std::strcmp(ps, "PsDepth") == 0) p.colorFormat.reset();
            else p.colorFormats = {TextureFormat::RGBA16Float};
            p.cullMode = CullMode::Disabled; // the mirrored pass turns triangles around
            p.depthTest = p.depthWrite = mesh;
            if (mesh) {
                p.vertexBuffer = VertexBufferLayoutDesc{sizeof(GameVertex), false};
                p.vertexAttributes = {{0, VertexFormat::Float4, 0}, {1, VertexFormat::Float4, 16}};
            }
            const auto h = d.create_graphics_pipeline(p, &g.error);
            g.need(static_cast<bool>(h), ps);
            return h;
        };
        solid_ = pipe("VsMesh", "PsSolid", true);
        depth_ = pipe("VsMesh", "PsDepth", true);
        clear_ = pipe("VsMesh", "PsClear", true);
        backdrop_ = pipe("VsFull", "PsBackdrop", false);
        copy_ = pipe("VsFull", "PsCopy", false);
    }

    GameTiming draw(const SpecimenScene& s, const RenderPreset& preset, const Shot& shot, const std::filesystem::path& out) {
        auto& d = g_.device;
        GameTiming time{};
        Uploads u{g_, {}};
        SpecimenBuffers b = pack_specimen(s);
        const auto parents = specimen_parents(s);
        for (std::size_t i = 0; i < parents.size(); ++i) b.prims[i].pad = std::bit_cast<float>(parents[i]);
        SpecimenFrameGPU f = pack_specimen_frame(s, preset, shot.width, shot.height);
        GameMesh mesh{};
        if (shot.voxel > 0.0f) {
            const SpecimenVoxels v = specimen_voxels(s, shot.voxel);
            mesh = specimen_voxel_mesh(s, v);
            f.grid[3] = 1U;
            f.grid_box[3] = shot.voxel;
        } else mesh = specimen_game_mesh(s);
        time.triangles = mesh.indices.size() / 3U;
        const BakePoints points = specimen_bake_points(s, mesh);
        f.floor_map[0] = points.floor_x; f.floor_map[1] = points.floor_z; f.floor_map[2] = points.floor_step; f.floor_map[3] = static_cast<float>(points.floor_side);
        f.baked[0] = points.first_crystal; f.baked[1] = points.first_floor;

        std::vector<BindGroupEntry> common;
        const auto bind = [](std::vector<BindGroupEntry>& e, std::pair<BufferHandle, std::size_t> p) { e.push_back({static_cast<std::uint32_t>(e.size()), p.first, {}, 0, p.second, {}}); };
        bind(common, u.local(b.nodes)); bind(common, u.local(b.refs)); bind(common, u.local(b.prims)); bind(common, u.local(b.planes)); bind(common, u.local(b.tris)); bind(common, u.local(b.materials));
        const auto baked = std::pair{u.buffer(nullptr, points.points.size() * 32U, MemoryDomain::DeviceLocal), points.points.size() * 32U};
        const auto none = u.local(std::vector<std::uint32_t>(4));
        const auto group = [&](BindGroupLayoutHandle layout, const std::vector<BindGroupEntry>& e) {
            BindGroupDesc gd{};
            gd.layout = layout;
            gd.entries = e;
            const auto h = d.create_bind_group(gd, &g_.error);
            g_.need(static_cast<bool>(h), "Bind group");
            groups_.push_back(h);
            return h;
        };
        const auto pool = d.create_timestamp_query_pool(3, "Game preset", &g_.error);
        const double tick = d.capabilities().timestampPeriodNanoseconds * 1.0e-6;
        std::array<std::uint64_t, 3> ticks{};
        { // measure how open every point is
            const auto frame = u.buffer(nullptr, sizeof f, MemoryDomain::Upload);
            auto e = common;
            bind(e, {frame, sizeof f}); bind(e, none); bind(e, u.local(points.points)); bind(e, baked);
            const auto set = group(bake_layout_, e);
            const auto count = static_cast<std::uint32_t>(points.points.size());
            for (std::uint32_t at = 0; at < count; at += 65536U) {
                SpecimenFrameGPU q = f;
                q.image[0] = count;
                q.tile[0] = at;
                q.tile[1] = std::min(65536U, count - at);
                g_.need(d.write_buffer(frame, 0, std::as_bytes(std::span(&q, 1)), &g_.error), "Frame");
                const auto c = d.begin_commands(QueueKind::Compute, "Bake openness", &g_.error);
                g_.need(d.write_timestamp(c, pool, 0, &g_.error) && d.bind_compute_bind_group(c, 0, set, &g_.error) && d.dispatch(c, bake_, (q.tile[1] + 63U) / 64U, 1, 1, &g_.error) && d.write_timestamp(c, pool, 1, &g_.error), "Bake");
                g_.need(d.wait(d.submit(c, &g_.error), &g_.error) && d.resolve_timestamps(pool, 0, std::span(ticks).first(2), &g_.error), "Bake");
                time.bake_ms += static_cast<double>(ticks[1] - ticks[0]) * tick;
            }
        }

        struct Target { TextureHandle color[2]{}, depth{}; TextureViewHandle view[2]{}; std::uint32_t w{0U}, h{0U}; BufferHandle frame{}; BindGroupHandle set{}; bool used{false}; };
        const auto texture = [&](TextureFormat format, std::uint32_t w, std::uint32_t h) {
            TextureDesc t{};
            t.format = format;
            t.width = w;
            t.height = h;
            t.usage = format == TextureFormat::D32Float ? TextureUsage::DepthStencil : TextureUsage::RenderTarget | TextureUsage::Sampled | TextureUsage::CopySource;
            const auto x = d.create_texture(t, &g_.error);
            g_.need(static_cast<bool>(x), "Texture");
            textures_.push_back(x);
            return x;
        };
        const auto target = [&](std::uint32_t w, std::uint32_t h) {
            Target t{};
            t.w = w;
            t.h = h;
            for (int i = 0; i < 2; ++i) {
                t.color[i] = texture(TextureFormat::RGBA16Float, w, h);
                TextureViewDesc v{};
                v.texture = t.color[i];
                t.view[i] = d.create_texture_view(v, &g_.error);
                g_.need(static_cast<bool>(t.view[i]), "Texture view");
                views_.push_back(t.view[i]);
            }
            t.depth = texture(TextureFormat::D32Float, w, h);
            t.frame = u.buffer(nullptr, sizeof f, MemoryDomain::Upload);
            return t;
        };
        const bool reflects = s.floor_reflect > 0.0f;
        const auto part = [&](std::uint32_t n) { return std::max(8U, static_cast<std::uint32_t>(static_cast<float>(n) * preset.mirror_scale)); };
        Target mirror = target(part(shot.width), part(shot.height)), main = target(shot.width, shot.height);
        const auto spare = target(8, 8);
        const auto wire = [&](Target& t, const Target& reflection) {
            auto e = common;
            bind(e, {t.frame, sizeof f}); bind(e, none); bind(e, baked);
            e.push_back({9U, {}, t.view[0], 0, 0, {}});
            e.push_back({10U, {}, reflection.view[1], 0, 0, {}});
            t.set = group(layout_, e);
        };
        wire(mirror, spare);
        wire(main, mirror);
        const auto vertices = u.local(mesh.vertices, BufferUsage::Vertex), indices = u.local(mesh.indices, BufferUsage::Index), corner = u.local(std::vector<std::uint32_t>{0U, 1U, 2U}, BufferUsage::Index);
        const auto turn = [&](CommandListHandle c, TextureHandle t, ResourceState from, ResourceState to) { g_.need(d.transition_texture(c, t, from, to, &g_.error), "Transition"); };
        const auto view = [&](CommandListHandle c, Target& t) {
            const auto color_before = t.used ? ResourceState::ShaderRead : ResourceState::Undefined;
            for (const auto x : t.color) turn(c, x, color_before, ResourceState::RenderTarget);
            if (!t.used) turn(c, t.depth, ResourceState::Undefined, ResourceState::DepthWrite);
            t.used = true;
            for (int pass = 0; pass < 2; ++pass) { // solid minerals, then clear crystals over a copy
                const std::uint32_t first = pass == 0 ? 0U : mesh.solid_count, count = (pass == 0 ? mesh.solid_count : static_cast<std::uint32_t>(mesh.indices.size())) - first;
                if (count != 0U) { // depth first, so only the nearest surface is shaded
                    RenderPassDesc z{};
                    z.depth = RenderPassDepthAttachment{t.depth, pass == 0, 1.0f};
                    g_.need(d.begin_render_pass(c, z, &g_.error) && d.set_viewport(c, {0, 0, static_cast<float>(t.w), static_cast<float>(t.h), 0, 1}, &g_.error) && d.set_scissor(c, {0, 0, t.w, t.h}, &g_.error) &&
                                d.bind_graphics_pipeline(c, depth_, &g_.error) && d.bind_graphics_bind_group(c, 0, t.set, &g_.error) && d.bind_vertex_buffer(c, 0, vertices.first, 0, sizeof(GameVertex), &g_.error) &&
                                d.bind_index_buffer(c, indices.first, 0, IndexFormat::Uint32, &g_.error) && d.draw_indexed(c, count, 1, first, 0, 0, &g_.error) && d.end_render_pass(c, &g_.error), "Depth");
                }
                RenderPassDesc r{};
                r.colors = {{t.color[pass], true, 0.0f, 0.0f, 0.0f, 0.0f}};
                r.depth = RenderPassDepthAttachment{t.depth, pass == 0 && count == 0U, 1.0f};
                g_.need(d.begin_render_pass(c, r, &g_.error) && d.set_viewport(c, {0, 0, static_cast<float>(t.w), static_cast<float>(t.h), 0, 1}, &g_.error) && d.set_scissor(c, {0, 0, t.w, t.h}, &g_.error) &&
                            d.bind_graphics_pipeline(c, pass == 0 ? backdrop_ : copy_, &g_.error) && d.bind_graphics_bind_group(c, 0, t.set, &g_.error) && d.bind_index_buffer(c, corner.first, 0, IndexFormat::Uint32, &g_.error) && d.draw_indexed(c, 3, 1, 0, 0, 0, &g_.error), "Backdrop");
                if (count != 0U)
                    g_.need(d.bind_graphics_pipeline(c, pass == 0 ? solid_ : clear_, &g_.error) && d.bind_graphics_bind_group(c, 0, t.set, &g_.error) && d.bind_vertex_buffer(c, 0, vertices.first, 0, sizeof(GameVertex), &g_.error) &&
                                d.bind_index_buffer(c, indices.first, 0, IndexFormat::Uint32, &g_.error) && d.draw_indexed(c, count, 1, first, 0, 0, &g_.error), "Mesh");
                g_.need(d.end_render_pass(c, &g_.error), "Pass");
                turn(c, t.color[pass], ResourceState::RenderTarget, ResourceState::ShaderRead);
            }
        };
        { // the spare picture is only there to fill an unused slot
            const auto c = d.begin_commands(QueueKind::Graphics, "Prepare", &g_.error);
            for (const auto x : spare.color) turn(c, x, ResourceState::Undefined, ResourceState::ShaderRead);
            if (!reflects) { for (const auto x : mirror.color) turn(c, x, ResourceState::Undefined, ResourceState::ShaderRead); }
            g_.need(d.wait(d.submit(c, &g_.error), &g_.error), "Prepare");
        }
        const auto halton = [](std::uint32_t i, std::uint32_t base) { float r = 0.0f, k = 1.0f; for (; i > 0U; i /= base) { k /= static_cast<float>(base); r += k * static_cast<float>(i % base); } return r; };
        const std::size_t n = static_cast<std::size_t>(shot.width) * shot.height;
        std::vector<std::array<float, 4>> sum(n);
        std::vector<std::uint16_t> half(n * 4U);
        std::vector<double> frames, mirrors;
        const std::uint32_t timed = 24U, total = timed + shot.samples; // the last frames are blended, as temporal anti-aliasing does
        for (std::uint32_t k = 0; k < total; ++k) {
            for (Target* t : {&mirror, &main}) {
                SpecimenFrameGPU q = f;
                q.image[0] = t->w;
                q.image[1] = t->h;
                q.quality[3] = t == &mirror ? 1U : 0U;
                q.lens[0] = (2.0f * halton(k + 1U, 2U) - 1.0f) / static_cast<float>(t->w);
                q.lens[1] = (2.0f * halton(k + 1U, 3U) - 1.0f) / static_cast<float>(t->h);
                g_.need(d.write_buffer(t->frame, 0, std::as_bytes(std::span(&q, 1)), &g_.error), "Frame");
            }
            const auto c = d.begin_commands(QueueKind::Graphics, "Game frame", &g_.error);
            g_.need(d.write_timestamp(c, pool, 0, &g_.error), "Time");
            if (reflects) view(c, mirror);
            g_.need(d.write_timestamp(c, pool, 1, &g_.error), "Time");
            view(c, main);
            g_.need(d.write_timestamp(c, pool, 2, &g_.error), "Time");
            g_.need(d.wait(d.submit(c, &g_.error), &g_.error) && d.resolve_timestamps(pool, 0, ticks, &g_.error), "Frame");
            if (k < timed) { frames.push_back(static_cast<double>(ticks[2] - ticks[0]) * tick); mirrors.push_back(static_cast<double>(ticks[1] - ticks[0]) * tick); continue; }
            g_.need(d.read_texture(main.color[1], 0, 0, std::as_writable_bytes(std::span(half)), shot.width * 8U, &g_.error), "Read");
            for (std::size_t i = 0; i < n; ++i)
                for (std::size_t a = 0; a < 3; ++a) {
                    const std::uint16_t v = half[i * 4U + a];
                    const int e = (v >> 10) & 31;
                    const float x = e == 31 ? 0.0f : (e == 0 ? std::ldexp(static_cast<float>(v & 1023), -24) : std::ldexp(static_cast<float>((v & 1023) | 1024), e - 25));
                    sum[i][a] += (v & 0x8000U ? 0.0f : std::min(x, 40.0f)) / static_cast<float>(shot.samples);
                }
        }
        std::sort(frames.begin(), frames.end());
        std::sort(mirrors.begin(), mirrors.end());
        time.frame_ms = frames[frames.size() / 2U];
        time.mirror_ms = mirrors[mirrors.size() / 2U];
        write_ppm(out, sum, shot.width, shot.height, s.exposure);
        d.wait_idle();
        for (const auto h : groups_) d.destroy_bind_group(h);
        for (const auto h : views_) d.destroy_texture_view(h);
        for (const auto h : textures_) d.destroy_texture(h);
        for (const auto h : u.all) d.destroy_buffer(h);
        d.destroy_timestamp_query_pool(pool);
        groups_.clear();
        views_.clear();
        textures_.clear();
        return time;
    }

private:
    Pipeline& g_;
    BindGroupLayoutHandle bake_layout_{}, layout_{};
    ComputePipelineHandle bake_{};
    GraphicsPipelineHandle solid_{}, depth_{}, clear_{}, backdrop_{}, copy_{};
    std::vector<BindGroupHandle> groups_{};
    std::vector<TextureViewHandle> views_{};
    std::vector<TextureHandle> textures_{};
};
// Soft daylight on a white table, for sections, cores and hand samples
void photo_table(SpecimenScene& s, float zoom) {
    specimen_detail::studio_lights(s, 0.80f, 0.35f, 0.0f, 0.38f);
    const auto [lo, hi] = specimen_bounds(s);
    if (zoom > 0.0f) s.view_height = zoom;
    specimen_detail::white_table(s, lo.y - 0.002f, 0.12f);
    s.ambient = {0.17f, 0.18f, 0.20f};
}

#ifdef DVE_HAVE_SNOWFLAKE_GPU
// The film look of a single snow crystal is a macro photograph of clear ice. `view_height`: metres top to bottom.
void ice_picture(const Solid& solid, int width, int height, float view_height, Vec3 eye, const std::filesystem::path& out) {
    const int clampedWidth = std::clamp(width, 16, 2048);
    const int clampedHeight = std::clamp(height, 16, 2048);
    dve::cryo::IcePicture v{clampedWidth, clampedHeight, 3, (solid.ice_gem ? 1.22f : 1.0f) * view_height / (solid.ice_unit * solid.ice->dx), {eye.x, eye.y, eye.z}};
    if (solid.ice_upright) { v.toward_camera[1] = eye.z; v.toward_camera[2] = eye.y; }
    v.backdrop[0] = solid.ice_backdrop.x; v.backdrop[1] = solid.ice_backdrop.y; v.backdrop[2] = solid.ice_backdrop.z;
    v.gem = solid.ice_gem; v.fire = solid.ice_fire;
    std::vector<std::uint8_t> rgb;
    dve::cryo::picture_snowflake(*solid.ice, v, rgb);
    std::ofstream f(out, std::ios::binary | std::ios::trunc);
    f << "P6\n" << clampedWidth << ' ' << clampedHeight << "\n255\n";
    f.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
    if (!f) throw std::runtime_error("could not write " + out.string());
}
#endif

// --serve: stays open and draws one picture for each line it reads, so the graph editor need not start it anew.
//   graph file <tab> node <tab> group or - <tab> game|film <tab> width <tab> height <tab> samples <tab> cells across <tab> voxels 0|1 <tab> view height <tab> x <tab> y <tab> z <tab> out.ppm
// Answers "ok <seconds>" or "error <text>" on one line. A new view of the same thing skips the building.
void serve(Pipeline& g, const std::filesystem::path& shaders) {
    std::unique_ptr<GamePreset> game;
    SolidEvaluator run;
    std::string key, line;
    SpecimenScene built;
    float voxel = 0.0f;
    const unsigned threads = std::max(3U, std::thread::hardware_concurrency()) - 2U;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto t0 = std::chrono::steady_clock::now();
        try {
            std::vector<std::string> a(1);
            for (const char c : line) { if (c == '\t') a.emplace_back(); else a.back() += c; }
            if (a.size() != 14U) throw std::runtime_error("a request has 14 parts");
            std::ifstream in(a[0], std::ios::binary);
            const std::string text((std::istreambuf_iterator<char>(in)), {});
            const std::string now = text + '\n' + a[1] + '\n' + a[2] + '\n' + a[7] + '\n' + a[8];
            const bool is_game = a[3] == "game";
#ifdef DVE_HAVE_SNOWFLAKE_GPU
            if (!is_game && a[8] != "1")
                if (const SolidPtr flake = run.solid(SolidGraph::parse(text), a[1], a[2] == "-" ? "" : a[2]); flake->ice) {
                    const Vec3 e = flake->max - flake->min;
                    // the editor's view heights are for a thing 2.4 units across
                    const float high = std::clamp(std::stof(a[9]), 0.05f, 50.0f) / 2.4f * std::max({e.x, e.y, e.z});
                    ice_picture(*flake, std::clamp(std::stoi(a[4]), 16, 2048), std::clamp(std::stoi(a[5]), 16, 2048), high, normalize3({std::stof(a[10]), std::stof(a[11]), std::stof(a[12])}), a[13]);
                    std::cout << "ok " << std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() << std::endl;
                    continue;
                }
#endif
            if (now != key) {
                key.clear();
                const SolidPtr solid = bounded_solid(run.solid(SolidGraph::parse(text), a[1], a[2] == "-" ? "" : a[2]));
                const Vec3 e = solid->max - solid->min;
                const float size = std::max({e.x, e.y, e.z}), cell = size / std::clamp(std::stof(a[7]), 20.0f, 320.0f);
                built = solid_scene(solid, cell, 1, threads);
                if (!solid->scene) photo_table(built, 0.0f);
                voxel = a[8] == "1" ? (solid->scene ? 2.4f : 2.4f * cell / size) : 0.0f;
                if (solid->scene && voxel > 0.0f) voxel = 2.4f / std::clamp(std::stof(a[7]), 20.0f, 320.0f);
                const auto [lo, hi] = specimen_bounds(built);
                built.target = (lo + hi) * 0.5f;
                key = now;
            }
            SpecimenScene s = built;
            s.view_height = std::clamp(std::stof(a[9]), 0.05f, 50.0f);
            s.eye = s.target + normalize3({std::stof(a[10]), std::max(std::stof(a[11]), 0.03f), std::stof(a[12])}) * 9.0f; // never from below the table
            const Shot shot{static_cast<std::uint32_t>(std::clamp(std::stoi(a[4]), 16, 2048)), static_cast<std::uint32_t>(std::clamp(std::stoi(a[5]), 16, 2048)), static_cast<std::uint32_t>(std::clamp(std::stoi(a[6]), 1, 512)), voxel, false};
            if (is_game) {
                if (!game) game = std::make_unique<GamePreset>(g, shaders);
                (void)game->draw(s, game_preset(), shot, a[13]);
            } else (void)draw(g, s, movie_still_preset(), shot, a[13]);
            std::cout << "ok " << std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() << std::endl;
        } catch (const std::exception& e) {
            std::string what = e.what();
            std::replace(what.begin(), what.end(), '\n', ' ');
            std::cout << "error " << what << std::endl;
        }
    }
}
} // namespace

int main(int argc, char** argv) try {
#ifdef DVE_HAVE_SNOWFLAKE_GPU
    (void)dve::cryo::use_snowflake_gpu(); // without a card the processor grows them
#endif
    const bool serving = argc == 3 && std::string(argv[2]) == "--serve";
    if (argc < 5 && !serving) {
        std::cerr << "dve_render_specimens <shader.spv> <out folder> <height> <samples> [name ...] [--set dial=value ...] [--tag text] [--game] [--seed n] [--uv] [--voxels size] [--aspect w/h] [--exr] [--noise simple|intel|off] [--oidn folder]\n";
        std::cerr << "dve_render_specimens <shader.spv> --serve   (used by the graph editor)\n";
        std::cerr << "dials, --set name=value:\n";
        for (const auto& k : control_list()) std::cerr << "  " << k.name << "  " << k.low << ".." << k.high << "  " << k.help << '\n';
        for (const auto& m : all_specimens()) std::cerr << "  " << m.id << '\n';
        return 2;
    }
    SpecimenControls controls{};
    std::string tag;
    bool uv = false;
    float voxel = 0.0f, aspect = 1.0f;
    bool exr = false, use_game = false, raw = false, intel = false;
    std::filesystem::path oidn;
    std::vector<std::string> names;
    std::string graph_file;
    float cell = 0.0f, zoom = 0.0f;
    int refine = 1;
    Vec3 view{0.32f, 0.30f, 1.0f};
    for (int i = 5; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--seed" && i + 1 < argc) controls.seed = static_cast<std::uint32_t>(std::stoul(argv[++i]));
        else if (a == "--uv") uv = true;
        else if (a == "--voxels" && i + 1 < argc) voxel = std::stof(argv[++i]);
        else if (a == "--aspect" && i + 1 < argc) aspect = std::stof(argv[++i]);
        else if (a == "--exr") exr = true;
        else if (a == "--oidn" && i + 1 < argc) { oidn = argv[++i]; intel = true; }
        else if (a == "--noise" && i + 1 < argc) {
            const std::string how = argv[++i];
            if (how != "simple" && how != "intel" && how != "off") { std::cerr << "--noise takes simple, intel or off\n"; return 2; }
            raw = how == "off"; intel = how == "intel";
        }
        else if (a == "--game") use_game = true;
        else if (a == "--set" && i + 1 < argc) {
            const std::string kv = argv[++i];
            const auto eq = kv.find('=');
            if (eq == std::string::npos || !set_control(controls, kv.substr(0, eq), kv.substr(eq + 1))) { std::cerr << "cannot use --set " << kv << "; run without arguments for the list\n"; return 2; }
        }
        else if (a == "--graph" && i + 1 < argc) graph_file = argv[++i];
        else if (a == "--cell" && i + 1 < argc) cell = std::stof(argv[++i]);
        else if (a == "--refine" && i + 1 < argc) refine = std::clamp(std::stoi(argv[++i]), 0, 3);
        else if (a == "--zoom" && i + 1 < argc) zoom = std::stof(argv[++i]);
        else if (a == "--view" && i + 3 < argc) { view.x = std::stof(argv[++i]); view.y = std::stof(argv[++i]); view.z = std::stof(argv[++i]); }
        else if (a == "--tag" && i + 1 < argc) tag = argv[++i];
        else names.push_back(a);
    }
    Shot shot{0U, serving ? 16U : static_cast<std::uint32_t>(std::stoul(argv[3])), serving ? 1U : static_cast<std::uint32_t>(std::stoul(argv[4])), voxel, exr};
    shot.width = static_cast<std::uint32_t>(static_cast<float>(shot.height) * aspect + 0.5f);
    std::unique_ptr<dve::render::ImageDenoiser> denoiser;
    if (intel && !use_game) {
        std::string why;
        denoiser = dve::render::ImageDenoiser::create(oidn, &why);
        if (!denoiser) { std::cerr << why << '\n'; return 1; }
        std::cout << "noise filter: Intel Open Image Denoise " << denoiser->version() << '\n';
    }
    shot.denoiser = denoiser.get();
    shot.raw = raw;
    Pipeline g{};
    BindGroupLayoutDesc ld{};
    for (std::uint32_t i = 0; i < 9; ++i) ld.bindings.push_back({i, i == 8 ? BindingType::StorageBufferReadWrite : BindingType::StorageBufferReadOnly, ShaderStage::Compute});
    g.layout = g.device.create_bind_group_layout(ld, &g.error);
    ComputePipelineDesc pd{};
    pd.bytecode = read_shader(argv[1]);
    pd.bindGroupLayouts = {g.layout};
    pd.threadsX = pd.threadsY = 8;
    g.pipeline = g.device.create_compute_pipeline(pd, &g.error);
    g.need(g.layout && g.pipeline, "Shader");
    if (serving) { serve(g, std::filesystem::path(argv[1]).parent_path()); return 0; }
    std::unique_ptr<GamePreset> game;
    if (use_game) game = std::make_unique<GamePreset>(g, std::filesystem::path(argv[1]).parent_path());
    std::filesystem::create_directories(argv[2]);
    if (!graph_file.empty()) {
        std::ifstream in(graph_file);
        const SolidGraph graph = SolidGraph::parse(std::string((std::istreambuf_iterator<char>(in)), {}));
        const unsigned threads = std::max(3U, std::thread::hardware_concurrency()) - 2U;
        SolidEvaluator run;
        for (const auto& node : names) {
            const auto t0 = std::chrono::steady_clock::now();
            const SolidPtr solid = run.solid(graph, node);
#ifdef DVE_HAVE_SNOWFLAKE_GPU
            if (solid->ice && !use_game && voxel <= 0.0f) {
                const Vec3 e = solid->max - solid->min;
                const auto out = std::filesystem::path(argv[2]) / (node + tag + ".ppm");
                ice_picture(*solid, static_cast<int>(shot.width), static_cast<int>(shot.height), zoom > 0.0f ? zoom : 1.12f * std::max({e.x, e.y}), normalize3(view), out);
                std::printf("%-18s clear ice  %.1f s\n", node.c_str(), std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
                std::fflush(stdout);
                continue;
            }
#endif
            SpecimenScene s = solid_scene(solid, cell > 0.0f ? cell : solid->detail, refine, threads, view);
            if (!solid->scene) photo_table(s, zoom);
            Shot now = shot;
            if (voxel > 0.0f && s.shape) now.voxel = voxel * 2.4f / std::max({solid->max.x - solid->min.x, solid->max.y - solid->min.y, solid->max.z - solid->min.z}); // metres
            const double built = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            const auto out = std::filesystem::path(argv[2]) / (node + tag + (voxel > 0 ? "_voxels" : "") + (use_game ? "_game" : "") + ".ppm");
            if (use_game) {
                const GameTiming q = game->draw(s, game_preset(), now, out);
                std::printf("%-18s %8zu triangles  built %.1f s  bake %6.0f ms  frame %6.2f ms\n", node.c_str(), q.triangles, built, q.bake_ms, q.frame_ms);
            } else {
                const double sec = draw(g, s, movie_still_preset(), now, out);
                std::printf("%-18s %8zu triangles  built %.1f s  drawn %.1f s\n", node.c_str(), s.host_mesh.triangles.size() / 3U, built, sec);
            }
            std::fflush(stdout);
        }
        return 0;
    }
    bool found = false;
    for (const auto& m : all_specimens()) {
        if (!names.empty() && std::find(names.begin(), names.end(), m.id) == names.end()) continue;
        found = true;
        const auto t0 = std::chrono::steady_clock::now();
        SpecimenScene s = make_specimen(m, controls);
        if (uv) { for (auto& l : s.lights) l.color = l.color * Vec3{0.010f, 0.006f, 0.030f}; s.ultraviolet = 1.0f; }
        const double built = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        const auto out = std::filesystem::path(argv[2]) / (std::string(m.id) + tag + (uv ? "_uv" : "") + (voxel > 0 ? "_voxels" : "") + (use_game ? "_game" : "") + ".ppm");
        if (use_game) {
            const GameTiming q = game->draw(s, game_preset(), shot, out);
            std::printf("%-18s %8zu triangles  bake %6.0f ms  frame %6.2f ms (table mirror %.2f)\n", m.id, q.triangles, q.bake_ms, q.frame_ms, q.mirror_ms);
            std::fflush(stdout);
            continue;
        }
        const double sec = draw(g, s, movie_still_preset(), shot, out);
        std::printf("%-18s %6zu crystals %7zu host triangles  built %.2f s  drawn %.1f s\n", m.id, s.crystals.size(), s.host_mesh.triangles.size() / 3, built, sec);
        std::fflush(stdout);
    }
    if (!found) { std::cerr << "No specimen with that name\n"; return 2; }
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
