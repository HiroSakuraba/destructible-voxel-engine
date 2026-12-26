#include "bush.hpp"
#include "bark.hpp"

namespace dve::vegetation {
using namespace flowers;
namespace {
constexpr Float3 kUp{0, 1, 0};
// How far it is from a point to the skin of the crown, an egg on its bottom
float to_skin(Float3 p, Float3 way, Float3 middle, float reach, float half) {
    const Float3 q{(p.x - middle.x) / reach, (p.y - middle.y) / half, (p.z - middle.z) / reach}, d{way.x / reach, way.y / half, way.z / reach}; const float a = dot3(d, d), b = dot3(q, d), c = dot3(q, q) - 1.0F, s = b * b - a * c; return s <= 0.0F ? 0.0F : std::max(0.0F, (-b + std::sqrt(s)) / a);
}
} // namespace

void BushKit::build(const BushForm& f) {
    form = f; form.height *= d.tall; form.reach *= d.spread; const float bottom = form.bare * form.height, half = 0.5F * (form.height - bottom); const Float3 middle{0, bottom + half, 0}; const float crook = form.crook * w.crook, near_ = std::min(form.reach, half);
    const auto depth = [&](Float3 p) { const Float3 q{(p.x - middle.x) / form.reach, (p.y - middle.y) / half, (p.z - middle.z) / form.reach}; return std::max(0.0F, 1.0F - length3(q)); };
    Line trunk; if (form.trunk > 0.0F) { trunk = rod({0, 0, 0}, kUp, round_(r(0.0F, kTurn)), form.trunk * form.height, 0.12F, 1.5F, crook); wood.push_back({trunk, form.thick * 1.9F, form.thick * 1.25F, 0, 0}); }
    const int stems = std::max(1, static_cast<int>(static_cast<float>(form.stems) * d.stems + 0.5F));
    for (int i = 0; i < stems; ++i) {
        const float share = stems < 2 ? 0.0F : std::sqrt((static_cast<float>(i) + 0.4F) / static_cast<float>(stems)), a = static_cast<float>(i) * 2.39996F + r(-0.35F, 0.35F), tone = r(0.85F, 1.1F); const Float3 o = round_(a), from = form.trunk > 0.0F ? trunk.at(std::lerp(0.70F, 1.0F, 1.0F - share)) : o * (form.base * share);
        const float lean = form.splay * (form.trunk > 0.0F ? std::lerp(0.35F, 1.0F, share) : share) * r(0.85F, 1.12F); const Float3 up = unit3(kUp * std::cos(lean) + o * std::sin(lean)); const float bend = form.arch * r(0.7F, 1.25F) * d.droop, length = std::max(0.25F * half, to_skin(from.y < bottom ? from + up * ((bottom - from.y) / std::max(up.y, 0.15F)) : from, unit3(up + o * (0.35F * std::max(0.0F, bend))), middle, form.reach, half) + std::max(0.0F, bottom - from.y) / std::max(up.y, 0.15F)) * r(0.84F, 0.97F) * (1.0F + 0.16F * std::abs(bend));
        const Line s = rod(from, up, o, length, bend, 1.5F, crook); const float r0 = form.thick * tone * (form.trunk > 0.0F ? 0.85F : 1.0F), r1 = 0.22F * r0; wood.push_back({s, r0, r1, 1, r(0.0F, 1.0F)});
        const float clear = form.trunk > 0.0F ? 0.15F : std::clamp(bottom / std::max(length, 0.01F), 0.05F, 0.8F); const int n = static_cast<int>(static_cast<float>(form.branches) * w.branches + 0.5F);
        for (int j = 0; j <= n; ++j) { // the last goes on where the stem ends
            const bool end = j == n; const float t = end ? 1.0F : std::lerp(clear, 0.96F, (static_cast<float>(j) + r(0.1F, 0.9F)) / static_cast<float>(std::max(n, 1))), b0 = static_cast<float>(j) * 2.39996F + r(-0.4F, 0.4F); const Float3 at = s.at(t), way = s.way(t), side = unit3(cross3(way, std::abs(way.y) > 0.95F ? Float3{1, 0, 0} : kUp)), other = cross3(way, side), out = side * std::cos(b0) + other * std::sin(b0); const float open = form.angle * r(0.8F, 1.2F);
            const Float3 go = end ? way : unit3(way * std::cos(open) + out * std::sin(open) + kUp * 0.10F); const float room = to_skin(at, go, middle, form.reach, half), len = std::clamp(room * r(0.80F, 0.98F), 0.12F * near_, form.longest * near_ * 1.3F) * (end ? 0.6F : 1.0F), rr = std::lerp(r0, r1, t) * (end ? 1.0F : 0.55F); const Line q = rod(at, go, kUp, len, form.lift * r(0.6F, 1.3F), 1.2F, crook); wood.push_back({q, std::max(rr, 0.0016F), std::max(0.35F * rr, 0.0010F), 2, r(0.0F, 1.0F)});
            const int m = static_cast<int>(static_cast<float>(form.shoots) * w.shoots * std::clamp(len / (0.55F * near_), 0.4F, 1.3F) + 0.5F);
            for (int h = 0; h <= m; ++h) {
                const bool last = h == m; const float x = last ? 1.0F : std::lerp(0.15F, 0.97F, (static_cast<float>(h) + r(0.1F, 0.9F)) / static_cast<float>(std::max(m, 1))), c = static_cast<float>(h) * 2.39996F + r(-0.5F, 0.5F); const Float3 p = q.at(x), y = q.way(x), sx = unit3(cross3(y, std::abs(y.y) > 0.95F ? Float3{1, 0, 0} : kUp)), sz = cross3(y, sx), o2 = sx * std::cos(c) + sz * std::sin(c); const float wide_ = form.shootAngle * r(0.7F, 1.25F);
                const Line z = rod(p, last ? y : unit3(y * std::cos(wide_) + o2 * std::sin(wide_)), kUp, form.shoot * r(0.65F, 1.2F), form.shootLift * r(0.5F, 1.4F), 1.0F, 0.6F * crook); Shoot shoot{z, unit3(z.way(1.0F) + (p - middle) * (0.6F / std::max(form.reach, 0.1F))), std::clamp(z.at(1.0F).y / std::max(form.height, 0.01F), 0.0F, 1.0F), depth(z.at(1.0F))}; shoots.push_back(shoot);
                wood.push_back({z, std::max(0.45F * rr * (1.0F - 0.4F * x), 0.0011F), 0.0007F, 3, r(0.0F, 1.0F)});
            }
        }
    }
}

void BushKit::limb(const Line& line, float r0, float r1, Float3 low, Float3 high, bool bark) {
    float length = 0.0F; for (std::size_t i = 1; i < line.points.size(); ++i) length += length3(line.points[i] - line.points[i - 1U]);
    const float round = std::max(1.0F, std::round(kTurn * r0 / 0.30F)), along = std::max(1.0F, length / 0.5F); const int sides = r0 > 0.03F ? cut(20, 5) : r0 > 0.008F ? cut(10, 3) : 3, steps = cut(std::clamp(static_cast<int>(length / std::max(0.8F * r0, 0.012F)), 4, line.points.size() > 40U ? 150 : 40), 2); const Float3 way = unit3(line.at(1.0F) - line.at(0.0F)), ref = unit3(cross3(way, std::abs(way.y) < 0.9F ? kUp : Float3{1, 0, 0}));
    b.sheet(bark ? static_cast<std::uint32_t>(kBark) : static_cast<std::uint32_t>(kPlainSkin), sides, steps, phase, [&](float u, float v) { const Float3 t = line.way(v), x = unit3(ref - t * dot3(ref, t)), y = cross3(t, x); const float rr = std::lerp(r0, r1, v) * (tier < 2 ? 1.0F : 1.15F); return line.at(v) + (x * std::cos(kTurn * u) + y * std::sin(kTurn * u)) * rr; },
        [&](float, float v) { return paint(mix(low, high, v), 0.0F); }, [&](float u, float v) { return std::array<float, 2>{round * u, along * v}; });
}

void BushKit::draw_wood() {
    const Float3 old = hex(form.old), young = hex(form.young); int i = 0;
    for (const Wood& q : wood) { phase = static_cast<std::uint32_t>(q.phase * 250.0F); const int at = i++; if (q.level == 3 && ((tier == 2 && at % 2 != 0) || (tier == 3 && at % 6 != 0))) continue; const bool bark = q.r0 > 0.0085F; // the bark map brings its own colour
        limb(q.line, q.r0, q.r1, bark ? Float3{1, 1, 1} : q.level >= 3 ? mix(old, young, 0.65F) : q.level == 2 ? mix(old, young, 0.25F) : old, bark ? Float3{1, 1, 1} : q.level >= 3 ? young : mix(old, young, 0.5F), bark);  if (look && q.level == 3) fur(q.line, 0.9F * q.r0, static_cast<int>(220.0F * look->down / std::max(d.hairs, 0.01F) * std::min(1.0F, 1500.0F / static_cast<float>(std::max<std::size_t>(1U, shoots.size())))), 0.0016F * look->hairLength, mix(young * 1.4F, Float3{0.82F, 0.82F, 0.76F}, 0.6F), 0.9F * q.r1); }
}

void BushKit::leaves(const Line& on, int count, Set set, const Blade& p, float from, float angle, float up, float stalk) {
    const Own own(*this); const int n = static_cast<int>(static_cast<float>(count) * d.leaves + 0.5F); if (look) look->share = std::min(1.0F, (film ? 6000.0F : 2600.0F) / static_cast<float>(std::max<std::size_t>(1U, shoots.size() * static_cast<std::size_t>(std::max(n, 1))))); const float start = r(0.0F, kTurn); Blade q = p; q.length *= grown(); q.width *= grown();
    const int each = set == Set::Pairs ? 2 : set == Set::Threes ? 3 : 1, rows = std::max(1, n / each); if (n <= 0) return;
    for (int i = 0; i < rows * each; ++i) {
        new_leaf(); const int row = i / each; const float t = set == Set::Tuft ? r(0.80F, 1.0F) : rows < 2 ? 1.0F : std::lerp(from, 1.0F, static_cast<float>(row) / static_cast<float>(rows - 1)), a = set == Set::Ranks ? (i % 2 == 0 ? 0.0F : 0.5F * kTurn) : set == Set::Pairs ? static_cast<float>(row) * 1.5708F + static_cast<float>(i % 2) * 0.5F * kTurn : set == Set::Threes ? static_cast<float>(row) * 1.0472F + static_cast<float>(i % 3) * 2.0944F : static_cast<float>(i) * 2.39996F, turn = start + a + r(-0.25F, 0.25F), lean = angle * std::lerp(1.0F, 0.62F, t) * r(0.8F, 1.2F), size = std::lerp(0.80F, 1.0F, std::sin(3.0F * t + 0.1F)) * r(0.82F, 1.12F);
        const Float3 way = on.way(t), sx = unit3(cross3(way, std::abs(way.y) > 0.95F ? Float3{1, 0, 0} : kUp)), sz = cross3(way, sx), o = set == Set::Ranks ? sx * (std::cos(turn) > 0.0F ? 1.0F : -1.0F) : sx * std::cos(turn) + sz * std::sin(turn), y = unit3(way * std::cos(lean) + o * std::sin(lean)), sky = unit3(way * std::sin(lean) - o * std::cos(lean) + kUp * (2.2F * up)); const float tilt = r(-0.35F, 0.35F); const Frame f = facing(on.at(t) + y * stalk, y, unit3(sky + sx * tilt));
        const Rolls mine = aside(); if (skip(i)) continue; const Rolls outer = r; r = mine; Blade z = q; z.length *= size; z.width *= size; if (look) { const float fresh = std::min(1.0F, look->young * soft(0.72F, 1.0F, t)), old = 1.0F - 0.16F * look->young * soft(0.6F, 0.1F, t); z.color = mix(z.color * old, Float3{z.color.x * 2.0F + 0.015F, z.color.y * 1.42F, z.color.z * 0.9F}, 0.75F * fresh); z.length *= 1.0F - 0.25F * fresh; z.width *= 1.0F - 0.30F * fresh; } leaf(f, z); r = outer;
    }
}

void BushKit::feather(Float3 at, Float3 out, Float3 up, float length, int pairs, const Blade& leaflet, float arch) {
    const Own own(*this); new_leaf(); out = unit3(out); const Line rib = rod(at, out, up * -1.0F, length * d.leafSize, arch * d.droop); b.tube(kPlainSkin, [&](float t) { return rib.at(t); }, 0.0008F * wide(), 0.0004F * wide(), 3, cut(8, 2), phase, [&](float, float) { return paint(leaflet.color * 1.4F, 0.4F); });
    for (int i = 0; i <= pairs * 2; ++i) { const bool end = i == pairs * 2; const float t = end ? 1.0F : std::lerp(0.22F, 0.96F, static_cast<float>(i / 2) / static_cast<float>(std::max(1, pairs - 1))), to = i % 2 == 0 ? 1.0F : -1.0F, size = r(0.88F, 1.08F); const Float3 way = rib.way(t), n = unit3(up - way * dot3(up, way)), x = cross3(way, n), y = end ? way : unit3(x * to + way * 0.55F - n * r(0.0F, 0.3F)); const Rolls mine = aside(); if (skip(i) && !end) continue; const Rolls outer = r; r = mine; Blade q = leaflet; q.length *= size * grown(); q.width *= size * grown(); leaf(facing(rib.at(t) + y * 0.0012F, y, n), q); r = outer; }
}

std::vector<const Shoot*> BushKit::pick(int count, float deepest, float lowest) {
    const Own own(*this); std::vector<std::pair<float, const Shoot*>> all; for (const Shoot& s : shoots) { const float q = r(); if (s.deep <= deepest && s.high >= lowest) all.emplace_back(q, &s); }
    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b_) { return a.first < b_.first; }); std::vector<const Shoot*> out; float apart = 0.55F * std::sqrt(form.reach * form.height * 6.0F / static_cast<float>(std::max(count, 1)));
    for (int pass = 0; pass < 5 && static_cast<int>(out.size()) < count; ++pass, apart *= 0.55F) for (const auto& [q, s] : all) { if (static_cast<int>(out.size()) >= count) break; bool free = true; for (const Shoot* o : out) if (o == s || length3(o->line.at(1.0F) - s->line.at(1.0F)) < apart) { free = false; break; } if (free) out.push_back(s); }
    return out;
}

