#ifndef DVE_RAIN_SHELTER_HLSLI
#define DVE_RAIN_SHELTER_HLSLI
// What stands between a place and the falling rain: one more shadow map, looking down along the rain (aim_rain_map in
// src/player/vulkan_player_renderer.cpp). It lies in the sun's atlas behind the maps of the lamps.
// place: xyz its middle, w half its width in metres (0: no map, everything lies open)
// fall:  xy metres aside for each metre down (x, z), z which map, w how much the light comes from all sides (0 .. 1)
static const float kRainReach = 80.0; // metres above and below the middle

// Where in the atlas (at), how deep (stored values below it are roofs), the tile (xy size, zw corner). False: outside the map.
bool RainSpot(float3 p, float4 place, float4 fall, float2 grid, out float2 at, out float depth, out float4 tile, out float edge) {
    const float3 f = normalize(float3(fall.x, -1.0, fall.y)), r = normalize(cross(f, float3(0, 0, 1))), u = cross(r, f), q = p - place.xyz;
    const float2 way = float2(dot(q, r), -dot(q, u)) / max(place.w, 1.0e-3);
    const uint map = uint(fall.z + 0.5), across = max(uint(grid.x + 0.5), 1u);
    tile = float4(1.0 / max(grid, 1.0), float2(map % across, map / across) / max(grid, 1.0));
    at = (way * 0.5 + 0.5) * tile.xy + tile.zw; depth = dot(q, f) / (2.0 * kRainReach) + 0.5;
    const float far = max(abs(way.x), abs(way.y)); edge = smoothstep(0.85, 0.99, far);
    return place.w > 0.0 && far < 0.99 && depth > 0.0 && depth < 1.0;
}
#endif
