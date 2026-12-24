// Moss and lichen on wood, stone and earth. Moss is a mat with shoots that stand on it; lichen is a crust of small
// plates, a rosette of lobes, or a little shrub.
#include <memory>

#include "plant_builder.hpp"

namespace dve::vegetation {
namespace {
std::uint32_t code_of(const std::string& s) { std::uint32_t h = 2166136261U; for (const char c : s) h = (h ^ static_cast<std::uint8_t>(c)) * 16777619U; return h & 0xFFFFFU; }
template <class List> std::string known(const List& list) { std::string s; for (const auto& k : list) s += std::string(s.empty() ? "" : ", ") + k.name; return s; }
bool take_color(std::map<std::string, std::string>& settings, const char* key, Float3& color, std::string* error) {
    const auto it = settings.find(key); if (it == settings.end()) return true;
    const std::string& s = it->second; char* end = nullptr; const auto v = std::strtoul(s.c_str() + (s.starts_with("#") ? 1 : 0), &end, 16);
    if (*end != '\0' || s.size() != (s.starts_with("#") ? 7U : 6U)) { set_error(error, std::string(key) + " must look like #a0b040"); return false; }
    color = hex(static_cast<std::uint32_t>(v)); settings.erase(it); return true;
}

// ---- Moss ----------------------------------------------------------------------------------------------------------
struct MossKind { const char* name; char form; float height, shoots; int leaflets; float leaflet, width; std::uint32_t deep, tip, old; float bulge, up; }; // shoots per square centimetre; f feather, s star, n needles
constexpr MossKind kMoss[] = {
    {"carpet", 'f', .011F, 22.0F, 10, .0032F, .00075F, 0x2E3A0C, 0x9FA82A, 0x6E5A1C, 1.0F, .55F},
    {"cushion", 's', .010F, 34.0F, 10, .0040F, .00062F, 0x1C3608, 0x6FA022, 0x55661A, 2.6F, .7F},
    {"fork", 'n', .024F, 26.0F, 9, .0115F, .00050F, 0x1E3E0A, 0x7CC22C, 0x7E8E2C, 1.6F, .8F},
    {"haircap", 's', .042F, 4.5F, 26, .0090F, .00095F, 0x12240A, 0x3F7420, 0x5E4C1E, .8F, 1.0F},
    {"film", 'f', .0028F, 60.0F, 5, .0014F, .00050F, 0x17140A, 0x4A431A, 0x33240F, .5F, .1F},
    {"peat", 's', .034F, 13.0F, 14, .0055F, .00110F, 0x4F5A20, 0xB4BC5C, 0xA0453A, 1.8F, 1.0F}};

PlantMaterial paint_mat(Float3 deep, Float3 tip, Float3 old, std::uint32_t size, std::uint32_t salt) {
    return paint_material(size, 0.01F, [=](float u, float v) {
        SurfaceTexel t; const Cells c = tile_cells(u * 46.0F, v * 46.0F, 46, 46, salt), s = tile_cells(u * 110.0F, v * 110.0F, 110, 110, salt + 3U); const float large = tile_clouds(u, v, 5, 5, salt + 5U), high = 0.6F * soft(0.65F, 0.05F, c.first) + 0.4F * soft(0.6F, 0.1F, s.first);
        t.color = mix(deep * 0.55F, mix(tip, old, 0.7F * soft(0.62F, 0.78F, large)) * (0.45F + 0.35F * c.code), high); t.height = 0.012F * high; t.roughness = 0.92F; t.occlusion = 0.35F + 0.65F * high; return t;
    });
}

// ---- Lichen --------------------------------------------------------------------------------------------------------
struct LichenKind { const char* name; char form; float size; float cells; std::uint32_t color, edge, other; float high, up, loose; }; // c crust, l leafy, b shrub
constexpr LichenKind kLichen[] = {
    {"map", 'c', .045F, 24.0F, 0xCBD400, 0xD9E21A, 0x15130E, .8F, .3F, .25F},
    {"grey-crust", 'c', .055F, 20.0F, 0xB4BC9C, 0xC9CFB2, 0x2A2C26, 1.0F, .2F, .35F},
    {"brown-crust", 'c', .040F, 22.0F, 0x41241A, 0x553226, 0x120C0A, 1.0F, .1F, .5F},
    {"white-dust", 'c', .022F, 15.0F, 0xB9C2BE, 0xCFD6D2, 0x6F7A78, .5F, -.2F, .9F},
    {"sunburst", 'c', .030F, 13.0F, 0xE3A00C, 0xF0BC22, 0x9A5A0A, 1.5F, .5F, .8F},
    {"shield", 'l', .050F, 0, 0xA9C09A, 0xCBDABC, 0x6E7A5C, .55F, .0F, 0},
    {"blue-shield", 'l', .035F, 0, 0x93AAA4, 0xBCCCC6, 0x4F5C58, .6F, .2F, 0},
    {"lungwort", 'l', .090F, 0, 0x93A52A, 0xC2C748, 0x9A7A34, 1.5F, .1F, 1.0F},
    {"ruffled", 'l', .060F, 0, 0x7F9A78, 0xB4C6A4, 0x5C5A40, 1.9F, .3F, .3F},
    {"oakmoss", 'b', .035F, 0, 0xA3B6AC, 0xC4D0C6, 0x7E9188, 1.0F, .5F, 0},
    {"antler", 'b', .045F, 0, 0x8D9C9E, 0xC0CACA, 0x4A4C4E, 1.0F, .5F, 0},
    {"reindeer", 'b', .050F, 0, 0xB7BDA6, 0xD6DAC8, 0x8A8C72, 1.0F, 1.0F, 0}};

// Four crusts on one map. Plates are kept or left out as a whole, so that the rim is one of plates, too.
PlantMaterial paint_crust(const LichenKind& k, Float3 color, Float3 edge, Float3 other, std::uint32_t size, std::uint32_t salt) {
    return paint_material(size, 0.006F, [=](float u, float v) {
        SurfaceTexel t; const int tx = u < 0.5F ? 0 : 1, ty = v < 0.5F ? 0 : 1; const std::uint32_t s = salt + static_cast<std::uint32_t>(ty * 2 + tx) * 101U; const float x = u * 4.0F - static_cast<float>(tx) * 2.0F - 1.0F, y = v * 4.0F - static_cast<float>(ty) * 2.0F - 1.0F;
        const auto outline = [&](float px, float py) { const float a = std::atan2(py, px) / kTurn + 0.5F, r = std::sqrt(px * px + py * py); return 0.86F - k.loose * 0.35F * tile_noise(a * 5.0F, 0.5F, 5, 1, s + 3U) - 0.10F * tile_noise(a * 15.0F, 0.5F, 15, 1, s + 5U) - r; };
        const float bend = 0.35F, fx = x * k.cells * 0.5F + bend * (tile_noise(u * 60.0F, v * 60.0F, 60, 60, s + 7U) - 0.5F), fy = y * k.cells * 0.5F + bend * (tile_noise(u * 60.0F, v * 60.0F, 60, 60, s + 8U) - 0.5F); const int cx = static_cast<int>(std::floor(fx)), cy = static_cast<int>(std::floor(fy));
        float first = 9.0F, second = 9.0F, code = 0.0F, inside = -1.0F;
        for (int j = cy - 1; j <= cy + 1; ++j) for (int i = cx - 1; i <= cx + 1; ++i) {
            const float qx = static_cast<float>(i) + 0.5F + 0.85F * (tile_hash(i, j, 512, 512, s + 9U) - 0.5F), qy = static_cast<float>(j) + 0.5F + 0.85F * (tile_hash(i, j, 512, 512, s + 11U) - 0.5F), d = std::sqrt((fx - qx) * (fx - qx) + (fy - qy) * (fy - qy));
            if (d < first) { second = first; first = d; code = tile_hash(i, j, 512, 512, s + 13U); inside = outline(qx / k.cells * 2.0F, qy / k.cells * 2.0F); } else second = std::min(second, d);
        }
        const bool kept = inside > 0.0F && !(k.loose > 0.4F && code < 0.35F * k.loose && inside < 0.35F); const float gap = second - first, body = soft(0.03F, 0.28F, gap), dome = std::sqrt(std::clamp(gap * 1.6F, 0.0F, 1.0F));
        const float wrinkle = tile_noise(u * 200.0F, v * 200.0F, 200, 200, s + 15U), rim = soft(0.22F, 0.02F, inside);
        t.color = mix(other, mix(color, edge, std::max(rim, 0.5F * soft(0.5F, 0.0F, first))) * (0.72F + 0.38F * code + 0.16F * wrinkle), body);
        if (code > 0.90F && inside > 0.12F) { const float pit = soft(0.24F, 0.14F, first); t.color = mix(t.color, other * 1.6F, 0.8F * pit); t.height -= 0.004F * pit; } // where spores come from
        t.height += (0.020F + 0.010F * code) * dome * k.high * 13.0F / k.cells + 0.0010F * wrinkle; t.occlusion = 0.30F + 0.70F * body; t.roughness = 0.88F;
        t.alpha = kept ? std::clamp(0.35F + gap * 6.0F, 0.0F, 1.0F) : 0.0F; if (!kept) t.height = 0.0F; return t;
    });
}
// Four lobes on one map, root below
PlantMaterial paint_lobes(const LichenKind& k, Float3 color, Float3 edge, Float3 other, std::uint32_t size, std::uint32_t salt) {
    return paint_material(size, 0.012F, [=](float u, float v) {
        SurfaceTexel t; const int tx = u < 0.5F ? 0 : 1, ty = v < 0.5F ? 0 : 1; const std::uint32_t s = salt + static_cast<std::uint32_t>(ty * 2 + tx) * 131U; const float x = u * 4.0F - static_cast<float>(tx) * 2.0F - 1.0F, y = 1.0F - (v * 2.0F - static_cast<float>(ty)); // y 0 root .. 1 tip
        // Rounded lobules round a fan
        float best = -1.0F; const int lobes = 6;
        for (int i = 0; i < lobes; ++i) { const float a = (static_cast<float>(i) / static_cast<float>(lobes - 1) - 0.5F) * 2.7F + 0.3F * (tile_hash(i, 1, 9, 9, s) - 0.5F), far = 0.55F + 0.13F * tile_hash(i, 2, 9, 9, s), r = 0.22F + 0.07F * tile_hash(i, 3, 9, 9, s), dx = x * 0.92F - std::sin(a) * far, dy = y - 0.10F - std::cos(a) * far * 0.92F; best = std::max(best, r - std::sqrt(dx * dx + dy * dy)); }
        const float fan = 0.50F - std::sqrt(x * x * 0.85F + (y - 0.12F) * (y - 0.12F)); best = std::max(best, fan) - 0.06F * (tile_noise(u * 44.0F, v * 44.0F, 44, 44, s + 3U) - 0.3F);
        const Cells net = tile_cells(u * 22.0F, v * 22.0F, 22, 22, s + 5U, 0.9F); const float ridge = soft(0.24F, 0.04F, net.second - net.first), fine = tile_clouds(u, v, 30, 30, s + 7U), dust = soft(0.55F, 0.75F, tile_noise(u * 150.0F, v * 150.0F, 150, 150, s + 9U));
        const float rim = soft(0.09F, 0.01F, best); t.color = mix(color * (0.70F + 0.5F * fine), edge, 0.75F * rim); t.color = mix(t.color, other, (1.0F - rim) * 0.45F * soft(0.5F, 0.05F, y));
        if (k.loose > 0.9F) { t.height = 0.022F * ridge; t.color = t.color * (0.80F + 0.35F * ridge); if (net.code > 0.94F && best > 0.08F) best = std::min(best, net.first * 0.4F - 0.06F); } // net of ridges, and holes
        else { t.height = 0.010F * fine + 0.004F * ridge; t.color = mix(t.color, edge * 1.1F, 0.35F * dust * soft(0.3F, 0.9F, y)); }
        t.height += 0.012F * soft(0.0F, 0.12F, best); t.roughness = 0.85F; t.occlusion = std::lerp(0.55F, 1.0F, soft(0.0F, 0.6F, y)); t.alpha = std::clamp(0.5F + best * 40.0F, 0.0F, 1.0F); return t;
    });
}
struct Base { Float3 at, x, y, z; };
Base base_at(const Seat& s, float turn) { Base b; b.at = s.at; b.z = s.normal; const Float3 a = unit3(cross3(std::abs(s.normal.y) < 0.9F ? Float3{0, 1, 0} : Float3{1, 0, 0}, s.normal)), c = cross3(s.normal, a); b.x = a * std::cos(turn) + c * std::sin(turn); b.y = cross3(b.z, b.x); return b; }
} // namespace

std::vector<std::string> moss_names() { std::vector<std::string> n; for (const auto& k : kMoss) n.emplace_back(k.name); return n; }
std::vector<std::string> lichen_names() { std::vector<std::string> n; for (const auto& k : kLichen) n.emplace_back(k.name); return n; }

bool plan_moss(const std::string& name, const GrowthContext& context, std::map<std::string, std::string>& settings, PlantAsset& out, GrowthLevel& level, std::string* error) {
    const auto found = std::find_if(std::begin(kMoss), std::end(kMoss), [&](const MossKind& k) { return name == k.name; });
    if (found == std::end(kMoss)) { set_error(error, "no moss is called '" + name + "'; there are " + known(kMoss)); return false; }
    MossKind k = *found; Cover cover; cover.amount = context.form == "moss" ? 1.6F : 0.45F; cover.patch = 0.16F; cover.up = k.up; cover.salt = context.seed * 91U + code_of(name);
    Float3 deep = hex(k.deep), tip = hex(k.tip), old = hex(k.old); float height = 1.0F, density = 1.0F, most = context.film ? 34000.0F : 2600.0F, fruiting = 0.0F;
    if (!take_number(settings, "moss_cover", cover.amount, 0, 2, error) || !take_number(settings, "moss_patch", cover.patch, 0.005F, 5, error) || !take_number(settings, "moss_up", cover.up, -3, 6, error) || !take_number(settings, "moss_height", height, 0.05F, 8, error) ||
        !take_number(settings, "moss_density", density, 0, 6, error) || !take_number(settings, "moss_shoots", most, 0, 200000, error) || !take_number(settings, "moss_fruits", fruiting, 0, 1, error) || !take_color(settings, "moss_color", tip, error) || !take_color(settings, "moss_deep", deep, error)) return false;
    k.height *= height; k.leaflet *= std::sqrt(height);
    const auto mat = static_cast<std::uint32_t>(out.materials.size()); out.materials.push_back(paint_mat(deep, tip, old, context.film ? 1024U : 256U, cover.salt)); out.materials.back().leaf = false;
    PlantMaterial shoot; shoot.leaf = true; shoot.ages = false; shoot.roughness = 0.72F; shoot.wax = 0.12F; out.materials.push_back(shoot);
    const HostSurface* host = context.host; auto seats = std::make_shared<std::vector<std::pair<Seat, float>>>(); Rolls roll{cover.salt + 5U};
    {
        const float wanted = std::min(most, k.shoots * density * 1.0e4F * host->area()); // of the whole surface; most of it may be bare
        for (int tries = 0; tries < 400000 && static_cast<float>(seats->size()) < wanted && (tries < 4000 || !seats->empty()); ++tries) { const Seat s = host->sample(roll); if (s.at.y < -0.01F) continue; if (const float c = cover.at(s); c > 0.004F) seats->push_back({s, c}); else if (static_cast<float>(tries) > wanted) break; }
    }
    // Fewer shoots than there would be: each a little larger, the mat shows between them
    const float sparse = std::clamp(std::sqrt(std::min(k.shoots * density * 1.0e4F * host->area() * 0.4F, 1.0e7F) / std::max(static_cast<float>(seats->size()), 1.0F)), 1.0F, 2.4F);
    const std::size_t hostParts = context.form == "stump" || context.form == "log" || context.form == "twig" || context.form == "trunk" ? 2U : 1U;
    level = [=](Builder& b, int l) {
        const auto lift = [&](const Seat& s, float c) { return k.height * (0.30F + 0.5F * k.bulge * (clouds3(s.at * (1.0F / (k.height * 4.0F)), cover.salt + 9U) - 0.25F)) * soft(0.0F, 0.10F, c); };
        for (std::size_t part = 0; part < hostParts; ++part) {
            const auto& from = b.parts[part]; auto& to = b.parts[mat]; std::vector<std::uint32_t> made(from.vertices.size(), 0xFFFFFFFFU); std::vector<float> covers(from.vertices.size());
            for (std::size_t i = 0; i < covers.size(); ++i) { const PlantVertex& v = from.vertices[i]; covers[i] = cover.at({{v.x, v.y, v.z}, unpack_normal(v.normal)}); }
            for (std::size_t i = 0; i + 2U < from.indices.size(); i += 3U) {
                if (std::max({covers[from.indices[i]], covers[from.indices[i + 1U]], covers[from.indices[i + 2U]]}) <= 0.0F) continue;
                for (std::size_t j = 0; j < 3U; ++j) {
                    const std::uint32_t at = from.indices[i + j];
                    if (made[at] == 0xFFFFFFFFU) {
                        PlantVertex v = from.vertices[at]; const Seat s{{v.x, v.y, v.z}, unpack_normal(v.normal)}; const float c = covers[at], h = c > 0.0F ? lift(s, c) + 0.02F * k.height : std::max(c * 8.0F, -1.0F) * 0.5F * k.height; const Float3 p = s.at + s.normal * h;
                        v.x = p.x; v.y = p.y; v.z = p.z; v.u *= 1.3F; v.v *= 1.3F; v.color = pack_color({1, 1, 1}, 0.0F); made[at] = static_cast<std::uint32_t>(to.vertices.size()); to.vertices.push_back(v);
                    }
                    to.indices.push_back(made[at]);
                }
            }
        }
        if (l == 3) return;
        static constexpr std::array<std::size_t, 3> kStep{1U, 3U, 9U}; static constexpr std::array<float, 3> kWide{1.0F, 1.6F, 2.6F}; static constexpr std::array<int, 3> kFewer{1, 2, 3};
        for (std::size_t i = 0; i < seats->size(); i += kStep[static_cast<std::size_t>(l)]) {
            const auto& [s, c] = (*seats)[i]; Rolls r{cover.salt + static_cast<std::uint32_t>(i) * 733U}; const float grown = soft(0.0F, 0.16F, c) * 0.75F + 0.25F, tall = k.height * grown * r(0.65F, 1.15F), wide = k.width * sparse * kWide[static_cast<std::size_t>(l)] * (0.6F + 0.4F * grown); const Base f = base_at(s, r() * kTurn);
            const Float3 lean = unit3(s.normal + Float3{0, k.up * 0.7F, 0} + f.x * r(0.0F, k.form == 'f' ? 1.1F : 0.35F)), foot = s.at + s.normal * (lift(s, c) * 0.8F); const auto phase = static_cast<std::uint32_t>(r() * 255.9F);
            const float aged = soft(0.60F, 0.8F, clouds3(s.at * (1.0F / (0.6F * cover.patch)), cover.salt + 21U)), light = r(0.70F, 1.20F); const Float3 bright = mix(tip, old, 0.75F * aged) * light, dark = deep * light; const int n = std::max(3, k.leaflets / kFewer[static_cast<std::size_t>(l)]);
            b.hair(mat + 1U, foot, lean, tall, wide * 1.2F, pack_color(dark, 0.3F), phase, r() * kTurn);
            const Float3 a = unit3(cross3(lean, std::abs(lean.y) < 0.9F ? Float3{0, 1, 0} : Float3{1, 0, 0})), d = cross3(lean, a);
            for (int j = 0; j < n; ++j) {
                const float q = (static_cast<float>(j) + 0.5F) / static_cast<float>(n); float turn = static_cast<float>(j) * 2.39996F, at = 0.0F, open = 0.0F, length = k.leaflet * sparse * r(0.75F, 1.15F);
                if (k.form == 'f') { turn = (j & 1) ? 0.2F : 3.34F; turn += r(-0.7F, 0.7F); at = 0.25F + 0.75F * q; open = 1.0F - 0.55F * q; length *= 1.15F - 0.7F * std::abs(q - 0.35F); }
                else if (k.form == 's') { at = 0.55F + 0.45F * q; open = std::lerp(1.7F, 0.25F, q); }
                else { at = 0.35F + 0.65F * q; open = r(0.25F, 0.8F); length *= 0.7F + 0.6F * q; }
                const Float3 way = unit3(lean + (a * std::cos(turn) + d * std::sin(turn)) * open + Float3{0, k.form == 'n' ? -0.15F : 0.0F, 0});
                b.hair(mat + 1U, foot + lean * (tall * at * 0.9F), way, length, wide, pack_color(mix(dark, bright, 0.25F + 0.75F * at), 0.55F), phase, turn + 1.5708F);
            }
            if (fruiting > 0.0F && l < 2 && r() < 0.06F * fruiting) { // capsules on red stalks
                const float high = tall + k.height * r(0.9F, 1.8F) + 0.004F; const Float3 up = unit3(Float3{0, 1, 0} + f.x * r(-0.2F, 0.2F)); const auto path = [&](float t) { return foot + up * (high * t) + f.y * (0.1F * high * t * t); };
                b.tube(mat + 1U, path, 0.00022F, 0.00018F, 3, 5, phase, [](float, float v) { return pack_color(mix({0.10F, 0.05F, 0.02F}, {0.42F, 0.09F, 0.03F}, v), 0.3F); }); const Float3 o = path(1.0F);
                b.tube(mat + 1U, [&](float t) { return o + unit3(up + f.y * 0.9F) * (0.0032F * t); }, 0.0008F, 0.0004F, 6, 3, phase, [](float, float) { return pack_color({0.30F, 0.16F, 0.04F}, 0.3F); });
            }
        }
    };
    return true;
}

bool plan_lichen(const std::string& name, const GrowthContext& context, std::map<std::string, std::string>& settings, PlantAsset& out, GrowthLevel& level, std::string* error) {
    const auto found = std::find_if(std::begin(kLichen), std::end(kLichen), [&](const LichenKind& k) { return name == k.name; });
    if (found == std::end(kLichen)) { set_error(error, "no lichen is called '" + name + "'; there are " + known(kLichen)); return false; }
    LichenKind k = *found; Cover cover; cover.amount = 0.4F; cover.patch = 0.14F; cover.up = k.up; cover.salt = context.seed * 53U + code_of(name);
    float size = 1.0F, spacing = 1.0F, most = 400.0F, high = 1.0F, map = context.film ? 2048.0F : 512.0F; Float3 color = hex(k.color), edge = hex(k.edge), other = hex(k.other);
    if (!take_number(settings, "lichen_cover", cover.amount, 0, 1.6F, error) || !take_number(settings, "lichen_patch", cover.patch, 0.005F, 5, error) || !take_number(settings, "lichen_up", cover.up, -3, 6, error) || !take_number(settings, "lichen_size", size, 0.05F, 10, error) || !take_number(settings, "lichen_spacing", spacing, 0.1F, 8, error) ||
        !take_number(settings, "lichen_count", most, 1, 4000, error) || !take_number(settings, "lichen_height", high, 0, 5, error) || !take_number(settings, "lichen_map", map, 128, 4096, error) || !take_color(settings, "lichen_color", color, error) || !take_color(settings, "lichen_edge", edge, error)) return false;
    const auto part = static_cast<std::uint32_t>(out.materials.size()); const float each = k.size * size; const HostSurface* host = context.host; const auto texels = std::bit_floor(static_cast<std::uint32_t>(map));
    if (k.form == 'c') out.materials.push_back(paint_crust(k, color, edge, other, texels, cover.salt)); else if (k.form == 'l') out.materials.push_back(paint_lobes(k, color, edge, other, texels, cover.salt)); else { PlantMaterial m; m.leaf = true; m.ages = false; m.roughness = 0.85F; m.wax = 0.0F; out.materials.push_back(m); }
    struct Thallus { Seat seat; float radius, turn; int tile; std::uint32_t code; };
    auto list = std::make_shared<std::vector<Thallus>>(); Rolls roll{cover.salt + 3U}; float covered = 0.0F; const float goal = std::min(cover.amount, 1.0F) * host->area() * 0.75F;
    for (int tries = 0; tries < 60000 && static_cast<float>(list->size()) < most && covered < goal; ++tries) {
        const Seat s = host->sample(roll); if (s.at.y < 0.0F || cover.at(s) <= 0.0F) continue;
        const float r = each * 0.5F * (0.35F + 0.95F * std::pow(roll(), 1.4F)); bool apart = true; for (const Thallus& o : *list) apart = apart && length3(o.seat.at - s.at) > (o.radius + r) * 0.72F * spacing;
        if (!apart) continue;
        list->push_back({s, r, roll() * kTurn, static_cast<int>(roll() * 3.999F), static_cast<std::uint32_t>(roll() * 4.0e9F)}); covered += 3.0F * r * r;
    }
    // Points of the finest level, found on the finest host once: other levels use the same plants
    const auto surface = std::make_shared<HostSurface>(*host); const bool film = context.film;
    level = [=](Builder& b, int l) {
        static constexpr std::array<float, 4> kDetail{1.0F, 0.5F, 0.28F, 0.15F}; const float detail = kDetail[static_cast<std::size_t>(l)];
        for (const Thallus& t : *list) {
            const Base f = base_at(t.seat, t.turn); Rolls r{t.code}; const auto phase = t.code & 255U; const float shine = r(0.80F, 1.15F), u0 = static_cast<float>(t.tile & 1) * 0.5F, v0 = static_cast<float>(t.tile >> 1) * 0.5F;
            const auto drop = [&](Float3 p, Seat& s) { return surface->meet(p + f.z * (t.radius * 1.2F), f.z * -1.0F, t.radius * 3.0F, s); };
            if (k.form == 'c') {
                const int n = std::max(3, static_cast<int>((film ? 20.0F : 7.0F) * detail)); std::vector<Seat> at(static_cast<std::size_t>((n + 1) * (n + 1))); std::vector<std::uint8_t> there(at.size()); auto& p = b.parts[part]; const auto first = static_cast<std::uint32_t>(p.vertices.size());
                for (int j = 0; j <= n; ++j) for (int i = 0; i <= n; ++i) {
                    const float x = 2.0F * static_cast<float>(i) / static_cast<float>(n) - 1.0F, y = 2.0F * static_cast<float>(j) / static_cast<float>(n) - 1.0F; const auto q = static_cast<std::size_t>(j * (n + 1) + i); Seat& s = at[q]; const Float3 flat = t.seat.at + f.x * (x * t.radius) + f.y * (y * t.radius);
                    there[q] = drop(flat, s) ? 1U : 0U; if (there[q] == 0U) s = {flat, f.z};
                    const float lift = std::max(0.0004F, 0.010F * t.radius) * (l == 0 ? 1.0F : 1.0F + 3.0F * static_cast<float>(l)); const Float3 w = s.at + s.normal * lift;
                    p.vertices.push_back({w.x, w.y, w.z, pack_normal(s.normal), u0 + 0.25F * (x + 1.0F), v0 + 0.25F * (1.0F - y), pack_color({shine, shine, shine}, 0.0F), 255U | phase << 24U});
                }
                for (int j = 0; j < n; ++j) for (int i = 0; i < n; ++i) { const auto a = static_cast<std::uint32_t>(j * (n + 1) + i), c = a + static_cast<std::uint32_t>(n) + 1U; if (there[a] + there[a + 1U] + there[c] + there[c + 1U] < 4) continue; p.indices.insert(p.indices.end(), {first + a, first + a + 1U, first + c + 1U, first + a, first + c + 1U, first + c}); }
            } else if (k.form == 'l') {
                const float lobe = std::clamp(t.radius * 0.36F, 0.0022F, 0.020F * size); const int count = std::clamp(static_cast<int>(3.4F * t.radius * t.radius / (lobe * lobe) * (l == 0 ? 1.0F : l == 1 ? 0.7F : 0.4F)), 5, 160), n = l == 0 ? (film ? 9 : 4) : l == 1 ? 3 : 2;
                for (int i = 0; i < count; ++i) {
                    // From the rim inwards: inner lobes lie on outer ones
                    const float far = std::sqrt(1.0F - (static_cast<float>(i) + 0.5F) / static_cast<float>(count)) * 0.84F, a = static_cast<float>(i) * 2.39996F + r(-0.3F, 0.3F), edgeOf = 1.0F + 0.35F * (noise3({std::cos(a) * 1.6F, std::sin(a) * 1.6F, 0.0F}, t.code) - 0.5F); const Float3 out0 = f.x * std::cos(a) + f.y * std::sin(a); Seat s;
                    if (!drop(t.seat.at + out0 * (far * edgeOf * t.radius), s)) continue;
                    const float turn = a + r(-0.9F, 0.9F) * (1.4F - far); Float3 y = f.x * std::cos(turn) + f.y * std::sin(turn); y = unit3(y - s.normal * dot3(y, s.normal)); const Float3 x = cross3(y, s.normal), z = s.normal; const float w = lobe * r(0.7F, 1.25F) * (l == 0 ? 1.0F : 1.25F), rise = k.high * high * r(0.15F, 0.75F), curl = r(-0.4F, 0.9F), wave = r() * kTurn, tone = shine * r(0.82F, 1.12F); const int tile = static_cast<int>(r() * 3.999F);
                    b.sheet(part, n, n, phase, [&](float u, float v) {
                        const float q = 2.0F * u - 1.0F, ruffle = 0.16F * k.high * high * v * std::sin(q * 5.5F + wave) + 0.08F * k.high * high * v * v * std::sin(q * 12.0F + 2.0F * wave); const float up = 0.05F + rise * 0.5F * v * v + ruffle + 0.12F * q * q * k.high * high * curl;
                        return s.at + x * (q * w) + y * ((v - 0.12F) * w * 1.5F * (1.0F - 0.25F * rise * v)) + z * (std::max(up, 0.03F) * w);
                    }, [&](float, float) { return pack_color({tone, tone, tone}, 0.30F); }, [&](float u, float v) { return std::array<float, 2>{static_cast<float>(tile & 1) * 0.5F + 0.002F + 0.496F * u, static_cast<float>(tile >> 1) * 0.5F + 0.498F - 0.496F * v}; });
                }
            } else {
                // Forking, flattened branches; twice as many again on every order
                const bool fine = std::string_view(k.name) == "reindeer"; const int orders = (fine ? 7 : 6) - (film ? 0 : 1) - l; const int trunks = l < 2 ? (fine ? 6 : 9) : 4; const Float3 up = unit3(f.z + Float3{0, 0.45F, 0});
                const std::function<void(Float3, Float3, Float3, float, float, int)> grow = [&](Float3 at, Float3 way, Float3 wide, float length, float w, int left) {
                    const Float3 across = unit3(wide - way * dot3(wide, way)), thin = cross3(way, across); const float bend = r(-0.22F, 0.22F) * length, t0 = static_cast<float>(left) / static_cast<float>(orders), t1 = static_cast<float>(left - 1) / static_cast<float>(orders); const auto path = [&](float v) { return at + way * (length * v) + thin * (bend * v * v); }; const float end = left <= 1 ? 0.35F : 0.85F;
                    b.sheet(part, l == 0 && film ? 7 : 4, l == 0 && film ? 4 : 1, phase, [&](float u, float v) { const float a = kTurn * u, q = w * std::lerp(1.0F, end, v) * (1.0F + (l == 0 ? 0.35F * (noise3((path(v) + across * (std::cos(a) * w)) * (0.7F / w), t.code) - 0.5F) : 0.0F)); return path(v) + across * (std::cos(a) * q) + thin * (std::sin(a) * q * (fine ? 0.9F : 0.42F)); },
                            [&](float, float v) { return pack_color(mix(mix(edge, color, soft(0.0F, 0.5F, std::lerp(t0, t1, v))), other, 0.6F * soft(0.7F, 1.0F, std::lerp(t0, t1, v))) * shine, 0.35F); });
                    if (left <= 1) return; const Float3 tip = path(1.0F), on = unit3(path(1.0F) - path(0.7F)); const float open = r(0.35F, 0.70F), twist = r(-0.7F, 0.7F); const Float3 a2 = unit3(across + thin * twist);
                    for (const float s : {-1.0F, 1.0F}) grow(tip, unit3(on + a2 * (s * open) + up * 0.12F + Float3{r(-1, 1), r(-1, 1), r(-1, 1)} * 0.14F), a2, length * r(0.68F, 0.92F), w * std::max(end * 0.88F, 0.5F), left - 1);
                };
                for (int i = 0; i < trunks; ++i) { const float a = static_cast<float>(i) * 2.39996F, o = std::sqrt(static_cast<float>(i) / static_cast<float>(trunks)); const Float3 away = f.x * std::cos(a) + f.y * std::sin(a); grow(t.seat.at + away * (0.10F * t.radius * o) - f.z * (0.02F * t.radius), unit3(up + away * (1.15F * o)), unit3(cross3(up, away)), t.radius * 0.40F * high, t.radius * (fine ? 0.026F : 0.055F), orders); }
            }
        }
    };
    return true;
}
} // namespace dve::vegetation
