//! uses field fossil forest stones blocks bands pans sand gravel refine-core
// WHY: makes a brick's field from its parent's. Cubic B-spline refinement is exact: without the detail
// the child holds the very same surface, which is why no seam or step can open between two levels.
//
// One workgroup makes a brick, and each of its threads makes two rows of weights from end to end. Along a row a wave of the
// ground costs little: it changes its shape only where the row passes into the next cell of the wave's lattice (`Run`). Asked for
// each weight by itself, as once, the waves took more than half of this pass. What only some bricks need has a loop of its own:
// in one loop for all, the plain ones waited for it at every weight. The coarse bricks, where a wave can be as short as a cell, are
// few and go through `rough_row`; the others through `ground_row`. Then comes what the rock is broken into, then the beds, if it has any here, then the stones.
//
// What breaks the rock asks for a hundred times as much as all else, and only for weights that lie close to the surface: of some rows that is
// all, of others none. Row by row, every thread waited for those with the most. So the rows only mark such weights (`marks`), and then all
// threads share them out evenly (`break_out`).

// `halves`: two groups a brick, each with half its rows. Of the bricks being split, and of the fields made again, a frame has too few to
// fill the card: what counts is how long one takes. Of their children it has enough.
// `kept`: for bricks that get splats, `made` gets what the wide waves come to at their corners.
// Which of both a brick is shows its place in `lists`: the children come first. Once these were two programs, and a first visit waited for both; they are as fast as one.
// For `main`, which only the checks run: which of `lists` comes first, and `halves` and `kept`.
override LIST_BASE : u32 = 0u;
override HALVES : bool = false;
override KEEP_LAND : bool = false;

@group(0) @binding(0) var<storage, read> lists : array<List>;          // each with its job
@group(0) @binding(1) var<storage, read_write> field : array<u32>;      // halves, two to a word
@group(0) @binding(2) var<uniform> F : Frame;
@group(0) @binding(3) var<storage, read_write> made : array<Made>;     // of those that are `kept`: for emit.wgsl
@group(0) @binding(5) var<storage, read> queue_in : RefineQueueRead;   // only referenced by `main_queued`; binding 4 reserved for check/again.ts `fresh`
@group(0) @binding(6) var<uniform> RULE : RockFigures;      // the first part of the figures of the rocks

// What the threads share here is all but full: see src/check/shared.ts for the margin in the 25 KB that the device is asked for (`SHARED_ROOM`, src/gpu/device.ts; the check of src/check/shared.ts counts them).

// The 11 x 11 x 11 parent weights needed, two to a word as they are stored: 6 words a row.
var<workgroup> src : array<u32, 726>;
var<workgroup> meets : atomic<u32>;             // is any of them near the surface from outside, from inside?
// The rows that the threads are at, as the bits of numbers. For a weight whose rock breaks: the number and how much each of two sizes breaks it, until `break_out`.
var<workgroup> line : array<u32, 3648>;
var<workgroup> marks : array<u32, GROUP>;       // a bit for each such weight of the row
var<workgroup> marked : array<atomic<u32>, 24>; // how many in each 16 rows, for either turn
var<workgroup> break_waves : array<u32, 64>;     // the slopes of four waves of the pieces at the 4 x 4 x 4 points of their lattices that a brick meets, none being shorter than 16 of its cells: `size_out` has two for each of the level's sizes
// Mountains, and how rocky it is, at the corners of the brick. Where the brick is small beside their waves that
// is enough for all points between: asking at each of them took twice as long as all the rest.
var<workgroup> wide : array<f32, 190>;          // the waves they come from: `WIDE`, field.wgsl, eight corners each; then six at the brick's middle
var<workgroup> corners : array<vec2f, 8>;
var<workgroup> loose : array<vec3f, 8>;         // how much of the ground is dried mud there (pans.wgsl), how much sand, and how strewn it is with broken rock: from level `CLAY_FROM` on
var<workgroup> facing : array<vec3f, 8>;        // which way the parent's ground faces there: what the rock is broken into turns away from that (blocks.wgsl)
var<workgroup> kinds : array<vec4f, 8>;        // of the rock, and its long folds: only where ledges are cut
// Of the stones on the list, a bit each: those that become ground here, and those the beds are kept off. Asked once for the
// brick: for each weight, the way through the whole list took a third of this pass.
var<workgroup> joining : array<atomic<u32>, 2>;     // by their place from the front
var<workgroup> in_beds : array<atomic<u32>, 3>;     // by their turn: from the front, then from the back
// The slopes of the detail's waves, at the 5 x 5 x 5 points of its lattice that a brick meets: a word holds a row, six bits each.
// Its waves are 8 cells long. From level `SMOOTH` on all other waves are as long at least, and the same is kept of those of `RUNS`:
// how rocky it is, then the folds and the ripples of the beds. How long they are, in bits, and their seeds.
var<workgroup> waves : array<u32, 175>;

fn joint_for(kind: u32, k: u32, own: bool, turn: u32) -> Ways {
    return joints_of(ways, RULE.shapes[kind], k, turn);
}

var<workgroup> nearness : array<atomic<u32>, 8>;     // how near the corners the nearest of the large stones lies that break by now: `to_stone`
var<workgroup> leans : array<vec2f, 8>;            // how the land rises on the whole there, along the joints and square to them (`land_along`)
var<workgroup> soils : array<f32, 8>;              // and how deep soil lies, where a meadow closes
var<workgroup> sorts : array<vec3f, 8>;             // which province of rock the corners lie in, and how layered it is there
var<workgroup> ways : Ways;     // one orientation for the whole brick
// A continuous spur in the existing distance field. One of three sizes
// per region. A rejected site never cuts into the ground at finer levels.
struct Headland {
    origin: vec3i, scale: f32,
    up: vec3f, width: f32,
    across_: vec3f, deep: f32,
    through: vec3f, height: f32,
    grade: f32, flatness: f32, weather: f32, seed: u32,
    footing: u32, dip: f32, offset: vec3f,
}
var<workgroup> coast: Headland;

// Interpolate the actual inherited rock at a proposed abutment. The
// parent's eleven samples are two steps apart in this level's cells.
fn bank_at(p: vec3f) -> f32 {
    let at = clamp(0.5*p+5.0,vec3f(0.0),vec3f(9.99));
    let f = fract(at);
    var value = 0.0;
    for (var j = 0u; j < 8u; j++) {
        let o = vec3u(j,j>>1u,j>>2u)&vec3u(1u);
        let g = select(1.0-f,f,o!=vec3u(0u));
        let i = vec3u(at)+o;
        let word = (i.x>>1u)+6u*(i.y+11u*i.z);
        value += g.x*g.y*g.z*unpack2x16float(src[word])[i.x&1u];
    }
    return 2.0*value;
}

fn seek_headland(job: Job) -> Headland {
    var out: Headland;
    let patch_ = corner_hash(job.at >> vec3u(job.level-9u),9481u);
    let birth = 10u + patch_ % 3u;
    if (job.level < birth || job.level > birth+2u) { return out; }
    let site = job.at >> vec3u(job.level-birth);
    let seed = corner_hash(site,9483u+birth);
    let draw = unit(seed);
    let odds = (0.09+0.37*unit(hash(patch_)))/exp2(f32(birth-10u));
    if (draw > odds || RULE.rule.breaks == 0.0) { return out; }
    let centre = corner_of(site,birth)+(1 << (ROOT_BITS-1u-birth));
    let up = normalize(vec3f(centre));
    let tangent = beside(up);

    // Seven bits of bearing, four of grade and three of altitude. Reuse the
    // spare half word beyond the 19 cubed field, only for these coarse jobs.
    // The encoded half is finite and within NEAR just as zero padding was.
    var footing = 0u;
    if (job.level == birth) {
        let mid = unpack2x16float(src[362]);
        if (abs(mid.y)>0.55) { return out; }
        let g = 0.5*vec3f(unpack2x16float(src[363]).x-mid.x,
            unpack2x16float(src[368]).y-unpack2x16float(src[356]).y,
            unpack2x16float(src[428]).y-unpack2x16float(src[296]).y);
        let radial = dot(g,up);
        if (radial<0.56 || radial>1.65) { return out; }
        let down = g/radial-up;
        let slope = length(down);
        let high = -2.0*mid.y/radial;
        if (slope<0.29 || slope>0.89 || high< -0.70 || high>0.91) { return out; }
        let azimuth = atan2(dot(down,tangent[1]),dot(down,tangent[0]));
        let angle = azimuth+0.33*(unit(hash(seed+1u))-0.5);
        let bearing = u32(round(128.0*fract(angle/6.2831853)))&127u;
        let grade = u32(round((slope-0.22)*22.0));
        footing = bearing | (grade<<7u) | (u32(round(4.0*high+3.0))<<11u);
    } else {
        footing = field[job.source*WORDS + WORDS-1u]>>16u;
        if (footing == 0u) { return out; }
    }
    let angle = f32(footing&127u)*(6.2831853/128.0);
    let grade = 0.22+f32((footing>>7u)&15u)/22.0;
    let altitude_ = 0.25*(f32(footing>>11u)-3.0);
    let across_ = tangent[0]*cos(angle)+tangent[1]*sin(angle);
    let through = cross(up,across_);
    // Offset along the surveyed slope before checking either bank. Keep
    // identical centres through refinement using the inherited grade.
    let slide = 1.44*(unit(hash(seed+11u))-0.5);
    let lateral = 2.84*(unit(hash(seed+12u))-0.5);
    let shift = through*lateral + across_*slide + up*(altitude_-grade*slide);
    let spot = Spot(centre,vec3f(0.0));
    let land = land_there(spot,HOW_HIGH|HOW_DRY|WHICH_KIND|WHICH_ROCKS);
    let dry = sand_from(land.dry);
    let reach = province_of(land.province,land.relief,dry,land.kind);
    let rock = style_at(RULE.rule,district(land.relief,land.dry,land.kind,reach),reach,layered(land.kind),19u);
    let bed = unpack4x8unorm(RULE.shapes[rock.kind].strata);
    let resistant = smoothstep(0.33,0.65,bed.x);
    let ledge = smoothstep(0.03,0.71,bed.w);
    let chance = (0.14+0.50*resistant+0.24*ledge+0.16*land.kind.x)*rock.much;
    if (draw >= odds*chance) { return out; }
    let span = 1.89+0.73*unit(hash(seed+2u))+0.22*resistant;
    if (job.level == birth) {
        let arm = across_*(span+0.82);
        let upper = bank_at(shift-arm);
        let lower = bank_at(shift+arm);
        if (upper> -1.04 || lower<0.44 || lower-upper<1.55) { return out; }
        if (bank_at(shift+arm-up*3.45)> -0.38) { return out; }
        if (max(abs(upper+grade*length(arm)),abs(lower-grade*length(arm)))>1.17) { return out; }
        // A spur has space on both sides of the future opening.
        let path = shift+up*1.45;
        if (min(bank_at(path-through*3.7),bank_at(path+through*3.7))<0.24) { return out; }
    }
    let h = cell_size(birth);
    let start = centre + vec3i(round(shift*(h/STEP)));
    // Follow the actual folded strata into the back wall. Pick a substantial
    // unit near its brow, not any thin seam. Both strata generation and this
    // survey use the same variable bed spacing and the same 69 seed.
    let back = -3.85*across_ + up*(3.85*grade);
    let anchor = Spot(start+vec3i(round(back*(h/STEP))),vec3f(0.0));
    let at_tip = Spot(start+vec3i(round((span*across_+up*2.2)*(h/STEP))),vec3f(0.0));
    let rock_here = rock_kind(anchor);
    let interval = great_interval(anchor);
    let fold = great_fold(anchor)+great_shift(interval);
    let slip = select(0.0,SLIPS.x,rock_here.y>0.0)+select(0.0,SLIPS.y,rock_here.z>0.0);
    let depth = altitude(anchor)+fold+slip;
    let desired = depth+(2.58-3.85*grade)*h;
    var crown = 0.0;
    var power = -1.0;
    var thick = 0.0;
    for (var j=0; j<3; j++) {
        let bed_ = laid_at(desired/interval+0.80*f32(j-1),69u);
        let width = bed_.high-bed_.low;
        let hard = 0.5+0.5*bed_.tone*abs(bed_.tone);
        let reach_ = (interval*bed_.high-desired)/h;
        let score = 0.62*hard+0.42*width+0.23*resistant-0.27*abs(reach_);
        if (width>=0.72 && score>power) {
            crown = 2.58+reach_;
            power = score;
            thick = width;
        }
    }
    if (power<0.34) { return out; }
    let dip = clamp((fold-great_fold(at_tip)-great_shift(great_interval(at_tip)))/(h*(3.85+span)),-0.18,0.13);
    // The cap grades into the cliff within a few metres of the chosen bed.
    let high = clamp(crown+3.85*dip,2.44,3.07);
    let deep = 1.09+0.59*unit(hash(seed+3u))+0.45*bed.z;
    let section = clamp(0.36*thick+0.24*ledge+0.17*land.kind.x,0.16,0.90);
    let wear = 0.38+0.68*bed.y+0.12*unit(hash(seed+7u))-0.20*resistant;
    return Headland(start,h,up,span,across_,deep,through,high,grade,section,wear,seed,footing,dip,vec3f(start-centre)*(STEP/h));
}

