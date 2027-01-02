# DVE player rendering options

[Compare Vulkan storage formats and GI shader precision](RENDERING_PRECISION.md) with the Windows player.

## Cycles on Windows

Use the [native Cycles 5.3 reference renderer](CYCLES.md) for offline polygon and voxel captures with `--renderer cycles`. It needs the optional Cycles runtime.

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
to animated vertex ranges. The environment map is baked at startup. Direct-only modes disable its lighting.

### RaySynapse weather

A weather preset or physical sky selects the atmospheric resolve for raster, raycast shadows and DXR. Try `--look golden-hour --sky physical` or `--look golden-cloud-sea` with `--renderer raysynapse`. Set `DVE_RS_ATMOSPHERE=0` before launch for the cheaper legacy sky. Scenes with neither weather nor a physical sky keep the regular resolve.

The player shares Vulkan's cloud formation selection, density fields, sunlight integration, weather dials and ray march. Three half-float arrays store distance/density, noise and solar depth. The shader interpolates adjacent slices. A sky panorama plus transmittance and in-scattering tables use DVE's atmosphere model. The resolve composites the sun disc, sky, aerial perspective and foreground clouds after reflection history and before display mapping. This keeps moving clouds out of specular history. Direct sun uses weather attenuation.

Wind and growth update frame constants. A different field, sky or aerial table can recreate the D3D12 pipeline, including camera altitude changes across 25 m bands with aerial perspective enabled. Expect extra startup time and possible stalls at those boundaries. The resolve samples at output resolution. Vulkan's cloud history, reduced-resolution pass, weather crossfades, moving ground shadows, rain streaks, lightning, crystals and particles remain separate. The reflection environment does not track the moving clouds.

Keep `physical-ray-ps.dxil`, `physical-resolve-ps.dxil` and `custom-resolve-ps.dxil` together with the matching player. CMake generates a private copy of the SDK transport source for DVE. It supplies weather-only inputs to the D3D12 resolve while leaving the normal scene and ray queries in place. The geometry resolve remains disabled. The build checks the source anchors and stops on an incompatible SDK revision. The external checkout stays unchanged.

The adapter selects UV0 or UV1 per submesh, applies the base texture transform and splits shared vertices where the mappings differ. Pose updates follow the original vertex. One material still shares one UV stream across all its textures. If channel bindings disagree, the first bound map in base colour, opacity, normal, metallic/roughness, emission and occlusion order determines the UV set. DVE triplanar and procedural effects remain separate.

Opacity multiplies albedo alpha. Occlusion, roughness and metalness occupy RGB in the packed linear texture. Its alpha carries emissive intensity. A constant hue can be represented as an RGB peak multiplied by this mask. Texture patterns with changing hue are approximated, and packed channels at different resolutions use nearest texel centres. Unlit materials display the base colour. Emissive materials add glow to their base colour. Clear coat uses the stock RaySynapse coat strength. The stock BRDF still differs from DVE.

Build and run `dve_raysynapse_material_tests` in a RaySynapse build (`RAYSYNAPSE_ROOT` set) with `DVE_BUILD_TESTS` enabled to check mapping seams, animated vertices, opacity, emission, material flags and weather formation selection without creating a GPU device.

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

