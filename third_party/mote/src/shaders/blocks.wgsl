// WHY: how rock is broken. A mountain comes apart along joints that frost and water open, and what lies between them settles, tilts, slides forward or falls. Seen from the air, by hand and from a
// hand's breadth away a face is made of that: flat pieces with sharp edges, none quite in line with the next. So the pieces are part of the ground's shape here, in eight sizes from 80 m down to
// the grain of the rock, half a centimetre. Each size is a quarter of the one before: with an eighth, as it was, what lay between two sizes was as smooth as clay.
//
// The four largest, down to pieces of a metre, are blocks: between the planes of a lattice every cell is all rock or all air, by what the ground was in its middle. So a slope becomes treads, risers and
// overhangs, with true edges and corners. The level that makes them moves the ground by a cell or so and the three after it go on, and as each asks the same planes anew, what one could not reach or
// rounded off the next puts right (`cells_of`). Before, a piece was a face that turned towards its joint, and each level reckoned that from the ground as the last had left it: the edges of one were
// not the edges of the next, and rock looked like clay that had been cut and had melted.
//
// The smaller ones are splinters of any shape, each with a flat face of its own that leans its own way. Where two meet the lower face goes on, so they mostly meet in an edge, as faces do that were struck off a stone,
// and in a step here and there (`pieces_at`). Before, each stood out or lay back by itself with a step all round it, and a wall seen from two metres was a net of patches a hand wide.
// Rock breaks along the edges of its blocks and in patches between, and what lies between those keeps its face.
//
// Uses field.wgsl. Gather and refine must agree when a stone settles on ground finer than the field in the store.

// Of all rocks, as numbers: src/world/rocks.ts.
struct RockRule { borders : vec3f, lichen : f32, carried : f32, taint : f32, frayed : f32, patina : f32, buried : f32, runs : f32, fans : f32, pans : f32, gravel : f32, breaks : f32, ripples : f32, meadows : f32, bands : f32, gullies : f32, piers : f32, palette : u32, plains : u32, summits : u32 }
// How one kind of rock breaks. `wide`: a mean piece, in cells of its size (`size_cell`), along the two families of joints that stand upright and the one that lies level. `lean`: how far the level one
// leans, along the other two, and how much each size of splinter differs in that. `gone`: how many blocks have fallen out of a face or stand out of it, 0 to 1; `fold`, how far the planes of blocks are
// folded, in steps. `out`: how far the face of a splinter may stand out, in cells; `tilt`, how far it leans at random.
// `sharp`: how much of what smoothing takes from a step the finer levels give back. `crack`: how many joints stand open. `calm`: how much of the rock has kept its face, in the noise that says so.
// `columns`: how much of it has closed into columns as it cooled, 0 to 1.
// The rest follows from `wide` (rocks.ts), for the smaller pieces: `piece`, the cells of their grid, `mean`, the same in one number, and what spares every weight six divisions: `fit`, by how much a way across the
// joints is longer than `WAY`, so that one of those cells is `bits` bits long, 8 bits for each family, and two less for each size. For blocks: `step`, from plane to plane, with its own `step_fit` and
// `step_bits`, and `per`, how many steps are a block, as a power of two, 8 bits each.
// The high bytes of bits and per carry the mineral pattern and erosion strength.
struct Shape {
    wide : vec3f, out : f32, lean : vec3f, tilt : f32, sharp : f32, crack : f32, calm : f32, columns : f32, mean : f32, bits : u32, gone : f32, strata : u32, piece : vec3f, fold : f32, fit : vec3f, per : u32,
    step : vec3f, step_bits : u32, step_fit : vec3f, form : u32,
}
// IDs occupy five bits each in the rule's last word. Roles are local to the geological distribution.
const ROCK_CAPACITY = 32u;
const ROLES = 6u;
fn assigned(palette: u32, role: u32) -> u32 { return (palette >> (5u * role)) & 31u; }
struct RockFigures { rule : RockRule, shapes : array<Shape, ROCK_CAPACITY> }

// A family of planes runs on through every brick: so how far a place lies across one is counted in whole numbers, which wrap round alike for all who ask. `a` and `b` stand upright, `c`
// lies level. In every block of 65 km they face other ways.
struct Ways { a : vec3i, b : vec3i, c : vec3i }
const WAY = 64.0;               // how long they are
const IN_A_METRE = 16384.0;     // steps along them: WAY / STEP
fn ways_at_(s: Spot) -> Ways {
    let c = (s.at + vec3i(s.rest / STEP)) >> vec3u(24u);
    let up = normalize(vec3f(c) + 0.5);
    let e = beside(up);
    let turn = unit(corner_hash(c, 801u)) * 6.2831853;
    let a = e[0] * cos(turn) + e[1] * sin(turn);
    return Ways(vec3i(round(WAY * a)), vec3i(round(WAY * normalize(cross(up, a) + 0.12 * a))), vec3i(round(WAY * up)));
}
// Where one such block of the world ends the ways change, and no joint may run up to that line, nor any ripple of sand, or the ground came apart along it. `reach`: steps, from where on all is as it is.
fn far_from_turn(at: vec3i, reach: f32) -> f32 {
    let m = at & vec3i(0xffffff);
    let e = min(m, vec3i(0x1000000) - m);
    return smoothstep(0.0, reach, f32(min(e.x, min(e.y, e.z))));
}
// `aside`: metres, how far the planes are bent there.
fn across_way(way: vec3i, s: Spot, aside: f32) -> u32 {
    return bitcast<u32>(dot(way, s.at) + i32(floor(dot(vec3f(way), s.rest) / STEP + aside * IN_A_METRE)));
}

