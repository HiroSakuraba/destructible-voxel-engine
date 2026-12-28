// When flashes come, how they flicker, what shape bolts have, and what they strike.
#include <cstdio>
#include <set>
#include <stdexcept>
#include <string>

#include "dve/lightning.hpp"

using namespace dve;
namespace {
void require(bool ok, const std::string& what) { if (!ok) throw std::runtime_error(what); }
void between(double v, double low, double high, const std::string& what) { std::printf("%s: %.3f (%.3f .. %.3f)\n", what.c_str(), v, low, high); require(v >= low && v <= high, what); }
}

int main() try {
    using enum ::rtp::atmo::WeatherPreset;
    WeatherSettings w; w.storm_km = 3.0F; const Float3 eye{10.0F, 2.0F, -5.0F};
    for (const auto calm : {Calm, Cumulus, Rain, Cirrus}) require(lightning_storm(calm, w).every == 0.0F, "no lightning without a thundercloud");
    { WeatherSettings none = w; none.lightning = 0.0F; require(lightning_storm(Storm, none).every == 0.0F && !lightning_flash(lightning_storm(Storm, none), 3, 0U, eye), "the dial turns it off"); }

    // As many as asked for, at uneven times, and as many strokes and ways down as were counted in nature
    const LightningStorm s = lightning_storm(Lightning, w); constexpr int kStretches = 6000; std::vector<double> starts;
    double flashes = 0, ground = 0, strokes = 0, single = 0, contacts = 0, several = 0, near = 0; std::vector<double> gaps, currents;
    for (int k = 0; k < kStretches; ++k) for (std::uint32_t which = 0; which < 2U; ++which) {
        const auto f = lightning_flash(s, k, which, eye); if (!f) continue;
        ++flashes; starts.push_back(f->start); currents.push_back(f->kiloamperes); require(f->start >= k * static_cast<double>(s.every) && f->start < (k + 1) * static_cast<double>(s.every), "a flash falls into its stretch of time");
        if (std::hypot(f->top.x - eye.x, f->top.z - eye.z) < 3000.0F) ++near;
        if (f->kind != LightningKind::Ground) continue;
        ++ground; strokes += static_cast<double>(f->strokes.size()); contacts += static_cast<double>(f->feet.size());
        if (f->strokes.size() == 1U) ++single; else if (f->feet.size() > 1U) ++several;
        for (std::size_t i = 1; i < f->strokes.size(); ++i) gaps.push_back(std::log(static_cast<double>(f->strokes[i].at - f->strokes[i - 1U].at)));
    }
    double gap = 0; for (const double g : gaps) gap += g; std::sort(currents.begin(), currents.end()); std::sort(starts.begin(), starts.end());
    between(flashes / kStretches, 0.95, 1.05, "flashes in each stretch"); between(ground / flashes, 0.42, 0.48, "share that reaches the ground"); between(near / flashes, 0.46, 0.54, "share within the distance of the dial");
    between(strokes / ground, 3.0, 5.0, "strokes in a flash"); between(1000.0 * std::exp(gap / static_cast<double>(gaps.size())), 54.0, 66.0, "milliseconds between strokes");
    between(contacts / ground, 1.45, 1.70, "ways to the ground"); between(several / (ground - single), 0.42, 0.65, "share with several among those with several strokes"); between(currents[currents.size() / 2U], 28.0, 32.0, "kiloamperes in the middle");
    { double least = 1e9, most = 0; for (std::size_t i = 1; i < 200U; ++i) { least = std::min(least, starts[i] - starts[i - 1U]); most = std::max(most, starts[i] - starts[i - 1U]); } require(least < 0.3 * s.every && most > 2.0 * s.every, "they come unevenly"); }

    // The shape
    LightningFlash f; int seen = 0; double turned = 0, corners = 0, longer = 0; std::size_t most = 0;
    for (int k = 0; seen < 40; ++k) {
        const auto next = lightning_flash(s, k, 0U, eye); if (!next || next->kind != LightningKind::Ground) continue;
        f = *next; ++seen; const auto bolt = lightning_bolt(f); most = std::max(most, bolt.size()); require(bolt.size() > 150U, "a bolt has branches"); double way = 0; const LightningPiece* before = nullptr; bool arrives = false; std::set<int> orders;
        for (const LightningPiece& p : bolt) {
            using namespace lightning_detail; require(std::isfinite(p.a.x + p.a.y + p.b.z + p.power) && p.power > 0.0F && p.radius > 0.0F && p.alongB > p.alongA, "every piece can be drawn");
            require(p.b.y > -1.0F - 0.15F * f.top.y, "nothing runs into the ground"); orders.insert(static_cast<int>(p.order));
            if (p.order == 0.0F && p.channel == 0.0F) {
                const Float3 d = plus(p.b, p.a, -1.0F); way += reach_of(d); arrives = arrives || reach_of(plus(p.b, f.feet[0], -1.0F)) < 0.01F;
                if (before) { const Float3 u = one_long(d), v = one_long(plus(before->b, before->a, -1.0F)); turned += std::acos(std::clamp(u.x * v.x + u.y * v.y + u.z * v.z, -1.0F, 1.0F)) * 57.29578; ++corners; }
                before = &p;
            }
        }
        require(arrives, "a bolt ends where it strikes"); require(orders.contains(1) && orders.contains(2), "branches have branches"); longer += way / lightning_detail::reach_of(lightning_detail::plus(f.feet[0], f.top, -1.0F));
        require(lightning_bolt(f).size() == bolt.size() && lightning_bolt(f)[70].b.x == bolt[70].b.x, "the same flash has the same shape"); require(lightning_bolt(f, 0.0F).size() < bolt.size() && lightning_bolt(f, 2.0F).size() > bolt.size(), "the dial of the branches");
    }
    between(turned / corners, 14.0, 19.0, "degrees from piece to piece"); between(longer / seen, 1.05, 1.5, "longer than a straight way"); std::printf("most pieces: %zu\n", most); require(most < 12000U, "not too many pieces");

    // Its light: dark before, bright with each stroke, dark between them, and gone in the end
    LightningFlash two; two.feet = {{}}; two.strokes = {{0.0F, 1.0F, 0.0F, 0}, {0.10F, 0.7F, 0.0F, 0}}; const auto at = [&](double t) { return lightning_shine(two, t - 1.0 / 60.0, t); };
    require(at(-0.001) == 0.0F && at(1.0 / 60.0) > 0.5F && at(0.095) < 0.05F && at(0.115) > 0.3F && at(0.6) < 1.0e-6F, "it flickers"); require(lightning_branches(two, 0.10, 0.116, 0) < 0.03F, "later strokes leave the branches dark");

    // It strikes what stands highest around, from further away the higher it is
    LightningTargets scene; scene.ground = 0.0F; scene.points = {{0.0F, 25.0F, 0.0F}, {30.0F, 6.0F, 0.0F}}; Float3 foot;
    require(scene.touched(28.0F, 4.0F, 30.0F, foot) && foot.y == 25.0F, "the tall tree is struck, not the small one below the bolt"); require(!scene.touched(400.0F, 0.0F, 30.0F, foot) && foot.x == 400.0F && foot.y == 0.0F, "far away it strikes the ground");
    const auto catches = [&](float tall) { scene.points = {{0.0F, tall, 0.0F}}; float d = 0.0F; while (scene.touched(d, 0.0F, 30.0F, foot)) d += 0.5F; return d; }; between(catches(5.0F), 20.0, 35.0, "metres from which 5 m are struck"); between(catches(60.0F), 75.0, 92.0, "metres from which 60 m are struck");
    { WeatherSettings close = w; close.storm_km = 0.05F; close.strikes = 1.0F; scene.points = {{eye.x, 30.0F, eye.z}}; int hits = 0, all = 0; for (int k = 0; k < 200; ++k) if (const auto g = lightning_flash(lightning_storm(Storm, close), k, 0U, eye, &scene)) { ++all; if (g->struck) { ++hits; bool there = false; for (const Float3& p : g->feet) there = there || (p.x == scene.points[0].x && p.y == scene.points[0].y); require(there, "what it struck is where it ends"); } } between(static_cast<double>(hits) / all, 0.4, 1.0, "share of close flashes that strike the tower"); }

    // However high the ground lies, the cloud stands above it, and a bolt made finer stays within its pieces
    { LightningTargets high; high.ground = 2000.0F; high.points = {{0.0F, 2025.0F, 0.0F}};
      for (int k = 0; k < 50; ++k) if (const auto g = lightning_flash(lightning_storm(Storm, w), k, 0U, eye, &high)) {
          require(g->top.y > high.ground, "the cloud stands above high ground");
          for (const Float3& foot : g->feet) require(foot.y <= g->top.y, "a bolt comes down, not up");
      }
      auto bolt = lightning_bolt(f); lightning_finer(bolt, f, f.feet[0]); require(bolt.size() <= 40000U, "finer, within the pieces there is room for");
      require(lightning_bolt(f, 3.0F).size() <= 25000U, "however many forks, a bolt stays drawable");
    }

    // Thunder comes three seconds later for every kilometre
    f.top = {1000.0F, 900.0F, 0.0F}; f.feet = {{1000.0F, 0.0F, 0.0F}}; f.kind = LightningKind::Ground; between(lightning_distance(f, {0.0F, 2.0F, 0.0F}) / kSoundMetersPerSecond, 2.8, 3.0, "seconds until the thunder");
    std::puts("lightning tests passed"); return 0;
} catch (const std::exception& e) { std::printf("lightning tests FAILED: %s\n", e.what()); return 1; }