fn join_rock(a: f32, b: f32, radius: f32) -> f32 {
    let t = max(0.0,radius-abs(a-b));
    return min(a,b)-0.25*t*t/radius;
}
fn weather_bridge(at: vec3i, d: f32, level: u32) -> f32 {
    let b = coast;
    let p = vec3f(at-b.origin)*(STEP/b.scale);
    let radius = length(p);
    if (radius>=6.0) { return d; }
    // Always return to the unmodified parent before a shared sample.
    let extent = abs(p+b.offset);
    let rim = (1.0-smoothstep(4.27,6.0,radius))*
        (1.0-smoothstep(5.55,6.95,max(max(extent.x,extent.y),extent.z)));
    let x = dot(p,b.across_);
    let y = dot(p,b.through);
    let z = dot(p,b.up);
    let scale = b.scale/cell_size(level);
    let phase = 6.2831853*unit(hash(b.seed+17u));
    let bend = 0.22*x+0.42*sin(0.91*x+phase);
    let cross_ = y-bend;
    let cut = b.weather*(0.17*sin(1.86*x+phase+0.78*y)+0.14*cos(2.47*y+z-phase));
    let out = b.width+0.62;
    let heel = 1.0-smoothstep(-4.45,-0.45,x);
    // Project the resistant bed across the drop. Its struck edge varies
    // with the local bedding dip and the less durable beds below it.
    let top = b.height+b.dip*x+0.11*sin(1.67*x+phase)+cut-0.08*cross_*cross_;
    let depth = top-z;
    let thickness = 0.82+0.53*b.flatness+0.90*heel+0.24*cut;
    let fascia = abs(cross_)-b.deep-1.54*heel-0.27*cut;
    let lip = x-out-0.83+0.17*cross_*cross_+0.28*cut;
    let beam = max(max(fascia,lip),max(-depth,depth-thickness));
    // A battered pier descends from the outer lip. Widen at the foot
    // and again where it fans into the bed. The other end remains buried.
    let foot = 1.0-smoothstep(-0.50,1.53,z+b.grade*x);
    let neck = 1.0-smoothstep(0.54,2.73,depth);
    let lean = (unit(hash(b.seed+8u))-0.5)*0.37;
    let dx = x-out+lean*depth+0.26*cut+0.14*sin(1.81*z+phase);
    let dy = cross_+0.16*sin(phase+depth)+0.30*cut;
    let half_ = vec2f(0.91+0.31*b.flatness,b.deep-0.19) +
        vec2f(0.76,0.91)*foot+vec2f(0.67,0.29)*neck;
    let q = abs(vec2f(dx,dy))/half_;
    let wall = mix(length(q),max(q.x,q.y)+0.13*min(q.x,q.y),b.flatness);
    let footwall = max((wall-1.0)*half_.x+0.25*cut,-depth+0.06);
    let buttress = max(max(x+b.width+0.37+0.30*cut-0.92*neck,fascia+0.09),-depth);
    let natural = join_rock(beam,min(footwall,buttress),0.52+0.44*b.weather);
    // Union only. No subtraction from the hillside, no tunnel end or
    // implicit horizontal floor. Refinement resolves the lip in stages.
    let budget = select(1.63,2.40,scale==1.0);
    let spur = scale*natural;
    return d + rim*clamp(join_rock(d,spur,0.34*scale)-d,-budget,0.0);
}


@compute @workgroup_size(GROUP)
fn main(@builtin(workgroup_id) group: vec3u, @builtin(local_invocation_index) l: u32) {
    refine_brick(LIST_BASE + select(group.x, group.x >> 1u, HALVES), select(0u, group.x & 1u, HALVES), l, HALVES, KEEP_LAND);
}

@compute @workgroup_size(GROUP)
fn main_queued(@builtin(workgroup_id) group: vec3u, @builtin(local_invocation_index) l: u32) {
    let entry = queue_in.list[group.x];
    let list = entry & ~OTHER_HALF;
    refine_brick(list, entry >> 31u, l, list >= MOST_KIDS, list < MOST_KIDS);
}

fn refine_brick(list: u32, part: u32, l: u32, halves: bool, kept: bool) {
    let job = lists[list].job;
    let k = ledge_level(job.level);
    let origin = corner_of(job.at, job.level);
    if (job.source != NONE) {
        let half_ = vec3u(job.octant & 1u, (job.octant >> 1u) & 1u, job.octant >> 2u) * 8u;
        let base = job.source * STRIDE;
        var sides_ = 0u;
        for (var p = l; p < 726u; p += GROUP) {
            let o = base + half_.x + 2u * (p % 6u) + SIDE * (half_.y + (p / 6u) % 11u + SIDE * (half_.z + p / 66u));
            let word = field[o >> 1u];
            let two = select(word, (word >> 16u) | (field[(o >> 1u) + 1u] << 16u), (o & 1u) == 1u);
            src[p] = two;
            let v = unpack2x16float(two);
            sides_ |= select(0u, 1u, min(v.x, v.y) < NEAR) | select(0u, 2u, max(v.x, v.y) > -NEAR);
        }
        // A stone that joins here and is broken at once makes the brick one with a surface, also where the ground itself is far off. Else the brick beside it had the stone broken, and this one whole.
        if (l < lists[list].near && joins_early(job.level)) {
            let s = lists[list].stones[l];
            let gap = s.at - clamp(s.at, vec3f(-1.0), vec3f(17.0));
            if (s.size + SWALLOWED == job.level && dot(gap, gap) < (s.bound + 4.01) * (s.bound + 4.01)) { sides_ |= 3u; }
        }
        atomicOr(&meets, sides_);
    }
    workgroupBarrier();
    // A weight is a mean of its parent's: if those are all far off on one side, so is it. Then the brick is its parent's surface and no more,
    // and nobody asks what the land is there but the stones that stand up into it.
    let busy = job.source != NONE && (job.level < 14u || atomicLoad(&meets) == 3u);
    if (busy && job.level >= 10u && job.level <= 14u && l == 0u) {
        coast = seek_headland(job);
    }
//! tree-begin
    if (busy && job.level>=2u && job.level<=13u) { find_limbs(middle_of(job),job.level,l); }
//! tree-end
    let asks = busy || job.level < LAND_SMOOTH || job.source == NONE || (kept && lists[list].near > 0u);
    if (kept && !asks && l == 0u) { made[list].rock = 0u; }
    // The wide waves at the corners of the brick, a thread for each. With one thread a corner the other 184 waited until these eight
    // had asked for them all, one after the other, and then for the same once more in emit.wgsl. Those that nobody will read are left out.
    if (asks && job.level >= LAND_SMOOTH && l < 190u) {
        let of_ = l >> 3u;
        var want = kept;
        if (!kept) {
            // Relief (0 to 2) and how rocky it is (9, 10); and where ledges are cut the kind of rock (5 to 8), its folds (11 to 14) and the brick's middle.
            want = (cuts_lines(job.level) && of_>=11u && of_<=14u) || of_ < 3u || of_ == 9u || of_ == 10u || (k >= 0 && ((of_ >= 5u && of_ <= 8u) || (of_ >= 11u && of_ <= 14u) || l >= 184u))
                // Blocks read which rock it is, mud and sand how dry it is, whether splats are made of the brick or not.
                || ((block_level(job.level) >= 0 || hollow_level(job.level)) && ((of_ >= 3u && of_ <= 8u) || of_ >= 21u)) || (job.level >= CLAY_FROM && (of_ == 3u || of_ == 4u));
        } else if (l >= 120u && l < 168u) {
            want = WIDE[of_].x >= land_from(job.level);
        }
        if (want) {
            var at = corner_of(job.at + vec3i(vec3u(l & 1u, (l >> 1u) & 1u, (l >> 2u) & 1u)), job.level);
            var wave = of_;
            if (l >= 184u) {
                at = middle_of(job);
                wave = l - select(175u, 177u, l < 186u);
            }
            wide[l] = noise_in(Spot(at, vec3f(0.0)), WIDE[wave].x, WIDE[wave].y);
        }
    }
    if (busy && l < 175u) {
        let wave = l / 25u;
        var need_w = wave == 0u;
        if (wave > 0u && job.level >= SMOOTH) {
            if (wave <= 2u) { need_w = job.level < ROCK_SMOOTH; }
            else if (k >= 0) {
                need_w = (wave == 3u && k < 2) || (wave == 4u && k < 3) || (wave == 5u && k < 4) || (wave == 6u && k > 1);
            }
        }
        if (need_w) {
            var begin = job.at * 2 - 1;
            var seed = 200u + job.level;
            if (wave > 0u) {
                begin = cell_in(origin - (1 << (ROOT_BITS - 4u - job.level)), RUNS[wave].x, RUNS[wave].y).at;
                seed = RUNS[wave].y;
            }
            let first = begin + vec3i(0, i32(l % 5u), i32((l / 5u) % 5u));
            var row = 0u;
            for (var x = 0u; x < 5u; x++) { row |= slope_of(first + vec3i(i32(x), 0, 0), seed) << (6u * x); }
            waves[l] = row;
        }
    }
    if (busy && l < 64u && block_level(job.level) >= 0) { keep_break_waves(origin, job.level, l); }
    // Four words each, in room that `keep_off_row` needs only later.
    if (busy && l < 8u * LAND_LEANS && leaning(job.level)) {
        let wave = bitcast<vec4u>(lean_wave(corner_of(job.at + vec3i((vec3u(l, l >> 1u, l >> 2u) & vec3u(1u))), job.level), l >> 3u));
        for (var j = 0u; j < 4u; j++) { aside[4u * l + j] = wave[j]; }
    }
    let near = lists[list].near;
    if (l < near + lists[list].far) {
        let s = lists[list].stones[select(ROOM_ - 1u - (l - near), l, l < near)];
        if (l < near && s.size + SWALLOWED == job.level) { atomicOr(&joining[l >> 5u], 1u << (l & 31u)); }
        let gap = s.at - clamp(s.at, vec3f(-1.0), vec3f(17.0));
        let most = s.bound + 4.01;
        if ((s.size + SWALLOWED < job.level || (block_level(job.level) >= 0 && keeps_off(s.size, job.level))) && dot(gap, gap) < most * most) { atomicOr(&in_beds[l >> 5u], 1u << (l & 31u)); }
    }
    if (l == 0u && busy && (block_level(job.level) >= 0 || job.level >= CLAY_FROM)) {
        ways = ways_at_(Spot(middle_of(job), vec3f(0.0)));
    }
    workgroupBarrier();
    if (asks && job.level >= LAND_SMOOTH) {
        if (l < 8u) { facing[l] = faces_at(job, l); corner(list, job, l, kept); leans[l] = leans_at(job, l); }
        if (block_level(job.level) >= 0) { look_for_stones(list, job.level, l); }
        if (k >= 0 && l >= 32u && l < 32u + 3u * TABLED) { lay(job, u32(k), l - 32u); }
        if (k >= 0 && l == 96u) { rock = rock_of(u32(k)); }
        if (kept && l == 97u) {        // the colours show beds of every size, and the thickest have the widest faults
            made[list].rock = rock_of(0u);
            made[list].deep = deep_of(job);
        }
    }
    workgroupBarrier();

    let most_ = max(max(max(loose[0], loose[1]), max(loose[2], loose[3])), max(max(loose[4], loose[5]), max(loose[6], loose[7])));
    let of_loose = job.level >= CLAY_FROM && any(most_ > vec3f(0.0));
    // Keep lanes near one another on the face of the brick. Nine rows in z
    // then a step in y, so fewer lanes wait for a single row to cross a stone.
    // The short tail stays in place. Marks and the field keep their usual order.
    let mapped = select(l, l / 9u + SIDE * (l % 9u), l < SIDE * 9u);
    let first = SIDE * mapped;
    let breaks = busy && block_level(job.level) >= 0 && RULE.rule.breaks > 0.0;
    for (var turn = 0u; turn < select(2u, 1u, halves); turn++) {
        let above = HALF * (part + turn);
        let row = above + mapped;
        let mine = row < ROWS && l < HALF;
        var close = 0u;             // a bit for each weight near the surface
        marks[mapped] = 0u;
        if (mine) { close = ground_of(list, job, origin, first, row, busy, of_loose, turn); }
        workgroupBarrier();
        if (breaks || (busy && of_loose)) { break_out(job, origin, l, turn, above, breaks); }
        workgroupBarrier();
        if (mine) { rest_of(list, job, origin, first, row, busy, close, k); }
        // Two weights to a word, which is all a card without 16-bit floats can write. An arch passes its original bearing down in the spare last half.
        // Both halves start on an even row. Adjacent lanes can now write adjacent pairs, even across a row end.
        workgroupBarrier();
        let count = min(HALF, ROWS - above) * SIDE;
        let dest = job.target_ * WORDS + above * SIDE / 2u;
        for (var i = 2u * l; i < count; i += 2u * GROUP) {
            let pair = clamp(vec2f(weight(i), select(0.0, weight(i + 1u), i + 1u < count)), vec2f(-60.0), vec2f(60.0));
            let packed = pack2x16float(vec2f(nearest_half(pair.x), nearest_half(pair.y)));
            field[dest + i / 2u] = packed | select(0u, coast.footing << 16u, i+1u == count);
        }
        workgroupBarrier();
    }
}
fn weight(i: u32) -> f32 { return bitcast<f32>(line[i]); }
fn leaning(level: u32) -> bool { return block_level(level) >= 0 && RULE.rule.breaks > 0.0; }
fn leans_at(job: Job, l: u32) -> vec2f {
    if (!leaning(job.level)) { return vec2f(0.0); }
    let s = Spot(corner_of(job.at + vec3i((vec3u(l, l >> 1u, l >> 2u) & vec3u(1u))), job.level), vec3f(0.0));
    let up = normalize(vec3f(s.at));
    let high = altitude(s);
    var face = up;
    for (var k = 0u; k < LAND_LEANS; k++) {
        let o = 4u * (8u * k + l);
        face += lean_in(bitcast<vec4f>(vec4u(aside[o], aside[o + 1u], aside[o + 2u], aside[o + 3u])), k, corners[l].x, high);
    }
    return land_along(face, ways_at_(Spot(middle_of(job), vec3f(0.0))));
}

