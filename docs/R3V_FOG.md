# R3V beams in Vulkan fog

## Game switch

In **Forge > Cameras > Game caustics**, choose Realtime and launch a project or Prism Gallery. For the standalone Vulkan player pass `--caustics realtime`, `--caustics vr`, `--caustics quality` or `--caustics off`. F8 toggles the effect and remembers the active fidelity. F7 switches fidelity and turns it on. Off starts with Realtime as the next choice. The title shows the active setting. Project omits the flag and leaves both keys available to games. Changes are session-only.

With explicit modes, F in beam-edit also toggles the whole effect. Without the flag, existing project lighting, F in beam-edit, and reference lighting retain their prior behavior. Normal fog, glass shading, the water surface and ordinary lighting are separate from this switch.

| PlayerRenderView::caustics | Sun paths through glass | Fog and water |
| --- | --- | --- |
| CausticMode::Project | Authored setting, 9 rays × 6 bands if enabled | Original behavior |
| CausticMode::Off | None | Skips R3V including laser scattering and impacts, underwater focusing and the Vulkan reference surface map |
| CausticMode::Realtime | 9 rays × 3 bands | RGB laser paths, cached halo midpoint samples, wave focusing |
| CausticMode::VR | Same RGB strip as Realtime | Up to 19 cached halo samples and three underwater scattering samples per eye |
| CausticMode::Quality | 5 strips × 9 rays × 6 bands | Six bands for white lasers, cached halo Simpson 3/8 integration, wave focusing |

Set the mode every draw in game code. Provide the medium, sunlight and emitters through the existing view fields. The standalone player supplies fallback fog if a mode needs it. The mode does not modify the saved lighting rig. For more expensive surface caustics combine `--quality reference` with `--caustics quality`. Changing F7 does not rebuild the renderer or change its base lighting quality.

