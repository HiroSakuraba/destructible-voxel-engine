// Metals as they are found in nature. Crystals and branches are exact flat-faced solids, so that each face throws its own
// reflection; nuggets and the rock below are smooth fields.
#include "native_metal.hpp"

#include "cutting.hpp"
#include "open_light.hpp"

#include <tuple>

namespace dve::vegetation {
namespace {
struct Kind { const char* name; char form; float size, grain, polish, tarnish, rock, flat; Float3 color; std::uint32_t tarnished, stone; float hardness; }; // colour: light sent back head-on, and Mohs hardness: docs/MINERAL_VALUES.md
constexpr Kind K[] = {
    //                form size  grain  polish tarn  rock  flat  reflection               tarnish   rock
    {"gold",          'b', .12F, 1.00F, .72F, .12F, 1.0F, .55F, {1.000F, 0.710F, 0.315F}, 0xB07820, 0xE6E2DC, 2.75F},
    {"gold_crystals", 'h', .05F, 1.00F, .85F, .10F, 0.0F, .50F, {1.000F, 0.710F, 0.315F}, 0xB07820, 0xE6E2DC, 2.75F},
    {"gold_leaf",     'l', .10F, 1.00F, .74F, .22F, 0.0F, .40F, {1.000F, 0.710F, 0.315F}, 0xA87020, 0xC8B8A0, 2.75F},
    {"copper",        'b', .14F, 0.90F, .56F, .50F, 0.45F, .35F, {0.910F, 0.510F, 0.350F}, 0xC4663C, 0x8C9088, 2.75F},
    {"silver",        'b', .12F, 1.15F, .60F, .45F, 0.5F, .45F, {0.987F, 0.983F, 0.967F}, 0x3A342E, 0xCFC8BC, 2.75F},
    {"osmium",        'm', .06F, 1.00F, .92F, .45F, 0.0F, .50F, {0.638F, 0.653F, 0.645F}, 0x6F8FAE, 0x808080, 6.5F},
    {"osmium_spikes", 's', .06F, 0.80F, .95F, .45F, 0.0F, .50F, {0.638F, 0.653F, 0.645F}, 0x6F8FAE, 0x808080, 6.5F},
    {"osmium_beads",  'd', .05F, 1.00F, .88F, .00F, 0.0F, .50F, {0.638F, 0.653F, 0.645F}, 0x404448, 0x808080, 6.5F},
    {"platinum",      'n', .05F, 1.00F, .66F, .30F, 0.0F, .50F, {0.765F, 0.730F, 0.676F}, 0x6A5A44, 0x8A7050, 4.25F},
    {"meteorite",     'w', .10F, 1.00F, .70F, .12F, 0.0F, .50F, {0.595F, 0.569F, 0.532F}, 0x4A3A2A, 0x33281F, 4.5F},
};
geo::Vec3 v(Float3 p) { return {p.x, p.y, p.z}; }
Float3 f(geo::Vec3 p) { return {p.x, p.y, p.z}; }
constexpr std::uint32_t kMetal = 0U, kStriped = 1U, kRock = 2U;
} // namespace

std::vector<std::string> native_metal_names() { std::vector<std::string> out; for (const Kind& k : K) out.emplace_back(k.name); return out; }

bool NativeMetal::grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error) {
    const auto it = std::find_if(std::begin(K), std::end(K), [&](const Kind& k) { return name == k.name; });
    if (it == std::end(K)) { std::string known; for (const Kind& k : K) known += std::string(known.empty() ? "" : ", ") + k.name; set_error(error, "no metal is called '" + name + "'; there are " + known); return false; }
    const Kind& k = *it; Dials& d = d_; form_ = k.form; film_ = film; salt_ = (seed * 1291U + 77U) & 0xFFFFFU; for (const char c : name) salt_ = (salt_ * 31U + static_cast<std::uint32_t>(c)) & 0xFFFFFU;
    d.size = k.size; d.grain = k.grain; d.polish = k.polish; d.tarnish = k.tarnish; d.rock = k.rock; d.flat = k.flat; d.color = k.color; d.tarnished = hex(k.tarnished); d.stone = hex(k.stone); d.hardness = k.hardness;
    if (!take_number(settings, "size", d.size, 0.01F, 3, error) || !take_number(settings, "amount", d.amount, 0.1F, 3, error) || !take_number(settings, "grain", d.grain, 0.3F, 3, error) || !take_number(settings, "polish", d.polish, 0, 1, error) || !take_number(settings, "tarnish", d.tarnish, 0, 1, error) || !take_number(settings, "rock", d.rock, 0, 2, error) ||
        !take_number(settings, "steps", d.steps, 0, 2, error) || !take_number(settings, "pits", d.pits, 0, 2, error) || !take_number(settings, "flat", d.flat, 0, 1, error) || !take_number(settings, "hardness", d.hardness, 1, 10, error) || !take_color(settings, "metal_color", d.color, error) || !take_color(settings, "tarnish_color", d.tarnished, error) || !take_color(settings, "rock_color", d.stone, error)) return false;
    R_ = 0.5F * d.size; switch (form_) { case 'b': case 'l': branches(); break; case 'h': crystals(); break; case 'm': case 's': mass(); break; case 'd': drops(); break; default: break; } return true;
}

float NativeMetal::stone(Float3 p) const noexcept {
    if (d_.rock <= 0.0F || (form_ != 'b')) return 9.0F; const float s = 0.62F * std::sqrt(d_.rock); const Float3 q = p * (1.0F / R_); const Float3 c{q.x / (0.95F * s), (q.y - 0.52F * s) / (0.80F * s), q.z / (0.72F * s)};
    float d = length3(c) - 1.0F; if (std::abs(d) > 0.6F) return d * 0.4F * R_; d += 0.55F * (clouds3(q * 2.2F, salt_ + 3U) - 0.45F) + 0.16F * (clouds3(q * 7.0F, salt_ + 5U) - 0.5F);
    for (int i = 0; i < 9; ++i) { const float y = 1.0F - 2.0F * (static_cast<float>(i) + 0.5F) / 9.0F, a = 2.4F * static_cast<float>(i) + chance(salt_ + static_cast<std::uint32_t>(i)), w = std::sqrt(1.0F - y * y); d = std::max(d, c.x * w * std::cos(a) + c.y * y + c.z * w * std::sin(a) - 0.80F - 0.12F * chance(salt_ + 40U + static_cast<std::uint32_t>(i)) + 0.05F * clouds3(q * 6.0F, salt_ + 9U)); } // broken faces
    return std::max(d * s * 0.6F, -q.y) * R_;
}

