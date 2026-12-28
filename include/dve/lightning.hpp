#pragma once

// Lightning as shapes that stand in the world: when flashes come, how they flicker, how a bolt is bent and forked and
// what it strikes. The Vulkan player draws it and lights the scene with it; thunder follows from the same flash
// (docs/WEATHER_RENDERING.md, "Lightning and thunder"). Everything follows from the seed and the time.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "dve/types.hpp"
#include "dve/weather_settings.hpp"

namespace dve {

enum class LightningKind : std::uint8_t { Cloud, Air, Ground }; // hidden in the cloud; through the air below it; down to the ground

struct LightningStroke {
    float at{}, power{1.0F}, glow{}; // seconds after the first; brightness; seconds that a current goes on afterwards
    std::uint8_t channel{};          // which way down it takes
};

struct LightningFlash {
    std::uint64_t id{};
    double start{};                      // seconds of the weather's clock at which the first stroke lights up
    LightningKind kind{LightningKind::Ground};
    float kiloamperes{30.0F};
    Float3 top{};                        // where it leaves the cloud
    std::vector<Float3> feet;            // where its channels end: on the ground, on what they struck, or in the air
    std::vector<LightningStroke> strokes;
    std::uint32_t dice{1};               // for its shape
    bool struck{};                       // it hit something of the scene
};

struct LightningPiece { // 48 bytes, read by shaders/player_lightning_vs.hlsl
    Float3 a{}; float alongA{};          // metres from the top along the channel
    Float3 b{}; float alongB{};
    float power{1.0F}, radius{0.2F}, channel{}, order{}; // order: 0 the channel, 1 a branch, 2 a branch of a branch
};
static_assert(sizeof(LightningPiece) == 48U);

struct LightningStorm {
    float every{};                       // seconds between flashes, on average; 0: none
    float ground{0.45F};                 // share of them that comes down
    float kilometers{3.0F};              // half of them are nearer than this
    float base{1000.0F};                 // height of the cloud base, metres
    float flicker{1.0F}, forks{1.0F};
    std::uint32_t seed{};
    std::optional<std::array<float, 4>> places; // x and z of two storm clouds, metres from the eye; else all round it
};

struct LightningDice {
    std::uint64_t state{1};
    explicit LightningDice(std::uint64_t seed) noexcept : state(seed) {}
    [[nodiscard]] std::uint32_t next() noexcept { state += 0x9E3779B97F4A7C15ULL; std::uint64_t z = state; z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL; z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL; return static_cast<std::uint32_t>((z ^ (z >> 31U)) >> 32U); }
    [[nodiscard]] float one() noexcept { return static_cast<float>(next() >> 8U) * (1.0F / 16777216.0F); }           // 0 .. below 1
    [[nodiscard]] float range(float low, float high) noexcept { const float t = one(); return low + (high - low) * t; }
    [[nodiscard]] float bell() noexcept { const float r = std::sqrt(-2.0F * std::log(1.0F - one())); return r * std::cos(6.2831853F * one()); }
};

// What the weather makes of it. Only skies with thunderclouds have any.
[[nodiscard]] inline LightningStorm lightning_storm(::rtp::atmo::WeatherPreset preset, const WeatherSettings& w) noexcept {
    using enum ::rtp::atmo::WeatherPreset; LightningStorm s;
    const float every = preset == Lightning ? 4.5F : preset == Anvil ? 7.0F : preset == Storm ? 11.0F : 0.0F;
    s.every = every > 0.0F && w.lightning > 0.001F ? every / w.lightning : 0.0F; s.ground = w.strikes; s.kilometers = w.storm_km;
    s.base = ::rtp::atmo::get_weather_preset(preset).cloud_base_m * w.height * (preset == ::rtp::atmo::WeatherPreset::Lightning ? 1.8F : 1.0F); // its painted deck looks as high as that
    s.flicker = w.flicker; s.forks = w.forks;
    s.seed = weather_seed(w) * 64U + static_cast<std::uint32_t>(preset);
    return s;
}

// How far a leader's tip reaches: it goes for what comes within 10 I^0.65 metres (Love; I in kiloamperes).
[[nodiscard]] inline float lightning_reach(float kiloamperes) noexcept { return 10.0F * std::pow(std::max(kiloamperes, 1.0F), 0.65F); }

// Highest points of a scene, half a metre apart or more.
struct LightningTargets {
    std::vector<Float3> points; float ground{};  // the ground where there are none
    // A leader comes down above (x, z). The first thing that is as near to its tip as it can reach is struck, so tall things
    // are struck from further away. False: it is the ground.
    [[nodiscard]] bool touched(float x, float z, float kiloamperes, Float3& foot) const noexcept {
        const float reach = lightning_reach(kiloamperes); float first = ground + reach; bool hit = false; foot = {x, ground, z};
        for (const Float3& p : points) {
            const float dx = p.x - x, dz = p.z - z, d2 = dx * dx + dz * dz; if (d2 >= reach * reach) continue;
            const float tip = p.y + std::sqrt(reach * reach - d2); if (tip > first) { first = tip; foot = p; hit = true; }
        }
        return hit;
    }
};

// The flash number `which` (0 or 1) of a stretch of time, seen from `eye`; nothing when that stretch has none.
[[nodiscard]] inline std::optional<LightningFlash> lightning_flash(const LightningStorm& s, std::int64_t stretch, std::uint32_t which, Float3 eye, const LightningTargets* targets = nullptr) {
    if (s.every <= 0.0F || which > 1U) return std::nullopt;
    LightningDice dice((static_cast<std::uint64_t>(s.seed) << 40U) ^ static_cast<std::uint64_t>(stretch) * 2U ^ which); (void)dice.next();
    if (dice.one() > (which == 0U ? 0.80F : 0.20F)) return std::nullopt; // sometimes none, sometimes two close together: once in `every` seconds on average
    LightningFlash f; f.dice = dice.next() | 1U; f.id = (static_cast<std::uint64_t>(stretch) * 2U + which) ^ (static_cast<std::uint64_t>(s.seed) << 40U);
    f.start = (static_cast<double>(stretch) + dice.one()) * s.every;
    const float kind = dice.one(); f.kind = kind < s.ground ? LightningKind::Ground : kind < s.ground + 0.4F * (1.0F - s.ground) ? LightningKind::Air : LightningKind::Cloud;
    f.kiloamperes = std::clamp(30.0F * std::exp(0.55F * dice.bell()), 6.0F, 200.0F);
    const float way = dice.range(0.0F, 6.2831853F), far = 1000.0F * s.kilometers * std::sqrt(-2.0F * std::log(1.0F - 0.999F * dice.one())) / 1.1774F;
    if (s.places) { const auto& p = *s.places; const std::size_t i = dice.one() < 0.62F ? 0U : 2U; const float off = 900.0F * std::sqrt(dice.one()); f.top = {eye.x + p[i] + off * std::cos(way), s.base, eye.z + p[i + 1U] + off * std::sin(way)}; }
    else f.top = {eye.x + far * std::cos(way), s.base, eye.z + far * std::sin(way)};
    // Strokes: one in five flashes has a single one, the others three to four on average, some 60 ms apart; one in four finds a new way down.
    int strokes = dice.one() < 0.2F ? 1 : 2 + static_cast<int>(-2.35F * std::log(1.0F - dice.one())); if (f.kind == LightningKind::Cloud) strokes += 2;
    strokes = std::clamp(1 + static_cast<int>(std::lround(static_cast<float>(strokes - 1) * s.flicker)), 1, 14);
    std::uint8_t channel = 0, channels = 1; float at = 0.0F;
    for (int i = 0; i < strokes; ++i) {
        if (i > 0) at += std::clamp(0.060F * std::exp(0.55F * dice.bell()), 0.012F, 0.30F);
        if (i > 0 && f.kind == LightningKind::Ground && channels < 3U && dice.one() < 0.25F) channel = channels++;
        f.strokes.push_back({at, i == 0 ? 1.0F : dice.range(0.35F, 0.85F), dice.one() < 0.16F ? dice.range(0.04F, 0.30F) : 0.0F, channel});
    }
    const float ground = targets ? targets->ground : 0.0F, high = std::max(f.top.y - ground, 60.0F); f.top.y = ground + high; // the cloud stands above the ground it strikes, however high that lies
    for (std::uint8_t c = 0; c < channels; ++c) {
        const float turn = dice.range(0.0F, 6.2831853F), out = f.kind == LightningKind::Ground ? (c == 0U ? 0.30F * high * dice.one() : high * dice.range(0.22F, 0.95F)) : high * dice.range(0.9F, 3.2F);
        Float3 foot{f.top.x + out * std::cos(turn), ground, f.top.z + out * std::sin(turn)};
        if (f.kind != LightningKind::Ground) foot.y = ground + high * dice.range(0.45F, 0.95F);
        else if (targets) { // the first way down leads to where the flash was meant to be, the top lies aside
            const float x = c == 0U ? f.top.x : foot.x, z = c == 0U ? f.top.z : foot.z; if (c == 0U) { f.top.x = foot.x; f.top.z = foot.z; }
            f.struck = targets->touched(x, z, f.kiloamperes, foot) || f.struck;
        }
        f.feet.push_back(foot);
    }
    return f;
}

// How bright a channel shines on average from `from` to `to`, seconds after the start of the flash. A stroke is over in a moment;
// what an eye or a film keeps of it fades within a fiftieth of a second.
[[nodiscard]] inline float lightning_shine(const LightningFlash& f, double from, double to, int channel = -1) noexcept {
    constexpr double keeps = 0.022; const double span = std::max(to - from, 1.0e-4); double sum = 0.0;
    const auto area = [&](double at, double fades) { const double a = std::max(from - at, 0.0), b = to - at; return b <= 0.0 ? 0.0 : fades * (std::exp(-a / fades) - std::exp(-b / fades)); };
    for (const LightningStroke& s : f.strokes) {
        if (channel >= 0 && s.channel != channel) continue;
        sum += static_cast<double>(s.power) * area(s.at, keeps);
        if (s.glow > 0.0F) sum += 0.22 * static_cast<double>(s.power) * area(s.at, 0.5 * static_cast<double>(s.glow)); // current that goes on
    }
    return static_cast<float>(sum / span);
}
// Branches shine with the first stroke through a channel only: later ones take the way that is open to the ground.
[[nodiscard]] inline float lightning_branches(const LightningFlash& f, double from, double to, int channel) {
    for (const LightningStroke& s : f.strokes) if (s.channel == channel) { LightningFlash one; one.strokes = {s}; one.strokes[0].glow = 0.0F; return lightning_shine(one, from, to); }
    return 0.0F;
}
[[nodiscard]] inline float lightning_lasts(const LightningFlash& f) noexcept { float t = 0.0F; for (const LightningStroke& s : f.strokes) t = std::max(t, s.at + 0.15F + 2.0F * s.glow); return t; }

// The leader that feels its way down before the first stroke: seconds it takes, and how much of the way it has gone.
inline constexpr double kLightningLeader = 0.035;

namespace lightning_detail {
[[nodiscard]] inline Float3 plus(Float3 a, Float3 b, float s = 1.0F) noexcept { return {a.x + s * b.x, a.y + s * b.y, a.z + s * b.z}; }
[[nodiscard]] inline float reach_of(Float3 v) noexcept { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
[[nodiscard]] inline Float3 across(Float3 a, Float3 b) noexcept { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
[[nodiscard]] inline Float3 one_long(Float3 v) noexcept { const float n = reach_of(v); return n > 1.0e-6F ? Float3{v.x / n, v.y / n, v.z / n} : Float3{0.0F, -1.0F, 0.0F}; }
inline void sides(Float3 d, Float3& u, Float3& v) noexcept { u = one_long(across(d, std::abs(d.y) < 0.9F ? Float3{0.0F, 1.0F, 0.0F} : Float3{1.0F, 0.0F, 0.0F})); v = across(d, u); }

// A crooked way: every piece is broken in its middle again and again, by the same angle at every size, as measured channels are.
[[nodiscard]] inline std::vector<Float3> crooked(Float3 a, Float3 b, int times, LightningDice& dice, float bend = 1.0F, float wander = 1.0F) {
    std::vector<Float3> way{a, b};
    for (int k = 0; k < times; ++k) {
        std::vector<Float3> finer; finer.reserve(way.size() * 2U);
        for (std::size_t i = 0; i + 1U < way.size(); ++i) {
            const Float3 d = plus(way[i + 1U], way[i], -1.0F); const float length = reach_of(d); Float3 u, v; sides(one_long(d), u, v);
            const float much = length * (k < 2 ? 0.085F * wander : 0.052F * bend); Float3 middle = plus(way[i], d, dice.range(0.38F, 0.62F));
            middle = plus(plus(middle, u, much * dice.bell()), v, much * dice.bell()); finer.push_back(way[i]); finer.push_back(middle);
        }
        finer.push_back(way.back()); way = std::move(finer);
    }
    return way;
}

inline void lay(std::vector<LightningPiece>& to, const std::vector<Float3>& way, float along, float power, float radius, float channel, int order, bool thins) {
    const auto n = static_cast<float>(way.size() - 1U);
    for (std::size_t i = 0; i + 1U < way.size(); ++i) {
        const float length = reach_of(plus(way[i + 1U], way[i], -1.0F)), left = thins ? 1.0F - 0.85F * static_cast<float>(i) / n : 1.0F;
        to.push_back({way[i], along, way[i + 1U], along + length, power * left, radius * std::sqrt(left), channel, static_cast<float>(order)}); along += length;
    }
}

inline void branch(std::vector<LightningPiece>& to, const std::vector<Float3>& way, float along, float power, float radius, float channel, int order, float forks, float lowest, LightningDice& dice, float from = 0.04F) {
    if (order > 3 || to.size() >= 24000U) return; // however many forks are asked for, a bolt stays drawable in a frame
    float length = 0.0F; std::vector<float> gone{0.0F}; for (std::size_t i = 0; i + 1U < way.size(); ++i) gone.push_back(length += reach_of(plus(way[i + 1U], way[i], -1.0F)));
    const int count = static_cast<int>(forks * (order == 1 ? 13.0F : order == 2 ? 4.0F : 2.0F) * dice.range(0.7F, 1.3F) + 0.5F);
    const float step = length / static_cast<float>(way.size() - 1U);
    for (int k = 0; k < count && to.size() < 24000U; ++k) {
        const float s = dice.range(from, 0.95F); const auto i = static_cast<std::size_t>(s * static_cast<float>(way.size() - 1U)), back = i > 8U ? i - 8U : 0U, ahead = std::min(i + 8U, way.size() - 1U);
        if (i == 0U || i + 1U >= way.size()) continue;
        const Float3 along3 = one_long(plus(way[ahead], way[back], -1.0F)); Float3 u, v; sides(along3, u, v);
        const float lean = dice.range(0.35F, 1.3F), turn = dice.range(0.0F, 6.2831853F); // they leave ahead, never back up the channel
        Float3 d = plus(plus(along3, u, std::tan(lean) * std::cos(turn)), v, std::tan(lean) * std::sin(turn)); d = one_long(d);
        const float t = dice.one(), far = length * (0.05F + 0.62F * t * t * t) * (1.15F - 0.5F * s); if (far < 2.0F * step || far < 6.0F) continue;
        Float3 end = plus(way[i], d, far); end.y -= 0.12F * far; end.y = std::max(end.y, lowest + 0.04F * far);
        const int times = std::clamp(static_cast<int>(std::ceil(std::log2(far / std::max(step, 4.0F)))), 1, 7); const auto twig = crooked(way[i], end, times, dice, 1.3F, 1.9F);
        const float share = dice.range(0.14F, 0.42F); lay(to, twig, along + gone[i], power * share, radius * 0.62F, channel, order, true);
        branch(to, twig, along + gone[i], power * share, radius * 0.62F, channel, order + 1, forks, lowest, dice, 0.12F);
    }
}
} // namespace lightning_detail

// The pieces of a bolt, some thousand of them. A flash in the cloud has none.
[[nodiscard]] inline std::vector<LightningPiece> lightning_bolt(const LightningFlash& f, float forks = 1.0F) {
    using namespace lightning_detail; std::vector<LightningPiece> pieces; if (f.kind == LightningKind::Cloud || f.feet.empty()) return pieces;
    LightningDice dice(f.dice); const float strength = std::clamp(std::pow(f.kiloamperes / 30.0F, 0.4F), 0.6F, 1.8F), radius = 0.045F * strength;
    std::vector<Float3> first; std::vector<float> gone;
    for (std::size_t c = 0; c < f.feet.size(); ++c) {
        Float3 from = f.top; float along = 0.0F;
        if (c > 0U) { // a new way down leaves the old one somewhere on its upper half
            const auto i = static_cast<std::size_t>(dice.range(0.08F, 0.5F) * static_cast<float>(first.size() - 1U)); from = first[i]; along = gone[i];
            const std::vector<Float3> shared(first.begin(), first.begin() + static_cast<std::ptrdiff_t>(i) + 1); lay(pieces, shared, 0.0F, strength, radius, static_cast<float>(c), 0, false);
        }
        const float far = reach_of(plus(f.feet[c], from, -1.0F)); const int times = std::clamp(static_cast<int>(std::ceil(std::log2(far / 5.0F))), 3, 9);
        const auto way = crooked(from, f.feet[c], times, dice);
        if (c == 0U) { first = way; gone = {0.0F}; for (std::size_t i = 0; i + 1U < way.size(); ++i) gone.push_back(gone.back() + reach_of(plus(way[i + 1U], way[i], -1.0F))); }
        lay(pieces, way, along, strength, radius, static_cast<float>(c), 0, f.kind == LightningKind::Air);
        branch(pieces, way, along, strength, radius, static_cast<float>(c), 1, forks * (f.kind == LightningKind::Air ? 1.3F : c == 0U ? 1.0F : 0.6F), std::min(f.feet[c].y, f.feet[0].y), dice);
    }
    return pieces;
}

// The same bolt for an eye that is close to it: pieces that look long are broken on, by the same angle, down to a quarter of a metre.
inline void lightning_finer(std::vector<LightningPiece>& pieces, const LightningFlash& f, Float3 eye) {
    using namespace lightning_detail; LightningDice dice(f.dice ^ 0x5bd1e995U);
    for (int k = 0; k < 6 && pieces.size() < 40000U; ++k) {
        std::vector<LightningPiece> finer; finer.reserve(pieces.size() + 256U); bool any = false;
        std::size_t room = 40000U - pieces.size(); // pieces a split may still add
        for (const LightningPiece& p : pieces) {
            const Float3 d = plus(p.b, p.a, -1.0F); const float length = reach_of(d), away = reach_of(plus(plus(p.a, d, 0.5F), eye, -1.0F));
            if (room == 0U || length < 0.5F || length < 0.025F * away) { finer.push_back(p); continue; }
            --room;
            Float3 u, v; sides(one_long(d), u, v); const float at = dice.range(0.38F, 0.62F), much = 0.052F * length; const Float3 m = plus(plus(plus(p.a, d, at), u, much * dice.bell()), v, much * dice.bell());
            LightningPiece one = p, two = p; one.b = two.a = m; one.alongB = two.alongA = std::lerp(p.alongA, p.alongB, at); finer.push_back(one); finer.push_back(two); any = true;
        }
        pieces = std::move(finer); if (!any) break;
    }
}

// Seconds until the first sound of it comes, at 343 m a second, and how far away it is.
[[nodiscard]] inline float lightning_distance(const LightningFlash& f, Float3 ear) noexcept {
    float least = 1.0e9F; const auto look = [&](Float3 a, Float3 b) { // nearest point of the straight way
        const Float3 d{b.x - a.x, b.y - a.y, b.z - a.z}, e{ear.x - a.x, ear.y - a.y, ear.z - a.z}; const float n = d.x * d.x + d.y * d.y + d.z * d.z, t = n > 0.0F ? std::clamp((e.x * d.x + e.y * d.y + e.z * d.z) / n, 0.0F, 1.0F) : 0.0F;
        const float x = e.x - t * d.x, y = e.y - t * d.y, z = e.z - t * d.z; least = std::min(least, std::sqrt(x * x + y * y + z * z)); };
    if (f.kind == LightningKind::Cloud) { look({f.top.x, f.top.y + 1500.0F, f.top.z}, {f.top.x, f.top.y + 1500.0F, f.top.z}); return least; }
    for (const Float3& foot : f.feet) look(f.top, foot);
    return least;
}
inline constexpr float kSoundMetersPerSecond = 343.0F;
inline constexpr float kThunderMeters = 16000.0F; // it is seldom heard from further away

} // namespace dve
