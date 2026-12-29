// Shows surface finishes (dve/surface_wear.hpp): scratched paint, flakes under clear coat, wax, chips, brushed and worn metal, trim.
//   dve_render_finishes OUT_FOLDER [--look NAME[,NAME...]|all] [--shape plate|form] [--set dial=value ...] [--voxels METRES]
//                       [--size WxH] [--frames N] [--sheet COLUMNS] [--save] [--turn DEGREES] [--zoom N]
// plate: 15 cm of the surface under one lamp; form: a smooth car-like body, as paint shops use to show a colour, under the sky.
// --sheet puts all pictures into sheet.png; --save writes the things as .dmesh, or .dvox with --voxels.
#include "dve/dvox.hpp"
#include "dve/player/frame_image.hpp"
#include "dve/player/player_renderer.hpp"
#include "dve/player/vulkan_player_renderer.hpp"
#include "dve/polygon_asset.hpp"

#include <algorithm>
#include <cstddef>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using namespace dve;
using namespace dve::player;

namespace {
constexpr float kPi = 3.14159265F;
Float3 minus(Float3 a, Float3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Float3 cross3(Float3 a, Float3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Float3 unit(Float3 a) { const float l = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); return l > 0.0F ? Float3{a.x / l, a.y / l, a.z / l} : Float3{0, 1, 0}; }
float soft(float a, float b, float x) { const float t = std::clamp((x - a) / (b - a), 0.0F, 1.0F); return t * t * (3.0F - 2.0F * t); }
float power(float x, float e) { return x < 0.0F ? -std::pow(-x, e) : std::pow(x, e); }

using Sheet = std::function<Float3(float, float)>;   // u, v in 0..1 -> metres
CookedPolygonAsset skin(const Sheet& at, int nu, int nv, const VoxelMaterialDefinition& material) {
    CookedPolygonAsset a;
    a.bounds.minimum = {1e9F, 1e9F, 1e9F}; a.bounds.maximum = {-1e9F, -1e9F, -1e9F};
    for (int j = 0; j <= nv; ++j) for (int i = 0; i <= nu; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(nu), v = static_cast<float>(j) / static_cast<float>(nv), e = 1.0e-3F;
        const float u0 = std::max(u - e, 0.0F), u1 = std::min(u + e, 1.0F), v0 = std::max(v - e, 0.0F), v1 = std::min(v + e, 1.0F);
        PolygonVertex x;
        x.position = at(u, v);
        const Float3 du = minus(at(u1, v), at(u0, v)), dv = minus(at(u, v1), at(u, v0));
        x.normal = unit(cross3(du, dv));
        const Float3 t = unit(du); x.tangent = {t.x, t.y, t.z, 1.0F}; x.texcoord = {u, v};
        a.vertices.push_back(x);
        a.bounds.minimum = {std::min(a.bounds.minimum.x, x.position.x), std::min(a.bounds.minimum.y, x.position.y), std::min(a.bounds.minimum.z, x.position.z)};
        a.bounds.maximum = {std::max(a.bounds.maximum.x, x.position.x), std::max(a.bounds.maximum.y, x.position.y), std::max(a.bounds.maximum.z, x.position.z)};
    }
    const auto id = [&](int i, int j) { return static_cast<std::uint32_t>(j * (nu + 1) + i); };
    for (int j = 0; j < nv; ++j) for (int i = 0; i < nu; ++i) a.indices.insert(a.indices.end(), {id(i, j), id(i + 1, j), id(i + 1, j + 1), id(i, j), id(i + 1, j + 1), id(i, j + 1)});
    PolygonSubmesh s; s.indexCount = static_cast<std::uint32_t>(a.indices.size()); a.submeshes.push_back(s);
    a.materials.push_back(material); a.materialBindings.emplace_back(); a.materialBindings[0].doubleSided = true;
    a.contentHash = polygon_asset_content_hash(a);
    return a;
}

// 15 cm, a little domed
constexpr float kPlate = 0.17F;
Float3 plate(float u, float v) { const float x = (u - 0.5F) * kPlate, y = (v - 0.5F) * kPlate; return {x, y, -0.45F * (x * x + y * y)}; }

// The form: half a metre from nose (+x) to tail, wheel arches hinted, a sharp line along the flank
struct Slice { float wide, high, low, crown; };
Slice slice(float t) {   // t -1 tail .. 1 nose
    const float ends = std::pow(std::max(0.0F, 1.0F - std::pow(std::abs(t), 3.2F)), 0.5F);
    const float cabin = soft(-0.86F, -0.12F, t) * (1.0F - soft(0.02F, 0.50F, t));
    const float arches = std::exp(-std::pow((t - 0.56F) / 0.20F, 2.0F)) + std::exp(-std::pow((t + 0.56F) / 0.22F, 2.0F));
    return {(0.088F + 0.011F * arches) * ends, (0.040F + 0.012F * arches * 0.4F) * ends, 0.030F * std::pow(ends, 0.6F), 0.047F * cabin * ends};
}
Float3 form(float u, float v) {
    const float t = -std::cos(kPi * v), a = -2.0F * kPi * u, c = std::cos(a), s = std::sin(a);
    const Slice k = slice(t);
    const float side = power(c, 0.62F), up = s >= 0.0F ? std::pow(s, 0.80F) : -std::pow(-s, 0.55F);
    const float roof = k.crown * soft(0.52F, 1.0F, up) ;
    const float line = 0.0035F * std::exp(-std::pow((up - 0.34F) / 0.10F, 2.0F)) * (up > 0.34F ? 1.0F : 0.35F);   // the shoulder
    const float z = side * (k.wide + line * (std::abs(t) < 0.92F ? 1.0F : 0.0F)) * (1.0F - 0.16F * soft(0.4F, 1.0F, up));
    return {0.25F * t, up >= 0.0F ? k.high * up + roof : k.low * up, z};
}

struct Options {
    std::filesystem::path out;
    std::vector<std::string> looks{"all"}, settings;
    std::string shape{"plate"};
    float voxels{0.0F}, turn{0.0F}, zoom{1.0F};
    std::uint32_t width{0}, height{0}, frames{0};
    int columns{0};
    bool save{false};
};

int run(int argc, char** argv) {
    Options o;
    const auto usage = [] { std::cout << "dve_render_finishes OUT_FOLDER [--look NAME,...|all] [--shape plate|form] [--set dial=value] [--voxels METRES] [--size WxH] [--frames N] [--sheet COLUMNS] [--save] [--turn DEGREES] [--zoom N]\nLooks:\n";
        for (const SurfaceWearLook& l : surface_wear_looks()) std::cout << "  " << l.name << "  (" << l.family << ")\n"; };
    if (argc < 2 || std::string(argv[1]) == "--help") { usage(); return argc < 2 ? 2 : 0; }
    o.out = argv[1];
    for (int i = 2; i < argc; ++i) {
        const std::string flag = argv[i];
        if (flag == "--save") { o.save = true; continue; }
        if (i + 1 >= argc) throw std::invalid_argument(flag + " needs a value");
        const std::string value = argv[++i];
        if (flag == "--look") { o.looks.clear(); std::size_t a = 0; while (a <= value.size()) { const std::size_t b = std::min(value.find(',', a), value.size()); if (b > a) o.looks.push_back(value.substr(a, b - a)); a = b + 1U; } }
        else if (flag == "--shape") o.shape = value;
        else if (flag == "--set") o.settings.push_back(value);
        else if (flag == "--voxels") o.voxels = std::stof(value);
        else if (flag == "--turn") o.turn = std::stof(value);
        else if (flag == "--zoom") o.zoom = std::stof(value);
        else if (flag == "--frames") o.frames = static_cast<std::uint32_t>(std::stoul(value));
        else if (flag == "--sheet") o.columns = std::stoi(value);
        else if (flag == "--size") { const auto x = value.find('x'); if (x == std::string::npos) throw std::invalid_argument("--size is WxH"); o.width = static_cast<std::uint32_t>(std::stoul(value.substr(0, x))); o.height = static_cast<std::uint32_t>(std::stoul(value.substr(x + 1U))); }
        else throw std::invalid_argument("there is no option " + flag);
    }
    const auto in = [](float v, float lo, float hi) { return v >= lo && v <= hi; }; // false for NaN
    if (!(o.voxels == 0.0F || in(o.voxels, 0.0005F, 0.05F))) throw std::invalid_argument("--voxels is metres from 0.0005 to 0.05, or 0 for polygons");
    if (!in(o.zoom, 0.05F, 50.0F)) throw std::invalid_argument("--zoom goes from 0.05 to 50");
    if (!in(o.turn, -3600.0F, 3600.0F)) throw std::invalid_argument("--turn is degrees from -3600 to 3600");
    if (o.width > 8192U || o.height > 8192U || o.frames > 10000U || o.columns > 64) throw std::invalid_argument("--size, --frames or --sheet is too large");
    const bool body = o.shape == "form";
    if (!body && o.shape != "plate") throw std::invalid_argument("--shape is plate or form");
    if (o.width == 0U) { o.width = body ? 1280U : 320U; o.height = body ? 800U : 320U; }
    if (o.frames == 0U) o.frames = body ? 32U : 16U;
    std::vector<const SurfaceWearLook*> looks;
    for (const std::string& name : o.looks) {
        if (name == "all") { for (const SurfaceWearLook& l : surface_wear_looks()) looks.push_back(&l); continue; }
        const SurfaceWearLook* l = find_surface_wear_look(name);
        if (l == nullptr) throw std::invalid_argument("there is no look '" + name + "'; --help lists them");
        looks.push_back(l);
    }
    std::filesystem::create_directories(o.out);
    std::string error;
    const auto need = [&](bool ok, const std::string& what) { if (!ok) throw std::runtime_error(what + ": " + error); };
    VulkanPlayerRendererOptions options;
    options.temporalAntiAliasing = true; options.shadowDistanceMeters = 3.0F; options.shadowCascadeResolution = 2048U; options.drawableWidth = o.width; options.drawableHeight = o.height;
    const std::unique_ptr<IPlayerRenderer> gpu = make_vulkan_player_renderer(options, &error);
    need(gpu != nullptr, "Vulkan");
    need(gpu->resize(o.width, o.height, &error), "picture size");

    VoxelMaterialDefinition floorMaterial; floorMaterial.baseColor = {0.23F, 0.23F, 0.235F, 1.0F}; floorMaterial.roughness = 0.8F;
    const CookedPolygonAsset floor = skin([](float u, float v) { return Float3{(v - 0.5F) * 6.0F, -0.045F, (u - 0.5F) * 6.0F}; }, 2, 2, floorMaterial);

    Rgba8Image sheet;
    const int columns = std::max(1, o.columns), rows = (static_cast<int>(looks.size()) + columns - 1) / columns;
    if (o.columns > 0) { sheet.width = o.width * static_cast<std::uint32_t>(columns); sheet.height = o.height * static_cast<std::uint32_t>(rows); sheet.pixels.assign(static_cast<std::size_t>(sheet.width) * sheet.height * 4U, 0U); }
    for (std::size_t n = 0; n < looks.size(); ++n) {
        VoxelMaterialDefinition material = make_surface_wear_material(*looks[n]);
        for (const std::string& s : o.settings) need(parse_surface_wear(s, material.wear, &material, &error), "--set " + s);
        const bool coated = material.shadingModel == MaterialShadingModel::ClearCoat;
        const Sheet where = body ? Sheet(form) : Sheet(plate);
        CookedPolygonAsset mesh;
        CookedVoxelAsset cubes(2U);
        if (o.voxels > 0.0F) {
            const float cell = o.voxels;
            cubes.voxelSizeMeters = cell; cubes.materials.resize(2U); cubes.materials[1] = material;
            const auto cells = [&](float metres) { return static_cast<int>(std::ceil(metres / cell)); };
            if (body) {
                // A crust three cubes deep; the flanks are found by their angle in each slice
                const auto inside = [&](Float3 p) {
                    const float t = p.x / 0.25F; if (std::abs(t) >= 0.9995F) return false;
                    const Slice k = slice(t); const float side = std::abs(p.z);
                    if (p.y < 0.0F) return p.y > -k.low && side < k.wide;
                    float lo = 0.0F, hi = 1.0F; for (int i = 0; i < 18; ++i) { const float mid = 0.5F * (lo + hi); (k.high * mid + k.crown * soft(0.52F, 1.0F, mid) < p.y ? lo : hi) = mid; }
                    if (lo > 0.9999F) return false;
                    const float s = std::pow(lo, 1.25F), c = std::sqrt(std::max(0.0F, 1.0F - s * s)), line = 0.0035F * std::exp(-std::pow((lo - 0.34F) / 0.10F, 2.0F)) * (lo > 0.34F ? 1.0F : 0.35F);
                    return side < std::pow(c, 0.62F) * (k.wide + (std::abs(t) < 0.92F ? line : 0.0F)) * (1.0F - 0.16F * soft(0.4F, 1.0F, lo));
                };
                const int nx = cells(0.25F), nz = cells(0.11F), y0 = -cells(0.032F), y1 = cells(0.11F);
                for (int z = -nz; z < nz; ++z) for (int y = y0; y < y1; ++y) for (int x = -nx; x < nx; ++x) {
                    const Float3 p{(static_cast<float>(x) + 0.5F) * cell, (static_cast<float>(y) + 0.5F) * cell, (static_cast<float>(z) + 0.5F) * cell};
                    if (!inside(p)) continue;
                    const float d = 3.0F * cell; bool deep = true;
                    for (const Float3 q : {Float3{d, 0, 0}, Float3{-d, 0, 0}, Float3{0, d, 0}, Float3{0, -d, 0}, Float3{0, 0, d}, Float3{0, 0, -d}}) deep = deep && inside({p.x + q.x, p.y + q.y, p.z + q.z});
                    if (!deep) (void)cubes.object.set_voxel({x, y, z}, 1);
                }
            } else { const int half = cells(0.5F * kPlate); for (int y = -half; y < half; ++y) for (int x = -half; x < half; ++x) for (int z = -3; z < 0; ++z) (void)cubes.object.set_voxel({x, y, z}, 1); }
        } else mesh = body ? skin(where, 480, 420, material) : skin(where, 64, 64, material);
        if (o.save) {
            const auto file = o.out / (std::string(looks[n]->name) + (o.voxels > 0.0F ? ".dvox" : ".dmesh"));
            need(o.voxels > 0.0F ? write_dvox(file, cubes, {}, &error) : write_dmesh(file, mesh, &error), file.string());
        }
        std::vector<GameRenderObject> objects(body ? 2U : 1U);
        objects[0].id = 2U;
        if (o.voxels > 0.0F) { objects[0].kind = GameGeometryKind::Voxel; objects[0].voxels = &cubes.object; objects[0].materials = cubes.materials; objects[0].voxelSizeMeters = o.voxels; }
        else { objects[0].kind = GameGeometryKind::Polygon; objects[0].polygon = &mesh; }
        if (body) { objects[1].id = 1U; objects[1].kind = GameGeometryKind::Polygon; objects[1].polygon = &floor; }
        PlayerRenderView view;
        view.objects = objects;
        RenderEnvironment& e = view.environment;
        e.globalIlluminationMode = GlobalIlluminationMode::AmbientHemisphere; e.globalIlluminationIntensity = 1.0F; e.fogDensityPerMeter = 0.0F;
        if (body) {
            e.skyMode = SkyMode::Physical; e.sunDirection = {0.35F, 0.62F, 0.55F}; e.sunIntensity = 2.6F; e.exposure = 0.75F; e.ambientOcclusionSamples = 16U; e.ambientOcclusionMaxDistanceMeters = 0.12F;
            e.shadowMode = ShadowMode::Soft; e.shadowFilter = RenderEnvironment::ShadowFilter::Pcss; e.shadowSoftnessRadians = 0.02F;
            const float a = (38.0F + o.turn) * kPi / 180.0F, away = 0.95F / o.zoom;
            view.camera.position = {std::sin(a) * away, 0.36F * away, std::cos(a) * away}; view.camera.target = {0.0F, 0.012F, 0.0F}; view.camera.verticalFieldOfViewRadians = 0.42F;
        } else {
            e.sunIntensity = 0.0F; e.ambientOcclusionSamples = 0U; e.shadowMode = ShadowMode::Off;
            e.skyColor = coated ? Float3{0.055F, 0.054F, 0.052F} : Float3{0.30F, 0.30F, 0.29F}; e.groundColor = coated ? Float3{0.03F, 0.03F, 0.03F} : Float3{0.08F, 0.08F, 0.08F}; e.studioLamps = !coated;
            SceneLight lamp; lamp.kind = SceneLightKind::Point; lamp.positionMeters = {-0.085F, 0.135F, 0.52F}; lamp.intensity = 1.0F; e.lights.push_back(lamp);
            const float pale = 0.3F * material.baseColor.x + 0.6F * material.baseColor.y + 0.1F * material.baseColor.z; e.exposure = 1.0F / (1.0F + 4.2F * pale);   // as a camera would
            view.camera.position = {0.02F, -0.05F, 0.55F}; view.camera.target = {0.0F, 0.0F, 0.0F}; view.camera.verticalFieldOfViewRadians = 2.0F * std::atan(0.075F / 0.55F / o.zoom);
        }
        view.camera.nearPlane = 0.02F; view.camera.farPlane = 30.0F; view.averageFrames = true;
        // A new thing: the frames before must not shine through
        view.averageFrames = false; need(gpu->render(view, &error) && gpu->present(&error), "frame");
        view.averageFrames = true;
        for (std::uint32_t f = 0; f < o.frames; ++f) need(gpu->render(view, &error) && gpu->present(&error), "frame");
        const Rgba8Image* const got = gpu->readback();
        if (got == nullptr || got->width != o.width || got->height != o.height || got->pixels.size() != static_cast<std::size_t>(o.width) * o.height * 4U) throw std::runtime_error("the picture did not come back");
        const Rgba8Image picture = *got;
        if (o.columns > 0) {
            const std::size_t at = (static_cast<std::size_t>(n / static_cast<std::size_t>(columns)) * o.height * sheet.width + (n % static_cast<std::size_t>(columns)) * o.width) * 4U;
            for (std::uint32_t y = 0; y < o.height; ++y) std::copy_n(picture.pixels.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y) * o.width * 4U), o.width * 4U, sheet.pixels.begin() + static_cast<std::ptrdiff_t>(at + static_cast<std::size_t>(y) * sheet.width * 4U));
        } else need(write_png(o.out / (std::string(looks[n]->name) + ".png"), picture, &error), "png");
        std::cout << looks[n]->name << '\n';
    }
    if (o.columns > 0) need(write_png(o.out / "sheet.png", sheet, &error), "sheet");
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    try { return run(argc, argv); } catch (const std::exception& e) { std::cerr << "dve_render_finishes: " << e.what() << '\n'; return 1; }
}
