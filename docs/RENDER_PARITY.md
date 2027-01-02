# Rendering parity work on PR #328

Work started at `fa12bf5f2be7a2837274da8185b5fe081df8347c` and incorporates
PR #328 through `23b82fe4aac36d96706e1f7fa3931c9d733faa3c`. This base
includes the Foundry changes from #327 and the standalone Cycles bridge.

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
| 2. Camera, lighting and colour | [Shared HDR world](HDRI.md) for loose projects and paks, Forge framing and gains in Cycles, physical aperture, focus, bokeh, [Cycles shutter and rolling scan](CYCLES.md#motion-blur) for camera, zoom, rigid and deformation motion | Shared animated lens and focus tracking, shutter controls across renderers, distortion, chromatic aberration, stereo, panorama, fisheye, animated HDRI and light matching, OCIO, AgX, ACEScg, HDR10, white balance, LUTs, false colour and scopes |
| 3. Light transport | Cycles sampling, time and seed, bounce limits, clamps, light tree and caustic switches | MIS controls, guiding where available, per-object visibility, profile integration |
| 4. Film and animation | [Cycles half and float multilayer EXR](CYCLES.md#scene-linear-film-and-sequences), Cryptomatte, fixed light groups and material AOVs, backward rigid motion, depth, mist, lighting and denoise passes, shadow catcher, transparent film, resume and worker frame ranges | Shared film controls and outputs across renderers, custom groups and AOVs, forward and deformation vectors, automatic scheduling and sample checkpoints |
| 5. Real time | Directional preview for rough transmission | Reflection fallbacks, nested media and dispersion, GI budgets and probes, contact and virtual shadows, local scattering, disocclusion, caustics, adaptive displacement, light linking and dynamic resolution |
| 6. Simulation | [Cycles Foundry](CYCLES.md#foundry-and-fire-presets) with host smoke, fire, particle streaks, coolant drops and EXR recovery, animated meshes and clouds | Simulation caches, GPU-resident particle transfer, particle motion blur, OpenVDB and NanoVDB, water surfaces, foam and destruction |
| 7. Detail | Pending | Hair, fur, cloth, vegetation and microdisplacement |
| 8. Optics | Pending | Spectral transport, advanced caustics and polarization |
| 9. Regression | DVE CPU and Vulkan BSDF checks, Cycles CPU and oneAPI optical fixtures, RaySynapse D3D12 glass images and six Cinematic paths on Prism Circuit, HDR environment orientation and lighting | Additional scenes and profiles, moving sequences and temporal stability |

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
a focus pull with session reuse, a zero transmission bounce limit and
moving targets under global and rolling shutters.
The [Cycles film test](CYCLES.md#film-regression) reads actual EXRs and checks sequence recovery.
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

### Shared Cinematic regression

The Windows player with RaySynapse, XeSS and Cycles enabled can compare the
same Prism Circuit pose on DVE CPU, Vulkan, Vulkan with XeSS Quality,
RaySynapse raster, Cycles CPU and Cycles oneAPI. It needs the Lua demo,
all three optional runtimes, a D3D12 device and a compatible Intel GPU.

```powershell
./tests/player/renderer_frame_parity.ps1 -Player "$build/dve_player.exe" -Output "$build/shared-circuit"
./tests/player/renderer_frame_parity.ps1 -CheckOnly -Output "$build/shared-circuit"
```

With PowerShell 7 available, enabling all three GPU test options
(`DVE_TEST_XESS`, `DVE_TEST_RAYSYNAPSE_GPU`, `DVE_TEST_CYCLES_ONEAPI`)
in that build also registers `dve_renderer_frame_parity` in CTest.

The script checks the second fixed simulation step, glider position,
three track colours and adapter selection. It compares 8 by 8 pixel blocks
against the DVE CPU frame at 256 by 144. Brightness correlation must reach
0.84 and the cosine similarity of the RGB differences from grey must reach
0.90. The Arc B580 run measured at least 0.91 and 0.96 respectively. The
test uses four raw Cycles samples with three bounces to keep it small.
It tolerates different lighting and sky models. It does not establish
matching exposure, pixel equality, fine detail or temporal stability.

Keep image checks independent of timing. Before collecting performance
numbers, sample CPU and GPU engine utilization and defer when either is busy.
