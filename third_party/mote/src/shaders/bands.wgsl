// WHY: the large shape of a mountainside. Its beds are of very different thickness, and of very different hardness: a hard one stands as a wall, one of 60 m over ten thin ones, and between two walls lies a bench, where
// soil, scree and snow stay. How hard a bed must be for that goes by how steep the land is. On a gentle slope hardly any does, on a steep one nearly all do, and then one wall stands on the next. Before, blocks of 80 m made all
// of that, each as high as the next, and whole ranges wore even steps like the lines of a map, on gentle slopes as well as on cliffs.
//
// A wall follows the joints, in piers of some 30 m that stand further forward or lie further back, each with its own lot for each bed; and water has cut gullies through all of them, from top to bottom. One level does it, whose cells of 8 m
// can hold it, and it moves the ground by three cells at most. The next ones break the walls into blocks (blocks.wgsl).
//
// Hills and benches have the same in small, with beds of 4 and 13 m, by a level whose cells are of 2 m: low walls that follow a bed for a hundred metres and end, and between them whole ground. There rock used to be broken wherever it crops
// out, in patches of 16 m, and dry hills were like a sponge.
//
// The hard beds here are the light ones of the colours (`bed_of`, field.wgsl), so painted bands and walls are the same ones. Uses field.wgsl and blocks.wgsl.

const GRANITE   = 0u;
const GNEISS    = 1u;
const SLATE     = 2u;
const LIMESTONE = 3u;
const SANDSTONE = 4u;
const BASALT    = 5u;
// Mark families can be shared by unrelated IDs.
const VEINED = 6u;
const LAMINATED = 7u;
const FERRIC = 8u;
const RILLED = 9u;
const POROUS = 10u;

// Neighbouring massifs accumulate different thicknesses of rock. Scale
// about the same contact near 2 km so a small change in thickness cannot
// shift every seam of a valley. The arch survey and cavities use it too.
fn great_interval(s: Spot) -> f32 {
    let basin = noise_in(s,22u,9082u)+0.32*noise_in(s,21u,9083u);
    return 208.0+153.0*smoothstep(0.055,0.45,basin)-83.0*smoothstep(0.055,0.47,-basin);
}
// In a thrust belt, short folds bend a resistant layer up out of
// several neighbouring faces. A gentler province can flatten those folds.
fn great_fold(s: Spot) -> f32 {
    let strain = smoothstep(-0.21,0.39,noise_in(s,21u,9090u));
    let buckle = noise_in(s,17u,61u);
    let bend = mix(77.0,274.0,strain)*buckle+83.0*strain*buckle*abs(buckle);
    return 1.31*(folds(s,18u,21u)+folds(s,0u,17u))+bend;
}
fn great_shift(width: f32) -> f32 { return 10.0*(width-208.0); }

struct Stratum { low : f32, high : f32, hard : f32, lot : u32 }         // from where to where, metres in the beds
struct BedAt { low : f32, high : f32, tone : f32, thin : f32, i : i32 }
fn laid_at(t: f32, seed: u32) -> BedAt {
    let i = i32(floor(t));
    let here = bed_of(i, seed);
    let below = t - f32(i) < here.x;
    let j = select(i + 1, i - 1, below);
    let beside = bed_of(j, seed);
    if (below) { return BedAt(f32(j) + beside.x, f32(i) + here.x, here.y, here.z, i); }
    return BedAt(f32(i) + here.x, f32(j) + beside.x, beside.y, beside.z, j);
}
// How a mountainside is laid out. `size`: which of the three that is, from the cliffs on. `beds`: metres, how thick they are on the whole, and the thin ones that some are piles of, 0 for none; the last two sizes have those that the
// colours show (`thickness`, field.wgsl). `whole`: rock that has no beds, only joints: its walls are higher, and of one piece.
// `pier`: how wide those are, metres. `out`: how far a whole pier stands forward or lies back, and each of its beds. `need`: how hard a bed must be to stand up on level ground, and on steep, from and to which tilt. `lasts`: the
// waves by which walls end and begin again along their bed, in bits, and how much they count.
// `most`: cells, no further is the ground moved, nor so far in that the bricks before do not reach there (`CUTS_IN`, emit.wgsl). `rugged`: how far the land is high mountains, 0 to 1: more of the rock is bare there.
struct Layout { size : u32, beds : vec2f, pier : f32, out : vec2f, need : vec4f, lasts : vec2f, most : f32 }
fn layout_of(level: u32, whole: bool, rugged: f32) -> Layout {
    if (level == GREAT_AT) { return Layout(0u, vec2f(160.0, 0.0), 110.0, vec2f(20.0, 10.0), vec4f(0.95, 0.35, 0.03, 0.30), vec2f(18.0, 0.6), 1.6); }
    var r = Layout(1u, vec2f(thickness(0u), thickness(1u)), 34.0, vec2f(7.0, 4.0), vec4f(0.95, -0.15, 0.03, 0.36), vec2f(17.0, 0.4), 3.2);
    if (level == LOW_AT) { r = Layout(2u, vec2f(thickness(1u), thickness(2u)), 20.0, vec2f(3.0, 1.5), vec4f(mix(vec2f(0.80, 0.65), vec2f(0.65, 0.40), rugged), 0.0, 0.15), vec2f(15.0, 1.3), 3.2); }
    if (whole) { r.beds = vec2f(1.7 * r.beds.x, 0.0); r.pier *= 1.6; r.out *= 1.3; }
    return r;
}
const THIN_BEDS = 0.62;         // a thick bed that shows thin ones at least this much is a pile of those
fn bed_at_depth(deep: f32, l: Layout) -> Stratum {
    var r = Stratum(0.0, 0.0, 0.0, 0u);
    for (var k = 0u; k < 2u; k++) {         // the thick one, and in a pile the thin one in it. In a loop, as all that is asked twice in this file is: compilers write a function out wherever it is called, and four programs have this in them
        let wide = select(l.beds.x, l.beds.y, k == 1u);
        let t = laid_at(deep / wide, 69u + l.size + k);
        let one = Stratum(t.low * wide, t.high * wide, 0.5 + 0.5 * t.tone * abs(t.tone), hash2(bitcast<u32>(t.i), 7101u + k));      // so that all are as many: `bed_of` has few between hard and soft
        if (k == 1u) { return Stratum(max(r.low, one.low), min(r.high, one.high), 0.35 * r.hard + 0.65 * one.hard, one.lot); }
        r = one;
        if (t.thin < THIN_BEDS || l.beds.y <= 0.0) { break; }
    }
    return r;
}
// How far a bed stands up as a wall, 0 to 1. `tilt`: 1 less the cosine of the slope.
fn stands_up(hard: f32, tilt: f32, need: vec4f) -> f32 { return smoothstep(0.0, 0.2, hard - mix(need.x, need.y, smoothstep(need.z, need.w, tilt))); }

