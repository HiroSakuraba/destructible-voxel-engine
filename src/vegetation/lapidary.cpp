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

const char* machine_name(Machine m) noexcept { switch (m) { case Machine::Saw: return "saw"; case Machine::Grinder: return "grinder"; case Machine::Dome: return "dome"; default: return "polish"; } }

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
    out.insert(out.end(), std::make_move_iterator(wood.begin()), std::make_move_iterator(wood.end())); if (out.empty() && error != nullptr && error->empty()) *error = "there are no rough opals among the presets"; return out;
}

Game::Game(Rules rules, std::vector<Stone> from, std::uint32_t seed) : rules_(rules), stones_(std::move(from)), seed_(seed) { if (stones_.empty()) stones_ = lapidary::stones(); }

bool Game::take(std::string_view name, std::string* error) {
    const auto it = std::find_if(stones_.begin(), stones_.end(), [&](const Stone& s) { return s.name == name; }); if (it == stones_.end()) return fail(error, "there is no rough opal called '" + std::string(name) + "'");
    if (it->wood && !wood_open()) return fail(error, "opalized wood opens after " + number(static_cast<float>(rules_.unlockHours)) + " hours at the bench or " + std::to_string(rules_.unlockProCuts) + " pro cuts; so far " + number(static_cast<float>(hours())) + " hours and " + std::to_string(pro_));
    at_ = static_cast<std::size_t>(it - stones_.begin()); steps_.clear(); gem_.reset(); machine_ = Machine::Saw; turn_ = 0.0F; tilt_ = 90.0F; saw_ = 0.30F; grind_ = 0.05F; ratio_ = 1.3F; outline_ = grit_ = 0; ++taken_; return true;
}
void Game::take_next() {
    std::vector<std::size_t> open; for (std::size_t i = 0; i < stones_.size(); ++i) if ((!stones_[i].wood || wood_open()) && i != at_) open.push_back(i);
    if (open.empty()) { if (at_ < stones_.size()) (void)take(stones_[at_].name); return; }
    (void)take(stones_[open[geo::pcg_u32(seed_ * 9781U + taken_ * 6271U) % open.size()]].name);
}
void Game::lay_down(std::shared_ptr<const GemOnBench> gem) {
    if (gem == nullptr || stone() == nullptr) return; const bool first = gem_ == nullptr; gem_ = std::move(gem); piece_ = gem_->piece;
    if (first && steps_.empty()) whole_ = gem_->look(piece_).volume;
}
// No two roughs out of the box are alike: the first comes as its preset, later ones with another inside and another size
float Game::size() const noexcept { return taken_ < 2U ? rules_.sizeMeters : rules_.sizeMeters * (0.65F + 0.85F * std::pow(static_cast<float>(geo::pcg_u32(seed_ * 3571U + taken_ * 911U) % 1000U) * 0.001F, 2.2F)); }
std::string Game::make() const {
    if (stone() == nullptr) return {}; std::string make = stones_[at_].make;
    if (taken_ >= 2U) { const auto at = make.find(" seed="), end = make.find(' ', at + 1U); if (at != std::string::npos) make.replace(at, end - at, " seed=" + std::to_string(1U + geo::pcg_u32(seed_ * 4409U + taken_ * 7727U) % 90000U)); }
    return make + " size=" + number(size()) + (steps_.empty() ? std::string() : " work=" + steps_);
}

void Game::aim(float turn, float tilt) noexcept { if (std::isfinite(turn)) { turn_ = std::fmod(turn_ + turn, 360.0F); if (turn_ < 0.0F) turn_ += 360.0F; } if (std::isfinite(tilt)) tilt_ = std::clamp(tilt_ + tilt, -90.0F, 90.0F); }
void Game::more(float by) noexcept { if (!std::isfinite(by)) return; if (machine_ == Machine::Saw) saw_ = std::clamp(saw_ + by, 0.02F, 1.8F); else if (machine_ == Machine::Grinder) grind_ = std::clamp(grind_ + 0.25F * by, 0.005F, 0.25F); else if (machine_ == Machine::Dome) ratio_ = std::clamp(ratio_ + by, 1.0F, 3.0F); }
geo::Vec3 Game::way() const noexcept { const float a = turn_ / 57.29578F, t = tilt_ / 57.29578F; return tilt_ > 89.9F ? geo::Vec3{0, 1, 0} : tilt_ < -89.9F ? geo::Vec3{0, -1, 0} : geo::Vec3{std::cos(t) * std::cos(a), std::sin(t), std::cos(t) * std::sin(a)}; }
float Game::blade_at() const { return gem_ == nullptr ? 0.0F : piece_.reach(way()) - saw_; }

