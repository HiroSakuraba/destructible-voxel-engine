// WHY: the records and packings every pass shares. The host reads the layout of Frame and Page
// from this text (src/gpu/layout.ts), so no offset is ever counted by hand.

// The site is constant for the lifetime of a world. programs.ts substitutes
// the planet's basis once at compile time, including in both atomic paths.
const WORLD_TREE = true;
const TREE_UP = vec3f(1,0,0);
const TREE_NORTH = vec3f(0,1,0);
const TREE_EAST = vec3f(0,0,1);
const TREE_ORIGIN = vec3i(1630976000,0,0);
fn tree_local(v: vec3f) -> vec3f { return vec3f(dot(v,TREE_UP),dot(v,TREE_NORTH),dot(v,TREE_EAST)); }
fn near_tree_grid(at: vec3i) -> bool {
    return all(abs(vec3f(at)-vec3f(TREE_ORIGIN))<vec3f(54000000.0));
}

struct Frame {
    eye_at  : vec3i,    // where the eye is: whole steps of `unit` metres from the world's middle
    focal   : f32,      // pixels per unit of tangent
    eye_rest : vec3f,   // and what is left over, metres
    unit    : f32,
    right   : vec3f,
    width   : f32,      // picture size in pixels
    up      : vec3f,
    height  : f32,
    ahead   : vec3f,
    near    : f32,
    sun     : vec3f,    // towards the sun
    radius  : f32,      // footprint of a splat, in spacings
    spacing : f32,      // a page is thinned until its splats are this many pixels apart
    widest  : f32,      // splats with a larger radius, in pixels, are drawn by the triangle hardware
    pages   : u32,
    flags   : u32,
    middle  : vec3f,    // of the world, as seen from the eye. Good to half a metre
    deep    : f32,      // nearness in the finished picture is times this, to fit 16 bits
    feet    : vec3f,    // where the walker's feet look down from, as seen from the eye
    blend   : f32,      // reach of the filter, in pixels
    down    : vec3f,
    detail  : f32,      // ground cells may look this many pixels wide
    soon    : vec3f,    // where the eye will be in a moment, as seen from where it is
    time    : f32,      // seconds
    soon_ahead : vec3f,
    turn    : u32,      // counts frames
    course  : vec3f,    // level direction of travel, for the rays that look along the way
    arc     : f32,      // how fast it goes round the world, radians a second
    speed   : vec3f,    // the eye's, metres a second
    clock   : u32,      // counts frames in which the eye moved
    rise    : f32,      // how fast it climbs, metres a second
    budget  : u32,      // families of bricks made in a frame
    haze    : f32,      // dust in the air, times what is usual
    charts_from : u32,  // level of the smallest chart: chart.wgsl
    high    : f32,      // the eye above the sea, kilometres
    haze_near : f32,    // the stretch the haze is worked out for, kilometres from the eye
    haze_far : f32,
    exposure : f32,     // the eye gets used to the dark
    bounce  : f32,      // light thrown back by the ground, times what is true
    shift   : vec2f,    // the picture is moved by under a pixel each frame, for the upscaler: pixels
    chunks  : u32,      // the scene's chunks of 64 splats: where the second part of a shared store begins
    // Of the charts, a bit for each: reading a record by its index costs as much as a sample of a picture.
    suns_held : u32,    // of the land: there is one
    suns_two  : u32,    // the one before is still there, going out
    suns_due  : u32,    // drawn anew in this frame
    // The snow (snow.wgsl, src/world/snow.ts). Of two numbers the first is for the northern half of the world, the second for the southern.
    snow_deep : f32,    // metres that fall in the sixth part of a year. 0: there is no snow anywhere
    snow_date : vec2f,  // the time of year as an angle: 0 is the middle of winter
    snow_line : vec2f,  // where snow ends now, in parts of the way the seasons move it
    snow_swing : f32,   // how far the seasons move its line, in heights of 3200 m
    snow_more : f32,    // metres laid over all of it: from a person, or the weather
    snow_glints : f32,  // how much it sparkles where the sun falls on it, times what is usual
    snow_swept : f32,   // how much of it the wind has taken off steep ground, times what is usual
    rock_breaks : f32,  // how much rock breaks into blocks, times what is usual: what large cells leave out of it goes by that (`unseen_walls`, snow-far.wgsl)
    sun_wide : f32,     // the sun's radius seen from a distance of 1, as its shadows have it: SUN_WIDTH (chart.wgsl), times how soft they are wanted
    wet     : f32,      // how wet the open ground is, 0 to 1: wet.wgsl
    // How light becomes a picture: tone.wgsl.
    tone    : f32,      // 1: along AgX, 0: along the curve before it
    punch   : f32,      // how much of the contrast and colour that AgX takes away is given back, 0 to 1
    open_   : f32,      // how far the darkest tones are lifted
    phase   : f32,      // how far the points along the feet's way are moved, in parts of the way to the next one
}

