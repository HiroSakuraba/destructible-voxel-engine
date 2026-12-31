# Metal crystals

Three specimens in the crystal library, after photographs:

| name | preset | what it is |
| --- | --- | --- |
| `bismuth` | `rainbow-bismuth` | grown layer by layer: thin L-shaped blades step down into a pit, small crystals on the rims turn, lean and wind up into hooks; the film follows the age, so late rims are silver and gold, old pits violet, blue and green |
| `gallium` | `silver-gallium` | mirror-bright blocks with cut corners, sunken terraces, small pits and necks of frozen melt |
| `aura_quartz` | `titanium-aura-quartz` | quartz points on a mound under a titanium film |

```
dve_render_specimens crystal_specimen.spv out 1080 96 bismuth gallium aura_quartz
dve_player examples/vegetation_starter --preset rainbow-bismuth
```

Like every `crystal:NAME`, each one has a film picture and a game picture, polygons and voxels, and the crystal dials
(`seed` among them). Gallium and quartz are designed; bismuth is grown by rules, though not from the physics of heat as the snow crystals of `SNOWFLAKES.md` are.

**Colour.** The path tracer works the film out for every ray, so colours move with the viewing angle. Voxels and polygons
carry the colour seen head on (`film_look` in the material), so in the player they are fixed and much flatter than the
film picture.

## Streaks along the blades

`film_streak` in a material adds streaks of other film thickness along a crystal's x axis: their strength in nm, how many per unit along and across, and nm from the middle to its +z side (lip to groove). Neighbouring blades carry the same streaks, moved a little. Film picture, game picture and voxels work them out for every point; for the player the faces near the eye are cut finely enough for their corners to carry them (about 980,000 triangles, 3 s to prepare).

## How the bismuth grows

`bismuth_growth.hpp` lays down thin blades, one layer after another (about 2,200 blades, 0.03 s). Every layer starts at the crystal's corner with two blades at right angles, an L, and a third down the outside. The next L starts a little further out and higher, which leaves a stepped pit. Blades stop at uneven lengths and wherever another crystal's metal is in the way. Each layer is a copy of the one before, moved, shifted and changed a little: unevenness, lean and the ends of the blades are handed on, and now and then the pattern jumps (`follow`, `shift`). Each layer turns and tilts by a little. Young crystals start on fresh rims, turned by quarters and leaning; their blades go round three sides, stop early on the last one and curl in tightly (`hooks` is the share that does).

No blade stops straight: every free end turns in once more, so it is an L too, also where another crystal blocks it. A small crystal without room for its next, wider layer keeps its outline and only climbs; when it cannot even do that, its last layers become its pale rim.

The rule behind it, copy the last layer, move it, change it a little, is in `layer_memory.hpp`. Cliffs, bedded cave walls and flaking bark use it too (`follow`, `bark_follow` in `VEGETATION.md`).

`BismuthDials` holds the numbers: tread and rise of a step, how uneven they are, share of wide plates, raggedness, turn, tilt, lean, how many young crystals and how many of them hook. They were chosen by comparing with photographs, not measured on real melts. Another `seed` is another crystal.
