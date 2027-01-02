# Intel XeSS Super Resolution

The optional Windows x64 Vulkan player uses the [Intel XeSS SDK 3.0.2](https://github.com/intel/xess/releases/tag/v3.0.2).
Follow the [XeSS-SR developer guide](https://github.com/intel/xess/blob/v3.0.2/doc/xess_sr_developer_guide_english.md)
when updating the SDK. Use a Vulkan SDK with headers, DXC with SPIR-V support,
and a driver meeting the requirements reported by Intel's runtime.

## Build and run

Use an existing Windows player build with Vulkan and the Lua demo enabled.
Set `DVE_XESS_ROOT` to the unpacked SDK root. Keep the SDK outside this repository.

```powershell
cmake -S . -B $build -DDVE_XESS_ROOT=E:/Codex/XeSS-3.0.2
cmake --build $build --target dve_player
& "$build/dve_player.exe" --project ./assets/rainbow --render-profile realtime --xess quality --render-size 1920x1080
```

The build stages Intel's DLL and notices in `xess/` beside the player.
An installed player also needs the RuntimeDeps component. A build without
the SDK remains usable with XeSS off. The player loads the DLL only on
request and reports missing libraries and unsupported devices explicitly.

## Options

Use `--xess off` (default), `aa`, `ultra-quality-plus`, `ultra-quality`,
`quality`, `balanced`, `performance` or `ultra-performance`. Native AA
keeps the input and output resolution equal. For other modes, `--render-size`
sets the reconstruction target and Intel chooses the internal resolution.
The startup log shows both sizes. The window may scale the final image
again if its drawable size differs. Use Realtime, Cinematic or explicit
`--renderer vulkan`. A standalone `--xess quality` also selects Vulkan.

XeSS replaces DVE's history blend. Remove `--aa off`, still averaging and
other denoisers before enabling it. The renderer combines depth reprojection
with per-object motion, excludes camera jitter from low-resolution velocity,
and uses linear LDR colour decoded from the existing 8-bit display pass.
It draws the HUD after reconstruction. The SDK owns history and resets it
when targets are recreated. Abrupt view changes also reset history using
a 20 m translation, 60 degree turn or 0.35 radian vertical FOV change
between frames as thresholds. Explicit shot boundaries, responsive
masks for particles and glass, HDR input, RaySynapse, frame generation and
Xe Low Latency remain separate work.

## Regression checks

```powershell
& ./tests/player/xess_smoke.ps1 -Player "$build/dve_player.exe" -Output "$build/xess-smoke"
```

For the native camera-cut and resize test, build the optional
`dve_xess_resize_tests` target and run that executable. Configure
`-DDVE_TEST_XESS=ON` on a compatible host to include it in the normal build
and register it with CTest.

The [shared Cinematic regression](RENDER_PARITY.md#shared-cinematic-regression) also checks XeSS Quality against the CPU scene and verifies that the input was smaller than the output.

The PowerShell test renders six fixed simulation steps of Prism Circuit for each of
all seven modes. It checks input resolution ordering, output dimensions,
distinct frame hashes, shadows, highlights and colour. Mean absolute RGB
difference from native AA across sampled 32×32 regions must stay within
20 levels out of 255. With Lua, PowerShell 7 and `DVE_TEST_XESS=ON` this
runs as `dve_xess_modes`. Inspect the images for fine edges and movement.
The fixture makes no performance claims.
