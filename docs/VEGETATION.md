# Vegetation, bark, rocks and ground

Everything here is grown from a name, a seed and dials. It is drawn by `dve_player --vegetation FILE.veg` and can be
exported as polygons (`.dmesh`) or voxels (`.dvox`):

    dve_player examples/vegetation_starter --renderer vulkan --vegetation examples/vegetation_starter/creek.veg
    dve_grow_plant --species stone:shale --out shale.dvox --voxel 0.01 finish=cracked
    dve_grow_plant --list stone:

The quickest way in is a preset: several hundred finished things with plain names, such as `preset:mossy-river-stone`. See `PRESETS.md`.

## Two presets

`quality=game` keeps triangle counts and maps small and has four levels of detail. `quality=film` is for stills:
2048-texel maps, real geometry for relief and much more of it. `--vegetation-quality` overrides the file.

## Polygons or voxels

Every maker gives both. `voxels=0.02` on the `field` line turns the whole scene into 2 cm voxels; on a `plant` or
`place` line it does so for that one alone, and `voxels=0` keeps it as polygons. Voxel rocks have their minerals and veins
inside; voxel trunks have inner bark, sapwood and heartwood.

## The .veg format

One thing per line, `key=value` options, `#` starts a comment. The first line is `DVE_VEGETATION 1`.

| Line | Options |
| --- | --- |
| `field` | seed, size, spacing, quality, voxels, detail, most, leaf_light, wetness, rain, season |
| `wind` | speed, gust, direction |
| `light` | sky=physical\|scene\|studio\|jewel\|lightbox\|cave, azimuth, height, exposure, sun, haze, haze_color, fog, fog_falloff, fog_base, fog_forward, mist, mist_color, and the dials of "Kinds of light", "Shadows", "Black light" and "Other eyes" below |
| `ground` | soil, hills, hill_size, bumps, tile, clearing, shade, cover, red, green, blue; `ground none` for none |
| `valley` | a flat floor along z between rising sides: x, width, slope (metres until the side is up), rise, floor, bend, wave, bumps (share of the hills left on the floor) |
| `river` | winds along z, with its water: x, width, depth, bank, level (height of the water), bend, wave, shallow, deep (colours) |
| `mesa` | a table mountain: x, z, radius, height, edge (metres its wall takes), rough. A wide edge makes a gentle rise. Walls are bare rock in beds |
| `waterfall` | water pouring off a rise: x, z (where it starts, on the top), toward (compass angle it runs, 0 is +z, 90 is +x), width, voxels (cubes this wide; 0, the usual, for smooth sheets). It finds the lip, falls down the face and throws up foam where it lands. The water flows: falls and rivers use materials whose pictures slide (`PolygonMaterialBinding::flow`) |
| `layer NAME` | density, spacing, footprint, scale=a..b, slope, height, tilt, align, sink, clumps, clump_radius, clump_spacing, patches, patch_size, avoid=layer:metres |
| `plant SPECIES` | belongs to the layer above: weight, variants, seed, height, distance, most, shadow, voxels, and the maker's dials |
| `place SPECIES` | one copy: x, z, turn, lift (metres up), lean, scale, and all of the above |
| `view NAME` | x, z, eye, to_x, to_z, to_eye, fov, and light options; or `fit`, `from`, `above`, `fov`: a camera that finds its own place (`PRESETS.md`) |

Soils: pebbles, gravel, sand, dirt, mud (made here); loam, litter and others from treegen.

## A budget of triangles

`most=400` on the `field` line, or on a `plant` line for that plant alone, aims at about 400 thousand triangles close by and a third of
the one before for each of its further versions. Handfuls of leaves and petals stay or go together, and those that stay grow so that the
crown covers as much; of the wood the thinnest twigs go. A cherry in full bloom has 15 million triangles close by without it, and four
hundred thousand far away. Without `most` plants stay as they grow. Things built of voxels are left alone.

## Grown plants on disk

Growing takes seconds to a minute a plant. Landscapes that a script asks for (`world.set_land`) keep what they grow in `plants` of the
save folder and read it the next time; a game can bring them along in `plants/grown` of its content, which is looked into first. With
`--vegetation` this happens when `--plant-store FOLDER` is given. The name of a file holds the recipe and a number for the generators'
source, so a changed plant or generator grows anew; old files can be deleted at any time. What a game brings itself (its own preset folders, plant pack or pictures) is not in that number, so a changed one of those needs the old files deleted. Plants with clear crystals, caves and things
built of voxels are always grown.

## Rocks: `stone:NAME`

granite, white-granite, red-granite, amazonite-granite, pegmatite, diorite, gabbro, syenite, anorthosite, peridotite, basalt, scoria, pumice, andesite, rhyolite, porphyry, blue-tuff, obsidian, snowflake-obsidian, sandstone, red-sandstone, limestone, shale, chert, flint, jasper, conglomerate, breccia, dolomite, gypsum, gneiss, pink-gneiss, schist, slate, marble, quartzite, serpentinite, soapstone, hematite, limonite, bauxite, agate, rhodochrosite, malachite, azurite, jade, rose-quartz, bornite, tuff, chalk, coal, hornfels, amphibolite, epidote, sulphur, onyx, sunstone, copper-ore, meteorite, river, mudstone, red-mudstone, claystone, ironstone, bentonite, silcrete, dacite, perlite, thunderegg, opalized-wood

A rock is a solid: grains, bands, veins and gas bubbles fill space, and its surface is a cut through them.

- `finish=river|chipped|cracked|crumbly|fresh|polished` sets the wear in one word. The numbers behind it: `wear`, `chips`,
  `cracks`, `crumble`, `polish` (0..1), `crumbs` (loose pieces around it).
- Veins: `vein=quartz|calcite|iron|gold|copper|malachite|serpentine|selenite|amethyst|opal|pyrite|none`, `veins` 0..1,
  `vein_width`, `vein_color`.
- Minerals: `mineral_size`, `mineral_relief`, `band_strength`, `band_spacing`, `band_fold`, `holes`, `soak` (light that spreads
  below the surface), `stain`, `stain_color`, `rock_light`, `rock_color`, `rock_dark`.
- Only some rocks have these, but any can be given them: `rings` 0 to 1 with `ring_spacing` and `ring_color` (iron that crept in from the joints), `clods` (clay that swelled and shrank, knobs), `pearls` (the onion
  cracks of perlite).
- Shape: `radius`, `length`, `flat`, `lumps`, `sunk`.
- `moss=`, `lichen=` and `fungus=` grow on it, with their own dials.

Clear crystals (quartz points, amethyst, citrine) are made by the crystal maker, not here.

## Granite and quartz: `slab:NAME`, `stone:NAME`, `cliff:... granite=NAME`

One stone, solid all the way through, that slabs, boulders, cliffs and caves are cut from. Patterned stones:

blue-river, blue-cloud, folded-grey, brown-speckle, smoky-pool, layered-grey, storm-grey, red-ember, gold-river, white-rust, rust-vein, giant-feldspar, green-cells, painted-folds, blue-vein-white, cracked-white, taupe-folds, white-fleck, black-vein-white, copper-flake

Common ones:

granite, white-granite, red-granite, amazonite-granite, pegmatite, gneiss, pink-gneiss, quartzite, milky-quartz, smoky-quartz, rose-quartz

- `slab:NAME` stands on two beams and leans a little. `width`, `tall`, `thick` in metres, `lean` in degrees, `beams=0`, `corner` (how far a corner
  broke off), `finish=polished|honed|leathered|flamed|split`, `edges=rough|sawn|polished`, `shine`. A thick one is a block: `thick=0.4 finish=split`.
- `stone:NAME` is a boulder of it, with every dial of `stone:`.
- `cliff:ANY granite=NAME` gives a rock face that stone; its own dials follow as `granite_fold`, `granite_vein_size` ... `granite=plain` goes
  back to the plain rock. In a cave: `rock=granite rock_granite=NAME rock_granite_fold=1`.

Dials of the stone, the same everywhere:

- Pattern: `pattern_size` (all of it), `angle` (degrees the layers rise), `fold`, `swirl`, `crumple`, `band_lines` (dark films of mica).
- Crystals: `grain` (size, 1 is normal), `clumps` (0 evenly mixed, 1 in patches), `garnets`, `needles` (black tourmaline and hornblende),
  `blades` (giant feldspars), `runes` (quartz that grew through them like writing).
- Other rocks in it: `second`, `third` (their share, 0..1).
- Veins and cracks: `vein_amount`, `vein_size`, `crackle` (healed hair cracks), `splinters` (crushed patches), `rust`.
- Colour: `light_color`, `dark_color`, `second_color`, `vein_color`, `rust_color`, `contrast`, `saturation`, `lightness`.

### Marble: `slab:NAME`, `stone:NAME`, `cliff:... marble=NAME`

lilac-marble, storm-breccia, violet-net, carrara, viola-breccia, green-violet-flow, viola-stretched, plum-storm, invisible-grey, golden-calacatta, black-marquina, forest-green, brown-emperador, red-coral

Marble goes wherever granite goes: `slab:`, `stone:`, `cliff:ANY marble=NAME marble_vein_size=2`, and in a cave `rock=granite
rock_marble=NAME`. All dials above work on it, and these are its own:

- Broken pieces: `broken` (how much of the stone was crushed), `piece_size`, `paste` (how wide the dark filling is), `squeeze` (how flat the
  pieces were pressed), `rounded`, `ragged`, `chips` (crumbs in the paste), `seams` (hair cracks in the calm parts), `hearts` (grey middles),
  `halo` (tinted rims).
- Veins: `vein_amount`, `vein_size`, `branches` (side veins), `haze` (colour that seeps out of them), `fine_cracks` (the straight nets).
- Colour: `mist` (clouds and specks), `mist_color`, `paste_color`, `paste_color2`, `piece_color`, `piece_color2`, `seam_color`, `heart_color`.

`quality=film` draws a slab with 4096 pixels across, `quality=game` with 2048; `map=` sets it by hand.

## Rock faces: `cliff:NAME`

flysch, turbidite, shale, slate, chevron, folded, strata, sandstone, limestone, undercut, schist, granite, columns, columns-tilted, columns-lying, columns-fan

A face is built from the blocks that the rock breaks into. Beds (or columns) and two sets of joints cut it up, folds and tilt
bend it, some blocks have fallen, and what is left hangs together with the ground. The face looks towards +z; turn it with
`turn=`. Defaults come from the name, and every one can be changed.

- Size in metres: `width`, `tall`.
- Beds: `dip` (-90..90 degrees), `dip_face` (90: the tilt is seen from the side, 0: it leans towards the viewer), `bed`,
  `follow` (0 to 0.95, usually 0.75: how much each bed takes after the one below in thickness, colour and how far it sticks out; 0: every bed on its own),
  `thin_bed` (thickness), `thin_share` (how much of the rock is thin shale), `fold` (height of the waves), `fold_length`,
  `fold_sharp` (0 round, 1 chevron), `fan` (columns or beds that spread).
- Joints: `blocks` (size, 1 is normal), `loose` (how unlike the blocks are), `skew` (degrees between joints and wall).
- Wear: `missing`, `ragged`, `lean`, `recess` (how far soft beds are eaten back), `edge` (rounding), `rough`, `rubble`.
- Colour: `rust`, `tarnish`, `streaks` with `white` and `algae` in them, `fresh`, `grit`, `rock_color`, `rock_color2`,
  `thin_color`, `rust_color`.
- `moss=` and `lichen=` grow on it.

### Great walls

big-wall, striped-wall, golden-wall, sheeted-face, ribs, headland, cracked-face, shattered-ridge, roofed-face