// Makes a row of weights in `line`, but for what comes after the ground. All threads stand at the same x at any time, so they pass from one cell of a wave to the next
// together.
fn ground_of(list: u32, job: Job, origin: vec3i, first: u32, row: u32, busy: bool, of_loose: bool, turn: u32) -> u32 {
    let yz = vec2u(row % SIDE, row / SIDE);
    if (job.source == NONE) {
        for (var x = 0u; x < SIDE; x++) { line[first + x] = bitcast<u32>(root_at(job, vec3i(vec3u(x, yz)) - 1)); }
        return 0u;
    }
    // The whole parent is well off the surface. It still has to pass its shape down, and
    // rest_of still joins any stones. No need to carry the waves and cuts along the row.
    if (!busy) {
        var p = parents_begin(yz);
        for (var x = 0u; x < SIDE; x++) { line[first + x] = bitcast<u32>(parent_step(&p, x, yz)); }
        return 0u;
    }
    if (job.level < SMOOTH) { return rough_row(list, job, origin, first, yz, turn); }
    // Asked for in one place: it is a third of the program, and each place has it written out once more.
    return ground_row(list, job, origin, first, yz, of_loose, job.level < ROCK_SMOOTH, turn);
}
fn rest_of(list: u32, job: Job, origin: vec3i, first: u32, row: u32, busy: bool, close: u32, k: i32) {
    let yz = vec2u(row % SIDE, row / SIDE);
    if (close != 0u && k >= 0 && (rock & 1u) != 0u) {
        if (job.level < SMOOTH || (rock & 2u) != 0u) { beds_row(list, job, origin, first, yz, close, u32(k)); }
        else { smooth_beds_row(list, job, origin, first, yz, close, u32(k)); }
    }
    if (!busy || !joins_early(job.level)) { join_stones(list, first, yz); }
}

// The stones that have grown large enough become ground. Those that are broken at once must be there before that.
fn joins_early(level: u32) -> bool { return level >= SMOOTH && RULE.rule.breaks > 0.0 && block_level(level) >= 0 && breaks_too(level - SWALLOWED, level, 0u); }
fn join_stones(list: u32, first: u32, yz: vec2u) {
    let yz_f = vec2f(vec2i(yz) - 1);
    for (var word = 0u; word < 2u; word++) {
        for (var bits = atomicLoad(&joining[word]); bits != 0u; bits &= bits - 1u) {
            let s = lists[list].stones[32u * word + firstTrailingBit(bits)];
            let dyz = yz_f - s.at.yz;
            let d2_yz = dot(dyz, dyz);
            let max_r = 1.14 * s.bound + 0.01 + 1.75 * 60.0;
            if (d2_yz >= max_r * max_r) { continue; }
            for (var x = 0u; x < SIDE; x++) {
                let i = vec3f(f32(i32(x) - 1), yz_f);
                let value = weight(first + x);
                let off = i - s.at;
                let most = stone_within(s.bound, value);
                if (most > 0.0 && dot(off, off) < most * most) { line[first + x] = bitcast<u32>(min(value, stone_at(s, i).w)); }
            }
        }
    }
}

// Weights that give back the round shape itself, not its mean over a cell of 262 km: that lies 3.6 km lower. So twice the height at
// a point less the mean of those at the six round it.
//
// Here a weight's last bit is worth up to 500 m, and nothing below ever makes it good again. As a difference of radii in metres it came
// out rounded otherwise on some cards, by how the compiler had put the sum in order: on an M1 Max the ground lay 9 to 13 m
// off in places. So nothing large is taken from anything nearly as large here but in whole numbers. All is counted in cells: `n`
// is the square of the point's radius, and each pair of points across from each other gives what their mean lies above it.
const ROUND   = RADIUS / ROOT_CELL;
const SQUARED = ROUND * ROUND;
fn root_at(job: Job, i: vec3i) -> f32 {
    let g = job.at * CELLS + i;
    let n = dot(g, g);
    let r = sqrt(f32(n));
    var above = 0.0;
    for (var k = 0u; k < 3u; k++) {
        let far = 4 * g[k] * g[k];
        let both = sqrt(f32((n + 1) * (n + 1) - far));      // the radii of the pair, multiplied
        above += (f32(3 * n + 1 - far) + both) / ((f32(n) + both) * (sqrt(2.0 * (f32(n + 1) + both)) + 2.0 * r));
    }
    return (f32(n - i32(floor(SQUARED))) - fract(SQUARED)) / (r + ROUND) - above / 3.0;
}