// Where the view's axis meets the picture, in pixels from its corner: the middle, moved by this frame's shift
// (src/gpu/upscaler.ts). Every pass that goes between a pixel and a direction asks here, or the passes would draw
// one frame at two places.
fn axis_of(f: Frame) -> vec2f { return 0.5 * vec2f(f.width, f.height) + f.shift; }

const DRAW_EVERY_PAGE  = 1u;    // no culling
const DRAW_EVERY_SPLAT = 2u;    // no thinning
const SHOW_PAGES       = 4u;    // colour by page instead of by material
const MAGENTA_SKY      = 8u;    // a sky that cannot be mistaken for ground, to find holes by eye
const NO_CLOSING       = 16u;   // leave gaps open
const NO_FILTER        = 32u;   // each pixel takes its own splat's colour, unblended
const NO_SLIDING       = 64u;   // detail switches at once, as before step 3
const PLAIN_LIGHT      = 256u;  // a sun that nothing hides, and no air: light.wgsl
const NO_SHADOWS       = 512u;
const VOLUME_SKY       = 16384u;
const THREE_COLOURS    = 4096u; // air worked out for red, green and blue alone, as before it had twelve bands: air.wgsl
const COLOURED_BOUNCE  = 2048u; // what the ground throws back has the colour of the ground around, and is thrown back and forth in the shade

// Splats are stored in chunks of 64. A splat's number is its chunk times 64 plus its place there.
const CHUNK = 64u;
const NUMBER = 0x7fffffffu;       // a splat's number in the picture, without the mark nearest32.wgsl puts on it

// No pass binds more than eight storage buffers, which every card offers, so things that are read together share a
// store, each in a part of its own that starts at a fixed place. Where it lies by splat or chunk comes first, so the
// passes that read only that part read it as before.
// The place store: where each splat lies (`pack_place`), from 0, then how its parent looked (`pack_elder`).
fn elder_from(f: Frame) -> u32 { return f.chunks * CHUNK; }
// The chunk table: the page of each chunk, from 0. The ground keeps two more parts after it: the chunks of each page,
// eight a page, and its solid blocks, a bit for each, two words a page.
fn chunks_from(f: Frame) -> u32 { return f.chunks; }
fn hull_from(f: Frame) -> u32 { return f.chunks + 8u * f.pages; }

// A page is a patch of up to 512 splats in up to 8 chunks. The first part of any length covers it evenly.
struct Page {
    origin  : vec3i,    // corner of the cube that holds the page, in steps of Frame.unit
    size    : f32,      // edge of that cube, metres
    centre  : vec3f,    // sphere around the page, metres from that corner
    reach   : f32,
    axis    : vec3f,    // mean normal
    spread  : f32,      // sine of the widest angle between the axis and a normal in the page
    spacing : f32,      // metres between neighbours when every splat is drawn
    count   : u32,
    owner   : u32,      // the thing it belongs to (low 24 bits), and in the top byte how urgently its rock strata ask for detail
    uneven  : f32,      // how far its normals scatter: 0 for a plane
}
const OWNER_NODE = 0x00ffffffu;
fn owner_of(p: Page) -> u32 { return p.owner & OWNER_NODE; }

