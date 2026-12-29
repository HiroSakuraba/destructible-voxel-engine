// `glass:picture-disc`, `glass:picture-pane`: a clear plate on a brass stand whose lower face bends sunlight into a picture on the
// table (dve/caustic_lens.hpp, docs/CAUSTIC_GLASS.md). picture=FILE is any .png, .ppm or .pgm.
#include <algorithm>
#include <map>
#include <tuple>
#include <cstddef>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "crystal.hpp"
#include "dve/caustic_lens.hpp"
#include "plant_builder.hpp"
#include "stone_guest.hpp"

namespace dve::vegetation {
namespace {
using geo::Vec3; constexpr float kPi = 3.14159265F;
std::mutex guard; std::vector<std::filesystem::path> folders; // NOLINT
struct Solved { std::string key; std::shared_ptr<const CausticLens> lens; };
std::list<Solved> solved; // NOLINT: the last few plates, since the solver takes seconds

std::optional<std::filesystem::path> find_file(const std::string& name) {
    std::vector<std::filesystem::path> places{{}}; { const std::scoped_lock lock(guard); places.insert(places.end(), folders.begin(), folders.end()); }
    places.emplace_back("assets/vegetation/pictures");
#ifdef DVE_VEGETATION_PRESETS
    places.push_back(std::filesystem::path(DVE_VEGETATION_PRESETS).parent_path() / "pictures");
#endif
    std::error_code none; for (const auto& p : places) for (const char* end : {"", ".png"}) { const auto file = p / (name + end); if (std::filesystem::is_regular_file(file, none)) return file; }
    return std::nullopt;
}
// Turned round the axis y: a closed line of radius and height
void turned(Builder& b, std::uint32_t part, const std::vector<std::array<float, 2>>& line, int around, Float3 at, Float3 x, Float3 y, Float3 z, std::uint32_t paint) {
    for (std::size_t i = 0; i + 1U < line.size(); ++i) b.sheet(part, around, 1, 0U, [&, i](float u, float v) { const float r = std::lerp(line[i][0], line[i + 1U][0], v), a = -kTurn * u; return at + (x * std::cos(a) + z * std::sin(a)) * r + y * std::lerp(line[i][1], line[i + 1U][1], v); }, [&](float, float) { return paint; });
}
} // namespace
void add_picture_folder(const std::filesystem::path& folder) { const std::scoped_lock lock(guard); folders.push_back(folder); }
std::vector<std::string> caustic_glass_names() { return {"picture-disc", "picture-pane"}; }

bool grow_caustic_glass(const std::string& name, std::map<std::string, std::string>& settings, float height, bool film, PlantAsset& out, std::string* error) {
    CausticLensSettings s; s.round = s.roundPicture = name == "picture-disc"; if (!s.round && name != "picture-pane") { set_error(error, "no glass is called '" + name + "'; there are picture-disc, picture-pane"); return false; }
    s.widthMeters = 0.16F; s.thicknessMeters = 0.005F; CausticStand stand; stand.distanceMeters = 0.20F; float picture = 0.0F, cells = film ? 512.0F : 256.0F, fire = 0.35F; Float3 color{0.90F, 0.97F, 0.965F};
    for (const auto& [key, value, low, high] : {std::tuple{"size", &s.widthMeters, 0.02F, 5.0F}, {"picture_size", &picture, 0.0F, 20.0F}, {"distance", &stand.distanceMeters, 0.02F, 50.0F}, {"thick", &s.thicknessMeters, 0.0005F, 0.2F}, {"tilt", &stand.tiltDegrees, -60.0F, 60.0F}, {"sun_height", &stand.sunHeightDegrees, 15.0F, 90.0F}, {"sun_azimuth", &stand.sunAzimuthDegrees, 0.0F, 360.0F},
                                               {"turn", &s.turnDegrees, -360.0F, 360.0F}, {"contrast", &s.contrast, 0.1F, 8.0F}, {"darkest", &s.darkest, 0.01F, 1.0F}, {"rim", &s.rim, 0.0F, 1.0F}, {"cells", &cells, 64.0F, 2048.0F}, {"fire", &fire, 0.0F, 4.0F}}) if (!take_number(settings, key, *value, low, high, error)) return false;
    if (!take_color(settings, "color", color, error)) return false;
    const auto word = [&](const char* key, std::string value) { if (const auto it = settings.find(key); it != settings.end()) { value = it->second; settings.erase(it); } return value; };
    const std::string file = word("picture", "moonlit-lake"), ready = word("lens", ""), negative = word("negative", "no"), brass = word("stand", "yes");
    for (const auto& [key, value] : {std::pair{"negative", negative}, {"stand", brass}}) if (value != "yes" && value != "no") { set_error(error, std::string(key) + " is yes or no"); return false; }
    s.negative = negative == "yes"; s.pictureMeters = picture > 0.0F ? picture : s.widthMeters; { std::uint32_t n = 64U; while (n < static_cast<std::uint32_t>(cells)) n *= 2U; s.cells = std::min(n, 2048U); } if (height > 0.0F) { set_error(error, "a glass has size= and distance= instead of height="); return false; }

    std::shared_ptr<const CausticLens> lens; std::string why;
    if (!ready.empty()) {
        const auto path = find_file(ready); auto made = std::make_shared<CausticLens>(); if (!path || !load_caustic_lens(*path, *made, &why)) { set_error(error, path ? why : "there is no file " + ready); return false; }
        // Its own sizes, and the stand it was made for
        s = made->settings; const Float3 from = s.lightFrom, ground = s.groundUp; stand.distanceMeters = s.distanceMeters; stand_caustic_lens(stand, s);
        const auto apart = [](Float3 a, Float3 b) { return std::abs(a.x - b.x) + std::abs(a.y - b.y) + std::abs(a.z - b.z); };
        if (apart(from, s.lightFrom) > 0.02F || apart(ground, s.groundUp) > 0.02F) { set_error(error, ready + " was made for another light; give the sun_height, sun_azimuth and tilt that it was made with"); return false; }
        lens = std::move(made);
    } else {
        const auto path = find_file(file); if (!path) { set_error(error, "there is no picture " + file); return false; }
        CausticPicture light; if (!read_caustic_picture(*path, light, &why)) { set_error(error, why); return false; } stand_caustic_lens(stand, s);
        std::string key = file; for (const float v : {s.widthMeters, s.pictureMeters, s.distanceMeters, s.thicknessMeters, s.turnDegrees, s.contrast, s.darkest, s.rim, s.lightFrom.x, s.lightFrom.y, s.lightFrom.z, s.groundUp.y, s.groundUp.z, static_cast<float>(s.cells), s.round ? 1.0F : 0.0F, s.negative ? 1.0F : 0.0F}) key += ' ' + std::to_string(v);
        { double sum = 0.0, k = 1.0; for (const float v : light.light) { sum += k * v; k = k > 1000.0 ? 1.0 : k + 0.37; } key += ' ' + std::to_string(sum); }
        { const std::scoped_lock lock(guard); for (const Solved& q : solved) if (q.key == key) lens = q.lens; }
        if (!lens) { auto made = std::make_shared<CausticLens>(); if (!make_caustic_lens(light, s, *made, &why)) { set_error(error, "the glass: " + why); return false; } lens = std::move(made); const std::scoped_lock lock(guard); solved.push_front({key, lens}); if (solved.size() > 8U) solved.pop_back(); }
    }

    // One unit is half the width. The picture's middle is the origin
    const float unit = 0.5F * s.widthMeters, low = (s.thicknessMeters + lens->relief) / unit; const CausticPlace at = place_caustic_lens(stand); const auto v3 = [](Float3 a) { return Vec3{a.x, a.y, a.z}; };
    auto relief = std::make_shared<geo::CrystalRelief>(); relief->cells = lens->cells; relief->half = 1.0F;
    { const int n = static_cast<int>(lens->cells); const std::size_t row = lens->cells + 1U; relief->corners.resize(row * row); const float cell = s.widthMeters / static_cast<float>(n);
        const auto depth = [&](int x, int y) { return lens->depth[static_cast<std::size_t>(std::clamp(y, 0, n)) * row + static_cast<std::size_t>(std::clamp(x, 0, n))]; };
        for (int j = 0; j <= n; ++j) for (int i = 0; i <= n; ++i) { const int y = n - j, x0 = std::max(i - 1, 0), x1 = std::min(i + 1, n), y0 = std::max(y - 1, 0), y1 = std::min(y + 1, n); // v runs against the picture's way up
            relief->corners[static_cast<std::size_t>(j) * row + static_cast<std::size_t>(i)] = {(s.thicknessMeters + lens->relief - depth(i, y)) / unit, -(depth(x1, y) - depth(x0, y)) / (static_cast<float>(x1 - x0) * cell), (depth(i, y1) - depth(i, y0)) / (static_cast<float>(y1 - y0) * cell), 0.0F}; } }
    geo::CrystalForm form{{{0, -1, 0}, 0.5F * low}, {{0, 1, 0}, 0.5F * low}}; const int sides = s.round ? 96 : 4; for (int i = 0; i < sides; ++i) { const float a = 2.0F * kPi * static_cast<float>(i) / static_cast<float>(sides); form.push_back({{std::cos(a), 0, std::sin(a)}, 1.0F}); }
    auto made = std::make_shared<geo::SpecimenScene>(); made->name = name; geo::SpecimenMaterial m; m.name = "glass"; m.kind = geo::OpticKind::Clear; m.ior = s.indexOfRefraction; m.abbe = fire > 0.0F ? 64.0F / fire : 0.0F;
    m.absorb_a = m.absorb_b = m.absorb_c = geo::specimen_detail::absorb({std::max(color.x, 0.002F), std::max(color.y, 0.002F), std::max(color.z, 0.002F)}, 0.5F); m.base = m.base2 = {std::pow(color.x, 0.4F), std::pow(color.y, 0.4F), std::pow(color.z, 0.4F)}; m.roughness = 0.006F; m.edge_round = 0.0F; made->materials.push_back(m);
    const Vec3 axis = v3(at.axis), middle = v3(at.middle * (1.0F / unit)) - axis * (0.5F * low); auto& plate = geo::add_crystal(*made, std::move(form), middle, geo::specimen_detail::frame_from(axis, v3(at.right)), 1.0F, 0.5F * low, 0U); plate.id = 11U; plate.relief = std::move(relief);

    // The foot stands beside the picture, and the rod runs along the light, so that its shadow is no more than the foot's
    const float rod = 0.026F, gap = 1.0F + 0.09F, foot = 0.20F, thick = 0.10F; const Float3 side = at.right * gap, end = at.middle * (1.0F / unit) - at.axis * (0.5F * low) + side; geo::SpecimenMaterial black; black.name = "foot"; black.kind = geo::OpticKind::Opaque; black.base = black.base2 = {0.012F, 0.011F, 0.010F}; black.roughness = 0.35F; made->materials.push_back(black);
    const Float3 on = Float3{end.x, 0.0F, end.z} - Float3{at.toLight.x, 0.0F, at.toLight.z} * (end.y / std::max(at.toLight.y, 0.05F)); // where the rod's line meets the table
    { const float r = brass == "yes" ? 0.9F * foot : 0.02F, tall = brass == "yes" ? 0.8F * thick : 0.004F; geo::CrystalForm disc{{{0, 1, 0}, 0.5F * tall}, {{0, -1, 0}, 0.5F * tall}}; for (int i = 0; i < 24; ++i) { const float a = 2.0F * kPi * static_cast<float>(i) / 24.0F; disc.push_back({{std::cos(a), 0, std::sin(a)}, r}); } geo::add_crystal(*made, std::move(disc), v3(brass == "yes" ? on : at.right * 1.2F) + Vec3{0, 0.5F * tall, 0}, geo::specimen_detail::frame_from({0, 1, 0}, {1, 0, 0}), r, 0.5F * tall, 1U); }
    const auto [lo, hi] = geo::specimen_bounds(*made); const Vec3 shift{0.0F, lo.y + 0.002F * (hi.y - lo.y), 0.0F}; if (!place_specimen(made, unit, 0.0F, false, out, error, nullptr, true)) return false;
    if (brass == "yes") {
        PlantAsset metal; PlantMaterial shine = paint_material(64U, 0.0F, [](float, float) { SurfaceTexel t; t.color = {0.78F, 0.55F, 0.26F}; t.roughness = 0.38F; t.metal = 0.35F; return t; }); shine.metal = true; shine.ages = false; shine.wax = 0.0F; PlantMaterial dark; dark.roughness = 0.38F; dark.ages = false; dark.wax = 0.25F; metal.materials = {shine, dark};
        const std::uint32_t white = pack_color({1, 1, 1}, 0.0F), ink = pack_color({0.014F, 0.012F, 0.011F}, 0.0F); const int around = film ? 96 : 48; const Float3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1}, way = at.toLight, rx = unit3(cross3(way, at.axis)), rz = cross3(rx, way);
        Builder b{2U}; const float e = 0.012F; turned(b, 1U, {{foot - 0.004F, 0.0F}, {foot, 0.004F}, {foot, thick - e}, {foot - 0.3F * e, thick - 0.3F * e}, {foot - e, thick}, {0.0F, thick}}, around, on, x, y, z, ink);
        turned(b, 0U, {{0.055F, thick - 0.01F}, {0.055F, thick + 0.045F}, {0.048F, thick + 0.055F}, {rod, thick + 0.055F}}, around, on, x, y, z, white);
        const Float3 rise = way * (end.y / std::max(way.y, 0.05F)); b.tube(0U, [&](float t) { return on + rise * std::lerp(0.5F * thick / std::max(end.y, 0.1F), 1.0F, t); }, rod, rod, 24, 2, 0U, [&](float, float) { return white; });
        const Float3 top = on + rise; const float t = 0.055F, h = 0.075F; turned(b, 0U, {{0.0F, -h}, {t - 0.008F, -h}, {t, -h + 0.008F}, {t, h - 0.008F}, {t - 0.008F, h}, {0.0F, h}}, around, top, rx, way, rz, white); // the head
        const Float3 in = at.right * -1.0F, jx = at.axis, jz = cross3(jx, in); turned(b, 1U, {{0.030F, 0.0F}, {0.030F, gap - 0.985F}, {0.0F, gap - 0.985F}}, 24, top, jx, in, jz, ink); // holds the rim
        metal.levels.push_back(b.take()); put_thing(out, metal, Float3{-shift.x, -shift.y, -shift.z} * unit, x, y, z, unit);
    }
    return true;
}
} // namespace dve::vegetation
