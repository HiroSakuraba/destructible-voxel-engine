// Clear crystals and water, without cut stones. A driver's translation of player_crystal_ps takes three times as long, so that
// one is left to scenes that hold more than one of these kinds (crystal_pass.cpp).
#define DVE_NO_GEMS
#include "common/compiler.hlsli"
#define DVE_KEPT DVE_NOINLINE
#include "player_crystal_ps.hlsl"
