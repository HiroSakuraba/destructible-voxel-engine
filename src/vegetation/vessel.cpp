// `vessel:NAME`: bowls of lead crystal and glass, solid clear bodies with a round hollow, so that light is bent at both walls and
// thrown on the table. `holds=navel-orange` lays a slice of fruit in them.
#include <cmath>

#include "crystal.hpp"
#include "plant_builder.hpp"
#include "produce.hpp"
#include "stone_guest.hpp"

namespace dve::vegetation {
namespace { using geo::Vec3; constexpr float kPi = 3.14159265F; }
std::vector<std::string> vessel_names() { return {"crystal-bowl", "glass-bowl"}; }

bool grow_vessel(const std::string& name, std::map<std::string, std::string>& settings, std::uint32_t seed, float height, bool film, PlantAsset& out, std::string* error) {
    const bool cut = name == "crystal-bowl"; if (!cut && name != "glass-bowl") { set_error(error, "no vessel is called '" + name + "'; there are crystal-bowl, glass-bowl"); return false; }
    float size = 0.15F, deep = 0.72F, wall = cut ? 0.20F : 0.10F, cuts = 12.0F, rows = 3.0F, fire = 1.0F; Float3 color{0.985F, 0.99F, 0.985F}; if (!cut) color = {0.93F, 0.975F, 0.955F};
    for (const auto& [key, value, low, high] : {std::tuple{"size", &size, 0.02F, 2.0F}, {"deep", &deep, 0.25F, 0.85F}, {"wall", &wall, 0.03F, 0.25F}, {"cuts", &cuts, 6.0F, 32.0F}, {"rows", &rows, 1.0F, 5.0F}, {"fire", &fire, 0.0F, 4.0F}}) if (!take_number(settings, key, *value, low, high, error)) return false;
    if (!take_color(settings, "color", color, error)) return false;

    // What lies in it: its middle at the origin, its face towards z
    std::shared_ptr<PlantAsset> thing; produce::Single one; bool slice = false; float lean = 60.0F, turn = 0.0F, thick = 0.007F;
    { std::map<std::string, std::string> own; std::string what; for (auto it = settings.begin(); it != settings.end();) { if (it->first == "holds") what = it->second; else if (it->first.starts_with("holds_")) own.emplace(it->first.substr(6), it->second); else { ++it; continue; } it = settings.erase(it); }
        if (what == "orange") what = "navel-orange"; if (what == "none") what.clear();
        if (!what.empty()) {
            if (!produce::is_produce(what)) { const produce::Kind* kind = produce::find(what); if (kind == nullptr) { set_error(error, "holds is a fruit, a vegetable or a nut, such as navel-orange or lime; there is no '" + what + "'"); return false; } what = std::string(kind->family == 'f' ? "fruit:" : kind->family == 'v' ? "vegetable:" : "nut:") + what; }
            if (!take_number(own, "lean", lean, 0.0F, 85.0F, error) || !take_number(own, "turn", turn, -360.0F, 360.0F, error) || !take_number(own, "thick", thick, 0.001F, 0.05F, error)) return false;
            const produce::Kind* held = produce::find(what.substr(what.find(':') + 1U)); if (held == nullptr) { set_error(error, "holds is a fruit, a vegetable or a nut, such as navel-orange or lime; there is no '" + what.substr(what.find(':') + 1U) + "'"); return false; } own.try_emplace("cut", held->make != nullptr ? "whole" : "slice"); slice = own["cut"] == "slice"; if (!slice && own["cut"] != "whole") { set_error(error, "holds_cut is slice or whole"); return false; } if (slice) own["thick"] = std::to_string(thick); own.try_emplace("leaves", "0"); own.try_emplace("map", film ? "4096" : "2048");
            PlantSpec spec; spec.species = what; spec.seed = seed; spec.quality = film ? PlantQuality::Film : PlantQuality::Game; thing = std::make_shared<PlantAsset>(); if (!produce::grow(spec, own, *thing, Bends{}, error, &one)) return false;
            if (!own.empty()) { set_error(error, what + " in the bowl has no setting called '" + own.begin()->first + "'"); return false; }
        } else if (!own.empty()) { set_error(error, "holds_" + own.begin()->first + " needs something in the bowl, such as holds=navel-orange"); return false; } }

    // One unit is half the width at the rim. The hollow is part of a ball; the outside follows it, cut into facets or smooth
    const float in = 1.0F - wall, floor_ = 0.62F * wall, low = deep - floor_, r = (in * in + low * low) / (2.0F * low), up = floor_ + r, outside = r + wall, middle = cut ? 0.5F * deep : deep; const Vec3 ball{0.0F, up - middle, 0.0F};
    // Smooth: half an egg that hangs from the rim, its axis points down. Its box is there for the bounds; only the first face, the rim, cuts it
    geo::CrystalForm form = cut ? geo::CrystalForm{{{0, 1, 0}, deep - middle}, {{0, -1, 0}, middle}} : geo::CrystalForm{{{0, -1, 0}, 0.0F}, {{0, 1, 0}, deep}, {{1, 0, 0}, 1.001F}, {{-1, 0, 0}, 1.001F}, {{0, 0, 1}, 1.001F}, {{0, 0, -1}, 1.001F}};
    const int around = static_cast<int>(cuts), tiers = static_cast<int>(rows); const float rim = std::asin(std::clamp((up - deep) / outside, 0.0F, 0.98F));
    if (cut) for (int t = 0; t < tiers; ++t) { const float down = std::lerp(rim + 0.10F, 0.5F * kPi - 0.22F, tiers > 1 ? static_cast<float>(t) / static_cast<float>(tiers - 1) : 0.3F);
        for (int i = 0; i < around; ++i) { const float a = 2.0F * kPi * (static_cast<float>(i) + 0.5F * static_cast<float>(t % 2)) / static_cast<float>(around); const Vec3 n{std::cos(down) * std::cos(a), -std::sin(down), std::cos(down) * std::sin(a)}; form.push_back({n, geo::dot3(n, ball) + outside}); } }
    auto made = std::make_shared<geo::SpecimenScene>(); made->name = name; geo::SpecimenMaterial m; m.name = name; m.kind = geo::OpticKind::Clear; m.ior = cut ? 1.545F : 1.517F; m.abbe = fire > 0.0F ? (cut ? 40.0F : 64.0F) / fire : 0.0F; // 24% lead crystal; window glass
    m.absorb_a = m.absorb_b = m.absorb_c = geo::specimen_detail::absorb({std::max(color.x, 0.002F), std::max(color.y, 0.002F), std::max(color.z, 0.002F)}, 0.5F); m.base = m.base2 = {std::pow(color.x, 0.4F), std::pow(color.y, 0.4F), std::pow(color.z, 0.4F)}; m.roughness = 0.006F; m.edge_round = 0.0F; made->materials.push_back(m);
    const geo::CrystalFrame frame = geo::specimen_detail::frame_from({0, cut ? 1.0F : -1.0F, 0}, {1, 0, 0}); auto& body = geo::add_crystal(*made, std::move(form), {0, middle, 0}, frame, 1.0F, 0.5F * deep, 0U); body.id = geo::pcg_u32(seed * 7919U + 3U); if (!cut) body.dome = Vec3{1.0F, deep, 1.0F};
    geo::CrystalFlaw hollow; hollow.kind = geo::FlawKind::Chip; hollow.p = frame.to_local(ball); hollow.r = r; hollow.a = {0, 0, 0}; body.flaws = {hollow}; // no blow: a ground and polished hollow

    const float unit = height > 0.0F ? height / deep : 0.5F * size; if (!place_specimen(made, unit, 0.0F, false, out, error)) return false; if (!thing) return true;
    // It rests on the wall of the ball
    const float tilt = lean * kPi / 180.0F, way = turn * kPi / 180.0F, half = std::max(one.half.x, one.half.y) / unit, gap = 0.022F; const Vec3 z = slice ? Vec3{std::sin(tilt) * std::sin(way), std::cos(tilt), std::sin(tilt) * std::cos(way)} : geo::normalize3({0.25F * std::sin(way), 0.55F, std::cos(way)}); // the way its face looks
    if (half > (slice ? 0.96F : 0.90F) * r) { set_error(error, "the bowl is too small for that; raise size"); return false; }
    const float far_ = slice ? std::sqrt(r * r - half * half) - gap - one.half.z / unit : r - half - gap; const Vec3 at = Vec3{0, up - 0.002F * deep, 0} + (slice ? z * -far_ : Vec3{0, -far_, 0}), x = geo::normalize3(geo::cross3({0.0F, 1.0F, 0.001F}, z)), y = geo::cross3(z, x);
    const auto as = [](Vec3 a) { return Float3{a.x, a.y, a.z}; }; put_thing(out, *thing, as(at * unit), as(x), as(y), as(z), 1.0F);
    if (slice && out.crystals) { // light that goes through the slice paints the table in its colour
        auto to = std::make_shared<PlantCrystals>(*out.crystals); auto all = std::make_shared<geo::SpecimenScene>(*to->scene); all->crystals.reserve(2U); geo::SpecimenMaterial sheet; sheet.name = "slice"; sheet.kind = geo::OpticKind::Opaque; sheet.ior = -1.0F; sheet.roughness = 0.6F;
        Float3 sum{}; float n = 0.0F; for (const PlantMaterial& q : thing->materials) if (!q.scatter.empty()) { const std::size_t w = q.scatter.width; for (std::size_t v = w * 13U / 16U; v < w * 15U / 16U; v += 5U) for (std::size_t u = w * 9U / 16U; u < w * 15U / 16U; u += 5U) { const std::uint8_t* k = q.scatter.texels.data() + (v * w + u) * 4U; const float a = static_cast<float>(k[3]) / 255.0F; if (a <= 0.02F) continue; sum = sum + Float3{srgb_to_linear(static_cast<float>(k[0]) / 255.0F), srgb_to_linear(static_cast<float>(k[1]) / 255.0F), srgb_to_linear(static_cast<float>(k[2]) / 255.0F)} * a; n += 1.0F; } }
        sum = sum * (1.0F / std::max(n, 1.0F)); { const float top = std::max({sum.x, sum.y, sum.z, 1.0e-4F}); sum = Float3{std::pow(sum.x / top, 1.25F), std::pow(sum.y / top, 1.25F), std::pow(sum.z / top, 1.25F)} * std::min(0.92F, 1.7F * top); }
        sheet.base = sheet.base2 = {sum.x, sum.y, sum.z}; const auto material = static_cast<std::uint32_t>(all->materials.size()); all->materials.push_back(sheet);
        geo::CrystalForm disc{{{0, 1, 0}, 0.0F}, {{0, -1, 0}, one.half.z / unit}}; for (int i = 0; i < 24; ++i) { const float a = 2.0F * kPi * static_cast<float>(i) / 24.0F; disc.push_back({{std::cos(a), 0, std::sin(a)}, half}); }
        geo::add_crystal(*all, std::move(disc), at, geo::specimen_detail::frame_from(z, x), half, one.half.z / unit, material); to->whole = std::move(all); out.crystals = std::move(to); }
    return true;
}
} // namespace dve::vegetation
