# Ground Studio

Open **Materials > Ground Studio** in the SDL desktop editor. The panel runs as a separate Python 3 process using Tk. Keep the source tools and example assets available. Build the editor and player into the same directory. For a standalone launch use `python tools/ground_studio.py --bin <build-directory>`.

1. Select a **Collection** and a **Preset**. Original contains the five earlier setups. The other eight collections add 40 environment recipes. The two count sliders follow the mesh pair. Weather can be changed separately. Click Preview after adjusting a control.
2. Set the radius, seed, candidate counts, spacing and maximum slope. The combined candidate limit is 512. Rejections for spacing, water, slope and reserved paths reduce the actual count. Toggle **Leave a walking path** and **Add a tire track** as needed. **Soil strength** enables the common soil layer. **Edge fade** controls how far automatic joins reach in metres.
3. **Editor scene** uses a snapshot of the open document. **Auto preview** refreshes the Vulkan still after you pause editing. Select **Preview** to render manually or **Play** for an interactive camera. Untick Editor scene to compare with the 4.8 m sample. Standalone launches use the sample.
4. Save and load JSON presets to reuse the settings. To use the setup in a game, set the centre in world metres and select **Apply to project**. Choose the folder containing `game.dvegame`. The studio backs up the existing Lua startup file next to it, adds or replaces its marked block and copies missing example meshes. Applying replaces the previous studio layer. It also clears earlier script scatter at startup. To undo, restore the backup. Reload the game to see changes.
5. For manual integration use **Export Lua**. Place the block after the terrain is loaded. Copy the two .dmesh assets named in the export status from the sample or change their paths in the exported code. A project using custom script control flow or multiple scatter layers should use this option.

## Native preview and brushes

Open Materials > Ground Studio in the SDL desktop editor. The in-editor image has Prev, Next, Refresh and Hide controls. A companion Tk window handles preset editing and painting. Document revisions and changes to the camera position or target trigger a new export. Use Refresh for material-only edits. The first camera target supplies the patch centre. Preview freezes exported physics bodies, runs the generated ground layer in isolation and uses a perspective camera. It omits project scripts, animation and non-exportable objects. The render is asynchronous, with a short pause after edits. Export itself runs on the editor thread and can stall large scenes. Temporary snapshots live beside the binaries under ground-live-*.

In **Paint & assets**, drag over the 32 by 32 plan view. Right is +X and down is +Z. The circle is the selected radius. Density 0 excludes candidates and 9 allows full coverage. Fill with zero then paint higher values to plant selected regions. Undo restores the previous stroke. Density, mesh slots and rules save with the preset. Changing presets resets those settings, so save your edits first.

**Habitat** filters candidates by wetness, slope or stone. **Clustering** groups them in deterministic patches. **Max traffic** rejects worn ground. Spacing is measured between candidate centres, without checking mesh bounds. Empty slots use the preset meshes. Import a cooked .dmesh into the shared GroundLibrary folder beside the checkout, then select it in either slot. Applying copies the chosen meshes into the project. When sharing a JSON preset, include custom mesh files separately.

## Environment library

The recipes in `tools/ground_environments.txt` set the ground colour, roughness, scene look, weather, placement seed, spacing, scale and mesh pair. The script applies the look before setting precipitation and sky. Ground Studio saves a reference to the profile with your slider overrides. Older JSON presets use the original soil finish. The preset names describe surface treatments. They preserve your terrain geometry and existing gameplay and audio. For example, Black ice gives the ground a dark glossy finish but leaves friction unchanged. Floating islands does not create landforms. Trees, plants and rocks are small stylized scatter meshes for the sample area.

| Collection | Presets |
| --- | --- |
| Original | Rain garden, Frosted meadow, Dry gravel, Forest floor, Storm trail |
| Woodland | Pine forest, Ancient forest, Autumn woodland, Mossy forest, Rainforest |
| Mountain | Alpine meadow, Scree slope, Granite cliffs, Volcanic ridge, Mountain pass |
| Winter | Fresh snowfall, Deep powder, Melting snow, Frozen tundra, Black ice |
| Desert | Sand dunes, Cracked earth, Rocky desert, Salt flats, Canyon floor |
| Wetlands | Swamp, Muddy riverbank, Marsh, Flooded meadow, Tropical shoreline |
| Urban | Weathered asphalt, Wet pavement, Cracked concrete, Cobblestone, Abandoned street |
| Industrial | Gravel yard, Construction site, Oil-stained concrete, Scrapyard, Blasted battlefield |
| Fantasy | Floating islands, Crystal forest, Enchanted meadow, Volcanic wasteland, Storm-cloud kingdom |