// The level that breaks a size out makes its faces, and the three after it their edges. So each level works at two sizes: its own, and the one before.
const BLOCKS_FROM = 14u;       // so far that all sizes are counted alike; but the largest, of 80 m, is no size of block any more: one level makes the walls and benches of a mountainside in its place (bands.wgsl)
const GREAT_AT = 13u;           // three levels, each for beds a quarter as thick as those before it: the cliffs of a range, which are seen from 8 km off; the bands of a mountainside; and the low walls of hills
const BANDS_AT = 15u;
const LOW_AT = 17u;
fn makes_bands(level: u32) -> bool { return level == GREAT_AT || level == BANDS_AT || level == LOW_AT; }
const BLOCKS_TO = 28u;
const BLOCKS = 4u;              // so many sizes are blocks between three families of joints. The smaller are splinters of any shape. With 3, what is a metre wide looked like a mosaic from a few steps away, and not like ledges
fn blocks_at(level: u32) -> bool { return level == GREAT_AT || (level >= BANDS_AT && level < BLOCKS_FROM + 2u * BLOCKS + 2u); }       // does a level work at any?
// Less than this and nothing is done. With splinters among the sizes that a level works at, a trace of them shows.
fn least_broken(level: u32) -> f32 { return select(0.002, LEAST_BROKEN, level >= GREAT_AT && level < BLOCKS_FROM + 2u * BLOCKS); }
fn block_level(level: u32) -> i32 { return select(-1, i32((max(level, BLOCKS_FROM) - BLOCKS_FROM) / 2u), level == GREAT_AT || (level >= BANDS_AT && level <= BLOCKS_TO)); }
fn size_cell(k: u32) -> f32 { return exp2(4.0 - 2.0 * f32(k)); }       // metres: a cell of the level that breaks size k out
// That many levels after its own, or one less, for a size begins at every second level only, a stone breaks as all rock does, into pieces much smaller than itself. `older`: 0 for the size a level
// breaks out, 2 for the one before.
const CHIPS = 4u;
fn breaks_too(size: u32, level: u32, older: u32) -> bool { return ((level - BLOCKS_FROM) & ~1u) + BLOCKS_FROM >= ((size + CHIPS) & ~1u) + older; }
// Cells of the level: further from the ground than this nothing is moved, and less and less up to there, for two bricks have `off` a hair apart. The faces of blocks are flat, and a flat face of the lattice needs all
// the weights round it to agree: with less there were furrows down every wall, as wide as a cell, where some had been moved and others not.
const GOES_MOST = 3.6;
fn goes_by(level: u32) -> f32 { return select(2.8, GOES_MOST, blocks_at(level)); }
fn reaches(off: f32, level: u32) -> f32 { let most = goes_by(level); return 1.0 - smoothstep(most - 0.8, most, abs(off)); }
// Two waves for each size, 32 and 16 of its cells long, and none shorter than a quarter of a metre. The one bends its joints and says by its sign which of two ways they run: a face with one way of breaking all over showed its grid. The other
// says where rock of that size is broken and where it is whole. In bits, and their seeds.
fn bend_bits(k: u32) -> u32 { return max(17u - 2u * k, 7u); }
fn bend_seed(k: u32) -> u32 { return 881u + k; }
// All splinters have one and the same: where rock is broken in pieces a foot wide it is in those of a hand and of a finger too, and between such places lie whole faces a metre wide. With a wave for each size there was
// a little of everything everywhere, an even net over every wall.
fn whole_bits(k: u32) -> u32 { return 16u - 2u * min(k, BLOCKS); }
fn whole_seed(k: u32) -> u32 { return 921u + min(k, BLOCKS); }
const JOINTS_BEND = 0.25;       // cells
const LEAST = 0.12;             // whole rock is broken this much all the same in its grain, from cells of a few millimetres on; and in pieces a foot wide less than half that, in smaller ones less and less (`whole_least`)
fn whole_least(k: u32, level: u32) -> f32 { return max(0.05 * exp2(-0.74 * (f32(k) - 4.0)), LEAST * smoothstep(24.0, 27.0, f32(level))); }
// Frost gets at rock from two sides along an edge, so that is where it is chipped: `rise`, how steeply the ground changes there, is less where a cell has a corner of rock in it. Without it the edges of blocks were as round as
// if of wax from close by.
const EDGY = 0.4;
fn at_edges(rise: f32) -> f32 { return EDGY * (1.0 - smoothstep(0.7, 0.9, rise)); }
fn broken_so(sh: Shape, k: u32, level: u32, whole: f32) -> f32 {
    // Pillars, gullies and vaults replace the blocks through level 22. At 23
    // the last pass over the 25 cm blocks would cut joints for faces that were
    // never made. Keep their finer splinters, in both the brick and stone query.
    if (k == COLUMNS_IN && sh.form >= 1u && sh.form <= 4u) { return 0.0; }
    // A face that no smaller block has broken stays whole, and the eye rests on it. Little lies between the two, for a block that is half there has round edges, as if of wax.
    if (k < BLOCKS) { return smoothstep(-0.04, 0.0, whole - calm_of(sh, k)); }
    return mix(whole_least(k, level), 1.0, smoothstep(-0.05, 0.25, whole - sh.calm));
}
// Blocks of 20 m, in steps of some 6 m, are broken out of every wall. A face that lies along a joint loses a few of them and is whole else; one askew to the joints is a flight of large steps. Where a wave left them out, steps of 1.5 m
// came in their place, or the face was as smooth as wax, and a wall askew was knitted from top to bottom in even stitches as large as a man.
// Blocks of 5 m show in patches, and those of a metre in fewer. Those had to come wherever there were none of 5 m, as long as faces could be waxen: rows of bricks a foot high over whole walls, and from 25 m a skin of bubbles.
fn calm_of(sh: Shape, k: u32) -> f32 { return select(sh.calm + select(-0.08, 0.14, k == 3u), -9.0, k <= 1u); }
fn fits(sh: Shape, k: u32) -> vec3f { return select(sh.fit, sh.step_fit, k < BLOCKS); }
// The joints of one size, of a rock that breaks like `sh`. `v`: which of the two ways; of blocks, which of four (`set_of`). Blocks of every size have the same: only so does a face of the larger ones lie along the planes of the smaller.
fn joints_of(w: Ways, sh: Shape, k: u32, v: u32) -> Ways {
    let one = k < BLOCKS;
    let seed = select(4u * k + v, 0u, one);
    let h = 2.0 * vec4f(unit(hash2(seed, 7001u)), unit(hash2(seed, 7002u)), unit(hash2(seed, 7003u)), unit(hash2(seed, 7004u))) - 1.0;
    let turn = 0.6 + 0.45 * h.x + select(0.0, f32(v) * SET_TURNS, one);
    let e = mat3x3f(vec3f(w.a) / WAY, vec3f(w.b) / WAY, vec3f(w.c) / WAY);
    let c = normalize(e * vec3f(sh.lean.x + sh.lean.z * h.y, sh.lean.y + sh.lean.z * h.z, 1.0));
    let along = e * vec3f(cos(turn), sin(turn), 0.0);
    let a = normalize(along - c * dot(along, c));
    let long = WAY * fits(sh, k);
    return Ways(vec3i(round(long.x * a)), vec3i(round(long.y * normalize(cross(c, a) + select(0.25 * h.w, SKEW, one) * a))), vec3i(round(long.z * c)));
}

// Walls lie along joints, or each is a flight of stairs from end to end. So a mountainside breaks along that of four sets of joints, an eighth of a half turn apart, which fits the way it faces on the whole: where it turns round a
// corner, so do they. `land`: how the land rises there along the joints `ways.a` and square to it (`land_along`).
const SET_TURNS = 0.3926991;
fn set_of(land: vec2f) -> u32 {
    let first = 0.6 + 0.45 * (2.0 * unit(hash2(0u, 7001u)) - 1.0);
    return u32(i32(floor((atan2(land.y, land.x + 1e-6) - first) / SET_TURNS + 0.5)) & 3);
}
fn land_along(face: vec3f, w: Ways) -> vec2f {
    let a = normalize(vec3f(w.a));
    let c = normalize(vec3f(w.c));
    return vec2f(dot(face, a), dot(face, cross(c, a))) / max(dot(face, c), 0.05);
}
fn tilt_along(land: vec2f) -> f32 { return 1.0 - 1.0 / sqrt(1.0 + dot(land, land)); }      // `tilt_of` for that
const SKEW = 0.35;              // how far the two upright families of blocks are from square: with none, a wall looked laid by a mason