// Gullies: where a wave is zero that is drawn out four times down the slope. Counted along the joints, as they are.
fn drawn_out(at: vec3u, bits: u32, seed: u32) -> f32 {
    let b = vec3u(bits, bits, bits + 2u);
    return noise(vec3i(at >> b), vec3f(at & ((vec3u(1u) << b) - 1u)) / vec3f(vec3u(1u) << b), seed);
}
fn gully_at(ways: Ways, s: Spot) -> f32 {
    let at = vec3u(across_way(ways.a, s, 0.0), across_way(ways.b, s, 0.0), across_way(ways.c, s, 0.0));
    var sum = 0.0;
    for (var k = 0u; k < 2u; k++) { sum += select(1.0, 0.25, k == 1u) * drawn_out(at, 21u - k, 801u + k); }        // 128 m and 64 m
    return 1.0 - smoothstep(0.02, 0.16, abs(sum));
}
const GULLY = 14.0;             // metres deep
fn pier_end(i: i32) -> f32 { return f32(i) + 0.35 * (2.0 * unit(hash2(bitcast<u32>(i), 930u)) - 1.0); }        // in piers
fn lot_of(h: u32) -> f32 { return 2.0 * unit(hash(h)) - 1.0; }

// What all four parts round a place have in common: the slope, along the plumb line, along the joint that the wall follows and across it; how deep in the beds it lies, and how far along the wall.
struct Face { d : f32, rise : f32, along : f32, aside : f32, tilt : f32, cut : f32, deep : f32, x : f32, more : f32 }
// How far off the wall is of bed `b` in pier number `i`, for a place at depth `at`.
fn wall_of(f: Face, l: Layout, how: vec3f, b: Stratum, at: f32, i: i32) -> f32 {
    let k = how.x * stands_up(b.hard + f.more, f.tilt, l.need) * smoothstep(0.015, 0.075, f.tilt) * (1.0 - f.cut);
    let q = bitcast<u32>(i);
    let high = i32(floor(f.deep / 170.0 + unit(hash2(q, 940u))));   // a pier stands forward as a whole for so long, and each bed of it a little more or less
    let along = select(max(abs(f.along), 0.2), max(abs(f.along), 0.25), l.size > 0u);
    let scale = select(along, select(1.0, min(1.0, along / 0.45), l.size > 0u), l.beds.y <= 0.0);
    let out = how.z * scale * dot(l.out, vec2f(lot_of(hash2(q, bitcast<u32>(high))), lot_of(hash2(q, b.lot))));
    let middle = 0.5 * (pier_end(i - 1) + pier_end(i)) * l.pier;
    return (f.d + f.rise * ((at - f.deep) + k * (0.5 * (b.low + b.high) - at)) + k * (out + f.aside * clamp(middle - f.x, -0.6 * l.pier, 0.6 * l.pier))) / mix(1.0, along, k);
}
// Undercuts follow weak beds under a stronger cap. The same fold controls
// the back wall, the roof and the abutments. Fractures run across beds.
// Work in the current level's cells on both the 32 m and 8 m passes.
fn recess(s: Spot, f: Face, bed_: Stratum, l: Layout, d: f32, wall: f32, cell: f32, soluble: f32) -> f32 {
    if (l.size>1u || f.tilt<0.045 || f.rise< -0.76) { return wall; }
    let exposure = smoothstep(0.16,0.53,f.tilt)*(1.0-smoothstep(1.06,1.54,f.tilt));
    let coarse = l.size==0u;
    let bits = select(15u,17u,coarse);
    let flow = noise_in(s,bits,9017u+3u*l.size);
    let split = noise_in(s,bits-1u,9018u+3u*l.size);
    let reach = flow+0.57*f.more+0.22*split;
    let side = smoothstep(0.01,0.34,reach+0.14*soluble);
    let weak = 1.0-smoothstep(0.24,0.73,bed_.hard);
    let strength = side*weak;
    let thickness = (bed_.high-bed_.low)/cell;
    let roof = (bed_.high-f.deep)/cell + 0.46*split;
    let foot = min(thickness-0.75,mix(2.1,4.35,side))+0.50*flow;
    let taper = min(roof-0.39,foot-roof)-0.97*split*split;
    // A broken roof projects over the retreating layer. Only the rock
    // continuous with the parent wall can project or recede here.
    let cut = min(taper,d + l.most*(0.70+0.52*side));
    let shelter = mix(wall,max(wall,cut),strength);
    let cap = side*smoothstep(0.49,0.83,bed_.hard)*smoothstep(0.0,1.22,thickness-roof);
    var value = mix(shelter,min(shelter,d-0.61*l.most),0.72*cap);
    // Water follows a narrow cross-joint, opening occasional steep slots.
    let joint = abs(split+0.23*flow+0.09*f.more);
    let seam = (1.0-smoothstep(0.035,0.178,joint))*smoothstep(0.14,0.48,-reach);
    value = mix(value,max(value,d+l.most*(0.87+0.19*weak)),seam);
    let face = mix(wall,value,exposure);
    // Leave the strongest members in relief as the adjoining rock
    // retreats. A rib follows its actual contact down a dipping slope.
    // The height dies away at each edge and where gullies break it.
    let hold = smoothstep(0.49,0.79,bed_.hard+0.19*f.more);
    let tilt = smoothstep(0.045,0.215,f.tilt)*(1.0-smoothstep(0.86,1.18,f.tilt));
    let dry = smoothstep(-0.09,0.42,0.72*flow-0.78*f.more+0.46*split);
    let edge = min(bed_.high-f.deep,f.deep-bed_.low)/cell;
    let crest = smoothstep(0.0,0.98,edge)*hold*tilt*dry*(1.0-f.cut);
    let shoulder = min(edge*1.2,l.most*(0.88+0.37*hold));
    let spine = max(d-shoulder,0.13-edge);
    return mix(face,min(face,spine),crest);
}

