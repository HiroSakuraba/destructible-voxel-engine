#include "dve/player/lapidary_bench.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <thread>

#include "dve/transform.hpp"

namespace dve {
namespace {
using lapidary::Machine;
constexpr float kDegrees = 0.017453293F;
// Where things stand on the bench, and where each machine touches a stone (metres; measured on the models)
constexpr Float3 kSaw{-0.78F, 0.0F, 0.0F}, kCab{0.0F, 0.0F, 0.0F}, kFacet{0.70F, 0.0F, 0.0F}, kDops{1.02F, 0.0F, -0.14F};
constexpr Float3 kBlade{0.105F, 0.112F, 0.0F}, kShaft{0.0F, 0.167F, 0.0F}, kLap{-0.115F, 0.19F, -0.02F};
constexpr float kTable = 0.1255F, kWheel = 0.0752F, kBelow = 24.0F * kDegrees; // saw table; radius of a wheel; how far below its middle a stone is held against it
constexpr std::array<float, 8> kWheelAt{-0.148F, -0.193F, -0.238F, 0.148F, 0.193F, 0.238F, -0.281F, 0.281F}; // from coarse to the finest polish
const char* const kParts[] = {"Bench", "BenchSaw_Body", "BenchSaw_Shaft", "CabbingMachine_Body", "CabbingMachine_WheelShaft", "FacetingMachine_Body", "FacetingMachine_Lap", "DopSet", "Stick", "Laser"};

Float3 plus(Float3 a, Float3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Float3 minus(Float3 a, Float3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Float3 times(Float3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
Float3 f(geo::Vec3 v) { return {v.x, v.y, v.z}; }
geo::Vec3 v(Float3 a) { return {a.x, a.y, a.z}; }
float ease(float t) { t = std::clamp(t, 0.0F, 1.0F); return t * t * (3.0F - 2.0F * t); }
// The shortest turn that takes a to b
Quaternion turn_to(Float3 a, Float3 b) {
    a = normalize(a); b = normalize(b); const float d = dot(a, b); if (d < -0.9999F) return quaternion_from_axis_angle(std::abs(a.x) < 0.9F ? normalize(Float3{0.0F, a.z, -a.y}) : normalize(Float3{-a.z, 0.0F, a.x}), 3.1415927F);
    return normalize(Quaternion{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 1.0F + d});
}
RigidTransform about(Float3 pivot, Float3 axis, float radians, Float3 at) { const Quaternion q = quaternion_from_axis_angle(axis, radians); return make_rigid_transform(plus(at, minus(pivot, rotate(q, pivot))), q); }
}

LapidaryBench::LapidaryBench(const LapidaryBenchOptions& options) : options_(options), game_(options.rules, {}, options.seed) {}
LapidaryBench::~LapidaryBench() { if (growing_.valid()) growing_.wait(); (void)save(); }

std::unique_ptr<LapidaryBench> LapidaryBench::open(const LapidaryBenchOptions& options, std::string* error) {
    std::unique_ptr<LapidaryBench> b(new LapidaryBench(options)); const auto fail = [&](std::string why) { if (error != nullptr) *error = std::move(why); b->options_.save.clear(); return nullptr; };
    for (const char* name : kParts) {
        auto read = read_dmesh(options.machines / (std::string(name) + ".dmesh")); if (!read) return fail("lapidary: " + (options.machines / (std::string(name) + ".dmesh")).string() + ": " + read.error);
        b->parts_.emplace_back(name, std::make_shared<const CookedPolygonAsset>(std::move(read.asset)));
    }
    std::string why;
    if (!options.save.empty() && std::filesystem::exists(options.save)) {
        std::ifstream in(options.save, std::ios::binary); std::string text{std::istreambuf_iterator<char>(in), {}};
        if (!in || !b->game_.load(text, &why)) return fail("lapidary: " + options.save.string() + ": " + (why.empty() ? "cannot be read" : why)); // never written over by an empty bench
    }
    if (!options.stone.empty() && (b->game_.stone() == nullptr || b->game_.stone()->name != options.stone)) { if (!b->game_.take(options.stone, &why)) return fail("lapidary: " + why); }
    if (b->game_.stone() == nullptr) b->game_.take_next();
    if (b->game_.stone() == nullptr) return fail("lapidary: there are no rough opals among the presets");
    b->grow(true); if (!b->take_grown(true)) return fail("lapidary: " + b->words_);
    b->say("1 saw  2 grinder  3 dome  4 polish  arrows aim  B turn over  [ ] less, more  Enter work  F finish  N next stone"); b->settle(); return b;
}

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

geo::Vec3 LapidaryBench::side() const { return game_.machine() == Machine::Saw || game_.machine() == Machine::Grinder ? (field_.groups.empty() || !field_.groups.front().plant->gem || field_.groups.front().plant->gem->piece.dome().x <= 0.0F ? game_.way() : geo::Vec3{0, 1, 0}) : geo::Vec3{0, 1, 0}; }

// What the eye looks at while this machine is in use
Float3 LapidaryBench::spot() const {
    if (game_.machine() == Machine::Saw) return plus(kSaw, {kBlade.x + 0.012F, kTable + 0.018F, 0.055F});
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
    if (game_.machine() == Machine::Saw && inspect_ <= 0.0) { // on the table, the side that comes off towards the fence
        p.turn = turn_to(f(n), {-1.0F, 0.0F, 0.0F}); const float low = gem ? gem->piece.reach(v(rotate(conjugate(p.turn), {0.0F, -1.0F, 0.0F}))) * unit : 0.01F;
        p.place = plus(kSaw, {kBlade.x + game_.blade_at() * unit, kTable + low + 0.0015F, 0.092F}); return p;
    }
    p.turn = turn_to(f(n), normalize(game_.machine() == Machine::Saw ? Float3{0.62F, 0.50F, 0.60F} : Float3{0.05F, 0.62F, 0.78F})); // held up to the eye
    p.place = game_.machine() == Machine::Saw ? plus(kSaw, {kBlade.x + 0.045F, kTable + 0.052F, 0.070F}) : spot(); return p;
}
LapidaryBench::Pose LapidaryBench::at_work() const {
    Pose p; const auto& gem = field_.groups.front().plant->gem; const float unit = gem ? gem->unit : 0.015F; const geo::Vec3 n = workedSide_;
    if (game_.machine() == Machine::Saw) { p = rest(); p.place.z = kSaw.z - 0.085F; return p; }
    const Float3 out{0.0F, -std::sin(kBelow), std::cos(kBelow)}; const float reach = gem ? gem->piece.reach(n) * unit : 0.01F; const float t = static_cast<float>(running_ / length_);
    const Quaternion sway = quaternion_from_axis_angle({1.0F, 0.0F, 0.0F}, game_.machine() == Machine::Grinder ? 0.06F * std::sin(18.0F * t) : 0.55F * std::sin(15.0F * t)); // a dome is rocked and turned, a flat only pressed on
    const Quaternion roll = quaternion_from_axis_angle(out, game_.machine() == Machine::Grinder ? 0.0F : 5.0F * t); p.turn = multiply(sway, multiply(roll, turn_to(f(n), times(out, -1.0F))));
    const Float3 wheel = plus(kCab, {spot().x - kCab.x + 0.006F * std::sin(21.0F * t), kShaft.y, kShaft.z}); p.place = plus(wheel, times(out, kWheel + reach + 0.0004F)); return p;
}

bool LapidaryBench::busy() const noexcept { return running_ >= 0.0 || growing_.valid(); }

bool LapidaryBench::key(std::string_view name, bool down) {
    if (name == "return") { if (!down) { held_ = -1.0; return true; } if (held_ >= 0.0) return true; held_ = 0.0; }
    else if (!down) return name == "1" || name == "2" || name == "3" || name == "4" || name == "left" || name == "right" || name == "up" || name == "down" || name == "[" || name == "]" || name == "f" || name == "n" || name == "b";
    idle_ = 0.0; std::string why; const Machine m = game_.machine(); const bool aims = m == Machine::Saw || m == Machine::Grinder;
    if (name == "return") {
        if (running_ >= 0.0) return true;
        workedSide_ = side(); inspect_ = 0.0; if (!game_.work(&why)) { held_ = -1.0; say(why); return true; }
        running_ = 0.0; length_ = m == Machine::Saw ? 2.6 : m == Machine::Dome ? 2.4 : 1.1; grow(true); say(m == Machine::Saw ? "sawing" : m == Machine::Polish ? "polishing" : m == Machine::Dome ? "shaping the dome" : "grinding"); return true;
    }
    if (running_ >= 0.0 && (name == "1" || name == "2" || name == "3" || name == "4" || name == "f" || name == "n")) return true; // hands are full
    if (name == "1" || name == "2" || name == "3" || name == "4") { game_.choose(static_cast<Machine>(name[0] - '1')); inspect_ = 0.0; say("ready"); return true; }
    if (name == "left" || name == "right") { const float s = name == "left" ? -1.0F : 1.0F; if (aims) game_.aim(15.0F * s, 0.0F); else if (m == Machine::Dome) game_.more(0.1F * s); else game_.next_grit(); inspect_ = 0.0; say("ready"); return true; }
    if (name == "up" || name == "down") { if (aims) game_.aim(0.0F, name == "up" ? 15.0F : -15.0F); else if (m == Machine::Dome) game_.next_outline(); else game_.next_grit(); inspect_ = 0.0; say("ready"); return true; }
    if (name == "[" || name == "]") { game_.more(name == "[" ? -0.05F : 0.05F); inspect_ = 0.0; say("ready"); return true; }
    if (name == "b") { if (aims) game_.aim(0.0F, game_.way().y >= 0.0F ? -180.0F : 180.0F); inspect_ = 0.0; say(aims ? "turned over" : "ready"); return true; }
    if (name == "f") {
        if (game_.steps().empty()) { say("nothing has been cut yet"); return true; }
        const bool locked = !game_.wood_open(); const auto s = game_.finish(); char t[240]; std::snprintf(t, sizeof t, "finished: %.0f points, %.1f ct, $%.0f, %s%s", static_cast<double>(s.points), static_cast<double>(s.carats), static_cast<double>(s.dollars), s.words.c_str(), locked && game_.wood_open() ? ". Opalized wood is open now!" : ""); if (growing_.valid()) growing_.wait(), (void)growing_.get();
        game_.take_next(); grow(true); (void)save(); say(t); return true;
    }
    if (name == "n") { if (growing_.valid()) growing_.wait(), (void)growing_.get(); game_.take_next(); grow(true); say("a new stone"); return true; }
    return false;
}

void LapidaryBench::update(double seconds) {
    seconds = std::clamp(seconds, 0.0, 0.25); game_.tick(seconds); idle_ += seconds; sinceSave_ += seconds; const bool works = running_ >= 0.0;
    spin_ = std::fmod(spin_ + static_cast<float>(seconds) * (works ? 47.0F : 9.0F), 6.2831853F); atSaw_ += ((game_.machine() == Machine::Saw ? 1.0F : 0.0F) - atSaw_) * static_cast<float>(1.0 - std::exp(-5.0 * seconds));
    if (inspect_ > 0.0) inspect_ = std::max(0.0, inspect_ - seconds);
    if (works) { running_ += seconds; if (running_ >= length_ && !growing_.valid()) { running_ = -1.0; inspect_ = game_.machine() == Machine::Saw ? 6.0 : 0.0; say(game_.judge().words); } }
    if (take_grown(false) && shown_ != game_.make()) grow(true);
    if (!growing_.valid() && shown_ != game_.make()) grow(true);
    if (held_ >= 0.0 && running_ < 0.0) { held_ += seconds; if (held_ > 0.15 && game_.machine() != Machine::Saw && game_.machine() != Machine::Dome) { held_ = -1.0; (void)key("return", true); } } // grind, and grind, and grind
    if (idle_ > 1.5 && shownDraft_ && !busy()) grow(false); // time to look at it closely
    if (sinceSave_ > 60.0) { sinceSave_ = 0.0; (void)save(); }
    // The hand follows; the bench glides past below it
    const float near_ = static_cast<float>(1.0 - std::exp(-9.0 * seconds)); Pose to = rest();
    if (running_ >= 0.0) { const float t = static_cast<float>(running_ / length_), in = ease(t / 0.22F) * (game_.machine() == Machine::Saw ? 1.0F : ease((1.0F - t) / 0.18F)); const Pose w = at_work(); if (game_.machine() == Machine::Saw) to.place.z += (w.place.z - to.place.z) * ease(t); else { to.place = plus(times(to.place, 1.0F - in), times(w.place, in)); to.turn = interpolate_rigid_transform(make_rigid_transform({}, to.turn), make_rigid_transform({}, w.turn), in).rotation; } }
    const float quick = running_ >= 0.0 ? std::min(1.0F, 3.0F * near_) : near_; stone_.place = plus(times(stone_.place, 1.0F - quick), times(to.place, quick)); stone_.turn = interpolate_rigid_transform(make_rigid_transform({}, stone_.turn), make_rigid_transform({}, to.turn), quick).rotation;
    look_ = plus(times(look_, 1.0F - near_), times(spot(), near_)); closer_ += (nearness() - closer_) * 0.35F * near_; settle();
}
void LapidaryBench::settle() {
    if (fresh_ && look_.x == 0.0F && look_.y == 0.0F) { look_ = spot(); stone_ = rest(); closer_ = nearness(); } fresh_ = false; if (field_.groups.empty()) return;
    const auto& gem = field_.groups.front().plant->gem; const Float3 middle = gem ? Float3{gem->middle[0], gem->middle[1], gem->middle[2]} : Float3{}; const Float3 at = minus(minus(stone_.place, look_), rotate(stone_.turn, middle));
    for (auto& g : field_.groups) for (auto& i : g.instances) { i.x = at.x; i.y = at.y; i.z = at.z; i.qx = stone_.turn.x; i.qy = stone_.turn.y; i.qz = stone_.turn.z; i.qw = stone_.turn.w; }
}
vegetation::VegetationViewpoint LapidaryBench::view() const {
    vegetation::VegetationViewpoint p; p.name = "bench"; const float saw = atSaw_; p.position = times(Float3{0.03F + 0.19F * saw, 0.115F + 0.045F * saw, 0.26F - 0.04F * saw}, closer_); p.target = {0.0F, 0.004F, 0.0F}; p.verticalFieldOfViewRadians = 0.62F; p.light = field_.light; return p;
}
void LapidaryBench::add_objects(std::vector<GameRenderObject>& to) const {
    const Float3 low = times(look_, -1.0F); const auto& gem = field_.groups.empty() ? nullptr : field_.groups.front().plant->gem; const bool saw = game_.machine() == Machine::Saw;
    for (std::size_t i = 0; i < parts_.size(); ++i) {
        const auto& [name, mesh] = parts_[i]; GameRenderObject o; o.id = 0x7FE00000U + i; o.kind = GameGeometryKind::Polygon; o.polygon = mesh.get(); o.collision = false; RigidTransform t = make_rigid_transform({}, {});
        if (name == "Bench") t.position = plus(low, {0.12F, 0.0F, 0.0F});
        else if (name == "BenchSaw_Body") t.position = plus(low, kSaw); else if (name == "BenchSaw_Shaft") t = about(kBlade, {1.0F, 0.0F, 0.0F}, spin_, plus(low, kSaw)); else if (name == "CabbingMachine_Body") t.position = plus(low, kCab); else if (name == "CabbingMachine_WheelShaft") t = about(kShaft, {1.0F, 0.0F, 0.0F}, spin_, plus(low, kCab));
        else if (name == "FacetingMachine_Body") t.position = plus(low, kFacet); else if (name == "FacetingMachine_Lap") t = about(kLap, {0.0F, 1.0F, 0.0F}, 0.0F, plus(low, kFacet)); else if (name == "DopSet") t.position = plus(low, plus(kDops, {0.56F, 0.0F, 0.0F}));
        else if (name == "Laser") { if (!saw || inspect_ > 0.0 || running_ >= 0.0 || !gem) continue; t.position = plus(low, plus(kSaw, {kBlade.x, kTable + 0.027F, 0.092F})); }
        else if (name == "Stick") { if (saw || !gem) continue; const geo::Vec3 n = running_ >= 0.0 ? workedSide_ : side(); const Float3 back = f(n * (-gem->piece.reach(n * -1.0F) * gem->unit)); t = make_rigid_transform(plus(minus(stone_.place, look_), rotate(stone_.turn, back)), multiply(stone_.turn, turn_to({0.0F, 1.0F, 0.0F}, f(n)))); }
        o.transform = t; to.push_back(o);
    }
}

bool LapidaryBench::play(std::string_view keys, std::string* error) {
    const auto rest_ = [&] { for (int i = 0; i < 4000 && (busy() || i < 40); ++i) { if (growing_.valid() && running_ < 0.0) growing_.wait(); else if (growing_.valid() && running_ > length_) growing_.wait(); idle_ = 0.0; update(1.0 / 30.0); } };
    rest_(); while (!keys.empty()) {
        const auto end = keys.find(','); std::string name(keys.substr(0, end)); keys = end == std::string_view::npos ? std::string_view{} : keys.substr(end + 1U); const auto times_ = name.find('*'); int n = 1; const auto part = name.find('~'); double stop = -1.0; if (part != std::string::npos) { stop = std::clamp(std::atof(name.c_str() + part + 1U), 0.0, 1.0); name.resize(part); }
        if (times_ != std::string::npos) { n = std::clamp(std::atoi(name.c_str() + times_ + 1U), 1, 100); name.resize(times_); }
        if (stop >= 0.0) { rest_(); (void)key(name, true); (void)key(name, false); while (running_ >= 0.0 && running_ < stop * length_) { idle_ = 0.0; update(1.0 / 60.0); } return true; }
        for (int i = 0; i < n; ++i) { if (!key(name, true)) { if (error != nullptr) *error = "the bench has no key '" + name + "'"; return false; } (void)key(name, false); if (name == "return" || name == "n" || name == "f") rest_(); }
    }
    rest_(); return true;
}
bool LapidaryBench::save(std::string* error) const {
    if (options_.save.empty()) return true; std::error_code none; std::filesystem::create_directories(options_.save.parent_path(), none); const std::filesystem::path fresh = options_.save.string() + ".new";
    { std::ofstream out(fresh, std::ios::binary); out << game_.save(); if (!out) { if (error != nullptr) *error = "cannot write " + fresh.string(); return false; } }
    std::filesystem::rename(fresh, options_.save, none); if (none && error != nullptr) *error = none.message(); return !none;
}
} // namespace dve
