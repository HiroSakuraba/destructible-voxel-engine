#ifndef DVE_PLAYER_GEM_HLSLI
#define DVE_PLAYER_GEM_HLSLI
// Cut stones (gem_cuts.hpp), drawn by player_crystal_ps.hlsl.
//
// A cut stone is a set of mirrors: what makes it alive is light that has met five to fifteen facets. Each colour is
// followed on its own way through all of them, so white light comes apart into fire by itself. The effects (opal, stars,
// eyes, glows) sit under the surface and are worked out where the view and the light enter.

float3 GemSpectrum(float nm) { // a pure colour of the rainbow, linear
    float3 e = (float3(612, 543, 458) - nm) / float3(38, 34, 27); float3 c = exp(-.5F * e * e); c.x += .10F * exp(-.5F * pow((nm - 432) / 20, 2)); return c * smoothstep(385.0F, 425.0F, nm) * (1 - smoothstep(660.0F, 715.0F, nm));
}
// The one who looks stands in the light: straight back it is dark. That is what draws the arrows and stars in a brilliant
static float3 gBack = float3(0, 0, 0);
float GemHead(float3 w) { return 1 - .86F * smoothstep(.90F, .965F, dot(w, gBack)); }
float3 GemSky(float3 w, float rough) { return (Sky(w, rough) + SunSpot(w, rough)) * GemHead(w); }
// Light of the sun and the sky that a mirror inside the stone sends to the eye: `b` runs from it to the surface
float3 GemMirror(float3 b, float3 n, float ior, float spread, out bool shows) {
    float3 w; shows = dot(b, n) > .02F && ClearRefract(b, -n, ior, w); if (!shows) return 0;
    const float s = spread * spread; return Sky(w, saturate(.25F + spread)) + gSunLight * (exp(-(1 - dot(w, gToSun)) / s) / (2 * kPi * s));
}
// Cells of a solid: nearest one, and how near its border is
DVE_KEPT uint GemCell(float3 q, uint s, out float edge, out float3 mid) {
    int3 ip = int3(floor(q)); float a = 1e9F, b = 1e9F; uint id = 0; mid = q;
    [loop] for (int k = 0; k < 27 + gMore; ++k) { int3 c = ip + int3(k % 3, (k / 3) % 3, k / 9) - 1; uint h = Hash3(c, s); float3 p = float3(c) + float3(Unit(h), Unit(Pcg(h ^ 0xA5u)), Unit(Pcg(h ^ 0x3Cu))); float d = dot(p - q, p - q); if (d < a) { b = a; a = d; id = h; mid = p; } else b = min(b, d); }
    edge = sqrt(b) - sqrt(a); return id;
}
float3 FromLocal(Prim p, float3 v) { return p.u * v.x + p.axis * v.y + p.v * v.z; }

