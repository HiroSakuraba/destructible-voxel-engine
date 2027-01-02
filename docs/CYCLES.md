# Cycles 5.3 reference renderer

The Windows player can render an active game scene with the standalone
[Cycles 5.3.0 source](https://projects.blender.org/blender/cycles/src/tag/v5.3.0).
The optional DLL runs in the player process. It needs neither Blender nor
Python at runtime. Other renderers work without the plugin.

## Render a frame

Run from the installed player directory in PowerShell.

```powershell
$env:DVE_CYCLES_DEVICE = 'oneapi'
$env:SYCL_CACHE_DIR = "$PWD/cycles-cache"
$env:SYCL_CACHE_PERSISTENT = '1'
.\dve_player.exe --renderer cycles --project .\rainbow --quality reference --headless --no-audio --render-size 960x540 --frames 1 --path-samples 24 --path-bounces 4 --denoise intel --screenshot .\cycles.png
```

The default device is oneAPI. The bridge prefers an Arc B580 if present and
otherwise selects the first available oneAPI device. Set `DVE_CYCLES_DEVICE=cpu`
to request the Cycles CPU device. Check the adapter, samples, bounce limit,
denoising mode, polygon and voxel counts in stderr. A missing plugin or device
fails the render. No silent CPU retry occurs.

* The first oneAPI render may spend several minutes compiling kernels. Keep
  the same writable SYCL cache across launches and allow for recompilation
  after driver or kernel changes. Measure warm frames separately.
* `--path-samples` sets samples per pixel. The default uses the scene value.
  `--path-bounces` defaults to four. `--gi off` sets the maximum bounce count
  to zero. Cycles casts its own shadows.
* `--denoise intel` requests Cycles Open Image Denoise. The default is
  `--denoise off`. RaySynapse temporal and Vulkan denoisers are separate.
* The player keeps a Cycles session per renderer. Each frame gets new
  samples and its own Combined pass. Use `--frames 1` for a still or raise
  the count for a sequence. `--screenshot` saves the last frame only.
* The player and plugin must both use bridge version 3. Rebuild and install
  them together when upgrading.

## Scene updates

The renderer updates the camera, rigid transforms, vertex positions and
normals, cloud drift and local light parameters between completed frames.
It rebuilds for changes to topology, surface bindings, texture bytes,
instance layout, light count or kind, sun, sky, cloud structure, device or
render settings. The bridge compares snapshots on the host. Large maps add
memory and comparison costs even when GPU resources stay resident.

DVE snapshots enabled polygons and converts voxels with the surface mesher.
Instances share geometry. Cycles receives the perspective camera, Principled
materials, a distant sun and a uniform sky colour or physical zenith radiance.
Weather scales the sky and sun. The linear Combined pass goes through DVE
exposure and tone mapping.

* RGBA8 images support base colour, emission, tangent-space normal,
  metallic (blue), roughness (green) and opacity (red). The bridge uses
  UV0 or UV1, the base UV transform, colour space, alpha cutoff and blending.
  Both axes use the sampler's S wrap mode. Detail layers, triplanar
  mapping and vertex colours are omitted.
* Scene lights support point, spot, quad, disc and flickering candle sources.
  Two-sided areas use two emitters. Environment lamps use the same camera
  placement as Vulkan. Brightness and falloff are approximate across engines.
* Weather presets with cloud cover produce a drifting, scattering 3D volume.
  Cloud seas sit below the course. Use `--weather` and `--weather-dials`
  to adjust the preset, cover, height, density, darkness and wind.
  `--cloud-steps 8` is a faster preview. Auto targets 24 steps vertically
  unless the scene specifies a budget. The allowed range is 4 to 256.
  Active volumes extend camera far clipping to at least 70 km, which can
  expose distant geometry too. Noise and lighting differ from Vulkan.
  Precipitation, particles, HUD overlays and streamed placements are omitted.

## Measure a sequence

Set `DVE_RENDER_AUDIT=1` to log reuse, moved instances, changed meshes,
image and emitter counts and active volumes. Use `--frame-times times.csv`
and a fixed simulation step. Compare the same scene and frame count across
runs. Report the first frame separately from the median of subsequent frames.

Set one variable to `0` per run to isolate its cost. All four default to on;
any value other than `1` or `0` is rejected rather than guessed at.

| Variable | Effect when disabled |
| --- | --- |
| `DVE_CYCLES_PERSIST` | Recreate the session for every frame |
| `DVE_CYCLES_TEXTURES` | Use only material factors |
| `DVE_CYCLES_LIGHTS` | Omit additional lights |
| `DVE_CYCLES_CLOUDS` | Omit the volume while retaining weather lighting |

For comparison, set `DVE_CYCLES_VOLUME_TRACKING=1` before launching the
player to select native volume tracking in place of ray marching.

## Build on Windows x64

Use an x64 Visual Studio developer PowerShell with CMake, Ninja and Git LFS.
From the DVE root choose a new build directory outside the checkout. The
commands use Cycles' Windows dependency submodule. Its LFS downloads are
limited to libraries needed for this configuration.

```powershell
$dve = (Get-Location).Path.Replace('\','/')
$root = 'E:/build/cycles-5.3'
$source = "$root/cycles"
git clone --branch v5.3.0 --depth 1 https://projects.blender.org/blender/cycles.git $source
if ($LASTEXITCODE -or (git -C $source rev-parse HEAD) -ne 'b3f6262640f1a2f2d10b55b6ffccbf310ce0f981') { throw 'Check Cycles release' }
$env:GIT_LFS_SKIP_SMUDGE = '1'
try {
    git -C $source submodule update --init --checkout --depth 1 lib/windows_x64
    if ($LASTEXITCODE) { throw 'Windows dependency checkout failed' }
} finally {
    Remove-Item Env:GIT_LFS_SKIP_SMUDGE
}
$lib = "$source/lib/windows_x64"
git -C $lib lfs pull --include="abseil,fmt,imath,jpeg,OpenImageIO,openexr,openjph,openjpeg,png,pthreads,pugixml,tbb,zlib,zstd,level-zero,dpcpp,embree,openimagedenoise,opencolorio,pystring,brotli,webp,aom"
if ($LASTEXITCODE) { throw 'Windows dependency download failed' }
$disabled = 'DEVICE_CUDA','DEVICE_HIP','DEVICE_OPTIX','USD','HYDRA_RENDER_DELEGATE','ALEMBIC','OPENVDB','NANOVDB','OSL','OPENSUBDIV'
$flags = $disabled | ForEach-Object { "-DWITH_CYCLES_$_=OFF" }
cmake -S $source -B "$root/build" -G Ninja -DCMAKE_BUILD_TYPE=Release `
    "-DCMAKE_INSTALL_PREFIX=$root/install" "-DCMAKE_PROJECT_INCLUDE=$dve/src/player/cycles/Bridge.cmake" `
    "-DLEVEL_ZERO_LIBRARY=$lib/level-zero/lib/ze_loader.lib" "-DLEVEL_ZERO_INCLUDE_DIR=$lib/level-zero/include" `
    -DWITH_CYCLES_DEVICE_ONEAPI=ON -DWITH_CYCLES_ONEAPI_BINARIES=OFF -DWITH_CYCLES_NATIVE_ONLY=ON @flags
if ($LASTEXITCODE) { throw 'Cycles configuration failed' }
cmake --build "$root/build" --target cycles dve_cycles --parallel 6
if ($LASTEXITCODE) { throw 'Cycles build failed' }
cmake --install "$root/build"
```

The native CPU option targets the build host. Review the CPU instruction set
before deploying elsewhere. Configure the existing DVE player build with
`-DDVE_CYCLES_RUNTIME=E:/build/cycles-5.3/install`, rebuild `dve_player`,
then install the Runtime and RuntimeDeps components to the same prefix.
The player loads only `cycles/dve_cycles.dll` beside its executable. Alternatively
place the installed Cycles runtime directory there under the name `cycles`.
Keep the runtime license files. The optional bridge uses the [Apache-licensed
standalone renderer](https://www.cycles-renderer.org/) and its dependencies.

## Optional oneAPI cloud kernel

For Cycles 5.3.0, configure the standalone build with
`-DDVE_CYCLES_CLOUD_KERNEL=ON`. This is a build option. Compare two
install directories to switch between kernels. Each install needs its own
copy of the matching `cycles_kernel_oneapi_jit.dll`. The first run after a
kernel change can spend several minutes compiling oneAPI code. Preserve
the same writable SYCL cache and warm both installs before timing.

The bridge marks the procedural deck with a reserved negative object pass
ID and stores scale, threshold, density and inverse half-height in the unused
object color and alpha fields. The matching oneAPI kernel evaluates that
specific material directly instead of interpreting the graph at each sample.
Keep the direct formula in sync with `makeClouds`, including the taper,
scatter color and anisotropy. Other volumes and other devices still use the
graph. Set `DVE_CYCLES_GENERIC_CLOUD=1` to test the generic graph in this
build. This leaves the noise optimization enabled.

The oneAPI include overlay specializes normalized 3D fBm with five octaves,
roughness 0.56 and lacunarity 2. The highest frequency is 16. For coordinates
strictly inside ±6250 on all axes, every octave stays within the first
100000-unit noise period. Cycles' coordinate wrap is then the identity and
the large-coordinate correction is zero. The fast path evaluates the same
Perlin function in the same octave order. Other parameters, coordinates
and dimensions delegate to the original implementation. Ray steps, paths,
volume scattering and sampling settings are unchanged.

The build checks the upstream noise and volume shader headers before enabling
this specialization. Review changes to the dispatch, bounds and normalization
or disable the option. The test target checks the scalar calculation
on the CPU, including boundary and fallback cases. Run the GPU comparison
as well to detect differences from device compilation.

```powershell
cmake -S $source -B "$root/build" -DDVE_CYCLES_CLOUD_KERNEL=ON
cmake --build "$root/build" --target dve_cloud_noise_test dve_cycles --parallel 4
& "$root/build/bin/dve_cloud_noise_test.exe"
cmake --install "$root/build"
# After installing the candidate runtime in its own player directory
./tests/player/cycles_cloud_compare.ps1 -Original "$baseline/bin/dve_player.exe" -Candidate "$candidate/bin/dve_player.exe" -Output "$root/compare"
```

The script alternates install order at 640 × 360, 8 samples, four bounces
and 24 vertical cloud steps. It checks the last frame at native resolution
(mean channel error ≤ 0.05 and maximum ≤ 1 on an 8-bit scale) and reports the median render time of frames two through six. Denoising is
off unless `-Denoise intel` is supplied. Use `-Project` for other cloudy scenes.

### Arc B580 measurements

On Cycles 5.3.0 oneAPI, three alternating pairs per scene at the settings
above with Intel denoising gave these warm whole-scene render times.
Each entry is the median of three trial medians. The baseline is the
unmodified kernel. First-frame costs, including device compilation, are
excluded.

| Scene | Baseline | Direct material | Time saved |
| --- | ---: | ---: | ---: |
| Prism Circuit | 546.7 ms | 310.3 ms | 43.2% |
| Rainbow Run | 1164.8 ms | 803.2 ms | 31.0% |

All six pairs improved, with time savings ranging from 26% to 61%.
Specializing only noise and increasing queue size did not give consistent
gains. For the final kernel, RGB errors in frames 3–6 of each first pair
peaked at one 8-bit level per channel, both with and without denoising.
The mean absolute errors with denoising were 0.017 and 0.026 levels.
A separate 1280 × 720 check used 16 samples and Intel denoising. In one
three-frame pair per scene, the mean of the two warm render times fell
from 3704 to 1632 ms in Prism Circuit and from 6809 to 3207 ms in Rainbow
Run. Both last-frame comparisons stayed within one level per channel.

These samples cover two scenes on one GPU. Recheck other hardware and
materials before enabling this build option by default.

## Verification

Run the installed player with the bundled Lua Prism Circuit project. The smoke
test compares raw and OIDN output hashes for a two-frame moving scene, checks
device selection, session reuse, motion, clouds, both geometry types and timings.

```powershell
./tests/player/cycles_smoke.ps1 -Player "$prefix/bin/dve_player.exe" -Output "$prefix/tests" -Device oneapi
./tests/player/cycles_smoke.ps1 -Player "$prefix/bin/dve_player.exe" -Output "$prefix/tests" -Device cpu
```