std::vector<std::string> bush_names() { std::vector<std::string> names; for (const auto* list : {&shrubs(), &climbers_and_fruit()}) for (const BushKind& q : *list) names.emplace_back(q.name); return names; }

bool grow_bush(const PlantSpec& spec, std::map<std::string, std::string>& settings, PlantAsset& out, std::string* error) {
    const std::string name = spec.species.substr(5U); const BushKind* kind = nullptr; for (const auto* list : {&shrubs(), &climbers_and_fruit()}) for (const BushKind& q : *list) if (name == q.name) kind = &q;
    if (kind == nullptr) { std::string known; for (const std::string& q : bush_names()) known += (known.empty() ? "" : ", ") + q; set_error(error, "no bush is called '" + name + "'; there are " + known); return false; }
    const bool film = spec.quality == PlantQuality::Film; FlowerDials d; BushDials w; d.leaves = kind->leaves; float map = film ? 1024.0F : 256.0F; std::string bark = kind->bark; if (const auto it = settings.find("bark"); it != settings.end()) { bark = it->second; settings.erase(it); }
    struct Dial { const char* key; float* value; float low, high; };
    for (const Dial& q : {Dial{"flowers", &d.flowers, 0, 6}, {"flower_size", &d.size, 0.1F, 6}, {"open", &d.open, 0, 1.5F}, {"stems", &d.stems, 0.1F, 8}, {"leaves", &d.leaves, 0, 4}, {"leaf_size", &d.leafSize, 0.1F, 5}, {"leaf_width", &d.leafWidth, 0.1F, 5}, {"tall", &d.tall, 0.2F, 4}, {"spread", &d.spread, 0.2F, 4}, {"droop", &d.droop, -1, 4}, {"ruffle", &d.ruffle, 0, 5}, {"buds", &d.buds, 0, 4}, {"vary", &d.vary, 0, 4}, {"veins", &d.veins, 0, 3}, {"hairs", &d.hairs, 0, 4}, {"pale", &d.pale, 0, 1}, {"dark", &d.dark, 0, 1}, {"wilt", &d.wilt, 0, 1}, {"fruit", &w.fruit, 0, 6}, {"fruit_size", &w.fruitSize, 0.1F, 5}, {"branches", &w.branches, 0.1F, 4}, {"shoots", &w.shoots, 0.1F, 4}, {"thorns", &w.thorns, 0, 4}, {"crook", &w.crook, 0, 6}, {"support", &w.support, 0, 1}, {"bloom", &w.bloom, 0, 4}, {"map", &map, 64, 4096}}) if (!take_number(settings, q.key, *q.value, q.low, q.high, error)) return false;
    constexpr std::array<const char*, 4> kColors{"petal_color", "second_color", "centre_color", "leaf_color"};
    for (std::size_t i = 0; i < 4U; ++i) { d.own[i] = settings.contains(kColors[i]); if (!take_color(settings, kColors[i], d.color[i], error)) return false; }
    const std::uint32_t texels = std::bit_floor(static_cast<std::uint32_t>(map)); out.materials = flower_skins(texels, spec.seed * 31U + 7U, d.veins); for (const std::uint32_t m : {static_cast<std::uint32_t>(kNetLeaf), static_cast<std::uint32_t>(kLineLeaf)}) out.materials[m].ages = true;
    const auto look = std::make_shared<LeafLook>(); if (!look->read(settings, d, kind->down, error)) return false; look->seed = spec.seed * 53U + 11U; look->texels = std::max(256U, (film ? 1U : 4U) * texels);
    { Bark coat; std::map<std::string, std::string> dials; for (auto it = settings.begin(); it != settings.end();) if (it->first.starts_with("bark_")) { dials.insert(*it); it = settings.erase(it); } else ++it;
      dials.try_emplace("bark_spacing", "0.35"); if (!coat.grow(bark, dials, 0.30F, 0.50F, film, false, film ? 1024U : 256U, spec.seed, error)) return false; if (!dials.empty()) { set_error(error, spec.species + ": no setting is called '" + dials.begin()->first + "'"); return false; } out.materials.push_back(coat.material()); }
    for (int l = 0; l < 4; ++l) { Builder b{kBushSkins}; BushKit k{b, spec.seed, d, l, film}; k.w = w; k.look = look; kind->grow(k); out.levels.push_back(b.take()); }
    look->dress(out.materials, out.autumn, kind->wax);
    if (spec.heightMeters > 0.0F) { const float s = spec.heightMeters / kind->height; for (PlantLevel& l : out.levels) for (PlantVertex& v : l.vertices) { v.x *= s; v.y *= s; v.z *= s; } }
    PlantAutumn& a = out.autumn; a.yellow = kind->autumn[0]; a.orange = kind->autumn[1]; a.red = kind->autumn[2]; a.purple = kind->autumn[3]; a.brown = kind->autumn[4]; a.shed = kind->autumn[5]; if (a.yellow + a.orange + a.red + a.purple <= 0.0F) a.season = 0.0F; a.still = false; return true;
}
} // namespace dve::vegetation
