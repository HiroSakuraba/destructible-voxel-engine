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
| `field` | seed, size, spacing, quality, voxels, detail, leaf_light, wetness, rain, season |
| `wind` | speed, gust, direction |
| `light` | sky=physical\|scene\|studio\|cave, azimuth, height, exposure, sun, haze, haze_color, fog, fog_falloff, fog_base, fog_forward, mist, mist_color |
| `ground` | soil, hills, hill_size, bumps, tile, clearing, shade, cover, red, green, blue; `ground none` for none |
| `layer NAME` | density, spacing, footprint, scale=a..b, slope, height, tilt, align, sink, clumps, clump_radius, clump_spacing, patches, patch_size, avoid=layer:metres |
| `plant SPECIES` | belongs to the layer above: weight, variants, seed, height, distance, shadow, voxels, and the maker's dials |
| `place SPECIES` | one copy: x, z, turn, lift (metres up), lean, scale, and all of the above |
| `view NAME` | x, z, eye, to_x, to_z, to_eye, fov, and light options; or `fit`, `from`, `above`, `fov`: a camera that finds its own place (`PRESETS.md`) |

Soils: pebbles, gravel, sand, dirt, mud (made here); loam, litter and others from treegen.

## Rocks: `stone:NAME`

granite, white-granite, red-granite, amazonite-granite, pegmatite, diorite, gabbro, syenite, anorthosite, peridotite, basalt, scoria, pumice, andesite, rhyolite, porphyry, blue-tuff, obsidian, snowflake-obsidian, sandstone, red-sandstone, limestone, shale, chert, flint, jasper, conglomerate, breccia, dolomite, gypsum, gneiss, pink-gneiss, schist, slate, marble, quartzite, serpentinite, soapstone, hematite, limonite, bauxite, agate, rhodochrosite, malachite, azurite, jade, rose-quartz, bornite, tuff, chalk, coal, hornfels, amphibolite, epidote, sulphur, onyx, sunstone, copper-ore, meteorite, river

A rock is a solid: grains, bands, veins and gas bubbles fill space, and its surface is a cut through them.

- `finish=river|chipped|cracked|crumbly|fresh|polished` sets the wear in one word. The numbers behind it: `wear`, `chips`,
  `cracks`, `crumble`, `polish` (0..1), `crumbs` (loose pieces around it).
- Veins: `vein=quartz|calcite|iron|gold|copper|malachite|serpentine|selenite|amethyst|opal|pyrite|none`, `veins` 0..1,
  `vein_width`, `vein_color`.
- Minerals: `mineral_size`, `mineral_relief`, `band_strength`, `band_spacing`, `band_fold`, `holes`, `soak` (light that spreads
  below the surface), `stain`, `stain_color`, `rock_light`, `rock_color`, `rock_dark`.
- Shape: `radius`, `length`, `flat`, `lumps`, `sunk`.
- `moss=`, `lichen=` and `fungus=` grow on it, with their own dials.

Clear crystals (quartz points, amethyst, citrine) are made by the crystal maker, not here.

## Rock faces: `cliff:NAME`

flysch, turbidite, shale, slate, chevron, folded, strata, sandstone, limestone, undercut, schist, granite, columns, columns-tilted, columns-lying, columns-fan

A face is built from the blocks that the rock breaks into. Beds (or columns) and two sets of joints cut it up, folds and tilt
bend it, some blocks have fallen, and what is left hangs together with the ground. The face looks towards +z; turn it with
`turn=`. Defaults come from the name, and every one can be changed.

- Size in metres: `width`, `tall`.
- Beds: `dip` (-90..90 degrees), `dip_face` (90: the tilt is seen from the side, 0: it leans towards the viewer), `bed`,
  `thin_bed` (thickness), `thin_share` (how much of the rock is thin shale), `fold` (height of the waves), `fold_length`,
  `fold_sharp` (0 round, 1 chevron), `fan` (columns or beds that spread).
- Joints: `blocks` (size, 1 is normal), `loose` (how unlike the blocks are), `skew` (degrees between joints and wall).
- Wear: `missing`, `ragged`, `lean`, `recess` (how far soft beds are eaten back), `edge` (rounding), `rough`, `rubble`.
- Colour: `rust`, `tarnish`, `streaks` with `white` and `algae` in them, `fresh`, `grit`, `rock_color`, `rock_color2`,
  `thin_color`, `rust_color`.
- `moss=` and `lichen=` grow on it.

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
  rock), `scallop_size` (their width, 0.03 to 0.3 m), `joints` (0 to 1, long cracks worn round, with lichen between them), `pits` (large ones in the roof), `layers` (0 to 1, the rock in beds).