// A row of the ground: the parent's surface and the octave of detail that this level adds. Gives a bit for each weight that is near
// the surface: detail matters to no other. `rocky`: how rocky it is follows from its waves. Else from the corners, beside which
// all waves that say what the ground is are long.
fn ground_row(list: u32, job: Job, origin: vec3i, first: u32, yz: vec2u, of_loose: bool, rocky: bool, turn: u32) -> u32 {
    let f = on_side(yz);
    let land_a = mix(mix(corners[0], corners[2], f.x), mix(corners[4], corners[6], f.x), f.y);
    let land_b = mix(mix(corners[1], corners[3], f.x), mix(corners[5], corners[7], f.x), f.y);
    let steps = 1 << (ROOT_BITS - 4u - job.level);          // in a cell. Below level 26 it is no whole number, and nobody asks
    let from_ = origin - steps;
    let long = vec2f(4096.0, 2048.0);       // the waves, in steps
    let begin = vec2f(from_.xx & (vec2i(long) - 1)) / long;
    let shift = fract(vec2f(91.0, 92.0) * 0.618);
    var cell = vec2f(-1.0);
    var rock_a = Run(vec2f(0.0), vec2f(0.0));
    var rock_b = rock_a;
    var own = own_begin(yz);
    var p = parents_begin(yz);
    var close = 0u;
    let rubble = breaks_begin(job, yz);
    var bits = 0u;
    let stones = (rubble.size >= 0 || of_loose) && any_in_beds();
    if (stones) { keep_off_row(list, first / SIDE, yz, true); }
    // The stones that join here are looked for first, into the row that is made next.
    let early = joins_early(job.level) && (atomicLoad(&joining[0]) | atomicLoad(&joining[1])) != 0u;
    if (early) {
        for (var x = 0u; x < SIDE; x++) { line[first + x] = bitcast<u32>(60.0); }
        join_stones(list, first, yz);
    }
    for (var x = 0u; x < SIDE; x++) {
        var value = parent_step(&p, x, yz);
        // Where the waves change their shape. All threads do it at once, needed or not: one by one, as each came near the
        // surface, the others waited for it.
        own_step(&own, x);
        var t = vec2f(0.0);
        if (rocky) {
            let way = begin + f32(x) * f32(steps) / long;
            let g = fract(way) + shift;
            let here = floor(way) + floor(g);
            if (any(here != cell)) {
                let c = vec2u(here - floor(begin + shift));
                rock_a = kept_run(1u, c.x, from_, steps, yz);
                rock_b = kept_run(2u, c.y, from_, steps, yz);
                cell = here;
            }
            t = fract(g);
        }
        var apart = vec2f(1.0);
        var broken = 0.0;
        var strewn = false;
        if (stones) { apart = off_both(first / SIDE, x); }
        if (abs(value) < 2.0 * NEAR) {
            close |= 1u << x;
            var land = mix(land_a, land_b, between_corners(x));
            if (rocky) { land.y = rockiness_of(vec2f(between(rock_a, t.x), between(rock_b, t.y)), land.x); }
            var steep = steepness(job.level, land.x, land.y, 0.0);
            if (rubble.size >= 0) { broken = breaks_much(rubble, x, land, job.level); steep = on_faces(steep, broken * apart.x, job.level); }
            // Mud settled out of standing water: as level as that was, but for what it did as it dried.
            if (of_loose) {
                let on_top = loose_at(f, x, broken, rubble.size >= 0);
                steep.x *= 1.0 - 0.85 * on_top.x - 0.5 * on_top.y;
                strewn = apart.y > 0.0 && lies_loose(job.level, on_top);
            }
            var detail = octave(own_at(own, x), steep);
//! tree-begin
            let wood = fine_bark(origin,x,yz,job.level);
            detail = detail*wood.y + wood.x;
            broken *= wood.y;
            strewn = strewn && wood.y>0.0;
//! tree-end
            value += detail;
            strewn = strewn && abs(value) < 3.0;
        }
        if (early) {
            let off = weight(first + x);
            if (off < 4.0) { broken = max(broken, RULE.rule.breaks * stony(off)); }
            strewn = strewn && value < off;
            value = min(value, off);
        }
        let breaks = broken * max(apart.x, apart.y) > least_broken(job.level) && abs(value) < goes_by(job.level);
        if (breaks || strewn) { bits |= 1u << x; line[first + x] = put_aside(value, broken * apart / max(RULE.rule.breaks, 0.001), strewn); continue; }
        line[first + x] = bitcast<u32>(value);
    }
    mark(first / SIDE, turn, bits);
    return close;
}

// Erode across the contour of the parent field. Each scale inherits the larger
// valleys and turns its tributaries down their flanks. Reset the phase at noisy
// lattice points and blend the overlapping waves to interrupt parallel furrows.
// All positions are radial and world fixed. The same parent stencil reaches the
// shared weights from either brick. Positive distance excavates rock.
fn channel_at(up: vec3f, contour: vec3f, level: u32, h: f32, roll: f32) -> f32 {
    let q = up * (RADIUS / (16.0 * h));
    let base = vec3i(floor(q));
    let t = fract(q);
    let g = t * t * (3.0 - 2.0 * t);
    var a = 0.0;
    for (var k = 0u; k < 8u; k++) {
        let c = vec3i(vec3u(k, k >> 1u, k >> 2u) & vec3u(1u));
        let w = select(1.0 - g, g, c != vec3i(0));
        let lot = corner_hash(base + c, 7081u + level);
        let phase = unit(lot);
        let pitch = 1.03 + 0.71 * unit(hash(lot));
        let across_ = dot(t - vec3f(c), contour);
        a += w.x * w.y * w.z * cos(6.2831853 * (across_ * pitch + phase + 0.08 * roll));
    }
    // A narrow bed and broader interfluves, close to zero mean on each slope.
    return (smoothstep(-0.16, 0.64, a) - 0.31) + 0.39 * a;
}

fn hollow_level(level: u32) -> bool { return level==11u || level==12u || level==14u; }

fn friable(tone: f32) -> f32 { return 1.0-smoothstep(-0.39,0.53,tone); }
fn roof_strength(interval: f32, index: i32, base: f32, lid: vec3f) -> f32 {
    let hard = 0.5+0.5*lid.y*abs(lid.y);
    let thick = interval*(f32(index)+lid.x-base);
    return smoothstep(0.18,0.65,hard)*smoothstep(50.0,156.0,thick);
}

// Large shelters occupy a run of weak rock, not every occurrence of a bed.
// Follow the same folded units as the great walls. Three refinements
// resolve the same void. Each moves the ground by at most 1.16 of its own
// cells so it stays inside the normal parent hull.
fn retreat_at(s: Spot, level: u32, d: f32, slope: vec3f, relief: f32, f: vec3f) -> f32 {
    let up = normalize(vec3f(s.at));
    let rise = dot(normalize(slope),up);
    // Only cut a supported, outward-facing bank. Spare thin spurs and the
    // underside of a lip the preceding refinement has already exposed.
    let steep = (1.0-smoothstep(0.39,0.77,rise))*smoothstep(-0.52,-0.08,rise);
    let toe = smoothstep(0.44,0.73,rise)*(1.0-smoothstep(0.89,0.987,rise));
    let backing = smoothstep(0.32,0.80,length(slope));
    if (max(steep,toe)*backing<=0.0) { return d; }
    let sort = mix(mix(mix(sorts[0], sorts[1], f.x), mix(sorts[2], sorts[3], f.x), f.y), mix(mix(sorts[4], sorts[5], f.x), mix(sorts[6], sorts[7], f.x), f.y), f.z);
    let carbonate = smoothstep(-0.09,0.10,sort.x)*(1.0-smoothstep(0.23,0.55,sort.x));
    let damp = noise_in(s,18u,9061u)+0.16*carbonate+0.06*sort.z;
    if (damp<=-0.08) { return d; }
    let strike = noise_in(s,17u,9062u);
    let lace = noise_in(s,16u,9063u);
    let kind = mix(mix(mix(kinds[0].yz,kinds[1].yz,f.x),mix(kinds[2].yz,kinds[3].yz,f.x),f.y),mix(mix(kinds[4].yz,kinds[5].yz,f.x),mix(kinds[6].yz,kinds[7].yz,f.x),f.y),f.z);
    let interval = great_interval(s);
    let at = altitude(s)+great_fold(s)+great_shift(interval)+select(0.0,SLIPS.x,kind.x>0.0)+select(0.0,SLIPS.y,kind.y>0.0);
    let unit_ = laid_at(at/interval,69u);
    let roof = unit_.high*interval - at;
    let lid = bed_of(unit_.i+1,69u);
    let span = roof_strength(interval,unit_.i+1,unit_.high,lid)*friable(unit_.tone);
    let run = smoothstep(-0.04,0.28,damp+0.21*lace);
    let wet = 1.0-smoothstep(0.11,0.44,abs(strike+0.28*lace));
    let depth = 0.19+0.51*friable(unit_.tone)+0.42*span;
    let floor_ = min((unit_.high-unit_.low)*interval-15.0,82.0+125.0*wet+65.0*span+50.0*lace);
    let chamber = min(min(roof-12.0-17.0*abs(lace),floor_-roof),305.0*(wet*depth-0.39));
    // Occasionally a second weak bed fails under the same roof, taking
    // most of a spur with it. Evaluate the seam from either side.
    let next = bed_of(unit_.i+2,69u);
    let above = f32(unit_.i+1)+lid.x;
    let below = bed_of(unit_.i-1,69u);
    let top = interval*above-at;
    let bottom = at-interval*(f32(unit_.i-2)+bed_of(unit_.i-2,69u).x);
    let divot = interval*(unit_.high-unit_.low)-roof;
    let lower = span*friable(below.y);
    let upper = roof_strength(interval,unit_.i+2,above,next)*friable(lid.y)*friable(unit_.tone);
    let broken = max(min(roof-29.0,bottom-31.0)-410.0*(1.0-lower),
                     min(top-29.0,divot-31.0)-410.0*(1.0-upper));
    let failure = min(broken,495.0*(wet-0.32)+112.0*lace);
    let cleft = 68.0*friable(unit_.tone)-585.0*abs(strike-0.49+0.16*lace);
    let h = cell_size(level);
    let open = max(failure,max(chamber,min(cleft,roof-14.0)))/h;
    let scale = select(1.0,max(span,upper),level==11u);
    let share = run*backing*smoothstep(0.48,0.85,relief)*(1.0-smoothstep(1.1,2.3,abs(d)));
    let gone = steep*scale*smoothstep(-0.32,0.34,open)*clamp(open-d,0.0,1.16);
    // The load comes to rest where the slope eases below the scarp.
    // Start with a bank, then break the bank up into tilted, buried slabs.
    var pile = 0.0;
    if (toe>0.0 && level!=11u && wet>0.0) {
        let lower_edge = 1.0-smoothstep(20.0,159.0,abs(divot-11.0));
        let joint = abs(noise_in(s,select(15u,14u,level==14u),9074u));
        let slab = 1.0-smoothstep(0.07,0.49,joint);
        pile = toe*wet*max(span,upper)*lower_edge*select(0.27+0.47*slab,0.12+0.98*slab,level==14u);
    }
    return d+min(1.0,RULE.rule.gullies*RULE.rule.breaks)*share*(gone-pile);
}

// Five overlapping scales of wave-cut bench. The same resistant rock that makes
// the cap of a mountain stands proud in interrupted reefs on the shelf.
// Port the regional rock choice through the existing corner samples.
fn shelf_cut(level: u32, f: vec3f, high: f32, wave: f32, d: f32, relief: f32, at: vec3i) -> f32 {
    let sort = mix(mix(mix(sorts[0], sorts[1], f.x), mix(sorts[2], sorts[3], f.x), f.y), mix(mix(sorts[4], sorts[5], f.x), mix(sorts[6], sorts[7], f.x), f.y), f.z);
    let exposed = headland_share(relief,sort.x,sort.z);
    var dune = 0.0;
    if (level>=14u && high > -18.0 && high < 310.0 && exposed<0.98) {
        let dry = 1.0-smoothstep(-0.27,0.20,sort.z-0.62*relief);
        let strand = smoothstep(-18.0,12.0,high)*(1.0-smoothstep(96.0,310.0,high));
        let drift = (1.0-exposed)*dry*strand;
        if (drift > 0.0) {
            let s = Spot(at,vec3f(0.0));
            let wind = noise_in(s,18u,9013u);
            let warp = noise_in(s,16u,9015u);
            // Exact integer projection, then a skewed windward ramp and
            // shorter slip face. Broad crests come in before the small ones.
            let axis = select(vec3i(2,1,-3),vec3i(3,1,-2),level<=15u);
            let bits = 32u-level;
            let f = f32(dot(at,axis)&((1<<bits)-1))/f32(1u<<bits);
            let t = fract(f + 1.68*wind + 0.32*warp + 0.13*wave);
            let lee = min(t/0.73,(1.0-t)/0.27);
            let run = smoothstep(-0.32,0.23,wind+0.52*warp+0.36*wave);
            dune = drift*run*(lee*lee-0.33)*mix(1.05,0.39,smoothstep(14.0,17.0,f32(level)))*RULE.rule.ripples;
        }
    }
    let rock = style_at(RULE.rule,sort.z,sort.x,sort.y,level);
    let hard = smoothstep(0.31,0.66,unpack4x8unorm(RULE.shapes[rock.kind].strata).x);
    let face = mix(0.42,hard,rock.much);
    let shelf = smoothstep(-240.0,-72.0,high)*(1.0-smoothstep(-18.0,35.0,high));
    let tooth = smoothstep(-0.30,0.34,sort.y-0.32+0.38*wave);
    let crest = 1.0-smoothstep(0.01,0.36,abs(wave+0.17*sort.x-0.13*sort.z));
    let strength = smoothstep(11.0,14.5,f32(level));
    let ribs = mix(0.66*wave,crest-0.29,0.28 + 0.51*strength);
    let ledge = (0.19+0.81*tooth)*ribs*(0.36+0.84*face)*(0.44+0.94*strength);
    let wash = (1.0-exposed)*(1.0-face)*(1.0-smoothstep(0.0,37.0,abs(high-4.0)));
    // Resist erosion in a discontinuous, warped band close to sea level.
    let shore = high + (17.0+cell_size(level)*0.43)*wave;
    let wall = (2.0*smoothstep(-38.0,38.0,shore)-1.0)*(1.0-smoothstep(43.0,177.0,abs(high)));
    let edge = exposed*(0.19+0.54*face)*wall*(1.0-0.74*strength);
    let outcrop = shelf*ledge*(0.59+0.59*exposed);
    return (dune+min(1.0,RULE.rule.bands)*(edge+outcrop-0.115*wash))*(1.0-smoothstep(2.0,4.0,abs(d)));
}

