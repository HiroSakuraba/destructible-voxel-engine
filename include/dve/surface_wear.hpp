#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace dve {

struct VoxelMaterialDefinition;

// What use does to a smooth surface, and what a painter lays under and over it: scratches, haze, chips, prints,
// scrapes, metal flakes under the clear coat, wax on top. All of it is worked out where it is seen
// (shaders/common/paint_wear.hlsli): no pictures, no repeat, sharp at any distance. Lengths are metres on the object,
// angles radians. The defaults show nothing.
struct SurfaceWear {
    float amount{0.0F}, spacing{0.0011F}, length{0.011F}, width{0.00004F};
    float direction{0.6F}, spread{1.0F}, second{0.0F}, secondTurn{1.3F};
    float curve{0.5F}, wander{0.0F}, patches{0.0F}, patchSize{0.045F};
    float haze{0.0F}, deep{0.0F}, rainbow{0.35F}, seed{3.0F};
    float flakes{0.0F}, flakeSize{0.00026F}, flakeTilt{0.20F}, flakeHue{0.7F};
    float wax{0.0F}, streaks{0.0F};
    float pits{0.0F}, pitSize{0.0009F}, runs{0.0F}, prints{0.0F};
    float scrapes{0.0F}, gouges{0.0F}, tarnish{0.0F}, grain{0.0F};
    float lines{0.0F}, whiten{0.0F}, leather{0.0F}, leatherSize{0.001F};
    bool operator==(const SurfaceWear&) const = default;
};
inline constexpr std::size_t kSurfaceWearFloatCount = 34U;

struct SurfaceWearDial {
    const char *name, *label, *unit, *help;
    float SurfaceWear::* value;
    float minimum, maximum, step;
};
// In the order of the struct; files keep the values in this order.
[[nodiscard]] std::span<const SurfaceWearDial, kSurfaceWearFloatCount> surface_wear_dials() noexcept;
[[nodiscard]] std::array<float, kSurfaceWearFloatCount> surface_wear_values(const SurfaceWear& wear) noexcept;
void set_surface_wear_values(SurfaceWear& wear, const std::array<float, kSurfaceWearFloatCount>& values) noexcept;
// Anything to see at all. Files and hashes hold the settings only then, so other materials keep their old bytes.
[[nodiscard]] bool surface_wear_present(const SurfaceWear& wear) noexcept;
[[nodiscard]] bool surface_wear_valid(const SurfaceWear& wear) noexcept;
[[nodiscard]] std::uint64_t surface_wear_hash(const SurfaceWear& wear) noexcept;

// Named looks. `settings` is dials by name ("amount=.14 haze=.08") and, for the material under them, rgb=r,g,b (linear),
// metal, rough, coat (roughness of the clear coat; coat=none for a bare surface).
struct SurfaceWearLook { const char *name, *label, *family, *settings; };
[[nodiscard]] std::span<const SurfaceWearLook> surface_wear_looks() noexcept;
[[nodiscard]] const SurfaceWearLook* find_surface_wear_look(std::string_view name) noexcept;
// Dials from such a text; names it does not know are an error. With `material`, its colour, metal and coat are set too.
[[nodiscard]] bool parse_surface_wear(std::string_view settings, SurfaceWear& wear, VoxelMaterialDefinition* material, std::string* error = nullptr);
// The whole look, material included, as a definition of its own.
[[nodiscard]] VoxelMaterialDefinition make_surface_wear_material(const SurfaceWearLook& look);

} // namespace dve
