#include "common/live_bindings.hlsli"
DVE_LIVE_BIND(3,0) RWStructuredBuffer<uint> flux : register(u3);
[numthreads(64,1,1)]
void main(uint3 tid : SV_DispatchThreadID) { flux[tid.x]=0; }
