#include "bend.hpp"

namespace dve::vegetation {
namespace {
constexpr int kOctaves = 4;
// The colour of the noise: how strong each octave is, as a turn (not as a shift)
std::array<float, kOctaves> strengths(const Bends& b, float kink) {
    std::array<float, kOctaves> w{}; float sum = 0.0F; for (int k = 0; k < kOctaves; ++k) { w[static_cast<std::size_t>(k)] = std::exp2(-static_cast<float>(k) * (1.0F - b.color)) * (k > 1 ? kink : 1.0F); sum += w[static_cast<std::size_t>(k)] * w[static_cast<std::size_t>(k)]; }
    for (float& v : w) v /= std::sqrt(std::max(sum, 1.0e-6F)); return w;
}
float wave(float x, std::uint32_t salt) { const int i = floor_int(x); float t = x - static_cast<float>(i); t = t * t * t * (t * (6.0F * t - 15.0F) + 10.0F); const auto at = [&](int n) { return 2.0F * chance(static_cast<std::uint32_t>(n) * 73856093U ^ salt * 2654435761U) - 1.0F; }; return std::lerp(at(i), at(i + 1), t); }
} // namespace

bool Bends::take(std::map<std::string, std::string>& settings, std::string* error) {
    struct Dial { const char* key; float* value; float low, high; };
    for (const Dial& q : {Dial{"gravity", &gravity, -3, 6}, {"rise", &rise, 0, 6}, {"wander", &wander, 0, 5}, {"wander_size", &size, 0.2F, 5}, {"wander_color", &color, -1, 1}, {"kink", &kink, 0, 5}, {"windswept", &windswept, 0, 3}}) { asked = asked || settings.contains(q.key); if (!take_number(settings, q.key, *q.value, q.low, q.high, error)) return false; }
    return true;
}

void bend_line(std::vector<Float3>& points, const Bends& b, float limber, std::uint32_t salt) {
    if (points.size() < 3U || limber <= 0.0F) return;
    float length = 0.0F; for (std::size_t i = 1; i < points.size(); ++i) length += length3(points[i] - points[i - 1U]);
    const Float3 first = unit3(points[1] - points[0]), x = unit3(cross3(first, std::abs(first.y) > 0.9F ? Float3{1, 0, 0} : Float3{0, 1, 0})), z = cross3(first, x); const auto w = strengths(b, 1.0F); const float far = 0.42F * b.wander * limber;
    const auto stray = [&](float t, std::uint32_t s) { float v = 0.0F; for (int k = 0; k < kOctaves; ++k) { const auto o = static_cast<std::uint32_t>(k); const float f = 1.25F * std::exp2(static_cast<float>(k)) / b.size, from = 17.0F * chance(s + o); v += w[static_cast<std::size_t>(k)] * (wave(f * t + from, s + 31U * o) - wave(from, s + 31U * o)); } return far * v; };
    const float nodes = std::clamp(std::round(length / 0.055F), 3.0F, 9.0F), turn = kTurn * chance(salt + 91U), kink = 0.055F * b.kink * limber, weight = (b.gravity - 1.0F) * 0.75F * limber * length / (length + 0.12F), light = 0.15F * b.rise * limber;
    Float3 q = points[0], old = points[0]; const float n = static_cast<float>(points.size() - 1U);
    for (std::size_t i = 1; i < points.size(); ++i) {
        const float t = (static_cast<float>(i) - 0.5F) / n, step = length3(points[i] - old); Float3 way = unit3(points[i] - old); old = points[i];
        const float node = std::floor(t * nodes), side = (static_cast<int>(node) % 2 == 0 ? 1.0F : -1.0F) * kink * (0.4F + 1.2F * chance(salt + static_cast<std::uint32_t>(node) * 7U)) * (node > 0.0F ? 1.0F : 0.0F);
        way = way + x * (stray(t, salt) + side * std::cos(turn)) + z * (stray(t, salt + 1000U) + side * std::sin(turn)); const float flat = std::sqrt(std::max(0.0F, 1.0F - std::min(1.0F, way.y * way.y))); // weight only turns what does not hang or stand
        way = unit3(way + Float3{0, 1, 0} * (flat * (light * soft(0.45F, 1.0F, t) - weight * std::pow(t, 1.2F)))); q = q + way * step; points[i] = q;
    }
}

void bend_plant(std::vector<PlantLevel>& levels, const Bends& b, std::uint32_t salt, bool only_wind) {
    if (levels.empty()) return; float high = 1.0e-3F, wide = 1.0e-3F; for (const PlantVertex& v : levels.front().vertices) { high = std::max(high, v.y); wide = std::max(wide, v.x * v.x + v.z * v.z); } wide = std::sqrt(wide);
    const auto w = strengths(b, 0.5F + 0.5F * b.kink); const float slope = only_wind ? 0.0F : 0.42F * b.wander, wind = b.windswept; if (slope <= 0.0F && wind <= 0.0F && (only_wind || (b.gravity == 1.0F && b.rise == 1.0F))) return;
    // Where a point goes. The turn of each octave is given, so a short bend moves things less than a long one.
    const auto moved = [&](Float3 p) {
        const float s = std::max(0.0F, p.y / high), foot = soft(0.0F, 0.30F, s); Float3 d{};
        if (slope > 0.0F && foot > 0.0F) for (int k = 0; k < kOctaves; ++k) { const auto o = static_cast<std::uint32_t>(k); const float f = 1.6F * std::exp2(static_cast<float>(k)) / (high * b.size), far = slope * w[static_cast<std::size_t>(k)] / (f * 3.0F); const Float3 q = p * f + Float3{31.0F, 17.0F, 43.0F}; d = d + Float3{noise3(q, salt + 5U * o) - 0.5F, 0.35F * (noise3(q, salt + 5U * o + 1U) - 0.5F), noise3(q, salt + 5U * o + 2U) - 0.5F} * (2.0F * far * foot); }
        if (!only_wind) { const float r2 = p.x * p.x + p.z * p.z, r = std::sqrt(r2) / wide; d.y += foot * wide * (0.16F * (b.rise - 1.0F) * r * r * r - 0.26F * (b.gravity - 1.0F) * r * r); }
        const float lean = wind * high * s * s; d.x += 0.20F * lean; d.y -= 0.035F * lean * wind; return p + d; };
    const float e = 0.004F * high;
    for (PlantLevel& level : levels) {
        std::atomic<std::size_t> next{0}; constexpr std::size_t kBlock = 4096U; auto& all = level.vertices;
        const auto work = [&] { for (std::size_t from = next.fetch_add(kBlock); from < all.size(); from = next.fetch_add(kBlock)) for (std::size_t i = from; i < std::min(all.size(), from + kBlock); ++i) {
            PlantVertex& v = all[i]; if (v.y <= 0.0F) continue; const Float3 p{v.x, v.y, v.z}, at = moved(p), a = (moved(p + Float3{e, 0, 0}) - at) * (1.0F / e), c = (moved(p + Float3{0, e, 0}) - at) * (1.0F / e), g = (moved(p + Float3{0, 0, e}) - at) * (1.0F / e);
            const Float3 n = unpack_normal(v.normal), m = cross3(c, g) * n.x + cross3(g, a) * n.y + cross3(a, c) * n.z; // normals turn with the inverse of the change
            v.x = at.x; v.y = at.y; v.z = at.z; if (length3(m) > 1.0e-8F) v.normal = pack_normal(unit3(m)); } };
        std::vector<std::jthread> workers; if (all.size() > 4U * kBlock) for (int i = 0; i < 4; ++i) workers.emplace_back(work); work();
    }
}
} // namespace dve::vegetation
