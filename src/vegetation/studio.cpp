// `studio:table`: a wooden table top. `studio:window`: a wall with a window, out of the picture, that lets slanted sunlight in.
// `studio:sweep`: a roll of paper that runs from the table up the wall in one bend, so that a thing on it stands in front of nothing.
#include <cmath>

#include "crystal.hpp"
#include "plant_builder.hpp"

namespace dve::vegetation {
std::vector<std::string> studio_names() { return {"sweep", "table", "window"}; }

namespace {
bool grow_table(std::map<std::string, std::string>& settings, bool film, PlantAsset& out, std::string* error);
bool grow_window(std::map<std::string, std::string>& settings, PlantAsset& out, std::string* error);
}

bool grow_studio(const std::string& name, std::map<std::string, std::string>& settings, bool film, PlantAsset& out, std::string* error) {
    if (name == "table") return grow_table(settings, film, out, error);
    if (name == "window") return grow_window(settings, out, error);
    if (name != "sweep") { set_error(error, "no thing of the studio is called '" + name + "'; there are sweep, table, window"); return false; }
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

namespace {
void box(Builder& b, std::uint32_t part, Float3 lo, Float3 hi, std::uint32_t paint, float metres) { // six faces; the maps repeat every `metres`
    for (int k = 0; k < 6; ++k) { const int a = k / 2; const bool far_ = (k & 1) != 0;
        b.sheet(part, 1, 1, 0U, [&](float u, float v) { if (far_) u = 1.0F - u; const std::array<float, 3> l{lo.x, lo.y, lo.z}, h{hi.x, hi.y, hi.z}; std::array<float, 3> p{}; const auto i = static_cast<std::size_t>(a), j = (i + 1U) % 3U, m = (i + 2U) % 3U; p[i] = far_ ? h[i] : l[i]; p[j] = std::lerp(l[j], h[j], v); p[m] = std::lerp(l[m], h[m], u); return Float3{p[0], p[1], p[2]}; },
                [&](float, float) { return paint; }, [&](float u, float v) { return std::array<float, 2>{u / metres, v / metres}; }); }
}
bool grow_table(std::map<std::string, std::string>& settings, bool film, PlantAsset& out, std::string* error) {
    float width = 1.6F, deep = 1.2F, thick = 0.03F, boards = 6.0F, shine = 0.35F; Float3 color = hex(0xA9713A), dark = hex(0x5E3413);
    for (const auto& [key, value, low, high] : {std::tuple{"width", &width, 0.05F, 40.0F}, {"deep", &deep, 0.05F, 40.0F}, {"thick", &thick, 0.002F, 1.0F}, {"boards", &boards, 1.0F, 40.0F}, {"polish", &shine, 0.0F, 1.0F}}) if (!take_number(settings, key, *value, low, high, error)) return false;
    if (!take_color(settings, "color", color, error) || !take_color(settings, "grain", dark, error)) return false;
    const float many = std::floor(boards), board = deep / many; // the grain runs along x
    PlantMaterial m = paint_material(film ? 4096U : 2048U, 0.003F, [&](float u, float v) {
        const float row = std::floor(v * many), in = v * many - row, x = u * width, z = (in - 0.5F) * board, own = chance(static_cast<std::uint32_t>(row) * 7919U + 5U); SurfaceTexel t;
        // Rings of a trunk cut lengthwise: long flames in the middle of a board, straight lines at its sides
        const float wave = clouds3({x * 1.3F, z * 9.0F, own * 40.0F}, 71U) - 0.5F, high = 0.035F + 0.05F * own + 0.10F * wave * board / 0.2F, ring = std::sqrt(high * high + z * z * 1.6F) * 150.0F + 5.0F * (clouds3({x * 0.55F, z * 2.0F, own * 17.0F}, 73U) - 0.5F), late = ring - std::floor(ring);
        const float line = soft(0.35F, 0.95F, late) * soft(1.0F, 0.96F, late), hair = noise3({x * 22.0F, z * 1500.0F, own * 9.0F}, 75U), pore = soft(0.76F, 0.86F, noise3({x * 60.0F, z * 2600.0F, own * 5.0F}, 77U)) * (0.35F + 0.65F * line), cloud = clouds3({x * 5.0F, z * 5.0F, own * 3.0F}, 79U);
        t.color = mix(color, dark, 0.42F * line + 0.30F * (hair - 0.35F) + 0.35F * pore) * ((0.86F + 0.24F * own) * (0.86F + 0.28F * cloud)); const float seam = soft(0.0007F, 0.0002F, std::min(in, 1.0F - in) * board) * (many > 1.0F ? 1.0F : 0.0F); t.color = t.color * (1.0F - 0.85F * seam);
        t.height = -0.00010F * pore - 0.00005F * hair - 0.0009F * seam; t.roughness = std::lerp(0.62F, 0.26F, shine) + 0.12F * hair + 0.2F * pore; return t;
    }, width, deep);
    m.ages = false; m.leaf = false; m.wax = 0.5F * shine; PlantMaterial edge; edge.roughness = 0.6F; edge.ages = false; out.materials = {m, edge}; out.autumn.season = 0.0F;
    Builder b{2U}; const Float3 a{-0.5F * width, 0.0F, -0.5F * deep}; const std::uint32_t white = pack_color({1, 1, 1}, 0.0F);
    b.sheet(0U, film ? 64 : 24, film ? 48 : 18, 0U, [&](float u, float v) { return Float3{std::lerp(a.x, -a.x, u), thick, std::lerp(-a.z, a.z, v)}; }, [&](float, float) { return white; });
    box(b, 1U, a, {-a.x, thick - 0.0002F, -a.z}, pack_color(mix(color, dark, 0.4F), 0.0F), 1.0F); out.levels.push_back(b.take()); return true;
}
// Sunlight that falls through the middle pane meets the origin
bool grow_window(std::map<std::string, std::string>& settings, PlantAsset& out, std::string* error) {
    float azimuth = 215.0F, height = 42.0F, away = 2.2F, wide = 0.42F, tall = 0.46F, bar = 0.05F, across = 2.0F, up = 2.0F, wall = 3.0F, aside = 0.0F, above = 0.0F; Float3 color{0.5F, 0.48F, 0.45F};
    for (const auto& [key, value, low, high] : {std::tuple{"sun_azimuth", &azimuth, 0.0F, 360.0F}, {"sun_height", &height, 5.0F, 80.0F}, {"away", &away, 0.2F, 100.0F}, {"pane_width", &wide, 0.02F, 10.0F}, {"pane_height", &tall, 0.02F, 10.0F}, {"bar", &bar, 0.002F, 2.0F}, {"across", &across, 1.0F, 12.0F}, {"up", &up, 1.0F, 12.0F}, {"wall", &wall, 0.0F, 40.0F}, {"aside", &aside, -20.0F, 20.0F}, {"above", &above, -20.0F, 20.0F}}) if (!take_number(settings, key, *value, low, high, error)) return false;
    if (!take_color(settings, "color", color, error)) return false;
    const float h = height * 3.14159265F / 180.0F, a = azimuth * 3.14159265F / 180.0F; const Float3 out_{std::sin(a), 0.0F, -std::cos(a)}, side{std::cos(a), 0.0F, std::sin(a)}; const int nx = static_cast<int>(across), ny = static_cast<int>(up);
    PlantMaterial m; m.roughness = 0.8F; m.ages = false; m.wax = 0.0F; out.materials.assign(1U, m); out.autumn.season = 0.0F; Builder b{1U}; const std::uint32_t paint = pack_color(color, 0.0F);
    const float px = wide + bar, py = tall + bar, x0 = -px * (0.5F + static_cast<float>((nx - 1) / 2)) + aside, y0 = away * std::tan(h) - py * (0.5F + static_cast<float>((ny - 1) / 2)) + above, x1 = x0 + px * static_cast<float>(nx), y1 = y0 + py * static_cast<float>(ny), t = 0.4F * bar;
    const auto beam = [&](float xa, float ya, float xb, float yb) { if (xb - xa < 1.0e-4F || yb - ya < 1.0e-4F) return; Builder one{1U}; box(one, 0U, {xa, ya, -t}, {xb, yb, t}, paint, 1.0F); auto& from = one.parts[0]; auto& to = b.parts[0]; const auto first = static_cast<std::uint32_t>(to.vertices.size());
        for (PlantVertex v : from.vertices) { const Float3 p = side * v.x + Float3{0, v.y, 0} + out_ * (away + v.z), n = unpack_normal(v.normal); v.x = p.x; v.y = p.y; v.z = p.z; v.normal = pack_normal(side * n.x + Float3{0, n.y, 0} + out_ * n.z); to.vertices.push_back(v); } for (std::size_t i = 0; i + 2U < from.indices.size(); i += 3U) to.indices.insert(to.indices.end(), {first + from.indices[i], first + from.indices[i + 2U], first + from.indices[i + 1U]}); };
    for (int i = 0; i <= nx; ++i) { const float x = x0 + px * static_cast<float>(i); beam(x - 0.5F * bar, y0, x + 0.5F * bar, y1); } for (int i = 0; i <= ny; ++i) { const float y = y0 + py * static_cast<float>(i); beam(x0, y - 0.5F * bar, x1, y + 0.5F * bar); }
    if (wall > 0.0F) { const float low = std::min(0.0F, y0 - 0.1F); beam(x0 - wall, low, x0, y1 + wall); beam(x1, low, x1 + wall, y1 + wall); beam(x0, y1, x1, y1 + wall); beam(x0, low, x1, y0); }
    out.levels.push_back(b.take()); return true;
}
} // namespace
} // namespace dve::vegetation
