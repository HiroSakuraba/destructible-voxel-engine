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

In the native editor, select a diffuse PNG in Assets and invoke
**Materials → Import MapSynth Material**. Apply the resulting draft to a
voxel selection. For polygon targets use the mesh cooker. Custom presets
use the current draft's texture tile size.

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