// Rough opal: x play of colour, y how much of it is a bar at all, z ironstone; flaw: x crack, y dark inclusion. The same sums as opal_seam_at in mineral_specimens.hpp
float3 OpalSeam(Material m, float3 q, out float2 flaw) {
    flaw = 0; if (m.seam.x < .5F && dot(m.seamFlaw.yzw, 1) <= 0) return float3(1, 1, 0);
    const float3 f = m.seamPhase.xyz; const float swell = m.seam.w * (sin(1.7F * q.x + f.x) + .6F * sin(2.3F * q.z + f.y) + .35F * sin(3.9F * (q.x + q.z) + f.z)) + .07F * m.seamFlaw.x * sin(4.6F * q.x + f.y) * sin(5.1F * q.z + f.x), y = q.y - m.seamLie.z - m.seamLie.x * q.x - m.seamLie.y * q.z - swell; float3 o = m.seam.x < .5F ? float3(1, 1, 0) : float3(0, 0, 0);
    [loop] for (int k = 0; k < int(m.seam.x + .5F); ++k) {
        const float n = float(k), middle = (n - .5F * (m.seam.x - 1)) * m.seam.z, patch_ = sin(4.1F * q.x + f.z + 1.7F * n) * sin(3.7F * q.z + f.x + 2.9F * n) + .5F * sin(6.3F * (q.x - q.z) + f.y + n);
        const float half_ = .5F * m.seam.y * (1 - m.seamFlaw.x * smoothstep(0.0F, .7F, patch_)) * max(0, .85F + .55F * sin(1.3F * q.x + f.y + 2.1F * n) + .40F * sin(1.9F * q.z + f.z + 1.3F * n));
        const float is = 1 - smoothstep(.75F, 1.15F, abs(y - middle) / max(half_, 1e-4F)); o.xy = max(o.xy, float2((.80F + .20F * sin(5.0F * f.x + 2.4F * n)) * is, is));
    }
    if (m.seamLie.w > 0) o.z = smoothstep(-.02F, .02F, abs(y) - m.seamLie.w * (1 + .25F * sin(2.9F * q.x + f.z) * sin(2.2F * q.z + f.x)));
    if (m.seamFlaw.y > 0) { [loop] for (int t = 0; t < 3; ++t) { // fingers of rock from the skin inwards
        const float n = float(t), a = 3 * f.x + 2.1F * n, b = 2 * f.y + 4.4F * n, c = 3 * f.z + 1.3F * n; const float3 way = float3(sin(a), .7F * sin(b), sin(c)), start = way * (1.15F / max(length(way), .05F)), run = float3(.35F * sin(b + 1), .18F * sin(c + 2), .35F * sin(a + 3)) - start;
        const float along = saturate(dot(q - start, run) / max(dot(run, run), 1e-3F)), wide = m.seamFlaw.y * (.21F - .15F * along) * (1 + .34F * sin(9 * q.x + f.x) * sin(8 * q.z + f.y) + .20F * sin(11 * q.y + f.z) + .24F * sin(17 * q.x - 13 * q.z + f.y) + .20F * sin(29 * q.z + 23 * q.x + 19 * q.y) + .22F * sin(47 * q.x + f.z) * sin(43 * q.z + f.x));
        o.z = max(o.z, 1 - smoothstep(-.012F, .012F, length(q - start - run * along) - wide));
    } }
    [loop] for (int r = 0; r < int(m.seamFlaw.z + .5F); ++r) { // cracks, each from one side
        const float n = float(r); float3 way = float3(sin(2 * f.y + 1.9F * n), .45F * sin(3 * f.z + 2.7F * n), sin(2 * f.x + 3.3F * n + 1)); way /= max(length(way), .05F);
        const float off = dot(way, q) - .38F * sin(5 * f.z + 2.2F * n) + .035F * sin(5.3F * q.y + f.x + n) + .020F * sin(9.7F * (q.x + q.z) + f.y), in_ = way.z * q.x + .6F * q.y - way.x * q.z + .5F * sin(4 * f.x + n);
        flaw.x = max(flaw.x, smoothstep(-.15F, .05F, in_) * (1 - smoothstep(.0010F, .0042F, abs(off) * (1 + .7F * sin(13 * in_ + f.x) + .25F * sin(41 * in_)))) * (.65F + .35F * sin(7 * in_ + f.z)));
    }
    if (m.seamFlaw.w > 0) { [loop] for (int s = 0; s < 5; ++s) {
        const float n = float(s); const float3 at = float3(.75F * sin(5 * f.x + 1.7F * n), .45F * sin(4 * f.y + 2.3F * n), .75F * sin(5 * f.z + 3.1F * n));
        flaw.y = max(flaw.y, 1 - smoothstep(-.010F, .010F, length(q - at) * (1 + .22F * sin(23 * q.x + n) * sin(19 * q.z)) - m.seamFlaw.w * (.035F + .015F * (1 + sin(f.x + 4 * n)))));
    } }
    o.xy *= (1 - o.z) * (1 - flaw.y); return o;
}
float3 Ironstone(float3 l, float3 o) { // grey, brown and rusty, with small pits
    float3 c = lerp(float3(.075F, .036F, .020F), float3(.23F, .185F, .175F), smoothstep(-.22F, .28F, Fbm(l * 3.6F + o, 5, 65u))); c = lerp(c, float3(.36F, .125F, .020F), .85F * smoothstep(.04F, .26F, Fbm(l * 2.7F + o + 5, 5, 66u)));
    c *= .72F + .55F * Fbm(l * 21.0F, 3, 68u); return c * (1 - .85F * smoothstep(.30F, .42F, Noise(l * 24.0F + o + 1.6F * float3(Noise(l * 31.0F, 75u), Noise(l * 31.0F + 5, 76u), Noise(l * 31.0F + 9, 77u)), 69u) * smoothstep(-.1F, .2F, Noise(l * 3.0F, 70u) + .1F)));
}