// The same in three words, for a table of them.
fn pack_joints(w: Ways) -> array<u32, 3> { return array(pack_way(w.a), pack_way(w.b), pack_way(w.c)); }
fn pack_way(w: vec3i) -> u32 { let u = vec3u(w + 512); return u.x | (u.y << 10u) | (u.z << 20u); }
fn unpack_joints(p: array<u32, 3>) -> Ways { return Ways(unpack_way(p[0]), unpack_way(p[1]), unpack_way(p[2])); }
fn unpack_way(p: u32) -> vec3i { return vec3i(vec3u(p, p >> 10u, p >> 20u) & vec3u(1023u)) - 512; }

// How much of the rock is broken there. Where it crops out, all of it. In the mountains it lies close under what covers it, as for `steepness`: on steep ground bare, on gentle ground under soil that
// has filled its steps, the large ones first: with their edges on level ground, long straight lines ran over the hills. Layered rock parts along its beds first. `tilt`: of the ground there, or of the
// land on the whole where that leans more (`land_face`). By the ground alone no block stood on the tread of another, and the edges of all of them were as if of wax.
// `holds`: how far soil lies deep over it (`soil_holds`), 0 to 1. Under a meadow rock has gone to earth, and what comes up is round: broken like a mountain's, every pasture was
// full of holes and slabs covered in turf.
fn broken_there(relief: f32, rock: f32, bedded: f32, tilt: f32, level: u32, holds: f32) -> f32 {
    if (holds >= 1.0) { return 0.0; }
    let bare = mix(vec2f(0.25, 0.05), vec2f(0.75, 0.15), smoothstep(16.0, 21.0, f32(level)));
    return max(rock * mix(bare.x, 1.0, smoothstep(0.01, 0.10, tilt)), max(smoothstep(0.40, 0.85, relief) * mix(bare.y, 1.0, smoothstep(0.05, 0.25, tilt)), smoothstep(LOW_FROM, 0.45, relief) * smoothstep(0.15, 0.35, tilt))) * (1.0 - 0.30 * bedded) * (1.0 - holds);
}
// How far the ground is a mountain's, whose sides stand in bands (bands.wgsl), 0 to 1; it is not broken otherwise at that level.
fn banded_there(relief: f32, holds: f32) -> f32 { return smoothstep(0.40, 0.56, relief) * (1.0 - holds); }
// How far it has cliffs, as only high mountains do.
fn great_there(relief: f32, holds: f32) -> f32 { return smoothstep(0.52, 0.80, relief) * (1.0 - holds); }
// And how far it has low walls, as hills do and the benches of mountains.
const LOW_FROM = 0.28;
fn low_there(relief: f32, holds: f32) -> f32 { return smoothstep(LOW_FROM, 0.45, relief) * (1.0 - holds); }
// How much of the rock a level breaks, all in all.
fn breaks_there(relief: f32, rock: f32, bedded: f32, tilt: f32, level: u32, holds: f32) -> f32 {
    if (level == GREAT_AT) { return great_there(relief, holds); }
    if (level == BANDS_AT) { return banded_there(relief, holds); }
    let blocks = broken_there(relief, rock, bedded, tilt, level, holds);
    return select(blocks, max(blocks, low_there(relief, holds)), level == LOW_AT);
}
// Blocks show on walls alone, and the ground between them is as soil, scree and snow have left it. With blocks on gentle slopes too every hillside was a flight of stairs, and level ground with rock in it had sharp pits, where some
// had fallen out, and square towers where others stood. `tilt`: of the ground itself there.
fn on_walls(tilt: f32) -> f32 { return smoothstep(0.28, 0.50, tilt); }
// `soil`: `R.rule.meadows` times `deep_soil`, field.wgsl. Half as deep as in a meadow is enough: with as much rock as soil was missing, the foothills were cut into terraces of bare rock, each as high as a man. A bank
// as steep as a roof keeps none, `tilt` being that of the ground itself there. More than all, so that all is all however it was rounded: then nothing
// is broken at all, and refine-plain.wgsl makes the brick (`closed`, refine-more.wgsl).
fn soil_holds(soil: f32, tilt: f32) -> f32 { return min(1.9 * soil * smoothstep(0.45, HOLDS_TO, tilt), 1.0); }
const HOLDS_TO = 0.22;
// The faces of pieces are flat: the round waves of the ground step back there, and their ridges, which lay over a face like worms, go. Not so where there are no pieces any more: that is the grain one
// would feel with a hand.
fn on_faces(steep: vec2f, broken: f32, level: u32) -> vec2f {
    let b = clamp(broken, 0.0, 1.0);
    if (makes_bands(level)) { return vec2f(steep.x * (1.0 - 0.65 * b), steep.y); }        // benches and walls are not that flat
    return vec2f(steep.x * (1.0 - mix(mix(0.97, 0.85, smoothstep(20.0, 22.0, f32(level))), 0.35, smoothstep(24.0, 27.0, f32(level))) * b), steep.y * (1.0 - b));
}

