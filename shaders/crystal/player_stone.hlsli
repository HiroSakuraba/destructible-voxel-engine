#ifndef DVE_PLAYER_STONE_HLSLI
#define DVE_PLAYER_STONE_HLSLI
// Stones that are not clear and not solid paint either: jade, malachite, rhodochrosite, tiger's eye, olivine. Drawn by player_stone_ps.hlsl.
//
// The ray of the eye goes in and is followed step by step. At every step the mineral says how much light it swallows and how
// much it turns aside there; how much light has seeped to that place is worked out from the skin all round (StoneSeep). So thin
// edges glow, a lamp behind the stone shines through, clouds and veins lie at their own depth, and thick places grow deeper in colour.
//
// Material: zoneA/B/C light swallowed per unit by the main, second and third part; cloud.x light turned aside per unit, y size of the pattern, z how much more
// the second part turns aside; opal x mineral (0 jade, 1 bands, 2 fibres, 3 grains), y, z share of the second and third part, w veins (fibres: ironstone); opalMore x dark specks,
// y depth of the weathered skin, z how much each grain or cell differs (bands: how fine they are; fibres: how far the threads lean), w silk; gemTint rgb what the skin swallows, or the colour of the silk, w how strongly bands bend

static float gOtherSeen[4]; static float gSunSeen = 0; // share of each light that gets past everything else
float StoneMetre() { return gCrystal.y; }

// Light on the skin of the stone at y, facing n, over a white surface's worth (irradiance / pi)
float3 StoneSkinLight(Prim c, float3 y, float3 n) {
    const float up = ToWorldDirection(n).y, high = (y.y - nodes[0].lo.y) / c.halfW; // what it lies on keeps the sky away
    float3 l = SkyDiffuse(n) * lerp(1.0F, saturate(.10F + .75F * high), saturate(.35F - .85F * up));
    if (gSunSeen > 0) l += LightHere(y) * (gSunSeen * saturate(dot(n, gToSun)) / kPi);
    [loop] for (uint k = 0u; k < 4u + uint(gMore); ++k) if (gOtherSeen[k] > 0) {
        const float3 world = ToWorld(y), way = normalize(gLamp[k * 4u].xyz - world);
        l += gLamp[k * 4u + 2u].rgb * (UltravioletAt(gLamp[k * 4u], gLamp[k * 4u + 1u], float4(0, 0, -1, gLamp[k * 4u + 2u].w), world, way, 0) * gOtherSeen[k] * saturate(dot(n, ToSpecimenDirection(way))) / kPi);
    }
    return l;
}
// Light that has seeped to x: from the skin in all directions, the nearer the more, less by what the way swallowed. Between two skins this is the exact
// answer for a milky layer (it falls off in a straight line); swallow, aside: per unit
float3 StoneSeep(uint first, Prim c, float3 x, float3 out_, float3 swallow, float aside) {
    const float3 fade = sqrt(3 * swallow * (swallow + aside)); const float free = .7F / (aside + dot(swallow, .333F) + .3F); float3 sum = 0; float all_ = 0; int other = -1; float most = 0;
    [loop] for (int k = 0; k < 4 + gMore; ++k) { const float s = dot(gOtherLight[k], .333F); if (s > most) { most = s; other = k; } }
    [loop] for (int i = 0; i < 9 + gMore; ++i) {
        float3 w = i == 0 ? out_ : i == 1 ? c.axis : i == 2 ? -c.axis : i == 3 ? c.u : i == 4 ? -c.u : i == 5 ? c.v : i == 6 ? -c.v : i == 7 ? gToSun : gToOther[max(other, 0)];
        if ((i == 7 && gSunSeen <= 0) || (i == 8 && other < 0)) continue;
        float3 n; const float d = ExitCrystal(first, x, w, n), g = 1 / (d + free); all_ += g; sum += g * exp(-fade * d) * StoneSkinLight(c, x + w * d, n);
    }
    return sum / (all_ * (1 + sqrt(3 * swallow / (swallow + aside)))); // what is swallowed is missing just under the skin, too: a thick piece gives back its own colour
}