// How rough the face at x is, 0 polished to 1 as sawn. Stones from the faceting machine have a lap mark of their own on every facet
float FaceFrost(Prim p, Material m, float3 x) {
    if (m.seamSand.w < .5F) return 1 - m.seamPhase.w; const float3 r = x - p.center; float best = 1e9F; uint at = 0;
    [loop] for (uint k = 0; k < p.planeCount; ++k) { const float4 q = planes[p.planeStart + k]; const float e = abs(q.w - dot(q.xyz, r)); if (e < best) { best = e; at = k; } }
    return planes[p.planeStart + p.planeCount + (p.dome > 0 ? 1 : 0) + at / 4][at % 4];
}
// A lamp held against the stone lights it from within: what lies in the way of the eye glows, near the lamp most. Bars shine in their colours, rock and
// specks stay dark, cracks flare. Opal lets warm light through farthest
float3 TorchGlow(Material m, Prim p, float3 x, float3 v, float len) {
    float3 sum = 0; const float3 from = m.seamFrom.xyz;
    [loop] for (uint k = 0u; k < 4u; ++k) {
        const float4 place = gLamp[k * 4u]; if (place.w <= 0) continue; const float3 a = ToLocal(p, ToSpecimen(place.xyz)) / p.halfW; if (dot(a, a) > 6.0F) continue;
        const float3 world = ToWorld(p.center); const float e = place.w * gLamp[k * 4u + 2u].w * gLamp[k * 4u + 2u].w / max(pow(p.halfW * gCrystal.y, 2), 1e-7F); // light one half width away
        const float far = min(len / p.halfW, 2.4F), step_ = far / 14.0F; float3 T = 1; const float jitter = Unit(Pcg(asuint(x.x) ^ asuint(x.z) ^ 0x51u));
        [loop] for (int i = 0; i < 14 + gMore; ++i) {
            const float3 q = ToLocal(p, x) / p.halfW + float3(dot(v, p.u), dot(v, p.axis), dot(v, p.v)) * (step_ * (float(i) + jitter)), r = q - a; float2 flaw; const float3 bar = OpalSeam(m, q + from, flaw); const float d = length(r);
            const float3 seep = exp(-d * float3(1.0F, 1.6F, 2.9F)) / (.10F + d * d); const float hue = saturate(.5F + 1.25F * Fbm((q + from) * 1.4F, 3, 84u));
            const float3 body = m.base2.xyz * .16F + (.02F + 1.5F * bar.x) * GemSpectrum(lerp(m.opal.y, m.opal.z, hue)) * bar.y + .9F * flaw.x; const float dark = max(bar.z, flaw.y);
            sum += T * seep * body * gLamp[k * 4u + 2u].rgb * (e * step_ * (1 - dark)); T *= exp(-step_ * (.9F + 16.0F * dark + 2.0F * flaw.x));
        }
    }
    return sum;
}

