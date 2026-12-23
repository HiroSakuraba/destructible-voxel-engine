# RealTimeParticle fire and smoke in DVE

`dve_player --rtp-preset assets/rtp_presets/110_Campfire.rtpp` plays an effect in any scene, on the
CPU and Vulkan renderers.

| Option | Meaning |
| --- | --- |
| `--rtp-at X,Y,Z` | Foot of the effect, world metres. Default: the ground under the camera's target |
| `--rtp-size f` | Half its width in metres. Default: the effect's own size |
| `--rtp-quality low\|medium\|high` | Smoke grid 24, 40 or 56 cells wide |
| `--rtp-once` | Do not loop a one-shot |
| `--rtp-impacts` | Voxel damage inside the volume sets off a burst there |

## How it works

1. **Simulation** (`src/rtp_plugin.cpp`): one `dve::GridFluidState` with `physicalFire`, open faces
   and the multigrid pressure solver. Fuel gas burns only where it meets air, soot radiates and
   burns off, and hot gas expands. `RtpEffectTimeline` decides when fuel, smoke and pressure are
   released. Each effect kind has its own shape: column, fireball, ring, tendrils, splash, impact.
2. **Solids**: `RtpPlugin::setSolids` samples a world-space test over the grid. The player passes its
   `SceneVoxelGrid`, which updates when a voxel object changes, so destruction opens real gaps.
   `setColliders` adds spheres, boxes and capsules.
3. **Light**: every cell stores how much sun and sky reaches it through the smoke. The flame is
   grouped into at most four point lights that light the scene and the smoke.
4. **Rendering**: `composite_rtp_volume_hdr` (CPU) and `player_rtp_volume_ps.hlsl` (Vulkan) evaluate
   the same integral from the same constants, before exposure and tonemapping, up to scene depth.
   What absorbs also emits, so a thick flame tends to its blackbody colour and never beyond it.

With a window, the fluid steps on a worker thread and the player shows the newest finished step.
Headless runs wait for each step, so their frames are reproducible.

## Limits

- The fluid runs on the CPU. The Slang kernels in `shaders/rtp_shaders.slang` are compiled when
  `slangc` is present but nothing in DVE dispatches them.
- On Vulkan the flame's light has no shadows. The CPU renderer traces them.
- Only voxel objects block smoke; polygon objects do not.
- The two GPU-preset effects "Venom" and "Alien Blood" are drawn as stylised glowing fluids; their
  particle layers are not simulated.

Sources and licences: `third_party/procedural-fire-NOTICE.md`, `third_party/pixelfx-NOTICE.md`,
`third_party/openember-NOTICE.md`.
