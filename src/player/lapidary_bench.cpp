#include "dve/player/lapidary_bench.hpp"

#include <algorithm>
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
const char* const kParts[] = {"Bench", "DopSet", "Stick", "Laser", "Torch", "Dop", "DopWax", "DopGlue"};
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
LapidaryBench::~LapidaryBench() { if (growing_.valid()) growing_.wait(); (void)save(); }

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
    b->say("1 saw  2 grinder  3 dome  4 polish  arrows aim  5 facets  T torch  B turn over  [ ] less, more  Enter work  F finish  N next stone  V step back  L light"); b->settle(); return b;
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
    for (auto& g : field_.groups) for (auto& c : g.cells) { c.minimum = {-3.0F, -3.0F, -3.0F}; c.maximum = {3.0F, 3.0F, 3.0F}; } // it is carried about
    fresh_ = true; title_ = game_.status() + "  -  " + words_;
}

geo::Vec3 LapidaryBench::side() const { if (game_.machine() == Machine::Facet) { const geo::Vec3 n{0.0F, crown_ ? 1.0F : -1.0F, 0.0F}; return geo::normalize3(n + geo::Vec3{0.20F, 0.0F, 0.12F}); } return game_.machine() == Machine::Saw || game_.machine() == Machine::Grinder ? (field_.groups.empty() || !field_.groups.front().plant->gem || field_.groups.front().plant->gem->piece.dome().x <= 0.0F ? game_.way() : geo::Vec3{0, 1, 0}) : geo::Vec3{0, 1, 0}; }

// What the eye looks at while this machine is in use
Float3 LapidaryBench::spot() const {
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
    const float at = t * static_cast<float>(r.count); const int k = static_cast<int>(at); const float in = at - static_cast<float>(k), lift = running_ < 0.0 || r.count < 2 ? 0.0F : 1.0F - ease(std::min(in, 1.0F - in) / 0.22F); // up between two facets, while the index wheel goes on
    const bool elbow = game_.arm() < 20.0F; a.lean = (elbow ? 45.0F : game_.arm()) * kDegrees; const Float3 q{-std::sin(a.lean), -std::cos(a.lean), 0.0F}, down{0.0F, -1.0F, 0.0F}; // a table is cut with the stone on a 45 degree adapter
    const geo::Vec3 side{0.0F, r.angle < 0.0F || !game_.crown_out() ? -1.0F : 1.0F, 0.0F}, n = game_.facet_at(k), next = game_.facet_at(std::min(k + 1, r.count - 1));
    const auto held = [&](geo::Vec3 v_, float& turned) { const Quaternion hang = turn_to(f(side), elbow ? down : q); const Float3 m = rotate(hang, f(v_)); const Float3 axis = elbow ? down : q; const Float3 u = minus(m, times(axis, dot(m, axis))), w = minus(down, times(axis, dot(down, axis)));
        turned = dot(u, u) < 1.0e-6F || dot(w, w) < 1.0e-6F ? 0.0F : std::atan2(dot(axis, cross(u, w)), dot(u, w)); const Quaternion spun = multiply(quaternion_from_axis_angle(axis, turned), hang); return multiply(turn_to(rotate(spun, f(v_)), down), spun); };
    float here = 0.0F, then = 0.0F; const Quaternion now = held(n, here), after = held(next, then); const float on = r.count > 1 ? ease((in - 0.80F) / 0.20F) : 0.0F; float step = then - here; while (step > 3.1415927F) step -= 6.2831853F; while (step < -3.1415927F) step += 6.2831853F; a.turn = here + on * step;
    a.stone.turn = interpolate_rigid_transform(make_rigid_transform({}, now), make_rigid_transform({}, after), on).rotation;
    const float swing = running_ < 0.0 ? 0.0F : 0.005F * std::sin(26.0F * t); a.stone.place = plus(kFacet, {-0.055F - 0.027F * std::clamp((game_.arm() - 43.0F) / 47.0F, 0.0F, 1.0F) + swing, kLapTop + piece.reach(n) * unit + 0.0002F + 0.004F * lift + 0.045F * (1.0F - this->down()), kLap.z});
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

bool LapidaryBench::busy() const noexcept { return running_ >= 0.0 || setting_ > 0.0 || growing_.valid(); }

bool LapidaryBench::key(std::string_view name, bool down) {
    if (name == "return") { if (!down) { held_ = -1.0; return true; } if (held_ >= 0.0) return true; held_ = 0.0; }
    else if (!down) return name == "1" || name == "2" || name == "3" || name == "4" || name == "5" || name == "t" || name == "left" || name == "right" || name == "up" || name == "down" || name == "[" || name == "]" || name == "f" || name == "n" || name == "b" || name == "v" || name == "l" || (game_.machine() == Machine::Facet && (name == "tab" || name == "p" || name == "w" || name == "h"));
    idle_ = 0.0; std::string why; const Machine m = game_.machine(); const bool aims = m == Machine::Saw || m == Machine::Grinder;
    if (name == "return") {
        if (running_ >= 0.0) return true;
        if (setting_ > 0.0) { held_ = -1.0; say("it is still setting on the stick"); return true; }
        workedSide_ = side(); inspect_ = 0.0; torch_ = false; if (!game_.work(&why)) { held_ = -1.0; say(why); return true; }
        running_ = 0.0; length_ = m == Machine::Facet ? 0.8 + 0.11 * game_.round().count : m == Machine::Saw ? 2.6 : m == Machine::Dome ? 2.4 : 1.1; grow(true); if (m == Machine::Facet) crown_ = game_.crown_out(); say(m == Machine::Facet ? (kLapsWork(game_.lap())) : m == Machine::Saw ? "sawing" : m == Machine::Polish ? "polishing" : m == Machine::Dome ? "shaping the dome" : "grinding"); return true;
    }
    if (name == "v") { back_ = !back_; return true; }
    if (name == "l") { light_ = (light_ + 1U) % std::size(kLights); bright_ = 0.15F; say(kLights[light_].about); return true; }
    if (running_ >= 0.0 && (name != "left" && name != "right" && name != "up" && name != "down" && name != "[" && name != "]")) return true; // hands are full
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
        const bool locked = !game_.wood_open(); const auto s = game_.finish(); char t[240]; std::snprintf(t, sizeof t, "finished: %.0f points, %.1f ct, $%.0f, %s%s", static_cast<double>(s.points), static_cast<double>(s.carats), static_cast<double>(s.dollars), s.words.c_str(), locked && game_.wood_open() ? ". Opalized wood is open now!" : ""); if (growing_.valid()) growing_.wait(), (void)growing_.get();
        game_.take_next(); crown_ = torch_ = false; setting_ = 0.0; grow(true); (void)save(); say(t); return true;
    }
    if (name == "n") { if (growing_.valid()) growing_.wait(), (void)growing_.get(); game_.take_next(); crown_ = torch_ = false; setting_ = 0.0; grow(true); say("a new stone"); return true; }
    return false;
}

