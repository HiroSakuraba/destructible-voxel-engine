// .veg files: ground, layers of plants, and where each one stands.
#include "land_shape.hpp"
#include "plant_builder.hpp"
#include "plant_common.hpp"
#include "veg_line.hpp"
#include "dve/render/light_kinds.hpp"
#include "dve/geology/mineral_specimens.hpp"

#include <atomic>
#include <cctype>
#include <cstdlib>
#include <map>
#include <mutex>
#include <numbers>
#include <sstream>
#include <thread>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include "scatter_core.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
#include "treegen/pbr.h"
#include "treegen/treegen.h"

namespace dve::vegetation {

// word ["quoted name" | name] key=value key="value with spaces" ... # comment
bool split_veg_line(std::string_view text, int number, VegLine& line, std::string& problem) {
    line = {number, {}, {}, {}};
    std::vector<std::string> words;
    std::size_t at = 0;
    while (at < text.size()) {
        while (at < text.size() && std::isspace(static_cast<unsigned char>(text[at])) != 0) ++at;
        if (at >= text.size() || (text[at] == '#')) break;
        std::string word; bool quoted = false;
        for (; at < text.size() && (quoted || std::isspace(static_cast<unsigned char>(text[at])) == 0); ++at) {
            if (text[at] == '"') quoted = !quoted; else word.push_back(text[at]);
        }
        if (quoted) { problem = "a quote is not closed"; return false; }
        words.push_back(std::move(word));
    }
    if (words.empty()) return true;
    line.word = words.front();
    for (std::size_t i = 1; i < words.size(); ++i) {
        const auto equals = words[i].find('=');
        if (equals == std::string::npos) { if (!line.name.empty() || i != 1U) { problem = "'" + words[i] + "' is not key=value"; return false; } line.name = words[i]; }
        else line.options[words[i].substr(0, equals)] = words[i].substr(equals + 1U);
    }
    return true;
}

namespace {

using Options = std::map<std::string, std::string>;
using Line = VegLine;

struct Taker { // takes options out, so that what is left over is a mistake
    Options& options; std::string& problem;
    bool number(const std::string& key, float& value, float low, float high) {
        const auto it = options.find(key); if (it == options.end()) return true;
        char* end = nullptr; const float v = std::strtof(it->second.c_str(), &end);
        if (end == it->second.c_str() || *end != '\0' || !(v >= low && v <= high)) { std::ostringstream s; s << key << " must be a number from " << low << " to " << high; problem = s.str(); return false; }
        value = v; options.erase(it); return true;
    }
    bool range(const std::string& key, float& a, float& b, float low, float high) {
        const auto it = options.find(key); if (it == options.end()) return true;
        const auto dots = it->second.find("..");
        Options two{{"a", it->second.substr(0, dots)}, {"b", dots == std::string::npos ? it->second : it->second.substr(dots + 2U)}};
        Taker t{two, problem};
        if (!t.number("a", a, low, high) || !t.number("b", b, low, high) || a > b) { problem = key + " must look like 0.8..1.2"; return false; }
        options.erase(it); return true;
    }
    std::string text(const std::string& key, std::string usual) {
        const auto it = options.find(key); if (it == options.end()) return usual;
        std::string v = it->second; options.erase(it); return v;
    }
};

bool is_mineral(const std::string& species) { for (const char* kind : {"gem:", "crystal:", "metal:", "ore:", "specimen:", "vessel:", "glass:"}) if (species.starts_with(kind)) return true; return false; }
struct PlantChoice { PlantSpec spec; float weight{1.0F}; float drawDistance{}, most{-1.0F}; bool shadow{true}; std::size_t group{}; float voxel{-1.0F}, mineral{-1.0F}; PlantGlow glow; std::string glowText; float heat{}, emissivity{}, infrared{-1.0F}; }; // mineral: the same for gem_voxels; voxel: -1 as the field, 0 polygons
struct Placed { PlantChoice choice; float x{}, z{}, turn{}, lift{}, lean{}, scale{1.0F}; int repeat{1}; };
struct Layer { std::string name; sc::LayerParams params; std::vector<PlantChoice> plants; std::string avoid; };

std::vector<std::uint8_t> bytes_of(const tg_pbr_map& map) { return {map.texels, map.texels + static_cast<std::size_t>(map.width) * map.height * 4U}; }

// The ground as an ordinary polygon object: soil maps that tile, tinted by large soft patches.
std::shared_ptr<const CookedPolygonAsset> make_ground(const VegetationField& field, const std::string& soil, float cover, std::uint32_t texels, float tile, Float3 tint, std::uint64_t seed, std::string* error) {
    auto asset = std::make_shared<CookedPolygonAsset>();
    asset->objectId = 0x56454700000001ULL;
    std::vector<std::uint8_t> rough, normal, color; std::uint32_t n = 0U, normalSide = 0U, roughSide = 0U;
    if (auto own = make_soil(soil, texels, tile, static_cast<std::uint32_t>(seed % 100000U))) { // the widest level of each map
        const auto widest = [](const PlantMap& map) { return std::vector<std::uint8_t>(map.texels.begin(), map.texels.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(map.width) * map.height * 4U)); };
        color = widest(own->baseColor); normal = widest(own->normal); rough = widest(own->mask); n = normalSide = roughSide = own->baseColor.width;
    } else {
        tg_ground ground = TG_INIT(tg_ground);
        (void)tg_ground_preset("meadow", &ground);
        ground.density *= cover; ground.metres = tile; ground.seed = static_cast<double>(seed % 100000U);
        if (soil.size() >= sizeof(ground.soil)) { set_error(error, "unknown soil"); return nullptr; }
        std::fill(std::begin(ground.soil), std::end(ground.soil), '\0');
        std::copy(soil.begin(), soil.end(), std::begin(ground.soil));
        tg_pbr_options options = TG_INIT(tg_pbr_options); options.encoding = TG_PBR_RGBA8;
        tg_pbr_material* made = nullptr;
        if (tg_pbr_soil(&ground, texels, &options, &made) != TG_OK) { set_error(error, std::string("soil: ") + tg_pbr_last_error()); return nullptr; }
        const std::unique_ptr<tg_pbr_material, void (*)(tg_pbr_material*)> maps(made, &tg_pbr_destroy);
        rough = bytes_of(maps->mask); normal = bytes_of(maps->normal); color = bytes_of(maps->base_colour); n = maps->base_colour.width; normalSide = maps->normal.width; roughSide = maps->mask.width;
    }
    for (std::size_t i = 0; i < rough.size(); i += 4U) { const auto r = rough[i], ao = rough[i + 1U]; rough[i] = ao; rough[i + 1U] = r; rough[i + 2U] = 0U; rough[i + 3U] = 255U; } // roughness, occlusion -> glTF order: occlusion, roughness, metal
    for (std::size_t i = 3U; i < color.size(); i += 4U) color[i] = 255U;
    asset->images = {{"soil colour", "image/png", n, n, std::move(color)}, {"soil normal", "image/png", normalSide, normalSide, std::move(normal)}, {"soil roughness", "image/png", roughSide, roughSide, std::move(rough)}};
    asset->textures = {{"soil colour", 0U, std::nullopt}, {"soil normal", 1U, std::nullopt}, {"soil roughness", 2U, std::nullopt}};
    VoxelMaterialDefinition material; material.name = "soil"; material.roughness = 1.0F - 0.55F * field.wetness; material.specular = 0.35F;
    PolygonMaterialBinding binding; binding.baseColor.texture = 0U; binding.normal.texture = 1U; binding.metallicRoughness.texture = 2U;
    asset->materials = {material}; asset->materialBindings = {binding};
    const std::uint32_t side = field.gridSize; const float step = field.gridSpacing;
    const auto height = [&](std::int64_t x, std::int64_t z) { x = std::clamp<std::int64_t>(x, 0, side - 1); z = std::clamp<std::int64_t>(z, 0, side - 1); return field.heights[static_cast<std::size_t>(z) * side + static_cast<std::size_t>(x)]; };
    asset->vertices.reserve(static_cast<std::size_t>(side) * side);
    for (std::uint32_t z = 0; z < side; ++z) for (std::uint32_t x = 0; x < side; ++x) {
        PolygonVertex v; const float wx = static_cast<float>(x) * step, wz = static_cast<float>(z) * step;
        v.position = {wx, height(x, z), wz};
        v.normal = unit3({height(static_cast<std::int64_t>(x) - 1, z) - height(x + 1, z), 2.0F * step, height(x, static_cast<std::int64_t>(z) - 1) - height(x, z + 1)});
        const Float3 along = unit3({1.0F, (height(x + 1, z) - height(static_cast<std::int64_t>(x) - 1, z)) / (2.0F * step), 0.0F});
        v.tangent = {along.x, along.y, along.z, 1.0F};
        v.texcoord = {wx / tile, wz / tile};
        const float patch = 0.62F + 0.6F * sc::fbm(seed + 9U, wx * 0.07F, wz * 0.07F, 4), warm = sc::fbm(seed + 21U, wx * 0.031F, wz * 0.031F, 3) - 0.5F;
        v.color = {tint.x * patch * (1.0F + 0.25F * warm), tint.y * patch, tint.z * patch * (1.0F - 0.25F * warm), 1.0F};
        asset->vertices.push_back(v);
    }
    // Nothing grows on walls: steeper than about 45 degrees the ground is bare rock, in beds
    std::vector<std::uint32_t> rock, twin(asset->vertices.size(), 0xFFFFFFFFU);
    const auto bare = [&](std::uint32_t i) {
        if (twin[i] != 0xFFFFFFFFU) return twin[i];
        PolygonVertex v = asset->vertices[i]; const Float3 p = v.position; const float sway = 5.0F * sc::fbm(seed + 31U, p.x / 30.0F, p.z / 30.0F, 3);
        const float bed = sc::fbm(seed + 33U, (p.y + sway) * 0.55F, 3.7F, 4), stain = sc::fbm(seed + 35U, p.x / 7.0F, p.z / 7.0F, 4), t = std::clamp((bed - 0.3F) * 2.2F, 0.0F, 1.0F), k = 0.62F + 0.6F * stain;
        v.color = {k * (0.30F + 0.22F * t), k * (0.26F + 0.18F * t), k * (0.22F + 0.13F * t), 1.0F}; twin[i] = static_cast<std::uint32_t>(asset->vertices.size()); asset->vertices.push_back(v); return twin[i];
    };
    for (std::uint32_t z = 0; z + 1U < side; ++z) for (std::uint32_t x = 0; x + 1U < side; ++x) {
        const std::uint32_t a = z * side + x, b = a + 1U, c = a + side, d = c + 1U;
        std::array<std::uint32_t, 6> own = ((x + z) & 1U) != 0U ? std::array<std::uint32_t, 6>{a, c, b, b, c, d} : std::array<std::uint32_t, 6>{a, c, d, a, d, b};
        const float h[4]{height(x, z), height(x + 1, z), height(x, z + 1), height(x + 1, z + 1)};
        if (std::max({h[0], h[1], h[2], h[3]}) - std::min({h[0], h[1], h[2], h[3]}) > 1.15F * step && step >= 1.0F) for (const std::uint32_t i : own) rock.push_back(bare(i));
        else asset->indices.insert(asset->indices.end(), own.begin(), own.end());
    }
    asset->submeshes = {{"soil", 0U, static_cast<std::uint32_t>(asset->indices.size()), 0U}};
    if (!rock.empty()) {
        VoxelMaterialDefinition stone; stone.name = "rock"; stone.roughness = 0.92F; stone.specular = 0.4F; asset->materials.push_back(stone); asset->materialBindings.push_back({});
        asset->submeshes.push_back({"rock", static_cast<std::uint32_t>(asset->indices.size()), static_cast<std::uint32_t>(rock.size()), 1U}); asset->indices.insert(asset->indices.end(), rock.begin(), rock.end());
    }
    asset->bounds = {asset->vertices.front().position, asset->vertices.front().position};
    for (const auto& v : asset->vertices) {
        asset->bounds.minimum = {std::min(asset->bounds.minimum.x, v.position.x), std::min(asset->bounds.minimum.y, v.position.y), std::min(asset->bounds.minimum.z, v.position.z)};
        asset->bounds.maximum = {std::max(asset->bounds.maximum.x, v.position.x), std::max(asset->bounds.maximum.y, v.position.y), std::max(asset->bounds.maximum.z, v.position.z)};
    }
    asset->contentHash = polygon_asset_content_hash(*asset);
    if (const auto valid = validate_polygon_asset(*asset); !valid) { set_error(error, "ground: " + valid.message); return nullptr; }
    return asset;
}

void take_basis(const float (&b)[9], PlantInstance& to) {
    Float3 x = unit3({b[0], b[1], b[2]}), y = unit3({b[3], b[4], b[5]}), z = unit3({b[6], b[7], b[8]});
    const float trace = x.x + y.y + z.z; float q[4];
    if (trace > 0.0F) { const float s = std::sqrt(trace + 1.0F) * 2.0F; q[3] = 0.25F * s; q[0] = (y.z - z.y) / s; q[1] = (z.x - x.z) / s; q[2] = (x.y - y.x) / s; }
    else if (x.x > y.y && x.x > z.z) { const float s = std::sqrt(1.0F + x.x - y.y - z.z) * 2.0F; q[3] = (y.z - z.y) / s; q[0] = 0.25F * s; q[1] = (y.x + x.y) / s; q[2] = (z.x + x.z) / s; }
    else if (y.y > z.z) { const float s = std::sqrt(1.0F + y.y - x.x - z.z) * 2.0F; q[3] = (z.x - x.z) / s; q[0] = (y.x + x.y) / s; q[1] = 0.25F * s; q[2] = (z.y + y.z) / s; }
    else { const float s = std::sqrt(1.0F + z.z - x.x - y.y) * 2.0F; q[3] = (x.y - y.x) / s; q[0] = (z.x + x.z) / s; q[1] = (z.y + y.z) / s; q[2] = 0.25F * s; }
    to.qx = q[0]; to.qy = q[1]; to.qz = q[2]; to.qw = q[3];
    to.scale = std::sqrt(b[3] * b[3] + b[4] * b[4] + b[5] * b[5]);
}

bool take_light(Taker& take, VegetationLight& light, std::string& problem) {
    float azimuth = light.azimuthDegrees.value_or(-1.0F), height = light.heightDegrees;
    if (!take.number("azimuth", azimuth, -1.0F, 360.0F) || !take.number("height", height, -10.0F, 90.0F) || !take.number("exposure", light.exposure, 0.05F, 16.0F) || !take.number("sun", light.sun, 0.0F, 20.0F) || !take.number("haze", light.haze, 0.0F, 4.0F) ||
        !take.number("fog", light.fog, 0.0F, 4.0F) || !take.number("fog_falloff", light.fogFalloff, 0.0F, 10.0F) || !take.number("fog_base", light.fogBase, -1000.0F, 1000.0F) || !take.number("fog_forward", light.fogForward, -0.9F, 0.9F) || !take.number("mist", light.mist, 0.0F, 4.0F)) return false;
    { std::map<std::string, std::string> own; if (const std::string c = take.text("haze_color", ""); !c.empty()) own["haze_color"] = c; if (!take_color(own, "haze_color", light.hazeColor, &problem)) return false;
      own.clear(); if (const std::string c = take.text("mist_color", ""); !c.empty()) own["mist_color"] = c; if (!take_color(own, "mist_color", light.mistColor, &problem)) return false; }
    { // who looks
        auto& v = light.vision;
        if (const auto it = take.options.find("see"); it != take.options.end()) {
            const auto found = render::find_sight(it->second); if (!found) { take.problem = "see is one of " + render::sight_names(); return false; }
            v.sight = *found; take.options.erase(it);
        }
        if (!take.number("ir_lamp", v.lamp, 0.0F, 100.0F) || !take.number("ir_cone", v.lampConeDegrees, 2.0F, 89.0F) || !take.number("ir_reach", v.lampReachMeters, 0.1F, 500.0F) || !take.number("gain", v.gain, 0.01F, 10000.0F) || !take.number("grain", v.grain, 0.0F, 10.0F) ||
            !take.number("air", v.airCelsius, -90.0F, 90.0F) || !take.number("sun_heat", v.sunCelsius, 0.0F, 80.0F) || !take.number("sky_heat", v.skyCelsius, -100.0F, 60.0F) || !take.number("heat_low", v.lowCelsius, -100.0F, 3000.0F) || !take.number("heat_high", v.highCelsius, -100.0F, 3000.0F)) return false;
    }
    { // which light, and its lamp
        if (const auto it = take.options.find("kind"); it != take.options.end()) { const auto found = render::find_light_kind(it->second); if (!found) { take.problem = "kind is one of " + render::light_kind_names(); return false; } light.kind = *found; take.options.erase(it); }
        auto& l = light.lamp; if (take.options.contains("lamp_x") || take.options.contains("lamp_z") || take.options.contains("lamp_height")) l.atEye = false;
        if (!take.number("level", light.level, 0.0F, 1000.0F) || !take.number("white", light.whiteKelvin, 0.0F, 20000.0F) || !take.number("fill", light.fill, 0.0F, 50.0F) || !take.number("night_blue", light.nightBlue, 0.0F, 1.0F) || !take.number("stars", light.stars, 0.0F, 100.0F) ||
            !take.number("lamp_x", l.place.x, -2000.0F, 2000.0F) || !take.number("lamp_height", l.place.y, -100.0F, 2000.0F) || !take.number("lamp_z", l.place.z, -2000.0F, 2000.0F) || !take.number("lamp_right", l.beside.x, -100.0F, 100.0F) || !take.number("lamp_up", l.beside.y, -100.0F, 100.0F) || !take.number("lamp_ahead", l.beside.z, -100.0F, 100.0F) ||
            !take.number("lamp_turn", l.turnDegrees, -360.0F, 360.0F) || !take.number("lamp_tilt", l.tiltDegrees, -90.0F, 90.0F) || !take.number("lamp_cone", l.coneDegrees, 0.0F, 180.0F) || !take.number("lamp_reach", l.reachMeters, 0.0F, 500.0F) || !take.number("lamp_size", l.radiusMeters, 0.0F, 5.0F) || !take.number("kelvin", l.kelvin, 0.0F, 20000.0F)) return false;
    }
    for (std::size_t i = 0; i < light.moreLamps.size(); ++i) { // lamp2=candle lamp2_x= ...
        auto& m = light.moreLamps[i]; const std::string own = "lamp" + std::to_string(i + 2U); const std::string kind = take.text(own.c_str(), ""); if (kind.empty()) continue;
        const auto found = render::find_light_kind(kind); if (!found || *found < RenderEnvironment::LightKind::Led || *found > RenderEnvironment::LightKind::Candle) { take.problem = own + " is led, limelight, incandescent or candle"; return false; }
        m.kind = *found; auto& l = m.lamp; l.atEye = false; const auto dial = [&](const char* name, float& v, float lo, float hi) { return take.number((own + name).c_str(), v, lo, hi); };
        if (!dial("_x", l.place.x, -2000.0F, 2000.0F) || !dial("_height", l.place.y, -100.0F, 2000.0F) || !dial("_z", l.place.z, -2000.0F, 2000.0F) || !dial("_level", m.level, 0.0F, 1000.0F) || !dial("_turn", l.turnDegrees, -360.0F, 360.0F) || !dial("_tilt", l.tiltDegrees, -90.0F, 90.0F) ||
            !dial("_cone", l.coneDegrees, 0.0F, 180.0F) || !dial("_reach", l.reachMeters, 0.0F, 500.0F) || !dial("_size", l.radiusMeters, 0.0F, 5.0F) || !dial("_kelvin", l.kelvin, 0.0F, 20000.0F)) return false;
    }
    { // shadows; a view keeps what the light line said
        const std::string filter = take.text("shadow_filter", light.shadowFilter == RenderEnvironment::ShadowFilter::Pcf ? "pcf" : "pcss"); if (filter != "pcf" && filter != "pcss") { take.problem = "shadow_filter is pcf or pcss"; return false; }
        light.shadowFilter = filter == "pcf" ? RenderEnvironment::ShadowFilter::Pcf : RenderEnvironment::ShadowFilter::Pcss;
        float taps = static_cast<float>(light.shadowTaps); if (!take.number("shadow_taps", taps, 0.0F, 64.0F) || !take.number("contact_shadows", light.contactMeters, 0.0F, 10.0F) || !take.number("sun_size", light.sunSize, 0.0F, 14.0F) || !take.number("shadow_distance", light.shadowMeters, 0.0F, 2000.0F)) return false;
        if (light.shadowMeters > 0.0F && light.shadowMeters < 0.5F) { take.problem = "shadow_distance is 0 or at least 0.5"; return false; }
        const std::string maps = take.text("shadow_maps", light.shadowMaps ? "on" : "off"); if (maps != "on" && maps != "off") { take.problem = "shadow_maps is on or off"; return false; }
        light.shadowMaps = maps == "on";
        const std::string pages = take.text("virtual_shadows", light.virtualShadows ? "on" : "off"); if (pages != "on" && pages != "off") { take.problem = "virtual_shadows is on or off"; return false; }
        light.virtualShadows = pages == "on"; if (!take.number("virtual_detail", light.virtualDetail, 0.25F, 16.0F)) return false;
        if (!take.number("field_shadows", light.fieldMeters, 0.0F, 2000.0F) || !take.number("field_cell", light.fieldCell, 0.005F, 5.0F) || !take.number("blob_shadows", light.blobs, 0.0F, 1.0F) || !take.number("planar_shadows", light.planar, 0.0F, 1.0F) || !take.number("planar_height", light.planarHeight, -1000.0F, 1000.0F) || !take.number("light_probes", light.probeMeters, 0.0F, 100.0F) || !take.number("probe_bounces", light.probeBounces, 1.0F, 16.0F)) return false;
        for (const auto& [name, on] : {std::pair<const char*, bool*>{"stencil_shadows", &light.stencilShadows}, {"ray_traced_shadows", &light.rayShadows}}) {
            const std::string word = take.text(name, *on ? "on" : "off"); if (word != "on" && word != "off") { take.problem = std::string(name) + " is on or off"; return false; }
            *on = word == "on";
        }
        if (!take.number("gem_light", light.gemLight, 0.0F, 8.0F) || !take.number("gem_light_texels", light.gemTexels, 0.0F, 1024.0F)) return false;
        if (light.gemTexels > 0.0F && light.gemTexels < 64.0F) { take.problem = "gem_light_texels is 0 or at least 64"; return false; }
        if (!take.number("shadow_rays", light.shadowRays, 1.0F, 64.0F) || !take.number("baked_shadows", light.bakedCell, 0.0F, 100.0F) || !take.number("baked_corners", light.bakedCorners, 0.0F, 1.0F)) return false;
        if (light.bakedCell > 0.0F && light.bakedCell < 0.002F) { take.problem = "baked_shadows is 0 or at least 0.002"; return false; }
        light.shadowTaps = taps < 0.5F ? 0U : static_cast<std::uint32_t>(std::clamp(taps, 4.0F, 64.0F));
    }
    { // clouds and rain; a view keeps what the light line said
        const auto sky = find_weather_sky(take.text("weather", weather_sky_name(light.weather.sky))); if (!sky) { take.problem = "weather is none or a sky of docs/WEATHER_RENDERING.md"; return false; }
        light.weather.sky = *sky;
        for (const WeatherDial& dial : kWeatherDials) if (!take.number((std::string("weather_") + dial.name).c_str(), light.weather.*dial.value, dial.low, dial.high)) return false;
        if (!take.number("cloud_steps", light.cloudSteps, 0.0F, 256.0F)) return false;
        if (light.cloudSteps > 0.0F && light.cloudSteps < 4.0F) { take.problem = "cloud_steps is 0 or at least 4"; return false; }
    }
    { // the black light
        auto& u = light.uv; const bool stands = take.options.contains("uv_x") || take.options.contains("uv_z") || take.options.contains("uv_height"); if (stands) u.atEye = false;
        if (!take.number("uv", u.strength, 0.0F, 100.0F) || !take.number("uv_x", u.place.x, -2000.0F, 2000.0F) || !take.number("uv_height", u.place.y, -100.0F, 2000.0F) || !take.number("uv_z", u.place.z, -2000.0F, 2000.0F) || !take.number("uv_turn", u.turnDegrees, -360.0F, 360.0F) ||
            !take.number("uv_tilt", u.tiltDegrees, -90.0F, 90.0F) || !take.number("uv_cone", u.coneDegrees, 2.0F, 180.0F) || !take.number("uv_reach", u.reachMeters, 0.05F, 500.0F) || !take.number("uv_violet", u.violet, 0.0F, 1.0F) || !take.number("uv_short", u.shortwave, 0.0F, 1.0F) ||
            !take.number("uv_off", u.offSeconds, -1.0F, 86400.0F) || !take.number("dark", light.dark, 0.0F, 1.0F) || !take.number("room_lamps", light.roomLamps, 0.0F, 4.0F)) return false;
    }
    if (azimuth >= 0.0F) { light.azimuthDegrees = azimuth; light.heightDegrees = height; }
    const std::string sky = take.text("sky", light.physicalSky ? "physical" : light.jewel ? "jewel" : light.lightBox ? "lightbox" : light.studio ? "studio" : light.cave ? "cave" : "scene");
    if (sky != "physical" && sky != "scene" && sky != "studio" && sky != "jewel" && sky != "lightbox" && sky != "cave") { problem = "sky is physical, scene, studio, jewel, lightbox or cave"; return false; }
    light.physicalSky = sky == "physical"; light.jewel = sky == "jewel"; light.lightBox = sky == "lightbox"; light.studio = sky == "studio" || light.jewel || light.lightBox; light.cave = sky == "cave";
    return true;
}

} // namespace

