#pragma once
// A stone on the workbench: what the machines of a gem cutter do to it, and where the colour lies inside opal.
//
//   table saw        saw()      takes everything beyond a plane off, and the width of the blade with it
//   lap and mast     facet()    a flat face at an angle (0 to 90 degrees) and a tooth of the index wheel (32, 64, 72, 96)
//                    tier()     the same facet all the way round, on a lap of its own grit; dop() how crooked the stone sits after a transfer
//   cabbing wheels   grind()    wears a thin layer off one side; cab() gives an oval outline and a dome, wear() lowers the dome
//   and polish       sand()     finer and finer grit; a wheel cannot take out scratches much deeper than its own
//
// Lengths are in half widths of the uncut stone, y points up through the stone. The light needs flat faces and one dome
// only, so a worked stone sparkles and shines exactly as it was cut.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "dve/geology/gem_cuts.hpp"
#include "dve/geology/mineral_specimens.hpp"

namespace dve::geo {

class GemWorkpiece {
public:
    explicit GemWorkpiece(CrystalForm rough) : form_(std::move(rough)) { for (std::size_t a = 0; a < form_.size(); ++a) for (std::size_t b = a + 1U; b < form_.size(); ++b) for (std::size_t c = b + 1U; c < form_.size(); ++c) corner(a, b, c); }
    GemWorkpiece(CrystalForm form, Vec3 dome) : form_(std::move(form)), dome_(dome) {}

    // How far the stone reaches along n
    [[nodiscard]] float reach(Vec3 n) const {
        float best = -1.0e9f; const Vec3 u = normalize3(n);
        for_each_corner([&](Vec3 p) { best = std::max(best, dot3(p, u)); }); return best;
    }
    // Table saw: keeps what lies below `d` along n. False when the blade misses the stone or would leave nothing.
    bool saw(Vec3 n, float d, float blade = 0.02f) { return face(normalize3(n), d - 0.5f * blade); }
    // Cabbing wheel or flat lap: wears `depth` off the side that n looks at
    bool grind(Vec3 n, float depth) { const Vec3 u = normalize3(n); return depth > 0.0f && face(u, reach(u) - depth); }
    // Faceting machine: the angle of the arm (0: flat on the lap, a table; 90: the rim), a tooth of the index wheel and how low the mast is set
    [[nodiscard]] static Vec3 facet_way(float angle, float tooth, int teeth, bool below = false) noexcept {
        const float a = angle / 57.29578f, t = 6.2831853f * tooth / static_cast<float>(std::max(teeth, 1));
        return {std::sin(a) * std::cos(t), below ? -std::cos(a) : std::cos(a), std::sin(a) * std::sin(t)};
    }
    bool facet(float angle, float tooth, int teeth, float height, bool below = false) { return face(facet_way(angle, tooth, teeth, below), height); }