- Place: `width`, `tall`, `deep`, `hill` (rise of the floor), `rough`, `size`; `wall=1` puts a piece in a room that is open towards +z.
- Shape: `stretch` (how long things hang and stand), `thick`, `tiers`, `flutes`, `knobs`.
- Water: `pools` (how many; the chamber has 2, `grapes` and `bottlebrush` 1, others none), `pool_size`, `pool_depth`, `water_color` (what a metre of water leaves of white light), `murk`,
  `ripples`. The Vulkan player shows the ground bent through the water and mirrors what is in the picture. Pools need a floor: straws and other
  hanging kinds take them with `wall=1`. The ocean and other water of the engine are not involved.
- Look: `wet`, `stain`, `white`, `glow` (light that enters and comes out beside), `calcite_color`, `calcite_color2`, `rust_color`, `rock_color`, `rock_color2`.

Light and air, on a `light` or `view` line of any field:

- `haze` (0 to 4, share of light lost in a metre) and `haze_color`: everything is under water; red goes first and far things sink into the colour.
- `fog` (density a metre) with `fog_falloff`, `fog_base` (metres) and `fog_forward` (-0.9 to 0.9): air that shows the sun's rays and the shadows in it.
- `mist` (density a metre) and `mist_color`: plain fog that hides what is far away.

`light sky=cave` is one warm lamp in the dark; `azimuth` and `height` say where it stands. Without `wall=1` the pieces come with a
patch of roof or floor, or both. Voxel caves keep the air in the room, and hollows between
lumps come out darker. Fingers and grapes are about 3 cm wide: they need `voxels=0.01`, which takes minutes for a large room. Example: `rocks/cave.veg`.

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
for the hall. The rock is limestone or lava of its own: ore veins, pockets and the kinds of `cliff:` and `stone:` do not reach into it.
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

## Metals as they are found: `metal:NAME`

`gold` (branches on white quartz), `gold_crystals` (stepped octahedra), `gold_leaf`, `copper`, `silver`, `osmium` (striped blocks),
`osmium_spikes`, `osmium_beads`, `platinum` (a worn, pitted nugget) and `meteorite` (a sawn, etched slice of iron).

Dials: `size`, `amount`, `grain`, `polish`, `tarnish`, `rock`, `steps`, `pits`, `flat`, `metal_color`, `tarnish_color`, `rock_color`.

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

Dials: `size`, `ore` (share of bare ore), `crystals`, `crystal_size`, `rust`, `rough`, `holes`, `grain`, `pale`, `polish`, `tarnish`,
`metal_color`, `metal_color2`, `rock_color`, `rock_color2`, `rust_color`, `pale_color`, and for clear quartz `quartz`, `clarity`,
`crystal_stain`, `crystal_damage`.

Metals and ores stay metal as voxels: the cubes take the slope that they form together, so that crystal faces still catch the light.

Metals need bright and dark things to reflect. `light sky=studio` puts soft lamps in a dark room, for looking at one piece.

## Bark: `trunk:NAME`, `stump:NAME`, `log:NAME`, `twig:NAME`

oak, willow, ash, fir, cork-oak, honey-locust, red-maple, silver-maple, sugar-maple, norway-maple, box-elder, striped-maple, dogwood, black-gum, pine, spruce, sycamore, aleppo-pine, shagbark, cedar, river-birch, paperbark-maple, birch, cherry, aspen, beech, rotten, driftwood

Splits open where the skin is pulled hardest and ease the pull beside them, which spaces them. The grain runs round knots.
Plates fall off layer by layer and show the fresh colour. Loose pieces are real sheets that hold along one edge and curl.

- `bark_depth`, `bark_spacing`, `bark_blocks`, `bark_weave`, `bark_twist`, `bark_age`, `bark_layers`, `bark_shed`
- `bark_loose`, `bark_curl`, `bark_reach` (pieces that peel), `knots`, `thorns`, `thorn_size`
- `bark_weather`, `bark_algae`, `bark_color`, `bark_tint`, `bark_inner`, `bark_crack`

Trees wear this bark too. The species decides which; `bark=KIND` chooses another and `bark=own` keeps treegen's picture.
On trees only the map is used: no curls or thorns stand off the trunk.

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

## Leaves: `leaf:NAME`, `sprig:NAME`

elephant-ear, monstera, red-maple, sugar-maple, silver-maple, norway-maple, striped-maple, mountain-maple, black-maple, box-elder, white-oak, red-oak, beech, birch, elm, rose, willow

wax, translucence, roughness, veins, vein_net, relief, mottle, hairs, hair_length, leaf_size, leaves; galls with gall=KIND,
gall_density, gall_spacing, gall_clusters, gall_size. Autumn: season on the field or autumn on the plant, with yellow, orange, red,
purple, brown, wear, curl, shed.

## Limits

- Vulkan renderer only. Grown maps are uncompressed: 4 MB for a 1024-texel map before its smaller levels, 16 MB for 2048.
- Film plants take several seconds each to grow.
- The ocean surface belongs to the CPU renderer, so a `.veg` scene has no water yet.