// Branches grow from tips, along the axes of one crystal, mostly within a sheet
void NativeMetal::branches() {
    Rolls r{salt_ + 11U}; const bool leaf = form_ == 'l'; struct Tip { Float3 at, way; float w; int age; }; std::vector<Tip> tips; Crowd crowd; const float unit = (leaf ? 0.050F : 0.034F) * R_ * d_.grain; const Float3 heart{0.0F, leaf ? 1.0F * R_ : 0.55F * R_, 0.0F};
    const auto surface = [&](Float3 from, Float3 way) { float far = 0.0F; for (int i = 0; i < 60 && stone(from + way * far) < 0.0F; ++i) far += 0.03F * R_; return from + way * far; };
    const int seeds = leaf ? 7 : static_cast<int>(26.0F * d_.amount); for (int i = 0; i < seeds; ++i) {
        const float a = r() * kTurn, y = leaf ? r(-1.0F, 1.0F) : r(-0.2F, 1.0F); const Float3 way = unit3({std::cos(a), y, std::sin(a) * (leaf ? 0.4F : 0.8F)}); const Float3 at = d_.rock > 0.0F && !leaf ? surface({0.0F, 0.45F * R_, 0.0F}, way) : heart + way * (0.1F * R_); tips.push_back({at, unit3(way + Float3{0, leaf ? 0.0F : 0.5F, 0}), unit * r(0.9F, 1.3F), 0});
    }
    // Lobes and arms: the metal fills them unevenly
    struct Lobe { Float3 at; float r; }; std::vector<Lobe> lobes; const int arms = leaf ? 5 : 6; for (int a = 0; a < arms; ++a) {
        const float side = (static_cast<float>(a) + 0.5F) / static_cast<float>(arms) * 2.0F - 1.0F; Float3 p{0.45F * side, leaf ? 1.0F : 0.62F, r(-0.10F, 0.14F)}, way = unit3({1.0F * side + r(-0.5F, 0.5F), leaf ? r(-1.0F, 1.0F) : r(0.1F, 1.3F), r(-0.25F, 0.25F)}); float w = leaf ? r(0.30F, 0.42F) : r(0.28F, 0.40F); const int length = 3 + static_cast<int>(r() * 5.0F);
        for (int i = 0; i < length; ++i) { lobes.push_back({p, w}); way = unit3(way + Float3{r(-0.6F, 0.6F), r(-0.5F, 0.6F), r(-0.2F, 0.2F)}); p = p + way * (0.70F * w); w *= r(0.80F, 1.02F); }
    }
    const int count = static_cast<int>((film_ ? 9000.0F : 4800.0F) * d_.amount / std::max(0.4F, d_.grain * d_.grain)); const Float3 sheet = unit3({0.25F, 0.1F, 1.0F}); int made = 0;
    for (int tries = 0; made < count && tries < count * 24 && !tips.empty(); ++tries) {
        const auto pick = std::min(tips.size() - 1U, static_cast<std::size_t>(static_cast<float>(tips.size()) * std::pow(r(), 0.60F))); const Tip t = tips[pick]; // young ones first
        Float3 way = t.way + Float3{r(-1, 1), r(-1, 1), r(-1, 1)} * (r() < 0.25F ? 1.3F : 0.45F); way = way - sheet * (dot3(way, sheet) * (0.35F + 0.6F * d_.flat)) + Float3{0, leaf ? 0.0F : 0.10F, 0}; way = unit3(way); const float w = std::max(t.w * r(0.90F, 1.06F), 0.45F * unit); const Float3 at = t.at + way * (1.15F * w); const Float3 q = at * (1.0F / R_);
        if (q.y < 0.03F || !crowd.room(at, w, leaf ? 0.40F : 0.34F)) continue; if (stone(at) < -0.3F * w) continue;
        float shape = 9.0F; for (const Lobe& l : lobes) shape = std::min(shape, length3(Float3{q.x - l.at.x, q.y - l.at.y, (q.z - l.at.z) * 1.35F}) / l.r); if (!leaf) shape = std::min(shape, 0.80F + 12.0F * std::max(0.0F, stone(at) / R_ - 0.03F) + 1.2F * std::max(0.0F, 0.42F - q.y)); shape += 1.1F * (clouds3(q * 3.4F, salt_ + 13U) - 0.42F);
        if (shape > 1.0F) continue;
        crowd.add(at, w); ++made; tips.push_back({at, way, w, t.age + 1}); if (tips.size() > 2600U) tips.erase(tips.begin(), tips.begin() + 200);
        Solid s; s.at = at; s.code = static_cast<std::uint32_t>(r() * 4.0e9F); s.part = kMetal; const float turned = leaf ? 1.4F : 0.5F; s.y = unit3(way + Float3{r(-1, 1), r(-1, 1), r(-1, 1)} * turned); s.x = unit3(cross3(s.y, Float3{r(-0.4F, 0.4F), 0.3F, 1.0F})); s.z = cross3(s.x, s.y);
        if (leaf) { s.shape = r() < 0.30F ? 'o' : 'b'; s.half = s.shape == 'b' ? Float3{w * r(0.7F, 1.6F), w * r(0.8F, 1.9F), w * r(0.10F, 0.24F)} * 1.25F : Float3{w, w, w} * r(0.6F, 1.1F); }
        else { s.shape = r() < 0.72F ? 'o' : 'b'; const float thin = r() < 0.3F ? 0.35F : 0.8F; s.half = Float3{w * r(0.60F, 1.25F), w * r(1.1F, 2.1F), w * thin * r(0.7F, 1.0F)} * 1.15F; }
        solids_.push_back(s);
        // Buds on the branch
        if (r() < 0.6F) { Solid bud = s; const Float3 out = unit3({r(-1, 1), r(-1, 1), r(-1, 1)}); bud.at = at + out * (0.85F * w); bud.half = s.half * r(0.35F, 0.62F); bud.code = static_cast<std::uint32_t>(r() * 4.0e9F); bud.y = unit3(s.y + out * 0.6F); bud.x = unit3(cross3(bud.y, s.z)); bud.z = cross3(bud.x, bud.y); if (bud.at.y > 0.02F * R_) solids_.push_back(bud); }
    }
    // Bits of rock caught in the branches
    if (!leaf && d_.rock > 0.0F && d_.rock < 0.95F) { const std::size_t all = solids_.size(); for (int i = 0; i < static_cast<int>(60.0F * d_.rock) && all > 0U; ++i) { const Solid& on = solids_[std::min(all - 1U, static_cast<std::size_t>(r() * static_cast<float>(all)))]; if (on.at.y > 1.35F * R_ && r() < 0.6F) continue; Solid s; s.shape = 'c'; s.part = kRock; const float w = R_ * 0.022F * std::pow(4.6F, std::pow(r(), 2.6F)); s.half = {w * r(0.8F, 1.3F), w * r(0.7F, 1.2F), w * r(0.5F, 0.9F)}; s.at = on.at + Float3{0, 0, 0.3F * w}; s.y = unit3({r(-1, 1), r(-1, 1), r(-1, 1)}); s.x = unit3(cross3(s.y, {0.2F, 0.3F, 1.0F})); s.z = cross3(s.x, s.y); s.code = static_cast<std::uint32_t>(r() * 4.0e9F); if (s.at.y > 0.5F * w) solids_.push_back(s); } }
}

