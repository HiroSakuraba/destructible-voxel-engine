#include "granite.hpp"

namespace dve::vegetation {
namespace {
using Recipe = Granite::Recipe;

std::uint32_t code3(int x, int y, int z, std::uint32_t salt) noexcept { return mix_bits(static_cast<std::uint32_t>(x) * 73856093U ^ static_cast<std::uint32_t>(y) * 19349663U ^ static_cast<std::uint32_t>(z) * 83492791U ^ salt * 2654435761U); }
// Smooth and without a grid that shows: slopes at the corners rather than values. About -0.7 .. 0.7
float wave(Float3 p, std::uint32_t salt) noexcept {
    const int x = floor_int(p.x), y = floor_int(p.y), z = floor_int(p.z); const float fx = p.x - static_cast<float>(x), fy = p.y - static_cast<float>(y), fz = p.z - static_cast<float>(z);
    const auto ease = [](float t) { return t * t * t * (t * (t * 6.0F - 15.0F) + 10.0F); }; const float u = ease(fx), v = ease(fy), w = ease(fz);
    const auto at = [&](int a, int b, int c) { const std::uint32_t h = code3(x + a, y + b, z + c, salt) & 15U; const float dx = fx - static_cast<float>(a), dy = fy - static_cast<float>(b), dz = fz - static_cast<float>(c); const float g = h < 8U ? dx : dy, k = h < 4U ? dy : h == 12U || h == 14U ? dx : dz; return ((h & 1U) != 0U ? -g : g) + ((h & 2U) != 0U ? -k : k); };
    return std::lerp(std::lerp(std::lerp(at(0, 0, 0), at(1, 0, 0), u), std::lerp(at(0, 1, 0), at(1, 1, 0), u), v), std::lerp(std::lerp(at(0, 0, 1), at(1, 0, 1), u), std::lerp(at(0, 1, 1), at(1, 1, 1), u), v), w);
}
float waves(Float3 p, std::uint32_t salt, int n, float keep = 0.5F) noexcept { float s = 0.0F, a = 1.0F; for (int i = 0; i < n; ++i) { s += a * wave(p, salt + static_cast<std::uint32_t>(i) * 7U); p = Float3{p.x * 2.03F + 5.2F, p.y * 2.03F + 1.3F, p.z * 2.03F + 8.1F}; a *= keep; } return s; }

// Space shared out between seeds; how far it is to the wall between the two nearest, and which wall that is
struct Cell { float first{9}, wall{9}; std::uint32_t code{}, pair{}; Float3 off{}; };
Cell cell(Float3 p, std::uint32_t salt, float loose = 0.92F) noexcept {
    const int cx = floor_int(p.x), cy = floor_int(p.y), cz = floor_int(p.z); float a = 81, b = 81; std::uint32_t ca = 0, cb = 0; Float3 oa{}, ob{};
    const auto gap = [](float v, int c, int o) { const float d = o == 0 ? 0.0F : o < 0 ? v - static_cast<float>(c) : static_cast<float>(c) + 1.0F - v; return d * d; }; // to the nearest side of that box
    for (const int dz : {0, -1, 1}) for (const int dy : {0, -1, 1}) for (const int dx : {0, -1, 1}) { if (gap(p.x, cx, dx) + gap(p.y, cy, dy) + gap(p.z, cz, dz) > b) continue; const int i = cx + dx, j = cy + dy, k = cz + dz;
        const std::uint32_t h = code3(i, j, k, salt); const auto part = [&](unsigned s) { return (static_cast<float>(h >> s & 1023U) / 1023.0F - 0.5F) * loose + 0.5F; };
        const Float3 off{p.x - static_cast<float>(i) - part(0U), p.y - static_cast<float>(j) - part(10U), p.z - static_cast<float>(k) - part(20U)}; const float d = dot3(off, off);
        if (d < a) { b = a; cb = ca; ob = oa; a = d; ca = h; oa = off; } else if (d < b) { b = d; cb = h; ob = off; }
    }
    Cell c; c.first = std::sqrt(a); c.wall = (b - a) / (2.0F * std::max(length3(oa - ob), 1.0e-4F)); c.code = ca; c.pair = ca < cb ? ca * 31U + cb : cb * 31U + ca; c.off = oa; return c;
}
// Two even chances added, a of one and 1 - a of the other, made even again
float blend_even(float x, float a) noexcept { const float s = std::min(a, 1.0F - a), l = 1.0F - s; if (s < 1.0e-3F) return x; if (x < s) return x * x / (2.0F * s * l); if (x <= l) return (x - 0.5F * s) / l; return 1.0F - (1.0F - x) * (1.0F - x) / (2.0F * s * l); }

using M = Granite::Mineral;
constexpr std::uint32_t kBlack = 0x17171A;
const Recipe kRecipes[] = {
#include "granite_recipes.inl"
};
} // namespace

std::vector<std::string> granite_names() { std::vector<std::string> n; for (const Recipe& r : kRecipes) n.emplace_back(r.name); return n; }
std::string granite_says(const std::string& name) { for (const Recipe& r : kRecipes) if (name == r.name) return r.says; return {}; }

float Granite::Even::operator()(float v) const noexcept { return 1.0F / (1.0F + std::exp(-1.75F * (v - middle) / std::max(wide, 1.0e-5F))); }

bool Granite::grow(const std::string& name, std::map<std::string, std::string>& s, float metres, float texel, std::uint32_t seed, std::string* error) {
    const auto it = std::find_if(std::begin(kRecipes), std::end(kRecipes), [&](const Recipe& r) { return name == r.name; });
    if (it == std::end(kRecipes)) { std::string known; for (const Recipe& r : kRecipes) known += std::string(known.empty() ? "" : ", ") + r.name; set_error(error, "no granite or quartz is called '" + name + "'; there are " + known); return false; }
    r_ = *it; salt_ = seed * 977U + 13U; for (const char c : name) salt_ = salt_ * 31U + static_cast<std::uint32_t>(c); salt_ &= 0xFFFFFU; texel_ = texel;
    float pattern = std::pow(std::clamp(metres / 3.0F, 0.02F, 40.0F), 0.62F), grain = 1, veins = 1, veinWide = 1, bands = 1, second = -1, third = -1, clump = -1, saturation = 1, light = 1;
    const auto num = [&](const char* k, float& v, float a, float b) { return take_number(s, k, v, a, b, error); }; float times = 1;
    if (!num("pattern_size", times, 0.05F, 20) || !num("grain", grain, 0.2F, 12) || !num("angle", r_.angle, -180, 180) || !num("fold", r_.fold, 0, 3) || !num("swirl", r_.swirl, 0, 3) || !num("crumple", r_.crumple, 0, 3) || !num("band_lines", bands, 0, 4) ||
        !num("second", second, 0, 1) || !num("third", third, 0, 1) || !num("clumps", clump, 0, 1) || !num("vein_amount", veins, 0, 3) || !num("vein_size", veinWide, 0.1F, 8) || !num("crackle", r_.netShare, 0, 1) || !num("splinters", r_.shards, 0, 1) || !num("rust", r_.rusts, 0, 1) ||
        !num("blades", r_.blades, 0, 1) || !num("runes", r_.runes, 0, 1) || !num("needles", r_.needles, 0, 1) || !num("garnets", r_.garnets, 0, 1) || !num("contrast", contrast_, 0, 3) || !num("saturation", saturation, 0, 3) || !num("lightness", light, 0.2F, 3)) return false;
    scale_ = pattern * times; soak_ = r_.soak; main_ = r_.main; second_ = r_.second; third_ = r_.third; if (second >= 0) r_.lay2.share = second; if (third >= 0) r_.lay3.share = third;
    const auto tone = [&](std::uint32_t c) { Float3 v = hex(c); const float g = 0.3F * v.x + 0.6F * v.y + 0.1F * v.z; v = mix({g, g, g}, v, saturation) * light; return Float3{std::max(v.x, 0.0F), std::max(v.y, 0.0F), std::max(v.z, 0.0F)}; };
    if (r_.lay2.share > 0 && second_.m[0].share <= 0) second_ = main_;
    if (r_.lay3.share > 0 && third_.m[0].share <= 0) third_ = second_;
    for (Rock* k : {&main_, &second_, &third_}) { float sum = 0; for (Mineral& m : k->m) { m.tone = tone(m.color); sum += m.share; } for (Mineral& m : k->m) m.share /= std::max(sum, 1.0e-3F); if (clump >= 0) k->clump = clump; k->clump = std::clamp(k->clump, 0.0F, 0.97F); k->lineTone = tone(k->line); k->lines *= bands; k->grain = std::max(k->grain * grain, texel * 1.7F); k->clumps *= scale_; k->spacing = std::max(k->spacing * scale_, texel * 3.0F); }
    for (Lay* l : {&r_.lay2, &r_.lay3}) { l->size *= scale_; l->rimWide *= scale_; l->rim2Wide *= scale_; l->tone = tone(l->rim); l->tone2 = tone(l->rim2); }
    for (Vein& v : r_.vein) { v.wide *= scale_ * veinWide; v.apart *= scale_; v.hazeWide *= scale_; v.share = std::min(1.0F, v.share * veins); if (v.share <= 0) v.form = 0; v.tone = tone(v.color); v.tone2 = tone(v.second); v.hazeTone = tone(v.haze); }
    r_.foldSize *= scale_; r_.netSize *= scale_; r_.shardSize *= std::sqrt(scale_); r_.rustSize *= scale_; r_.bladeSize *= scale_; r_.needleSize *= std::sqrt(scale_); netTone_ = tone(r_.net); shardTone_ = tone(r_.shard); rustTone_ = tone(r_.rust); bladeTone_ = tone(r_.blade); needleTone_ = tone(r_.needle); garnetTone_ = tone(r_.garnet);
    for (const auto& [key, to] : {std::pair{"light_color", 0}, {"dark_color", 1}, {"second_color", 2}, {"vein_color", 3}, {"rust_color", 4}}) if (s.contains(key)) {
        Float3 c; if (!take_color(s, key, c, error)) return false; // the rest of the palette leans the same way
        if (to == 3) { for (Vein& v : r_.vein) v.tone = c; } else if (to == 4) { rustTone_ = c; if (r_.rusts <= 0) r_.rusts = 0.3F; } else { Rock& k = to == 2 ? second_ : main_; std::size_t best = 0; float most = -1; for (std::size_t i = 0; i < 5U; ++i) if (k.m[i].share > 0) { const float l = k.m[i].tone.x + k.m[i].tone.y + k.m[i].tone.z, w = to == 2 ? k.m[i].share : to == 1 ? 10 - l : l; if (w > most) { most = w; best = i; } } const Float3 was = k.m[best].tone; for (Mineral& m : k.m) m.tone = {m.tone.x * std::lerp(1.0F, (c.x + 0.01F) / (was.x + 0.01F), &m == &k.m[best] ? 1.0F : 0.35F), m.tone.y * std::lerp(1.0F, (c.y + 0.01F) / (was.y + 0.01F), &m == &k.m[best] ? 1.0F : 0.35F), m.tone.z * std::lerp(1.0F, (c.z + 0.01F) / (was.z + 0.01F), &m == &k.m[best] ? 1.0F : 0.35F)}; }
    }
    // Layers rise to the right by `angle`, and lean a little out of the face
    Rolls roll{salt_}; const float a = r_.angle * kTurn / 360.0F; run_ = unit3({std::cos(a), std::sin(a), roll(-0.12F, 0.12F)}); bed_ = unit3(cross3(cross3(run_, Float3{-std::sin(a), std::cos(a), roll(0.15F, 0.4F)}), run_)); side_ = cross3(run_, bed_);
    // How each cloud is spread, so that shares are what they say
    const float reach = std::max(0.5F * metres, 0.1F); std::vector<Float3> spots; for (int i = 0; i < 1500; ++i) spots.push_back(flow({roll(-1, 1) * reach, roll(-0.65F, 0.65F) * reach, roll(-0.2F, 0.2F) * reach}));
    const auto measure = [&](const auto& f) { double m = 0, q = 0; for (const Float3& p : spots) { const double v = f(p); m += v; q += v * v; } m /= 1500.0; return Even{static_cast<float>(m), static_cast<float>(std::sqrt(std::max(q / 1500.0 - m * m, 1.0e-10)))}; };
    const Rock* rocks[] = {&main_, &second_, &third_}; for (std::uint32_t i = 0; i < 3U; ++i) clump_[i] = measure([&](Float3 f) { return layer(f, rocks[i]->clumps, rocks[i]->along, salt_ + 100U + i * 20U); });
    lay2_ = measure([&](Float3 f) { return layer(f, r_.lay2.size, r_.lay2.along, salt_ + 200U); }); lay3_ = measure([&](Float3 f) { return layer(f, r_.lay3.size, r_.lay3.along, salt_ + 220U); });
    for (std::uint32_t i = 0; i < 3U; ++i) vein_[i] = measure([&](Float3 f) { return layer(f, r_.vein[i].apart * 1.3F, 1.5F, salt_ + 300U + i * 40U); });
    rust_ = measure([&](Float3 f) { return layer(f, r_.rustSize, 1.6F, salt_ + 420U); }); shard_ = measure([&](Float3 f) { return layer(f, 0.35F * scale_, 1.6F, salt_ + 440U); }); spray_ = measure([&](Float3 f) { return layer(f, 0.4F * scale_, 1.3F, salt_ + 460U); });
    return true;
}

// Where a point lay before the rock was folded: x along the layers, y across them
Float3 Granite::flow(Float3 p) const noexcept {
    const float L = r_.foldSize;
    if (r_.swirl > 0) { const Float3 q = p * (1.0F / (1.6F * L)); const Float3 w{waves(q, salt_ + 3U, 2), waves(q, salt_ + 23U, 2), waves(q, salt_ + 43U, 2)}; const Float3 k = q * 1.7F + w * (1.3F * r_.swirl); p = p + (w + Float3{waves(k, salt_ + 63U, 2), waves(k, salt_ + 73U, 2), waves(k, salt_ + 83U, 2)} * 0.45F) * (0.75F * L * r_.swirl); }
    Float3 f{dot3(p, run_), dot3(p, bed_), dot3(p, side_)};
    if (r_.fold > 0) f.y += r_.fold * L * (0.42F * waves({f.x / L, f.y / (2.2F * L), f.z / L}, salt_ + 5U, 2) + 0.10F * wave({f.x * 4.3F / L, f.y * 1.3F / L, f.z * 4.3F / L}, salt_ + 9U));
    if (r_.crumple > 0) { const float m = 0.22F + 1.5F * std::max(0.0F, wave({f.x / L, f.y * 1.5F / L, f.z / L}, salt_ + 11U)); const float c = L * 0.16F; f.y += r_.crumple * m * c * (0.9F * waves({f.x / c, f.y / (3.0F * c), f.z / c}, salt_ + 13U, 2, 0.35F) + 0.08F * wave({f.x * 5.0F / c, f.y * 2.0F / c, f.z * 5.0F / c}, salt_ + 17U)); }
    return f;
}
float Granite::layer(Float3 f, float size, float along, std::uint32_t salt) const noexcept {
    const Float3 q{f.x / (size * along), f.y / size, f.z / (size * along)}; const float thin = std::sqrt(along); // smaller lobes are rounder
    return wave(q, salt) + 0.52F * wave({q.x * 2.1F * std::sqrt(thin), q.y * 2.1F, q.z * 2.1F * std::sqrt(thin)}, salt + 1U) + 0.27F * wave({q.x * 4.3F * thin, q.y * 4.3F, q.z * 4.3F * thin}, salt + 2U) + 0.15F * wave({q.x * 9.1F * thin, q.y * 9.1F, q.z * 9.1F * thin}, salt + 3U);
}

// Clear quartz: veils and fine cracks lie at every depth, the deeper the dimmer
Float3 Granite::depth(Float3 color, Float3 p, Float3 out, float size) const noexcept {
    float veil = 0, left = 1; for (int i = 0; i < 6; ++i) { const float d = size * (0.05F + 0.055F * static_cast<float>(i * i)); const Float3 q = (p - out * d) * (1.0F / size); const float c = waves({q.x * 0.45F, q.y * 0.8F, q.z * 0.45F}, salt_ + 501U, 3), k = std::abs(wave({q.x * 0.35F + 0.15F * c, q.y * 1.1F, q.z * 0.5F}, salt_ + 511U)); veil += left * (0.42F * soft(0.0F, 0.6F, c) + 0.34F * soft(0.035F, 0.0F, k) * soft(0.05F, 0.35F, wave(q * 0.8F, salt_ + 517U)) + 0.22F * soft(0.30F, 0.5F, wave(q * 3.1F, salt_ + 518U))); left *= 0.70F; }
    const float murk = waves(p * (0.32F / size), salt_ + 521U, 2); return color * (0.62F + 0.60F * soft(-0.45F, 0.45F, murk)) + Float3{0.25F, 0.25F, 0.265F} * (veil * (0.18F + 0.8F * (color.x + color.y + color.z)));
}

Granite::Pick Granite::crystals(const Rock& r, Float3 f, Float3 p, Float3 out, std::uint32_t salt, const Even& even, bool broad) const {
    if (broad) { // what the crystals here add up to
        const float together = even(layer(f, r.clumps, r.along, salt)); Pick k; for (int i = 0; i < 6; ++i) { float left = blend_even((1.0F - r.clump) * (static_cast<float>(i) + 0.5F) / 6.0F + r.clump * together, r.clump); std::size_t at = 0; for (; at < 4U && (left -= r.m[at].share) > 0; ++at) {} while (at > 0U && r.m[at].share <= 0) --at; k.color = k.color + r.m[at].tone * (1.0F / 6.0F); }
        const float n = r.lines > 0 ? soft(0.16F, 0.02F, std::abs(wave({f.x / (r.spacing * 16.0F), f.y / r.spacing, f.z / (r.spacing * 16.0F)}, salt + 31U))) : 0.0F; k.color = mix(k.color, r.lineTone, std::min(0.7F, 0.6F * r.lines * n)); k.rough = 0.3F; return k;
    }
    const float g = r.grain; Pick k; const Float3 raw{f.x / (g * r.stretch), f.y / g, f.z / (g * r.stretch)};
    // Crystals that met while growing have no straight walls
    const Float3 bent = raw + Float3{wave(raw * 1.1F, salt + 1U), wave(raw * 1.1F, salt + 2U), wave(raw * 1.1F, salt + 3U)} * 0.52F + Float3{wave(raw * 3.1F, salt + 4U), wave(raw * 3.1F, salt + 5U), wave(raw * 3.1F, salt + 8U)} * 0.26F;
    Cell c = cell(bent, salt + 6U); float small = 1; if (chance(c.code + 3U) < 0.45F) { c = cell(bent * 2.3F, salt + 7U); small = 2.3F; }
    const Float3 middle{f.x - c.off.x * g * r.stretch / small, f.y - c.off.y * g / small, f.z - c.off.z * g * r.stretch / small}; const float own = chance(c.code + 11U), other = chance(c.code + 17U);
    const float together = even(layer(middle, r.clumps, r.along, salt)); float v = blend_even((1.0F - r.clump) * own + r.clump * together, r.clump);
    // Films of dark mica between the layers, thick and thin
    float line = 0; if (r.lines > 0) { const auto film = [&](Float3 at) { const float n = wave({at.x / (r.spacing * 16.0F), at.y / r.spacing, at.z / (r.spacing * 16.0F)}, salt + 31U), w = wave({at.x / (r.spacing * 9.0F), at.y * 2.7F / r.spacing, at.z / (r.spacing * 9.0F)}, salt + 32U), busy = 0.5F + 0.9F * wave({at.x / (r.spacing * 26.0F), at.y / (r.spacing * 5.0F), at.z / (r.spacing * 26.0F)}, salt + 33U); return r.lines * busy * (soft(0.16F, 0.02F, std::abs(n)) + 0.8F * soft(0.10F, 0.0F, std::abs(w)) * soft(-0.1F, 0.3F, n)); }; line = std::clamp(std::lerp(film(middle), film(f), r.massive), 0.0F, 1.0F); }
    if (r.massive < 1) {
        std::size_t at = 0; for (float left = v; at < 4U && (left -= r.m[at].share) > 0; ++at) {} while (at > 0U && r.m[at].share <= 0) --at; const Mineral& m = r.m[at]; Float3 color = m.tone; char kind = m.kind; if (line > 0.35F + 0.5F * own) { color = r.lineTone; kind = 'b'; }
        const float cloud = waves(raw * 0.9F, salt + 41U, 2), edge = soft(0.12F, 0.0F, c.wall); // walls of like crystals hardly show
        const Float3 way = unit3({own - 0.5F, other - 0.5F, 0.35F}); const float cut = wave({dot3(bent, way) * 5.0F, own * 40.0F, dot3(bent, cross3(way, {0, 1, 0.3F})) * 0.7F}, salt + 43U);
        if (kind == 'f') { k.color = color * (0.88F + 0.20F * other + 0.22F * cloud + 0.10F * cut); k.rough = 0.16F + 0.08F * other; k.clear = 0.25F; k.stand = 0.5F; }
        else if (kind == 'q') { k.color = depth(color, p, out, std::max(4.0F * g, 0.012F)) * (0.84F + 0.22F * other); k.rough = 0.08F; k.clear = 0.8F; k.stand = 0.65F; }
        else if (kind == 'b') { k.color = color * (0.65F + 0.55F * other + 0.35F * cut); k.rough = 0.24F + 0.12F * other; k.stand = 0.15F; }
        else { k.color = color * (0.90F + 0.16F * other + 0.25F * cloud); k.rough = 0.15F; k.clear = 0.3F; k.stand = 0.5F; }
        k.color = k.color * (1.0F - 0.16F * edge); k.stand = g * (0.5F * (k.stand - 0.5F) + 0.30F * dot3(c.off, way) + 0.18F * (other - 0.5F) - 0.12F * edge);
    }
    if (r.massive > 0) { // grown together until no crystals are seen: colours run into each other
        const float fine = waves(raw * 0.45F, salt + 51U, 3), t = std::clamp(even(layer(f, r.clumps, r.along, salt)) * 0.86F + 0.07F + 0.16F * fine, 0.0F, 0.999F); float left = t; std::size_t at = 0; while (at < 4U && left > r.m[at].share && r.m[at + 1U].share > 0) left -= r.m[at++].share;
        const std::size_t next = at < 4U && r.m[at + 1U].share > 0 ? at + 1U : at; Float3 color = mix(r.m[at].tone, r.m[next].tone, soft(0.45F, 1.0F, left / std::max(r.m[at].share, 1.0e-3F))); if (r.m[at].kind == 'q') color = depth(color, p, out, 0.075F * std::max(scale_, 0.5F));
        color = color * (0.96F + 0.10F * fine + 0.05F * (other - 0.5F)); color = mix(color, r.lineTone, 0.8F * line);
        const float q = r.massive; k.color = mix(k.color, color, q); k.rough = std::lerp(k.rough, 0.12F, q); k.clear = std::lerp(k.clear, r.m[at].kind == 'q' ? 0.9F : 0.45F, q); k.stand = std::lerp(k.stand, 0.0006F * fine, q);
    }
    return k;
}

void Granite::vein(const Vein& v, Float3 f, Float3 p, std::uint32_t salt, const Even& even, Look& look, float& near, bool broad) const {
    float d = 9, wide = 0, streak = 0; const float A = v.apart, G = std::max(main_.grain * 1.1F, 2.0F * texel_); const Float3 pg = p * (1.0F / G); const Cell bit = v.form == 'f' ? Cell{} : cell(pg + Float3{wave(pg * 1.3F, salt + 31U), wave(pg * 1.3F, salt + 32U), 0} * 0.7F, salt + 23U); const float lone = chance(bit.code + 2U), mixed = chance(bit.code + 3U); const float torn = wave(p * (1.0F / std::max(0.5F * v.wide, 2.0F * texel_)), salt + 1U) * v.ragged, here = even(layer(f, A * 1.3F, 1.5F, salt));
    if (v.form == 'f') { // sheets that swell, thin out, split round lenses and meet again
        const auto n = [&](Float3 q) { const Float3 g{q.x / (A * v.along), q.y / A, q.z / (A * v.along)}; return wave(g, salt + 3U) + 0.42F * wave({g.x * 2.6F, g.y * 1.9F, g.z * 2.6F}, salt + 4U) + 0.10F * wave({g.x * 9.0F, g.y * 5.0F, g.z * 9.0F}, salt + 5U); }; const float e = 0.004F * A, m = n(f); const Float3 slope{(n({f.x + e, f.y, f.z}) - m) / e, (n({f.x, f.y + e, f.z}) - m) / e, (n({f.x, f.y, f.z + e}) - m) / e};
        d = std::abs(m) / (length3(slope) + 0.16F / A); const float swell = 0.5F + 0.5F * wave({f.x / (A * v.along * 0.7F), f.y / (A * 0.8F), f.z / (A * v.along * 0.7F)}, salt + 6U) * 1.6F; wide = v.wide * (0.05F + 2.4F * swell * swell) * soft(1.0F - v.share - 0.12F, 1.0F - v.share + 0.12F, here); streak = 0.5F + 0.9F * wave({f.x / (A * 0.9F), m * 26.0F, f.z / (A * 0.9F)}, salt + 7U) + 0.4F * wave({f.x / (A * 0.3F), m * 70.0F, f.z / (A * 0.3F)}, salt + 8U);
        const float lens = wave({f.x / (v.wide * 5.0F), f.y / (v.wide * 1.7F), f.z / (v.wide * 5.0F)}, salt + 9U); if (wide > 0.6F * v.wide) { const float hole = (0.34F - lens) * 1.6F * v.wide; if (hole < 0) d = std::max(d, wide + hole * -0.5F); else d = std::max(d, wide - std::min(wide, hole * 3.0F)); }
    } else if (v.form == 'w') { // the net of walls between blocks; some walls are thick, most are a hair
        const Float3 g{f.x / (A * v.along), f.y / A, f.z / (A * v.along)}; const Float3 b = g + Float3{wave(g * 2.3F, salt + 3U), wave(g * 2.3F, salt + 4U), wave(g * 2.3F, salt + 5U)} * 0.34F + Float3{wave(g * 7.0F, salt + 6U), wave(g * 7.0F, salt + 7U), 0} * 0.09F + Float3{wave(g * 21.0F, salt + 8U), wave(g * 21.0F, salt + 9U), 0} * 0.025F; const Cell c = cell(b, salt + 10U, 1.0F); const float key = chance(c.pair + 5U), run = wave(g * 1.9F, salt + 12U); d = c.wall * A;
        const float thick = key < v.share * 0.55F ? soft(-0.25F, 0.15F, run) * (0.45F + 0.9F * chance(c.pair + 9U)) : 0.0F, hair = key < 0.35F + 0.65F * v.share ? 0.12F + 0.10F * std::max(0.0F, run) : 0.0F; wide = v.wide * std::max(thick * (0.7F + 0.6F * wave(g * 9.0F, salt + 13U)), hair); streak = 0.5F + wave(p * (2.2F / v.wide), salt + 14U);
    } else if (v.form == 'r') { // long seams, one beside another, that run through the whole stone
        const Float3 g{f.x / (A * v.along), f.y / A, f.z / (A * v.along)}; const float y = g.y + 0.55F * wave(g * 0.8F, salt + 3U) + 0.20F * wave(g * 2.6F, salt + 4U) + 0.055F * wave({g.x * 9.0F, g.y * 3.0F, g.z * 9.0F}, salt + 5U) + 0.018F * wave({g.x * 27.0F, g.y * 9.0F, g.z * 27.0F}, salt + 6U), line = std::round(y); const std::uint32_t own = mix_bits(static_cast<std::uint32_t>(static_cast<int>(line)) * 7919U + salt); d = std::abs(y - line) * A * 0.92F;
        const float run = wave({g.x * 1.6F, line * 3.7F, g.z * 1.6F}, salt + 7U), gap = soft(-0.62F * v.share, 0.12F, run + 0.55F * v.share - 0.12F); wide = chance(own) < 0.35F + 0.65F * v.share ? v.wide * (0.12F + gap * (0.5F + 0.9F * chance(own + 1U)) * (1.0F + 0.8F * wave({g.x * 6.0F, line * 1.7F, g.z * 6.0F}, salt + 8U))) : 0.0F; streak = 0.5F + wave(p * (1.6F / v.wide), salt + 9U);
    } else { // one ragged seam here and there
        const auto n = [&](Float3 q) { const Float3 g{q.x / (A * v.along), q.y / A, q.z / (A * v.along)}; return waves(g, salt + 3U, 4, 0.42F); }; const float e = 0.004F * A, m = n(f); const Float3 slope{(n({f.x + e, f.y, f.z}) - m) / e, (n({f.x, f.y + e, f.z}) - m) / e, (n({f.x, f.y, f.z + e}) - m) / e}; d = std::abs(m) / (length3(slope) + 0.10F / A); wide = v.wide * (0.15F + 1.7F * std::max(0.0F, 0.4F + wave(f * (3.0F / A), salt + 7U))) * soft(1.0F - v.share - 0.1F, 1.0F - v.share + 0.15F, here); streak = 0.5F + wave(p * (1.6F / v.wide), salt + 8U);
    }
    if (!broad && v.form != 'f' && wide > 0) { d += (lone - 0.5F) * v.ragged * 1.5F * std::min(G, 1.2F * wide); streak = std::lerp(streak, mixed, 0.45F + 0.4F * v.ragged); }
    if (v.haze != 0U && wide > 0) { const float h = std::exp(-std::max(0.0F, d - wide) / std::max(v.hazeWide, 1.0e-4F)) * std::min(1.0F, wide / (0.3F * v.wide)) * (0.55F + 0.9F * wave(p * (2.0F / std::max(v.hazeWide, 0.01F)), salt + 21U)); look.color = mix(look.color, v.hazeTone, std::clamp(0.85F * h, 0.0F, 0.9F)); }
    near = std::max(near, wide > 0.3F * v.wide ? soft(6.0F * v.wide, 0.0F, d) : 0.0F); const float edge = std::max(0.35F * wide, 0.7F * texel_), in = soft(wide + 0.5F * edge, wide - 0.5F * edge, d + torn * std::min(v.wide, 1.6F * wide)); if (wide <= 0.02F * texel_ || in <= 0) return;
    float cover = in * std::min(1.0F, wide / (0.45F * texel_)); if (!broad && v.form != 'f' && wide > 1.2F * texel_) { const float host = std::max(0.75F * v.broken, 0.30F * v.ragged * soft(0.3F * wide, wide, d)); if (mixed < host) cover *= 0.10F; }
    Float3 c = mix(v.tone, v.tone2, std::clamp(streak, 0.0F, 1.0F)); if (v.form == 'f') c = mix(c, v.tone, 0.75F * soft(0.55F * wide, 0.95F * wide, d)); look.color = mix(look.color, c, cover); look.rough = std::lerp(look.rough, 0.16F, cover); look.height -= 0.0008F * cover * v.ragged; look.clear *= 1.0F - 0.6F * cover;
}

Float3 Granite::mean() const noexcept { Float3 sum{}; for (const Mineral& m : main_.m) sum = sum + m.tone * m.share; return sum; }
Granite::Look Granite::grains(Float3 p) const { Rock r = main_; r.lines = 0; if (r.clumps > 0.08F) r.clump *= 0.35F; const Pick k = crystals(r, p, p, {0, 0, 1}, salt_ + 100U, clump_[0], false); return {k.color, k.rough, k.stand, k.clear}; }
Granite::Look Granite::at(Float3 p, Float3 out) const { return look(p, out, false); }
Granite::Look Granite::look(Float3 p, Float3 out, bool broad) const {
    const Float3 f = flow(p); Look look; float near = 0;
    // Which rock: the border follows the crystals
    const auto border = [&](const Lay& l, const Even& even, std::uint32_t salt, float grain, float& far) { const float m = 1.7F * l.ragged; const float bite = std::min(5.0F * grain, 0.22F * l.size); const Float3 t = p * (1.0F / bite); const Float3 q = f + Float3{wave(t, salt + 11U) + 0.7F * wave(t * 2.7F, salt + 14U), wave(t, salt + 12U) + 0.7F * wave(t * 2.7F, salt + 15U), 0} * (bite * m); const auto v = [&](Float3 a) { return even(layer(a, l.size, l.along, salt)); }; const float x = v(q) - (1.0F - l.share), e = 0.02F * l.size; if (std::abs(x) > 0.35F || (l.rimWide <= 0 && l.rim2Wide <= 0)) { far = x * 9.0F; return x > 0; } const float sx = (v({q.x + e, q.y, q.z}) - (1.0F - l.share) - x) / e, sy = (v({q.x, q.y + e, q.z}) - (1.0F - l.share) - x) / e; far = x / (std::clamp(std::sqrt(sx * sx + sy * sy), 0.5F / l.size, 2.6F / l.size)); return x > 0; };
    float far2 = -9, far3 = -9; const bool two = r_.lay2.share > 0 && border(r_.lay2, lay2_, salt_ + 200U, main_.grain, far2), three = r_.lay3.share > 0 && border(r_.lay3, lay3_, salt_ + 220U, main_.grain, far3);
    const Pick k = three ? crystals(third_, f, p, out, salt_ + 140U, clump_[2], broad) : two ? crystals(second_, f, p, out, salt_ + 120U, clump_[1], broad) : crystals(main_, f, p, out, salt_ + 100U, clump_[0], broad); look = {k.color, k.rough, k.stand, k.clear};
    const auto rim = [&](const Lay& l, float far, std::uint32_t salt) { if (l.rimWide <= 0 && l.rim2Wide <= 0) return; const float w = std::max(0.12F, 0.55F + 1.1F * waves(p * (1.0F / (0.35F * l.size)), salt, 2)), some = soft(1.0F - l.rims - 0.1F, 1.0F - l.rims + 0.1F, 0.5F + 0.8F * waves(p * (0.9F / l.size), salt + 9U, 2)), speck = 0.75F + 0.6F * wave(p * (0.6F / main_.grain), salt + 5U); if (l.rimWide > 0) look.color = mix(look.color, l.tone * speck, 0.92F * some * soft(l.rimWide * w, 0.35F * l.rimWide * w, std::abs(far - 0.4F * l.rimWide))); if (l.rim2Wide > 0) look.color = mix(look.color, l.tone2 * speck, 0.9F * some * soft(l.rim2Wide * w, 0.4F * l.rim2Wide * w, std::abs(far + l.rim2Wide * 0.8F))); };
    if (!three) rim(r_.lay2, far2, salt_ + 240U);
    rim(r_.lay3, far3, salt_ + 260U);
    if (r_.blades > 0) { // giant feldspars: slabs with flat sides, each lying its own way
        const float B = r_.bladeSize; const Float3 g = p * (1.0F / B) + Float3{3.3F, 1.1F, 0.5F}; const int cx = floor_int(g.x), cy = floor_int(g.y), cz = floor_int(g.z); float best = -9; Float3 lay{}; std::uint32_t code = 0;
        for (int z = cz - 1; z <= cz + 1; ++z) for (int y = cy - 1; y <= cy + 1; ++y) for (int x = cx - 1; x <= cx + 1; ++x) { const std::uint32_t h = code3(x, y, z, salt_ + 601U); if (chance(h + 1U) > r_.blades) continue; Rolls r{h}; const Float3 o{g.x - static_cast<float>(x) - r(0.1F, 0.9F), g.y - static_cast<float>(y) - r(0.1F, 0.9F), g.z - static_cast<float>(z) - r(0.1F, 0.9F)}; if (dot3(o, o) > 1.0F) continue; const float t = r(-0.6F, 0.6F) + 1.4F, ca = std::cos(t), sa = std::sin(t), tilt = r(-0.35F, 0.35F); const Float3 q{o.x * ca + o.y * sa, o.y * ca - o.x * sa + tilt * o.z, o.z}; const float len = r(0.45F, 0.95F), wide = r(0.10F, 0.24F), taper = r(-0.22F, 0.22F), slant = r(-0.7F, 0.7F), jag = 0.018F * wave(g * 9.0F, salt_ + 603U) + 0.008F * wave(g * 27.0F, salt_ + 604U); const float in = std::min({wide + taper * q.x - std::abs(q.y) + jag, len * 0.8F - std::abs(q.x + slant * q.y) + jag, 0.33F - std::abs(q.z)}); if (in > best) { best = in; lay = q; code = h; } }
        if (best > 0) { const float cover = soft(0.0F, std::max(0.004F, texel_ / B), best); Float3 c = bladeTone_ * (0.90F + 0.12F * chance(code + 4U) + 0.14F * waves(lay * 5.0F, code & 1023U, 3) + 0.05F * wave({lay.x * 6.0F, lay.y * 90.0F, lay.z * 20.0F}, code & 2047U)); const Float3 w = lay + Float3{wave(lay * 14.0F, salt_ + 611U), wave(lay * 14.0F, salt_ + 612U), 0} * 0.022F; float rune = wave({w.x * 13.0F + 2.0F * wave(lay * 11.0F, salt_ + 618U), w.y * 50.0F + 2.4F * wave(lay * 9.0F, salt_ + 619U), w.z * 14.0F}, salt_ + 613U) + 0.4F * wave({w.x * 40.0F, w.y * 60.0F, w.z * 30.0F}, salt_ + 614U); const float where = soft(-0.15F, 0.2F, wave(lay * 3.0F, salt_ + 615U) + 0.6F * (r_.runes - 0.4F)); c = mix(c, Float3{0.13F, 0.12F, 0.115F}, 0.85F * where * soft(0.17F, 0.25F, rune) * std::min(1.0F, r_.runes * 2.0F));
            const float split = std::abs(wave({w.x * 9.0F, w.y * 1.6F, w.z * 3.0F}, salt_ + 616U)); c = mix(c, r_.rusts > 0 ? rustTone_ * 0.8F : Float3{0.2F, 0.19F, 0.18F}, 0.75F * soft(0.022F, 0.004F, split) * soft(-0.1F, 0.25F, wave(lay * 6.0F, salt_ + 617U))); look.color = mix(look.color, c, cover); look.rough = std::lerp(look.rough, 0.14F, cover); look.clear = std::lerp(look.clear, 0.3F, cover); look.height = std::lerp(look.height, 0.0012F * chance(code + 9U), cover); }
    }
    if (r_.rusts > 0) { const float m = rust_(layer(f, r_.rustSize, 1.6F, salt_ + 420U)), grit = waves(p * (1.0F / (2.6F * main_.grain)), salt_ + 431U, 3), seam = std::abs(waves(p * (1.0F / (0.28F * r_.rustSize)), salt_ + 437U, 4)); const float in = soft(1.0F - r_.rusts - 0.18F, 1.0F - r_.rusts + 0.25F, m) * (0.55F * soft(-0.1F, 0.5F, grit) + 0.75F * soft(0.09F, 0.0F, seam)); look.color = mix(look.color, mix(rustTone_, rustTone_ * 0.30F, soft(0.05F, 0.6F, grit)), std::clamp(in, 0.0F, 0.92F)); }
    for (std::uint32_t i = 0; i < 3U; ++i) if (r_.vein[i].form != 0) vein(r_.vein[i], f, p, salt_ + 300U + i * 40U, vein_[i], look, near, broad);
    if (r_.shards > 0) { // splinters, each shaded from one side to the other
        const float patch = shard_(layer(f, 0.35F * scale_, 1.6F, salt_ + 440U)), in = std::max(soft(1.0F - r_.shards * 0.7F, 1.03F - r_.shards * 0.7F, patch), near * soft(0.55F, 0.75F, patch) * soft(0.0F, 0.3F, r_.shards)); if (in > 0) { const Float3 g = p * (1.0F / r_.shardSize), b = g + Float3{wave(g * 0.7F, salt_ + 701U), wave(g * 0.7F, salt_ + 702U), 0} * 1.3F + Float3{wave(g * 2.6F, salt_ + 705U), wave(g * 2.6F, salt_ + 706U), 0} * 0.35F; const Cell c = cell({b.x, b.y * 1.5F, b.z}, salt_ + 703U); const Float3 way = unit3({chance(c.code + 1U) - 0.5F, chance(c.code + 2U) - 0.5F, 0.1F}); const float shade = soft(-0.1F, 0.6F, dot3(c.off, way)) * chance(c.code + 3U), key = chance(c.pair + 1U), wall = key * soft((0.02F + 0.16F * key * key) + texel_ / r_.shardSize, 0.0F, c.wall); look.color = mix(look.color, shardTone_, in * std::clamp(0.85F * shade * shade + 0.9F * wall, 0.0F, 0.9F)); }
    }
    if (r_.netShare > 0 && (three || !r_.netThird)) { // hairline cracks at three sizes, healed
        float in = 0; for (int i = 0; i < 3; ++i) { const float size = r_.netSize * (i == 0 ? 3.2F : i == 1 ? 1.3F : 0.55F); const Float3 g{f.x / (size * 1.5F), f.y / size, f.z / (size * 1.5F)}; const std::uint32_t own = salt_ + 720U + static_cast<std::uint32_t>(i) * 9U; const Float3 b = g + Float3{wave(g * 1.9F, own), wave(g * 1.9F, own + 1U), wave(g * 1.9F, own + 2U)} * 0.55F + Float3{wave(g * 6.0F, own + 3U), wave(g * 6.0F, own + 4U), 0} * 0.12F; const Cell c = cell(b, own + 5U, 1.0F); const float wide = std::max((0.012F + 0.05F * std::max(0.0F, wave(g * 1.4F, own + 6U))) * size * 1.3F, 0.35F * texel_), on = chance(c.pair) < 0.3F + 0.5F * r_.netShare ? 1.0F : 0.0F; in = std::max(in, on * soft(2.6F * wide, 0.4F * wide, c.wall * size) * std::min(1.0F, wide / (0.5F * texel_))); in = std::max(in, 0.10F * on * soft(6.0F * wide, 0.0F, c.wall * size)); } look.color = mix(look.color, netTone_, std::min(0.92F, in * (0.35F + 0.65F * r_.netShare))); }
    if (r_.needles > 0) { // hornblende and tourmaline: short bars, in sprays or loose
        const float N = r_.needleSize; const Float3 g = p * (1.0F / N); const int cx = floor_int(g.x), cy = floor_int(g.y), cz = floor_int(g.z); float best = 0; std::uint32_t code = 0; const float full = spray_(layer(f, 0.4F * scale_, 1.3F, salt_ + 460U));
        const Cell heart = full > 0.93F - r_.needles ? cell(p * (1.0F / (9.0F * N)), salt_ + 801U) : Cell{}; if (full > 0.93F - r_.needles) for (int z = cz - 1; z <= cz + 1; ++z) for (int y = cy - 1; y <= cy + 1; ++y) for (int x = cx - 1; x <= cx + 1; ++x) { const std::uint32_t h = code3(x, y, z, salt_ + 803U); Rolls r{h}; if (r() > 1.15F * (full - (0.93F - r_.needles)) + 0.25F * r_.needles) continue; const Float3 at{static_cast<float>(x) + r(0.1F, 0.9F), static_cast<float>(y) + r(0.1F, 0.9F), static_cast<float>(z) + r(0.1F, 0.9F)}; const Float3 o = g - at, from = heart.off * 9.0F - o; const Float3 way = unit3(mix(Float3{r(-1, 1), r(-1, 1), r(-0.4F, 0.4F)}, unit3(from), r_.sprays)); const float t = dot3(o, way), len = r(0.35F, 0.95F); if (std::abs(t) > len) continue; const Float3 e = o - way * t; const float end = t / len, wide = len / r_.slender * r(0.7F, 1.6F) * (1.0F - end * end * end * end) * (1.0F + 0.5F * wave(g * (1.2F * r_.slender), salt_ + 807U)); const Float3 flat = unit3(cross3(way, {0.2F, 0.3F, 1.0F})); const float across = std::max(std::abs(dot3(e, flat)), 0.8F * length3(e)) + 0.35F * wide * wave(g * (2.5F * r_.slender), salt_ + 805U); const float in = soft(wide, wide - std::max(0.25F * wide, 0.7F * texel_ / N), across); if (in > best) { best = in; code = h; } }
        if (best > 0) { look.color = mix(look.color, needleTone_ * (0.7F + 0.8F * chance(code + 7U)), best); look.rough = std::lerp(look.rough, 0.13F, best); look.clear *= 1.0F - best; look.height += 0.0004F * best; }
    }
    if (r_.garnets > 0) { const Float3 g = p * (0.3F / r_.garnetSize); const Cell c = cell(g, salt_ + 821U); if (chance(c.code + 1U) < r_.garnets) { const float rad = 0.10F + 0.17F * chance(c.code + 2U), in = soft(rad, 0.75F * rad, c.first + 0.05F * wave(g * 5.0F, salt_ + 823U)); look.color = mix(look.color, garnetTone_ * (0.6F + 0.6F * chance(c.code + 3U) + 0.5F * wave(g * 6.0F, salt_ + 825U)), in); look.height += 0.0006F * in; } }
    if (contrast_ != 1.0F) { const float l = std::max(0.3F * look.color.x + 0.6F * look.color.y + 0.1F * look.color.z, 1.0e-4F); look.color = look.color * std::pow(l / 0.30F, contrast_ - 1.0F); }
    const float dust = 0.97F + 0.06F * chance(code3(floor_int(p.x / 0.0009F), floor_int(p.y / 0.0009F), floor_int(p.z / 0.0009F), salt_)); look.color = {std::max(look.color.x, 0.0F) * dust, std::max(look.color.y, 0.0F) * dust, std::max(look.color.z, 0.0F) * dust}; look.rough = std::clamp(look.rough, 0.04F, 1.0F); look.clear = std::clamp(look.clear, 0.0F, 1.0F); return look;
}
} // namespace dve::vegetation
