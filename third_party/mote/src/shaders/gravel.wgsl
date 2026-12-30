// WHY: the broken rock that lies between outcrops. Most of a mountainside is that: pieces from a fist to a table long, each a little lighter or darker than its neighbour, with fine grit and shade between
// them. Stones that stand out have shapes of their own (stones.wgsl), but there cannot be enough of those to pave a hillside, and what lay between them was one smooth tint. So the pieces are sown here, in
// four sizes, the larger over the smaller, as faces cut by straight edges. No piece touches a set number of others, so there is no net in it.
//
// Uses field.wgsl. What is too small for the cells is left at its mean: no tone, and the shade between them as a share of the light.

const PIECE_BITS = array<u32, 4>(7u, 6u, 5u, 4u);       // one in each cell of 50, 25, 12 and 6 cm
const GAPS = 0.12;              // of the light is lost between them, on the whole
struct Gravel { tone : vec2f, gap : vec2f }

// The piece a spot lies on: how far out from its heart, 1 at the rim, and a number for it.
// `lean`: how far its face stands out there because it does not lie level, in parts of its size.
struct Piece { out : f32, tone : f32, lean : f32 }
fn piece_at(s: Spot, bits: u32, seed: u32) -> Piece {
    let f = (vec3f(s.at & vec3i((1 << bits) - 1)) * STEP + s.rest) / (f32(1u << bits) * STEP);
    let low = floor(f - 0.5);
    let c = (s.at >> vec3u(bits)) + vec3i(low);
    var r = Piece(9.0, 0.5, 0.0);
    for (var k = 0u; k < 8u; k++) {
        let o = vec3i(vec3u(k, k >> 1u, k >> 2u) & vec3u(1u));
        let a = corner_hash(c + o, seed); let b = hash(a); let e = hash(b); let g = hash(e);
        let d = f - low - vec3f(o) - 0.25 - 0.5 * vec3f(unit(a), unit(b), unit(e));
        // No longer than this from its heart to a corner, so that the eight that are asked are all there are.
        let size = mix(0.26, 0.52, unit(g));
        if (dot(d, d) > 2.0 * size * size) { continue; }
        // A block that lies any way, longer than broad and broader than thick, with its corners knocked off.
        let x = normalize(vec3f(unit(hash(g + 1u)), unit(hash(g + 2u)), unit(hash(g + 3u))) - 0.5 + vec3f(1e-3, 0.0, 0.0));
        let y = beside(x);
        let q = abs(vec3f(dot(x, d), dot(y[0], d), dot(y[1], d))) * vec3f(1.0, 1.35, 1.8) / size;
        let m = max(max(q.x, max(q.y, q.z)), 0.62 * (q.x + q.y + q.z));
        if (m < r.out) { r = Piece(m, unit(hash(g + 4u)), dot(x + y[0], d)); }
    }
    return r;
}
fn gravel_at(s: Spot, h: f32) -> Gravel {
    var r = Gravel(vec2f(0.0), vec2f(GAPS));
    for (var k = 3u; k < 4u; k--) {
        let wide = f32(1u << PIECE_BITS[k]) * STEP;
        let keep = kept(0.7 * wide, h);
        if (keep.x <= 0.0) { continue; }
        // The rim is not a line: it crumbles, and in it lies the shade.
        let p = piece_at(s, PIECE_BITS[k], 891u + k);
        let m = p.out + 0.10 * noise_in(s, PIECE_BITS[k] - 2u, 896u + k);
        if (m >= 1.1) { continue; }
        for (var j = 0u; j < 2u; j++) {
            let soft = clamp(1.2 * h * f32(j + 1u) / wide, 0.03, 0.30);
            let there = keep[j] * (1.0 - smoothstep(1.0 - soft, 1.0 + soft, m));
            let out = m * m * m;
            r.tone[j] = mix(r.tone[j], 2.0 * p.tone - 1.0, there);
            r.gap[j] = mix(r.gap[j], GAPS * 2.5 * out, there);         // over a face cut this way its mean is GAPS
        }
    }
    return r;
}

// The same pieces as a part of the ground's shape: what a level adds, in its cells. Each size stands out at the first level that can hold it, half sunk in what lies round it, and its edges come out
// sharper at the next. `stony`: how much of the ground is strewn with them, 0 to 1.
const GRAVEL_FROM = 23u;        // cells of 3 cm, sixteen to a piece and the room round it
const GRAVEL_TO = 26u;
fn gravel_out(s: Spot, level: u32, stony: f32) -> f32 {
    var out = 0.0;
    for (var j = 0u; j < 2u; j++) {
        let k = i32(level) - i32(GRAVEL_FROM) - i32(j);     // of PIECE_BITS
        if (k < 0 || k > 3) { continue; }
        let bits = PIECE_BITS[k];
        let p = piece_at(s, bits, 891u + u32(k));
        if (p.out > 1.15) { continue; }
        let there = smoothstep(0.0, 0.12, stony - 0.9 * fract(p.tone * 37.0));
        let edge = p.out + 0.10 * noise_in(s, bits - 2u, 896u + u32(k));
        let high = (0.55 + 0.75 * fract(p.tone * 91.0)) + 1.6 * p.lean;
        out += there * select(1.05 * high * (1.0 - smoothstep(0.62, 1.08, edge)), 0.75 * (1.0 - smoothstep(0.88, 1.02, edge)) - 0.25, j == 1u && edge < 1.02);
    }
    return out;
}