// Octahedra whose faces grew at the rims first, so that they step down towards the middle
void NativeMetal::crystals() {
    Rolls r{salt_ + 17U}; Crowd crowd; const auto add = [&](Float3 at, float w, char shape, Float3 up) { Solid s; s.at = at; s.shape = shape; s.code = static_cast<std::uint32_t>(r() * 4.0e9F); s.half = shape == 'b' ? Float3{w * r(0.7F, 1.3F), w * r(0.8F, 1.4F), w * r(0.10F, 0.25F)} : Float3{w, w, w}; s.y = unit3(up + Float3{r(-1, 1), r(-1, 1), r(-1, 1)} * 0.55F); s.x = unit3(cross3(s.y, {r(-1, 1), 0.2F, r(0.2F, 1.0F)})); s.z = cross3(s.x, s.y); solids_.push_back(s); crowd.add(at, 0.8F * w); };
    struct Big { Float3 at; float w; }; const float g = d_.grain; std::vector<Big> bigs{{{0.12F, 1.52F, 0.10F}, 0.36F}, {{-0.42F, 1.10F, 0.15F}, 0.33F}, {{0.05F, 1.02F, 0.18F}, 0.24F}, {{-0.16F, 0.76F, 0.22F}, 0.27F}, {{0.36F, 0.98F, 0.02F}, 0.24F}, {{0.62F, 0.88F, 0.06F}, 0.20F}, {{0.28F, 0.62F, 0.16F}, 0.22F}};
    for (const Big& b : bigs) { const Float3 at{(b.at.x + r(-0.05F, 0.05F)) * R_, (b.at.y + r(-0.05F, 0.05F)) * R_, (b.at.z + r(-0.05F, 0.05F)) * R_}; add(at, b.w * R_ * g * r(0.9F, 1.08F), 'h', unit3({b.at.x, 0.8F, 0.4F})); }
    for (std::size_t i = 0; i < bigs.size(); ++i) { const Float3 from = solids_[i].at, to{0.10F * R_, 0.55F * R_, 0.0F}; const float far = length3(to - from); for (float t = 0.55F * bigs[i].w * R_; t < far; t += 0.075F * R_) add(from + (to - from) * (t / far) + Float3{r(-1, 1), r(-1, 1), r(-1, 1)} * (0.045F * R_), r(0.07F, 0.13F) * R_ * g, r() < 0.5F ? 'o' : 'h', {r(-1, 1), 0.5F, r(-1, 1)}); } // they hang together
    const int small = static_cast<int>(230.0F * d_.amount); for (int i = 0, tries = 0; i < small && tries < small * 40; ++tries) { const float low = std::pow(r(), 1.6F), y = 0.10F + 1.1F * low, a = r() * kTurn, wide = (0.62F - 0.35F * low) * std::sqrt(r()); const float w = r(0.045F, 0.13F) * g * (1.2F - 0.5F * low) * R_; const Float3 at{(wide * std::cos(a) + 0.05F) * R_, y * R_, 0.7F * wide * std::sin(a) * R_}; if (!crowd.room(at, w, 0.42F)) continue; add(at, w, r() < 0.35F ? 'h' : r() < 0.6F ? 'b' : 'o', {std::cos(a), 0.3F, std::sin(a)}); ++i; }
}

// Blocks with striped faces, crowded over a lump; spikes: long blades at one end
void NativeMetal::mass() {
    Rolls r{salt_ + 23U}; Crowd crowd; const bool spikes = form_ == 's'; const auto body = [&](Float3 way) { const float bulge = 1.0F + 0.45F * (clouds3(way * 1.6F, salt_ + 25U) - 0.45F) + 0.16F * (clouds3(way * 5.0F, salt_ + 27U) - 0.5F); return spikes ? Float3{way.x * 0.62F * bulge - 0.25F, 0.36F + way.y * 0.34F * bulge, way.z * 0.46F * bulge} : Float3{way.x * 1.0F * bulge, 0.60F + way.y * 0.60F * bulge, way.z * 0.75F * bulge}; };
    { Solid core; core.shape = 'd'; core.part = kMetal; core.at = Float3{spikes ? -0.25F : 0.0F, spikes ? 0.36F : 0.60F, 0.0F} * R_; core.x = {1, 0, 0}; core.y = {0, 1, 0}; core.z = {0, 0, 1}; core.half = (spikes ? Float3{0.48F, 0.25F, 0.34F} : Float3{0.80F, 0.46F, 0.58F}) * R_; core.code = 1U; solids_.push_back(core); }
    if (spikes) for (int i = 0, n = static_cast<int>(9.0F * d_.amount + 0.5F); i < n; ++i) { Solid s; s.shape = 's'; s.part = kStriped; const float side = (static_cast<float>(i) + 0.5F) / static_cast<float>(n) - 0.5F; s.y = unit3({0.75F + r(-0.45F, 0.35F), 0.75F + r(-0.45F, 0.5F), 1.6F * side + r(-0.2F, 0.2F)}); const float l = R_ * r(0.38F, 0.86F), w = l * r(0.15F, 0.23F); s.half = {w, l, w * r(0.6F, 0.9F)}; s.at = Float3{0.02F + r(-0.15F, 0.15F), 0.46F, 0.45F * side} * R_ + s.y * (0.72F * l); s.x = unit3(cross3(s.y, {r(-1, 1), r(-1, 1), r(-1, 1)})); s.z = cross3(s.x, s.y); s.code = static_cast<std::uint32_t>(r() * 4.0e9F); solids_.push_back(s); }
    for (const auto& [count, small, large] : {std::tuple{70.0F, 0.085F, 0.13F}, {420.0F, 0.045F, 0.080F}, {film_ ? 5200.0F : 3000.0F, 0.020F, 0.042F}}) for (int i = 0, misses = 0; i < static_cast<int>(count * d_.amount) && misses < 500;) {
        ++misses; const float y = r(-1, 1), a = r() * kTurn, w0 = std::sqrt(1.0F - y * y); const Float3 way{w0 * std::cos(a), y, w0 * std::sin(a)}, at = body(way) * R_; const float w = R_ * d_.grain * r(small, large); if (at.y < 0.5F * w || !crowd.room(at, w, 0.62F)) continue; crowd.add(at, w); misses = 0; ++i;
        Solid s; s.shape = 'b'; s.part = kStriped; s.at = at; s.y = unit3(way + Float3{r(-1, 1), r(-1, 1), r(-1, 1)} * 1.1F); s.x = unit3(cross3(s.y, {r(-1, 1), r(-1, 1), r(-1, 1)})); s.z = cross3(s.x, s.y); s.half = {w * r(0.8F, 1.1F), w * r(0.8F, 1.3F), w * r(0.7F, 1.1F)}; s.code = static_cast<std::uint32_t>(r() * 4.0e9F); solids_.push_back(s);
    }
}