// Both sizes of piece break from the same rock at a weight. Where two rocks meet neither is broken, for the bricks
// round a line have it a hair apart. The strip is a cell or two wide at each level. With the same width in metres for
// all, a smooth chute ran down every hill where lime meets slate. `province` comes from province_of and `laid` from layered.
struct Broken { kind : u32, much : f32, role : u32 }
// Broad wet districts expose the exceptional formations. In the basalt
// province they are restricted further to the interior of the volcanic belt.
// Use the long climate and province waves already shared by every query.
// Short folds can fray a margin but cannot seed a new district.
fn district(relief: f32, arid: f32, kind: vec3f, province: f32) -> f32 {
    let base = 0.36 + 0.62*relief - 0.86*sand_from(arid);
    let climate = base + 0.105*kind.y - 0.047*kind.z;
    let interior = 1.0 - 0.91*smoothstep(-0.59,-0.25,province)*(1.0-smoothstep(-0.25,-0.075,province));
    let wet = (1.0-smoothstep(-0.33,-0.025,arid))*interior;
    // Keep the dry sedimentary basins independent of the wet volcanic and
    // carbonate belts. Fine marl weathers into flutes there, with very little
    // loose stone. It gives way gradually to blocky sandstone at the margin.
    let basin = smoothstep(0.30,0.55,province);
    let upland = min(climate,0.46) + wet*max(0.0,base-0.46+0.043*kind.y-0.019*kind.z);
    return mix(upland,climate,basin);
}
fn style_at(rule: RockRule, climate: f32, province: f32, laid: f32, level: u32) -> Broken {
    // Fade displacement over a few samples, independently of the broad colour
    // contact. A fixed transition in metres erased every smaller bed too.
    let soft = exp2(2.0 * (16.0 - f32(level)));
    let cell = exp2(16.0 - f32(level));
    let off = vec3f(province) - rule.borders;
    var edge = min(min(abs(off.x), abs(off.y)), abs(off.z)) / max(0.0001 * soft, 0.00004 + 0.00078 * cell);
    if (off.x > 0.0 && off.z < 0.0) { edge = min(edge, abs(laid - select(MOSTLY_LIME, BANDED, off.y < 0.0)) / max(0.002 * soft, 0.0002 + 0.008 * cell)); }
    var r = 5u;                                                         // basalt
    if (off.z > 0.0) { r = 4u; }                                        // sandstone
    else if (off.y > 0.0) { r = select(2u, 3u, laid > MOSTLY_LIME); }        // slate, limestone
    else if (off.x > 0.0) { r = select(0u, 1u, laid > BANDED); }              // granite, gneiss
    let near = climate < 0.46;
    let a = assigned(select(rule.palette, rule.plains, near),r);
    let b = assigned(select(rule.summits, rule.palette, near),r);
    let off_ = climate - select(0.68,0.24,near);
    if (a != b) { edge = min(edge, abs(off_) / max(0.0001 * soft, 0.00008 + 0.00155 * cell)); }
    return Broken(select(a,b,off_>0.0), smoothstep(0.0, 1.0, edge), r);
}
fn layered(kind: vec3f) -> f32 { return kind.x + 0.42 * kind.z - 0.15 * kind.y; }
const BANDED = 0.30;            // the middle of `bedded_of`, rocks.wgsl
const MOSTLY_LIME = 0.30;       // and there two thirds of folded beds are lime
fn province_of(waves: f32, relief: f32, arid: f32, kind: vec3f) -> f32 {
    return waves + 0.16 * arid - 0.20 * (relief - 0.4) + 0.064 * kind.y + 0.041 * kind.z;
}

// Three numbers from 1 to 2 out of one, by setting their bits: turning whole numbers into others is slow on a card, and each weight needs eighty of them.
fn three_of(h: u32) -> vec3f { return bitcast<vec3f>((vec3u(h << 13u, h << 3u, h >> 7u) & vec3u(0x7fe000u)) | vec3u(0x3f800000u)); }

