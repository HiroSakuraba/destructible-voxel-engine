# Forge Phase 6 | Optical manufacturing

Open **Optical manufacturing** from the Forge bench or **Design coating** from Cameras. To open this panel directly, build `dve_optics` and run the following command from the checkout with the appropriate worker path.

```
python -B tools/forge_optics.py --engine build/dve_optics.exe --photonics
```

The panel needs Tk, NumPy, SciPy and Pillow. Build `dve_cook_mesh` and the Vulkan `dve_player` beside the worker to launch the beam range. Build `dve_inverse_export` for the manufacturing handoff. The camera handoff uses the [local camera catalog](FORGE_CAMERA.md). Each export creates a separate directory inside the selected folder.

## Films and tolerance

1. Start with **Broadband pair**, **Single layer AR**, **Green mirror**, **Blue mirror** or **Bare glass**. The initial pair matches the design wavelength. It has no broadband optimization guarantee.
2. Select a row. Enter a real refractive index and a physical thickness in nm. **λ / 4** fills the thickness at the target wavelength. **Set** or Return commits the edit. **Add** inserts after the selected layer. Order runs from air to substrate. Up to 32 films are supported.
3. Move incidence, substrate or wavelength controls to inspect the current design. Reset regenerates a preset. The blue mirror always uses 460 nm. Changing the target alone moves the readout without changing film thickness.
4. Adjust **Thickness ± %**. The band spans the 5th to 95th percentiles of 128 repeatable trials with independent, uniformly distributed thickness changes. In the heat map all layers move by the same percentage, with thinner stacks below the middle row. The color scale follows the reported peak. These are hypothetical error models.
5. **Save + LUT** writes a [structural color table and angle strip](FORGE_LAYERS_AND_FRONTS.md) alongside an editable `stack.json`, a spectrum with polarized reflectances and the tolerance envelope, and a systematic bias grid. CSV values for R and T are fractions.
6. **Use on camera** applies the physical stack to all air-facing lens and plate interfaces. The camera uses its own substrate indices at normal incidence. Glass-to-glass interfaces keep their Fresnel losses. Save the camera to preserve the layer list and baked player gains in a single `.dvecam`. The player reads the gains without solving the stack every frame.

The design model assumes flat, coherent, isotropic, lossless films with fixed indices. With air incidence θ, set q = √(n² − sin² θ). The optical admittances are q for s and n²/q for p. Starting at the substrate, combine each interface amplitude a with the deeper reflection r as (a + r)/(1 + ar), then propagate through the layer by exp(4πi qd/λ). The final air interface gives R = |r|². The unpolarized result averages s and p and T = 1 − R. See [Byrnes, Multilayer optical calculations](https://arxiv.org/abs/1603.02720). The separate camera implementation precomputes the normal-incidence transfer coefficients for each wavelength.

## Security pattern

Import a high-contrast picture or use the compass. Bright and dark regions select two grating directions. **Reveal** and **Reverse** point the viewer at the two green first orders. **Face on** looks along the normal. Change tilt to scan colors and azimuth to switch the visible region.

The design assumes normal illumination and a local first order at sin θ = λ / pitch. See [Newport's diffraction grating description](https://www.newport.com/f/530r-plane-ruled-diffraction-gratings). The color preview uses approximate RGB bands and an angular spread. It omits measured efficiency, multiple orders and edge diffraction. This is a visual effect without authentication guarantees.

Export keeps the mask, the first-order RGB image, a JSON recipe and an 8-bit phase ramp sampled every 0.1 µm on a 512 × 512 grid. Code k encodes 2πk/256 radians. Keep the image beside the JSON to reopen it. **Send mask to Make** prepares an enlarged 128³ steel plate with the artwork as an engraving mask. The manufacturing operation transfers the artwork silhouette only. The submicron grating stays in the phase file.

## Headlights

Choose the raised shoulder and adjust aim, spread, cutoff softness, shoulder rise, height, distance and intensity. Both wall previews share an exposure. The low beam uses a smooth asymmetric cutoff over two lobes. High beam adds a central spot. The plot uses inverse-square attenuation and incidence falloff, including the area below the ground line.

**Export** writes `headlamp.json` and two [DVE slides](FORGE_PHASE5.md) for a single equivalent lamp pointing along −Z with +Y up. **Open** reloads the JSON. **Run low** and **Run high** build a small glTF road with lane markings, posts and a wall, cook it to a polygon asset and start a free-camera Vulkan player. These are synthetic game beam distributions with relative brightness. A regulatory photometric test, physical reflector geometry and hardware validation are outside this tool.

On rigid polygon scenes with valid content hashes, the player reuses the projector map while the light, pixels, assets and transforms remain unchanged. The camera can move independently. Voxel, unversioned and deforming scenes retrace. The shader checks each bilinear tap against the receiver plane before mixing illumination.

## Verification

```
python -B tests/test_forge_photonics.py
python -B tests/test_forge_camera.py
python -B tests/test_forge_hologram.py
ctest --test-dir build -R "dve_(wave_optics|wave_optics_vulkan|player_fog)_tests" --output-on-failure
```

The camera test accepts the optional data root as its last argument. Set `DVE_REQUIRE_VULKAN=1` to require the GPU. The player regression covers repeated frames, moving a polygon, editing pixels in place, changing range, moving a voxel occluder and cutting holes in it.