// The same for a coarse brick, where only the wide waves can be told from the corners, and below `LAND_SMOOTH` none.
fn rough_row(list: u32, job: Job, origin: vec3i, first: u32, yz: vec2u, turn: u32) -> u32 {
    let steps = 1 << (ROOT_BITS - 4u - job.level);
    let f = on_side(yz);
    let land_a = mix(mix(corners[0], corners[2], f.x), mix(corners[4], corners[6], f.x), f.y);
    let land_b = mix(mix(corners[1], corners[3], f.x), mix(corners[5], corners[7], f.x), f.y);
    let rocky = job.level >= 14u;
    var rock_a = Walk(Run(vec2f(0.0), vec2f(0.0)), NOWHERE);
    var rock_b = rock_a;
    var own = own_begin(yz);
    var p = parents_begin(yz);
    var close = 0u;
    let rubble = breaks_begin(job, yz);
    var bits = 0u;
    let stones = rubble.size >= 0 && any_in_beds();
    if (stones) { keep_off_row(list, first / SIDE, yz, true); }
    for (var x = 0u; x < SIDE; x++) {
        var value = parent_step(&p, x, yz);
        own_step(&own, x);
        let at = origin + (vec3i(vec3u(x, yz)) - 1) * steps;
        var u = vec2f(0.0);
        if (rocky) { u = vec2f(run_on(&rock_a, at, 12u, 91u), run_on(&rock_b, at, 11u, 92u)); }
        if (abs(value) < 2.0 * NEAR || job.level < 14u) {
            close |= 1u << x;
            var land = mix(land_a, land_b, between_corners(x));
            var high = 0.0;
            if (job.level < LAND_SMOOTH) { land = vec2f(relief_at(Spot(at, vec3f(0.0))), 0.0); }
            if (job.level < 14u) { high = altitude(Spot(at, vec3f(0.0))) - value * cell_size(job.level); }
            if (rocky) { land.y = rockiness_of(vec2f(between(rock_a.run, u.x), between(rock_b.run, u.y)), land.x); }
            var steep = steepness(job.level, land.x, land.y, high);
            var broken = 0.0;
            var apart = vec2f(1.0);
            if (rubble.size >= 0) {
                broken = breaks_much(rubble, x, land, job.level);
                if (stones) { apart = off_both(first / SIDE, x); }
                steep = on_faces(steep, broken * apart.x, job.level);
            }
            let wave = own_at(own, x);
            let country = high_country(job.level, land.x, high);
            let abyss = deep_zone(job.level,high);
            var detail = octave(wave,steep);
            let gorges = job.level>=9u && job.level<=13u && high < -240.0;
            // The shelf, drainage and trench share the same radial coordinates.
            // Ask for the four continent waves once, including on the trench walls.
            let mountains = (country > 0.0 || gorges) && abs(value) < 6.0;
            let basin = abyss > 0.0 && abs(value) < 6.0;
            let up = normalize(vec3f(at));
            var region = vec4f(0.0);
            if (mountains || basin || job.level == LIFTED) { region = range_waves(up); }
            if (mountains) {
                let terrain = ranges_at(region);
                let fade = 1.0 - smoothstep(3.0,6.0,abs(value));
                let show = country*fade;
                steep = mountain_wave(steep, terrain, show);
                let alpine = show * alpine_belt(region,land.x);
                detail = alpine_wave(up,region,job.level,high,wave,octave(wave,steep),alpine);
                let across_ = cross(up, slope_here(vec3u(x, yz)));
                let grade = length(across_);
                // Several spurs in one range can share a softer flank.
                // Carry the same choice from skyline to individual gullies.
                let mature = smoothstep(1250.0,3070.0,high)*show*smoothstep(9.8,11.8,f32(job.level));
                var crag = 0.0;
                if (mature>0.0) {
                    let site = Spot(vec3i(up*(RADIUS/STEP)),vec3f(0.0));
                    crag = mature*clamp(2.45*noise_in(site,21u,9085u)+0.61*region.y,-1.0,1.0);
                    detail *= 1.0+crag*mix(0.13,0.47,smoothstep(8.0,11.0,f32(job.level)));
                }
                let valley = alpine*(1.0-smoothstep(1500.0,3100.0,high));
                let erosion = (0.23+1.27*terrain.y+0.52*alpine)*show*(1.0-0.76*valley)*(1.0+0.54*crag);
                let scour = (1.0-smoothstep(-1320.0,-240.0,high))*fade*smoothstep(0.11,0.68,grade);
                let rain = erosion*smoothstep(0.03,0.39,grade) + 0.97*scour;
                if (rain > 0.0) {
                    let cut = channel_at(up, across_ / grade, job.level, cell_size(job.level), wave);
                    // Small valleys have room to branch before they reach the higher divides.
                    let intensity = mix(0.55, 1.11, smoothstep(7.0, 9.5, f32(job.level)));
                    value += intensity * rain * cut;
                }
            }
            if (abyss > 0.0 && abs(value)<6.0) {
                detail = abyss_wave(up,region,job.level,high,wave,detail,abyss*(1.0-smoothstep(3.0,6.0,abs(value))));
            }
            if (job.level == GREAT_AT && high < -145.0 && abs(value)<4.0) {
                let tilt = mix(rubble.own.x,rubble.own.y,between_corners(x));
                broken = max(broken,RULE.rule.breaks*smoothstep(0.043,0.23,tilt)*(1.0-smoothstep(-950.0,-145.0,high)));
            }
            if (job.level >= 12u && job.level <= 17u && abs(value) < 4.0) {
                if (job.level >= 14u) { high = altitude(Spot(at,vec3f(0.0))) - value*cell_size(job.level); }
                if (high > -240.0 && high < 310.0) {
                    value -= shelf_cut(job.level,vec3f(between_corners(x),f),high,wave,value,land.x,at);
                }
            }
            value += detail;
            if (hollow_level(job.level) && abs(value)<2.6 && land.x>0.48 &&
                RULE.rule.gullies*RULE.rule.breaks>0.0) {
                value = retreat_at(Spot(at,vec3f(0.0)),job.level,value,slope_here(vec3u(x,yz)),land.x,vec3f(between_corners(x),f));
            }
            if (job.level >= 10u && job.level <= 14u && coast.scale > 0.0) {
                value = weather_bridge(at, value, job.level);
            }
            if (job.level == LIFTED) {
                // Anchor the uplift to a direction. Sampling local relief at every
                // altitude exaggerated cliffs and exposed broad horizontal bands.
                let regional = relief_at(Spot(vec3i(up * (RADIUS / STEP)), vec3f(0.0)));
                let moved_ = high - cell_size(LIFTED)*detail + range_lift(region, regional);
                value = (altitude(Spot(at, vec3f(0.0))) - deep_floor(moved_)) / cell_size(LIFTED);
            }     // no rock is broken yet at that level
//! tree-begin
            if (job.level >= 2u && job.level <= 13u) { value = fallen_limb(at, job.level, old_tree(at, job.level, value)); }
            if (job.level>=14u) {
                let wood = bark_relief(Spot(at,vec3f(0.0)),job.level);
                value += wood.x-detail*(1.0-wood.y);
                broken *= wood.y;
            }
//! tree-end
            if (broken * max(apart.x, apart.y) > least_broken(job.level) && abs(value) < goes_by(job.level)) { bits |= 1u << x; line[first + x] = put_aside(value, broken * apart / RULE.rule.breaks, false); continue; }
        }
        line[first + x] = bitcast<u32>(value);
    }
    mark(first / SIDE, turn, bits);
    return close;
}