    // Faceting machine, all the way round: `count` facets, evenly spread from tooth `start`, all with the mast at `height`. Each facet keeps
    // the scratches of its lap: a finer one takes out about as much as its own grain, pass by pass, or whatever lies in the layer it removes.
    // With a `fan` they stand in pairs, that many teeth to the left and right of each place: what a stone that is not round needs.
    // Returns how many facets the lap touched.
    int tier(float angle, float start, int teeth, int count, float height, float grit, int passes, bool below, float fan = 0.0f) {
        if (dome_.x > 0.0f) return 0; const float own = scratch_of(grit); int met = 0; count = std::clamp(count, 1, 96);
        for (int k = 0; k < count; ++k) {
            const Vec3 n = tier_way(angle, start, teeth, count, k, below, fan); const float at = reach(n), off = at - height; const auto was = std::find_if(rubs_.begin(), rubs_.end(), [&](const Rub& r) { return dot3(r.n, n) > 0.99999f; });
            const bool flat = was != rubs_.end() && std::any_of(form_.begin(), form_.end(), [&](const auto& f) { return dot3(f.n, n) > 0.99999f; }); if (off < -1.0e-4f || (!flat && off < 1.0e-5f)) continue;
            const float before = flat ? was->um : kSawn; if (off >= 1.0e-5f && !face(n, height)) continue;
            const float um = std::max(own, before - own * static_cast<float>(std::max(passes, 0)) - std::max(off, 0.0f) * kHalfWidth); if (was != rubs_.end()) was->um = um; else rubs_.push_back({n, um}); ++met;
        }
        return met;
    }
    [[nodiscard]] Vec3 tier_way(float angle, float start, int teeth, int count, int k, bool below, float fan = 0.0f) const noexcept {
        const bool pairs = fan > 0.0f && count > 1; const int places = pairs ? count / 2 : count, at = pairs ? k / 2 : k;
        return seated(facet_way(angle, start + turn_ + (pairs ? (k % 2 != 0 ? fan : -fan) : 0.0f) + static_cast<float>(at * teeth) / static_cast<float>(places), teeth, below));
    }
    // The stone comes off its stick and goes onto another: it may sit `tilt` degrees crooked (towards `way`) and turned by some teeth
    void dop(float tilt, float way, float teeth) noexcept { tilt_ = tilt / 57.29578f; lean_ = way / 57.29578f; turn_ = teeth; ++dops_; }
    [[nodiscard]] int dops() const noexcept { return dops_; }
    [[nodiscard]] float turned() const noexcept { return turn_; } // teeth
    [[nodiscard]] float tilted() const noexcept { return tilt_ * 57.29578f; } // degrees
    [[nodiscard]] bool faceted() const noexcept { return !rubs_.empty(); }
    // Micrometres of the scratches on a face of form(); below 0: nobody has touched it
    [[nodiscard]] float scratch(const Vec3& n) const noexcept { for (const auto& r : rubs_) if (dot3(r.n, n) > 0.99999f) return r.um; return std::any_of(cuts_.begin(), cuts_.end(), [&](const auto& c) { return dot3(c.n, n) > 0.99999f; }) ? kSawn : -1.0f; }
    [[nodiscard]] static float polish_of(float um) noexcept { return 1.0f - std::clamp(std::log(um / 0.4f) / std::log(kSawn / 0.4f), 0.0f, 1.0f); }

    // Cabochon: a flat back, an oval, pear or marquise (boat) outline as large as the stone allows (`ratio` long to wide), straight for `edge` above the back, then a dome.
    // `centred`: where most room is left between the sides, so sawing one side moves the dome; otherwise over the middle of the uncut stone.
    // False when what is left is too thin.
    bool cab(float ratio, float edge, std::string_view outline = "oval", bool centred = false) {
        if (dome_.x > 0.0f) return false;
        const float top = reach({0, 1, 0}); float back = -reach({0, -1, 0}), line = back + std::max(edge, 0.01f); if (top - line < 0.05f) return false;
        ratio = std::clamp(ratio, 1.0f, 3.0f); CrystalForm sides = form_; Vec3 middle{};
        if (centred) { // the least of straight lines has one hill only
            const auto room = [&](float x, float z) { float r = 1.0e9f; for (const auto& f : form_) { const float across = std::hypot(f.n.x * ratio, f.n.z); if (across > 0.05f) for (const float y : {back, line}) r = std::min(r, (f.d - f.n.y * y - f.n.x * x - f.n.z * z) / across); } return r - 0.002f * (x * x + z * z); }; // where the sides leave a choice, near the middle
            const auto climb = [](float a, float b, const auto& f) { for (int i = 0; i < 26; ++i) { const float l = a + (b - a) / 3.0f, r = b - (b - a) / 3.0f; if (f(l) < f(r)) a = l; else b = r; } return 0.5f * (a + b); };
            const auto best_z = [&](float x) { return climb(-1.5f, 1.5f, [&](float z) { return room(x, z); }); }; middle.x = climb(-1.5f, 1.5f, [&](float x) { return room(x, best_z(x)); }); middle.z = best_z(middle.x);
            for (auto& f : sides) f.d -= dot3(f.n, middle);
        } float wide = 0.0f, high = 0.0f;
        for (int lift = 0; lift < 12; ++lift) { // a stone too tall for its width loses from the back, never from the face
        wide = 1.0e9f;
        for (const auto& f : sides) { const float across = std::hypot(f.n.x * ratio, f.n.z); if (across > 0.05f) for (const float y : {back, line}) wide = std::min(wide, (f.d - f.n.y * y) / across); }
        // The dome has to lie inside every face that leans over it. Where they leave little room the outline becomes smaller instead of the dome flat
        for (int tries = 0; tries < 40; ++tries) {
            high = top - line;
            for (const auto& f : sides) if (f.n.y > 0.05f) { const float room = f.d - f.n.y * line, side = 1.08f * wide * std::hypot(f.n.x * ratio, f.n.z), left = room * room - side * side; high = std::min(high, room <= 0.0f || left <= 0.0f ? 0.0f : std::sqrt(left) / f.n.y); }
            if (high > 0.45f * wide || high > 0.9f * (top - line)) break;
            wide *= 0.96f;
        }
        if (high <= kTallest * wide * 1.02f) break;
        const float up = 0.7f * (high - kTallest * wide); back += up; line += up;
        }
        if (wide < 0.08f || high < 0.05f) return false;
        auto made = gem_detail::domed_outline(outline, ratio, wide * 0.99f, line - back, high); origin_ = origin_ + Vec3{middle.x, line, middle.z}; form_ = std::move(made.form); dome_ = made.dome; return true;
    }
    // The dome on the wheel: `depth` off its top, less towards the edge
    bool wear(float depth) { if (dome_.x <= 0.0f || depth <= 0.0f || dome_.y - depth < 0.05f) return false; dome_.y -= depth; form_[1].d = dome_.y * 1.001f; return true; }