// BLOCKS. Planes along three ways, a step or so apart, and between them cells that are all rock or all air. The ground can be moved by a step at most, so a block, of 2 to 8 steps, is not what stands or falls: a cell is.
// But whether blocks stand out or have gone is one lot for all its cells. It moves the ground by one layer of cells, along the family of joints that the ground faces most: a cell stands out only on one that is rock and stays, and
// goes only where nothing lies on it. When all that lay within a step and a half came or went with its block, blocks as large as a house hung in front of the walls.
//
// What is known of the ground round a place: a plane, `d` off and with slope `g`, or what the next larger size has made of it: the eight cells that meet in the corner nearest to the place, a bit for each
// that is rock, where that corner lies, and which way is out there. In cells of the size that asks, along the joints.
struct Known { cells : u32, d : f32, g : vec3f, corner : vec3f, out : vec3f }
fn octant(v: vec3f) -> u32 { return dot(vec3u(1u, 2u, 4u), select(vec3u(0u), vec3u(1u), v > vec3f(0.0))); }
// The lot of the block that a cell belongs to, by the cell's numbers.
fn block_lot(c: vec3u, all: vec3u, per: vec3u, k: u32) -> f32 {
    let id = ((c & all) >> per) * vec3u(73856093u, 19349663u, 83492791u);
    return unit(hash(id.x ^ id.y ^ id.z ^ (k + 7001u)));
}
// Where a wall runs askew to the joints it is a flight of stairs, and with every stair cut by one and the same plane they ran on across the whole wall, as even as corduroy. So each block has that plane a little nearer or
// further off, up to so many steps. Not where the ground faces along a joint: there it would only knock square windows into a flat face.
const STAGGER = 0.6;
fn stagger_of(out_: vec3f) -> f32 {
    let a = abs(out_);
    let most = max(a.x, max(a.y, a.z));
    return STAGGER * most * smoothstep(0.10, 0.35, (a.x + a.y + a.z - most - min(a.x, min(a.y, a.z))) / max(most, 1e-4));
}
// The lots of eight cells, each its block's, -1 to 1: `under` and `above`, the numbers of the first and the last of them.
fn eight_lots(under: vec3u, above: vec3u, all: vec3u, per: vec3u, k: u32) -> array<vec4f, 2> {
    let low = ((under & all) >> per) * vec3u(73856093u, 19349663u, 83492791u);
    let high = ((above & all) >> per) * vec3u(73856093u, 19349663u, 83492791u);
    let four = vec4u(low.x, high.x, low.x, high.x) ^ vec4u(low.yy, high.yy) ^ vec4u(k + 8009u);
    var h = (four ^ vec4u(low.z)) * 2654435769u; h ^= h >> vec4u(15u); h *= 2246822519u;
    var g = (four ^ vec4u(high.z)) * 2654435769u; g ^= g >> vec4u(15u); g *= 2246822519u;
    return array<vec4f, 2>(vec4f(h >> vec4u(8u)) / 8388608.0 - 1.0, vec4f(g >> vec4u(8u)) / 8388608.0 - 1.0);
}
const JITTER = 0.40;            // steps: how far a plane lies from where it would be if all were as far apart
fn lots_of(n: vec3u) -> vec3u { var h = n * 2654435769u; h ^= h >> vec3u(15u); h *= 2246822519u; return h ^ (h >> vec3u(13u)); }
fn plane_off(n: vec3u, all: vec3u, which: vec3u) -> vec3f { return JITTER * (vec3f(lots_of(((n & all) << vec3u(5u)) | which) >> vec3u(8u)) / 8388608.0 - 1.0); }
// Not every plane that lies level is there: a third of the rock has all of them, in stacks of eight, and the rest only some, but every fourth at least. So beds are one to four steps thick. With all of them everywhere each wall was
// ruled from top to bottom in even lines. A bit for each that is there, of eight.
fn kept_of(stack: u32, seed: u32) -> u32 { let h = hash((stack << 5u) | seed); return select((h & ((h >> 8u) | (h >> 16u)) & 255u) | 17u, 255u, (h >> 24u) > 166u); }
fn kept_under(kept: u32, at: u32) -> u32 { return firstLeadingBit(kept & ((1u << at) - 1u)); }
fn kept_over(kept: u32, at: u32) -> u32 { return firstTrailingBit(kept >> (at + 1u)) + at + 1u; }
const PITS = 0.12;              // of `gone`: how many cells are missing for no other reason. As many as stand out, 0.5, and a cliff had square windows
const ON_TREADS = 0.08;         // and how many stand up from level rock
struct Corner { cells : u32, d : f32, corner : vec3f }      // `d`: how far off its rock is, if they are not all alike
// `q`: the place along the joints, counted as `across_way` does. `gone`: how many blocks stand out there or have gone; 0 for what the level before has made already.
fn cells_of(q: vec3u, sh: Shape, k: u32, n: Known, gone: f32) -> Corner {
    let bits = ((vec3u(sh.step_bits) >> vec3u(0u, 8u, 16u)) & vec3u(255u)) - 2u * k;
    let per = (vec3u(sh.per) >> vec3u(0u, 8u, 16u)) & vec3u(255u);
    let one = vec3u(1u);
    let which = vec3u(3u * k) + vec3u(0u, 1u, 2u);
    // The planes are folded, all of a family alike, by a fold for each block: so every block leans its own way, and yet no two part. Those of a metre hardly: a whole wall of them was a cloth in checks.
    let long = bits + per;
    let p = q + (vec3u(3u) << (long - 3u));
    let t = vec3f(p & ((one << long) - 1u)) * bitcast<vec3f>((vec3u(127u) - long) << vec3u(23u));
    let a = lots_of(((p >> long) << vec3u(5u)) | (which + 16u));
    let b = lots_of(((((p >> long) + 1u) & (vec3u(0xffffffffu) >> long)) << vec3u(5u)) | (which + 16u));
    let u = mix(vec3f(a & vec3u(0xffffu)), vec3f(b & vec3u(0xffffu)), t) / 65535.0 - 0.5;
    let v = mix(vec3f(a >> vec3u(16u)), vec3f(b >> vec3u(16u)), t) / 65535.0 - 0.5;
    let x = q + bitcast<vec3u>(vec3i(select(2.0, 0.8, k == 3u) * sh.fold * (u.zxy + v.yzx) * vec3f(one << bits))) + (one << (bits - 1u));
    // The nearest plane of each family, and those on either side of it: steps from the place.
    let all = vec3u(0xffffffffu) >> bits;
    let n0 = x >> bits;
    let f = vec3f(x & ((one << bits) - 1u)) * bitcast<vec3f>((vec3u(127u) - bits) << vec3u(23u)) - 0.5;
    // Those of the level family that are there: in three stacks and the first of the next, `z0` being where the nearest would be.
    let stack = n0.z >> 3u;
    let kept = kept_of((stack - 1u) & (all.z >> 3u), which.z) | (kept_of(stack, which.z) << 8u) | (kept_of((stack + 1u) & (all.z >> 3u), which.z) << 16u) | (1u << 24u);
    let z0 = 8u + (n0.z & 7u);
    let z_down = kept_under(kept, z0);
    let z_up = kept_over(kept, z0);
    let z = select(select(z_up, z_down, z0 - z_down <= z_up - z0), z0, ((kept >> z0) & 1u) == 1u);
    let z1 = kept_under(kept, z);
    let z2 = kept_over(kept, z);
    let to_mid = vec3i(0, 0, i32(z) - i32(z0));
    let to_below = vec3i(-1, -1, i32(z1) - i32(z0));
    let to_above = vec3i(1, 1, i32(z2) - i32(z0));
    let mid = plane_off(n0 + bitcast<vec3u>(to_mid), all, which) + vec3f(to_mid) - f;
    let below = plane_off(n0 + bitcast<vec3u>(to_below), all, which) + vec3f(to_below) - f;
    let above = plane_off(n0 + bitcast<vec3u>(to_above), all, which) + vec3f(to_above) - f;
    let down = abs(below) < abs(mid);
    let up = abs(above) < abs(mid);
    let to_beyond = select(vec3i(-2, -2, i32(kept_under(kept, z1)) - i32(z0)), vec3i(2, 2, i32(kept_over(kept, z2)) - i32(z0)), up);
    let beyond = plane_off(n0 + bitcast<vec3u>(to_beyond), all, which) + vec3f(to_beyond) - f;
    // The numbers of the cells above that plane and below it: each has that of the plane it lies on.
    let i = (n0 + bitcast<vec3u>(select(select(to_mid, to_above, up), to_below, down))) & all;
    let under = (n0 + bitcast<vec3u>(select(select(to_below, to_mid, up), to_beyond, down))) & all;
    let c = select(select(mid, above, up), below, down);
    let low = select(select(below, mid, up), beyond, down);
    let high = select(select(above, beyond, up), mid, down);
    let near = c * sh.step;
    let mid_low = 0.5 * (low + c) * sh.step;
    let mid_high = 0.5 * (c + high) * sh.step;
    // Which of the eight cells round that corner are rock.
    let out_ = select(n.g, n.out, n.cells != 0u) * sh.step;
    let most = abs(out_);
    let axis = select(select(vec3u(0u, 0u, 1u), vec3u(0u, 1u, 0u), most.y >= most.z), vec3u(1u, 0u, 0u), most.x >= most.y && most.x >= most.z);
    let inward = dot(out_, vec3f(axis)) < 0.0;                  // is out the way in which the numbers fall?
    let layer = vec3f(axis) * sh.step * select(1.0, -1.0, inward);
    let next = axis * select(1u, 0xffffffffu, inward);
    // Fewer stand on a tread than on a wall: on a hillside those were square towers in the turf, and what stood out of one of them hung in the air.
    let stands = gone * select(0.5, ON_TREADS, axis.z == 1u && !inward);
    let goes = 1.0 - PITS * gone;
    var rock_ = 0u;
    var turns = 0u;             // the cells at the surface, a layer deep: only of those does anybody ask for the lot
    if (n.cells == 0u) {
        let x = n.g.x * vec2f(mid_low.x, mid_high.x);
        let y = n.g.y * vec2f(mid_low.y, mid_high.y);
        let four = n.d + vec4f(x, x) + vec4f(y.xx, y.yy);
        var low_ = four + n.g.z * mid_low.z;
        var high_ = four + n.g.z * mid_high.z;
        let astray = select(0.0, stagger_of(out_), gone > 0.0);
        if (astray > 0.0) {
            let lots = eight_lots(under, i, all, per, k);
            low_ += astray * lots[0];
            high_ += astray * lots[1];
        }
        rock_ = four_below(low_, 0.0) | (four_below(high_, 0.0) << 4u);
        if (gone > 0.0) {
            let on = dot(n.g, layer);
            turns = turning(rock_, four_below(low_, on) | (four_below(high_, on) << 4u), four_below(low_, -on) | (four_below(high_, -on) << 4u));
        }
    } else {
        let a = mid_low - n.corner;
        let b = mid_high - n.corner;
        rock_ = eight_in(n.cells, a, b);
        if (gone > 0.0) { turns = turning(rock_, eight_in(n.cells, a - layer, b - layer), eight_in(n.cells, a + layer, b + layer)); }
    }
    if (gone > 0.0) {
        for (; turns != 0u; turns &= turns - 1u) {
            let o = firstTrailingBit(turns);
            let c = select(under, i, ((vec3u(o) >> vec3u(0u, 1u, 2u)) & one) == one);
            let lot = block_lot(c, all, per, k);
            var behind = c - next;
            if (axis.z == 1u) { let at = (c.z - n0.z + z0) & all.z; behind.z = n0.z - z0 + select(kept_under(kept, at), kept_over(kept, at), inward); }
            let it = select(lot < stands && block_lot(behind, all, per, k) <= goes, lot <= goes, ((rock_ >> o) & 1u) == 1u);
            rock_ = insertBits(rock_, select(0u, 1u, it), o, 1u);
        }
    }
    if (rock_ == 0u || rock_ == 255u) { return Corner(rock_, 0.0, near); }
    // As far as the nearest of them that is not what the place itself is. `others`: a bit for each such, by the ways in which it lies across from the place.
    let here = octant(-near);
    let mine = (rock_ >> here) & 1u;
    var others = select(rock_, rock_ ^ 255u, mine == 1u);
    others = select(others, ((others & 0x55u) << 1u) | ((others >> 1u) & 0x55u), (here & 1u) != 0u);
    others = select(others, ((others & 0x33u) << 2u) | ((others >> 2u) & 0x33u), (here & 2u) != 0u);
    others = select(others, ((others & 0x0fu) << 4u) | (others >> 4u), (here & 4u) != 0u);
    let far = near * near;
    let two = far.x + far.y;
    let beside = select(vec4f(1e9), vec4f(far, two), (vec4u(others) & vec4u(2u, 4u, 16u, 8u)) != vec4u(0u));
    let across_ = select(vec3f(1e9), vec3f(far.x, far.y, two) + far.z, (vec3u(others) & vec3u(32u, 64u, 128u)) != vec3u(0u));
    let best = sqrt(min(min(min(beside.x, beside.y), min(beside.z, beside.w)), min(across_.x, min(across_.y, across_.z))));
    return Corner(rock_, select(best, -best, mine == 1u), near);
}
// Air with rock a layer further in, or rock with air a layer further out.
fn turning(rock_: u32, inner: u32, outer: u32) -> u32 { return (inner & ~rock_) | (rock_ & ~outer); }
fn four_below(v: vec4f, line_: f32) -> u32 { return dot(select(vec4u(0u), vec4u(1u, 2u, 4u, 8u), v < vec4f(line_)), vec4u(1u)); }
// The state of eight cells, whose middles lie between `low` and `high`, in a lattice four times as wide, of which the eight round the nearest corner are known. Along each way both ends lie on one side of that corner, or either on its own.
fn eight_in(cells: u32, low: vec3f, high: vec3f) -> u32 {
    let l = low > vec3f(0.0);
    let h = high > vec3f(0.0);
    var c = cells;
    c = select(c & 0x55u, (c >> 1u) & 0x55u, l.x) | select((c & 0x55u) << 1u, c & 0xaau, h.x);
    c = select(c & 0x33u, (c >> 2u) & 0x33u, l.y) | select((c & 0x33u) << 2u, c & 0xccu, h.y);
    return select(c & 0x0fu, c >> 4u, l.z) | select((c & 0x0fu) << 4u, c & 0xf0u, h.z);
}
// Which way is out at such a corner.
fn out_of(cells: u32) -> vec3f {
    let s = select(vec4f(1.0), vec4f(-1.0), (vec4u(cells) & vec4u(1u, 2u, 4u, 8u)) != vec4u(0u));
    let z = select(vec4f(1.0), vec4f(-1.0), (vec4u(cells) & vec4u(16u, 32u, 64u, 128u)) != vec4u(0u));
    let o = vec3f(dot(s + z, vec4f(-1.0, 1.0, -1.0, 1.0)), dot(s + z, vec4f(-1.0, -1.0, 1.0, 1.0)), dot(z - s, vec4f(1.0)));
    let most = max(abs(o.x), max(abs(o.y), abs(o.z)));
    return o / max(most, 1.0);
}
// The blocks of one size at a level: those of the size before are asked first, then those of its own. `made`: where the ground should come to lie, in cells of the level, and what is known round there by now, of rock of
// that `kind`. `d`: how far off the ground is, `slope`: how it lies there, by the parent's weights.
struct Built { want : f32, kind : u32, known : Known }         // `shows`: `on_walls`
// Air that is nearly rock with none about it, and rock that is nearly air: `rise`, how steeply the ground changes there, is little, for it is a shallow dip and no face. There it is made more of what it is. Before, a level that
// could not fill a cell all the way left such a dip in the air, the next one took it for rock and went on, and lumps as large as a car hung over the crests.
fn surely(d: f32, rise: f32) -> f32 { return d + 0.8 * clamp(4.0 * d, -1.0, 1.0) * (1.0 - smoothstep(0.3, 0.6, rise)); }
const NONE_YET = 99u;
const GROWS = 0.8;              // cells of the level
// Of the ground: where less is broken no block shows, and where more is all of them. Little lies between, for the same reason: over all from 0.15 to 0.50 the gentle hills lay under blocks of half their height, round as if they had melted.
const LEAST_BROKEN = 0.24;
const ALL_BROKEN = 0.34;
fn unbuilt(d: f32) -> Built { return Built(d, NONE_YET, Known(0u, d, vec3f(0.0), vec3f(0.0), vec3f(0.0))); }
fn build(made: Built, kind: u32, joints: Ways, sh: Shape, s: Spot, level: u32, k: u32, d: f32, slope: vec3f, much: f32, whole: f32, shows: f32) -> Built {
    var m = made;
    let own = k == u32(block_level(level));
    let first = own && ((level - BLOCKS_FROM) & 1u) == 0u;
    // The level that breaks a size out may cut through anything. The later ones only put its edges right, and where the ground hardly changes on the way from rock to air there is no face but a neck or a thin rim: that they leave as it
    // is. One that was cut through left the piece that it held in the air.
    let part = smoothstep(LEAST_BROKEN, ALL_BROKEN, much) * broken_so(sh, k, level, whole) * shows * select(smoothstep(0.15, 0.40, length(slope)), smoothstep(0.12, 0.46, length(slope)), first);
    if (part <= 0.0) { m.known.cells = 0u; return m; }
    let fine = exp2(f32(level) - f32(BLOCKS_FROM + 2u * k));
    let from_ = select(m.want, surely(d, length(slope)), m.kind == NONE_YET);
    var n = m.known;
    if (m.kind != kind || !own) { n.cells = 0u; }
    if (n.cells == 0u) {
        // The slope along the joints, which are not square to each other.
        let a = vec3f(joints.a) / (WAY * sh.step_fit.x); let b = vec3f(joints.b) / (WAY * sh.step_fit.y); let c = vec3f(joints.c) / (WAY * sh.step_fit.z);
        let bc = cross(b, c);
        let long = max(length(slope), 0.6);
        n.g = vec3f(dot(slope, bc), dot(slope, cross(c, a)), dot(slope, cross(a, b))) / (dot(a, bc) * long);
        n.d = surely(d, length(slope)) / (fine * long);
    }
    let q = vec3u(across_way(joints.a, s, 0.0), across_way(joints.b, s, 0.0), across_way(joints.c, s, 0.0));
    var it = cells_of(q, sh, k, n, select(0.0, sh.gone * select(1.0, 0.5, k >= 2u), first || n.cells != 0u));
    // All of them alike: the ground lies further off than one, and stays where it is.
    if (it.cells == 0u) { it.d = max(from_ / fine, 0.7); }
    if (it.cells == 255u) { it.d = min(from_ / fine, -0.7); }
    // Rock grows out from rock, by less than a cell at a time. A place further out sees the cells beside it from too far off: one that took itself for rock while its neighbours did not left a lump in the air.
    m.want = max(mix(m.want, it.d * fine, part), d - GROWS);
    // The next size has cells a quarter as large.
    m.kind = kind;
    m.known = Known(select(0u, it.cells, it.cells != 255u && part > 0.9), 0.0, vec3f(0.0), 4.0 * it.corner, out_of(it.cells));
    return m;
}
const MOVES = 1.6;              // cells of the level: as far as one can move the ground
fn moved(d: f32, want: f32) -> f32 { return clamp(d - want, -MOVES, MOVES); }
fn plane_in(i: u32, seed: u32) -> f32 { return mix(0.10, 0.90, unit(hash2(i, seed))); }
// Which slab a place lies in, of those that planes cut in strips `w` wide, one plane somewhere in each.
fn slab_at(at: u32, w: u32, seed: u32) -> u32 {
    let i = at / w;
    return i + u32(f32(at % w) / f32(w) >= plane_in(i, seed));
}
// Pieces: each place belongs to the nearest of some that are strewn over a grid, and of those some count as nearer than they are, so that they grow large and others go. Each has a flat face that leans its own way, and how low
// that lies at the place counts as well: so of two the lower goes on, and they meet in an edge. The way the ground faces has no say in it: each level sees that a little differently, and the finer ones must find the edges where
// the first made them. `here`: how far the face stands out there, in cells of the size; `step`, by how much over the next one's at the line between them, `kink`, how much the slope changes over it, `off`, how far off it is,
// and a number for the pair.
fn small(k: u32) -> f32 { return clamp(0.5 * f32(k) - 1.5, 0.0, 1.0); }          // 0 for pieces of a metre, 1 for those of a hand and less
struct Pieces { here : f32, step : f32, kink : f32, off : f32, pair : u32 }
const VARIES = 0.45;            // of a cell of their grid: by so much some count as nearer. With 0.3 all were nearly as large, and a wall of granite looked laid by a mason
const LOWER = 0.5;              // and by so much of how far its face lies back
const BOXY = 0.3;               // how far they are boxes and not balls. As boxes all through they looked like a mosaic
const STEPS = 0.4;              // of `out`: how far faces lie one before the other at their middles
const SLOPES = 6.0;             // of `tilt`: how far they lean
// The height of one of them at `v`, the way there from its middle in cells of the grid; and how it leans.
struct Facet { high : f32, lean : vec3f }
fn facet(h: u32, v: vec3f, sh: Shape) -> Facet {
    let h2 = (h ^ (h >> 15u)) * 2246822519u;
    let lean = 2.0 * SLOPES * sh.tilt * (three_of(h2) - 1.5);
    let lot = 2.0 * bitcast<f32>(((h2 * 2654435769u) >> 9u) | 0x3f800000u) - 3.0;
    return Facet(STEPS * sh.out * lot * sqrt(abs(lot)) + dot(lean, v * sh.piece), lean);
}
fn pieces_at(q: vec3u, k: u32, seed: u32, sh: Shape, fine: f32, much: f32) -> Pieces {
    let bits = ((vec3u(sh.bits) >> vec3u(0u, 8u, 16u)) & vec3u(255u)) - 2u * k;
    let from_ = q - (vec3u(1u) << (bits - 1u));
    let low = from_ >> bits;
    let g = vec3f(from_ & ((vec3u(1u) << bits) - 1u)) * bitcast<vec3f>((vec3u(127u) - bits) << vec3u(23u)) + 0.75;         // + 1/2, less the 1/4 that every one keeps from the sides of its cell, and the 1/2 that `three_of` has too much
    // What `corner_hash` makes of a cell, an axis at a time, for the eight have two along each.
    let here = low * vec3u(73856093u, 19349663u, 83492791u);
    let next = ((low + 1u) & (vec3u(0xffffffffu) >> bits)) * vec3u(73856093u, 19349663u, 83492791u);
    let sown = seed * 2654435761u;
    var near = vec2f(9.0);
    var one = vec4f(0.0); var other = one;              // the way from its middle, and its height
    var one_ = 0u; var other_ = 0u;                     // its number
    for (var j = 0u; j < 8u; j++) {
        let c = select(here, next, vec3<bool>((j & 1u) != 0u, (j & 2u) != 0u, (j & 4u) != 0u));
        let h = hash(c.x ^ c.y ^ c.z ^ sown);
        let v = g - vec3f(f32(j & 1u), f32((j >> 1u) & 1u), f32(j >> 2u)) - 0.5 * three_of(h);
        let m = abs(v);
        let high = much * facet(h, v, sh).high;
        // Between a ball and a box, heavier or lighter, and lower or higher.
        let d = mix(length(v), 1.25 * max(m.x, max(m.y, m.z)), BOXY) + VARIES * bitcast<f32>(((h * 2654435769u) >> 9u) | 0x3f800000u) + LOWER * high;
        if (d < near.x) { near = vec2f(d, near.x); other = one; other_ = one_; one = vec4f(v, high); one_ = h; }
        else if (d < near.y) { near.y = d; other = vec4f(v, high); other_ = h; }
    }
    let off = 0.5 * (near.y - near.x) * sh.mean;
    // The first level takes the face alone. The finer ones only ask about the edge when it is near.
    if (fine == 0.0 || off * fine >= NEAR_JOINT) { return Pieces(one.w, 0.0, 0.0, off, 0u); }
    let across = normalize((one.xyz - other.xyz) / sh.piece);
    let kink = much * dot(facet(one_, one.xyz, sh).lean - facet(other_, other.xyz, sh).lean, across);
    return Pieces(one.w, one.w - other.w + off * kink, kink, off, one_ ^ other_);
}
// Columns: thick lava parts into those as it cools, a metre across and upright, each broken over where it likes. On a wall each is a rib, with a cleft on either side; on a tread they are a pavement, some higher than others.
const COLUMN = 5.0;             // cells of the size, across
const COLUMNS_IN = 3u;          // the size: cells of 25 cm
fn is_column(k: u32, bent: f32, sh: Shape) -> bool { return k == COLUMNS_IN && sh.columns > 0.0 && bent > 0.5 - sh.columns; }
// `upright`: the cosine of the angle between the way the ground faces and that along which they stand.
fn columns_at(q: vec3u, seed: u32, upright: f32, sh: Shape) -> Pieces {
    let wide = vec3u(COLUMN * (size_cell(COLUMNS_IN) * IN_A_METRE) * fits(sh, COLUMNS_IN));
    let w = wide.xy;
    let from_ = q.xy - w / 2u;
    let low = from_ / w;
    let g = vec2f(from_ % w) / vec2f(w) + 0.25;
    var near = vec2f(9.0);
    var who = vec2u(0u);
    for (var j = 0u; j < 4u; j++) {
        let o = vec2u(j & 1u, j >> 1u);
        let h = corner_hash(vec3i(bitcast<vec2i>(low + o), 0), seed);
        let d = length(g - vec2f(o) - 0.5 * vec2f(vec2u(h, h >> 10u) & vec2u(1023u)) / 1023.0);
        if (d < near.x) { near = vec2f(d, near.x); who = vec2u(h, who.x); } else if (d < near.y) { near.y = d; who.y = h; }
    }
    let off = 0.5 * (near.y - near.x);
    let rib = min(3.2 * off, 1.0);
    let round_ = 1.8 * smoothstep(0.50, 0.85, 1.0 - upright * upright) * (rib * (2.0 - rib) - 0.65);
    var out = vec2f(0.0);
    for (var j = 0u; j < 2u; j++) {
        let h = hash(who[j]);
        let lot = 2.0 * unit(hash2(slab_at(q.z + (h & 0xffffffu), wide.z * 5u / 2u, h), h)) - 1.0;
        out[j] = 0.9 * sh.out * lot * sqrt(abs(lot)) + round_;
    }
    return Pieces(out.x, out.x - out.y, 0.0, off * COLUMN, who.x ^ who.y);
}

