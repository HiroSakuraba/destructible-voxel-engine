# DVE + RealTimeParticle (2026) Port — Intel Arc B570 12 GB XPU

This drop-in bundle integrates **RealTimeParticle (2026)** (Tracks 1–8 + 27 Xe2-HPG SIMD16 Slang kernels) directly into `HiroSakuraba/destructible-voxel-engine` (`E:\Gemini\dve`) targeting your **Intel Arc B570 12 GB XPU** (Vulkan 1.4, `VK_KHR_ray_query`, Xe2 SIMD16).

## What Was Wired Into DVE
- **`include/dve/render/lighting_options.hpp` & `src/render/lighting_options.cpp`**: Added `DeviceCapabilities::vulkanIntelArcB570Xpu()` enabling ray-traced direct/specular/RTAO, dynamic GI, reference path trace, full-frame denoiser, validated destruction graph, `4` bounces, and `16` reflection probes.
- **`include/dve/rtp_plugin.hpp` & `src/rtp_plugin.cpp` (`dve::rtp::RtpPlugin`)**:
  - Resolves **UX-1** lighting profiles against `vulkanIntelArcB570Xpu()` (with automatic fallback to `vulkanGtx1080Current()`).
  - Loads binary RTP presets (`assets/rtp_presets/100..103`) and maps dimensions, advection, buoyancy, and vorticity directly into DVE's `dve::GridFluidSettings`.
  - Injects glowing sparse volumetric bricks into DVE's real **LI-1** `dve::render::LightRegistry` (`LightKind::EmissiveVoxelFace`) and builds `RegionalPdf` + `AliasTable`.
  - Builds DVE's real **WF-1** `HdrCubemap` + `WaveletEnvSampler` (`EnvGuideMode::HaarPositiveGuide`) coupled to peak combustion temperature.
  - Reacts to `dve::RegionDirtyDispatchStats` to trigger Track 8 Voronoi fracture shards + fire-charred ARM PBR maps with `0` NaNs.
- **`include/dve/rtp/` (12 headers)**: Complete zero-dependency C++23 RTP engine modules (Tracks 1–8 + DVE bridge).
- **`shaders/rtp_shaders.slang` & `cmake/DveSlangShaders.cmake`**: Compiles all **27 Xe2 `[WaveSize(16)]` Slang kernels** to SPIR-V 1.6 automatically when `slangc` (bundled with Vulkan SDK 1.3.296+) is present.
- **`CMakeLists.txt` & `tests/test_rtp_plugin.cpp`**: Adds `DVE_ENABLE_RTP_PLUGIN` (ON by default) and CTest target `dve_rtp_plugin_tests`.

## Apply to `E:\Gemini\dve` (Windows 10/11 & Linux)
1. Extract `DVE-RTP-B570-Port.zip` directly over the root of `E:\Gemini\dve` (replacing `CMakeLists.txt`, `include/dve/render/lighting_options.hpp`, and `src/render/lighting_options.cpp`).
2. Refresh `SOURCE_MANIFEST.sha256` before committing:
   ```bash
   ./scripts/update_source_manifest.sh
   ```
3. Build and run the verified CTest target:
   ```bash
   cmake --preset windows-release   # or linux-release
   cmake --build --preset windows-release --target dve_rtp_plugin_tests
   ctest --preset windows-release -R dve_rtp_plugin_tests --output-on-failure
   ```