    // Grit on the wheel, from 60 to 100000 grains an inch; `passes` over the whole stone. Coarse wheels scratch, fine ones only reach shallow scratches
    void sand(float grit, int passes = 3) noexcept {
        const float own = scratch_of(grit); scratch_ = std::max(own, scratch_ - static_cast<float>(std::max(passes, 0)) * own); if (dome_.x <= 0.0f) return;
        const float off = 2.0e-5f * own * static_cast<float>(std::max(passes, 0)); if (dome_.y - off > 0.05f) { dome_.y -= off; form_[1].d = dome_.y * 1.001f; }
    }
    [[nodiscard]] float scratch() const noexcept { return scratch_; }  // micrometres
    [[nodiscard]] float polish() const noexcept { return polish_of(scratch_); } // 0 as sawn, 1 a mirror
    [[nodiscard]] static float scratch_of(float grit) noexcept { return 15000.0f / std::clamp(grit, 60.0f, 100000.0f); }

    [[nodiscard]] const CrystalForm& form() const noexcept { return form_; }
    [[nodiscard]] const CrystalForm& cuts() const noexcept { return cuts_; } // faces made by the machines; the rock round the stone ends at them too
    [[nodiscard]] int natural_faces() const noexcept { int n = 0; for (const auto& f : form_) n += dome_.x <= 0.0f && std::none_of(cuts_.begin(), cuts_.end(), [&](const auto& c) { return dot3(c.n, f.n) > 0.99999f; }) ? 1 : 0; return n; } // they come first in form()
    [[nodiscard]] Vec3 dome() const noexcept { return dome_; }     // half axes; x 0: none
    [[nodiscard]] Vec3 origin() const noexcept { return origin_; } // where the middle of the form lies in the uncut stone