These are not built from blocks. They are one skin of rock, 5 to 60 metres wide, with real overhangs, and they look towards +z too.

| Name | What it is |
| --- | --- |
| `big-wall` | a pale wall where shells fell off in nested arches; black streaks, firs on its ledges and head |
| `striped-wall` | one clean face, striped black, white and orange by water |
| `golden-wall` | gold where it broke lately, grey where it is old, with pillars that stand off it |
| `sheeted-face` | grey sheets that lie on one another, round lips, small roofs, lichen, tufts of grass |
| `ribs` | pink fins and ribs, round and cracked across |
| `headland` | a high fluted cape with stone pines on its head |
| `cracked-face` | lumpy rock close by, thin cracks, broken corners |
| `shattered-ridge` | splinters that all lean one way, firs between them |
| `roofed-face` | red-grey, short lying cracks, small roofs, long corners |

Every dial works on every one of them, so they can be mixed: `cliff:ribs arches=3`, `cliff:big-wall sheets=0.5`.

- Size in metres: `width`, `tall`, `deep`. What is on the wall grows with it, but less. `detail` (0.2 to 3) makes the polygons finer.
- Shape: `lean` (metres back for each metre up), `round` (its sides), `slope` (of the ground behind its head), `ragged` (its head), `edge` (metres
  that the brow is rounded), `bays` (noses and bays of the whole wall), `foot` (how far it spreads at the bottom), `buttress`, `buttress_size`, `gullies`.
- What broke off: `corners`, `corner_size`; `arches` (how many), `arch_size`, `shells` (one inside another), `shell_thick`; `pillars` (how many),
  `pillar_size`; `scars`.
- Ribs, sheets and splinters: `ribs`, `rib_size`, `rib_tops` (how unlike their heights are), `joints`; `sheets`, `sheet_size`, `sheet_dip`, `waves`;
  `splinters`, `splinter_size`, `splinter_angle`.
- Cracks: `cracks` with `crack_size`, `net` (a net of them), `rough`.
- Colour, 0 to 1: `streaks` (black), `white`, `rust`, `gold` (where it broke lately, and where rain does not come), `grey` (old skin), `crust` (black
  lichen), `spots` (orange lichen), `soil` on ledges; `streak_size`; `streak_color`, `gold_color`, `rust_color`, `grey_color`, `spot_color`, `soil_color`.
- Plants: `plants` and `top_plants` say how many; `plant` and `top_plant` which, with their height in metres:
  `plant="Douglas Fir@2.4,grass:blue-fescue@0.3"`. Large ones need a ledge, small ones also take cracks.
- `granite=NAME` cuts the wall from any stone above. `moss=` and `lichen=` grow on it. Veins, pockets and ore are for the faces of blocks.

## Quarries: `quarry:NAME`

A pit or a wall that was cut, with its floor. The back wall is at -z and it is open towards +z. Example: `rocks/quarry.veg`.

| Name | What it is |
| --- | --- |
| `blue-marble-face` | blue-green marble in a near square grid, scratches, white runs |
| `slate-blue-pit` | a deep corner of blue marble, each course set back a little, dry grass on the ledges |
| `turquoise-marble-quarry` | broad white benches, turquoise water, a heap of rubble |
| `white-marble-pool` | white marble in steps of many depths, a niche, black runs, a still green pool |
| `old-granite-quarry` | sawn steps under old weathered rock and firs |
| `granite-pit` | granite on three sides, many shallow bays, mud and cut blocks |
| `drilled-granite-benches` | benches over 4 metres high with drill holes side by side |
| `snowy-granite-quarry` | dark granite, wavy lips, snow on every one |
| `banded-granite-wall` | a huge pale wall, runs bent into curved bands, a wet patch |
| `white-quartz-quarry` | broken white quartz with rust in its cracks |

- Stone: `granite=NAME` or `marble=NAME` as above, and `stone_color=#rrggbb` gives all of it another colour with its pattern left as it is.
- Size in metres: `width`, `deep`, `tall`, `back`, `left`, `right` (how thick the rock is on each side, 0 = open), `natural` (share of the height that
  is old rock). `detail` (0.2 to 3) makes the polygons finer.
- Cuts: `course`, `course_loose`, `block`, `block_loose`, `joined` (blocks that hang together), `shift` (cuts that do not line up), `setback` (metres each
  course steps back), `uneven`, `bays`, `bay_size`, `benches`, `bench`, `steps`, `pillars`, `niches`, `hollow` (faces that are hollow).
- Faces: `edge`, `chips`, `rough`, `drilled`, `broken` (shares; the rest is sawn), `cracks`, `crack_size`, `crack_angle`, `scratches`, `lips`, `joints`.
- Colour, 0 to 1: `streaks` (black), `brown_streaks`, `white`, `rust`, `wet`, `grey` (old skin), `tones` (how unlike the blocks are), `streak_size`, `streak_long`, `bend`.
- What lies on it: `soil`, `snow`, `dust`, `silt`, `bumps`, `blocks`, `heap`, `heap_size`; `water` (metres deep), `pool` (share of the floor), `murk`, `ripples`.
- Plants: `plants` with `plant`, `top_plants` with `top_plant`, written as for great walls. `moss=` and `lichen=` grow on it.

They are large: voxels of 0.1 to 0.15 are fine for a whole one, 0.05 for a small one.

### Veins, pockets and crystals in a face

`cliff:pegmatite` is granite with an open pocket of smoky quartz and feldspar. Any other face takes the same dials:

- `pocket` (metres across, 0 = none), `pocket_x`, `pocket_y`, `lining` (`feldspar`, or as in a geode `quartz` or `calcite`), `rind`.
- `vein_width`, `vein_dip` (a coarse vein), `quartz_veins`, `quartz_vein_width`.
- `crystals`, `crystal_size`, `feldspar`, `scattered` (clusters half buried in the outer face), `clay`, `crystal_stain`, `crystal_damage`.
- `quartz` (`smoky`, `morion`, `clear`, `milky`, `amethyst`, `citrine`, `rose`), `smoke`, `clarity`, `feldspar_color`.

### Ore veins in a face

`ore=NAME` puts a vein of any ore listed under `ore:NAME` below into any `cliff:NAME`: a band of pale stone and ore that swells and pinches,
threads that leave it, hollows lined with crystals, specks in the rock beside it and rust that runs down from it.

- Vein: `ore_width`, `ore_veins` (side by side), `ore_threads`, `ore_dip`, `ore_x`, `ore_y`, `ore_rich` (ore against pale stone), `ore_hollows`,
  `ore_relief`, `ore_scattered`, `ore_stain`, `ore_gangue_color`.
- Every dial of `ore:NAME` with `ore_` in front, such as `ore_size`, `ore_crystals`, `ore_polish`, `ore_rust`, `ore_metal_color`.

Example: `place cliff:columns x=0 z=0 ore=copper_in_basalt ore_dip=35 ore_width=0.3`.

Clear crystals are drawn see-through by the Vulkan player and let the sun through to the rock behind them. In voxel scenes they
are voxels too, finer than those of the rock.

## Cave formations: `cave:NAME`

| Name | What it is |
|---|---|
| `stalactites` | cones that swell out of the roof, single and in bundles, with thin drip tips |
| `straws` | crowds of thin straight tubes |
| `draperies` | folded banded sheets side by side; light comes through them |
| `stalagmites` | tiered posts, smooth domes, rough cones and candles |
| `column` | posts that have met what hung above them |
| `flowstone` | smooth wet domes over domes, each with a fringe of fine drips; with `wall=1` they climb the wall under ribbed curtains |
| `shelfstone` | flat plates on stems at an old water line, straws reaching down to them |
| `popcorn` | crowded knobs in patches over rock and posts |
| `salt` | white knobbly cones and strings |
| `gypsum` | white bodies whose ends branch into bushes of flat crystals |
| `clouds` | a roof packed with large smooth bulbs that grew under water and run into it, small ones between them |
| `fringe` | walls of ribs side by side that end in bunches of bulbs |
| `grapes` | a shallow pool over cracked silt, banks covered in glossy round grapes, candles, rafts |
| `bottlebrush` | a stalactite that hung into a lake: fat fingers on all that was below the old water line |
| `crust` | the white knobbly bed of a dried pool, with cave pearls |
| `silt` | a low wide cave that was flooded: silt over everything, a roof full of hollows |
| `bedrock` | bare walls of rock in layers over a dirt floor |
| `sandstone` | a low overhang: a worn floor with long curved joints, fans of fine ones and patches of pale lichen under an ochre wall |
| `scalloped` | ochre walls covered in small round lumps with dark creases (`scallops=2` gives cups cut by running water instead) |
| `chamber` | a room with all of the usual ones |

- Amounts: `straws`, `icicles`, `stalactites`, `draperies`, `stalagmites`, `columns`, `flowstone`, `popcorn`, `shelves`, `blades`, and `curtains` (0 to 40, ribbed flowstone down the wall; needs a room, `wall=1`). Any kind takes all of them.
- Grown under water: `clouds`, `fringe` (rows), `ridges` (banks in a pool or on the floor), `grapes`, `grape_size`, `coat` (0 to 1) and `coat_level` (the old
  water line, metres above the floor), `crust` (0 to 1), `pearls`, `rafts` (thin plates that float; they need a pool).
- Floor and rock: `silt` (0 to 1, how much of the floor it covers), `silt_color`, `cracks` (how much of it is cracked), `scallops` (-3 to 3; below 0 round lumps, above it small hollows in the
  rock), `scallop_size` (their width, 0.03 to 0.3 m), `joints` (0 to 1, long cracks worn round, with lichen between them), `pits` (large ones in the roof), `layers` (0 to 1, the rock in beds), `follow` (0 to 0.9, usually 0.6: how much each bed takes after the one below).
- Place: `width`, `tall`, `deep`, `hill` (rise of the floor), `rough`, `size`; `wall=1` puts a piece in a room that is open towards +z.
- Shape: `stretch` (how long things hang and stand), `thick`, `tiers`, `flutes`, `knobs`.
- Water: `pools` (how many; the chamber has 2, `grapes` and `bottlebrush` 1, others none), `pool_size`, `pool_depth`, `water_color` (what a metre of water leaves of white light), `murk`,
  `ripples`. The Vulkan player shows the ground bent through the water and mirrors what is in the picture. Pools need a floor: straws and other
  hanging kinds take them with `wall=1`. The ocean and other water of the engine are not involved.
- Drops: `drips` (0 to 1, how many of the tips let drops go; left out, a wet cave drips and a dry one does not), `drip_rate` (0.05 to 20, how fast they follow each
  other; at 1 a tip lets one go every 2 seconds to 2 minutes), `drop_size` (0.3 to 3; at 1 they are 5 mm wide) and `splash` (0 to 2, the droplets that fly up).
  See "Dripping water" below.
- Look: `wet`, `stain`, `white`, `glow` (light that enters and comes out beside), `calcite_color`, `calcite_color2`, `rust_color`, `rock_color`, `rock_color2`.

Light and air, on a `light` or `view` line of any field:

- `haze` (0 to 4, share of light lost in a metre) and `haze_color`: everything is under water; red goes first and far things sink into the colour.
- `fog` (density a metre) with `fog_falloff`, `fog_base` (metres) and `fog_forward` (-0.9 to 0.9): air that shows the sun's rays and the shadows in it.
- `mist` (density a metre) and `mist_color`: plain fog that hides what is far away.

`light sky=cave` is one warm lamp in the dark; `azimuth` and `height` say where it stands. Without `wall=1` the pieces come with a
patch of roof or floor, or both. Voxel caves keep the air in the room, and hollows between
lumps come out darker. Fingers and grapes are about 3 cm wide: they need `voxels=0.01`, which takes minutes for a large room. Example: `rocks/cave.veg`.