void LapidaryBench::update(double seconds) {
    seconds = std::clamp(seconds, 0.0, 0.25); game_.tick(seconds); idle_ += seconds; sinceSave_ += seconds; const bool works = running_ >= 0.0;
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
vegetation::VegetationViewpoint LapidaryBench::view() const {
    vegetation::VegetationViewpoint p; p.name = "bench"; const float saw = atSaw_; p.position = times(Float3{0.03F + 0.19F * saw, 0.115F + 0.045F * saw, 0.26F - 0.04F * saw}, closer_); p.target = {0.0F, 0.004F, 0.0F}; p.verticalFieldOfViewRadians = 0.62F; p.light = field_.light;
    if (away_ > 0.001F) { // the whole machine
        const Float3 at = plus(minus(game_.machine() == Machine::Saw ? kSaw : game_.machine() == Machine::Facet ? kFacet : kCab, look_), {0.0F, 0.20F, 0.0F}); const float k = ease(away_);
        p.position = plus(times(p.position, 1.0F - k), times(plus(at, {-0.22F, 0.26F, 0.98F}), k)); p.target = plus(times(p.target, 1.0F - k), times(at, k));
    }
    const BenchLight& look = kLights[light_]; const float on = bright_ * std::clamp(1.0F - 2.0F * dark_, 0.0F, 1.0F); const auto aimed = [](Float3 at, float& turn, float& tilt) { const Float3 into = normalize(times(at, -1.0F)); turn = std::atan2(into.x, -into.z) / kDegrees; tilt = std::asin(std::clamp(into.y, -1.0F, 1.0F)) / kDegrees; };
    p.light.exposure = look.exposure; p.light.sun = look.sun * on; p.light.sunSize = look.sunSize; p.light.dark = look.room; p.light.roomLamps = look.shine; p.light.contactMeters = look.contact; p.light.azimuthDegrees = look.azimuth; p.light.heightDegrees = look.height;
    const Float3 hangs = times(look.at, 1.0F + 1.7F * ease(away_)); const float far_ = std::sqrt(dot(hangs, hangs)); // farther off when the whole machine is looked at
    if (look.strength > 0.0F && on > 0.0F) { auto& l = p.light.lamp; l.atEye = false; l.place = hangs; l.strength = 3.1415927F * look.strength * on; const Float3 c = render::blackbody_rgb(look.kelvin, false, look.white); l.color = times(c, 1.0F / (0.2126F * c.x + 0.7152F * c.y + 0.0722F * c.z)); l.reachMeters = far_; l.radiusMeters = look.radius; l.coneDegrees = look.cone; aimed(hangs, l.turnDegrees, l.tiltDegrees); }
    if (look.uv > 0.0F && on > 0.0F) { auto& u = p.light.uv; u.atEye = false; u.place = hangs; u.strength = look.uv * on; u.reachMeters = far_; u.coneDegrees = 42.0F; aimed(hangs, u.turnDegrees, u.tiltDegrees); }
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
    const Float3 low = times(look_, -1.0F); const auto& gem = field_.groups.empty() ? nullptr : field_.groups.front().plant->gem; const bool saw = game_.machine() == Machine::Saw, facets = game_.machine() == Machine::Facet;
    GameRenderObject o; o.id = 0x7FE00000U; o.kind = GameGeometryKind::Polygon; o.collision = false; std::vector<RigDrawItem> items;
    for (const Rig& r : rigs_) { items.clear(); r.model->draw_items(1.0F, items); for (const RigDrawItem& i : items) { ++o.id; o.polygon = i.mesh; o.transform = i.transform; o.transform.position = plus(plus(low, r.place), i.transform.position); to.push_back(o); } }
    for (const auto& [name, mesh] : parts_) {
        ++o.id; o.polygon = mesh.get(); RigidTransform t = make_rigid_transform({}, {});
        if (name == "Bench") t.position = plus(low, {0.12F, 0.0F, 0.0F});
        else if (name == "Torch") { if (!torch_ || !gem) continue; const geo::Vec3 n = side(); t = make_rigid_transform(plus(minus(stone_.place, look_), rotate(stone_.turn, plus(times(f(game_.touch()), gem->unit), times(f(n), 0.001F)))), multiply(stone_.turn, turn_to({0.0F, 1.0F, 0.0F}, f(n * -1.0F)))); }
        else if (name == "Dop" || name == "DopWax" || name == "DopGlue") {
            const std::string& made = game_.make(); const bool wax = made.find(" dop=1") != std::string::npos || made.find(" dop=-1") != std::string::npos; if (!facets || !gem || made.find(" dop=") == std::string::npos || (name == "Dop" ? down() > 0.4F : (name == "DopWax") != wax)) continue; // on the machine its own pin holds the stone
            const geo::Vec3 n{0.0F, game_.crown_out() ? 1.0F : -1.0F, 0.0F}; const Float3 back = f(n * (-gem->piece.reach(n * -1.0F) * gem->unit)); t = make_rigid_transform(plus(minus(stone_.place, look_), rotate(stone_.turn, back)), multiply(stone_.turn, turn_to({0.0F, 1.0F, 0.0F}, f(n)))); } else if (name == "DopSet") t.position = plus(low, plus(kDops, {0.56F, 0.0F, 0.0F}));
        else if (name == "Laser") { if (!saw || torch_ || inspect_ > 0.0 || running_ >= 0.0 || !gem) continue; t.position = plus(low, plus(kSaw, {kBlade.x, kTable + 0.027F, 0.092F})); }
        else if (name == "Stick") { if (saw || facets || torch_ || !gem) continue; const geo::Vec3 n = running_ >= 0.0 ? workedSide_ : side(); const Float3 back = f(n * (-gem->piece.reach(n * -1.0F) * gem->unit)); t = make_rigid_transform(plus(minus(stone_.place, look_), rotate(stone_.turn, back)), multiply(stone_.turn, turn_to({0.0F, 1.0F, 0.0F}, f(n)))); }
        o.castsShadow = name != "Laser"; o.transform = t; to.push_back(o);
    }
}

bool LapidaryBench::play(std::string_view keys, std::string* error) {
    const auto rest_ = [&] { for (int i = 0; i < 4000 && (busy() || i < 40); ++i) { if (growing_.valid() && running_ < 0.0) growing_.wait(); else if (growing_.valid() && running_ > length_) growing_.wait(); idle_ = 0.0; update(1.0 / 30.0); } };
    rest_(); while (!keys.empty()) {
        const auto end = keys.find(','); std::string name(keys.substr(0, end)); keys = end == std::string_view::npos ? std::string_view{} : keys.substr(end + 1U); const auto times_ = name.find('*'); int n = 1; const auto part = name.find('~'); double stop = -1.0; if (part != std::string::npos) { stop = std::clamp(std::atof(name.c_str() + part + 1U), 0.0, 1.0); name.resize(part); }
        if (times_ != std::string::npos) { n = std::clamp(std::atoi(name.c_str() + times_ + 1U), 1, 100); name.resize(times_); }
        if (stop >= 0.0) { rest_(); (void)key(name, true); (void)key(name, false); while (running_ >= 0.0 && running_ < stop * length_) { idle_ = 0.0; update(1.0 / 60.0); } return true; }
        for (int i = 0; i < n; ++i) { if (!key(name, true)) { if (error != nullptr) *error = "the bench has no key '" + name + "'"; return false; } (void)key(name, false); if (name == "return" || name == "n" || name == "f" || name == "b" || name == "w") rest_(); }
    }
    rest_(); return true;
}
bool LapidaryBench::save(std::string* error) const {
    if (options_.save.empty()) return true; std::error_code none; std::filesystem::create_directories(options_.save.parent_path(), none); const std::filesystem::path fresh = options_.save.string() + ".new";
    { std::ofstream out(fresh, std::ios::binary); out << game_.save(); if (!out) { if (error != nullptr) *error = "cannot write " + fresh.string(); return false; } }
    std::filesystem::rename(fresh, options_.save, none); if (none && error != nullptr) *error = none.message(); return !none;
}
} // namespace dve
