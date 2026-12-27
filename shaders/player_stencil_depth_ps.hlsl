// Stencil shadows: the depth of the scene once more, beside a stencil buffer
#include "common/live_bindings.hlsli"
DVE_LIVE_IMAGE(0,0) Texture2D<float> gDepth : register(t0);
DVE_LIVE_IMAGE(0,0) SamplerState gDepthSampler : register(s0);
float main(float4 position : SV_Position) : SV_Depth { return gDepth.Load(int3(int2(position.xy), 0)); }
