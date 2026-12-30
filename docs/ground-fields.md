# Ground contacts in the DVE player

Run the sand sample from the repository root with a built player on your path.

```sh
dve_player --project examples/ground_starter --renderer vulkan --tile-contrast --quality fast --ao off --sun 190,19 --free-camera
```

Nine scripted footfalls cross the left side. The depression on the right spans multiple bricks. The script verifies that rain pools there after two seconds.

Games can report foot contacts from animation events. The player queries the struck voxel, updates the local surface and queues a spatial procedural sound. A query alone has no side effects. The Vulkan player reads the field on voxel surfaces. The world also exposes it to C++ through GameWorld and to Lua through the following calls.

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
- `ground_patch(x,y,z[,radius])` tracks a square of horizontal ground on the same object, up to 32 voxels either side of the hit and four voxels above and below. Use it for visible weather on an area before anyone walks there. Footsteps track their own cells.
- `ground_weather(rain,snowfall,celsius,sun)` overrides the player's environment input for this session. Rain, snowfall and sun range from 0 to 1. Temperature ranges from -100 to 100. Weather advances in whole simulation seconds. With no override, an explicit player weather rain dial feeds the field, with freezing precipitation treated as snow.
- `ground_traffic(x,y,z,amount)` seeds a worn spot with a minimum traffic value between 0 and 1. Repeated footfalls raise traffic towards saturation. Opposite directions reinforce the same axis.
- `dve_player --renderer vulkan --tile-contrast` preserves base-colour contrast across blended seams on materials with triplanar anti-tiling. The coarsest mip supplies the mean. Alpha and data textures use the original filter.

## Limits

Ground history resets on world restore. Defaults cap storage at 131,072 cells, 16,384 impression tiles and 4,096 pages. Each print uses four by four samples per face. Shading changes leave collision geometry intact. Puddle depth comes from a local flood with a sixteen-column apron around a brick. Larger drainage networks may cross this boundary. Use upright, uniformly scaled voxel terrain for physical footprint and basin dimensions. Material names and metallic values select step defaults. Polygon and rig hits have no voxel field.

The GPU uses packed signed brick coordinates (16 bits for X/Z and 14 for Y), an eight-probe page table and the existing effects frame buffer. The compact mirror is rebuilt for active frames. The CPU query remains authoritative. Ground effects are session-local and excluded from save files.

Run dve_ground_fields_tests, dve_game_world_tests, dve_game_script_tests, dve_voxel_textures_tests, dve_player_surfaces_tests and dve_player_runtime_tests after changing the integration.
