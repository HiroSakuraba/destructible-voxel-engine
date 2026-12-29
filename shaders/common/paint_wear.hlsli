#ifndef DVE_PAINT_WEAR_HLSLI
#define DVE_PAINT_WEAR_HLSLI
// Scratches in a polished surface, flakes under a clear coat, and wax on it.
// This file is read by the shader compiler and, through src/render/paint_wear.cpp, by the C++ compiler: one text, one
// result. So: no swizzles, no HLSL-only words.
//
// A scratch is a groove. It mirrors a lamp for everyone who stands square to it: it flashes where it lies crosswise to
// the half vector, however far that is from the highlight. That is why a car shows rings round the sun. Every scratch
// belongs to one of 36 directions; a pixel looks only at the few directions that can flash there, and in each of them at
// the one scratch that may cross it. Nothing is stored, and a scratch stays sharp at any distance.

struct PaintWear {
    float amount, spacing, length, width;        // how many 0..1, metres between neighbours of one direction, metres, metres
    float direction, spread, second, secondTurn; // radians; 0 all one way .. 1 every way; share of a second way and its angle
    float curve, wander, patches, patchSize;     // bend 0..1; how far the way drifts from place to place; 0 even .. 1 in patches of so many metres
    float haze, deep, rainbow, seed;             // dull bloom of marks too fine to see; single deep scratches; colours; number
    float flakes, flakeSize, flakeTilt, flakeHue; // how many 0..1, metres, how far they lean, how coloured
    float wax, streaks, coatRoughness, layered;  // fills fine scratches; traces of the cloth; smoothness of the coat; 1: a coat over paint
    float pits, pitSize, runs, prints;           // chips and dents 0..1, metres, how much they run in lines; fingerprints 0..1
    float scrapes, gouges, tarnish, grain;       // broad scrapes; white gouges; clouds of tarnish; brushed grain
    float lines, whiten, leather, leatherSize;   // long marks seen from everywhere; how pale plastic and paint break; leathery grain, metres
};

#define DVE_WEAR_WAYS 36

uint WearHash(uint x) {
    x ^= x >> 16u; x *= 0x7feb352du; x ^= x >> 15u; x *= 0x846ca68bu; x ^= x >> 16u;
    return x;
}
uint WearCell(int x, int y, uint more) { return WearHash(uint(x) * 0x8da6b343u ^ uint(y) * 0xd8163841u ^ more * 0xcb1ab31fu); }
float WearUnit(uint h) { return float(h >> 8u) / 16777216.0F; }
float WearCorner(uint h) { h ^= h >> 15u; h *= 0x846ca68bu; return WearUnit(h ^ (h >> 16u)); } // for noise only: short, since it is everywhere
float WearSoft(float low, float high, float x) {
    const float t = saturate((x - low) / (high - low));
    return t * t * (3.0F - 2.0F * t);
}
float WearNoise(float2 p, uint seed) {
    const float ix = floor(p.x), iy = floor(p.y);
    const float fx = WearSoft(0.0F, 1.0F, p.x - ix), fy = WearSoft(0.0F, 1.0F, p.y - iy);
    const uint x = uint(int(ix)) * 0x8da6b343u, y = (uint(int(iy)) * 0xd8163841u) ^ (seed * 0xcb1ab31fu), y1 = (uint(int(iy) + 1) * 0xd8163841u) ^ (seed * 0xcb1ab31fu);
    const float a = lerp(WearCorner(x ^ y), WearCorner((x + 0x8da6b343u) ^ y), fx), b = lerp(WearCorner(x ^ y1), WearCorner((x + 0x8da6b343u) ^ y1), fx);
    return lerp(a, b, fy);
}
float WearClouds(float2 p, uint seed) {
    float sum = 0.0F, share = 0.56F, x = p.x, y = p.y;
    DVE_WEAR_LOOP for (int i = 0; i < 3; ++i) { // loops, because drivers translate one call faster than three
        sum += share * WearNoise(float2(x, y), seed + uint(i));
        const float next = 1.72F * x + 1.50F * y + 7.1F; y = 1.72F * y - 1.50F * x + 3.7F; x = next; share *= 0.52F;
    }
    return sum;
}
// Light that comes off the two edges of a groove meets itself: each colour has its own place
float3 WearFringe(float path) { // path: difference of the ways, in micrometres
    const float fade = exp(-0.10F * path * path);
    return float3(1.0F + fade * cos(6.2831853F * path / 0.640F), 1.0F + fade * cos(6.2831853F * path / 0.535F), 1.0F + fade * cos(6.2831853F * path / 0.450F));
}