// From the eye to a place. The large numbers are taken from each other while they are whole, so nothing is lost.
// Beyond the reach of that (the far side of a world) half a metre does not matter.
fn from_eye(f: Frame, at: vec3i) -> vec3f {
    let far = vec3f(at) - vec3f(f.eye_at);
    return select(vec3f(at - f.eye_at), far, abs(far) > vec3f(1.0e9)) * f.unit - f.eye_rest;
}

fn in_view(f: Frame, rel: vec3f, reach: f32) -> bool {
    let z = dot(rel, f.ahead);
    if (z < f.near - reach) { return false; }
    let tx = 0.5 * f.width / f.focal;
    let ty = 0.5 * f.height / f.focal;
    let x = abs(dot(rel, f.right)) - z * tx;
    let y = abs(dot(rel, f.up)) - z * ty;
    return x <= reach * sqrt(1.0 + tx * tx) && y <= reach * sqrt(1.0 + ty * ty);
}

// What the cut decides and the later passes read.
struct Work {
    x       : u32,              // indirect dispatch of the splat pass
    y       : u32,
    z       : u32,
    batches : atomic<u32>,      // chunks, or parts of one, to draw
    splats  : atomic<u32>,
    pages   : atomic<u32>,
    hull_corners : u32,         // indirect draw of the hull
    hull_blocks  : atomic<u32>,
    hull_first   : u32,
    hull_base    : u32,
    late    : atomic<u32>,      // pages on screen whose cells are too large by more than a tenth
    worst   : atomic<u32>,      // how many times too large the worst one is, in hundredths
}
// The same, for the passes after the cut, which only read it.
struct WorkRead {
    x : u32, y : u32, z : u32, batches : u32, splats : u32, pages : u32,
    hull_corners : u32, hull_blocks : u32, hull_first : u32, hull_base : u32, late : u32, worst : u32,
}
// What the cut decides, in one store: `Work`, then in `list` the footprint and slide of each page, from 0, and the
// batches to draw, from F.pages. The splat pass and the hull are dispatched and drawn from `Work` itself.
struct Drawing { work : Work, list : array<vec2u> }
struct DrawingRead { work : WorkRead, list : array<vec2u> }

// The pages in the picture, before those behind the hull are left out (behind.wgsl): each a page in 22 bits, above it the
// number of its splats to draw, less one; and how far from the page's middle the middles of its splats lie at most, metres.
// The pass that goes through them is dispatched from the head.
struct InPicture { x : u32, y : u32, z : u32, count : u32, list : array<vec2u> }
fn pack_in_picture(page: u32, count: u32, reach: f32) -> vec2u { return vec2u(page | ((count - 1u) << 22u), bitcast<u32>(reach)); }

// A batch is a page, and a chunk with the number of its splats to draw (less one) above it.
fn pack_batch(page: u32, chunk: u32, live: u32) -> vec2u { return vec2u(page, chunk | ((live - 1u) << 24u)); }

// Place: 8 bits an axis inside the page's cube. Above it, how far along its parent's normal the splat must go
// to lie on its parent's surface: 8 bits for +-SLIDE cells. Its own normal would not do: the side of a stone
// that is new here looks level, and would never meet the ground.
const SLIDE = 2.5;
fn pack_place(p: vec3f, slide: f32) -> u32 {
    let q = vec3u(clamp(p, vec3f(0.0), vec3f(0.99999)) * 256.0);
    let s = bitcast<u32>(i32(round(clamp(slide / SLIDE, -1.0, 1.0) * 127.0))) & 255u;
    return q.x | (q.y << 8u) | (q.z << 16u) | (s << 24u);
}
fn unpack_slide(w: u32) -> f32 { return f32(bitcast<i32>(w) >> 24u) / 127.0 * SLIDE; }
fn unpack_place(w: u32) -> vec3f {
    return (vec3f(f32(w & 255u), f32((w >> 8u) & 255u), f32((w >> 16u) & 255u)) + 0.5) / 256.0;
}

