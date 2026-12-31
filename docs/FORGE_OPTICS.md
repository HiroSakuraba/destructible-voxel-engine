# Forge Optical Bench

Choose **Tools → Picture Glass → Forge Optical Bench** or press **Ctrl+K** and search for **Forge** in the DVE desktop editor. The editor opens a separate Tk window with its own C++ worker. The bench has its own documents and leaves the active scene unchanged.

Open **Cameras** for the [virtual camera library](FORGE_CAMERA.md), Vulkan player profiles, microscope targets and EUV mirror study.

Open **Inverse** for the [multi-view shadow designer, stencils, light patterns and inverse relief](FORGE_INVERSE.md).

Choose **Make** to open [Forge Manufacturing](FORGE_MANUFACTURING.md) and use the current sensor intensity as a process mask.

## Try these experiments

Select **Microscope**, **Camera**, **Telescope** or **Slide projector** from the preset list. Click **Room** for the optional NumPy projection preview. The [instrument guide](FORGE_PHASE4.md) gives settings for each experiment.

1. **Iris / DVE glass** opens a real DVE design file for a 2.56 mm diameter plate. Press **Ray split**. The left side traces rays with the DVE caustic renderer. The right side propagates a complex field to the same plane. Change travel from 12000 to 8000 µm. Return to 12000, switch to monochrome, and compare 450 with 638 nm. The three-band ray comparison uses the 532 nm index.
2. **Ninth Window** starts with three rows of vertical and horizontal patterns. Select Objective, reduce numerical aperture to 0.25 and watch the finest lines disappear. Try restoring them with focus alone. This preset uses a single coherent plane wave.
3. **Chromatic focus** shows a lens specified at 587.56 nm. Pin the left half and change the lens material from flint to crown. Compare the center peaks while moving the sensor with Travel.
4. **Spectral pool** produces intersecting caustics from a sinusoidal relief. Vary amplitude, glass or period. **Twin slits**, **Prism split**, **Self imaging** and **Annular focus** demonstrate interference, dispersion, periodic reconstruction and pupil changes.
5. **Slide projector** opens directly with `--projector`. Select Slide to replace the mask. Keep artwork near the center on black to leave room for enlargement. Pin the focused view, change Lens to screen to 180 and click Set focus to restore the nominal 300 micrometre throw. See [Phase 4](FORGE_PHASE4.md) for the model and scene plans.

## Build a path

The source is a unit plane wave in air, entering the top of the list. Add up to 32 elements. Drag a row, or select it and press Up or Down. Change parameters using sliders or type a value and press Enter. A Travel element propagates the field. Consecutive masks on the same plane multiply. Place Travel after a lens, wedge or relief to convert phase into visible intensity. The diagram indicates order only.

Lengths are in micrometres except wavelength in nm. The beam radius is the 1/e field radius. A negative focal length entered manually gives a diverging lens. A glass wedge uses the small-angle thickness slope in milliradians. The iris uses outer and inner diameters. The objective applies a circular pupil and defocus at unit magnification. Grating is a sinusoidal amplitude mask. Image masks stretch the loaded image to the field and use the square root of linear brightness as amplitude. DVE glass reads the solved corner depths of a .dveglass file and uses the selected optical material. Set an appropriate sample pitch before judging an imported plate. For automatic ray comparison, use just a plate and a positive travel distance.

The sensor chart shows the relative intensity of the row under the cursor, normalized to that row's peak. The probe reports linear values. The phase view encodes wrapped phase as hue, using green for a three-band exposure. Pin compares images at normalized positions. Match field widths for a physical comparison. **Keep width when resizing** changes pitch in inverse proportion to grid size. Exposure affects the preview only. A failed edit leaves the last successful image on screen and blocks export until corrected.

## Solver and limits

- The reusable C++ interface is in `include/dve/wave_optics.hpp`. Link `dve::wave_optics`. CPU uses FP64 radix-2 transforms. Vulkan uses FP32 butterflies, FP64-generated roots rounded to FP32, and two transposing row passes. Grids are square powers of two from 32 through 2048. The desktop selector starts at 64. The worker reuses its device, pipelines and buffers. Transforms are synchronous, with host transfers. Material application, transfer function multiplication, geometric reference and tone mapping run on the CPU.
- The solver propagates scalar coherent fields by the angular spectrum method. It drops evanescent orders and removes the common carrier phase. A plate multiplies the field by exp(i 2π (n−1) Δh / λ). Lenses use a quadratic thin-lens phase. Three-band mode independently computes 638, 532 and 450 nm and assigns their intensities to RGB. These are illustrative colors. A single-wavelength result is grayscale.
- Dispersion uses the Sellmeier coefficients for [SCHOTT N-BK7](https://raw.githubusercontent.com/polyanskiy/refractiveindex.info-database/main/database/data/specs/schott/optical/N-BK7.yml), [SCHOTT N-SF11](https://raw.githubusercontent.com/polyanskiy/refractiveindex.info-database/main/database/data/specs/schott/optical/N-SF11.yml) and [Malitson fused silica](https://doi.org/10.1364/JOSA.55.001205). The bench restricts the source to 380–780 nm.
- FFT boundaries repeat. Check convergence by increasing grid size at fixed pitch and then reducing pitch at fixed width. Warnings are heuristics. The bench omits polarization, absorption, multiple internal reflections, detailed lens aberrations and fabrication error. Large macroscopic plates may need much finer sampling than 2048². Avoid using these results alone for fabrication decisions.
- The included iris is a synthetic DVE fixture with a 128-cell height map, 0.2 mm minimum thickness, nominal index 1.5185 and 12 mm projection distance. Its target contains a central disk, six curved blades and an outer ring. Geometric and wave views are simulations of the same design. No physical plate was measured.

## Build and run

Use a configured DVE build with DVE_BUILD_OPTICS enabled. The desktop editor target also builds the worker. A configured Vulkan RHI and DXC enable the GPU backend. Keep wave_fft.spv in the configured build location. Python 3 with Tk and Pillow 9.1+ runs the UI. The editor resolves pythonw on Windows and python3 elsewhere. Run from a source checkout.

```
cmake --build build --target dve_optics dve_wave_optics_tests
python tools/forge_optics.py --engine build/dve_optics
build/dve_optics tests/data/forge_optics/iris.bench output/iris
ctest --test-dir build -R dve_wave_optics --output-on-failure
python -B tests/test_forge_optics.py build/dve_optics
```

Set DVE_REQUIRE_VULKAN=1 to require hardware tests. The tests compare a 32² direct DFT with the FFT, compare CPU and GPU through 2048², and check inversion, dispersion, pupil cutoff, focus, composition and the iris plate's throughput and contrast. The Python check exercises the twelve presets and recovery after invalid input.

## Files

The CLI writes fixed filenames into the chosen directory. Use a fresh directory for each run. UI export creates a new folder. The recipe begins with `DVE_WAVE_1 N pitch_um wavelength_nm exposure_EV auto`. Zero wavelength selects RGB. Alternative backends are cpu and vulkan. Each remaining line contains type, two numeric parameters, a material index (0 crown, 1 flint, 2 silica), and an optional path. See PARTS in tools/forge_optics.py for parameter order. Relative inputs resolve against the recipe folder. Saved GUI recipes reference external files by absolute path. Keep linked images and plates when moving a project.

Exports include sensor.png, phase.png, optional rays.png, report.txt and sensor.f32. The raw file is row-major native-endian float32 RGB, top row first, with no header. Monochrome channels are equal. The report begins with the backend, solver and display conversion time in milliseconds, peak intensity and mean intensity. Timing excludes startup, file output, geometric comparison and UI redraw.
