#include "baked_shadow_pass.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <vector>

namespace dve::player {
namespace {
constexpr std::size_t kMostTriangles = 1'500'000U, kKeptFiles = 24U;
// The newest of the files that were written here before stay
void tidy(const std::filesystem::path& folder) {
    std::error_code e; std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> files;
    for (std::filesystem::directory_iterator i(folder, e), end; !e && i != end; i.increment(e)) if (i->path().extension() == ".dvebake" && i->is_regular_file(e)) files.emplace_back(i->last_write_time(e), i->path());
    if (files.size() <= kKeptFiles) return;
    std::sort(files.begin(), files.end()); for (std::size_t i = 0; i + kKeptFiles < files.size(); ++i) std::filesystem::remove(files[i].second, e);
}
} // namespace

BakedShadowPass::~BakedShadowPass() {
    if (stop_) stop_->store(true);
    if (next_.valid()) next_.wait();
    if (cells_ || air_) device_->before_reuse(); // the last frame submitted may still read them
    std::string ignored; for (const rhi::BufferHandle b : {cells_, air_}) if (b) (void)device_->destroy_buffer(b, &ignored);
}

bool BakedShadowPass::take(render::BakedShadows baked, std::string* error) {
    if (baked.empty()) return true;
    device_->before_reuse(); std::string ignored; for (rhi::BufferHandle* b : {&cells_, &air_}) if (*b) { (void)device_->destroy_buffer(*b, &ignored); *b = {}; }
    baked_.reset(); const auto make = [&](std::span<const std::byte> bytes, const char* name) {
        const auto b = device_->create_buffer({bytes.size(), rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDestination, rhi::MemoryDomain::DeviceLocal, name, rhi::ResourceState::ShaderRead}, error);
        return b && device_->write_buffer(b, 0U, bytes, error) ? b : rhi::BufferHandle{};
    };
    cells_ = make(std::as_bytes(std::span(baked.table)), "baked shadow cells"); air_ = make(std::as_bytes(std::span(baked.airLight)), "baked shadow air"); if (!cells_ || !air_) return false;
    baked_ = std::make_shared<const render::BakedShadows>(std::move(baked)); return true;
}

bool BakedShadowPass::update(const PlayerRenderView& view, std::span<const render::LivePolygonDraw> draws, const render::BakedShadowLights& lights, std::string* error) {
    if (next_.valid() && next_.wait_for(std::chrono::seconds(0)) == std::future_status::ready && !take(next_.get(), error)) return false;
    const bool look = !baked_ || view.averageFrames || calls_ % 8U == 0U; ++calls_; if (!look) return true; // a game need not ask in every frame
    render::BakedShadowSettings s; s.cellMeters = view.environment.bakedShadowMeters; s.skyRays = view.environment.bakedCorners > 0.0F ? s.skyRays : 0U;
    auto things = scene_.gather(view, draws, kMostTriangles); wanted_ = render::baked_shadow_key(things, lights, s);
    if (baked_ && baked_->key == wanted_) return true;
    if (next_.valid()) {
        if (working_ == wanted_ && !view.averageFrames) return true;
        if (working_ != wanted_) stop_->store(true); // what it works on is gone
        if (!view.averageFrames) return true;
        next_.wait(); if (!take(next_.get(), error)) return false;
        if (baked_ && baked_->key == wanted_) return true;
    }
    stop_ = std::make_shared<std::atomic<bool>>(false); working_ = wanted_; const std::filesystem::path folder = view.bakedShadowFolder != nullptr ? *view.bakedShadowFolder : std::filesystem::path{};
    auto work = [things = std::move(things), lights, s, folder, key = wanted_, stop = stop_] {
        const auto start = std::chrono::steady_clock::now(); render::BakedShadows b; char name[32]; std::snprintf(name, sizeof name, "%016llx.dvebake", static_cast<unsigned long long>(key)); bool read = false;
        if (!folder.empty()) read = b.load(folder / name, key);
        if (!read) { b = render::bake_shadows(things, lights, s, stop.get()); if (!b.empty() && !folder.empty()) { std::string problem; if (!b.save(folder / name, &problem)) std::fprintf(stderr, "[baked shadows] %s\n", problem.c_str()); else tidy(folder); } }
        if (const char* told = std::getenv("DVE_BAKED_SHADOW_PROFILE"); told != nullptr && *told == '1') std::fprintf(stderr, "[baked shadows] %zu things, %u cells of %.3f m, %s in %.0f ms\n", things.size(), b.cells, static_cast<double>(b.cell), read ? "read" : "baked", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        return b;
    };
    if (view.averageFrames) return take(work(), error);
    next_ = std::async(std::launch::async, std::move(work)); return true;
}

BakedShadowRows BakedShadowPass::rows() const noexcept {
    BakedShadowRows r; if (!baked_) return r;
    const auto& b = *baked_; r.table = {b.cell, static_cast<float>(b.table.size()), 0.0F, 0.0F}; r.airPlace = {b.airOrigin.x, b.airOrigin.y, b.airOrigin.z, 0.0F}; r.airStep = {b.airStep.x, b.airStep.y, b.airStep.z, 0.0F}; r.airSize = {static_cast<float>(b.air[0]), static_cast<float>(b.air[1]), static_cast<float>(b.air[2]), 0.0F};
    return r;
}

} // namespace dve::player
