// `studio:sweep`: a roll of paper that runs from the table up the wall in one bend, so that a thing on it stands in front of nothing.
#include <cmath>

#include "crystal.hpp"
#include "plant_builder.hpp"

namespace dve::vegetation {
std::vector<std::string> studio_names() { return {"sweep"}; }

bool grow_studio(const std::string& name, std::map<std::string, std::string>& settings, bool film, PlantAsset& out, std::string* error) {
    if (name != "sweep") { set_error(error, "no thing of the studio is called '" + name + "'; there is sweep"); return false; }
    float width = 2.4F, front = 0.9F, back = 0.7F, tall = 1.5F, bend = 0.45F, rough = 0.85F; Float3 color{0.80F, 0.80F, 0.79F};
    for (const auto& [key, value, low, high] : {std::tuple{"width", &width, 0.05F, 40.0F}, {"front", &front, 0.02F, 40.0F}, {"back", &back, 0.02F, 40.0F}, {"tall", &tall, 0.05F, 40.0F}, {"bend", &bend, 0.01F, 20.0F}, {"rough", &rough, 0.05F, 1.0F}}) if (!take_number(settings, key, *value, low, high, error)) return false;
    if (!take_color(settings, "color", color, error)) return false;
    bend = std::min({bend, back, tall}); const float flat = front + back - bend, arc = 0.5F * 3.14159265F * bend, wall = tall - bend, all = flat + arc + wall;
    PlantMaterial m; m.roughness = rough; m.ages = false; out.materials.assign(1U, m); out.autumn.season = 0.0F;
    Builder b{1U}; const std::uint32_t paint = pack_color(color, 0.0F);
    b.sheet(0U, 2, film ? 96 : 48, 0U, [&](float u, float v) {
        const float x = (u - 0.5F) * width, s = v * all; if (s <= flat) return Float3{x, 0.0F, front - s};
        if (s <= flat + arc) { const float a = (s - flat) / bend; return Float3{x, bend * (1.0F - std::cos(a)), front - flat - bend * std::sin(a)}; }
        return Float3{x, bend + s - flat - arc, -back};
    }, [&](float, float) { return paint; });
    out.levels.push_back(b.take()); return true;
}
} // namespace dve::vegetation
