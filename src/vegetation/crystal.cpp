// `crystal:NAME`: a whole mineral specimen of the crystal library, standing on the ground of a scene.
// Rock, metal and everything else that light does not pass becomes ordinary triangles; clear crystals go to the crystal pass.
#include "crystal.hpp"
#include "plant_builder.hpp"
#include "plant_common.hpp"
#include "dve/geology/mineral_controls.hpp"

#include <map>

namespace dve::vegetation {
namespace {
geo::Vec3 v(Float3 p) { return {p.x, p.y, p.z}; }
Float3 f(geo::Vec3 p) { return {p.x, p.y, p.z}; }
bool clear_kind(const geo::SpecimenMaterial& m) { return m.kind == geo::OpticKind::Clear; }
bool metal_kind(const geo::SpecimenMaterial& m) { return m.kind == geo::OpticKind::Metal || m.kind == geo::OpticKind::MetalPlate; }
} // namespace

std::vector<std::string> crystal_names() { std::vector<std::string> out; for (const auto& m : geo::all_specimens()) out.emplace_back(m.id); return out; }

bool grow_crystal(const std::string& name, std::map<std::string, std::string>& settings, std::uint32_t seed, float height, PlantAsset& out, std::string* error) {
    const auto all = geo::all_specimens(); const auto found = std::find_if(all.begin(), all.end(), [&](const auto& m) { return name == m.id; });
    if (found == all.end()) { std::string known; for (const auto& m : all) known += std::string(known.empty() ? "" : ", ") + m.id; set_error(error, "no crystal is called '" + name + "'; there are " + known); return false; }
    float size = 0.25F; geo::SpecimenControls c; c.seed = seed;
    if (const auto it = settings.find("size"); it != settings.end()) {
        char* end = nullptr; size = std::strtof(it->second.c_str(), &end);
        if (end == it->second.c_str() || *end != '\0' || !(size >= 0.01F && size <= 50.0F)) { set_error(error, "size must be a number from 0.01 to 50 (metres, the longest side)"); return false; }
        settings.erase(it);
    }
    for (const auto& info : geo::control_list()) if (const auto it = settings.find(info.name); it != settings.end() && std::string_view(info.name) != "seed") {
        if (!geo::set_control(c, info.name, it->second)) { set_error(error, std::string(info.name) + " must be " + (info.is_vector ? "three numbers such as 0.8,0.4,0.2" : "a number") + " from " + std::to_string(info.low) + " to " + std::to_string(info.high) + ": " + info.help); return false; }
        settings.erase(it);
    }
    return place_specimen(std::make_shared<geo::SpecimenScene>(geo::make_specimen(*found, c)), size, height, true, out, error);
}

bool place_specimen(std::shared_ptr<geo::SpecimenScene> made, float size, float height, bool rooted, PlantAsset& out, std::string* error, const SpecimenCrust* crust, bool centred) {
    const auto [lo, hi] = geo::specimen_bounds(*made); const geo::Vec3 wide = hi - lo;
    if (!(wide.x > 0.0F)) { set_error(error, "nothing is left of the specimen; raise growth"); return false; }
    const float unit = height > 0.0F ? height / wide.y : rooted ? size / std::max({wide.x, wide.y, wide.z}) : size; const geo::Vec3 shift{centred ? 0.0F : 0.5F * (lo.x + hi.x), lo.y + (rooted ? 0.03F : 0.002F) * wide.y, centred ? 0.0F : 0.5F * (lo.z + hi.z)}; // its foot goes a little into the ground
    const auto place = [unit, shift](geo::Vec3 p) { return f((p - shift) * unit); };

    // One material for each mineral that light does not pass
    std::vector<std::uint32_t> part(made->materials.size(), 0U);
    for (std::size_t i = 0; i < made->materials.size(); ++i) {
        const auto& m = made->materials[i]; if (clear_kind(m)) continue;
        PlantMaterial p; p.roughness = std::clamp(m.roughness, 0.12F, 1.0F); p.metal = metal_kind(m); p.wax = p.metal ? 0.0F : std::clamp(0.7F - m.roughness, 0.0F, 0.6F); p.ages = false; part[i] = static_cast<std::uint32_t>(out.materials.size()); out.materials.push_back(std::move(p));
    }
    const auto metres = [&](geo::Vec3 q) { return f((q - crust->mid) * unit); };
    if (crust != nullptr) { // the outermost point of the host in each direction
        Rock::Wrap w; w.half = f(crust->half * unit); w.surface = [&](Float3 from, Float3 way) { const geo::Vec3 p = v(from) * (1.0F / unit), d = v(way); const float end = 2.0F * std::max({crust->half.x, crust->half.y, crust->half.z}); float t = 0.0F; for (int i = 0; i < 120 && t < end; ++i) { const float gap = crust->skin ? crust->skin(crust->mid + p + d * t) : made->host(crust->mid + p + d * t); if (gap < 0.003F) break; t += std::max(0.8F * gap, 0.004F); } return (from + way * (t * unit)); };
        w.polish = crust->polish; w.tone = crust->tone; w.edge = crust->edge; if (crust->bark) w.bark = [&](Float3 p) { return crust->bark(crust->mid + v(p) * (1.0F / unit)); };
        w.cut = [&](Float3 p) { return crust->cut(crust->mid + v(p) * (1.0F / unit)); }; const std::size_t to = part[made->host_material]; const bool ages = out.materials[to].ages; out.materials[to] = crust->rock->wrap(crust->texels, w); out.materials[to].ages = ages;
    }
    if (out.materials.empty()) { PlantMaterial p; p.ages = false; out.materials.push_back(std::move(p)); }

    // The clear crystals alone, moved so that they stand where the rest does
    auto see = std::make_shared<geo::SpecimenScene>(); see->name = made->name; see->materials = made->materials;
    for (const auto& k : made->crystals) if (clear_kind(made->materials[k.material])) { auto q = k; q.center = q.center - shift; q.lo = q.lo - shift; q.hi = q.hi - shift; see->crystals.push_back(std::move(q)); }
    if (!see->crystals.empty()) { auto to = std::make_shared<PlantCrystals>();
        if (made->host || see->crystals.size() < made->crystals.size()) { // light stops at these
            auto all = std::make_shared<geo::SpecimenScene>(*see); all->host_material = made->host_material; all->host_mesh = made->host_mesh; all->host_min = made->host_min - shift; all->host_max = made->host_max - shift; all->host_cell = made->host_cell;
            for (auto& p : all->host_mesh.positions) p = p - shift;
            if (made->host) all->host = [made, shift](geo::Vec3 p) { return made->host(p + shift); };
            if (made->host_paint) all->host_paint = [made, shift](geo::Vec3 p) { return made->host_paint(p + shift); };
            for (const auto& k : made->crystals) if (!clear_kind(made->materials[k.material])) { auto q = k; q.center = q.center - shift; q.lo = q.lo - shift; q.hi = q.hi - shift; all->crystals.push_back(std::move(q)); }
            to->whole = std::move(all);
        }
        to->scene = std::move(see); to->unit = unit; if (!rooted && !made->host) to->fine = unit / 28.0F; to->casts = true; out.crystals = std::move(to); }

    // The solid part: exact faces near the eye; farther away the rock is coarser and the smallest crystals are left out
    const float longest = std::max({wide.x, wide.y, wide.z});
    for (int level = 0; level < (crust != nullptr && crust->near_only ? 1 : 4); ++level) {
        geo::SpecimenScene solid = *made; std::erase_if(solid.crystals, [&](const geo::SpecimenCrystal& k) { return clear_kind(made->materials[k.material]) || (level > 0 && std::max({k.hi.x - k.lo.x, k.hi.y - k.lo.y, k.hi.z - k.lo.z}) < longest * std::array<float, 4>{0.0F, 0.012F, 0.03F, 0.07F}[static_cast<std::size_t>(level)]); });
        if (level > 0 && solid.host) geo::set_host(solid, solid.host, solid.host_min, solid.host_max, solid.host_cell * static_cast<float>(1 << level), solid.host_material);
        const geo::PolygonMesh mesh = geo::specimen_facet_mesh(solid, nullptr, level == 0); Builder b{out.materials.size()}; std::map<std::array<std::uint32_t, 3>, std::uint32_t> known;
        for (std::size_t t = 0; t + 2U < mesh.triangles.size(); t += 3U) {
            const std::uint32_t to = part[mesh.looks[mesh.triangles[t]].tag - 1U]; auto& p = b.parts[to]; const bool rock = crust != nullptr && mesh.looks[mesh.triangles[t]].tag - 1U == made->host_material;
            const auto turn = [&] { const geo::Vec3 o = mesh.positions[mesh.triangles[t]]; return f(geo::cross3(mesh.positions[mesh.triangles[t + 1U]] - o, mesh.positions[mesh.triangles[t + 2U]] - o)); }; int side = 0; if (rock) { const Float3 lit = f(mesh.normals[mesh.triangles[t]]); Float3 n = turn(); if (dot3(n, lit) < 0.0F) n = n * -1.0F; side = Rock::side_of(n); }
            for (std::size_t e = 0; e < 3U; ++e) {
                const std::uint32_t i = mesh.triangles[t + e]; const auto [it, fresh] = known.try_emplace({to, i, static_cast<std::uint32_t>(side)}, static_cast<std::uint32_t>(p.vertices.size()));
                if (fresh && rock) { const Float3 at = place(mesh.positions[i]); const auto uv = Rock::map_at(side, metres(mesh.positions[i]), f(crust->half * unit)); p.vertices.push_back({at.x, at.y, at.z, pack_normal(f(mesh.normals[i])), uv[0], uv[1], pack_color({1, 1, 1}, 0.0F), 255U}); }
                else if (fresh) { const Float3 at = place(mesh.positions[i]); p.vertices.push_back({at.x, at.y, at.z, pack_normal(f(mesh.normals[i])), at.x, at.z, pack_color(f(mesh.looks[i].color), 0.0F), 255U}); }
                p.indices.push_back(it->second);
            }
        }
        std::size_t used = 0; for (const auto& p : b.parts) used += p.indices.size();
        if (level > 0 && (used == 0U || out.levels.back().indices.size() < 900U)) break;
        if (used == 0U) { // all of it is clear: a grain of dust under it carries the plant
            const float r = (rooted ? 0.02F : 0.0015F) * longest * unit; auto& p = b.parts[0]; const std::uint32_t grey = pack_color({0.2F, 0.2F, 0.2F}, 0.0F);
            for (int i = 0; i < 4; ++i) { const float a = 1.5707963F * static_cast<float>(i); p.vertices.push_back({r * std::cos(a), 0.0F, r * std::sin(a), pack_normal({std::cos(a), 0.3F, std::sin(a)}), 0, 0, grey, 255U}); }
            p.vertices.push_back({0, r, 0, pack_normal({0, 1, 0}), 0, 0, grey, 255U}); p.indices = {0, 4, 1, 1, 4, 2, 2, 4, 3, 3, 4, 0};
        }
        out.levels.push_back(b.take());
    }
    out.stone = true;
    out.inside = [made, unit, shift, rock = crust != nullptr ? crust->rock : nullptr, mid = crust != nullptr ? crust->mid : geo::Vec3{}](Float3 p) {
        const geo::Vec3 q = v(p) * (1.0F / unit) + shift; if (rock) return PlantInside{rock->grain_at(f((q - mid) * unit)), true, false};
        const geo::HostPaint paint = made->host_paint ? made->host_paint(q) : geo::HostPaint{made->host_material};
        const auto& m = made->materials[std::min<std::size_t>(paint.material, made->materials.size() - 1U)]; return PlantInside{f(geo::specimen_color(m, nullptr, q, paint.mix)), true, metal_kind(m)};
    };
    return true;
}
} // namespace dve::vegetation