// What glows how: docs/MINERAL_VALUES.md
struct GlowMineral { const char* name; Float3 longwave, shortwave; float after; };
constexpr GlowMineral kGlowMinerals[] = {
    {"calcite", {1.00F, 0.16F, 0.36F}, {0.14F, 0.34F, 1.00F}, 0.6F}, {"red-calcite", {0.75F, 0.07F, 0.05F}, {1.00F, 0.09F, 0.04F}, 0.2F}, {"dripstone", {1.00F, 0.90F, 0.68F}, {0.62F, 0.80F, 1.00F}, 1.5F},
    {"willemite", {0.09F, 1.00F, 0.15F}, {0.08F, 1.00F, 0.13F}, 1.0F}, {"fluorite", {0.20F, 0.13F, 1.00F}, {0.20F, 0.13F, 1.00F}, 0.3F}, {"scheelite", {0.02F, 0.03F, 0.05F}, {0.24F, 0.55F, 1.00F}, 0.0F},
    {"ruby", {1.00F, 0.02F, 0.04F}, {0.25F, 0.01F, 0.01F}, 0.0F}, {"autunite", {0.42F, 1.00F, 0.05F}, {0.42F, 1.00F, 0.05F}, 0.0F}, {"adamite", {0.20F, 1.00F, 0.14F}, {0.20F, 1.00F, 0.14F}, 0.0F}, {"sphalerite", {1.00F, 0.36F, 0.03F}, {0.30F, 0.10F, 0.01F}, 0.5F}, {"none", {}, {}, 0.0F}};