#### Dripping water

Drops grow at the tips of stalactites and straws and at the lowest places of draperies, draw out, let go and fall as fast as real ones do, with the drag of the air.
Where one lands on stone it throws up a crown of droplets; in a pool or a stream it makes rings. What stands on the floor grew under such drops: if no tip hangs over a
stalagmite, its drops come from the roof. Tips and landing places stay wet, darker and glossy, the more the faster they drip, and the water runs a little down the sides.
`wet` lays a film over all other stone. Thin wet ends glow when a light stands behind them.

Places are worked out when the cave grows, for polygons and for voxels alike (there the drops leave the lowest cube and land on the highest). They are drawn by the Vulkan
player within 24 m, whether it rains or not, and catch the light of the sky, the sun and the lamps. `dve_player --still --at SECONDS` shows a chosen moment, and
`dve_grow_plant --species cave:chamber --drips FILE.csv` writes down where every drop falls, for sounds. Example: `rocks/dripping_cave.veg`;
preset `dripping-straw-cave` is a low room full of dripping straws over smooth stalagmites.

### Places in rock: `cave:mouth` and others

The same maker makes whole places, where the pieces above are what grows in them. A rounded hole is cut out of layered rock,
and the light in it is gathered from its openings and from wall to wall.

| Name | What it is |
|---|---|
| `mouth` | an arched opening in a grey limestone cliff, ochre inside, with black streaks and a pale fringe at the lip |
| `niches` | a tall opening among smooth round holes |
| `overhang` | a wide orange hollow under a leaning cliff, a door at the back, coral on the roof |
| `shelter` | a long low hollow with alcoves along its foot |
| `alcove` | a round hollow with smooth bands and ribs |
| `rift` | a high hollow in layers with a crack along its roof |
| `window` | a wide low cave to look out of |
| `lavatube` | a vault of dark glazed lava with salts and orange lichen; its roof has fallen in on a heap of rubble |
| `cavern` | a hall 46 m wide with ribbed walls, a stream between sandbanks and one opening |
| `selenite` | a room crossed by clear beams metres long, with bladed crystals on floor and roof |

- Size, in metres: `width`, `tall`, `deep`, and for the first seven `cliff` (its width), `hill` (its height), `sill` (height of the floor of the cave), `lean`. `size` scales everything, `detail` (0.1 to 2) makes the net of points coarser or finer: 0.4 is a quick preview.
- Openings: `holes` (smooth side holes), `doors` (dark ways on at the back), `rift` (0 to 2), `skylight` (0 to 3: the hole in the roof of the tube, the way out of the hall), `bend`, `heap` (rubble below the hole, banks of the hall).
- Shape of the rock: `rough`, `smooth` (how round the edge of the hole is), `ledges`, `pits`, `ribs`, `bands`, `scallops`, `solid` (how thick voxel rock is, 0.5 m).
- On it: `fringe`, `clumps`, `clump_size`, `boulders`, `rubble`, `rubble_size`; also `moss`, `lichen` and `fungus`.
- Look: `streaks` (black), `white`, `stain`, `soot`, `dust`, `crusts` (lichen of the tube), `wet`, `glow` (0 to 3, light that the sun throws in from outside), `rock_color`, `rock_color2`, `inner_color`, `inner_color2`, `streak_color`, `dirt_color`, `crust_color`.
- Hall only: `stream`, `murk`, `ripples`, `water_color`. Room of selenite only: `beams`, `beam_size`, `blades` (0 to 2000), `blade_size`, `milk`, `notches`, `spread`, `crystal_color`.

They stand open towards +z; the window is looked out of from -z. Give a dark one a high `exposure`. Good voxel sizes are 0.05 to 0.08, and 0.2
for the hall.

The other rock makers reach into these places (not into those of ice):

- `rock=NAME` cuts the cave out of any rock of `cliff:`, with its beds, joints and columns: `rock=shale`, `granite`, `columns`. The dials of that
  rock go along with `rock_` in front (`rock_bed`, `rock_dip`, `rock_dip_face`, `rock_blocks`, `rock_loose`, `rock_fold`, `rock_color` ...).
  `rock_worn` (0 to 1) grinds the blocks smooth, as running water does.
- `ore=NAME` runs veins of any `ore:` through the walls, with the dials of ore in rock faces (`ore_x`, `ore_y`, `ore_dip`, `ore_width`, `ore_rich` ...).
- `pocket=0.8` opens a pocket of crystals in the wall, with `pocket_x`, `pocket_y`, `lining` (`quartz` or `calcite`), `quartz=amethyst`; `scattered` strews
  crystals. Not together with `stream`, `beams` or `blades`.
- `stone=NAME` makes the boulders of any `stone:`, with its dials as `stone_wear`, `stone_cracks` ...
- `stalactites`, `straws`, `stalagmites`, `columns`, `draperies` (how many of each), `drip_size`, `drip_color`, `drip_color2` grow dripstone where water would drip.
  Water drips from it, and from the fringe of a mouth, with the dials `drips`, `drip_rate`, `drop_size` and `splash` of cave formations.

Examples: `rocks/cave_mouths.veg`, `cave_window.veg`, `lava_tube.veg`, `great_cavern.veg`, `crystal_cave.veg`.

### Caves in ice and snow: `cave:ice-tunnel` and others

Meltwater cuts these through glaciers. Hardly any light comes in by the door: it sinks through the ice, which swallows red first
and blue last. A hand's breadth is white, two metres are turquoise, ten are nearly black. The maker knows for every point how much
ice lies between it and the day, and the shader makes light of that, with the wet skin as a mirror of the way out.

| Name | What it is |
|---|---|
| `ice-tunnel` | a wide arch of large scooped bowls over a frozen stream and dark stones |
| `ice-vault` | a broad low roof of small sharp scoops, streaked with ash |
| `ice-slot` | a high crack with smooth leaning walls that bulge over each other |
| `ice-keyhole` | dark green walls with drawn-out glossy drops round a small way out |
| `ice-channel` | bright blue, winding, frosted, with an iced-over floor |
| `ice-pool` | a high hall over still water |
| `ice-mouth` | the front of a glacier from outside, white and rotten, icicles over the dark opening |
| `snow-tunnel`, `snow-room` | dug by melt under old snow: soft white bowls, blue in the depth |

- Shape: `width`, `tall`, `deep`, `bend`, `lean`, `size`, `detail`, `rough`, `crack` (0 a vault, 1 a crack), `exit` (0.1 to 1.6: the way out next to the width), `sag` (walls that lean over each other), `skylight` (a shaft that a stream fell down).
- Skin: `cups` (0 to 2.5: depth of the bowls), `cup_size` (metres), `flutes` (0 to 3: drawn-out drops low on the walls), `icicles`.
- Light: `roof` (metres of ice above), `thin` (0 to 1: how much of the roof has thin places), `glow`, `clear` (0.05 snow to 1 glass), `ice_color` (white light after three metres of it).
- In and on the ice, all 0 to 1: `bubbles`, `ash` (sheets of old eruptions), `cracks` (white, frozen shut), `fractures` (planes inside that catch the light), `scratches`, `inclusions` (stones and grit), `frosted` (dull white patches), `snow`.
- Floor: `frozen` (0 to 1: meltwater that froze), `stream`, `murk`, `ripples`, `boulders`, `rubble`, `rubble_size`, `chunks` (clear lumps that fell).

You stand inside at +z and look out towards -z. Little light gets in, so give them an `exposure` of 6 to 15 (`ice-mouth` 0.8), and
`height=35` or so for the sun. Moss, lichen and fungi do not grow on them. Voxel ice glows the same way.
Examples: `rocks/ice_tunnel.veg`, `ice_vault.veg`, `ice_slot.veg`, `ice_keyhole.veg`, `ice_channel.veg`, `ice_pool.veg`, `ice_mouth.veg`, `snow_tunnel.veg`.

## Ground: `soil:NAME`

A square of real ground whose edges fit together: earth, crumbs, clods, stones, wood, straw and leaves, from dust to mud.
`place soil:red-clay x=0 z=0 repeat=4` lays 4 x 4 of them side by side; the ground below should be flat there (`hills=0 bumps=0`).

red-clay, orange-subsoil, sandy-soil, builders-sand, mixed-fill, topsoil, garden-loam, dark-humus, stony-ground, gravelly-soil,
flinty-field, pumice-gravel, river-mud, woodland-floor, gravel-track, red-desert, cracked-clay, black-mud, volcanic-ash, chalky-soil

- What it is made of, 0 to 1: `clay` (sticks, shines when wet, cracks when dry), `sand` (grains; water only darkens it), `humus` (dark, spongy).
- Its shape: `size` (metres along a side), `bumps` and `bump_size` (slow rises), `lumps` (heaped and half fallen apart, at every scale),
  `crumbs` and `crumb_size`, `crust` (smooth places), `clods`, `clod_size`, `round` (0 broken, 1 rolled).
- On it: `pebbles`, `pebble_size`, `stones`, `stone_size`, `buried`, `stone=granite,river-slate` (any `stone:` kind; `river-` in front wears it
  round), `twigs`, `twig_size`, `twig=oak,birch`, `chips` (splinters), `straw`, `straw_length`, `roots`, `leaves`, `leaf_size`, `leaf=beech`, `dust`.
- Water: `wet` is a level that rises from below. 0.2 damp hollows with pale dry tops; 0.5 dark all over; 0.7 sticky, clods slump; 0.85
  runny and glossy, it coats the sides of stones and leaves their tops clean; 1 puddles stand on it. How far a soil goes depends on its `clay`
  and `humus`: pure sand never turns to mud. `puddles` (share of the ground below water), `murk`, `ripples`, `water_color`.
- After it: `dried` shrinks it into plates, `crack_size` metres wide.
- Marks: `tracks` (tyres), `footprints` and `fingers` (how many), `combed` (a bucket or a rake). They are deeper in clay and in wet ground.
- Colour: `color`, `color2`, `mix` (how much of the second), `mix_size`, `tone`, `rough`.

- As a layer of a bank: `laid` (how flat stones lie in the face, 0 tipped, 1 as water leaves them), `bedrock` and `slab_size` (broken rock).

For layers there are also peat, iron-band, yellow-subsoil, loess, pebble-bed, glacial-till, crushed-stone, road-base, asphalt, shale-bedrock
and chalk-bedrock. Not there yet: ground that follows hills, mud that is thrown up on trunks and walls, and mud that flows while you watch.
Examples: `rocks/soil_red_clay.veg`, `soil_river_mud.veg`, `soil_puddles.veg`, `soil_cracked.veg`, `soil_woodland.veg`.

## Layered earth: `bank:NAME`

A cutting, a river bank or the edge of a broken road: a face with its layers, what sticks out of them, roots and dead grass that hang
over it, plants on top and rubble at its foot. It looks towards +z and its ends fit together: `place bank:moor-bank x=0 z=0 repeat=3`.

moor-bank, buried-soils, forest-cutting, meadow-edge, stony-bank, soil-over-shale, road-edge, washed-out-road, river-bank,
red-clay-cutting, chalk-down, desert-wash

- Your own layers, from the top down: `layers="topsoil:.2:2:.5 | peat:.1 | yellow-subsoil:.7 {stones=.2 color=#a08060}"`. Each is
  `SOIL:SHARE:OUT:BLUR {dials}`: a soil from the list above, its share of the height, how many centimetres it stands out, how soft its
  lower edge is (0 to 1), and any dial of that soil. `ground="..."` is what lies on top and `rubble="..."` what lies at the foot.