Two adaptations from [Moroz's R3V article](https://michaelmoroz.github.io/Fast-Real-Time-Volumetric-Fog-Caustics-R3V/) apply to the explicit modes. Sun ribbons combine Gaussian width and distance times half the solar angular radius in quadrature. This matches the per-axis variance of a uniform disk while ignoring refraction of the angular distribution. The field mask uses the maximum spread at the segment end. Quality integrates each cached halo interval with four samples weighted 1, 3, 3, 1 divided by eight, reusing the previous endpoint. The five strips split a fixed incident power budget across parallel ribbon rows. This increases coverage but still approximates a two-dimensional aperture. It is not a converged offline solver.

For a deterministic switch check use the gallery command below with `--caustics realtime --headless --frames 48 --hold f8@12-13 --hold f8@24-25 --hold f7@36-37`. The last frame should show Quality. The Vulkan fog tests verify switching back to the original image, including after an active laser and a populated grid.

## Stereo and diagnostics

Choose **VR** under Game caustics for a lower sampling budget. F7 switches between VR and Quality. F8 toggles the effect. This preset also works on a monitor. It leaves resolution, ordinary fog, receiver highlights and individual beam crossings alone. The cached halo uses midpoint intervals of up to 0.75 m near the camera and 1.5 m farther out. Water scattering integrates three intervals instead of six over the same wet distance. Thin moving highlights can alias.

When drawing both eyes on one Vulkan renderer, set `view.voxelLodOtherEye` to the opposite camera for each draw. Eyes up to half a metre apart share the snapped midpoint for the field, even when inverse voxel LOD is disabled. Each eye retains independent depth, projection and beam intersections. Separate renderer instances have separate buffers. The VR preset does not start an XR session or supply tracking.

Read `last_stats().beams` for per-frame field rebuilds, reuse, segment count, automatic ribbons and reflected paths. The player prints cumulative builds and reuses plus final-frame counts at exit. Reflections count wavelength paths before coincident segments merge. Zero builds and reuses are expected for fewer than four segments. The CPU still traces optics on each draw to pick up changed geometry and emitters.

## Beam launch

Run the GI showcase from the checkout with the following player arguments.

```
--project tests/data/gi_showcase --renderer vulkan --quality fast --ao off --exposure 0.16 --laser "-1.45,2.8,1.3,1,-0.77,-0.32,60,2,0.4,0.012,6" --laser "1.45,2.6,1,-1,-0.55,-0.6,0.5,14,55,0.012,6" --laser "-1.45,1.5,0,1,-0.04,-0.6,1,45,3,0.009,5"
```

Use `--r3v` alone for one camera-relative cyan beam. Each `--laser` enables R3V and replaces that preview with a world-space source. Supply eleven comma-separated values in order. The first three are the origin in metres, then direction XYZ, RGB radiant power in watts, Gaussian sigma in metres (0.001 to 1), and range in metres (up to 10000). Place the source in air. The CLI adds uniform fog at 0.045 per metre when volumetric fog was off.

Game code can set `PlayerRenderView::lasers` to a span of up to eight LaserEmitter objects valid through the draw. Set positive volumetric fog density, albedo and max distance. An empty span with sun caustics disabled selects the original fog pipeline. The CPU player does not display these beams.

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

## Sun and water in Project mode

Use `--caustic-fog` or set `PlayerRenderView::causticFog` to enable sun sheets. A nine-ray strip crosses the combined refractive bounds at 445, 495, 535, 575, 610 and 660 nm. A two-term Cauchy fit uses the material index and an estimated Abbe number of 30 to 60. Neutral lasers in caustic mode use the same six bands when refracted. Colored sources use discrete RGB lines at 638, 532 and 450 nm. Coincident paths share one GPU record. Neighboring exits form ribbons, subject to a gap and interface-count check. This is an approximation of dispersion. The aperture includes only transmissive polygon faces and refractive voxel cells. Single-strip modes try up to four offset rows if the center has no paired exits and use only the first productive strip. Separate objects can still fall between rays. Clear voxel crystal slots can transmit through their voxel proxy. Polygon glass uses the supplied mesh and transmissive materials. The crystal pass's internal specimen BVH and animated GPU skin are not traced here.

For a live OceanField and WaterVolumeSettings, the Vulkan underwater pass estimates focusing from the area of a patch refracted by the current waves. It samples along the wet ray and at submerged receivers. It assumes Z up and uses daylight attenuation. The gain is capped and additive. There is no separate visibility ray from each wave sample to the sun.

## Rendering and limits

Based on Mykhailo Moroz's Fast real-time volumetric fog caustics (R3V) and the supplied DVE prototype. Each draw rebuilds the CPU OpticalScene in metres. Laser paths account for transmission, absorption, total internal reflection and up to two first-order air-side Fresnel branches per emitter. Opaque surfaces clip segments. View depth clips scattering. A landed laser contributes a projected Gaussian footprint on the visible depth surface with angle, width, path attenuation and a fixed diffuse reflectance of 0.35. It does not bounce light back into the scene or sample receiver textures. Very narrow impacts may alias.

With one to three segments the shader integrates the smooth halo using Simpson 3/8. For four or more segments Vulkan builds a 48 cubed field of RGB fluence and a 32-bit conservative beam mask per sample, roughly 1.69 MiB. The world-space grid snaps to metre boundaries and expands outward from the camera. It is reused while the packed segment list, fog coefficients and snapped center match. A change rebuilds the grid. The cached smooth halo is integrated for up to 24 m, with steps up to 0.375 m inside 4.5 m and 0.75 m farther away. Each upload slot skips repeated packed data. Open water uses the wave parameter domain directly with a projected area correction. Shores and wakes use the world-space solver. Analytic crossings and corrections still use the fog reach. Beams beyond the first 32 bypass mask rejection. Thin walls can leak halo. The grid avoids repeat integration work but has no guaranteed frame-time budget.

## Tests

The Vulkan fog tests include a stereo rounding boundary, laser power invalidation, a clear voxel crystal, RGB reflection, underwater focusing and the mixed-material gallery without lasers. Run dve_r3v_tests for the reference integrals, reflection, dispersion and removal. Run dve_caustics_review_tests for surface caustics and dve_player_fog_tests with DVE_REQUIRE_VULKAN=1 for pipeline switching, field reuse, glass and underwater comparisons. DVE_PLAYER_FOG_DIR can point to an existing directory to save PPM frames. These checks do not establish a quantitative GPU-to-reference radiance tolerance.
