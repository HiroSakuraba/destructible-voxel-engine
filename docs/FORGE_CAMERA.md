# Forge virtual camera library

Open **Forge Optical Bench → Cameras**. Choose Find lens, glass, filter, sensor or stack and type part of a name. Matching selects the first result. Use the dropdown to choose another match. Clearing the search keeps the selection. Enter sensor **height** in mm, accounting for the crop you want. Lens changes reset the focal length and aperture to the first listed values, with a fallback of f/2.8. These are editable, including for zoom lenses. The initial Noct comparison is stopped down to f/2.8.

Choose **Run DVE project** for a project directory or **Prism Gallery** if installed. Save camera writes a portable profile. The player reads its first line without Python or a database. Forge uses the JSON below it to reconstruct the controls against the local data. Re-launch after editing.

```
dve_player --project MyGame --renderer vulkan --camera-profile MyCamera.dvecam
DVE_CAMERA_1 verticalRadians linearRed linearGreen linearBlue diffusion
```

The default camera is unchanged without a profile. Vertical field angle is 2 atan(height / (2 focalLength)). Gains multiply scene radiance before Vulkan tonemapping in normal vision. A nonzero diffusion value overrides the bloom controls to approximate highlight spread. Camera profiles do not change gameplay aiming, simulate sensor noise, trace off-axis rays, reproduce spatial aberrations, or change depth of field. A polarizer's measured throughput does not encode reflection or polarization direction. The optional wide demo overrides the Noct focal length for a framing test.

## Spectral assumptions

- The plot covers 400–700 nm every 5 nm. External filter transmission is interpolated and clipped to [0,1]. Missing support is treated as zero and flagged. Strong IR filters can consequently look black.
- The lens approximation walks the axial surface list. It uses d-line indices, exact-name proxy catalog matches when recognized, and nominal axial distances. Internal transmission is exp(-4 pi k thickness / wavelength). Unmatched absorption and missing thickness are omitted. Surface losses use normal-incidence Fresnel terms for uncoated faces or a single MgF2 quarter-wave film at 550 nm. Use **Design coating** to [build a custom dielectric stack](FORGE_PHASE6.md) and send it back to the camera. The profile retains its layer order, indices and thicknesses. Ideal disables reflections. No manufacturer's proprietary coating stack is assumed. Full lens ghost paths and variable zoom spacing are omitted.
- Choose rear plates, a separate camera stack or no stack. The body response option replaces this selection to avoid applying built-in sensor filters twice. A manufacturer's measured system response can already include a test lens. Each RGB channel is a normalized, flat-illuminant weighted average of the transmission curve multiplied by (2.8 / aperture)^2 and 2^EV. The default weights are Gaussian. The profile is an RGB approximation, not spectral scene reconstruction.
- Microscope objective selection changes the NA in a scalar coherent circular pupil preview. The filter sets are reference specifications. The EUV examples use a 13.5 nm wavelength, circular pupil, 0.33 or 0.55 NA and an illustrative upper throughput of 0.70 per reflection. Preview intensity is normalized. The reflection count changes reported throughput. These examples omit production mirror geometries, anamorphism, obscuration, resist and process effects.

## Local data and attribution

The optional local research pack stays outside Git. Set DVE_CAMERA_DATA to a directory containing SurfaceStop/Lenses.json (lenses array), SurfaceStop/Filters.json (profiles array), and CameraData/optics.json. The default looks beside the checkout in the directory named after it with a -QA suffix. The file picker can point at a different pack. The player needs only a saved profile. Check individual rights before distributing data or derived profiles.

For a rebuild, run `python tools/forge_import_spectra.py <pack>/CameraData` with rdata and PyYAML and the inputs below. Tk and Pillow are used by Forge, NumPy by diffraction previews. These links identify the tested upstream versions.

- [Surface & Stop](https://github.com/ronbuening/LensVisualizer/tree/4997681facf590db06ef6cf63d014a2983da4dfb) local exports from Ron Buening's public lens and sensor catalogs. Patent, inferred and teardown values have different provenance.
- [photobiologyFilters](https://github.com/aphalo/photobiologyFilters/tree/f881fb1786ac5492d472f46477055af1736687a6) data/filters-mspct.rda from Pedro Aphalo and contributors. Includes laboratory and vendor spectra. Retain the package attribution and terms.
- [refractiveindex.info](https://github.com/polyanskiy/refractiveindex.info-database/tree/e6d15e364f70de1cad8a96a20f75689f2fba8b21) checkout in ri, CC0. Catalog n and k plus [Dodge MgF2 dispersion](https://doi.org/10.1364/AO.23.001980).
- [Microscope Atlas](https://github.com/gddickinson/microscope-atlas/tree/d8a8e548a32fce5e09a11ef6449403f61be75506) data/components/objectives.json and filters.json, George Dickinson, MIT. Keep its LICENSE.
- [rawtoaces-data](https://github.com/AcademySoftwareFoundation/rawtoaces-data/tree/e9b8503cf8a0641f40e5345d9757bde60c15f423) repository ZIP as rawtoaces-data.zip. Optional [Nikon Z6](https://github.com/butcherg/ssf-data/tree/e715dd8686ba48422793d789d63ba16a4de4f0c7/Nikon/Z6/spectroscope) from ssf-data.zip, Glenn Butcher 2020, CC BY-NC-SA 4.0. Single spectrum measured through a 24–70 mm lens. Omit ssf-data.zip when building a pack without this noncommercial dataset.
- [ASML optics](https://www.asml.com/en/technology/lithography-principles/lenses-and-mirrors) and [ZEISS EUV](https://www.zeiss.com/semiconductor-manufacturing-technology/inspiring-technology/euv-lithography.html) describe the mirror principle.

Run `python -B tests/test_forge_camera.py` for standalone numerical tests or append the pack root to check every catalog entry individually.
