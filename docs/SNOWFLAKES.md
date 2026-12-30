# Snowflakes

The `Snowflake` node grows one snow crystal from a tiny seed by one of two models (see below): for needles and columns the phase-field model of Demange and others (2017,
arXiv:1611.03394): water vapour diffuses to the crystal and freezes onto it, faster along some directions than others.
The same dials always give the same crystal. Files to open in the editor: `snowflake.graph`,
`snowflake_kinds.graph` (the classic kinds) and `snowflake_photos.graph` (set up after photographs).

## Dials

| Dial | What it does |
| --- | --- |
| `humidity` | spare vapour. Low: plain plates. High: branching arms |
| `temperature` | about -15 C grows plates and stars, -6 C needles and columns |
| `growth` | how far it has grown from the seed |
| `imperfections` | uneven air, so that the six arms differ |
| `flutter` | changes in the air that all arms meet alike: side branches |
| `facets` | how strongly it keeps flat faces and straight arms |
| `change_at`, `later_temperature`, `later_humidity` | the weather changes part way down |
| `lean` | one face of a falling crystal meets less vapour than the other |
| `thickness`, `ridges` | a plate's thickness; ribs down the arms and terraces |
| `second`, `turn` | a second plate on a short stem; `turn=30` gives twelve arms |
| `rime` | frozen cloud droplets |
| `backdrop` | the colour behind the film picture; black gives a dark-field picture |
| `gem`, `fire` | the gem shot and how far it splits light into colours |
| `detail` | cells across the growth grid |

## Pictures

* **Film look**: a path-traced macro photograph of clear ice (`shaders/cryo/snowflake_picture.hlsl`). It needs a
  graphics card.
* **Gem shot** (`gem=1`, see `snowflake_gems.graph`): the crystal above velvet with coloured lamps. The lamp's light is
  traced through the ice first, so the velvet shows real caustics.
* **Draft and game looks, voxels, exports**: the crystal as an ordinary solid, like every other node.

## Films of the growth

`dve_snowflake_timelapse <folder> --frames 120 --size 1080 gem=1 humidity=1 flutter=1` draws the crystal at even steps of
size during one growth run, with the frame held still. Turn the frames into a video with ffmpeg.

## Presets

`snow:plate`, `snow:star`, `snow:dendrite`, `snow:fern`, `snow:needle` and `snow:column` are makers like `stone:` or `gem:`, with
the dials of the node beside the name. Twelve named presets (`snow-dendrite`, `snow-twelve-arms`, ...) stand in
`assets/vegetation/presets/snowflakes.presets`. In a scene they are solid polygons or voxels with smooth ice colours; the clear,
path-traced look is that of the specimen renderer and the time-lapse recorder.

## Two growth models

| crystals | model | where it runs |
| --- | --- | --- |
| flat: plates, stars, dendrites, ferns | Gravner and Griffeath, *Modeling snow crystal growth II* (2008): vapour, a wet skin and ice on a honeycomb lattice | processor, seconds |
| needles, columns, capped columns | phase field, Demange and others (2017) | graphics card or processor |

The phase field could not make thin arms at a grid of this size; the planar model does, with side branches, plates on the tips
and ridges. Its thickness is the ice that froze in each place. `humidity` picks a recipe, from dry (plain plate) through
sectored plate, arms with plate ends, broad branches and dendrite to fern. A change of weather (`change_at`, `later_humidity`)
puts plates on the tips of a branched crystal. These crystals are very touchy, so `imperfections` leaves the six arms alike
up to 0.2 and roughens them above it.

## The grid

Each layer is grown on a honeycomb lattice, so every cell has six neighbours 60 degrees apart and no arm is favoured.
A square grid grew the two arms along its rows 16% longer than the other four. The result is resampled to square cells.

## Cost

Growth runs on the graphics card when there is one, on the processor otherwise. On an Intel Arc B580 a crystal at the
default `detail=320` takes from a few seconds (plates) to about a minute (much branching), and `detail=400` can take
two. The processor is many times slower.

## What is grown and what is shaped

The outline, the branches and the columns come from the growth model, through the whole thickness. The grid is too
coarse to grow the finest surface relief, so `thickness`, `ridges`, `second` and `rime` shape the grown crystal
afterwards: terraces follow the outlines the crystal had while it grew.

Real arms can be much thinner than these, with flat hexagons at the tips; the model at this resolution gives broader
arms.

For flat crystals the ridges down the arms come out of the growth itself, so `ridges` only adds gentle terraces to them.