float3 Noise3(float3 q, float apart, uint s) { float3 r; [loop] for (int i = 0; i < 3 + gMore; ++i) r[i] = Noise(q + apart * float(i), s + uint(i)); return r; }

// ---- the minerals: what lies at l (half widths from the middle) -----------------------------------------
struct Spot { float3 swallow; float aside; float3 thread; float silk; float glint; float metal; float3 tint; };
float StoneBand(float x, float fine, uint s) { // layers of all widths; those finer than a pixel fade
    float v = Noise(float3(x * 2.3F, .5F, .5F), s) + .62F * Noise(float3(x * 7.1F, .5F, 9.5F), s + 1u) * saturate(1.5F - fine * 7.1F) + .50F * Noise(float3(x * 19.0F, 3.5F, .5F), s + 2u) * saturate(1.5F - fine * 19.0F);
    return saturate(.5F + 1.25F * v);
}
Spot StoneAt(Material m, Prim c, uint first, float3 x) {
    const float3 l = ToLocal(c, x) / c.halfW, from = float3(Unit(c.id), Unit(Pcg(c.id ^ 1u)), Unit(Pcg(c.id ^ 2u))) * 23.0F, q = l * m.cloud.y + from; const int kind = int(m.opal.x + .5F);
    Spot o; o.swallow = m.zoneA.xyz; o.aside = m.cloud.x; o.thread = float3(0, 1, 0); o.silk = 0; o.glint = 0; o.metal = 0; o.tint = 1; const float px = gPixel / c.halfW * m.cloud.y;
    if (kind == 0) { // jade: felted or grainy, in clouds, with greener wisps, white veins and black specks
        const float3 bend = Noise3(q * 1.1F, 5, 11u), r = q + .55F * bend;
        const float cloud = Fbm(r * .95F, 5, 14u), wisp = Fbm(float3(r.x * .8F, r.y * 1.7F, r.z * 1.2F) + .5F * bend.zxy + 31, 5, 15u);
        const float pale = smoothstep(.34F, -.10F, .55F * (1 - 2 * m.opal.y) - cloud * 1.0F), rich = smoothstep(.02F, .30F, wisp + .62F * (m.opal.z - .5F));
        o.swallow = lerp(o.swallow, m.zoneB.xyz, pale); o.aside *= lerp(1.0F, m.cloud.z, pale); o.swallow = lerp(o.swallow, m.zoneC.xyz, rich * (1 - .6F * pale));
        if (m.opalMore.z > 0) { float edge; float3 mid; const uint h = GemCell(r * .85F + .15F * Fbm(q * 4.0F, 3, 16u), 17u, edge, mid); const float wall = 1 - smoothstep(.0F, .05F + px, edge); // healed breaks: each piece a little different, pale walls between
            o.swallow *= exp(m.opalMore.z * 1.1F * (Unit(h) - .5F)); o.aside *= 1 + m.opalMore.z * (.7F * (Unit(Pcg(h)) - .4F) + 1.8F * wall); }
        o.swallow *= 1 + .22F * Fbm(l * 26.0F, 2, 18u); o.aside *= 1 + .35F * Fbm(l * 17.0F + 3, 3, 19u);
        if (m.opal.w > 0) { const float3 z = r * 1.15F + .08F * Noise3(q * 6.0F, 3, 20u); const float sheet = abs(Fbm(z + 57, 3, 23u)), wide = .003F + .034F * m.opal.w * smoothstep(-.1F, .5F, Noise(q * .9F + 3, 24u)); const float v = (1 - smoothstep(wide, wide * 2.4F + .5F * px + 1e-4F, sheet)) * smoothstep(0, .30F, Noise(q * 1.7F + 13, 72u) + m.opal.w * .8F - .16F) * (.55F + .45F * smoothstep(-.2F, .3F, Noise(q * 5.0F, 73u))); o.swallow *= 1 - .85F * v; o.aside += v * 26.0F * saturate(m.opal.w * 2); }
        if (m.opalMore.x > 0) { const float where = smoothstep(.55F - .75F * m.opalMore.x, .95F - .6F * m.opalMore.x, .5F + Fbm(q * .9F + 71, 3, 25u)), speck = smoothstep(.30F, .42F, Fbm(l * 11.0F + from, 3, 26u) + .38F * where - .10F) * where; o.swallow += speck * float3(30, 30, 32); o.aside *= 1 - .6F * speck; }
    } else if (kind == 1) { // layers that grew outwards from many starts: eyes near the wall, sweeping scallops farther out
        const float3 warp = Noise3(q * 1.3F, 5, 31u) * .22F * m.gemTint.w, r = l * m.cloud.y + warp + .055F * m.gemTint.w * Noise3(q * 4.0F, 3, 34u);
        float best = 1e9F, next_ = 1e9F; float3 start = 0; const float3 p = float3(r.x + from.x, r.y + 1.05F * m.cloud.y, r.z + from.z); const int2 cell = int2(floor(p.xz)); // the starts lie on a wall below the stone
        [loop] for (int k = 0; k < 25 + gMore; ++k) { const int2 i = cell + int2(k % 5, k / 5) - 2; const uint h = Hash3(int3(i, 3), 37u); const float3 a = float3(float(i.x) + Unit(h), .55F * Unit(Pcg(h ^ 5u)), float(i.y) + Unit(Pcg(h ^ 9u))); const float d = length((p - a) * float3(1, .8F, 1)) + .35F * Unit(Pcg(h ^ 12u)); if (d < best) { next_ = best; best = d; start = a; } else next_ = min(next_, d); }
        const float b = StoneBand(best * 4.6F * m.opalMore.z, px * 4.6F * m.opalMore.z, 38u); o.thread = normalize(p - start);
        const float pale = smoothstep(1 - m.opal.y - .07F, 1 - m.opal.y + .07F, b), dark = 1 - smoothstep(m.opal.z - .07F, m.opal.z + .07F, b);
        o.swallow = lerp(lerp(o.swallow, m.zoneB.xyz, pale), m.zoneC.xyz, dark); o.aside *= lerp(1.0F, m.cloud.z, pale) * (1 + .25F * Fbm(l * 19.0F, 2, 39u));
        o.swallow *= 1 + .16F * Fbm(o.thread * 40.0F, 2, 40u) + .20F * Fbm(q * 2.0F, 3, 44u); // fine needles stand across the layers
        o.silk = m.opalMore.w * .30F; if (m.opal.w > 0) { const float seam_ = 1 - smoothstep(.0F, .03F * m.opal.w + px, next_ - best); o.swallow = lerp(o.swallow, m.zoneC.xyz * 1.4F, .6F * seam_); }
        if (m.opalMore.x > 0) { const float speck = smoothstep(.36F, .44F, Fbm(l * 9.0F + from, 4, 41u) + .3F * m.opalMore.x - .15F); o.swallow += speck * 30; }
    } else if (kind == 2) { // quartz grown through fibres: layers along the stone, threads across them, and layers of ironstone between
        const float bow = m.gemTint.w * (.30F * Noise(float3(l.x * .9F, l.y * .8F, 1.5F) + from, 51u) + .10F * Noise(float3(l.x * 2.6F, l.y * 2.0F, 4.5F) + from, 52u) + .025F * Noise(float3(l.x * 8.0F, l.y * 5.0F, l.z * 2.0F) + from, 53u));
        const float ragged = Fbm(float3(l.x * 9.0F, l.y * 9.0F, l.z * 4.0F) + from, 3, 62u), z = (l.z + bow + .22F * l.y) * m.cloud.y + from.z, zr = z + .16F * ragged;
        const float hair = Noise(float3((l.x + .15F * bow) * 58.0F, l.y * 58.0F, l.z * 3.0F) + from, 54u) * saturate(1.6F - px * 20), b = StoneBand(z * .8F, px * .8F, 55u);
        const float blue = smoothstep(1 - m.opal.y - .06F, 1 - m.opal.y + .06F, saturate(.5F + 1.2F * Noise(float3(z * .55F, 7.5F, .5F), 57u))), dark = 1 - smoothstep(m.opal.z - .12F, m.opal.z + .12F, b);
        const float iron = smoothstep(1 - m.opal.w - .025F, 1 - m.opal.w + .025F, saturate(.5F + .60F * Noise(float3(zr * .9F, 2.5F, 6.5F), 63u) + .85F * Noise(float3(zr * 2.7F, 8.5F, 1.5F), 66u)));
        const float rust = smoothstep(-.06F, .06F, Fbm(float3(l.x * 7.0F, l.y * 7.0F, zr * 5.0F) + from, 4, 67u) + .9F * Noise(float3(z * 1.3F, 5.5F, 3.5F), 68u)); // red jasper, else steel-grey hematite
        const float needle = smoothstep(.34F, .46F, Noise(float3((l.x + .15F * bow) * 17.0F, l.y * 17.0F, zr * 1.1F) + from, 69u)) * saturate(1.5F - px * 6), gap = (1 - smoothstep(.012F, .035F + .5F * px, abs(Noise(float3(zr * 1.6F, 4.5F, 9.5F), 70u)))) * smoothstep(-.12F, .12F, ragged); // cracks along the threads, and between the layers
        o.swallow = lerp(lerp(o.swallow, m.zoneB.xyz, blue), m.zoneC.xyz, dark) * (1 + .55F * hair) + 14 * needle; o.aside *= 1 + .3F * hair;
        o.swallow = lerp(o.swallow, o.aside * lerp(float3(9, 9, 9), float3(.36F, 2.2F, 12.0F) * (1 + .8F * ragged), rust), iron) + 40 * gap; o.metal = iron * (1 - rust) * (1 - gap);
        const float zig = abs(frac(z * 1.35F + .3F * Noise(float3(l.x * 1.2F, l.y, z * .5F), 71u)) - .5F) * 2 - .5F; // the threads are kinked, all at the same height of a layer: a bright line runs along the kinks
        const float lean = m.opalMore.z * (.50F * Noise(float3(z * .9F, l.x * .7F, 2.5F), 58u) + .42F * zig);
        o.thread = normalize(float3(.20F * Noise(float3(l.x * 1.5F, z, 3.5F), 60u), lean, 1)); o.silk = m.opalMore.w * (1 - .75F * dark) * (1 + .9F * hair) * (1 - iron) * (1 - gap) * (1 - .7F * needle); o.tint = lerp(m.gemTint.xyz, float3(.24F, .40F, .56F), blue);
    } else { // a rock of clear grains, each with a tone of its own
        float edge; float3 mid; const float3 r = q + .10F * Noise3(q * 2.7F, 5, 61u); const uint h = GemCell(r, 64u, edge, mid); const float a = Unit(Pcg(h ^ 3u)), wall = 1 - smoothstep(.012F, .05F + px, edge);
        o.swallow = m.zoneA.xyz * exp(m.opalMore.z * 1.3F * (Unit(Pcg(h ^ 5u)) - .5F)); if (a < m.opal.y) o.swallow = m.zoneB.xyz; else if (a > 1 - m.opal.z) o.swallow = m.zoneC.xyz;
        else if (a > 1 - m.opal.z - m.opal.w) o.swallow = m.gemTint.xyz; // bronze pyroxene
        o.aside *= lerp(1.0F, m.cloud.z, wall) * (.6F + .8F * Unit(Pcg(h ^ 6u))); o.thread = HashDir(h ^ 7u); o.glint = (1 - wall) * m.opalMore.w; const float crack = abs(Noise(r * 2.6F + float(h & 255u), 65u)); o.aside *= 1 + 2 * (1 - smoothstep(.0F, .05F, crack));
    }
    if (m.opalMore.y > 0 && kind != 3) { // weathered skin: iron has crept in from outside, along some sides farther than others
        const float in_ = FaceDistances(c, x).x / c.halfW, reach_ = .45F * max(0, m.opalMore.y - .35F + 1.7F * Fbm(q * .75F + 91, 4, 27u) + .22F * Noise(q * 7.0F, 28u)), rust = 1 - smoothstep(.55F * reach_, reach_ + 1e-4F, in_);
        if (kind == 0) { o.swallow = lerp(o.swallow, m.gemTint.xyz * (.65F + .9F * saturate(.5F + Fbm(l * 5.0F, 4, 29u))), rust); o.aside *= 1 + 1.6F * rust; } else o.aside *= 1 + rust;
    }
    o.swallow *= c.tone; return o;
}

