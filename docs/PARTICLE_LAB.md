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

## Implementation and limits

The CPU advances the grid and bins projected particles into 16 by 16 pixel tiles. The Vulkan shader interleaves those depth-sorted lists with the HDR smoke integral, stopping at opaque depth. It evaluates sun, cloud shade, sky, ground and up to eight scene lights plus four emission clusters. The same clusters light the yard. Direct surface shading can visit small point-light lists exactly within the existing sample budget.

Local volumetric lighting uses soft falloff and spotlight cones. Area lights are approximated by points and local shadows through solids are not traced in the volume. Distant clouds use the weather renderer and sunlight. Nearby mist receives local lights. Droplets use a curved highlight and a prescribed stream with splashes, without a liquid surface solver. The CPU volume renderer shares the new local lighting terms. The tiled particle compositor and this scene require Vulkan.
