#pragma once
#include "cycles_options.hpp"
#include "dve/hdri.hpp"
#include "dve/player/player_renderer.hpp"
namespace dve::player {
EnvironmentImage2D read_world_exr(std::span<const std::byte> bytes);
std::unique_ptr<IPlayerRenderer> make_cycles_renderer(IFrameBlitter*, unsigned bounces, bool denoise, CyclesOptions);
}
