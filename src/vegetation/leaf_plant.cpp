// Plants put together from made leaves (leaf_blade.cpp): one leaf, a sprig, a rosette of large leaves, a patch of
// fallen ones; with galls and hairs that grow on them.
#include "leaf_blade.hpp"
#include "plant_builder.hpp"

namespace dve::vegetation {
namespace {
enum : std::uint32_t { kBlade, kStem, kGall, kHair };

// ---- Galls -------------------------------------------------------------------------------------------------------
struct GallKind {
    const char* name; float height, radius;      // height in radii of the widest place; radius as a share of the leaf
    Float3 low, high, extra;                      // colour at the foot, at the top, of spikes or rim
    int spikes; float spikeLength, hairs, ridges, bend; bool both; float light;
};
constexpr std::array<GallKind, 8> kGalls{{
    {"finger", 5.2F, 0.012F, {0.72F, 0.42F, 0.38F}, {0.33F, 0.012F, 0.040F}, {0.3F, 0.01F, 0.04F}, 0, 0, 0, 0, 0.7F, false, 0.35F},
    {"bead", 1.7F, 0.026F, {0.62F, 0.14F, 0.10F}, {0.55F, 0.012F, 0.045F}, {0.5F, 0.02F, 0.05F}, 0, 0, 0.1F, 0, 0.1F, true, 0.45F},
    {"cup", 1.5F, 0.030F, {0.36F, 0.23F, 0.25F}, {0.40F, 0.012F, 0.030F}, {0.52F, 0.010F, 0.045F}, 0, 0, 0.35F, 0, 0, false, 0.35F},
    {"moss", 2.0F, 0.055F, {0.62F, 0.30F, 0.06F}, {0.55F, 0.030F, 0.050F}, {0.62F, 0.045F, 0.075F}, 230, 2.6F, 0, 0, 0, false, 0.6F},
    {"horned", 2.1F, 0.034F, {0.80F, 0.62F, 0.42F}, {0.62F, 0.10F, 0.14F}, {0.42F, 0.020F, 0.070F}, 5, 2.3F, 0, 0, 0, false, 0.4F},
    {"spiny", 1.9F, 0.030F, {0.85F, 0.50F, 0.22F}, {0.82F, 0.36F, 0.20F}, {0.55F, 0.018F, 0.050F}, 46, 0.75F, 0, 0, 0, false, 0.45F},
    {"pouch", 3.1F, 0.034F, {0.40F, 0.42F, 0.05F}, {0.55F, 0.030F, 0.022F}, {0.5F, 0.03F, 0.02F}, 0, 0, 1.0F, 0.16F, 0.9F, false, 0.35F},
    {"cone", 2.6F, 0.030F, {0.72F, 0.36F, 0.26F}, {0.58F, 0.050F, 0.085F}, {0.45F, 0.02F, 0.05F}, 0, 0, 0.7F, 0.03F, 0.25F, true, 0.4F}}};

struct GallDials { const GallKind* kind{}; float size{1.0F}, spikes{1.0F}, hairs{1.0F}, bend{1.0F}; int both{-1}; };

void add_gall(Builder& to, const GallDials& dials, const Frame& f, float radius, Rolls roll, std::uint32_t phase, float detail, float hairWidth) {
    const GallKind& k = *dials.kind; const std::string name = k.name;
    const float height = k.height * radius * roll(0.8F, 1.2F), bend = k.bend * dials.bend * radius * roll(0.6F, 1.4F), turn = roll() * kTurn, lump = roll() * 40.0F;
    const Float3 lean{std::cos(turn), std::sin(turn), 0.0F};
    const auto wobble = [&](float u, float v, float n) { return std::sin(kTurn * u * std::round(n) + lump) * std::sin(v * n * 2.3F + lump * 1.7F); };
    std::vector<std::array<float, 4>> horns;     // direction, length
    if (name == "horned") {
        const int count = std::max(1, static_cast<int>(static_cast<float>(k.spikes) * dials.spikes * roll(0.7F, 1.2F)));
        for (int i = 0; i < count; ++i) { const float a = kTurn * (static_cast<float>(i) + roll(-0.25F, 0.25F)) / static_cast<float>(count), up = i == 0 ? 0.97F : roll(0.35F, 0.8F), s = std::sqrt(1.0F - up * up); horns.push_back({std::cos(a) * s, std::sin(a) * s, up, k.spikeLength * roll(0.6F, 1.15F) * (i == 0 ? 1.15F : 1.0F)}); }
    }
    const auto body = [&](float u, float v) {
        const float a = kTurn * u; float r = 0.0F, z = v * height;
        if (name == "finger") r = between({{0.0F, 0.75F}, {0.10F, 0.42F}, {0.55F, 0.40F}, {0.80F, 1.0F}, {0.94F, 0.72F}, {1.0F, 0.0F}}, v);
        else if (name == "pouch") r = between({{0.0F, 0.42F}, {0.18F, 0.30F}, {0.48F, 0.98F}, {0.68F, 0.92F}, {0.90F, 0.42F}, {1.0F, 0.0F}}, v);
        else if (name == "cone") r = between({{0.0F, 1.0F}, {0.12F, 0.98F}, {0.45F, 0.56F}, {0.85F, 0.27F}, {0.96F, 0.20F}, {1.0F, 0.0F}}, v);
        else if (name == "cup") {
            // Up the outside, over the rim, down the inside; the rim folds in on itself
            const float s = v < 0.55F ? v / 0.55F : (1.0F - v) / 0.45F; const bool inner = v >= 0.55F;
            r = std::pow(s, 0.55F) * (inner ? 0.90F : 1.0F); z = height * (inner ? 0.10F + 0.90F * std::pow(s, 1.8F) : std::pow(s, 1.5F));
            const float fold = std::cos(3.0F * a + lump) * s * s; r *= 1.0F + 0.42F * fold; z += 0.30F * height * s * s * std::cos(2.0F * a + 1.3F * lump);
        } else { const float w = std::numbers::pi_v<float> * v; r = std::sin(w); z = (1.0F - std::cos(w)) * 0.5F * height; }
        r *= 1.0F + k.ridges * std::cos(9.0F * a + 2.0F * v + lump) * std::sin(std::numbers::pi_v<float> * v) + 0.05F * wobble(u, v, 3.0F);
        if (name == "bead") r *= 1.0F + 0.07F * wobble(u, v, 9.0F) + 0.05F * wobble(u + 0.13F, v, 14.0F);
        Float3 p{std::cos(a) * r * radius, std::sin(a) * r * radius, z - 0.12F * radius};
        if (!horns.empty()) {
            const Float3 c{0.0F, 0.0F, height * 0.48F}, d = unit3(p - c); float push = 0.0F;
            for (const auto& h : horns) { const float away = std::acos(std::clamp(dot3(d, {h[0], h[1], h[2]}), -1.0F, 1.0F)); push = std::max(push, h[3] * (0.72F * std::exp(-away / 0.12F) + 0.28F * std::exp(-away * away / 0.10F))); }
            p = p + d * (push * radius);
        }
        return p + lean * (bend * v * v);
    };
    const int nu = std::max(6, static_cast<int>((horns.empty() ? 20.0F : 64.0F) * detail)), nv = std::max(5, static_cast<int>((horns.empty() ? 18.0F : 48.0F) * detail));
    const auto color = [&](float u, float v) {
        float t = v;
        if (name == "cup") t = v < 0.55F ? 0.0F : 1.0F;
        Float3 c = k.low * (1.0F - std::min(1.0F, 1.25F * t)) + k.high * std::min(1.0F, 1.25F * t);
        if (name == "cup") { const float rim = 1.0F - std::min(1.0F, std::abs(v - 0.55F) / 0.075F); c = c * (1.0F - rim) + k.extra * rim; }
        if (name == "spiny") { const float w = 0.5F + 0.5F * wobble(u, v, 5.0F); c = k.low * w + k.high * (1.0F - w); }
        if (!horns.empty()) { const float far = length3(body(u, v) - Float3{0.0F, 0.0F, height * 0.48F}) / radius, h = std::clamp((far - 1.05F) / 0.9F, 0.0F, 1.0F), blush = std::clamp(0.9F * v * (0.75F + 0.5F * wobble(u, v, 4.0F)), 0.0F, 1.0F); c = k.low * (1.0F - blush) + k.high * blush; c = c * (1.0F - h) + k.extra * h; }
        if (name == "pouch" || name == "cone") c = c * (0.85F + 0.3F * (0.5F + 0.5F * wobble(u, v, 11.0F)));
        return pack_color(c, k.light);
    };
    if (name != "moss") to.sheet(kGall, nu, nv, phase, [&](float u, float v) { return in(f, body(u, v)); }, color);
    if (name == "moss") {
        const int count = static_cast<int>(static_cast<float>(k.spikes) * dials.spikes * (detail < 0.5F ? 0.3F : 1.0F));
        for (int i = 0; i < count; ++i) {
            const float up = roll(-0.35F, 1.0F), a = roll() * kTurn, s = std::sqrt(1.0F - up * up);
            const Float3 d{std::cos(a) * s, std::sin(a) * s, up}, side = unit3({roll(-1, 1), roll(-1, 1), roll(-1, 1)});
            const float length = radius * k.spikeLength * roll(0.45F, 1.1F), curl = roll(-0.55F, 0.55F) * length, warm = roll();
            const Float3 from{0.0F, 0.0F, radius * 0.5F}; const Float3 tip = k.extra * warm + Float3{0.75F, 0.40F, 0.28F} * (1.0F - warm);
            const auto path = [&](float t) { return in(f, from + d * (length * t + 0.2F * radius) + side * (curl * t * t)); };
            const auto tint = [&](float, float v) { return pack_color(k.low * (1.0F - v) + tip * v, k.light); };
            const float w = std::max(radius * 0.030F, hairWidth);
            to.tube(kGall, path, w, w * 0.35F, 4, detail < 0.5F ? 3 : 7, phase, tint);
            for (int b = 0; b < 2 && detail >= 0.5F; ++b) {
                const float at = roll(0.35F, 0.85F); const Float3 o = path(at), side2 = unit3({roll(-1, 1), roll(-1, 1), roll(-1, 1)}), away = unit3(f.x * d.x + f.y * d.y + f.z * d.z + side2 * 0.9F);
                to.tube(kGall, [&](float t) { return o + away * (length * 0.28F * t) + side2 * (0.08F * length * t * t); }, w * 0.6F, w * 0.25F, 3, 3, phase, [&](float, float) { return pack_color(tip, k.light); });
            }
        }
    }
    if (name == "spiny") {
        const int count = static_cast<int>(static_cast<float>(k.spikes) * dials.spikes);
        for (int i = 0; i < count; ++i) {
            const float v = std::acos(std::clamp(1.0F - 2.0F * (static_cast<float>(i) + 0.5F) / static_cast<float>(count), -1.0F, 1.0F)) / std::numbers::pi_v<float>, u = static_cast<float>(i) * 0.61803F + roll(-0.03F, 0.03F);
            if (v < 0.15F) continue;
            const Float3 o = body(u, v), c{0, 0, height * 0.5F}, d = unit3(o - c), side = unit3({roll(-1, 1), roll(-1, 1), roll(-1, 1)}); const float length = radius * k.spikeLength * roll(0.4F, 1.2F);
            to.tube(kGall, [&](float t) { return in(f, o + d * (length * t - 0.03F * radius) + side * (0.25F * length * t * t)); }, radius * 0.085F, radius * 0.012F, 6, 5, phase, [&](float, float) { return pack_color(k.extra, k.light); });
        }
    }
    const float fur = k.hairs * dials.hairs;
    if (fur > 0.0F && detail >= 0.9F && name != "moss") {
        const int count = static_cast<int>(2200.0F * fur);
        for (int i = 0; i < count; ++i) {
            const float u = roll(), v = roll(0.03F, 0.98F), e = 0.01F; const Float3 o = body(u, v);
            const Float3 n = unit3(cross3(body(u + e, v) - body(u - e, v), body(u, std::min(v + e, 1.0F)) - body(u, std::max(v - e, 0.0F))));
            const Float3 d = unit3(n + Float3{roll(-1, 1), roll(-1, 1), roll(-1, 1)} * 0.45F);
            to.hair(kHair, in(f, o), f.x * d.x + f.y * d.y + f.z * d.z, radius * roll(0.12F, 0.34F), hairWidth, pack_color({0.80F, 0.78F, 0.74F}, 0.7F), phase, roll() * kTurn);
        }
    }
}

// ---- Blades ------------------------------------------------------------------------------------------------------
struct Bent { float fold{0.25F}, droop{0.25F}, ripple{0.04F}, twist{}, phase{}; };
struct LeafMaker {
    const LeafBlades& blades; GallDials gall; float hairs{}, hairLength{1.0F};