void NativeMetal::drops() {
    Rolls r{salt_ + 29U}; Crowd crowd; for (int i = 0, tries = 0; i < static_cast<int>(9.0F * d_.amount + 0.5F) && tries < 4000; ++tries) { const float w = R_ * d_.grain * r(0.20F, 0.33F), a = r() * kTurn, far = R_ * 0.95F * std::sqrt(r()); const Float3 at{far * std::cos(a), 0.62F * w, 0.75F * far * std::sin(a)}; if (!crowd.room({at.x, 0, at.z}, w, 0.97F)) continue; crowd.add({at.x, 0, at.z}, w); ++i; Solid s; s.shape = 'd'; s.at = at; s.x = {1, 0, 0}; s.y = {0, 1, 0}; s.z = {0, 0, 1}; s.half = {w, 0.62F * w, w * r(0.88F, 1.0F)}; s.code = static_cast<std::uint32_t>(r() * 4.0e9F); solids_.push_back(s); }
}

float NativeMetal::nugget(Float3 p, bool worn) const noexcept {
    const Float3 q = p * (1.0F / R_); float d = 9.0F; const auto join = [&](float b) { const float k = 0.42F, h = std::max(k - std::abs(d - b), 0.0F) / k; d = std::min(d, b) - 0.25F * k * h * h; };
    for (int i = 0; i < 5; ++i) { const auto c = [&](std::uint32_t n) { return chance(salt_ + 100U + static_cast<std::uint32_t>(i) * 8U + n); }; const Float3 m{(static_cast<float>(i) - 2.0F) * 0.30F + 0.25F * (c(0) - 0.5F), 0.50F + 0.40F * (c(1) - 0.5F), 0.40F * (c(2) - 0.5F)}; join(length3(q - m) - 0.30F - 0.16F * c(3)); }
    d += 0.15F * (clouds3(q * 2.4F, salt_ + 31U) - 0.45F); d = std::max(d, -q.y - 0.02F); if (worn || d < -0.25F || d > 0.1F) return d * R_ * 0.8F;
    // Pits: grains of other minerals that fell out, crowded in some places
    const float crowd = clouds3(q * 1.9F, salt_ + 33U), big = clouds3(q * 5.0F, salt_ + 35U), fine = clouds3(q * 13.0F, salt_ + 37U), deep = soft(0.645F - 0.13F * d_.pits, 0.70F - 0.13F * d_.pits, 0.55F * big + 0.45F * crowd + 0.18F * (fine - 0.5F)) * 0.085F + soft(0.70F - 0.05F * d_.pits, 0.76F - 0.05F * d_.pits, fine + 0.22F * (crowd - 0.5F)) * 0.040F;
    return (d + std::min(1.0F, d_.pits * 3.0F) * deep * (0.75F + 0.5F * noise3(q * 30.0F, salt_ + 39U))) * R_ * 0.8F;
}

Float3 NativeMetal::metal_color(Float3 p, float open, std::uint32_t code) const {
    const Float3 q = p * (1.0F / R_); const float hidden = soft(0.75F, 0.15F, open), patch = soft(0.45F, 0.75F, clouds3(q * 5.0F, salt_ + 41U)), t = std::min(0.95F, d_.tarnish * (0.25F + 1.4F * hidden + 1.1F * patch)); return mix(d_.color, d_.tarnished, t) * (0.90F + 0.14F * chance(code + 3U));
}
PlantInside NativeMetal::inside(Float3 p) const { if (form_ == 'b' && stone(p) < 0.0F) return {d_.stone * (0.8F + 0.3F * noise3(p * (20.0F / R_), salt_)), true}; return {d_.color * (0.85F + 0.15F * noise3(p * (20.0F / R_), salt_)), true, true}; }

