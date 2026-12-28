# MapSynth materials in DVE

The asset cooker accepts MapSynth's four PNGs as a set. The generator runs offline.
DVE reads the cooked assets directly in the player.

## Generate and import

Build `dve_cook_mapsynth` with `DVE_BUILD_ASSET_COOKER=ON`. Use the MapSynth CLI
from [the tested revision](https://github.com/xirtus/Mapsynth/tree/f214b8ba8571c7a2834779e0368d5d0a961302d5).

```powershell
mapsynth gen --size 512 --seed 7 --out maps
$diffuse = Get-ChildItem maps -Filter '*_diff_*.png' | Sort-Object Name | Select-Object -ExpandProperty FullName
dve_cook_mapsynth @diffuse --output MapSynth.dvematerials
```

The output library contains DVE's default slots and one new material per input,
in argument order. Choose a fresh output path for each cook. For a custom preset,
pass its tile width in metres with `--tile-m`. The four built-in generators use
1 m for willow bark and 2 m for rock, forest floor and mud.

## Apply to an existing asset

```powershell
dve_cook_mapsynth maps/rock_face_04_diff_512.png --input cliff.dmesh --slot 0 --output cliff-rock.dmesh
dve_cook_mapsynth maps/bark_willow_diff_512.png --input trunk.dvox --slot 1 --output trunk-bark.dvox
```

Mesh slots are zero-based. Voxel slot 0 is air. The output embeds textures.
Use the new asset in the scene manifest. Mesh import replaces the chosen
surface with opaque, object-space triplanar mapping, preserving the slot's
physical properties. Voxel import updates the maps and their multipliers
on the chosen palette entry. Existing voxel IDs stay in place.

## Desktop editor

Open **Tools → Materials → MapSynth Generator** or click **MapSynth** in the material
library. Select rock, willow bark, forest floor or mud and leaves. Click the
resolution to cycle through 512, 1024, 2048 and 4096 pixels. Enter a seed and
press Enter. **Generate** runs the CLI in a background job. Press Esc to cancel.
Place `mapsynth.exe` beside the editor on Windows, or set `DVE_MAPSYNTH_EXE`
to the absolute path of the executable. Each run uses a fresh folder under
`Materials/MapSynth` in the project. Start with 512 for faster previews.

For existing exports, select the diffuse PNG in Assets and use **Import selected
PNG** or **Tools → Materials → Import MapSynth Material**. This works without the CLI.
Custom presets use the current draft's tile size. Adjust tile size, blend
sharpness, normal strength, roughness and specular in the preview. The generator
settings take effect on the next Generate. Apply uses the displayed draft.
To open a set directly, launch `dve_desktop_editor --mapsynth maps/rock_face_04_diff_512.png`.

**Apply Copy** assigns a unique material to selected objects, polygon faces or
voxels. **Apply to Slot** replaces the indicated shared slot. Both support undo.
Save the scene to retain the embedded maps. Meshes use object-space triplanar
mapping. The original physical properties are retained.

## Channel conventions

| Map | DVE interpretation |
| --- | --- |
| `_diff_` | sRGB base color |
| `_nor_gl_` | OpenGL tangent-space normal, green up |
| `_rough_` | Linear roughness packed into ORM green. Red is 255 and blue is 0. |
| `_disp_` | 16-bit normalized grayscale rounded to linear 8-bit height |

All four files must share the same stem, resolution suffix and square
dimensions. The height map carries no physical depth scale. The mesh cooker
leaves parallax off. DVE's current voxel surface mesher binds color, normal
and ORM for live Vulkan rendering. Height remains available in the voxel asset.
For a quick visual check use a 512-pixel tile. Four 512-pixel materials
occupy about 32 MiB in the editor's hex-encoded library format.
