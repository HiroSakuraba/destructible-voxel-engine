# Foundry particle lab

Build `dve_player` with Vulkan and `DVE_ENABLE_RTP_PLUGIN=ON`.
The build and the Runtime install place the small project and its Campfire preset next to the player.
The scene runs in the player and needs no game scripts. The voxel yard, camera and deterministic emitters live in `apps/particle_lab.hpp`. Opening the empty project manifest in an editor will not construct the yard.

## Walk through the yard

```powershell
.\dve_player.exe --particle-lab --free-camera --no-audio --render-size 1280x720
.\dve_player.exe --particle-overview --free-camera --no-audio --render-size 1280x720
.\dve_player.exe --particle-mask 3 --particle-lights 2 --free-camera --no-audio --render-size 1280x720
```

Use WASD and right mouse to move and look, or Alt with the mouse to orbit, pan and dolly.
The last example isolates smoke and fire under the two fixed fixtures. A window advances the RTP grid on a worker and draws the latest completed state. The first step warms the steady preset. A fresh graphics driver cache can make the first launch take longer.

### Isolate effects

Add the values for `--particle-mask`. The default is 127. A mask of 0 hides the effects but keeps the same solver workload and yard.

| Value | Effect |
| ---: | --- |
| 1 | Buoyant volumetric smoke |
| 2 | Hot flame volume and its two light clusters |
| 4 | Rising incandescent embers |
| 8 | Ballistic coolant stream and splash droplets |
| 16 | Spark trails under gravity |
| 32 | Windblown ash |
| 64 | Local mist and cumulus weather with cloud shadows |

`--particle-lights 0` retains sun, sky and self-emission. Add 1 for the fire, ember and spark clusters, 2 for the warm and cool fixtures, or 3 for both groups. Removing a source also removes its cluster.
Use `--rtp-quality low|medium|high` to change the solver resolution. A custom `--rtp-preset` replaces only the volume. The default foundry multiplies the preset soot extinction by 12 for visibility against steel. Custom presets keep their own extinction.

## Compare frames

Run from the source root with PowerShell 7 and supply a fresh output directory to keep previous results.

```powershell
./tests/player/particle_lab.ps1 -Player ./build/dve_player.exe -Output ./captures/foundry -Size 960x540 -Frames 12
```

Open `index.html` in the output folder. Drag the slider to compare two captures. Each case writes a PNG, log and per-frame CSV. The script checks lamp counts, compares the final framebuffer hash across identical runs and checks that distinct presets produce distinct images. Identical hashes test repeatability on one system. Review the images for quality, especially occlusion at the crucible rim, spray against the hot plume and flicker on the rear catwalk.

`timings.csv` omits the first two frames. GPU time is the full frame. Traced time is the engine's effects timer for surface lighting and can be zero even when the volume draws. Frame time includes synchronous CPU grid simulation and readback. These short tests do not measure windowed FPS. Use longer runs on an idle machine to compare revisions.

## GPU simulation and liquid

Use a Vulkan build with DXC and the RTP plugin. The player installs three compute shaders alongside the preset. Keep the `particle_lab` folder next to the executable.

```powershell
# GPU smoke, fire and liquid with CPU motion for the smaller emitters
.\dve_player.exe --particle-lab --free-camera --render-size 1280x720 --gas-sim gpu --liquid gpu
# Exercise all three compute kernels
.\dve_player.exe --particle-lab --free-camera --render-size 1280x720 --gas-sim gpu --liquid gpu --particle-sim gpu
```

| Option | Values | Work performed |
| --- | --- | --- |
| `--particle-sim` | `cpu` (default), `gpu` | Seeded embers, sparks, ash, mist and the original spray when liquid is off |
| `--gas-sim` | `cpu` (default), `gpu` | Smoke and fire transport, combustion, forces and pressure projection |
| `--liquid` | `off` (default), `cpu`, `gpu` | Replace the ballistic stream when mask bit 8 is enabled |
| `--sim-audit` | flag | Per-frame timings, smoke, temperature, particle counts and solver diagnostics |

The CLI defaults keep the original scene available as a reference. A small emitter list can run faster on the CPU once GPU dispatch and readback are counted. The compute backend has its own Vulkan device. Set `DVE_VULKAN_ADAPTER` to the same adapter name for simulation and rendering on multi-GPU systems.

### How it works