fn loose_between(f: vec2f, x: u32) -> vec3f {
    let g = between_corners(x);
    let a = mix(mix(loose[0], loose[1], g), mix(loose[2], loose[3], g), f.x);
    return clamp(mix(a, mix(mix(loose[4], loose[5], g), mix(loose[6], loose[7], g), f.x), f.y), vec3f(0.0), vec3f(1.0));
}
// That much of it is left where rock is `broken`. None goes over a boulder, also when that has long been ground, nor over bare rock where that is broken: sand drew its ripples on them.
fn loose_at(f: vec2f, x: u32, broken: f32, by_stones: bool) -> vec3f {
    var on_top = loose_between(f, x);
    on_top = vec3f(on_top.xy * (1.0 - smoothstep(LEAST_BROKEN, ALL_BROKEN, broken)), on_top.z);
    if (by_stones) { let g = between_corners(x); on_top *= smoothstep(1.5, 4.0, mix(mix(mix(to_stone(0u), to_stone(1u), g), mix(to_stone(2u), to_stone(3u), g), f.x), mix(mix(to_stone(4u), to_stone(5u), g), mix(to_stone(6u), to_stone(7u), g), f.x), f.y)); }
    return on_top;
}
// Does this level shape any of it?
fn lies_loose(level: u32, much: vec3f) -> bool {
    return (much.x > 0.0 && level >= MUD_FROM && level <= MUD_TO) || (much.y > 0.0 && (level == SAND_FINE || level == SAND_WIDE)) || (much.z > 0.0 && level >= GRAVEL_FROM && level <= GRAVEL_TO);
}
// What lies on the rock, as shapes: plates of mud, ripples of sand, broken pieces.
fn loose_out(s: Spot, level: u32, much: vec3f) -> f32 {
    var out = 0.0;
    if (much.x > 0.0 && level >= MUD_FROM && level <= MUD_TO) { out += much.x * mud_out(s, level); }
    if (much.y > 0.0 && (level == SAND_FINE || level == SAND_WIDE)) { out += much.y * RULE.rule.ripples * far_from_turn(s.at, 1024.0) * sand_out(ways, s, level); }
    if (much.z > 0.0 && level >= GRAVEL_FROM && level <= GRAVEL_TO) { out += gravel_out(s, level, much.z); }
    return out;
}
// How much this level breaks the rock into pieces (blocks.wgsl), along a row: how much of the rock is layered at its ends, how steep it lies and how far off the nearest stone is.
struct Rubble { size : i32, stone : vec2f, bedded : vec2f, tilt : vec2f, soil : vec2f, own : vec2f }
fn breaks_begin(job: Job, yz: vec2u) -> Rubble {
    var r = Rubble(select(-1, block_level(job.level), RULE.rule.breaks > 0.0), vec2f(0.0), vec2f(0.0), vec2f(0.0), vec2f(0.0), vec2f(0.0));
    if (r.size < 0) { return r; }
    let f = on_side(yz);
    r.bedded = vec2f(mix(mix(kinds[0].x, kinds[2].x, f.x), mix(kinds[4].x, kinds[6].x, f.x), f.y), mix(mix(kinds[1].x, kinds[3].x, f.x), mix(kinds[5].x, kinds[7].x, f.x), f.y));
    r.stone = vec2f(mix(mix(to_stone(0u), to_stone(2u), f.x), mix(to_stone(4u), to_stone(6u), f.x), f.y), mix(mix(to_stone(1u), to_stone(3u), f.x), mix(to_stone(5u), to_stone(7u), f.x), f.y));
    r.soil = vec2f(mix(mix(soils[0], soils[2], f.x), mix(soils[4], soils[6], f.x), f.y), mix(mix(soils[1], soils[3], f.x), mix(soils[5], soils[7], f.x), f.y));
    // Not `ways.c`: that is one for 65 km, and where it changes two bricks had different weights in the layers they share.
    let end = vec3f(corner_of(job.at, job.level)) + f32(1 << (ROOT_BITS - job.level)) * vec3f(0.0, f);
    r.tilt = vec2f(tilt_of(mix(mix(facing[0], facing[2], f.x), mix(facing[4], facing[6], f.x), f.y), normalize(end)), tilt_of(mix(mix(facing[1], facing[3], f.x), mix(facing[5], facing[7], f.x), f.y), normalize(end + vec3f(f32(1 << (ROOT_BITS - job.level)), 0.0, 0.0))));
    r.own = r.tilt;
    r.tilt = max(r.tilt, vec2f(tilt_along(mix(mix(leans[0], leans[2], f.x), mix(leans[4], leans[6], f.x), f.y)), tilt_along(mix(mix(leans[1], leans[3], f.x), mix(leans[5], leans[7], f.x), f.y))));
    return r;
}
// Where a weight lies. From level 27 on that is no whole number of steps.
fn weight_at(origin: vec3i, x: u32, yz: vec2u, level: u32) -> Spot {
    let i = vec3i(vec3u(x, yz)) - 1;
    if (level <= ROOT_BITS - 4u) { return Spot(origin + i * (1 << (ROOT_BITS - 4u - level)), vec3f(0.0)); }
    let finer = level + 4u - ROOT_BITS;
    return Spot(origin + (i >> vec3u(finer)), vec3f(i & vec3i((1 << finer) - 1)) * (STEP / f32(1u << finer)));
}
fn breaks_much(r: Rubble, x: u32, land: vec2f, level: u32) -> f32 {
    let g = between_corners(x);
    let holds = soil_holds(mix(r.soil.x, r.soil.y, g), mix(r.own.x, r.own.y, g));
    return RULE.rule.breaks * max(breaks_there(land.x, land.y, mix(r.bedded.x, r.bedded.y, g), clamp(mix(r.tilt.x, r.tilt.y, g), 0.0, 1.0), level, holds), select(stony(mix(r.stone.x, r.stone.y, g)), 0.0, level <= BANDS_AT));
}
// A weight and how much each of the two sizes breaks the rock there, in one word until `break_out`: the weight to a two thousandth of a cell, as fine as it is stored. The top bit: something lies loose there.
fn put_aside(value: f32, much: vec2f, strewn: bool) -> u32 {
    let m = vec2u(round(255.0 * clamp(much, vec2f(0.0), vec2f(1.0))));
    return u32(round(16383.0 * (0.5 + 0.5 / GOES_MOST * value))) | (m.x << 14u) | (m.y << 22u) | select(0u, STREWN, strewn);
}
const STREWN = 1u << 31u;
fn mark(l: u32, turn: u32, bits: u32) {
    if (bits == 0u) { return; }
    marks[l] = bits;
    atomicAdd(&marked[12u * turn + (l >> 4u)], countOneBits(bits));
}
// All threads together: each takes every `GROUP`th of the marked weights. The rows that lie in `line` are consecutive from `row_from`.
fn break_out(job: Job, origin: vec3i, l: u32, turn: u32, row_from: u32, breaks: bool) {
    // Each thread takes its weights in order. Walk the twelve counts once, carrying on from the last weight.
    var b = 0u;
    var begin = 0u;
    var end = atomicLoad(&marked[12u * turn]);
    for (var i = l; ; i += GROUP) {
        while (i >= end) {
            b++;
            if (b == 12u) { return; }
            begin = end;
            end += atomicLoad(&marked[12u * turn + b]);
        }
        var left = i - begin;
        var r = 16u * b;
        for (; r < GROUP - 1u; r++) { let n = countOneBits(marks[r]); if (left < n) { break; } left -= n; }
        // Which of its bits is that: is it among the first 16, then of those left the first 8, and so on.
        let bits = marks[r];
        var x = 0u;
        for (var w = 16u; w > 0u; w >>= 1u) {
            let n = countOneBits((bits >> x) & ((1u << w) - 1u));
            if (left >= n) { left -= n; x += w; }
        }
        let o = SIDE * r + x;
        let row = r + row_from;
        let word = line[o];
        let much = RULE.rule.breaks * vec2f(vec2u(extractBits(word, 14u, 8u), extractBits(word, 22u, 8u))) / 255.0;
        var value = GOES_MOST * (f32(word & 16383u) / 8191.5 - 1.0);
        let yz = vec2u(row % SIDE, row / SIDE);
        if ((word & STREWN) != 0u) {
            var apart = vec2f(1.0);
            if (any_in_beds()) { apart = off_both(r, x); }
            let broken = select(much.y / max(apart.y, 0.01), much.x / max(apart.x, 0.01), apart.x > apart.y);
            value -= apart.y * loose_out(weight_at(origin, x, yz, job.level), job.level, loose_at(on_side(yz), x, broken, breaks));
        }
        if (breaks && max(much.x, much.y) > least_broken(job.level) && abs(value) < goes_by(job.level)) { value -= reaches(value, job.level) * breaks_here(job, origin, vec3u(x, yz), value, much); }
        line[o] = bitcast<u32>(value);
    }
}
// How the parent's ground lies at a weight: from the very weights that this one was made of, so bricks that share it have the same ones. With the eight nearest alone, as it was, the lattice cut off five times as many
// lumps of rock, which hung in the air.
// Take the derivative in x and the value for y and z together. Two adjacent words hold all three weights.
fn slope_row(word: u32, x: u32, along: vec3f, change: vec3f, factor: vec3f) -> vec3f {
    let row = three_at(src[word], src[word + 1u], x);
    let v = dot(row, along);
    return vec3f(dot(row, change), v, v) * factor;
}
fn slope_here(w: vec3u) -> vec3f {
    let on = (w & vec3u(1u)) == vec3u(1u);
    let i = w >> vec3u(1u);
    let base = (i.x >> 1u) + 6u * (i.y + 11u * i.z);
    let along = select(vec3f(0.5, 0.5, 0.0), vec3f(0.125, 0.75, 0.125), on.x);
    let change = select(vec3f(-1.0, 1.0, 0.0), vec3f(-0.5, 0.0, 0.5), on.x);
    let y0 = select(vec3f(0.5, -1.0, 0.5), vec3f(0.125, -0.5, 0.125), on.y);
    let y1 = select(vec3f(0.5, 1.0, 0.5), vec3f(0.75, 0.0, 0.75), on.y);
    var r = vec3f(0.0);
    for (var z = 0u; z < 2u + u32(on.z); z++) {
        let word = base + 66u * z;
        let deep = select(vec3f(0.5, 0.5, select(-1.0, 1.0, z > 0u)),
                          vec3f(vec2f(select(0.125, 0.75, z == 1u)), 0.5 * f32(z) - 0.5), on.z);
        r += slope_row(word, i.x, along, change, y0 * deep);
        r += slope_row(word + 6u, i.x, along, change, y1 * deep);
        if (on.y) { r += slope_row(word + 12u, i.x, along, change, vec3f(0.125, 0.5, 0.125) * deep); }
    }
    return r;
}
// How far the pieces of both sizes move the ground at a weight, which is `d` cells off. `much`: how much each breaks it.
fn breaks_here(job: Job, origin: vec3i, w: vec3u, d: f32, much: vec2f) -> f32 {
    let level = job.level;
    let at = weight_at(origin, w.x, w.yz, level);
    let size = u32(block_level(level));
    let f = vec3f(between_corners(w.x), on_side(w.yz));
    var face = vec3f(0.0);
    if (cuts_lines(level) || (size >= COLUMNS_IN && size <= COLUMNS_IN + 1u)) { face = mix(mix(mix(facing[0], facing[1], f.x), mix(facing[2], facing[3], f.x), f.y), mix(mix(facing[4], facing[5], f.x), mix(facing[6], facing[7], f.x), f.y), f.z); }
    let sort = mix(mix(mix(sorts[0], sorts[1], f.x), mix(sorts[2], sorts[3], f.x), f.y), mix(mix(sorts[4], sorts[5], f.x), mix(sorts[6], sorts[7], f.x), f.y), f.z);
    let relief = mix(mix(mix(corners[0].x, corners[1].x, f.x), mix(corners[2].x, corners[3].x, f.x), f.y), mix(mix(corners[4].x, corners[5].x, f.x), mix(corners[6].x, corners[7].x, f.x), f.y), f.z);
    var column = vec2f(0.0);
    let rock = style_at(RULE.rule, sort.z, sort.x, sort.y, level);
    if (rock.much <= 0.0) { return 0.0; }
    var out = 0.0;
    var built = unbuilt(d);
    var slope = vec3f(0.0);
    var turned = 0u;
    var shows = 0.0;
    var chipped = 0.0;
    // Once both sizes are splinters, neither asks how the blocks lie or how far off a boulder stands.
    if (blocks_at(level)) {
        slope = slope_here(w);
        chipped = at_edges(length(slope));
        turned = set_of(mix(mix(mix(leans[0], leans[1], f.x), mix(leans[2], leans[3], f.x), f.y), mix(mix(leans[4], leans[5], f.x), mix(leans[6], leans[7], f.x), f.y), f.z));
        let off = mix(mix(mix(to_stone(0u), to_stone(1u), f.x), mix(to_stone(2u), to_stone(3u), f.x), f.y), mix(mix(to_stone(4u), to_stone(5u), f.x), mix(to_stone(6u), to_stone(7u), f.x), f.y), f.z);
        // Blocks show on walls alone. Those of a large stone show all round it.
        shows = max(on_walls(tilt_of(slope, vec3f(ways.c) / WAY)), stony(off) / STONES_BREAK);
    }
    if (RULE.shapes[rock.kind].form >= 3u && level <= 22u && blocks_at(level)) {
        let raised = landmark(RULE.shapes[rock.kind].form,ways,at,level,d,max(much.x,much.y));
        if (raised >= 0.0) { return raised * rock.much; }
    }
    let spire = RULE.shapes[rock.kind].form == 1u || RULE.shapes[rock.kind].form == 3u;
    if (spire && level>=BANDS_AT && level<=22u) {
        column = colonnade(RULE.shapes[rock.kind],ways,at,level,d,slope,max(much.x,much.y));
        if (column.y>=1.0) { return column.x*rock.much; }
    }
    if (level < BANDS_AT || level == BANDS_AT || (level == LOW_AT && shows <= 0.0 && RULE.shapes[rock.kind].form != 4u)) {
        let kind = mix(mix(mix(kinds[0].xyz, kinds[1].xyz, f.x), mix(kinds[2].xyz, kinds[3].xyz, f.x), f.y), mix(mix(kinds[4].xyz, kinds[5].xyz, f.x), mix(kinds[6].xyz, kinds[7].xyz, f.x), f.y), f.z);
        return mix(bands_out(at, level, d, slope, kind, ways, joint_for(rock.kind, 0u, false, turned), vec3f(RULE.rule.bands, RULE.rule.gullies, RULE.rule.piers), RULE.shapes[rock.kind].strata, rock, much.x, relief),column.x*rock.much,column.y);
    }
    if ((RULE.shapes[rock.kind].form == 2u || RULE.shapes[rock.kind].form == 4u) && level >= BANDS_AT && level <= 22u) {
        return formation(RULE.shapes[rock.kind],ways,at,level,d,slope,max(much.x,much.y)) * rock.much;
    }
    // The larger pieces first, for the smaller lie on their faces.
    for (var old = min(size, 1u) + 1u; old > 0u; old--) {
        let k = size + 1u - old;
        if (k == 0u || much[old - 1u] <= 0.0) { continue; }         // size 0 is bands
        if (k < BLOCKS && shows <= 0.0 && (k < COLUMNS_IN || RULE.shapes[rock.kind].columns <= 0.0)) { continue; }
        let broken = much[old - 1u] * rock.much;
        let whole = break_wave(2u * old - 1u, at.at, whole_bits(k), whole_seed(k)) + chipped;
        var bent = 0.0;
        if (k >= COLUMNS_IN) { bent = break_wave(2u * old - 2u, at.at, bend_bits(k), bend_seed(k)); }
        if (k < BLOCKS && !is_column(k, bent, RULE.shapes[rock.kind])) { built = build(built, rock.kind, joint_for(rock.kind, k, old == 1u, turned), RULE.shapes[rock.kind], at, level, k, d, slope, broken, whole, shows); continue; }
        out += broken * size_out(joint_for(rock.kind, k, old == 1u, u32(bent > 0.0)), RULE.shapes[rock.kind], at, level, k, bent, whole, face);
    }
    if (cuts_lines(level)) {
        // All four folds already fit in the corner sums at these levels.
        let a = mix(mix(kinds[0].w,kinds[1].w,f.x),mix(kinds[2].w,kinds[3].w,f.x),f.y);
        let b = mix(mix(kinds[4].w,kinds[5].w,f.x),mix(kinds[6].w,kinds[7].w,f.x),f.y);
        out += wear_at(RULE.shapes[rock.kind],ways,at,level,d,mix(a,b,f.z),face,much.x)*rock.much;
    }
    return mix(in_all(out + moved(d, built.want)) * far_from_turn(at.at, 16384.0),column.x*rock.much,column.y);
}
// One of their waves, from the slopes kept. These lie where their numbers modulo 4 say, so nobody needs to know where the brick begins.
fn break_wave(wave: u32, at: vec3i, bits: u32, seed: u32) -> f32 {
    let here = cell_in(at, bits, seed);
    let c = vec3u(here.at) & vec3u(3u);
    let d = (c + 1u) & vec3u(3u);
    let ways_ = vec4u(break_waves[16u * wave + c.y + 4u * c.z], break_waves[16u * wave + d.y + 4u * c.z], break_waves[16u * wave + c.y + 4u * d.z], break_waves[16u * wave + d.y + 4u * d.z]);
    return between(Run(across((ways_ >> vec4u(6u * c.x)) & vec4u(63u), here.t.yz), across((ways_ >> vec4u(6u * d.x)) & vec4u(63u), here.t.yz)), here.t.x);
}
fn keep_break_waves(origin: vec3i, level: u32, l: u32) {
    let old = l >> 5u;
    let size = u32(block_level(level));
    if (size < old) { return; }
    let k = size - old;
    let second = ((l >> 4u) & 1u) == 1u;
    let bits = select(bend_bits(k), whole_bits(k), second);
    let seed = select(bend_seed(k), whole_seed(k), second);
    let first = cell_in(weight_at(origin, 0u, vec2u(0u), level).at, bits, seed).at + vec3i(0, i32(l & 3u), i32((l >> 2u) & 3u));
    var row = 0u;
    for (var x = 0; x < 4; x++) { row |= slope_of(first + vec3i(x, 0, 0), seed) << (6u * (u32(first.x + x) & 3u)); }
    let c = vec3u(first) & vec3u(3u);
    break_waves[(l & 112u) + c.y + 4u * c.z] = row;
}
fn any_in_beds() -> bool { return (atomicLoad(&in_beds[0]) | atomicLoad(&in_beds[1]) | atomicLoad(&in_beds[2])) != 0u; }

