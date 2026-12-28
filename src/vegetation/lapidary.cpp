#include "dve/lapidary.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <future>
#include <map>
#include <sstream>

#include "dve/vegetation.hpp"

namespace dve::lapidary {
namespace {
constexpr std::array<int, 8> kGrits{80, 220, 280, 600, 1200, 3000, 14000, 50000}; // the wheels of the cabbing machine
constexpr std::array<const char*, 3> kOutlines{"oval", "pear", "marquise"};
constexpr std::size_t kLongestText = 32U * 1024U * 1024U, kLongestWork = 40000U; // a display case holds many stones
std::string sheet_word(int which) { std::string w = kSheetNames[static_cast<std::size_t>(which)]; std::replace(w.begin(), w.end(), ' ', '_'); return w; }
int challenge_of(const std::string& word) { for (std::size_t i = 0; i < kChallenge.size(); ++i) if (word == sheet_word(kChallenge[i])) return static_cast<int>(i); return -1; }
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
        if (!p.spec.species.starts_with("gem:") || p.spec.species.find("-opal") == std::string::npos || !is("cut", "rough") || set.contains("inside")) continue; // a saw would not go through what is in it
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
    at_ = static_cast<std::size_t>(it - stones_.begin()); steps_.clear(); gem_.reset(); machine_ = it->clear ? Machine::Facet : Machine::Saw; round_ = lap_ = 0; cheat_ = arm_ = 0.0F; loose_ = waxed_ = false; lately_.clear(); turn_ = 0.0F; tilt_ = 90.0F; saw_ = 0.30F; grind_ = 0.05F; ratio_ = 1.3F; outline_ = grit_ = 0; trial_ = -1; best_opal_.reset(); ++taken_; return true;
}
void Game::take_next() {
    std::vector<std::size_t> open; for (std::size_t i = 0; i < stones_.size(); ++i) if ((!stones_[i].wood || wood_open()) && stones_[i].clear == (machine_ == Machine::Facet) && i != at_) open.push_back(i);
    if (open.empty()) { if (at_ < stones_.size()) (void)take(stones_[at_].name); return; }
    (void)take(stones_[open[geo::pcg_u32(seed_ * 9781U + taken_ * 6271U) % open.size()]].name);
}
void Game::lay_down(std::shared_ptr<const GemOnBench> gem) {
    if (gem == nullptr || stone() == nullptr) return; const bool first = gem_ == nullptr; gem_ = std::move(gem); piece_ = gem_->piece; if (first && clear()) { sheet_ = make_sheet(which_, gem_->index); round_ = std::min(round_, static_cast<int>(sheet_.rounds.size()) - 1); }
    if (first && steps_.empty()) whole_ = gem_->look(piece_).volume;
}
// No two roughs out of the box are alike: the first comes as its preset, later ones with another inside and another size
float Game::size() const noexcept { if (trial_ >= 0) return kTrials[static_cast<std::size_t>(trial_)].size; const float usual = clear() ? rules_.clearMeters : rules_.sizeMeters; return taken_ < 2U ? usual : usual * (0.65F + 0.85F * std::pow(static_cast<float>(geo::pcg_u32(seed_ * 3571U + taken_ * 911U) % 1000U) * 0.001F, 2.2F)); }
std::string Game::own_make() const {
    if (stone() == nullptr) return {}; std::string make = stones_[at_].make;
    if (taken_ >= 2U || trial_ >= 0) { const auto at = make.find(" seed="), end = make.find(' ', at + 1U); if (at != std::string::npos) make.replace(at, end == std::string::npos ? end : end - at, " seed=" + std::to_string(trial_ >= 0 ? kTrials[static_cast<std::size_t>(trial_)].seed : 1U + geo::pcg_u32(seed_ * 4409U + taken_ * 7727U) % 90000U)); }
    return make;
}
std::string Game::make() const {
    if (stone() == nullptr) return {};
    return own_make() + " size=" + number(size()) + (!clear() || loose_ ? "" : !crown_out() ? " dop=1" : waxed_ ? " dop=-1" : " dop=-2") + (steps_.empty() ? std::string() : " work=" + steps_);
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
    else if (machine_ == Machine::Dome) step = "cab:" + number(ratio_) + ":0.12:" + std::to_string(outline_) + ":1";
    else step = "sand:" + std::to_string(kGrits[static_cast<std::size_t>(grit_)]) + "x3";
    if (steps_.size() + step.size() > kLongestWork) return fail(error, "this stone has been worked on long enough");
    if (machine_ == Machine::Saw && domed) return fail(error, "a domed stone is worn and polished, not sawn");
    if (machine_ == Machine::Dome && !domed && std::none_of(piece_.cuts().begin(), piece_.cuts().end(), [](const auto& c) { return c.n.y < -0.95F; })) return fail(error, "a dome needs a flat back: turn the stone over and saw it");
    geo::GemWorkpiece after = piece_; std::string why; if (!geo::work_gem(after, step, why)) return fail(error, machine_ == Machine::Saw ? "the blade misses the stone, or would leave nothing of it" : machine_ == Machine::Grinder ? "too little is left to grind"
        : domed ? "it has a dome already" : "too thin, or too pointed, for a dome");
    piece_ = std::move(after); steps_ += (steps_.empty() ? "" : ";") + step; return true;
}

Score judge_opal(const GemOnBench& gem, const geo::GemWorkpiece& piece, float whole, const Rules& rules, int n) {
    Score s; const auto l = gem.look(piece, n); const bool rocky = static_cast<bool>(gem.opal);
    // A clean stone has to be colour all over; in a boulder, a nut or wood the rock is half of the beauty
    s.colour = gem.precious ? l.colour : l.opal; s.face = std::clamp(s.colour / (rocky ? 0.35F : 0.85F), 0.0F, 1.0F);
    s.left = whole > 0.0F ? std::clamp(l.volume / whole, 0.0F, 1.0F) : 0.0F; s.weight = std::min(1.0F, s.left / 0.10F); s.carats = l.volume * gem.unit * gem.unit * gem.unit * 2.1e6F * 5.0F; s.clean = 1.0F - std::min(1.0F, 22.0F * l.crack + 6.0F * l.speck); // a tenth of the rough is a good yield
    s.polish = piece.polish();
    // Finished means a dome, or for a stone that lives from its rock a slab: a front and a back that lie flat against each other
    const auto& cuts = piece.cuts(); bool slab = false; for (const auto& a : cuts) for (const auto& b : cuts) slab = slab || geo::dot3(a.n, b.n) < -0.95F;
    s.shape = piece.dome().x > 0.0F || (rocky && slab) ? 1.0F : 0.4F * std::min(1.0F, static_cast<float>(cuts.size()) / 2.0F);
    s.points = 100.0F * (0.40F * s.face + 0.20F * s.weight + 0.25F * s.polish + 0.15F * s.shape) * (0.70F + 0.30F * s.clean); if (s.shape < 1.0F || !gem.precious) s.points = std::min(s.points, 0.75F * rules.proScore); s.pro = s.points >= rules.proScore; if (s.shape >= 1.0F) s.dollars = s.carats * rules.caratPrice * std::pow(std::clamp((s.points - 40.0F) / 55.0F, 0.0F, 1.0F), 4.0F) * (gem.precious ? 1.0F : 0.02F);
    s.rare = s.pro && s.carats >= rules.rareCarats;
    s.words = s.rare ? "a rare one: large, clean and full of fire" : s.pro ? "a pro cut" : !gem.precious && s.shape >= 1.0F && s.polish >= 0.8F ? "pretty, but common opal: no fire in it" : s.face < 0.4F ? "the colour is still hidden, or ground away" : s.shape < 1.0F ? (rocky ? "needs a dome, or a flat front and back" : "has no dome yet") : s.clean < 0.6F ? "a crack or a dark speck spoils the face" : s.polish < 0.8F ? "needs finer wheels" : s.weight < 0.5F ? "too much ended up as mud" : "good work"; return s;
}
Score Game::judge() const {
    if (gem_ == nullptr) return {}; if (clear()) return judge_clear(); Score s = judge_opal(*gem_, piece_, whole_, rules_); if (steps_.empty()) { s.points = s.dollars = 0.0F; s.pro = s.rare = false; s.words = "still rough"; } return s;
}
Score Game::finish(std::string_view day) {
    Score s = judge(); if (gem_ == nullptr || steps_.empty()) return s; char t[240]{};
    if (challenge_ >= 0 && clear()) {
        std::string wrong; for (const Check& c : check_cut()) if (!c.good) wrong += (wrong.empty() ? "" : "; ") + c.words; const std::string name = sheet_.name;
        if (wrong.empty()) { s.stars = s.pro ? 3 : s.points >= rules_.proClearScore - 7.0F ? 2 : 1; int& best = challengeStars_[static_cast<std::size_t>(challenge_)]; best = std::max(best, s.stars); s.words = name + " passed with " + std::to_string(s.stars) + (s.stars == 1 ? " star" : " stars"); } else s.words = name + " not passed: " + wrong;
    } else if (trial_ >= 0) {
        if (!best_opal_) best_opal_ = best_opal(*gem_, rules_); s.share = best_opal_->dollars > 0.0F ? s.dollars / best_opal_->dollars : 0.0F; for (const float need : rules_.trialStars) s.stars += s.share >= need ? 1 : 0;
        float& best = trialShares_[static_cast<std::size_t>(trial_)]; best = std::max(best, s.share);
        std::snprintf(t, sizeof t, "%.0f%% of the best opal in this stone, which was %.1f ct at %.0f points, $%.0f: %d of 3 stars", static_cast<double>(100.0F * s.share), static_cast<double>(best_opal_->carats), static_cast<double>(best_opal_->points), static_cast<double>(best_opal_->dollars), s.stars); s.words = t;
    }
    Kept k{stone()->name, clear() ? sheet_.name : piece_.dome().x <= 0.0F ? "slab" : std::string(kOutlines[static_cast<std::size_t>(outline_)]) + " dome", std::string(day), own_make() + " size=" + number(size()) + " work=", s.points, s.carats, s.dollars, hours(), s.pro, s.rare, s.stars};
    if (clear()) { // every facet once, as it is now: the same gem in far fewer words. A facet nobody touched belongs to the rough
        std::string all; for (const auto& f : piece_.form()) { const float um = piece_.scratch(f.n); if (um < 0.0F) continue; const float lean = std::acos(std::clamp(std::abs(f.n.y), 0.0F, 1.0F)) * 57.29578F; float tooth = std::atan2(f.n.z, f.n.x) / 6.2831853F * static_cast<float>(kTeeth); if (tooth < 0.0F) tooth += static_cast<float>(kTeeth);
            std::snprintf(t, sizeof t, "%stier:%s%.5g:%.5g/%d:1:%.6g:%.0fx1000", all.empty() ? "" : ";", f.n.y < 0.0F ? "-" : "", static_cast<double>(lean), static_cast<double>(tooth), kTeeth, static_cast<double>(f.d), static_cast<double>(std::clamp(15000.0F / std::max(um, 0.15F), 60.0F, 100000.0F))); all += t; }
        k.make += all;
    } else k.make += steps_;
    for (char& c : k.day) if (c == ' ' || c == '\t' || c == '\n' || c == '\r') c = '-'; if (k.day.empty()) k.day = "-"; shelf_.push_back(std::move(k));
    ++finished_; pro_ += s.pro ? 1 : 0; rare_ += s.rare ? 1 : 0; earned_ += static_cast<double>(s.dollars); best_ = std::max(best_, s.points); gem_.reset(); steps_.clear(); at_ = static_cast<std::size_t>(-1); trial_ = -1; best_opal_.reset(); return s;
}

// ---- challenge and trial --------------------------------------------------------------------------
void Game::next_challenge() {
    int at = challenge_ + 1; if (challenge_ < 0) { while (at < static_cast<int>(kChallenge.size()) && challengeStars_[static_cast<std::size_t>(at)] > 0) ++at; if (at == static_cast<int>(kChallenge.size())) at = 0; } // all passed: from the start, for more stars
    challenge_ = at < static_cast<int>(kChallenge.size()) ? at : -1; if (challenge_ >= 0) use_sheet(kChallenge[static_cast<std::size_t>(challenge_)]);
}
std::vector<Check> Game::check_cut() const {
    std::vector<Check> r; if (gem_ == nullptr || !clear()) return r; char t[160]; const Score s = judge_clear(); const float near_ = std::cos(rules_.passAngle / 57.29578F);
    const auto stands = [&](const geo::CrystalForm& all, geo::Vec3 n) { return std::any_of(all.begin(), all.end(), [&](const auto& f) { return geo::dot3(f.n, n) >= near_; }); };
    int missing = 0, extra = 0, skin = 0; for (const auto& f : sheet_.gem.form()) missing += stands(piece_.form(), f.n) ? 0 : 1; for (const auto& f : piece_.form()) { const bool rough = piece_.scratch(f.n) < 0.0F; skin += rough ? 1 : 0; extra += !rough && !stands(sheet_.gem.form(), f.n) ? 1 : 0; }
    std::snprintf(t, sizeof t, "%d of %zu facets missing, %d where none should be%s", missing, sheet_.gem.form().size(), extra, skin > 0 ? ", rough left" : ""); r.push_back({"facets", missing == 0 && extra == 0 && skin == 0, t});
    const float length = piece_.reach({1, 0, 0}) + piece_.reach({-1, 0, 0}), width = piece_.reach({0, 0, 1}) + piece_.reach({0, 0, -1}), ratio = width > 0.0F ? length / width : 0.0F; std::snprintf(t, sizeof t, "length to width %.2f, should be %.2f", static_cast<double>(ratio), static_cast<double>(sheet_.ratio)); r.push_back({"outline", std::abs(ratio / sheet_.ratio - 1.0F) <= rules_.passRatio, t});
    const auto share = [&](const char* name, float has, float needs, const char* what) { std::snprintf(t, sizeof t, "%s %.0f%%, needs %.0f%%", what, static_cast<double>(100.0F * has), static_cast<double>(100.0F * needs)); r.push_back({name, has >= needs, t}); };
    share("meets", s.match, rules_.passMatch, "facets meet"); std::snprintf(t, sizeof t, "the rim is %.1f degrees crooked, at most %.1f", static_cast<double>(piece_.tilted()), static_cast<double>(rules_.passTilt)); r.push_back({"rim", piece_.tilted() <= rules_.passTilt, t});
    share("polish", s.polish, rules_.passPolish, "polish"); share("light", s.light, rules_.passLight, "light"); return r;
}
bool Game::next_trial(std::string* error) {
    int at = trial_ + 1; if (trial_ < 0) { while (at < static_cast<int>(kTrials.size()) && trialShares_[static_cast<std::size_t>(at)] >= rules_.trialStars[0]) ++at; if (at == static_cast<int>(kTrials.size())) at = 0; }
    if (at == static_cast<int>(kTrials.size())) { machine_ = Machine::Saw; take_next(); return true; }
    if (!take(kTrials[static_cast<std::size_t>(at)].preset, error)) return false; trial_ = at; return true;
}
BestOpal best_opal(const GemOnBench& gem, const Rules& rules) {
    // Where the saw goes: back, front and four sides, as heights along their ways; then length to width and outline of the dome
    struct Try { std::array<float, 7> v{}; int outline{}; float worth{-1.0F}; void tidy() { for (float& a : v) a = std::round(a * 1000.0F) / 1000.0F; } }; /* the numbers of the steps, not almost those */ const float whole = gem.look(geo::GemWorkpiece{gem.uncut}).volume;
    const auto cut = [&](const Try& t, geo::GemWorkpiece& g, std::string* steps) {
        constexpr std::array<geo::Vec3, 6> ways{{{0, -1, 0}, {0, 1, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}}}; const auto note = [&](const std::string& s) { if (steps != nullptr) *steps += (steps->empty() ? "" : ";") + s; };
        for (std::size_t i = 0; i < ways.size(); ++i) if (t.v[i] < g.reach(ways[i]) - 0.02F && g.saw(ways[i], t.v[i])) note("saw:" + number(ways[i].x) + "," + number(ways[i].y) + "," + number(ways[i].z) + ":" + number(t.v[i]));
        if (!g.cab(t.v[6], 0.12F, kOutlines[static_cast<std::size_t>(t.outline)], true)) return false; note("cab:" + number(t.v[6]) + ":0.12:" + std::to_string(t.outline) + ":1"); g.sand(600.0F, 12); g.sand(3000.0F, 12); g.sand(50000.0F, 24); note("sand:600x12;sand:3000x12;sand:50000x24"); return true; };
    const auto judge = [&](Try& t, int n) { t.tidy(); geo::GemWorkpiece g{gem.uncut}; t.worth = -1.0F; if (!cut(t, g, nullptr)) return; const Score s = judge_opal(gem, g, whole, rules, n); t.worth = s.dollars + 0.01F * s.points * s.carats; };
    constexpr std::uint32_t kStarts = 24U; std::array<std::future<Try>, kStarts> runs;
    for (std::uint32_t k = 0; k < kStarts; ++k) runs[k] = std::async(std::launch::async, [&, k] {
        std::uint32_t at = k * 7919U + 13U; const auto draw = [&](float a, float b) { at = geo::pcg_u32(at); return a + (b - a) * static_cast<float>(at % 10000U) * 1.0e-4F; }; Try best;
        for (int i = 0; i < 60; ++i) { Try t; t.v[0] = draw(-0.7F, 0.9F); t.v[1] = -t.v[0] + draw(0.25F, 1.1F); for (std::size_t s = 2; s < 6; ++s) t.v[s] = draw(0.15F, 1.1F); t.v[6] = draw(1.0F, 2.0F); t.outline = static_cast<int>(draw(0.0F, 2.99F)); judge(t, 14); if (t.worth > best.worth) best = t; }
        judge(best, 20); for (float step = 0.20F; step > 0.012F; step *= 0.55F) for (std::size_t s = 0; s < 7; ++s) for (const float way : {1.0F, -1.0F}) { Try t = best; t.v[s] += way * step; t.v[6] = std::clamp(t.v[6], 1.0F, 3.0F); judge(t, 20); if (t.worth > best.worth) best = t; }
        judge(best, 48); return best; });
    Try best; for (auto& r : runs) { const Try t = r.get(); if (t.worth > best.worth) best = t; }
    BestOpal out; geo::GemWorkpiece g{gem.uncut}; if (best.worth < 0.0F || !cut(best, g, &out.steps)) return {}; const Score s = judge_opal(gem, g, whole, rules); out.dollars = s.dollars; out.carats = s.carats; out.points = s.points; return out;
}
void Game::tick(double seconds) noexcept { if (gem_ != nullptr && std::isfinite(seconds) && seconds > 0.0) seconds_ += std::min(seconds, 1.0); } // a machine that slept did not work

std::string Game::status() const {
    if (stone() == nullptr) return "empty bench"; std::string t = (trial_ >= 0 ? "opal trial " + std::to_string(trial_ + 1) + " of " + std::to_string(kTrials.size()) + ", " + kTrials[static_cast<std::size_t>(trial_)].title + " | " : challenge_ >= 0 && clear() ? "challenge " + std::to_string(challenge_ + 1) + " of " + std::to_string(kChallenge.size()) + ": " + kSheetNames[static_cast<std::size_t>(which_)] + " | " : std::string()) + stones_[at_].name + " | " + machine_name(machine_); const float mm = 500.0F * size(); char s[320]{};
    if (machine_ == Machine::Saw) std::snprintf(s, sizeof s, " takes %.1f mm, turn %.0f, tilt %.0f", static_cast<double>(saw_ * mm), static_cast<double>(turn_), static_cast<double>(tilt_));
    else if (machine_ == Machine::Grinder) std::snprintf(s, sizeof s, " takes %.2f mm, turn %.0f, tilt %.0f", static_cast<double>(grind_ * mm), static_cast<double>(turn_), static_cast<double>(tilt_));
    else if (machine_ == Machine::Dome) std::snprintf(s, sizeof s, " %s, %.1f long", kOutlines[static_cast<std::size_t>(outline_)], static_cast<double>(ratio_));
    else if (machine_ == Machine::Facet) { const auto& r = round(); const float go = to_go(), um = piece_.scratch(facet_at(0)); float least = 90.0F, most = 0.0F; for (const Cut& c : r.cuts) { least = std::min(least, arm(c)); most = std::max(most, arm(c)); } char a[40]; if (most - least < 0.05F) std::snprintf(a, sizeof a, "%.1f", static_cast<double>(least)); else std::snprintf(a, sizeof a, "%.1f to %.1f", static_cast<double>(least), static_cast<double>(most)); const std::string lean = a; std::snprintf(s, sizeof s, " %s | %d %s: %s deg, %d round from tooth %.2f | lap %s | %.2f mm to go%s", sheet_.name, round_ + 1, r.name.c_str(), lean.c_str(), r.count(), static_cast<double>(tooth()), kLaps[static_cast<std::size_t>(lap_)].name, static_cast<double>(std::max(go, 0.0F) * mm), um < 0.0F ? "" : (", scratches " + number(um) + " um").c_str()); }
    else std::snprintf(s, sizeof s, " grit %d, scratches %.1f um", kGrits[static_cast<std::size_t>(grit_)], static_cast<double>(piece_.scratch()));
    t += s; if (gem_ != nullptr) { const Score j = judge(); std::snprintf(s, sizeof s, " | %.0f points", static_cast<double>(j.points)); t += s; if (clear() && !steps_.empty()) { std::snprintf(s, sizeof s, " (light %.0f%%, facets meet %.0f%%, polish %.0f%%, %.0f%% of the rough left, %.1f ct, $%.0f)", static_cast<double>(100.0F * j.light), static_cast<double>(100.0F * j.match), static_cast<double>(100.0F * j.polish), static_cast<double>(100.0F * j.left), static_cast<double>(j.carats), static_cast<double>(j.dollars)); t += s; } else if (!steps_.empty()) { std::snprintf(s, sizeof s, " (colour on %.0f%% of the face, polish %.0f%%, %.0f%% of the rough left, %.1f ct, $%.0f)", static_cast<double>(100.0F * j.colour), static_cast<double>(100.0F * j.polish), static_cast<double>(100.0F * j.left), static_cast<double>(j.carats), static_cast<double>(j.dollars)); t += s; } t += ", " + j.words; }
    std::snprintf(s, sizeof s, " | %.1f h, %d pro", hours(), pro_); return t + s + (wood_open() ? ", wood open" : "");
}

std::string Game::save() const {
    char s[320]; std::snprintf(s, sizeof s, "dve-lapidary 1\nseed %u\nseconds %.3f\npro %d\nfinished %d\nbest %.3f\ntaken %u\nrare %d\nearned %.2f\n", seed_, seconds_, pro_, finished_, static_cast<double>(best_), taken_, rare_, earned_); std::string t = s;
    for (std::size_t i = 0; i < challengeStars_.size(); ++i) if (challengeStars_[i] > 0) t += "stars " + std::string(sheet_word(kChallenge[i])) + " " + std::to_string(challengeStars_[i]) + "\n"; for (std::size_t i = 0; i < trialShares_.size(); ++i) if (trialShares_[i] > 0.0F) t += "trial " + std::to_string(i + 1U) + " " + number(trialShares_[i]) + "\n"; if (challenge_ >= 0) t += "challenge " + std::string(sheet_word(kChallenge[static_cast<std::size_t>(challenge_)])) + "\n";
    for (const Kept& k : shelf_) { char n[160]; std::snprintf(n, sizeof n, " %.2f %.3f %.2f %.4f %d %d %d ", static_cast<double>(k.points), static_cast<double>(k.carats), static_cast<double>(k.dollars), k.hours, k.pro ? 1 : 0, k.rare ? 1 : 0, k.stars); std::string cut = k.cut; std::replace(cut.begin(), cut.end(), ' ', '_'); t += "kept " + k.name + " " + cut + " " + k.day + n + k.make + "\n"; }
    if (stone() != nullptr) { if (trial_ >= 0) t += "try " + std::to_string(trial_ + 1) + "\n"; t += "stone " + stones_[at_].name + (clear() ? "\nsheet " + std::to_string(which_) + "\nturned " + number(cheat_) + "\nround " + std::to_string(round_) + "\nlap " + std::to_string(lap_) + "\nwax " + (waxed_ ? "1" : "0") : std::string()) + "\nwhole " + number(whole_) + "\n"; if (!steps_.empty()) t += "work " + steps_ + "\n"; } return t;
}
bool Game::load(std::string_view text, std::string* error) {
    if (text.size() > kLongestText) return fail(error, "this is not a saved bench: too long"); std::istringstream in{std::string(text)}; std::string line; if (!std::getline(in, line) || line != "dve-lapidary 1") return fail(error, "this is not a saved bench");
    Game next(rules_, stones_, seed_); std::string held, worked; float whole = 0.0F, cheat = 0.0F; std::array<int, 4> set{}; int trying = 0;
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
        else if (key == "stars") { std::string w; int n = 0; good = static_cast<bool>(v >> w >> n) && challenge_of(w) >= 0 && n >= 1 && n <= 3; if (good) next.challengeStars_[static_cast<std::size_t>(challenge_of(w))] = n; }
        else if (key == "trial") { int k = 0; float n = 0.0F; good = static_cast<bool>(v >> k >> n) && k >= 1 && k <= static_cast<int>(kTrials.size()) && n >= 0.0F && n < 100.0F; if (good) next.trialShares_[static_cast<std::size_t>(k - 1)] = n; }
        else if (key == "challenge") good = (next.challenge_ = challenge_of(value)) >= 0; else if (key == "try") good = static_cast<bool>(v >> trying) && trying >= 1 && trying <= static_cast<int>(kTrials.size());
        else if (key == "kept") { Kept k; int pro = 0, rare = 0; good = static_cast<bool>(v >> k.name >> k.cut >> k.day >> k.points >> k.carats >> k.dollars >> k.hours >> pro >> rare >> k.stars) && std::isfinite(k.points) && std::isfinite(k.carats) && std::isfinite(k.dollars) && std::isfinite(k.hours) && k.stars >= 0 && k.stars <= 3; std::getline(v >> std::ws, k.make); good = good && k.make.starts_with("gem:") && k.make.size() < 2U * kLongestWork; k.pro = pro != 0; k.rare = rare != 0; std::replace(k.cut.begin(), k.cut.end(), '_', ' '); if (good) next.shelf_.push_back(std::move(k)); }
        else if (key == "stone") held = value; else if (key == "whole") good = static_cast<bool>(v >> whole) && whole >= 0.0F && whole < 1000.0F; else if (key == "work") worked = value; else good = false;
        if (!good) return fail(error, "the saved bench has a line that makes no sense: " + key);
    }
    if (next.rare_ > next.pro_) return fail(error, "the saved bench counts more rare cuts than pro cuts");
    if (next.pro_ > next.finished_) return fail(error, "the saved bench counts more pro cuts than finished stones");
    if (!held.empty()) { const auto taken = next.taken_; std::string why; if (!next.take(held, &why)) return fail(error, why); next.taken_ = taken; next.trial_ = trying - 1; if (worked.size() > kLongestWork || worked.find_first_of(" \t\r") != std::string::npos) return fail(error, "the saved work makes no sense"); next.steps_ = worked; next.whole_ = whole; if (next.clear()) { next.which_ = set[0]; next.sheet_ = make_sheet(set[0], 1.544F); next.round_ = 0; next.next_round(set[1]); next.lap_ = set[2]; next.waxed_ = set[3] == 1; next.cheat_ = cheat;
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
float Game::tooth(int facet) const noexcept { const auto at = round().at(facet); const bool pairs = at.cut->fan > 0.0F; const int places = pairs ? at.cut->count / 2 : at.cut->count, k = pairs ? at.k / 2 : at.k; const float t = std::fmod(at.cut->start + cheat_ + (pairs ? (at.k % 2 != 0 ? at.cut->fan : -at.cut->fan) : 0.0F) + static_cast<float>(k * kTeeth) / static_cast<float>(std::max(places, 1)), static_cast<float>(kTeeth)); return t < 0.0F ? t + static_cast<float>(kTeeth) : t; }
void Game::next_sheet() { challenge_ = -1; use_sheet((which_ + 1) % kSheets); }
void Game::use_sheet(int which) { which_ = std::clamp(which, 0, kSheets - 1); sheet_ = make_sheet(which_, gem_ ? gem_->index : 1.544F); const bool out = crown_out(); round_ = 0; while (out && round().below() && round_ + 1 < static_cast<int>(sheet_.rounds.size())) ++round_; arm_ = 0.0F; }
float Game::to_go() const {
    if (gem_ == nullptr) return 0.0F; const auto fit = sheet_.fit(piece_); float go = -1.0e9F; int k = 0;
    for (const Cut& c : round().cuts) { float now = -1.0e9F, want = -1.0e9F; for (int i = 0; i < c.count; ++i, ++k) { const auto n = facet_at(k); now = std::max(now, piece_.reach(n)); want = std::max(want, sheet_.target(fit, n)); } go = std::max(go, now - want); } return go;
}
bool Game::transfer(bool wax, std::string* error) {
    if (gem_ == nullptr || !clear()) return fail(error, "only a clear stone goes from one stick to the other"); if (crown_out()) return fail(error, "the stone already sits on its second stick"); if (!piece_.faceted()) return fail(error, "cut the pavilion first");
    const auto draw = [&](std::uint32_t k) { return static_cast<float>(geo::pcg_u32(seed_ * 6151U + taken_ * 3301U + static_cast<std::uint32_t>(steps_.size()) * 97U + k) % 10000U) * 1.0e-4F; };
    const float turn = (0.4F + 1.1F * draw(1U)) * (draw(2U) < 0.5F ? -1.0F : 1.0F), tilt = wax ? rules_.waxTilt * (0.2F + 0.8F * draw(3U)) : rules_.glueTilt * draw(3U); // teeth are easily put right, a tilt never
    const std::string step = "dop:" + number(tilt) + ":" + number(360.0F * draw(4U)) + ":" + number(std::round(turn * 4.0F) * 0.25F); std::string why; if (!geo::work_gem(piece_, step, why)) return fail(error, why);
    steps_ += (steps_.empty() ? "" : ";") + step; waxed_ = wax; lately_.clear(); cheat_ = arm_ = 0.0F; lap_ = std::min(lap_, 1); while (round().below() && round_ + 1 < static_cast<int>(sheet_.rounds.size())) ++round_; return true;
}
bool Game::facet(std::string* error) {
    const auto& r = round(); const int count = r.count(); if (r.below() && crown_out()) return fail(error, "that side is stuck in the glue now: the crown is what is left to cut"); if (!r.below() && !crown_out()) return fail(error, "the crown is under the stick: turn the stone over first (B with glue, W with wax)");
    const Lap& lap = kLaps[static_cast<std::size_t>(lap_)]; bool flat = false; for (int k = 0; k < count; ++k) flat = flat || piece_.scratch(facet_at(k)) >= 0.0F;
    const float go = to_go(); if (lap.bite <= 0.0F && !flat) return fail(error, "there is no facet here to polish yet");
    float bite = lap.bite; if (lap.grit >= 600) bite = std::clamp(go, 0.0F, bite); else if (go < 1.0e-3F) return fail(error, "these facets meet already: a coarse lap would only make the gem smaller"); // fine laps stop where the arm stops
    const ClearStone* c = kind(); const bool stubborn = c != nullptr && c->stubborn && geo::pcg_u32(seed_ * 5521U + taken_ * 1237U) % 100U < 35U; int passes = lap.bite <= 0.0F ? (stubborn ? 2 : 6) : 3;
    // Every group of the round goes down to the same distance from its place in the plan
    const float level = go - bite; const auto fit = sheet_.fit(piece_); std::vector<float> heights; int k = 0; for (const Cut& c : r.cuts) { float want = -1.0e9F; for (int i = 0; i < c.count; ++i, ++k) want = std::max(want, sheet_.target(fit, facet_at(k))); heights.push_back(want + level); }
    const std::string same = std::to_string(which_) + "|" + std::to_string(round_) + "|" + number(arm_) + "|" + number(cheat_) + "|" + std::to_string(lap.grit); std::string kept = steps_; geo::GemWorkpiece after = piece_;
    if (same == lately_) { passes += latelyPasses_; kept.resize(latelyFrom_); after = before_; } // the same round on the same lap: one longer step
    const geo::GemWorkpiece first = after; const std::size_t from = kept.size(); std::string why; bool met = false;
    for (std::size_t i = 0; i < r.cuts.size(); ++i) {
        const Cut& c = r.cuts[i]; char s[200]; std::snprintf(s, sizeof s, "tier:%s%s:%s/%d:%d:%.7g:%dx%d", c.angle < 0.0F ? "-" : "", number(arm(c)).c_str(), number(c.start + cheat_).c_str(), kTeeth, c.count, static_cast<double>(heights[i]), lap.grit, passes); std::string step = s; if (c.fan > 0.0F) step += ":" + number(c.fan);
        if (kept.size() + step.size() > kLongestWork - 200U) return fail(error, "this stone has been worked on long enough"); if (geo::work_gem(after, step, why)) { met = true; kept += (kept.empty() ? "" : ";") + step; }
    }
    if (!met) return fail(error, "the lap does not reach the stone, or would leave nothing of it");
    before_ = first; lately_ = same; latelyFrom_ = from; latelyPasses_ = passes; piece_ = std::move(after); steps_ = kept; loose_ = false; return true;
}
double Game::grams() const {
    if (gem_ == nullptr) return 0.0; const ClearStone* c = clear() ? kind() : nullptr; const double unit = static_cast<double>(gem_->unit);
    return static_cast<double>(gem_->look(piece_, clear() ? 40 : 48).volume) * unit * unit * unit * 1.0e6 * (clear() ? static_cast<double>(c != nullptr ? c->density : 2.65F) : 2.1);
}
void Scale::tick(double seconds) noexcept {
    // A spring that swings a little; the display follows eight times a second
    for (double left = std::clamp(seconds, 0.0, 0.5); left > 0.0; left -= 0.004) { const double t = std::min(left, 0.004); speed_ += ((load_ - at_) * 196.0 - speed_ * 17.0) * t; at_ += speed_ * t; }
    if (std::abs(load_ - at_) < 0.4 * kStep && std::abs(speed_) < 5.0 * kStep) { at_ = load_; speed_ = 0.0; since_ = 1.0; }
    since_ += seconds; if (since_ >= 0.125) { since_ = 0.0; shown_ = at_; }
}
const char* Scale::unit_name() const noexcept { constexpr const char* names[] = {"ct", "g", "gn", "ozt"}; return names[static_cast<std::size_t>(unit_)]; }
double Scale::grams() const noexcept { return std::round((settled() ? at_ : shown_) / kStep) * kStep - std::round(zero_ / kStep) * kStep; }
std::string Scale::text() const {
    if (too_much()) return "EEEE"; constexpr double each[] = {0.2, 1.0, 0.06479891, 31.1034768}; constexpr int places[] = {2, 3, 2, 4}; const auto u = static_cast<std::size_t>(unit_);
    char t[32]; std::snprintf(t, sizeof t, "%.*f", places[u], grams() / each[u]); std::string r = t; if (r.find_first_not_of("-0.") == std::string::npos && r.front() == '-') r.erase(0, 1); return r; // never "-0.00"
}
Score Game::judge_clear() const {
    Score s; const ClearStone* c = kind(); if (steps_.empty()) { s.words = "still rough"; return s; }
    const float volume = gem_->look(piece_, 40).volume; s.left = whole_ > 0.0F ? std::clamp(volume / whole_, 0.0F, 1.0F) : 0.0F; s.weight = std::min(1.0F, s.left / (rules_.clearYield * std::max(sheet_.room, 0.2F))); s.carats = volume * std::pow(gem_->unit, 3.0F) * (c ? c->density : 2.65F) * 5.0e6F;
    const auto fit = sheet_.fit(piece_); s.match = volume > 0.0F ? std::clamp((sheet_.volume * fit.size * fit.size * fit.size / volume - 0.72F) / 0.24F, 0.0F, 1.0F) : 0.0F; s.light = s.face = s.colour = std::clamp(light_return(piece_, gem_->index, 18).back / std::max(sheet_.light, 0.05F), 0.0F, 1.0F);
    int faces = 0, skin = 0, above = 0; for (const auto& f : piece_.form()) {
        ++faces; const float um = piece_.scratch(f.n), lean = std::acos(std::clamp(std::abs(f.n.y), 0.0F, 1.0F)) * 57.29578F; if (um < 0.0F) { ++skin; continue; } above += f.n.y > 0.05F ? 1 : 0;
        const bool ground = std::any_of(sheet_.rounds.begin(), sheet_.rounds.end(), [&](const Round& r) { return r.frosted && f.n.y < 0.0F && std::any_of(r.cuts.begin(), r.cuts.end(), [&](const Cut& c) { return std::abs(std::abs(c.angle) - lean) < 0.6F; }); }); s.polish += ground ? (um > 40.0F ? 0.4F : um < 6.0F ? 0.4F : 1.0F) : geo::GemWorkpiece::polish_of(um);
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
