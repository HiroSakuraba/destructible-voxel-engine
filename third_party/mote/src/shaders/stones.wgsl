// WHY: stones of every size, from boulders to grit, by one rule. Stones come in classes, one for each level
// of bricks, and a class is scattered on a grid of its own: a place, a size, a lean and a tint for each grid
// cell, worked out from the cell's numbers alone. So every brick that meets a stone finds the same stone.
//
// A class first shows at its own level, where its stones are about two cells in radius, half sunk. For three
// levels it is a true shape beside the ground. Then the ground swallows it (refine.wgsl), and from there on it
// gets finer detail like any other ground. Classes too small to show are still seen as a tint: see `skin`.

const BIGGEST  = 17u;           // radius up to 5 m
const SMALLEST = 28u;           // radius from 1.3 mm
const SWALLOWED = 3u;           // levels after its own at which the ground takes a class in
const APART    = 8;             // grid, in cells of the class's own level: four places along a brick of the level before
const LEAST_R  = 1.4;           // radius, in the same cells
const MOST_R   = 3.0;
const STAND    = 1.9;           // cells a new stone may stand out of the ground at most
const HIGHEST  = 8.0 * STAND;   // and one just before the ground swallows it, three levels later
const ROOM_    = 80u;           // stones in a list
const ROOM_FAR = 36u;           // of these, for large ones
const PERCHED  = 0.15;          // of the stones that would lie on a larger one, this share does
const COVERS   = 0.16;          // of the ground, if every place of one class is taken

struct Stone {                  // lengths in cells of the brick, measured from its corner
    at    : vec3f,
    bound : f32,                // no part is further from `at`
    x     : vec3f,              // three rows that turn the stone into a ball of radius 1
    power : f32,                // 2: round. 4: a block with rounded edges. 18: with sharp ones
    y     : vec3f,
    look  : u32,                // its rock, 8 bits (rocks.wgsl), and a number of its own for its tint
    z     : vec3f,
    size  : u32,                // its class
    cuts  : vec4u,              // four faces where it has broken: which way each looks, in the ball, and one over twice how far out it is
}
fn rock_in(look: u32) -> u32 { return look & 255u; }
fn shade_in(look: u32) -> f32 { return f32(look >> 8u) / 16777216.0; }
struct List {                   // of one brick being made: the job that makes it, and the stones that touch it
    job   : Job,
    near  : u32,                // from the front: stones that still have a shape of their own
    far   : u32,                // from the back: larger ones, long part of the ground, kept for their colour
    lost  : u32,
    kids  : u32,                // of a brick that is split: the first list of its children, and how many, from bit 16
    stones : array<Stone, ROOM_>,
}

struct Part { lean : array<i32, 3>, low : array<i32, 3>, high : array<i32, 3> }     // of a chunk: its normals summed up, and how far its splats reach
const BEDS_KEPT = 16u;          // of each kind, round the one that the ground cuts in the brick's middle
struct Made {                   // what refine.wgsl and the steps of emit.wgsl leave for each other, of each brick being made
    // The waves of the land that are long beside the brick, at its corners. See `Land`, field.wgsl: relief, dryness, tone, folds; the
    // kind of rock, and how rocky; blotches, moss, ripples, patches of stones.
    lands : array<vec4f, 8>,
    kinds : array<vec4f, 8>,
    tints : array<vec4f, 8>,
    sorts : array<vec4f, 8>,    // the province of rock, the two sums for lichen, `wander`
    clumps : array<f32, 8>,     // the sum for tussocks
    beds  : array<u32, 144>,    // `bed_in`, emit.wgsl
    // For each block of 4 x 4 x 4 cells a bit for each of the first 32 stones that a splat of it can meet, with all the way it
    // may be pulled and slide: of those with a shape of their own, then of the larger ones. Two threads write the two halves, and
    // one part of a vector cannot be written alone on every card.
    touching : array<array<u32, 2>, 64>,
    chunks : array<u32, 8>,
    parts : array<Part, 8>,
    count : u32,                // of its splats
    rock  : u32,                // 1: has beds. 2: with a fault in them
    deep  : f32,                // how deep the ground in its middle lies in the beds, metres
    spare : u32,
    hollows : array<vec4f, 8>,  // `hollow_in`, scree.wgsl
}
// What a brick keeps of its stones once it is split, so that nobody needs its field for them (field.wgsl).
const ON_IT = 28u;              // room for those that stand on it. The most counted was 23
const GROWN = 5u;               // and for those its field was made with. In 0.9 million fields it was never more than 4
const CLEARED = 24u;              // and for those that rock was not broken under
struct Stand {                  // one that stands on its ground, of the class one level finer. In cells of the class
    at    : vec3f,              // where, from the corner of its grid cell
    r     : f32,                // its radius
    n     : vec3f,              // the way the ground faces there
    sort  : u32,                // its rock, 8 bits, and how fresh its edges are, 8 bits
}
struct Stock {                  // of a family's parent
    there : vec2u,              // which of its 64 grid cells hold one, in the order they are kept
    grown : u32,
    lost  : u32,                // for want of room
    stands : array<Stand, ON_IT>,        // not packed: rounded to 16 bits, 41 holes at your feet where these leave 28
    stones : array<Stone, GROWN>,       // as they were in the list its field was made with
    balls : array<vec2u, CLEARED>,        // and those that had a shape of their own yet, only where they were: `packed_ball`
    ball_count : u32,
}

