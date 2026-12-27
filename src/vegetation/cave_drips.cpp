// Water that drips in caves: which tips let drops go, how often, and where these land. The player draws them (ExpandDrip
// in shaders/common/foliage.hlsli); here only places are found, so nothing else in a cave moves when a dial of the drops does.
#include <algorithm>
#include <cmath>

#include "cave.hpp"
#include "hollow.hpp"

namespace dve::vegetation {
namespace {
constexpr float kFastest = 9.0F, kGravity = 9.81F; // of a drop 5 mm wide, metres per second
constexpr std::size_t kMostDrips = 1500U;
float own_chance(std::uint32_t code, std::uint32_t what) { return chance(mix_bits(code + what * 2654435761U)); }
// Slow tips are the rule: most drops hang for a minute, a few fall every few seconds
PlantDrip drip_of(Float3 tip, const Cave::Landing& land, std::uint32_t code, const Cave::DripDials& d) {
    PlantDrip q; q.tip = tip; q.land = land.y; q.pool = land.pool; q.size = d.size * (0.85F + 0.30F * own_chance(code, 75U)); q.splash = d.splash;
    q.period = 2.2F * std::pow(50.0F, own_chance(code, 77U)) / d.rate; return q;
}
} // namespace

float drip_seconds(float fall) noexcept { const float e = std::exp(std::clamp(fall, 0.0F, 200.0F) * kGravity / (kFastest * kFastest)); return kFastest / kGravity * std::log(e + std::sqrt(std::max(e * e - 1.0F, 0.0F))); }

float Cave::top_under(const Piece& p, Float3 at) const noexcept {
    const float far = std::hypot(at.x - p.at.x, at.z - p.at.z); if (far > 2.4F * p.r + 0.02F) return -1.0e9F;
    if (p.form == 'p') return far < 0.9F * p.r && p.at.y + p.l < at.y ? p.at.y + p.l : -1.0e9F;
    const auto full = [&](float v) { const Float3 mid = (on(p, 0.0F, std::min(v, 0.999F)) + on(p, 0.5F, std::min(v, 0.999F))) * 0.5F; const float dx = at.x - mid.x, dz = at.z - mid.z; return dx * dx + dz * dz <= std::pow(std::max(reach(p, std::atan2(dz, dx), v * p.l), 0.0F), 2.0F); };
    float above = 1.0F; for (int i = 60; i >= 0; --i) { const float v = static_cast<float>(i) / 60.0F; if (p.at.y + v * p.l > at.y) { above = v; continue; } if (!full(v)) { above = v; continue; } float low = v; for (int k = 0; k < 5; ++k) { const float m = 0.5F * (low + above); (full(m) ? low : above) = m; } return p.at.y + low * p.l; }
    return -1.0e9F;
}
std::vector<PlantDrip> Cave::drips(const DripDials& d, const std::function<Landing(Float3)>& floor, const std::function<Float3(Float3)>& above) const {
    std::vector<PlantDrip> out; if (d.share <= 0.0F) return out;
    std::vector<const Piece*> posts, hung; for (const Piece& p : pieces_) (falls_down(p.form) ? hung : posts).push_back(&p);
    const auto land = [&](Float3 at) { Landing q = floor(at); for (const Piece* p : posts) if (const float y = top_under(*p, at); y > q.y) q = {y, false}; return q; };
    const auto drop = [&](Float3 tip, std::uint32_t code) { const Landing to = land(tip); if (tip.y - to.y < 0.05F) return false; out.push_back(drip_of(tip, to, code, d)); return true; };
    for (const Piece* p : hung) {
        if (p->form != 'h' && p->form != 's') continue; if (own_chance(p->code, 71U) >= (p->r > 0.03F ? 1.3F * d.share : 1.05F * d.share * d.share)) continue;
        const Float3 tip = on(*p, 0.0F, 1.0F); bool free = true;
        for (const Piece* q : hung) { if (q == p) continue; const float dx = tip.x - q->at.x, dz = tip.z - q->at.z, y = q->at.y - tip.y, far = dx * dx + dz * dz; if (y <= 0.0F || y >= q->l || far > 6.0F * q->r * q->r) continue; const float r = reach(*q, std::atan2(dz, dx), y); if (far < r * r) { free = false; break; } } // ends inside a thicker one
        if (free) (void)drop(tip, p->code);
    }
    for (const Sheet& s : sheets_) { // water runs along the lower edge to its lowest places
        std::array<Float3, 33> edge; for (std::size_t i = 0; i < edge.size(); ++i) edge[i] = fold(s, 0.04F + 0.92F * static_cast<float>(i) / 32.0F, 1.0F);
        for (std::size_t i = 1; i + 1U < edge.size(); ++i) if (edge[i].y <= edge[i - 1U].y && edge[i].y < edge[i + 1U].y && own_chance(s.code + static_cast<std::uint32_t>(i), 71U) < 0.8F * d.share) (void)drop(edge[i], s.code + static_cast<std::uint32_t>(i));
    }
    // What stands has grown under drops: if none of those above meets it, one comes straight from the roof
    const std::size_t hanging = out.size();
    for (const Piece* p : posts) {
        if (p->form == 'C' || p->form == 'p' || own_chance(p->code, 73U) >= 1.5F * d.share) continue; const Float3 top = on(*p, 0.0F, 1.0F); bool met = false;
        for (std::size_t i = 0; i < hanging && !met; ++i) met = std::hypot(out[i].tip.x - top.x, out[i].tip.z - top.z) < 0.7F * p->r && out[i].land > top.y - 1.2F * p->r;
        if (met) continue; const Float3 from = above(top); if (from.y < top.y + 0.15F) continue; if (!drop(from, p->code)) continue; out.back().hidden = room_ == 'f'; out.back().period = std::min(out.back().period, 25.0F / d.rate);
    }
    return out;
}
void finish_drips(std::vector<PlantDrip>& all, float real, const std::function<float(Float3)>& light) { // to the metres of the plant
    if (all.size() > kMostDrips) { std::vector<PlantDrip> kept; for (std::size_t i = 0; i < kMostDrips; ++i) kept.push_back(all[i * all.size() / kMostDrips]); all = std::move(kept); }
    for (PlantDrip& q : all) { q.light = std::clamp(light(q.tip), 0.0F, 1.0F); q.tip = q.tip * real; q.land *= real; q.period = std::max(q.period, drip_seconds(q.tip.y - q.land) + 0.45F); }
}

std::vector<PlantDrip> Cave::drips() const {
    const float a = 0.5F * d_.width, b = 0.5F * d_.deep; auto out = drips(d_.drip, [&](Float3 p) { const bool in = wet(p.x, p.z, 1.0F) && ground(p.x, p.z) < level(), off = room_ == 's' || std::hypot(p.x / a, p.z / b) > 1.0F; return in ? Landing{level(), true} : Landing{off ? 0.0F : ground(p.x, p.z), false}; },
        [&](Float3 p) { return Float3{p.x, room_ == 'f' ? std::max(p.y + 1.2F, d_.tall + 0.6F) : ceiling(p.x, p.z), p.z}; });
    finish_drips(out, d_.size, [&](Float3 p) { float sum = 0.0F; for (const Float3 n : {Float3{1, 0, 0}, Float3{-1, 0, 0}, Float3{0, -1, 0}, Float3{0, 0, 1}}) sum += 0.25F * light_->at(p - Float3{0, 0.01F, 0}, n); return sum; }); return out;
}

std::vector<PlantDrip> Hollow::drips() const {
    const float per = 1.0F / scale_, share = d_.drops.share; std::vector<PlantDrip> out; if (share <= 0.0F) return out;
    const auto floor = [&](Float3 p) { // in units
        Cave::Landing q{ground(p.x, p.z), false}; if (d_.stream > 0.0F && q.y < 0.0F) q = {0.0F, true};
        for (const Stone& s : stones_) { const float wide = 1.4F * std::max({s.r.x, s.r.y, s.r.z}); if (std::hypot(p.x - s.at.x, p.z - s.at.z) > wide || s.at.y - wide > p.y || s.at.y + wide < q.y) continue; for (float y = std::min(p.y, s.at.y + wide); y > q.y; y -= 0.02F * wide) { const Float3 m{p.x - s.at.x, y - s.at.y, p.z - s.at.z}; if (length3(m) < reach(s, unit3(m))) { q = {y, false}; break; } } }
        return q; };
    if (drip_) {
        out = drip_->drips(d_.drops, [&](Float3 p) { Cave::Landing q = floor(p * per); q.y *= scale_; return q; }, [&](Float3 p) { Float3 q = p * per; q.y += 0.02F; const float start = q.y; for (int i = 0; i < 400 && q.y < high_.y && air(q) > 0.004F; ++i) q.y += std::max(0.01F, 0.7F * air(q)); return q.y >= high_.y - 0.05F ? Float3{p.x, start * scale_, p.z} : q * scale_; });
        for (PlantDrip& q : out) { q.tip = q.tip * per; q.land *= per; }
    }
    for (const Finger& f : fringe_) { // icicles, and dripstone along the lip of a mouth
        if (own_chance(f.code, 71U) >= 1.3F * share) continue; Float3 tip{f.at.x, f.at.y - f.l - 0.15F, f.at.z}; Float3 best = tip; float least = 9.0F;
        for (int i = 0; i < 25; ++i) { const float a = 2.3999632F * static_cast<float>(i), k = 0.022F * std::sqrt(static_cast<float>(i)); const Float3 at{f.at.x + k * std::cos(a), f.at.y - 0.90F * f.l, f.at.z + k * std::sin(a)}; if (const float in = air(at); in < least) { least = in; best = at; } } // it is a little bent
        if (least > 0.02F) continue; while (best.y > tip.y && air(best) < 0.004F) best.y -= 0.004F; const Cave::Landing to = floor(best); if ((best.y - to.y) * unit_ * d_.size < 0.05F) continue; out.push_back(drip_of(best, to, f.code, d_.drops));
    }
    finish_drips(out, unit_ * d_.size, [&](Float3 p) { float sum = 0.0F; for (const Float3 n : {Float3{1, 0, 0}, Float3{-1, 0, 0}, Float3{0, 0, 1}, Float3{0, 0, -1}}) sum += 0.25F * light_->at(p - Float3{0, 0.03F, 0}, n, 20).all; return sum; }); return out;
}

// The place where drops land, and the tip they leave, stay wet: the last byte of `shade` says how much, up to 127; above that the
// stone is a tip as well, thin enough to let light through
void wet_by_drips(PlantAsset& plant) {
    if (plant.drips.empty() && plant.damp <= 0.35F) return; // no drops, but a wet cave still wears its film
    struct Spot { float x, y, z, wet; std::uint32_t code; bool tip; }; std::map<std::array<int, 2>, std::vector<Spot>> cells; constexpr float kCell = 0.45F; const auto cell = [](float v) { return floor_int(v / kCell); };
    const auto add = [&](const Spot& s) { for (int z = cell(s.z - 0.4F); z <= cell(s.z + 0.4F); ++z) for (int x = cell(s.x - 0.4F); x <= cell(s.x + 0.4F); ++x) cells[{x, z}].push_back(s); };
    for (std::size_t i = 0; i < plant.drips.size(); ++i) { const PlantDrip& q = plant.drips[i]; const auto code = static_cast<std::uint32_t>(i) * 977U; const float often = std::clamp(1.15F - 0.12F * std::log2(std::max(q.period, 1.0F)), 0.35F, 1.0F); if (!q.pool) add({q.tip.x, q.land, q.tip.z, often, code, false}); if (!q.hidden) add({q.tip.x, q.tip.y, q.tip.z, 1.0F, code, true}); }
    const float sheen = 0.8F * soft(0.35F, 1.0F, plant.damp); // a film over all of it, thicker here and there
    for (PlantLevel& level : plant.levels) {
        std::vector<std::uint8_t> rock(level.vertices.size()); for (const PlantDraw& d : level.draws) if (!plant.materials[d.material].leaf) for (std::uint32_t i = d.firstIndex; i < d.firstIndex + d.indexCount; ++i) rock[level.indices[i]] = 1U;
        for (std::size_t i = 0; i < level.vertices.size(); ++i) { if (rock[i] == 0U) continue; PlantVertex& v = level.vertices[i]; float most = 0.5F * sheen * (0.45F + 0.75F * noise3({v.x * 5.0F, v.y * 5.0F, v.z * 5.0F}, 71U));
            if (const auto near = cells.find({cell(v.x), cell(v.z)}); near != cells.end()) for (const Spot& s : near->second) {
                const float far = std::hypot(v.x - s.x, v.z - s.z), down = s.y - v.y; if (s.tip) { if (down < 0.03F) most = std::max(most, soft(0.16F, 0.02F, -down) * soft(0.10F, 0.04F, far)); continue; }
                if (down < -0.05F || down > 0.9F) continue; const float ragged = 0.6F + 0.8F * noise3({v.x * 11.0F, v.y * 2.5F, v.z * 11.0F}, s.code), wide = (0.11F + 0.40F * std::min(down + 0.05F, 0.5F)) * ragged; // it spreads, then runs down the sides
                most = std::max(most, 0.5F * s.wet * soft(wide, 0.45F * wide, far) * soft(0.9F, 0.15F, down)); }
            v.shade = (v.shade & 0x00FFFFFFU) | byte_of(most) << 24U; }
    }
}

// Cubes end elsewhere than the smooth shape: tips move to the cube above, landings to the cube below
void drips_on_cubes(std::vector<PlantDrip>& all, float side, const std::function<bool(Int3)>& full) {
    std::vector<PlantDrip> out; for (PlantDrip q : all) {
        const Int3 at{floor_int(q.tip.x / side), floor_int(q.tip.y / side), floor_int(q.tip.z / side)}; std::int32_t y = at.y;
        if (!q.hidden) { if (full({at.x, y, at.z})) while (full({at.x, y - 1, at.z})) --y; else { int k = 0; while (k < 400 && !full({at.x, y, at.z})) { ++y; ++k; } if (k == 400) continue; } q.tip = {(static_cast<float>(at.x) + 0.5F) * side, static_cast<float>(y) * side, (static_cast<float>(at.z) + 0.5F) * side}; }
        std::int32_t down = y - 1; const auto low = floor_int(q.land / side) - 3;
        if (q.hidden) { while (down > low && !full({at.x, down, at.z})) --down; while (down > low && full({at.x, down, at.z})) --down; } // the tip is above the roof: through it, then down to what it lands on
        while (down > low && !full({at.x, down, at.z})) --down;
        const float top = static_cast<float>(down + 1) * side; if (down > low && (!q.pool || top > q.land + 0.5F * side)) { q.land = top; q.pool = false; } if (q.tip.y - q.land < 0.5F * side || q.tip.y - q.land < 0.05F) continue; q.period = std::max(q.period, drip_seconds(q.tip.y - q.land) + 0.45F); out.push_back(q);
    }
    all = std::move(out);
}
} // namespace dve::vegetation
