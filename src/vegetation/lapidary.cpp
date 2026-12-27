#include "dve/lapidary.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <sstream>

#include "dve/vegetation.hpp"

namespace dve::lapidary {
namespace {
constexpr std::array<int, 8> kGrits{80, 220, 280, 600, 1200, 3000, 14000, 50000}; // the wheels of the cabbing machine
constexpr std::array<const char*, 3> kOutlines{"oval", "pear", "marquise"};
constexpr std::size_t kLongestText = 64U * 1024U;
bool fail(std::string* error, std::string text) { if (error != nullptr) *error = std::move(text); return false; }
std::string number(float v) { char s[24]; std::snprintf(s, sizeof s, "%.4g", static_cast<double>(v)); return s; }
}

const char* machine_name(Machine m) noexcept { switch (m) { case Machine::Saw: return "saw"; case Machine::Grinder: return "grinder"; case Machine::Dome: return "dome"; case Machine::Facet: return "facets"; default: return "polish"; } }

GemOnBench::Look GemOnBench::look(const geo::GemWorkpiece& worked, int n) const {
    Look r; const float wide = std::max({worked.reach({1, 0, 0}), worked.reach({-1, 0, 0}), worked.reach({0, 0, 1}), worked.reach({0, 0, -1})}), low = -worked.reach({0, -1, 0}), high = worked.reach({0, 1, 0});
    if (wide <= 0.0F || high <= low || n < 2) return r;
    const float step = 2.0F * wide / static_cast<float>(n), tall = (high - low) / static_cast<float>(n); int seen = 0, full = 0;
    for (int i = 0; i < n; ++i) for (int j = 0; j < n; ++j) {
        const float x = -wide + (static_cast<float>(i) + 0.5F) * step, z = -wide + (static_cast<float>(j) + 0.5F) * step, y = worked.height(x, z); if (y < -1.0e8F) continue;
        const geo::Vec3 at = geo::Vec3{x, y - 0.01F, z} + worked.origin(); const geo::OpalSpot s = geo::opal_seam_at(seam, at); const float here = (!opal || opal(at) > 0.0F ? 1.0F : 0.0F) * (1.0F - s.rock);
        r.opal += here; r.colour += precious ? here * s.colour : 0.0F; r.crack += here * s.crack; r.speck += s.speck; ++seen;
        for (int k = 0; k < n; ++k) full += worked.inside({x, low + (static_cast<float>(k) + 0.5F) * tall, z}) ? 1 : 0;
    }
    if (seen > 0) { r.colour /= static_cast<float>(seen); r.opal /= static_cast<float>(seen); r.crack /= static_cast<float>(seen); r.speck /= static_cast<float>(seen); } r.volume = static_cast<float>(full) * step * step * tall; return r;
}

std::vector<Stone> stones(std::string* error) {
    std::vector<Stone> out, wood; std::map<std::string, bool> known;
    for (const auto& p : vegetation::plant_presets(error)) {
        const auto& set = p.spec.settings; const auto is = [&](const char* key, const char* value) { const auto it = set.find(key); return it != set.end() && it->second == value; };
        if (!p.spec.species.starts_with("gem:") || p.spec.species.find("-opal") == std::string::npos || !is("cut", "rough")) continue;
        Stone s{p.name, p.about, p.spec.species + " seed=" + std::to_string(p.spec.seed), is("crust", "opalized-wood")};
        for (const auto& [key, value] : set) if (key != "work" && key != "size" && key != "pose" && key != "polish") s.make += " " + key + "=" + value; // saw and wheels are for the player
        if (!set.contains("bars")) s.make += " bars=2 bar=0.28 bar_gap=0.62"; if (!set.contains("flawed")) s.make += " flawed=0.6"; // the colour lies in two bars with dull potch between them: look before you cut
        if (!known.emplace(s.make, true).second) continue;
        (s.wood ? wood : out).push_back(std::move(s));
    }
    if (!out.empty()) for (std::size_t i = 0; i < kClearStones.size(); ++i) { const auto& c = kClearStones[i]; Stone s{c.name, std::string("clear ") + c.gem + ", for the faceting machine", std::string("gem:") + c.gem + " seed=" + std::to_string(11U + 7U * i) + " cut=rough rock=0 fractures=0 reflections=12"}; s.clear = true; out.push_back(std::move(s)); }
    out.insert(out.end(), std::make_move_iterator(wood.begin()), std::make_move_iterator(wood.end())); if (out.empty() && error != nullptr && error->empty()) *error = "there are no rough opals among the presets"; return out;
}

Game::Game(Rules rules, std::vector<Stone> from, std::uint32_t seed) : rules_(rules), stones_(std::move(from)), seed_(seed) { if (stones_.empty()) stones_ = lapidary::stones(); }

bool Game::take(std::string_view name, std::string* error) {
    const auto it = std::find_if(stones_.begin(), stones_.end(), [&](const Stone& s) { return s.name == name; }); if (it == stones_.end()) return fail(error, "there is no rough called '" + std::string(name) + "'");
    if (it->wood && !wood_open()) return fail(error, "opalized wood opens after " + number(static_cast<float>(rules_.unlockHours)) + " hours at the bench or " + std::to_string(rules_.unlockProCuts) + " pro cuts; so far " + number(static_cast<float>(hours())) + " hours and " + std::to_string(pro_));
    at_ = static_cast<std::size_t>(it - stones_.begin()); steps_.clear(); gem_.reset(); machine_ = it->clear ? Machine::Facet : Machine::Saw; round_ = lap_ = 0; cheat_ = arm_ = 0.0F; loose_ = waxed_ = false; lately_.clear(); turn_ = 0.0F; tilt_ = 90.0F; saw_ = 0.30F; grind_ = 0.05F; ratio_ = 1.3F; outline_ = grit_ = 0; ++taken_; return true;
}
void Game::take_next() {
    std::vector<std::size_t> open; for (std::size_t i = 0; i < stones_.size(); ++i) if ((!stones_[i].wood || wood_open()) && stones_[i].clear == (machine_ == Machine::Facet) && i != at_) open.push_back(i);
    if (open.empty()) { if (at_ < stones_.size()) (void)take(stones_[at_].name); return; }
    (void)take(stones_[open[geo::pcg_u32(seed_ * 9781U + taken_ * 6271U) % open.size()]].name);
}
void Game::lay_down(std::shared_ptr<const GemOnBench> gem) {
    if (gem == nullptr || stone() == nullptr) return; const bool first = gem_ == nullptr; gem_ = std::move(gem); piece_ = gem_->piece; if (first && clear()) sheet_ = make_sheet(which_, gem_->index);
    if (first && steps_.empty()) whole_ = gem_->look(piece_).volume;
}
// No two roughs out of the box are alike: the first comes as its preset, later ones with another inside and another size
float Game::size() const noexcept { const float usual = clear() ? rules_.clearMeters : rules_.sizeMeters; return taken_ < 2U ? usual : usual * (0.65F + 0.85F * std::pow(static_cast<float>(geo::pcg_u32(seed_ * 3571U + taken_ * 911U) % 1000U) * 0.001F, 2.2F)); }
std::string Game::make() const {
    if (stone() == nullptr) return {}; std::string make = stones_[at_].make;
    if (taken_ >= 2U) { const auto at = make.find(" seed="), end = make.find(' ', at + 1U); if (at != std::string::npos) make.replace(at, end - at, " seed=" + std::to_string(1U + geo::pcg_u32(seed_ * 4409U + taken_ * 7727U) % 90000U)); }
    return make + " size=" + number(size()) + (!clear() || loose_ ? "" : !crown_out() ? " dop=1" : waxed_ ? " dop=-1" : " dop=-2") + (steps_.empty() ? std::string() : " work=" + steps_);
}

void Game::aim(float turn, float tilt) noexcept { if (std::isfinite(turn)) { turn_ = std::fmod(turn_ + turn, 360.0F); if (turn_ < 0.0F) turn_ += 360.0F; } if (std::isfinite(tilt)) tilt_ = std::clamp(tilt_ + tilt, -90.0F, 90.0F); }
void Game::more(float by) noexcept { if (!std::isfinite(by)) return; if (machine_ == Machine::Saw) saw_ = std::clamp(saw_ + by, 0.02F, 1.8F); else if (machine_ == Machine::Grinder) grind_ = std::clamp(grind_ + 0.25F * by, 0.005F, 0.25F); else if (machine_ == Machine::Dome) ratio_ = std::clamp(ratio_ + by, 1.0F, 3.0F); }
geo::Vec3 Game::way() const noexcept { const float a = turn_ / 57.29578F, t = tilt_ / 57.29578F; return tilt_ > 89.9F ? geo::Vec3{0, 1, 0} : tilt_ < -89.9F ? geo::Vec3{0, -1, 0} : geo::Vec3{std::cos(t) * std::cos(a), std::sin(t), std::cos(t) * std::sin(a)}; }
float Game::blade_at() const { return gem_ == nullptr ? 0.0F : piece_.reach(way()) - saw_; }

bool Game::work(std::string* error) {
    if (gem_ == nullptr) return fail(error, "no stone lies on the bench yet");
    if (machine_ == Machine::Facet) return clear() ? facet(error) : fail(error, "opal wants a dome, not facets: put it aside and take a clear stone");
    if (clear() && (machine_ == Machine::Dome || machine_ == Machine::Polish || piece_.faceted())) return fail(error, "a clear stone goes on the faceting machine");
    const geo::Vec3 n = way(); const std::string side = number(n.x) + "," + number(n.y) + "," + number(n.z); const bool domed = piece_.dome().x > 0.0F; std::string step;
    if (machine_ == Machine::Saw) step = "saw:" + side + ":" + number(blade_at());
    else if (machine_ == Machine::Grinder) step = domed ? "wear:" + number(grind_) : "grind:" + side + ":" + number(grind_);
    else if (machine_ == Machine::Dome) step = "cab:" + number(ratio_) + ":0.12:" + std::to_string(outline_);
    else step = "sand:" + std::to_string(kGrits[static_cast<std::size_t>(grit_)]) + "x3";
    if (steps_.size() + step.size() > 8000U) return fail(error, "this stone has been worked on long enough");
    if (machine_ == Machine::Saw && domed) return fail(error, "a domed stone is worn and polished, not sawn");
    if (machine_ == Machine::Dome && !domed && std::none_of(piece_.cuts().begin(), piece_.cuts().end(), [](const auto& c) { return c.n.y < -0.95F; })) return fail(error, "a dome needs a flat back: turn the stone over and saw it");
    geo::GemWorkpiece after = piece_; std::string why; if (!geo::work_gem(after, step, why)) return fail(error, machine_ == Machine::Saw ? "the blade misses the stone, or would leave nothing of it" : machine_ == Machine::Grinder ? "too little is left to grind"
        : domed ? "it has a dome already" : "too thin, or too pointed, for a dome");
    piece_ = std::move(after); steps_ += (steps_.empty() ? "" : ";") + step; return true;
}

Score Game::judge() const {
    if (gem_ != nullptr && clear()) return judge_clear(); Score s; if (gem_ == nullptr) return s; const auto l = gem_->look(piece_); const bool rocky = static_cast<bool>(gem_->opal);
    // A clean stone has to be colour all over; in a boulder, a nut or wood the rock is half of the beauty
    s.colour = gem_->precious ? l.colour : l.opal; s.face = std::clamp(s.colour / (rocky ? 0.35F : 0.85F), 0.0F, 1.0F);
    s.left = whole_ > 0.0F ? std::clamp(l.volume / whole_, 0.0F, 1.0F) : 0.0F; s.weight = std::min(1.0F, s.left / 0.10F); s.carats = l.volume * gem_->unit * gem_->unit * gem_->unit * 2.1e6F * 5.0F; s.clean = 1.0F - std::min(1.0F, 22.0F * l.crack + 6.0F * l.speck); // a tenth of the rough is a good yield
    s.polish = piece_.polish(); 
    // Finished means a dome, or for a stone that lives from its rock a slab: a front and a back that lie flat against each other
    const auto& cuts = piece_.cuts(); bool slab = false; for (const auto& a : cuts) for (const auto& b : cuts) slab = slab || geo::dot3(a.n, b.n) < -0.95F;
    s.shape = piece_.dome().x > 0.0F || (rocky && slab) ? 1.0F : 0.4F * std::min(1.0F, static_cast<float>(cuts.size()) / 2.0F);
    if (steps_.empty()) { s.words = "still rough"; return s; }
    s.points = 100.0F * (0.40F * s.face + 0.20F * s.weight + 0.25F * s.polish + 0.15F * s.shape) * (0.70F + 0.30F * s.clean); if (s.shape < 1.0F || !gem_->precious) s.points = std::min(s.points, 0.75F * rules_.proScore); s.pro = s.points >= rules_.proScore; if (s.shape >= 1.0F) s.dollars = s.carats * rules_.caratPrice * std::pow(std::clamp((s.points - 40.0F) / 55.0F, 0.0F, 1.0F), 4.0F) * (gem_->precious ? 1.0F : 0.02F);
    s.rare = s.pro && s.carats >= rules_.rareCarats;
    s.words = s.rare ? "a rare one: large, clean and full of fire" : s.pro ? "a pro cut" : !gem_->precious && s.shape >= 1.0F && s.polish >= 0.8F ? "pretty, but common opal: no fire in it" : s.face < 0.4F ? "the colour is still hidden, or ground away" : s.shape < 1.0F ? (rocky ? "needs a dome, or a flat front and back" : "has no dome yet") : s.clean < 0.6F ? "a crack or a dark speck spoils the face" : s.polish < 0.8F ? "needs finer wheels" : s.weight < 0.5F ? "too much ended up as mud" : "good work"; return s;
}
Score Game::finish() {
    const Score s = judge(); if (gem_ == nullptr || steps_.empty()) return s;
    ++finished_; pro_ += s.pro ? 1 : 0; rare_ += s.rare ? 1 : 0; earned_ += static_cast<double>(s.dollars); best_ = std::max(best_, s.points); gem_.reset(); steps_.clear(); at_ = static_cast<std::size_t>(-1); return s;
}
void Game::tick(double seconds) noexcept { if (gem_ != nullptr && std::isfinite(seconds) && seconds > 0.0) seconds_ += std::min(seconds, 1.0); } // a machine that slept did not work

std::string Game::status() const {
    if (stone() == nullptr) return "empty bench"; std::string t = stones_[at_].name + " | " + machine_name(machine_); const float mm = 500.0F * size(); char s[320]{};
    if (machine_ == Machine::Saw) std::snprintf(s, sizeof s, " takes %.1f mm, turn %.0f, tilt %.0f", static_cast<double>(saw_ * mm), static_cast<double>(turn_), static_cast<double>(tilt_));
    else if (machine_ == Machine::Grinder) std::snprintf(s, sizeof s, " takes %.2f mm, turn %.0f, tilt %.0f", static_cast<double>(grind_ * mm), static_cast<double>(turn_), static_cast<double>(tilt_));
    else if (machine_ == Machine::Dome) std::snprintf(s, sizeof s, " %s, %.1f long", kOutlines[static_cast<std::size_t>(outline_)], static_cast<double>(ratio_));
    else if (machine_ == Machine::Facet) { const auto& r = round(); const float go = to_go(), um = piece_.scratch(facet_at(0)); std::snprintf(s, sizeof s, " %s | %d %s: %.1f deg, %d round from tooth %.2f | lap %s | %.2f mm to go%s", sheet_.name, round_ + 1, r.name.c_str(), static_cast<double>(arm()), r.count, static_cast<double>(tooth()), kLaps[static_cast<std::size_t>(lap_)].name, static_cast<double>(std::max(go, 0.0F) * mm), um < 0.0F ? "" : (", scratches " + number(um) + " um").c_str()); }
    else std::snprintf(s, sizeof s, " grit %d, scratches %.1f um", kGrits[static_cast<std::size_t>(grit_)], static_cast<double>(piece_.scratch()));
    t += s; if (gem_ != nullptr) { const Score j = judge(); std::snprintf(s, sizeof s, " | %.0f points", static_cast<double>(j.points)); t += s; if (clear() && !steps_.empty()) { std::snprintf(s, sizeof s, " (light %.0f%%, facets meet %.0f%%, polish %.0f%%, %.0f%% of the rough left, %.1f ct, $%.0f)", static_cast<double>(100.0F * j.light), static_cast<double>(100.0F * j.match), static_cast<double>(100.0F * j.polish), static_cast<double>(100.0F * j.left), static_cast<double>(j.carats), static_cast<double>(j.dollars)); t += s; } else if (!steps_.empty()) { std::snprintf(s, sizeof s, " (colour on %.0f%% of the face, polish %.0f%%, %.0f%% of the rough left, %.1f ct, $%.0f)", static_cast<double>(100.0F * j.colour), static_cast<double>(100.0F * j.polish), static_cast<double>(100.0F * j.left), static_cast<double>(j.carats), static_cast<double>(j.dollars)); t += s; } t += ", " + j.words; }
    std::snprintf(s, sizeof s, " | %.1f h, %d pro", hours(), pro_); return t + s + (wood_open() ? ", wood open" : "");
}

std::string Game::save() const {
    char s[320]; std::snprintf(s, sizeof s, "dve-lapidary 1\nseed %u\nseconds %.3f\npro %d\nfinished %d\nbest %.3f\ntaken %u\nrare %d\nearned %.2f\n", seed_, seconds_, pro_, finished_, static_cast<double>(best_), taken_, rare_, earned_); std::string t = s;
    if (stone() != nullptr) { t += "stone " + stones_[at_].name + (clear() ? "\nsheet " + std::to_string(which_) + "\nturned " + number(cheat_) + "\nround " + std::to_string(round_) + "\nlap " + std::to_string(lap_) + "\nwax " + (waxed_ ? "1" : "0") : std::string()) + "\nwhole " + number(whole_) + "\n"; if (!steps_.empty()) t += "work " + steps_ + "\n"; } return t;
}
bool Game::load(std::string_view text, std::string* error) {
    if (text.size() > kLongestText) return fail(error, "this is not a saved bench: too long"); std::istringstream in{std::string(text)}; std::string line; if (!std::getline(in, line) || line != "dve-lapidary 1") return fail(error, "this is not a saved bench");
    Game next(rules_, stones_, seed_); std::string held, worked; float whole = 0.0F, cheat = 0.0F; std::array<int, 4> set{};
    while (std::getline(in, line)) {
        if (line.empty()) continue; const auto gap = line.find(' '); const std::string key = line.substr(0, gap), value = gap == std::string::npos ? "" : line.substr(gap + 1U); std::istringstream v(value); bool good = true;
        if (key == "seed") { unsigned long long seed = 0; good = !value.empty() && value.front() >= '0' && value.front() <= '9' && static_cast<bool>(v >> seed) && seed <= 0xFFFFFFFFULL; if (good) next.seed_ = static_cast<std::uint32_t>(seed); } // a save from before the seed was written keeps the seed it was opened with
        else if (key == "seconds") good = static_cast<bool>(v >> next.seconds_) && std::isfinite(next.seconds_) && next.seconds_ >= 0.0;
        else if (key == "pro") good = static_cast<bool>(v >> next.pro_) && next.pro_ >= 0; else if (key == "finished") good = static_cast<bool>(v >> next.finished_) && next.finished_ >= 0;
        else if (key == "best") good = static_cast<bool>(v >> next.best_) && next.best_ >= 0.0F && next.best_ <= 100.0F; else if (key == "taken") good = static_cast<bool>(v >> next.taken_);
        else if (key == "earned") good = static_cast<bool>(v >> next.earned_) && std::isfinite(next.earned_) && next.earned_ >= 0.0;
        else if (key == "rare") good = static_cast<bool>(v >> next.rare_) && next.rare_ >= 0;
        else if (key == "sheet") good = static_cast<bool>(v >> set[0]) && set[0] >= 0 && set[0] < kSheets; else if (key == "round") good = static_cast<bool>(v >> set[1]) && set[1] >= 0 && set[1] < 12;
        else if (key == "lap") good = static_cast<bool>(v >> set[2]) && set[2] >= 0 && set[2] < static_cast<int>(kLaps.size()); else if (key == "wax") good = static_cast<bool>(v >> set[3]) && (set[3] == 0 || set[3] == 1); else if (key == "turned") good = static_cast<bool>(v >> cheat) && std::isfinite(cheat) && std::abs(cheat) <= 6.0F;
        else if (key == "stone") held = value; else if (key == "whole") good = static_cast<bool>(v >> whole) && whole >= 0.0F && whole < 1000.0F; else if (key == "work") worked = value; else good = false;
        if (!good) return fail(error, "the saved bench has a line that makes no sense: " + key);
    }
    if (next.rare_ > next.pro_) return fail(error, "the saved bench counts more rare cuts than pro cuts");
    if (next.pro_ > next.finished_) return fail(error, "the saved bench counts more pro cuts than finished stones");
    if (!held.empty()) { const auto taken = next.taken_; std::string why; if (!next.take(held, &why)) return fail(error, why); next.taken_ = taken; if (worked.size() > 8000U || worked.find_first_of(" \t\r") != std::string::npos) return fail(error, "the saved work makes no sense"); next.steps_ = worked; next.whole_ = whole; if (next.clear()) { next.which_ = set[0]; next.sheet_ = make_sheet(set[0], 1.544F); next.round_ = 0; next.next_round(set[1]); next.lap_ = set[2]; next.waxed_ = set[3] == 1; next.cheat_ = cheat;
        if (worked.find("dop:") != std::string::npos) next.piece_.dop(0.0F, 0.0F, 0.0F); } } // the stone itself comes when it has grown
    else if (!worked.empty()) return fail(error, "the saved bench has work but no stone");
    *this = std::move(next); return true;
}

// ---- torch ----------------------------------------------------------------------------------------
geo::Vec3 Game::touch() const {
    const geo::Vec3 n = way(); float t = 1.0e9F; for (const auto& f : piece_.form()) { const float k = geo::dot3(f.n, n); if (k > 1.0e-4F) t = std::min(t, f.d / k); }
    if (piece_.dome().x > 0.0F) { const auto d = piece_.dome(); t = std::min(t, 1.0F / geo::length3({n.x / d.x, n.y / d.y, n.z / d.z})); } return n * (t < 1.0e8F ? t : 1.0F);
}
Game::Glimpse Game::shine() const {
    Glimpse g; if (gem_ == nullptr) { g.words = "no stone to look into"; return g; } if (clear()) { g.lit = true; g.words = "clean and clear: nothing hides in it"; return g; }
    const geo::Vec3 n = way(), at = touch(); const float mm = 500.0F * size(); const bool cut = piece_.dome().x > 0.0F || std::any_of(piece_.cuts().begin(), piece_.cuts().end(), [&](const auto& f) { return geo::dot3(f.n, at) > f.d - 1.0e-3F; });
    const geo::Vec3 from = at + piece_.origin(); const float cover = cut || !gem_->crust ? 0.0F : std::max(0.0F, gem_->crust(from));
    if (cover > 0.05F) { g.words = "rock keeps the light out here: try another side, or grind a small window"; return g; }
    float left = std::exp(-14.0F * cover), seen = 0.0F; const float step = 0.02F;
    for (float s = 0.03F; s < rules_.torchReach && left > 0.06F; s += step) {
        const geo::Vec3 q = from - n * s; const auto spot = geo::opal_seam_at(gem_->seam, q); const bool rock = spot.rock > 0.5F || (gem_->opal && gem_->opal(q) <= 0.0F);
        if (!piece_.inside(q - piece_.origin())) break; if (rock || spot.speck > 0.5F) { g.dark = true; left *= 0.45F; } if (spot.crack > 0.4F) g.crack = true;
        if (!rock && gem_->precious && g.colour < 0.0F) { seen = spot.colour > 0.35F ? seen + step : 0.0F; if (seen > 0.05F) g.colour = std::max(0.0F, std::round(2.0F * (s - seen) * mm) * 0.5F); } // half millimetres are all an eye can guess
        left *= std::exp(-step * 1.6F); g.deep = s * mm;
    }
    g.lit = g.deep > 0.0F; if (g.deep < 0.12F * mm) { g.words = "something dark stops the light close under the skin"; return g; }
    char t[160]; if (g.colour < 0.0F) std::snprintf(t, sizeof t, "%s for %.0f mm", gem_->precious ? "only dull potch" : "an even glow, no fire", static_cast<double>(g.deep)); else if (g.colour < 0.6F) std::snprintf(t, sizeof t, "colour right under the light"); else std::snprintf(t, sizeof t, "colour about %.1f mm down", static_cast<double>(g.colour));
    g.words = t; if (g.crack) g.words += ", a crack runs through"; if (g.dark) g.words += ", something dark in there"; return g;
}

// ---- facets ---------------------------------------------------------------------------------------
const ClearStone* Game::kind() const noexcept { if (stone() == nullptr) return nullptr; for (const auto& c : kClearStones) if (stone()->name == c.name) return &c; return nullptr; }
void Game::next_sheet() { which_ = (which_ + 1) % kSheets; sheet_ = make_sheet(which_, gem_ ? gem_->index : 1.544F); const bool out = crown_out(); round_ = 0; while (out && round().below() && round_ + 1 < static_cast<int>(sheet_.rounds.size())) ++round_; arm_ = 0.0F; }
float Game::to_go() const {
    if (gem_ == nullptr) return 0.0F; const auto fit = sheet_.fit(piece_); float now = -1.0e9F, want = -1.0e9F; for (int k = 0; k < round().count; ++k) { const auto n = facet_at(k); now = std::max(now, piece_.reach(n)); want = std::max(want, sheet_.target(fit, n)); } return now - want;
}
bool Game::transfer(bool wax, std::string* error) {
    if (gem_ == nullptr || !clear()) return fail(error, "only a clear stone goes from one stick to the other"); if (crown_out()) return fail(error, "the stone already sits on its second stick"); if (!piece_.faceted()) return fail(error, "cut the pavilion first");
    const auto draw = [&](std::uint32_t k) { return static_cast<float>(geo::pcg_u32(seed_ * 6151U + taken_ * 3301U + static_cast<std::uint32_t>(steps_.size()) * 97U + k) % 10000U) * 1.0e-4F; };
    const float turn = (0.4F + 1.1F * draw(1U)) * (draw(2U) < 0.5F ? -1.0F : 1.0F), tilt = wax ? rules_.waxTilt * (0.2F + 0.8F * draw(3U)) : rules_.glueTilt * draw(3U); // teeth are easily put right, a tilt never
    const std::string step = "dop:" + number(tilt) + ":" + number(360.0F * draw(4U)) + ":" + number(std::round(turn * 4.0F) * 0.25F); std::string why; if (!geo::work_gem(piece_, step, why)) return fail(error, why);
    steps_ += (steps_.empty() ? "" : ";") + step; waxed_ = wax; lately_.clear(); cheat_ = arm_ = 0.0F; lap_ = std::min(lap_, 1); while (round().below() && round_ + 1 < static_cast<int>(sheet_.rounds.size())) ++round_; return true;
}
bool Game::facet(std::string* error) {
    const auto& r = round(); if (r.below() && crown_out()) return fail(error, "that side is stuck in the glue now: the crown is what is left to cut"); if (!r.below() && !crown_out()) return fail(error, "the crown is under the stick: turn the stone over first (B with glue, W with wax)");
    const Lap& lap = kLaps[static_cast<std::size_t>(lap_)]; float now = -1.0e9F; bool flat = false; for (int k = 0; k < r.count; ++k) { const auto n = facet_at(k); now = std::max(now, piece_.reach(n)); flat = flat || piece_.scratch(n) >= 0.0F; }
    const float go = to_go(); if (lap.bite <= 0.0F && !flat) return fail(error, "there is no facet here to polish yet");
    float bite = lap.bite; if (lap.grit >= 600) bite = std::clamp(go, 0.0F, bite); else if (go < 1.0e-3F) return fail(error, "these facets meet already: a coarse lap would only make the gem smaller"); // fine laps stop where the arm stops
    const ClearStone* c = kind(); const bool stubborn = c != nullptr && c->stubborn && geo::pcg_u32(seed_ * 5521U + taken_ * 1237U) % 100U < 35U; int passes = lap.bite <= 0.0F ? (stubborn ? 2 : 6) : 3; const float height = now - bite;
    char s[160]; std::snprintf(s, sizeof s, "tier:%s%s:%s/%d:%d:", r.angle < 0.0F ? "-" : "", number(arm()).c_str(), number(tooth()).c_str(), kTeeth, r.count); const std::string same = std::string(s) + "|" + std::to_string(lap.grit); std::string kept = steps_; geo::GemWorkpiece after = piece_;
    if (same == lately_) { const auto last = kept.rfind(';'), x = kept.rfind('x'); passes += std::atoi(kept.c_str() + x + 1U); kept.resize(last == std::string::npos ? 0U : last); after = before_; } // the same round on the same lap: one longer step
    char rest[64]; std::snprintf(rest, sizeof rest, "%.7g:%dx%d", static_cast<double>(height), lap.grit, passes); const std::string step = std::string(s) + rest; if (kept.size() + step.size() > 7900U) return fail(error, "this stone has been worked on long enough");
    const geo::GemWorkpiece first = after; std::string why; if (!geo::work_gem(after, step, why)) return fail(error, "the lap does not reach the stone, or would leave nothing of it");
    before_ = first; lately_ = same; piece_ = std::move(after); steps_ = kept + (kept.empty() ? "" : ";") + step; loose_ = false; return true;
}
Score Game::judge_clear() const {
    Score s; const ClearStone* c = kind(); if (steps_.empty()) { s.words = "still rough"; return s; }
    const float volume = gem_->look(piece_, 40).volume; s.left = whole_ > 0.0F ? std::clamp(volume / whole_, 0.0F, 1.0F) : 0.0F; s.weight = std::min(1.0F, s.left / rules_.clearYield); s.carats = volume * std::pow(gem_->unit, 3.0F) * (c ? c->density : 2.65F) * 5.0e6F;
    const auto fit = sheet_.fit(piece_); s.match = volume > 0.0F ? std::clamp((sheet_.volume * fit.size * fit.size * fit.size / volume - 0.72F) / 0.24F, 0.0F, 1.0F) : 0.0F; s.light = s.face = s.colour = std::clamp(light_return(piece_, gem_->index, 18).back / std::max(sheet_.light, 0.05F), 0.0F, 1.0F);
    int faces = 0, skin = 0, above = 0; for (const auto& f : piece_.form()) {
        ++faces; const float um = piece_.scratch(f.n), lean = std::acos(std::clamp(std::abs(f.n.y), 0.0F, 1.0F)) * 57.29578F; if (um < 0.0F) { ++skin; continue; } above += f.n.y > 0.05F ? 1 : 0;
        const bool ground = std::any_of(sheet_.rounds.begin(), sheet_.rounds.end(), [&](const Round& r) { return r.frosted && f.n.y < 0.0F && std::abs(std::abs(r.angle) - lean) < 0.6F; }); s.polish += ground ? (um > 40.0F ? 0.4F : um < 6.0F ? 0.4F : 1.0F) : geo::GemWorkpiece::polish_of(um);
    }
    // Facets that stand beside those of the sheet: a turned crown, a stone that shifted in the wax
    float beside = 0.0F; int counted = 0; for (const auto& f : piece_.form()) { if (piece_.scratch(f.n) < 0.0F) continue; float best = -1.0F; for (const auto& g : sheet_.gem.form()) best = std::max(best, geo::dot3(f.n, g.n)); beside += std::acos(std::clamp(best, -1.0F, 1.0F)) * 57.29578F; ++counted; }
    if (counted > 0) s.match *= 1.0F - 0.7F * std::clamp((beside / static_cast<float>(counted) - 0.12F) / 1.1F, 0.0F, 1.0F);
    s.polish /= static_cast<float>(std::max(faces, 1)); const bool whole = skin == 0 && above > 0 && crown_out(); s.shape = whole ? 1.0F : 0.5F * (1.0F - static_cast<float>(skin) / static_cast<float>(std::max(faces, 1)));
    s.points = 100.0F * (0.30F * s.light + 0.25F * s.match + 0.25F * s.polish + 0.10F * s.weight + 0.10F * s.shape); if (!whole) s.points = std::min(s.points, 0.6F * rules_.proClearScore); s.pro = s.points >= rules_.proClearScore; s.rare = s.pro && s.carats >= rules_.rareClearCarats;
    if (whole) s.dollars = s.carats * (c ? c->caratPrice : 20.0F) * std::pow(std::clamp((s.points - 40.0F) / 55.0F, 0.0F, 1.0F), 4.0F);
    const float off = piece_.turned() + cheat_; const bool crooked = crown_out() && above > 0 && std::abs(off) > 0.2F; char t[120];
    if (crooked && s.points < rules_.proClearScore) { std::snprintf(t, sizeof t, "the crown sits %.2f teeth off: turn it back with %s", static_cast<double>(std::abs(off)), off > 0.0F ? "left" : "right"); s.words = t; }
    else if (whole && piece_.tilted() > 0.7F && !s.pro) s.words = waxed_ ? "the rim is thicker on one side: the stone shifted in the wax" : "the rim is thicker on one side";
    else s.words = s.rare ? "a rare one: large, bright and true" : s.pro ? "a pro cut" : !crown_out() ? "the pavilion takes shape" : skin > 0 || above == 0 ? "some of the rough is still there" : s.match < 0.6F ? "the facets do not meet yet" : s.light < 0.7F ? "light falls through instead of coming back" : s.polish < 0.85F ? "needs finer laps" : s.weight < 0.5F ? "too much ended up as mud" : "good work";
    return s;
}
} // namespace dve::lapidary
