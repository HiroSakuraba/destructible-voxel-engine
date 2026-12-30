#include "snow.hpp"

#include <cmath>
#include <memory>
#include <utility>

#include "dve/geology/solid_graph.hpp"

namespace dve::vegetation {
namespace {

struct Weather { const char* name; float temperature, humidity, growth; };
// The weather is what makes the shape; every other dial may be written beside the name.
constexpr Weather kKinds[] = {
    {"plate", -12.0F, 0.05F, 0.8F}, {"star", -15.0F, 0.45F, 0.85F}, {"dendrite", -15.0F, 0.75F, 0.9F},
    {"fern", -15.0F, 1.0F, 0.95F}, {"needle", -6.0F, 0.3F, 0.8F}, {"column", -28.0F, 0.6F, 0.8F}};

} // namespace

std::vector<std::string> snow_names() {
    std::vector<std::string> names;
    for (const Weather& k : kKinds) names.emplace_back(k.name);
    return names;
}

bool grow_snow(const std::string& name, std::map<std::string, std::string>& settings, std::uint32_t seed, float across, bool film, PlantAsset& out, std::string* error) {
    const Weather* kind = nullptr;
    for (const Weather& k : kKinds) if (name == k.name) kind = &k;
    if (!kind) { set_error(error, "no snow crystal is called " + name + "; there are plate, star, dendrite, fern, needle and column"); return false; }
    cryo::SnowflakeDials d{};
    d.temperature_c = kind->temperature; d.humidity = kind->humidity; d.growth = kind->growth; d.seed = seed;
    d.flutter = name == "fern" ? 1.0F : 0.4F; d.imperfections = 0.05F;
    float detail = film ? 320.0F : 200.0F, thickness = 0.5F, ridges = 0.7F, rime = 0.0F, second = 0.0F, turn = 30.0F;
    Float3 tint{0.34F, 0.66F, 0.98F};
    const auto take = [&](const char* key, float& v, float low, float high) { return take_number(settings, key, v, low, high, error); };
    if (!take("temperature", d.temperature_c, -30, -1) || !take("humidity", d.humidity, 0, 1) || !take("growth", d.growth, 0.15F, 1) ||
        !take("imperfections", d.imperfections, 0, 1) || !take("flutter", d.flutter, 0, 1) || !take("facets", d.facets, 0, 1.5F) || !take("lean", d.lean, 0, 0.9F) ||
        !take("change_at", d.change_at, 0, 1) || !take("later_temperature", d.later_temperature_c, -30, -1) || !take("later_humidity", d.later_humidity, 0, 1) ||
        !take("detail", detail, 64, 400) || !take("thickness", thickness, 0.05F, 1) || !take("ridges", ridges, 0, 1) || !take("rime", rime, 0, 1) ||
        !take("second", second, 0, 1) || !take("turn", turn, 0, 60) || !take_color(settings, "tint", tint, error))
        return false;
    d.detail = static_cast<int>(detail);

    const auto grown = cryo::grown_snowflake(d);
    auto shaped = std::make_shared<const cryo::SnowflakeField>(cryo::shaped_snowflake(*grown, thickness, ridges, d.seed, rime, second, turn));
    const float size = across > 0.0F ? across : 0.3F;
    const auto solid = geo::snowflake_solid(shaped, size, {tint.x, tint.y, tint.z});
    const float cell = shaped->dx * solid->ice_unit;
    const geo::ProceduralShape shape = geo::solid_shape(solid, cell);

    // Clear ice: smooth, with light that goes in and comes out beside
    PlantMaterial ice = paint_material(16U, 0.001F, [](float, float) { SurfaceTexel t; t.color = {1.0F, 1.0F, 1.0F}; t.roughness = 0.04F; return t; });
    ice.leaf = false; ice.soak = 0.7F;
    out.materials.push_back(std::move(ice));
    for (const float coarse : {1.0F, 1.5F, 2.2F, 3.0F}) {
        const geo::PolygonMesh mesh = geo::build_polygons(shape, cell * coarse, 4U);
        if (mesh.triangles.empty()) { set_error(error, "snow:" + name + " grew no ice"); return false; }
        Builder b{1U};
        auto& part = b.parts.front();
        part.vertices.reserve(mesh.positions.size());
        for (std::size_t i = 0; i < mesh.positions.size(); ++i) {
            const geo::Vec3 p = mesh.positions[i], n = mesh.normals[i], c = mesh.looks[i].color;
            part.vertices.push_back({p.x, p.y - solid->min.y, p.z, pack_normal({n.x, n.y, n.z}), p.x / size + 0.5F, 0.5F - p.y / size, pack_color({c.x, c.y, c.z}, 0.0F), 255U});
        }
        part.indices = mesh.triangles;
        out.levels.push_back(b.take());
    }
    out.stone = true;
    out.inside = [tint](Float3) { return PlantInside{tint * 0.9F, true}; };
    out.autumn.still = true;
    return true;
}

} // namespace dve::vegetation