// Light thrown back by threads: bright wherever thread and light and eye stand square to each other, seen through the polished dome
float StoneSilk(float3 thread, float3 n, float3 d, float3 toLight, float ior, float wide) {
    const float3 e = -d; const float cl = dot(n, toLight); if (cl <= 0) return 0; const float3 le = toLight - n * cl, ve = e - n * dot(n, e); // both bend towards the normal on the way in
    const float3 h = (le + ve) / ior + n * (sqrt(max(0, 1 - dot(le, le) / (ior * ior))) + sqrt(max(0, 1 - dot(ve, ve) / (ior * ior)))); const float off = dot(thread, normalize(h)) / wide; return exp(-.5F * off * off) * saturate(cl * 3);
}

float3 StoneRay(uint first, Prim c, Material m, float3 x, float3 d, float3 n, float ior, float blur) {
    const int kind = int(m.opal.x + .5F); const float3 bodyN = FaceNormal(first, x); float3 L = 0, T = 1, o = x - bodyN * (2e-5F * c.halfW), v = d, en = 0, sn = 0, mean = 0, here = 0, next_ = 0;
    float run = 0, deep = 0, grow = 1, at = 0, size = 0, turned = 0, nodeA = 0, nodeB = 0, sheet = 1e9F, back_ = 0; bool grey = true; float3 facing = 1;
    [loop] for (int i = -1; i < 16 + gMore; ++i) { // -1: the skin, where the way in is found. One loop, so that the long code of the minerals is there only once
        const float end = i == 15 ? deep : at + size, mid = .5F * (at + end); const Spot s = StoneAt(m, c, first, i < 0 ? x - bodyN * (.004F * c.halfW) : o + v * mid);
        if (i < 0) {
            if (kind == 3 && blur > .02F) { const float3 g = FromLocal(c, s.thread); n = normalize(n + .55F * (dot(g, n) < 0 ? -g : g)); if (dot(n, d) > -.05F) n = normalize(n - d * (dot(n, d) + .05F)); } // broken rock parts along its grains
            if (blur > .02F) facing = lerp(1, clamp((StoneSkinLight(c, x, n) + .02F) / (StoneSkinLight(c, x, bodyN) + .02F), .25F, 2.2F), .75F); // every splinter of a broken face catches its own light
            const float F = ClearDielectricFresnel(saturate(-dot(d, n)), 1, ior); const float3 r = reflect(d, n); float3 mirror; float far_;
            if (!(blur < .1F && PictureHit(x + n * 1e-3F * c.halfW, r, 6.0F / gCrystal.y, 8, far_, mirror))) mirror = Sky(r, blur) + SunSpot(r, max(blur, .02F)); L = F * mirror; T = 1 - F;
            if (s.metal > 0) { const float3 around = Sky(r, .55F); L += T * s.metal * 1.3F * float3(.263F, .287F, .316F) * (lerp(around, dot(around, float3(.3F, .6F, .1F)), .55F) + .35F * SunSpot(r, .45F)); T *= 1 - s.metal; }
            if (!ClearRefract(d, n, 1 / ior, v)) return L; if (dot(v, bodyN) > -.02F) v = normalize(v - bodyN * (dot(v, bodyN) + .05F)); run = ExitCrystal(first, o, v, en);
            if (s.silk > 0) { // silk just under the skin
                const float3 t = kind == 1 ? s.thread : FromLocal(c, s.thread), tint = kind == 1 ? sqrt(exp(-s.swallow * .05F)) : s.tint; const float wide = kind == 1 ? .42F : .16F; float3 b = 0;
                [loop] for (int k = 0; k < 5 + gMore; ++k) { const float3 l = k == 4 ? gSunLight : gOtherLight[k]; if (dot(l, 1) > 0) b += l * StoneSilk(t, n, d, k == 4 ? gToSun : gToOther[k], ior, wide); }
                const float3 square = normalize(n - t * dot(n, t)); float3 w; if (ClearRefract(reflect(v, square), -n, ior, w)) b += 1.6F * Sky(w, .45F) * saturate(1.3F * dot(square, n) - .3F); // the sky, gathered along the thread's fan
                L += T * b * tint * (s.silk * (kind == 1 ? .10F : .13F)); T *= 1 - .35F * saturate(s.silk);
            }
            { float t; float3 fn; Flaw w; if (c.flawCount > c.chipCount && FlawHit(c, o + v * 5e-5F, v, run, t, fn, w)) { sheet = t; grey = w.kind == kCrack; back_ = grey ? .10F + .6F * ClearDielectricFresnel(saturate(abs(dot(fn, v))), ior, 1) : 1; } } // one healed break, if the ray crosses it
            const float whole = 1 / (s.aside + dot(s.swallow, .333F) + .05F); deep = min(run, 9.0F * max(whole, .5F / (m.cloud.x + .05F))); grow = pow(1 + deep / max(.05F * whole, 1e-4F), 1.0F / 16.0F); size = deep * (grow - 1) / (pow(grow, 16.0F) - 1);
            mean = .5F * (m.zoneA.xyz * c.tone + s.swallow); turned = .5F * (m.cloud.x + s.aside); continue;
        }
        [loop] for (int r_ = i == 0 ? 0 : 1; r_ < 2 + gMore; ++r_) { // how much light there is, every fourth step; in between a straight line
            if (r_ == 1 && mid <= nodeB) break; float ahead = r_ == 0 ? .5F * size : at + size, s_ = size; if (r_ == 1) { [loop] for (int j = 0; j < 3 + gMore; ++j) { s_ *= grow; ahead += s_; } ahead = min(ahead, deep); nodeA = nodeB; here = next_; nodeB = ahead; }
            next_ = StoneSeep(first, c, o + v * ahead, bodyN, mean, turned);
        }
        const float3 light = lerp(here, next_, saturate((mid - nodeA) / max(nodeB - nodeA, 1e-6F))), lose = s.swallow + s.aside, left = exp(-lose * (end - at));
        L += T * light * facing * s.aside / max(lose, 1e-4F) * (1 - left); T *= left;
        if (s.glint > 0) { float3 g = FromLocal(c, s.thread); if (dot(g, v) > 0) g = -g; bool shows; const float3 f = GemMirror(reflect(v, g), bodyN, ior, .30F, shows); L += T * f * (s.glint * .10F * (1 - left)); } // faces of the grains flash
        if (sheet < end) { L += T * back_ * light * (grey ? .8F.xxx : m.guest.xyz); T *= 1 - back_; sheet = 1e9F; }
        if (max(T.x, max(T.y, T.z)) < .006F) return L; at = end; size *= grow;
    }
    // What came right through
    float3 w; const bool leaves = ClearRefract(v, -en, ior, w); const float R = leaves ? ClearDielectricFresnel(saturate(dot(v, en)), ior, 1) : 1.0F; const float haze = saturate(.05F + .25F * m.cloud.x * run);
    if (leaves) { float t; float3 seen; const float3 y = o + v * run; const bool near_ = PictureHit(y + w * 1e-3F * c.halfW, w, 40.0F / gCrystal.y, 10, t, seen); L += T * (1 - R) * (near_ ? seen : Sky(w, haze) + SunSpot(w, max(haze, .05F))); }
    return L + T * R * next_ * .8F;
}
float4 ShadeStone(uint first, Prim c, Material m, float3 x, float3 d, float3 n, float3 dx, float3 dy, float3 eye, bool cubes) {
    const float ior = m.zoneA.w; float blur = max(m.surface.x, 1 - m.seamPhase.w > .01F ? .35F : 0); gBack = -d;
    { // how much of each light gets past everything but the stone itself
        const float sun = dot(LightHere(x), .333F); gSunSeen = sun > 0 ? dot(gSunLight, .333F) / sun : 0; const float3 world = ToWorld(x);
        [loop] for (uint k = 0u; k < 4u + uint(gMore); ++k) { gOtherSeen[k] = 0; if (dot(gOtherLight[k], 1) <= 0) continue; const float3 l = gLamp[k * 4u + 2u].rgb * UltravioletAt(gLamp[k * 4u], gLamp[k * 4u + 1u], float4(0, 0, -1, gLamp[k * 4u + 2u].w), world, normalize(gLamp[k * 4u].xyz - world), 0); gOtherSeen[k] = dot(gOtherLight[k], .333F) / max(dot(l, .333F), 1e-6F); }
    }
    if (cubes) { x = PushInside(first, x); if (dot(n, d) >= -.02F) n = normalize(n - d * (dot(n, d) + .02F)); }
    if (blur > .02F) { const float3 l = ToLocal(c, x) / c.halfW; const float rough = saturate(blur * 3); // broken, not polished: waves, and splinters where it is dull
        const float3 z = l + .06F * Noise3(l * 5.0F, 4, 30u); n = normalize(n + .20F * Noise3(l * 2.3F, 4, 31u) + rough * (.75F * Noise3(z * 6.0F, 4, 34u) + .60F * Noise3(z * float3(15, 24, 15), 4, 37u) + .40F * Noise3(l * 52.0F, 4, 41u))); if (dot(n, d) > -.02F) n = normalize(n - d * (dot(n, d) + .02F)); }
    float3 sum = 0; const int rays = !cubes && m.gem.x > 9 ? 3 : 1;
    [loop] for (int i = 0; i < rays + gMore; ++i) {
        const float2 j = i == 0 ? 0 : frac(float2(.7548777F, .5698403F) * float(i)) - .5F; const float3 e = normalize(x + dx * j.x + dy * j.y - eye); Hit h = (Hit)0; h.t = 1e30F; h.prim = kNoPrim; if (i > 0) HitPrim(first, eye, e, h);
        float3 at = x, f = n, w = d; if (h.prim != kNoPrim) { at = eye + e * h.t; f = blur > .02F ? n : h.n; w = e; }  if (dot(f, w) > -.005F) f = normalize(f - w * (dot(f, w) + .005F));
        const float3 one = StoneRay(first, c, m, at, w, f, ior, blur); sum += one / (1 + .08F * max(one.x, max(one.y, one.z)));
    }
    sum /= float(rays); return float4(max(sum, 0) / max(1 - .08F * max(sum.x, max(sum.y, sum.z)), .08F) + m.emit.xyz, 1);
}
#endif
