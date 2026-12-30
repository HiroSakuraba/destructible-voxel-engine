// WHY: dried mud. Where a desert lies flat, the rain of the one wet week in ten years stands in wide sheets a hand deep, and what it carried settles as clay. That shrinks as it dries. First it
// parts into plates half a metre across, then those into smaller ones, whose cracks end at the wider ones, and at last the thin crust of each curls up at its rim. How far it has come differs
// from one stretch to the next: here a few hairlines between cushions still dark with damp, there loose saucers with gaps two fingers wide and a hand deep, of which some have lost their crust.
//
// Uses field.wgsl. All of it is the ground's own shape (`mud_out`, asked by refine.wgsl), and the bottoms of the cracks are dark (`clay_at`). From further off clay is as much darker as its cracks are.

const PANS = 0.20;              // of flat desert is clay
const PANS_SEEN = 0.171;        // and what gives as much where the waves themselves are seen: two of them have no long tails (measured)
const PAN_WAVES = vec2u(17u, 14u);      // 512 m and 64 m long, the second half as strong
const NETS = 3u;
const PLATES = vec3u(7u, 6u, 5u);       // one in each cell of 50, 25 and 12 cm
const OPEN_ = vec3f(0.044, 0.022, 0.009);       // metres, how wide the cracks between them get
const OPENS_AT = vec3f(-0.15, 0.30, 0.55);      // how dry it must be for them, 0 to 1
const DARK = vec3f(0.55, 0.45, 0.35);   // how much of the light they swallow, besides what lies in their own shade
const CRACKS = 0.140;           // and of all light, on the whole (measured)
const DRIES = 0.34;             // how much paler dry clay is than damp
const DRY_MEAN = 0.52;          // `parched_at`, on the whole
const LOST_MEAN = 0.087;        // and `lost`

// How far the nearest crack is, metres; a number for the plate, and one for the crack; and the way there from the plate's heart, metres.
struct Net { off : f32, plate : u32, pair : f32, to : vec3f }
fn net_at(s: Spot, bits: u32, seed: u32) -> Net {
    let wide = f32(1u << bits) * STEP;
    // Cracks wander a little on their way.
    var bent = vec3f(0.0);
    for (var k = 0u; k < 3u; k++) { bent[k] = 0.12 * noise_in(s, bits - 1u, 888u + k); }
    let f = (vec3f(s.at & vec3i((1 << bits) - 1)) * STEP + s.rest) / wide + bent;
    let low = floor(f - 0.5);
    let c = (s.at >> vec3u(bits)) + vec3i(low);
    var near = vec2f(9.0);
    var who = vec2u(0u);
    var to = vec3f(0.0);
    for (var k = 0u; k < 8u; k++) {
        let o = vec3i(vec3u(k, k >> 1u, k >> 2u) & vec3u(1u));
        let a = corner_hash(c + o, seed); let b = hash(a); let d = hash(b);
        let v = f - low - vec3f(o) - 0.25 - 0.5 * vec3f(unit(a), unit(b), unit(d));
        // Some count as nearer than they are: so plates are large and small, and not all of one size.
        let off = length(v) + 0.24 * (f32((d * 2654435769u) >> 22u) / 1023.0 - 0.5);
        if (off < near.x) { near = vec2f(off, near.x); who = vec2u(d, who.x); to = v; } else if (off < near.y) { near.y = off; who.y = d; }
    }
    return Net(0.5 * (near.y - near.x) * wide, hash(who.x), unit(hash(who.x ^ who.y)), to * wide);
}
// How far a stretch has dried, 0 to 1, in waves of 16 and 2 m.
fn parched_at(s: Spot) -> f32 {
    let w = waves_in(s, vec4u(12u, 9u, 0u, 0u), vec4u(884u, 885u, 0u, 0u));
    return clamp(0.52 + 1.15 * w.x + 0.60 * w.y, 0.0, 1.0);
}
// Of the first `nets` sizes: how far the nearest crack is and how far it gapes to either side, metres; how high the plate lies there, in parts of what it may, -1 to 1: each leans its own way; and a number for it.
// `lost`: how far the crust has gone from the smallest.
struct Mud { off : vec3f, gape : vec3f, lies : vec3f, plate : vec3f, lost : f32 }
fn mud_at(s: Spot, nets: u32, parched: f32) -> Mud {
    var r = Mud(vec3f(9.0), vec3f(0.0), vec3f(0.0), vec3f(0.5), 0.0);
    var seed = 883u;
    for (var k = 0u; k < nets; k++) {
        let n = net_at(s, PLATES[k], seed);
        let u = vec3f(vec3u(n.plate, n.plate >> 10u, n.plate >> 20u) & vec3u(1023u)) / 1023.0;
        r.off[k] = n.off; r.plate[k] = u.x;
        r.gape[k] = 0.5 * OPEN_[k] * (0.35 + n.pair * n.pair) * smoothstep(OPENS_AT[k], OPENS_AT[k] + 0.45, parched + 0.35 * (n.pair - 0.5));
        r.lies[k] = u.y - 0.5 + 1.8 * dot(vec3f(u.z, fract(17.0 * u.x), fract(17.0 * u.y)) - 0.5, n.to) / (f32(1u << PLATES[k]) * STEP);
        if (k == 2u) { r.lost = smoothstep(0.78, 0.80, u.z) * smoothstep(0.45, 0.75, parched); }
        // Each plate parts in its own way: so the cracks within it end at its rim.
        seed = 883u + ((n.plate >> 16u) << 4u) + k + 1u;
    }
    return r;
}