// Where the ground should come to lie, `d_` and that in metres. `slope`: how it lies there, by the parent's weights. `kind`: `rock_kind`, field.wgsl. `joints`: of the blocks that the next levels break out. `how`: `bands`, `gullies` and `piers` of
// `RockRule`.
fn bands_at(s: Spot, d_: f32, slope: vec3f, kind: vec3f, ways: Ways, joints: Ways, how: vec3f, l: Layout, cell: f32, soluble: f32) -> f32 {
    let up = normalize(vec3f(ways.c));
    let n = normalize(slope);
    let rise = dot(n, up);
    let tilt = 1.0 - rise;
    var cut = 0.0;
    if (l.size == 1u && tilt > 0.06) { cut = min(how.y, 1.0) * smoothstep(0.06, 0.20, tilt) * gully_at(ways, s); }
    // The joints as they run over the level ground, and what lies square to each.
    let a = normalize(vec3f(joints.a) - up * dot(vec3f(joints.a), up));
    let b = normalize(vec3f(joints.b) - up * dot(vec3f(joints.b), up));
    let to_a = cross(b, up) / dot(a, cross(b, up));
    let to_b = cross(up, a) / dot(b, cross(up, a));
    let by_a = abs(dot(n, to_a)) > abs(dot(n, to_b));
    let place = vec3f(s.at & vec3i(0xffffff)) * STEP + s.rest;      // within its block of the world, where the joints run straight on
    var fold = 0.0;
    if (l.size==0u) { fold = great_fold(s)+great_shift(l.beds.x); }
    else { fold = folds(s,0u,99u); }
    let deep = altitude(s) + fold + select(0.0, SLIPS.x, kind.y > 0.0) + select(0.0, SLIPS.y, kind.z > 0.0);
    let f = Face(d_ + GULLY * max(how.y, 1.0) * cut, rise, dot(n, select(to_b, to_a, by_a)), dot(n, select(to_a, to_b, by_a)), tilt, cut, deep, dot(place, select(a, b, by_a)), l.lasts.y * noise_in(s, u32(l.lasts.x), 960u));
    // Of four parts it lies in one: of two piers and two beds. As far as the nearest that is not what the place itself is.
    var i = i32(round(f.x / l.pier));
    var end = pier_end(i) * l.pier;
    let before = pier_end(i - 1) * l.pier;
    let after = pier_end(i + 1) * l.pier;
    if (abs(before - f.x) < abs(end - f.x)) { i -= 1; end = before; } else if (abs(after - f.x) < abs(end - f.x)) { i += 1; end = after; }
    let own = select(i + 1, i, f.x < end);
    let next = select(i, i + 1, f.x < end);
    var bed_ : Stratum;
    var other : Stratum;
    var line = deep;
    for (var k = 0u; k < 2u; k++) {
        let one = bed_at_depth(line, l);
        if (k == 1u) { other = one; break; }
        bed_ = one;
        let low = deep - one.low < one.high - deep;
        line = select(one.high + 0.01, one.low - 0.01, low);
    }
    let off = vec2f(abs(deep - line), abs(f.x - end));
    var here = 0.0;
    var r = 0.0;
    for (var j = 0u; j < 4u; j++) {
        let up_ = (j & 1u) != 0u;
        let across_ = j > 1u;
        var b_ = bed_;
        if (up_) { b_ = other; }
        let there = wall_of(f, l, how, b_, select(deep, line, up_), select(own, next, across_));
        if (j == 0u) { here = there; r = abs(here); continue; }
        let far = length(select(vec2f(0.0), off, vec2<bool>(up_, across_)));
        r = min(r, select(length(vec2f(there, far)), far, (there < 0.0) != (here < 0.0)));
    }
    let wall = select(r, -r, here < 0.0);
    if (how.y<=0.0 || l.size>1u) { return wall; }
    let worn = recess(s,f,bed_,l,d_/cell,wall/cell,cell,soluble);
    return mix(wall,cell*worn,min(1.0,how.y)*smoothstep(0.36,0.84,length(slope)));
}
// The same as a level does it, in its cells and outwards. `much`: how far there are any (`breaks_there`); the walls of a mountain have no low ones on them. `rock`: which it is, as in `style_at`.
fn bands_out(s: Spot, level: u32, d: f32, slope: vec3f, kind: vec3f, ways: Ways, joints: Ways, how: vec3f, profile: u32, rock: Broken, much: f32, relief: f32) -> f32 {
    let cell = cell_size(level);
    var there = smoothstep(LEAST_BROKEN, ALL_BROKEN, much) * rock.much;
    if (level == LOW_AT) { there *= 1.0 - smoothstep(0.08, 0.25, tilt_of(slope, vec3f(ways.c) / WAY)); }
    if (there <= 0.0) { return 0.0; }
    if (level == GREAT_AT) {
        // Broad walls survive in resistant outcrops, with breaks between them.
        // Fade at least the one shared 32 m sample on either side of a turn.
        let resist = noise_in(s, 18u, 3781u) + 0.47 * noise_in(s, 16u, 3784u);
        let exposed = 1.0-smoothstep(0.37,0.81,dot(normalize(slope),normalize(vec3f(ways.c))));
        there *= mix(0.27 + 0.71 * smoothstep(-0.04, 0.49, resist),1.0,exposed) *
                 smoothstep(0.50, 1.0, far_from_turn(s.at + vec3i(floor(s.rest / STEP)), 16384.0));
    }
    let bed = unpack4x8unorm(profile) * vec4f(vec3f(255.0/256.0), 1.0);
    var l = layout_of(level, rock.role == 0u && bed.w == 0.0, smoothstep(0.5, 1.0, relief));
    if (level == GREAT_AT) {
        // Resistant units run wider, while the small beds still track the painted seams.
        l.beds.x = great_interval(s);
        l.out *= 1.25;
    }
    if (level == BANDS_AT) {
        // Leave the thin painted beds in place. Some cliffs break on
        // almost every contact, others expose several as a single face.
        let massif = smoothstep(-0.39,0.43,noise_in(s,20u,9084u));
        l.need.y += (massif-0.40)*0.67;
        l.out *= mix(0.69,1.48,massif);
    }
    // Keep levels, painted bed boundaries and the movement budget. Resistance changes which beds survive.
    l.need -= vec4f(vec2f((bed.x - 0.5) * 0.56), 0.0, 0.0);
    l.pier *= bed.z * 2.0;
    let strength = how * vec3f(1.0, bed.y * 2.0, 1.0);
    let soluble = select(0.0,1.0,rock.role==LIMESTONE || rock.role==SANDSTONE);
    var out = d - bands_at(s, d * cell, slope, kind, ways, joints, strength, l, cell, soluble) / cell;
    if (level == GREAT_AT && bed.w > 0.0) {

        // Make a few of the resistant, folded beds into caps. Anchor to the parent
        // surface so samples above and below a ledge agree on the same roof.
        let rise = dot(normalize(slope), normalize(vec3f(ways.c)));
        let warp = noise_in(s,18u,3717u);
        let roof = altitude(s) - d * cell / max(0.75, rise) + 114.0*warp + 19.0*noise_in(s,16u,3719u);
        let cap = laid_at(roof / 156.0, 69u);
        let t = (roof / 156.0 - cap.low) / (cap.high - cap.low);
        let ledge = 156.0 * (cap.high-cap.low) * (smoothstep(0.32,0.68,t)-t);
        let hard = smoothstep(-0.30,0.55,cap.tone+0.75*warp);
        out = mix(out, rise*ledge/cell, min(1.0,how.x)*bed.w*hard*smoothstep(0.68,0.94,rise));
    }
    return there * clamp(out, -l.most, l.most) * far_from_turn(s.at + vec3i(floor(s.rest / STEP)), 16384.0);
}

