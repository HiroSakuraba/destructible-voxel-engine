// Stencil shadows: bodies of darkness, only counted
#include "common/live_bindings.hlsli"
DVE_LIVE_BIND(0,0) cbuffer StencilVolumeConstants : register(b0) { float4x4 gViewProjection; };
float4 main(DVE_LIVE_LOCATION(0) float3 position : POSITION) : SV_Position { return mul(gViewProjection, float4(position, 1.0F)); }
