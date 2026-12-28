// The quartz of a pocket as exact flat-faced crystals: for the crystal pass, as polygons and as voxels.
#include "pocket.hpp"

#include <algorithm>
#include <cmath>

#include "dve/crystal_optics.hpp"
#include "dve/geology/mineral_controls.hpp"

namespace dve::vegetation {
namespace {
geo::Vec3 v(Float3 p) { return {p.x, p.y, p.z}; }
VoxelMaterialDefinition material_of(const geo::SpecimenMaterial& s) {
    VoxelMaterialDefinition m; m.name = s.name; m.roughness = 0.25F; m.clearCoat = 1.0F; m.clearCoatRoughness = std::clamp(s.roughness, 0.03F, 1.0F); m.indexOfRefraction = s.ior; m.baseColor = {s.base.x, s.base.y, s.base.z, 1.0F}; m.densityKilogramsPerCubicMeter = 2650.0F; m.structuralStrength = 3.0F; m.fractureResistance = 1.2F; return m;
}
std::shared_ptr<const CrystalOptics> optics(const PlantCrystals& c, std::vector<std::uint8_t> clear, std::vector<std::uint32_t> of) {
    std::vector<CrystalPlacement> all; const auto add = [&](const PlantCrystals& k) { CrystalPlacement p; p.scene = k.whole ? k.whole : k.scene; p.x = {k.unit, 0, 0}; p.y = {0, k.unit, 0}; p.z = {0, 0, k.unit}; all.push_back(std::move(p)); };
    add(c); for (const auto& k : c.more) add(*k); return std::make_shared<const CrystalOptics>(CrystalOptics{std::move(all), std::move(clear), std::move(of), c.casts});
}
} // namespace

std::shared_ptr<const PlantCrystals> Pocket::crystals() const { return crystal_scene(prisms_, d_, salt_, 0.1F); }

std::shared_ptr<const PlantCrystals> crystal_scene(const std::vector<Prism>& prisms, const PocketDials& d_, std::uint32_t salt_, float unit) {
    if (prisms.empty()) return nullptr;
    using geo::specimen_detail::absorb; auto s = std::make_shared<geo::SpecimenScene>(); s->name = "quartz"; geo::specimen_detail::Random r{salt_ + 5U};
    // Smoke deepens towards the tip; the foot is cloudy. Thick crystals look darker by themselves.
    for (int k = 0; k < 3; ++k) {
        geo::SpecimenMaterial m; m.name = d_.tinted ? "quartz" : d_.smoke > 0.05F ? "smoky quartz" : "quartz"; m.kind = geo::OpticKind::Clear; m.ior = 1.545F; const float dark = d_.smoke * (k == 0 ? 1.0F : k == 1 ? 0.75F : 1.25F);
        const auto through = [&](float t) { const Float3 smoke{std::lerp(0.985F, 0.24F, t), std::lerp(0.985F, 0.155F, t), std::lerp(0.98F, 0.09F, t)}; return d_.tinted ? Float3{smoke.x * d_.quartz.x, smoke.y * d_.quartz.y, smoke.z * d_.quartz.z} : smoke; };
        m.zone = geo::ZoneMode::AlongAxis; m.zones = {0.10F, 0.60F, 0.35F, 0.12F}; m.absorb_a = absorb(v(through(0.45F * std::min(dark, 1.0F))), 0.5F); m.absorb_b = absorb(v(through(std::min(0.85F * dark, 1.0F))), 0.45F); m.absorb_c = absorb(v(through(std::min(dark, 1.0F))), 0.40F);
        const Float3 seen = through(std::min(0.55F * dark, 0.8F)) * 0.55F; m.base = m.base2 = v(seen); const float milky = 1.0F - d_.clear; m.cloud = {0.4F + 7.0F * milky * milky, 2.0F, 0.25F + 0.5F * milky, 0.0F}; m.roughness = 0.03F + 0.05F * milky + (k == 1 ? 0.05F : 0.0F);
        m.lines_across = true; m.line_strength = 0.10F; m.line_freq = 26.0F; m.steps = {0.05F, 1.8F, 5.0F}; m.veils = {2.0F, 0.5F, 0.4F, 0.3F}; m.edge_round = 0.015F; m.birefringence = 0.009F; m.abbe = 69.0F; s->materials.push_back(m);
    }
    { // Rusty quartz: milky, stained from the foot up
        geo::SpecimenMaterial m = s->materials[1]; m.name = "stained quartz"; m.zones = {0.30F, 0.75F, 0.35F, 0.5F}; m.absorb_a = absorb({0.76F, 0.46F, 0.24F}, 0.45F); m.absorb_b = absorb({0.93F, 0.82F, 0.68F}, 0.6F); m.absorb_c = absorb({0.96F, 0.92F, 0.86F}, 0.6F); m.cloud = {8.0F, 2.6F, 0.75F, 0.3F}; m.roughness = 0.14F; m.stain = {0.42F, 0.18F, 0.07F}; m.stain_amount = 0.30F; m.base = m.base2 = {0.50F, 0.33F, 0.21F}; s->materials.push_back(m);
    }
    { // Calcite: cream to honey, cloudy inside, silky faces
        geo::SpecimenMaterial m; m.name = "calcite"; m.kind = geo::OpticKind::Clear; m.ior = 1.60F; m.zone = geo::ZoneMode::AlongAxis; m.zones = {0.15F, 0.65F, 0.4F, 0.2F}; m.absorb_a = absorb({0.82F, 0.60F, 0.30F}, 0.6F); m.absorb_b = absorb({0.95F, 0.86F, 0.62F}, 0.6F); m.absorb_c = absorb({0.97F, 0.93F, 0.80F}, 0.6F); m.base = m.base2 = {0.72F, 0.62F, 0.42F};
        const float milky = 1.0F - 0.6F * d_.clear; m.cloud = {13.0F * milky, 2.0F, 0.85F, 0.3F}; m.roughness = 0.12F; m.steps = {0.06F, 2.0F, 6.0F}; m.birefringence = -0.172F; m.edge_round = 0.02F; m.abbe = 50.0F; s->materials.push_back(m);
    }
    { // Fluorite: violet, deeper in some zones
        geo::SpecimenMaterial m; m.name = "fluorite"; m.kind = geo::OpticKind::Clear; m.ior = 1.434F; m.absorb_a = absorb({0.40F, 0.24F, 0.72F}, 0.16F); m.absorb_b = m.absorb_a; m.absorb_c = m.absorb_a; m.cloud = {4.0F, 5.0F, 0.5F, 0.4F}; m.roughness = 0.06F; m.steps = {0.06F, 1.0F, 6.0F}; m.base = m.base2 = {0.16F, 0.08F, 0.34F}; s->materials.push_back(m);
    }
    { // White needles
        geo::SpecimenMaterial m; m.name = "white needles"; m.kind = geo::OpticKind::Clear; m.ior = 1.50F; m.absorb_a = m.absorb_b = m.absorb_c = absorb({0.97F, 0.97F, 0.96F}, 0.5F); m.cloud = {5.0F, 2.0F, 0.7F, 0.0F}; m.roughness = 0.10F; m.base = m.base2 = {0.82F, 0.83F, 0.84F}; s->materials.push_back(m);
    }
    { // Mica: thin clear sheets, amber where they lie thick
        geo::SpecimenMaterial m; m.name = "mica"; m.kind = geo::OpticKind::Clear; m.ior = 1.58F; m.absorb_a = absorb({0.82F, 0.70F, 0.42F}, 0.34F); m.absorb_b = m.absorb_c = absorb({0.90F, 0.88F, 0.70F}, 0.40F); m.cloud = {3.0F, 3.0F, 0.6F, 0.2F}; m.roughness = 0.10F; m.line_strength = 0.14F; m.line_freq = 34.0F; m.steps = {0.05F, 2.0F, 6.0F}; m.base = m.base2 = {0.44F, 0.39F, 0.22F}; s->materials.push_back(m);
    }
    geo::SpecimenControls flaws; flaws.fractures = 0.55F * d_.damage; flaws.divots = 0.45F * d_.damage; flaws.inclusions = 0.20F * d_.damage; flaws.flaw_size = 1.0F;
    for (const Prism& p : prisms) {
        const float w = p.w / unit, l = p.l / unit; auto form = p.kind == 1 ? geo::crystal_forms::scalenohedron(w, l, r) : p.kind == 2 ? geo::crystal_forms::cube(w, 0.04F, r) : p.kind == 3 ? geo::crystal_forms::hex_prism(w, l, 0.6F, r) : p.kind == 4 ? geo::crystal_forms::hex_prism(w, l, 0.0F, r) : geo::crystal_forms::quartz(w, l, 0.04F + 0.05F * r.unit(), r); if (p.kind != 2 && p.kind != 4 && chance(p.code + 5U) < 0.45F * d_.damage) form.push_back({geo::normalize3(geo::Vec3{r.range(-0.6F, 0.6F), 1.0F, r.range(-0.6F, 0.6F)}), l * r.range(0.25F, 0.75F)}); // snapped
        const auto before = s->crystals.size(); geo::add_crystal(*s, std::move(form), v(p.at * (1.0F / unit)), geo::specimen_detail::spin(geo::crystal_frame(v(p.axis)), r.range(0.0F, 6.28F)), w, l, p.kind > 0 ? 3U + static_cast<std::uint32_t>(p.kind) : chance(p.code + 9U) < d_.stain ? 3U : p.code % 3U, r.range(0.8F, 1.2F));
        if (s->crystals.size() > before && p.w > 0.12F * unit && d_.damage > 0.0F) geo::control_detail::add_flaws(s->crystals.back(), true, flaws);
    }
    auto out = std::make_shared<PlantCrystals>(); out->scene = s; out->unit = unit; return out;
}

std::shared_ptr<const CookedPolygonAsset> crystals_to_polygons(const PlantCrystals& c, std::uint64_t id) {
    std::vector<std::uint32_t> all; std::vector<std::uint8_t> clear; auto out = std::make_shared<CookedPolygonAsset>(); out->objectId = id; out->bounds = {{1e30F, 1e30F, 1e30F}, {-1e30F, -1e30F, -1e30F}};
    const auto put = [&](const PlantCrystals& c, std::uint32_t place) {
    std::vector<std::uint32_t> of; const geo::PolygonMesh mesh = geo::specimen_facet_mesh(*c.scene, &of); const auto base = static_cast<std::uint32_t>(out->vertices.size());
    for (std::size_t i = 0; i < mesh.positions.size(); ++i) {
        PolygonVertex p; const geo::Vec3 q = mesh.positions[i] * c.unit, n = mesh.normals[i]; const geo::CrystalFrame f = geo::crystal_frame(n); p.position = {q.x, q.y, q.z}; p.normal = {n.x, n.y, n.z}; p.tangent = {f.u.x, f.u.y, f.u.z, 1.0F}; p.texcoord = {q.x, q.y}; const geo::Vec3 k = mesh.looks[i].color; p.color = {std::clamp(k.x, 0.0F, 1.0F), std::clamp(k.y, 0.0F, 1.0F), std::clamp(k.z, 0.0F, 1.0F), 1.0F}; if (const std::uint32_t k = i < of.size() ? of[i] : 0xFFFFFFFFU; k < c.scene->crystals.size() && c.scene->crystals[k].skin) p.texcoord1 = {mesh.looks[i].roughness, 0.0F}; out->vertices.push_back(p);
        out->bounds.minimum = {std::min(out->bounds.minimum.x, q.x), std::min(out->bounds.minimum.y, q.y), std::min(out->bounds.minimum.z, q.z)}; out->bounds.maximum = {std::max(out->bounds.maximum.x, q.x), std::max(out->bounds.maximum.y, q.y), std::max(out->bounds.maximum.z, q.z)};
    }
    for (std::size_t m = 0; m < c.scene->materials.size(); ++m) {
        const auto first = static_cast<std::uint32_t>(out->indices.size()); for (std::size_t i = 0; i + 2U < mesh.triangles.size(); i += 3U) if (mesh.looks[mesh.triangles[i]].tag == m + 1U) out->indices.insert(out->indices.end(), {base + mesh.triangles[i], base + mesh.triangles[i + 1U], base + mesh.triangles[i + 2U]});
        const auto count = static_cast<std::uint32_t>(out->indices.size()) - first; VoxelMaterialDefinition d = material_of(c.scene->materials[m]); d.baseColor = {1, 1, 1, 1}; if (count > 0U) out->submeshes.push_back({d.name, first, count, static_cast<std::uint32_t>(out->materials.size())}); out->materials.push_back(std::move(d)); out->materialBindings.emplace_back();
    }
    clear.resize(out->materials.size(), 1U); of.resize(mesh.positions.size(), CrystalOptics::kNone); for (const std::uint32_t i : of) all.push_back(i == CrystalOptics::kNone ? i : i | place << CrystalOptics::kCrystalBits);
    }; put(c, 0U); for (std::size_t i = 0; i < c.more.size(); ++i) put(*c.more[i], static_cast<std::uint32_t>(i) + 1U);
    out->crystals = optics(c, std::move(clear), std::move(all)); out->contentHash = polygon_asset_content_hash(*out); return out;
}

std::shared_ptr<const CookedPolygonAsset> scaled_crystal_polygons(
    const std::shared_ptr<const CookedPolygonAsset>& asset, float scale) {
    if (!asset || scale == 1.0F) return asset;
    auto out = std::make_shared<CookedPolygonAsset>(*asset);
    for (PolygonVertex& v : out->vertices) v.position = v.position * scale;
    const Float3 low = asset->bounds.minimum * scale, high = asset->bounds.maximum * scale;
    out->bounds.minimum = {std::min(low.x, high.x), std::min(low.y, high.y), std::min(low.z, high.z)};
    out->bounds.maximum = {std::max(low.x, high.x), std::max(low.y, high.y), std::max(low.z, high.z)};
    if (asset->crystals) {
        auto optics = std::make_shared<CrystalOptics>(*asset->crystals);
        for (CrystalPlacement& place : optics->placements) {
            place.x = place.x * scale; place.y = place.y * scale; place.z = place.z * scale; place.at = place.at * scale;
        }
        out->crystals = std::move(optics);
    }
    out->contentHash = polygon_asset_content_hash(*out);
    return out;
}

std::shared_ptr<const CookedVoxelAsset> crystals_to_voxels(const PlantCrystals& main, float voxel, std::uint64_t id, std::uint64_t mostFaces) {
    const PlantCrystals& c = main;
    // Crystals metres long would fill the memory: they get larger cubes than was asked for
    if (!c.keep && mostFaces > 0U) { // a convex body of cubes never has more outer faces than the box round it
        float area = 0.0F; for (const geo::SpecimenCrystal& q : c.scene->crystals) { const geo::Vec3 s = q.hi - q.lo; area += 2.0F * (s.x * s.y + s.y * s.z + s.z * s.x); } voxel = std::max(voxel, c.unit * std::sqrt(area / static_cast<float>(mostFaces)));
    } else if (main.share > 0.0F) { // stones in a plant: below two million cubes, where shadows are as fine as the cubes
        float filled = 0.0F; const auto add = [&](const PlantCrystals& k) { for (const geo::SpecimenCrystal& q : k.scene->crystals) filled += 0.6F * (q.hi.x - q.lo.x) * (q.hi.y - q.lo.y) * (q.hi.z - q.lo.z) * k.unit * k.unit * k.unit; }; add(main); for (const auto& k : main.more) add(*k); voxel = std::max(voxel, std::cbrt(filled / 1.7e6F));
    } else if (!c.keep) { float filled = 0.0F; for (const geo::SpecimenCrystal& q : c.scene->crystals) filled += (q.hi.x - q.lo.x) * (q.hi.y - q.lo.y) * (q.hi.z - q.lo.z); voxel = std::max(voxel, c.unit * std::cbrt(filled / 4.0e7F)); }
    auto out = std::make_shared<CookedVoxelAsset>(id); out->voxelSizeMeters = voxel; VoxelMaterialDefinition air; air.name = "Air"; out->materials.push_back(air);
    const auto put_in = [&](const PlantCrystals& c) { const auto before = out->materials.size() - 1U; for (const auto& m : c.scene->materials) out->materials.push_back(material_of(m));
    const float k = voxel / c.unit; const auto cell = [&](float x) { return static_cast<std::int32_t>(std::floor(x / k)); };
    // Brick by brick: those outside are left out, those inside are filled at once, and near the faces only the planes close by are looked at
    constexpr auto edge = static_cast<std::int32_t>(kBrickDim); const float reach = 0.87F * static_cast<float>(edge) * k; // from the middle of a brick to its corners
    const auto brick_of = [](std::int32_t v) { return v >= 0 ? v / edge : -((edge - 1 - v) / edge); };
    for (const geo::SpecimenCrystal& q : c.scene->crystals) {
        const Int3 a{cell(q.lo.x), cell(q.lo.y), cell(q.lo.z)}, b{cell(q.hi.x), cell(q.hi.y), cell(q.hi.z)}; const auto material = static_cast<MaterialId>(before + q.material + 1U);
        const bool flat = !q.form.empty() && !q.skin && q.dome.x <= 0.0F && std::none_of(q.flaws.begin(), q.flaws.end(), [](const auto& f) { return f.kind == geo::FlawKind::Chip; });
        struct Plane { geo::Vec3 n; float d; }; std::vector<Plane> planes, beside;
        if (flat) for (const auto& f : q.form) { const geo::Vec3 n = q.frame.u * f.n.x + q.frame.axis * f.n.y + q.frame.v * f.n.z; planes.push_back({n, geo::dot3(n, q.center) + f.d}); }
        for (std::int32_t bz = brick_of(a.z); bz <= brick_of(b.z); ++bz) for (std::int32_t by = brick_of(a.y); by <= brick_of(b.y); ++by) for (std::int32_t bx = brick_of(a.x); bx <= brick_of(b.x); ++bx) {
            const auto mid = [&](std::int32_t v) { return static_cast<float>(v * edge + edge / 2) * k; }; const geo::Vec3 m{mid(bx), mid(by), mid(bz)};
            const float away = geo::crystal_distance(q, m); if (away > reach) continue;
            const Int3 low{std::max(a.x, bx * edge), std::max(a.y, by * edge), std::max(a.z, bz * edge)}, high{std::min(b.x, bx * edge + edge - 1), std::min(b.y, by * edge + edge - 1), std::min(b.z, bz * edge + edge - 1)};
            const bool whole = high.x - low.x == edge - 1 && high.y - low.y == edge - 1 && high.z - low.z == edge - 1;
            if (away < -reach && whole && !c.keep) { out->object.fill_brick({bx, by, bz}, material); continue; }
            beside.clear(); for (const Plane& f : planes) if (geo::dot3(f.n, m) - f.d > -reach) beside.push_back(f);
            BrickMutation put;
            for (std::int32_t z = low.z; z <= high.z; ++z) for (std::int32_t y = low.y; y <= high.y; ++y) for (std::int32_t x = low.x; x <= high.x; ++x) {
                const geo::Vec3 p{(static_cast<float>(x) + 0.5F) * k, (static_cast<float>(y) + 0.5F) * k, (static_cast<float>(z) + 0.5F) * k};
                const bool in = flat ? std::all_of(beside.begin(), beside.end(), [&](const Plane& f) { return geo::dot3(f.n, p) <= f.d; }) : geo::crystal_distance(q, p) <= 0.0F;
                if (in && (!c.keep || c.keep({p.x * c.unit, p.y * c.unit, p.z * c.unit}))) put.writes.push_back({static_cast<std::uint16_t>(voxel_index_unchecked({x - bx * edge, y - by * edge, z - bz * edge})), material});
            }
            if (!put.writes.empty()) (void)out->object.apply({bx, by, bz}, put);
        }
    }
    }; put_in(main); for (const auto& k : main.more) put_in(*k);
    std::vector<std::uint8_t> clear(out->materials.size(), 1U); clear[0] = 0U; out->crystals = optics(c, std::move(clear), {}); return out;
}
} // namespace dve::vegetation