// Cut stones. The colours follow what gem books say of most stones of the kind; single stones differ, and iron puts the glow out.
constexpr GlowMineral kGlowGems[] = {
    {"diamond", {0.10F, 0.24F, 0.80F}, {0.04F, 0.09F, 0.28F}, 0.3F}, {"ruby", {1.00F, 0.02F, 0.05F}, {0.35F, 0.01F, 0.02F}, 0.0F}, {"star-ruby", {0.80F, 0.015F, 0.04F}, {0.28F, 0.01F, 0.015F}, 0.0F}, {"pink-sapphire", {0.95F, 0.07F, 0.09F}, {0.30F, 0.02F, 0.03F}, 0.0F},
    {"yellow-sapphire", {0.45F, 0.20F, 0.04F}, {0.10F, 0.05F, 0.01F}, 0.0F}, {"spinel", {0.90F, 0.02F, 0.03F}, {0.20F, 0.01F, 0.01F}, 0.0F}, {"alexandrite", {0.40F, 0.01F, 0.02F}, {0.35F, 0.01F, 0.02F}, 0.0F}, {"emerald", {0.14F, 0.005F, 0.01F}, {0.04F, 0.0F, 0.0F}, 0.0F},
    {"zircon", {0.60F, 0.28F, 0.03F}, {0.75F, 0.45F, 0.05F}, 0.0F}, {"kunzite", {0.95F, 0.33F, 0.10F}, {0.40F, 0.13F, 0.05F}, 0.8F}, {"morganite", {0.12F, 0.05F, 0.16F}, {0.08F, 0.03F, 0.10F}, 0.0F}, {"topaz", {0.15F, 0.13F, 0.03F}, {0.05F, 0.05F, 0.03F}, 0.0F},
    {"white-opal", {0.45F, 0.60F, 0.85F}, {0.35F, 0.50F, 0.65F}, 2.0F}, {"crystal-opal", {0.30F, 0.45F, 0.70F}, {0.25F, 0.36F, 0.50F}, 2.0F}, {"fire-opal", {0.10F, 0.09F, 0.03F}, {0.08F, 0.09F, 0.03F}, 0.3F}, {"moonstone", {0.05F, 0.09F, 0.22F}, {0.16F, 0.07F, 0.04F}, 0.0F}};
