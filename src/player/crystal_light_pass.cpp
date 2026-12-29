#include "crystal_light_pass.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

#include "player_shader_blobs.hpp"

namespace dve::player {
namespace {
using rhi::ResourceState;
struct Work {
    float worldRow[3][4], specimenRow[3][4], from[4], middle[4], across[4], upward[4], level[4], axis[4]; std::uint32_t work[4], more[4];
};
static_assert(sizeof(Work) == 224U);
constexpr std::size_t kStride = 256U;
constexpr std::uint32_t kReflections = 9U;
Float3 less(Float3 a, Float3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Float3 times(Float3 a, float k) noexcept { return {a.x * k, a.y * k, a.z * k}; }
float dot3(Float3 a, Float3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
Float3 cross3(Float3 a, Float3 b) noexcept { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Float3 one(Float3 a) noexcept { return times(a, 1.0F / std::max(std::sqrt(dot3(a, a)), 1.0e-20F)); }
void put(float (&to)[4], Float3 v, float w) noexcept { to[0] = v.x; to[1] = v.y; to[2] = v.z; to[3] = w; }
std::uint64_t mix(std::uint64_t h, std::uint64_t v) noexcept { h ^= v + 0x9E3779B97F4A7C15ULL + (h << 6U) + (h >> 2U); return h * 0xFF51AFD7ED558CCDULL; }
}

bool CrystalLightPass::supported() { return !shader_blobs::player_crystal_light_cs().empty(); }

void CrystalLightPass::release_groups() {
    std::string ignored;
    if (fence_) device_.before_reuse();
    fence_ = {};
    for (const rhi::BindGroupHandle g : groups_) (void)device_.destroy_bind_group(g, &ignored);
    groups_.clear();
}

CrystalLightPass::~CrystalLightPass() {
    device_.before_reuse(); release_groups(); std::string ignored;
    for (const rhi::BufferHandle b : {light_, constants_, tables_[0], tables_[1], tables_[2]}) if (b) (void)device_.destroy_buffer(b, &ignored);
    if (pipeline_) (void)device_.destroy_compute_pipeline(pipeline_, &ignored);
    for (const rhi::BindGroupLayoutHandle l : {specimenLayout_, workLayout_}) if (l) (void)device_.destroy_bind_group_layout(l, &ignored);
}

bool CrystalLightPass::make(std::uint32_t texels, std::size_t squares, std::string* error) {
    using rhi::BindingType; using rhi::BufferUsage; constexpr auto stage = rhi::ShaderStage::Compute;
    if (!pipeline_) {
        rhi::BindGroupLayoutDesc specimen; specimen.debugName = "crystal light specimen"; for (std::uint32_t i = 0; i < 6U; ++i) specimen.bindings.push_back({i, BindingType::StorageBufferReadOnly, stage});
        rhi::BindGroupLayoutDesc work; work.debugName = "crystal light work"; work.bindings = {{0U, BindingType::UniformBuffer, stage}, {1U, BindingType::StorageBufferReadWrite, stage}};
        if (!specimenLayout_ && !(specimenLayout_ = device_.create_bind_group_layout(specimen, error))) return false;
        if (!workLayout_ && !(workLayout_ = device_.create_bind_group_layout(work, error))) return false;
        const auto shader = shader_blobs::player_crystal_light_cs(); rhi::ComputePipelineDesc d; d.debugName = "light through crystals"; d.bytecode.assign(shader.begin(), shader.end()); d.bindGroupLayouts = {specimenLayout_, workLayout_}; d.threadsX = 8U; d.threadsY = 8U;
        if (!(pipeline_ = device_.create_compute_pipeline(d, error))) return false;
    }
    for (rhi::BufferHandle& t : tables_) if (!t && !(t = device_.create_buffer({kTableBytes, BufferUsage::Storage, rhi::MemoryDomain::Upload, "crystal light squares", ResourceState::ShaderRead}, error))) return false;
    if (!constants_ && !(constants_ = device_.create_buffer({2U * kSquares * kStride, BufferUsage::Constant, rhi::MemoryDomain::Upload, "crystal light work", ResourceState::ShaderRead}, error))) return false;
    if (light_ && texels == texels_ && squares <= room_) return true;
    std::size_t room = 4U; while (room < squares) room *= 2U;
    device_.before_reuse(); release_groups(); std::string ignored; if (light_) (void)device_.destroy_buffer(light_, &ignored);
    texels_ = texels; room_ = std::min(room, kSquares); held_.assign(room_, {}); lightBytes_ = room_ * texels * texels * 12U;
    light_ = device_.create_buffer({lightBytes_, BufferUsage::Storage, rhi::MemoryDomain::DeviceLocal, "light through crystals", ResourceState::ShaderRead}, error);
    return static_cast<bool>(light_);
}

bool CrystalLightPass::record(const CrystalLightFrame& f, std::string* error) {
    ++frame_; lit_ = 0U;
    struct Square { const CrystalLightSource* source; Work work; float row[16]; float distance; std::uint64_t key; std::size_t at; };
    std::vector<Square> squares; const bool sharp = std::any_of(f.sources.begin(), f.sources.end(), [](const CrystalLightSource& s) { return s.picture; }); const std::uint32_t texels = sharp ? 1024U : std::clamp(f.texels, 64U, 1024U) / 8U * 8U;
    if (f.strength > 0.0F) for (const CrystalLightSource& s : f.sources) {
        Float3 low = s.corners[0], high = low; for (const Float3& c : s.corners) { low = {std::min(low.x, c.x), std::min(low.y, c.y), std::min(low.z, c.z)}; high = {std::max(high.x, c.x), std::max(high.y, c.y), std::max(high.z, c.z)}; }
        const Float3 middle = times({low.x + high.x, low.y + high.y, low.z + high.z}, 0.5F), size = less(high, low); const float radius = 0.5F * std::sqrt(dot3(size, size)), wide = std::max(size.x, size.z), ground = s.picture ? std::min(s.floor, low.y) : low.y; if (!(radius > 0.0F)) continue;
        for (std::size_t l = 0; l < f.lights.size(); ++l) {
            const CrystalLightLamp& light = f.lights[l]; if (!light.on) continue; const bool lamp = l > 0U;
            const Float3 way = lamp ? one(less(middle, light.at)) : one(times(light.at, -1.0F)); if (way.y > -0.06F) continue; // light that comes from the side or from below meets no ground nearby
            if (lamp && std::sqrt(dot3(less(middle, light.at), less(middle, light.at))) < 1.2F * radius) continue;
            Square q{&s, {}, {}, 0.0F, 0U, 0U}; Work& w = q.work; std::memcpy(w.worldRow, s.worldRow, sizeof(w.worldRow)); std::memcpy(w.specimenRow, s.specimenRow, sizeof(w.specimenRow));
            // The patch of light that meets the box
            const Float3 side = one(cross3(way, std::abs(way.y) < 0.99F ? Float3{0.0F, 1.0F, 0.0F} : Float3{1.0F, 0.0F, 0.0F})), up = cross3(side, way); float ru = 0.0F, rv = 0.0F;
            for (const Float3& c : s.corners) { const Float3 d = less(c, middle); ru = std::max(ru, std::abs(dot3(d, side))); rv = std::max(rv, std::abs(dot3(d, up))); }
            if (lamp) { const float near = std::sqrt(dot3(less(middle, light.at), less(middle, light.at))), grow = std::min(near / std::max(near - radius, 0.2F * radius), 3.0F); ru *= grow; rv *= grow; } // its light spreads
            ru *= 1.02F; rv *= 1.02F;
            // The square on the ground: the shadow, and room around it for light that is thrown aside
            const float flat = std::sqrt(way.x * way.x + way.z * way.z); const float ax = flat > 0.02F ? way.x / flat : 1.0F, az = flat > 0.02F ? way.z / flat : 0.0F; float a0 = 1.0e30F, a1 = -1.0e30F, b0 = 1.0e30F, b1 = -1.0e30F;
            for (const Float3& c : s.corners) {
                const Float3 d = lamp ? one(less(c, light.at)) : way; const float t = std::min((c.y - ground) / std::max(-d.y, 0.05F), (s.picture ? 200.0F : 12.0F) * radius), x = c.x + d.x * t, z = c.z + d.z * t, a = x * ax + z * az, b = -x * az + z * ax;
                a0 = std::min(a0, a); a1 = std::max(a1, a); b0 = std::min(b0, b); b1 = std::max(b1, b);
            }
            const float room = s.picture ? 0.12F * wide : 0.65F * wide + 0.35F * size.y; a0 -= room; a1 += room; b0 -= room; b1 += room; const float la = a1 - a0, lb = b1 - b0;
            const std::uint32_t rays = texels * 2U; const float texel = la * lb / static_cast<float>(texels * texels), ray = 4.0F * ru * rv / (static_cast<float>(rays) * static_cast<float>(rays));
            put(w.from, light.at, light.radius); if (!lamp) put(w.from, one(light.at), light.radius); put(w.middle, middle, lamp ? 1.0F : 0.0F); put(w.across, times(side, ru), ray / texel); put(w.upward, times(up, rv), 1.0F);
            w.level[0] = ground; w.level[1] = a0 * ax - b0 * az; w.level[2] = a0 * az + b0 * ax; w.axis[0] = ax; w.axis[1] = az; w.axis[2] = 1.0F / la; w.axis[3] = 1.0F / lb;
            w.work[1] = texels; w.work[2] = rays; w.work[3] = 1U; w.more[0] = kReflections; w.more[1] = s.crystals;
            q.key = mix(1U, s.specimen); std::array<std::uint32_t, 52> words{}; std::memcpy(words.data(), &w, 48U * 4U); for (const std::uint32_t v : words) q.key = mix(q.key, v);
            put(reinterpret_cast<float(&)[4]>(q.row[0]), middle, radius); q.row[4] = ground; q.row[5] = w.level[1]; q.row[6] = w.level[2]; q.row[7] = static_cast<float>(l); std::memcpy(q.row + 8, w.axis, 16U); q.row[13] = static_cast<float>(texels); q.row[14] = f.strength; q.row[15] = s.hollow ? 1.0F : 0.0F;
            const Float3 off = less(middle, f.camera); q.distance = std::sqrt(dot3(off, off)) / radius; squares.push_back(q);
        }
    }
    if (squares.empty()) return true;
    // Too many: those that look largest
    if (squares.size() > kSquares) { std::nth_element(squares.begin(), squares.begin() + kSquares, squares.end(), [](const Square& a, const Square& b) { return a.distance < b.distance; }); squares.resize(kSquares); }
    if (!make(texels, squares.size(), error)) return false;
    std::vector<Square*> fresh;
    for (Square& q : squares) { const auto it = std::find_if(held_.begin(), held_.end(), [&](const Held& h) { return h.key == q.key; }); if (it == held_.end()) { fresh.push_back(&q); continue; } it->used = frame_; q.at = static_cast<std::size_t>(it - held_.begin()); }
    for (Square* q : fresh) { const auto it = std::min_element(held_.begin(), held_.end(), [](const Held& a, const Held& b) { return a.used < b.used; }); *it = {q->key, frame_}; q->at = static_cast<std::size_t>(it - held_.begin()); }
    const std::size_t words = static_cast<std::size_t>(texels) * texels * 3U;
    std::vector<float> table((1U + 4U * squares.size()) * 4U); table[0] = static_cast<float>(squares.size());
    for (std::size_t i = 0; i < squares.size(); ++i) { squares[i].row[12] = static_cast<float>(squares[i].at * words); std::memcpy(table.data() + 4U + 16U * i, squares[i].row, 64U); }
    static_assert(kSquares * 1024ULL * 1024ULL * 3ULL <= 1ULL << 28U); // whole squares start at multiples of 64 words, which a float holds exactly
    slot_ = (slot_ + 1U) % kFrames; if (!device_.write_buffer(tables_[slot_], 0U, std::as_bytes(std::span(table)), error)) return false;
    lit_ = squares.size(); if (fresh.empty()) return true;

    release_groups(); std::vector<std::byte> constants(2U * fresh.size() * kStride); const auto k = device_.begin_commands(rhi::QueueKind::Graphics, "light through crystals", error); if (!k) return false;
    std::vector<rhi::BindGroupHandle> work(2U * fresh.size()), specimen(fresh.size());
    for (std::size_t i = 0; i < fresh.size(); ++i) {
        Work w = fresh[i]->work; w.work[0] = static_cast<std::uint32_t>(fresh[i]->at * words); std::memcpy(constants.data() + (2U * i + 1U) * kStride, &w, sizeof(w)); w.work[3] = 0U; std::memcpy(constants.data() + 2U * i * kStride, &w, sizeof(w));
        for (std::size_t p = 0; p < 2U; ++p) {
            rhi::BindGroupDesc g; g.layout = workLayout_; g.debugName = "crystal light work"; g.entries = {{0U, constants_, {}, (2U * i + p) * kStride, kStride, {}}, {1U, light_, {}, 0U, lightBytes_, {}}};
            if (!(work[2U * i + p] = device_.create_bind_group(g, error))) return false; groups_.push_back(work[2U * i + p]);
        }
        rhi::BindGroupDesc g; g.layout = specimenLayout_; g.debugName = "crystal light specimen"; for (std::uint32_t b = 0; b < 6U; ++b) g.entries.push_back({b, fresh[i]->source->buffers[b], {}, 0U, fresh[i]->source->bytes[b], {}});
        if (!(specimen[i] = device_.create_bind_group(g, error))) return false; groups_.push_back(specimen[i]);
    }
    if (!device_.write_buffer(constants_, 0U, constants, error) || !device_.transition_buffer(k, light_, ResourceState::ShaderRead, ResourceState::ShaderWrite, error)) return false;
    for (std::size_t p = 0; p < 2U; ++p) {
        for (std::size_t i = 0; i < fresh.size(); ++i) {
            const std::uint32_t n = (p == 0U ? texels : fresh[i]->work.work[2]) / 8U;
            if (!device_.bind_compute_bind_group(k, 0U, specimen[i], error) || !device_.bind_compute_bind_group(k, 1U, work[2U * i + p], error) || !device_.dispatch(k, pipeline_, n, n, 1U, error)) return false;
        }
        if (!device_.transition_buffer(k, light_, ResourceState::ShaderWrite, ResourceState::ShaderRead, error) || (p == 0U && !device_.transition_buffer(k, light_, ResourceState::ShaderRead, ResourceState::ShaderWrite, error))) return false;
    }
    traced_ += fresh.size(); fence_ = device_.submit(k, error); return static_cast<bool>(fence_);
}

} // namespace dve::player
