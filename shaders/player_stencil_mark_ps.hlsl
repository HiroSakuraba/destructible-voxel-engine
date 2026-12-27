// Stencil shadows: pixels that lie inside of a body lose one light. The colour is multiplied into the picture.
#include "common/live_bindings.hlsli"
DVE_LIVE_BIND(0,0) cbuffer StencilMarkConstants : register(b0) { float4 gKeeps; };
float4 main(float4 position : SV_Position) : SV_Target0 { return gKeeps; }