bool Game::work(std::string* error) {
    if (gem_ == nullptr) return fail(error, "no stone lies on the bench yet");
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
    Score s; if (gem_ == nullptr) return s; const auto l = gem_->look(piece_); const bool rocky = static_cast<bool>(gem_->opal);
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
    if (stone() == nullptr) return "empty bench"; std::string t = stones_[at_].name + " | " + machine_name(machine_); const float mm = 500.0F * size(); char s[200]{};
    if (machine_ == Machine::Saw) std::snprintf(s, sizeof s, " takes %.1f mm, turn %.0f, tilt %.0f", static_cast<double>(saw_ * mm), static_cast<double>(turn_), static_cast<double>(tilt_));
    else if (machine_ == Machine::Grinder) std::snprintf(s, sizeof s, " takes %.2f mm, turn %.0f, tilt %.0f", static_cast<double>(grind_ * mm), static_cast<double>(turn_), static_cast<double>(tilt_));
    else if (machine_ == Machine::Dome) std::snprintf(s, sizeof s, " %s, %.1f long", kOutlines[static_cast<std::size_t>(outline_)], static_cast<double>(ratio_));
    else std::snprintf(s, sizeof s, " grit %d, scratches %.1f um", kGrits[static_cast<std::size_t>(grit_)], static_cast<double>(piece_.scratch()));
    t += s; if (gem_ != nullptr) { const Score j = judge(); std::snprintf(s, sizeof s, " | %.0f points", static_cast<double>(j.points)); t += s; if (!steps_.empty()) { std::snprintf(s, sizeof s, " (colour on %.0f%% of the face, polish %.0f%%, %.0f%% of the rough left, %.1f ct, $%.0f)", static_cast<double>(100.0F * j.colour), static_cast<double>(100.0F * j.polish), static_cast<double>(100.0F * j.left), static_cast<double>(j.carats), static_cast<double>(j.dollars)); t += s; } t += ", " + j.words; }
    std::snprintf(s, sizeof s, " | %.1f h, %d pro", hours(), pro_); return t + s + (wood_open() ? ", wood open" : "");
}

std::string Game::save() const {
    char s[240]; std::snprintf(s, sizeof s, "dve-lapidary 1\nseconds %.3f\npro %d\nfinished %d\nbest %.3f\ntaken %u\nrare %d\nearned %.2f\n", seconds_, pro_, finished_, static_cast<double>(best_), taken_, rare_, earned_); std::string t = s;
    if (stone() != nullptr) { t += "stone " + stones_[at_].name + "\nwhole " + number(whole_) + "\n"; if (!steps_.empty()) t += "work " + steps_ + "\n"; } return t;
}
bool Game::load(std::string_view text, std::string* error) {
    if (text.size() > kLongestText) return fail(error, "this is not a saved bench: too long"); std::istringstream in{std::string(text)}; std::string line; if (!std::getline(in, line) || line != "dve-lapidary 1") return fail(error, "this is not a saved bench");
    Game next(rules_, stones_, seed_); std::string held, worked; float whole = 0.0F;
    while (std::getline(in, line)) {
        if (line.empty()) continue; const auto gap = line.find(' '); const std::string key = line.substr(0, gap), value = gap == std::string::npos ? "" : line.substr(gap + 1U); std::istringstream v(value); bool good = true;
        if (key == "seconds") good = static_cast<bool>(v >> next.seconds_) && std::isfinite(next.seconds_) && next.seconds_ >= 0.0;
        else if (key == "pro") good = static_cast<bool>(v >> next.pro_) && next.pro_ >= 0; else if (key == "finished") good = static_cast<bool>(v >> next.finished_) && next.finished_ >= 0;
        else if (key == "best") good = static_cast<bool>(v >> next.best_) && next.best_ >= 0.0F && next.best_ <= 100.0F; else if (key == "taken") good = static_cast<bool>(v >> next.taken_);
        else if (key == "earned") good = static_cast<bool>(v >> next.earned_) && std::isfinite(next.earned_) && next.earned_ >= 0.0;
        else if (key == "rare") good = static_cast<bool>(v >> next.rare_) && next.rare_ >= 0;
        else if (key == "stone") held = value; else if (key == "whole") good = static_cast<bool>(v >> whole) && whole >= 0.0F && whole < 1000.0F; else if (key == "work") worked = value; else good = false;
        if (!good) return fail(error, "the saved bench has a line that makes no sense: " + key);
    }
    if (next.rare_ > next.pro_) return fail(error, "the saved bench counts more rare cuts than pro cuts");
    if (next.pro_ > next.finished_) return fail(error, "the saved bench counts more pro cuts than finished stones");
    if (!held.empty()) { const auto taken = next.taken_; std::string why; if (!next.take(held, &why)) return fail(error, why); next.taken_ = taken; if (worked.size() > 8000U || worked.find_first_of(" \t\r") != std::string::npos) return fail(error, "the saved work makes no sense"); next.steps_ = worked; next.whole_ = whole; }
    else if (!worked.empty()) return fail(error, "the saved bench has work but no stone");
    *this = std::move(next); return true;
}
} // namespace dve::lapidary
