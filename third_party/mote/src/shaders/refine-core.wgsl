// WHY: what the two programs that make a brick, refine.wgsl and refine-plain.wgsl, must agree on to the bit: a brick made by one lies beside bricks made by the other, and a last bit apart is a crack.
// So every formula of a weight stands here, once. What each asks of it reads from stores of the program's own: `src`, the parent's weights; `waves`, slopes of the waves along the rows; `wide`, the wide
// waves at the corners; and `made`.

const ROWS  = 361u;             // of weights in a brick: SIDE * SIDE
const GROUP = 192u;             // threads: 181 make rows, two each
const HALF  = 182u;             // rows per half of a brick that two groups make (even: zero cross-workgroup seam)
// How far a weight lies between the corners of its brick, along one side. All three layers that two bricks share, 0 to 2 and 16 to 18, count as the face itself: each brick has corners of its own on the far side, and reckoned
// from those the two came to different values in the outer layers. For waves of kilometres that was a hair, but which way broken rock faces, or whether a stone is near, changes from one corner to the next, and
// whether a block has fallen out hangs on it. One flew over steps of 5 to 30 cells between bricks that nothing covered.
fn between_corners(i: u32) -> f32 { return clamp((f32(i) - 2.0) / 14.0, 0.0, 1.0); }
fn on_side(yz: vec2u) -> vec2f { return clamp((vec2f(yz) - 2.0) / 14.0, vec2f(0.0), vec2f(1.0)); }
const NEAR  = 4.0;              // cells of the parent: further from the surface no detail will ever matter

const SMOOTH = 18u;
//! tree-begin
fn fine_bark(origin: vec3i, x: u32, yz: vec2u, level: u32) -> vec2f {
    if (level>25u || !near_tree_grid(origin)) { return vec2f(0.0,1.0); }
    let offset = (vec3i(vec3u(x,yz))-1)*(1 << (ROOT_BITS-4u-level));
    return bark_relief(Spot(origin+offset,vec3f(0.0)),level);
}
//! tree-end
const RUNS = array<vec2u, 7>(vec2u(0u), vec2u(12u, 91u), vec2u(11u, 92u), vec2u(17u, 61u), vec2u(14u, 62u), vec2u(12u, 63u), vec2u(10u, 33u));
const FOLD_BITS = ROOT_BITS + 6u;       // less the level: folds at least so long, in bits, are taken from a brick's corners where its beds are cut. What emit.wgsl is given of them for the colours goes by `folds_from`, which is not so strict
const ROCK_SMOOTH = 22u;        // a brick is a metre wide, the shortest wave 8
const CLAY_FROM = 20u;          // a brick is 4 m wide, the shortest wave 64

// What waits for one of the two programs, an entry for each group of threads: the brick's list, and in the top bit which half of its rows, where two groups share one.
const OTHER_HALF = 0x80000000u;
struct RefineQueue { x : atomic<u32>, y : u32, z : u32, pad : u32, list : array<u32> }
struct RefineQueueRead { x : u32, y : u32, z : u32, pad : u32, list : array<u32> }

fn middle_of(job: Job) -> vec3i { return corner_of(job.at, job.level) + (1 << (ROOT_BITS - 1u - job.level)); }
fn slipped(y: f32, z: f32) -> f32 { return select(0.0, SLIPS.x, y > 0.06) + select(0.0, SLIPS.y, z > -0.05); }