// How many of the scratches of one direction are there, 0..1
float WearShare(PaintWear w, float way, float turned) {
    const float narrow = 0.034F + 0.235F * w.spread;
    float off = way - (w.direction + turned);
    off -= 3.14159265F * floor(off / 3.14159265F + 0.5F);
    float other = off - w.secondTurn;
    other -= 3.14159265F * floor(other / 3.14159265F + 0.5F);
    const float along = exp(-0.5F * off * off / (narrow * narrow)) + w.second * exp(-0.5F * other * other / (narrow * narrow));
    const float every = saturate(w.spread); // rings behind the bar, and at last only rings
    return lerp(along, 1.0F, every * every * sqrt(every));
}

// One size of scratches. `lean` is the half vector's slope over the surface, `blur` the pixel's size, both in the plane of p.
float3 WearStrokes(PaintWear w, float2 p, float2 lean, float blur, float many, float spacing, float length, float width, float turned, uint seed, float strong) {
    float3 sum = float3(0.0F, 0.0F, 0.0F);
    if (many <= 0.0F) return sum;
    const float along = 0.022F, sector = 3.14159265F / float(DVE_WEAR_WAYS); // how smooth a groove is along its way
    const float slope = sqrt(lean.x * lean.x + lean.y * lean.y);
    const float lit = atan2(lean.y, lean.x) + 1.57079633F;
    const float window = min(asin(min(1.0F, 2.6F * along / max(slope, 1.0e-4F))) + 0.5F * sector, 5.0F * sector);
    const int first = int(floor((lit - window) / sector)), last = int(floor((lit + window) / sector));
    const float even = WearSoft(0.30F, 1.0F, blur / spacing); // too small to see one by one
    DVE_WEAR_LOOP for (int k = first; k <= last; ++k) {
        const int id = ((k % DVE_WEAR_WAYS) + DVE_WEAR_WAYS) % DVE_WEAR_WAYS;
        const float way = (float(id) + 0.5F) * sector;
        const float share = saturate(many * WearShare(w, way, turned));
        if (share <= 0.002F) continue;
        const float cs = cos(way), sn = sin(way);
        const float a = p.x * cs + p.y * sn, c = p.y * cs - p.x * sn;
        const float edge = 1.0F - WearSoft(window - sector, window + 0.5F * sector, abs((float(k) + 0.5F) * sector - lit));
        float shine = 0.0F, path = 0.0F;
        if (even < 1.0F) {
            const float row = floor(c / spacing);
            const uint rowHash = WearCell(int(row), id, seed);
            const float place = a / length + WearUnit(rowHash);
            const float col = floor(place);
            const uint h = WearCell(int(row), int(col), WearHash(rowHash ^ seed));
            if (WearUnit(h) < share) {
                const uint h1 = WearHash(h + 1u), h2 = WearHash(h + 2u), h3 = WearHash(h + 3u), h4 = WearHash(h + 4u), h5 = WearHash(h + 5u);
                const float reachOf = length * (0.14F + 0.34F * WearUnit(h1));
                const float s = (place - col - 0.5F) * length;                         // metres from its middle
                const float reach = abs(s) / reachOf;
                if (reach < 1.0F) {
                    const float tilt = (WearUnit(h2) - 0.5F) * min(sector, 0.5F * spacing / reachOf);
                    const float bend = (WearUnit(h3) - 0.35F) * w.curve * min(9.0F, 0.7F * spacing / (reachOf * reachOf));
                    const float at = spacing * (0.22F + 0.56F * WearUnit(h4));
                    const float d = c - row * spacing - at - tilt * s - 0.5F * bend * s * s;
                    const float turn = way + tilt + bend * s;                          // the way it runs right here
                    const float onX = cos(turn), onY = sin(turn);
                    const float ht = lean.x * onX + lean.y * onY, hb = lean.y * onX - lean.x * onY;
                    const float own = WearUnit(h5), broad = width * (0.6F + 0.9F * own * own);
                    const float wide2 = broad * broad + blur * blur;
                    const float groove = 1.0F / (1.0F + hb * hb * 9.0F);
                    shine = broad / sqrt(wide2) * exp(-0.5F * d * d / wide2) * exp(-0.5F * ht * ht / (along * along)) * groove * groove *
                            saturate(4.0F * (1.0F - reach)) * (0.10F + 6.0F * own * own * own * own * own) * (0.25F + 1.5F * WearSoft(0.2F, 0.9F, WearNoise(float2(s / length * 13.0F, WearUnit(h1) * 91.0F), seed + 5u)));
                    path = hb * (0.9F + 3.4F * WearUnit(h2 ^ h3)) * (1.0F + 0.22F * s / reachOf);
                }
            }
        }
        const float ht = slope * sin(lit - way), hb = slope * cos(lit - way), groove = 1.0F / (1.0F + hb * hb * 9.0F);
        const float mean = share * 0.40F * 2.5066F * width * 0.9F / spacing * groove * groove * exp(-0.5F * ht * ht / (along * along + 0.02F * sector));
        const float vivid = w.rainbow * (1.0F - even);
        const float light = edge * strong * lerp(shine, mean, even);
        const float3 colours = WearFringe(path);
        sum.x += light * lerp(1.0F, colours.x, vivid); sum.y += light * lerp(1.0F, colours.y, vivid); sum.z += light * lerp(1.0F, colours.z, vivid);
    }
    return sum * (1.0F / (6.2831853F * along * 0.48F)); // density of the half vectors that a groove serves
}

