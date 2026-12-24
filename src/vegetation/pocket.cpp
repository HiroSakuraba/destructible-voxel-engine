// Veins and pockets in rock faces. The rock is opened first; crystals then grow on the walls of the opening.
#include "pocket.hpp"

namespace dve::vegetation {

bool take_pocket(std::map<std::string, std::string>& settings, PocketDials& d, std::string* error) {
    if (const auto it = settings.find("quartz"); it != settings.end()) {
        struct Kind { const char* name; std::uint32_t color; float smoke, clear; };
        constexpr Kind kinds[] = {{"smoky", 0, 0.7F, 0.65F}, {"morion", 0, 1.0F, 0.6F}, {"clear", 0, 0.0F, 0.95F}, {"milky", 0, 0.0F, 0.1F}, {"amethyst", 0x9468C8, 0.0F, 0.75F}, {"citrine", 0xE2B04A, 0.0F, 0.8F}, {"rose", 0xE8B4B4, 0.0F, 0.35F}};
        const auto found = std::find_if(std::begin(kinds), std::end(kinds), [&](const Kind& k) { return it->second == k.name; });
        if (found == std::end(kinds)) { std::string known; for (const Kind& k : kinds) known += std::string(known.empty() ? "" : ", ") + k.name; set_error(error, "no quartz is called '" + it->second + "'; there are " + known); return false; }
        d.smoke = found->smoke; d.clear = found->clear; if (found->color != 0U) { d.quartz = hex(found->color); d.tinted = true; } settings.erase(it);
    }
    if (const auto it = settings.find("lining"); it != settings.end()) {
        if (it->second != "feldspar" && it->second != "quartz" && it->second != "calcite") { set_error(error, "lining is feldspar, quartz or calcite"); return false; }
        d.lining = it->second; settings.erase(it); if (d.lining != "feldspar") d.width = 0.0F;
    }
    return take_number(settings, "scattered", d.scattered, 0, 2, error) && take_number(settings, "crystal_stain", d.stain, 0, 1, error) && take_number(settings, "rind", d.rind, 0, 0.3F, error) && take_number(settings, "pocket", d.size, 0, 3, error) && take_number(settings, "pocket_x", d.x, -0.45F, 0.45F, error) && take_number(settings, "pocket_y", d.y, 0.05F, 0.9F, error) && take_number(settings, "vein_dip", d.dip, -90, 90, error) &&
           take_number(settings, "vein_width", d.width, 0, 1.5F, error) && take_number(settings, "quartz_veins", d.veins, 0, 6, error) && take_number(settings, "quartz_vein_width", d.thin, 0.002F, 0.2F, error) &&
           take_number(settings, "crystals", d.crystals, 0, 2, error) && take_number(settings, "crystal_size", d.crystalSize, 0.3F, 3, error) && take_number(settings, "feldspar", d.blocks, 0, 2, error) && take_number(settings, "smoke", d.smoke, 0, 1, error) &&
           take_number(settings, "clarity", d.clear, 0, 1, error) && take_number(settings, "crystal_damage", d.damage, 0, 1, error) && take_number(settings, "clay", d.clay, 0, 1, error) && take_color(settings, "feldspar_color", d.feldspar, error);
}

// ---- Where the rock is open ----------------------------------------------------------------------------------------
Pocket::Pocket(const PocketDials& d, float width, float height, std::uint32_t salt, const Solid& solid) : d_(d), salt_(salt + 701U), width_(width), height_(height) {
    const float a = d.dip / 57.29578F; B_ = unit3({std::sin(a), std::cos(a), 0.22F}); A_ = unit3(cross3(B_, {0, 0, 1})); C_ = cross3(A_, B_); if (C_.z < 0.0F) C_ = C_ * -1.0F;
    const float s = std::max(d.size, 0.3F); R_ = {0.56F * s, 0.33F * s, 0.46F * s}; Q_ = {d.x * width, d.y * height, 0.0F};
    // The face lies uneven: the pocket opens in its middle depth
    std::vector<float> far; for (int j = -2; j <= 2; ++j) for (int i = -2; i <= 2; ++i) { const Float3 at = Q_ + A_ * (0.16F * s * static_cast<float>(i)) + B_ * (0.10F * s * static_cast<float>(j)); float z = 4.0F; while (z > -4.0F && !solid({at.x, at.y, z})) z -= 0.02F; far.push_back(z); }
    std::sort(far.begin(), far.end()); Q_.z = far[far.size() / 2U] - 0.40F * R_.z;
}
float Pocket::hollow(Float3 p) const noexcept {
    if (d_.size <= 0.0F) return 9.0F;
    const Float3 v = p - Q_, q{dot3(v, A_) / R_.x, dot3(v, B_) / R_.y, dot3(v, C_) / R_.z}; const float k = length3(q), l = length3(v); if (k < 1.0e-4F) return -R_.y; if (k > 2.5F) return l * (1.0F - 1.0F / k);
    const Float3 w = unit3(v); const float lump = 0.42F * (clouds3(w * 1.7F, salt_ + 1U) - 0.5F) + 0.16F * (noise3(w * 5.0F, salt_ + 4U) - 0.5F); // a function of the way out only, so that every ray meets the wall once
    return l * (1.0F - (1.0F + lump) / k);
}
float Pocket::coarse(Float3 p) const noexcept {
    if (d_.width <= 0.0F) return 9.0F;
    const Float3 v = p - Q_; const float a = dot3(v, A_), c = dot3(v, C_), across = dot3(v, B_) + 0.20F * (clouds3(p * 0.8F, salt_ + 7U) - clouds3(Q_ * 0.8F, salt_ + 7U)) + 0.035F * (noise3(p * 6.0F, salt_ + 9U) - 0.5F);
    const float swell = d_.size > 0.0F ? (0.62F * R_.y + 0.5F * d_.width) * std::exp(-(a * a / (R_.x * R_.x * 1.5F) + c * c / (R_.z * R_.z * 3.0F))) : 0.0F;
    const float half = 0.5F * d_.width * (0.35F + 1.3F * clouds3(p * 1.25F, salt_ + 11U)) * soft(3.6F, 1.6F, std::abs(a) / std::max(1.0F, 4.5F * d_.width + 0.8F)) + swell;
    return std::max(std::abs(across) - half - (d_.size > 0.0F ? 0.0F : 0.0F), -0.5F);
}
float Pocket::rind(Float3 p) const noexcept { return open() && geode() ? hollow(p) - d_.rind * (2.6F * clouds3(p * 4.0F, salt_ + 21U) - 0.35F + 0.5F * (noise3(p * 19.0F, salt_ + 24U) - 0.5F)) : 9.0F; }
float Pocket::thin(Float3 p) const noexcept {
    float best = 9.0F; for (int i = 0; i < static_cast<int>(d_.veins); ++i) {
        const std::uint32_t s = salt_ + 31U + 7U * static_cast<std::uint32_t>(i); const float turn = (d_.dip + (i % 2 == 0 ? 48.0F : -62.0F) + 22.0F * (chance(s) - 0.5F)) / 57.29578F; const Float3 n = unit3({std::sin(turn), std::cos(turn), 0.5F * (chance(s + 1U) - 0.5F)});
        const Float3 on = Q_ + A_ * ((i % 2 == 0 ? 1.0F : -1.0F) * (1.0F + 0.8F * static_cast<float>(i / 2) + 0.5F * chance(s + 2U))); const float d = std::abs(dot3(p - on, n) + 0.24F * (clouds3(p * 0.7F, s + 3U) - 0.5F) + 0.016F * (noise3(p * 7.0F, s + 4U) - 0.5F));
        best = std::min(best, d - 0.5F * d_.thin * 2.4F * std::max(0.0F, noise3(p * 0.9F, s + 5U) * 1.5F - 0.28F));
    }
    return best;
}
Float3 Pocket::wall(float u, float v) const noexcept {
    const float a = kTurn * u, b = v * 0.5F * kTurn; const Float3 q{std::cos(a) * std::sin(b) * R_.x, std::sin(a) * std::sin(b) * R_.y, -std::cos(b) * R_.z}, way = unit3(A_ * q.x + B_ * q.y + C_ * q.z);
    float near = 0.0F, far = 2.0F * std::max(R_.x, R_.z); for (int i = 0; i < 22; ++i) { const float m = 0.5F * (near + far); (hollow(Q_ + way * m) < 0.0F ? near : far) = m; }
    return Q_ + way * (0.5F * (near + far));
}
float Pocket::floor() const noexcept { return Q_.y - (0.95F - 0.45F * d_.clay) * R_.y - 0.12F * d_.size; }

namespace {
struct Crowd { // what stands where, by cubes of space
    struct Taken { Float3 at; float r; }; std::map<std::array<int, 3>, std::vector<Taken>> cells; float largest{0.01F}; static constexpr float kCell = 0.04F;
    [[nodiscard]] static int cell(float x) { return floor_int(x / kCell); }
    void add(Float3 at, float r) { cells[{cell(at.x), cell(at.y), cell(at.z)}].push_back({at, r}); largest = std::max(largest, r); }
    [[nodiscard]] bool room(Float3 at, float r, float share) const {
        const float far = share * (r + largest); for (int z = cell(at.z - far); z <= cell(at.z + far); ++z) for (int y = cell(at.y - far); y <= cell(at.y + far); ++y) for (int x = cell(at.x - far); x <= cell(at.x + far); ++x) if (const auto it = cells.find({x, y, z}); it != cells.end()) for (const Taken& t : it->second) if (length3(t.at - at) < share * (t.r + r)) return false;
        return true;
    }
};
} // namespace

// ---- Crystals in the outer face ------------------------------------------------------------------------------------
void Pocket::scatter(const Solid& solid, Rolls& r) {
    if (d_.scattered <= 0.0F) return;
    const auto face = [&](float x, float y, float& z) { z = 3.0F; while (z > -3.0F && !solid({x, y, z})) z -= 0.06F; if (z <= -3.0F) return false; float a = z, b = z + 0.06F; for (int i = 0; i < 6; ++i) { const float m = 0.5F * (a + b); (solid({x, y, m}) ? a : b) = m; } z = a; return true; };
    Crowd taken; const float s = d_.crystalSize; const int groups = static_cast<int>(1.1F * d_.scattered * width_ * height_ + 0.5F), kind = d_.lining == "calcite" ? 1 : 0;
    // They sit in clusters, most of them along the seams; each cluster has a few large ones and a crowd of small ones
    for (int g = 0, tries = 0; g < groups && tries < groups * 12; ++tries) {
        const float x = r(-0.44F, 0.44F) * width_, y = r(0.06F, 0.85F) * height_; float z = 0.0F; if (!face(x, y, z)) continue; const Float3 heart{x, y, z}; if (hollow(heart) < 0.12F) continue;
        const float seam = std::min(std::abs(coarse(heart)), std::abs(thin(heart))); if (seam > 0.10F && r() > 0.35F) continue; ++g;
        const float wide = s * r(0.07F, 0.22F), turn = r() * kTurn; const int count = 10 + static_cast<int>(80.0F * r() * std::min(d_.scattered, 1.5F)); const Float3 lean{r(-0.5F, 0.5F), r(-0.6F, 0.5F), 0.0F};
        for (int i = 0; i < count; ++i) {
            const float far = wide * std::sqrt(r()), a = r() * kTurn, along = 1.9F * std::cos(a) * far, across = 0.75F * std::sin(a) * far; const float px = x + along * std::cos(turn) - across * std::sin(turn), py = y + along * std::sin(turn) + across * std::cos(turn); float pz = 0.0F, zx = 0.0F, zy = 0.0F; if (!face(px, py, pz) || !face(px + 0.03F, py, zx) || !face(px, py + 0.03F, zy)) continue;
            const Float3 n = unit3({std::clamp((pz - zx) / 0.03F, -1.2F, 1.2F), std::clamp((pz - zy) / 0.03F, -1.2F, 1.2F), 1.0F}); const float w = s * 0.009F * std::pow(4.6F, std::pow(r(), i < 5 ? 0.6F : 2.2F)), l = w * (kind == 1 ? r(2.0F, 3.0F) : r(2.4F, 4.2F)); const Float3 at{px, py, pz}; if (!taken.room(at, w, 0.68F)) continue; taken.add(at, w);
            Prism p; p.kind = kind; p.w = w; p.l = 0.5F * l; p.axis = unit3(n * r(0.15F, 1.0F) + lean + Float3{r(-1, 1), r(-1, 1), r(-0.3F, 0.3F)} * 0.65F); p.at = at + p.axis * (0.24F * l) - n * (0.15F * w); p.code = static_cast<std::uint32_t>(r() * 4.0e9F); prisms_.push_back(p); // some stand, some lie half buried
        }
    }
}

// ---- What grows on the walls ---------------------------------------------------------------------------------------
void Pocket::fill(const Solid& solid) {
    blocks_.clear(); prisms_.clear(); Rolls r{salt_ + 51U}; scatter(solid, r); if (!open()) return;
    // Places on the wall, each as likely as its share of the area
    struct Spot { Float3 at, in; }; std::vector<Spot> spots; std::vector<float> sums; constexpr int nu = 72, nv = 40; float sum = 0.0F;
    for (int j = 0; j < nv; ++j) for (int i = 0; i < nu; ++i) {
        const float u = (static_cast<float>(i) + 0.5F) / nu, v = (static_cast<float>(j) + 0.5F) / nv; const Float3 p = wall(u, v), x = wall(u + 0.5F / nu, v) - wall(u - 0.5F / nu, v), y = wall(u, v + 0.5F / nv) - wall(u, v - 0.5F / nv); Float3 n = cross3(x, y); const float area = length3(n); if (area < 1.0e-9F) continue; n = unit3(n); if (dot3(n, Q_ - p) < 0.0F) n = n * -1.0F;
        if (!solid(p - n * 0.05F)) continue; sum += area; sums.push_back(sum); spots.push_back({p, n});
    }
    if (spots.empty()) return;
    const auto spot = [&] { const auto i = std::min<std::size_t>(static_cast<std::size_t>(std::lower_bound(sums.begin(), sums.end(), r() * sum) - sums.begin()), spots.size() - 1U); return spots[i]; };
    const auto bent = [&](Float3 n, float by) { return unit3(n + Float3{r(-1, 1), r(-1, 1), r(-1, 1)} * by); };
    Crowd taken; const float s = d_.crystalSize * std::pow(d_.size / 0.9F, 0.55F); const int kind = d_.lining == "calcite" ? 1 : 0;
    // Each size fills the room that the larger ones left, until nothing more fits (or up to `most` a square metre)
    const auto quartz = [&](float most, float small, float large, float share, float bend) {
        const int count = static_cast<int>(most * sum / (s * s) * std::min(d_.crystals, 1.0F) * (d_.crystals > 1.0F ? d_.crystals : 1.0F) + 0.5F); int misses = 0;
        for (int i = 0; i < count && misses < 260;) {
            ++misses; const Spot at = spot(); const float w = s * small * std::pow(large / small, std::pow(r(), 1.5F)), l = w * (kind == 1 ? r(2.4F, 3.6F) : r(2.8F, 5.4F)); if (!taken.room(at.at, w, share)) continue;
            Prism p; p.axis = unit3(bent(at.in, bend) + C_ * r(0.0F, geode() ? 0.2F : 0.35F)); if (dot3(p.axis, at.in) < 0.45F) continue; p.w = w; p.kind = kind; p.l = 0.5F * l; p.at = at.at + p.axis * (0.30F * l); p.code = static_cast<std::uint32_t>(r() * 4.0e9F);
            const Float3 tip = p.at + p.axis * p.l; if (solid(tip) || solid(tip - p.axis * (0.35F * l))) continue; taken.add(at.at, w); prisms_.push_back(p); ++i; misses = 0;
        }
    };
    const auto feldspar = [&](float most, float small, float large, float share) {
        const int count = static_cast<int>(most * sum / (s * s) * d_.blocks + 0.5F); int misses = 0;
        for (int i = 0; i < count && misses < 200;) {
            ++misses; const Spot at = spot(); const float w = s * small * std::pow(large / small, std::pow(r(), 1.4F)); if (!taken.room(at.at, w, share)) continue;
            Block b; b.w = w; b.t = w * r(0.70F, 1.0F); b.l = w * r(1.0F, 1.5F); b.y = bent(at.in, 0.75F); b.x = unit3(cross3(b.y, bent({0.3F, 0.5F, 0.8F}, 1.0F))); b.z = cross3(b.x, b.y); b.at = at.at + at.in * (b.l * r(0.0F, 0.45F)); b.code = static_cast<std::uint32_t>(r() * 4.0e9F); taken.add(at.at, w); blocks_.push_back(b); ++i; misses = 0;
        }
    };
    if (geode()) { // tips crowd in from every side
        quartz(20.0F, 0.032F, 0.055F, 0.95F, 0.30F); quartz(260.0F, 0.017F, 0.032F, 0.72F, 0.28F); quartz(6000.0F, 0.0085F, 0.016F, 0.68F, 0.30F);
    } else { quartz(13.0F, 0.024F, 0.046F, 1.3F, 0.42F); feldspar(40.0F, 0.040F, 0.072F, 0.80F); quartz(45.0F, 0.011F, 0.024F, 0.8F, 0.45F); feldspar(420.0F, 0.018F, 0.036F, 0.66F); quartz(160.0F, 0.007F, 0.013F, 0.7F, 0.45F); feldspar(2600.0F, 0.009F, 0.017F, 0.62F); }
    const auto n = [&](float count, float dial) { return static_cast<int>(count * dial * std::min(d_.size, 2.0F) + 0.5F); };
    // Some broke off long ago: they lie under the face
    const auto ground = [&](float reach) { const float x = Q_.x + r(-0.9F, 0.9F) * d_.size; float z = 4.0F; while (z > -4.0F && !solid({x, 0.10F, z})) z -= 0.03F; return Float3{x, 0.0F, z + 0.10F + reach * r() * r()}; };
    for (int i = 0; i < (geode() ? 0 : n(16.0F, d_.blocks)); ++i) { Block b; b.fallen = true; b.w = s * r(0.012F, 0.045F); b.t = b.w * r(0.6F, 0.95F); b.l = b.w * r(0.8F, 1.3F); b.y = bent({0, 0.4F, 0}, 1.0F); b.x = unit3(cross3(b.y, {0.31F, 0.2F, 0.9F})); b.z = cross3(b.x, b.y); b.at = ground(1.1F); b.at.y = 0.35F * b.w; b.code = static_cast<std::uint32_t>(r() * 4.0e9F); blocks_.push_back(b); }
    for (int i = 0; i < n(7.0F, d_.crystals); ++i) { Prism p; p.w = s * r(0.010F, 0.026F); p.l = p.w * r(1.1F, 2.2F); p.axis = unit3({r(-1, 1), r(-0.1F, 0.25F), r(-1, 1)}); p.at = ground(1.0F); p.at.y = 0.8F * p.w + 0.01F; p.kind = kind; p.code = static_cast<std::uint32_t>(r() * 4.0e9F); prisms_.push_back(p); }
}

// ---- Maps in their own colours -------------------------------------------------------------------------------------
std::vector<PlantMaterial> Pocket::materials(std::uint32_t size) const {
    std::vector<PlantMaterial> out; const Float3 cream = d_.feldspar, pink = mix(d_.feldspar, hex(0xD8A58C), 0.55F), glass = hex(0x8B8782), rust = hex(0xA8622E);
    const auto n_of = [](float tile, float metres) { return std::max(2, static_cast<int>(std::lround(tile / metres))); };
    { // Coarse vein: hand-sized feldspar with grey quartz grown between and through it, a few black blades
        const float T = kVeinTile; const int big = n_of(T, 0.10F), mid = n_of(T, 0.045F), thumb = n_of(T, 0.03F), crumb = n_of(T, 0.008F), script = n_of(T, 0.016F);
        PlantMaterial m = paint_material(size, 0.006F, [&](float u, float v) {
            SurfaceTexel t; const std::uint32_t s = salt_ + 101U; const float f = tile_clouds(u, v, thumb, thumb, s), c = tile_clouds(u, v, crumb, crumb, s + 3U), wx = u * static_cast<float>(big) + 0.5F * (f - 0.5F) + 0.10F * (c - 0.5F), wy = v * static_cast<float>(big) + 0.5F * (tile_clouds(u, v, thumb, thumb, s + 6U) - 0.5F) + 0.10F * (c - 0.5F);
            const Cells a = tile_cells(wx, wy, big, big, s + 9U, 0.95F), b = tile_cells(u * static_cast<float>(mid) + 0.6F * (f - 0.5F), v * static_cast<float>(mid) + 0.4F * (c - 0.5F), mid, mid, s + 11U, 0.95F);
            const float turn = a.code * kTurn, x = (u * std::cos(turn) + v * std::sin(turn)), y = (v * std::cos(turn) - u * std::sin(turn)); const bool quartz = b.code < 0.24F, blade = !quartz && b.code > 0.955F;
            const float seam = soft(0.05F, 0.0F, a.second - a.first), leaf = noise3({x * 34.0F, y * 420.0F, a.code * 90.0F}, s + 13U);
            if (quartz) { const float g = noise3({u * 60.0F, v * 60.0F, 3.0F}, s + 15U); t.color = glass * (0.62F + 0.55F * g + 0.35F * (c - 0.5F)); t.roughness = 0.30F + 0.2F * c; t.height = 0.0060F * f + 0.004F * g; }
            else if (blade) { t.color = hex(0x2A2622) * (0.7F + 0.9F * leaf); t.roughness = 0.35F; t.height = 0.002F * leaf; }
            else {
                t.color = mix(cream, pink, std::clamp(1.5F * a.code - 0.3F + 0.5F * (f - 0.5F), 0.0F, 1.0F)) * (0.82F + 0.20F * tile_hash(static_cast<int>(a.code * 4096.0F), 1, 4096, 2, s + 17U) + 0.12F * (leaf - 0.5F) + 0.22F * (c - 0.5F)); t.roughness = 0.62F; t.height = 0.004F * f + 0.0012F * leaf + 0.007F * a.code * soft(0.0F, 0.10F, a.second - a.first);
                if (a.code > 0.42F && a.code < 0.74F) { // written stone: slivers of quartz, all turned alike
                    const float sx = x * T / 0.030F, sy = y * T / 0.011F, k = std::floor(sy), h = noise3({sx, k * 7.0F, a.code * 50.0F}, s + 19U), w = std::abs(sy - k - 0.5F) + 0.35F * noise3({sx * 2.0F, sy, 9.0F}, s + 21U); if (h > 0.52F && w < 0.42F) { t.color = glass * (0.75F + 0.3F * c); t.roughness = 0.35F; t.height -= 0.0012F; }
                }
            }
            t.color = t.color * (1.0F - 0.35F * seam); t.height -= 0.003F * seam; const float iron = soft(0.66F, 0.86F, tile_clouds(u, v, n_of(T, 0.25F), n_of(T, 0.25F), s + 23U) + 0.25F * seam + 0.15F * (c - 0.5F)); t.color = mix(t.color, rust * (0.7F + 0.6F * c), 0.40F * iron * (quartz ? 0.35F : 1.0F));
            (void)script; t.color = t.color * 0.5F; return t; // the points double it
        }, T, T); m.leaf = false; m.wax = 0.10F; out.push_back(std::move(m));
    }
    { // Quartz vein: milky, broken into glassy steps, rust in the cracks
        const float T = kVeinTile; const int hand = n_of(T, 0.12F), thumb = n_of(T, 0.025F), crumb = n_of(T, 0.006F), net = n_of(T, 0.035F);
        PlantMaterial m = paint_material(size, 0.005F, [&](float u, float v) {
            SurfaceTexel t; const std::uint32_t s = salt_ + 161U; const float h = tile_clouds(u, v, hand, hand, s), f = tile_clouds(u, v, thumb, thumb, s + 3U), c = tile_clouds(u, v, crumb, crumb, s + 6U); const Cells k = tile_cells(u * static_cast<float>(net) + 0.5F * (f - 0.5F), v * static_cast<float>(net) + 0.5F * (h - 0.5F), net, net, s + 9U, 0.95F); const float crack = soft(0.05F, 0.0F, k.second - k.first);
            t.color = mix(hex(0xC4C0BA), hex(0xEFECE6), std::clamp(0.5F + 1.6F * (f - 0.5F) + 0.4F * (k.code - 0.5F), 0.0F, 1.0F)) * (0.88F + 0.2F * c); t.color = mix(t.color, rust, crack * 0.6F * soft(0.45F, 0.65F, h)); t.color = t.color * (1.0F - 0.25F * crack); t.roughness = 0.32F + 0.35F * c; t.height = 0.006F * k.code + 0.004F * f + 0.001F * c - 0.003F * crack; t.color = t.color * 0.5F; return t;
        }, T, T); m.leaf = false; m.wax = 0.25F; out.push_back(std::move(m));
    }
    { // Skin of feldspar: fine wavy streaks along the crystal, pits, a little rust in them
        const float T = kSkinTile; const int lines = n_of(T, 0.0022F), hand = n_of(T, 0.05F), thumb = n_of(T, 0.012F), pit = n_of(T, 0.0045F), wide = n_of(T, 0.02F);
        PlantMaterial m = paint_material(size, 0.003F, [&](float u, float v) {
            SurfaceTexel t; const std::uint32_t s = salt_ + 201U; const float h = tile_clouds(u, v, hand, hand, s), f = tile_clouds(u, v, thumb, thumb, s + 3U), streak = tile_noise(u * static_cast<float>(lines) + 2.5F * (f - 0.5F), v * static_cast<float>(wide), lines, wide, s + 6U), dot = tile_noise(u * static_cast<float>(pit * 4), v * static_cast<float>(pit * 4), pit * 4, pit * 4, s + 8U); const Cells k = tile_cells(u * static_cast<float>(pit), v * static_cast<float>(pit), pit, pit, s + 10U, 0.95F);
            const float hole = k.code < 0.12F + 0.55F * soft(0.42F, 0.70F, h) ? soft(0.42F, 0.15F, k.first) : 0.0F; const float g = 0.90F + 0.16F * (streak - 0.5F) + 0.25F * (f - 0.5F) + 0.10F * (dot - 0.5F); t.color = Float3{g, g * 0.985F, g * 0.96F}; t.color = mix(t.color, hex(0x8A5A34), hole * 0.55F * soft(0.35F, 0.6F, f)); t.color = t.color * (1.0F - 0.35F * hole);
            const float iron = soft(0.62F, 0.80F, tile_clouds(u, v, n_of(T, 0.09F), n_of(T, 0.09F), s + 12U) + 0.2F * (f - 0.5F)); t.color = mix(t.color, hex(0xB9764A), 0.32F * iron); t.roughness = 0.58F + 0.2F * f; t.height = 0.0006F * streak + 0.0016F * f + 0.0002F * dot - 0.0016F * hole; t.color = t.color * 0.5F; return t;
        }, T, T); m.leaf = false; m.wax = 0.05F; out.push_back(std::move(m));
    }
    return out;
}
} // namespace dve::vegetation