// Distance to a stone in cells, and the way out.
//
// Three pairs of sides and four broken faces, and one number that says how sharply they meet: how far p lies towards each of them, in parts
// of the way out to it, all to the same power and summed. With 2 the sum is a ball, whatever the faces; with 9 it is nearly the greatest of
// them, and the stone a block with corners knocked off. Worn or fresh, plate or block, all are one formula, and none is hollow anywhere.
fn stone_at(s: Stone, p: vec3f) -> vec4f {
    let d = p - s.at;
    let q = vec3f(dot(s.x, d), dot(s.y, d), dot(s.z, d));
    let c0 = unpack4x8snorm(s.cuts.x); let c1 = unpack4x8snorm(s.cuts.y); let c2 = unpack4x8snorm(s.cuts.z); let c3 = unpack4x8snorm(s.cuts.w);
    let out_ = 2.0 * vec4f(c0.w, c1.w, c2.w, c3.w);
    let b = max(out_ * vec4f(dot(c0.xyz, q), dot(c1.xyz, q), dot(c2.xyz, q), dot(c3.xyz, q)), vec4f(0.02));
    let a = max(abs(q), vec3f(0.02));        // to the 18th power that is still a number
    let w = pow(a, vec3f(s.power - 1.0));
    let v = pow(b, vec4f(s.power - 1.0));
    let sum = dot(w, a) + dot(v, b);
    let k = pow(sum, 1.0 / s.power);
    let u = v * out_;
    let g = (w * select(vec3f(-1.0), vec3f(1.0), q >= vec3f(0.0)) + c0.xyz * u.x + c1.xyz * u.y + c2.xyz * u.z + c3.xyz * u.w) * (k / sum);
    let out = s.x * g.x + s.y * g.y + s.z * g.z;
    let l = length(out);
    let near = vec4f(out / l, (k - 1.0) / l);
    // That is how far p lies past the surface, times how squarely the surface faces p. Beside the rim of a plate it says next to nothing,
    // and then the ball around the stone knows better.
    let away = length(d);
    if (away - s.bound > near.w) { return vec4f(d / away, away - s.bound); }
    return near;
}

// How far from its centre a stone can still be nearer than `than`: beyond this `stone_at` need not be asked, and it is the
// dearest thing in making ground. No part of a stone lies further out than its bound, and the bound's ball is never further than the stone.
fn stone_within(bound: f32, than: f32) -> f32 { return bound + 0.02 + than; }

// A stone is set on the ground as it is one level before its own. The levels after that broke the rock under it, and where a piece lay back or a joint opened there it hung in the air, by as much as it was
// large. So from its own level on nothing is broken out or cut in where it stands, nor right round it: while it has a shape of its own that is a ball round it, and afterwards the stone itself. The ball is
// kept in two words with the field (`Stock`), and all who make that field read it from those: so it comes out the same to the bit.
fn keeps_off(size: u32, level: u32) -> bool { return size <= level; }
fn packed_ball(at: vec3f, bound: f32) -> vec2u { return vec2u(pack2x16snorm(at.xy / BALL_IN), pack2x16snorm(vec2f(at.z, bound) / BALL_IN)); }
fn unpacked_ball(b: vec2u) -> vec4f { return vec4f(unpack2x16snorm(b.x), unpack2x16snorm(b.y)) * BALL_IN; }
const BALL_IN = 32767.0 / 256.0;        // cells. So a step of it is a 256th of one, and a ball lies in two neighbours, 16 cells apart, on the same step. With 128 it was a hair off, and rounded once more to a fifteenth how much is broken jumped there
const CLEAR_OF = 1.5;           // cells round it, over which it begins again
fn off_ball(b: vec2u, p: vec3f) -> f32 { let s = unpacked_ball(b); return smoothstep(0.0, CLEAR_OF, length(p - s.xyz) - s.w); }

