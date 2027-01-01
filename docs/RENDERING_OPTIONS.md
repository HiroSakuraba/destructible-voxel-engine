# DVE player rendering options

## RaySynapse on Windows

Use a C++23 toolchain, CMake 3.28 or later, and Slang 2026.24. The tested
RaySynapse checkout is `239adacbeb0110c354be3a4b1fe34f89f059e81f`.
Configure the existing player build with an external checkout. Leave
`RAYSYNAPSE_ROOT` empty to build just the regular backends.

```powershell
cmake -S . -B build -DRAYSYNAPSE_ROOT=E:/Codex/RaySynapse -DSLANGC=E:/Codex/Slang-2026.24/bin/slangc.exe
cmake --build build --target dve_player
build/dve_player.exe --project E:/Skyweaver/rainbow --renderer raysynapse --aa on
```

Keep the staged `shaders` folder and `RaySynapse-LICENSE.txt` beside the player.
The D3D12 pipeline uses the scene camera, light, material factors, a baked
sky and its reflection map. It shares rigid geometry and streams changes
to animated vertex ranges. The sky is baked at startup. The Vulkan cloud,
crystal, particle and postprocess passes are specific to the Vulkan backend.
The stock RaySynapse materials use one UV set. Mixed UV maps, DVE procedural
surface effects and independent emissive textures can look different.

For windowed screenshots, the native capture API requires an offscreen
device. DVE draws the last pose once on that device without temporal
accumulation. Use `--headless` for a capture of the actual accumulated frame.

## Stream point placement files

Export the target geometry before Copy to Points, with the Stream arrays
`positions`, `normals`, `colors` and `pscale`. The exporter accepts a JSON
dump of that geometry. The scale multiplier and alignment match Stream's
local +Y convention. Repeat `--shape` for a library. Shapes are assigned in
round-robin order and the point index determines the stable ID. The seed
records how the source points were scattered.

```powershell
python tools/stream_placements.py points.json forest.json --shape basalt_04 --shape arch --scale 1.3 --seed 42
dve_player --project meadow --renderer vulkan --placements forest.json
```

Store each `shape.dmesh` beside the sidecar. The version 1 format uses metres,
Y up, positive XYZ scale, a unit XYZW quaternion and linear RGB tint.
These placements are visual-only. Either GPU backend can draw them.

## Vulkan streaming and live timing

```powershell
dve_player --project meadow --renderer vulkan --gi bounce --mesh-gi on --grid-upload-kib 64 --gpu-timing-live
```

The upload limit covers the traced light grid, coarse occupancy and palette.
The current generation stays active while its replacement is staged. A
teleport coalesces pending requests to the newest one. A zero limit selects
immediate updates. The live timer reports `gpu_sample` lines with the current
frame, completed frame, age, skipped count and GPU elapsed milliseconds.
The interval includes idle gaps between the two GPU markers. Set
`DVE_GPU_TIMESTAMPS=1` for the existing synchronous per-pass measurements.
The two modes are alternatives.

## Additional Vulkan player options

- `--gi ambient|bounce|cascades|restir` — selects indirect diffuse GI mode (`ambient` hemisphere IBL, `bounce` single-bounce voxel GI, `cascades` radiance cascades, or `restir` synthetic-probe ReSTIR boost layered on traced GI, honoring environment GI off/intensity). Whitewater/snow FX dispatch is a default-off diagnostic (`DVE_WHITEWATER_FX=1`); its output is not composited yet.
- `--caustics off|realtime|vr|quality` — live Vulkan R3V volumetric caustics mode (stereo-shared field for `vr`, multispectral quality ribbons for `quality`).
- `--camera-profile <file.dvecam>` — applies an offline-baked Forge spectral camera profile (FOV, RGB channel gains, and bloom diffusion).
- `--voxel-lod <pixels>` — sets adaptive voxel LOD target screen-space pixel size.
- `--exposure <scale>` — multiplies final linear scene exposure on both CPU and Vulkan backends.

