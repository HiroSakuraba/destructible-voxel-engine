# Glass that throws a picture

A clear disc or pane that looks plain, until the sun goes through it: then a picture lies in its shadow. The light is not painted
on. The lower face of the glass is ground into shallow hills, a fraction of a millimetre high, and each of them sends its light to
the place in the picture that needs it. Any picture works.

![A clear disc throws a moonlit lake onto a table](images/caustic-glass.jpg)

This is a tool of its own. It has nothing to do with scratches or wear (docs/SURFACE_WEAR.md).

## In a scene

    light sky=cave azimuth=20 height=42 sun=1.6 shadow_distance=1.6
    place glass:picture-disc x=0 z=0 picture=my-photo.png

`glass:picture-disc` is round and `glass:picture-pane` is square. Both stand on a brass rod; `stand=no` leaves the rod out. The
middle of the picture lies at the spot where the glass is placed. The glass is made for the light of its scene, so a scene with a
sun needs no more settings.

`picture=` is a .png, .ppm or .pgm: a path, a file beside the scene, or a name from `assets/vegetation/pictures`
(`moonlit-lake`, `snow-crystal`). White places get the light. For a .jpg, use the editor or `dve_cook_caustic`.

| Dial | Meaning | Default |
| --- | --- | --- |
| `size` | width of the glass, metres | 0.16 |
| `picture_size` | width of the picture | as the glass |
| `distance` | from the glass to the middle of the picture | 0.20 |
| `thick` | the glass at its thinnest place | 0.005 |
| `tilt` | degrees between the sun and the flat face | 20 |
| `sun_height`, `sun_azimuth` | the light it is made for | the light of the scene |
| `turn` | turns the picture on the table, degrees | 0 |
| `contrast` | exponent on the picture | 1 |
| `darkest` | light that black places keep; less needs steeper hills | 0.02 |
| `rim` | light along the edge of the picture at least, which keeps the edge clean; 0 for none | 0.1 |
| `negative=yes` | dark places get the light | no |
| `cells` | hills across the glass, 64 to 2048 | 256 game, 512 film |
| `fire` | colour at the edges of the picture, 0 for none | 0.35 |
| `color` | of the glass | faint green |
| `lens` | a .dveglass file made before; it brings its own sizes | |

Game and film quality differ in the number of hills. `gem_voxels=METRES` builds the glass out of voxels; the light still goes
through the exact shape. `studio:table` is a wooden table top, and `studio:window` a wall with a window for slanted light.

The scene to start from is `examples/vegetation_starter/scenes/caustic_glass.veg`.

## In the editor

Choose a picture in Assets, then **Tools > Picture Glass > Make Glass from Picture**. Type what is wanted, for example
`disc 12 distance 20 tilt 20 sun 42` (centimetres and degrees), and press Enter. `detail 512` sets how finely
the glass is cut, from 64 (quick) to 2048. The new folder `Picture Glass` in the project holds

* a `.dmesh`, which is also placed in the scene as an ordinary mesh with a glass material,
* a `.dveglass` for `lens=`,
* an `.stl` in millimetres, to be cut or printed,
* a preview `.png` of what the glass throws.

## On the command line

    dve_cook_caustic photo.jpg lake.dveglass lake.stl preview.png --size 0.12 --distance 0.2

`--flat` is for a real piece: the light straight above, glass and table level. `--help` lists the rest. The preview follows ten
thousands of rays through the finished shape, and does not reuse the numbers of the solver.

## How it is made

`make_caustic_lens` (dve/caustic_lens.hpp) looks for the cheapest way to move even light into the light of the picture. That way
never crosses itself, so the glass has no folds or steps. The shape then follows from the law of refraction. A few rounds measure
where the light really lands and correct it, which matters most for light from the side. The solver is our own code and needs no library.

## Limits

* Black never gets quite black, because all light that enters the glass lands somewhere.
* Fine lines need more `cells` and a smaller `distance`. The sun is half a degree wide, which blurs a picture by about one
  hundredth of the distance.
* The picture is sharp at the distance and in the light the glass was made for. Moved elsewhere it stretches and blurs, as glass does.
* In the engine, the picture appears for the maker `glass:` in the sun of the scene. A `.dmesh` looks like glass, but does not throw
  the picture, and neither does a lamp.