- Shape: `tall`, `top` and `foot` (metres of ground above and below), `lean`, `ragged`, `overhang`, `runnels` and `runnel_size` (where water
  ran), `slump` (heaps at the foot), `steps` (how much the layers stand out), `wavy`, `blur`, `wash` (soil that ran down over the layers below),
  `relief`, `wet`.
- On top: `turf=turf:meadow` or any grass, `grass`, `grass_height`, `grass_density`, `dry`; `plants` (how many) and `plant="Dandelion@.2,Timothy@.5"`
  (names, each with a height in metres).
- Hanging: `thatch` and `thatch_length` (dead grass), `straw_color`, `roots` and `root_length` (hair roots), `wood` and `wood_size` (thick ones).

It is closed on all sides, so `voxels=0.02` cuts it through all of its layers. Examples: `rocks/bank_meadow.veg`, `bank_road.veg`, `bank_own_layers.veg`.

## Roots: `root:NAME`

grass, cereal, rice, sprouts (a tray of wheat with its seeds), corn, mat, weed, taproot, soybean, perennial, strawberry, tree, plate (spruce, birch, beech),
sinker (pine), heart, surface, windthrow (blown over, with its soil), driftwood (an old upturned stump), washed-out (on an eroded bank), stilts (mangrove)

By itself a root system stands washed clean on the ground; `buried=1` leaves it below. Any plant grows its own below the ground with `roots=1`
(0 to 5: how large), and `root=heart` picks another kind: `place "Silver Birch" roots=1`. Maize, soybeans, wheat, rice, strawberries and trees find their
own kind. Every dial below also works on a plant with `root_` before it: `place "Maize" roots=1 root_soil=.6`. What is above the ground does not change.

- `count`, `length`, `radius`, `size`; `level` (0 straight down, 1 level: a steep or a wide bundle), `sink` (how soon it turns down), `wander`, `knots`.
- `forks` (side roots per metre), `orders` (how often they fork again), `hair` and `hair_length` (the finest ones), `sinkers` (roots that drop from
  level ones), `trunk` (0 none, 1 a cut stump), `patch` (metres that a mat covers), `depth` (a floor that they
  cannot pass), `color`, `color2`.