// The lines a belt or a brush leaves, around 1
float WearBrushed(float2 p, float way, uint seed) {
    const float cs = cos(way), sn = sin(way), a = p.x * cs + p.y * sn, c = p.y * cs - p.x * sn;
    float sum = 0.0F;
    DVE_WEAR_LOOP for (int i = 0; i < 3; ++i) sum += (i == 0 ? 0.5F : i == 1 ? 0.33F : 0.17F) * WearNoise(float2(c / (i == 0 ? 0.00026F : i == 1 ? 0.0007F : 0.0031F), a / (i == 0 ? 0.013F : i == 1 ? 0.034F : 0.09F)), seed + 91u + uint(i));
    return max(0.0F, 1.0F + 2.6F * (sum - 0.5F));
}

// Which marks are where: patches, and the way the cloth went
float WearPatch(PaintWear w, float2 p, uint seed) {
    const float cs = cos(w.direction), sn = sin(w.direction), size = max(w.patchSize, 1.0e-4F), drawn = lerp(0.45F, 1.0F, w.spread);
    const float n = WearClouds(float2((p.x * cs + p.y * sn) * drawn, p.y * cs - p.x * sn) * (1.0F / size), seed + 40u) + 0.10F * (WearNoise(p * (9.0F / size), seed + 44u) - 0.5F);
    // Their borders are single strokes that reach out farther or less far
    const float strokes = 0.30F * (WearNoise(float2((p.x * cs + p.y * sn) * (1.6F / size), (p.y * cs - p.x * sn) * (14.0F / size)), seed + 46u) - 0.5F);
    return lerp(1.0F, 2.2F * WearSoft(0.26F, 0.80F, n + strokes) * WearSoft(0.22F, 0.62F, n), saturate(w.patches));
}

