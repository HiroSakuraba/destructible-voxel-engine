#pragma once
// A stone on the workbench: what the machines of a gem cutter do to it, and where the colour lies inside opal.
//
//   table saw        saw()      takes everything beyond a plane off, and the width of the blade with it
//   lap and mast     facet()    a flat face at an angle (0 to 90 degrees) and a tooth of the index wheel (32, 64, 72, 96)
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
    explicit GemWorkpiece(CrystalForm rough) : form_(std::move(rough)) {}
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

    // Cabochon: a flat back, an oval, pear or marquise (boat) outline as large as the stone allows (`ratio` long to wide), straight for `edge` above the back, then a dome.
    // False when what is left is too thin.
    bool cab(float ratio, float edge, std::string_view outline = "oval") {
        if (dome_.x > 0.0f) return false;
        const float top = reach({0, 1, 0}); float back = -reach({0, -1, 0}), line = back + std::max(edge, 0.01f); if (top - line < 0.05f) return false;
        ratio = std::clamp(ratio, 1.0f, 3.0f); float wide = 0.0f, high = 0.0f;
        for (int lift = 0; lift < 12; ++lift) { // a stone too tall for its width loses from the back, never from the face
        wide = 1.0e9f;
        for (const auto& f : form_) { const float across = std::hypot(f.n.x * ratio, f.n.z); if (across > 0.05f) for (const float y : {back, line}) wide = std::min(wide, (f.d - f.n.y * y) / across); }
        // The dome has to lie inside every face that leans over it. Where they leave little room the outline becomes smaller instead of the dome flat
        for (int tries = 0; tries < 40; ++tries) {
            high = top - line;
            for (const auto& f : form_) if (f.n.y > 0.05f) { const float room = f.d - f.n.y * line, side = 1.08f * wide * std::hypot(f.n.x * ratio, f.n.z), left = room * room - side * side; high = std::min(high, room <= 0.0f || left <= 0.0f ? 0.0f : std::sqrt(left) / f.n.y); }
            if (high > 0.45f * wide || high > 0.9f * (top - line)) break;
            wide *= 0.96f;
        }
        if (high <= kTallest * wide * 1.02f) break;
        const float up = 0.7f * (high - kTallest * wide); back += up; line += up;
        }
        if (wide < 0.08f || high < 0.05f) return false;
        auto made = gem_detail::domed_outline(outline, ratio, wide * 0.99f, line - back, high); origin_ = origin_ + Vec3{0, line, 0}; form_ = std::move(made.form); dome_ = made.dome; return true;
    }
    // The dome on the wheel: `depth` off its top, less towards the edge
    bool wear(float depth) { if (dome_.x <= 0.0f || depth <= 0.0f || dome_.y - depth < 0.05f) return false; dome_.y -= depth; form_[1].d = dome_.y * 1.001f; return true; }

    // Grit on the wheel, from 60 to 100000 grains an inch; `passes` over the whole stone. Coarse wheels scratch, fine ones only reach shallow scratches
    void sand(float grit, int passes = 3) noexcept {
        const float own = scratch_of(grit); scratch_ = std::max(own, scratch_ - static_cast<float>(std::max(passes, 0)) * own); if (dome_.x <= 0.0f) return;
        const float off = 2.0e-5f * own * static_cast<float>(std::max(passes, 0)); if (dome_.y - off > 0.05f) { dome_.y -= off; form_[1].d = dome_.y * 1.001f; }
    }
    [[nodiscard]] float scratch() const noexcept { return scratch_; }  // micrometres
    [[nodiscard]] float polish() const noexcept { return 1.0f - std::clamp(std::log(scratch_ / 0.4f) / std::log(kSawn / 0.4f), 0.0f, 1.0f); } // 0 as sawn, 1 a mirror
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
    bool face(Vec3 n, float d) {
        if (dome_.x > 0.0f) return false; // a dome is worn or sanded, not sawn
        float high = -1.0e9f, low = 1.0e9f; for_each_corner([&](Vec3 p) { high = std::max(high, dot3(p, n)); low = std::min(low, dot3(p, n)); });
        if (d >= high - 1.0e-5f || d <= low + 0.02f) return false;
        std::erase_if(form_, [&](const auto& f) { return dot3(f.n, n) > 0.99999f; }); // the same face, deeper
        std::erase_if(cuts_, [&](const auto& f) { return dot3(f.n, n) > 0.99999f; });
        form_.push_back({n, d}); cuts_.push_back({n, d});
        tidy(); scratch_ = kSawn; return true;
    }
    // Corners: where three faces meet inside all others
    template <class Visit> void for_each_corner(Visit visit) const {
        if (dome_.x > 0.0f) { for (std::size_t i = 2; i < form_.size(); ++i) for (const float y : {-form_[0].d, dome_.y}) visit(Vec3{form_[i].n.x * form_[i].d, y, form_[i].n.z * form_[i].d}); return; } // upright sides
        const std::size_t n = form_.size();
        for (std::size_t a = 0; a < n; ++a) for (std::size_t b = a + 1; b < n; ++b) {
            const Vec3 ab = cross3(form_[a].n, form_[b].n); if (dot3(ab, ab) < 1.0e-9f) continue;
            for (std::size_t c = b + 1; c < n; ++c) {
                const float det = dot3(ab, form_[c].n); if (std::abs(det) < 1.0e-6f) continue;
                const Vec3 p = (cross3(form_[b].n, form_[c].n) * form_[a].d + cross3(form_[c].n, form_[a].n) * form_[b].d + ab * form_[c].d) * (1.0f / det);
                bool in = true; for (std::size_t k = 0; k < n && in; ++k) in = k == a || k == b || k == c || dot3(form_[k].n, p) <= form_[k].d + 1.0e-4f;
                if (in) visit(p);
            }
        }
    }
    // Faces that have been ground away take time in the light: forget them
    void tidy() {
        std::vector<float> far(form_.size(), -1.0e9f); for_each_corner([&](Vec3 p) { for (std::size_t k = 0; k < form_.size(); ++k) far[k] = std::max(far[k], dot3(form_[k].n, p) - form_[k].d); });
        std::size_t k = 0; std::erase_if(form_, [&](const auto&) { return far[k++] < -1.0e-3f; });
    }
    CrystalForm form_, cuts_{}; Vec3 dome_{}, origin_{}; float scratch_{kSawn};
};

