# Structural color and material fronts

Build `dve_optics`, `dve_cook_mesh`, `dve_inverse_export` and `dve_player` together with Vulkan enabled. Use the Python environment for [Forge optical manufacturing](FORGE_PHASE6.md). Make also needs scikit-image.

## Structural color

Open **Optical manufacturing → Films & tolerance**. Choose Beetle shell, Butterfly blue, Pearl or Dichroic glass. Edit indices and thicknesses with **Set**. The strip runs from normal to grazing incidence. **Run DVE sphere** cooks a glTF scene with a coated sphere and an uncoated floor. **Save + LUT** writes the editable stack, tolerance data, angle strip and `surface.dvefilm`.

```
python -B tools/forge_optics.py --engine build/dve_optics.exe --photonics
build/dve_player --project MyGame --renderer vulkan --film-lut surface.dvefilm --film-object 622 --film-material 0
```

One optional table per player view is supported. Omit either selector to match all objects or all cooked material slots. The selectors combine. Game code can set `PlayerRenderView::structuralFilm` directly. Removing it restores the previous materials.

Forge evaluates a lossless dielectric stack at 401 wavelengths from 380 to 780 nm, averaging s and p polarization. The observer fits and daylight weights follow DVE's [spectral code](../src/render/spectral_thin_film.cpp), with per-channel normalization against a white reflector. Values outside the display gamut clip to [0,1].

The 392-byte file contains eight ASCII bytes `DVEFILM1` and 64 RGB triples of little-endian unsigned 16-bit linear reflectance. Divide by 65535 to decode. Entry i samples angle 90 i / 63 degrees. The last sample uses 89.999 degrees to avoid singularities. Vulkan interpolates using the view/half-vector angle for direct specular and the view/normal angle for sky reflection. The traced interface uses a reciprocal angle approximation for exit rays.

The presets illustrate structural color. The table models nominal angular reflection under approximate daylight. It omits scattering domains, polarization transport and full spectral transmission. Match the substrate index in the designer to the intended surface. This override is separate from the camera profile and CPU reference renderer.

## Material fronts

Open **Make → Material fronts** or start directly with `python -B tools/forge_optics.py --engine build/dve_optics.exe --fronts`.

Choose a process, resolution, seed and strength variation. With **Make stock + painted sources**, each nonzero mask pixel starts the front at the first solid from above. The mask controls where propagation starts. It can then travel under unpainted regions. Disconnected cells without a source stay untouched.

| Example | Source and speed model | Result |
|---|---|---|
| Acid etch | Top pattern and variable resistance | Undercut and removal |
| Edge rust | Patchy onset at exposed sides | Persistent oxide |
| Limestone cave | Side inlet and two weak bands | Preferential erosion along faults |
| Wood fire | End ignition and variable grain | Glow, char, then material loss |
| Melting ice | Upper faces and a heat gradient | Wet edge followed by removal |

**Section Z** moves the cut plane. **Elapsed** scrubs the solve. **Time span** changes the interval covered by the animation. **Playback sec** changes its duration. Example intervals use a percentile of finite arrivals in normalized model units. **Snapshot to Make** makes a separate workpiece. It preserves input material IDs where possible and marks affected surfaces matte. Examples use proxy stock IDs. Use Make to export polygon or voxel snapshots.

**Save** writes a player project, settings, a quantized field and full-precision speed and arrival grids in `fields.npz`. **Run DVE** opens a looping 2 m voxel preview. To play an export use `dve_player --project . --renderer vulkan --front front.dvefront --free-camera` from its folder. For a capture add `--headless --frames 3 --still --at 5 --screenshot frame.png`.

The preview replaces displayed scene geometry, updates changed voxels at 12 time steps per second and leaves the saved world intact. This is a prescribed propagation model. It does not simulate chemistry, fluid flow, smoke or heat diffusion. Recompute after changing the substrate or sources.

### Native API and format

The [arrival_times API](../include/dve/manufacturing.hpp) solves |∇T| = 1 / speed in a cubic Y,Z,X grid, X fastest. Speed and pitch must use compatible units. Source times are zero. Zero speed blocks travel and unreachable cells retain positive infinity. A min-heap accepts trial cells in time order. Each neighbor uses the earliest accepted value on each axis to solve the upwind quadratic. This is a first-order [fast marching method](https://math.berkeley.edu/~sethian/2006/Explanations/fast_marching_explain.html).

The solver accepts grids up to 256³. The interactive preview uses 8³ through 96³ and resamples larger inputs, which can lose thin walls. `DVEFRNT1` is followed by little-endian unsigned 16-bit side, mode (0–4 in table order), duration in seconds and one 16-bit time per cell. Codes 0–65533 span the selected interval. 65534 stays solid and 65535 starts empty.

### Checks

```
python -B tests/test_forge_fronts.py build/dve_inverse_export.exe
python -B tests/test_forge_photonics.py
python -B tests/test_forge_manufacturing.py build/dve_inverse_export.exe
ctest --test-dir build -R "dve_(manufacturing|player_fog|wave_optics|wave_optics_vulkan)_tests" --output-on-failure
```
