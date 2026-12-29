#include "opal_heart.hpp"

#include "crystal.hpp"
#include "dve/geology/mineral_specimens.hpp"

namespace dve::vegetation {
bool OpalHeart::take(std::map<std::string, std::string>& settings, std::string* error) {
    if (const auto it = settings.find("heart"); it != settings.end()) { if (it->second != "opal" && it->second != "wood") { set_error(error, "heart is wood or opal"); return false; } on = it->second == "opal"; settings.erase(it); }
    if (!on) return true;
    if (!take_number(settings, "open", open, 0, 1, error) || !take_number(settings, "open_width", wide, 0.05F, 1.2F, error) || !take_number(settings, "open_side", side, -1, 1, error) || !take_number(settings, "splits", splits, 0, 12, error) || !take_number(settings, "lips", lips, 0, 3, error)) return false;
    for (auto it = settings.begin(); it != settings.end();) if (it->first.starts_with("opal_")) { stone.insert_or_assign(it->first.substr(5), it->second); it = settings.erase(it); } else ++it;
    return true;
}

void OpalHeart::split(const Trunk& t, std::uint32_t seed) {
    gaps_.clear(); if (!on) return; Rolls r{seed * 7919U + 5U}; const float R = t.usual;
    if (open > 0.0F) gaps_.push_back({side, 0.10F * R, std::max(0.4F * R, open * t.reach), wide * R, 0.30F, seed * 31U + 1U});
    for (int i = 0; i < static_cast<int>(splits + 0.5F); ++i) { // cracks that run beside it and past it, and one or two at the back
        const float along = r(0.16F, 0.42F) * t.reach, low = r(0.12F, 0.95F) * std::max(0.1F, t.reach - along), off = (i % 2 == 0 ? 1.0F : -1.0F) * r(0.15F, 0.30F) + (i > 3 ? 0.35F : 0.0F);
        gaps_.push_back({side + off, low, low + along, r(0.07F, 0.16F) * R, 0.16F, seed * 31U + 17U * static_cast<std::uint32_t>(i) + 2U});
    }
}

float OpalHeart::gap(float u, float y, float radius) const noexcept {
    float best = -1.0e9F;
    for (const Gap& g : gaps_) {
        const float t = (y - g.low) / (g.high - g.low); if (t < -0.25F || t > 1.25F) continue;
        const float c = std::clamp(t, 0.0F, 1.0F), shape = std::pow(std::sin(0.5F * kTurn * std::pow(c, 0.75F)), 0.8F), wave = noise3({y * 1.7F / radius, 1.5F, 0.0F}, g.salt) - 0.5F;
        float off = u - g.middle; off -= std::round(off); const float left = off < 0.0F ? 1.0F : 0.0F;
        const float torn = 0.10F * radius * (noise3({y * 5.0F / radius, 9.0F * left, 2.0F}, g.salt + 3U) - 0.5F) + 0.045F * radius * (noise3({y * 17.0F / radius, 9.0F * left, 5.0F}, g.salt + 4U) - 0.5F);
        const float half = g.half * shape * (0.75F + 0.5F * noise3({y * 1.1F / radius, 4.0F, 7.0F * left}, g.salt + 5U)), across = std::abs(off * kTurn * radius - g.wander * radius * wave), past = (t < 0.0F ? t : t > 1.0F ? 1.0F - t : 0.0F) * (g.high - g.low);
        best = std::max(best, half + torn * std::min(1.0F, 2.5F * shape) - across + 0.6F * past);
    }
    return best;
}

bool OpalHeart::fill(PlantAsset& tree, const Trunk& t, bool film, std::uint32_t seed, std::string* error) const {
    if (!on) return true;
    // The opal comes from the gem maker, with all its dials
    std::string name = "black-opal"; auto dials = stone; if (const auto it = dials.find("kind"); it != dials.end()) { name = it->second; dials.erase(it); }
    dials.try_emplace("pattern", "flame"); dials.try_emplace("patch", "0.55"); dials.try_emplace("effect", "2.2"); dials.try_emplace("dead", "0.1"); PlantAsset sample;
    if (!grow_gem(name, dials, seed, 0.0F, film, sample, error)) return false;
    if (!sample.crystals || sample.crystals->scene->materials.empty() || sample.crystals->scene->materials.front().effect != geo::GemEffect::Opal) { set_error(error, "opal_kind is one of the opals: black-opal, white-opal, crystal-opal, fire-opal, boulder-opal"); return false; }
    for (const auto& [key, value] : stone) if (dials.contains(key)) { set_error(error, "the opal inside has no setting called '" + key + "'"); return false; }
    auto scene = std::make_shared<geo::SpecimenScene>(); scene->name = "opal heart"; scene->materials.push_back(sample.crystals->scene->materials.front()); scene->materials.front().seam.natural = -1; // its surface is the mesh, not the block round it

    // The core, ring over ring, in lengths of the trunk's radius. A broken face of opal is shell-shaped: smooth hollows that meet in soft ridges
    const float R = t.usual, low = -0.15F * R, top = t.reach; const int around = film ? 384 : 224, up = std::max(8, static_cast<int>((top - low) / (R * (film ? 0.016F : 0.030F)))); const std::uint32_t salt = seed * 977U + 21U;
    const auto n = static_cast<std::size_t>(around); std::vector<float> far(n * static_cast<std::size_t>(up + 1));
    const auto cell = [&](int i, int j) -> float& { return far[static_cast<std::size_t>(j) * n + static_cast<std::size_t>((i % around + around) % around)]; };
    const auto height = [&](int j) { return low + (top - low) * static_cast<float>(j) / static_cast<float>(up); };
    for (int j = 0; j <= up; ++j) for (int i = 0; i < around; ++i) cell(i, j) = t.skin(static_cast<float>(i) / static_cast<float>(around), std::max(height(j), 0.02F));
    for (int pass = 0; pass < 4; ++pass) { const auto old = far; const auto was = [&](int i, int j) { return old[static_cast<std::size_t>(std::clamp(j, 0, up)) * n + static_cast<std::size_t>((i % around + around) % around)]; }; for (int j = 0; j <= up; ++j) for (int i = 0; i < around; ++i) cell(i, j) = std::min(was(i, j), 0.2F * (was(i, j) + was(i - 1, j) + was(i + 1, j) + was(i, j - 1) + was(i, j + 1))); }
    for (int j = 0; j <= up; ++j) for (int i = 0; i < around; ++i) {
        const float a = kTurn * static_cast<float>(i) / static_cast<float>(around), y = height(j) / R; const Float3 p{std::cos(a), y, std::sin(a)};
        const auto shell = [&](float size, std::uint32_t s) { const float w = noise3(p * size, s) - 0.5F; return std::abs(w) * 2.0F; }; const float grain = noise3({p.x * 5.5F, y * 0.9F, p.z * 5.5F}, salt + 5U) - 0.5F;
        cell(i, j) = (kCore * cell(i, j) / R - 0.075F * shell(1.9F, salt) - 0.028F * shell(4.7F, salt + 2U) + 0.045F * grain) * std::sqrt(std::max(0.0F, 1.0F - std::pow(static_cast<float>(j) / static_cast<float>(up), 14.0F))); // closed at the top
    }
    auto skin = std::make_shared<geo::CrystalSkin>(); geo::PolygonMesh& mesh = skin->mesh; const auto middle = [&](float y) { const Float3 m = t.middle(std::max(y, 0.0F)); return Float3{m.x / R, y / R, m.z / R}; };
    float wide_ = 0.0F; for (int j = 0; j <= up; ++j) for (int i = 0; i < around; ++i) { const float a = kTurn * static_cast<float>(i) / static_cast<float>(around), f = cell(i, j); const Float3 m = middle(height(j)); const geo::Vec3 q{m.x + f * std::cos(a), m.y, m.z + f * std::sin(a)}; mesh.positions.push_back(q); wide_ = std::max(wide_, std::sqrt(q.x * q.x + q.z * q.z)); geo::SurfaceLook l{}; l.roughness = 0.5F; mesh.looks.push_back(l); }
    mesh.normals.assign(mesh.positions.size(), {}); const auto at = [&](int i, int j) { return static_cast<std::uint32_t>(j * around + i % around); };
    const auto put = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) { const geo::Vec3 k = geo::cross3(mesh.positions[b] - mesh.positions[a], mesh.positions[c] - mesh.positions[a]); mesh.triangles.insert(mesh.triangles.end(), {a, b, c}); for (const auto i : {a, b, c}) mesh.normals[i] = mesh.normals[i] + k; };
    const auto open_near = [&](int i, int j) { const float y = height(j), r = t.radius(std::max(y, 0.0F)); return gap(static_cast<float>(i) / static_cast<float>(around), y, r) > -0.35F * R; }; // the rest is never seen
    for (int j = 0; j < up; ++j) for (int i = 0; i < around; ++i) if (open_near(i, j) || open_near(i + 1, j + 1)) { put(at(i, j), at(i, j + 1), at(i + 1, j)); put(at(i + 1, j), at(i, j + 1), at(i + 1, j + 1)); }
    if (mesh.triangles.empty()) { set_error(error, "heart=opal needs an opening in the trunk: raise open or splits"); return false; }
    for (auto& k : mesh.normals) { const float l = geo::length3(k); k = l > 1.0e-9F ? k * (1.0F / l) : geo::Vec3{0, 1, 0}; }
    const auto field = std::make_shared<const std::vector<float>>(std::move(far)); const auto way = std::make_shared<std::vector<Float3>>(); for (int j = 0; j <= up; ++j) way->push_back(middle(height(j)));
    skin->distance = [field, way, around, up, low_ = low / R, step = (top - low) / R / static_cast<float>(up)](geo::Vec3 q) {
        const float v = std::clamp((q.y - low_) / step, 0.0F, static_cast<float>(up) - 0.001F); const int j = static_cast<int>(v); const float f = v - static_cast<float>(j); const Float3 m = mix((*way)[static_cast<std::size_t>(j)], (*way)[static_cast<std::size_t>(j) + 1U], f); const float x = q.x - m.x, z = q.z - m.z; float a = std::atan2(z, x) / kTurn; a = (a - std::floor(a)) * static_cast<float>(around); const int i = static_cast<int>(a); const float g = a - static_cast<float>(i);
        const auto r = [&](int k, int l) { return (*field)[static_cast<std::size_t>(l) * static_cast<std::size_t>(around) + static_cast<std::size_t>(k % around)]; }; const float here = std::lerp(std::lerp(r(i, j), r(i + 1, j), g), std::lerp(r(i, j + 1), r(i + 1, j + 1), g), f);
        return 0.8F * (std::sqrt(x * x + z * z) - here); };
    // The block that light is followed through: a prism of 16 sides that just holds the core
    geo::CrystalForm form; for (int i = 0; i < 16; ++i) { const float a = kTurn * static_cast<float>(i) / 16.0F; const geo::Vec3 k{std::cos(a), 0, std::sin(a)}; float d = 0.0F; for (const geo::Vec3 p : mesh.positions) d = std::max(d, geo::dot3(k, p)); form.push_back({k, d + 0.03F}); } // with room for cubes, which stand out of the surface
    form.push_back({{0, 1, 0}, top / R}); form.push_back({{0, -1, 0}, -low / R});
    auto& c = geo::add_crystal(*scene, std::move(form), {0, 0, 0}, geo::CrystalFrame{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 1.0F, 0.5F * (top - low) / R, 0U); c.skin = std::move(skin); c.id = geo::pcg_u32(seed * 7919U + 3U);
    auto to = std::make_shared<PlantCrystals>(); to->scene = std::move(scene); to->unit = R; to->share = 0.25F; to->casts = true; tree.crystals = std::move(to);
    return true;
}

PlantMaterial OpalHeart::torn(Float3 wood, Float3 core, bool film, std::uint32_t salt) {
    PlantMaterial m = paint_material(film ? 1024U : 512U, 0.004F, [=](float u, float v) { SurfaceTexel t; const float wave = 0.02F * tile_noise(u * 3.0F, v * 2.0F, 3, 2, salt), x = u + wave;
        const float ring = 0.5F + 0.5F * std::sin(kTurn * (11.0F * u + 2.6F * tile_noise(u * 6.0F, v * 2.0F, 6, 2, salt + 1U) + 0.8F * tile_noise(u * 17.0F, v * 3.0F, 17, 3, salt + 7U))), fibre = tile_noise(x * 90.0F, v * 5.0F, 90, 5, salt + 2U), hair = tile_noise(x * 230.0F, v * 9.0F, 230, 9, salt + 3U), sliver = soft(0.60F, 0.85F, tile_noise(x * 34.0F, v * 3.0F, 34, 3, salt + 4U)), broad = tile_clouds(u, v, 4, 3, salt + 5U);
        t.height = 0.004F * (0.35F * fibre + 0.22F * hair + 0.20F * ring + 0.35F * sliver); t.color = mix(core, wood, std::clamp(0.30F + 0.26F * ring + 0.75F * (broad - 0.4F), 0.0F, 1.0F)) * (0.38F + 0.42F * fibre + 0.26F * hair); if (sliver > 0.0F) t.color = mix(t.color, wood * 0.95F, 0.40F * sliver); t.roughness = 0.80F; t.occlusion = 0.65F + 0.35F * fibre; return t; }, 0.4F, 0.4F);
    m.leaf = false; m.ages = false; m.relief = 0.004F; return m;
}
} // namespace dve::vegetation