Use `world.ground_finish(r,g,b,roughness)` with linear colour channels and roughness from 0 to 1 for custom tracked ground. The finish affects the upward surfaces of all tracked patches in this world. The original material still contributes detail. Snow and wetness layer over that finish.

## Player sample

Run the mixed polygon and voxel sample from the repository root with a built player on your path.

```sh
dve_player --project examples/ground_starter --renderer vulkan --tile-contrast --quality fast --ao off --sun 190,19 --free-camera
```

Nine footfalls cross a polygon soil ramp onto destructible sand. Rain reaches both surfaces. The basin on the right collects water and the rocks and grass use a fixed seed. See [walk.lua](../examples/ground_starter/walk.lua) for a runnable example.

Use **1** for dry, **2** for rain, **3** for storm, **4** for snow, **5** for thaw and **6** to toggle the dirt blend. Weather keys change the ground climate over six seconds. **7** switches between gradual changes and instant aged previews. Use instant mode for immediate snow accumulation. Press **F5** to quicksave and **F9** to quickload. The demo saves its next footfall and the blend and timing toggles.

## Quick setup

```lua
world.ground_area(0,0,0,2.4,0.6)
world.ground_preset("rain")
world.ground_blend(0.8)
local sites = world.ground_scatter{seed=82, count=40, radius=2, spacing=0.3, slope=25, traffic=0.2}
for _,site in ipairs(sites) do
    local p = site.position
    assert(world.ground_instance("Stone.dmesh",p.x,p.y,p.z,site.yaw,site.scale))
end
```

- `ground_area(x,y,z,radius,feather[,pitch])` casts an 8 m downward probe from 2 m above the centre height on a square grid, with up to 64 steps per side of the centre. Default pitch is 0.1 m. An exact squared Euclidean distance transform on the sampled X/Z grid feathers changes of object or material within two pitches of height. The result combines with relative elevation over a 5 by 5 neighbourhood to fill depressions and reduce coverage on ridges. This is a surface height field, with no volumetric representation of walls or caves. Run it again after editing the terrain. Use adjacent patches for larger landscapes. Zero feather disables automatic joins. Only visible top surfaces participate. This is a material transition and leaves mesh geometry unchanged.
- `ground_instance(path,x,y,z,yaw,scale)` shares a cooked polygon prototype with other visual props. The Vulkan player groups matching opaque submeshes for instancing. Snow uses the supporting cell and upward face direction. Use tracked terrain and place the pivot on the ground. Limits are 128 prototypes and 16,384 placements per host. These visual instances have no collision bodies. Use `ground_clear()` to clear script instances before reseeding. Use ordinary game objects for interactive props.
- `ground_tire(x1,y1,z1,x2,y2,z2[,width,load])` stamps a tread segment up to 32 m long. Width defaults to 0.2 m and supported mass to 400 kg per wheel. Feed consecutive wheel positions when a vehicle moves. There is no automatic vehicle hookup.
- `ground_transition(name,seconds)` smoothly interpolates current rain, snowfall, temperature and sunlight toward dry, rain, storm, snow or thaw. Replacing a transition starts from its current interpolated values. Ground Studio's Fade field generates this call when positive. Zero in the editor uses the aged preset instead. Gradual changes advance at game speed, so heavy snow adds about 1 mm every 36 seconds. Sky categories switch at rainfall thresholds. The surface layer changes on whole seconds. Snowfall is ground accumulation, with no airborne snow particles.
- `ground_preset(name[,seconds])` sets the sky and rain dial and advances only the ground clock. Defaults are rain and storm (60 seconds), snow (30 minutes), thaw (one hour) and dry (one day). Pass 0 for natural timing. This advances wear recovery too. Snow accumulates on surfaces under a calm sky. Thaw and dry depend on the previous snow depth. Use `ground_weather` for custom rates.
- `ground_blend(amount)` mixes a common procedural dirt pattern into tracked top surfaces in world coordinates, including roughness and metallic response. Zero disables it. Values up to 1 increase coverage. To feather a join, use `ground_blend(amount,x,z,yaw,halfWidth)`. The line passes through (x,z), runs along +Z at zero degrees and turns toward +X. The half-width is in metres. Both materials converge on the same soil colour and roughness at that line. One line is active per world. The layer suits stationary terrain. It does not weld geometry or copy neighbouring texture maps.
- `ground_scatter{...}` returns ground hits in a disk around x, y, z (default origin). Radius defaults to 2 metres, count 32 (maximum 512), seed 1, minimum horizontal spacing 0.25 metres and probe length 4 metres. Optional filters are maximum slope in degrees (35), maximum water depth in metres (0.005), maximum traffic (1) and kind (any StepKind by default). It tries up to 16 candidates per requested point. Dense settings can produce fewer hits. Each result includes yaw in degrees and scale in [min_scale,max_scale] (default 0.8 to 1.2). The example passes the scale to each render instance.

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

