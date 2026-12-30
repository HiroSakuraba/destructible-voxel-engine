# R3V beams in Vulkan fog

Run the GI showcase from the checkout with the following player arguments.

```
--project tests/data/gi_showcase --renderer vulkan --quality fast --ao off --exposure 0.16 --laser "-1.45,2.8,1.3,1,-0.77,-0.32,60,2,0.4,0.012,6" --laser "1.45,2.6,1,-1,-0.55,-0.6,0.5,14,55,0.012,6" --laser "-1.45,1.5,0,1,-0.04,-0.6,1,45,3,0.009,5"
```

Use `--r3v` alone for one camera-relative cyan beam. Each `--laser` enables R3V and replaces that preview with a world-space source. Supply eleven comma-separated values in order. The first three are the origin in metres, then direction XYZ, RGB radiant power in watts, Gaussian sigma in metres (0.001 to 1), and range in metres (up to 10000). Place the source in air. The CLI adds uniform fog at 0.045 per metre when volumetric fog was off.

Game code can set `PlayerRenderView::lasers` to a span of up to eight LaserEmitter objects valid through the draw. Set positive volumetric fog density, albedo and max distance. An empty span selects the original fog pipeline. The CPU player does not display these beams.

## Live preview

Add `--beam-edit` to enable keyboard editing inside the player. The cyan preview becomes a world-space source at the first camera pose. The window title shows the selected source and edit direction. Keys are active only for this mode.

| Key | Operation |
| --- | --- |
| Tab, N, M | Select next, duplicate, delete |
| X, Y, Z | Move by 10 cm along the corresponding axis |
| J, K, L | Adjust the corresponding direction component |
| B, P | Adjust width by 1 mm or scale power |
| R | Reverse the edit direction |
| F | Toggle automatic sun caustics |
| O | Print reusable launch arguments in the terminal |

Changes last for the player session. The desktop scene editor does not serialize emitters.

## Sun and water

Use `--caustic-fog` or set `PlayerRenderView::causticFog` to enable sun sheets. A nine-ray strip crosses the combined refractive bounds for each of three index offsets (-0.012, 0 and +0.012). Neighboring exits form ribbons, subject to a gap and interface-count check. This is an approximation of dispersion. The strip can miss separate objects and does not sample an entire lens. Clear voxel crystal slots can transmit through their voxel proxy. Polygon glass uses the supplied mesh and transmissive materials. The crystal pass's internal specimen BVH and animated GPU skin are not traced here.

For a live OceanField and WaterVolumeSettings, the Vulkan underwater pass estimates focusing from the area of a patch refracted by the current waves. It samples along the wet ray and at submerged receivers. It assumes Z up and uses daylight attenuation. The gain is capped and additive. There is no separate visibility ray from each wave sample to the sun.

## Rendering and limits

Based on Mykhailo Moroz's Fast real-time volumetric fog caustics (R3V) and the supplied DVE prototype. Each draw rebuilds the CPU OpticalScene in metres. Laser paths account for transmission, absorption, total internal reflection and up to two first-order air-side Fresnel branches per emitter. Opaque surfaces clip segments. View depth clips scattering. Laser impacts do not light surfaces.

With one to three segments the shader integrates the smooth halo using Simpson 3/8. For four or more segments Vulkan builds a 48 cubed field of RGB fluence and a 32-bit conservative beam mask per sample, roughly 1.69 MiB. The world-space grid snaps to metre boundaries and expands outward from the camera. It is reused while the packed segment list, fog coefficients and snapped center match. A change rebuilds the grid. The cached smooth halo is integrated for up to 24 m. Analytic crossings and corrections still use the fog reach. Beams beyond the first 32 bypass mask rejection. Thin walls can leak halo. The grid avoids repeat integration work but has no guaranteed frame-time budget.

## Tests

Run dve_r3v_tests for the reference integrals, reflection, dispersion and removal. Run dve_caustics_review_tests for surface caustics and dve_player_fog_tests with DVE_REQUIRE_VULKAN=1 for pipeline switching, field reuse, glass and underwater comparisons. DVE_PLAYER_FOG_DIR can point to an existing directory to save PPM frames. These checks do not establish a quantitative GPU-to-reference radiance tolerance.
