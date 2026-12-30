# Ground contacts in the DVE player

Run the mixed polygon and voxel sample from the repository root with a built player on your path.

```sh
dve_player --project examples/ground_starter --renderer vulkan --tile-contrast --quality fast --ao off --sun 190,19 --free-camera
```

Nine footfalls cross a polygon soil ramp onto destructible sand. The script checks rain on both surfaces, a shallow basin and reproducible rock placements. See [walk.lua](../examples/ground_starter/walk.lua) for a runnable example.

Use **1** for dry, **2** for rain, **3** for storm, **4** for snow, **5** for thaw and **6** to toggle the dirt blend. Each press applies a preset once. Repeated snow presses build a deeper layer.

## Quick setup

```lua
world.ground_patch(-1,0,0,20) -- one call per terrain object
world.ground_patch(1,0,0,20)
world.ground_preset("rain")
world.ground_blend(0.8,0,0,0,0.75)
local sites = world.ground_scatter{seed=82, count=40, radius=2, spacing=0.3, slope=25, traffic=0.2}
for _,site in ipairs(sites) do
    local p = site.position
    local id = assert(world.spawn_asset("Stone.dmesh",p.x,p.y,p.z,false,false))
    world.set_rotation(id,0,site.yaw,0)
end
```

- `ground_preset(name[,seconds])` sets the sky and rain dial and advances only the ground clock. Defaults are rain and storm (60 seconds), snow (30 minutes), thaw (one hour) and dry (one day). Pass 0 for natural timing. This advances wear recovery too. Snow accumulates on surfaces under a calm sky. Thaw and dry depend on the previous snow depth. Use `ground_weather` for custom rates.
- `ground_blend(amount)` mixes a common procedural dirt pattern into tracked top surfaces in world coordinates, including roughness and metallic response. Zero disables it. Values up to 1 increase coverage. To feather a join, use `ground_blend(amount,x,z,yaw,halfWidth)`. The line passes through (x,z), runs along +Z at zero degrees and turns toward +X. The half-width is in metres. Both materials converge on the same soil colour and roughness at that line. One line is active per world. The layer suits stationary terrain. It does not weld geometry or copy neighbouring texture maps.
- `ground_scatter{...}` returns ground hits in a disk around x, y, z (default origin). Radius defaults to 2 metres, count 32 (maximum 512), seed 1, minimum horizontal spacing 0.25 metres and probe length 4 metres. Optional filters are maximum slope in degrees (35), maximum water depth in metres (0.005), maximum traffic (1) and kind (any StepKind by default). It tries up to 16 candidates per requested point. Dense settings can produce fewer hits. Each result includes yaw in degrees and scale in [min_scale,max_scale] (default 0.8 to 1.2). The example uses fixed-size assets. Collect all sites before spawning to avoid projecting onto earlier props. For many instances feed a placement system instead of spawning individual physics objects.

## Ground contacts

Games can report foot contacts from animation events. The player queries the struck voxel, updates the local surface and queues a spatial procedural sound. A query alone has no side effects. The Vulkan player reads the field on voxel and polygon terrain. The world also exposes it to C++ through GameWorld and to Lua through the following calls.

```lua
-- Use the surface under a point near the middle of a walkable voxel floor.
world.ground_patch(0, 0, 0, 16)
world.ground_weather(0.8, 0, 10, 0.25)
world.ground_traffic(0.25, 0, 0.25, 0.7)

-- On heel strike, supply the foot position, horizontal heading, mass,
-- downward speed, sole length and width, in metres, kilograms and seconds.
local step = world.ground_step(0, 0, 0, 0, 1, 75, 0.8, 0.27, 0.10)
if step then
    local surface = world.ground_at(0, 0, 0)
    assert(surface.traffic > 0)
end
```

- `ground_at(x,y,z[,probe])` probes downward from a quarter of the probe length above the point. The default length is 1.5 m. A miss returns nil. Hits include id, material, position, normal, kind (StepKind), film, soak, wet, puddle, traffic, headingCos2, headingSin2, sink, compaction, snow (SnowState) and snowDepth. Depths are metres.
- `ground_step(x,y,z[,hx,hz,kg,speed,length,width])` returns the updated hit. Heading components are in [-1,1]. Call once per contact. The player drains up to 32 sounds per rendered frame. A custom host can consume GameWorld::ground_sounds and call clear_ground_sounds.
- `ground_patch(x,y,z[,radius])` tracks a square of ground on the same object, up to 32 voxels either side of the hit and four cells above and below. Use it for visible weather on an area before anyone walks there. Footsteps track their own cells.
- `ground_weather(rain,snowfall,celsius,sun)` overrides the player's environment input for this session. Rain, snowfall and sun range from 0 to 1. Temperature ranges from -100 to 100. Weather advances in whole simulation seconds. With no override, an explicit player weather rain dial feeds the field, with freezing precipitation treated as snow.
- `ground_traffic(x,y,z,amount)` seeds a worn spot with a minimum traffic value between 0 and 1. Repeated footfalls raise traffic towards saturation. Opposite directions reinforce the same axis.
- `dve_player --renderer vulkan --tile-contrast` preserves base-colour contrast across blended seams on materials with triplanar anti-tiling. The coarsest mip supplies the mean. Alpha and data textures use the original filter.

## Limits

Ground history resets on world restore. Defaults cap storage at 131,072 cells, 16,384 impression tiles and 4,096 pages. Each print uses four by four samples per face. Shading changes leave collision geometry intact. Puddle depth comes from a local flood with a sixteen-column apron around a brick. Larger drainage networks may cross this boundary. Use upright, uniformly scaled voxel terrain for physical footprint and basin dimensions. Material names and metallic values select step defaults. Polygon terrain uses the topmost mesh surface at 10 cm local column centres. Use upright, stationary terrain with material slots 0 through 254. Field material IDs are the polygon slot plus one. Overhangs, stacked layers, narrow edges, very steep slopes and deformed rigs are outside this model. Polygon heights are quantized for drainage. The original triangles still determine ray hits and physics. Footprints belong to the object under each contact and can clip at an object seam.

The GPU uses packed signed brick coordinates (16 bits for X/Z and 14 for Y), an eight-probe page table and the existing effects frame buffer. The compact mirror is rebuilt for active frames. The CPU query remains authoritative. Ground effects are session-local and excluded from save files.

Run dve_ground_fields_tests, dve_game_world_tests, dve_game_script_tests, dve_voxel_textures_tests, dve_player_surfaces_tests and dve_player_runtime_tests after changing the integration.
