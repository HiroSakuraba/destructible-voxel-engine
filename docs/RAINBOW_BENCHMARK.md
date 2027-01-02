# Rainbow Run benchmark

Run the same flight over Prism Circuit on different rendering paths. A Windows or Linux player-release build with Lua and a GPU backend includes the course. There is no separate project download, Python runtime or network service.

## Start a flight

On Windows, open `rainbow/Benchmark.cmd` next to the built or installed player. Choose a test group, resolution and flight length. The launcher opens the local report when the tests finish. For a single preset or a repeatable suite, run from the directory containing the player. On Windows PowerShell use `.\dve_player.exe` in place of `./dve_player`.

```sh
./dve_player --benchmark rainbow --list
./dve_player --benchmark rainbow
./dve_player --benchmark rainbow --preset all --quick --headless --resolution 360p
./dve_player --benchmark rainbow --preset raster,hiz,meshlets --repeat 3 --output comparisons
./dve_player --benchmark rainbow --preset gi,exact,efficient --headless --resolution 720p --repeat 3
```

The default is a windowed 720p raster flight. Available internal resolutions are 360p, 720p, 1080p and 1440p. Start at 360p for path tracing on a small GPU. Initial shader compilation may take a few minutes. Escape cancels a windowed suite. Pilot controls are locked. Each preset and repetition uses fresh saves in its own output folder. The benchmark course never reads a player save.

## Choose a workload

| Preset | Workload |
| --- | --- |
| `raster` | Vulkan fast quality, regular draws, ambient fill and hard shadow maps |
| `hiz` | Same scene with GPU indirect drawing and hierarchical depth culling |
| `meshlets` | Hi-Z with 64 × 124 meshlets, DirectXMesh on MSVC where supported |
| `shadows` | Vulkan reference raster with meshlets, Hi-Z and raycast sun shadows |
| `software` | Direct-only paths with software BVH traversal on the GPU, three bounces |
| `single`, `paths` | Direct-only hardware ray queries with one or three bounces |
| `gi` | Three bounces, temporal and spatial GI reuse |
| `exact` | GI with shared primary hits and sun tests across samples |
| `efficient` | GI with selective secondary continuation, which can change individual pixels |
| `rs-shadows` | RaySynapse raster with raycast shadows |
| `rs-dxr` | RaySynapse DXR reflections and shadow queries on raster primary hits |

Vulkan paths use two samples per pixel, 128 × 128 cluster budgets and a lamp BVH. They retain offscreen geometry. Direct paths trace specular and transmission continuations with diffuse GI off. AA, AO, audio and requested VSync are off. Window compositors and drivers can still affect frame pacing. RaySynapse has different materials, sky and lighting and does not reproduce Vulkan multi-bounce transport. Compare like presets for hardware comparisons.

`--preset all` attempts every preset, reports unavailable or failed runs without a score, and allows partial results if some modes work. Use an explicit comma-separated list when every named workload must pass. Invalid requests, cancelled suites and incomplete flights return a failure code. The optional RaySynapse backend requires the Windows setup in [Rendering options](RENDERING_OPTIONS.md). For Vulkan use a driver with the features required by each test. See [GPU visibility](GPU_VISIBILITY.md) and [Path transport](PATH_TRANSPORT.md).

## Compare runs

The console prints a unique directory under `benchmarks` or the chosen output root. Open `index.html` locally. Select a run to inspect the frame-time curve, compare final PNG captures with the slider, or select an earlier `results.json` to compare FPS against its matched median. The viewer checks the course version, length, resolution, presentation mode, preset and meshlet implementation. It reads the file locally. Share the report folder with its JSON, CSV and PNG files.

- **Course v2** advances by a fixed 0.033333 seconds per frame. The 840-frame course drops 30 warm-up frames and requires both laps to finish. The 60-frame quick flight drops 12 and requires the first sector. Quick results are useful for checking settings. The full route exercises different views and occlusion.
- **Scoring** uses 1,000 points at 60 FPS, scaled linearly and rounded. FPS is 1,000 divided by the arithmetic mean of sampled milliseconds. A sample spans the scripted input, simulation tick, rendering and presentation in the player loop. It excludes event polling, initialization, warm-up and final screenshot encoding. It includes per-frame instrumentation. The score is a local DVE metric.
- **Repeatability** improves with at least three passes. `--repeat` accepts 1 through 9 and rotates the preset order each round. The report shows each run and the median score per preset. Keep the presentation mode, driver settings, background load and cooling consistent. Headless submission time can be much shorter than displayed frame time, especially for asynchronous RaySynapse.
- **Exports** include sample times, GPU adapter, logical CPU count, engine version, configuration and nearest-rank p95/p99 in JSON. GPU median is null when timestamps are unavailable. The [per-frame CSV](FRAME_TIMES.md) includes warm-up rows and measures drawing separately from simulation. Final image encoding is outside the measured interval.

## Build and packaging

Use the `windows-msvc-player-release` or `linux-gcc-player-release` configure preset and build `dve_player`. Custom builds need `DVE_ENABLE_LUA=ON`, SDL3 and a GPU renderer. CMake stages the generated circuit, glider, meshes, script, settings, launcher and report template from `assets/rainbow` next to the player. Keep this folder when moving the benchmark. The Runtime and RuntimeDeps install components provide a relocatable player. The course uses 273 instances, including voxel pylons. Its original meshes can be regenerated with `python scripts/generate_rainbow.py PATH_TO_DVE_COOK_MESH assets/rainbow/scenes`. It uses no external game artwork.

Run `ctest -R dve_rainbow_ --output-on-failure` in the build directory to check CLI discovery, invalid selections and a CPU-only game boot with scripted flight. Run the quick suite on a GPU to check rendering and the exported reports.