// Normal: octahedral, 12 bits an axis. Above it the roughness, 4 bits, and the parent's, 4 bits.
fn pack_normal(n: vec3f, rough: f32) -> u32 { return pack_normals(n, rough, rough); }
fn pack_normals(n: vec3f, rough: f32, elder: f32) -> u32 {
    let m = n.xy / (abs(n.x) + abs(n.y) + abs(n.z));
    let flip = (1.0 - abs(m.yx)) * select(vec2f(-1.0), vec2f(1.0), m >= vec2f(0.0));
    let o = select(m, flip, n.z < 0.0) * 0.5 + 0.5;
    let q = vec2u(round(clamp(o, vec2f(0.0), vec2f(1.0)) * 4095.0));
    return q.x | (q.y << 12u) | (u32(round(clamp(rough, 0.0, 1.0) * 15.0)) << 24u) | (u32(round(clamp(elder, 0.0, 1.0) * 15.0)) << 28u);
}
fn unpack_normal(w: u32) -> vec3f {
    let o = vec2f(f32(w & 4095u), f32((w >> 12u) & 4095u)) / 4095.0 * 2.0 - 1.0;
    let z = 1.0 - abs(o.x) - abs(o.y);
    let t = max(-z, 0.0);
    return normalize(vec3f(o + select(vec2f(t), vec2f(-t), o >= vec2f(0.0)), z));
}
fn unpack_rough(w: u32, slide: f32) -> f32 { return mix(f32(w >> 28u), f32((w >> 24u) & 15u), slide) / 15.0; }

// Colour: linear light stored as its square root, which spends the 8 bits where the eye needs them.
fn pack_colour(c: vec3f) -> u32 { return pack4x8unorm(vec4f(sqrt(clamp(c, vec3f(0.0), vec3f(1.0))), 0.0)); }
fn unpack_colour(w: u32) -> vec3f { let c = unpack4x8unorm(w).rgb; return c * c; }

// Above the colour: how much the splat bends, as 1 / radius in its own cells, 4 bits, and as its parent had it, 4 bits.
fn pack_bend(own: f32, elder: f32) -> u32 {
    let q = vec2u(round(sqrt(clamp(vec2f(own, elder), vec2f(0.0), vec2f(1.0))) * 15.0));
    return (q.x << 24u) | (q.y << 28u);
}
fn unpack_bend(w: u32, slide: f32) -> f32 {
    let b = vec2f(f32((w >> 24u) & 15u), f32(w >> 28u)) / 15.0;
    return mix(b.y * b.y, b.x * b.x, slide);
}

// Where a ray (length 1 along the view) meets a splat, as a depth; 0 if it misses. A splat is a disc on the
// ground, and a piece of a ball on a stone. Flat discs stuck out over the edge of a small stone like scales,
// and its outline jumped whenever finer splats took over. `bend` in 1 / metres.
fn meet_splat(rel: vec3f, normal: vec3f, bend: f32, reach: f32, ray: vec3f) -> f32 {
    var t = 0.0;
    if (bend <= 0.0) {
        let slope = dot(normal, ray);
        if (slope > -1e-5) { return 0.0; }
        t = dot(normal, rel) / slope;
    } else {
        let radius = 1.0 / bend;
        let middle = rel - normal * radius;
        let along = dot(ray, middle) / dot(ray, ray);
        let past = middle - ray * along;
        let inside = radius * radius - dot(past, past);
        if (inside < 0.0) { return 0.0; }
        t = along - sqrt(inside / dot(ray, ray));
    }
    let off = ray * t - rel;
    return select(0.0, t, dot(off, off) <= reach * reach);
}