// What an effect adds, and in `left` the share of light that goes on past it
float3 GemEffect(Material m, Prim p, float3 x, float3 v, float3 n, float len, float ior, out float left) {
    const int kind = int(m.gem.y + .5F); const float strength = m.gem.z, scale = max(m.gem.w, .05F); const float3 from = m.seamFrom.xyz, l = ToLocal(p, x) / p.halfW + from; left = 1; float3 sum = 0; bool shows;
    const float3 above = float3(0, 1, 0), strong = normalize(gToSun * dot(gSunLight, .333F) + above * .12F * dot(SkyDiffuse(above), .333F)), half_ = normalize(strong + gBack); // the strongest light: the sun, or without one the sky
#ifndef DVE_NO_OPAL
    if (kind == 1) { // opal: ordered patches of tiny balls, each a mirror for one colour at one angle
        const int kind_ = int(m.opal.x + .5F); const float mix_ = m.opalMore.x, soft_ = m.opalMore.y; const float3 lit = Lit(n), place = l / scale + Unit(p.id) * 19.0F;
        if (m.opal.w > 0) { // boulder opal: a layer of opal on brown ironstone that breaks through it, grey, brown and rusty, with small pits
            const float3 o = Unit(p.id) * 23.0F, r = l * 1.5F + o + .6F * float3(Noise(l * 2.1F, 61u), Noise(l * 2.1F + 7, 62u), Noise(l * 2.1F + 13, 63u)); const float below = .11F + .10F * Noise(l * 2.0F + o, 67u) - l.y;
            const float rock = max(smoothstep(-.03F, .03F, below), smoothstep(-.04F, .03F, Fbm(r, 5, 64u) + (m.opal.w - .5F) * .9F));
            const float3 c = Ironstone(l, o);
            sum += rock * c * lit * .55F; left = 1 - rock; if (left < .02F) return sum;
        }
        if (m.opalMore.z < 0) { // matrix: nuts of ironstone, ringed like agate, and thin seams of opal round each of them
            const float3 q = l + .16F * float3(Noise(l * 2.6F, 41u), Noise(l * 2.6F + 4, 42u), Noise(l * 2.6F + 8, 43u)) + .03F * float3(Noise(l * 11.0F, 44u), Noise(l * 11.0F + 4, 45u), Noise(l * 11.0F + 8, 46u)); float edge; float3 mid; const uint h = GemCell(q * 3.3F + Unit(p.id) * 13.0F, p.id ^ 0x4E7u, edge, mid);
            const float wide = -m.opalMore.z * (.10F + .13F * smoothstep(-.1F, .4F, Noise(l * 2.2F, 47u))), rock = smoothstep(.55F * wide, wide, edge), ring = .5F + .5F * sin(edge * 46.0F + 5.0F * Noise(l * 5.0F, 48u));
            float3 c = lerp(float3(.30F, .165F, .050F), float3(.52F, .34F, .13F), Unit(Pcg(h ^ 9u))); c = lerp(c, float3(.36F, .27F, .22F), .7F * smoothstep(.05F, .35F, Fbm(l * 5.0F, 4, 49u))); c *= .80F + .28F * ring * smoothstep(.1F, .4F, edge); c *= lerp(.16F, 1, smoothstep(wide, wide + .13F, edge)) * (.85F + .4F * Fbm(l * 26.0F, 3, 50u));
            sum += rock * c * lit * .75F; left = 1 - rock; if (left < .02F) return sum;
        }
        float2 flaw, deep; const float3 here = OpalSeam(m, l, flaw); if (here.z > 0) { sum += left * here.z * (m.seamLie.w > 0 ? Ironstone(l, Unit(p.id) * 23.0F) : m.seamSand.xyz * (.62F + .34F * Noise(l * 9.0F, 64u) + .42F * saturate(.5F + Noise(l * 46.0F, 63u)))) * lit * .7F; left *= 1 - here.z; if (left < .02F) return sum; }
        if (flaw.y > 0) { sum += left * flaw.y * lerp(float3(.010F, .008F, .007F), float3(.075F, .040F, .018F), saturate(.5F + Fbm(l * 24.0F, 3, 80u))) * lit; left *= 1 - flaw.y; } // sand and iron that were shut in
        if (flaw.x > 0) { sum += left * flaw.x * .42F * lit * float3(.80F, .79F, .74F); left *= 1 - .85F * flaw.x; } // a crack holds air: a pale hair line
        // size of the patches along the stone's own axes, how ragged they are, how far their mirrors tilt
        const float3 fine = kind_ == 1 ? float3(13, 13, 13) : kind_ == 2 ? float3(3.1F, 2.0F, 3.1F) : kind_ == 3 ? float3(1.15F, .8F, 1.15F) : kind_ == 4 ? float3(5.2F, 1.2F, .95F) : kind_ == 5 ? float3(4.4F, 1.5F, 1.25F) : kind_ == 6 ? float3(13, 9, 5.5F) : float3(4.4F, 4.4F, 4.4F);
        const float ragged = kind_ == 2 ? .02F : kind_ == 3 ? .24F : kind_ == 5 ? .20F : kind_ == 1 || kind_ == 6 ? .035F : .13F, tilt = kind_ == 3 ? .50F : .95F;
        const float region = saturate(.5F + 1.25F * Fbm(place * .75F, 3, 84u)), clump = smoothstep(-.20F, .22F, Fbm(place * 1.5F + 17, 3, 85u)); // neighbours grew alike: colours drift across the stone and gather in clouds
        const float slant = .35F + .65F * abs(dot(v, FromLocal(p, float3(0, 1, 0))));
        if (soft_ > 0) sum += left * lit * GemSpectrum(lerp(m.opal.y, m.opal.z, region) * (.78F + .22F * slant)) * m.gemTint.xyz * (here.x * soft_ * strength * .20F * (.25F + .75F * clump) * smoothstep(.1F, .8F, .5F + Fbm(place * 2.6F, 4, 86u)));
        [loop] for (int i = 0; i < 5 + gMore; ++i) {
            const float depth = (.015F + .10F * float(i) * scale) * p.halfW; if (depth > len) break; const bool fleck = (i & 1) == 1; // every other layer holds splinters
            float3 q = ToLocal(p, x + v * depth) / p.halfW + from; const float3 bar = OpalSeam(m, q, deep); if (bar.x < .004F) continue; float3 warp = float3(Noise(q * 5.0F, 81u), Noise(q * 5.0F + 9, 82u), Noise(q * 5.0F + 17, 83u)) * ragged + float3(Noise(q * 17.0F, 87u), Noise(q * 17.0F + 5, 88u), Noise(q * 17.0F + 9, 89u)) * ragged * .35F, mid; float edge;
            const uint h = GemCell((q + warp) * (fine / scale) * (fleck ? 2.7F : 1.0F) + Unit(p.id) * 31.0F + float(i) * 3.7F, p.id ^ 0x0FA1u, edge, mid); if (Unit(Pcg(h ^ 3u)) < lerp(1.0F, m.gemTint.w, .35F + .65F * clump)) continue;
            float3 g = FromLocal(p, normalize(float3(0, 1.0F, 0) + HashDir(h ^ 7u) * tilt)); if (dot(g, v) > 0) g = -g;
            // Patches gather light from all around; how they lie to the eye decides which are lit, so they come and go as it moves
            const float on = smoothstep(.35F, .90F, abs(dot(v, FromLocal(p, HashDir(h ^ 21u))))) * .94F + .06F; const float3 light = on * (GemMirror(reflect(v, g), n, ior, .62F, shows) * .5F + lit * 1.1F);
            const float stripe = 1 - (fleck ? .0F : .26F) * (.5F - .5F * sin(dot(q, HashDir(h ^ 11u)) * 110.0F / scale)), hue = saturate(lerp(region + .34F * (Unit(Pcg(h ^ 5u)) - .5F), Unit(Pcg(h ^ 5u)), mix_));
            const float nm = lerp(m.opal.y, m.opal.z, hue) * (.35F + .65F * abs(dot(v, g))) + 14.0F * Noise(q * 9.0F / scale, h);
            const float full = smoothstep(.0F, lerp(.14F, .55F, soft_), edge) * stripe * (.10F + .90F * pow(Unit(Pcg(h ^ 9u)), 2.0F)) * (.75F + .5F * Noise(q * 7.0F / scale, h ^ 1u));
            sum += left * light * GemSpectrum(nm) * (full * strength * 1.45F * bar.x * (here.y + (1 - here.y) * exp(-9.0F * depth / p.halfW))) * m.gemTint.xyz * exp(-m.zoneA.xyz * depth); left *= 1 - .40F * full * saturate(strength) * bar.x;
        }
        if (here.y < 1) { // potch: opal without order in it, dull, grey to honey in soft bands
            const float band = .5F + .5F * sin(l.y * 34.0F + 5.0F * Fbm(l * 1.7F, 3, 79u)), dull = (1 - here.y) * .90F; const float3 grey = m.base2.xyz * lerp(.72F.xxx, float3(1.12F, 1.02F, .86F), band) * (.80F + .5F * Fbm(l * 6.0F, 4, 78u));
            sum += left * dull * grey * lit * .8F; left *= 1 - dull;
        }
        if (m.opalMore.w > 0) sum += left * lit * float3(.16F, .42F, .95F) * (m.opalMore.w * .16F * (1 - exp(-1.2F * len / p.halfW)) * (.7F + .6F * region)); // balls smaller than waves turn light aside blue, as the sky does
        if (m.opalMore.z > 0) { // honeycomb: cells of opal with amber-coloured walls between them
            const float3 q = l + .10F * float3(Noise(l * 3.0F, 71u), Noise(l * 3.0F + 4, 72u), Noise(l * 3.0F + 8, 73u)); float edge; float3 mid; GemCell(q * 2.3F + Unit(p.id) * 7.0F, p.id ^ 0x77u, edge, mid);
            const float wall = m.opalMore.z * (.85F * exp(-edge * 26.0F) + .22F * exp(-edge * 7.0F)); sum = sum * (1 - .7F * saturate(wall)) + saturate(wall) * lit * lerp(float3(.12F, .035F, .006F), float3(.50F, .19F, .022F), saturate(.45F + Fbm(l * 5.0F, 4, 74u) * 1.6F)); left *= 1 - .8F * saturate(wall);
        }
        return sum;
    }
#endif
#ifndef DVE_ONLY_OPAL
    if (kind == 2 || kind == 3) { // threads of rutile, all in a few directions: each throws the light into a band across itself
        // The dome is a lens over them: the star floats near the reflection of the strongest light and glides with it
        const int fans = kind == 3 ? 1 : max(int(m.gemTint.w * .5F + .5F), 2); const float wide = (kind == 3 ? .045F : .020F) * scale;
        const float3 power = gSunLight + SkyDiffuse(n) * .5F, off = n - half_ * .82F; const float facing = saturate(.25F + dot(n, half_)), arm = exp(-1.7F * dot(off, off));
        [loop] for (int k = 0; k < fans + gMore; ++k) {
            const float a = kPi * (float(k) + .5F) / float(fans); const float3 thread = p.u * cos(a) + p.v * sin(a); const float fray = 1 + .22F * Noise(float3(dot(l, float3(cos(a), 0, sin(a))) * 40.0F, float(k), 1), p.id);
            const float t = dot(thread, off), s = t / (wide * (1 + .8F * dot(off, off))), soft = t / (wide * 5.0F); sum += power * (facing * arm * ((kind == 3 ? .15F : .13F) * fray * exp(-.5F * s * s) + .010F * exp(-.5F * soft * soft)));
        }
        left = 1 - .25F * saturate(strength); return sum * m.gemTint.xyz * strength;
    }
    if (kind == 4) { // moonstone: a blue light that floats under the dome, from sheets thinner than a wave
        const float billow = .75F + .5F * Fbm(l * 2.2F / scale, 3, 93u), at = saturate(dot(normalize(p.axis * .35F + n * .65F + .12F * float3(Noise(l * 1.7F, 91u), 0, Noise(l * 1.7F, 92u))), half_));
        const float near_ = pow(at, 9.0F / scale), core = pow(at, 40.0F / scale); left = 1 - .25F * saturate(strength) * near_; // blue at the rim of the glow, whiter in its heart
        return (gSunLight / kPi + SkyDiffuse(n)) * lerp(m.gemTint.xyz, 1, .30F * core) * (strength * billow * (.20F * near_ + .20F * core));
    }
    if (kind == 5) { // labradorite: sheets of two feldspars. Whole areas flash at once, each in its colour, ruled by twin bands and cracks
        const float3 q = l + .16F * float3(Noise(l * 2.0F, 95u), Noise(l * 2.0F + 5, 96u), Noise(l * 2.0F + 11, 97u)); float edge; float3 mid; const uint h = GemCell(q * (1.05F / scale) + Unit(p.id) * 17.0F, p.id ^ 0x1ABu, edge, mid);
        const float across = dot(l, normalize(float3(.86F, .10F, .5F))) * 7.0F / scale + 1.4F * Noise(l * 1.6F, 98u); const float band = Unit(Hash3(int3(int(floor(across)), 1, 2), p.id)), rule = smoothstep(.0F, .12F, min(frac(across), 1 - frac(across)));
        float3 g = FromLocal(p, normalize(float3(.12F, 1, -.08F) + HashDir(h) * .34F + (band > .62F ? float3(.20F, 0, .16F) : 0))); if (dot(g, v) > 0) g = -g;
        const float on = smoothstep(.80F, .985F, dot(normalize(n * .40F + g * .60F), half_)); const float3 light = on * (gSunLight / kPi + SkyDiffuse(n)) * 1.3F; const float hue = Fbm(l * .85F / scale + Unit(p.id) * 9.0F, 3, 99u);
        const float nm = (505.0F + 150.0F * hue + 26.0F * (Unit(Pcg(h ^ 5u)) - .5F)) * (.62F + .40F * abs(dot(v, g))), silk = .78F + .22F * Noise(float3(across * 6.0F, l.y * 3.0F, 1), 94u), crack = 1 - .8F * saturate(1 - abs(Fbm(l * 2.6F, 4, 90u)) * 26.0F);
        left = 1 - .4F * saturate(strength); const float3 c = GemSpectrum(nm); return light * lerp(c, dot(c, .333F), .05F) * m.gemTint.xyz * (strength * .30F * (.35F + .65F * rule) * silk * crack * smoothstep(-.30F, .05F, Fbm(l * 1.3F / scale, 3, 89u) + .12F));
    }
#endif
    return 0;
}
// Alexandrite: how much of the light is as warm as a candle's
float GemWarmth(Material m, float3 n) { if (m.gemTint.w >= 0) return m.gemTint.w; const float3 c = SkyDiffuse(n) + gSunLight * .3F; return smoothstep(1.15F, 2.6F, c.x / max(c.z, 1e-5F)); }