// Near an edge or a step between two pieces, in cells of the level; `much`: how much of the rock is broken. A lattice rounds a step off over two of its cells to either side, by half of it at the line itself, and an edge
// by near half a cell for as much as the slope changes there. That much is given back at each finer level, so it comes out as sharp as the cells are small. Before, edges stayed as round as at the level that made them, and
// rock looked melted. And some joints stand open, but not where rock is whole, and not between pieces a hand wide and less: those were pocks.
const REACHES = 1.1;            // cells: a level moves the ground no further
fn in_all(out: f32) -> f32 { return clamp(out, -1.9, 2.2); }       // both sizes and their open joints together: bricks further than BAND or STANDS (emit.wgsl) from the ground are never made
const NEAR_JOINT = 2.2;
const OPENS = 0.7;
const ROUNDED = 0.467;          // the mean distance from its middle of what lies under one weight, as a share of the cell of the level before
fn at_joint(p: Pieces, off: f32, bent: f32, much: f32, fine: f32, sh: Shape, opens: f32) -> f32 {
    if (off >= NEAR_JOINT) { return 0.0; }
    let open = much * much * smoothstep(1.0 - sh.crack, 1.0, unit(hash(p.pair)) + 0.4 * bent);
    let near = 1.0 - off / NEAR_JOINT;
    return clamp((0.5 * sh.sharp * fine * p.step + ROUNDED * p.kink) * near * near, -REACHES, REACHES) - opens * open * (1.0 - smoothstep(0.3, 1.1, off));
}
// What a level does to the ground there for one size of splinter, in its cells: outwards is more than nothing. `joints`: of that size, the way they run there. `bent` and `whole`: the size's two waves.
fn size_out(joints: Ways, sh: Shape, s: Spot, level: u32, k: u32, bent: f32, whole: f32, face: vec3f) -> f32 {
    let much = broken_so(sh, k, level, whole);
    if (much <= 0.0) { return 0.0; }
    let stage = level - BLOCKS_FROM - 2u * k;
    let fine = f32(1u << stage);        // of the level's cells in one of the size's
    let aside = JOINTS_BEND * abs(bent) * size_cell(k) * fits(sh, k);
    let q = vec3u(across_way(joints.a, s, -aside.x), across_way(joints.b, s, aside.y), across_way(joints.c, s, aside.z));
    var p : Pieces;
    if (k == COLUMNS_IN) { p = columns_at(q, 881u, dot(vec3f(joints.c), face) / (WAY * fits(sh, k).z), sh); p.here *= much; p.step *= much; }
    else { p = pieces_at(q, k, 841u + 4u * k + u32(bent > 0.0), sh, select(fine, 0.0, stage == 0u), much); }
    if (stage == 0u) { return clamp(p.here, -REACHES, REACHES); }
    return at_joint(p, p.off * fine, bent, much, fine, sh, OPENS * (1.0 - small(k)));
}

