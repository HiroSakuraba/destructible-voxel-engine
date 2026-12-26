#pragma once
// Virtual shadow maps of the sun: around the camera lie levels of 16384 texels to a side, each twice as wide as the one
// before. Only the pages of them that the picture looks at are kept, in one pool, and they stay until something changes.
#include <array>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

#include "dve/render/cascaded_shadow_map.hpp"

namespace dve::render {

inline constexpr std::uint32_t kVirtualShadowLevels = 12U, kVirtualShadowPagesAcross = 64U, kVirtualShadowPageTexels = 256U;
inline constexpr std::uint32_t kVirtualShadowEntries = kVirtualShadowLevels * kVirtualShadowPagesAcross * kVirtualShadowPagesAcross;
inline constexpr float kVirtualShadowFirstPageMeters = 1.0F / 64.0F; // page of the finest level: texels of 0.06 mm

[[nodiscard]] constexpr float virtual_shadow_page_meters(std::uint32_t level) noexcept { return kVirtualShadowFirstPageMeters * static_cast<float>(1U << level); }

// Where the levels lie for a camera. Pages have fixed places in the world, so that they can be kept.
struct VirtualShadowPlace {
    Float3 right{}, up{}, forward{};                 // of the light; down on a map is against up
    std::array<std::array<std::int64_t, 2>, kVirtualShadowLevels> first{}; // page in the corner of each level
    std::array<std::array<float, 2>, kVirtualShadowLevels> camera{};       // metres from that corner to the camera
    float start{}, range{2048.0F};                   // metres along the light that depths cover
    [[nodiscard]] bool same_light(const VirtualShadowPlace& o) const noexcept;
};
[[nodiscard]] VirtualShadowPlace place_virtual_shadow(Float3 camera, Float3 towardSun);

struct VirtualShadowPage { std::uint32_t level{}; std::int64_t x{}, y{}; std::uint32_t slot{}; };

// Which page lies where in the pool
class VirtualShadowPages {
public:
    // Room for across x down pages; forgets all of them
    void resize(std::uint32_t across, std::uint32_t down);
    void forget();
    [[nodiscard]] std::uint32_t across() const noexcept { return across_; }
    [[nodiscard]] std::uint32_t down() const noexcept { return down_; }
    [[nodiscard]] std::uint32_t room() const noexcept { return across_ * down_; }
    struct Work { std::vector<VirtualShadowPage> fresh, again; std::uint32_t wanted{}; bool fits{true}; };
    // `asked`: one bit for each entry of the table. fresh: must be drawn whole; again: only what moves.
    // Of pages that differ only in `sway` (plants in wind) one in `share` is drawn again each time. When they do not fit nothing changes.
    [[nodiscard]] Work ask(std::span<const std::uint32_t> asked, const VirtualShadowPlace& place, std::uint64_t moving, std::uint64_t sway = 0U, std::uint32_t share = 1U);
    // Slot + 1 of each page of each level, 0 where there is none
    [[nodiscard]] const std::vector<std::uint32_t>& table() const noexcept { return table_; }
    // The page as a map to draw into
    [[nodiscard]] CascadedShadowCascade map(const VirtualShadowPage& page, const VirtualShadowPlace& place, std::uint32_t index) const;

private:
    struct Key { std::uint32_t level{}; std::int64_t x{}, y{}; bool operator==(const Key&) const = default; };
    struct Hash { std::size_t operator()(const Key& k) const noexcept { std::uint64_t h = k.level + 1U; for (const std::int64_t v : {k.x, k.y}) h = (h ^ static_cast<std::uint64_t>(v)) * 0xFF51AFD7ED558CCDULL, h ^= h >> 29U; return static_cast<std::size_t>(h); } };
    struct Slot { Key key; std::uint64_t used{}, moving{}, sway{}; bool taken{}; };
    std::uint32_t across_{}, down_{}; std::uint64_t turn_{};
    std::vector<Slot> slots_; std::unordered_map<Key, std::uint32_t, Hash> places_; std::vector<std::uint32_t> table_;
};

} // namespace dve::render
