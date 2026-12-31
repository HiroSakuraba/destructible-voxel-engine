#define DVE_R3V 1
[[vk::binding(7,0)]] StructuredBuffer<float4> gBeamField : register(t7);
#include "player_fog_ps.hlsl"