// Light that scratches send from a lamp to the eye, as a density of half vectors (no Fresnel, no cosine)
float3 WearScratches(PaintWear w, float2 p, float2 lean, float blur) {
    const uint seed = uint(w.seed) * 131u + 17u;
    const float filled = saturate(w.wax), patch = WearPatch(w, p, seed);
    const float turned = w.wander * 3.0F * (WearNoise(p * (0.55F / max(w.patchSize, 1.0e-4F)), seed + 60u) - 0.5F);
    const float fine = w.amount * (1.0F - 0.72F * filled);
    float3 sum = float3(0.0F, 0.0F, 0.0F);
    DVE_WEAR_LOOP for (int size = 0; size < 3; ++size) { // the usual ones, short ones between them, single deep ones
        const float many = size == 0 ? fine * patch : size == 1 ? 1.2F * fine * patch * patch : 0.45F * w.deep * (1.0F - 0.25F * filled);
        const float spacing = size == 0 ? w.spacing : size == 1 ? 0.47F * w.spacing : 0.0088F, length = size == 0 ? w.length : size == 1 ? 0.42F * w.length : max(3.2F * w.length, 0.035F), width = size == 0 ? w.width : size == 1 ? 0.8F * w.width : max(2.6F * w.width, 0.00008F);
        const float2 at = float2(p.x + (size == 1 ? 0.0131F : 0.0F), p.y + (size == 1 ? 0.0077F : 0.0F));
        sum = sum + WearStrokes(w, at, lean, blur, many, spacing, length, width, size == 2 ? 1.7F * turned : turned, seed + (size == 0 ? 0u : size == 1 ? 5u : 9u), size == 0 ? 1.0F : size == 1 ? 0.55F : 1.9F);
    }
    // Marks too fine to see spread the light in a veil; where they lie one way the veil is a bar across it
    const float veil = 0.55F * w.grain + w.haze * lerp(1.0F, patch, 0.8F) * (1.0F - 0.8F * filled) + 0.22F * w.streaks * filled * WearSoft(0.35F, 0.8F, WearNoise(float2(p.x * cos(w.direction) + p.y * sin(w.direction), 9.0F * (p.y * cos(w.direction) - p.x * sin(w.direction))) * (1.0F / max(w.patchSize, 1.0e-4F)), seed + 80u));
    if (veil > 0.0F) {
        const float cs = cos(w.direction + turned), sn = sin(w.direction + turned);
        const float ht = lean.x * cs + lean.y * sn, hb = lean.y * cs - lean.x * sn;
        const float thin = lerp(0.036F, 0.24F, w.spread), wide = lerp(0.42F, 0.24F, w.spread), q = ht * ht / (thin * thin) + hb * hb / (wide * wide);
        const float across = p.y * cs - p.x * sn, down = p.x * cs + p.y * sn;
        const float speck = 0.55F + 0.9F * WearNoise(p * (0.6F / max(w.spacing, 1.0e-5F)), seed + 90u);
        const float brushed = WearBrushed(p, w.direction + turned, seed);
        const float grain = lerp(speck, lerp(brushed, 1.0F, WearSoft(0.9F, 3.0F, blur / 0.0004F)), saturate(w.grain));
        const float dull = 0.030F * veil * grain / (3.14159265F * thin * wide * (1.0F + q) * (1.0F + q));
        sum = sum + float3(dull, dull, dull);
    }
    return sum;
}

// Flakes of metal in the paint: each a small mirror with a lean of its own. The coat over them bends the light, so
// they seem to lie flatter than they do.
float3 WearFlakes(PaintWear w, float2 p, float2 lean, float blur) {
    float3 sum = float3(0.0F, 0.0F, 0.0F);
    if (w.flakes <= 0.0F) return sum;
    const uint seed = uint(w.seed) * 97u + 5u;
    const float bent = w.layered > 0.5F ? 0.667F : 1.0F, sharp = 0.045F;
    const float2 h = lean * bent;
    DVE_WEAR_LOOP for (int layer = 0; layer < 3; ++layer) {
        const float size = w.flakeSize * (layer == 0 ? 1.0F : layer == 1 ? 1.6F : 2.7F);
        const float turn = 0.7F * float(layer) + 0.3F;
        const float2 q = float2(p.x * cos(turn) + p.y * sin(turn), p.y * cos(turn) - p.x * sin(turn)) * (1.0F / size);
        const float even = WearSoft(0.35F, 1.3F, blur / size);
        float spark = 0.0F;
        float3 tint = float3(1.0F, 1.0F, 1.0F);
        if (even < 1.0F) {
            const float ix = floor(q.x), iy = floor(q.y);
            const uint h0 = WearCell(int(ix), int(iy), seed + uint(layer));
            if (WearUnit(h0) < w.flakes) {
                const uint h1 = WearHash(h0 + 1u), h2 = WearHash(h0 + 2u), h3 = WearHash(h0 + 3u), h4 = WearHash(h0 + 4u);
                const float r = w.flakeTilt * sqrt(-2.0F * log(max(WearUnit(h1), 1.0e-5F))), way = 6.2831853F * WearUnit(h2);
                const float dx = h.x - r * cos(way), dy = h.y - r * sin(way);
                const float ox = q.x - ix - 0.32F - 0.36F * WearUnit(h3), oy = q.y - iy - 0.32F - 0.36F * WearUnit(h4);
                const float soft = blur / size, disk = 0.24F * 0.24F;
                const float cover = disk / (disk + soft * soft) * exp(-0.5F * (ox * ox + oy * oy) / (0.45F * disk + soft * soft));
                spark = cover * exp(-0.5F * (dx * dx + dy * dy) / (sharp * sharp)) / (6.2831853F * sharp * sharp);
                const float hue = WearUnit(WearHash(h0 + 5u)), pure = w.flakeHue * WearUnit(WearHash(h0 + 6u));
                tint = float3(lerp(1.0F, 1.0F + cos(6.2831853F * hue), pure), lerp(1.0F, 1.0F + cos(6.2831853F * (hue - 0.333F)), pure), lerp(1.0F, 1.0F + cos(6.2831853F * (hue - 0.667F)), pure));
            }
        }
        const float all = w.flakeTilt * w.flakeTilt + sharp * sharp;
        const float mean = w.flakes * 0.163F * exp(-0.5F * (h.x * h.x + h.y * h.y) / all) / (6.2831853F * all);
        const float part = layer == 0 ? 0.50F : layer == 1 ? 0.32F : 0.18F;
        sum.x += part * lerp(spark * tint.x, mean, even); sum.y += part * lerp(spark * tint.y, mean, even); sum.z += part * lerp(spark * tint.z, mean, even);
    }
    return sum;
}

