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
* The player and plugin must both use bridge version 5. Rebuild and install
  them together when upgrading.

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

## Material translation

The v5 bridge maps rough dielectric transmission, IOR, absorption, clear coat,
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
pointing at the v5 runtime. Build `dve_cycles_material_tests` and run
`ctest -R dve_cycles_material --output-on-failure`. On a supported oneAPI
machine enable `DVE_TEST_CYCLES_ONEAPI=ON` to additionally compare both devices.
The standalone test also accepts the full DLL path followed by `cpu`, `oneapi`
or `compare`. It measures linear RGB energy and horizontal and vertical second
moments of the footprint behind a 20 cm glass slab, checks rotation, polished
glass, absorption and cache invalidation, and compares both devices to 3%.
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

## Verification

Run the installed player with the bundled Lua Prism Circuit project. The smoke
test compares raw and OIDN output hashes for a two-frame moving scene, checks
device selection, session reuse, motion, clouds, both geometry types and timings.

```powershell
./tests/player/cycles_smoke.ps1 -Player "$prefix/bin/dve_player.exe" -Output "$prefix/tests" -Device oneapi
./tests/player/cycles_smoke.ps1 -Player "$prefix/bin/dve_player.exe" -Output "$prefix/tests" -Device cpu
```