- What they hold: `soil` (0 to 1.5) and `soil_color`; `nodules`, `nodule_size`, `nodule_color` (peas, beans and clover); `seeds` and `shoots` (metres).
- What stood on them: `stalk` (metres) and `stalks`, `stalk_color`, `stalk_base`; `brace` (corn's props); `crown`; `trunk_length` and `bark=oak` or any other bark.
- What happened to them: `sick` (0 to 1: few, short and black), `broken` (torn ends), `bleach` (silver grey), `tipped` (1: on its side), `droop` (thin ones hang).

Plants stand on the ground, so their roots are only seen where the ground is cut or left out. Trees also have `surfaceRoots` for roots that lie on it.
Example: `rocks/roots.veg`.

## Crystals in hand-sized rock: `specimen:NAME`

The rock swells round the foot of each crystal, a crust of small crystals spreads from there, and rust and dirt settle between them.

| Name | What it is |
|---|---|
| `seam` | red rock with milky quartz along an open seam and over its lips, violet fluorite between |
| `geode` | hollows that run into each other, lined with slender quartz |
| `dogtooth` | orange rock, pale rim, crowded pointed calcite |
| `needles` | grey rock with bubbles, lined with sprays of white needles |
| `cluster` | clear points standing on crumbly rock |
| `scattered` | crystals half buried all over a rusty rock |

Dials: `size`, `open`, `crystals`, `crystal_size`, `scattered`, `collar`, `rind`, `crumbly`, `holes`, `rust`, `dirt`, `quartz`, `clarity`,
`crystal_stain`, `crystal_damage`, `rock_color`, `rock_color2`, `rust_color`, `crust_color`.

## Mineral specimens: `crystal:NAME`

tourmaline, red_stepped, chrysocolla, vanadinite, pyromorphite, topaz, corner_fluorite, green_fluorite, magenta_blades, pink_calcite, red_fluorite, clear_calcite, hematite_plates, siderite_rosette, fluorite_on_quartz, golden_calcite, neptunite, pyrrhotite, violet_fluorite, rose_quartz, malachite, aquamarine, azurite, grape_chalcedony, cinnabar, dioptase, glitter_calcite, dusted_prisms, goethite_blades, peridot, brown_tourmaline, spodumene

Whole specimens of the crystal library, with exact faces and clear crystals that bend light. `size` is the longest side in metres (0.25), or give `height`.

- Growth: `growth` (0 to 3), `elongation`, `symmetry`, `twist`, `rotation` (x,y,z degrees), `brittleness`, `ductile_strength`, `hardness`.
- Look: `hue` (degrees), `saturation`, `brightness`, `tint`, `translucence` (-1 to 1), `roughness` (-1 to 1), `emission`, `emission_color` (r,g,b), `veining`, `vein_color`, `vein_scale`, `vein_width`.
- Flaws: `scratches`, `fractures`, `divots`, `inclusions`, `inclusion_type` (1 bubbles, 2 needles, 3 specks), `inclusion_color`, `flaw_size`.

## Cut gems: `gem:NAME`

diamond, ruby, sapphire, pink-sapphire, yellow-sapphire, emerald, aquamarine, morganite, heliodor, amethyst, citrine, smoky-quartz, rose-quartz, garnet, tsavorite, mandarin-garnet, demantoid, topaz, blue-topaz, peridot, rubellite, chrome-tourmaline, indicolite, paraiba, spinel, tanzanite, zircon, iolite, kunzite, white-opal, black-opal, fire-opal, boulder-opal, crystal-opal, star-sapphire, star-ruby, cats-eye, moonstone, labradorite, alexandrite, jade, malachite, rhodochrosite, tigers-eye, olivine, ocean-jasper.

How strongly each bends light, its fire and its doubling come from published tables: [MINERAL_VALUES.md](MINERAL_VALUES.md). Body colours are matched to photographs.

Real facets at a cutter's angles. Light is followed through many reflections, in film quality each colour on its own path, so that the
stone sparkles and shows fire by itself. `size` is the length in metres (0.03, larger than life so that it can be seen). Polygons and
voxels both work; as voxels a stone is made of cubes no larger than about 1/56 of its width, and light still uses the true facets.
For smaller ones there is `gem_voxels`: see below.

### Cutting a stone: `work=`

Whole rounds of facets: `tier:-43:0/96:8:0.6:600x3` (arm angle, below 0 under the rim; first tooth / teeth; how many; height; lap x passes). Each facet keeps the scratches of its lap. A last `:fan` puts pairs of facets that many teeth to either side of each place, as in a princess or an oval.
`dop:1.5:30:0.4` moves the stone to another stick: crooked by so many degrees, towards that way, turned by so many teeth. `dop=1` (wax) or `2` (glue), below 0 underneath, shows the stick through a clear stone.

`work=` sends a stone without a dome (`cut=rough` or a faceted cut) over the machines, step by step, separated by `;`. Lengths are in half widths of the uncut stone.

| Step | Machine | Example |
| --- | --- | --- |
| `saw:x,y,z:distance` | table saw: takes off all that lies beyond, and the blade's own width | `saw:0,1,0:0.6` |
| `grind:x,y,z:depth` | wheel: wears a layer off one side | `grind:0,1,0:0.05` |
| `facet:angle:tooth/teeth:height` | faceting arm (0 to 90 degrees; negative: below the rim) and index wheel | `facet:42:8/96:0.6` |
| `cab:ratio:edge:outline` | cabochon: flat back, straight edge, dome (0 oval, 1 pear, 2 boat); a stone too tall loses from the back. A fourth number 1 (`cab:1.3:0.12:0:1`) puts the dome where the sawn sides leave most room | `cab:1.3:0.12` |
| `wear:depth` | dome on the wheel | `wear:0.02` |
| `sand:grit x passes` | finer and finer grit; a wheel only reaches scratches near its own depth, so none may be left out | `sand:600x4` |

```
place gem:black-opal cut=rough bars=2 seed=14 size=0.03 work=saw:0,1,0:0.7;saw:0,-1,0:0.02;grind:0,1,0:0.2;cab:1.3:0.16;sand:220x3;sand:600x4;sand:1200x4;sand:3000x4;sand:14000x5;sand:50000x5
```

`draft=1` grows a stone quickly while it is being cut: coarser rock, a smaller texture, no far levels. The gem and its colour stay the same. The workshop
(`docs/LAPIDARY.md`) uses it between two cuts.

The saw goes through the crust as well. A step that misses the stone or would leave nothing is an error. In C++: `dve::geo::GemWorkpiece` (`dve/geology/gem_cutting.hpp`), whose
`look()` tells how much of the face shows colour, how much is ironstone and how much stone is left.

### Smaller cubes for gems and minerals: `gem_voxels`

`gem_voxels=0.0002` on the `field` line makes every gem and mineral (`gem:`, `crystal:`, `metal:`, `ore:`, `specimen:`) of cubes of 0.2 mm, whatever the rest of the scene is made of:
plants, rocks and ground keep `voxels`, or stay polygons. On a `place` or `plant` line it does so for that one alone, and `voxels=` on such a line goes before the `gem_voxels` of the field.
All of them together get 12 million outer faces, about 2 GB on the graphics card, shared by the copies: one round stone may be about 1700 cubes wide, each of ten about 500.
If less than that was asked for, the cubes are the smallest that fit, and dve_player says how large they became. The rock that crystals grow on, metals and ores are solid through and stop at about 230 cubes a side.

`light sky=jewel` lights them as a jeweler's window does: many small lamps in a dim room. `room_lamps=0.5` halves those lamps (0 to 4); `dark=` dims the rest of the room.

- Cutter: `cutter` (0 a beginner, 1 a master: how even the facets are and how close their angles come to the best ones for that stone), `facets`
  (main facets round a brilliant), `star` and `halves` (length of the small facets of the crown and below), `culet` (the flat at the bottom tip)
- Light: `doubling` (back edges seen twice, as in peridot and zircon; film quality), `two_color` (a different colour along the stone, as in tanzanite and
  iolite), `red_glow` (red light that ruby and spinel give back)

- Cut: `cut` (round, oval, cushion, pear, marquise, trilliant, emerald, asscher, baguette, princess, rose, cabochon, freeform, tumbled, ball, rough), `ratio` (length to width),
  `table` (size of the flat top), `crown` and `pavilion` (angles in degrees above and below the rim), `girdle` (thickness of the rim), `dome` (height of a
  cabochon), `wobble` (0 machine cut, 1 old hand cut). `freeform` is a polished slab with an outline of its own. `rough` is a broken piece
  still in its rock, with `rock` (how much of it is covered) and `rock_color`. There is no heart: only shapes that bulge everywhere can be cut this way.
- Place: `pose` (`lying` on its side, `up`, `down`), `count` (a spilled handful, up to 40; rough stones too, unless they are still in their rock or on the bench).
- Light: `reflections` (2 to 24; 14 for film, 8 for games), `fire` (how far colours part), `color`, `depth` (how deep the colour is), `haze`,
  `clarity` (1 clean, 0 full of healed cracks), and the flaws of mineral specimens (`scratches`, `fractures`, `inclusions` ...).
- Effects: `effect` (strength), `patch` (size of its patches or width of its bands), `effect_color`.
  - Opal: `pattern` (patchy, pinfire, harlequin, flash, ribbon, flame, fleck), `blue` and `red` (range of colours in nanometres), `dead` (share of
    patches without colour), `ironstone` (share of brown rock), `mix` (0 colours drift across the stone, 1 every patch by itself), `soft` (blurred edges and a broad glow),
    `honeycomb` (amber walls between cells), `sheen` (blue glow of a clear body). Every patch is a mirror for one colour at one angle: turn the stone or walk round it and
    the colours change, slide towards blue and go out. `nuts` (0 to 3, 1 is usual) fills the stone with round nuts of ironstone and leaves thin seams of opal between them.
  - How opal lies in its rock: `hold=skin|seam|veins|pores|bubbles|egg|wood|rings|blocks|log|shell` with `cut=rough`. `skin`: a nodule with rock left on it; `seam`: level bands between beds; `veins`: cracks between
    blocks; `pores`: specks in place of the grains (matrix opal); `bubbles`: filled gas bubbles and pockets; `egg`: the star of a thunderegg; `wood`: along the grain of opalized wood; `rings`: in the
    cracks between the rings of a tree; `blocks`: between short blocks of wood; `log`: nearly all of it, with scraps of wood left; `shell`: round a kernel, as in
    Yowah nuts. `opal_share` 0 to 1, `opal_size`, `opal_wander`, `opal_dip` shape it, `crust=` names the rock (any of `stone:`), `crust_...` passes that rock its own dials, and `work=saw:...` opens it.
    Opalized wood (`crust=opalized-wood`) follows one tree inside and out: `heart` (how far its middle lies from the middle of the stone), `heart_turn`, `wood_ring` (width of a ring), `wood_wave`,
    `across` (1: cut across the trunk, so that rings show), and a rim of `bark` (width) in `bark_color` with a stained `bark_edge`. `crust_streaks` and `crust_streak_color` stain the wood.
    `--presets opal` lists the opal section: ironstone, claystone, tuff, rhyolite, basalt, andesite, perlite, wood and the rest, rough, sawn and polished.
  - Opal as it is found holds its colour in bars: `bars` (how many, 0: colour everywhere), `bar` (thickness, in half widths of the stone), `bar_gap`, `bar_wave`, `bar_dip`,
    `bar_height` and `bar_rock` (half thickness of the opal between ironstone). The rest is dull potch in the colour `potch`. The bars lie inside the stone: cut it and
    they show where the cut meets them, cut past them and they are gone. `flawed` 0 to 1 spoils the stone as nature does: bars thin out and break off, fingers of the
    host rock reach in, cracks run in from one side and dark specks sit inside, no two seeds alike. For `cut=rough`: `broken` (0 a lump, 1 a splinter), `rock` (how much crust is left), `crust` (any
    kind of `stone:`, or none; usually volcanic tuff, sandstone or ironstone, whatever that opal grows in), `rock_color` and every dial of a stone behind `crust_`, as in `crust_cracks=0.6`.
  - Something inside: `inside=navel-orange` grows a rough stone round an orange and breaks it open there. Any `fruit:`, `vegetable:` or `nut:` will do, in opals and in stones that
    are not clear (jade, malachite, ocean jasper ...), always with `cut=rough`. `inside_size` 0.2 to 1 (of the room there is), `inside_out` (0 buried, 1 it stands out to its middle),
    `inside_room` (air round it), `inside_tip` (0 its stem looks at you, 1 the other end), `inside_turn`, `inside_cut=across|half`, which saws stone and fruit through together, and
    `inside_cut=slice`, which takes a slab out of both (`inside_thick`, metres) that light shines through.
    Every dial of the fruit works behind `inside_`, as in `inside_ripe=0.4`. Without `size` the fruit is as large as in life. Presets `opal-with-an-orange`, `opal-with-an-orange-sawn`;
    example `rocks/opal_orange.veg`.
  - `polish` (0 as sawn, 1 a mirror) and `wet` (water on a ground face shows what polish will bring).
  - Star: `rays` (4, 6 or 12). The star and the band of a cat's-eye follow the sun.
  - Alexandrite: `warm` (0 green daylight, 1 red candle light). Without it the light of the scene decides.

### Stones that light goes into: jade, malachite, rhodochrosite, tigers-eye, olivine

These are not clear, and they are not paint either. The ray of the eye goes into the stone and is followed step by step; at every step the mineral says how much
light it swallows and how much it turns aside, and how much light has seeped there is worked out from the skin all round. So a thin edge glows, a lamp behind the
stone shines through, clouds and veins lie at their own depth and thick places are deeper in colour. Any cut works, polygons and voxels, game and film quality.

- Shape: also `cut=tumbled` (rolled smooth, no two alike; `roundness` 2 an egg .. 8 a box with soft corners, `uneven` 0 to 1) and `cut=ball` (`ratio` makes an egg of it).
- `translucence` (0.1 to 10, 1 is usual): how far light gets before it is turned aside. `depth`: how much it swallows on the way.
- `color`: a thick piece in white light. `second_color` and `third_color` with their shares `second` and `third` (0 to 1): pale clouds and rich wisps of jade, pale and dark
  layers of malachite and rhodochrosite, blue and dark stripes of tiger's eye, chrome diopside and black spinel between the grains of olivine.
- `patch`: size of the pattern. `veins` (white in jade, dark seams between the bands, share of bronze pyroxene in olivine), `specks` (black chromite), `cells` (how much each healed
  piece or grain differs), `skin` with `skin_color` (iron that crept in from outside), `layers` (malachite and rhodochrosite: how fine the bands are), `bend` (how strongly they wave), `silk` with `silk_color` (the band of light in
  tiger's eye; it glides when the stone, the light or the eye moves).
- In tiger's eye `veins` is the share of ironstone, steel-grey hematite and red jasper, between the layers, and `cells` is how sharply the threads are kinked.
- `cut=rough` takes a crust like the opals: `crust=claystone rock_color=#7a4a22 rock=0.35` is jade in its brown weathered rind.
- `olivine` is `cut=rough` in `crust=basalt`; `rock` says how much basalt is left.

### Ocean jasper: `gem:ocean-jasper`

Grown in the order nature did it: balls of radiating chalcedony first (rings, a heart, a rim; shells run round whole clusters), green moss like fur between them, agate in layers along the walls of
what was left, and hollows in the middle lined with small quartz crystals that the eye can look down into. Elsewhere iron ran through in red and yellow streaks.

- `style`: moss, tidepool, leopard, sunset, kelp, pearl, harbor, ember or forest. Without it the seed picks one. `variety` (0 to 3, 1 is usual): how far a seed strays from its style in colours and shares.
- Shares from 0 to 1: `orbs`, `agate`, `jasper`, `hollows`. `orb_size` (0.2 to 4), `rings` (how fine), `druse` (size of the crystals in the hollows), `patch`, `bend`, `translucence`.
- Colours: `color` (moss), `ring_color`, `heart_color`, `agate_color`, `jasper_color`, `streak_color`.
- The hollows are drawn, not cut out: the outline of the stone and its cubes stay whole.

### Broken pieces: `cut=rough`

Jade, malachite, rhodochrosite, tiger's eye and ocean jasper break like real tough stone: a block with few large faces, shells knocked off its faces and edges, faint rings round the place that was struck and a
hackly surface. The surface is real, for polygons, voxels and shadows alike. Weathered skin (`skin`) stays only where nothing broke off, and ridges are bruised white.

- `broken` (0 many faces, 1 few), `chips` (0 to 1: how much has flown off), `hackly` (0 to 3: how coarse the fresh surface is), `wet` (0 dry and dull to 1 washed).

## Metals as they are found: `metal:NAME`

`gold` (branches on white quartz), `gold_crystals` (stepped octahedra), `gold_leaf`, `copper`, `silver`, `osmium` (striped blocks),
`osmium_spikes`, `osmium_beads`, `platinum` (a worn, pitted nugget) and `meteorite` (a sawn, etched slice of iron).

Dials: `size`, `amount`, `grain`, `hardness` (Mohs, 1 to 10: softer means more fine scratches), `polish`, `tarnish`, `rock`, `steps`, `pits`, `flat`, `metal_color`, `tarnish_color`, `rock_color`.

## Ores: `ore:NAME`

Rock, massive ore, metallic crystals, rust and pale grains grown together. One table row in `src/vegetation/ore.cpp` describes each
kind: the shape of the lump, how much of it is bare ore, and up to five sizes of crystal with their shape, place and depth.

| Name | What it is |
|---|---|
| `galena`, `galena_massive`, `lead_zinc` | stepped lead-grey cubes; crowded cubes with ochre; fine-grained ore with quartz |
| `magnetite`, `magnetite_striped` | black octahedra on pale rock; one striped crystal on white grains |
| `sphalerite`, `manganese` | black glittering crust; dark rock with lined hollows |
| `ilmenite`, `molybdenite`, `molybdenite_books` | large six-sided plates; silver flakes in an ochre skin; thick striped books |
| `chromite`, `disseminated` | crowded dark grains; bright specks scattered through dark rock |
| `stibnite` | striped blades lying in cream rock |
| `pyrite`, `arsenopyrite` | brassy twelve-sided crystals with black needles; crowded silver wedges |
| `mica` | books of clear amber sheets |
| `gold_in_quartz`, `copper_in_basalt`, `silver_in_calcite` | native metal as it sits in its rock |

Dials: `size`, `ore` (share of bare ore), `crystals`, `crystal_size`, `rust`, `rough`, `holes`, `grain`, `pale`, `hardness`, `polish`, `tarnish`,
`metal_color`, `metal_color2`, `rock_color`, `rock_color2`, `rust_color`, `pale_color`, and for clear quartz `quartz`, `clarity`,
`crystal_stain`, `crystal_damage`.

Metals and ores stay metal as voxels: the cubes take the slope that they form together, so that crystal faces still catch the light.

Metals need bright and dark things to reflect. `light sky=studio` puts soft lamps in a dark room, for looking at one piece.
`light sky=lightbox` puts a wide white panel behind everything (towards -z), for thin things that light shines through. `studio:sweep` is a roll of paper
that bends from the table up the wall: `color`, `width`, `front`, `back`, `tall`, `bend` (metres), `rough`.

## Bark: `trunk:NAME`, `stump:NAME`, `log:NAME`, `twig:NAME`

oak, willow, ash, fir, cork-oak, honey-locust, red-maple, silver-maple, sugar-maple, norway-maple, box-elder, striped-maple, dogwood, black-gum, pine, spruce, sycamore, aleppo-pine, shagbark, cedar, river-birch, paperbark-maple, birch, old-birch, golden-birch, yellow-birch, old-yellow-birch, black-birch, paper-birch, gray-birch, cherry, aspen, young-aspen, old-aspen, beech, redwood, sequoia, hackberry, eucalyptus, rainbow-eucalyptus, rotten, driftwood

Splits open where the skin is pulled hardest and ease the pull beside them, which spaces them. The grain runs round knots.
Plates fall off layer by layer and show the fresh colour. Loose pieces are real sheets that hold along one edge and curl.

- `bark_depth`, `bark_spacing`, `bark_blocks`, `bark_weave`, `bark_twist`, `bark_age`, `bark_layers`, `bark_shed`, `bark_follow` (0 to 0.95, usually 0.6: how much each layer of plates copies the one below; 0: every layer breaks up on its own)
- `bark_loose`, `bark_curl`, `bark_reach` (pieces that peel), `knots`, `thorns`, `thorn_size`
- `bark_weather`, `bark_algae`, `bark_color`, `bark_tint`, `bark_inner`, `bark_crack`

- `fluted` (0..2): ribs and valleys that run up from the roots; redwood, sequoia and cedar have them by themselves
- `burnt` (0..1) and `burnt_width`: a black hollow that fire has eaten into the foot

Burls, on trunks, logs, stumps and whole trees:

- `burls` (how many) and `burl`: crusty, brain, scaly, cracked, smooth, folded, open (worn down to swirling wood) or buds (many small
  knobs). Without `burl` the bark decides.
- `burl_size` (of the trunk's radius), `burl_out` (how far they stand out), `burl_low` (more near the foot), `burl_at` (0..1: all round one
  height), `burl_moss`, `burl_color`

Whole trees wear this bark too. The species decides which; `bark=KIND` chooses another and `bark=own` keeps treegen's picture.
On the lower trunk the bark is a shape, with loose pieces and thorns; further up only the map shows it.

- `bark_relief` (1; 0 leaves the trunk smooth and light), `bark_high` (metres up to which it is a shape), `burl_high` (share of the
  tree's height that burls reach), and all dials above: `place "Coast Redwood" height=45 burls=9 burl=folded burnt=.7`

Stone in the wood:

- `heart=opal`, on whole trees with a bark: the trunk has split and its heart is solid opal. `open` (0..1: how high the great gap
  reaches), `open_width` (of the trunk's radius), `open_side` (turns; .25 faces +z), `splits` (smaller cracks beside it) and `lips` (how
  far the bark has rolled back). Every dial of the opals works with `opal_` before it: `opal_kind=white-opal opal_pattern=harlequin
  opal_patch=.6 opal_effect=3 opal_dead=0`
- `burl_stone=ocean-jasper`, on trunks, logs, stumps and whole trees: the burls are stone; also jade, malachite, rhodochrosite, tigers-eye
  and olivine. `burl_style` (one look of ocean jasper, such as moss or leopard; without it every burl has another), `burl_polish` (0..1),
  `burl_grain` (how large the pattern is) and `burl_side` (most of them stand near this side)
- Presets: `opal-hearted-oak`, `opal-hearted-redwood`, `opal-hearted-maple`

Examples: `bark/opal-tree.veg`, `bark/trunks.veg`, `bark/burls.veg`, `bark/redwoods.veg`.

## Fungi, moss, lichen

`fungus:NAME`, `moss:NAME`, `lichen:NAME`, or `fungus=`, `moss=`, `lichen=` on a stone, trunk, stump, log or twig.

- Fungi: fly-agaric, button, cremini, portobello, shiitake, porcini, orange-birch-bolete, violet-webcap, wood-blewit, amethyst-deceiver, saffron-milk-cap, indigo-milk-cap, green-russula, parrot-waxcap, emperor-bolete, bonnet, honey, chestnut, beech-mushroom, enoki, chanterelle, black-trumpet, king-oyster, lobster, jack-o-lantern, oyster, golden-oyster, pink-oyster, little-fan, turkey-tail, chicken-of-the-woods, reishi, wood-ear, elf-cup, birds-nest, bleeding-tooth, morel, veiled-lady, coral, lions-mane, cauliflower, maitake, earstar, devils-cigar, basket-stinkhorn, dead-mans-fingers, puffball, witches-butter. Dials: fungus_count, fungus_size, fungus_age, fungus_clusters, fungus_spacing, cap_dome, cap_wave, cap_marks, stem_length,
  stem_width, gill_count, gill_depth, fungus_wax, fungus_light, cap_color, rim_color, gill_color, stem_color, mark_color
- Moss: carpet, cushion, fork, haircap, film, peat. Dials: moss_cover, moss_patch, moss_up, moss_height, moss_density, moss_shoots, moss_fruits, moss_color, moss_deep
- Lichen: map, grey-crust, brown-crust, white-dust, sunburst, shield, blue-shield, lungwort, ruffled, oakmoss, antler, reindeer. Dials: lichen_cover, lichen_patch, lichen_up, lichen_size, lichen_spacing, lichen_count, lichen_height, lichen_color, lichen_edge

## Grasses: `grass:NAME`

wheat, barley, rescue-brome, oat-grass, sandbur, foxtail, fountain-grass, white-fountain, purple-fountain, hare-tail, maiden-grass, variegated-maiden, morning-light, zebra-grass, giant-maiden, pampas, feather-reed, hair-grass, moor-grass, indian-grass, common-reed, ribbon-grass, blood-grass, hakone, blue-fescue, sedge, blue-sedge, sallow-sedge, mace-sedge, phacelia, fiddleneck

`stage` 0..1 runs from the first heads of spring to open, empty husks. Also stage_spread, heads, blades, tall, blade_width, arch,
awns, silk, gape, flowers, head_size, dry_tips, spread, stripes, blade_color, stripe_color, head_color.

## Flowers, shrubs, crops, desert and sea

Each kind is built part by part from photographs: petals, stamens, leaves with their veins, bark, thorns, fruit and hairs. As polygons or voxels.

- `flower:` daffodil, snowdrop, crocus, yellow-iris, siberian-iris, foxglove, lupine, coneflower, black-eyed-susan, cornflower, columbine, trillium, lily-of-the-valley, buttercup, marsh-marigold, fireweed, edelweiss, red-hot-poker, fritillary, moth-orchid, corsage-orchid, bromeliad, bird-of-paradise, heliconia, banana, lotus, water-hyacinth, pitcher-plant, monkey-cup, flytrap, sundew
- `bush:` lilac, camellia, forsythia, azalea, rosemary, sagebrush, red-dogwood, creeping-juniper, gorse, king-protea, bottlebrush, oleander, dog-rose, beautyberry, blueberry, pussy-willow, hibiscus, winterberry, box-hedge, yew-hedge, spiral-topiary, wisteria, grapevine, clematis, honeysuckle, liana, spanish-moss, apple, orange, lemon, peach, cocoa
- `desert:` saguaro, prickly-pear, old-man-cactus, aloe-vera, tree-aloe, ocotillo, madagascar-palm, living-stones; the agaves parrys-agave, artichoke-agave, silver-agave, blue-agave, century-plant, and what the harvest makes of them: agave-heart, harvested-agave. `support=1` puts the artichoke agave in a nursery pot and the silver agave in an iron bowl of stones; for the century plant it is the height of the trimmed trunk (0: none), and `flowers=0` takes its flower stalk away; dragon-fruit-plant, a climbing cactus on a post, whose fruit
`variety=violet-dragon-fruit` changes
- `crop:` potato, lettuce, onion, bell-pepper, sugarcane, cotton, rhubarb
- `sea:` kelp, sea-lettuce, bladderwrack, staghorn-coral, barrel-sponge, tube-sponge

| Dials | What they do |
| --- | --- |
| flowers, flower_size, open, buds, bloom, ruffle | how many flowers, how big, how far open, how ruffled |
| stems, tall, spread, branches, shoots, crook, thorns, support | the build of the plant; support is the wire, post or branch a climber hangs on |
| leaves, leaf_size, leaf_width, droop, pale, dark, wilt, vary | the leaves; vary makes no two alike |
| fruit, fruit_size | the crop |
| petal_color, second_color, centre_color, leaf_color | colours as `#rrggbb` |
| wax, translucence, roughness, fuzz | how a leaf or petal shines and how much light passes through it |
| veins, vein_net, relief, mottle, spots, new_growth | veins, bumps, uneven green, blemishes, pale young leaves |
| hairs, hair_length | real hairs on stems and leaves |
| bark_depth, bark_spacing and the other bark dials | shrubs and trees with bark |

Examples: `examples/vegetation_starter/garden/flowers.veg`, `garden/bends.veg`.

## Fruit, vegetables and nuts: `fruit:NAME`, `vegetable:NAME`, `nut:NAME`

A heap of one kind, as it lies on a table. No two are alike: size, shape, ripeness, the side that saw the sun, streaks, dots, rust and scars all
differ, and another `seed` gives another heap. As polygons or voxels.

- `fruit:` (82) fuji-apple, gala-apple, granny-smith-apple, golden-delicious-apple, red-delicious-apple, honeycrisp-apple, mcintosh-apple, pink-lady-apple, braeburn-apple, cox-orange-apple, russet-apple, arkansas-black-apple, wild-apple, crab-apple, bartlett-pear, bosc-pear, red-anjou-pear, asian-pear, quince, navel-orange, valencia-orange, blood-orange, mandarin, lemon, meyer-lemon, lime, key-lime, kaffir-lime, white-grapefruit, ruby-grapefruit, pomelo, citron, yuzu, kumquat, peach, white-peach, nectarine, apricot, purple-plum, yellow-plum, greengage, sweet-cherry, rainier-cherry, sour-cherry, green-olive, black-olive, mango, papaya, avocado, kiwi, passion-fruit, cashew-apple, dragon-fruit, red-dragon-fruit, magenta-dragon-fruit, yellow-dragon-fruit, violet-dragon-fruit, lychee, rambutan, mangosteen, guava, starfruit, durian, pineapple, coconut, bananas, banana, fig, date, persimmon, pomegranate, watermelon, cantaloupe, honeydew, strawberry, raspberry, blackberry, blueberry, gooseberry, red-currants, green-grapes, red-grapes
- `vegetable:` (57) tomato, beefsteak-tomato, purple-heirloom-tomato, yellow-tomato, cherry-tomato, plum-tomato, eggplant, striped-eggplant, white-eggplant, red-pepper, yellow-pepper, green-pepper, orange-pepper, chili, jalapeno, habanero, okra, cucumber, gherkin, zucchini, yellow-squash, pumpkin, butternut-squash, acorn-squash, turban-squash, potato, russet-potato, red-potato, purple-potato, sweet-potato, carrot, purple-carrot, parsnip, beet, turnip, radish, daikon, yellow-onion, red-onion, white-onion, garlic, ginger, sweetcorn, indian-corn, peas, green-beans, broccoli, cauliflower, romanesco, cabbage, red-cabbage, savoy-cabbage, brussels-sprouts, asparagus, artichoke, leek, celery
- `nut:` (26) walnut, walnut-kernel, black-walnut, green-walnut, green-almond, green-pecan, green-pistachio, green-macadamia, green-chestnut, almond, almond-kernel, hazelnut, pecan, pecan-half, pistachio, macadamia, brazil-nut, cashew, chestnut, chestnut-burr, acorn, peanut, pine-nut, pine-cone, nutmeg, ginkgo-nut

| Dial | Range | What it does |
| --- | --- | --- |
| count, heap, spread | 1 .. 200, 0 .. 1, 0.8 .. 6 | how many, whether some lie on top of others, how far apart |
| cut, cut_share | whole, half, across, wedge, slice; 0 .. 1 | cuts some of them open, and how many |
| thick, stand | metres (0.006); 0 .. 1 | of `cut=slice`: how thick, and whether it lies flat (0) or stands on its edge (1) |
| upright | 0, 1 | whole fruits and halves stand on their stem end instead of lying |
| fruit_size, longer, fruit_bend, ribs, bumps | | size, length, bend, ribs and the bumps of the peel |
| fruit_vary | 0 .. 4 | how much they differ |
| ripe | 0 .. 1.3 | from green to overripe |
| blush, streaks, speckles, russet | 0 .. 4 | the red cheek, stripes, dots and brown net |
| bloom_wax, shine, down | 0 .. 4 | dull wax that fingers rub off, polish, fine hair |
| marks, soil | | scars and spots; earth on the skin |
| skin_color, blush_color, flesh_color | `#rrggbb` | your own colours |
| stem, leaves, map | | stalks and leaves; size of the colour map (2048, film 4096) |

Skins are lit in their own way. Colours stay within what pigments can throw back: a ripe tomato about a third of the red light and one part in
thirty of the green. Light that enters the skin comes out a little beside, red farthest, and is missing where it went in, so nothing glows.
The shine is that of thin wax, broken up by smudges and small dents. With `skin_color` and the like your colour is taken as it is.

Light goes through what is cut. Put the sun or a lamp behind a slice and the juice glows, pith and walls stand in it in cream and the oil in the
peel lights up in beads. Presets `orange-slice`, `grapefruit-slice`, `lemon-slice`, `lime-slice`, `blood-orange-slice`,
`pineapple-slice`, `kiwi-slice`; examples `garden/backlit_slices.veg`, `garden/pineapple_backlit.veg`, `garden/pineapple_studio.veg`, `garden/kiwi_backlit.veg`
and `garden/kiwi_studio.veg`. The hairs of a kiwi are real ones that curl over its skin; `down` sets how many (0 .. 4).

The five dragon fruits differ in their scales, their flesh and the number and size of their seeds; `leaves` sets how long the green scales are and
`bumps` how far they stand out. Examples `garden/dragonfruit_studio.veg` and `garden/dragonfruit_plant.veg`.

## Bowls: `vessel:crystal-bowl`, `vessel:glass-bowl`

Solid clear bodies with a round, polished hollow. Sunlight and lamps are bent by both walls and thrown on what the bowl stands on, split into
colours at the edges. Polygons and voxels (`gem_voxels=0.0015` for small cubes).

| Dial | Range | What it does |
| --- | --- | --- |
| size, deep, wall | metres (0.15); 0.25 .. 0.85; 0.03 .. 0.25 | width of the rim; depth and wall as shares of half the width |
| cuts, rows | 6 .. 32, 1 .. 5 | facets round the crystal bowl, and rows of them |
| fire, color | 0 .. 4 | how far the glass splits light into colours, and its tint |
| holds | a fruit, a vegetable or a nut | `holds=navel-orange` leans a slice of orange on the wall; `holds_cut=whole` puts the fruit in |
| holds_lean, holds_turn, holds_thick | 0 .. 85, degrees, metres | how the slice lies; every other dial of the fruit works behind `holds_` too |

Light that has gone through the slice reaches the table in the colour of its juice. The patterns are worked out once for each light and place and cost
next to nothing afterwards; `light gem_light_texels=1024` draws them finer. Preset `crystal-bowl-with-orange-slice`; example `scenes/crystal_bowl.veg`.

## Cork oaks: `cork:NAME`

The bark is a solid of its own round the wood, not a relief on a trunk: thick cork with furrows that run in under its plates, hollows that go
into it, and the edge where people cut it off and left the inner bark bare. As voxels it is cut open to cork, inner bark and ringed wood.

- `cork:` (4) untouched-oak, stripped-oak, weathered-oak (orange with golden flakes and dark runs), maroon-oak (deep red under silver cork full of holes)

| Dial | Range | What it does |
| --- | --- | --- |
| strip, strip_foot | 0 .. 6, 0 .. 2 | metres of trunk without cork; cork left at the foot |
| strip_age | 0 .. 1 | 0 just stripped (orange), 1 years ago (red-brown, flaked, cracked) |
| cork, trunk | 0.005 .. 0.15, 0.06 .. 1.2 | metres of cork; radius of the wood |
| furrows, layers | 0 .. 2, 0 .. 3 | depth of the furrows; how far the sheets of cork stand out |
| holes, hole_size | 0 .. 4, 0.3 .. 3 | hollows in the cork |
| ragged, overhang | 0 .. 4, -3 .. 3 | the cut edge; how far its outer side stands above the inner one |
| pits, cracks, stains, flakes, muscle | 0 .. 3 | the bared bark: pores, cracks, dark runs of water, golden flakes, swellings |
| lichen, silver | 0 .. 2, 0 .. 1 | growth on the cork; how grey the weather has made it |
| cork_color, cork_deep, cut_color, inner_color, aged_color | colour | outside, in the furrows, cut face, inner bark when fresh and when old |

The dials of shrubs and bends work as well. Example: `examples/vegetation_starter/garden/cork_oaks.veg`.

## Birches and aspens: `woodland:NAME`

Slender trunks with fine limbs, long thin twigs and small leaves with air between them. The bark of each is worked after photos and is a shape on the lower trunk.

- `woodland:` (10) silver-birch, old-silver-birch, paper-birch, yellow-birch, black-birch, river-birch, gray-birch, quaking-aspen, young-aspen, old-aspen

`leaves`, `leaf_size`, `branches` and `shoots` make the crown fuller or thinner, `droop` lets the twigs hang more or less, `stems` makes the trunk thicker,
`fruit` is for the catkins (0: none). The dials of the bark (`bark_age`, `bark_shed`, `bark_depth`, `bark_relief` ...) and of burls work on them, and so do `autumn` and `height`. Examples: `examples/vegetation_starter/garden/birches.veg` and `aspens.veg`.

## Fruit and nut trees: `orchard:NAME`, `wild:NAME`

`orchard:` trees are trained and pruned as growers do it and carry a full crop; `wild:` ones have crooked trunks, suckers, dead wood and small,
uneven fruit, much of it on the ground. Both bear the fruit above, the ripest and reddest on the sunny outside.

- `orchard:` (60) fuji-apple, gala-apple, granny-smith-apple, golden-delicious-apple, red-delicious-apple, honeycrisp-apple, mcintosh-apple, pink-lady-apple, braeburn-apple, cox-orange-apple, russet-apple, arkansas-black-apple, crab-apple, bartlett-pear, bosc-pear, red-anjou-pear, asian-pear, quince, navel-orange, valencia-orange, blood-orange, mandarin, yuzu, kumquat, lemon, meyer-lemon, citron, lime, key-lime, kaffir-lime, white-grapefruit, ruby-grapefruit, pomelo, peach, white-peach, nectarine, apricot, purple-plum, yellow-plum, greengage, sweet-cherry, rainier-cherry, sour-cherry, green-olive, black-olive, mango, avocado, pomegranate, fig, persimmon, lychee, guava, almond, walnut, pecan, hazelnut, pistachio, macadamia, chestnut, cashew
- `wild:` (29) apple, crab-apple, pear, quince, orange, lemon, lime, grapefruit, peach, apricot, plum, cherry, olive, mango, avocado, pomegranate, fig, persimmon, lychee, guava, almond, walnut, pecan, hazel, pistachio, macadamia, chestnut, cashew, black-walnut

| Dial | Range | What it does |
| --- | --- | --- |
| training | spindle, row, vase, leader, globe, bush | the shape it is pruned to; `row` ties the limbs to wires (`orchard:` only) |
| fruit, fruit_size, fallen | | the crop, and how much of it lies below the tree |
| bloom | 0 .. 1 | blossom instead of fruit |
| painted, support | 0 .. 1 | white paint on the trunk, the stake or the posts and wires |

All dials of the fruit (`ripe`, `blush`, `russet` ...), of shrubs, of bark and of bends work as well. The crop weighs on the limbs: more `fruit`
bends them further.

Examples: `examples/vegetation_starter/garden/orchard.veg`, `garden/harvest.veg`.

## Nothing grows straight: bends

These dials work on every living plant. Trees, flowers, shrubs, crops, desert plants and sea life have them switched on at 1; grasses,
weeds and sprigs bend only when asked. `trunk:` and `log:` keep their own dials.

| Dial | Range | What it does |
| --- | --- | --- |
| gravity | -3 .. 6 | how far limbs sag; long and thin ones sag most, below 0 they lift |
| rise | 0 .. 6 | how far the tips turn up to the light again, which gives a limb its S |
| wander | 0 .. 5 | how far the direction of growth strays |
| wander_size | 0.2 .. 5 | length of the bends |
| wander_color | -1 .. 1 | which noise: -1 long smooth bends only, 0 pink (long bends with smaller ones on them, as in nature), 1 white (all sizes alike, gnarled) |
| kink | 0 .. 5 | a small turn at every node, where a leaf or twig sits |
| windswept | 0 .. 3 | the whole plant leans away from the wind |

The noise turns the direction of growth; it does not push points about, so a stem keeps its length and stays smooth.
`wander=0 kink=0 gravity=1 rise=0` gives a straight one.

## Leaves: `leaf:NAME`, `sprig:NAME`

elephant-ear, monstera, red-maple, sugar-maple, silver-maple, norway-maple, striped-maple, mountain-maple, black-maple, box-elder, white-oak, red-oak, beech, birch, elm, rose, willow

wax, translucence, roughness, veins, vein_net, relief, mottle, hairs, hair_length, leaf_size, leaves; galls with gall=KIND,
gall_density, gall_spacing, gall_clusters, gall_size. Autumn: season on the field or autumn on the plant, with yellow, orange, red,
purple, brown, wear, curl, shed.

## Kinds of light

One setting puts another light in place of the scene's own, whatever the scene is made of, polygons or voxels:

| Where | How |
| --- | --- |
| `.veg` file | `kind=candle` on a `light` or `view` line |
| player | `--light candle`; key **L** steps through them (with `--vegetation` or `--free-camera`) |
| game script | `world.set_light("candle")`, back with `world.set_light("scene")` |
| C++ | `RenderEnvironment::lightKind`; each view that is drawn has its own environment, so two characters can see differently |

| Kind | What it is |
| --- | --- |
| `scene` | what the scene has itself |
| `sunlight` | the scene's sun; switched on if it was off |
| `moonlight` | the sun's place taken by the moon, with stars. Reflected sunlight is near 4100 K; eyes see the night blue (`night_blue` 0 to 1) |
| `starlight` | stars and airglow only, no shadows |
| `led` | 5000 K, a wide beam; nearly no infrared |
| `limelight` | a small very bright spot, 15 degrees, sharp shadows. 2800 K is an estimate: no measured value was found |
| `incandescent` | a 2700 K bulb that shines all around |
| `candle` | 1900 K, close by, flickering |
| `uv` | the black light alone |
| `infrared` | the scene's light, seen by an infrared camera |

Brightness is what an eye or camera shows once it is used to the dark. Really the sun is some 100 000 lux, the full moon 0.05 to 0.3, the stars near 0.001.

Dials: `level` (brightness), `white` (what the camera takes for white, kelvin; 0 goes halfway to the lamp's own colour), `fill` (light that comes back
from everything around a lamp), `stars`, `night_blue`. The lamp: `kelvin`, `lamp_cone` (degrees from the middle to the edge; 180 all around), `lamp_reach`
(metres at which it has full strength), `lamp_size` (radius; larger makes softer shadows), `lamp_turn`, `lamp_tilt`; beside the eye with `lamp_right`,
`lamp_up`, `lamp_ahead`, or standing somewhere with `lamp_x`, `lamp_z`, `lamp_height` over the ground.
In scripts: `world.set_environment_scalar` with LightLevel, LightWhiteKelvin, LightFill, NightBlue, StarLight, LampKelvin, LampConeDegrees, LampReachMeters,
LampRadiusMeters, LampTurnDegrees, LampTiltDegrees; `world.set_environment_vector` with LampPosition or LampBesideEye.

Fog shows the beam of the lamp and of the black light, cut by the shadows of what stands in it: `fog=0.03 fog_falloff=0 kind=limelight`.

Lights mix: scene lights (`world.set_scene_light`) and the black light shine along with any kind, and up to three lamps more can stand anywhere, by day too:
`lamp2=candle lamp2_x=1 lamp2_height=0.8 lamp2_z=3`, and the same with `lamp3`, `lamp4`. They are led, limelight, incandescent or candle, with the dials
`_level`, `_turn`, `_tilt`, `_cone`, `_reach`, `_size`, `_kelvin`. In scripts `world.set_extra_lamp(2, "candle", x, y, z)`, `"off"` to put it out, and
`world.set_environment_scalar` with Lamp2Level, Lamp2ConeDegrees, Lamp2ReachMeters, Lamp2RadiusMeters, Lamp2TurnDegrees, Lamp2TiltDegrees, Lamp2Kelvin.

## Shadows

The sun or moon, every lamp and a black light that stands somewhere cast shadows at the same time, on polygons and voxels alike. Each has shadow maps of its own:
the sun up to four (cascades), a lamp one along its beam, or four when it shines more than 72 degrees to every side. There is room for 16 maps; the first lamp comes first,
then the black light, then lamps 2 to 4. A lamp without room still shines, but without a shadow. More than 9 maps get at most 3072 texels each.
A black light at the eye needs none, and starlight comes from everywhere.

| Dial | Script | What it does |
| --- | --- | --- |
| `shadow_filter=pcf` or `pcss` | `world.set_shadow_filter("pcss", 16)` | `pcf`: the same narrow blur everywhere. `pcss`: sharp where a thing touches the ground, softer the farther its shadow falls and the larger the light |
| `shadow_taps` | second number above | 4 to 64 looks into a map; 0 takes 16 for `quality=game` and 32 for `quality=film` |
| `sun_size` | ShadowSoftnessRadians | radius of the sun in degrees; the real one has 0.27 |
| `shadow_distance` | VulkanPlayerRendererOptions::shadowDistanceMeters | how far from the eye shadows of the sun are drawn; 0: by the size of the scene. A small one (1.5) gives things on a table shadows that lie where they belong |
| `lamp_size` | LampRadiusMeters | radius of the lamp in metres |
| `contact_shadows` | ScreenShadowMeters | length in metres of short shadows found on the screen, for grass and pebbles too small for a shadow map; 0 none |
| `shadow_maps=on` or `off` | `world.set_shadow_maps(false)` | without maps only the ways below and contact shadows are left |
| `virtual_shadows=on` or `off`, `virtual_detail` | `world.set_virtual_shadows(true)`, VirtualShadowDetail | virtual shadow maps for the sun, and how many pixels one of their texels may cover: 1, less is finer |
| `baked_shadows`, `baked_corners` | BakedShadowMeters, BakedCorners | width in metres of the cells that shadows are baked into, 0 none, 0.03 to 0.1 is usual; and how much darker they make corners, 0 to 1 |
| `stencil_shadows=on` or `off` | `world.set_stencil_shadows(true)` | shadows cut from the triangles themselves, sharp to the pixel at every distance |
| `ray_traced_shadows=on` or `off`, `shadow_rays` | `world.set_ray_traced_shadows(true, 8)` | shadows from rays on the card's ray hardware, and how many rays each pixel sends to each light in a frame, 1 to 64 |
| `field_shadows` | FieldShadowMeters | metres that distance field shadows reach; 0 none |
| `field_cell` | FieldShadowCellMeters | metres of the finest cells around the camera, 0.1; three wider grids lie around them, each 2.5 times as coarse |
| `light_probes`, `probe_bounces` | LightProbeMeters | metres between automatic light probes, 0 none, and how often light goes on from surface to surface |
| `blob_shadows` | BlobShadows | darkness of a soft round spot under each thing, 0 to 1 |
| `gem_light`, `gem_light_texels` | GemLight | strength of the light that gems throw into their shadows: 0 none, 1 as in nature, up to 8; and texels a side of the square each one throws it in, 0 takes 512, or 768 for `quality=film` |
| `planar_shadows`, `planar_height` | PlanarShadows, PlanarShadowHeight | darkness, 0 to 1, of sharp flat sun shadows on one level floor, and its height in metres |
| `weather`, `weather_cover` and the other dials, `cloud_steps` | `world.set_weather("cumulus")`, WeatherCover and so on, CloudSteps | clouds and rain, see [WEATHER_RENDERING.md](WEATHER_RENDERING.md) |

`.veg` files have `pcss` and `contact_shadows=0.12` unless they say otherwise; other scenes start with `pcf` and none, and have both in the editor under Rendering, Lighting.
Contact shadows are found for the sun, the first lamp and a standing black light. They come from what the camera sees, so things outside the picture cast none.

Cut gems and rough stones (`gem:`) and mineral specimens (`crystal:`) cast shadows that are not black. Light of the sun and of up to four lamps is followed through their true faces: it is bent, coloured, mirrored
inside and split by the dispersion of the stone, and what comes out below lies in the shadow as bright spots, lines and small rainbows. Polygons, voxels, plants and rocks all receive it.
It is worked out on the card once for each stone and light and kept until one of them moves. Every stone throws its light on the level it stands on; steps and slopes nearby get it as if they were a little
higher or lower. Up to 64 pairs of stone and light count, those that look largest. Light that comes in flatter than about 4 degrees throws none, and a black light throws none.
`shadow=0` on a `place` or `plant` line takes shadow and light away. Water, ice and the crystals of `rock:` pockets, veins and caves let light pass without a shadow, as before. Without shadow maps (`shadow_maps=off`,
stencil or ray-traced shadows) a gem that stands in the shade of something else still throws light.

Virtual shadow maps replace the sun's cascades. Twelve levels of 16384 texels to a side lie around the camera, but only the pages of 256 texels that the picture looks at are drawn,
into a pool that grows from 256 to 1024 pages (up to 512 MB). Shadows are then as fine as the picture from a few centimetres to a kilometre away, with either `shadow_filter`.
Pages are kept until something changes: things that move are drawn again each frame into the pages in sight, plants in wind into a quarter of them by turns, and a sun that moves needs all of them anew.
When the pool is full the shadows get coarser. They are for the sun or moon only; lamps keep their own maps, and beams in fog still come from the cascades.

Baked shadows are worked out once, beside the running game, with rays through the exact triangles and the holes of leaves, and only looked up afterwards. They are soft where the
light is large, and corners get their shade from the sky with them. They are kept for the sun, the first lamp and a standing black light. Whatever stands still casts them; a thing that
moves casts its shadow into the ordinary maps and takes shade from a coarse grid of the air, and so do leaves and blades. When the sun, a lamp or something that stood still changes they
are baked anew, and the old ones serve until then: they suit scenes whose light stays. Plants are baked at rest, without wind. `--baked-shadows FOLDER` keeps them on disk for the next start.

Stencil shadows (shadow volumes) are closed bodies of darkness behind the outline of each thing, counted for each pixel. They have no texels, so their edges are never soft, blocky or shifted,
which suits hard light, clean shapes and drawn looks. They are cast for the sun, the first lamp and a standing black light. A leaf casts the outline of its triangles, not of its holes, and
leaves that are mostly holes cast none; plants cast at rest, without wind; round things in few polygons show the edges of those polygons where light turns to shade. The bodies hold up to four
million triangles, nearest things first, so wide meadows keep only the shadows near the camera. The card needs a depth buffer with stencil and depth clamping; without them the maps stay.

Ray-traced shadows send rays from each pixel to the light through the exact triangles and the holes of leaves, on the ray hardware of the graphics card. They touch the thing that casts them, and
grow soft as far as the size of the light asks (`sun_size`, `lamp_size`, `uv` lamps 2 cm). They are cast for the sun, the first lamp and a standing black light; plants cast at rest, without wind.
More rays make soft edges smoother. They replace stencil shadows when both are on. A card without ray queries uses stencil shadows if those are on, otherwise the maps, even with `shadow_maps=off`.

Distance field shadows come from the distance to the nearest surface, kept on four grids of 96 cells to a side around the camera. Polygons, voxels and plants go in alike.
They take over where the sun's maps end, or do the whole work with `shadow_maps=off`, then for the first lamp and a standing black light too. They grow softer with distance by themselves.
Nothing finer than a cell casts one, so leaves become a loose crown and grass casts none. While things move, the grids follow a few frames late.
Light probes are baked by themselves around the camera, 12 by 7 by 12 of them: rays through the same grids find what the sky, the sun and the standing lamps light, and
surfaces pass it on with their own colour. Shade in a cave turns the colour of its lit walls, and ground under trees turns green and dark. They follow changes of scene and light a moment later.
Walls thinner than the distance between two probes let some light through; a lamp carried in the hand is left out.
Blob shadows are the cheapest: a spot under each of the 128 things that look largest. They know nothing of where the light stands.
Planar shadows are exact at every pixel but fall only on a level floor at the given height, and only from the sun. Plants the camera does not see cast none.

## Black light

Ultraviolet light shows as a dim violet; what it falls on glows in its own colours. `uv=4` on a `light` or `view` line switches it on, along with any other light.

- The lamp: `uv` (strength), `uv_x uv_z uv_height` (it stands there instead of being held at the eye), `uv_turn uv_tilt uv_cone uv_reach`, `uv_violet`
  (0 to 1: how much violet the eye sees), `uv_short` (0 longwave, 365 nm, to 1 shortwave, 254 nm), `uv_off` (seconds since it went out: only afterglow is left),
  `dark` (0 to 1: takes the scene's own light away).
- Things, on `place` and `plant` lines: `uv_color`, `uv_short_color`, `uv_seam` (along layers and cracks), `uv_spot`, `uv_glow` (strength), `uv_patch` (metres),
  `uv_share`, `uv_after` (seconds of afterglow), `uv_pale` (only pale parts glow), `uv_crystals`. A colour is `#40ff60` or a mineral: calcite, red-calcite,
  dripstone, willemite, fluorite, scheelite, ruby, autunite, adamite, sphalerite, none.
- By themselves: dripstone glows bluish white and keeps glowing for a moment, gems as `MINERAL_VALUES.md` lists, living leaves dark red. Water swallows ultraviolet.
- In scripts: BlackLight, BlackLightShortwave, BlackLightViolet, BlackLightConeDegrees, BlackLightReachMeters, BlackLightOffSeconds; vector BlackLightPosition.

## Other eyes

`see=NAME` on a `light` or `view` line, `--see NAME`, key **V**, or `world.set_sight("heat")`.

| Name | What it shows |
| --- | --- |
| `infrared` | near infrared in black and white: pale leaves, dark sky and water |
| `aerochrome` | the infrared colour film: leaves pink to red |
| `false-color` | a converted camera with red and blue exchanged: cream leaves, blue sky |
| `night`, `night-white` | an image tube with a green or white screen. It turns itself up in the dark, and swarms more the less light there is |
| `heat`, `heat-black`, `heat-iron`, `heat-rainbow` | heat radiation: white-hot, black-hot, ironbow, rainbow |

- Near infrared and night: `ir_lamp ir_cone ir_reach` (a lamp at the eye that nobody else sees), `gain`, `grain`; on things `infrared` (0 to 1: share it throws back).
- Heat: `air` (Celsius), `sun_heat` (what full sun adds to dark things), `sky_heat` (a clear sky), `heat_low heat_high` (the coldest and hottest colour; left out, they
  follow the air). On things `heat` (degrees warmer than the air) and `gives_heat` (emissivity). Leaves count as 0.97, other things 0.94, bare metal 0.12, so metal shows
  the sky instead of its own warmth. Glass and clear crystals block heat: only their own skin shows.
- In scripts: SightLamp, SightGain, SightGrain, AirCelsius, SunCelsius, SkyCelsius, HeatLowCelsius, HeatHighCelsius.
- Examples: `lights/cave_black_light.veg`, `gems_by_candle.veg`, `meadow_by_moon.veg`.
- Temperatures are worked out from sun, shade, colour and open sky at that moment; things have no memory of having been in the sun before.

## Limits

- Vulkan renderer only. Grown maps are uncompressed: 4 MB for a 1024-texel map before its smaller levels, 16 MB for 2048.
- Film plants take several seconds each to grow.
- The ocean surface belongs to the CPU renderer, so a `.veg` scene has no water yet.