// A wave along a row of weights. Within a cell of its lattice only x changes, so what the slopes round the row come to is
// worked out once for the cell, at its end before and its end behind: how the wave rises along x there, and the rest. The same
// as `noise` (field.wgsl), summed in another order.
struct Run { before : vec2f, behind : vec2f }
fn fade(t: f32) -> f32 { return t * t * t * (t * (t * 6.0 - 15.0) + 10.0); }
fn between(run: Run, t: f32) -> f32 {
    return mix(run.before.x * t + run.before.y, run.behind.x * (t - 1.0) + run.behind.y, fade(t));
}
// The four slopes round a row at one end of a cell, weighed by how near each is. `f`: where the row runs between them.
fn across(ways: vec4u, f: vec2f) -> vec2f {
    let n = ways & vec4u(15u);
    let a = select(vec4f(1.0), vec4f(-1.0), (ways & vec4u(16u)) != vec4u(0u));
    let b = select(vec4f(1.0), vec4f(-1.0), (ways & vec4u(32u)) != vec4u(0u));
    let y = vec4f(f.x, f.x - 1.0, f.x, f.x - 1.0);
    let z = vec4f(f.y, f.y, f.y - 1.0, f.y - 1.0);
    let along = select(vec4f(0.0), a, n < vec4u(8u));
    let rest = select(a * y + b * z, b * select(z, y, n < vec4u(4u)), n < vec4u(8u));
    let w = vec2f(fade(f.x), fade(f.y));
    let share = vec4f((1.0 - w.x) * (1.0 - w.y), w.x * (1.0 - w.y), (1.0 - w.x) * w.y, w.x * w.y);
    return vec2f(dot(along, share), dot(rest, share));
}
// Where a place of whole steps lies in the lattice of a wave, as `noise_in` has it.
struct Cell { at : vec3i, t : vec3f }
fn cell_in(at: vec3i, bits: u32, seed: u32) -> Cell {
    let f = vec3f(at & vec3i((1 << bits) - 1)) / f32(1u << bits) + fract(f32(seed) * vec3f(0.618, 0.414, 0.732));
    let whole = floor(f);
    return Cell((at >> vec3u(bits)) + vec3i(whole), f - whole);
}
// Any wave, in a coarse brick: its slopes are asked for on the way. Takes it on to the weight at `at` and gives how far along its
// cell that lies.
struct Walk { run : Run, cell : i32 }
const NOWHERE = -2147483647;
fn run_on(walk: ptr<function, Walk>, at: vec3i, bits: u32, seed: u32) -> f32 {
    let here = cell_in(at, bits, seed);
    if (here.at.x != (*walk).cell) {
        if (here.at.x == (*walk).cell + 1) { (*walk).run.before = (*walk).run.behind; } else { (*walk).run.before = across(ways_at(here.at, seed), here.t.yz); }
        (*walk).run.behind = across(ways_at(here.at + vec3i(1, 0, 0), seed), here.t.yz);
        (*walk).cell = here.at.x;
    }
    return here.t.x;
}
fn ways_at(c: vec3i, seed: u32) -> vec4u {
    return vec4u(slope_of(c, seed), slope_of(c + vec3i(0, 1, 0), seed), slope_of(c + vec3i(0, 0, 1), seed), slope_of(c + vec3i(0, 1, 1), seed));
}
// One of `RUNS` along a row, from the slopes kept: in cell c, counted from the one where the brick begins.
fn kept_run(wave: u32, c: u32, from_: vec3i, steps: i32, yz: vec2u) -> Run {
    let whole = cell_in(from_, RUNS[wave].x, RUNS[wave].y).at.yz;
    let here = cell_in(from_ + vec3i(0, vec2i(yz) * steps), RUNS[wave].x, RUNS[wave].y);
    let o = 25u * wave + dot(vec2u(here.at.yz - whole), vec2u(1u, 5u));
    let ways = vec4u(waves[o], waves[o + 1u], waves[o + 5u], waves[o + 6u]) >> vec4u(6u * c);
    return Run(across(ways & vec4u(63u), here.t.yz), across((ways >> vec4u(6u)) & vec4u(63u), here.t.yz));
}

// The parent's weights on a row of the child's, at two of its own places along it. Even lattice points (`odd` 1) sit on a parent's
// point: 1 6 1 over 8. Odd ones between two: 1 1 over 2. There the third counts for nothing, and lies beyond the last at
// the brick's edge.
fn parents_at(two: u32, yz: vec2u) -> vec2f {
    let odd = yz & vec2u(1u);
    let first = two + 6u * ((yz.x >> 1u) + 11u * (yz.y >> 1u));
    let share = select(vec3f(0.5, 0.5, 0.0), vec3f(0.125, 0.75, 0.125), odd.x == 1u);
    let deep = select(vec3f(0.5, 0.5, 0.0), vec3f(0.125, 0.75, 0.125), odd.y == 1u);
    var r = deep.x * parents_in(first, share, odd.x) + deep.y * parents_in(first + 66u, share, odd.x);
    if (odd.y == 1u) { r += deep.z * parents_in(first + 132u, share, odd.x); }
    return r;
}
fn parents_in(o: u32, share: vec3f, odd: u32) -> vec2f {
    var r = share.x * unpack2x16float(src[o]) + share.y * unpack2x16float(src[o + 6u]);
    if (odd == 1u) { r += share.z * unpack2x16float(src[o + 12u]); }
    return r;
}

// The parent's surface at a weight of a row, in cells of the child, which are half as long. `p` holds four of the parent's weights and
// goes on with x.
fn parents_begin(yz: vec2u) -> vec4f { return vec4f(parents_at(0u, yz), parents_at(1u, yz)); }
fn parent_step(p: ptr<function, vec4f>, x: u32, yz: vec2u) -> f32 {
    if (x > 0u && (x & 3u) == 0u) { *p = vec4f((*p).zw, parents_at((x >> 2u) + 1u, yz)); }
    let q = select((*p).xyz, (*p).yzw, (x & 2u) != 0u);
    return select(q.x + q.y, 0.25 * (q.x + q.z) + 1.5 * q.y, (x & 1u) == 1u);
}

