# Polished scratches

In the desktop editor, open **Tools → Materials → Polished Scratches**.
Choose a finish and seed, then click **Generate**. The preview uses polished
steel with a 16 cm tile. Adjust normal strength for the depth of the glints,
tile size for the scale of the marks and roughness for the reflection spread.
The roughness control multiplies the baked roughness map.

**Apply Copy** assigns the finish to selected objects, polygon faces or
voxels. **Apply to Slot** replaces a shared slot. Save the scene to keep the
maps. The scratch finish uses the same object-space triplanar bindings as
MapSynth. Use a plain slot for the initial application.

```powershell
dve_cook_scratches --style 0 --seed 7 --size 1024 --tile-m 0.16 --output polished.dvematerials
dve_cook_scratches --style 1 --input steel.dmesh --slot 0 --output brushed.dmesh
```

Styles 0 through 3 are polishing swirls, brushed steel, cross scratches and
heavy scuffs. **Tools → Materials → Clearcoat Scratches** adds four automotive
finishes. Styles 4 through 7 are clearcoat swirls, wash marks, buffing haze and
metallic flake. They use a 32 cm tile with a dark paint base and a clear coat.
Their mesh path replaces the plain slot's finish with the selected paint.
The cooker accepts 512, 1024 or 2048 pixels. The steel mesh path uses
the original slot's color, metallic and roughness settings and refuses slots
with existing main texture bindings. The library path creates a polished
steel material.

The generator wraps tapered strokes at the tile boundaries. Opposing groove
slopes drive the normal map. Local wear increases roughness, while the base
color stays intact. DVE samples the resulting maps using its existing material
pipeline. The surface has no additional geometry. The finest scratches fade
with distance as the mip levels filter the normal map.