// Positive union with the parent field. There is no excavated skirt around a root.
// A negative result means the original local rock gets its ordinary treatment.
fn landmark(form: u32, w: Ways, s: Spot, level: u32, d: f32, much: f32) -> f32 {
    // After the coarse mass is established, send tower faces through the same vaults as cliffs.
    if (form==4u && level>BANDS_AT) { return -1.0; }
    let site = relic_at(w,s,form);
    let r = length(site.p);
    if (site.width == 0.0 || r > 40.0) { return -1.0; }
    let h = cell_size(level);
    let coarse = level == GREAT_AT;
    let height = mix(0.42,1.0,site.lot);
    let budget = select(select(1.45,3.08,level==BANDS_AT),1.24,coarse);
    let q = site.p;
    let a = atan2(q.y,q.x+0.00001);
    var edge = 0.0;
    var broken = 1.0;
    if (form == 4u) {
        // Rounded rectangular chimney with a raised, broken parapet and corner pier.
        let u = abs(q + vec2f(0.14*q.y,-0.14*q.x));
        let box = max(u.x*0.88,u.y*1.23);
        edge = min(site.width*0.91-box,site.width-length(u));
        broken = 0.68+0.32*smoothstep(-2.0,2.0,0.52*q.x+q.y+3.0*sin(q.x*0.48+site.phase));
    } else {
        // Hold the centre below broken bark along the cut. The long
        // buttresses are positive, tapering ridges on the original hillside.
        let root = buttress_at(a,r,site);
        let radial = r/site.width;
        let bark = 0.036*sin(11.0*a+site.phase)+0.021*sin(24.0*a-0.5*site.phase);
        let scale = site.width;
        let width = scale*(0.91+bark);
        let side = width-r + min(4.0,0.39*h);
        // Make the trunk first, then raise a sharply bounded, incomplete shell
        // along the very same axis at the four smaller scales. Neither boundary
        // follows the rounded parent normal, even across a steep patch.
        let cap = select(0.70,0.43,coarse);
        var lift = min(budget*height*cap,d+side/h);
        let rootHeight = select(select(1.45,2.74,level==LOW_AT),select(0.58,0.0,coarse),level<=BANDS_AT);
        let spur = min(rootHeight*sqrt(root.y)*smoothstep(0.88,1.07,radial),d+(root.x+min(1.0,0.25*h))/h);
        if (form==5u && radial>1.18 && root.x < -2.0) { return -1.0; }
        if (level>=BANDS_AT) {
            let outer = scale*(0.89+bark) - r;
            let inner = r-scale*(0.595+0.47*bark);
            let brokenBark = splinter(a,site.phase);
            let end = scale*(brokenBark-0.36);
            let shoulder = select(0.0,1.9,level==BANDS_AT);
            let wall = min(min(outer,inner)+shoulder,end);
            let groove = 0.5+0.5*sin(33.0*a+site.phase+0.88*sin(9.0*a));
            let jag = 0.92+0.14*sin(8.0*a+site.phase)+0.08*cos(27.0*a);
            let split = select(0.0,0.49,level>=18u)*pow(groove,4.0);
            let up = min(budget*min(1.0,jag),d+(wall-split)/h);
            let cut = 1.0-smoothstep(0.53,0.76,radial);
            let slab = select(clamp(d+side/h,0.0,0.08)*(1.0-cut),lift,level==BANDS_AT);
            lift = max(up,slab);
            if (level>=17u && radial<1.02) {
                // The surface below the rim breaks across the grain. A flat plane
                // goes through samples in the same local 4 m interval.
                let z = f32(across_way(w.c,s,0.0)&0xffffu)/IN_A_METRE;
                let t = fract((z-d*h)*0.25+site.phase);
                let plane = (smoothstep(0.35,0.65,t)-t)*4.0/h;
                let crown = 1.0-smoothstep(0.73,0.90,radial);
                let lower = select(0.11,0.79,level==LOW_AT);
                lift = max(up,mix(lift,clamp(plane,-0.7,0.7)*cut-lower,crown));
            }
            // A second independent ridge descends beyond the foot. Suppress
            // all the intervening little pillars so the root reads against bare ground.
            if (radial>0.93) { lift=max(lift,spur); }
            // At finer levels trim the rolled lip back to the same upright planes.
            // Only the rim is trimmed. Leave gaps and the buttresses below it alone.
            if (level>=18u && radial>0.52 && radial<0.98 && brokenBark>0.79) {
                let trim = clamp(d+(wall-split)/h,-0.68,budget);
                let near = 1.0-smoothstep(0.05,1.15,abs(wall));
                lift = mix(lift,trim,near*smoothstep(0.79,1.0,brokenBark));
            }
        } else {
            lift=max(lift,spur);
        }
        let trimLimit = select(0.0,-select(0.68,1.44,level==LOW_AT),level>=17u && radial<0.98);
        return clamp(lift,trimLimit,budget)*min(1.0,6.5*much)*(1.0-smoothstep(36.5,40.0,r))*far_from_turn(s.at+vec3i(floor(s.rest/STEP)),16384.0);
    }
    edge += select(min(3.8,0.48*h),7.0,coarse);
    if (edge < -2.7*h) { return -1.0; }
    let lift = min(budget*height*broken,d+edge/h);
    let fade = far_from_turn(s.at+vec3i(floor(s.rest/STEP)),16384.0);
    return max(0.0,lift)*fade*min(1.0,1.9*much);
}

