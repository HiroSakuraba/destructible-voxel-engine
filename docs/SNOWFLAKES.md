# Snowflakes

The `Snowflake` node grows one snow crystal from a tiny seed by the phase-field model of Demange and others (2017,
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
| `detail` | cells across the growth grid |

## Pictures

* **Film look**: a path-traced macro photograph of clear ice (`shaders/cryo/snowflake_picture.hlsl`). It needs a
  graphics card.
* **Draft and game looks, voxels, exports**: the crystal as an ordinary solid, like every other node.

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