// The beds of the rock, cut in at the first level that can hold them: in any brick, coarse or with a fault through it.
fn beds_row(list: u32, job: Job, origin: vec3i, first: u32, yz: vec2u, close: u32, k: u32) {
    let steps = 1 << (ROOT_BITS - 4u - job.level);
    let f = on_side(yz);
    let kind_a = mix(mix(kinds[0], kinds[2], f.x), mix(kinds[4], kinds[6], f.x), f.y);
    let kind_b = mix(mix(kinds[1], kinds[3], f.x), mix(kinds[5], kinds[7], f.x), f.y);
    let relief_a = mix(mix(corners[0].x, corners[2].x, f.x), mix(corners[4].x, corners[6].x, f.x), f.y);
    let relief_b = mix(mix(corners[1].x, corners[3].x, f.x), mix(corners[5].x, corners[7].x, f.x), f.y);
    let folded = FOLD_BITS - job.level;
    let low = vec3i(lowest[0], lowest[1], lowest[2]);
    let slip = f32(rock >> 8u) * 0.5;
    let faulted = (rock & 2u) != 0u;
    let stones = (atomicLoad(&in_beds[0]) | atomicLoad(&in_beds[1]) | atomicLoad(&in_beds[2])) != 0u;
    if (stones) { keep_off_row(list, first / SIDE, yz, false); }
    var fold_a = Walk(Run(vec2f(0.0), vec2f(0.0)), NOWHERE);
    var fold_b = fold_a;
    var fold_c = fold_a;
    var ripple = fold_a;
    var u = vec4f(0.0);
    for (var x = 0u; x < SIDE; x++) {
        let at = origin + (vec3i(vec3u(x, yz)) - 1) * steps;
        if (17u < folded) { u.x = run_on(&fold_a, at, 17u, 61u); }
        if (14u < folded) { u.y = run_on(&fold_b, at, 14u, 62u); }
        if (12u < folded) { u.z = run_on(&fold_c, at, 12u, 63u); }
        if (k >= 2u) { u.w = run_on(&ripple, at, 10u, 33u); }
        if ((close & (1u << x)) == 0u) { continue; }
        let kind = mix(kind_a, kind_b, between_corners(x));
        if (kind.x <= 0.0) { continue; }
        var apart = 1.0;
        if (stones) { apart = off_stones(first / SIDE, x); }
        if (apart <= 0.0) { continue; }
        let value = weight(first + x);
        var d = altitude(Spot(at, vec3f(0.0))) - value * cell_size(job.level) + kind.w;
        if (17u < folded) { d += FOLDS[1].y * between(fold_a.run, u.x); }
        if (14u < folded) { d += FOLDS[2].y * between(fold_b.run, u.y); }
        if (12u < folded) { d += FOLDS[3].y * between(fold_c.run, u.z); }
        if (k >= 2u) { d += RIPPLE * between(ripple.run, u.w); }
        var ledge_ = 0.0;
        if (faulted) { ledge_ = ledge_at(d, kind.xyz, k); }
        else { ledge_ = ledge_here(d + slip, kind.x, k, low); }
        line[first + x] = bitcast<u32>(value - ledge_ * ledges_show(mix(relief_a, relief_b, between_corners(x)), k) * apart);
    }
}
// The same without a fault and from level `SMOOTH` on: the three folds and the ripples side by side, so there is one question at each
// weight, whether any of them passes into its next cell, and not four.
fn smooth_beds_row(list: u32, job: Job, origin: vec3i, first: u32, yz: vec2u, close: u32, k: u32) {
    let steps = 1 << (ROOT_BITS - 4u - job.level);
    let f = on_side(yz);
    let kind_a = mix(mix(kinds[0].xw, kinds[2].xw, f.x), mix(kinds[4].xw, kinds[6].xw, f.x), f.y);
    let kind_b = mix(mix(kinds[1].xw, kinds[3].xw, f.x), mix(kinds[5].xw, kinds[7].xw, f.x), f.y);
    let relief_a = mix(mix(corners[0].x, corners[2].x, f.x), mix(corners[4].x, corners[6].x, f.x), f.y);
    let relief_b = mix(mix(corners[1].x, corners[3].x, f.x), mix(corners[5].x, corners[7].x, f.x), f.y);
    let low = vec3i(lowest[0], lowest[1], lowest[2]);
    let slip = f32(rock >> 8u) * 0.5;
    let stones = (atomicLoad(&in_beds[0]) | atomicLoad(&in_beds[1]) | atomicLoad(&in_beds[2])) != 0u;
    if (stones) { keep_off_row(list, first / SIDE, yz, false); }
    // How much each counts at this level: the longer folds lie in the corners already.
    let much = select(vec4f(0.0), vec4f(FOLDS[1].y, FOLDS[2].y, FOLDS[3].y, RIPPLE), vec4<bool>(k < 2u, k < 3u, k < 4u, 1u < k));
    let from_ = origin - steps;
    let long = vec4f(131072.0, 16384.0, 4096.0, 1024.0);    // the waves, in steps
    let begin = vec4f(from_.xxxx & (vec4i(long) - 1)) / long;
    let shift = fract(vec4f(61.0, 62.0, 63.0, 33.0) * 0.618);
    var cell = vec4f(-1.0);
    var before_x : vec4f;       // of four runs
    var before_y : vec4f;
    var behind_x : vec4f;
    var behind_y : vec4f;
    for (var x = 0u; x < SIDE; x++) {
        let way = begin + f32(x) * f32(steps) / long;
        let g = fract(way) + shift;
        let here = floor(way) + floor(g);
        if (any(here != cell)) {
            let c = vec4u(here - floor(begin + shift));
            let a = kept_run(3u, c.x, from_, steps, yz);
            let b = kept_run(4u, c.y, from_, steps, yz);
            let d = kept_run(5u, c.z, from_, steps, yz);
            let e = kept_run(6u, c.w, from_, steps, yz);
            before_x = vec4f(a.before.x, b.before.x, d.before.x, e.before.x);
            before_y = vec4f(a.before.y, b.before.y, d.before.y, e.before.y);
            behind_x = vec4f(a.behind.x, b.behind.x, d.behind.x, e.behind.x);
            behind_y = vec4f(a.behind.y, b.behind.y, d.behind.y, e.behind.y);
            cell = here;
        }
        if ((close & (1u << x)) == 0u) { continue; }
        let t = fract(g);
        let bent = dot(much, mix(before_x * t + before_y, behind_x * (t - 1.0) + behind_y, t * t * t * (t * (t * 6.0 - 15.0) + 10.0)));
        let part = between_corners(x);
        let kind = mix(kind_a, kind_b, part);
        var apart = 1.0;
        if (stones) { apart = off_stones(first / SIDE, x); }
        let value = weight(first + x);
        let deep = altitude(Spot(from_ + vec3i(vec3u(x, yz)) * steps, vec3f(0.0))) - value * cell_size(job.level) + kind.y + bent + slip;
        line[first + x] = bitcast<u32>(value - ledge_here(deep, max(kind.x, 0.0), k, low) * mix(0.15, 1.0, mix(relief_a, relief_b, part)) * apart);
    }
}
// Stones came from elsewhere: the beds of the hill do not go on in them. Those the ground has swallowed are ground by now, so they
// must be asked for. How far the beds of a row keep off them, a byte for each weight. Apart from the beds, whose waves
// leave no room for the shape of a stone: a third of a thread's numbers had to be put aside for each.
var<workgroup> aside : array<u32, 960>;
fn off_stones(l: u32, x: u32) -> f32 { return f32(extractBits(aside[5u * l + (x >> 2u)], 8u * (x & 3u), 8u)) / 255.0; }
// Rock is broken in two sizes at a time, and a stone that has been ground for a while breaks like all rock, in pieces much smaller than itself. So one of the two may go on over it where the other may not.
// Half a byte each then.
fn off_both(l: u32, x: u32) -> vec2f { let b = extractBits(aside[5u * l + (x >> 2u)], 8u * (x & 3u), 8u); return vec2f(vec2u(b & 15u, b >> 4u)) / 15.0; }
// The face of such a stone is rock, however green the ground round it: boulders in a meadow were as smooth as eggs. By then it is large beside the brick, so it is asked for at the corners only.
// All threads share them out, each a stone and a corner: with one thread for all the stones of a corner the others waited for it.
fn look_for_stones(list: u32, level: u32, l: u32) {
    let near = lists[list].near;
    for (var i = l; i < 8u * lists[list].far; i += GROUP) {
        let j = near + (i >> 3u);
        if ((atomicLoad(&in_beds[j >> 5u]) & (1u << (j & 31u))) == 0u) { continue; }
        let s = lists[list].stones[ROOM_ - 1u - (j - near)];
        if (!breaks_too(s.size, level, 0u)) { continue; }
        let corner_ = 16.0 * vec3f(vec3u(i, i >> 1u, i >> 2u) & vec3u(1u));
        // Only one that every brick with that corner has in its list.
        let gap = corner_ - s.at;
        if (dot(gap, gap) > (s.bound + 4.0) * (s.bound + 4.0)) { continue; }
        let off = stone_at(s, corner_).w;
        atomicMax(&nearness[i & 7u], u32(max(NO_STONE - off, 0.0) * 2048.0));
    }
}
// Cells from a corner to the nearest of them. Kept as how much nearer than `NO_STONE` that is, so that nobody has to write down that there is none.
const NO_STONE = 1000.0;
fn to_stone(c: u32) -> f32 { return NO_STONE - f32(atomicLoad(&nearness[c])) / 2048.0; }
const STONES_BREAK = 0.45;      // as much as rock on its own hill they looked like heaps of gravel
fn stony(off: f32) -> f32 { return STONES_BREAK * (1.0 - smoothstep(1.5, 4.0, abs(off))); }
fn keep_off_row(list: u32, l: u32, yz: vec2u, both: bool) {
    for (var x = 0u; x < 5u; x++) { aside[5u * l + x] = 0xffffffffu; }
    let near = lists[list].near;
    let yz_f = vec2f(vec2i(yz) - 1);
    for (var word = 0u; word < 3u; word++) {
        for (var bits = atomicLoad(&in_beds[word]); bits != 0u; bits &= bits - 1u) {
            let j = 32u * word + firstTrailingBit(bits);
            let s = lists[list].stones[select(ROOM_ - 1u - (j - near), j, j < near)];
            let most = s.bound + 4.0;
            let level = lists[list].job.level;
            let young = s.size + SWALLOWED >= level;
            let own = both && breaks_too(s.size, level, 0u);
            if (own && breaks_too(s.size, level, 2u)) { continue; }
            let ball = packed_ball(s.at, s.bound);
            // Visit just the chord through this row. A young stone uses the rounded ball,
            // an older one's distance is at least the distance to its bounding sphere.
            // Round the ends outwards and keep the original sphere test below.
            let rounded = unpacked_ball(ball);
            let centre = select(s.at, rounded.xyz, young);
            let radius = select(s.bound + 3.5, rounded.w + CLEAR_OF, young) + 0.01;
            let delta = yz_f - centre.yz;
            let square = radius * radius - dot(delta, delta);
            if (square <= 0.0) { continue; }
            let span = sqrt(square);
            let mid = centre.x + 1.0;
            let end = min(SIDE, u32(max(0.0, mid + span + 1.0)));
            for (var x = u32(max(0.0, mid - span)); x < end; x++) {
                let i = vec3f(f32(i32(x) - 1), yz_f);
                let off = i - s.at;
                if (dot(off, off) >= most * most) { continue; }
                var clear = 0.0;
                if (young) { clear = off_ball(ball, i); } else { clear = smoothstep(1.0, 3.5, stone_at(s, i).w); }
                let o = 5u * l + (x >> 2u);
                let at = 8u * (x & 3u);
                let was = extractBits(aside[o], at, 8u);
                if (!both) { aside[o] = insertBits(aside[o], min(was, u32(255.0 * clear)), at, 8u); continue; }
                let apart = u32(15.0 * clear + 0.5);
                aside[o] = insertBits(aside[o], select(min(was & 15u, apart), was & 15u, own) | (min(was >> 4u, apart) << 4u), at, 8u);
            }
        }
    }
}