// Shared by brick refinement and the single-point query for the base of a stone.
fn formation(sh: Shape, w: Ways, s: Spot, level: u32, d: f32, slope: vec3f, much: f32) -> f32 {
    let h = cell_size(level);
    let amount = min(1.0, 1.45 * much) * far_from_turn(s.at + vec3i(floor(s.rest / STEP)), 16384.0);
    if (amount <= 0.0) { return 0.0; }
    let x = across_way(w.a, s, 0.0);
    let y = across_way(w.b, s, 0.0);
    let z = across_way(w.c, s, 0.0);
    let q = vec3u(x,y,z);
    let rise = clamp(dot(slope, normalize(vec3f(w.c))), -1.0, 1.0);
    if (sh.form == 2u) {
        // Stretched drainage paths. Tributaries thin, divide and end independently.
        let wash = drawn_out(q,20u,3100u);
        let trunk = drawn_out(q,18u,3101u);
        let branch = drawn_out(q,17u,3102u);
        let runnel = drawn_out(q,16u,3103u);
        let main = abs(trunk + 0.38*branch + 0.10*runnel);
        let split = abs(branch - 0.35*trunk + 0.23*runnel);
        let cut = 1.0-smoothstep(0.0,0.28,main);
        let fork = (1.0-smoothstep(0.0,0.19,split))*smoothstep(-0.19,0.24,wash+trunk);
        let exposure = mix(0.31,1.0,smoothstep(-0.32,0.17,wash)) * mix(0.35,1.0,smoothstep(0.015,0.28,1.0-rise));
        let groove = mix(0.39-cut,0.13-fork,select(0.16,0.66,level>=19u));
        return amount * exposure * clamp(select(1.12,2.48,level>=17u)*groove*select(1.0,0.4,level>20u),-1.38,0.68);
    }
    if (sh.form == 4u) {
        // Porous limestone forms chambers and short arcades beneath a common roof.
        // Each 32 m pocket picks its own axis. The field reaches zero before the
        // coordinate wraps, even for a group of two doors and a high opening.
        let apron = drawn_out(q,20u,3112u);
        let sweep = drawn_out(q,21u,3134u);
        let drift = drawn_out(q,20u,3135u);
        // Bend the coordinates of whole galleries before selecting a site.
        // The support tapers in those same coordinates, before rotation.
        let bent = q + vec3u(vec3i(round(IN_A_METRE*vec3f(22.0*sweep,14.0*drift,16.0*apron))));
        let cell = bent >> vec3u(19u);
        let seed = hash2(cell.x+12011u*cell.y,cell.z+3149u);
        let centre = vec3f(bent & vec3u(0x7ffffu))/IN_A_METRE - 16.0;
        let bend = drawn_out(q,18u,3121u);
        let fine = drawn_out(q,16u,3111u);
        let chance = unit(hash(seed+1u));
        let cluster = smoothstep(-0.24,0.31,sweep+0.46*apron-0.29*drift);
        let strength = smoothstep(0.0,0.11,0.08+0.89*cluster-chance);
        let frame_ = 1.0-smoothstep(12.0,15.8,max(max(abs(centre.x),abs(centre.y)),abs(centre.z)));
        if (strength*frame_>0.0) {
            let t = select(centre,centre.yxz,(seed&4u)!=0u);
            let axis = normalize(vec2f(1.0,1.14*(unit(hash(seed+8u))-0.5)));
            let local = vec3f(dot(t.xy,axis),dot(t.xy,vec2f(-axis.y,axis.x)),t.z);
            let pair = unit(hash(seed+3u))<0.64;
            let ax = local.x + 1.24*bend + 0.110*local.y + 6.2*(unit(hash(seed+2u))-0.5);
            let az = local.z + 9.4*(unit(hash(seed+4u))-0.5) + 0.76*apron + 0.39*fine;
            let rib = abs(local.y - 1.55*bend - 0.12*ax);
            let span = mix(4.0,5.25,unit(hash(seed+5u)));
            let x_ = select(ax,abs(ax)-span,pair);
            let radius = select(4.46,2.96,pair)*(0.84+0.32*unit(hash(seed+6u)));
            let floor_ = mix(3.1,6.0,unit(hash(seed+7u)));
            let cap_ = az + select(0.0,1.2,pair && ax<0.0);
            let portal = max(length(vec2f(x_,0.90*max(0.0,cap_))) - radius,-az-floor_);
            let slit = max(length(vec2f(ax+0.18*az+1.5, max(0.0,az-7.0))) - 1.57,5.2-az);
            let open = min(portal,select(30.0,slit,(seed&2u)!=0u));
            let width = select(9.0,11.65,pair);
            let outer = max(max(rib-3.75,az-10.2+0.08*ax),abs(ax)-width);
            // Raise the piers first, then subtract the opening, including from existing
            // rock. Limit the blind end of the chamber to preserve adjoining walls.
            let tunnel = max(open,rib-10.8);
            let want = max(min(d,outer/h),-tunnel/h);
            let limit = select(1.11,1.95,level==LOW_AT);
            let mould = clamp(d-want,-limit,select(0.67,1.21,level==LOW_AT));
            let edge = 1.0-smoothstep(10.8,14.8,rib);
            let wall = frame_*strength*edge;
            if (wall>0.0) { return amount*wall*mould; }
        }
        // On vertical walls running water streaks, without stamping a stack of
        // identical terraces. Only shallow pool rims follow the irregular beds.
        let gentle = smoothstep(0.42,0.93,rise);
        let t = (altitude(s)+10.0*apron+3.1*bend+0.65*fine)/5.8;
        let bed = laid_at(t,3127u);
        let phase = (t-bed.low)/(bed.high-bed.low);
        let ledge = smoothstep(0.34,0.66,phase)-phase;
        let rim = ledge * smoothstep(-0.42,0.51,bed.tone+apron) * min(5.8/h,2.65);
        let flow = 0.32*bend+0.21*fine;
        return amount*clamp(mix(flow,rim,gentle),-1.02,0.80);
    }
    return 0.0;
}

