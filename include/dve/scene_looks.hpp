#pragma once

// A whole look for a scene by one name: sun, sky, weather, air, exposure and shadows that go together. Every look comes in
// two makes, for games and for film. A look only sets fields of RenderEnvironment, so every dial can still be turned after
// it, and it says nothing about what stands in the scene: polygons, voxels and plants all take it. docs/SCENE_LOOKS.md

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "dve/render_environment.hpp"

namespace dve {

enum class LookMake : std::uint8_t { Game, Film };

struct SceneLook {
    const char* name;    // --look, world.set_look
    const char* shows;
};

inline constexpr std::array<SceneLook, 10> kSceneLooks{{
    {"fair-day", "blue sky with heaped clouds, sun at 42 degrees"},
    {"golden-hour", "a low sun, long warm shadows, towers of cloud lit by the evening"},
    {"blue-hour", "after sunset: a glowing horizon, soft blue light, no hard shadows"},
    {"pink-cloud-sea", "above a sea of clouds at dawn, pink and lilac"},
    {"golden-cloud-sea", "above a sea of clouds with the sun just over it"},
    {"soft-overcast", "a closed grey sky: light from everywhere, faint shadows"},
    {"misty-morning", "a pale sun through ground mist"},
    {"storm-light", "dark clouds, cold light, rain on wet ground"},
    {"moonlit-night", "moonlight and stars, blue as eyes see it"},
    {"studio", "soft lamps in front of plain grey, for looking at one thing"},
}};

[[nodiscard]] std::optional<std::size_t> find_scene_look(std::string_view name) noexcept;
[[nodiscard]] std::string scene_look_names();   // "fair-day, golden-hour, ..."
// The compass direction of the sun stays the scene's own; only its height is the look's.
void apply_scene_look(std::size_t look, LookMake make, RenderEnvironment& environment) noexcept;
// "golden-hour" or "golden-hour:film"; without a make it is for games
[[nodiscard]] bool parse_scene_look(std::string_view text, std::size_t& look, LookMake& make) noexcept;

} // namespace dve