// How sharply a stone bends at a point of its surface, 1 / radius in cells: the sharper of its two ways.
fn stone_bend(s: Stone, p: vec3f) -> f32 {
    let step = 0.12 * s.bound;
    var n = vec3f(0.0);
    var side = n;
    var other = n;
    var most = -4.0;
    for (var k = 0u; k < 3u; k++) {         // the way out there, and a step aside to either
        let out = stone_at(s, p + side * step).xyz;
        if (k == 0u) {
            n = out;
            let two = beside(n);
            side = two[0]; other = two[1];
        } else {
            most = max(most, dot(out - n, side));
            side = other;
        }
    }
    return clamp(most / step, 0.0, 1.0);
}

// How many of the places of a class are taken, by the kind of ground. Moss hides small ones, snow all but the largest.
// In two steps, for the first is the same for every class: how much of the ground is moss, what the bare part of it holds of
// any class, and how much is snow.
fn stone_grounds(rock: f32, sand: f32, snow: f32) -> vec3f {
    let white = smoothstep(0.80, 1.05, snow);
    return vec3f((1.0 - white) * (1.0 - sand) * (1.0 - rock), (1.0 - white) * mix(0.75 * rock, 0.22, sand), white);
}
fn stone_kinds(size: u32) -> vec3f {
    let i = f32(size);
    return smoothstep(14.5, 24.0, i) * vec3f(0.30 * (1.0 - smoothstep(24.5, 27.5, i)), few_houses(size), 0.35 * (1.0 - smoothstep(19.5, 22.5, i)));
}
// Of stones as large as a car or a house few lie where the rock comes through. It is in blocks of that size itself there, with true edges, and nothing is broken out right round a stone (`keeps_off`): so each lay
// in a bay of the wall behind it that looked melted, and a wall of granite was half loaves.
fn few_houses(size: u32) -> f32 { return select(1.0, 0.2, size < 19u); }
fn stone_share(size: u32, rock: f32, sand: f32, snow: f32) -> f32 { return dot(stone_kinds(size), stone_grounds(rock, sand, snow)); }
// How rocky it is, as a class of stones takes it. Large ones lie where the rock comes through; gravel has been carried about since. With all of them by
// the one wave that says where rock is, it lay in round spots of 16 m. `mean`: how rocky it is there on the whole.
fn rock_for(size: u32, rock: f32, mean: f32) -> f32 { return select(rock, calm_rock(rock, mean), size > 22u); }
fn calm_rock(rock: f32, mean: f32) -> f32 { return mean + 0.15 * (rock - mean); }
// No kind of ground has more of them than this. A thousandth is added for rounding: what this refuses, `stone_share` would.
fn most_share(size: u32) -> f32 { return 0.75075 * smoothstep(14.5, 24.0, f32(size)); }
// Not every rock breaks into stones of every size: how often one of a class is there, of the times it could be.
fn often(small: f32, large: f32, size: u32) -> f32 { return mix(large, small, smoothstep(19.0, 24.0, f32(size))); }
// On a fan of rubble (`fans_of`, rocks.wgsl) every place is taken, by large ones where it runs out and by small ones where it begins. `share`: how many there would be without it. `level`: how level the ground is.
fn on_fans(share: f32, size: u32, fan: f32, level: f32) -> f32 {
    if (fan <= 0.0) { return share; }
    let foot = smoothstep(0.80, 0.93, level);
    return mix(share, most_share(size) * mix(mix(1.0, 0.35, foot), mix(0.25, 1.0, foot), 1.0 - smoothstep(20.0, 23.5, f32(size))) * few_houses(size), fan);
}
// Stones lie in patches, thick here and hardly one there. With half as much between the two a meadow had them strewn over it as evenly as confetti.
const PATCH_BITS = ROOT_BITS + 2u;
fn patch_of(n: f32) -> f32 { return clamp(1.0 + 3.2 * n, 0.0, 2.0); }
fn stone_patch(s: Spot, size: u32) -> f32 { return patch_of(noise_in(s, PATCH_BITS - size, 400u + size)); }       // in waves of 64 of its cells

// Where in its grid cell the stone of a class begins, before it is let down onto the ground (gather.wgsl); and how large it is, in cells.
struct Start { at : vec3f, up : vec3f, seed : u32, last : u32 }     // in cells of the class, from the grid cell's corner. And its first and last random number
fn start_in(c: vec3i, size: u32) -> Start {
    let seed = corner_hash(c, 700u + size);
    let a = hash(seed); let b = hash(a); let d = hash(b);
    let start = vec3f(unit(a), unit(b), unit(d)) * f32(APART);
    return Start(start, normalize(metres(Spot(c << vec3u(ROOT_BITS - 1u - size), start * cell_size(size)))), seed, d);
}
fn radius_in(s: Start) -> f32 { let e = hash(s.last); return mix(LEAST_R, MOST_R, unit(e) * unit(hash(e))); }
