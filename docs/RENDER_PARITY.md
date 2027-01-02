# Rendering parity work on PR #328

Base revision `fa12bf5f2be7a2837274da8185b5fe081df8347c`. The player uses the
standalone Cycles bridge from this line. Foundry changes from #327 are separate.

The target is one authored scene with Realtime, Cinematic, Movie and Reference
profiles. Each profile should identify its renderer, supported features and
approximations. Preserve explicit overrides and report unavailable features.
The player accepts `--render-profile` with the defaults below. Full scene
interchange and saved editor profiles are still pending.

| Profile | Default renderer | DVE quality | DVE CPU/Vulkan samples and depth | Cycles samples and depth | Cycles denoise |
| --- | --- | --- | --- | --- | --- |
| realtime | Vulkan | fast | scene settings with fast limits | 1 / 2 | off |
| cinematic | Vulkan | balanced | 2 / 2 | 16 / 4 | OIDN |
| movie | Cycles | reference | 32 / 4 | 128 / 6 | OIDN |
| reference | Cycles | reference | 128 / 8 | 1024 / 8 | off |

`--renderer` selects a different backend. Cycles uses the device selected
by `DVE_CYCLES_DEVICE` and defaults to oneAPI. Profiles enable AA on Vulkan
and RaySynapse. RaySynapse uses its own transport and temporal denoising
above realtime. The cinematic profile was checked on D3D12 with Prism Circuit.
Explicit CLI settings win in either order. Cycles-specific budgets take
precedence over shared path flags. Fast and balanced cap DVE transport.
Without a profile, existing player defaults remain in effect.

Inspect the overrides without starting the renderer or opening a scene.

```powershell
./dve_player.exe --render-profile movie --cycles-samples 512 --print-render-settings
./dve_player.exe --render-profile cinematic --renderer cpu --print-render-settings
```

The budgets are initial appearance presets. They have no measured frame
rate target. A missing backend or device is an error.

| Batch | Covered in this branch | Remaining work |
| --- | --- | --- |
| 1. Materials | [DVE anisotropic glass](anisotropic-transmission.md), [Cycles Principled mapping](CYCLES.md) and absorption, [RaySynapse raster lobes](RENDERING_OPTIONS.md#raysynapse-raster-materials) | RaySynapse DXR glass, tangent-driven reflection and transmission, coat normals, layering, triplanar, displacement, complete OpenPBR and non-glass comparisons |
| 2. Camera, lighting and colour | Forge framing and gains in Cycles, physical aperture, focus, bokeh | Shared animated lens and focus tracking, shutter and deformation blur, rolling shutter, distortion, chromatic aberration, stereo, panorama, fisheye, HDRI, light matching, OCIO, AgX, ACEScg, HDR10, white balance, LUTs, false colour and scopes |
| 3. Light transport | Cycles sampling, time and seed, bounce limits, clamps, light tree and caustic switches | MIS controls, guiding where available, per-object visibility, profile integration |
| 4. Film and animation | Existing Combined readback | Multilayer half and float EXR, Cryptomatte, light groups, AOVs, motion, depth, mist, lighting and denoise passes, shadow catcher, transparent film, resumable and distributed sequences |
| 5. Real time | Directional preview for rough transmission | Reflection fallbacks, nested media and dispersion, GI budgets and probes, contact and virtual shadows, local scattering, disocclusion, caustics, adaptive displacement, light linking and dynamic resolution |
| 6. Simulation | Existing mesh and cloud updates | Deterministic caches, particles, OpenVDB and NanoVDB, fire, smoke, water, foam and destruction |
| 7. Detail | Pending | Hair, fur, cloth, vegetation and microdisplacement |
| 8. Optics | Pending | Spectral transport, advanced caustics and polarization |
| 9. Regression | DVE CPU and Vulkan BSDF checks, Cycles CPU and oneAPI optical fixtures, RaySynapse D3D12 glass images | Shared scene image baselines across all renderers and profiles, moving sequences and temporal stability |

## Intel XeSS goal

The Windows Vulkan player now supports optional XeSS Super Resolution for
Realtime and Cinematic. It requests input dimensions from Intel's SDK,
supplies depth, camera and animated motion, and reconstructs before HUD
drawing. Captures use the full output dimensions.

Arc B580 checks covered native AA, all six upscaling modes, a missing DLL,
the original AA path, camera changes and output resizing. Longer sequences,
windowed presentation, responsive masks and other GPUs still need testing.
Frame generation and Xe Low Latency are separate SDK components.
See [the integration notes](XESS.md) for build and validation commands.

## Verification

Run the CPU material suite and require Vulkan on a Vulkan host. Run the
optional Cycles fixtures as described in [CYCLES.md](CYCLES.md). They measure
energy and directional spread in linear light. The Cycles test also checks
a focus pull with session reuse and a zero transmission bounce limit.
The [RaySynapse fixture](RENDERING_OPTIONS.md#raysynapse-raster-materials)
checks the projected glass axes and colour using offscreen captures.
For a full-frame comparison with a player and its adjacent Cycles runtime,
run the following from the source tree. Use an output directory on a drive
with sufficient free space. The script renders Prism Circuit twice per
device, compares the last oneAPI frame to the CPU frame with the player's
PPM comparison, and checks that the animated pose changed without rebuilding.

```powershell
./tests/player/cycles_frame_parity.ps1 -Player "$build/dve_player.exe" -Output "$build/frame-parity"
```

These checks compare devices within each rendering system. A shared
cross-renderer image comparison is still needed.

Keep image checks independent of timing. Before collecting performance
numbers, sample CPU and GPU engine utilization and defer when either is busy.
