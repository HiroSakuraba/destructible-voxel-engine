# Wear and layered paint

Scratches, haze, chips, scrapes, fingerprints, brushed grain, tarnish, moulded
trim, metal flakes under a clear coat and wax on top of it are one group of
dials on every material: `VoxelMaterialDefinition::wear`
(`include/dve/surface_wear.hpp`). They work on polygons and voxels, bare metal,
plastic and clear coat.

![Flake paint under a clear coat: waxed blue, swirled silver, candy red, bass boat](images/flake-paint.jpg)

Nothing is baked. The live shader, the CPU renderers and the ray tracer read one
text, `shaders/common/paint_wear.hlsli`, and work the marks out at the point
they look at. So there is no tile that repeats and no blur close by. Far away,
marks thinner than a pixel become the haze and the rings of light that they make
together.

## The layers

From the bottom up: the material's own colour, metal flakes (`flakes`,
`flakeSize`, `flakeTilt`, `flakeHue`), the clear coat, the marks in the coat, and
wax. Wax fills the fine marks and makes the coat glossier. It does not fill
`deep` scratches, chips or gouges. Without a clear coat the marks lie in the
material itself.

Lengths are metres on the object. The marks lie in the plane that the surface
faces most, as with object-space textures; where a curve turns from one to the
next they cross over.

## In the editor

Material presets (**Tools > Materials**) hold all named looks in the families
*Scratches*, *Worn metal*, *Worn plastic* and *Car paint*. Pick one, turn the
dials, **Apply Copy**. For wear on another material turn **Advanced** on: the
dials come after the others.

## On the command line

```powershell
dve_render_finishes pictures --look all --sheet 10
dve_render_finishes pictures --look flake-blue-waxed --shape form
dve_render_finishes pictures --look flake-blue-waxed --shape form --voxels 0.002
dve_cook_scratches --look door-scraped --output door.dvematerials
dve_cook_scratches --look swirls --keep 1 --input car.dmesh --slot 0 --output worn-car.dmesh
```

`--set "wax=.8 flakes=.5"` turns single dials. `--help` lists the looks.

## In code

```cpp
VoxelMaterialDefinition paint = make_surface_wear_material(*find_surface_wear_look("flake-blue-waxed"));
paint.wear.amount = 0.3F;
```

`.dmesh`, `.dvox`, material libraries and saved games keep the dials. A material
without wear keeps the bytes and the hash it had.

## Limits

- The marks change the light, not the outline.
- A clear coat over subsurface scattering is not possible, so no worn wax or
  skin with a coat.
- Plants, crystals and glass have shaders of their own that do not show wear.