// What wear does to the surface under any light: broken white, dull, dark
struct WearSkin { float white, dull, dark, grease, leanX, leanY; };

// Chips and dents, alone or in lines that run one way
float WearPits(PaintWear w, float2 p, float blur, uint seed) {
    const float cs = cos(w.direction), sn = sin(w.direction), size = max(w.pitSize, 1.0e-5F);
    const float a = p.x * cs + p.y * sn, c = p.y * cs - p.x * sn;
    float there = (1.0F - 0.75F * w.runs) * w.pits * w.pits * 0.55F * lerp(1.0F, 2.0F * WearSoft(0.45F, 0.6F, WearClouds(p * (1.0F / max(w.patchSize, 1.0e-4F)), seed + 7u)), saturate(w.patches));
    if (w.runs > 0.0F) {
        const float wide = 9.0F * size, length = 70.0F * size, row = floor(c / wide);
        const float place = a / length + WearUnit(WearCell(int(row), 3, seed)), col = floor(place);
        const uint h = WearCell(int(row), int(col), seed + 11u);
        if (WearUnit(h) < w.pits * w.runs) {
            const float s = 2.0F * abs(place - col - 0.5F) / (0.35F + 0.6F * WearUnit(WearHash(h + 1u))), d = abs(c / wide - row - 0.5F - 0.30F * (WearUnit(WearHash(h + 2u)) - 0.5F) - 0.22F * (WearNoise(float2(a / (9.0F * size), row), seed) - 0.5F));
            there = there + 0.9F * WearSoft(1.0F, 0.6F, s) * WearSoft(0.26F, 0.06F, d) * (0.35F + 0.65F * WearSoft(0.25F, 0.6F, WearNoise(float2(a / (5.0F * size), row + 9.0F), seed + 3u)));
        }
    }
    const float even = WearSoft(0.4F, 1.4F, blur / size);
    float all = 0.0F;
    if (even < 1.0F) DVE_WEAR_LOOP for (int k = 0; k < 2; ++k) {
        const float grid = size * (k == 0 ? 1.9F : 3.7F), qx = p.x / grid + 0.37F * float(k), qy = p.y / grid + 0.71F * float(k), ix = floor(qx), iy = floor(qy);
        const uint h = WearCell(int(ix), int(iy), seed + 21u + uint(k));
        if (WearUnit(h) < there) {
            const float grown = WearUnit(WearHash(h + 1u)), r = (0.10F + 0.36F * grown * grown) * (k == 0 ? 1.0F : 0.75F), ox = qx - ix - 0.5F - 0.16F * (WearUnit(WearHash(h + 2u)) - 0.5F), oy = qy - iy - 0.5F - 0.16F * (WearUnit(WearHash(h + 3u)) - 0.5F);
            const float d = sqrt(ox * ox + oy * oy) + 0.34F * (WearNoise(float2(qx * 5.0F, qy * 5.0F), seed + 25u) - 0.5F), soft = blur / grid;
            all = max(all, WearSoft(r + 0.05F + soft, r - 0.05F - soft, d));
        }
    }
    return lerp(all, 0.30F * there, even);
}