// "saw:0,1,0:0.4;grind:0,1,0:0.05;cab:1.3:0.12;wear:0.03;sand:600x3;facet:42:8/96:0.6": the steps in this order. `facet` below the rim: a negative angle
[[nodiscard]] inline bool work_gem(GemWorkpiece& g, std::string_view steps, std::string& problem) {
    while (!steps.empty()) {
        const auto end = steps.find(';'); const std::string step(steps.substr(0, end)); steps = end == std::string_view::npos ? std::string_view{} : steps.substr(end + 1U); if (step.empty()) continue;
        const std::string name = step.substr(0, step.find(':')); std::array<float, 4> v{}; int n = 0; const char* at = step.c_str() + name.size();
        while (*at != '\0' && n < 4) { ++at; char* after = nullptr; v[static_cast<std::size_t>(n)] = std::strtof(at, &after); if (after == at || !std::isfinite(v[static_cast<std::size_t>(n)])) { n = -1; break; } ++n; at = after; }
        const auto needs = [&](int least, const char* how) { if (n >= least && *at == '\0') return true; problem = "'" + step + "' should look like " + how; return false; };
        bool done = true;
        if (name == "saw") { if (!needs(4, "saw:0,1,0:0.4 (way, distance from the middle)")) return false; if (length3({v[0], v[1], v[2]}) < 1.0e-3f) { problem = "'" + step + "' has no way"; return false; } done = g.saw({v[0], v[1], v[2]}, v[3]); }
        else if (name == "grind") { if (!needs(4, "grind:0,1,0:0.05 (side, depth)")) return false; if (length3({v[0], v[1], v[2]}) < 1.0e-3f) { problem = "'" + step + "' has no side"; return false; } done = g.grind({v[0], v[1], v[2]}, v[3]); }
        else if (name == "facet") { if (!needs(4, "facet:42:8/96:0.6 (angle, tooth / teeth, height)")) return false; done = g.facet(std::abs(v[0]), v[1], static_cast<int>(v[2]), v[3], v[0] < 0.0f); }
        else if (name == "cab") { if (!needs(2, "cab:1.3:0.12 or cab:1.6:0.12:1 (length to width, straight edge, 0 oval 1 pear 2 boat)")) return false; done = g.cab(v[0], v[1], v[2] < 0.5f ? "oval" : v[2] < 1.5f ? "pear" : "marquise"); }
        else if (name == "wear") { if (!needs(1, "wear:0.03 (depth)")) return false; done = g.wear(v[0]); }
        else if (name == "sand") { if (!needs(1, "sand:600x3 (grit x passes)")) return false; g.sand(v[0], n > 1 ? static_cast<int>(v[1]) : 3); }
        else { problem = "no step is called '" + name + "'; there are saw, grind, facet, cab, wear and sand"; return false; }
        if (!done) { problem = "'" + step + "' misses the stone, leaves too little of it, or comes too late"; return false; }
    }
    return true;
}

} // namespace dve::geo
