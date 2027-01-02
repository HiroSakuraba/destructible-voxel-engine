#include "common/live_bindings.hlsli"
DVE_LIVE_BIND(0,0) StructuredBuffer<uint4> gImage : register(t0);
float4 main(float4 position:SV_Position, float2 uv:TEXCOORD0):SV_Target0 {
    return asfloat(gImage[16 + uint(position.x) + uint(position.y)*gImage[0].y]);
}