// The ridges of fingers, in grease
float WearPrints(PaintWear w, float2 p, float blur, uint seed) {
    const float room = 0.036F, ix = floor(p.x / room), iy = floor(p.y / room);
    const uint h = WearCell(int(ix), int(iy), seed + 31u);
    if (WearUnit(h) >= w.prints) return 0.0F;
    const float turn = 6.2831853F * WearUnit(WearHash(h + 1u)), cs = cos(turn), sn = sin(turn);
    const float ox = p.x - (ix + 0.34F + 0.32F * WearUnit(WearHash(h + 2u))) * room, oy = p.y - (iy + 0.34F + 0.32F * WearUnit(WearHash(h + 3u))) * room, x = ox * cs + oy * sn, y = oy * cs - ox * sn;
    const float edge = sqrt(x * x / (0.0080F * 0.0080F) + y * y / (0.0112F * 0.0112F)) + 0.35F * (WearClouds(p * 260.0F, seed + 33u) - 0.5F);
    if (edge >= 1.0F) return 0.0F;
    const float up = y + 0.0022F, loop = sqrt(x * x * (up > 0.0F ? 1.35F : 0.55F) + up * up * (up > 0.0F ? 0.8F : 0.30F));
    const float ridge = 0.5F + 0.5F * cos(6.2831853F * (loop / 0.00046F + 2.6F * WearNoise(p * 190.0F, seed + 35u)));
    const float broken = WearSoft(0.22F, 0.52F, WearNoise(p * 2600.0F, seed + 36u)) * WearSoft(0.25F, 0.6F, WearClouds(p * 330.0F, seed + 37u));
    return WearSoft(1.0F, 0.7F, edge) * broken * lerp(WearSoft(0.35F, 0.75F, ridge), 0.5F, WearSoft(0.00010F, 0.00030F, blur));
}

// Marks seen from everywhere. x: broad scrapes, many fine lines side by side with ragged ends; y: gouges; z: long thin lines
float3 WearScrapes(PaintWear w, float2 p, float blur, uint seed) {
    float3 o = float3(0.0F, 0.0F, 0.0F);
    DVE_WEAR_LOOP for (int k = 0; k < 10; ++k) {
        const int kind = k < 3 ? 0 : k == 3 ? 1 : 2;
        const float many = kind == 0 ? w.scrapes : kind == 1 ? w.gouges : w.lines;
        if (many <= 0.0F) continue;
        const uint own = seed + 51u + 7u * uint(k);
        const float turn = kind == 2 ? (0.12F + 1.45F * w.spread) : (0.04F + 0.9F * w.spread);
        const float way = w.direction + (kind == 1 ? 0.12F : 0.0F) + (kind == 2 && k > 7 ? w.secondTurn * w.second : 0.0F) + turn * (WearUnit(WearHash(own)) - 0.5F) * 2.0F, cs = cos(way), sn = sin(way);
        const float wide = kind == 0 ? 0.034F : kind == 1 ? 0.060F : 0.0125F + 0.004F * float(k - 4), length = kind == 0 ? 0.17F : kind == 1 ? 0.13F : 0.11F + 0.03F * float(k - 4);
        const float a = p.x * cs + p.y * sn, swing = kind == 2 ? 0.5F * w.curve * wide : 0.004F;
        const float c = p.y * cs - p.x * sn + swing * (WearNoise(float2(a / 0.07F, 0.5F), own) - 0.5F), row = floor(c / wide);
        const float place = a / length + WearUnit(WearCell(int(row), 5, own)), col = floor(place);
        const uint h = WearCell(int(row), int(col), own + 1u);
        if (WearUnit(h) >= many) continue;
        const float off = c / wide - row - 0.30F - 0.40F * WearUnit(WearHash(h + 2u)), grown = WearUnit(WearHash(h + 3u));
        const float s = 2.0F * abs(place - col - 0.5F) / (0.40F + 0.55F * WearUnit(WearHash(h + 1u)));
        if (kind == 0) {
            const float band = 0.07F + 0.22F * grown * grown, inside = WearSoft(1.0F, 0.75F, abs(off) / band);
            const float torn = WearNoise(float2(c / 0.00055F, row), own + 5u), ends = WearSoft(1.0F, 0.90F, s * (0.75F + 1.6F * torn * torn));
            const float lines = saturate(WearSoft(0.36F, 0.60F, WearNoise(float2(c / 0.00032F, a / 0.024F), own + 3u)) * 0.75F + 0.6F * WearSoft(0.42F, 0.72F, WearNoise(float2(c / 0.0011F, a / 0.05F), own + 4u)));
            const float chewed = 0.45F + 0.55F * WearSoft(0.25F, 0.55F, WearNoise(float2(c / 0.0005F, a / 0.0018F), own + 6u));
            o.x = max(o.x, ends * inside * lerp(lines * chewed, 0.42F, WearSoft(0.0004F, 0.0012F, blur)));
        } else {
            const float taper = WearSoft(1.0F, 0.35F, s), rough = 0.6F + 1.1F * WearNoise(float2(a / 0.0016F, row), own + 2u);
            const float body = kind == 1 ? 0.00050F * rough * (0.2F + 0.8F * taper) : (0.00004F + 0.00010F * grown * grown) * rough, d = abs(off) * wide;
            const float soft = 0.4F * body + 0.7F * blur, mark = WearSoft(body + soft, body - soft, d) * min(1.0F, 2.0F * body / max(blur, 1.0e-6F)) * WearSoft(1.0F, 0.85F, s);
            if (kind == 1) o.y = max(o.y, mark * (0.65F + 0.35F * WearSoft(0.2F, 0.5F, WearNoise(float2(a / 0.0007F, d / 0.0002F), own + 8u))));
            else o.z = max(o.z, mark * (0.25F + 0.75F * grown) * (0.35F + 0.65F * WearSoft(0.2F, 0.6F, WearNoise(float2(a / 0.012F, row), own + 9u))));
        }
    }
    return o;
}