- The MAC grid retains staggered face velocities, limited MacCormack scalar advection, the physical-fire model, vorticity confinement, clean inflow, solid masks and the CPU time-step policy. The GPU projects the velocity with red-black successive over-relaxation. The CPU uses multigrid-preconditioned conjugate gradients. Final relative pressure residuals are checked against the RTP tolerance of 0.001. A failed pressure check retries the step on CPU in normal use and fails audited runs.
- The liquid uses 2,048 recirculating parcels. Each 1/120 s step predicts positions under gravity, rebuilds neighbors, solves four position-based density iterations and updates velocity with XSPH viscosity. A unilateral density constraint lets the free surface separate. The GPU uses cell bitmaps and ordered iteration, the CPU uses ordered linked lists. Both use the same inlet, chamber, voxel debris contacts, friction and rebound. Rendering integrates overlapping density kernels with surface highlights. This is a bounded, single-phase solver for the yard. It does not model a general ocean, arbitrary moving solids or heat exchange with the gas.
- The CPU still supplies the source timeline, turbulence impulses, volume light sweeps, particle tile lists and light clustering. The player reads completed fields and parcels back from the GPU to share this work with the reference path. The simulation timers include transfers, barriers and waits.

### Reproduce the comparison

Run with Python 3, NumPy and Pillow from the source root. Pick a new output directory for each change.

```powershell
python tests/player/foundry_compute.py ./build/dve_player.exe ./captures/compute --adapter B580 --frames 12 48 96
```

Open `index.html` in that directory and choose a checkpoint. Each set includes CPU spray, GPU motion only, GPU gas only, CPU liquid, GPU liquid only and all GPU. Liquid runs use the CPU liquid as the image reference. Use `--overview` for the RTS camera. Use `--runs` for repeats.

The test excludes the first three frames from medians. It measures the synchronous end-to-end cost of each simulation stage in milliseconds, including readback. Gas also includes CPU source preparation and publication. The renderer's `gpu_ms` column measures the graphics device's frame and excludes the separate compute submission. The test checks particle counts every frame and compares each checkpoint against the corresponding CPU image. The image review thresholds are 40 dB full-frame RGB PSNR and 0.99 mean 8×8 luminance SSIM over the central yard. These thresholds catch regressions but do not imply identical pixels. Inspect the stream, pool boundaries and turbulent flame in the comparison viewer as well.

### Arc B580 measurements

Release Vulkan player, 960×540 at Reference quality. Each of six configurations ran at 12, 48 and 96 fixed steps. The table uses the 96-frame stage medians after omitting three warm-up frames. All three checkpoints passed the image thresholds. GPU times below include host work and synchronization.

| Work changed independently | CPU ms | GPU ms | Final PSNR | Yard SSIM |
| --- | ---: | ---: | ---: | ---: |
| Seeded motion, original spray | 0.0872 | 0.6369 | 92.27 dB | 1.00000 |
| MAC gas, original spray | 144.04 | 32.00 | 65.39 dB | 0.99994 |
| 2,048-parcel liquid | 288.89 | 10.90 | 41.78 dB | 0.99528 |

The all-GPU frame took a median 62.13 ms against 510.52 ms for the corresponding all-CPU liquid simulation with Vulkan rendering. The image measured 41.76 dB and 0.99522 yard SSIM. Tiny trajectory differences grow into local changes at splash edges. The largest single channel difference reached 172 out of 255. Counts matched at every step. Treat ratios as workload-specific. Clock speeds and host load can affect timings, particularly in runs with long gaps between GPU submissions.

Two additional 120-frame launcher runs used a 1280×720 swapchain with a fixed clock and asynchronous gas updates. Over the last 100 frames, GPU gas and liquid with CPU motion averaged 24.94 FPS, and all GPU averaged 24.27 FPS. Both used the new liquid. The earlier ballistic spray has a different workload.

## Implementation and limits

The CPU bins projected particles into 16 by 16 pixel tiles. The Vulkan shader interleaves those depth-sorted lists with the HDR smoke integral, stopping at opaque depth. It evaluates sun, cloud shade, sky, ground and up to eight scene lights plus four emission clusters. The same clusters light the yard. Direct surface shading can visit small point-light lists exactly within the existing sample budget.

Local volumetric lighting uses soft falloff and spotlight cones. Area lights are approximated by points and local shadows through solids are not traced in the volume. Distant clouds use the weather renderer and sunlight. Nearby mist receives local lights. With liquid disabled the coolant uses a prescribed stream with ballistic splashes. The CPU volume renderer shares the new local lighting terms. The tiled particle compositor and this scene require Vulkan.
