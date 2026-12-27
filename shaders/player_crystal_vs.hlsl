// Clear crystals of solid graphs in dve_player: vertices are in the specimen's own space.
#include "crystal/player_crystal_shared.hlsli"

CrystalPoint main(DVE_LIVE_LOCATION(0) float4 position : POSITION, DVE_LIVE_LOCATION(1) float4 normal : NORMAL) {
    CrystalPoint o;
    o.x = position.xyz;
    o.n = normal.xyz;
    o.crystal = asuint(position.w); o.more = normal.w;
    o.clip = mul(gViewProjection, float4(ToWorld(position.xyz), 1.0F));
    return o;
}