// Outside a grove the same parent rock continues to fracture and weather.
// x is the pillar displacement, y its weight against ordinary jointed rock.
fn colonnade(sh: Shape, w: Ways, s: Spot, level: u32, d: f32, slope: vec3f, much: f32) -> vec2f {
    let h = cell_size(level);
    let q = vec3u(across_way(w.a,s,0.0),across_way(w.b,s,0.0),across_way(w.c,s,0.0));
    let reach = drawn_out(q,22u,3491u);
    let field = drawn_out(q,21u,3411u) + 0.63*reach;
    let grove = smoothstep(0.045,0.265,field);
    if (grove<=0.0) { return vec2f(0.0); }
    let amount = min(1.0,1.45*much)*far_from_turn(s.at + vec3i(floor(s.rest / STEP)),16384.0);
    let rise = dot(slope,normalize(vec3f(w.c)));
    // High shafts in scattered groves, with empty hillsides between them.
    // A second, finer colonnade only outcrops along distinct belts.
    let iron = sh.form == 3u;
    let drift = vec2u(vec2i(round(IN_A_METRE*vec2f(19.0*reach,8.0*field))));
    let sidewall = smoothstep(-0.26,0.23,rise);
    var lift = 0.0;
    for (var band=0u; band<2u; band++) {
        let close = band==1u;
        if (close && (level<16u || field < 0.13)) { break; }
        let pitch = select(vec2u(32u,56u),vec2u(6u,10u),close);
        let tile = pitch*u32(IN_A_METRE);
        let place = q.xy + drift;
        let c = place+tile/2u;
        let u = vec2f(c%tile)/IN_A_METRE-vec2f(pitch)*0.5;
        let v = vec2f(place%tile)/IN_A_METRE-vec2f(pitch)*0.5;
        let first = dot(u,u)<dot(v,v);
        let ij = select(place/tile,c/tile,first);
        let seed = hash2(ij.x*12011u+ij.y*16229u,select(3757u,3761u,first)+band);
        let chance = smoothstep(0.10,0.41,field);
        let t = unit(seed);
        let density = select(mix(0.01,0.29,chance),mix(0.01,0.96,chance),close)*select(1.0,0.49,iron);
        let presence = smoothstep(0.0,0.084,density-t);
        if (presence==0.0) { continue; }
        let size = unit(hash(seed+4u));
        let offset = (vec2f(unit(hash(seed+6u)),unit(hash(seed+7u)))-0.5)*select(5.6,0.25,close);
        let p = abs(select(v,u,first)-offset);
        let width = select(mix(4.1,11.8,size),mix(1.86,2.56,size),close);
        let edge = width - max(p.x,dot(p,vec2f(0.5,0.8660254)));
        let height = mix(select(0.39,0.64,close),1.0,unit(hash(seed+10u)));
        let limit = select(1.46,3.05,level==BANDS_AT || level==LOW_AT);
        let shoulder = select(min(2.5,0.32*h),min(0.24,0.13*h),close);
        let raised = min(limit*height,d+(edge+shoulder)/h);
        lift = max(lift,raised*presence*select(1.0,smoothstep(0.13,0.27,field),close));
        if (!close && edge>0.0 && presence>0.8) { break; }
    }
    return vec2f(amount * min(1.0,2.0*much) * lift * mix(0.25,1.0,sidewall),grove);
}

