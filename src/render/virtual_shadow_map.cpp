#include "dve/render/virtual_shadow_map.hpp"

#include <algorithm>
#include <cmath>

namespace dve::render {
namespace {
double along(Float3 a, Float3 b) noexcept { return static_cast<double>(a.x) * b.x + static_cast<double>(a.y) * b.y + static_cast<double>(a.z) * b.z; }
Float3 across(Float3 a, Float3 b) noexcept { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Float3 unit(Float3 v, Float3 otherwise) noexcept { const auto l = static_cast<float>(std::sqrt(along(v, v))); return l > 1.0e-8F ? Float3{v.x / l, v.y / l, v.z / l} : otherwise; }
bool same(Float3 a, Float3 b) noexcept { return a.x == b.x && a.y == b.y && a.z == b.z; }
} // namespace

bool VirtualShadowPlace::same_light(const VirtualShadowPlace& o) const noexcept { return same(right, o.right) && same(up, o.up) && same(forward, o.forward) && start == o.start && range == o.range; }

VirtualShadowPlace place_virtual_shadow(Float3 camera, Float3 towardSun) {
    VirtualShadowPlace p; p.forward = unit({-towardSun.x, -towardSun.y, -towardSun.z}, {0.0F, -1.0F, 0.0F});
    p.right = unit(across(std::abs(p.forward.y) < 0.95F ? Float3{0.0F, 1.0F, 0.0F} : Float3{1.0F, 0.0F, 0.0F}, p.forward), {1.0F, 0.0F, 0.0F}); p.up = unit(across(p.forward, p.right), {0.0F, 1.0F, 0.0F});
    const double x = along(camera, p.right), y = -along(camera, p.up);
    for (std::uint32_t l = 0; l < kVirtualShadowLevels; ++l) {
        const double page = virtual_shadow_page_meters(l); std::size_t i = 0;
        for (const double v : {x, y}) { const double corner = std::round(v / page) - 0.5 * kVirtualShadowPagesAcross; p.first[l][i] = static_cast<std::int64_t>(corner); p.camera[l][i] = static_cast<float>(v - corner * page); ++i; }
    }
    p.start = static_cast<float>(std::floor(along(camera, p.forward) / 256.0) * 256.0 - 0.5 * p.range);
    return p;
}

void VirtualShadowPages::resize(std::uint32_t wide, std::uint32_t tall) { across_ = wide; down_ = tall; slots_.assign(static_cast<std::size_t>(wide) * tall, {}); forget(); }
void VirtualShadowPages::forget() { std::fill(slots_.begin(), slots_.end(), Slot{}); places_.clear(); table_.assign(kVirtualShadowEntries, 0U); }

VirtualShadowPages::Work VirtualShadowPages::ask(std::span<const std::uint32_t> asked, const VirtualShadowPlace& place, std::uint64_t moving, std::uint64_t sway, std::uint32_t share) {
    Work work; constexpr std::uint32_t side = kVirtualShadowPagesAcross; std::vector<Key> keys;
    for (std::uint32_t w = 0; w < std::min<std::size_t>(asked.size(), kVirtualShadowEntries / 32U); ++w) for (std::uint32_t b = 0; asked[w] != 0U && b < 32U; ++b) if (((asked[w] >> b) & 1U) != 0U) {
        const std::uint32_t e = 32U * w + b, level = e / (side * side); keys.push_back({level, place.first[level][0] + e % side, place.first[level][1] + (e / side) % side});
    }
    work.wanted = static_cast<std::uint32_t>(keys.size()); work.fits = keys.size() <= slots_.size(); if (!work.fits) return work;
    ++turn_; std::vector<Key> missing;
    for (const Key& k : keys) {
        const auto at = places_.find(k); if (at == places_.end()) { missing.push_back(k); continue; }
        Slot& s = slots_[at->second]; s.used = turn_; if (s.moving != moving || (s.sway != sway && (at->second + turn_) % std::max(share, 1U) == 0U)) { s.moving = moving; s.sway = sway; work.again.push_back({k.level, k.x, k.y, at->second}); }
    }
    if (!missing.empty()) { // the pages unused for longest make room
        std::vector<std::uint32_t> old; for (std::uint32_t i = 0; i < slots_.size(); ++i) if (slots_[i].used != turn_) old.push_back(i);
        std::partial_sort(old.begin(), old.begin() + static_cast<std::ptrdiff_t>(missing.size()), old.end(), [&](std::uint32_t a, std::uint32_t b) { return slots_[a].used != slots_[b].used ? slots_[a].used < slots_[b].used : a < b; });
        for (std::size_t i = 0; i < missing.size(); ++i) { Slot& s = slots_[old[i]]; if (s.taken) places_.erase(s.key); s = {missing[i], turn_, moving, sway, true}; places_[missing[i]] = old[i]; work.fresh.push_back({missing[i].level, missing[i].x, missing[i].y, old[i]}); }
    }
    std::fill(table_.begin(), table_.end(), 0U);
    for (std::uint32_t i = 0; i < slots_.size(); ++i) {
        const Slot& s = slots_[i]; if (!s.taken || s.moving != moving || (s.used != turn_ && s.sway != sway)) continue;
        const std::int64_t x = s.key.x - place.first[s.key.level][0], y = s.key.y - place.first[s.key.level][1];
        if (x >= 0 && y >= 0 && x < side && y < side) table_[s.key.level * side * side + static_cast<std::uint32_t>(y) * side + static_cast<std::uint32_t>(x)] = i + 1U;
    }
    return work;
}

CascadedShadowCascade VirtualShadowPages::map(const VirtualShadowPage& page, const VirtualShadowPlace& place, std::uint32_t index) const {
    CascadedShadowCascade c; const double meters = virtual_shadow_page_meters(page.level), x = (static_cast<double>(page.x) + 0.5) * meters, y = -(static_cast<double>(page.y) + 0.5) * meters;
    const auto at = [&](float r, float u) { return static_cast<float>(x * r + y * u); };
    c.index = index; c.splitNearMeters = 0.0F; c.splitFarMeters = 1.0F; c.center = c.snappedCenter = {at(place.right.x, place.up.x), at(place.right.y, place.up.y), at(place.right.z, place.up.z)};
    c.lightRight = place.right; c.lightUp = place.up; c.lightForward = place.forward; c.radiusMeters = static_cast<float>(0.5 * meters); c.texelSizeMeters = static_cast<float>(meters / kVirtualShadowPageTexels);
    c.minimumLightDepth = place.start; c.maximumLightDepth = place.start + place.range;
    c.atlas = {(page.slot % across_) * kVirtualShadowPageTexels, (page.slot / across_) * kVirtualShadowPageTexels, kVirtualShadowPageTexels, kVirtualShadowPageTexels};
    return c;
}

} // namespace dve::render
