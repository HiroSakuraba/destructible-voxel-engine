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

Keyboard changes last for the player session. To save a setup use the desktop editor.

## Project lighting

Open a loose project in the desktop editor and choose **Tools → Picture Glass → Caustics / Sun and Fog** or press **Ctrl+K** and search for **Caustics**. Enter `1 0.065` for sunlight caustics with a fog density of 0.065 per metre. Use 0 for the first value to disable sun sheets while keeping lasers. Density must be between 0.0001 and 2. With all sources off the original environment applies.

Each of the eight **Caustics / Laser** entries edits one slot. Enter space-separated position XYZ, direction XYZ, RGB power, width and range, or enter `off`. The gallery uses the following white source.

```
-6.4 0 -3.23 1 0 0.25 54 54 54 0.017 14
```

Press Enter to save to `beam_lighting.txt` in the project root. Reopen the Vulkan player to see changes. Slots apply across the loose project. Packed games and the native editor viewport do not load this sidecar. Explicit CLI lasers, the sun override or standalone preview take priority. Use `--beam-edit` to start from saved values and adjust the preview.

## Prism Gallery

From the checkout, point the built player at the supplied project.

```
dve_player --project tests/data/prism_gallery --prism-gallery --renderer vulkan --quality fast --ao off --exposure 0.24 --render-size 1280x720 --beam-edit
```

The flag supplies procedural gallery geometry and a Z-up ocean at runtime. The project owns the lighting. Compare successive frames to see wave motion, or toggle F to isolate the caustics. The optics use an air-to-glass interface for beam paths. The water pass provides a separate moving layer of absorption, scattering and focusing. This is a demonstration of the combined passes, with no nested water/glass medium transition in the tracer.

## Sun and water

Use `--caustic-fog` or set `PlayerRenderView::causticFog` to enable sun sheets. A nine-ray strip crosses the combined refractive bounds at 445, 495, 535, 575, 610 and 660 nm. A two-term Cauchy fit uses the material index and an estimated Abbe number of 30 to 60. Neutral lasers in caustic mode use the same six bands when refracted. Colored sources use discrete RGB lines at 638, 532 and 450 nm. Coincident paths share one GPU record. Neighboring exits form ribbons, subject to a gap and interface-count check. This is an approximation of dispersion. The strip can miss separate objects and does not sample an entire lens. Clear voxel crystal slots can transmit through their voxel proxy. Polygon glass uses the supplied mesh and transmissive materials. The crystal pass's internal specimen BVH and animated GPU skin are not traced here.

For a live OceanField and WaterVolumeSettings, the Vulkan underwater pass estimates focusing from the area of a patch refracted by the current waves. It samples along the wet ray and at submerged receivers. It assumes Z up and uses daylight attenuation. The gain is capped and additive. There is no separate visibility ray from each wave sample to the sun.

## Rendering and limits

Based on Mykhailo Moroz's Fast real-time volumetric fog caustics (R3V) and the supplied DVE prototype. Each draw rebuilds the CPU OpticalScene in metres. Laser paths account for transmission, absorption, total internal reflection and up to two first-order air-side Fresnel branches per emitter. Opaque surfaces clip segments. View depth clips scattering. A landed laser contributes a projected Gaussian footprint on the visible depth surface with angle, width, path attenuation and a fixed diffuse reflectance of 0.35. It does not bounce light back into the scene or sample receiver textures. Very narrow impacts may alias.

With one to three segments the shader integrates the smooth halo using Simpson 3/8. For four or more segments Vulkan builds a 48 cubed field of RGB fluence and a 32-bit conservative beam mask per sample, roughly 1.69 MiB. The world-space grid snaps to metre boundaries and expands outward from the camera. It is reused while the packed segment list, fog coefficients and snapped center match. A change rebuilds the grid. The cached smooth halo is integrated for up to 24 m, with steps up to 0.375 m inside 4.5 m and 0.75 m farther away. Each upload slot skips repeated packed data. Open water uses the wave parameter domain directly with a projected area correction. Shores and wakes use the world-space solver. Analytic crossings and corrections still use the fog reach. Beams beyond the first 32 bypass mask rejection. Thin walls can leak halo. The grid avoids repeat integration work but has no guaranteed frame-time budget.

## Tests

Run dve_r3v_tests for the reference integrals, reflection, dispersion and removal. Run dve_caustics_review_tests for surface caustics and dve_player_fog_tests with DVE_REQUIRE_VULKAN=1 for pipeline switching, field reuse, glass and underwater comparisons. DVE_PLAYER_FOG_DIR can point to an existing directory to save PPM frames. These checks do not establish a quantitative GPU-to-reference radiance tolerance.