static float3 gGemGlow = 0; // what a black light makes the stone give back
// One ray of the eye that meets the stone at x
float3 GemRay(uint first, Prim c, Material m, float3 x, float3 d, float3 n, float ior, float blur) {
    const float F = ClearDielectricFresnel(saturate(-dot(d, n)), 1, ior); const float3 r = reflect(d, n); float3 L = F * (Sky(r, blur) + SunSpot(r, max(blur, .02F)));
    float3 v; if (!ClearRefract(d, n, 1 / ior, v)) return L; const float3 o = x - n * (2e-5F * c.halfW); float3 en; const float run = ExitCrystal(first, o, v, en);
    const float along = dot(v, c.axis); float3 gone = m.zoneA.xyz * c.tone; if (int(m.gem.y + .5F) == 6) gone = lerp(gone, m.gemTint.xyz * c.tone, GemWarmth(m, n));
    const float milk = m.cloud.x > 0 ? m.cloud.x * (.55F + .45F * saturate(.5F + Fbm(ToLocal(c, x) / c.halfW * m.cloud.y, 3, c.id))) / c.halfW : 0;
    // Light that haze spreads about inside, as a thick body and as a thin one
    const float3 lit = .5F * (SkyDiffuse(n) + SkyDiffuse(-n)) + gSunLight * (.26F + .16F * dot(n, gToSun)) / kPi, s = sqrt(gone / (gone + milk + 1e-4F)), thick = (1 - s) * (1 - .139F * s) / (1 + 1.17F * s); const float3 glow = thick * lerp(lit, Lit(n), .6F) * .6F;
    float share = 1; float3 T = 1 - F; if (m.gem.y > .5F && m.gem.y < 5.5F) { 
#ifndef DVE_NO_OPAL
        if (m.gem.y < 1.5F) L += T * TorchGlow(m, c, o, v, run);
#endif
        L += T * GemEffect(m, c, o, v, n, run, ior, share); } T *= share;
    // The first stretch, one for all colours: feathers, needles and specks
    float at = 0; [loop] for (int j = 0; j < 6 + gMore && c.flawCount > c.chipCount; ++j) {
        float t; float3 fn; Flaw w; const float3 from = o + v * (at + 5e-5F); if (!FlawHit(c, from, v, run - at, t, fn, w)) break; at += t + 5e-5F; if (dot(fn, v) > 0) fn = -fn; const float cn = saturate(-dot(fn, v)); const float3 past = exp(-(gone + milk) * at);
        if (w.kind == kNeedle || w.kind == kSpeck) { L += T * past * GuestColor(m, w) * lit * (.7F + .8F * cn); T = 0; break; }
        const float R = w.kind == kCrack ? .05F + .95F * ClearDielectricFresnel(cn, ior, 1) : ClearDielectricFresnel(cn, ior, 1); L += T * past * R * InnerLight(m, first, ior, o + v * at, reflect(v, fn), gone, glow, milk); T *= 1 - R;
    }
    if (m.veils.x > 0) { float t; float3 vn; if (VeilHit(m, c, o, v, run, t, vn)) { if (dot(vn, v) > 0) vn = -vn; const float vv = saturate(-dot(v, vn)), R = saturate(m.veils.y * (.05F + 1.1F * ClearDielectricFresnel(vv, ior, 1))); L += T * R * exp(-gone * t) * lerp(lit * exp(-gone * c.halfW), InnerLight(m, first, ior, o + v * t, reflect(v, vn), gone, glow, milk), .6F); T *= 1 - R; } }
    if (max(T.x, max(T.y, T.z)) < .004F) return L;

    // Each colour bends by its own index. Stones that split light in two are followed twice, once for each half: the ordinary
    // half has one speed, the other one's speed and colour depend on its direction to the stone's axis (m.zones.xyz)
    const int steps = int(m.gem.x + .5F); const bool apart = m.optic.y > 0, two = steps > 9 && abs(m.optic.x) > .004F; float3 through = 0; const float3 waves = float3(615, 545, 460), axis = FromLocal(c, m.zones.xyz);
    [loop] for (int half_ = 0; half_ < (two ? 2 : 1) + gMore; ++half_) [loop] for (int k = 0; k < (apart ? 3 : 1) + gMore; ++k) {
        const float no = apart ? DispersedIor(ior, m.optic.y, waves[k]) : ior; float own = no; float3 y = o, b, G = 0, P = 1; if (!ClearRefract(d, n, 1 / no, b)) continue;
        if (half_ == 1) { own = ExtraordinaryIor(no, m.optic.x, dot(b, axis)); if (!ClearRefract(d, n, 1 / own, b)) continue; }
        [loop] for (int i = 0; i < steps; ++i) {
            const float tilt = 1 - dot(b, axis) * dot(b, axis); if (half_ == 1) own = ExtraordinaryIor(no, m.optic.x, dot(b, axis));
            const float3 lost = gone * (m.pleo.w > 0 ? two ? half_ == 1 ? lerp(1.0F.xxx, m.pleo.xyz, tilt) : 1.0F.xxx : lerp(1.0F.xxx, m.pleo.xyz, .5F * tilt) : 1.0F.xxx);
            float3 bn, w; const float far_ = ExitCrystal(first, y, b, bn), ground = m.seamSand.w > .5F ? saturate(1.25F * FaceFrost(c, m, y + b * far_)) : 0; const float3 stay = exp(-(lost + milk) * far_); G += P * (1 - stay) * glow; G += P * gGemGlow * (1 - stay) / (max(lost + milk, 1e-3F) * c.halfW); y += b * far_; // born all along the way, so that facets show
            G += P * m.glow.xyz * lit.y * (1 - exp(-lost.y * far_)); P *= stay; // chromium: green light goes in, red comes out
            if (ground > .02F) { G += P * ground * .55F * lit; P *= 1 - .9F * ground; } // a ground facet is a pale screen, not a mirror
            if (m.seamFlaw.x != 0 && m.gem.y != 1) { const float up_ = dot(bn, c.axis) * sign(m.seamFlaw.x); const float3 l_ = ToLocal(c, y) / c.halfW; if (up_ > .25F && dot(l_.xz, l_.xz) < .10F) { G += P * .32F * lit * (abs(m.seamFlaw.x) < 1.5F ? float3(.42F, .030F, .022F) : float3(.34F, .30F, .22F)); P *= .45F; } } // wax and glue show through
            const bool leaves = ClearRefract(b, -bn, own, w); const float R = leaves ? ClearDielectricFresnel(saturate(dot(b, bn)), own, 1) : 1.0F;
            if (leaves) { float t; float3 seen; const bool near_ = i < 3 && PictureHit(y + w * 1e-3F * c.halfW, w, 40.0F / gCrystal.y, 10, t, seen); G += P * (1 - R) * (near_ ? seen : GemSky(w, blur)); }
            P *= R; if (max(P.x, max(P.y, P.z)) < .004F) break; b = reflect(b, bn); y -= bn * (2e-5F * c.halfW);
        }
        G += P * lit * .8F; if (two) G *= .5F; if (apart) through[k] += G[k]; else through += G;
    }
    return L + T * through;
}
float4 ShadeGem(uint first, Prim c, Material m, float3 x, float3 d, float3 n, float3 dx, float3 dy, float3 eye, bool cubes) {
    const float ior = m.zoneA.w; float blur = m.surface.x; gBack = -d; bool broken = false;
    [loop] for (int f_ = 0; f_ < int(m.seamFrom.w + .5F); ++f_) { const float4 q = planes[c.planeStart + f_]; if (q.w - dot(q.xyz, x - c.center) < 2e-3F * c.halfW) { broken = true; blur = .03F; } } // broken faces are glassy waves, whatever the wheels did elsewhere
    if (!cubes && blur > .02F) { const float3 l = ToLocal(c, x) / c.halfW; n = normalize(n + .26F * float3(Noise(l * 2.3F, 31u), Noise(l * 2.3F + 4, 32u), Noise(l * 2.3F + 9, 33u)) + .07F * float3(Noise(l * 9.0F, 34u), Noise(l * 9.0F + 4, 35u), Noise(l * 9.0F + 9, 36u))); if (dot(n, d) > -.02F) n = normalize(n - d * (dot(n, d) + .02F)); } // broken, not polished: glassy waves
    float3 sum = 0; const int rays = cubes ? 1 : m.gem.x > 9 ? 6 : 2; // facets are smaller than pixels, so several rays each
    [loop] for (int i = 0; i < rays + gMore; ++i) {
        const float2 j = frac(float2(.7548777F, .5698403F) * float(i + 1)) - .5F; const float3 e = normalize(x + dx * j.x + dy * j.y - eye); Hit h = (Hit)0; h.t = 1e30F; h.prim = kNoPrim; HitPrim(first, eye, e, h);
        float3 at = x, f = n, w = d; if (h.prim != kNoPrim) { at = eye + e * h.t; f = blur > .02F ? n : ReliefNormal(m, first, at, h.n); w = e; } if (dot(f, w) > -.005F) f = normalize(f - w * (dot(f, w) + .005F));
        if (m.seamFrom.w < -.5F) { at = x + dx * j.x + dy * j.y; f = dot(n, d) < -.02F ? n : normalize(n - d * (dot(n, d) + .02F)); w = d; } // a free shape inside its block
        if (cubes) { at = PushInside(first, x); f = dot(n, d) < -.02F ? n : normalize(n - d * (dot(n, d) + .02F)); w = d; }
        // The only call: drivers copy the whole of it to every place it is called from, and need as much longer
        const float3 one = GemRay(first, c, m, at, w, f, ior, blur); if (cubes) return float4(max(one, 0), 1);
        sum += one / (1 + .08F * max(one.x, max(one.y, one.z))); // one glint must not drown the pixel
    }
    sum /= float(rays);
    const float frost = broken ? 0 : FaceFrost(c, m, x); if (frost > .001F) { // ground, not polished: tiny scratches spread the light, colours look as through milk
        const float3 l = ToLocal(c, x) / c.halfW; const float grain = .85F + .30F * Noise(l * 60.0F, 35u); const float3 dust = lerp(.16F.xxx, m.base2.xyz, .55F); sum = lerp(sum, Lit(n) * dust * (.55F * grain) + sum * .60F, saturate(1.1F * frost));
    }
    return float4(max(sum, 0) / max(1 - .08F * max(sum.x, max(sum.y, sum.z)), .08F) + m.emit.xyz, 1);
}
#endif