// Takes the uv_ settings out of a thing's own.
bool take_glow(const std::string& species, std::map<std::string, std::string>& settings, PlantGlow& glow, std::string& text, std::string& problem) {
    const auto find = [](std::string_view name) -> const GlowMineral* { for (const GlowMineral& m : kGlowMinerals) if (name == m.name) return &m; return nullptr; };
    const auto pick = [&](const char* key, Float3& longwave, Float3* shortwave, float* after) {
        const auto at = settings.find(key); if (at == settings.end()) return true;
        if (const GlowMineral* m = find(at->second)) { longwave = m->longwave; if (shortwave) *shortwave = m->shortwave; if (after) *after = m->after; settings.erase(at); return true; }
        if (!at->second.starts_with('#')) { problem = std::string(key) + " is a colour like #40ff60 or one of"; for (const GlowMineral& m : kGlowMinerals) problem += std::string(" ") + m.name; return false; }
        std::map<std::string, std::string> own{{key, at->second}}; if (!take_color(own, key, longwave, &problem)) return false; if (shortwave) *shortwave = longwave; settings.erase(at); return true;
    };
    for (const auto& [k, v] : settings) if (k.starts_with("uv_")) text += k + "=" + v + " ";
    if (species.starts_with("cave:")) { const GlowMineral& m = *find("dripstone"); glow.color = m.longwave; glow.shortColor = m.shortwave; glow.afterSeconds = m.after; glow.paleOnly = true; }
    if (species.starts_with("gem:")) { glow.crystalAfter = 0.0F; for (const GlowMineral& m : kGlowGems) if (species.substr(4U) == m.name) { glow.crystal = m.longwave; glow.crystalShort = m.shortwave; glow.crystalAfter = m.after; } }
    if (settings.contains("uv_crystals")) { glow.crystalAfter = 0.0F; if (!pick("uv_crystals", glow.crystal, &glow.crystalShort, &glow.crystalAfter)) return false; }
    float pale = glow.paleOnly ? 1.0F : 0.0F, after = -1.0F;
    if (!pick("uv_color", glow.color, &glow.shortColor, &glow.afterSeconds) || !pick("uv_short_color", glow.shortColor, nullptr, nullptr)) return false;
    if (settings.contains("uv_seam") || settings.contains("uv_spot")) glow.patchMeters = 0.5F;
    if (!pick("uv_seam", glow.seam, nullptr, nullptr)) return false;
    glow.spot = glow.seam; if (!pick("uv_spot", glow.spot, nullptr, nullptr)) return false;
    if (!take_number(settings, "uv_glow", glow.strength, 0.0F, 20.0F, &problem) || !take_number(settings, "uv_patch", glow.patchMeters, 0.01F, 50.0F, &problem) || !take_number(settings, "uv_share", glow.share, 0.0F, 1.0F, &problem) ||
        !take_number(settings, "uv_after", after, 0.0F, 3600.0F, &problem) || !take_number(settings, "uv_pale", pale, 0.0F, 1.0F, &problem)) return false;
    if (after >= 0.0F) { glow.afterSeconds = after; if (glow.crystalAfter >= 0.0F) glow.crystalAfter = after; }
    glow.paleOnly = pale > 0.5F; return true;
}

float VegetationField::height_at(float worldX, float worldZ) const noexcept {
    if (gridSize < 2U) return origin.y;
    const float x = std::clamp((worldX - origin.x) / gridSpacing, 0.0F, static_cast<float>(gridSize) - 1.001F), z = std::clamp((worldZ - origin.z) / gridSpacing, 0.0F, static_cast<float>(gridSize) - 1.001F);
    const auto ix = static_cast<std::size_t>(x), iz = static_cast<std::size_t>(z);
    const float fx = x - static_cast<float>(ix), fz = z - static_cast<float>(iz);
    const auto h = [&](std::size_t a, std::size_t b) { return heights[b * gridSize + a]; };
    return origin.y + (h(ix, iz) * (1.0F - fx) + h(ix + 1U, iz) * fx) * (1.0F - fz) + (h(ix, iz + 1U) * (1.0F - fx) + h(ix + 1U, iz + 1U) * fx) * fz;
}

