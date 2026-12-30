// WHY: the book-keeping of the ground, all of it on the card. A node is a brick that exists. Its children
// are a family of eight nodes, side by side, made together in one frame.
//
// Three things are handed out from stacks of free places: families, fields and chunks of 64 splats. A brick keeps its
// field only while one of its children is split, or a walker is about to need it (`under_foot`, choose.wgsl): a third of
// those with children. The others let it go, and it is made again when a child splits: always in one step from its
// parent's, which is kept, and from the stones it was made with, which are written down (`Stock`, stones.wgsl), so it comes
// back the same to the bit. HYowshi's idea (pull request 5). That is what leaves room for the ground in every direction.

override FAMILIES : u32 = 1024u;
override FIELDS   : u32 = 1024u;
override CHUNKS   : u32 = 1024u;
override MOST_KIDS : u32 = 3072u;    // bricks made in a frame, at most
override MOST_SPLITS : u32 = 384u;   // and bricks split. The jobs of those lie behind the bricks', then those of the fields made again

const ROOT_COUNT = 64u;
const BUILT = 1u;       // node state
const OPEN  = 2u;       // its children are drawn in its place
const HIDDEN = 4u;      // below the skyline: kept coarser on purpose
                        // bits 8 to 15: eighths in which a finer surface can appear
struct Node {
    at     : vec3i,     // its place among the bricks of its level
    level  : u32,
    parent : u32,       // node, or NONE
    kids   : u32,       // family, or NONE
    field  : u32,       // or NONE
    state  : u32,
    born   : f32,       // seconds
    slide  : f32,       // 0: looks like its parent. 1: looks like itself
    kin    : u32,       // of its children, a bit for each: is it open? And from bit 8: does it have children itself?
    spare  : u32,
}

struct Job {            // one field to make
    target_ : u32,      // where it goes
    source  : u32,      // the parent's field, or NONE for a root
    octant  : u32,
    level   : u32,
    at      : vec3i,
    node    : u32,
}

struct Control {
    families : atomic<i32>,     // free places
    fields   : atomic<i32>,
    chunks   : atomic<i32>,
    splits   : atomic<u32>,     // jobs this frame
    kids     : atomic<u32>,
    left     : atomic<i32>,     // families still allowed in the last bucket
    bar      : u32,             // the last bucket served
    waiting  : u32,             // families wanted but not made
    keep     : f32,             // families needed less than this are let go
    strain   : f32,             // above 1 when even that is not enough
    made     : u32,             // families since the start
    dropping : atomic<u32>,     // families already unwanted and on their way out
    wish     : array<atomic<u32>, 64>,      // families wanted, by how badly
    again    : atomic<u32>,     // fields to make again this frame
    room     : f32,    // smallest fraction free in any store last frame
    spare1   : u32,
    spare2   : u32,
    stacks   : array<u32>,      // the free places: families, then fields from FAMILIES, then chunks from FAMILIES + FIELDS
}

const CRAG_NEED = 1.13;         // strata walls and benches move a cell by three of its widths, smooth soil by a seventh: they enter sooner

// Ground seen at a shallow angle is pressed flat: its cells are far thinner on screen than wide. They may
// be wider then, down to about half the detail. `slope_allows` says by how much, from the brick's normals:
// where two faces meet at a bedded ledge (`uneven > 0.38`), the bench top is never blurred for the wall beside it;
// and rocky strata ask for their detail sooner, before and across the levels that cut them.
fn slope_allows(page: Page, spot: vec3f) -> f32 {
    let rel = spot - from_eye(F, page.origin) - page.centre;
    let away = length(rel);
    if (page.count == 0u || away < 2.0 * page.reach) { return 1.0; }
    let bedded = f32((page.owner >> 24u) & 15u) / 15.0;
    let crag = (f32(page.owner >> 28u) / 15.0) * smoothstep(2.0 * page.reach, 4.0 * page.reach, away);
    let boost = 1.0 + (CRAG_NEED - 1.0) * crag;
    let bench = 0.50 * bedded * smoothstep(0.32, 0.65, page.uneven);
    let facing = clamp(dot(rel, page.axis) / away + 0.8 * page.uneven + bench + 0.15 * crag, 0.12, 1.0);
    return boost * pow(facing, 0.3);
}

// How many times too large a brick's cells look from `spot`, before the slope. Above 1 it should be split.
//
// Ground that streams past is not asked for detail nobody can see: while the picture of a brick moves more
// than 32 of its cells in a hundredth of a second, finer ones would be gone before they were made. It counts
// the sideways speed only, so ground straight ahead stays sharp. Walking does not reach it.
fn too_large(at: vec3i, level: u32, spot: vec3f, strain: f32) -> f32 {
    let h = cell_size(level);
    let half_ = 8.0 * h;
    let middle = from_eye(F, corner_of(at, level)) + half_ - spot;
    let off = abs(middle) - half_;
    let per_metre = F.focal / max(length(max(off, vec3f(0.0))), 0.15);
    let towards = normalize(middle + vec3f(1e-5));
    let sideways = length(F.speed - towards * dot(F.speed, towards));
    // Prepare the grain on approach. Keep the original budget at flight speed.
    let near = smoothstep(17.0,21.0,f32(level)) * (1.0-smoothstep(6.0,52.0,length(F.speed)));
    let need = h * per_metre / max(F.detail * strain * (1.0-0.14*near), sideways * 0.01 * per_metre / 32.0);
//! tree-begin
    // A 10 pixel high crown can be narrower than one cell. At the limb
    // ordinary 16 km cells lose it altogether. Keep the 1 km field where
    // the trunk can show, down to 512 m once its forks separate. All of
    // choose, slide and show use this rule. Splat density still falls normally.
    if (level <= 8u && need < 4.0 && -dot(F.middle,TREE_UP) + 0.24*(abs(dot(F.middle,TREE_NORTH))+abs(dot(F.middle,TREE_EAST))) > 6200000.0) {
        let offset = abs(tree_local(middle+spot-F.middle)-vec3f(6445000.0,0.0,0.0)) - 1.74*half_;
        let gap = max(offset - vec3f(86000.0,118000.0,64000.0), vec3f(0.0));
        let weight = 1.0 - smoothstep(0.0, half_ * 1.8, length(gap));
        let height = 136000.0 * per_metre;
        let seen = select(smoothstep(2.0,6.0,height),smoothstep(14.0,36.0,height),level == 8u);
        return max(need, 4.0 * seen * weight / strain);
    }
//! tree-end
    return need;
}

// Is a ball in the picture, or nearly? Asked by those who want finer ground and by those who count what is late.
fn in_sight(rel: vec3f, reach: f32, ahead: vec3f) -> bool {
    let away = length(rel);
    if (away < reach * 1.5) { return true; }
    let corner = atan(length(vec2f(F.width, F.height)) * 0.5 / F.focal);
    return acos(clamp(dot(rel, ahead) / away, -1.0, 1.0)) < corner + asin(min(1.0, reach / away)) + 0.08;
}
