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
* Each frame creates a new session and scene from the current player view.
  The renderer is intended for reference stills and short sequences. Use
  `--frames 1` for a single frame. A longer run renders every simulation
  step and `--screenshot` captures the last one. No temporal history is used.

## Supported scene data

The DVE side snapshots enabled polygons and converts voxels with DVE's surface
mesher. Instances share geometry within a frame. It passes current rigid poses,
positions, normals, triangle material slots, base colour, opacity, metallic,
roughness and emission factors, perspective camera and clipping distances.
The plugin creates Cycles Principled BSDFs, a distant sun, and a uniform
background from DVE sky colour or physical zenith radiance. Weather scales
sun and sky intensity. The Combined pass is returned as linear float RGBA,
flipped vertically and resolved with DVE exposure and tone mapping.

Texture maps, per-vertex colours, additional lights, moving volumetric skies,
particles, HUD, streaming placements and renderer-specific effects are outside
this first adapter. Compare geometry and camera framing before using an image
as a lighting reference. A failed device load may also indicate a missing
runtime dependency. Keep the plugin and its dependency set together.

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
device selection and verifies both geometry types and the timing files.

```powershell
./tests/player/cycles_smoke.ps1 -Player "$prefix/bin/dve_player.exe" -Output "$prefix/tests" -Device oneapi
./tests/player/cycles_smoke.ps1 -Player "$prefix/bin/dve_player.exe" -Output "$prefix/tests" -Device cpu
```