// The beds that a brick may meet, round the one that the surface cuts in its middle: how much those of the two thickest sizes let
// the thinner show, and the tones of the size this level cuts. A weight reads three of these; it made up to twelve hashes for
// them. A brick lies within five beds of its middle, folds and all, unless a fault runs through it: then it does without.
const TABLED = 16u;
var<workgroup> beds : array<u32, 48>;           // where one ends, 12 bits, its number and the next one's, 10 bits each
var<workgroup> lowest : array<i32, 3>;
var<workgroup> rock : u32;                      // 1: has beds. 2: with a fault in them. From bit 8: else how far they have slipped, half metres
fn lay(job: Job, k: u32, l: u32) {
    let slot = l / TABLED;
    let size = select(slot, k, slot == 2u);
    let d = deep_of(job);
    let low = i32(floor(d / thickness(size))) - i32(TABLED / 2u);
    let here = bed_of(low + i32(l % TABLED), 70u + size);
    let there = bed_of(low + i32(l % TABLED) + 1, 70u + size);
    let two = select(vec2f(here.z, there.z), 0.5 + 0.5 * vec2f(here.y, there.y), slot == 2u);
    beds[l] = u32(round(here.x * 4095.0)) | (u32(round(two.x * 1023.0)) << 12u) | (u32(round(two.y * 1023.0)) << 22u);
    if (l % TABLED == 0u) { lowest[slot] = low; }
}
fn bed_here(d: f32, slot: u32, size: u32, low: i32, soft: f32) -> f32 {
    let t = d / thickness(size);
    let i = floor(t);
    let idx = i32(i) - low;
    var word = 0u;
    if (idx < 0 || idx >= i32(TABLED)) {
        var here = vec3f(0.0);
        var there = vec3f(0.0);
        for (var n = 0; n < 2; n++) {
            let b = bed_of(i32(i) + n, 70u + size);
            if (n == 0) { here = b; } else { there = b; }
        }
        let two = select(vec2f(here.z, there.z), 0.5 + 0.5 * vec2f(here.y, there.y), slot == 2u);
        word = u32(round(here.x * 4095.0)) | (u32(round(two.x * 1023.0)) << 12u) | (u32(round(two.y * 1023.0)) << 22u);
    } else {
        word = beds[TABLED * slot + u32(idx)];
    }
    let end = f32(word & 4095u) / 4095.0;
    return mix(f32((word >> 12u) & 1023u), f32(word >> 22u), smoothstep(end - soft, end + soft, t - i)) / 1023.0;
}
// `ledge_at` (field.wgsl), read from there.
fn ledge_here(d: f32, share: f32, k: u32, low: vec3i) -> f32 {
    var show = 1.0;
    if (k >= 1u) { show *= mix(0.12, 1.25, bed_here(d, 0u, 0u, low.x, 0.03)); }
    if (k >= 2u) { show *= mix(0.12, 1.25, bed_here(d, 1u, 1u, low.y, 0.03)); }
    return share * (2.0 * bed_here(d, 2u, k, low.z, 0.04) - 1.0) * show * LEDGES[k];
}

// What the wide waves make of a corner.
fn corner(list: u32, job: Job, l: u32, kept: bool) {
    let relief = relief_of(vec3f(wide[l], wide[8u + l], wide[16u + l]));
    let kind = kind_of(vec4f(wide[40u + l], wide[48u + l], wide[56u + l], wide[64u + l]));
    var fold = 0.0;
    for (var j = 0u; j < 4u; j++) { if (u32(FOLDS[j].x) >= FOLD_BITS - job.level) { fold += FOLDS[j].y * wide[88u + 8u * j + l]; } }
    corners[l] = vec2f(relief, rockiness_of(vec2f(wide[72u + l], wide[80u + l]), relief));
    kinds[l] = vec4f(kind, fold);
    let at = Spot(corner_of(job.at + vec3i(vec3u(l & 1u, (l >> 1u) & 1u, l >> 2u)), job.level), vec3f(0.0));
    let arid = arid_of(at, vec2f(wide[24u + l], wide[32u + l]));
    soils[l] = RULE.rule.meadows * deep_soil(relief, arid);
    let reach = province_of(wide[168u + l] + 0.5 * wide[176u + l], relief, sand_from(arid), kind);
    sorts[l] = vec3f(reach, layered(kind), district(relief,arid,kind,reach));
    if (job.level >= CLAY_FROM) {
        let flat_ = RULE.rule.pans * pans_in(sand_from(arid), relief);
        var clay = 0.0;
        if (flat_ > 0.1) { clay = clay_share(at, flat_, 0.1).x; }
        let sand = smoothstep(0.35, 0.85, sand_from(arid) * (1.0 - 0.8 * relief));
        // No ripples on mud, and no pieces under a meadow or where they would roll on: loose rock lies on slopes of up to 35 degrees. Nor in a meadow, where they lie deep in the soil: under its turf each was a dark hole.
        let lies = 1.0 - smoothstep(0.10, 0.20, tilt_of(facing[l], normalize(vec3f(at.at))));
        loose[l] = vec3f(smoothstep(0.30, 0.70, clay), sand * (1.0 - smoothstep(0.02, 0.35, clay)), RULE.rule.gravel * lies * (1.0 - clay) * (1.0 - 0.8 * sand) * (0.10 * smoothstep(0.05, 0.15, relief) + 0.75 * smoothstep(0.10, 0.60, relief)) * (1.0 - 0.6 * corners[l].y) * (1.0 - min(soils[l], 1.0)));
    }
    if (kept) { keep_land(list, job, l, relief, kind); }
}
