#pragma once

#include "dve/player/player_renderer.hpp"
#include "dve/player/stream_placements.hpp"

namespace dve::player {

std::unique_ptr<IPlayerRenderer> make_raysynapse_renderer(
    void* hwnd, std::filesystem::path shaderDirectory, bool vsync, bool antialias, bool denoise, bool capture,
    std::span<const StreamPlacement> placements);

} // namespace dve::player