// The leathery grain of plastic trim: how much the surface leans
float2 WearLeather(PaintWear w, float2 p, float blur, uint seed) {
    const float size = max(w.leatherSize, 1.0e-5F), e = 0.18F;
    const float2 q = p * (1.0F / size), t = float2(q.x + 0.9F * WearNoise(q * 0.6F, seed + 101u), q.y + 0.9F * WearNoise(q * 0.6F, seed + 102u));
    const float here = abs(WearNoise(t, seed + 103u) - 0.5F), x = abs(WearNoise(t + float2(e, 0.0F), seed + 103u) - 0.5F), y = abs(WearNoise(t + float2(0.0F, e), seed + 103u) - 0.5F);
    const float much = w.leather * (1.0F - WearSoft(0.35F, 1.2F, blur / size)) / e;
    return float2((here - x) * much, (here - y) * much);
}

WearSkin WearOf(PaintWear w, float2 p, float blur) {
    WearSkin o;
    const uint seed = uint(w.seed) * 131u + 17u;
    float3 torn = float3(0.0F, 0.0F, 0.0F);
    if (w.scrapes + w.gouges + w.lines > 0.0F) torn = WearScrapes(w, p, blur, seed);
    torn.z = torn.z * lerp(1.0F, saturate(WearPatch(w, p, seed)), 0.7F);
    const float chips = w.pits > 0.0F ? WearPits(w, p, blur, seed) : 0.0F;
    o.white = saturate(max(max(torn.y, chips), w.whiten * max(torn.x, 0.6F * torn.z)));
    o.grease = w.prints > 0.0F ? WearPrints(w, p, blur, seed) : 0.0F;
    o.dark = 0.0F;
    if (w.tarnish > 0.0F) { // drawn out along the grain, and mottled inside
        const float cs = cos(w.direction), sn = sin(w.direction), size = max(w.patchSize, 1.0e-4F), a = (p.x * cs + p.y * sn) * lerp(1.0F, 0.22F, saturate(w.grain)), c = p.y * cs - p.x * sn;
        const float wide = WearClouds(float2(a, c) * (0.8F / size), seed + 70u), streaks = WearNoise(float2(a * 3.0F, c * 16.0F) * (1.0F / size), seed + 76u);
        o.dark = saturate(w.tarnish * (1.15F * WearSoft(0.25F, 0.85F, wide + 0.34F * (streaks - 0.5F)) + 0.35F * WearClouds(p * 700.0F, seed + 73u) - 0.06F)) * (1.0F - 0.6F * torn.x);
    }
    if (w.grain > 0.0F) o.dark = saturate(o.dark + 0.40F * w.grain * (1.0F - WearBrushed(p, w.direction, seed)) * (1.0F - WearSoft(0.9F, 3.0F, blur / 0.0004F)));
    o.dull = saturate(max(0.55F * torn.x, 0.9F * torn.z) + 0.35F * o.grease + 0.30F * o.dark + 0.20F * w.grain + 0.12F * w.haze * (1.0F - 0.8F * saturate(w.wax)));
    const float2 leather = w.leather > 0.0F ? WearLeather(w, p, blur, seed) : float2(0.0F, 0.0F);
    o.leanX = leather.x * (1.0F - 0.8F * o.white); o.leanY = leather.y * (1.0F - 0.8F * o.white);
    return o;
}

