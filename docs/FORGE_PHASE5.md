# Forge Phase 5 | Diffractive optics and live projection

Build `dve_optics` and `dve_player` in the same directory with Vulkan enabled. Use Python with Tk, Pillow, NumPy and SciPy. From the checkout, run the following with the path to the built optics worker.

```
python -B tools/forge_optics.py --engine build/dve_optics.exe --holograms
```

## First run

1. In **Holograms + projection**, wait for the three rings to resolve. Compare Target and Replay. Use the middle dropdown to inspect each phase mask.
2. Choose **Open in Prism Gallery**. Look at the stage to the right of the prism. The colored rings come from the projector. The laser, moving water patterns and refracted spectrum have separate light paths.
3. Try **Import image** for a new target or **Bench sensor** for a snapshot of the sensor at panel opening. Close and reopen the panel to sample a changed bench. Choose **Solve** to regenerate the masks. Select **Target** to project the input directly and bypass the solver.
4. Change the projector origin, aim vector, up vector, field of view, power and range before launching a new player. The gallery uses Z up. Choose **Export folder** to keep a job in its own directory. Target exports only the direct slide.

## Bench elements

Lengths are in micrometres. A 532 nm design wavelength sets the phase relief. The solver uses the selected glass dispersion when replaying at another wavelength. Angles rotate the grating spatial frequency in degrees.

| Preset | Element | Model |
|---|---|---|
| Fresnel focus | `fresnel` | Kinoform lens with wrapped spherical optical path and a circular aperture |
| Zone plate | `zones` | Binary transmission through alternating half-wave rings |
| Blazed spectrum | `blaze` | Sawtooth relief with one full phase cycle per period at design wavelength |
| Phase orders | `phasegrating` | Sinusoidal relief with a half-cycle peak-to-valley modulation |

Adjust focal length and diameter for rings, or period and rotation for gratings. Select a smaller sample pitch if the outer zones alias. Increase the grid size to maintain the field width. The bench uses scalar diffraction and a periodic field. Faceted lens refraction, polarization and fabrication losses fall outside this model.

## Hologram reconstruction

Forge iterates a phase-only pupil against the square root of the target intensity. Each Gerchberg–Saxton iteration quantizes the mask to 256 phase levels before the forward FFT. Forge keeps the lowest normalized RMS amplitude error, including the initial estimate. The reported error is measured on each native grid before RGB registration.

For grid side N, focal length f, wavelength λ and modulator pitch p in consistent units, the Fourier plane sample spacing is fλ/(Np). The common field width is fλmin/p. Forge resamples each input onto its native grid and registers the three reconstructions to this common field. Changing focus or pitch changes the physical scale of the normalized image. The mono mode converts the target to luminance and displays the result in grayscale.

RGB requires sequential 638, 532 and 450 nm exposures with independent phase patterns. Each `phase-*.png` is an unsigned 8-bit data map. Decode code k as 2πk/256 radians without gamma. `job.json` records sampling, wavelength, per-channel relative intensity scale, and errors. A zero-power channel must be switched off. The target and reconstruction PNGs are sRGB previews. The player consumes the combined linear intensity, clipped to [0,1]. The world-space projector field of view controls its size independently of the optical bench. A single passive multicolor plate and scene-wide coherent wave propagation remain future work.

## Player integration

Run `dve_player --project tests/data/prism_gallery --prism-gallery --renderer vulkan --quality fast --ao off --exposure .24 --caustics realtime --projector PATH`. The ASCII slide has one header followed by side² linear RGB triples in row-major order, starting at the upper left.

```
DVE_PROJECTOR_1 side x y z dx dy dz upX upY upZ fovDegrees power rangeMeters
```

Game code can set `PlayerRenderView::projector` on each render. Keep its pixel span alive through the call. Clear the optional to disable it. One square slide of side 2 through 256 is supported. The CPU traces one first hit per illuminated texel against enabled polygon and voxel objects. [Phase 6](FORGE_PHASE6.md) caches this result for unchanged rigid polygon scenes and filters the visibility samples. It records a receiver plane, depth and incident light scaled by base tint, incidence cosine and inverse squared distance. The Vulkan shader reconstructs the visible surface from camera depth, checks the projector frustum and hit plane, and applies fog transmission. Projection also works with volumetric fog and caustics off.

Use 32 or 64 for interactive tests. Doubling the side quadruples the possible ray count. Thin silhouettes can alias. The trace treats the first surface as opaque, uses material base color, and follows CPU geometry and transforms. GPU-only deformation, transparent transmission, per-pixel texture sampling, depth-dependent image focus, saved scene components and VR performance validation are still open.

## Checks

```
python -B tests/test_forge_hologram.py
python -B tests/test_forge_optics.py build/dve_optics.exe
ctest --test-dir build -R "dve_(wave_optics|wave_optics_vulkan|player_fog)_tests" --output-on-failure
```

Set `DVE_REQUIRE_VULKAN=1` to require the GPU path. The fog test reads back actual player frames for polygon and voxel projection, a moving blocker, a cut opening, a removed receiver, range and invalid projector axes.
