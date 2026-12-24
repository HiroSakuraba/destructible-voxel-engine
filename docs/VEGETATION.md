# Vegetation, bark, rocks and ground

Everything here is grown from a name, a seed and dials. It is drawn by `dve_player --vegetation FILE.veg` and can be
exported as polygons (`.dmesh`) or voxels (`.dvox`):

    dve_player examples/vegetation_starter --renderer vulkan --vegetation examples/vegetation_starter/creek.veg
    dve_grow_plant --species stone:shale --out shale.dvox --voxel 0.01 finish=cracked
    dve_grow_plant --list stone:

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
| `light` | sky=physical\|scene, azimuth, height, exposure, sun |
| `ground` | soil, hills, hill_size, bumps, tile, clearing, shade, cover, red, green, blue; `ground none` for none |
| `layer NAME` | density, spacing, footprint, scale=a..b, slope, height, tilt, align, sink, clumps, clump_radius, clump_spacing, patches, patch_size, avoid=layer:metres |
| `plant SPECIES` | belongs to the layer above: weight, variants, seed, height, distance, shadow, voxels, and the maker's dials |
| `place SPECIES` | one copy: x, z, turn, lift, lean, scale, and all of the above |
| `view NAME` | x, z, eye, to_x, to_z, to_eye, fov, and light options |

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