    [[nodiscard]] bool inside(Vec3 p) const noexcept {
        for (const auto& f : form_) if (dot3(f.n, p) > f.d) return false;
        return dome_.x <= 0.0f || (p.x * p.x) / (dome_.x * dome_.x) + (p.y * p.y) / (dome_.y * dome_.y) + (p.z * p.z) / (dome_.z * dome_.z) <= 1.0f;
    }
    // Height of the upper surface over x, z; below -1e8: none there
    [[nodiscard]] float height(float x, float z) const noexcept {
        float top = 1.0e9f, low = -1.0e9f;
        for (const auto& f : form_) { const float left = f.d - f.n.x * x - f.n.z * z; if (f.n.y > 1.0e-4f) top = std::min(top, left / f.n.y); else if (f.n.y < -1.0e-4f) low = std::max(low, left / f.n.y); else if (left < 0.0f) return -1.0e9f; }
        if (dome_.x > 0.0f) { const float k = 1.0f - x * x / (dome_.x * dome_.x) - z * z / (dome_.z * dome_.z); if (k < 0.0f) return -1.0e9f; top = std::min(top, dome_.y * std::sqrt(k)); }
        return top >= low ? top : -1.0e9f;
    }
    struct Result { float colour{}, rock{}, volume{}; }; // seen from above: share of the face with play of colour and of ironstone; cubic half widths
    [[nodiscard]] Result look(const OpalSeam& seam, int n = 64) const {
        Result r; int seen = 0, full = 0; const float wide = std::max({reach({1, 0, 0}), reach({-1, 0, 0}), reach({0, 0, 1}), reach({0, 0, -1})}), step = 2.0f * wide / static_cast<float>(n), low = -reach({0, -1, 0}), tall = (reach({0, 1, 0}) - low) / static_cast<float>(n);
        for (int i = 0; i < n; ++i) for (int j = 0; j < n; ++j) {
            const float x = -wide + (static_cast<float>(i) + 0.5f) * step, z = -wide + (static_cast<float>(j) + 0.5f) * step, y = height(x, z); if (y < -1.0e8f) continue;
            const OpalSpot s = opal_seam_at(seam, Vec3{x, y - 0.01f, z} + origin_); r.colour += s.colour; r.rock += s.rock; ++seen;
            for (int k = 0; k < n; ++k) full += inside({x, low + (static_cast<float>(k) + 0.5f) * tall, z}) ? 1 : 0;
        }
        if (seen > 0) { r.colour /= static_cast<float>(seen); r.rock /= static_cast<float>(seen); } r.volume = static_cast<float>(full) * step * step * tall; return r;
    }

private:
    static constexpr float kTallest = 0.72f; // height of a dome over half its width
    static constexpr float kSawn = 250.0f; // scratches of the saw
    static constexpr float kHalfWidth = 15000.0f; // micrometres in a half width of a usual stone, for how deep a lap cuts
    struct Rub { Vec3 n; float um; };
    [[nodiscard]] Vec3 seated(Vec3 v) const noexcept { if (tilt_ == 0.0f) return v; const Vec3 axis{std::cos(lean_), 0.0f, std::sin(lean_)}; return normalize3(v * std::cos(tilt_) + cross3(axis, v) * std::sin(tilt_) + axis * (dot3(axis, v) * (1.0f - std::cos(tilt_)))); }
    bool face(Vec3 n, float d) {
        if (dome_.x > 0.0f) return false; // a dome is worn or sanded, not sawn
        float high = -1.0e9f, low = 1.0e9f; for_each_corner([&](Vec3 p) { high = std::max(high, dot3(p, n)); low = std::min(low, dot3(p, n)); });
        if (d >= high - 1.0e-5f || d <= low + 0.02f) return false;
        std::erase_if(form_, [&](const auto& f) { return dot3(f.n, n) > 0.99999f; }); // the same face, deeper
        std::erase_if(cuts_, [&](const auto& f) { return dot3(f.n, n) > 0.99999f; });
        form_.push_back({n, d}); cuts_.push_back({n, d}); std::erase_if(corners_, [&](const Vec3& p) { return dot3(n, p) > d + 1.0e-4f; });
        for (std::size_t a = 0; a + 1U < form_.size(); ++a) for (std::size_t b = a + 1U; b + 1U < form_.size(); ++b) corner(a, b, form_.size() - 1U);
        tidy(); scratch_ = kSawn; return true;
    }
    // Corners: where three faces meet inside all others
    template <class Visit> void for_each_corner(Visit visit) const {
        if (dome_.x > 0.0f) { for (std::size_t i = 2; i < form_.size(); ++i) for (const float y : {-form_[0].d, dome_.y}) visit(Vec3{form_[i].n.x * form_[i].d, y, form_[i].n.z * form_[i].d}); return; } // upright sides
        for (const Vec3& p : corners_) visit(p);
    }
    // They are kept, and only looked for along a face that is new: a finished gem has over 70 faces
    void corner(std::size_t a, std::size_t b, std::size_t c) {
        const Vec3 ab = cross3(form_[a].n, form_[b].n); const float det = dot3(ab, form_[c].n); if (std::abs(det) < 1.0e-6f) return;
        const Vec3 p = (cross3(form_[b].n, form_[c].n) * form_[a].d + cross3(form_[c].n, form_[a].n) * form_[b].d + ab * form_[c].d) * (1.0f / det);
        for (std::size_t k = 0; k < form_.size(); ++k) if (k != a && k != b && k != c && dot3(form_[k].n, p) > form_[k].d + 1.0e-4f) return;
        if (std::none_of(corners_.begin(), corners_.end(), [&](const Vec3& q) { const Vec3 e = p - q; return dot3(e, e) < 1.0e-11f; })) corners_.push_back(p);
    }
    // Faces that have been ground away take time in the light: forget them
    void tidy() {
        std::vector<float> far(form_.size(), -1.0e9f); for_each_corner([&](Vec3 p) { for (std::size_t k = 0; k < form_.size(); ++k) far[k] = std::max(far[k], dot3(form_[k].n, p) - form_[k].d); });
        std::size_t k = 0; std::erase_if(form_, [&](const auto&) { return far[k++] < -1.0e-3f; });
    }
    CrystalForm form_, cuts_{}; std::vector<Vec3> corners_; Vec3 dome_{}, origin_{}; float scratch_{kSawn}; std::vector<Rub> rubs_; float tilt_{}, lean_{}, turn_{}; int dops_{};
};

// "saw:0,1,0:0.4;grind:0,1,0:0.05;cab:1.3:0.12;wear:0.03;sand:600x3;facet:42:8/96:0.6": the steps in this order. `facet` below the rim: a negative angle
[[nodiscard]] inline bool work_gem(GemWorkpiece& g, std::string_view steps, std::string& problem) {
    while (!steps.empty()) {
        const auto end = steps.find(';'); const std::string step(steps.substr(0, end)); steps = end == std::string_view::npos ? std::string_view{} : steps.substr(end + 1U); if (step.empty()) continue;
        const std::string name = step.substr(0, step.find(':')); std::array<float, 8> v{}; int n = 0; const char* at = step.c_str() + name.size();
        while (*at != '\0' && n < 8) { ++at; char* after = nullptr; v[static_cast<std::size_t>(n)] = std::strtof(at, &after); if (after == at || !std::isfinite(v[static_cast<std::size_t>(n)])) { n = -1; break; } ++n; at = after; }
        const auto needs = [&](int least, const char* how) { if (n >= least && *at == '\0') return true; problem = "'" + step + "' should look like " + how; return false; };
        bool done = true;
        if (name == "saw") { if (!needs(4, "saw:0,1,0:0.4 (way, distance from the middle)")) return false; if (length3({v[0], v[1], v[2]}) < 1.0e-3f) { problem = "'" + step + "' has no way"; return false; } done = g.saw({v[0], v[1], v[2]}, v[3]); }
        else if (name == "grind") { if (!needs(4, "grind:0,1,0:0.05 (side, depth)")) return false; if (length3({v[0], v[1], v[2]}) < 1.0e-3f) { problem = "'" + step + "' has no side"; return false; } done = g.grind({v[0], v[1], v[2]}, v[3]); }
        else if (name == "facet") { if (!needs(4, "facet:42:8/96:0.6 (angle, tooth / teeth, height)")) return false; done = g.facet(std::abs(v[0]), v[1], static_cast<int>(v[2]), v[3], v[0] < 0.0f); }
        else if (name == "tier") { if (!needs(6, "tier:-42:0/96:8:0.6:600x3 (angle, below 0 under the rim; first tooth / teeth, facets, height, grit x passes; :5 behind it for pairs 5 teeth to either side)")) return false; if (std::abs(v[0]) > 90.0f || v[7] < 0.0f || v[7] > v[2] || (v[7] > 0.0f && static_cast<int>(v[3]) % 2 != 0) || v[2] < 3.0f || v[2] > 360.0f || v[3] < 1.0f || v[3] > 96.0f) { problem = "'" + step + "' is nothing an arm and an index wheel can do"; return false; } done = g.tier(std::abs(v[0]), v[1], static_cast<int>(v[2]), static_cast<int>(v[3]), v[4], v[5], n > 6 ? static_cast<int>(v[6]) : 3, v[0] < 0.0f, v[7]) > 0; }
        else if (name == "dop") { if (!needs(1, "dop:0.5:30:0.4 (degrees crooked, which way, teeth turned)")) return false; if (std::abs(v[0]) > 20.0f) { problem = "'" + step + "' would not hold"; return false; } g.dop(v[0], v[1], v[2]); }
        else if (name == "cab") { if (!needs(2, "cab:1.3:0.12 or cab:1.6:0.12:1 (length to width, straight edge, 0 oval 1 pear 2 boat; :1 behind it for the middle of what is left)")) return false; done = g.cab(v[0], v[1], v[2] < 0.5f ? "oval" : v[2] < 1.5f ? "pear" : "marquise", v[3] > 0.5f); }
        else if (name == "wear") { if (!needs(1, "wear:0.03 (depth)")) return false; done = g.wear(v[0]); }
        else if (name == "sand") { if (!needs(1, "sand:600x3 (grit x passes)")) return false; g.sand(v[0], n > 1 ? static_cast<int>(v[1]) : 3); }
        else { problem = "no step is called '" + name + "'; there are saw, grind, facet, tier, dop, cab, wear and sand"; return false; }
        if (!done) { problem = "'" + step + "' misses the stone, leaves too little of it, or comes too late"; return false; }
    }
    return true;
}

} // namespace dve::geo
