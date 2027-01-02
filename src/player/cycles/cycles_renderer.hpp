#pragma once
#include "cycles_options.hpp"
#include "dve/player/player_renderer.hpp"
namespace dve::player {
std::unique_ptr<IPlayerRenderer> make_cycles_renderer(IFrameBlitter*, unsigned bounces, bool denoise, CyclesOptions);
}
