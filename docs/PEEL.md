# Peel materials

In Peel, enable Relief for the selected patch and export its textures. DVE
accepts the color PNG with four siblings, or the single-material ZIP. Leave
all five files together. A multiple-material ZIP can be imported by specifying
the color filename without its extension with `--set`.

In the editor, select the color PNG or ZIP under Assets and use **Tools →
Materials → Import Peel Material**. Alternatively open the set directly with
`dve_desktop_editor --peel wall.zip`. Set the tile width in metres. Use **Flip
normal green** to compare tangent conventions. Apply Copy assigns selected
objects or faces. Apply to Slot replaces the indicated shared material.
Save the scene to retain the embedded maps.

```powershell
dve_cook_mapsynth --peel wall.zip --tile-m 2 --output wall.dvematerials
dve_cook_mapsynth --peel wall.png --tile-m 2 --input gate.dmesh --slot 0 --uv0 --output gate-wall.dmesh
dve_cook_mesh wall.glb --peel --output wall.dmesh
```

The loose map cooker uses object-space triplanar mapping unless `--uv0` is
specified for a mesh with existing UVs. Peel imports invert green to match
the slope under directional lighting. Use `--keep-green` for a loose set
already converted to DVE convention. The ZIP reader accepts flat PNG exports with local
sizes and CRCs, stored or deflated. It does not extract files to disk.

| Peel output | DVE channel |
| --- | --- |
| `wall.png` | sRGB color |
| `wall_normal.png` | tangent-space normal |
| `wall_ao.png` | linear ORM red |
| `wall_roughness.png` | linear ORM green, blue fixed to zero |
| `wall_height.png` | normalized height, no assumed physical displacement |

For GLB, the occlusion and metallic/roughness entries must reference the
same packed texture and UV set. DMESH 1.11 stores the occlusion strength on
the binding. Without this binding, red in a metallic/roughness map has no
effect. The main CPU raster and Vulkan IBL paths apply it to indirect light.
Standalone glTF occlusion textures with independent sampling issue a warning.

Peel's height inference can turn a painted shadow into a groove. Check
directional lighting and the patch against the original photo before approving
it for a shared library. Prefer separate tiles to a single atlas for distant
mips. A base-level gutter alone cannot guarantee isolation at every mip.
