#define DVE_VIRTUAL_PAGES
#define DVE_HW
#include "common/live_bindings.hlsli"
DVE_LIVE_BIND(10,0) RaytracingAccelerationStructure gTop : register(t10);
#include "player_transport_cs.hlsl"