// The parent's look, in one word, as the difference from the splat's own: 7 bits an axis for how the normal
// leans, 6 bits a channel for the colour. Small differences are kept finely and large ones coarsely (the
// steps grow with the square). The whole look in 32 bits was too coarse: smooth sand flickered while it slid.
// Even steps with a low limit cut off the large ones: moss jumped to rock.
const LEAN = 1.2;
const TINT = 0.6;
fn beside(n: vec3f) -> mat2x3f {
    let a = normalize(cross(n, select(vec3f(1.0, 0.0, 0.0), vec3f(0.0, 1.0, 0.0), abs(n.x) > 0.7)));
    return mat2x3f(a, cross(n, a));
}
fn in_steps(x: f32, range: f32, most: f32) -> u32 {
    let y = sign(x) * sqrt(min(abs(x) / range, 1.0));
    return u32(round((y * 0.5 + 0.5) * most));
}
fn from_step(w: u32, range: f32, most: f32) -> f32 {
    let y = f32(w) / most * 2.0 - 1.0;
    return y * abs(y) * range;
}
fn pack_elder(own_n: vec3f, own_c: vec3f, n: vec3f, c: vec3f) -> u32 {
    let b = beside(own_n);
    let m = n / max(dot(n, own_n), 0.5);
    let d = sqrt(clamp(c, vec3f(0.0), vec3f(1.0))) - sqrt(own_c);
    return in_steps(dot(m, b[0]), LEAN, 126.0) | (in_steps(dot(m, b[1]), LEAN, 126.0) << 7u)
         | (in_steps(d.x, TINT, 62.0) << 14u) | (in_steps(d.y, TINT, 62.0) << 20u) | (in_steps(d.z, TINT, 62.0) << 26u);
}
fn elder_normal(w: u32, own: vec3f) -> vec3f {
    return normalize(own + beside(own) * vec2f(from_step(w & 127u, LEAN, 126.0), from_step((w >> 7u) & 127u, LEAN, 126.0)));
}
fn elder_colour(w: u32, own: vec3f) -> vec3f {
    let c = max(sqrt(own) + vec3f(from_step((w >> 14u) & 63u, TINT, 62.0), from_step((w >> 20u) & 63u, TINT, 62.0), from_step(w >> 26u, TINT, 62.0)), vec3f(0.0));
    return c * c;
}

const SNOW = vec3f(0.80, 0.83, 0.88);       // its colour, on the ground and on all that stands there

fn hash(x: u32) -> u32 {
    let v = x * 747796405u + 2891336453u;
    let w = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u;
    return (w >> 22u) ^ w;
}
fn hash2(a: u32, b: u32) -> u32 { return hash(a ^ (hash(b) + 0x9e3779b9u)); }
fn unit(h: u32) -> f32 { return f32(h >> 8u) / 16777216.0; }

// How far the cold runs ahead of its latitude, or stays behind, in the sine of that: in tongues from 3000 down to 300 km long. Below that a snow line has its shape
// from the ground, and of it nothing is left to see from far off: without these it was a circle of latitude, drawn with a compass. Sines, for what asks has no
// other waves at hand, and the ground and its snow must all get the same answer.
fn front_at(up: vec3f) -> f32 {
    var p = 13.0 * up + vec3f(1.7, 4.1, 2.3);
    var sum = 0.0;
    var much = 0.5;
    for (var k = 0u; k < 4u; k++) {
        p = vec3f(0.8 * p.x - 0.6 * p.z, 0.36 * p.x + 0.8 * p.y + 0.48 * p.z, 0.48 * p.x - 0.6 * p.y + 0.64 * p.z);       // turned, or all would lie along three axes
        sum += much * dot(sin(p + 1.4 * sin(1.3 * p.zxy)), vec3f(0.577));
        p *= 2.1;
        much *= 0.6;
    }
    return 0.13 * sum;
}

// Shade and filter in patches of eight by four. Neighbours tend to take
// the same path through the shadows and ask for the same nearby pixels.
fn pixel_in_group(i: u32) -> vec2u {
    return vec2u(i % 8u + 8u * ((i / 32u) % 2u), (i / 8u) % 4u + 4u * (i / 64u));
}