void NativeMetal::build(Builder& b, int level) const {
    if (form_ == 'w') { slab(b, level); return; }
    const float step = R_ * (film_ ? 0.010F : 0.020F) * static_cast<float>(1 << (level + (level > 1 ? 1 : 0))); const Float3 low{-1.7F * R_, -0.05F * R_, -1.5F * R_}, high{1.7F * R_, 2.5F * R_, 1.5F * R_};
    const bool field = form_ == 'n' || (form_ == 'b' && d_.rock > 0.0F); OpenLight light(low, high, 0.028F * R_); const auto solid = [&](Float3 p) { return form_ == 'n' ? nugget(p, false) : stone(p); };
    if (field) light.fill([&](Float3 p) { return solid(p) < 0.0F; }); for (const Solid& s : solids_) { const float w = std::min({s.half.x, s.half.y, s.half.z}); light.rod(s.at, s.y, std::max(0.0F, s.half.y - 0.6F * w), 0.8F * std::max(w, 0.5F * s.half.x), 2U); }
    const float tile = 0.7F * R_;
    if (field) {
        geo::ProceduralShape shape; shape.min = v(low); shape.max = v(high); shape.distance = [&](geo::Vec3 p) { return solid(f(p)); }; shape.look = [](geo::Vec3, geo::Vec3) { return geo::SurfaceLook{}; }; shape.steady = form_ == 'n' && level < 2; const geo::PolygonMesh mesh = geo::build_polygons(shape, form_ == 'n' ? 0.8F * step : 1.3F * step, 6U);
        std::vector<Corner> points(mesh.positions.size()); geo::build_detail::for_slices(static_cast<int>((points.size() + 511U) / 512U), 6U, [&](int block) { for (std::size_t i = static_cast<std::size_t>(block) * 512U; i < std::min(points.size(), (static_cast<std::size_t>(block) + 1U) * 512U); ++i) {
            Corner& c = points[i]; c.p = f(mesh.positions[i]); c.n = f(mesh.normals[i]); c.l = light.at(c.p, c.n); const Float3 q = c.p * (1.0F / R_); const float cloud = clouds3(q * 4.0F, salt_ + 45U), fine = clouds3(q * 15.0F, salt_ + 47U);
            if (form_ == 'n') { const float deep = soft(0.012F, 0.035F, (nugget(c.p, false) - nugget(c.p, true)) / R_); c.c = mix(metal_color(c.p, c.l, 5U), d_.tarnished, 0.45F * deep); }
            else c.c = d_.stone * (0.72F + 0.30F * cloud + 0.20F * fine) * 2.0F;
        } });
        std::vector<Gather> out, dirt; for (int i = 0; i < 3; ++i) { out.push_back({b.parts[form_ == 'n' ? kMetal : kRock], {}}); dirt.push_back({b.parts[kRock], {}}); }
        for (std::size_t i = 0; i + 2U < mesh.triangles.size(); i += 3U) {
            Three t{points[mesh.triangles[i]], points[mesh.triangles[i + 1U]], points[mesh.triangles[i + 2U]]}; const Float3 n = cross3(t[1].p - t[0].p, t[2].p - t[0].p), a{std::abs(n.x), std::abs(n.y), std::abs(n.z)}; const std::size_t way = a.x > a.y && a.x > a.z ? 0U : a.y > a.z ? 1U : 2U; for (Corner& c : t) { c.u = (way == 0U ? c.p.z : c.p.x) / tile; c.v = (way == 1U ? c.p.z : c.p.y) / tile; }
            if (form_ != 'n') { out[way].add(t, 1.0F); continue; }
            split_by(t, [&](Float3 p) { return 0.026F * R_ - (nugget(p, false) - nugget(p, true)); }, 0.7F * step, false, [&](Three k, bool pit) { if (!pit) { out[way].add(k, 1.0F); return; } for (Corner& c : k) { const float w = clouds3(c.p * (9.0F / R_), salt_ + 49U); c.c = mix(d_.stone, hex(0x4A3A26), soft(0.35F, 0.65F, w)) * (0.8F + 0.7F * w) * 1.5F; } dirt[way].add(k, 1.0F); }); // what fills the pits
        }
    }
    // Far away fewer, larger pieces stand for all of them
    const float melted = form_ == 'b' ? 0.45F : form_ == 'l' ? 0.22F : 0.0F; // branches have soft edges
    const std::array<float, 4> shares{1.0F, 0.85F, 0.36F, 0.12F}, grown{1.0F, 1.04F, 1.35F, 1.9F}; const auto far = static_cast<std::size_t>(std::clamp(level, 0, 3)); const auto put_in = [&](Builder& b, const Solid& s, const std::vector<Float3>& ring, Float3 n, float shade = 1.0F) {
        auto& to = b.parts[s.part]; Float3 mid{0, 0, 0}; for (const Float3& p : ring) mid = mid + p; mid = mid * (1.0F / static_cast<float>(ring.size())); if (mid.y < 0.0F) return; const Float3 u = unit3(cross3(n, std::abs(dot3(n, s.y)) < 0.9F ? s.y : s.x)), w = cross3(n, u); const std::uint32_t h = mix_bits(s.code + static_cast<std::uint32_t>(floor_int(n.x * 50.0F) * 31 + floor_int(n.y * 50.0F) * 57 + floor_int(n.z * 50.0F) * 113)); const float du = chance(h), dv = chance(h + 1U); const float open = light.at(mid, n, 1.0F) * shade; const auto first = static_cast<std::uint32_t>(to.vertices.size());
        const float t = s.part == kStriped ? 1.0F / (R_ * 0.55F) : 1.0F / tile;
        for (const Float3& p : ring) { const Float3 color = s.part == kRock ? d_.stone * (1.5F + 0.6F * chance(s.code + 7U)) : metal_color(p, open, s.code); const Float3 out = p - s.at; const Float3 m = melted > 0.0F && s.part == kMetal ? unit3(n * (1.0F - melted) + unit3(s.x * (dot3(out, s.x) / s.half.x) + s.y * (dot3(out, s.y) / s.half.y) + s.z * (dot3(out, s.z) / s.half.z)) * melted) : n; to.vertices.push_back({p.x, p.y, p.z, pack_normal(m), dot3(p - s.at, u) * t + du, dot3(p - s.at, w) * t + dv, pack_color(color, 0.0F), byte_of(std::clamp(open, 0.0F, 1.0F))}); }
        for (std::uint32_t i = 2; i < ring.size(); ++i) { const Float3 c = cross3(ring[i - 1U] - ring[0], ring[i] - ring[0]); if (dot3(c, n) > 0.0F) to.indices.insert(to.indices.end(), {first, first + i - 1U, first + i}); else to.indices.insert(to.indices.end(), {first, first + i, first + i - 1U}); }
    };
    in_blocks(b, solids_.size(), [&](Builder& b, std::size_t index) {
        Solid s = solids_[index]; const auto put = [&](const Solid& of, const std::vector<Float3>& ring, Float3 n, float shade = 1.0F) { put_in(b, of, ring, n, shade); }; const bool large = s.shape == 'd' || s.shape == 's' || std::max({s.half.x, s.half.y, s.half.z}) > 0.12F * R_; if (!large) { if (chance(s.code + 11U) > shares[far]) return; s.half = s.half * grown[far]; } Rolls r{s.code}; const auto world = [&](Float3 q) { return s.at + s.x * q.x + s.y * q.y + s.z * q.z; }; const auto turn = [&](Float3 q) { return s.x * q.x + s.y * q.y + s.z * q.z; };
        if (s.shape == 'd') { // a drop, or the lump under crowded blocks
            const int n = std::max(8, (film_ ? 96 : 56) >> level), m = n / 2; auto& to = b.parts[s.part]; const auto first = static_cast<std::uint32_t>(to.vertices.size()); for (int j = 0; j <= m; ++j) for (int i = 0; i <= n; ++i) { const float a = kTurn * static_cast<float>(i) / static_cast<float>(n), e = 0.5F * kTurn * static_cast<float>(j) / static_cast<float>(m), dent = 1.0F + 0.05F * (noise3({std::cos(a) * std::sin(e) * 1.5F + 7.0F, std::cos(e) * 1.5F, std::sin(a) * std::sin(e) * 1.5F}, s.code & 0xFFFFU) - 0.5F); const Float3 q{std::cos(a) * std::sin(e), std::cos(e), std::sin(a) * std::sin(e)}, p = world(Float3{q.x * s.half.x, q.y * s.half.y, q.z * s.half.z} * dent), g = unit3(turn({q.x / s.half.x, q.y / s.half.y, q.z / s.half.z})); const float open = light.at(p, g, 2.2F); to.vertices.push_back({p.x, p.y, p.z, pack_normal(g), 3.0F * static_cast<float>(i) / static_cast<float>(n), 1.5F * static_cast<float>(j) / static_cast<float>(m), pack_color(metal_color(p, 1.0F, s.code), 0.0F), byte_of(open)}); }
            for (int j = 0; j < m; ++j) for (int i = 0; i < n; ++i) { const auto k = first + static_cast<std::uint32_t>(j * (n + 1) + i), o = static_cast<std::uint32_t>(n + 1); to.indices.insert(to.indices.end(), {k, k + 1U, k + o, k + 1U, k + o + 1U, k + o}); } return;
        }
        if (s.shape == 'h' && level < 3) {
            const float w = s.half.x; for (int k = 0; k < 8; ++k) {
                const Float3 e{(k & 1) != 0 ? -1.0F : 1.0F, (k & 2) != 0 ? -1.0F : 1.0F, (k & 4) != 0 ? -1.0F : 1.0F}, n = turn(e * 0.57735F); std::array<Float3, 3> c{world({e.x * w, 0, 0}), world({0, e.y * w, 0}), world({0, 0, e.z * w})}; const Float3 mid = (c[0] + c[1] + c[2]) * (1.0F / 3.0F); const int steps = d_.steps <= 0.0F || r() < 0.12F ? 0 : std::max(2, static_cast<int>((film_ ? 8.0F : 6.0F) * r(0.7F, 1.2F))); float share = 1.0F, down = 0.0F; const float deep = 0.42F * w * d_.steps * r(0.5F, 1.0F); const Float3 slide = (c[0] - mid) * r(-0.10F, 0.10F) + (c[1] - mid) * r(-0.10F, 0.10F);
                // Three corners, each cut a little, on every step
                const auto ring = [&](float a, float z) { std::array<Float3, 6> o{}; for (std::size_t i = 0; i < 3U; ++i) { const Float3 p = mid + slide * (1.0F - a) + (c[i] - mid) * a - n * z, before = mid + slide * (1.0F - a) + (c[(i + 2U) % 3U] - mid) * a - n * z, after = mid + slide * (1.0F - a) + (c[(i + 1U) % 3U] - mid) * a - n * z; const float cut = 0.07F + 0.10F * (1.0F - a); o[2U * i] = p + (before - p) * cut; o[2U * i + 1U] = p + (after - p) * cut; } return o; };
                auto outer = ring(1.0F, 0.0F); for (int i = 0; i < steps; ++i) { const float to = share - (i == 0 ? r(0.10F, 0.24F) : r(0.05F, 0.80F / static_cast<float>(steps))); if (to < 0.12F) break; const auto edge = ring(to, down); const float dark = 1.0F - 0.45F * down / (0.30F * w + 1.0e-6F); const float lower = down + deep / static_cast<float>(steps); const auto base = ring(to - 0.02F, lower); for (std::size_t j = 0; j < 6U; ++j) { const std::size_t j2 = (j + 1U) % 6U; put(s, {outer[j], outer[j2], edge[j2], edge[j]}, n, dark); Float3 wall = cross3(edge[j2] - edge[j], base[j] - edge[j]); if (length3(wall) < 1.0e-14F) continue; wall = unit3(wall); if (dot3(wall, (edge[j] + edge[j2]) * 0.5F - mid) > 0.0F) wall = wall * -1.0F; put(s, {edge[j], edge[j2], base[j2], base[j]}, wall, 0.7F * dark); } outer = base; share = to - 0.02F; down = lower; }
                put(s, std::vector<Float3>(outer.begin(), outer.end()), n, 1.0F - 0.45F * down / (0.30F * w + 1.0e-6F));
            }
            for (int k = 0; k < 6; ++k) { const float g = (k & 1) != 0 ? -1.0F : 1.0F; const Float3 a = k < 2 ? Float3{g, 0, 0} : k < 4 ? Float3{0, g, 0} : Float3{0, 0, g}, p = k < 2 ? Float3{0, 1, 0} : k < 4 ? Float3{0, 0, 1} : Float3{1, 0, 0}, q = cross3(a, p); std::vector<Float3> ring; const float cut = 0.07F; for (const auto& [i, j] : {std::pair{1.0F, 0.0F}, {0.0F, 1.0F}, {-1.0F, 0.0F}, {0.0F, -1.0F}}) ring.push_back(world((a * (1.0F - cut) + p * (i * cut) + q * (j * cut)) * w)); put(s, ring, turn(a)); } // blunt corners
            return;
        }
        std::vector<std::array<float, 4>> planes; const auto side = [&](Float3 n, float far) { const float l = length3(n); planes.push_back({n.x / l, n.y / l, n.z / l, far / l}); }; const Float3 h = s.half; // `far`: where n.x = far, in shares of the half widths
        if (s.shape == 'o' || s.shape == 'h') { for (int k = 0; k < 8; ++k) side({((k & 1) != 0 ? -1.0F : 1.0F) / h.x, ((k & 2) != 0 ? -1.0F : 1.0F) / h.y, ((k & 4) != 0 ? -1.0F : 1.0F) / h.z}, r(0.88F, 1.12F)); for (int k = 0; k < 6; ++k) { const float g = (k & 1) != 0 ? -1.0F : 1.0F; side(k < 2 ? Float3{g / h.x, 0, 0} : k < 4 ? Float3{0, g / h.y, 0} : Float3{0, 0, g / h.z}, r(0.62F, 0.92F)); } }
        else if (s.shape == 'b') { for (int k = 0; k < 6; ++k) { const float g = (k & 1) != 0 ? -1.0F : 1.0F; side(k < 2 ? Float3{g / h.x, r(-0.08F, 0.08F) / h.y, 0} : k < 4 ? Float3{r(-0.08F, 0.08F) / h.x, g / h.y, 0} : Float3{0, 0, g / h.z}, 0.82F); } for (int k = 0; k < 4; ++k) if (r() < 0.65F) { const Float3 n{(k & 1) != 0 ? -1.0F : 1.0F, (k & 2) != 0 ? -1.0F : 1.0F, r() < 0.5F ? 1.0F : -1.0F}; side({n.x / h.x, n.y / h.y, n.z / h.z}, r(1.35F, 2.0F)); } }
        else if (s.shape == 's') { const float lean = r(0.02F, 0.10F); for (int k = 0; k < 6; ++k) { const float a = kTurn * static_cast<float>(k) / 6.0F; side({std::cos(a) / h.x, lean / h.y, std::sin(a) / h.z}, r(0.80F, 1.0F)); } for (int k = 0; k < 3; ++k) { const float a = kTurn * (static_cast<float>(k) / 3.0F + 0.08F); side({0.55F * std::cos(a) / h.x, r(1.4F, 2.6F) / h.y * 0.6F, 0.55F * std::sin(a) / h.z}, 0.95F); } side({0, -1.0F / h.y, 0}, 1.0F); }
        else for (int k = 0; k < 14; ++k) { const float y = 1.0F - 2.0F * (static_cast<float>(k) + 0.5F) / 14.0F, a = 2.4F * static_cast<float>(k) + r(-0.4F, 0.4F), w = std::sqrt(1.0F - y * y); side({w * std::cos(a) / h.x, y / h.y, w * std::sin(a) / h.z}, r(0.66F, 1.0F)); }
        for (const Face& face : faces_of(planes, 4.0F * std::max({h.x, h.y, h.z}))) { std::vector<Float3> ring; for (const Float3& p : face.ring) ring.push_back(world(p)); put(s, ring, turn(face.n)); }
    });
}

