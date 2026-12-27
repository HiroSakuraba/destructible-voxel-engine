#pragma once
// Baked static shadows. How much of the sun, a lamp and a black light reaches every place on what stands still, and how
// open it lies to the sky, is worked out once with exact rays and kept: in small cells on the surfaces themselves, for
// polygons, voxels and plants alike, and in a coarse grid of the air for whatever moves between them.
// shaders/common/baked_shadow.hlsli reads it.
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "dve/render/shadow_triangles.hpp"

namespace dve::render {

struct BakedShadowSettings {
    float cellMeters{0.05F};                 // width of a cell on the surfaces
    std::uint32_t rays{16};                  // to each light, for soft edges
    std::uint32_t skyRays{32};               // for corners that lie in their own shade; 0: none
    float skyMeters{2.0F};                   // how far those look
    std::uint32_t mostCells{3'000'000U};     // more surface than that gets larger cells
    [[nodiscard]] bool validate() const noexcept;
    friend bool operator==(const BakedShadowSettings&, const BakedShadowSettings&) = default;
};
struct BakedShadowLights {
    bool sun{}, lamp{}, black{};
    Float3 sunDirection{0, 1, 0}, lampPlace{}, blackPlace{};
    float sunSpread{0.01F}, lampRadius{0.02F}, blackRadius{0.02F};  // spread: tangent of its radius
};
struct BakedShadows {
    static constexpr std::uint32_t kLongestSearch = 48U;
    float cell{};                                       // as baked, perhaps larger than asked for
    std::uint32_t cells{};
    std::vector<std::array<std::uint32_t, 2>> table;    // a power of two; mark (0: empty) and four bytes: sky, sun, lamp, black light
    std::array<std::uint32_t, 3> air{}; Float3 airOrigin{}, airStep{1, 1, 1};
    std::vector<std::uint32_t> airLight;                // the same four bytes at each point of the grid, x fastest, then y, then z
    std::uint64_t key{};                                // of the scene, the lights and the settings
    [[nodiscard]] bool empty() const noexcept { return table.empty(); }
    // Sky, sun, lamp, black light: 0 dark .. 1 open. The twin of the shader. onSurface: whether a cell answered.
    [[nodiscard]] std::array<float, 4> at(Float3 p, Float3 n, bool* onSurface = nullptr) const noexcept;
    [[nodiscard]] bool save(const std::filesystem::path& path, std::string* error = nullptr) const;
    [[nodiscard]] bool load(const std::filesystem::path& path, std::uint64_t wantedKey);  // false: not there, damaged, or of something else
};
[[nodiscard]] std::uint64_t baked_shadow_key(const std::vector<ShadowThing>& things, const BakedShadowLights& lights, const BakedShadowSettings& settings) noexcept;
// Only what is `still` casts and only what also `receives` gets cells. `stop` may end it early; then the result is empty.
[[nodiscard]] BakedShadows bake_shadows(const std::vector<ShadowThing>& things, const BakedShadowLights& lights, const BakedShadowSettings& settings, const std::atomic<bool>* stop = nullptr);

} // namespace dve::render
