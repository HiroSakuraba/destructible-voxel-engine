# Shared HDR environment

The player loads one equirectangular panorama for DVE CPU, Vulkan (including
XeSS), RaySynapse and both Cycles devices. Use scene-linear RGB in Rec. 709
primaries. No display transform or white balance is baked into the panorama.
The centre of the image faces +X, the top faces +Y, and the right quarter
faces +Z. Positive rotation moves the light at +X toward +Z.

## Author a game world

Place `world.dveworld` beside `game.dvegame`. For example, the following
world rotates a studio map 90 degrees, halves the radiance and disables
the scene sun so a bright source in the image can serve as the key light.

```text
DVE_WORLD 1
"lighting/studio sky.hdr" 0.5 90 off
```

The fields in order are the quoted project-relative path, nonnegative
strength, rotation in degrees and `on` or `off` for the scene sun. Use
forward slashes. Include both files in the pak. The player reads through
the game content source, which enforces project boundaries and verifies
packed entries. A malformed or missing world asset fails the load.

The world is shared across scenes in the project. It replaces the procedural
sky, sky/ground gradient and studio lighting preset. Explicit local lights
remain active. The default DVE fill gain (0.65) becomes 1 for a panorama.
This also affects a scene explicitly set to 0.65, which the player cannot
distinguish from the default. Other gain values and disabled GI are retained. The player loads the map once at startup. Changing a world
file requires a restart. Scripted rotation and per-scene maps remain future
work.

## Inspect a shot

```powershell
& "$build/dve_player.exe" --project ./assets/rainbow --render-profile cinematic `
  --hdri "E:/lighting/studio sky.hdr" --hdri-strength 0.5 --hdri-rotation 90 --hdri-sun off
```

Use `--render-profile movie` or `--renderer cpu` with the same world options.
`--hdri FILE` selects an external file and replaces the project world settings
with strength 1, rotation 0 and sun on unless overridden. Without `--hdri`,
the individual settings override the authored world. `--sky colors` or
`--sky physical` skips the authored world. Combining either with explicit HDR
options is an error.

## Formats and renderer differences

* Radiance RGBE works without Cycles. Use Y-major scanlines in either
  direction with flat pixels, legacy runs or per-channel RLE.
* OpenEXR input uses the optional Windows Cycles v9 DLL even for other
  renderers. Decoding requires no Cycles device. Use full-resolution
  `R`, `G`, `B` channels or the DVE `ViewLayer.Combined` group. Alpha and
  color-space metadata are ignored. Supply unassociated RGB. Negative
  radiance is clamped to zero. Nonfinite pixels fail the load.
* Inputs are limited to 512 MiB encoded, 64 Mi pixels decoded, 32768 per
  side, and at least 4 by 2. Prefer a 2:1 aspect ratio. GPU texture limits
  and available memory may be lower. A float RGB 8K panorama alone needs
  384 MiB at 8192 by 4096. Uploads, filtering and renderer copies need
  additional memory.
* CPU shading uses a cosine-weighted hemisphere integral tabulated by
  surface normal. The world is filtered with latitude-dependent solid
  angle weights before diffuse integration and real-time reflection
  baking. Small emitters can broaden and the real-time integrators can
  differ from path-traced results. Screen-space effects without a sky
  lookup use hemisphere averages. Weather overlays are renderer-specific.
* Vulkan and RaySynapse keep source resolution for the visible background.
  Their lighting uses filtered tables and precomputed reflection maps.
  XeSS reconstructs the composited view before HUD drawing. Half-float
  textures have less range than the original pixels.
* Cycles reads linear floating-point pixels directly and importance samples
  the environment. `Combined_World` includes the map with `--cycles-passes groups`.
  Transparent film hides the camera background while preserving illumination.
  A changed image invalidates the session and film recovery key.

## Regression checks

`dve_environment_lighting_tests` checks decoding, bad input, rotation,
energy and a small emitter. The optional Cycles optical tests check
cardinal directions, latitude, HDR range and world replacement.
`dve_world_parity` uses the shared Cinematic test dependencies plus
`DVE_TEST_CYCLES_FILM=ON`. Build `dve_player` and `dve_pack`. The test
generates matching RGBE and EXR maps in its output directory, renders
the Prism Circuit glider at two rotations, checks a packed copy, and
compares the linear world light group on CPU and oneAPI.
