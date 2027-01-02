# Measuring rendering precision

Vulkan selects **Detail** for `--quality reference` on devices supporting
sampled FP32 render targets with linear filtering and colour-attachment
blending (both optional Vulkan format features for RGBA32F; without them
Detail keeps FP16 storage). It keeps temporal AA history and cloud textures
in FP32 to reduce visible errors on moving edges and in the sky. External
denoisers keep their required FP16 history upload. Fast and balanced modes
retain FP16 for all six groups. Shader arithmetic stays FP32 by default.
These choices do not enable AA or clouds in a scene that disables them.

Set `DVE_FP32` before launching the player to override the entire selection
at any quality. Use `none` for FP16 in all six groups, `all` for FP32 or a
comma-separated list of the groups to keep in FP32. An unset or empty value
uses the quality default.

| DVE_FP32 token | Images stored as RGBA32F |
| --- | --- |
| `hdr` | Full-resolution indirect HDR radiance after GI upsampling |
| `raw` | Half-resolution GI input to the temporal denoiser |
| `history` | Both GI history images, including the distance channel |
| `taa` | Both temporal anti-aliasing colour and depth-tag histories |
| `clouds` | Cloud picture and scratch targets, density, noise and sunlight fields |
| `sky` | Radiance, irradiance, aerial transmittance and in-scatter tables |
| `all` | All six groups above |

Use a comma-separated list. For example, to preserve more detail at
disocclusions and in moving clouds when comparing against the reference,
start PowerShell in the installed player directory and run

```powershell
Remove-Item Env:DVE_FP32 -ErrorAction SilentlyContinue
$env:DVE_RENDER_AUDIT = '1'
.\dve_player.exe --project .\rainbow --renderer vulkan --quality reference --gi bounce --aa on --sky physical --weather silver-tower --cloud-resolution half --render-size 960x540 --frames 32 --fixed-dt 0.033333 --headless --no-audio --screenshot .\precision.png
Remove-Item Env:DVE_RENDER_AUDIT
```

The reference covers these images only. Main scene colour, depth buffers,
motion vectors, material maps and the display conversion retain their
existing formats. Split radiance cascades require an FP16 storage image
for indirect light. External denoisers use a fixed FP16 history upload.
The player rejects incompatible overrides.

Set `DVE_FP16_MATH=1` to test a separate Vulkan shader. This requires
native shaderFloat16 support. It multiplies GI filter taps in half
precision, retaining float for accumulation, depth tests, normalization
and out-of-range products. Compare against the same image formats with
the variable unset. The experiment affects the GI upsample pass only.

## Regression checks

Run from the checkout with an installed player and its bundled Prism
Circuit project. The optional last switch includes native arithmetic.

```powershell
./tests/player/precision_smoke.ps1 -Player "$prefix/bin/dve_player.exe" -Output "$prefix/precision" -NativeHalf
```

The script runs eleven configurations, twelve with `-NativeHalf`. Each
isolation run selects FP32 for all groups except the one under test.
The script also captures the reference, default and higher-detail settings.
Compare captures with the reference and with an unmodified player. Include
consecutive frames when evaluating temporal errors. Use several orders for
timing comparisons and inspect the per-pass GPU timings in the logs.
The smoke test checks activity and formats. Image quality and performance
require separate comparisons.

## Other backends

Cycles returns the Combined pass as linear FP32. The player flips rows and
tone maps directly to display RGBA8, avoiding an extra HDR copy and unused
depth, object and material buffers. This saves 28 bytes of host storage per
pixel. Accumulation, original RGBA8 texture maps and the plugin ABI stay
unchanged. RaySynapse retains its SDK-defined FP16 atmospheric textures
and packs cloud layers directly into their destination bytes. The Vulkan
format and arithmetic controls have no effect on these backends.
