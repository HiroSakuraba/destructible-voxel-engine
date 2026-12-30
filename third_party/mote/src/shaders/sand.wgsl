// WHY: what the wind does to sand. No sand lies smooth: it goes in ripples a hand apart, and where it is coarse in long low waves a step apart, both across the wind, steeper on the side away from it.
// They wander, fork and die out. Near the eye they are most of what one sees of a desert floor, and without them it was a bare sheet.
//
// Uses field.wgsl and blocks.wgsl. A part of the ground's shape: refine.wgsl asks for it.
const SAND_FINE = 24u;          // cells of 1.5 cm: ripples
const SAND_WIDE = 21u;          // and of 12 cm: waves
const SAND_APART = vec2f(0.135, 1.15);  // metres from one to the next
const SAND_HIGH = vec2f(0.62, 0.55);    // cells, from the middle to the top
fn sand_out(ways: Ways, s: Spot, level: u32) -> f32 {
    let k = select(0u, 1u, level == SAND_WIDE);
    let apart = SAND_APART[k];
    let bits = select(7u, 10u, k == 1u);        // waves of about four ripples bend them, and longer ones
    let bent = noise_in(s, bits, 901u + k);
    let far = noise_in(s, bits + 2u, 903u + k);
    let way = f32(across_way(ways.a, s, apart * (0.55 * bent + 1.9 * far)) % u32(256.0 * apart * IN_A_METRE)) / (apart * IN_A_METRE);
    let t = fract(way);
    // Up slowly, down fast.
    let up = select((1.0 - t) / 0.36, t / 0.64, t < 0.64);
    let shape = 2.0 * up * up * (3.0 - 2.0 * up) - 1.0;
    // Here and there they flatten out.
    return SAND_HIGH[k] * shape * smoothstep(-0.32, 0.10, noise_in(s, bits + 1u, 905u + k) + 0.5 * far);
}