// A sawn, etched slice that lies tilted
void NativeMetal::slab(Builder& b, int level) const {
    const float thick = 0.055F * d_.size, tilt = 0.62F; const Float3 X{1, 0, 0}, Y{0, std::sin(tilt), -std::cos(tilt)}, Z{0, std::cos(tilt), std::sin(tilt)}, middle{0, 0.40F * d_.size * std::sin(tilt) + 0.6F * thick, 0}; const int n = std::max(20, (film_ ? 220 : 120) >> level); std::vector<Float2> edge; for (int i = 0; i < n; ++i) {
        const float a = kTurn * static_cast<float>(i) / static_cast<float>(n), c = std::cos(a), s = std::sin(a); float far = std::min({0.52F / std::max(1.0e-4F, std::abs(c)), 0.34F / std::max(1.0e-4F, std::abs(s)), (c > 0 ? 0.50F : 0.70F) / std::max(1.0e-4F, std::abs(c * 0.72F - s * 0.69F))}); const float bite = soft(0.9F, 0.2F, std::abs(a - 5.5F)); far *= 1.0F - 0.30F * bite; far += 0.018F * (noise3({c * 4.0F, s * 4.0F, 1.0F}, salt_ + 51U) - 0.5F) * (0.4F + bite * 2.0F); edge.push_back({c * far * d_.size, s * far * d_.size}); }
    const auto at = [&](Float2 q, float z) { return middle + X * q.x + Y * q.y + Z * z; }; const auto color = pack_color(d_.color, 0.0F); auto& top = b.parts[kStriped]; auto& rim = b.parts[kRock]; const float cut = 0.10F * thick;
    for (const float side : {1.0F, -1.0F}) { const auto first = static_cast<std::uint32_t>(top.vertices.size()); const auto add = [&](Float2 q) { const Float3 p = at(q, side * thick * 0.5F), m = Z * side; top.vertices.push_back({p.x, p.y, p.z, pack_normal(m), q.x / d_.size * 0.92F + 0.5F, 0.5F - q.y / d_.size * 0.92F, color, 255U}); }; add({0, 0}); for (const Float2& q : edge) add({q.x * (1.0F - cut / R_), q.y * (1.0F - cut / R_)}); for (int i = 0; i < n; ++i) { const auto p = first + 1U + static_cast<std::uint32_t>(i), o = first + 1U + static_cast<std::uint32_t>((i + 1) % n); if (side > 0) top.indices.insert(top.indices.end(), {first, p, o}); else top.indices.insert(top.indices.end(), {first, o, p}); } }
    const std::array<std::array<float, 3>, 4> rows{{{0.5F * thick, 1.0F - cut / R_, 0.7F}, {0.5F * thick - cut, 1.0F, 0.3F}, {-0.5F * thick + cut, 1.0F, -0.3F}, {-0.5F * thick, 1.0F - cut / R_, -0.7F}}}; const auto first = static_cast<std::uint32_t>(rim.vertices.size());
    for (const auto& row : rows) for (int i = 0; i <= n; ++i) { const Float2 q = edge[static_cast<std::size_t>(i % n)], e = edge[static_cast<std::size_t>((i + 1) % n)], c = edge[static_cast<std::size_t>((i + n - 1) % n)]; const Float3 m = unit3(X * (e.y - c.y) + Y * (c.x - e.x)), g = unit3(m + Z * row[2]), p = at({q.x * row[1], q.y * row[1]}, row[0]); rim.vertices.push_back({p.x, p.y, p.z, pack_normal(g), 8.0F * static_cast<float>(i) / static_cast<float>(n), row[0] / (0.35F * d_.size), pack_color(d_.stone * 2.0F, 0.0F), 230U}); }
    for (std::uint32_t j = 0; j + 1U < rows.size(); ++j) for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(n); ++i) { const std::uint32_t k = first + j * static_cast<std::uint32_t>(n + 1) + i, o = static_cast<std::uint32_t>(n + 1); rim.indices.insert(rim.indices.end(), {k, k + o, k + 1U, k + 1U, k + o, k + o + 1U}); }
}

