# Forge Manufacturing

Open **Tools → Picture Glass → Forge Optical Bench → Make**. From a solved Inverse Designer project, choose **Manufacture** to start with the solved geometry as bronze and a copy of its mask. Both entry points launch a separate window and leave the source project unchanged. Older running Forge windows need a relaunch to pick up these controls.

Choose **Gel printing** to draw a virtual gel part and send it back to Manufacturing. See [Gel printing](FORGE_GEL.md) for the printing modes, cut planes and deformation controls.

## First job

1. Start with **Circuit wafer**. Double-click each history row to see the silicon stock, patterned resist, exposed copper removal and final strip. Drag the Z slider to inspect sections. The section height is fitted to the workpiece. The preview colors identify materials and finishes.
2. Select **Electroplating**, set Feed to **Gold**, Affect only to **Copper**, choose **All** and one layer. Apply the process. The status line reports added, removed and refinished cells.
3. Undo, change the mask and apply again to replace later steps. A new recipe, new stock or opening a job replaces the current part. Use **Save job** first to keep the current state. A .dvefab job stores the initial stock, applied steps, seeds, masks and width. Opening it replays those steps. Undone steps are excluded.
4. **Export** creates a numbered directory containing a DVOX part, DMESH surface, STL, editable job, preview, current mask and JSON report. DVE assets use metres. STL uses millimetres and rounds voxel edges at the isosurface. Check supports, dimensions and printability separately. Import the DVOX or DMESH into a DVE scene.

For a custom part choose a stock shape, width and grid, then **New stock**. Width applies to the entire cubic work area, with pitch equal to width divided by cells per side. The stock may be narrower. New grids support 16–128 cells. DVOX import accepts occupied extents up to 256 cells and files up to 128 MiB. It recenters with padding where possible and retains voxel pitch. The padded width must be 1–5000 mm. Unknown material names take the current feed material. Custom source textures, world transforms and material properties do not round-trip. The original file remains untouched.

## Masks and recipes

White activates a process. Left drag paints, right drag erases. Imported images fit the field, using brightness as coverage. **Use sensor intensity** takes a snapshot from the optical bench when Make opens, averages linear RGB, normalizes to peak and resamples it to the grid. The physical field width is independent of the manufacturing volume. **Use inverse mask** restores the solved mask. Check the polarity and invert as needed. The optical preview uses a top-down mask along Y.

| Recipe | What to inspect |
|---|---|
| Circuit wafer | Copper on silicon, resist, selective etch and strip |
| Machined rotor | Disk cutter reach and polishing |
| Cast ring | Connected mold fill, mold removal and polish |
| Frosted glass | Grinding, polishing and masked abrasive blasting |
| Printed badge | Grayscale deposition, patterned copper and gold plating |
| Weathered steel | Contact wear and pitting |
| Engraved medallion | Laser ablation, plating and polishing |

## Model and limits

The public C++ interface in `include/dve/manufacturing.hpp` lives in `dve::asset_pipeline`. Call `dve::manufacturing::apply` with a byte volume in Y,Z,X order, a square Z,X mask and a Step. Zero is empty. Material IDs 1–9 denote stock, 10–18 matte and 19–27 polished. A step stages edits and returns change counts. The editor retains sparse changes for undo, up to 128 steps and 32 million changed cells per job. Large grids and many bath layers can be slow. Preview grids over 128 are reduced for display only.

- Deposition builds vertical columns. Laser engraving follows the local surface. Milling uses a circular cutter footprint and a common cutting plane. Grinding levels high points. Blasting and wear use seeded removal. Polishing changes the exposed cells' finish without removing volume.
- Plating grows on accessible conductive faces. Etching and corrosion remove exposed cells. Each bath pass uses six-connected exterior air and a snapshot of the previous layer. Keep the mask on All for an unmasked bath. Resist blocks an etch. Strip and demold remove every matching cell.
- Casting seeds openings at the highest mold rim and fills the connected cavity from its lowest point. Side and bottom leaks abort the step. A detached casting can remain suspended until repositioned.
- This is a discrete geometric model for game assets and process visualization. It omits cutting forces, toolpaths, thermal transport, fluid flow, electrochemistry, crystal growth, optical surface metrology and semiconductor device physics. Dimensions and presets are illustrative.

## Build and verify

Use a DVE build with optics, asset pipeline and tests enabled. Python requires Tk, NumPy, SciPy, scikit-image and Pillow. Run from the checkout with runtime libraries on PATH.

```powershell
cmake --build build --target dve_inverse_export dve_manufacturing_tests
ctest --test-dir build -R dve_manufacturing_tests --output-on-failure
python -B tests/test_forge_manufacturing.py build/dve_inverse_export.exe
python -B tools/forge_manufacturing_ui.py --engine build/dve_inverse_export.exe
```