// How rock is split: joints, columns and layers are families of planes (`Ways`, blocks.wgsl).
fn down_to(deep: f32) -> u32 { return bitcast<u32>(i32(floor(deep * IN_A_METRE))); }
// A layer's tone, -1 to 1, with layers of about `wide` metres.
fn layer(at: u32, wide: f32, seed: u32) -> f32 {
    let w = u32(wide * IN_A_METRE);
    let i = at / w;
    let h = hash2(i, seed);
    let edge = 0.25 + 0.5 * unit(hash(h));
    return 2.0 * mix(unit(h), unit(hash2(i + 1u, seed)), smoothstep(edge - 0.14, edge + 0.14, f32(at % w) / f32(w))) - 1.0;
}
// How far the nearest split is, metres, and how much it shows, 0 to 1. `come`: a slow wave, along which it opens and closes: no crack in a
// hillside runs from end to end like a ruled line. `broken`: a quick one, which leaves gaps in it.
fn split(at: u32, wide: f32, seed: u32, come: f32, broken: f32) -> vec2f {
    let w = u32(wide * IN_A_METRE);
    let h = hash2(at / w, seed);
    return vec2f(abs(f32(at % w) / f32(w) - mix(0.22, 0.78, unit(h))) * wide, smoothstep(0.35, 1.0, unit(hash(h)) + 0.9 * come + 0.9 * broken));
}
// Of the two upright families the one whose planes run down the slope.
fn down_way(ways: Ways, n: vec3f) -> vec3i { return select(ways.b, ways.a, abs(dot(vec3f(ways.a), n)) < abs(dot(vec3f(ways.b), n))); }

