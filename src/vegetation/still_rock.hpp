#pragma once
// The part of a rough gem that no cut changes: how thick its skin is and where its rock leaves room for opal, worked out
// once on a lattice and kept. Cutting the same stone again then only has to follow the new faces.
#include "dve/geology/mineral_specimens.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace dve::vegetation {
class StillRock {
public:
    using Two = std::array<float, 2>;
    StillRock(const std::function<Two(geo::Vec3)>& of, geo::Vec3 half, float step) : half_(half), step_(step), nx_(count(half.x)), ny_(count(half.y)), nz_(count(half.z)) {
        at_.resize(static_cast<std::size_t>(nx_) * static_cast<std::size_t>(ny_) * static_cast<std::size_t>(nz_)); std::atomic<int> next{0};
        const auto work = [&] { for (int z = next++; z < nz_; z = next++) for (int y = 0; y < ny_; ++y) for (int x = 0; x < nx_; ++x) at_[id(x, y, z)] = of({static_cast<float>(x) * step_ - half_.x, static_cast<float>(y) * step_ - half_.y, static_cast<float>(z) * step_ - half_.z}); };
        std::vector<std::jthread> workers; const unsigned team = std::max(2U, std::thread::hardware_concurrency()) - 1U; for (unsigned i = 1; i < team; ++i) workers.emplace_back(work); work();
    }
    [[nodiscard]] Two operator()(geo::Vec3 q) const noexcept {
        const auto along = [&](float v, float half, int n, int& i) { const float t = std::clamp((v + half) / step_, 0.0F, static_cast<float>(n) - 1.001F); i = static_cast<int>(t); return t - static_cast<float>(i); };
        int x = 0, y = 0, z = 0; const float a = along(q.x, half_.x, nx_, x), b = along(q.y, half_.y, ny_, y), c = along(q.z, half_.z, nz_, z); Two out{};
        for (int k = 0; k < 8; ++k) { const float w = (k & 1 ? a : 1.0F - a) * (k & 2 ? b : 1.0F - b) * (k & 4 ? c : 1.0F - c); const Two& g = at_[id(x + (k & 1), y + (k >> 1 & 1), z + (k >> 2 & 1))]; out[0] += w * g[0]; out[1] += w * g[1]; }
        return out;
    }
    // The last few stones, by all that shapes them
    [[nodiscard]] static std::shared_ptr<const StillRock> of(const std::string& key, const std::function<Two(geo::Vec3)>& f, geo::Vec3 half, float step) {
        static std::mutex lock; static std::list<std::pair<std::string, std::shared_ptr<const StillRock>>> kept; // newest first
        const auto find = [&]() -> std::shared_ptr<const StillRock> { for (auto it = kept.begin(); it != kept.end(); ++it) if (it->first == key) { kept.splice(kept.begin(), kept, it); return it->second; } return nullptr; };
        { const std::lock_guard hold(lock); if (auto known = find()) return known; }
        auto made = std::make_shared<const StillRock>(f, half, step); const std::lock_guard hold(lock); if (auto known = find()) return known;
        kept.emplace_front(key, made); if (kept.size() > 3U) kept.pop_back(); return made;
    }

private:
    [[nodiscard]] int count(float half) const noexcept { return static_cast<int>(std::ceil(2.0F * half / step_)) + 1; }
    [[nodiscard]] std::size_t id(int x, int y, int z) const noexcept { return static_cast<std::size_t>(x) + static_cast<std::size_t>(nx_) * (static_cast<std::size_t>(y) + static_cast<std::size_t>(ny_) * static_cast<std::size_t>(z)); }
    geo::Vec3 half_; float step_; int nx_, ny_, nz_; std::vector<Two> at_;
};
} // namespace dve::vegetation