// One potential fossil or spire per 128 m square. Position, size, preservation and
// isolation depend on the site. The same centre is used to paint the cut end.
struct Relic { p: vec2f, width: f32, lot: f32, phase: f32 }
fn relic_at(w: Ways, s: Spot, form: u32) -> Relic {
    let at = vec2u(across_way(w.a,s,0.0),across_way(w.b,s,0.0));
    let cell = at >> vec2u(21u);
    let seed = hash2(cell.x + 11717u*cell.y, 4111u);
    let pocket = unit(hash2((cell.x>>2u) + 16001u*(cell.y>>2u),4199u));
    let chance = 0.008 + 0.32*smoothstep(0.58,0.92,pocket);
    let keep = select(chance,0.003,form==5u);
    if (unit(seed) >= keep) { return Relic(vec2f(128.0),0.0,0.0,0.0); }
    let p = vec2f(at & vec2u(0x1fffffu))/IN_A_METRE - 64.0
        - 47.0*(vec2f(unit(hash(seed+1u)),unit(hash(seed+2u)))-0.5);
    let size = unit(hash(seed+3u));
    return Relic(p,mix(12.0,24.0,size),unit(hash(seed+4u)),6.2831853*unit(hash(seed+5u)));
}

// The five folds of the tree's foot bend as they spread along the ground.
// Radius and height fall off independently, so each becomes a narrow raised spur.
fn buttress_at(a: f32, r: f32, site: Relic) -> vec2f {
    let v = max(0.0,r-0.64*site.width);
    let run = min(38.0,site.width+21.0+4.0*sin(a*3.0+site.phase));
    let bend = 0.052*v + 0.41*sin(2.0*a+site.phase+v*0.14);
    let phi = 5.0*a + site.phase + 0.48*sin(3.0*a) + bend;
    let off = r * sqrt(max(0.0,2.0-2.0*cos(phi))) * 0.2;
    let t = smoothstep(0.87*site.width,run,r);
    let width = mix(0.24*site.width+1.85,1.18,t);
    return vec2f(min(width-off,run-r),1.0-t);
}
fn splinter(a: f32, phase: f32) -> f32 {
    return smoothstep(-0.36,0.24,sin(5.0*a+phase)+0.58*cos(9.0*a)+0.27*sin(17.0*a-phase));
}
