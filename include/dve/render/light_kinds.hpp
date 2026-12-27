#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "dve/render_environment.hpp"

namespace dve::render {

// Kinds of light and ways of seeing by name, in the order in which a key steps through them.
[[nodiscard]] std::string_view light_kind_name(RenderEnvironment::LightKind kind) noexcept;
[[nodiscard]] std::optional<RenderEnvironment::LightKind> find_light_kind(std::string_view name) noexcept;
[[nodiscard]] std::string light_kind_names();
[[nodiscard]] RenderEnvironment::LightKind next_light_kind(RenderEnvironment::LightKind kind) noexcept;
[[nodiscard]] std::string_view sight_name(RenderEnvironment::Sight sight) noexcept;
[[nodiscard]] std::optional<RenderEnvironment::Sight> find_sight(std::string_view name) noexcept;
[[nodiscard]] std::string sight_names();
[[nodiscard]] RenderEnvironment::Sight next_sight(RenderEnvironment::Sight sight) noexcept;

// Puts the light that `environment.lightKind` names in place of the scene's own: sun, sky, lamp and black light.
// What a scene has set itself about its lamp (place, cone, reach, size, colour) stays. Scene does nothing.
void use_light(RenderEnvironment& environment) noexcept;

} // namespace dve::render