    void add(Builder& to, const Frame& f, float size, int tile, const Bent& bent, std::uint32_t phase, int grid, float detail, bool tinyHairs, Rolls roll) const {
        const LeafBlades::Tile& t = blades.tiles[static_cast<std::size_t>(tile)];
        const float across = size * t.span;     // metres that the tile covers
        const auto lift = [&](float x, float y) {   // in tile widths, from the place where the stalk joins
            const float far = std::sqrt(x * x + y * y);
            return bent.fold * std::abs(x) * std::exp(-std::abs(x) * 3.0F) - bent.droop * y * std::abs(y) - 0.35F * bent.droop * x * x + bent.twist * x * y +
                   bent.ripple * std::min(far * far * 5.0F, 1.0F) * std::sin(std::atan2(x, y) * 7.0F + bent.phase) * (0.7F + 0.3F * std::sin(far * 19.0F + bent.phase));
        };
        const auto place = [&](float qx, float qy) { const float x = qx - t.baseX, y = qy - t.baseY; return in(f, {x * across, y * across, lift(x, y) * across}); };
        const auto normal = [&](float qx, float qy) { const float e = 0.004F; return unit3(cross3(place(qx + e, qy) - place(qx - e, qy), place(qx, qy + e) - place(qx, qy - e))); };
        const auto covered = [&](float x0, float y0, float x1, float y1) {
            for (int y = std::max(0, static_cast<int>((1.0F - y1) * 64.0F)); y <= std::min(63, static_cast<int>((1.0F - y0) * 64.0F)); ++y) for (int x = std::max(0, static_cast<int>(x0 * 64.0F)); x <= std::min(63, static_cast<int>(x1 * 64.0F)); ++x) if (t.cover[static_cast<std::size_t>(y * 64 + x)] != 0U) return true;
            return false;
        };
        const float cell = 1.0F / static_cast<float>(kBladeTiles), u0 = static_cast<float>(tile % kBladeTiles), v0 = static_cast<float>(tile / kBladeTiles);
        // The second byte tells how large the leaf is, so that it can curl (LeafMeters in common/leaf_season.hlsli)
        const auto code = static_cast<std::uint32_t>(std::clamp(std::lround(255.0F + 22.0F * std::log2(std::max(across, 1.0e-4F))), 1L, 255L));
        const std::uint32_t color = pack_color({1, 1, 1}, 1.0F), shade = 255U | code << 8U | phase << 24U;
        Builder::Part& p = to.parts[kBlade];
        std::vector<std::uint32_t> made(static_cast<std::size_t>((grid + 1) * (grid + 1)), 0xFFFFFFFFU);
        const auto vertex = [&](int i, int j) {
            std::uint32_t& at = made[static_cast<std::size_t>(j * (grid + 1) + i)];
            if (at == 0xFFFFFFFFU) {
                const float x = static_cast<float>(i) / static_cast<float>(grid), y = static_cast<float>(j) / static_cast<float>(grid); const Float3 w = place(x, y);
                at = static_cast<std::uint32_t>(p.vertices.size()); p.vertices.push_back({w.x, w.y, w.z, pack_normal(normal(x, y)), (u0 + std::clamp(x, 0.0005F, 0.9995F)) * cell, (v0 + 1.0F - std::clamp(y, 0.0005F, 0.9995F)) * cell, color, shade});
            }
            return at;
        };
        for (int j = 0; j < grid; ++j) for (int i = 0; i < grid; ++i) {
            const float g = static_cast<float>(grid);
            if (!covered(static_cast<float>(i) / g, static_cast<float>(j) / g, static_cast<float>(i + 1) / g, static_cast<float>(j + 1) / g)) continue;
            const std::uint32_t a = vertex(i, j), b = vertex(i + 1, j), c = vertex(i + 1, j + 1), d = vertex(i, j + 1);
            p.indices.insert(p.indices.end(), {a, b, c, a, c, d});
        }
        if (gall.kind != nullptr) for (const auto& g : t.galls) {
            const float radius = gall.kind->radius * gall.size * across * g[2];
            const Float3 n = normal(g[0], g[1]), o = place(g[0], g[1]);
            const bool both = gall.both >= 0 ? gall.both > 0 : gall.kind->both, below = both && (std::string(gall.kind->name) == "bead" ? g[3] < 0.3F : true);
            Rolls own{roll.code + static_cast<std::uint32_t>(g[3] * 65535.0F)};
            const auto spot = [&](Float3 up) { Frame s; s.at = o; s.z = up; s.x = unit3(cross3(f.y, up)); s.y = cross3(up, s.x); return s; };
            if (!(below && std::string(gall.kind->name) == "bead")) add_gall(to, gall, spot(n), radius, own, phase, detail, 0.000045F);
            if (below) add_gall(to, gall, spot(n * -1.0F), radius * 0.8F, Rolls{own.code * 3U + 1U}, phase, detail, 0.000045F);
        }
        if (tinyHairs && hairs > 0.0F) {
            // Soft hairs stand on the veins of the lower side, on the edge, and thinly on the upper side
            const int count = static_cast<int>(std::min(26000.0F, 9000.0F * hairs * std::max(1.0F, across / 0.06F)));
            const float meters = 0.0009F * hairLength * std::clamp(std::sqrt(across / 0.08F), 0.6F, 2.2F);
            for (int i = 0; i < count; ++i) {
                const float x = roll(), y = roll();
                const PlantTexel s = blades.material.plain.at((u0 + x) * cell, (v0 + 1.0F - y) * cell);
                if (s.alpha < 0.5F) continue;
                const float side = roll() < 0.62F ? -1.0F : 1.0F;
                if (s.light > 0.75F && roll() < 0.35F) continue;
                const Float3 n = normal(x, y) * side, d = unit3(n + unit3({roll(-1, 1), roll(-1, 1), roll(-1, 1)}) * 0.75F);
                to.hair(kHair, place(x, y), d, meters * roll(0.4F, 1.2F), 0.000030F * std::clamp(across / 0.08F, 0.8F, 2.5F), pack_color({0.78F, 0.80F, 0.72F}, 0.75F), phase, roll() * kTurn);
            }
        }
    }
};

} // namespace

bool is_leaf_plant(const std::string& s) noexcept { return s.starts_with("leaf:") || s.starts_with("sprig:") || s.starts_with("litter:") || s.starts_with("aroid:"); }

bool grow_leaf_plant(const PlantSpec& spec, std::map<std::string, std::string>& settings, PlantAsset& out, std::string* error) {
    const bool film = spec.quality == PlantQuality::Film;
    const std::string form = spec.species.substr(0U, spec.species.find(':')), name = spec.species.substr(form.size() + 1U);
    LeafDials dials; GallDials gall;
    float density = 9.0F, spacing = 1.0F, clusters = 0.5F, share = 0.75F, both = -1.0F, hairs = -1.0F, hairLength = 1.0F, meters = 0.0F, leaves = -1.0F, spread = 1.2F, tilt = 1.0F, shown = -1.0F, map = film ? 2048.0F : 1024.0F;
    if (!take_number(settings, "veins", dials.veins, 0, 3, error) || !take_number(settings, "vein_net", dials.net, 0.2F, 3, error) || !take_number(settings, "relief", dials.relief, 0, 4, error) || !take_number(settings, "mottle", dials.mottle, 0, 3, error) ||
        !take_number(settings, "hairs", hairs, 0, 4, error) || !take_number(settings, "hair_length", hairLength, 0.1F, 6, error) || !take_number(settings, "leaf_size", meters, 0.005F, 3, error) || !take_number(settings, "leaves", leaves, 1, 3000, error) ||
        !take_number(settings, "patch", spread, 0.2F, 6, error) || !take_number(settings, "tilt", tilt, 0, 4, error) || !take_number(settings, "variant", shown, 0, 3, error) ||
        !take_number(settings, "gall_density", density, 0, 200, error) || !take_number(settings, "gall_spacing", spacing, 0, 10, error) || !take_number(settings, "gall_clusters", clusters, 0, 1, error) || !take_number(settings, "gall_share", share, 0, 1, error) ||
        !take_number(settings, "gall_size", gall.size, 0.1F, 6, error) || !take_number(settings, "gall_spikes", gall.spikes, 0, 4, error) || !take_number(settings, "gall_hairs", gall.hairs, 0, 6, error) || !take_number(settings, "gall_bend", gall.bend, -4, 4, error) || !take_number(settings, "gall_both", both, 0, 1, error)) return false;
    if (!take_number(settings, "map", map, 256, 4096, error)) return false;
    map = static_cast<float>(std::bit_floor(static_cast<std::uint32_t>(map)));
    gall.both = both < 0.0F ? -1 : both > 0.5F ? 1 : 0;
    if (const auto it = settings.find("gall"); it != settings.end()) {
        for (const GallKind& k : kGalls) if (it->second == k.name) gall.kind = &k;
        if (gall.kind == nullptr && it->second != "none") {
            std::string known; for (const GallKind& k : kGalls) known += std::string(known.empty() ? "" : ", ") + k.name;
            set_error(error, "no gall is called '" + it->second + "'; there are " + known); return false;
        }
        settings.erase(it);
    }
    if (gall.kind != nullptr) {
        dials.galls = static_cast<int>(density); dials.galledTiles = static_cast<int>(std::ceil(share * kBladeTiles * kBladeTiles)); dials.gallClusters = clusters;
        dials.gallRadius = gall.kind->radius * gall.size; dials.gallSpacing = 2.3F * spacing * dials.gallRadius;
    }
    LeafBlades blades;
    if (!make_leaf_blades(name, dials, spec.seed, static_cast<std::uint32_t>(map), blades, error)) return false;
    if (meters <= 0.0F) meters = blades.meters;
    if (hairs < 0.0F) hairs = name == "elm" ? 0.8F : name == "willow" ? 0.35F : 0.0F;

    PlantMaterial stem; stem.leaf = true; stem.roughness = 0.45F; stem.wax = 0.4F; stem.ages = false;
    PlantMaterial body = stem; body.roughness = 0.38F; body.wax = 0.45F; body.fuzz = gall.kind != nullptr ? std::min(1.0F, 0.6F * gall.kind->hairs * gall.hairs) : 0.0F;
    PlantMaterial hair = stem; hair.roughness = 0.35F; hair.wax = 0.1F;
    blades.material.wax = blades.wax * (1.0F - 0.5F * std::min(hairs, 1.0F)); blades.material.fuzz = std::min(1.0F, 0.5F * hairs);
    out.materials = {blades.material, stem, body, hair};
    out.autumn.yellow = blades.autumn[0]; out.autumn.orange = blades.autumn[1]; out.autumn.red = blades.autumn[2]; out.autumn.purple = blades.autumn[3]; out.autumn.brown = blades.autumn[4];
    out.autumn.tiles = static_cast<float>(kBladeTiles); out.autumn.sized = true;

    const LeafMaker maker{blades, gall, hairs, hairLength};
    const std::array<int, 4> grids = film ? std::array<int, 4>{form == "litter" ? 20 : 48, 16, 7, 3} : std::array<int, 4>{form == "litter" ? 9 : 18, 7, 3, 1};
    const std::array<float, 4> details{film ? 1.5F : 0.9F, 0.55F, 0.32F, 0.32F};
    const Float3 green{blades.color.x * 2.1F + 0.03F, blades.color.y * 1.5F + 0.03F, blades.color.z * 1.4F + 0.01F};
    const bool rosy = blades.autumn[2] > 0.7F;
    const auto stalk = [&](float, float v) { const Float3 c = rosy ? Float3{0.34F, 0.05F, 0.045F} * (1.0F - 0.4F * v) + green * (0.4F * v) : green; return pack_color(c, 0.35F); };
    for (std::size_t l = 0; l < 4U; ++l) {
        Builder b{4U}; Rolls roll{spec.seed * 7717U + 3U};
        const int sides = l == 0U ? (film ? 16 : 8) : l == 1U ? 6 : 3, steps = l == 0U ? 14 : l == 1U ? 7 : 4;
        const bool fine = l == 0U && film;
        const auto pick = [&] { return shown >= 0.0F ? static_cast<int>(shown) : static_cast<int>(roll() * 3.999F); };
        const auto leaf = [&](const Frame& f, float size, const Bent& bent, int tile, bool tiny) { const auto phase = static_cast<std::uint32_t>(roll() * 255.9F); maker.add(b, f, size, tile, bent, phase, grids[l], details[l], tiny, Rolls{static_cast<std::uint32_t>(roll() * 1.0e6F)}); };
        if (form == "leaf") {
            const float foot = blades.petiole * meters;
            const auto path = [&](float t) { return Float3{0.10F * foot * std::sin(t * 2.2F), foot * t, 0.10F * foot * t * t - 0.05F * foot * t}; };
            b.tube(kStem, path, 0.020F * meters, 0.011F * meters, sides, steps, 9U, stalk);
            leaf(facing(path(1.0F), {0.05F, 1.0F, 0.06F}, {0.0F, 0.0F, 1.0F}), meters, {0.20F, 0.12F, 0.025F, 0.05F, roll() * kTurn}, pick(), fine);
        } else if (form == "aroid") {
            const int count = leaves > 0.0F ? static_cast<int>(leaves) : 8;
            for (int i = 0; i < count; ++i) {
                const float a = static_cast<float>(i) * 2.39996F + roll(-0.2F, 0.2F), age = static_cast<float>(i) / static_cast<float>(std::max(count - 1, 1)), size = meters * roll(0.75F, 1.1F) * (1.0F - 0.35F * age);
                const Float3 away{std::cos(a), 0.0F, std::sin(a)}; const float foot = blades.petiole * meters * roll(0.8F, 1.15F) * (0.75F + 0.35F * age), lean = std::lerp(0.75F, 0.18F, age);
                const auto path = [&](float t) { return away * (0.02F * meters + foot * lean * t * t) + Float3{0.0F, foot * (t - 0.18F * lean * t * t * t), 0.0F}; };
                b.tube(kStem, path, 0.034F * meters, 0.014F * meters, sides, steps, static_cast<std::uint32_t>(i) * 23U & 255U, stalk);
                const float drop = roll(0.55F, 1.1F);
                leaf(facing(path(1.0F), away + Float3{0.0F, -drop, 0.0F}, Float3{0.0F, 1.0F, 0.0F} + away * 0.4F), size, {roll(0.15F, 0.35F), roll(0.15F, 0.35F), roll(0.015F, 0.035F), roll(-0.12F, 0.12F), roll() * kTurn}, pick(), fine && i < 5);
            }
        } else if (form == "sprig") {
            const int count = leaves > 0.0F ? static_cast<int>(leaves) : 9; const float tall = meters * 0.62F * static_cast<float>(count) + meters * 0.5F;
            const auto path = [&](float t) { return Float3{0.16F * tall * t * t, tall * t * (1.0F - 0.12F * t), 0.05F * tall * std::sin(5.0F * t)}; };
            b.tube(kStem, path, 0.030F * meters, 0.010F * meters, sides, steps * 2, 3U, stalk);
            for (int i = 0; i < count; ++i) {
                const float t = 0.12F + 0.88F * static_cast<float>(i + 1) / static_cast<float>(count), a = static_cast<float>(i) * 2.39996F, size = meters * (1.05F - 0.45F * t) * roll(0.9F, 1.1F);
                const Float3 o = path(t), away = unit3({std::cos(a), i + 1 == count ? 2.0F : 0.55F, std::sin(a)}); const Float3 end = o + away * (size * std::max(blades.petiole, 0.08F));
                b.tube(kStem, [&](float s) { return o + (end - o) * s; }, 0.014F * meters, 0.010F * meters, std::max(3, sides / 2), 3, 5U, stalk);
                leaf(facing(end, away + Float3{0.0F, -0.25F, 0.0F}, {0.0F, 1.0F, 0.0F}), size, {roll(0.2F, 0.5F), roll(0.0F, 0.35F), roll(0.01F, 0.03F), roll(-0.15F, 0.15F), roll() * kTurn}, pick(), fine);
            }
        } else {
            const int count = leaves > 0.0F ? static_cast<int>(leaves) : static_cast<int>(std::clamp(2.6F * spread * spread / (meters * meters), 20.0F, 900.0F));
            for (int i = 0; i < count; ++i) {
                const float x = roll(-0.5F, 0.5F) * spread, z = roll(-0.5F, 0.5F) * spread, a = roll() * kTurn, size = meters * roll(0.65F, 1.15F), up = roll() < 0.72F ? 1.0F : -1.0F;
                const Float3 away{std::cos(a), roll(-0.10F, 0.16F) * tilt, std::sin(a)}; const Float3 lean{roll(-0.28F, 0.28F) * tilt, up, roll(-0.28F, 0.28F) * tilt};
                const float y = 0.006F + 0.55F * meters * (0.12F * static_cast<float>(i) / static_cast<float>(count) + 0.10F * roll() * tilt);
                const Frame f = facing({x, y, z}, away, lean);
                const float foot = size * blades.petiole * 0.8F, swing = roll(-0.35F, 0.35F);
                b.tube(kStem, [&](float t) { return in(f, {swing * foot * t * t, -foot * t, 0.10F * foot * t}); }, 0.009F * size, 0.012F * size, std::max(3, sides / 2), std::max(3, steps / 2), static_cast<std::uint32_t>(i) & 255U, stalk);
                leaf(f, size, {roll(0.05F, 0.30F), roll(-0.15F, 0.30F), roll(0.01F, 0.035F), roll(-0.2F, 0.2F), roll() * kTurn}, pick(), false);
            }
            out.autumn.still = true;
        }
        out.levels.push_back(b.take());
    }
    return true;
}

} // namespace dve::vegetation
