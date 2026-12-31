# Forge gel printing

Open **Forge Optical Bench → Make → Gel printing**, or pass `--gel` to the optical bench. The separate window works on a new part. It leaves the existing Manufacturing job alone. The same Python installation as Forge Manufacturing needs Tk, Pillow, NumPy, SciPy and scikit-image.

```sh
python -B tools/forge_gel_ui.py --engine build/dve_inverse_export.exe
```

Use the binary path for your build. The preview runs on the CPU. The native exporter is required to produce DVE assets.

## First run

1. Start with **Embedded nozzle** and **Suspended coil**. Press **Reset**, then **Play**. The bright tip follows the stroke. Amber dots show displaced bath particles. The last 36 ticks show settling or cooling.
2. Drag to orbit. Switch to **Sacrificial core**, press **Finish**, then move **Visible volume** halfway down. The pink material inside the coil is temporary. **Wash out core** opens the stroke ends and clears the reachable core. **Restore core** undoes this. A sealed pocket remains filled.
3. Select **Bridge**, then **Test deformation**. Drag the material to pull it. Release to see it rebound. The left edge in model space stays pinned in gold. Try compression, gravity and stretch. Right-drag rotates the view during a test. **End test** returns to the unloaded part.
4. **Draw a stroke** records a single continuous line in the height/width plane. Use the wheel while drawing to vary depth. Starting another line replaces it. The editor records up to 256 points and resamples them by distance. The other paths are a woven grid and a closed orbit.
5. **Save job** stores the recipe, drawn path, timeline tick and wash state in a versioned `.dvegel` file. Opening a job replays the same steps. Changing the process or path resets washing. The camera, applied loads and temporary deformation are inspection controls. **Snapshot** saves the current viewport as PNG.

## What the controls mean

The tank is a 64³ cubic grid in Forge Y, Z, X order. Brush radius is in cells. The width in millimeters sets the exported tank scale only. The process values are dimensionless visual controls. The model generates virtual parts and does not predict machine settings, temperatures, material strength or printability.

| Process | Update | Inspect |
| --- | --- | --- |
| Embedded nozzle | Sweeps a solid brush. Strength scales its cross-sectional area. Nearby tracers move outwards and relax toward their initial positions. | Bath motion, recovery |
| Thermal laser | Adds a Gaussian heat field, spreads it by an explicit six-neighbor Laplacian and cools it. The peak determines which cells remain solid. | Temperature |
| Light cure | Accumulates overlapping shallow Gaussian footprints along a stroke. A dimensionless dose of one sets a cell. | Solidification |
| Two-photon | Squares the local intensity before accumulation, tightening the focus. | Compare the same path and strength with Light cure |
| Sacrificial core | Writes Forge polymer and a removable resist center. Wash opens the ends along their tangents and flood-fills accessible cells from outside. | Material with a cut plane |

The bath is a particle illustration with local displacement and recovery. The soft-body test uses damped vector springs between neighboring occupied cells with a weak restoring force. Strain colors show relative neighbor displacement. Contact is limited to the tank bounds and a virtual compression plate. The light brushes illustrate exposure and do not trace optics or model chemistry. Fine features can disappear at grid resolution. Low strength can leave a part disconnected or empty.

## Continue or export

**Manufacturing** opens a copy of the current solid for further operations. **Export part** writes a fresh Manufacturing folder with the unloaded workpiece at the selected tick. Cut planes affect the preview only. The output includes the gel job, editable `process.dvefab`, DVOX, DMESH, STL, preview, mask, material report and a small DVE player project. DVOX and DMESH use the same grid. The STL is a closed isosurface. The native material palette uses polymer for the part and resist for the temporary core.

```sh
build/dve_player.exe --project path/to/Manufacturing-001 --renderer vulkan --free-camera
```

Press **V** for voxels or **P** for polygons. These are separate scenes because each asset uses object ID 1.

## Checks

```sh
python -B tests/test_forge_gel.py
python -B tests/test_forge_gel.py build/dve_inverse_export.exe
```

The second command also checks native export for every process, voxel re-import, editable job round trips and STL validation.