std::unique_ptr<VegetationField> load_vegetation(std::string_view text, std::optional<PlantQuality> wanted, std::string* error) {
    auto field = std::make_unique<VegetationField>();
    std::vector<Layer> layers; std::vector<Placed> places;
    struct Fitted { std::size_t view{}; float fit{0.85F}, from{}, above{12.0F}; }; std::vector<Fitted> fitted; // views that look at whatever has grown
    float seed = 1.0F, size = 96.0F, spacing = 1.0F, voxel = 0.0F, mineral = 0.0F, hills = 3.0F, hillSize = 60.0F, tile = 3.0F, rough = 0.12F, shade = 1.0F, clearing = 0.0F, cover = -1.0F;
    float most = 0.0F; // thousands of triangles of a plant close by; 0: as they grow
    std::string soil = "loam", problem;
    Float3 tint{1.0F, 1.0F, 1.0F};
    bool ground = true, header = false;
    LandShape land;
    int number = 0;
    const auto fail = [&](const std::string& why) { set_error(error, ".veg line " + std::to_string(number) + ": " + why); return nullptr; };

    for (std::size_t at = 0; at < text.size();) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        std::string_view row = text.substr(at, end - at); at = end + 1U; ++number;
        if (!row.empty() && row.back() == '\r') row.remove_suffix(1U);
        Line line;
        if (!split_veg_line(row, number, line, problem)) return fail(problem);
        if (line.word.empty()) continue;
        if (!header) { if (line.word != "DVE_VEGETATION" || line.name != "1") return fail("the first line must be: DVE_VEGETATION 1"); header = true; continue; }
        Taker take{line.options, problem};
        bool ok = true;
        if (line.word == "field") {
            ok = take.number("seed", seed, 0.0F, 999999.0F) && take.number("size", size, 4.0F, 2048.0F) && take.number("spacing", spacing, 0.25F, 8.0F) &&
                 take.number("detail", field->detail, 0.1F, 8.0F) && take.number("most", most, 0.0F, 100000.0F) && take.number("leaf_light", field->leafLight, 0.0F, 3.0F) && take.number("voxels", voxel, 0.0F, 1.0F) && take.number("gem_voxels", mineral, 0.0F, 1.0F) && take.number("wetness", field->wetness, 0.0F, 1.0F) && take.number("rain", field->rain, 0.0F, 1.0F) && take.number("season", field->season, 0.0F, 1.0F);
            const std::string quality = take.text("quality", "game");
            if (quality != "game" && quality != "film") return fail("quality is game or film");
            field->quality = quality == "film" ? PlantQuality::Film : PlantQuality::Game;
        } else if (line.word == "wind") {
            float degrees = field->wind.directionRadians * 57.29578F;
            ok = take.number("speed", field->wind.speed, 0.0F, 40.0F) && take.number("gust", field->wind.gust, 0.0F, 1.0F) && take.number("direction", degrees, 0.0F, 360.0F);
            field->wind.directionRadians = degrees / 57.29578F;
        } else if (line.word == "light") {
            ok = take_light(take, field->light, problem);
        } else if (line.word == "ground") {
            ground = line.name != "none";
            soil = take.text("soil", soil);
            ok = take.number("hills", hills, 0.0F, 200.0F) && take.number("hill_size", hillSize, 2.0F, 2000.0F) && take.number("bumps", rough, 0.0F, 5.0F) && take.number("tile", tile, 0.5F, 50.0F) && take.number("clearing", clearing, 0.0F, 500.0F) &&
                 take.number("shade", shade, 0.05F, 3.0F) && take.number("cover", cover, 0.0F, 1.0F) && take.number("red", tint.x, 0.0F, 3.0F) && take.number("green", tint.y, 0.0F, 3.0F) && take.number("blue", tint.z, 0.0F, 3.0F);
        } else if (line.word == "valley") {
            LandValley v; ok = take.number("x", v.x, -2000.0F, 2000.0F) && take.number("width", v.width, 0.0F, 2000.0F) && take.number("slope", v.slope, 1.0F, 2000.0F) && take.number("rise", v.rise, 0.0F, 500.0F) && take.number("bend", v.bend, -1000.0F, 1000.0F) &&
                take.number("wave", v.wave, 20.0F, 10000.0F) && take.number("floor", v.floor, -200.0F, 200.0F) && take.number("bumps", v.bumps, 0.0F, 1.0F); land.valleys.push_back(v);
        } else if (line.word == "river") {
            LandRiver r; ok = take.number("x", r.x, -2000.0F, 2000.0F) && take.number("width", r.width, 0.5F, 500.0F) && take.number("depth", r.depth, 0.0F, 50.0F) && take.number("bank", r.bank, 0.5F, 500.0F) && take.number("bend", r.bend, -1000.0F, 1000.0F) &&
                take.number("wave", r.wave, 20.0F, 10000.0F) && take.number("level", r.level, -200.0F, 200.0F);
            for (const auto& [key, to] : {std::pair{"shallow", &r.shallow}, std::pair{"deep", &r.deep}}) { std::map<std::string, std::string> own; if (const std::string c = take.text(key, ""); !c.empty()) own[key] = c; ok = ok && take_color(own, key, *to, &problem); }
            land.rivers.push_back(r);
        } else if (line.word == "mesa") {
            LandMesa m; ok = take.number("x", m.x, -2000.0F, 2000.0F) && take.number("z", m.z, -2000.0F, 2000.0F) && take.number("radius", m.radius, 1.0F, 2000.0F) && take.number("height", m.height, -200.0F, 500.0F) && take.number("edge", m.edge, 0.5F, 1000.0F) && take.number("rough", m.rough, 0.0F, 1.0F);
            land.mesas.push_back(m);
        } else if (line.word == "waterfall") {
            LandFall w; ok = take.number("x", w.x, -2000.0F, 2000.0F) && take.number("z", w.z, -2000.0F, 2000.0F) && take.number("toward", w.toward, -360.0F, 360.0F) && take.number("width", w.width, 0.5F, 100.0F) && take.number("voxels", w.voxel, 0.0F, 4.0F);
            land.falls.push_back(w);
        } else if (line.word == "layer") {
            if (line.name.empty()) return fail("a layer needs a name");
            Layer layer; layer.name = line.name; sc::LayerParams& p = layer.params; p.name = line.name;
            float tilt = 2.0F, clumps = 0.0F, clumpRadius = 3.0F, clumpSpacing = 12.0F, threshold = -1.0F, patch = 20.0F, own = -1.0F, dense = 0.0F;
            p.scale_min = 0.85F; p.scale_max = 1.15F; p.footprint = 0.2F; p.slope_max = 45.0F; p.color_variation = 0.25F;
            ok = take.number("density", p.density, 0.0F, 200.0F) && take.number("spacing", p.min_spacing, 0.0F, 200.0F) && take.number("footprint", p.footprint, 0.0F, 50.0F) &&
                 take.number("canopy", p.canopy, 0.0F, 50.0F) && take.range("scale", p.scale_min, p.scale_max, 0.05F, 10.0F) && take.range("slope", p.slope_min, p.slope_max, 0.0F, 90.0F) &&
                 take.range("height", p.height_min, p.height_max, -10000.0F, 10000.0F) && take.number("tilt", tilt, 0.0F, 90.0F) && take.number("align", p.align_to_normal, 0.0F, 1.0F) && take.number("sink", p.sink, -5.0F, 5.0F) &&
                 take.number("clumps", clumps, 0.0F, 1.0F) && take.number("clump_radius", clumpRadius, 0.05F, 200.0F) && take.number("clump_spacing", clumpSpacing, 0.1F, 500.0F) &&
                 take.number("patches", threshold, 0.0F, 1.0F) && take.number("patch_size", patch, 0.5F, 1000.0F) && take.number("tints", p.color_variation, 0.0F, 1.0F) && take.number("seed", own, 0.0F, 999999.0F) && take.number("fast", dense, 0.0F, 1.0F);
            p.tilt_max = tilt / 57.29578F; p.clump_amount = clumps; p.clump_radius = clumpRadius; p.clump_spacing = clumpSpacing;
            if (threshold >= 0.0F) { p.noise_enabled = true; p.noise_threshold = threshold; p.noise_freq = 1.0F / patch; p.noise_softness = 0.12F; }
            p.use_raster = dense > 0.5F || p.density > 0.5F; p.raster_res = 0.25F;
            p.seed = static_cast<std::uint64_t>(own >= 0.0F ? own : seed) * 1000003ULL + layers.size() * 7919ULL + 17ULL;
            layer.avoid = take.text("avoid", "");
            layers.push_back(std::move(layer));
        } else if (line.word == "plant") {
            if (layers.empty()) return fail("a plant must follow a layer");
            if (line.name.empty()) return fail("a plant needs a species");
            PlantChoice choice; choice.spec.species = line.name;
            float variants = 1.0F, first = 1.0F, shadow = 1.0F;
            ok = take.number("weight", choice.weight, 0.0F, 1000.0F) && take.number("height", choice.spec.heightMeters, 0.01F, 100.0F) && take.number("variants", variants, 1.0F, 16.0F) &&
                 take.number("seed", first, 0.0F, 999999.0F) && take.number("distance", choice.drawDistance, 0.0F, 10000.0F) && take.number("most", choice.most, 0.0F, 100000.0F) && take.number("voxels", choice.voxel, 0.0F, 1.0F) && take.number("gem_voxels", choice.mineral, 0.0F, 1.0F) && take.number("heat", choice.heat, -300.0F, 3000.0F) && take.number("gives_heat", choice.emissivity, 0.0F, 1.0F) && take.number("infrared", choice.infrared, -1.0F, 1.0F) && take.number("shadow", shadow, 0.0F, 1.0F);
            choice.shadow = shadow > 0.5F; if (ok && choice.mineral >= 0.0F && !is_mineral(line.name)) return fail("gem_voxels is for gems and minerals (gem:, crystal:, metal:, ore:, specimen:); others take voxels");
            if (ok && !take_glow(choice.spec.species, line.options, choice.glow, choice.glowText, problem)) return fail(problem);
            choice.spec.settings = line.options; line.options.clear(); // the rest are the generator's own settings
            choice.weight /= std::floor(variants);
            for (int v = 0; v < static_cast<int>(variants); ++v) { choice.spec.seed = static_cast<std::uint32_t>(first) + static_cast<std::uint32_t>(v); layers.back().plants.push_back(choice); }
        } else if (line.word == "place") { // one plant at one spot
            if (line.name.empty()) return fail("a place needs a species");
            Placed one; one.choice.spec.species = line.name; float first = 1.0F, shadow = 1.0F, repeat = 1.0F;
            ok = take.number("x", one.x, -2000.0F, 2000.0F) && take.number("z", one.z, -2000.0F, 2000.0F) && take.number("turn", one.turn, -360.0F, 360.0F) && take.number("lift", one.lift, -10.0F, 100.0F) && take.number("lean", one.lean, -180.0F, 180.0F) &&
                 take.number("scale", one.scale, 0.01F, 100.0F) && take.number("most", one.choice.most, 0.0F, 100000.0F) && take.number("heat", one.choice.heat, -300.0F, 3000.0F) && take.number("gives_heat", one.choice.emissivity, 0.0F, 1.0F) && take.number("infrared", one.choice.infrared, -1.0F, 1.0F) && take.number("height", one.choice.spec.heightMeters, 0.01F, 100.0F) && take.number("seed", first, 0.0F, 999999.0F) && take.number("distance", one.choice.drawDistance, 0.0F, 10000.0F) && take.number("voxels", one.choice.voxel, 0.0F, 1.0F) && take.number("gem_voxels", one.choice.mineral, 0.0F, 1.0F) && take.number("shadow", shadow, 0.0F, 1.0F) && take.number("repeat", repeat, 1.0F, 64.0F);
            one.repeat = static_cast<int>(repeat); if (one.repeat > 1 && !line.name.starts_with("soil:") && !line.name.starts_with("bank:") && !line.name.starts_with("preset:")) return fail("only squares of soil and banks repeat");
            if (ok && !take_glow(one.choice.spec.species, line.options, one.choice.glow, one.choice.glowText, problem)) return fail(problem);
            if (ok && one.choice.mineral >= 0.0F && !is_mineral(line.name)) return fail("gem_voxels is for gems and minerals (gem:, crystal:, metal:, ore:, specimen:); others take voxels");
            one.choice.shadow = shadow > 0.5F; one.choice.spec.seed = static_cast<std::uint32_t>(first); one.choice.spec.settings = line.options; line.options.clear();
            places.push_back(std::move(one));
        } else if (line.word == "view") {
            VegetationViewpoint v; v.name = line.name.empty() ? "view " + std::to_string(field->viewpoints.size() + 1U) : line.name;
            float degrees = 40.0F; v.position.y = 1.65F; v.target.y = 1.65F;   // heights are above the ground
            ok = take.number("x", v.position.x, -2000.0F, 2000.0F) && take.number("z", v.position.z, -2000.0F, 2000.0F) && take.number("eye", v.position.y, 0.0F, 2000.0F) &&
                 take.number("to_x", v.target.x, -2000.0F, 2000.0F) && take.number("to_z", v.target.z, -2000.0F, 2000.0F) && take.number("to_eye", v.target.y, -100.0F, 2000.0F) && take.number("fov", degrees, 2.0F, 120.0F);
            v.light = field->light; ok = ok && take_light(take, v.light, problem);
            if (line.options.contains("fit")) { // the camera steps back until everything placed fills this share of the picture
                Fitted f; f.view = field->viewpoints.size(); ok = ok && take.number("fit", f.fit, 0.05F, 4.0F) && take.number("from", f.from, -360.0F, 360.0F) && take.number("above", f.above, -89.0F, 89.0F); fitted.push_back(f);
            }
            v.verticalFieldOfViewRadians = degrees / 57.29578F; field->viewpoints.push_back(std::move(v));
        } else return fail("'" + line.word + "' is not known: field, wind, light, ground, valley, river, mesa, waterfall, layer, plant, place or view");
        if (!ok) return fail(problem);
        if (!line.options.empty()) return fail("'" + line.options.begin()->first + "' is not a setting of " + line.word);
    }
    if (!header) { set_error(error, "the .veg file is empty"); return nullptr; }
    if (!ground && !land.empty()) { set_error(error, "valley, river, mesa and waterfall shape the ground, so they need one: take out 'ground none'"); return nullptr; }
    if (wanted) field->quality = *wanted;

    // Ground
    field->gridSpacing = spacing;
    field->gridSize = static_cast<std::uint32_t>(std::ceil(size / spacing)) + 1U;
    // The scatter code reads whole square regions
    const std::uint32_t region = std::max(32U, (field->gridSize + 31U) / 32U * 32U);
    field->origin = {-0.5F * size, 0.0F, -0.5F * size};
    const auto groundSeed = static_cast<std::uint64_t>(seed) + 1ULL;
    land.seed = groundSeed;
    const auto height = [&](float x, float z) {
        if (!ground) return 0.0F;
        const float large = sc::fbm(groundSeed, x / hillSize, z / hillSize, 5) - 0.5F, small = sc::fbm(groundSeed + 5U, x * 0.45F, z * 0.45F, 3) - 0.5F;
        const float cx = x - 0.5F * size, cz = z - 0.5F * size, flat = clearing > 0.0F ? std::clamp((std::sqrt(cx * cx + cz * cz) - clearing) / std::max(clearing, 1.0F), 0.0F, 1.0F) : 1.0F;
        const float own = 2.0F * hills * large * (flat * flat * (3.0F - 2.0F * flat));
        return (land.empty() ? own : land.height(cx, cz, own)) + rough * small;
    };
    field->heights.resize(static_cast<std::size_t>(field->gridSize) * field->gridSize);
    // A big landscape has a few hundred thousand points, each on its own, so every core takes rows of them
    const auto every_row = [](std::uint32_t rows, const auto& fill) {
        std::atomic<std::uint32_t> next{0U};
        const auto work = [&] { for (std::uint32_t z = next++; z < rows; z = next++) fill(z); };
        std::vector<std::jthread> workers;
        for (unsigned i = 1U; i < std::min(std::max(1U, std::thread::hardware_concurrency()), 16U); ++i) workers.emplace_back(work);
        work();
    };
    every_row(field->gridSize, [&](std::uint32_t z) {
        for (std::uint32_t x = 0; x < field->gridSize; ++x) field->heights[static_cast<std::size_t>(z) * field->gridSize + x] = height(static_cast<float>(x) * spacing, static_cast<float>(z) * spacing);
    });
    std::vector<float> regionHeights(static_cast<std::size_t>(region) * region); std::vector<std::uint32_t> control(regionHeights.size(), 1U << 27U);
    every_row(region, [&](std::uint32_t z) { // the same points as above, and a margin beyond them
        for (std::uint32_t x = 0; x < region; ++x)
            regionHeights[static_cast<std::size_t>(z) * region + x] = x < field->gridSize && z < field->gridSize
                ? field->heights[static_cast<std::size_t>(z) * field->gridSize + x]
                : height(static_cast<float>(x) * spacing, static_cast<float>(z) * spacing);
    });
    // Plants grow side by side, each on one thread
    std::vector<PlantChoice*> choices;
    for (Layer& layer : layers) {
        if (layer.plants.empty()) { set_error(error, "layer '" + layer.name + "' has no plants"); return nullptr; }
        for (PlantChoice& c : layer.plants) { c.group = choices.size(); choices.push_back(&c); layer.params.mesh_ids.push_back(static_cast<int>(c.group)); layer.params.mesh_weights.push_back(c.weight); }
    }
    // The same plant with the same seed and dials grows once, however often it is placed
    const auto shares = [](const std::string& species) { if (species.find(':') == std::string::npos) return true; for (const char* kind : {"orchard:", "wild:", "woodland:", "cork:", "bush:", "flower:", "crop:", "desert:", "sea:", "grass:", "fruit:", "vegetable:", "nut:"}) if (species.starts_with(kind)) return true; return false; };
    const std::size_t scattered = choices.size();
    if (field->light.azimuthDegrees) for (Placed& p : places) { // glass that throws a picture is made for the light it stands in
        std::string species = p.choice.spec.species; if (species.starts_with("preset:")) if (const auto known = plant_preset(species)) species = known->spec.species;
        if (!species.starts_with("glass:")) continue; float own = std::fmod(*field->light.azimuthDegrees + p.turn, 360.0F); if (own < 0.0F) own += 360.0F;
        p.choice.spec.settings.try_emplace("sun_azimuth", std::to_string(own)); p.choice.spec.settings.try_emplace("sun_height", std::to_string(field->light.heightDegrees));
    }
    for (Placed& p : places) {
        const PlantChoice& c = p.choice; std::size_t twin = choices.size(); if (shares(c.spec.species)) for (std::size_t i = scattered; i < choices.size() && twin == choices.size(); ++i) { const PlantChoice& o = *choices[i]; if (o.spec.species == c.spec.species && o.spec.seed == c.spec.seed && o.spec.heightMeters == c.spec.heightMeters && o.spec.settings == c.spec.settings && o.glowText == c.glowText && o.heat == c.heat && o.emissivity == c.emissivity && o.infrared == c.infrared && o.voxel == c.voxel && o.mineral == c.mineral && o.shadow == c.shadow && o.drawDistance == c.drawDistance && o.most == c.most) twin = i; }
        p.choice.group = twin; if (twin == choices.size()) choices.push_back(&p.choice);
    }
    if (choices.empty()) { set_error(error, "nothing is planted: add a layer with plants, or a place"); return nullptr; }
    field->groups.resize(choices.size());
    // Own cubes of gems and minerals: all of them together get so many outer faces (about 150 bytes each on the graphics card), shared by the copies. How often a layer places one is not known yet
    const auto mineral_cube = [&](const PlantChoice& c) { return !is_mineral(c.spec.species) ? 0.0F : c.mineral >= 0.0F ? c.mineral : c.voxel >= 0.0F ? 0.0F : mineral; };
    std::uint64_t mineralCopies = 0U; for (std::size_t i = 0; i < scattered; ++i) if (mineral_cube(*choices[i]) > 0.0F) mineralCopies += 64U;
    for (const Placed& p : places) if (mineral_cube(p.choice) > 0.0F) ++mineralCopies;
    const std::uint64_t mineralFaces = 12'000'000U / std::max<std::uint64_t>(1U, mineralCopies);
    std::atomic<std::size_t> next{0}; std::mutex mutex; std::string growProblem; std::vector<std::array<Float3, 2>> extents(choices.size());
    const auto work = [&] {
        for (std::size_t i = next++; i < choices.size(); i = next++) {
            PlantSpec spec = choices[i]->spec; spec.quality = field->quality;
            auto plant = std::make_shared<PlantAsset>(); std::string why;
            const float tiny = mineral_cube(*choices[i]), cube = tiny > 0.0F ? tiny : choices[i]->voxel >= 0.0F ? choices[i]->voxel : voxel;
            bool ok = cube > 0.0F ? grow_plant(spec, *plant, &why) : grow_or_fetch_plant(spec, *plant, &why, static_cast<std::size_t>(1000.0F * (choices[i]->most >= 0.0F ? choices[i]->most : most))); // cubes need to know the inside
            if (ok && !fitted.empty()) {
                Float3 low = plant->minimum, high = plant->maximum; const auto add = [&](Float3 p) { low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)}; high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)}; };
                const auto stones = [&](const PlantCrystals& k) { for (const auto& c : k.scene->crystals) { const float u = k.unit; add({c.lo.x * u, c.lo.y * u, c.lo.z * u}); add({c.hi.x * u, c.hi.y * u, c.hi.z * u}); } }; if (plant->crystals) { stones(*plant->crystals); for (const auto& k : plant->crystals->more) stones(*k); }
                const std::scoped_lock lock(mutex); extents[i] = {low, high};
            }
            std::shared_ptr<CookedVoxelAsset> cooked;
            if (ok && plant->crystals && plant->crystals->casts && !choices[i]->shadow) { auto bare = std::make_shared<PlantCrystals>(*plant->crystals); bare->casts = false; plant->crystals = std::move(bare); }
            std::shared_ptr<const CookedPolygonAsset> crystalPolygons; std::shared_ptr<const CookedVoxelAsset> crystalVoxels;
            if (ok && plant->crystals) { // finer voxels than the rock, or crystals would be single cubes
                if (tiny > 0.0F) crystalVoxels = crystals_to_voxels(*plant->crystals, plant->crystals->fine > 0.0F ? std::min(tiny, plant->crystals->fine) : tiny, 0x56480000ULL + i, mineralFaces);
                else if (cube > 0.0F) crystalVoxels = crystals_to_voxels(*plant->crystals, plant->crystals->keep ? cube : plant->crystals->share > 0.0F ? std::min(0.012F, plant->crystals->share * cube) : plant->crystals->fine > 0.0F ? std::min(cube, plant->crystals->fine) : std::clamp(0.2F * cube, 0.001F, 0.012F), 0x56480000ULL + i);
                else crystalPolygons = crystals_to_polygons(*plant->crystals, 0x56480000ULL + i);
            }
            if (ok && cube > 0.0F && !(plant->crystals && plant->crystals->fine > 0.0F)) { // of a cut stone the crystals above are all there is
                // Small plants need small voxels
                float stone = std::min(cube, std::max(0.002F, plant->heightMeters / 12.0F));
                if (tiny > 0.0F) { const Float3 s = plant->maximum - plant->minimum; stone = std::max({std::min(tiny, plant->heightMeters / 12.0F), std::cbrt(s.x * s.y * s.z / 1.2e7F), 0.0001F}); } // solid through, so not as small as the crystals
                auto voxels = voxelize_plant(*plant, stone, 0x56470000ULL + i, &why);
                if (voxels) {
                    cooked = std::make_shared<CookedVoxelAsset>(std::move(*voxels));
                    auto built = std::make_shared<PlantAsset>();
                    ok = plant_of_voxels(*plant, *cooked, *built, &why); plant = std::move(built);
                } else ok = false;
            }
            const std::scoped_lock lock(mutex);
            if (!ok) { if (growProblem.empty()) growProblem = spec.species + ": " + why; continue; }
            PlantGroup& group = field->groups[i];
            group.glow = choices[i]->glow; group.heatCelsius = choices[i]->heat; group.emissivity = choices[i]->emissivity; group.infrared = choices[i]->infrared; group.plant = std::move(plant); group.voxels = std::move(cooked); group.crystalPolygons = std::move(crystalPolygons); group.crystalVoxels = std::move(crystalVoxels); group.mineralVoxel = tiny; group.castsShadow = choices[i]->shadow;
            if (choices[i]->drawDistance > 0.0F) group.drawDistance = choices[i]->drawDistance;
        }
    };
    tg_set_threads_per_plant(1U); tg_pbr_set_threads_per_material(1U);
    // The ground's mesh and texture and the river need only the heights, so they are built while the plants grow and are placed
    std::string groundProblem;
    std::jthread soilAndWater;
    if (ground) soilAndWater = std::jthread([&] {
        field->ground = make_ground(*field, soil, cover >= 0.0F ? cover : (soil == "loam" ? 1.0F : 0.0F), field->quality == PlantQuality::Film ? 2048U : 1024U, tile, tint * (shade * (1.0F - 0.45F * field->wetness)), groundSeed, &groundProblem);
        if (!field->ground) return;
        if ((!land.rivers.empty() || !land.falls.empty()) && !(field->water = make_river_water(land, size, [&](float x, float z) { return height(x + 0.5F * size, z + 0.5F * size); }, &groundProblem))) return;
    });
    {
        std::vector<std::jthread> workers;
        const std::size_t count = std::min<std::size_t>(choices.size(), std::max(2U, std::thread::hardware_concurrency()) - 1U);
        for (std::size_t i = 1; i < count; ++i) workers.emplace_back(work);
        work();
    }
    if (!growProblem.empty()) { set_error(error, growProblem); return nullptr; }

    if (!fitted.empty()) {
        if (places.empty()) { set_error(error, "a view with fit= needs a place"); return nullptr; }
        Float3 low{1.0e30F, 1.0e30F, 1.0e30F}, high{-1.0e30F, -1.0e30F, -1.0e30F};
        for (const Placed& p : places) {
            const auto& e = extents[p.choice.group]; const float c = std::cos(p.turn / 57.29578F), s = std::sin(p.turn / 57.29578F), up = field->height_at(p.x, p.z) + p.lift + field->groups[p.choice.group].plant->sunk * p.scale;
            for (int k = 0; k < 8; ++k) { const Float3 q{e[static_cast<std::size_t>(k & 1)].x * p.scale, e[static_cast<std::size_t>(k >> 1 & 1)].y * p.scale, e[static_cast<std::size_t>(k >> 2)].z * p.scale}, at{p.x + c * q.x + s * q.z, std::max(up + q.y, up), p.z - s * q.x + c * q.z}; low = {std::min(low.x, at.x), std::min(low.y, at.y), std::min(low.z, at.z)}; high = {std::max(high.x, at.x), std::max(high.y, at.y), std::max(high.z, at.z)}; }
        }
        const Float3 middle = (low + high) * 0.5F, half = (high - low) * 0.5F;
        for (const Fitted& f : fitted) {
            VegetationViewpoint& v = field->viewpoints[f.view]; const float a = f.from / 57.29578F, b = f.above / 57.29578F; const Float3 back{std::sin(a) * std::cos(b), std::sin(b), std::cos(a) * std::cos(b)}, side{std::cos(a), 0.0F, -std::sin(a)}, up = cross3(back, side);
            const float t = std::tan(0.5F * v.verticalFieldOfViewRadians) * f.fit; float far = 0.0F; // the corner that needs the most room; pictures are taken to be at least square
            for (int k = 0; k < 8; ++k) { const Float3 q{k & 1 ? half.x : -half.x, k & 2 ? half.y : -half.y, k & 4 ? half.z : -half.z}; far = std::max(far, dot3(q, back) + std::max(std::abs(dot3(q, side)), std::abs(dot3(q, up))) / t); }
            v.target = middle; v.position = middle + back * far; v.position.y = std::max(v.position.y, field->height_at(v.position.x, v.position.z) + 0.02F); v.target.y -= field->height_at(v.target.x, v.target.z); v.position.y -= field->height_at(v.position.x, v.position.z);
        }
    }
    for (VegetationViewpoint& v : field->viewpoints) { v.position.y += field->height_at(v.position.x, v.position.z); v.target.y += field->height_at(v.target.x, v.target.z); }

    // Places
    sc::TerrainView terrain; terrain.region_size = static_cast<int>(region); terrain.vertex_spacing = spacing;
    terrain.add_region(0, 0, regionHeights.data(), control.data());
    sc::Scene scene; scene.terrain = &terrain;
    for (std::size_t i = 0; i < layers.size(); ++i) {
        sc::LayerParams params = layers[i].params;
        std::istringstream rules(layers[i].avoid); std::string rule;
        while (std::getline(rules, rule, ',')) {
            const auto colon = rule.find(':'); const std::string name = rule.substr(0, colon);
            const auto other = std::find_if(layers.begin(), layers.begin() + static_cast<std::ptrdiff_t>(i), [&](const Layer& l) { return l.name == name; });
            if (other == layers.begin() + static_cast<std::ptrdiff_t>(i)) { set_error(error, "layer '" + layers[i].name + "' avoids '" + name + "', which is not an earlier layer"); return nullptr; }
            sc::AvoidRule avoid; avoid.layer = static_cast<int>(other - layers.begin()); avoid.distance = colon == std::string::npos ? 0.0F : std::strtof(rule.c_str() + colon + 1U, nullptr);
            params.avoid.push_back(avoid);
        }
        scene.layers.push_back(std::move(params));
    }
    const float cell = layers.empty() ? size : scene.cell_size();
    const int cells = std::max(1, static_cast<int>(std::ceil(size / cell)));
    struct Raw { std::size_t group; PlantInstance instance; };
    std::vector<std::vector<Raw>> found(static_cast<std::size_t>(cells * cells));
    std::size_t order = scattered; for (const Placed& p : places) {
        const std::size_t own = order++; Raw raw{p.choice.group, {}}; const float a = p.turn * 0.5F / 57.29578F, b = p.lean * 0.5F / 57.29578F;
        // Leans towards +z, then turns about the vertical
        raw.instance.qx = std::cos(a) * std::sin(b); raw.instance.qy = std::sin(a) * std::cos(b); raw.instance.qz = -std::sin(a) * std::sin(b); raw.instance.qw = std::cos(a) * std::cos(b);
        raw.instance.x = p.x; raw.instance.z = p.z; raw.instance.y = field->height_at(p.x, p.z) + p.lift + field->groups[p.choice.group].plant->sunk * p.scale; raw.instance.scale = p.scale;
        raw.instance.phase = chance(static_cast<std::uint32_t>(own) * 7919U + 3U) * 6.2831853F;
        if (p.repeat > 1) { // squares of ground, side by side; their edges fit
            const float wide = field->groups[p.choice.group].plant->square * p.scale, c = std::cos(p.turn / 57.29578F), s = std::sin(p.turn / 57.29578F); if (wide <= 0.0F) { set_error(error, "only squares of soil and banks repeat"); return nullptr; }
            const int rows = field->groups[p.choice.group].plant->species.starts_with("bank:") ? 1 : p.repeat; // a bank only goes on sideways
            for (int j = 0; j < rows; ++j) for (int i = 0; i < p.repeat; ++i) { const float u = (static_cast<float>(i) - 0.5F * static_cast<float>(p.repeat - 1)) * wide, v = (static_cast<float>(j) - 0.5F * static_cast<float>(rows - 1)) * wide; Raw copy = raw; copy.instance.x = p.x + c * u + s * v; copy.instance.z = p.z - s * u + c * v; found.front().push_back(copy); }
        } else found.front().push_back(raw);
    }
    std::atomic<int> nextCell{0};
    const auto place = [&] {
        sc::CellGenerator generator(scene);
        for (int c = nextCell++; !layers.empty() && c < cells * cells; c = nextCell++) {
            const sc::CellResult result = generator.generate(c % cells, c / cells);
            for (std::size_t l = 0; l < result.per_layer.size(); ++l) for (const sc::Instance& from : result.per_layer[l]) {
                if (from.gx < 0.0F || from.gz < 0.0F || from.gx > size || from.gz > size) continue;
                if (from.mesh_slot < 0 || static_cast<std::size_t>(from.mesh_slot) >= layers[l].plants.size()) continue;
                Raw raw{layers[l].plants[static_cast<std::size_t>(from.mesh_slot)].group, {}};
                take_basis(from.b, raw.instance);
                raw.instance.x = from.ox + field->origin.x; raw.instance.y = from.oy + field->origin.y; raw.instance.z = from.oz + field->origin.z;
                const std::uint32_t h = mix_bits(std::bit_cast<std::uint32_t>(from.gx) * 31U ^ std::bit_cast<std::uint32_t>(from.gz));
                // Some copies are drier, some fresher
                const float dry = (chance(h) - 0.5F) * layers[l].params.color_variation;
                raw.instance.red = from.color * (1.0F + dry); raw.instance.green = from.color * (1.0F + 0.25F * dry); raw.instance.blue = from.color * (1.0F - 0.5F * dry);
                raw.instance.phase = chance(h ^ 0x5bd1e995U) * 6.2831853F;
                found[static_cast<std::size_t>(c)].push_back(raw);
            }
        }
    };
    {
        std::vector<std::jthread> workers;
        for (unsigned i = 1; i < std::min(static_cast<unsigned>(cells * cells), std::max(2U, std::thread::hardware_concurrency()) - 1U); ++i) workers.emplace_back(place);
        place();
    }
    // Copies of one plant lie together in squares that can be skipped as a whole
    for (std::size_t g = 0; g < field->groups.size(); ++g) {
        PlantGroup& group = field->groups[g];
        for (const Layer& layer : layers) for (const auto& c : layer.plants) if (c.group == g) group.layer = layer.name;
        if (group.layer.empty()) group.layer = "places";
        const float width = std::clamp(group.plant->heightMeters * 4.0F, 6.0F, 32.0F);
        std::map<std::pair<int, int>, std::vector<PlantInstance>> squares;
        for (const auto& list : found) for (const Raw& raw : list) if (raw.group == g) squares[{static_cast<int>(std::floor(raw.instance.x / width)), static_cast<int>(std::floor(raw.instance.z / width))}].push_back(raw.instance);
        const Float3 low = group.plant->minimum, high = group.plant->maximum;
        const float reach = std::max({length3(low), length3(high), group.plant->heightMeters});
        for (const auto& [square, list] : squares) {
            PlantGroup::Cell c{static_cast<std::uint32_t>(group.instances.size()), static_cast<std::uint32_t>(list.size()), {1.0e30F, 1.0e30F, 1.0e30F}, {-1.0e30F, -1.0e30F, -1.0e30F}};
            for (const PlantInstance& i : list) {
                const float r = reach * i.scale;
                c.minimum = {std::min(c.minimum.x, i.x - r), std::min(c.minimum.y, i.y - 0.2F * r), std::min(c.minimum.z, i.z - r)};
                c.maximum = {std::max(c.maximum.x, i.x + r), std::max(c.maximum.y, i.y + r), std::max(c.maximum.z, i.z + r)};
            }
            group.instances.insert(group.instances.end(), list.begin(), list.end()); group.cells.push_back(c);
        }
    }
    if (soilAndWater.joinable()) soilAndWater.join();
    if (ground && (!field->ground || !groundProblem.empty())) { set_error(error, groundProblem.empty() ? "the ground could not be made" : groundProblem); return nullptr; }
    return field;
}

} // namespace dve::vegetation
