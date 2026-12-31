#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>
// ============================================================================
// DVE-ProceduralGeology — Bismuth grown layer by layer (MIT)
// Included by mineral_specimen_metals.hpp. docs/METAL_CRYSTALS.md
//
// A corner sticks out furthest into the cool melt, so every new layer starts there: two (seen from the side, three) thin
// blades run away from it at right angles and form an "L". The next L starts a little further out and a little higher.
// What stays behind is a pit with steps. While a crystal grows
//   * its blades follow the ones before them, but each stops where it likes, and all stop at a neighbour's metal,
//   * a blade that reaches the end of its side turns the corner and goes on, and at last hooks back into the pit,
//   * its layers turn, climb and tilt by a little each, and the steps change from wide treads to steep walls,
//   * young crystals start on its rims, turned by a quarter and leaning, and grow along with it.
// Every blade remembers when it froze. The oxide goes on thickening after that: its colour is the age.
// ============================================================================

namespace dve::geo {

struct BismuthDials {
    std::uint32_t seed{1U};
    int   layers{64};                                        // of the first crystal; the others get what time is left
    float tread{0.0170f}, rise{0.0150f};                     // how far one L lies outside and above the one before
    float uneven{0.55f};                                     // how much that differs from layer to layer
    float plate{0.07f};                                      // share of layers that are wide plates
    float ragged{0.025f};                                    // how much the ends of the blades differ
    float shift{0.13f};                                      // chance that the pattern jumps: from there on the ends, or the corner, lie elsewhere
    float follow{0.72f};                                     // how much a layer copies the one before it
    float broken{0.40f};                                     // share of long blades that carry on a little beside themselves
    float turn{0.0035f}, tilt{0.0030f};                      // drift per layer, radians
    float lean{0.11f};                                       // of young crystals against their parent
    int   young{26};
    float apart{0.21f};                                      // least distance between them
    float hooks{0.75f};                                      // share of young crystals that wind up into a hook
};

struct BismuthBlade {
    Vec3 at{};
    CrystalFrame frame{};                   // u along the blade, axis out of the pit, v across
    float length{}, height{}, width{};                       // half sizes
    float inner{1.0f};                                       // side of v on which the pit lies
    float wedge{}, slope{}, roll{};                          // wider, and higher, towards the far end; leaning to the side
    bool  joint_a{}, joint_b{};                              // mitred to the next blade
    float born{};                                            // 0 first, 1 last
    bool  rim{};
    int   crystal{};                                         // 0 is the first
};

[[nodiscard]] inline std::vector<BismuthBlade> grow_bismuth(const BismuthDials& d) {
    using specimen_detail::frame_from;
    specimen_detail::Random r{pcg_u32(d.seed ^ 0xB1517U)};
    std::vector<BismuthBlade> out{};
    struct Crystal {
        CrystalFrame f{};
        Vec3  at{};
        float x0{}, y0{}, x1{}, y1{}, z{};                   // the corner, the far ends, how high
        float fine{1.0f}, far{};                             // size of its steps; growth of the far ends, in treads
        float a{}, b{}, down{};                              // how far the blades got, in shares of their way
        float steep{};
        int   first{}, last{}, made{};
        bool  hook{}, mirror{}, big{}, still{};
        float tx{1.0f}, ty{1.0f}, tz{1.0f}, floor{};         // unevenness, handed on from layer to layer
        std::array<std::array<float, 3>, 14> shape{};        // the same for wedge, slope and roll of each blade
        int   parent{-1};
    };
    std::vector<Crystal> all{};
    // where there is metal, and whose
    constexpr int kSide = 176;
    constexpr float kCell = 0.02f;
    std::vector<std::uint8_t> metal(static_cast<std::size_t>(kSide) * kSide * kSide, 0U);
    const auto place = [&](Vec3 p) -> std::uint8_t* {
        const int x = static_cast<int>(std::floor(p.x / kCell)) + kSide / 2, y = static_cast<int>(std::floor(p.y / kCell)) + kSide / 2, z = static_cast<int>(std::floor(p.z / kCell)) + kSide / 2;
        return x < 0 || y < 0 || z < 0 || x >= kSide || y >= kSide || z >= kSide ? nullptr : &metal[(static_cast<std::size_t>(z) * kSide + static_cast<std::size_t>(y)) * kSide + static_cast<std::size_t>(x)];
    };
    {
        Crystal c{};
        c.f = frame_from({0, 1, 0}, {1, 0, 0});
        c.x0 = c.y0 = 0.0f, c.x1 = 0.16f, c.y1 = 0.13f, c.far = 0.03f;
        c.a = 0.07f, c.b = 0.07f, c.down = 0.30f;
        c.last = d.layers, c.big = true;
        all.push_back(c);
    }
    int planted = 0;
    for (int step = 0; step < d.layers; ++step) {
        for (std::size_t k = 0; k < all.size(); ++k) {
            if (step < all[k].first || step >= all[k].last) continue;
            Crystal& c = all[k];
            const float life = static_cast<float>(step - c.first) / static_cast<float>(std::max(1, c.last - c.first - 1));
            // copy, shift, and change a little: every layer repeats the one before
            const auto handed = [&](float& was, float middle, float reach) { return was = std::lerp(middle + reach * r.range(-1.0f, 1.0f), was, d.follow * r.range(0.4f, 1.3f)); };
            const auto vary = [&](float& was) { return handed(was, 1.0f, d.uneven) * r.range(0.8f, 1.2f); };
            const float corner = r.unit();                       // now and then the corner moves sideways
            const bool plate = !(step == c.first) && r.unit() < d.plate;
            const float steep = c.big ? 1.0f : std::lerp(0.8f, 1.9f, life);
            const float out_x = d.tread * c.fine * vary(c.tx) * (plate ? 2.6f : corner < 0.35f * d.shift ? 2.4f : 1.0f) / (c.big ? 1.0f : std::lerp(0.8f, 1.7f, life)), out_y = plate ? out_x : d.tread * c.fine * vary(c.ty) * (corner > 1.0f - 0.35f * d.shift ? 2.4f : 1.0f) / (c.big ? 1.0f : std::lerp(0.8f, 1.7f, life));
            const float up = d.rise * c.fine * vary(c.tz) * steep;
            const std::array<float, 4> before{c.x0, c.y0, c.x1, c.y1};
            c.z += up;
            if (!c.still) c.x0 -= out_x, c.y0 -= out_y, c.x1 += c.far * out_x * c.ty, c.y1 += c.far * out_y * c.tx;
            c.f = frame_from(c.f.axis + c.f.u * (d.tilt * r.range(-1.0f, 1.0f)) + c.f.v * (d.tilt * r.range(-1.0f, 1.0f)), c.f.u + c.f.v * (d.turn * r.range(-1.0f, 1.0f)));
            // each blade ends near the end of the one before; now and then one gives up early
            const auto next = [&](float was, float least, float most) { return std::clamp(was + (r.unit() < d.shift ? 0.28f : d.ragged) * r.range(-1.0f, 1.0f), least, most); };
            c.down = next(c.down, 0.15f, 0.55f);
            if (c.big && r.unit() < d.shift) c.x1 += r.range(0.01f, 0.06f); // the ends jump outwards, never back over the steps
            if (c.big && r.unit() < d.shift) c.y1 += r.range(0.01f, 0.06f);
            const bool rim = c.last - step <= (c.big ? 1 : 2);
            const float born = static_cast<float>(step) / static_cast<float>(d.layers - 1);
            const float wide = (rim ? (c.big ? 1.4f : 2.4f) : 1.0f);
            const auto id = static_cast<std::uint8_t>(k + 1U);
            // a blade along the outer line from p to q (u, v and height in the crystal); returns how much of it could grow
            std::size_t slot = 0;
            const auto blade = [&](Vec3 p, Vec3 q, Vec3 pit, Vec3 top, float width, float height, bool ja, bool jb, bool turns = false) {
                const Vec3 a = c.at + c.f.to_world(p), way = c.f.to_world(q - p), in = c.f.to_world(pit), above = c.f.to_world(top);
                const float whole = length3(way);
                auto& s = c.shape[std::min<std::size_t>(slot++, c.shape.size() - 1U)];
                const float wedge = handed(s[0], -0.06f, c.big ? 0.40f : 0.15f), slope = handed(s[1], 0.0f, 0.18f), roll = handed(s[2], -0.07f, 0.32f);
                if (whole < 2.2f * width) return 0.0f;
                const Vec3 u = way * (1.0f / whole);
                float got = whole;
                for (float t = 0.0f; t < whole; t += 0.5f * kCell) {
                    const auto* m = place(a + u * t + in * (0.5f * width) - above * (0.5f * height));
                    if (m != nullptr && *m != 0U && *m != id && static_cast<int>(*m) != c.parent + 1 && t > 0.03f) { got = t; break; }
                }
                if (got < 2.2f * width) return 0.0f;
                BismuthBlade b{};
                b.frame = frame_from(above, u);
                b.inner = dot3(b.frame.v, in) > 0.0f ? 1.0f : -1.0f;
                b.length = 0.5f * got, b.height = 0.5f * height, b.width = 0.5f * width;
                b.at = a + u * b.length + in * b.width - above * b.height;
                b.wedge = std::clamp(wedge, -0.6f, 0.4f), b.slope = slope, b.roll = roll;
                b.joint_a = ja, b.joint_b = jb && (turns || got >= whole - 1.0e-4f);
                b.born = born, b.rim = rim && height < 0.06f, b.crystal = static_cast<int>(k);
                if (got > 0.16f && std::abs(top.y) > 0.5f && r.unit() < (c.big && !rim ? d.broken : 0.12f)) { // the far part goes on a little beside and above or below
                    const float cut = got * r.range(0.25f, 0.8f), on = 0.4f * width;
                    BismuthBlade e = b;
                    b.length = 0.5f * (cut + on), b.at = a + u * b.length + in * b.width - above * b.height, b.joint_b = false;
                    e.length = 0.5f * (got - cut), e.joint_a = false;
                    e.at = a + u * (cut + e.length) + in * (e.width * r.range(0.86f, 1.22f)) - above * (e.height * r.range(0.90f, 1.16f));
                    e.slope = -b.slope, e.wedge = -b.wedge * 0.7f;
                    out.push_back(e);
                }
                out.push_back(b);
                for (float t = 0.0f; t < got; t += 0.5f * kCell) if (auto* m = place(a + u * t + in * (0.5f * width) - above * (0.5f * height)); m != nullptr && *m == 0U) *m = id;
                return got / whole;
            };
            // no thinner where the crystal only climbs
            const float wx = 1.35f * out_y * wide + 0.0035f * c.fine, wy = 1.35f * out_x * wide + 0.0035f * c.fine, high = 1.5f * up + 0.006f * c.fine;
            const Vec3 z_up{0, 1, 0};
            const auto at = [&](float x, float y) { return c.mirror ? Vec3{y, c.z, x} : Vec3{x, c.z, y}; };
            const auto dir = [&](float x, float y) { return c.mirror ? Vec3{y, 0, x} : Vec3{x, 0, y}; };
            // the floor it starts from
            if (step == c.first && !c.big) {
                const float more = 0.85f * c.far * d.tread * c.fine * static_cast<float>(c.last - c.first); // as wide as the pit will be
                const Vec3 below{0, 0.55f * high, 0};
                c.floor = c.z - high;
                blade(at(c.x0, c.y0) - below, at(c.x1 + more, c.y0) - below, dir(0, 1), z_up, c.y1 + more - c.y0, high, false, false);
            }
            // Walks along the points and turns at each. A free end always turns in once more, so it is an L too, also where another crystal stops it.
            using Point = std::array<float, 2>;
            const auto walk = [&](const std::vector<Point>& points, float turn, float go, float leg) {
                for (std::size_t i = 0; i + 1U < points.size(); ++i) {
                    Point p = points[i], q = points[i + 1U];
                    const float whole = std::abs(q[0] - p[0]) + std::abs(q[1] - p[1]);
                    if (whole <= 0.0f) return;
                    const Point h{(q[0] - p[0]) / whole, (q[1] - p[1]) / whole}, n{-h[1] * turn, h[0] * turn};
                    const bool along_x = std::abs(h[0]) > 0.5f, end = go <= whole || i + 2U == points.size(), last = i + 2U == points.size() && go > whole;
                    const float width = along_x ? wx : wy, other = along_x ? wy : wx, small = std::max(leg, 2.8f * other), length = last ? whole : std::min(whole, std::max(go, small));
                    const float height = i == 0U ? high : c.big ? 1.6f * high : rim ? 1.3f * high : std::clamp(c.z - c.floor, high, 7.0f * high);
                    q = {p[0] + h[0] * length, p[1] + h[1] * length};
                    const float got = blade(at(p[0], p[1]), at(q[0], q[1]), dir(n[0], n[1]), z_up, width, height, true, !last, true);
                    if (got <= 0.0f || last) return;
                    if (end || got < 0.999f) {
                        const Point e{p[0] + h[0] * length * got, p[1] + h[1] * length * got};
                        blade(at(e[0], e[1]), at(e[0] + n[0] * small, e[1] + n[1] * small), dir(-h[0], -h[1]), z_up, other, height, true, false);
                        return;
                    }
                    go -= whole;
                }
            };
            // A square spiral: one arm goes round and curls in, the other ends beside it
            constexpr float kStop = 0.40f, kIn = 0.27f, kBack = 0.15f; // in sides: where the last side stops, how far it turns in, and back
            const auto spiral = [&] {
                const float side = std::min(c.x1 - c.x0, c.y1 - c.y0), gap = kStop * side;
                std::vector<Point> way{{c.x0, c.y0}, {c.x1, c.y0}, {c.x1, c.y1}, {c.x0 + gap, c.y1}};
                if (c.hook) way.push_back({c.x0 + gap, c.y1 - kIn * side}), way.push_back({c.x0 + gap + kBack * side, c.y1 - kIn * side});
                return way;
            };
            // Without room for the whole of it the crystal stops widening and only climbs: a hook cut off by a neighbour does not happen
            const auto room = [&] {
                auto way = spiral();
                way.insert(way.begin(), Point{c.x0, c.y0 + 0.5f * (c.y1 - c.y0)});
                for (std::size_t i = 0; i + 1U < way.size(); ++i) {
                    const float whole = std::abs(way[i + 1U][0] - way[i][0]) + std::abs(way[i + 1U][1] - way[i][1]);
                    for (float t = 0.0f; t < whole; t += 0.5f * kCell) {
                        const Vec3 p = c.at + c.f.to_world(at(std::lerp(way[i][0], way[i + 1U][0], t / whole), std::lerp(way[i][1], way[i + 1U][1], t / whole)));
                        if (const auto* m = place(p); m != nullptr && *m != 0U && *m != id && static_cast<int>(*m) != c.parent + 1) return false;
                    }
                }
                return true;
            };
            if (!c.big && !room()) {
                if (!c.still) c.still = true, c.x0 = before[0], c.y0 = before[1], c.x1 = before[2], c.y1 = before[3];
                if (!room()) {                               // not even upwards: its last layers become the rim
                    for (auto& b : out) b.rim = b.rim || (b.crystal == static_cast<int>(k) && b.born > static_cast<float>(step - 3) / static_cast<float>(d.layers - 1));
                    c.last = step;
                    continue;
                }
            }
            const float side_x = c.x1 - c.x0, side_y = c.y1 - c.y0, side = std::min(side_x, side_y);
            if (c.big) {
                c.a = std::clamp(c.a + r.range(-0.012f, 0.014f), 0.05f, 0.17f), c.b = std::clamp(c.b + r.range(-0.012f, 0.014f), 0.05f, 0.17f);
                const float tip = 0.45f * life;
                walk({{c.x0, c.y0}, {c.x1, c.y0}, {c.x1, c.y0 + c.a}, {c.x1 - c.a * tip, c.y0 + c.a}}, 1.0f, 9.0f, 0.02f);
                walk({{c.x0, c.y0}, {c.x0, c.y1}, {c.x0 + c.b, c.y1}, {c.x0 + c.b, c.y1 - c.b * tip}}, -1.0f, 9.0f, 0.02f);
            } else {
                const float gap = kStop * side, leg = 0.13f * side, all_round = 2.0f * side_x + side_y - gap + (c.hook ? (kIn + kBack) * side : 0.0f);
                walk(spiral(), 1.0f, std::lerp(0.9f * side_x, all_round + 0.01f, std::min(1.0f, life * 1.8f)), leg);
                walk({{c.x0, c.y0}, {c.x0, c.y1}}, -1.0f, side_y * (c.hook ? 0.66f : 0.80f), leg);
            }
            // the third blade goes down the outside: seen from there it makes an L with each of the others, and it ends in one
            const float deep = c.big ? c.down * (0.35f + life) : std::min(c.z, 6.0f * up);
            const auto post = [&](float x, float y, float in) {
                const Vec3 foot = at(x, y) - Vec3{0, high, 0}, low = foot - Vec3{0, deep, 0};
                if (blade(foot, low, dir(in, 0), dir(0, -1), wy, wx, false, false, true) > 0.999f && c.big) blade(low, low + dir(in * c.a * 0.8f, 0), z_up, dir(0, -1), wy, wx, true, false);
            };
            post(c.x0, c.y0, 1.0f);
            if (!c.big && life > 0.1f) post(c.x1, c.y0, -1.0f);
            ++c.made;
        }
        // young crystals start on blades that have just frozen, most of them near the ends
        const int due = static_cast<int>(static_cast<float>(d.young) * std::pow(static_cast<float>(step) / (0.86f * static_cast<float>(d.layers)), 1.3f));
        while (planted < std::min(due, d.young) && all.size() < 250U && !out.empty()) {
            ++planted;
            const std::size_t back = std::min<std::size_t>(out.size(), 40U);
            BismuthBlade on{};
            Vec3 p{};
            const bool first = r.unit() < 0.85f;             // most sit on the first crystal
            bool free = false;
            for (int trial = 0; trial < 40 && !free; ++trial) { // where no other crystal stands yet
                on = out[out.size() - 1U - static_cast<std::size_t>(r.unit() * 0.999f * static_cast<float>(first ? std::min<std::size_t>(out.size(), 160U) : back))];
                p = on.at + on.frame.u * (on.length * (1.0f - 1.1f * std::pow(r.unit(), 1.8f))) + on.frame.axis * on.height;
                const auto* m = place(p + on.frame.axis * 0.03f);
                free = (!first || on.crystal == 0) && on.length > 0.05f && (m == nullptr || *m == 0U);
                for (std::size_t o = 1; o < all.size() && free; ++o) free = length3(all[o].at - p) > d.apart;
            }
            if (!free) continue;
            const auto parent = static_cast<std::size_t>(on.crystal);
            const CrystalFrame pf = all[parent].f;
            Crystal c{};
            CrystalFrame f = pf;
            // most face the same way; some at the ends look out sideways
            const float side = dot3(p - on.at, on.frame.u) > 0.8f * on.length ? r.unit() : 1.0f;
            if (side < 0.07f) f = frame_from(pf.u * -1.0f, pf.axis);
            else if (side < 0.14f) f = frame_from(pf.v * -1.0f, pf.axis);
            f = specimen_detail::spin(f, 1.5707963f * std::floor(r.range(0.0f, 4.0f)));
            const float lean = d.lean * r.range(0.2f, 1.6f);
            c.f = frame_from(f.axis + r.dir() * lean, f.u + r.dir() * (0.6f * lean));
            c.at = p - c.f.axis * 0.02f;
            c.fine = r.size(0.50f, 1.0f, 0.9f);
            const float s = r.range(0.014f, 0.030f);
            c.x0 = c.y0 = -s, c.x1 = s * r.range(1.0f, 2.4f), c.y1 = s * r.range(1.0f, 2.0f);
            c.far = r.range(0.7f, 1.1f);
            c.a = 0.95f, c.b = 0.9f, c.down = 0.3f;
            c.first = step + 1;
            c.last = std::min(d.layers, c.first + static_cast<int>(r.size(11.0f, 32.0f, 1.3f)));
            if (c.last - c.first < 8) c.last = c.first + 8;
            c.last = std::min(c.last, d.layers);
            c.hook = r.unit() < d.hooks;
            c.mirror = r.unit() < 0.5f;
            c.parent = static_cast<int>(parent);
            all.push_back(c);
        }
    }
    return out;
}

} // namespace dve::geo
