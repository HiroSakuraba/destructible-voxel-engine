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
* The player and plugin must both use bridge version 9. Rebuild and install
  them together when upgrading.

## Scene-linear film and sequences

Use the Movie or Reference profile, or select Cycles explicitly. The example
renders two frames of Prism Circuit. Replace the project with the shot to
render. Frame numbers start at 1 and use at least four digits.

```powershell
$env:DVE_CYCLES_DEVICE = 'oneapi'
& "$build/dve_player.exe" --render-profile movie --project ./assets/rainbow `
  --headless --no-audio --frames 2 --fixed-dt 0.041666667 --render-size 1920x1080 `
  --cycles-exr 'E:/renders/circuit/shot-{frame}.exr' --cycles-passes all `
  --cycles-exr-precision half --cycles-film-transparent on --cycles-resume on
```

Use a single `still.exr` for `--frames 1`. A fixed multi-frame run needs
`{frame}` in the path. The renderer creates the directory and replaces each
destination after successfully writing a sibling temporary file. Use a new
output directory for a new shot. An interactive run without a frame token
updates the same file on each render.

The ZIP-compressed scanline EXR holds named `ViewLayer` channels in scene-linear
RGB with Rec. 709 primaries and associated alpha. It precedes Forge gains,
exposure, display tone mapping and HUD. The optional PNG screenshot uses
display colour and straight alpha. Transparent film removes the visible
environment while retaining illumination and reflections. Volumes remain
visible. Use `--cycles-film-transparent on` for compositing. The unrelated
`--cycles-transparent` setting limits transparent bounces.

`--cycles-exr-precision half` is the default. Half values are limited to the
finite range of ±65504. Depth, position, vector, object index and Cryptomatte
always use 32-bit floats. Use `float` to keep all channels at full precision.
Choose `--cycles-passes beauty` (the default), `all`, or a comma-separated
list of the following groups. Combined RGBA is always included.

| Group | Additional passes |
| --- | --- |
| `data` | Depth in metres, Mist, Normal, Position, UV, Vector, IndexOB and Roughness |
| `lighting` | Diffuse, glossy and transmission direct, indirect and colour, volume direct and indirect, Emit, Env and AO |
| `groups` | Combined_Sun, Combined_World, Combined_Local and Combined_Emission, plus Noisy Image when denoising |
| `aov` | Base Color, Metallic and Transmission from the Principled surface inputs |
| `denoise` | Denoising Albedo, Normal and Depth, plus Noisy Image when denoising |
| `crypto` | CryptoObject and CryptoMaterial, each with six ID/coverage pairs and a manifest |

The fixed light groups contain raw radiance. On transparent film subtract
Env from their sum to compare against the raw beauty pass. OIDN affects
Combined. Material AOVs describe the base interface before coat, sheen and
film. Object mattes use the authored name and game object ID. Unnamed
materials fall back to mesh and slot numbers. Materials sharing a name
share a matte. IndexOB is the one-based instance index in the snapshot.
Use Cryptomatte for selection across frames.

`--cycles-mist-start` and `--cycles-mist-depth` control the start and length
of the linear ramp in metres, defaulting to 0 and 100. Add
`--cycles-shadow-catcher lane` to turn all objects named exactly `lane` into
receivers and include Shadow Catcher and Shadow Catcher Matte. An unmatched
name fails the frame. No object is changed in the authored scene.

Vector XY is displacement in pixels toward the previous frame in Cycles
raster coordinates. It includes camera and lens framing changes. Moving
rigid objects use the same unfiltered hit as Position and IndexOB. The
first frame of a new session has no history. Future pose samples are
unavailable, so ZW holds the current pose and is effectively zero. Deformation
velocity is unavailable. Keep persistence enabled for temporal passes.

### Motion blur

Add `--cycles-shutter 180` for a half-frame exposure on Cycles CPU or
oneAPI. At 24 frames per second this spans the last 1/48 second before the
current pose. Use a fixed simulation step for consistent timing. The default
of zero keeps the image sharp. Cycles samples motion along the light path,
so reflected and transmitted images can also blur. When the shutter is
open, Cycles disables Vector. DVE omits its four channels from `data` and
`all`. Render a separate sharp sequence if the compositor needs vectors.

The sensor normally exposes all rows together. Add
`--cycles-rolling-shutter 0.25` to spend a quarter of the shutter interval
scanning from top to bottom. Each row integrates for the remaining three
quarters. At 1 each row samples a single instant. A nonzero scan requires
a positive shutter angle. The EXR header records `dve:shutterDegrees`
and `dve:rollingFraction`.

The bridge interpolates camera and rigid transforms, field of view,
fixed-topology vertex positions and authored smooth normals between two
consecutive snapshots. The first pose in a session is sharp. A scene
rebuild restarts history, including changes to topology, instance identity,
materials, texture coordinates, sun, sky or sampling settings. Start a new
session at a camera cut. Keep `DVE_CYCLES_PERSIST` enabled. Aperture,
focus, lighting and cloud offsets use their closing values. Fast curved
motion between snapshots and changing topology need additional samples.

### Frame ranges and recovery

For a worker assigned frames 101 to 200, use `--headless --cycles-frame-start 101
--frames 200`. The player simulates earlier steps and prepares scene state
without tracing those frames. Assign disjoint ranges to separate players with
the same project, initial state, inputs and fixed delta. Give each worker a
separate save directory. This provides range rendering without a farm scheduler.

`--cycles-resume on` checks the EXR window, channel types, completeness and
a cache key covering scene inputs, device type, transport, lens, frame and
film settings. Motion passes and shutter exposures also include the
preceding frame key. A hit restores
the preview from Combined and skips tracing. Half precision may round the
restored preview. Unreadable, truncated or mismatched frames render again.
The key is local to this bridge version and does not track driver or kernel
changes. Use a new directory after updating them. Recovery operates on
whole frames. There is no mid-frame sample checkpoint.

The plugin holds a full film in memory. All groups together need considerably
more RAM and device memory than beauty alone. Select only required groups
for large frames. These pass controls currently apply to Cycles CPU and
oneAPI. Other renderers retain their existing output formats.

### Film regression

The optional reader test needs Python with OpenEXR 3.3 or newer, NumPy
and Pillow. It checks half and full precision, bright pixels, orientation,
alpha, pass contents, light recomposition, matte manifests, denoising,
shadow catching, shutter history, exposure metadata and recovery. Run it directly or enable
`-DDVE_TEST_CYCLES_FILM=ON` in a Lua-enabled player build with
`DVE_CYCLES_RUNTIME`. CTest adds the GPU comparison when
`DVE_TEST_CYCLES_ONEAPI` is on.

```powershell
py -3 -B tests/player/cycles_film.py --player "$build/dve_player.exe" --output "$build/film-check" --oneapi
```

## Lens and sampling controls

The player reads the same Forge `--camera-profile` vertical field of view and
linear RGB gains for Vulkan and Cycles. Cycles applies the gains to Combined
before exposure and tone mapping. Diffusion is outside the Cycles lens model.
The scene camera still controls orientation and framing. The focal length
in millimetres is half the sensor height divided by tan(vertical FOV / 2).
Changing focus, aperture or framing reuses a resident session.

All names in this table take the `--cycles-` prefix. For example, add
`--cycles-fstop 2.8 --cycles-focus 3 --cycles-blades 7 --cycles-samples 512`
to a Cycles invocation to focus at three metres with a seven-bladed iris.

| Option | Units and range | Default |
| --- | --- | --- |
| sensor-height | millimetres, 1 to 200 | 24 |
| fstop | 0 for pinhole or 0.1 to 256 | 0 |
| focus | metres along the optical axis, 0.001 to 10000000 | 10 |
| blades | 0 for circular or 3 to 64 | 0 |
| blade-rotation | degrees, −360 to 360 | 0 |
| aperture-ratio | anamorphic ratio, 0.01 to 100 | 1 |
| shutter | trailing exposure angle in degrees, 0 to 360 | 0 |
| rolling-shutter | top-to-bottom scan fraction, 0 to 1 | 0 |
| samples | 1 to 1048576, overrides `--path-samples` | scene or path setting |
| bounces | 0 to 64, overrides `--path-bounces` unless GI is off | 4 or path setting |
| diffuse, glossy, transmission, volume, transparent | individual path limits, 0 to 64 each | 7 each |
| adaptive | on or off | on |
| threshold | adaptive noise threshold, 0 to 1 | 0.01 |
| min-samples | adaptive minimum, 0 for automatic | 0 |
| seed | integer from 0 to 2147483647 | 0 |
| seconds | per-frame time limit, 0 to 86400, zero disables | 0 |
| clamp-direct, clamp-indirect | sample intensity limits, zero disables | 0 and 10 |
| reflective-caustics, refractive-caustics, light-tree | on or off | on |

The controls are player overrides. They are not yet saved in an authored
camera or shared quality profile. Raising the total path limit leaves the
individual limits unchanged. Transport changes rebuild the Cycles session.
Run `ctest -R dve_cycles_options` for argument tests without a render device.

## Scene updates

The renderer updates the camera, rigid transforms, vertex positions and
normals, cloud drift, local lights, gas fields and particle attributes
between completed frames. Changing grid dimensions, bounds, smoke albedo
or switching between zero and nonzero particles starts a new session.
It rebuilds for changes to topology, surface bindings, texture bytes,
instance layout, light count or kind, sun, sky, cloud structure, device or
render settings. The bridge compares snapshots on the host. Large maps add
memory and comparison costs even when GPU resources stay resident.

DVE snapshots enabled polygons and converts voxels with the surface mesher.
Instances share geometry. Cycles receives the perspective camera, Principled
materials, a distant sun and a [shared HDR world](HDRI.md) when configured.
Otherwise the sky uses a uniform colour or physical zenith radiance.
Weather scales the fallback sky and the sun. The linear Combined pass goes through DVE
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
  Precipitation, HUD overlays and streamed placements are omitted.

## Foundry and fire presets

With the RTP plugin enabled, use `--rtp-preset` on a project to place a
smoke or fire simulation. The bundled Particle Lab also requires the Vulkan
build target for the Foundry project. Both Cycles devices can trace the
same host simulation. For a two-frame shot run the following command from
the player directory.

```powershell
.\dve_player.exe --renderer cycles --particle-lab --particle-mask 63 --headless --no-audio --fixed-dt 0.033333 --frames 2 --render-size 640x360 --cycles-samples 32 --cycles-passes lighting,crypto --cycles-exr "foundry-{frame}.exr"
```

The player samples the same soot blackbody table as CPU and Vulkan. The
bridge converts cell values into emitted radiance and scattering and
absorption coefficients per metre. CPU and oneAPI trace those fields inside
the simulation bounds. XY slices use bilinear filtering with interpolation
between Z slices, so this path works without an OpenVDB build. Cycles
evaluates lighting and shadows along the ray. It omits the preview's
precomputed sun and sky visibility and clustered flame lamps. Expect
lighting differences, especially at low sample counts. Gas selects ray
marching for the scene, including any procedural cloud deck.

Particle Lab streaks use up to 16 overlapping Cycles point spheres per
segment. The points carry colour, emission, roughness and opacity, and
share one object and one material matte. Coolant and mist are particle
approximations. There is no continuous water surface, particle velocity
blur or interpolation of gas across shutter samples. Use CPU simulation,
default particle lights and no Vulkan lab quality, audit or photon modes.
GPU-resident simulation buffers and VDB file interchange are unsupported.

Headless renders advance the simulation synchronously using `--fixed-dt`
(default 1/60 s, with RTP's existing 1/15 s step cap). EXR resume includes
the gas and point contents. It still runs the simulation to reconstruct a
frame. Enable `DVE_TEST_CYCLES_FILM` and run `ctest -R dve_cycles_foundry`
for the two-frame EXR regression in a Lua-enabled Foundry build. Enable
`DVE_TEST_CYCLES_ONEAPI` for the device comparison.

## Material translation

The v9 bridge maps rough dielectric transmission, IOR, absorption, clear coat,
sheen, subsurface, thin film and specular level into Principled BSDF and volume
nodes. Partial transmission mixes a separate transparent dielectric interface
with the opaque surface. The base map supplies pigment on the opaque portion.
Alpha remains coverage. Closed solids use absorption per metre computed from
the material attenuation color and distance. Zero distance disables absorption.
An exactly black channel uses a transmittance floor of 1e-8 at the reference
distance. Anisotropy uses the [DVE world-space glass axes](anisotropic-transmission.md)
even on geometry without UVs. Set roughness to zero for polished glass.

Coat, sheen and subsurface are look approximations. Cycles uses subsurface color
as relative scattering radii and scatter distance as the scale in metres.
Partial iridescence mixes coated and uncoated interfaces at the authored
thickness. Different integrators need not agree pixel for pixel.

Configure the DVE build with `DVE_BUILD_TESTS=ON` and `DVE_CYCLES_RUNTIME`
pointing at the v9 runtime. Build `dve_cycles_material_tests` and run
`ctest -R dve_cycles_material --output-on-failure`. On a supported oneAPI
machine enable `DVE_TEST_CYCLES_ONEAPI=ON` to additionally compare both devices.
The standalone test also accepts the full DLL path followed by `cpu`, `oneapi`
or `compare`. It measures linear RGB energy and horizontal and vertical second
moments of the footprint behind a 20 cm glass slab, checks rotation, polished
glass, absorption and cache invalidation, and compares both devices to 3%.
The moving emitter tests check a 30-pixel path, exposure length and centre,
deformation, camera translation, zoom, rolling scan direction and stopping.
They compare CPU and oneAPI footprints as well as the expected projections.
This test measures appearance only.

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