// One set of coordinates for the exposed minerals in both the distance field
// and the colour. The 4 m and 50 cm waves bend the rock. Finer crumbling at
// the edges (rough) only modulates the pigment. Widths are in metres.
struct Lamina { at: u32, wide: f32, seed: u32, thin: f32, fine: u32 }
fn mineral(p: u32, w: Ways, s: Spot, deep: f32, b: vec2f, rough: f32, n: vec3f) -> Lamina {
    switch p {
        case GNEISS: {
            let q = down_to(deep + 0.76*b.y + 0.32*b.x + 0.52*rough);
            return Lamina(q,0.24,822u,0.045,821u);
        }
        case SLATE: {
            let q = across_way((w.a*13+w.c*9)/16,s,0.10*b.x+0.22*b.y+0.5*rough);
            return Lamina(q,0.12,832u,0.016,831u);
        }
        case SANDSTONE: {
            let i = u32(i32(floor(deep/1.1 + 0.15*b.x)));
            let slant = 1.1*(unit(hash2(i,852u))-0.5);
            let across_ = f32(across_way(w.a,s,0.0)&0xfffffu)/IN_A_METRE;
            return Lamina(down_to(deep+slant*across_+0.03*b.x+0.25*rough),0.14,854u,0.035,853u);
        }
        case LAMINATED,FERRIC: {
            let iron = p==FERRIC;
            let q = down_to(deep + 0.12*rough + 0.02*b.x);
            return Lamina(q,select(0.068,0.44,iron),3511u,select(0.009,0.053,iron),3512u);
        }
        case RILLED: {
            let q = across_way(w.a,s,0.21*b.y+0.07*b.x+0.34*rough);
            return Lamina(q,0.42,3521u,0.09,3522u);
        }
        case POROUS: {
            let q = across_way(w.c,s,0.15*b.x+0.07*b.y+0.81*rough);
            return Lamina(q,0.15,3531u,0.017,3532u);
        }
        case GRANITE: {
            let q = across_way((w.a*11+w.c*7)/16,s,0.16*b.y+0.075*b.x+0.24*rough);
            return Lamina(q,0.71,3131u,0.013,0u);
        }
        case VEINED: {
            let q = across_way((w.a*9+w.c*13)/16,s,0.19*b.x+0.06*b.y+0.56*rough);
            return Lamina(q,0.49,3501u,0.021,0u);
        }
        case LIMESTONE: {
            let q = across_way(down_way(w,n),s,0.10*b.x+0.08*b.y+rough);
            return Lamina(q,0.17,843u,0.060,0u);
        }
        default: {
            return Lamina(across_way(w.c,s,0.45*b.x+0.3*b.y+rough),0.9,865u,0.0,0u);
        }
    }
}
fn coarse_line(m: Lamina) -> f32 { return layer(m.at,m.wide,m.seed); }
fn fine_line(m: Lamina) -> f32 { return layer(m.at,m.thin,m.fine); }

// Recess softer rock around the resistant lenses. Only two scales receive
// displacement, each once. A lens terminates along its length wherever
// exposure runs out. Material boundaries use the normal rock.much fade.
fn cuts_lines(level: u32) -> bool { return level==24u || level==26u; }
fn wear_at(sh: Shape, w: Ways, s: Spot, level: u32, d: f32, fold: f32, face: vec3f, broken: f32) -> f32 {
    let p = sh.bits>>24u;
    let wear = f32(sh.per>>24u)/255.0;
    let fine = level==26u;
    let vein = p==GRANITE || p==VEINED;
    if (wear==0.0 || (!fine && vein) || (fine && (p==LIMESTONE || p==BASALT))) { return 0.0; }
    let slope = dot(face,vec3f(w.c))/WAY;
    let exposed = smoothstep(0.04,0.36,1.0-slope)*smoothstep(0.035,0.55,broken);
    if (exposed<=0.0) { return 0.0; }
    let ripple = RIPPLE*noise_in(s,10u,33u) + RIPPLE_FINE*noise_in(s,7u,35u);
    // Granite veins fade in and out with the same slow blotches as
    // their pale seams. The long lava flows follow that bend as well.
    var bend = 0.0;
    if (p==BASALT || p==GRANITE) {
        bend = noise_in(s,15u,38u)+0.6*noise_in(s,13u,37u);
    } else { bend = noise_in(s,10u,34u); }
    let b = vec2f(ripple/RIPPLE,bend);
    var deep = 0.0;
    if (p==GNEISS || p==SANDSTONE || p==LAMINATED || p==FERRIC) {
        deep = altitude(s)-d*cell_size(level)+fold+ripple;
    }
    let m = mineral(p,w,s,deep,b,0.0,face);
    var change = 0.0;
    if (vein || p==LIMESTONE) {
        // Veins protect the ridge. Dissolution furrows in carbonate recede.
        let seam = split(m.at,m.wide,m.seed,b.y,0.0);
        change = (1.0-smoothstep(0.22*m.thin,m.thin,seam.x))*seam.y;
        if (!vein) {
            let faces = abs(vec2f(dot(vec3f(w.a),face),dot(vec3f(w.b),face)))/WAY;
            change *= -smoothstep(0.02,0.22,abs(faces.x-faces.y));
        }
    } else {
        var tone = 0.0;
        if (fine) { tone=fine_line(m); } else { tone=coarse_line(m); }
        change = smoothstep(-0.07,0.76,tone) - 0.46*smoothstep(0.03,0.75,-tone);
        if (p==SANDSTONE) {
            // Cross-beds end where the dip changes or the local 64 m axis turns.
            let phase = fract(deep/1.1 + 0.15*b.x);
            let across_ = f32(across_way(w.a,s,0.0)&0xfffffu)/IN_A_METRE;
            change *= smoothstep(0.0,0.063,min(phase,1.0-phase))*smoothstep(0.0,0.18,min(across_,64.0-across_));
        }
    }
    let patch_ = 0.32+0.68*smoothstep(-0.35,0.29,0.71*b.y-0.42*b.x);
    return 0.91*wear*exposed*patch_*change;
}