Ground history is included in new saves when active. Defaults cap storage at 131,072 cells, 16,384 impression tiles and 4,096 pages. Each print uses eight by eight samples per face (1.25 cm pitch on a 10 cm voxel). Shading changes leave collision geometry intact. Puddle depth comes from a local flood with a sixteen-column apron around a brick. Larger drainage networks may cross this boundary. Use upright, uniformly scaled voxel terrain for physical footprint and basin dimensions. Material names and metallic values select step defaults. Polygon terrain uses the topmost mesh surface at 10 cm local column centres. Use upright, stationary terrain with material slots 0 through 254. Field material IDs are the polygon slot plus one. Overhangs, stacked layers, narrow edges, very steep slopes and deformed rigs are outside this model. Polygon heights are quantized for drainage. The original triangles still determine ray hits and physics. Footprints belong to the object under each contact and can clip at an object seam.

The GPU uses packed signed brick coordinates (16 bits for X/Z and 14 for Y), an eight-probe page table and the existing effects frame buffer. The compact mirror is rebuilt for active frames. The CPU query remains authoritative. The optional versioned `dve.ground` section stores active cells, tread and footprint tiles, surface finishes, weather history and transition state. Saves without this section start with empty ground history. A restored world rebuilds derived lookup tables and drainage caches. Transient footstep sounds are discarded. Scatter is generated by the startup recipe. Terrain edits after startup do not automatically replant props.

Run dve_ground_fields_tests, dve_game_world_tests, dve_game_script_tests, dve_voxel_textures_tests, dve_player_surfaces_tests and dve_player_runtime_tests after changing the integration. On a graphical desktop, run `python tests/test_ground_studio.py <path-to-dve_player>` for preset generation, backup, asset conflict and Vulkan preview checks.

## Scatter streaming and VR preview

Choose **Scatter range** in Ground Studio for preview and play. This session setting does not change the saved recipe or the number of props planted. For a standalone Vulkan launch use the corresponding player arguments.

| Choice | Arguments | Behavior |
| --- | --- | --- |
| Unlimited | none | Keep every placement available, including distant shadow casters. |
| Near 25 m | `--scatter-range 25` | Limit mesh preparation and reject objects far behind the camera. |
| Wide 100 m | `--scatter-range 100` | Keep a larger working set for open scenes. |
| VR 60 m | `--scatter-vr` | Keep nearby props in all directions for head turns. Add `--scatter-range M` to override the radius. |

Distances are in metres, from 1 to 5000. Use `--draw-hidden` to bypass streaming for comparisons. A finite range can remove distant reflections and shadows. Desktop modes keep one quarter of the radius behind the camera. Bounds include scale and a movement margin of 5 percent clamped to 0.25–4 metres. Individual placements may enter or leave in groups as the camera crosses the margin. Use Unlimited for large buildings and long sightlines.

Vulkan computes one visibility bit per placement for both Stream sidecars and Lua ground props. The renderer polls a completed fence before reading the mask and preparing the retained draws. It reuses bounds and prototype order, updates the camera header on movement, and uses CPU selection while results are pending or unavailable. The console reports `scatter_resident` and whether the last frame used a GPU mask. Prototypes stay available in CPU memory. GPU mesh caches can release unused prototypes. This is draw residency with CPU submission, without disk paging or GPU indirect draws.

VR preview uses a single desktop camera. The separate Android OpenXR smoke renderer uses per-eye visibility and a shared detail choice. Only a zero visibility mask permits discarding an object from both views. Validate timing and visual comfort on a headset before selecting a shipping range.

Run `python tests/test_scatter_stream.py <path-to-dve_player>` to verify visibility, mask boundaries, replacement of a layer and matching Vulkan screenshots.