// ---- Together with the material under it: the renderers call only what follows ----

// The surface as the light finds it
struct WornSurface { float3 base; float metallic, roughness, coat, coatRoughness; };
WornSurface WearSurface(PaintWear w, WearSkin skin, float3 base, float metallic, float roughness, float coat, float coatRoughness) {
    WornSurface o;
    const bool layered = w.layered > 0.5F;
    const float dim = 1.0F - 0.72F * skin.dark, white = skin.white;
    const float3 bare = layered ? float3(0.62F, 0.61F, 0.60F) : float3(0.8F * base.x + 0.2F, 0.8F * base.y + 0.2F, 0.8F * base.z + 0.2F);
    o.base = float3(lerp(base.x * dim, bare.x, white), lerp(base.y * dim, bare.y, white), lerp(base.z * dim, bare.z, white));
    o.metallic = metallic * (1.0F - white);
    o.roughness = lerp(layered ? roughness : min(1.0F, roughness + 0.6F * skin.dull), 0.85F, white);
    o.coat = coat * (1.0F - white);
    o.coatRoughness = min(1.0F, coatRoughness * (1.0F - 0.35F * saturate(w.wax)) + 0.6F * skin.dull);
    return o;
}
// How much is left of the round highlight of the material: under a brushed grain a bar takes its place
float WearKeeps(PaintWear w) { return w.layered > 0.5F ? 1.0F : 1.0F - 0.92F * saturate(w.grain); }
// What scratches, flakes and grease add for one lamp, as a share of its light; the cosine is in it. nv, nl, vh: cosines.
float3 WearLight(PaintWear w, WearSkin skin, float2 p, float2 lean, float blur, float3 base, float metallic, float coat, float nv, float nl, float vh) {
    const float all = 0.25F * nl / max(nv * nl, 0.05F);
    const float3 scratches = WearScratches(w, p, lean, blur);
    float3 sum;
    if (w.layered > 0.5F) {
        const float miss = 1.0F - vh, five = miss * miss * miss * miss * miss, mirror = (0.04F + 0.96F * five) * all * coat;
        const float3 flakes = WearFlakes(w, p, lean, blur);
        const float plain = 0.03F * (1.0F - metallic) + 0.1F, much = 0.22F * nl;
        sum = float3(scratches.x * mirror + (base.x * metallic + plain) * flakes.x * much, scratches.y * mirror + (base.y * metallic + plain) * flakes.y * much, scratches.z * mirror + (base.z * metallic + plain) * flakes.z * much);
    } else {
        const float mirror = 0.28F * all;
        sum = float3((base.x + 0.06F) * scratches.x * mirror, (base.y + 0.06F) * scratches.y * mirror, (base.z + 0.06F) * scratches.z * mirror);
    }
    const float grease = skin.grease * 0.030F * nl * exp(-9.0F * (lean.x * lean.x + lean.y * lean.y));
    return float3(sum.x + grease, sum.y + grease, sum.z + grease) * (1.0F - skin.white);
}
// Marks are laid out in the plane the surface faces most: 0 x, 1 y, 2 z. Between two planes chance (0..1) decides, so no edge shows.
int WearFacing(float3 n, float chance) {
    float x = n.x * n.x, y = n.y * n.y, z = n.z * n.z;
    x = x * x; y = y * y; z = z * z; x = x * x; y = y * y; z = z * z;
    const float at = chance * (x + y + z);
    return at < x ? 0 : at < x + y ? 1 : 2;
}
#endif
