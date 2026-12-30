# Solid node graphs

A `.graph` file describes a solid thing as a small network of nodes: a block of granite, a worn
wall, a mineral specimen, or a whole piece of ground with beds, folds, faults and intrusions. It
works like a texture graph, but each wire carries a solid, with its shape and the rock at every
point inside. One graph gives **voxels and polygons** that lie in the same place, so a crater shows
the right rock inside.

```
age    = Dial value=0.55 low=0 high=1
lime   = Rock kind=limestone
block  = Block rock=@lime size=1,0.6,0.5 round=0.02
worn   = Roughen in=@block height=0.004+0.022*$age size=0.16
```

`@name` is a wire, `$name` is a dial. Numbers may be formulas. `group Name … end` makes a new node
type out of others. The examples are in `assets/solid_graphs/`.

## The editor

Run `start-solid-graph-editor.cmd`. It starts `dve_solid_graph_editor assets/solid_graphs`, which serves the editor to this computer only, at
<http://127.0.0.1:8765/>. It shows a draft, game or film look as polygons or voxels, exports texture
maps and 3D models, and **Export > Open in DVE** makes a small project and starts `dve_player` with
the polygon version on the left and the voxel version on the right. The game and film looks need a
graphics card with Vulkan and the shaders in the `render` folder next to the program.

## In a scene

An object's `file` may be a `.graph`. It is made while the scene loads. Everything in the `graph`
block is optional:

```json
{"file": "wall.graph", "extensions": {"version": 1, "geometry": "polygon",
  "graph": {"node": "wall", "cellMeters": 0.02, "scale": 1, "colorDetail": 1, "dials": {"age": 0.8}}}}
```

| Setting | Meaning |
|---|---|
| `geometry` | `voxel` (default) or `polygon` |
| `node` | which node to use; the last one in the file if left out |
| `cellMeters` | voxel edge or polygon cell; what the node suggests if left out |
| `scale` | enlarges the whole solid |
| `colorDetail` | polygons only, 0 to 3: splits triangles for sharper rock patterns, four times as many each step |
| `dials` | new values for Dial nodes |

Several objects may use the same graph with different settings. A scene takes a graph through the
game loader (`load_scene_into_game_world`, used by `dve_player`); the older `RuntimeSceneWorld`
does not.

## In a script

```lua
world.spawn_asset("scenes/wall.graph?as=polygon&node=wall&cell=0.02&dial.age=0.8", 0, 1, 0, false)
```

The settings after `?` are `as`, `node`, `cell`, `scale`, `detail` and `dial.<name>`. The game waits
while the solid is made.

## Making files beforehand

Large solids take seconds. Make them once and use the `.dvox` or `.dmesh` like any other asset:

```
dve_cook_solid_graph wall.graph --voxels wall.dvox --polygons wall.dmesh --node wall --cell 0.02 --dial age=0.8
dve_cook_solid_graph wall.graph --project my_wall --node wall     a project for dve_player
dve_cook_solid_graph wall.graph --list                            nodes and dials
```

## What DVE gets from the rocks

- **Color:** voxels get up to 255 materials, never mixing two rocks. Polygons keep a color on every
  vertex and one material per rock and step of roughness.
- **Weight and strength:** each rock sets density. Hardness, brittleness, ductile strength and tensile
  strength set `structuralStrength` and `fractureResistance` (1 = an everyday stone).
- **Mineral specimens:** used on their own as polygons, crystals keep their exact flat faces, and
  tarnish becomes iridescence. Joined with other nodes, they follow the cell size.
- **Saves** store the graph's path and settings and only the voxels that changed. Loading makes the
  solid again. A changed graph file is reported like any other changed asset.

## Snowflakes

The `Snowflake` node grows snow crystals; see [SNOWFLAKES.md](SNOWFLAKES.md).

## Clear crystals

`dve_player --renderer vulkan` draws clear minerals such as topaz, fluorite, calcite and aquamarine
see-through, as polygons and as voxels. Light bends at the faces, takes on the crystal's color, and
shows cracks and trapped bubbles, needles and specks, and whatever stands behind. Broken voxel
crystals stay see-through.

Set the flaws on a Mineral node, in the editor or in the file:

```
gem = Mineral specimen=topaz scratches=0.4 fractures=0.5 divots=0.3 inclusions=0.6 inclusion_type=2 flaw_size=1.5
```

`inclusion_type` is 0 for a mix, 1 bubbles, 2 needles, 3 specks; `inclusion_color=r,g,b` colors the
needles and specks. `translucence` runs from -1 (milky) to 1 (clear).

The first time a clear crystal appears on a computer, the graphics driver needs several seconds to
prepare its shader. The game keeps running and shows the crystals as solid color until then. The
driver keeps the result, so later runs start at once.

## Limits

- The CPU renderer, and crystals saved as `.dvox` or `.dmesh`, show clear crystals as solid color.
- Clear crystals throw an ordinary dark shadow on things around them.
- At most 64 million voxel cells or 16 million polygon cells. A finer setting fails with a message
  that names a size that fits.