// The octave of detail that this level adds, along a row.
struct Own { ways : vec4u, t : vec2f, run : Run }
fn own_begin(yz: vec2u) -> Own {
    let i = yz + 7u;
    let o = (i.x >> 3u) + 5u * (i.y >> 3u);
    return Own(vec4u(waves[o], waves[o + 1u], waves[o + 5u], waves[o + 6u]), vec2f(i & vec2u(7u)) / 8.0, Run(vec2f(0.0), vec2f(0.0)));
}
fn own_step(own: ptr<function, Own>, x: u32) {
    if (x != 0u && (x & 7u) != 1u) { return; }
    let ways = (*own).ways >> vec4u(6u * ((x + 7u) >> 3u));
    (*own).run = Run(across(ways & vec4u(63u), (*own).t), across((ways >> vec4u(6u)) & vec4u(63u), (*own).t));
}
fn own_at(own: Own, x: u32) -> f32 { return between(own.run, f32((x + 7u) & 7u) / 8.0); }

// How deep in the beds the brick's middle lies.
fn deep_of(job: Job) -> f32 {
    // The weight in the middle, if it lies near the surface: only such are asked.
    let value = clamp(2.0 * unpack2x16float(src[362]).y, -8.0, 8.0);
    var d = altitude(Spot(middle_of(job), vec3f(0.0))) - value * cell_size(job.level) + slipped(wide[184], wide[185]);
    for (var j = 0u; j < 4u; j++) { d += FOLDS[j].y * wide[186u + j]; }
    return d;
}
// Has the rock beds here, and does a fault run through the brick? A weight lies up to a cell outside the corners.
fn rock_of(k: u32) -> u32 {
    var bedded = 0.0;
    var least = vec2f(1e9);
    var most = vec2f(-1e9);
    for (var c = 0u; c < 8u; c++) {
        let kind = kind_of(vec4f(wide[40u + c], wide[48u + c], wide[56u + c], wide[64u + c]));
        bedded = max(bedded, kind.x);
        least = min(least, kind.yz);
        most = max(most, kind.yz);
    }
    let zone = fault_zone(k) + 0.25 * (most - least);
    let clear = (least > zone) | (most < -zone);
    return select(0u, 1u, bedded > 0.0) | select(2u, 0u, all(clear)) | (u32(2.0 * slipped(wide[56], wide[64])) << 8u);
}
// What emit.wgsl needs of the wide waves, a corner of the brick at a time: `Made`, stones.wgsl.
fn keep_land(list: u32, job: Job, l: u32, relief: f32, kind: vec3f) {
    let spot = Spot(corner_of(job.at + vec3i(vec3u(l & 1u, (l >> 1u) & 1u, l >> 2u)), job.level), vec3f(0.0));
    let least = land_from(job.level);
    var tone = 0.0;
    var wander = 0.0;
    for (var j = 0u; j < 6u; j++) { if (WIDE[15u + j].x >= least) { tone += wide[120u + 8u * j + l]; wander += WANDERS[j] * wide[120u + 8u * j + l]; } }
    var fold = 0.0;
    for (var j = 0u; j < 4u; j++) { if (u32(FOLDS[j].x) >= folds_from(job.level)) { fold += FOLDS[j].y * wide[88u + 8u * j + l]; } }
    let rocky = select(0.0, wide[72u + l], WIDE[9].x >= least) + 0.4 * select(0.0, wide[80u + l], WIDE[10].x >= least);
    made[list].lands[l] = vec4f(relief, arid_of(spot, vec2f(wide[24u + l], wide[32u + l])), tone, fold);
    made[list].kinds[l] = vec4f(kind, rocky);
    made[list].sorts[l] = vec4f(wide[168u + l] + 0.5 * wide[176u + l], 0.0, 0.0, wander);
}

// Which way the ground of the parent faces at a corner of the brick. The bricks round that corner see the same weights there, so no seam comes of it.
fn from_parent(i: vec3u) -> f32 { let two = unpack2x16float(src[(i.x >> 1u) + 6u * (i.y + 11u * i.z)]); return select(two.x, two.y, (i.x & 1u) == 1u); }
fn faces_at(job: Job, l: u32) -> vec3f {
    let up = normalize(vec3f(corner_of(job.at, job.level)));
    if (job.source == NONE) { return up; }
    let i = vec3u(1u) + 8u * vec3u(l & 1u, (l >> 1u) & 1u, l >> 2u);
    let x = vec3u(1u, 0u, 0u); let y = x.yxy; let z = x.yyx;
    let rise = vec3f(from_parent(i + x) - from_parent(i - x), from_parent(i + y) - from_parent(i - y), from_parent(i + z) - from_parent(i - z));
    return normalize(rise + 1e-3 * up);
}
