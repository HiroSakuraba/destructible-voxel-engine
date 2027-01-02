#pragma once
#include "dve/render_environment.hpp"
#include <cstdint>
#include <span>
#include <string>

namespace dve::render {
// Resolve a bottom-up interleaved linear RGBA image in one pass.
[[nodiscard]] bool resolve_bottom_up_rgba(std::span<const float> linear,
    std::uint32_t width, std::uint32_t height, float exposure, TonemapOperator op,
    std::span<std::uint8_t> output, std::string* error);
}
