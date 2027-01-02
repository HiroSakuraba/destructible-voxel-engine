# Light, surfaces and water in the Vulkan player

Use the [Foundry particle lab](PARTICLE_LAB.md) to compare scene lights, fire, smoke, spray and cloud shade.

`dve_player PROJECT --renderer vulkan` draws the same scene lights, surface effects and water as the CPU player. Three
tests render the same view with both and compare the pictures: `dve_player_lighting_tests`, `dve_player_surfaces_tests`
and `dve_player_water_tests`. Set `DVE_PLAYER_SURFACES_DIR` to a folder to keep the pictures.

## Quality

`--quality` means the same as on the CPU (`VulkanPlayerRendererOptions::quality`).

| | `fast` (default) | `balanced` | `reference` |
|---|---|---|---|
| Lamps per point | up to 2 | up to 2 | as the scene says |
| Path-traced bounces | off | up to 2 | as the scene says |
| Sun shadows | hard | hard | soft, contact or both, as the scene says |
| Glass and mirrors by rays, caustics | with lamps only | with lamps only | on |

The scene's settings are those of `RenderEnvironment`; docs/cpu-scene-lighting-2026-10-22.md describes them.

## How it works

- **Surfaces** (`shaders/common/surface_layers.hlsli`, `surface_extras.hlsli`): sheen, iridescence, clear coat, two-sided
  leaves, traced displacement, anti-tiling, decals and damage marks are part of the normal material shader.
- **Light that needs rays** (`src/player/effects_scene.*`, `effects_pass.*`, `shaders/player_effects_ps.hlsl`): lamps of
  every kind with flicker and IES profiles, glowing surfaces, soft and contact shadows, light through skin and wax,
  path-traced bounces, glass, mirrors and caustics. Rays meet the drawn faces themselves, voxel or polygon, through two
  levels of boxes; no hardware ray tracing is needed. A scene that has none of this skips the pass and costs what it did.
- **Water and bloom** (`src/player/finish_pass.*`, `shaders/player_finish_ps.hlsl`): the ocean's waves, wakes and surf are
  evaluated at every pixel with the formulas of `OceanField`, so what is drawn is what moves the boats. Under water: colour
  lost with distance and depth, the water's glow, lamps and their beams. Then bloom, and spray over the picture.

## Differences from the CPU player

- The first start after a shader or driver change is slow: the graphics driver takes about 45 s for the ray shader and
  40 s for the material shader. With a window, `dve_player` keeps the result in `vulkan-shaders.bin` in the game's
  save folder and later starts take seconds. Runs without a window keep it only when `DVE_PSO_CACHE_FILE` names a file.
- The ocean's surface is shaded at every pixel, not once per 2x2 pixels, so its horizon is finer.
- In reflections, through glass and in later bounces, materials keep their colour, roughness and glow maps, but not
  procedural patterns, normal maps, layers, decals or marks.
- Plants of a `.veg` field receive lamps but are not seen by rays: they cast no shadow from a lamp and show in no mirror.
- Fine relief is not shaded from lamps by its own bumps.
- Light passes through two-sided leaves on voxels too; the CPU does it on polygons only.
- The caustic map is computed on the processor when the scene's glass or the sun changes.
- Not on the GPU yet: racing effects and the prototype HUD.
