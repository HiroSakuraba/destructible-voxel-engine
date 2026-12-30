# Presets: ready-made things with a name

A preset is a finished set of dials with a plain name: `mossy-river-stone`, `amethyst-geode`, `lava-tube-with-fallen-roof`.
The list lies in `assets/vegetation/presets`, one text file for each group:

crystals, gems, minerals, opals, stones, slabs, cliffs, quarries, ores-and-metals, caves, soils, layered-earth, roots, bark-and-wood, burls, mushrooms, moss-and-lichen, grasses, leaves, trees, flowers, shrubs-and-climbers, fruit-and-crops, fruit, vegetables, nuts, vessels, picture-glass, fruit-trees, desert-plants, sea-life, snowflakes, plants-and-flowers (the older library plants)

## Use one

| I want to | Write |
| --- | --- |
| find one | `dve_grow_plant --presets purple geode` |
| see it | `dve_player examples/vegetation_starter --renderer vulkan --preset amethyst-geode` |
| see it built of voxels | the same with `--preset-voxels` |
| see it in film quality | the same with `--vegetation-quality film` |
| put it in a scene | `place preset:amethyst-geode x=0 z=0` in a `.veg` file |
| scatter it | `plant preset:red-poppies` below a `layer` line |
| change it | add dials behind it: `place preset:amethyst-geode x=0 z=0 size=0.6 quartz=citrine` |
| get another one of the same kind | add `seed=2`, `seed=3` ... |
| start a scene from it | `dve_grow_plant --preset amethyst-geode --out geode.veg` |
| save it as polygons | `dve_grow_plant --preset amethyst-geode --out geode.dmesh` |
| save it as voxels | `dve_grow_plant --preset amethyst-geode --out geode.dvox` |

What you write beside the name wins over what the preset says. The dials of every maker are listed in `VEGETATION.md`.
Saved files hold the rock of a crystal specimen but not its clear crystals: those are drawn by the player.

## For programs and AI models

- `dve_grow_plant --presets --json` prints every preset with its name, group, description, tags, species, settings, a fitting voxel
  size and a line ready for a `.veg` file. Add words to narrow it: every word must match, best match first; if none has them all, those
  that match some are shown.
- A wrong name is answered with the names nearest to it, a wrong dial or value with what is allowed.
- `dve_grow_plant --list --json` prints the bare species, more than 2400 of them, that presets are made from.
- In C++: `find_presets("purple geode")`, `plant_preset("amethyst-geode")`, `preset_scene(...)`, or `PlantSpec{.species = "preset:amethyst-geode"}`.
- To check a picture without a window: `dve_player examples/vegetation_starter --headless --renderer vulkan --size 640x480 --frames 4 --still
  --preset amethyst-geode --screenshot geode.png`.

## Write your own

Put a file that ends in `.presets` into the folder above, or into any folder that is given with `--preset-folder DIR`
(`add_preset_folder()` in C++):

    DVE_PRESETS 1

    preset blue-moon-stone
    about A smooth blue stone with white veins
    tags fantasy blue moon
    make stone:slate finish=polished vein=quartz veins=0.7 rock_color=#3b5a9a
    voxel 0.008

- `preset`: small letters, digits and `-`.
- `about`: one sentence; it is searched too.
- `tags`: more words that people may look for.
- `make`: a species and its dials, as on a `place` line.
- `voxel`: a size of voxels, in metres, that suits it.
- Optional, to show it well: `field`, `light`, `ground`, `wind` and `view` lines as in a `.veg` file, and `place`, `layer` and `plant` for
  what stands around it. Without them the player picks a light, a
  ground and a camera that fits. `view NAME fit=0.85 from=20 above=15 fov=35` steps back until everything placed fills 85 % of the picture;
  `from` goes round it, `above` looks down on it, both in degrees.