std::vector<PlantMaterial> NativeMetal::materials(std::uint32_t size) const {
    std::vector<PlantMaterial> out; const std::uint32_t s = salt_ + 501U; const float T = 0.7F * R_, dull = 1.0F - d_.polish; const float soft_metal = std::clamp((7.0F - d_.hardness) / 6.0F, 0.0F, 1.0F); // quartz dust, Mohs 7, scratches all that is softer
    { // Bare metal: fine scratches, dents, growth lines
        const bool worn = form_ == 'n', smooth = form_ == 'd'; PlantMaterial m = paint_material(size, 0.02F * R_, [&](float u, float w) {
            SurfaceTexel t; const float a = tile_clouds(u, w, 7, 7, s), b = tile_clouds(u, w, 26, 26, s + 3U), dot = tile_noise(u * 220.0F, w * 220.0F, 220, 220, s + 5U); const Cells k = tile_cells(u * 34.0F + 0.8F * (a - 0.5F), w * 34.0F, 34, 34, s + 7U, 0.95F); const float line = tile_noise(u * 6.0F, w * 190.0F, 6, 190, s + 9U);
            t.color = {1, 1, 1}; const float shade = smooth ? 1.0F : 0.93F + 0.10F * (b - 0.5F) + 0.06F * (dot - 0.5F); t.color = Float3{shade, shade, shade}; t.height = R_ * (smooth ? 0.0004F * a : worn ? 0.0045F * a + 0.0016F * b + 0.0004F * dot - 0.004F * (k.code < 0.10F ? soft(0.30F, 0.05F, k.first) : 0.0F) : (form_ == 'h' ? 0.14F : form_ == 'b' || form_ == 'l' ? 0.6F : 0.0F) * (0.010F * a + 0.006F * b) + (form_ == 'h' ? 0.0002F : 0.0006F) * line + 0.0004F * dot);
            t.roughness = std::clamp((smooth ? 0.03F : 0.10F) + 0.55F * dull + 0.10F * (b - 0.5F) + 0.06F * (dot - 0.5F) + (worn ? 0.05F : 0.0F) + 0.13F * soft_metal * soft(0.55F, 0.9F, line), 0.04F, 0.9F); t.metal = 1.0F; return t;
        }, T, T); m.leaf = false; m.wax = 0.0F; m.metal = true; m.ages = false; out.push_back(std::move(m));
    }
    if (form_ == 'w') { // Etched iron: long bands that cross at the angles of an octahedron, fields of fine grain between
        const std::array<float, 3> turn{0.35F, 1.42F, 2.38F}; PlantMaterial m = paint_material(std::max(size, 2048U), 0.004F, [&](float u, float w) {
            SurfaceTexel t; const float bend = 0.010F * (tile_clouds(u, w, 3, 3, s + 11U) - 0.5F); float tone = 0.0F, tilt = 0.0F, line = 0.0F; bool found = false; const float where = tile_clouds(u, w, 4, 4, s + 13U);
            for (std::size_t round = 0; round < 6U && !found; ++round) { // broad bands first, thinner ones later
                const std::size_t g = (round + static_cast<std::size_t>(where * 9.0F)) % 3U; const float x = (u - 0.5F) * std::cos(turn[g]) + (w - 0.5F) * std::sin(turn[g]) + bend, y = -(u - 0.5F) * std::sin(turn[g]) + (w - 0.5F) * std::cos(turn[g]); const float many = (round < 3U ? 21.0F : 44.0F) / d_.grain, p = x * many + 100.0F; const auto lane = static_cast<std::uint32_t>(floor_int(p)); const std::uint32_t h = mix_bits(lane * 131U + static_cast<std::uint32_t>(g) * 7919U + static_cast<std::uint32_t>(round / 3U) * 51787U + s);
                const float length = 2.2F + 4.5F * chance(h), q = y * length + 50.0F + chance(h + 1U); const auto piece = static_cast<std::uint32_t>(floor_int(q)); const std::uint32_t c = mix_bits(h + piece * 977U); if (chance(c) > (round < 3U ? 0.62F : 0.55F)) continue;
                const float half = (round < 3U ? 0.24F : 0.18F) * (0.45F + 1.0F * chance(c + 1U)), end = q - std::floor(q), taper = std::min(1.0F, std::min(end, 1.0F - end) * 9.0F / length * 2.0F), mid = 0.5F + 0.4F * (chance(c + 2U) - 0.5F), off = p - std::floor(p) - mid + 0.03F * (noise3({y * 60.0F, p, 0.0F}, s) - 0.5F); const float wide = half * taper; if (std::abs(off) > wide) continue;
                found = true; tone = 0.22F + 0.90F * chance(c + 3U) + 0.10F * (static_cast<float>(g) - 1.0F); tilt = (chance(c + 4U) - 0.5F) * off / many; line = soft(0.045F, 0.0F, wide - std::abs(off));
            }
            const float fine = tile_noise(u * 420.0F, w * 420.0F, 420, 420, s + 15U), mid = tile_clouds(u, w, 60, 60, s + 17U); const float bright = found ? std::lerp(tone * (0.94F + 0.10F * fine), 1.25F, 0.55F * line) : 0.16F + 0.22F * mid + 0.16F * fine; const float rust = d_.tarnish * soft(0.66F, 0.82F, tile_clouds(u, w, 5, 5, s + 19U) + 0.25F * (mid - 0.5F)); const Float3 c = mix(Float3{bright, bright, bright * 1.02F}, Float3{0.55F, 0.36F, 0.20F}, rust);
            t.color = c; t.height = d_.size * (0.16F * tilt + (found ? 0.0003F : 0.0F) + 0.0004F * line + 0.00012F * fine); t.roughness = std::clamp((found ? 0.24F + 0.30F * (1.05F - tone) : 0.55F) + 0.3F * dull - 0.08F * line + 0.4F * rust, 0.08F, 0.95F); t.metal = 1.0F - 0.8F * rust; return t;
        }, d_.size / 0.92F, d_.size / 0.92F); m.leaf = false; m.wax = 0.0F; m.metal = true; m.ages = false; out.push_back(std::move(m));
    } else { // Stripes: thin steps that lean one way and the other, black and bright by turns
        const float side = 0.55F * R_; PlantMaterial m = paint_material(size, 0.004F, [&](float u, float w) {
            SurfaceTexel t; const int blocks = 5; const int col = floor_int(u * static_cast<float>(blocks)); const std::uint32_t own = mix_bits(static_cast<std::uint32_t>(col) * 31U + s + 21U); const float shift = tile_noise(u * 5.0F, w * 4.0F, 5, 4, s + 23U); const float p = w * 64.0F + (chance(own) < 0.5F ? 0.0F : 0.37F); const float at = p - std::floor(p); const auto lane = static_cast<std::uint32_t>(floor_int(p) % 64); const std::uint32_t c = mix_bits(lane * 577U + (chance(own + 1U) < 0.5F ? 0U : 9176U) + s); const float lean = chance(c) < 0.36F ? (chance(c + 1U) - 0.5F) * 1.5F : (chance(c + 1U) - 0.5F) * 0.10F; const bool plain = shift > 0.60F;
            const float fine = tile_noise(u * 200.0F, w * 200.0F, 200, 200, s + 25U); t.height = side * ((plain ? 0.05F : 1.0F) * lean * (at - 0.5F) / 64.0F + 0.00004F * fine); const float shade = plain ? 0.98F : 0.94F - 0.35F * std::abs(lean) * soft(0.0F, 0.2F, std::abs(lean)); t.color = {shade, shade, shade}; t.roughness = std::clamp(0.05F + 0.55F * dull + 0.05F * fine, 0.04F, 0.9F); t.metal = 1.0F; return t;
        }, side, side); m.leaf = false; m.wax = 0.0F; m.metal = true; m.ages = false; out.push_back(std::move(m));
    }
    { // Rock that the metal grew in; also the earth in the pits and the crust of a meteorite
        PlantMaterial m = paint_material(std::min(size, 1024U), 0.02F * R_, [&](float u, float w) {
            SurfaceTexel t; const float a = tile_clouds(u, w, 5, 5, s + 31U), b = tile_clouds(u, w, 22, 22, s + 33U); const Cells k = tile_cells(u * 40.0F + 1.5F * (b - 0.5F), w * 40.0F, 40, 40, s + 35U, 0.95F); const float bright = 0.5F * (0.80F + 0.25F * (a - 0.5F) + 0.35F * (b - 0.5F) + 0.18F * (k.code - 0.5F)); t.color = {bright, bright, bright}; t.height = R_ * (0.014F * b + 0.007F * k.code * soft(0.6F, 0.2F, k.first)); t.roughness = 0.45F + 0.35F * k.code; return t;
        }, T, T); m.leaf = false; m.wax = 0.1F; m.soak = d_.stone.y > 0.6F ? 0.6F : 0.0F; m.ages = false; out.push_back(std::move(m));
    }
    return out;
}
} // namespace dve::vegetation
