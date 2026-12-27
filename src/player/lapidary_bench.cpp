#include "dve/player/lapidary_bench.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <thread>

#include "dve/render/blackbody.hpp"
#include "dve/transform.hpp"

namespace dve {
namespace {
using lapidary::Machine;
constexpr float kDegrees = 0.017453293F;
// Where things stand on the bench, and where each machine touches a stone (metres; measured on the models)
constexpr Float3 kSaw{-0.78F, 0.0F, 0.0F}, kCab{0.0F, 0.0F, 0.0F}, kFacet{0.70F, 0.0F, 0.0F}, kDops{1.02F, 0.0F, -0.14F};
constexpr Float3 kBlade{0.105F, 0.112F, 0.0F}, kShaft{0.0F, 0.167F, 0.0F}, kLap{-0.115F, 0.19F, -0.02F};
constexpr Float3 kPivot{0.084F, 0.3714F, -0.02F}; constexpr float kLapTop = 0.220F, kQuill = 0.211F; // of the faceting machine, its arm at 45 degrees: where the quill hangs, and from there to the end of its pin
constexpr float kTable = 0.1255F, kWheel = 0.0752F, kBelow = 24.0F * kDegrees; // saw table; radius of a wheel; how far below its middle a stone is held against it
constexpr std::array<float, 8> kWheelAt{-0.148F, -0.193F, -0.238F, 0.148F, 0.193F, 0.238F, -0.281F, 0.281F}; // from coarse to the finest polish
const char* const kParts[] = {"Bench", "DopSet", "Stick", "Laser", "Torch", "Dop", "DopWax", "DopGlue", "Case", "CasePad", "PlateGold", "PlateSilver", "PlateBronze", "PlateStar", "Digit0", "Digit1", "Digit2", "Digit3", "Digit4", "Digit5", "Digit6", "Digit7", "Digit8", "Digit9", "ScaleBody", "ScalePan", "ScaleGlow", "ScaleKey", "ScaleBar", "ScaleDot"};
// The scale (scripts/lapidary/small_parts.py): where it stands, its pan, and the slope with the display and the buttons
constexpr Float3 kScale{0.41F, 0.0F, 0.215F}, kPan{0.0F, 0.036F, -0.018F}, kSlope{0.0F, 0.019F, 0.054F}; const Float3 kSlopeOut{0.0F, 0.90906F, 0.41665F}, kSlopeUp{0.0F, 0.41665F, -0.90906F};
// The display case (scripts/lapidary/small_parts.py): three steps of four cushions, tilted towards the eye
constexpr Float3 kCase{0.12F, 0.0F, 0.0F}; constexpr int kColumns = 4, kRows = 3; constexpr float kColumn = 0.0615F, kDeep = 0.058F, kRise = 0.034F, kLow = 0.030F, kCushion = 0.021F, kLean = 38.0F * kDegrees;
const Float3 kOut{0.0F, std::cos(kLean), std::sin(kLean)};
struct Stand { const char* name; Float3 place; }; const Stand kMachines[] = {{"BenchSaw", kSaw}, {"CabbingMachine", kCab}, {"FacetingMachine", kFacet}};
constexpr std::array<float, 6> kLapRpm{900.0F, 900.0F, 900.0F, 700.0F, 500.0F, 250.0F}; // slower as the grit gets finer

// What the workshop can be lit with. One lamp near the stone needs one shadow map for the whole bench: sharper than those of a sun, and drawn once instead of four times
struct BenchLight { const char *name, *about; float strength, kelvin, white, radius, cone; Float3 at; float sun, sunSize, azimuth, height, room, shine, exposure, contact, uv; }; // room: how dark it is; shine: how bright what stones mirror
constexpr BenchLight kLights[] = {
    {"lamp", "work lamp: clear shadows, true colours", 1.15F, 5000.0F, 5000.0F, 0.016F, 40.0F, {-0.19F, 0.29F, -0.07F}, 0.0F, 0.7F, 0.0F, 45.0F, 0.60F, 0.55F, 0.62F, 0.012F, 0.0F},
    {"window", "window: soft daylight, as buyers look at opal", 0.0F, 6500.0F, 5000.0F, 0.0F, 0.0F, {}, 1.0F, 5.0F, 300.0F, 42.0F, 0.20F, 0.80F, 0.60F, 0.012F, 0.0F},
    {"bulb", "light bulb: warm, wakes the reds", 1.10F, 2700.0F, 3900.0F, 0.030F, 44.0F, {0.18F, 0.29F, -0.06F}, 0.0F, 0.7F, 0.0F, 45.0F, 0.60F, 0.50F, 0.66F, 0.012F, 0.0F},
    {"spot", "spot: one small light in a dark room, for fire and sparkle", 1.90F, 4600.0F, 5000.0F, 0.0025F, 16.0F, {-0.14F, 0.33F, -0.08F}, 0.0F, 0.7F, 0.0F, 45.0F, 0.88F, 0.30F, 0.62F, 0.012F, 0.0F},
    {"uv", "black light: some stones glow", 0.0F, 5000.0F, 5000.0F, 0.0F, 0.0F, {-0.17F, 0.28F, -0.04F}, 0.0F, 0.7F, 0.0F, 45.0F, 0.97F, 0.05F, 0.80F, 0.012F, 3.2F}};

Float3 plus(Float3 a, Float3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Float3 minus(Float3 a, Float3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Float3 cross(Float3 a, Float3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Float3 times(Float3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
Float3 f(geo::Vec3 v) { return {v.x, v.y, v.z}; }
geo::Vec3 v(Float3 a) { return {a.x, a.y, a.z}; }
float ease(float t) { t = std::clamp(t, 0.0F, 1.0F); return t * t * (3.0F - 2.0F * t); }
// The shortest turn that takes a to b
Quaternion turn_to(Float3 a, Float3 b) {
    a = normalize(a); b = normalize(b); const float d = dot(a, b); if (d < -0.9999F) return quaternion_from_axis_angle(std::abs(a.x) < 0.9F ? normalize(Float3{0.0F, a.z, -a.y}) : normalize(Float3{-a.z, 0.0F, a.x}), 3.1415927F);
    return normalize(Quaternion{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 1.0F + d});
}
}

LapidaryBench::LapidaryBench(const LapidaryBenchOptions& options) : options_(options), game_(options.rules, {}, options.seed) {}
LapidaryBench::~LapidaryBench() { for (auto* g : {&growing_, &caseGrowing_}) if (g->valid()) g->wait(); if (best_.valid()) best_.wait(); (void)save(); }

std::unique_ptr<LapidaryBench> LapidaryBench::open(const LapidaryBenchOptions& options, std::string* error) {
    std::unique_ptr<LapidaryBench> b(new LapidaryBench(options)); const auto fail = [&](std::string why) { if (error != nullptr) *error = std::move(why); b->options_.save.clear(); return nullptr; };
    for (const char* name : kParts) {
        auto read = read_dmesh(options.machines / (std::string(name) + ".dmesh")); if (!read) return fail("lapidary: " + (options.machines / (std::string(name) + ".dmesh")).string() + ": " + read.error);
        b->parts_.emplace_back(name, std::make_shared<const CookedPolygonAsset>(std::move(read.asset)));
    }
    for (const Stand& m : kMachines) {
        const auto file = options.machines / (std::string(m.name) + ".dverig"); auto read = read_dverig(file); if (!read) return fail("lapidary: " + file.string() + ": " + read.error + " (docs/LAPIDARY.md says how the machines are made)");
        Rig r; r.name = m.name; r.place = m.place; r.model = std::make_unique<RigInstance>(std::make_shared<const RiggedModelAsset>(std::move(read.asset)));
        for (const char* hidden : {"FacetingMachine_AngleDigits", "FacetingMachine_SpeedDigits", "M_GemAmber"}) (void)r.model->set_part_visible(hidden, false); // live digits, and the player's own stone
        b->rigs_.push_back(std::move(r));
    }
    if (!options.light.empty()) { while (b->light_ < std::size(kLights) && options.light != kLights[b->light_].name) ++b->light_; if (b->light_ == std::size(kLights)) return fail("lapidary: the light is one of " + lights()); }
    std::string why;
    if (!options.save.empty() && std::filesystem::exists(options.save)) {
        std::ifstream in(options.save, std::ios::binary); std::string text{std::istreambuf_iterator<char>(in), {}};
        if (!in || !b->game_.load(text, &why)) return fail("lapidary: " + options.save.string() + ": " + (why.empty() ? "cannot be read" : why)); // never written over by an empty bench
    }
    if (!options.stone.empty() && (b->game_.stone() == nullptr || b->game_.stone()->name != options.stone)) { if (!b->game_.take(options.stone, &why)) return fail("lapidary: " + why); }
    if (b->game_.stone() == nullptr) b->game_.take_next();
    if (b->game_.stone() == nullptr) return fail("lapidary: there are no rough opals among the presets");
    b->grow(true); if (!b->take_grown(true)) return fail("lapidary: " + b->words_);
    b->say("1 saw  2 grinder  3 dome  4 polish  arrows aim  5 facets  T torch  B turn over  [ ] less, more  Enter work  F finish  N next stone  S scale  V step back  L light  C challenge  D display case"); b->settle(); return b;
}

std::string LapidaryBench::lights() { std::string all; for (const BenchLight& l : kLights) all += (all.empty() ? "" : ", ") + std::string(l.name); return all; }

namespace { const char* kLapsWork(int lap) { return lap <= 1 ? "cutting facets" : lap + 1 < static_cast<int>(lapidary::kLaps.size()) ? "smoothing facets" : "polishing facets"; } }
void LapidaryBench::say(std::string words) { words_ = std::move(words); title_ = game_.status() + "  -  " + words_; }

void LapidaryBench::grow(bool draft) {
    if (growing_.valid() || game_.stone() == nullptr) return; asked_ = game_.make(); askedDraft_ = draft;
    const std::string text = "DVE_VEGETATION 1\nfield seed=1 size=4 quality=game\nwind speed=0\nlight sky=jewel exposure=0.62\nground none\nplace " + asked_ + (draft ? " draft=1" : "") + "\n";
    growing_ = std::async(std::launch::async, [text] { Grown g; g.field = vegetation::load_vegetation(text, std::nullopt, &g.error); return g; });
}
bool LapidaryBench::take_grown(bool wait) {
    if (!growing_.valid() || (!wait && growing_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)) return false;
    Grown g = growing_.get(); if (!g.field || g.field->groups.empty() || !g.field->groups.front().plant) { say("the stone broke: " + g.error); return false; }
    put(std::move(g)); return true;
}
void LapidaryBench::put(Grown grown) {
    const std::uint64_t revision = field_.revision + 1U; field_ = std::move(*grown.field); field_.revision = revision; shown_ = asked_; shownDraft_ = askedDraft_;
    if (!game_.ready() && shown_ == game_.make()) game_.lay_down(field_.groups.front().plant->gem); // the first time; later the game is ahead of the picture
    seek_best();
    for (auto& g : field_.groups) for (auto& c : g.cells) { c.minimum = {-3.0F, -3.0F, -3.0F}; c.maximum = {3.0F, 3.0F, 3.0F}; } // it is carried about
    fresh_ = true; title_ = game_.status() + "  -  " + words_;
}

geo::Vec3 LapidaryBench::side() const { if (game_.machine() == Machine::Facet) { const geo::Vec3 n{0.0F, crown_ ? 1.0F : -1.0F, 0.0F}; return geo::normalize3(n + geo::Vec3{0.20F, 0.0F, 0.12F}); } return game_.machine() == Machine::Saw || game_.machine() == Machine::Grinder ? (field_.groups.empty() || !field_.groups.front().plant->gem || field_.groups.front().plant->gem->piece.dome().x <= 0.0F ? game_.way() : geo::Vec3{0, 1, 0}) : geo::Vec3{0, 1, 0}; }

// What the eye looks at while this machine is in use
Float3 LapidaryBench::spot() const {
    if (weighing_) return plus(kScale, {0.0F, 0.030F, 0.0F});
    if (torch_ && game_.machine() == Machine::Saw) return plus(kSaw, {kBlade.x + 0.030F, kTable + 0.085F, 0.085F}); // clear of the blade
    if (game_.machine() == Machine::Saw) return plus(kSaw, {kBlade.x + 0.012F, kTable + 0.018F, 0.055F});
    if (game_.machine() == Machine::Facet) return plus(kFacet, {-0.058F, 0.246F, 0.012F});
    const std::size_t wheel = game_.machine() == Machine::Grinder ? 0U : game_.machine() == Machine::Dome ? 1U : static_cast<std::size_t>(game_.grit());
    return plus(kCab, {kWheelAt[wheel], 0.160F, 0.165F});
}
// The eye comes closer to a small stone
float LapidaryBench::nearness() const {
    const auto& gem = field_.groups.front().plant->gem; if (!gem) return 1.0F; float wide = 0.0F; for (const geo::Vec3 n : {geo::Vec3{1, 0, 0}, geo::Vec3{-1, 0, 0}, geo::Vec3{0, 1, 0}, geo::Vec3{0, 0, 1}, geo::Vec3{0, 0, -1}}) wide = std::max(wide, gem->piece.reach(n) * gem->unit);
    return std::clamp(wide / 0.026F, 0.27F, 0.95F);
}
LapidaryBench::Pose LapidaryBench::rest() const {
    Pose p; const auto& gem = field_.groups.front().plant->gem; const float unit = gem ? gem->unit : 0.015F; const geo::Vec3 n = side();
    if (weighing_) { // on its flat back, a clear stone on its table; or held above the pan
        const geo::Vec3 low{0.0F, game_.clear() ? 1.0F : -1.0F, 0.0F}; p.turn = turn_to(f(low), {0.0F, -1.0F, 0.0F}); p.place = plus(plus(kScale, kPan), {0.0F, (gem ? gem->piece.reach(low) * unit : 0.01F) + (lifted_ ? 0.034F : 0.0002F), 0.0F}); return p;
    }
    if (torch_) { // the lamp comes from the left, the eye looks past it into the stone
        p.turn = turn_to(f(n), normalize(Float3{-0.80F, 0.02F, 0.42F})); p.place = plus(spot(), {0.004F, 0.010F, 0.02F}); return p;
    }
    if (game_.machine() == Machine::Saw && inspect_ <= 0.0) { // on the table, the side that comes off towards the fence
        p.turn = turn_to(f(n), {-1.0F, 0.0F, 0.0F}); const float low = gem ? gem->piece.reach(v(rotate(conjugate(p.turn), {0.0F, -1.0F, 0.0F}))) * unit : 0.01F;
        p.place = plus(kSaw, {kBlade.x + game_.blade_at() * unit, kTable + low + 0.0015F, 0.092F}); return p;
    }
    p.turn = turn_to(f(n), normalize(game_.machine() == Machine::Saw ? Float3{0.62F, 0.50F, 0.60F} : Float3{0.05F, 0.62F, 0.78F})); // held up to the eye
    p.place = game_.machine() == Machine::Saw ? plus(kSaw, {kBlade.x + 0.045F, kTable + 0.052F, 0.070F}) : game_.machine() == Machine::Facet ? plus(spot(), {0.012F, 0.022F, 0.050F}) : spot(); return p;
}
float LapidaryBench::down() const noexcept { if (running_ < 0.0) return 0.0F; const float t = static_cast<float>(running_ / length_); return ease(t / 0.16F) * ease((1.0F - t) / 0.14F); }
LapidaryBench::Arm LapidaryBench::arm() const {
    Arm a; const auto& gem = field_.groups.front().plant->gem; const float unit = gem ? gem->unit : 0.015F, t = running_ < 0.0 ? 0.0F : std::clamp((static_cast<float>(running_ / length_) - 0.10F) / 0.80F, 0.0F, 0.9999F); const auto& r = game_.round(); const auto& piece = game_.piece();
    const int count = r.count(); const float at = t * static_cast<float>(count); const int k = static_cast<int>(at); const float in = at - static_cast<float>(k), lift = running_ < 0.0 || count < 2 ? 0.0F : 1.0F - ease(std::min(in, 1.0F - in) / 0.22F); // up between two facets, while the index wheel goes on
    const float leans = std::lerp(game_.arm(k), game_.arm(std::min(k + 1, count - 1)), ease((in - 0.80F) / 0.20F)); const bool elbow = leans < 20.0F; a.lean = (elbow ? 45.0F : leans) * kDegrees; const Float3 q{-std::sin(a.lean), -std::cos(a.lean), 0.0F}, down{0.0F, -1.0F, 0.0F}; // a table is cut with the stone on a 45 degree adapter
    const geo::Vec3 side{0.0F, r.below() || !game_.crown_out() ? -1.0F : 1.0F, 0.0F}, n = game_.facet_at(k), next = game_.facet_at(std::min(k + 1, count - 1));
    const auto held = [&](geo::Vec3 v_, float& turned) { const Quaternion hang = turn_to(f(side), elbow ? down : q); const Float3 m = rotate(hang, f(v_)); const Float3 axis = elbow ? down : q; const Float3 u = minus(m, times(axis, dot(m, axis))), w = minus(down, times(axis, dot(down, axis)));
        turned = dot(u, u) < 1.0e-6F || dot(w, w) < 1.0e-6F ? 0.0F : std::atan2(dot(axis, cross(u, w)), dot(u, w)); const Quaternion spun = multiply(quaternion_from_axis_angle(axis, turned), hang); return multiply(turn_to(rotate(spun, f(v_)), down), spun); };
    float here = 0.0F, then = 0.0F; const Quaternion now = held(n, here), after = held(next, then); const float on = count > 1 ? ease((in - 0.80F) / 0.20F) : 0.0F; float step = then - here; while (step > 3.1415927F) step -= 6.2831853F; while (step < -3.1415927F) step += 6.2831853F; a.turn = here + on * step;
    a.stone.turn = interpolate_rigid_transform(make_rigid_transform({}, now), make_rigid_transform({}, after), on).rotation;
    const float swing = running_ < 0.0 ? 0.0F : 0.005F * std::sin(26.0F * t); a.stone.place = plus(kFacet, {-0.055F - 0.027F * std::clamp((leans - 43.0F) / 47.0F, 0.0F, 1.0F) + swing, kLapTop + piece.reach(n) * unit + 0.0002F + 0.004F * lift + 0.045F * (1.0F - this->down()), kLap.z});
    const float back = piece.reach(side * -1.0F) * unit; a.pivot = elbow ? minus(plus(a.stone.place, {0.0F, back, 0.0F}), times(q, kQuill)) : minus(a.stone.place, times(q, kQuill + back)); return a;
}
LapidaryBench::Pose LapidaryBench::at_work() const {
    if (game_.machine() == Machine::Facet) return arm().stone;
    Pose p; const auto& gem = field_.groups.front().plant->gem; const float unit = gem ? gem->unit : 0.015F; const geo::Vec3 n = workedSide_;
    if (game_.machine() == Machine::Saw) { p = rest(); p.place.z = kSaw.z - 0.085F; return p; }
    const Float3 out{0.0F, -std::sin(kBelow), std::cos(kBelow)}; const float reach = gem ? gem->piece.reach(n) * unit : 0.01F; const float t = static_cast<float>(running_ / length_);
    const Quaternion sway = quaternion_from_axis_angle({1.0F, 0.0F, 0.0F}, game_.machine() == Machine::Grinder ? 0.06F * std::sin(18.0F * t) : 0.55F * std::sin(15.0F * t)); // a dome is rocked and turned, a flat only pressed on
    const Quaternion roll = quaternion_from_axis_angle(out, game_.machine() == Machine::Grinder ? 0.0F : 5.0F * t); p.turn = multiply(sway, multiply(roll, turn_to(f(n), times(out, -1.0F))));
    const Float3 wheel = plus(kCab, {spot().x - kCab.x + 0.006F * std::sin(21.0F * t), kShaft.y, kShaft.z}); p.place = plus(wheel, times(out, kWheel + reach + 0.0004F)); return p;
}

bool LapidaryBench::busy() const noexcept { if (case_) return caseGrowing_.valid(); if (weighing_ && (!told_ || pressed_ > 0.0F)) return true; return running_ >= 0.0 || setting_ > 0.0 || growing_.valid(); }

bool LapidaryBench::key(std::string_view name, bool down) {
    if (case_) return down ? case_key(name) : true;
    if (weighing_) return down ? scale_key(name) : true;
    if (name == "return") { if (!down) { held_ = -1.0; return true; } if (held_ >= 0.0) return true; held_ = 0.0; }
    else if (!down) return name == "1" || name == "2" || name == "3" || name == "4" || name == "5" || name == "t" || name == "left" || name == "right" || name == "up" || name == "down" || name == "[" || name == "]" || name == "f" || name == "n" || name == "b" || name == "v" || name == "l" || name == "c" || name == "d" || name == "s" || (game_.machine() == Machine::Facet && (name == "tab" || name == "p" || name == "w" || name == "h"));
    idle_ = 0.0; std::string why; const Machine m = game_.machine(); const bool aims = m == Machine::Saw || m == Machine::Grinder;
    if (name == "return") {
        if (running_ >= 0.0) return true;
        if (setting_ > 0.0) { held_ = -1.0; say("it is still setting on the stick"); return true; }
        workedSide_ = side(); inspect_ = 0.0; torch_ = false; if (!game_.work(&why)) { held_ = -1.0; say(why); return true; }
        running_ = 0.0; length_ = m == Machine::Facet ? 0.8 + 0.11 * game_.round().count() : m == Machine::Saw ? 2.6 : m == Machine::Dome ? 2.4 : 1.1; grow(true); if (m == Machine::Facet) crown_ = game_.crown_out(); say(m == Machine::Facet ? (kLapsWork(game_.lap())) : m == Machine::Saw ? "sawing" : m == Machine::Polish ? "polishing" : m == Machine::Dome ? "shaping the dome" : "grinding"); return true;
    }
    if (name == "v") { back_ = !back_; return true; }
    if (name == "l") { light_ = (light_ + 1U) % std::size(kLights); bright_ = 0.15F; say(kLights[light_].about); return true; }
    if (running_ >= 0.0 && (name != "left" && name != "right" && name != "up" && name != "down" && name != "[" && name != "]")) return true; // hands are full
    if (name == "d") { if (setting_ > 0.0) { say("it is still setting on the stick"); return true; } if (game_.shelf().empty()) { say("the display case is empty: F puts a finished stone in"); return true; } open_case(); return true; }
    if (name == "s") { if (setting_ > 0.0) { say("it is still setting on the stick"); return true; } weighing_ = true; lifted_ = told_ = torch_ = false; held_ = -1.0; inspect_ = 0.0; if (game_.crown_out()) game_.soak(); tell_scale(); return true; } // its stick is not weighed
    if (name == "c") { // clear stones: the cut challenge; opal: the trial
        if (!game_.steps().empty() && (m != Machine::Facet || !game_.clear())) { say("finish this stone (F) or put it aside (N) first"); return true; }
        if (growing_.valid()) growing_.wait(), (void)growing_.get(); held_ = -1.0; torch_ = false;
        if (m == Machine::Facet) { if (!game_.clear()) { game_.take_next(); crown_ = false; grow(true); } game_.next_challenge(); crown_ = game_.crown_out(); if (shown_ != game_.make() && !growing_.valid()) grow(true);
            int passed = 0; for (const int n : game_.challenge_stars()) passed += n > 0 ? 1 : 0; const int at = game_.challenge(); if (at < 0) { say("no challenge: cut what you like"); return true; } const int own = game_.challenge_stars()[static_cast<std::size_t>(at)];
            say(std::string("cut a ") + game_.sheet().name + ": " + game_.sheet().about + ". " + (own > 0 ? "passed with " + std::to_string(own) + " of 3 stars, " : std::string()) + std::to_string(passed) + " of " + std::to_string(game_.challenge_stars().size()) + " cuts passed"); return true; }
        if (!game_.next_trial(&why)) { say(why); return true; } crown_ = false; setting_ = 0.0; grow(true); const int at = game_.trial(); if (at < 0) { say("no trial: a stone from the usual box"); return true; }
        char t[200]; std::snprintf(t, sizeof t, "%s: get the heaviest, best opal out of it. Everybody has the same stone. Your best so far: %.0f%% of what is in it", lapidary::kTrials[static_cast<std::size_t>(at)].title, static_cast<double>(100.0F * game_.trial_shares()[static_cast<std::size_t>(at)])); say(t); return true;
    }
    if (name == "1" || name == "2" || name == "3" || name == "4" || name == "5") {
        game_.choose(static_cast<Machine>(name[0] - '1')); inspect_ = 0.0; crown_ = game_.crown_out();
        if (name == "5") { torch_ = false; say(game_.clear() ? "Tab next round  [ ] lap  up/down angle  left/right cheater  B glue  W wax  H other side  P plan  Enter cut" : "opal is not for facets: N takes a clear stone out of the box"); } else say(game_.clear() && name > "2" ? "this stone wants facets: 5" : "ready"); return true;
    }
    if (name == "t") { if (!aims) { say("the torch is for looking before you saw or grind: 1 or 2"); return true; } torch_ = !torch_; say(torch_ ? game_.shine().words : "ready"); return true; }
    if (m == Machine::Facet && name != "f" && name != "n") {
        if (!game_.clear()) { say("opal is not for facets: N takes a clear stone out of the box"); return true; }
        if (name == "left" || name == "right") game_.cheat(name == "left" ? -0.25F : 0.25F); else if (name == "up" || name == "down") game_.bend(name == "up" ? 0.5F : -0.5F); else if (name == "[" || name == "]") game_.next_lap(name == "[" ? -1 : 1);
        else if (name == "tab") { const int was = game_.round_at(); game_.next_round(1); while (game_.round().below() == game_.crown_out() && game_.round_at() != was && game_.round_at() + 1 < static_cast<int>(game_.sheet().rounds.size())) game_.next_round(1); if (game_.round_at() == was || game_.round().below() == game_.crown_out()) { game_.next_round(-99); while (game_.round().below() == game_.crown_out() && game_.round_at() + 1 < static_cast<int>(game_.sheet().rounds.size())) game_.next_round(1); } }
        else if (name == "p") { game_.next_sheet(); say(game_.sheet().about); return true; }
        else if (name == "h") { crown_ = !crown_; if (crown_ != game_.crown_out()) game_.soak(); say(crown_ ? "from above" : "from below"); return true; }
        else if (name == "b" || name == "w") { if (!game_.transfer(name == "w", &why)) { say(why); return true; } crown_ = true; setting_ = name == "w" ? 2.0 : 12.0; grow(true); say(name == "w" ? "over in warm wax: quick, if it did not shift" : "over in glue: slow, but it sits true"); return true; }
        else return false; crown_ = game_.crown_out(); say("ready"); return true;
    }
    if (name == "left" || name == "right") { const float s = name == "left" ? -1.0F : 1.0F; if (aims) game_.aim(15.0F * s, 0.0F); else if (m == Machine::Dome) game_.more(0.1F * s); else game_.next_grit(); inspect_ = 0.0; say(torch_ ? game_.shine().words : "ready"); return true; }
    if (name == "up" || name == "down") { if (aims) game_.aim(0.0F, name == "up" ? 15.0F : -15.0F); else if (m == Machine::Dome) game_.next_outline(); else game_.next_grit(); inspect_ = 0.0; say(torch_ ? game_.shine().words : "ready"); return true; }
    if (name == "[" || name == "]") { game_.more(name == "[" ? -0.05F : 0.05F); inspect_ = 0.0; say("ready"); return true; }
    if (name == "b") { if (aims) game_.aim(0.0F, game_.way().y >= 0.0F ? -180.0F : 180.0F); inspect_ = 0.0; say(torch_ ? game_.shine().words : aims ? "turned over" : "ready"); return true; }
    if (name == "f") {
        if (game_.steps().empty()) { say("nothing has been cut yet"); return true; }
        const bool locked = !game_.wood_open(); if (best_.valid()) { auto found = best_.get(); if (game_.trial() >= 0 && game_.gem() == bestOf_) game_.know(std::move(found)); }
        char day[16] = "-"; { const auto now = std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now()); const std::chrono::year_month_day d{now}; std::snprintf(day, sizeof day, "%04d-%02u-%02u", static_cast<int>(d.year()), static_cast<unsigned>(d.month()), static_cast<unsigned>(d.day())); }
        const int asked = game_.challenge(); const bool trial = game_.trial() >= 0; const auto s = game_.finish(day); if (asked >= 0 && s.stars > 0) game_.next_challenge(); char t[640]; std::snprintf(t, sizeof t, "finished: %.0f points, %.1f ct, $%.0f, %s%s", static_cast<double>(s.points), static_cast<double>(s.carats), static_cast<double>(s.dollars), s.words.c_str(), locked && game_.wood_open() ? ". Opalized wood is open now!" : ""); if (growing_.valid()) growing_.wait(), (void)growing_.get();
        scale_.clear(); game_.take_next(); crown_ = torch_ = false; setting_ = 0.0; grow(true); (void)save(); say(std::string(t) + (asked >= 0 && s.stars > 0 && game_.challenge() >= 0 ? std::string(". Next: ") + game_.sheet().name : trial ? ". C: next trial" : "") + ". D shows your case"); return true;
    }
    if (name == "n") { if (growing_.valid()) growing_.wait(), (void)growing_.get(); scale_.clear(); game_.take_next(); crown_ = torch_ = false; setting_ = 0.0; grow(true); say("a new stone"); return true; }
    return false;
}

void LapidaryBench::update(double seconds) {
    seconds = std::clamp(seconds, 0.0, 0.25); if (best_.valid() && best_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) { auto found = best_.get(); if (game_.trial() >= 0 && game_.gem() == bestOf_) game_.know(std::move(found)); else seek_best(); }
    if (case_) { update_case(seconds); return; } update_scale(seconds); game_.tick(seconds); idle_ += seconds; sinceSave_ += seconds; const bool works = running_ >= 0.0;
    bright_ += (1.0F - bright_) * static_cast<float>(1.0 - std::exp(-9.0 * seconds)); away_ += ((back_ && !torch_ ? 1.0F : 0.0F) - away_) * static_cast<float>(1.0 - std::exp(-5.0 * seconds)); dark_ += ((torch_ ? 1.0F : 0.0F) - dark_) * static_cast<float>(1.0 - std::exp(-7.0 * seconds)); turn_machines(seconds); atSaw_ += ((game_.machine() == Machine::Saw ? 1.0F : 0.0F) - atSaw_) * static_cast<float>(1.0 - std::exp(-5.0 * seconds));
    if (setting_ > 0.0) { setting_ -= seconds; if (setting_ <= 0.0) { setting_ = 0.0; say("set hard: now the crown"); } }
    if (inspect_ > 0.0) inspect_ = std::max(0.0, inspect_ - seconds);
    if (works) { running_ += seconds; if (running_ >= length_ && !growing_.valid()) { running_ = -1.0; inspect_ = game_.machine() == Machine::Saw ? 6.0 : 0.0; if (game_.machine() == Machine::Facet) { const float go = game_.to_go() * 500.0F * game_.size(); char t[96]; if (go > 0.02F) std::snprintf(t, sizeof t, "%.2f mm to go", static_cast<double>(go)); else std::snprintf(t, sizeof t, "%s", game_.judge().words.c_str()); say(t); } else say(game_.judge().words); } }
    if (take_grown(false) && shown_ != game_.make()) grow(true);
    if (!growing_.valid() && shown_ != game_.make()) grow(true);
    if (held_ >= 0.0 && running_ < 0.0) { held_ += seconds; if (held_ > 0.15 && game_.machine() != Machine::Saw && game_.machine() != Machine::Dome) { held_ = -1.0; (void)key("return", true); } } // grind, and grind, and grind
    if (idle_ > 1.5 && shownDraft_ && !busy()) grow(false); // time to look at it closely
    if (sinceSave_ > 60.0) { sinceSave_ = 0.0; (void)save(); }
    // The hand follows; the bench glides past below it
    const float near_ = static_cast<float>(1.0 - std::exp(-9.0 * seconds)); Pose to = rest();
    if (running_ >= 0.0) { const float t = static_cast<float>(running_ / length_), in = game_.machine() == Machine::Facet ? down() : ease(t / 0.22F) * (game_.machine() == Machine::Saw ? 1.0F : ease((1.0F - t) / 0.18F)); const Pose w = at_work(); if (game_.machine() == Machine::Saw) to.place.z += (w.place.z - to.place.z) * ease(t); else { to.place = plus(times(to.place, 1.0F - in), times(w.place, in)); to.turn = interpolate_rigid_transform(make_rigid_transform({}, to.turn), make_rigid_transform({}, w.turn), in).rotation; } }
    const float quick = running_ >= 0.0 ? std::min(1.0F, 3.0F * near_) : near_; stone_.place = plus(times(stone_.place, 1.0F - quick), times(to.place, quick)); stone_.turn = interpolate_rigid_transform(make_rigid_transform({}, stone_.turn), make_rigid_transform({}, to.turn), quick).rotation;
    look_ = plus(times(look_, 1.0F - near_), times(spot(), near_)); closer_ += (nearness() - closer_) * 0.35F * near_; settle();
}
void LapidaryBench::settle() {
    if (fresh_ && look_.x == 0.0F && look_.y == 0.0F) { look_ = spot(); stone_ = rest(); closer_ = nearness(); } fresh_ = false; pose_machines(); if (field_.groups.empty()) return;
    const auto& gem = field_.groups.front().plant->gem; const Float3 middle = gem ? Float3{gem->middle[0], gem->middle[1], gem->middle[2]} : Float3{}; const Float3 at = minus(minus(stone_.place, look_), rotate(stone_.turn, middle));
    for (auto& g : field_.groups) for (auto& i : g.instances) { i.x = at.x; i.y = at.y; i.z = at.z; i.qx = stone_.turn.x; i.qy = stone_.turn.y; i.qz = stone_.turn.z; i.qw = stone_.turn.w; }
}
void LapidaryBench::light_up(vegetation::VegetationViewpoint& p, Float3 at, float away) const {
    const BenchLight& look = kLights[light_]; const float on = bright_ * std::clamp(1.0F - 2.0F * dark_, 0.0F, 1.0F);
    p.light.exposure = look.exposure; p.light.sun = look.sun * on; p.light.sunSize = look.sunSize; p.light.dark = look.room; p.light.roomLamps = look.shine; p.light.contactMeters = look.contact; p.light.azimuthDegrees = look.azimuth; p.light.heightDegrees = look.height;
    const Float3 from = case_ ? Float3{0.9F * look.at.x, look.at.y, 0.17F - 0.5F * look.at.z} : look.at, hangs = times(from, 1.0F + (case_ ? 0.9F : 1.7F) * away); /* a case is lit from the front */ const float far_ = std::sqrt(dot(hangs, hangs)), wide = 1.0F + 0.5F * (case_ ? away : 0.0F); // farther off when the whole machine is looked at
    const auto aimed = [&](float& turn, float& tilt) { const Float3 into = normalize(times(hangs, -1.0F)); turn = std::atan2(into.x, -into.z) / kDegrees; tilt = std::asin(std::clamp(into.y, -1.0F, 1.0F)) / kDegrees; };
    if (look.strength > 0.0F && on > 0.0F) { auto& l = p.light.lamp; l.atEye = false; l.place = plus(at, hangs); l.strength = 3.1415927F * look.strength * on; const Float3 c = render::blackbody_rgb(look.kelvin, false, look.white); l.color = times(c, 1.0F / (0.2126F * c.x + 0.7152F * c.y + 0.0722F * c.z)); l.reachMeters = far_; l.radiusMeters = look.radius; l.coneDegrees = std::min(60.0F, look.cone * wide); aimed(l.turnDegrees, l.tiltDegrees); }
    if (look.uv > 0.0F && on > 0.0F) { auto& u = p.light.uv; u.atEye = false; u.place = plus(at, hangs); u.strength = look.uv * on; u.reachMeters = far_; u.coneDegrees = 42.0F; aimed(u.turnDegrees, u.tiltDegrees); }
}
vegetation::VegetationViewpoint LapidaryBench::view() const {
    vegetation::VegetationViewpoint p; p.name = "bench"; p.verticalFieldOfViewRadians = 0.62F; p.light = field_.light;
    if (case_) { // the whole case, or one stone from close by
        const float k = ease(close_); float reach = 0.105F; if (const auto it = kept_.find(shown_at_); it != kept_.end()) { const auto& gem = *it->second.front().plant->gem; float wide = 0.0F; for (const geo::Vec3 n : {geo::Vec3{1, 0, 0}, geo::Vec3{-1, 0, 0}, geo::Vec3{0, 0, 1}, geo::Vec3{0, 0, -1}}) wide = std::max(wide, gem.piece.reach(n) * gem.unit); reach = std::clamp(6.2F * wide, 0.052F, 0.14F); } const Float3 whole{0.0F, 0.262F, 0.330F}, middle{0.0F, 0.060F, 0.006F}; const Float3 near_eye = plus(watched_, times(normalize(Float3{0.0F, 0.78F, 0.62F}), reach));
        p.position = plus(times(whole, 1.0F - k), times(near_eye, k)); p.target = plus(times(middle, 1.0F - k), times(watched_, k)); light_up(p, times(watched_, k), 1.0F - k); if (k < 0.5F) p.light.gemLight = 0.0F; /* dark velvet hides it, and twelve stones are many */ return p;
    }
    const float saw = atSaw_; p.position = times(Float3{0.03F + 0.19F * saw, 0.115F + 0.045F * saw, 0.26F - 0.04F * saw}, closer_); p.target = {0.0F, 0.004F, 0.0F};
    if (atScale_ > 0.001F) { const float k = ease(atScale_); p.position = plus(times(p.position, 1.0F - k), times(Float3{0.022F, 0.190F, 0.205F}, k)); p.target = plus(times(p.target, 1.0F - k), times(Float3{0.0F, 0.0F, 0.012F}, k)); } // pan and display
    if (away_ > 0.001F) { // the whole machine
        const Float3 at = plus(minus(weighing_ ? kScale : game_.machine() == Machine::Saw ? kSaw : game_.machine() == Machine::Facet ? kFacet : kCab, look_), {0.0F, 0.20F, 0.0F}); const float k = ease(away_);
        p.position = plus(times(p.position, 1.0F - k), times(plus(at, {-0.22F, 0.26F, 0.98F}), k)); p.target = plus(times(p.target, 1.0F - k), times(at, k));
    }
    light_up(p, {}, ease(away_)); const BenchLight& look = kLights[light_];
    if (dark_ > 0.01F && !field_.groups.empty()) { // the workshop goes dim, and a warm lamp lies against the stone
        const float s = std::ceil(4.0F * dark_) * 0.25F; p.light.dark = std::max(look.room, 0.90F * s); p.light.roomLamps = std::min(look.shine, 1.0F - 0.80F * s); if (dark_ > 0.5F) { const auto& gem = field_.groups.front().plant->gem; const geo::Vec3 at = game_.touch(), n = side(); auto& l = p.light.lamp;
        l.strength = (game_.shine().lit ? 0.55F : 0.06F) * (2.0F * dark_ - 1.0F); l.color = {1.0F, 0.80F, 0.56F}; l.atEye = false; l.reachMeters = 0.020F; l.radiusMeters = 0.0015F; l.coneDegrees = 60.0F; const Float3 into = normalize(rotate(stone_.turn, f(n * -1.0F))); l.turnDegrees = std::atan2(into.x, -into.z) / kDegrees; l.tiltDegrees = std::asin(std::clamp(into.y, -1.0F, 1.0F)) / kDegrees; l.place = plus(minus(stone_.place, look_), rotate(stone_.turn, plus(times(f(at), gem ? gem->unit : 0.015F), times(f(n), 0.0025F)))); }
    } return p;
}
void LapidaryBench::bend_bone(Rig& rig, std::string_view bone, float degrees, Float3 slide) {
    if (const auto b = find_bone(rig.model->model().skeleton, bone)) (void)rig.model->set_bone_offset(*b, {slide, quaternion_from_axis_angle({0.0F, 1.0F, 0.0F}, degrees * kDegrees)});
}
void LapidaryBench::turn_machines(double seconds) {
    const bool works = running_ >= 0.0; const auto wanted = [&](std::size_t i) { const Machine m = game_.machine(); if (i == 0U) return m == Machine::Saw ? (works ? 4400.0F : 1200.0F) : 0.0F; if (i == 1U) return m != Machine::Saw && m != Machine::Facet ? 1725.0F : 0.0F; return m == Machine::Facet && game_.clear() ? kLapRpm[std::min(static_cast<std::size_t>(game_.lap()), kLapRpm.size() - 1U)] : 0.0F; };
    for (std::size_t i = 0; i < rigs_.size(); ++i) { Rig& r = rigs_[i]; r.rpm += (wanted(i) - r.rpm) * static_cast<float>(1.0 - std::exp(-3.0 * seconds)); if (r.rpm < 1.0F) r.rpm = 0.0F; r.turned = std::fmod(r.turned + r.rpm * 6.0F * static_cast<float>(seconds), 360.0F); }
}
// Switches, valves, arm and displays follow the work
void LapidaryBench::pose_machines() {
    const Machine m = game_.machine(); const bool works = running_ >= 0.0, glass = options_.glass || (back_ && !torch_); (void)rigs_[0].model->set_part_visible("M_ClearGuard", glass && m == Machine::Saw); (void)rigs_[1].model->set_part_visible("M_ClearTube", glass && m != Machine::Saw && m != Machine::Facet); // glass costs time even out of sight
    Rig &saw = rigs_[0], &cab = rigs_[1], &facet = rigs_[2]; const auto is_on = [](const Rig& r) { return r.rpm > 0.0F; };
    bend_bone(saw, "Shaft", saw.turned); bend_bone(saw, "PowerRocker", is_on(saw) ? 7.0F : 0.0F); bend_bone(saw, "SpeedKnob", -270.0F * saw.rpm / 10000.0F);
    const bool grinds = m != Machine::Saw && m != Machine::Facet; const std::size_t wheel = m == Machine::Grinder ? 0U : m == Machine::Dome ? 1U : static_cast<std::size_t>(game_.grit());
    bend_bone(cab, "WheelShaft", cab.turned); bend_bone(cab, "PowerRocker", is_on(cab) ? 8.0F : 0.0F); bend_bone(cab, "LampSwitch", 0.0F, {0.0F, grinds ? -0.0018F : 0.0F, 0.0F}); (void)cab.model->set_material("M_LED", {std::nullopt, grinds ? Float3{6.0F, 5.6F, 4.8F} : Float3{}, std::nullopt, {}});
    constexpr std::array<const char*, 6> valves{"Valve_L0", "Valve_L1", "Valve_L2", "Valve_R0", "Valve_R1", "Valve_R2"}; for (std::size_t i = 0; i < valves.size(); ++i) bend_bone(cab, valves[i], grinds && i == wheel ? 200.0F : 0.0F); // water on the wheel in use
    const bool cuts = m == Machine::Facet && game_.clear() && !field_.groups.empty() && field_.groups.front().plant->gem; const Arm a = cuts ? arm() : Arm{plus(kFacet, kPivot), 45.0F * kDegrees, 0.0F, {}}; const Float3 over = minus(minus(a.pivot, kFacet), kPivot);
    bend_bone(facet, "Lap", facet.turned); bend_bone(facet, "Mast", 0.0F, {over.x, 0.0F, over.z}); bend_bone(facet, "Height", 0.0F, {0.0F, over.y, 0.0F}); bend_bone(facet, "Tilt", a.lean / kDegrees - 45.0F); bend_bone(facet, "Index", -a.turn / kDegrees);
    bend_bone(facet, "SpeedKnob", -270.0F * facet.rpm / 2800.0F); bend_bone(facet, "WaterValve", cuts && works ? 90.0F : 0.0F); bend_bone(facet, "IndexPin", 0.0F, {0.0F, cuts && works && std::abs(std::remainder(a.turn / kDegrees, 3.75F)) > 0.2F ? -0.0025F : 0.0F, 0.0F}); // drawn while the wheel turns
    char t[16]; std::snprintf(t, sizeof t, "%.2f", static_cast<double>(a.lean / kDegrees)); (void)facet.model->set_material("M_Display_Angle", {std::nullopt, std::nullopt, std::string(t), {0.02F, 0.03F, 0.02F}});
    std::snprintf(t, sizeof t, "%.0f", 10.0 * std::round(static_cast<double>(facet.rpm) / 10.0)); (void)facet.model->set_material("M_Display_Speed", {std::nullopt, std::nullopt, std::string(t), {1.0F, 1.0F, 1.0F}});
}
void LapidaryBench::add_objects(std::vector<GameRenderObject>& to) const {
    if (case_) {
        GameRenderObject c; c.id = 0x7FE80000U; c.kind = GameGeometryKind::Polygon; c.collision = false; for (const auto& [name, mesh] : parts_) if (name == "Bench") { c.polygon = mesh.get(); c.transform = make_rigid_transform(minus(Float3{0.12F, 0.0F, 0.0F}, kCase), {}); to.push_back(c); }
        if (caseMesh_) { ++c.id; c.polygon = caseMesh_.get(); c.transform = make_rigid_transform({}, {}); to.push_back(c); }
        return;
    }
    const Float3 low = times(look_, -1.0F); const auto& gem = field_.groups.empty() ? nullptr : field_.groups.front().plant->gem; const bool saw = game_.machine() == Machine::Saw, facets = game_.machine() == Machine::Facet;
    GameRenderObject o; o.id = 0x7FE00000U; o.kind = GameGeometryKind::Polygon; o.collision = false; std::vector<RigDrawItem> items;
    for (const Rig& r : rigs_) { items.clear(); r.model->draw_items(1.0F, items); for (const RigDrawItem& i : items) { ++o.id; o.polygon = i.mesh; o.transform = i.transform; o.transform.position = plus(plus(low, r.place), i.transform.position); to.push_back(o); } }
    for (const auto& [name, mesh] : parts_) {
        if (name.starts_with("Case") || name.starts_with("Plate") || name.starts_with("Digit")) continue; // only in the display case
        if (name.starts_with("Scale") && name != "ScaleBody" && name != "ScalePan") continue; // add_scale()
        ++o.id; o.polygon = mesh.get(); RigidTransform t = make_rigid_transform({}, {});
        if (name == "Bench") t.position = plus(low, {0.12F, 0.0F, 0.0F});
        else if (name == "ScaleBody") t.position = plus(low, kScale); else if (name == "ScalePan") t.position = plus(low, plus(kScale, {kPan.x, 0.0F, kPan.z}));
        else if (name == "Torch") { if (!torch_ || !gem) continue; const geo::Vec3 n = side(); t = make_rigid_transform(plus(minus(stone_.place, look_), rotate(stone_.turn, plus(times(f(game_.touch()), gem->unit), times(f(n), 0.001F)))), multiply(stone_.turn, turn_to({0.0F, 1.0F, 0.0F}, f(n * -1.0F)))); }
        else if (name == "Dop" || name == "DopWax" || name == "DopGlue") {
            if (weighing_) continue;
            const std::string& made = game_.make(); const bool wax = made.find(" dop=1") != std::string::npos || made.find(" dop=-1") != std::string::npos; if (!facets || !gem || made.find(" dop=") == std::string::npos || (name == "Dop" ? down() > 0.4F : (name == "DopWax") != wax)) continue; // on the machine its own pin holds the stone
            const geo::Vec3 n{0.0F, game_.crown_out() ? 1.0F : -1.0F, 0.0F}; const Float3 back = f(n * (-gem->piece.reach(n * -1.0F) * gem->unit)); t = make_rigid_transform(plus(minus(stone_.place, look_), rotate(stone_.turn, back)), multiply(stone_.turn, turn_to({0.0F, 1.0F, 0.0F}, f(n)))); } else if (name == "DopSet") t.position = plus(low, plus(kDops, {0.56F, 0.0F, 0.0F}));
        else if (name == "Laser") { if (!saw || weighing_ || torch_ || inspect_ > 0.0 || running_ >= 0.0 || !gem) continue; t.position = plus(low, plus(kSaw, {kBlade.x, kTable + 0.027F, 0.092F})); }
        else if (name == "Stick") { if (saw || weighing_ || facets || torch_ || !gem) continue; const geo::Vec3 n = running_ >= 0.0 ? workedSide_ : side(); const Float3 back = f(n * (-gem->piece.reach(n * -1.0F) * gem->unit)); t = make_rigid_transform(plus(minus(stone_.place, look_), rotate(stone_.turn, back)), multiply(stone_.turn, turn_to({0.0F, 1.0F, 0.0F}, f(n)))); }
        o.castsShadow = name != "Laser"; o.transform = t; to.push_back(o);
    }
    add_scale(to);
}

// ---- the scale -------------------------------------------------------------------------------------
void LapidaryBench::add_scale(std::vector<GameRenderObject>& to) const {
    const auto part = [&](std::string_view name) -> const CookedPolygonAsset* { for (const auto& [own, mesh] : parts_) if (own == name) return mesh.get(); return nullptr; };
    const Quaternion lies = turn_to({0.0F, 0.0F, 1.0F}, kSlopeOut), upright = multiply(lies, quaternion_from_axis_angle({0.0F, 0.0F, 1.0F}, 90.0F * kDegrees)); const Float3 middle = plus(minus(kScale, look_), kSlope);
    const auto on = [&](std::string_view name, std::uint32_t id, float across, float up, float out, bool turned = false) { GameRenderObject o; o.id = 0x7FE90000U + id; o.kind = GameGeometryKind::Polygon; o.collision = o.castsShadow = false; o.polygon = part(name); o.transform = make_rigid_transform(plus(middle, {across, kSlopeUp.y * up + kSlopeOut.y * out, kSlopeUp.z * up + kSlopeOut.z * out}), turned ? upright : lies); to.push_back(o); };
    for (int k = 0; k < 2; ++k) on("ScaleKey", static_cast<std::uint32_t>(k), k == 0 ? -0.0255F : 0.0180F, -0.0165F, pressing_ == k + 1 && pressed_ > 0.0F ? -0.0009F : 0.0F); // zero, unit
    if (!weighing_ && atScale_ < 0.02F) return; // it switches itself off
    { GameRenderObject o; o.id = 0x7FE90002U; o.kind = GameGeometryKind::Polygon; o.collision = o.castsShadow = false; o.polygon = part("ScaleGlow"); o.transform = make_rigid_transform(minus(kScale, look_), {}); to.push_back(o); } // made where it belongs
    constexpr float kBar = 0.0052F, kNext = 0.0086F, kLine = 0.0070F, kInk = 0.00115F;
    // Seven bars a character, a to g: the top, down the right side, the bottom, up the left side, the middle
    static constexpr float kAcross[]{0.0F, 0.5F, 0.5F, 0.0F, -0.5F, -0.5F, 0.0F}, kUp[]{1.0F, 0.5F, -0.5F, -1.0F, -0.5F, 0.5F, 0.0F}; const auto bars = [](char c) -> unsigned { switch (c) { case '0': return 0x3FU; case '1': return 0x06U; case '2': return 0x5BU; case '3': return 0x4FU; case '4': return 0x66U; case '5': return 0x6DU; case '6': return 0x7DU; case '7': return 0x07U; case '8': return 0x7FU; case '9': return 0x6FU; case '-': return 0x40U; case 'E': return 0x79U; case 'c': return 0x58U; case 't': return 0x78U; case 'g': return 0x6FU; case 'n': return 0x54U; case 'o': return 0x5CU; case 'z': return 0x5BU; default: return 0U; } };
    const auto put_ = [&](char c, std::uint32_t cell, float at) { const unsigned lit = bars(c); for (std::uint32_t b = 0; b < 7U; ++b) if ((lit >> b & 1U) != 0U) on("ScaleBar", 16U + 8U * cell + b, at + kBar * kAcross[b], kLine + kBar * kUp[b], kInk, b == 1U || b == 2U || b == 4U || b == 5U); };
    const std::string shows = scale_.text(), unit = scale_.unit_name(); std::uint32_t cell = 0U; float at = 0.0122F; for (std::size_t i = shows.size(); i-- > 0U;) { if (shows[i] == '.') { on("ScaleDot", 16U + 8U * cell + 7U, at + 0.5F * kNext, kLine - kBar - 0.0003F, kInk); continue; } put_(shows[i], cell++, at); at -= kNext; } // from the right
    for (std::size_t i = 0; i < unit.size(); ++i) put_(unit[i], 12U + static_cast<std::uint32_t>(i), 0.0368F - kNext * static_cast<float>(unit.size() - 1U - i));
    if (scale_.settled()) on("ScaleDot", 5U, -0.0405F, kLine + kBar, kInk); if (scale_.zeroed()) on("ScaleBar", 6U, -0.0395F, kLine - kBar, kInk); // it stands still; something was set to nothing
}
void LapidaryBench::leave_scale() { weighing_ = lifted_ = false; pressed_ = 0.0F; say("ready"); }
void LapidaryBench::tell_scale(std::string_view more) {
    char t[320]; std::string s = "scale | " + (game_.stone() != nullptr ? game_.stone()->name : std::string("no stone")) + " | "; if (!told_) s += "..."; else if (scale_.too_much()) s += "too heavy for it";
    else { std::snprintf(t, sizeof t, "%s %s%s", scale_.text().c_str(), scale_.unit_name(), lifted_ ? ", the pan is empty" : ""); s += t; if (scale_.zeroed() && !lifted_ && scale_.grams() < 0.0) { std::snprintf(t, sizeof t, ": so much is gone since it was set to zero; %.2f ct are left", weight_ * 5.0); s += t; } }
    if (!more.empty()) s += " | " + std::string(more); title_ = s + "  -  Enter zero  left/right unit  up lift  down lay down  L light  S back";
}
bool LapidaryBench::scale_key(std::string_view name) {
    idle_ = 0.0; if (name == "s") { leave_scale(); return true; }
    if (name == "return" || name == "t") { pressing_ = 1; pressed_ = 0.16F; if (told_ && !scale_.too_much()) { scale_.zero(); tell_scale("set to zero"); } else tell_scale("wait until it stands still"); return true; }
    if (name == "left" || name == "right" || name == "tab") { pressing_ = 2; pressed_ = 0.16F; scale_.next_unit(name == "left" ? -1 : 1); tell_scale(); return true; }
    if (name == "up" || name == "down") { if (lifted_ != (name == "up")) { lifted_ = name == "up"; told_ = false; tell_scale(); } return true; }
    if (name == "v") { back_ = !back_; return true; } if (name == "l") { light_ = (light_ + 1U) % std::size(kLights); bright_ = 0.15F; tell_scale(kLights[light_].about); return true; }
    if (name == "1" || name == "2" || name == "3" || name == "4" || name == "5" || name == "c" || name == "d" || name == "f" || name == "n") { leave_scale(); return key(name, true); }
    return false;
}
void LapidaryBench::update_scale(double seconds) {
    atScale_ += ((weighing_ ? 1.0F : 0.0F) - atScale_) * static_cast<float>(1.0 - std::exp(-6.0 * seconds)); pressed_ = std::max(0.0F, pressed_ - static_cast<float>(seconds)); if (!weighing_) { scale_.load(0.0); scale_.tick(seconds); return; }
    if (weighed_ != game_.make()) { weighed_ = game_.make(); weight_ = game_.grams(); }
    const Float3 off = minus(stone_.place, rest().place); const bool lies = !lifted_ && dot(off, off) < 1.0e-6F && game_.ready(); scale_.load(lies ? weight_ : 0.0); scale_.tick(seconds);
    const bool still = scale_.settled() && (lies || (lifted_ && dot(off, off) < 1.0e-4F)); if (still && !told_) { told_ = true; tell_scale(); }
}

// ---- the display case -----------------------------------------------------------------------------
Float3 LapidaryBench::slot(std::size_t place) const {
    const int column = static_cast<int>(place) % kColumns, row = static_cast<int>(place) / kColumns; // the oldest at the top left
    return {(static_cast<float>(column) - 0.5F * static_cast<float>(kColumns - 1)) * kColumn, kLow + kRise * static_cast<float>(kRows - 1 - row) + kCushion, kDeep * (static_cast<float>(row) - 0.5F * static_cast<float>(kRows - 1)) - 0.0075F};
}
void LapidaryBench::set_out() {
    auto all = std::make_shared<CookedPolygonAsset>(); std::map<std::string, std::vector<std::pair<Float3, Quaternion>>, std::less<>> places; const auto put_ = [&](std::string name, Float3 at, Quaternion turn) { places[std::move(name)].push_back({at, turn}); }; const Quaternion level{};
    put_("Case", {}, level); const std::size_t first = 12U * page(), last = std::min(first + 12U, game_.shelf().size()); for (std::size_t i = first; i < first + 12U; ++i) {
        const Float3 at = slot(i - first); put_("CasePad", at, level); if (i >= last) continue; const lapidary::Kept& k = game_.shelf()[i];
        const Quaternion tilt = turn_to({0.0F, 0.0F, 1.0F}, {0.0F, 0.80F, 0.60F}); const Float3 plate{at.x, at.y - kCushion + 0.0040F, at.z + 0.0262F}; const auto on_plate = [&](float x, float up) { return plus(plate, rotate(tilt, Float3{x, 0.0F, up})); };
        put_(k.pro ? "PlateGold" : k.points >= 60.0F ? "PlateSilver" : "PlateBronze", plate, tilt); const std::string digits = std::to_string(static_cast<int>(std::lround(std::clamp(k.points, 0.0F, 100.0F)))); for (std::size_t d = 0; d < digits.size(); ++d) put_("Digit" + std::string(1, digits[d]), on_plate(-0.0125F + 0.0052F * static_cast<float>(d), 0.0010F), tilt);
        for (int star = 0; star < k.stars; ++star) put_("PlateStar", on_plate(0.0030F + 0.0056F * static_cast<float>(star), 0.0011F), tilt); }
    for (const auto& [name, mesh] : parts_) if (const auto it = places.find(name); it != places.end()) {
        const auto material = static_cast<std::uint32_t>(all->materials.size()); all->materials.insert(all->materials.end(), mesh->materials.begin(), mesh->materials.end()); all->materialBindings.insert(all->materialBindings.end(), mesh->materialBindings.begin(), mesh->materialBindings.end());
        for (const PolygonSubmesh& part : mesh->submeshes) { PolygonSubmesh own = part; own.materialIndex += material; own.firstIndex = static_cast<std::uint32_t>(all->indices.size());
            for (std::size_t p = 0; p < it->second.size(); ++p) for (std::uint32_t i = 0; i < part.indexCount; ++i) all->indices.push_back(static_cast<std::uint32_t>(all->vertices.size() + p * mesh->vertices.size()) + mesh->indices[part.firstIndex + i]);
            own.indexCount = static_cast<std::uint32_t>(all->indices.size()) - own.firstIndex; all->submeshes.push_back(std::move(own)); }
        for (const auto& [at, turn] : it->second) for (PolygonVertex q : mesh->vertices) { q.position = plus(rotate(turn, q.position), at); q.normal = rotate(turn, q.normal); const Float3 t = rotate(turn, Float3{q.tangent.x, q.tangent.y, q.tangent.z}); q.tangent = {t.x, t.y, t.z, q.tangent.w}; all->vertices.push_back(q); } }
    all->bounds = {all->vertices.front().position, all->vertices.front().position}; for (const auto& q : all->vertices) { auto &lo = all->bounds.minimum, &hi = all->bounds.maximum; lo = {std::min(lo.x, q.position.x), std::min(lo.y, q.position.y), std::min(lo.z, q.position.z)}; hi = {std::max(hi.x, q.position.x), std::max(hi.y, q.position.y), std::max(hi.z, q.position.z)}; }
    all->contentHash = polygon_asset_content_hash(*all); caseBefore_ = std::move(caseMesh_); caseMesh_ = std::move(all);
}
void LapidaryBench::tell_case() {
    const auto& all = game_.shelf(); const lapidary::Kept& k = all[shown_at_]; char t[420]; double worth = 0.0; float first = 0.0F, late = 0.0F, heavy = 0.0F; const std::size_t few = std::min<std::size_t>(5U, all.size()); for (std::size_t i = 0; i < all.size(); ++i) { worth += static_cast<double>(all[i].dollars); if (i < few) first += all[i].points; if (i + few >= all.size()) late += all[i].points; if (all[i].name.find("opal") != std::string::npos) heavy = std::max(heavy, all[i].carats); }
    std::snprintf(t, sizeof t, "display case | %zu of %zu: %s, %s | %.0f points%s%s, %.1f ct, $%.0f | %s, after %.1f h at the bench", shown_at_ + 1U, all.size(), k.cut.c_str(), k.name.c_str(), static_cast<double>(k.points), k.rare ? ", rare" : k.pro ? ", a pro cut" : "", k.stars == 0 ? "" : k.stars == 1 ? ", 1 star" : k.stars == 2 ? ", 2 stars" : ", 3 stars", static_cast<double>(k.carats), static_cast<double>(k.dollars), k.day.c_str(), k.hours); title_ = t;
    std::snprintf(t, sizeof t, " | all: $%.0f, first %zu stones %.0f points, last %zu %.0f", worth, few, static_cast<double>(first / static_cast<float>(few)), few, static_cast<double>(late / static_cast<float>(few))); title_ += t; if (heavy > 0.0F) { std::snprintf(t, sizeof t, ", heaviest opal %.1f ct", static_cast<double>(heavy)); title_ += t; }
    title_ += "  -  arrows choose  Enter closer  L light  D back to the bench";
}
void LapidaryBench::open_case() {
    if (growing_.valid()) { growing_.wait(); (void)take_grown(false); } case_ = true; near_ = torch_ = false; close_ = 0.0F; held_ = -1.0; bench_groups_ = std::move(field_.groups); field_.groups.clear(); ++field_.revision; shown_at_ = game_.shelf().size() - 1U; laid_.clear(); watched_ = slot(shown_at_ % 12U); set_out(); fill_case(); tell_case();
}
void LapidaryBench::close_case() { case_ = false; field_.groups = std::move(bench_groups_); bench_groups_.clear(); ++field_.revision; bright_ = 1.0F; settle(); say("back at the bench"); }
bool LapidaryBench::case_key(std::string_view name) {
    const std::size_t n = game_.shelf().size(), was = page(); if (name == "d" || name == "1" || name == "2" || name == "3" || name == "4" || name == "5" || name == "c") { close_case(); return name == "d" || key(name, true); }
    if (name == "left") shown_at_ = shown_at_ > 0U ? shown_at_ - 1U : 0U; else if (name == "right") shown_at_ = std::min(shown_at_ + 1U, n - 1U); else if (name == "up") shown_at_ = shown_at_ >= 4U ? shown_at_ - 4U : shown_at_; else if (name == "down") shown_at_ = shown_at_ + 4U < n ? shown_at_ + 4U : n - 1U;
    else if (name == "return" || name == "v") near_ = !near_; else if (name == "l") { light_ = (light_ + 1U) % std::size(kLights); bright_ = 0.15F; } else return name == "tab" || name == "n" || name == "f" || name == "b" || name == "t" || name == "w" || name == "h" || name == "p" || name == "[" || name == "]";
    if (page() != was) { laid_.clear(); set_out(); fill_case(); } tell_case(); return true;
}
void LapidaryBench::fill_case() {
    const std::size_t first = 12U * page(), last = std::min(first + 12U, game_.shelf().size());
    if (caseGrowing_.valid() && caseGrowing_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) { Grown g = caseGrowing_.get(); if (!g.field || g.field->groups.empty() || !g.field->groups.front().plant || !g.field->groups.front().plant->gem) broken_.push_back(growing_at_); else { for (auto& p : g.field->groups) for (auto& c : p.cells) { c.minimum = {-3.0F, -3.0F, -3.0F}; c.maximum = {3.0F, 3.0F, 3.0F}; } kept_[growing_at_] = std::move(g.field->groups); } }
    std::vector<std::size_t> now; for (std::size_t i = first; i < last; ++i) if (kept_.contains(i)) now.push_back(i);
    if (now != laid_ || field_.groups.empty() != now.empty()) { laid_ = now; field_.groups.clear(); for (const std::size_t i : now) for (const auto& g : kept_.at(i)) field_.groups.push_back(g); ++field_.revision; }
    if (caseGrowing_.valid()) return; std::size_t next = game_.shelf().size(); for (std::size_t i = last; i-- > first;) if (!kept_.contains(i) && std::find(broken_.begin(), broken_.end(), i) == broken_.end()) next = i; if (!kept_.contains(shown_at_) && std::find(broken_.begin(), broken_.end(), shown_at_) == broken_.end()) next = shown_at_; // the one in view first
    if (next >= game_.shelf().size()) return; if (kept_.size() > 36U) std::erase_if(kept_, [&](const auto& k) { return k.first < first || k.first >= last; });
    growing_at_ = next; const std::string text = "DVE_VEGETATION 1\nfield seed=1 size=4 quality=game\nwind speed=0\nlight sky=jewel exposure=0.62\nground none\nplace " + game_.shelf()[next].make + "\n"; caseGrowing_ = std::async(std::launch::async, [text] { Grown g; g.field = vegetation::load_vegetation(text, std::nullopt, &g.error); return g; });
}
void LapidaryBench::update_case(double seconds) {
    fill_case(); const float quick = static_cast<float>(1.0 - std::exp(-7.0 * seconds)); bright_ += (1.0F - bright_) * static_cast<float>(1.0 - std::exp(-9.0 * seconds)); close_ += ((near_ ? 1.0F : 0.0F) - close_) * quick; watched_ = plus(times(watched_, 1.0F - quick), times(slot(shown_at_ % 12U), quick)); sway_ = std::fmod(sway_ + static_cast<float>(seconds), 628.31853F); dark_ += (0.0F - dark_) * quick;
    std::size_t at_group = 0; const std::size_t first = 12U * page(); for (const std::size_t i : laid_) {
        const auto& gem = kept_.at(i).front().plant->gem; const auto& piece = gem->piece; const float top = piece.reach({0, 1, 0}), low = -piece.reach({0, -1, 0}), sinks = lapidary::kSheets > 0 && piece.faceted() ? top - 0.36F * (top - low) : low; // a faceted stone sits in the cushion up to its rim, any other lies on it
        const float turn = (i == shown_at_ ? close_ : 0.0F) * 0.45F * std::sin(0.55F * sway_), nod = (i == shown_at_ ? close_ : 0.0F) * 0.16F * std::sin(0.83F * sway_); const Quaternion lies = multiply(multiply(turn_to({0.0F, 1.0F, 0.0F}, kOut), quaternion_from_axis_angle({1.0F, 0.0F, 0.0F}, nod)), quaternion_from_axis_angle({0.0F, 1.0F, 0.0F}, turn));
        const Float3 at = minus(plus(slot(i - first), times(kOut, 0.0004F - sinks * gem->unit)), rotate(lies, Float3{gem->middle[0], gem->middle[1], gem->middle[2]}));
        for (std::size_t g = 0; g < kept_.at(i).size(); ++g, ++at_group) for (auto& p : field_.groups[at_group].instances) { p.x = at.x; p.y = at.y; p.z = at.z; p.qx = lies.x; p.qy = lies.y; p.qz = lies.z; p.qw = lies.w; }
    }
}
void LapidaryBench::seek_best() {
    if (best_.valid() || game_.trial() < 0 || !game_.ready() || game_.gem() == bestOf_) return; bestOf_ = game_.gem(); best_ = std::async(std::launch::async, [gem = bestOf_, rules = game_.rules()] { return lapidary::best_opal(*gem, rules); });
}

bool LapidaryBench::play(std::string_view keys, std::string* error) {
    const auto rest_ = [&] { for (int i = 0; i < 4000 && (busy() || i < 40); ++i) { if (case_ && caseGrowing_.valid()) caseGrowing_.wait(); else if (growing_.valid() && running_ < 0.0) growing_.wait(); else if (growing_.valid() && running_ > length_) growing_.wait(); idle_ = 0.0; update(1.0 / 30.0); } };
    rest_(); while (!keys.empty()) {
        const auto end = keys.find(','); std::string name(keys.substr(0, end)); keys = end == std::string_view::npos ? std::string_view{} : keys.substr(end + 1U); const auto times_ = name.find('*'); int n = 1; const auto part = name.find('~'); double stop = -1.0; if (part != std::string::npos) { stop = std::clamp(std::atof(name.c_str() + part + 1U), 0.0, 1.0); name.resize(part); }
        if (times_ != std::string::npos) { n = std::clamp(std::atoi(name.c_str() + times_ + 1U), 1, 100); name.resize(times_); }
        if (stop >= 0.0) { rest_(); (void)key(name, true); (void)key(name, false); while (running_ >= 0.0 && running_ < stop * length_) { idle_ = 0.0; update(1.0 / 60.0); } return true; }
        for (int i = 0; i < n; ++i) { if (!key(name, true)) { if (error != nullptr) *error = "the bench has no key '" + name + "'"; return false; } (void)key(name, false); if (name == "return" || name == "n" || name == "f" || name == "b" || name == "w" || name == "c" || name == "d" || case_ || weighing_) rest_(); }
    }
    rest_(); return true;
}
bool LapidaryBench::save(std::string* error) const {
    if (options_.save.empty()) return true; std::error_code none; std::filesystem::create_directories(options_.save.parent_path(), none); const std::filesystem::path fresh = options_.save.string() + ".new";
    { std::ofstream out(fresh, std::ios::binary); out << game_.save(); if (!out) { if (error != nullptr) *error = "cannot write " + fresh.string(); return false; } }
    std::filesystem::rename(fresh, options_.save, none); if (none && error != nullptr) *error = none.message(); return !none;
}
} // namespace dve