// What a level of the ground does to it, in its cells. Outwards is more than nothing. Each size of plate is laid at a level that can hold it, the cracks round it are cut at the next, and go
// deeper at those below, where their rims are given back what the cut took from them, and a little more: they curl.
const MUD_FROM = 22u;           // cells of 6 cm
const MUD_TO = 26u;             // and 4 mm: finer ones only smooth it
const MUD_LIES = 0.40;          // cells, how unevenly the plates lie
const MUD_CURLS = 0.45;         // how far their rims stand up where it is dry, and hang where it is damp
const MUD_DEEP = 1.15;          // how much deeper each level cuts
const MUD_RIMS = 0.40;
fn mud_out(s: Spot, level: u32) -> f32 {
    let parched = parched_at(s);
    let mud = mud_at(s, min(level - MUD_FROM + 1u, NETS), parched);
    let h = cell_size(level);
    var out = 0.0;
    for (var k = 0u; k < NETS; k++) {
        let gape = mud.gape[k];
        if (level == MUD_FROM + k) {
            let rim = max(1.0 - mud.off[k] / (0.30 * f32(1u << PLATES[k]) * STEP), 0.0);
            out += smoothstep(0.0, 0.25 * OPEN_[k], gape) * (MUD_LIES * mud.lies[k] + MUD_CURLS * mix(-0.7, 1.0, parched) * (rim * rim - 0.25)) - select(0.0, 0.9 * mud.lost, k == 2u);
        } else if (level > MUD_FROM + k) {
            let wide = max(gape, 0.75 * h);
            let open = smoothstep(0.0, 0.30 * OPEN_[k], gape);
            out -= open * (MUD_DEEP * (1.0 - smoothstep(0.45 * wide, 1.15 * wide, mud.off[k])) - MUD_RIMS * smoothstep(0.9 * wide, 1.3 * wide, mud.off[k]) * (1.0 - smoothstep(1.3 * wide, 1.3 * wide + 2.0 * h, mud.off[k])));
        }
    }
    return clamp(out, -1.25, 1.0);
}

// How much of the ground is clay, for cells of h and of twice that. `flat_`: how dry and level the land lies on the whole, 0 to 1.
fn clay_share(s: Spot, flat_: f32, h: f32) -> vec2f {
    let wide = kept(f32(1u << PAN_WAVES.x) * STEP, h); let small = kept(f32(1u << PAN_WAVES.y) * STEP, h);
    var sum = vec2f(0.0);
    for (var k = 0u; k < 2u; k++) {
        let much = select(wide, 0.5 * small, k == 1u);
        if (much.x > 0.0) { sum += much * noise_in(s, PAN_WAVES[k], 881u + k); }
    }
    let left = sqrt(max(1.0 - (wide * wide + 0.25 * small * small) / 1.25, vec2f(0.0)));
    let z = sum / (0.270 * 1.118);
    return flat_ * vec2f(parted(mix(PANS_SEEN, PANS, left.x), z.x, left.x, 0.10), parted(mix(PANS_SEEN, PANS, left.y), z.y, left.y, 0.10));
}
fn pans_in(dry: f32, relief: f32) -> f32 { return dry * (1.0 - smoothstep(0.08, 0.30, relief)); }

fn crack(off: f32, wide: f32, h: f32) -> f32 { let b = max(wide, 0.8 * h); return wide / b * (1.0 - smoothstep(0.25 * b, 1.2 * b, off)); }
// `share`: how much of the ground is clay, and `light`: how bright that is there, each for the splat and for its parent. `level`: how level the ground must lie for it to show, as far as cells of this
// size can tell: small ones see the sides of its cracks.
struct Clay { share : vec2f, light : vec2f, level : vec2f }
fn clay_at(s: Spot, flat_: f32, h: f32) -> Clay {
    let level = mix(vec2f(0.30, 0.60), vec2f(0.90, 0.96), smoothstep(0.03, 0.30, h));
    if (flat_ <= 0.0) { return Clay(vec2f(0.0), vec2f(1.0), level); }
    var r = Clay(clay_share(s, flat_, h), vec2f(1.0 - CRACKS), level);
    let stretch = kept(4.0, h); let shows = kept(0.25, h);
    if (r.share.x < 0.02 || stretch.x <= 0.0) { return r; }
    let parched = parched_at(s);
    // The drier, the paler; and the more of it is cracks.
    r.light = (1.0 - CRACKS) * (1.0 + stretch * DRIES * (parched - DRY_MEAN));
    if (shows.x <= 0.0) { return r; }
    let mud = mud_at(s, NETS, parched);
    for (var k = 0u; k < 2u; k++) {
        let cells = h * f32(k + 1u);
        // All take their share: with the darkest alone clay was a twentieth paler in cells of 3 cm.
        var light = 1.0 + DRIES * (parched - DRY_MEAN);
        for (var j = 0u; j < NETS; j++) { light *= 1.0 - DARK[j] * crack(mud.off[j], 1.2 * mud.gape[j], cells); }
        // Each plate has a tone of its own, and where the crust is gone it is darker and damp.
        light *= 1.0 + 0.16 * (mud.plate.x - 0.5) + 0.12 * (mud.plate.y - 0.5) + 0.10 * (mud.plate.z - 0.5) - 0.16 * (mud.lost - LOST_MEAN);
        r.light[k] = mix(r.light[k], light, shows[k]);
    }
    return r;
}
