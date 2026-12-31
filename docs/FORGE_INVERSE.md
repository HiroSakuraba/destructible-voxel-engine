# Forge inverse designer

Open **Tools → Picture Glass → Forge Optical Bench → Inverse**. This launches a companion window. Exports are files you can import into DVE. The active scene stays unchanged.

Choose **Manufacture** after solving to pass a copy of the voxel solid and mask to [Forge Manufacturing](FORGE_MANUFACTURING.md).

## Try the three-shadow design

1. Let **Day demo** solve the unicorn, dragon and giant together. Use **Follow solar time** and drag **Hour** from 8 to 16. Solar noon is 12. The example uses latitude 40° north and declination 0°.
2. Use the individual picture buttons to replace targets or **Import pictures** to choose a new set. Bright pixels mark the desired shadow. Invert dark artwork on a light background. Transparent backgrounds are ignored. Images fit a square with a margin for rotation.
3. Choose **08–16 solar**, **Even turns**, or enter degrees directly. Azimuth increases from north toward east. Elevation is measured from the horizon. Even turns spans a half-turn because opposing light directions give mirrored silhouettes at zero elevation.
4. Press **Solve design** after edits. The center compares each target against the same object. Orange shows missing pixels and blue shows excess. Overlap is intersection divided by union after thresholding. RMSE also measures continuous brightness or RGB error. A poor fit indicates a compromise at these settings. The solver cannot prove impossibility.
5. In **Outputs**, select formats and export to a parent directory. Each run gets a numbered folder containing settings.json and review.html. With simulation images enabled, shadow reports include a 15-minute daylight sweep if the sun remains above the horizon for the full interval.

## Design modes

- **Single shadow** and **Dual shadow** use the first one or two pictures. **Rotating sculpture** fits two to eight. **Voxel sculpture** uses the same solid solver with one to eight inputs. Select DVOX to use the result as a destructible asset.
- **Hidden message** derives the first angle from local solar hour, latitude and declination. Add competing images for other directions. Check unintended views with the sliders. Visibility at exactly one time is not guaranteed.
- **Light pattern** optimizes one transmitting mask for a flat, tilted or cylindrical receiving wall. White opens a hole. Source distance is measured to the mask and receiver distance from it. The receiver spans the nominal projected field. RGB and amber/blue presets offset emitters horizontally. The optimizer backprojects color residuals through the perspective mappings. Emitter size contributes approximate Gaussian penumbra. It omits wall occlusion, interreflection and brightness falloff.
- **Architectural** keeps a perimeter and structural bars closed. Check strength separately.
- **Corrected mask** uses a smooth exposure response for search and a hard dose threshold to simulate development. Bright target pixels request developed regions.
- **Engraved relief** fits diffuse shading under one raking light by adjusting surface slopes. Depth bounds the height variation above a backing. The simulation omits self-shadowing and shiny materials. Try a grayscale portrait and compare RMSE as you change lighting.

## Accuracy and output

Distances use millimetres and wavelength uses nanometres. Grid resolution is capped at 96 for sculptures and 256 for plates. Minimum feature plus twice the tolerance limits grid density. Wavelength, lens numerical aperture, focus error, blur radius and tolerance determine an approximate Gaussian blur. Match focus to receiver distance for the sharpest result. Exposure scales intensity. Threshold controls comparison and binary selection. Edge accuracy weights boundary error. Iterations cap search work.

Sculptures begin with the common silhouette volume. Sparse projected cube footprints model parallel rays on individual screens perpendicular to each light. Joining bridges become part of the simulation. The search tests voxel changes against all targets and can reject disconnected edits. A fixed floor or wall in sunlight will show different perspective and foreshortening. The model uses local solar time without civil time or daylight saving corrections.

Mask PNG shows transmission for plates, the overhead footprint for sculptures and thresholded height for relief. SVG outlines solids or the corresponding footprint. Height PNG is normalized to 16 bits with heightMaxMm in settings.json. DMESH and DVOX use metres. Voxel depths and polygon stencils round to whole cells. Polygon relief uses continuous heights. STL uses millimetres and may round sharp voxel edges during surface extraction. Simulation scores refer to the design grid before STL conversion. Inspect wall thickness, overhangs, supports and the build orientation in a slicer before printing.

## Development

Build with DVE_BUILD_OPTICS and the asset pipeline enabled. Install Python with Tk, Pillow, NumPy, SciPy and scikit-image. Run from the repository root with the build's runtime libraries on PATH.

```powershell
cmake --build build --target dve_inverse_export
python tools/forge_inverse_ui.py --engine build/dve_inverse_export.exe
python tests/test_forge_inverse.py build/dve_inverse_export.exe
```

The native exporter reads back DMESH and checks occupied voxel counts after writing DVOX. The test exercises all modes, conflicting projections, dose response, numbered exports, STL dimensions and paired triangle edges.
