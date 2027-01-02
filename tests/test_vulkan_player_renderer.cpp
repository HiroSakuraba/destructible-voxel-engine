// Vulkan player renderer vs the CPU player renderer on the same PlayerRenderView.
//
// The two backends are not expected to match pixel for pixel: the CPU path traces voxels and
// adds traced AO/GI, the GPU path rasterizes meshed bricks with image-based sky light and
// shadow-mapped sun. What must agree is what an image diff of a correct GPU frame shows:
//   * coverage: the same pixels are geometry vs sky (silhouette IoU),
//   * shading: lit vs shadowed regions land on the same side (mean colour error bounded),
//   * destruction: carving voxels out of an object changes the GPU frame where the hole is,
//     and only after the object's revision changed (mesh cache invalidation).
// Writes cpu.ppm / gpu.ppm / diff.ppm to DVE_PLAYER_GPU_DIFF_DIR when set, for inspection.
//
// No Vulkan device, no presentation or no compiled shaders -> honest skip (77).
#include "../src/player/env_switch.hpp"
#include "dve_test_skip.hpp"
#include "../src/player/visibility_selector.hpp"
#include "../src/player/gi_selector.hpp"
#include "dve/render/voxel_surface_mesher.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dve/game_world.hpp"
#include "dve/player/player_renderer.hpp"
#include "dve/player/vulkan_player_renderer.hpp"
#include "dve/lightning.hpp"
#include "dve/voxel_object.hpp"
#include "dve/voxel_textures.hpp"

namespace {

using namespace dve;
using namespace dve::player;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void save_ppm(const std::filesystem::path& path, const Rgba8Image& image) {
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << image.width << ' ' << image.height << "\n255\n";
    for (std::size_t i = 0; i < static_cast<std::size_t>(image.width) * image.height; ++i)
        out.write(reinterpret_cast<const char*>(image.pixels.data() + i * 4U), 3);
}

struct Scene {
    VoxelObject ground{1};
    VoxelObject tower{2};
    std::vector<GameRenderObject> objects;

    Scene() {
        // 4 m x 4 m slab, 0.2 m thick (0.1 m voxels), and a 0.8 m x 1.6 m x 0.8 m tower on it.
        for (int x = -20; x < 20; ++x)
            for (int z = -20; z < 20; ++z)
                for (int y = -2; y < 0; ++y) (void)ground.set_voxel({x, y, z}, 3);
        for (int x = 0; x < 8; ++x)
            for (int z = 0; z < 8; ++z)
                for (int y = 0; y < 16; ++y) (void)tower.set_voxel({x, y, z}, 9);
        GameRenderObject slab;
        slab.id = 1; slab.kind = GameGeometryKind::Voxel; slab.voxels = &ground; slab.voxelSizeMeters = 0.1F;
        GameRenderObject block;
        block.id = 2; block.kind = GameGeometryKind::Voxel; block.voxels = &tower; block.voxelSizeMeters = 0.1F;
        block.transform.position = {-0.4F, 0.0F, -0.4F};
        objects = {slab, block};
    }

    PlayerRenderView view(float aspect) const {
        PlayerRenderView v;
        v.objects = objects;
        v.camera.position = {2.6F, 2.0F, 3.4F};
        v.camera.target = {0.0F, 0.6F, 0.0F};
        v.camera.verticalFieldOfViewRadians = 0.9F;
        v.camera.nearPlane = 0.05F;
        v.camera.farPlane = 100.0F;
        (void)aspect;
        v.environment.sunDirection = {0.55F, 0.75F, 0.35F};
        v.environment.globalIlluminationMode = GlobalIlluminationMode::AmbientHemisphere;
        v.environment.ambientOcclusionSamples = 0U;
        v.environment.volumetricFogDensityPerMeter = 0.0F;
        return v;
    }
};

struct Diff {
    double silhouetteIoU{};
    double meanAbsoluteError{};   // 0..255 over pixels both call geometry
    std::uint64_t geometryPixels{};
};

// Geometry vs sky: the sky is a smooth vertical gradient in both renderers; classify by
// distance from that row's sky colour, sampled at the image's left/right edges where this
// camera sees no geometry above the horizon... robustly: use the top row as the sky reference.
Diff compare(const Rgba8Image& cpu, const Rgba8Image& gpu, Rgba8Image& diffImage) {
    Diff diff;
    std::uint64_t both = 0, either = 0;
    double error = 0.0;
    diffImage = cpu;
    const auto pixel = [](const Rgba8Image& image, std::uint32_t x, std::uint32_t y) {
        const std::size_t i = (static_cast<std::size_t>(y) * image.width + x) * 4U;
        return std::array<int, 3>{image.pixels[i], image.pixels[i + 1], image.pixels[i + 2]};
    };
    const auto is_geometry = [&](const Rgba8Image& image, std::uint32_t x, std::uint32_t y) {
        // The tested scene puts sky only above the slab: anything markedly darker or more
        // saturated than the sky column at the top row is geometry.
        const auto p = pixel(image, x, y);
        const auto sky = pixel(image, x, 0U);
        int distance = 0;
        for (int c = 0; c < 3; ++c) distance += std::abs(p[static_cast<std::size_t>(c)] - sky[static_cast<std::size_t>(c)]);
        return distance > 40 && y > image.height / 8U;
    };
    for (std::uint32_t y = 0; y < cpu.height; ++y)
        for (std::uint32_t x = 0; x < cpu.width; ++x) {
            const bool a = is_geometry(cpu, x, y), b = is_geometry(gpu, x, y);
            if (a || b) ++either;
            const std::size_t i = (static_cast<std::size_t>(y) * cpu.width + x) * 4U;
            if (a && b) {
                ++both;
                const auto p = pixel(cpu, x, y), q = pixel(gpu, x, y);
                int e = 0;
                for (int c = 0; c < 3; ++c) e += std::abs(p[static_cast<std::size_t>(c)] - q[static_cast<std::size_t>(c)]);
                error += e / 3.0;
                const auto v = static_cast<std::uint8_t>(std::min(255, e));
                diffImage.pixels[i] = diffImage.pixels[i + 1] = diffImage.pixels[i + 2] = v;
            } else {
                diffImage.pixels[i] = a != b ? 255 : 0;
                diffImage.pixels[i + 1] = 0;
                diffImage.pixels[i + 2] = a != b ? 255 : 0;
            }
        }
    diff.silhouetteIoU = either ? static_cast<double>(both) / static_cast<double>(either) : 1.0;
    diff.meanAbsoluteError = both ? error / static_cast<double>(both) : 0.0;
    diff.geometryPixels = both;
    return diff;
}

// A post that bends in the wind: rings of 8 corners around a line that leans by `lean`.
CookedPolygonAsset bent_post(float lean) {
    constexpr std::size_t kRings = 13U, kSides = 8U;
    CookedPolygonAsset a; a.objectId = 90U;
    VoxelMaterialDefinition m; m.name = "post"; m.baseColor = {0.7F, 0.3F, 0.2F, 1.0F}; m.roughness = 0.6F;
    a.materials.push_back(m); a.materialBindings.push_back({}); a.materialBindings[0].doubleSided = true;
    a.images.push_back({"checks", "image/raw", 2U, 2U, {255, 255, 255, 255, 90, 90, 90, 255, 90, 90, 90, 255, 255, 255, 255, 255}});
    a.samplers.push_back({}); a.textures.push_back({"checks", 0U, 0U}); a.materialBindings[0].baseColor.texture = 0U;
    a.bounds = {{1.0e9F, 1.0e9F, 1.0e9F}, {-1.0e9F, -1.0e9F, -1.0e9F}};
    for (std::size_t r = 0; r < kRings; ++r) for (std::size_t s = 0; s < kSides; ++s) {
        const float up = static_cast<float>(r) / static_cast<float>(kRings - 1U), turn = 6.2831853F * static_cast<float>(s) / static_cast<float>(kSides);
        PolygonVertex v; v.normal = {std::cos(turn), 0.0F, std::sin(turn)}; v.tangent = {0.0F, 1.0F, 0.0F, 1.0F}; v.color = {1.0F, 1.0F, 1.0F, 1.0F};
        v.position = {0.12F * v.normal.x + lean * up * up, 1.5F * up, 0.12F * v.normal.z}; v.texcoord = {static_cast<float>(s) * 0.5F, 3.0F * up}; v.texcoord1 = v.texcoord;
        a.bounds.minimum = {std::min(a.bounds.minimum.x, v.position.x), std::min(a.bounds.minimum.y, v.position.y), std::min(a.bounds.minimum.z, v.position.z)};
        a.bounds.maximum = {std::max(a.bounds.maximum.x, v.position.x), std::max(a.bounds.maximum.y, v.position.y), std::max(a.bounds.maximum.z, v.position.z)};
        a.vertices.push_back(v);
    }
    for (std::size_t r = 0; r + 1U < kRings; ++r) for (std::size_t s = 0; s < kSides; ++s) {
        const auto at = [&](std::size_t ring, std::size_t side) { return static_cast<std::uint32_t>(ring * kSides + side % kSides); };
        for (const std::uint32_t i : {at(r, s), at(r + 1U, s), at(r, s + 1U), at(r, s + 1U), at(r + 1U, s), at(r + 1U, s + 1U)}) a.indices.push_back(i);
    }
    a.submeshes.push_back({"post", 0U, static_cast<std::uint32_t>(a.indices.size()), 0U});
    a.contentHash = polygon_asset_content_hash(a);
    require(static_cast<bool>(validate_polygon_asset(a)), "the post is a proper mesh");
    return a;
}

// Something that bends keeps its materials and only sends its corners, and what nobody can see is left out. Every kind of
// shadow must come out as if each pose were a mesh of its own and everything were drawn.
void check_bending(std::uint32_t width, std::uint32_t height) {
    struct Kind { const char* name; void (*set)(RenderEnvironment&); std::size_t frames; };
    const Kind kinds[]{
        {"maps", [](RenderEnvironment&) {}, 1U},
        {"soft maps", [](RenderEnvironment& e) { e.shadowFilter = RenderEnvironment::ShadowFilter::Pcss; }, 1U},
        {"screen", [](RenderEnvironment& e) { e.screenShadowMeters = 0.5F; }, 1U},
        {"virtual maps", [](RenderEnvironment& e) { e.virtualShadows = true; }, 5U},
        {"distance field", [](RenderEnvironment& e) { e.shadowMaps = false; e.fieldShadowMeters = 20.0F; }, 1U},
        {"stencil", [](RenderEnvironment& e) { e.shadowMaps = false; e.stencilShadows = true; }, 1U},
        {"rays", [](RenderEnvironment& e) { e.shadowMaps = false; e.rayTracedShadows = true; }, 1U},
        {"planar", [](RenderEnvironment& e) { e.shadowMaps = false; e.planarShadows = 0.8F; }, 1U},
        {"blobs", [](RenderEnvironment& e) { e.shadowMaps = false; e.blobShadows = 0.8F; }, 1U},
        {"baked", [](RenderEnvironment& e) { e.bakedShadowMeters = 0.1F; }, 1U},
        {"traced light", [](RenderEnvironment& e) { e.pathTraceBounces = 1U; }, 1U},
        {"lamps", [](RenderEnvironment& e) { e.lightKind = RenderEnvironment::LightKind::Incandescent; e.lamp.atEye = false; e.lamp.place = {1.0F, 1.8F, 1.4F}; }, 1U}};
    std::string error;
    VulkanPlayerRendererOptions quick, plain; plain.skipHidden = false;
    for (const Kind& kind : kinds) {
        const auto a = make_vulkan_player_renderer(quick, &error), b = make_vulkan_player_renderer(plain, &error);
        require(a && b && a->resize(width, height, &error) && b->resize(width, height, &error), error);
        Scene scene; const CookedPolygonAsset rest = bent_post(0.0F); CookedPolygonAsset moving = rest;
        std::vector<Rgba8Image> before;
        for (int pose = 0; pose < 3; ++pose) {
            const CookedPolygonAsset fresh = bent_post(0.45F * static_cast<float>(pose));
            if (pose > 0) { moving.vertices = fresh.vertices; moving.bounds = fresh.bounds; mark_polygon_asset_bent(rest, moving); }
            require(moving.contentHash == rest.contentHash && static_cast<bool>(validate_polygon_asset(moving)), "a bent mesh keeps its materials");
            const auto shown = [&](const std::unique_ptr<IPlayerRenderer>& gpu, const CookedPolygonAsset& mesh) {
                PlayerRenderView v = scene.view(1.5F); kind.set(v.environment); v.averageFrames = v.environment.bakedShadowMeters + v.environment.fieldShadowMeters > 0.0F; // stills wait for what is worked out beside the game
                std::vector<GameRenderObject> objects = scene.objects;
                for (int i = 0; i < 3; ++i) { // one in the picture, one behind the eye whose shadow falls into it, one far away
                    GameRenderObject o; o.id = 10U + static_cast<unsigned>(i); o.kind = GameGeometryKind::Polygon; o.polygon = &mesh;
                    o.transform.position = i == 0 ? Float3{0.9F, 0.0F, 0.6F} : i == 1 ? Float3{3.6F, 0.0F, 4.6F} : Float3{-300.0F, 0.0F, 400.0F};
                    objects.push_back(o);
                }
                v.objects = objects;
                for (std::size_t f = 0; f < kind.frames; ++f) { const bool ok = gpu->render(v, &error) && gpu->present(&error); require(ok, std::string(kind.name) + ": " + error); }
                require(gpu->readback() != nullptr, "a picture");
                return *gpu->readback();
            };
            const Rgba8Image fast = shown(a, moving), slow = shown(b, fresh);
            std::size_t differ = 0U; for (std::size_t i = 0; i < fast.pixels.size(); i += 4U) if (!std::equal(fast.pixels.begin() + static_cast<std::ptrdiff_t>(i), fast.pixels.begin() + static_cast<std::ptrdiff_t>(i) + 4, slow.pixels.begin() + static_cast<std::ptrdiff_t>(i))) ++differ;
            if (const char* dir = std::getenv("DVE_PLAYER_GPU_DIFF_DIR")) { const std::string n = std::string("bend ") + kind.name + " " + std::to_string(pose); save_ppm(std::filesystem::path(dir) / (n + " quick.ppm"), fast); save_ppm(std::filesystem::path(dir) / (n + " plain.ppm"), slow); }
            const PlayerRenderStats s = a->last_stats(), t = b->last_stats();
            std::cout << "bending, " << kind.name << ", pose " << pose << ": " << differ << " pixels differ, draws " << s.objectDraws << '+' << s.shadowDraws << " against " << t.objectDraws << '+' << t.shadowDraws
                      << ", hidden " << s.hiddenSurfaces << ", bytes " << s.uploadedBytes << " against " << t.uploadedBytes << '\n';
            require(differ == 0U, std::string(kind.name) + ": a bent mesh is drawn differently from the same shape as a mesh of its own");
            // a lamp's maps look all around, so everything stays for them
            // A batch may hold both visible and offscreen copies. Count the
            // triangles submitted to the camera, independently of batching.
            require(s.polygons.submittedTriangles < t.polygons.submittedTriangles &&
                    (s.hiddenSurfaces > 0U || std::string_view(kind.name) == "lamps") && t.hiddenSurfaces == 0U,
                    "what nobody sees is left out, and only on request");
            for (const Rgba8Image& old : before) require(old.pixels != fast.pixels, std::string(kind.name) + ": another pose must be another picture");
            before.push_back(fast);
        }
    }
}

// Frames prepared while the card still draws the last one: something bends in every frame, nobody waits in between, and the
// last picture is the one that waiting after every submission gives.
void check_overlap(std::uint32_t width, std::uint32_t height) {
    struct Kind { const char* name; void (*set)(RenderEnvironment&); };
    const Kind kinds[]{{"maps", [](RenderEnvironment&) {}}, {"virtual maps", [](RenderEnvironment& e) { e.virtualShadows = true; }},
        {"stencil", [](RenderEnvironment& e) { e.shadowMaps = false; e.stencilShadows = true; }}, {"rays", [](RenderEnvironment& e) { e.shadowMaps = false; e.rayTracedShadows = true; }},
        {"planar", [](RenderEnvironment& e) { e.shadowMaps = false; e.planarShadows = 0.8F; }}, {"distance field", [](RenderEnvironment& e) { e.shadowMaps = false; e.fieldShadowMeters = 20.0F; }},
        {"baked", [](RenderEnvironment& e) { e.bakedShadowMeters = 0.1F; }}, {"traced light", [](RenderEnvironment& e) { e.pathTraceBounces = 1U; }}, {"screen", [](RenderEnvironment& e) { e.screenShadowMeters = 0.5F; }}};
    std::string error;
    for (const Kind& kind : kinds) {
        std::array<Rgba8Image, 2> last;
        for (const bool overlap : {false, true}) {
            VulkanPlayerRendererOptions options; options.overlapFrames = overlap;
            const auto gpu = make_vulkan_player_renderer(options, &error); require(gpu && gpu->resize(width, height, &error), error);
            Scene scene; const CookedPolygonAsset rest = bent_post(0.0F); CookedPolygonAsset moving = rest;
            for (int f = 0; f < 8; ++f) {
                const CookedPolygonAsset pose = bent_post(0.12F * static_cast<float>(f)); moving.vertices = pose.vertices; moving.bounds = pose.bounds; mark_polygon_asset_bent(rest, moving);
                PlayerRenderView v = scene.view(1.5F); kind.set(v.environment); v.averageFrames = v.environment.bakedShadowMeters + v.environment.fieldShadowMeters > 0.0F; std::vector<GameRenderObject> objects = scene.objects;
                GameRenderObject o; o.id = 10U; o.kind = GameGeometryKind::Polygon; o.polygon = &moving; o.transform.position = {0.9F - 0.05F * static_cast<float>(f), 0.0F, 0.6F}; objects.push_back(o); v.objects = objects;
                require(gpu->render(v, &error) && gpu->present(&error), std::string(kind.name) + ": " + error);
            }
            require(gpu->readback() != nullptr, "a picture"); last[overlap ? 1U : 0U] = *gpu->readback();
        }
        std::cout << "overlapping frames, " << kind.name << ": " << (last[0].pixels == last[1].pixels ? "same picture\n" : "ANOTHER PICTURE\n");
        require(last[0].pixels == last[1].pixels, std::string(kind.name) + ": overlapping frames change the picture");
    }
}

// Shadow maps in which nothing has changed are kept, and only those: whatever happens, the picture is as if all were drawn.
void check_still_maps(std::uint32_t width, std::uint32_t height) {
    std::string error; VulkanPlayerRendererOptions quick, plain; plain.skipHidden = false;
    for (const bool lamp : {false, true}) {
        const auto a = make_vulkan_player_renderer(quick, &error), b = make_vulkan_player_renderer(plain, &error);
        require(a && b && a->resize(width, height, &error) && b->resize(width, height, &error), error);
        Scene scene; const CookedPolygonAsset post = bent_post(0.0F), bent = bent_post(0.4F);
        // 0 first, 1 the same, 2 moved, 3 the same, 4 another light, 5 bent, 6 gone, 7 the same, 8 the eye moves
        for (int f = 0; f < 9; ++f) {
            const auto shown = [&](const std::unique_ptr<IPlayerRenderer>& gpu) {
                PlayerRenderView v = scene.view(1.5F); std::vector<GameRenderObject> objects = scene.objects;
                if (lamp) { v.environment.lightKind = RenderEnvironment::LightKind::Incandescent; v.environment.lamp.atEye = false; v.environment.lamp.place = {f >= 4 ? 0.7F : 1.0F, 1.8F, 1.4F}; }
                else if (f >= 4) v.environment.sunDirection = normalize(Float3{0.5F, 0.7F, 0.2F});
                if (f >= 8) v.camera.position.x += 0.2F;
                GameRenderObject o; o.id = 10U; o.kind = GameGeometryKind::Polygon; o.polygon = f >= 5 ? &bent : &post; o.transform.position = {f >= 2 ? 0.7F : 0.9F, 0.0F, 0.6F}; if (f < 6) objects.push_back(o);
                v.objects = objects; require(gpu->render(v, &error) && gpu->present(&error) && gpu->readback() != nullptr, error); return *gpu->readback();
            };
            require(shown(a).pixels == shown(b).pixels, "keeping still shadow maps changes picture " + std::to_string(f));
            const bool still = f == 1 || f == 3 || f == 7; const auto draws = a->last_stats().shadowDraws;
            require(still ? draws == 0U : (draws > 0U || (lamp && f == 8)), "shadow maps are kept when nothing moves, and only then; picture " + std::to_string(f) + " drew " + std::to_string(draws));
        }
        std::cout << "still shadow maps, " << (lamp ? "lamp" : "sun") << ": same pictures\n";
    }
}

// Two characters of one model whose material brings its own pictures share them, whichever poses they are first seen in.
void check_shared_pictures(std::uint32_t width, std::uint32_t height) {
    CookedPolygonAsset rest = bent_post(0.0F); rest.images.clear(); rest.textures.clear(); rest.samplers.clear(); rest.materialBindings[0] = {}; rest.materialBindings[0].doubleSided = true;
    std::vector<std::uint8_t> pixels(256U * 256U * 4U); for (std::size_t i = 0; i < pixels.size(); ++i) pixels[i] = static_cast<std::uint8_t>(i % 4U == 3U ? 255U : (i * 37U) >> 3U);
    rest.materials[0].baseColorMap = make_voxel_image("bark", 256U, 256U, pixels, VoxelImageRole::Color); rest.contentHash = polygon_asset_content_hash(rest);
    const auto posed = [&](float lean) { CookedPolygonAsset a = rest; const CookedPolygonAsset shape = bent_post(lean); a.vertices = shape.vertices; a.bounds = shape.bounds; mark_polygon_asset_bent(rest, a); return a; };
    const auto sent = [&](std::initializer_list<const CookedPolygonAsset*> shown) {
        std::string error; const auto gpu = make_vulkan_player_renderer({}, &error); require(gpu && gpu->resize(width, height, &error), error);
        Scene scene; PlayerRenderView v = scene.view(1.5F); std::vector<GameRenderObject> objects = scene.objects; unsigned id = 20U;
        for (const CookedPolygonAsset* mesh : shown) { GameRenderObject o; o.id = id; o.kind = GameGeometryKind::Polygon; o.polygon = mesh; o.transform.position = {0.5F * static_cast<float>(id++) - 10.0F, 0.0F, 0.6F}; objects.push_back(o); }
        v.objects = objects; const bool ok = gpu->render(v, &error) && gpu->present(&error); require(ok, error);
        return gpu->last_stats().uploadedBytes;
    };
    const CookedPolygonAsset a = posed(0.2F), b = posed(0.6F);
    const std::uint64_t alone = sent({&a}), both = sent({&a, &b});
    std::cout << "shared pictures: " << alone << " bytes for one character, " << both - alone << " more for a second\n";
    require(both > alone && both - alone < pixels.size(), "a second character of one model brings no pictures of its own");
}

void check_instances() {
    std::string error;
    const auto gpu = make_vulkan_player_renderer({}, &error);
    require(gpu && gpu->resize(160, 120, &error), error);
    std::vector<CookedPolygonAsset> copies(24, bent_post(0.0F));
    std::array<GameRenderObject, 24> objects{};
    for (std::size_t i = 0; i < objects.size(); ++i) {
        auto& object = objects[i];
        object.id = i + 1;
        object.kind = GameGeometryKind::Polygon;
        object.polygon = &copies[i];
        object.transform.position = {-1.4F + float(i % 8) * 0.4F, 0, -float(i / 8) * 0.7F};
    }
    Scene scene;
    auto view = scene.view(1.33F);
    view.objects = objects;
    view.camera.position = {0, 1, 4};
    view.camera.target = {0, 0.9F, 0};
    view.environment.shadowMaps = false;
    const auto draw = [&] {
        require(gpu->render(view, &error) && gpu->present(&error), error);
        return gpu->last_stats();
    };
    const auto first = draw();
    const auto perCopy = copies[0].indices.size() / 3;
    require(first.objectDraws == 1 && first.polygons.submittedTriangles == 24 * perCopy,
            "24 copies share one draw");
    objects[1].enabled = false;
    const auto hidden = draw();
    require(hidden.objectDraws == 1 && hidden.polygons.submittedTriangles == 23 * perCopy,
            "hiding one copy leaves its siblings");
    copies[2].materials[0].baseColor = {1, 0.1F, 0.1F, 1};
    copies[2].contentHash = polygon_asset_content_hash(copies[2]);
    const auto edited = draw();
    require(edited.objectDraws == 3 && edited.polygons.submittedTriangles == 23 * perCopy,
            "the edited copy separates from its neighbours");
}

void check_live_timing() {
    std::string error;
    VulkanPlayerRendererOptions options;
    options.liveGpuTimings = true;
    options.gridUploadBytes = 1024;
    options.globalIllumination = PlayerGlobalIlluminationMode::VoxelOneBounce;
    auto gpu = make_vulkan_player_renderer(options, &error);
    require(gpu && gpu->resize(96, 64, &error), error);
    Scene scene;
    auto view = scene.view(1.5F);
    std::uint64_t lastSample = 0;
    for (std::uint64_t frame = 1; frame <= 12; ++frame) {
        require(gpu->render(view, &error) && gpu->present(&error), error);
        const auto& timing = gpu->last_stats().gpu;
        if (timing.valid) {
            require(timing.sampleFrame >= lastSample && timing.sampleFrame < frame &&
                    timing.ageFrames == frame - timing.sampleFrame && timing.totalGpuMs >= 0,
                    "GPU sample belongs to a completed earlier frame");
            lastSample = timing.sampleFrame;
        }
        require(gpu->readback() != nullptr, "grid streaming readback");
    }
    require(lastSample != 0, "live timings delivered a sample");
}

void check_mesh_gi() {
    std::string error;
    VulkanPlayerRendererOptions settings;
    settings.meshGi = true;
    settings.globalIllumination = PlayerGlobalIlluminationMode::VoxelOneBounce;
    settings.tracedAoCellMeters = 0.05F;
    settings.globalIlluminationRays = 64;
    auto gpu = make_vulkan_player_renderer(settings, &error);
    require(gpu && gpu->resize(160, 120, &error), error);
    auto panel = [](Float4 color, bool floor) {
        CookedPolygonAsset a;
        a.materials.emplace_back().baseColor = color;
        a.materials[0].metallic = 0;
        a.materials[0].roughness = 0.8F;
        a.materialBindings.emplace_back().doubleSided = true;
        a.vertices.resize(4);
        for (int i = 0; i < 4; ++i) {
            auto& v = a.vertices[i];
            const float x = i == 0 || i == 3 ? -1.0F : 1.0F;
            const float y = i < 2 ? 0.0F : 1.0F;
            v.position = floor ? Float3{x, 0, 2 * y - 1} : Float3{x, y, -1};
            v.normal = floor ? Float3{0, 1, 0} : Float3{0, 0, 1};
            v.tangent = {1, 0, 0, 1};
            v.color = {1, 1, 1, 1};
            v.texcoord = {x, y};
        }
        a.indices = floor ? std::vector<std::uint32_t>{0,2,1,0,3,2} : std::vector<std::uint32_t>{0,1,2,0,2,3};
        a.bounds = {a.vertices[0].position, a.vertices[2].position};
        a.submeshes.push_back({"plane", 0, 6, 0});
        a.contentHash = polygon_asset_content_hash(a);
        return a;
    };
    auto white = panel({1,1,1,1}, true);
    auto red = panel({1,0,0,1}, false);
    auto blue = panel({0,0,1,1}, false);
    std::array<GameRenderObject, 2> objects{};
    for (std::size_t i = 0; i < 2; ++i) {
        objects[i].id = i + 1;
        objects[i].kind = GameGeometryKind::Polygon;
    }
    objects[0].polygon = &white;
    PlayerRenderView view;
    view.objects = objects;
    view.camera.position = {0, 1.9F, 2.1F};
    view.camera.target = {0, 0, -0.3F};
    view.camera.nearPlane = 0.05F;
    view.camera.farPlane = 60;
    view.camera.verticalFieldOfViewRadians = 0.9F;
    view.environment.sunDirection = {0, 0.45F, 0.9F};
    view.environment.globalIlluminationMode = GlobalIlluminationMode::AmbientHemisphere;
    view.environment.ambientOcclusionSamples = 0;
    const auto film = [&](const CookedPolygonAsset& wall, const char* name) {
        objects[1].polygon = &wall;
        for (int i = 0; i < 6; ++i) require(gpu->render(view, &error) && gpu->present(&error), error);
        const auto& image = *gpu->readback();
        if (const char* dir = std::getenv("DVE_PLAYER_GPU_DIFF_DIR")) save_ppm(std::filesystem::path(dir) / name, image);
        double bias = 0;
        for (int y = 60; y < 75; ++y) for (int x = 55; x < 105; ++x) {
            const auto offset = (y * 160 + x) * 4;
            bias += int(image.pixels[offset]) - int(image.pixels[offset+2]);
        }
        return bias / 750;
    };
    const double r = film(red, "gi-red.ppm");
    const double b = film(blue, "gi-blue.ppm");
    std::cout << "Red minus blue on white floor: " << r << " vs " << b << '\n';
    require(r > b + 1.0, "white floor must pick up the wall colour");
}

// ReSTIR must honor environment GI off/intensity, and whitewater must stay off
// without its DVE_WHITEWATER_FX opt-in (sync executor wait; output is only an
// averaged global tint, not a per-pixel composite).
void check_restir_whitewater_gates() {
    Scene scene;
    PlayerRenderView view = scene.view(1.5F);
    std::string error;
    VulkanPlayerRendererOptions options;
    options.globalIllumination = PlayerGlobalIlluminationMode::ReSTIRPathTrace;
    std::unique_ptr<IPlayerRenderer> gpu = make_vulkan_player_renderer(options, &error);
    require(gpu != nullptr, "ReSTIR renderer creation failed: " + error);
    require(gpu->resize(160U, 106U, &error), error);

    view.environment.globalIlluminationMode = GlobalIlluminationMode::Off;
    require(gpu->render(view, &error) && gpu->present(&error), error);
    require(gpu->last_stats().restirSamplesDispatched == 0U,
            "ReSTIR dispatched while environment GI is Off");
    require(gpu->last_stats().whitewaterSamplesDispatched == 0U,
            "whitewater dispatched without DVE_WHITEWATER_FX opt-in");

    OceanField sea;
    view.ocean = &sea;
    view.environment.globalIlluminationMode = GlobalIlluminationMode::AmbientHemisphere;
    view.environment.globalIlluminationIntensity = 0.0F;
    require(gpu->render(view, &error) && gpu->present(&error), error);
    require(gpu->last_stats().restirSamplesDispatched == 0U,
            "ReSTIR dispatched at zero GI intensity");
    require(gpu->last_stats().whitewaterSamplesDispatched == 0U,
            "whitewater dispatched without DVE_WHITEWATER_FX opt-in");

    view.environment.globalIlluminationIntensity = 1.0F;
    require(gpu->render(view, &error) && gpu->present(&error), error);
    require(gpu->last_stats().restirSamplesDispatched > 0U,
            "ReSTIR did not dispatch with GI enabled");
    require(gpu->last_stats().whitewaterSamplesDispatched == 0U,
            "whitewater dispatched without DVE_WHITEWATER_FX opt-in");
}

// Transport must actually engage when asked, reuse history, stay off for an
// invalid mask, and run direct-only paths by default with clamped bounces.
void check_transport_and_direct_paths() {
    Scene scene;
    PlayerRenderView view = scene.view(1.5F);
    std::string error;
    VulkanPlayerRendererOptions options;
    options.temporalAntiAliasing = false;
    auto gpu = make_vulkan_player_renderer(options, &error);
    require(gpu != nullptr, "transport renderer creation failed: " + error);
    require(gpu->resize(160U, 106U, &error), error);
    const auto set_transport = [](const std::string& value) {
#ifdef _WIN32
        _putenv_s("DVE_TRANSPORT", value.c_str());
#else
        if (value.empty()) unsetenv("DVE_TRANSPORT");
        else setenv("DVE_TRANSPORT", value.c_str(), 1);
#endif
    };
    const char* saved = std::getenv("DVE_TRANSPORT");
    const std::string savedValue = saved ? saved : "";
    struct Restore {
        decltype(set_transport) set;
        std::string value;
        ~Restore() { set(value); }
    } restore{set_transport, savedValue};

    view.environment.globalIlluminationMode = GlobalIlluminationMode::AmbientHemisphere;
    view.environment.globalIlluminationIntensity = 1.0F;
    view.environment.pathTraceBounces = 3U;
    view.environment.pathTraceSamples = 2U;
    set_transport("49");   // profile + temporal + spatial reuse
    for (int frame = 0; frame < 4; ++frame) {
        require(gpu->render(view, &error) && gpu->present(&error), error);
        require(gpu->last_stats().transportFlags == 49U,
                "transport mask 49 was not dispatched");
        require(gpu->last_stats().transportBounces == 3U, "transport bounce budget");
    }
    require(gpu->last_stats().transportReuseAccepted > 0U,
            "GI reuse accepted no history samples");

    set_transport("abc");
    require(gpu->render(view, &error) && gpu->present(&error), error);
    require(gpu->last_stats().transportFlags == 0U,
            "invalid DVE_TRANSPORT must leave the raster effects path");

    // The filter/stable/GI-probe bits above 8191 are documented masks, not
    // garbage: the tuned preset mask must dispatch as written.
    set_transport("67644");
    require(gpu->render(view, &error) && gpu->present(&error), error);
    require(gpu->last_stats().transportFlags == 67644U,
            "tuned transport mask 67644 was not dispatched");

    // The reserved direct-paths bit and undocumented high bits stay unset.
    for (const char* invalid : {"8192", "131072", "-1", "0x10"}) {
        set_transport(invalid);
        require(gpu->render(view, &error) && gpu->present(&error), error);
        require(gpu->last_stats().transportFlags == 0U,
                "reserved or undocumented DVE_TRANSPORT bits must stay unset");
    }

    set_transport("");
    view.environment.globalIlluminationMode = GlobalIlluminationMode::Off;
    view.environment.pathTraceBounces = 100000U;
    view.environment.pathTraceSamples = 1U;
    require(gpu->render(view, &error) && gpu->present(&error), error);
    require(gpu->last_stats().transportFlags == 8192U,
            "direct-only paths did not engage by default");
    require(gpu->last_stats().transportBounces == 64U,
            "direct bounce budget was not clamped to the validated bound");
}

// One draw contains both visible and occluded instances. The occluder
// disappears without camera motion, then the camera cuts and the target resizes.
int check_hiz_reveal() {
    if (!vulkan_player_renderer_available()) return 77;
    std::string error;
    VulkanPlayerRendererOptions options;
    options.temporalAntiAliasing = false;
    auto fast = make_vulkan_player_renderer(options,&error);
    if (!fast) { std::cerr << error << '\n'; return 77; }
    options.skipHidden = false;
    auto reference = make_vulkan_player_renderer(options,&error);
    require(reference != nullptr,error);
    Scene scene;
    VoxelObject wall{70};
    for (int x=-8; x<8; ++x)
        for (int y=-5; y<21; ++y)
            (void)wall.set_voxel({x,y,0},3);
    GameRenderObject cover;
    cover.id = 70;
    cover.kind = GameGeometryKind::Voxel;
    cover.voxels = &wall;
    cover.voxelSizeMeters = 0.1F;
    cover.transform.position = {0,0,2};
    const auto post = bent_post(0);
    std::vector<GameRenderObject> objects;
    for (unsigned i=0; i<17; ++i) {
        GameRenderObject o;
        o.id = i + 10;
        o.kind = GameGeometryKind::Polygon;
        o.polygon = &post;
        o.transform.position = {(float(i)-8)*0.45F,0,-1.5F};
        objects.push_back(o);
    }
    // One large indexed draw in addition to the instanced posts. It spans
    // multiple 64-command batches with both visible and off-screen clusters.
    auto fence = post;
    fence.vertices.clear();
    fence.indices.clear();
    for (unsigned i = 0; i < 32; ++i) {
        const auto start = static_cast<std::uint32_t>(fence.vertices.size());
        for (auto v : post.vertices) {
            v.position.x += (static_cast<float>(i) - 15.5F) * 0.45F;
            fence.vertices.push_back(v);
        }
        for (auto id : post.indices) fence.indices.push_back(start + id);
    }
    fence.bounds.minimum.x -= 7.0F;
    fence.bounds.maximum.x += 7.0F;
    fence.submeshes[0].indexCount = static_cast<std::uint32_t>(fence.indices.size());
    fence.contentHash = polygon_asset_content_hash(fence);
    require(static_cast<bool>(validate_polygon_asset(fence)), "cluster fence geometry");
    auto row = objects.front();
    row.id = 80;
    row.polygon = &fence;
    row.transform.position = {0,0,-2.25F};
    objects.push_back(row);
    objects.push_back(cover);
    auto view = scene.view(1.66F);
    view.camera.position = {0,0.75F,4};
    view.camera.target = {0,0.75F,0};
    view.environment.shadowMaps = true;
    std::vector<std::uint8_t> prior;
    for (unsigned frame=0; frame<7; ++frame) {
        if (frame == 0 || frame == 5) {
            const unsigned w = frame ? 271 : 321, h = frame ? 177 : 193;
            require(fast->resize(w,h,&error) && reference->resize(w,h,&error),error);
        }
        if (frame == 2) objects.pop_back();
        if (frame == 3) objects.push_back(cover);
        if (frame == 4) view.camera.position = {3,1,1};
        if (frame == 6) view.camera.position = {0,0.75F,2.025F};
        view.objects = objects;
        auto render = [&](auto& gpu) {
            require(gpu->render(view,&error) && gpu->present(&error) && gpu->readback(),error);
            return gpu->readback()->pixels;
        };
        auto a = render(fast);
        const auto fastStats = fast->last_stats();
        auto b = render(reference);
        require(a == b, "Hi-Z differs from direct rendering on frame " + std::to_string(frame));
        if (frame == 0) require(fastStats.meshletClusterBuilds > 0U,
                                "meshlets were not clustered on first sight");
        if (frame == 1) {
            require(fastStats.meshletClusterBuilds == 0U,
                    "meshlets were re-clustered in steady state");
            require(fastStats.hizCandidates > 0U, "GPU culling submitted no candidates");
            require(fastStats.hizRejected > 0U,
                    "GPU culling rejected nothing behind the wall");
        }
        if (frame == 2) require(fastStats.hizRecovered > 0U,
                                "GPU culling recovered nothing when the wall went");
        if (frame == 2) require(a != prior,"removing the wall must change the image");
        prior = std::move(a);
    }
    std::cout << "Hi-Z reveal: all seven frames match direct rendering\n";
    {
        // Toggling the switch rebuilds clusters once, without a re-upload;
        // steady frames after that build nothing.
        const char* saved = std::getenv("DVE_MESHLETS");
        const std::string savedValue = saved ? saved : "";
        const auto set_meshlets = [](const std::string& value) {
#ifdef _WIN32
            _putenv_s("DVE_MESHLETS", value.c_str());
#else
            if (value.empty()) unsetenv("DVE_MESHLETS");
            else setenv("DVE_MESHLETS", value.c_str(), 1);
#endif
        };
        view.objects = objects;
        const auto render_both = [&]() {
            require(fast->render(view,&error) && fast->present(&error) && fast->readback(),error);
            const auto stats = fast->last_stats();
            const auto pixels = fast->readback()->pixels;
            require(reference->render(view,&error) && reference->present(&error) && reference->readback(),error);
            require(pixels == reference->readback()->pixels,
                    "meshlet toggle changed the image");
            return stats;
        };
        set_meshlets("0");
        require(render_both().meshletClusterBuilds > 0U,
                "turning meshlets off did not drop clusters");
        require(render_both().meshletClusterBuilds == 0U,
                "clusters rebuilt while meshlets stayed off");
        set_meshlets(savedValue.empty() ? "1" : savedValue);
        require(render_both().meshletClusterBuilds > 0U,
                "turning meshlets back on did not rebuild clusters");
        require(render_both().meshletClusterBuilds == 0U,
                "clusters rebuilt in steady state after toggle");
        set_meshlets(savedValue);
    }
    if (env_is_one("DVE_TEST_CONES")) {
        // Two opposite grids. Viewed head-on, the near sheet covers the far
        // one on both camera cuts. Only the back-facing sheet can be culled.
        auto panels = post;
        panels.vertices.clear();
        panels.indices.clear();
        panels.materialBindings[0].doubleSided = false;
        for (unsigned side=0; side<2; ++side) {
            const auto base = static_cast<std::uint32_t>(panels.vertices.size());
            const float sign = side ? -1.0F : 1.0F;
            for (unsigned y=0; y<=24; ++y) for (unsigned x=0; x<=24; ++x) {
                auto v = post.vertices[0];
                v.position = {float(x)/12-1, float(y)/12-1, sign*0.1F};
                v.normal = {0,0,sign};
                v.texcoord = {float(x)/24,float(y)/24};
                panels.vertices.push_back(v);
                if (x && y) {
                    const auto i = base+y*25+x;
                    std::array<unsigned,6> ids{i-26,i-25,i,i,i-1,i-26};
                    if (side) std::reverse(ids.begin(),ids.end());
                    panels.indices.insert(panels.indices.end(),ids.begin(),ids.end());
                }
            }
        }
        panels.bounds = {{-1,-1,-0.1F},{1,1,0.1F}};
        panels.submeshes[0].indexCount = static_cast<std::uint32_t>(panels.indices.size());
        panels.contentHash = polygon_asset_content_hash(panels);
        require(static_cast<bool>(validate_polygon_asset(panels)), "cone test geometry");
        row.polygon = &panels;
        row.transform.position = {};
        objects = {row};
        view.objects = objects;
        view.camera.target = {};
        for (float z : {4.0F,-4.0F}) {
            view.camera.position = {0,0,z};
            const auto renderPanels = [&](auto& gpu) {
                require(gpu->render(view,&error) && gpu->present(&error) && gpu->readback(),error);
                return gpu->readback()->pixels;
            };
            require(renderPanels(fast)==renderPanels(reference),"normal cone changed the visible panel");
        }
        std::cout << "Opposite panel views match direct rendering\n";
    }
    return 0;
}

int run() {
    if (env_is_one("DVE_TEST_HIZ_REVEAL")) return check_hiz_reveal();
    if (!vulkan_player_renderer_available())
        return dve::testing::skip("Vulkan player renderer: built without SPIR-V shaders");
    constexpr std::uint32_t kWidth = 192U, kHeight = 128U;
    Scene scene;
    const PlayerRenderView view = scene.view(static_cast<float>(kWidth) / kHeight);

    std::string error;
    VulkanPlayerRendererOptions options;     // offscreen: readback every frame
    options.halfResolutionClouds = true;
    std::unique_ptr<IPlayerRenderer> gpu = make_vulkan_player_renderer(options, &error);
    if (!gpu) {
        if (std::getenv("DVE_REQUIRE_VULKAN") != nullptr) throw std::runtime_error("Vulkan required: " + error);
        return dve::testing::skip("Vulkan player renderer: " + error);
    }
    require(gpu->name() == "vulkan", "unexpected renderer name");
    const bool resized = gpu->resize(kWidth, kHeight, &error);
    require(resized, error);
    const bool gpuFrameOk = gpu->render(view, &error) && gpu->present(&error);
    require(gpuFrameOk, "GPU frame failed: " + error);
    const Rgba8Image* gpuFrame = gpu->readback();
    require(gpuFrame != nullptr && gpuFrame->valid(), "GPU renderer produced no readback");
    const Rgba8Image firstGpu = *gpuFrame;
    const PlayerRenderStats gpuStats = gpu->last_stats();
    require(gpuStats.voxelInstances == 2U, "GPU renderer did not see both voxel objects");

    check_bending(kWidth, kHeight);
    check_overlap(kWidth, kHeight);
    check_still_maps(kWidth, kHeight);
    check_shared_pictures(kWidth, kHeight);
    check_instances();
    check_live_timing();
    check_mesh_gi();
    check_restir_whitewater_gates();
    check_transport_and_direct_paths();

    // Look above the horizon and freeze time independently of the frame count.
    {
        PlayerRenderView sky = view;
        sky.camera.target = {2.6F, 4.0F, 0.0F};
        const auto frame = [&]() {
            const bool ok = gpu->render(sky, &error) && gpu->present(&error);
            require(ok && gpu->readback(), "weather frame: " + error);
            return gpu->readback()->pixels;
        };
        const auto originalTarget = sky.camera.target;
        sky.camera.target = {1.0F, 1.75F, 0.0F};
        const auto objects = sky.objects;
        sky.objects = {};
        const auto background = frame();
        sky.objects = objects;
        const auto clearWithGeometry = frame();
        sky.weather = ::rtp::atmo::WeatherPreset::Breeze;
        const auto reducedClouds = frame();
        sky.averageFrames = true;
        const auto fullClouds = frame();
        require(reducedClouds != fullClouds, "the reduced sky and full-resolution still use different sample grids");
        // With weather off, the empty scene identifies the pixels that contain voxels.
        std::size_t geometryPixels = 0;
        for (std::size_t i = 0; i < clearWithGeometry.size(); i += 4U) {
            if (clearWithGeometry[i] == background[i] && clearWithGeometry[i+1] == background[i+1] &&
                clearWithGeometry[i+2] == background[i+2])
                continue;
            require(reducedClouds[i] == fullClouds[i] && reducedClouds[i+1] == fullClouds[i+1] &&
                    reducedClouds[i+2] == fullClouds[i+2], "reduced sky must preserve geometry pixels");
            ++geometryPixels;
        }
        require(geometryPixels > 0U, "weather scene has a visible voxel silhouette");
        sky.averageFrames = false;
        sky.weather.reset();
        sky.camera.target = originalTarget;
        const auto clear = frame();
        sky.weather = ::rtp::atmo::WeatherPreset::Breeze;
        const auto clouds = frame();
        require(clouds != clear, "clouds should change the sky");
        sky.weatherSeconds = 25.0;
        require(frame() != clouds, "wind should advect dry clouds");
        sky.weather = ::rtp::atmo::WeatherPreset::Storm;
        const auto storm = frame();
        require(frame() == storm, "frozen weather should be repeatable");
        sky.weatherSeconds += 0.05;
        require(frame() != storm, "storm should move");
        sky.weather.reset();
        require(frame() == clear, "disabling weather should restore the clear sky");
        // The dial of steps: the number a sky was drawn for changes nothing, others do, and flat skies have no steps.
        const auto steps = [&](const char* name, float count) {
            sky.weather = ::rtp::atmo::parse_weather_preset_arg(name);
            sky.weatherSeconds = 5.0;
            sky.environment.cloudSteps = count;
            sky.averageFrames = true;   // full resolution
            const auto picture = frame();
            sky.averageFrames = false;
            return picture;
        };
        const auto check_steps = [&](const std::string& name, float own) {
            const auto automatic = steps(name.c_str(), 0.0F);
            require(automatic != clear, "clouds in sight: " + name);
            require(steps(name.c_str(), own) == automatic, "its own number of steps: " + name);
            require(steps(name.c_str(), 6.0F) != automatic, "fewer steps show: " + name);
        };
        check_steps("breeze", 20.0F);
        check_steps("cumulus", 48.0F);
        check_steps("cloud-sea", 76.0F);
        require(steps("mammatus", 6.0F) == steps("mammatus", 0.0F), "a flat sky takes no steps");
        sky.environment.cloudSteps = 0.0F;
        sky.weather.reset();
        auto previous = clear;
        for (const std::string name : {"cirrus", "dusk", "highlands", "coastal", "cumulus",
                                       "anvil", "lightning", "altocumulus", "iridescent", "nacreous",
                                       "sunset-tower", "silver-tower", "cloud-sea", "golden-cloud-sea", "asperitas",
                                       "mammatus", "lenticular", "nimbostratus", "cirrostratus", "virga"}) {
            sky.weather = ::rtp::atmo::parse_weather_preset_arg(name);
            require(sky.weather && name == ::rtp::atmo::weather_preset_name(*sky.weather), "weather lookup: " + name);
            sky.weatherSeconds = 0.0;
            const auto first = frame();
            require(first != clear && first != previous, "distinct sky: " + name);
            sky.weatherSeconds = 30.0;
            require(frame() != first, "clouds move with time: " + name);
            if (name == "anvil" || name == "lightning") {
                // Look across the horizon, at the next bolt that comes down there.
                const auto target = sky.camera.target;
                sky.camera.target = {2.6F, 3.2F, 0.0F};
                const double moment = gpu->lightning_moment(sky, 10.0);
                require(moment > 10.0 && moment < 10000.0, "there is a next bolt: " + name);
                sky.weatherSeconds = moment;
                const auto strike = frame();
                require(!gpu->lightning().empty(), "its thunder is known: " + name);
                // Thousands of strips of light are added up in half floats, whose last digit may differ: one level of 255, no more.
                const auto again = frame(); int apartBy = 0;
                for (std::size_t i = 0; i < strike.size(); ++i) apartBy = std::max(apartBy, std::abs(int(again[i]) - int(strike[i])));
                require(apartBy <= 1, "repeatable lightning: " + name + " " + std::to_string(apartBy));
                sky.environment.weather.lightning = 0.0F; sky.weatherSeconds = moment + 100.0; (void)frame(); // forgets the flash
                sky.weatherSeconds = moment;
                const auto without = frame();
                require(gpu->lightning().empty(), "no flashes without the dial: " + name);
                std::size_t brightened = 0;
                for (std::size_t i = 0; i < strike.size(); i += 4)
                    if (strike[i] > without[i] + 24) ++brightened;
                require(brightened > 20, "lightning should illuminate the air: " + name + " " + std::to_string(brightened));
                sky.environment.weather = {};
                sky.camera.target = target;
            }
            previous = first;
        }
        // Every sky answers to its dials, and comes back as it was drawn.
        for (std::uint32_t kind = 1U; kind <= kWeatherSkies; ++kind) {
            const std::string name = weather_sky_name(kind);
            sky.weather = weather_preset({.sky = kind});
            sky.weatherSeconds = 5.0;
            const auto drawn = frame();
            const auto turned = [&](float WeatherSettings::*dial, float value) {
                sky.environment.weather.*dial = value;
                const auto picture = frame();
                sky.environment.weather = {};
                return picture;
            };
            require(turned(&WeatherSettings::cover, 0.5F) != drawn, "cover: " + name);
            require(turned(&WeatherSettings::cover, 0.0F) != drawn, "no cover: " + name);
            require(turned(&WeatherSettings::density, 0.4F) != drawn, "density: " + name);
            require(turned(&WeatherSettings::darkness, 2.0F) != drawn, "darkness: " + name);
            require(turned(&WeatherSettings::height, 2.0F) != drawn, "height: " + name);
            require(turned(&WeatherSettings::haze, 8.0F) != drawn, "haze: " + name);
            require(turned(&WeatherSettings::rain, 1.0F) != drawn, "rain: " + name);
            require(frame() == drawn, "dials back: " + name);
        }
        // A change of wind moves clouds faster from now on, and does not make them jump.
        sky.weather = ::rtp::atmo::WeatherPreset::Breeze;
        sky.weatherSeconds = 40.0;
        const auto still = frame();
        sky.environment.weather.wind = 4.0F;
        require(frame() == still, "clouds stay where they are when the wind changes");
        sky.weatherSeconds = 45.0;
        const auto fast = frame();
        sky.environment.weather = {};
        sky.weather.reset(); (void)frame();
        sky.weather = ::rtp::atmo::WeatherPreset::Breeze;
        require(frame() != fast, "wind moves clouds");
        // The weather lights the ground: looking down at the objects from above, only light can change.
        const auto lit = [&](std::uint32_t kind, WeatherSettings dials, double seconds) {
            const auto camera = sky.camera;
            sky.camera.position = {0.5F, 6.0F, 0.5F}; sky.camera.target = {0.5F, 0.0F, 0.0F};
            sky.weather = kind == 0U ? std::nullopt : weather_preset({.sky = kind});
            dials.rain = 0.0F; dials.haze = 0.0F;
            sky.environment.weather = dials; sky.weatherSeconds = seconds;
            const auto picture = frame();
            sky.environment.weather = {}; sky.camera = camera;
            std::uint64_t sum = 0;
            for (std::size_t i = 0; i < picture.size(); i += 4U) sum += static_cast<std::uint64_t>(picture[i]) + picture[i + 1U] + picture[i + 2U];
            return sum;
        };
        const auto sky_named = [](const char* name) { return *find_weather_sky(name); };
        const std::uint64_t open = lit(0U, {}, 5.0);
        const WeatherSettings even{.shadows = 0.0F};
        for (const char* name : {"rain", "storm", "coastal", "lightning", "asperitas", "mammatus", "nimbostratus"}) {
            const std::uint32_t kind = sky_named(name);
            const std::uint64_t under = lit(kind, even, 5.0);
            require(under < open, std::string("a closed sky darkens the ground: ") + name);
            WeatherSettings half = even, none = even, clear_ = even; half.ground = 0.5F; none.ground = 0.0F; clear_.cover = 0.0F;
            require(lit(kind, half, 5.0) > under && lit(kind, none, 5.0) > lit(kind, half, 5.0), std::string("the dial of the ground's light: ") + name);
            require(lit(kind, clear_, 5.0) > under, std::string("without clouds there is no shade: ") + name);
        }
        require(lit(sky_named("storm"), even, 5.0) < lit(sky_named("rain"), even, 5.0), "a storm is darker than rain");
        for (const char* name : {"breeze", "cumulus", "highlands", "altocumulus", "lenticular"}) { // single clouds pass over
            const std::uint32_t kind = sky_named(name);
            std::uint64_t least = ~std::uint64_t{0}, most = 0;
            WeatherSettings small; small.shadow_size = 0.05F;
            for (int i = 0; i < 24; ++i) { const std::uint64_t now = lit(kind, small, 9.0 * i); least = std::min(least, now); most = std::max(most, now); }
            require(most > least + least / 50U, std::string("shadows of clouds pass over the ground: ") + name);
            require(lit(kind, even, 5.0) == lit(kind, even, 60.0), std::string("without shadows the light stays even: ") + name);
        }
        sky.weather.reset();
        require(lit(0U, {}, 5.0) == open, "the light comes back with the clear sky");
        // Point below the horizon with no geometry so only precipitation can move.
        sky.objects = {};
        sky.camera.target = {2.6F, -2.0F, 0.0F};
        sky.weather = ::rtp::atmo::WeatherPreset::Rain;
        const auto rain = frame();
        sky.weatherSeconds += 0.05;
        require(frame() != rain, "rain streaks should fall independently of clouds");
        sky.weather = ::rtp::atmo::WeatherPreset::Calm;
        const auto dry = frame();
        sky.weatherSeconds += 0.05;
        require(frame() == dry, "calm skies should have no precipitation");
        // Clouds above the clouds, behind every sky that is not of the highest kind itself.
        sky.camera.target = originalTarget; sky.weatherSeconds = 200.0;
        for (const char* name : {"calm", "rain", "cumulus", "dusk", "anvil", "sunset-tower", "cloud-sea", "lenticular", "virga"}) {
            sky.weather = weather_preset({.sky = sky_named(name)});
            sky.environment.weather = {}; const auto many = frame();
            sky.environment.weather.high = sky.environment.weather.middle = 0.0F;
            require(frame() != many, std::string("there are clouds above the clouds: ") + name);
        }
        // One sky turns into the next, and ends as if it had always been there.
        const auto apart = [](const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) { double sum = 0.0; for (std::size_t i = 0; i < a.size(); ++i) sum += std::abs(int(a[i]) - int(b[i])); return sum / static_cast<double>(a.size()); };
        sky.environment.weather = {}; sky.environment.weather.wet = 0.0F; sky.environment.weather.fade = 4.0F; sky.environment.weather.rain = 0.0F;
        const auto at = [&](const char* name, double seconds) { sky.weather = name ? weather_preset({.sky = sky_named(name)}) : std::nullopt; sky.weatherSeconds = seconds; return frame(); };
        (void)at("cumulus", 300.0);
        (void)at("storm", 301.0); const auto half = at("storm", 302.0), done = at("storm", 306.0);
        (void)at("storm", 100.0); const auto storm306 = at("storm", 306.0);
        (void)at("cumulus", 100.0); const auto cumulus302 = at("cumulus", 302.0);
        require(done == storm306, "a change of sky comes to its end");
        const double way = apart(cumulus302, storm306);
        require(apart(half, cumulus302) > 0.1 * way && apart(half, storm306) > 0.1 * way, "half way there are two skies");
        (void)at("cumulus", 400.0); (void)at(nullptr, 401.0); const auto going = at(nullptr, 402.0), gone = at(nullptr, 100.0);
        require(going != gone, "clouds go away gradually");
        // Most of a sky is taken from the frame before it, and looks like one that was drawn anew.
        for (const char* name : {"breeze", "cumulus", "cloud-sea"}) {
            (void)at(name, 500.0); for (int i = 1; i < 8; ++i) { sky.camera.target.x += 0.02F; (void)at(name, 500.0 + 0.03 * i); }
            const auto helped = at(name, 500.24); (void)at(name, 100.0); const auto whole = at(name, 500.24);
            require(apart(helped, whole) < 2.5, std::string("a sky from the frames before is off by ") + std::to_string(apart(helped, whole)) + ": " + name);
            sky.camera.target = originalTarget;
        }
        // Towers and seas stand in the world: there are clouds on every side, and one can rise into them. From far up, too, a ray goes where it should.
        const auto eye_ = sky.camera.position;
        for (const char* name : {"sunset-tower", "silver-tower", "cloud-sea", "golden-cloud-sea", "anvil", "lenticular", "virga", "lightning", "iridescent", "nacreous"}) {
            sky.objects = {}; sky.environment.weather = {}; sky.environment.weather.high = sky.environment.weather.middle = 0.0F; sky.environment.weather.fade = 0.0F;
            for (const auto& [x, z] : {std::pair{1.0F, 0.0F}, {-1.0F, 0.0F}, {0.0F, 1.0F}, {0.0F, -1.0F}}) {
                sky.camera.position = {0.0F, 2.0F, 0.0F}; sky.camera.target = {x, name[0] == 'i' ? 2.9F : 2.45F, z};
                sky.environment.weather.cover = 1.0F; const auto cloudy = at(name, 600.0);
                sky.environment.weather.cover = 0.0F; const double seen = apart(cloudy, at(name, 600.0)); // 0 without clouds; between broken ones there are gaps
                require(seen > 0.5, std::string("clouds stand on every side: ") + name + ", " + std::to_string(seen));
            }
            sky.environment.weather.cover = 1.0F; const auto fields = at(name, 600.0);
            if (name[1] == 'i' || name[0] == 'i' || (name[0] == 'n')) { if (std::string(name) != "silver-tower" && std::string(name) != "virga") continue; } // these are painted
            sky.environment.weather.shapes = 0.0F; require(at(name, 600.0) != fields, std::string("the painted sky is another one: ") + name);
            sky.environment.weather.shapes = 1.0F;
            sky.environment.weather.change = 0.0F; const auto fixed = at(name, 600.0); sky.environment.weather.wind = 0.0F; const auto calm = at(name, 600.0);
            if (std::string(name) != "anvil") require(at(name, 900.0) == calm, std::string("without wind and change clouds stay as they are: ") + name); // its lightning goes on
            sky.environment.weather.change = 1.0F; const auto then = at(name, 600.0); require(at(name, 900.0) != then, std::string("clouds change their shape: ") + name); sky.environment.weather.wind = 1.0F; (void)fixed;
            if (name[0] == 's') { // the fields repeat every 24 km, so the view from there is the same, unless rays go astray far from the origin
                sky.camera.position = {0.0F, 9000.0F, 0.0F}; sky.camera.target = {1.0F, 8999.7F, 0.3F}; const auto here = at(name, 600.0);
                sky.camera.position.x += 24000.0F; sky.camera.target.x += 24000.0F; const double off = apart(here, at(name, 600.0));
                require(off < 2.0, std::string("far away rays go where they should: ") + name + " " + std::to_string(off));
            }
        }
        // Decks can be risen through: painted below, grey within, a sea of clouds above that hides the ground
        for (const char* name : {"coastal", "mammatus", "nimbostratus", "asperitas"}) {
            sky.environment.weather = {}; sky.environment.weather.fade = 0.0F; sky.environment.weather.high = sky.environment.weather.middle = sky.environment.weather.rain = 0.0F;
            const float base = ::rtp::atmo::get_weather_preset(*weather_preset({.sky = sky_named(name)})).cloud_base_m;
            const auto spread = [&](float height, float look) { sky.camera.position = {0.0F, height, 0.0F}; sky.camera.target = {1.0F, height + look, 0.2F}; const auto a = at(name, 600.0); double sum = 0.0, square = 0.0; for (std::size_t i = 1; i < a.size(); i += 4U) { sum += a[i]; square += double(a[i]) * a[i]; } const double n = static_cast<double>(a.size() / 4U); return std::sqrt(std::max(square / n - sum * sum / n / n, 0.0)); };
            const double within = spread(base + 60.0F, 0.0F), over = spread(base + 2600.0F, -0.25F);
            require(within < 8.0 && over > within + 2.0, std::string("one rises through the deck: ") + name + " " + std::to_string(within) + " " + std::to_string(over));
        }
        sky.objects = objects; sky.camera.position = eye_; sky.camera.target = originalTarget; sky.environment.weather = {}; sky.environment.weather.wet = 0.0F; sky.environment.weather.rain = 0.0F;
        // Another seed, another sky of the same kind; the same seed, the same sky.
        for (const char* name : {"calm", "storm", "cumulus", "highlands", "altocumulus", "coastal", "sunset-tower", "cloud-sea", "anvil", "lenticular", "virga"}) {
            const auto seeded = [&](float seed) { sky.environment.weather.seed = seed; (void)at(name, 50.0); return at(name, 40.0); };
            const auto drawn = seeded(0.0F), one = seeded(1.0F), two = seeded(2.0F);
            require(drawn != one && one != two && drawn != two, std::string("every seed has a sky of its own: ") + name);
            require(seeded(1.0F) == one && seeded(0.0F) == drawn, std::string("a seed always gives the same sky: ") + name);
        }
        { // while a game runs, one turns into the other
            sky.environment.weather.seed = 3.0F; sky.environment.weather.fade = 4.0F; (void)at("silver-tower", 10.0); (void)at("silver-tower", 11.0);
            const auto first = at("silver-tower", 11.5); sky.environment.weather.seed = 4.0F; (void)at("silver-tower", 12.0); const auto half = at("silver-tower", 13.5), full = at("silver-tower", 17.0);
            require(half != first && half != full, "seeds fade into each other");
            sky.environment.weather.seed = 0.0F;
        }
        // The ground gets wet where rain can reach it, and stays dry under a roof.
        sky.objects = objects; sky.camera.position = {0.6F, 2.4F, 0.9F}; sky.camera.target = {0.0F, 0.0F, 0.0F};
        auto roofed = std::vector<GameRenderObject>(objects.begin(), objects.end()); roofed.push_back(roofed.front());
        roofed.back().id = 99; roofed.back().transform.position.y += 3.5F;
        const auto ground = [&](bool roof, float wet) { sky.objects = roof ? std::span<const GameRenderObject>(roofed) : objects; sky.environment.weather.wet = wet; return at("calm", 100.0); };
        require(ground(false, 1.0F) != ground(false, 0.0F), "rain wets the ground");
        const double open_ = apart(ground(false, 1.0F), ground(false, 0.0F)), covered = apart(ground(true, 1.0F), ground(true, 0.0F));
        require(covered < 0.1 * open_, "it stays dry under a roof: " + std::to_string(covered) + " of " + std::to_string(open_));
        // Each place remembers: a floor whose roof goes after the rain is dry, a wet one stays wet when a roof comes, and both dry in time.
        const auto after = [&](bool before, bool now, double later) {
            sky.environment.weather.wet = -1.0F; sky.environment.weather.rain = 1.0F; sky.objects = before ? std::span<const GameRenderObject>(roofed) : objects;
            (void)at("calm", 50.0); for (int i = 1; i < 4; ++i) (void)at("calm", 50.0 + i);
            sky.environment.weather.rain = 0.0F; sky.objects = now ? std::span<const GameRenderObject>(roofed) : objects; auto seen = at("calm", 53.2);
            for (double t = 63.0; t < 53.2 + later; t += 10.0) seen = at("calm", t);
            return seen;
        };
        const auto dryOpen = ground(false, 0.0F), dryRoofed = ground(true, 0.0F); const double wetOpen = apart(after(false, false, 0.0), dryOpen), opened = apart(after(true, false, 0.0), dryOpen);
        require(opened < 0.15 * wetOpen, "a floor that lay under a roof is dry when the roof goes: " + std::to_string(opened) + " of " + std::to_string(wetOpen));
        const double shut = apart(after(false, true, 0.0), dryRoofed); require(shut > 0.4 * wetOpen, "a wet floor stays wet when a roof comes: " + std::to_string(shut) + " of " + std::to_string(wetOpen));
        const double later = apart(after(false, false, 75.0), dryOpen); require(later < 0.1 * wetOpen, "and it dries: " + std::to_string(later) + " of " + std::to_string(wetOpen));
    }

    CpuPlayerRendererOptions cpuOptions;
    cpuOptions.quality = CpuRenderQuality::Fast;
    cpuOptions.threadCount = 2U;
    std::unique_ptr<IPlayerRenderer> cpu = make_cpu_player_renderer(nullptr, cpuOptions);
    const bool cpuResized = cpu->resize(kWidth, kHeight, &error);
    require(cpuResized, error);
    const bool cpuFrameOk = cpu->render(view, &error) && cpu->present(&error);
    require(cpuFrameOk, "CPU frame failed: " + error);
    const Rgba8Image cpuFrame = *cpu->readback();

    Rgba8Image diffImage;
    const Diff diff = compare(cpuFrame, firstGpu, diffImage);
    std::cout << "silhouette IoU " << diff.silhouetteIoU << ", mean |error| " << diff.meanAbsoluteError
              << " over " << diff.geometryPixels << " shared geometry pixels\n";
    if (const char* dir = std::getenv("DVE_PLAYER_GPU_DIFF_DIR")) {
        std::filesystem::create_directories(dir);
        save_ppm(std::filesystem::path(dir) / "cpu.ppm", cpuFrame);
        save_ppm(std::filesystem::path(dir) / "gpu.ppm", firstGpu);
        save_ppm(std::filesystem::path(dir) / "diff.ppm", diffImage);
    }
    require(diff.geometryPixels > kWidth * kHeight / 8U, "too little geometry on screen to compare");
    require(diff.silhouetteIoU > 0.97, "GPU and CPU geometry coverage disagree (IoU " +
                                           std::to_string(diff.silhouetteIoU) + ")");
    require(diff.meanAbsoluteError < 2.0, "GPU shading differs too much from the CPU reference (mean " +
                                               std::to_string(diff.meanAbsoluteError) + ")");

    // A live edit must update the GPU mesh even when the material table retains its address.
    std::vector<VoxelMaterialDefinition> editedMaterials(10);
    for (std::size_t i = 0; i < editedMaterials.size(); ++i)
        editedMaterials[i] = default_voxel_material(static_cast<MaterialId>(i));
    editedMaterials[9].baseColor = {1.0F, 0.0F, 0.0F, 1.0F};
    scene.objects[1].materials = editedMaterials;
    require(gpu->render(view, &error) && gpu->present(&error), "red material frame failed: " + error);
    const Rgba8Image redFrame = *gpu->readback();
    editedMaterials[9].baseColor = {0.0F, 1.0F, 0.0F, 1.0F};
    require(gpu->render(view, &error) && gpu->present(&error), "green material frame failed: " + error);
    const Rgba8Image greenFrame = *gpu->readback();
    std::size_t editedPixels = 0;
    for (std::size_t i = 0; i < redFrame.pixels.size(); i += 4U)
        if (redFrame.pixels[i] != greenFrame.pixels[i] || redFrame.pixels[i + 1U] != greenFrame.pixels[i + 1U])
            ++editedPixels;
    require(editedPixels > 100U, "in-place material edit did not change the GPU frame");
    scene.objects[1].materials = {};

    // Shared material fixtures: save both renderers' images and report differences. These are
    // observations, not parity claims.
    struct MaterialCase { const char* name; VoxelMaterialDefinition material; };
    std::vector<MaterialCase> cases;
    auto baseMaterial = default_voxel_material(9);
    baseMaterial.baseColor = {0.65F, 0.3F, 0.12F, 1.0F};
    baseMaterial.metallic = 1.0F; baseMaterial.roughness = 0.15F;
    cases.push_back({"metal_smooth", baseMaterial});
    baseMaterial.roughness = 0.85F; cases.push_back({"metal_rough", baseMaterial});
    baseMaterial.metallic = 0.0F; cases.push_back({"dielectric_rough", baseMaterial});
    baseMaterial.emissive = {1.2F, 0.1F, 0.05F}; cases.push_back({"emissive", baseMaterial});
    baseMaterial.emissive = {}; baseMaterial.baseColor = {1, 1, 1, 1};
    baseMaterial.baseColorMap = make_voxel_image("checker", 2, 2,
        {255, 30, 30, 255, 30, 255, 30, 255, 30, 255, 30, 255, 255, 30, 30, 255}, VoxelImageRole::Color);
    baseMaterial.textureTileMeters = 0.4F; cases.push_back({"textured", baseMaterial});
    baseMaterial.baseColorMap.reset();
    baseMaterial.roughness = 1.0F; baseMaterial.metallic = 1.0F;
    baseMaterial.ormMap = make_voxel_image("orm", 2, 2,
        {255, 30, 255, 255, 255, 220, 0, 255, 255, 220, 0, 255, 255, 30, 255, 255}, VoxelImageRole::Data);
    cases.push_back({"orm_texture", baseMaterial});
    baseMaterial.ormMap.reset(); baseMaterial.metallic = 0.0F; baseMaterial.emissive = {1.0F, 1.0F, 1.0F};
    baseMaterial.emissiveMap = make_voxel_image("emission", 2, 2,
        {255, 20, 20, 255, 20, 20, 255, 255, 20, 20, 255, 255, 255, 20, 20, 255}, VoxelImageRole::Color);
    cases.push_back({"emissive_texture", baseMaterial});
    baseMaterial.emissiveMap.reset(); baseMaterial.emissive = {};
    baseMaterial.normalMap = make_voxel_image("tilted normal", 1, 1, {220, 128, 220, 255}, VoxelImageRole::Normal);
    cases.push_back({"normal_map", baseMaterial});
    baseMaterial.normalMap.reset();
    editedMaterials[1].baseColor = {0.05F, 0.8F, 0.1F, 1.0F};
    baseMaterial.baseColor = {0.8F, 0.05F, 0.05F, 1.0F};
    baseMaterial.layers.push_back({1U, 0.5F});
    cases.push_back({"layered", baseMaterial});
    baseMaterial.layers.clear(); baseMaterial.baseColor = {1, 1, 1, 1};
    baseMaterial.transmission = 0.9F;
    baseMaterial.roughness = 0.05F; baseMaterial.indexOfRefraction = 1.5F;
    cases.push_back({"glass", baseMaterial});
    for (const auto& fixture : cases) {
        editedMaterials[9] = fixture.material;
        scene.objects[1].materials = editedMaterials;
        error.clear();
        const bool gpuMaterialOk = gpu->render(view, &error) && gpu->present(&error);
        require(gpuMaterialOk, std::string(fixture.name) + " GPU: " + error);
        const Rgba8Image gpuMaterial = *gpu->readback();
        if (std::string_view(fixture.name) == "textured" || std::string_view(fixture.name) == "normal_map") {
            editedMaterials[9].baseColorMap.reset();
            editedMaterials[9].normalMap.reset();
            const bool plainOk = gpu->render(view, &error) && gpu->present(&error);
            require(plainOk, "untextured control GPU: " + error);
            const auto* plain = gpu->readback();
            std::size_t changed = 0;
            for (std::size_t i = 0; i < plain->pixels.size(); i += 4U)
                if (plain->pixels[i] != gpuMaterial.pixels[i] || plain->pixels[i + 1U] != gpuMaterial.pixels[i + 1U]) ++changed;
            require(changed > 100U, "voxel map did not change the Vulkan image");
            editedMaterials[9] = fixture.material;
        }
        if (std::string_view(fixture.name) == "glass") {
            // Glass is followed at every quality, and must not come out as the opaque material.
            editedMaterials[9].transmission = 0.0F;
            const bool opaqueOk = gpu->render(view, &error) && gpu->present(&error);
            require(opaqueOk, "opaque control GPU: " + error);
            const auto* opaque = gpu->readback();
            std::size_t changed = 0;
            for (std::size_t i = 0; i < opaque->pixels.size(); i += 4U)
                if (std::abs(int(opaque->pixels[i]) - int(gpuMaterial.pixels[i])) > 8) ++changed;
            require(changed > 1000U, "glass looks like the opaque material on the GPU");
            editedMaterials[9] = fixture.material;
        }
        const bool cpuMaterialOk = cpu->render(view, &error) && cpu->present(&error);
        require(cpuMaterialOk, std::string(fixture.name) + " CPU: " + error);
        const Rgba8Image cpuMaterial = *cpu->readback();
        Rgba8Image difference;
        const Diff fixtureDiff = compare(cpuMaterial, gpuMaterial, difference);
        std::cout << "material " << fixture.name << ": mean error " << fixtureDiff.meanAbsoluteError
                  << ", shared pixels " << fixtureDiff.geometryPixels << "\n";
        if (const char* dir = std::getenv("DVE_PLAYER_GPU_DIFF_DIR")) {
            save_ppm(std::filesystem::path(dir) / (std::string(fixture.name) + "_cpu.ppm"), cpuMaterial);
            save_ppm(std::filesystem::path(dir) / (std::string(fixture.name) + "_gpu.ppm"), gpuMaterial);
            save_ppm(std::filesystem::path(dir) / (std::string(fixture.name) + "_diff.ppm"), difference);
        }
    }
    scene.objects[1].materials = {};

    // ORM red is baked occlusion, independent of its roughness and metallic channels.
    PlayerRenderView bakedView = view;
    bakedView.environment.sunIntensity = 0.0F;
    editedMaterials[9] = default_voxel_material(9);
    editedMaterials[9].baseColor = {0.8F, 0.8F, 0.8F, 1.0F};
    editedMaterials[9].ormMap = make_voxel_image("open ORM", 1, 1, {255, 255, 255, 255}, VoxelImageRole::Data);
    scene.objects[1].materials = editedMaterials;
    bool bakedOk = gpu->render(bakedView, &error) && gpu->present(&error);
    require(bakedOk, "open baked occlusion frame: " + error);
    const Rgba8Image openOrm = *gpu->readback();
    editedMaterials[9].ormMap = make_voxel_image("occluded ORM", 1, 1, {0, 255, 255, 255}, VoxelImageRole::Data);
    bakedOk = gpu->render(bakedView, &error) && gpu->present(&error);
    require(bakedOk, "occluded baked frame: " + error);
    const Rgba8Image darkOrm = *gpu->readback();
    std::size_t darkenedPixels = 0;
    for (std::size_t i = 0; i < openOrm.pixels.size(); i += 4U)
        if (int(openOrm.pixels[i]) > int(darkOrm.pixels[i]) + 4) ++darkenedPixels;
    require(darkenedPixels > 100U, "baked ORM occlusion must darken GPU ambient lighting");
    scene.objects[1].materials = {};

    // Ambient occlusion on: crevices (tower base, under the crate) darken on both renderers.
    // The sun is off so the image is ambient light only, which is what AO scales.
    PlayerRenderView flatView = view;
    flatView.environment.sunIntensity = 0.0F;
    PlayerRenderView aoView = flatView;
    aoView.environment.ambientOcclusionSamples = 16U;
    aoView.environment.ambientOcclusionMaxDistanceMeters = 0.6F;
    {
        const bool gpuFlatOk = gpu->render(flatView, &error) && gpu->present(&error);
        require(gpuFlatOk, "GPU ambient-only frame failed: " + error);
        const Rgba8Image gpuFlat = *gpu->readback();
        const bool cpuFlatOk = cpu->render(flatView, &error) && cpu->present(&error);
        require(cpuFlatOk, "CPU ambient-only frame failed: " + error);
        const Rgba8Image cpuFlat = *cpu->readback();
        const bool gpuAo = gpu->render(aoView, &error) && gpu->present(&error);
        require(gpuAo, "GPU AO frame failed: " + error);
        const Rgba8Image aoFrame = *gpu->readback();
        const bool cpuAo = cpu->render(aoView, &error) && cpu->present(&error);
        require(cpuAo, "CPU AO frame failed: " + error);
        const Rgba8Image cpuAoFrame = *cpu->readback();
        Rgba8Image aoDiffImage;
        const Diff aoDiff = compare(cpuAoFrame, aoFrame, aoDiffImage);
        // How much darker AO made each renderer's geometry, averaged over shared geometry.
        const auto darkening = [&](const Rgba8Image& with, const Rgba8Image& without) {
            double sum = 0.0; std::uint64_t n = 0;
            for (std::size_t i = 0; i < with.pixels.size(); i += 4U) {
                const int a = with.pixels[i] + with.pixels[i + 1U] + with.pixels[i + 2U];
                const int b = without.pixels[i] + without.pixels[i + 1U] + without.pixels[i + 2U];
                if (b > 60) { sum += double(b - a) / 3.0; ++n; }
            }
            return n ? sum / double(n) : 0.0;
        };
        const double gpuDark = darkening(aoFrame, gpuFlat), cpuDark = darkening(cpuAoFrame, cpuFlat);
        std::cout << "AO: silhouette IoU " << aoDiff.silhouetteIoU << ", mean |error| " << aoDiff.meanAbsoluteError
                  << "; mean darkening GPU " << gpuDark << " CPU " << cpuDark << "\n";
        if (const char* dir = std::getenv("DVE_PLAYER_GPU_DIFF_DIR")) {
            save_ppm(std::filesystem::path(dir) / "cpu_flat.ppm", cpuFlat);
            save_ppm(std::filesystem::path(dir) / "gpu_flat.ppm", gpuFlat);
            save_ppm(std::filesystem::path(dir) / "cpu_ao.ppm", cpuAoFrame);
            save_ppm(std::filesystem::path(dir) / "gpu_ao.ppm", aoFrame);
            save_ppm(std::filesystem::path(dir) / "diff_ao.ppm", aoDiffImage);
        }
        require(cpuDark > 0.02, "CPU reference shows no ambient occlusion in the test scene");
        require(gpuDark > 0.6 * cpuDark && gpuDark < 1.5 * cpuDark,
                "GPU ambient occlusion strength differs from the CPU reference (GPU " + std::to_string(gpuDark) +
                    ", CPU " + std::to_string(cpuDark) + ")");
        require(aoDiff.meanAbsoluteError < 3.0, "GPU ambient-only image differs too much from the CPU reference (mean " +
                                                    std::to_string(aoDiff.meanAbsoluteError) + ")");

        // Voxel-traced AO: same definition, rays walk the scene voxel grid instead of the depth buffer.
        VulkanPlayerRendererOptions tracedOptions;
        tracedOptions.ambientOcclusionMode = PlayerAmbientOcclusionMode::VoxelTraced;
        std::unique_ptr<IPlayerRenderer> traced = make_vulkan_player_renderer(tracedOptions, &error);
        require(traced != nullptr, "traced-AO renderer creation failed: " + error);
        require(traced->resize(kWidth, kHeight, &error), error);
        const bool tracedOk = traced->render(aoView, &error) && traced->present(&error);
        require(tracedOk, "traced AO frame failed: " + error);
        const Rgba8Image tracedFrame = *traced->readback();
        const double tracedDark = darkening(tracedFrame, gpuFlat);
        Rgba8Image tracedDiffImage;
        const Diff tracedDiff = compare(cpuAoFrame, tracedFrame, tracedDiffImage);
        std::cout << "traced AO: mean |error| " << tracedDiff.meanAbsoluteError << "; mean darkening " << tracedDark
                  << " (CPU " << cpuDark << ")\n";
        if (const char* dir = std::getenv("DVE_PLAYER_GPU_DIFF_DIR")) {
            save_ppm(std::filesystem::path(dir) / "gpu_traced_ao.ppm", tracedFrame);
            save_ppm(std::filesystem::path(dir) / "diff_traced_ao.ppm", tracedDiffImage);
        }
        require(tracedDark > 0.5 * cpuDark && tracedDark < 1.6 * cpuDark,
                "traced ambient occlusion strength differs from the CPU reference (GPU " + std::to_string(tracedDark) +
                    ", CPU " + std::to_string(cpuDark) + ")");
        require(tracedDiff.meanAbsoluteError < 3.5, "traced AO image differs too much from the CPU reference (mean " +
                                                        std::to_string(tracedDiff.meanAbsoluteError) + ")");

        // Traced one-bounce GI against the CPU reference's VoxelOneBounce (Reference quality keeps
        // the environment's mode), with the sun on so lit surfaces bounce light onto their
        // neighbours, and with the sun off so only the sky is bounced and occluded.
        VulkanPlayerRendererOptions giOptions;
        giOptions.globalIllumination = PlayerGlobalIlluminationMode::VoxelOneBounce;
        std::unique_ptr<IPlayerRenderer> giGpu = make_vulkan_player_renderer(giOptions, &error);
        require(giGpu != nullptr, "GI renderer creation failed: " + error);
        require(giGpu->resize(kWidth, kHeight, &error), error);
        VulkanPlayerRendererOptions rcOptions;
        rcOptions.globalIllumination = PlayerGlobalIlluminationMode::RadianceCascades;
        std::unique_ptr<IPlayerRenderer> rcGpu = make_vulkan_player_renderer(rcOptions, &error);
        require(rcGpu != nullptr, "radiance cascade renderer creation failed: " + error);
        require(rcGpu->resize(kWidth, kHeight, &error), error);
        CpuPlayerRendererOptions refOptions;
        refOptions.quality = CpuRenderQuality::Reference;
        refOptions.threadCount = 2U;
        std::unique_ptr<IPlayerRenderer> cpuRef = make_cpu_player_renderer(nullptr, refOptions);
        require(cpuRef->resize(kWidth, kHeight, &error), error);
        for (const bool sunOn : {true, false}) {
            PlayerRenderView giView = view;
            giView.environment.globalIlluminationMode = GlobalIlluminationMode::VoxelOneBounce;
            giView.environment.globalIlluminationSamples = 16U;
            giView.environment.globalIlluminationMaxDistanceMeters = 8.0F;
            if (!sunOn) giView.environment.sunIntensity = 0.0F;
            const bool refOk = cpuRef->render(giView, &error) && cpuRef->present(&error);
            require(refOk, "CPU one-bounce reference failed: " + error);
            const Rgba8Image reference = *cpuRef->readback();
            // The GPU one-bounce GI accumulates over frames (half-resolution rays + history).
            bool bounceOk = true;
            for (int frame = 0; frame < 12 && bounceOk; ++frame)
                bounceOk = giGpu->render(giView, &error) && giGpu->present(&error);
            require(bounceOk, "GPU one-bounce frame failed: " + error);
            const Rgba8Image bounce = *giGpu->readback();
            const bool ambientOk = gpu->render(giView, &error) && gpu->present(&error);
            require(ambientOk, "GPU ambient frame failed: " + error);
            const Rgba8Image ambient = *gpu->readback();
            Rgba8Image bounceDiffImage, ambientDiffImage;
            const Diff bounceDiff = compare(reference, bounce, bounceDiffImage);
            const Diff ambientDiff = compare(reference, ambient, ambientDiffImage);
            std::cout << "one-bounce GI (sun " << (sunOn ? "on" : "off") << "): traced mean |error| "
                      << bounceDiff.meanAbsoluteError << ", ambient-only " << ambientDiff.meanAbsoluteError << "\n";
            require(bounceDiff.meanAbsoluteError < 1.5 && bounceDiff.meanAbsoluteError < ambientDiff.meanAbsoluteError,
                    std::string("traced one-bounce GI (sun ") + (sunOn ? "on" : "off") +
                        ") is not closer to the CPU reference than ambient-only light");
            const bool rcOk = rcGpu->render(giView, &error) && rcGpu->present(&error);
            require(rcOk, "GPU radiance cascade frame failed: " + error);
            const Rgba8Image cascades = *rcGpu->readback();
            Rgba8Image rcDiffImage;
            const Diff rcDiff = compare(reference, cascades, rcDiffImage);
            std::cout << "radiance cascades (sun " << (sunOn ? "on" : "off") << "): mean |error| "
                      << rcDiff.meanAbsoluteError << " vs CPU one-bounce reference\n";
            if (const char* dir = std::getenv("DVE_PLAYER_GPU_DIFF_DIR")) {
                const std::string tag = sunOn ? "sun" : "nosun";
                save_ppm(std::filesystem::path(dir) / ("gpu_rc_" + tag + ".ppm"), cascades);
                save_ppm(std::filesystem::path(dir) / ("cpu_gi_" + tag + ".ppm"), reference);
                save_ppm(std::filesystem::path(dir) / ("gpu_gi_" + tag + ".ppm"), bounce);
                save_ppm(std::filesystem::path(dir) / ("gpu_ambient_" + tag + ".ppm"), ambient);
            }
            // The test scene's indirect light is faint, so the bar is "close to the CPU reference
            // and to the full one-bounce result", not "better than ambient" (which already is close).
            require(rcDiff.meanAbsoluteError < 1.5 && rcDiff.meanAbsoluteError < ambientDiff.meanAbsoluteError + 0.1,
                    std::string("radiance cascades (sun ") + (sunOn ? "on" : "off") +
                        ") differ too much from the CPU one-bounce reference");
        }
    }

    // Physical sky: background, sky light and sun colour come from the atmosphere model, like the CPU.
    {
        PlayerRenderView skyView = view;
        skyView.environment.skyMode = SkyMode::Physical;
        skyView.environment.globalIlluminationMode = GlobalIlluminationMode::VoxelOneBounce;
        skyView.environment.globalIlluminationSamples = 16U;
        skyView.environment.globalIlluminationMaxDistanceMeters = 8.0F;
        CpuPlayerRendererOptions refOptions;
        refOptions.quality = CpuRenderQuality::Reference;
        refOptions.threadCount = 2U;
        std::unique_ptr<IPlayerRenderer> cpuSky = make_cpu_player_renderer(nullptr, refOptions);
        require(cpuSky->resize(kWidth, kHeight, &error), error);
        const bool refOk = cpuSky->render(skyView, &error) && cpuSky->present(&error);
        require(refOk, "CPU physical-sky reference failed: " + error);
        const Rgba8Image reference = *cpuSky->readback();
        VulkanPlayerRendererOptions skyOptions;
        skyOptions.globalIllumination = PlayerGlobalIlluminationMode::VoxelOneBounce;
        std::unique_ptr<IPlayerRenderer> skyGpu = make_vulkan_player_renderer(skyOptions, &error);
        require(skyGpu != nullptr && skyGpu->resize(kWidth, kHeight, &error), "physical-sky renderer: " + error);
        const bool skyOk = skyGpu->render(skyView, &error) && skyGpu->present(&error);
        require(skyOk, "GPU physical-sky frame failed: " + error);
        const Rgba8Image physical = *skyGpu->readback();
        // The sun moves: the sky is rebuilt without recreating the live renderer.
        for (const float elevation : {0.9F, 0.6F, 0.35F}) {
            PlayerRenderView moved = skyView;
            moved.environment.sunDirection = {std::cos(elevation), std::sin(elevation), 0.2F};
            const auto t0 = std::chrono::steady_clock::now();
            const bool movedOk = skyGpu->render(moved, &error) && skyGpu->present(&error);
            require(movedOk, "GPU frame after the sun moved failed: " + error);
            std::cout << "physical sky, sun elevation " << elevation << ": frame "
                      << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() << " ms\n";
        }
        // Aerial perspective: exaggerated (the test scene is ten metres across) so the haze shows.
        {
            PlayerRenderView hazy = skyView;
            hazy.environment.aerialPerspectiveScale = 600.0F;
            hazy.environment.atmosphereMieScale = 4.0F;
            const bool hazyRefOk = cpuSky->render(hazy, &error) && cpuSky->present(&error);
            require(hazyRefOk, "CPU aerial-perspective reference failed: " + error);
            const Rgba8Image hazyReference = *cpuSky->readback();
            bool hazyOk = true;
            for (int frame = 0; frame < 3 && hazyOk; ++frame) hazyOk = skyGpu->render(hazy, &error) && skyGpu->present(&error);
            require(hazyOk, "GPU aerial-perspective frame failed: " + error);
            const Rgba8Image hazyGpu = *skyGpu->readback();
            const bool clearOk = skyGpu->render(skyView, &error) && skyGpu->present(&error);
            require(clearOk, "GPU clear-air frame failed: " + error);
            const Rgba8Image clearGpu = *skyGpu->readback();
            Rgba8Image hazyDiffImage;
            const Diff hazyDiff = compare(hazyReference, hazyGpu, hazyDiffImage);
            const Diff clearDiff = compare(hazyReference, clearGpu, hazyDiffImage);
            std::cout << "aerial perspective: GPU mean |error| vs CPU " << hazyDiff.meanAbsoluteError
                      << " (same view without haze: " << clearDiff.meanAbsoluteError << ")\n";
            if (const char* dir = std::getenv("DVE_PLAYER_GPU_DIFF_DIR")) {
                save_ppm(std::filesystem::path(dir) / "cpu_haze.ppm", hazyReference);
                save_ppm(std::filesystem::path(dir) / "gpu_haze.ppm", hazyGpu);
            }
            require(hazyDiff.meanAbsoluteError < clearDiff.meanAbsoluteError * 0.5 + 0.5,
                    "GPU aerial perspective does not match the CPU reference");
        }
        PlayerRenderView colourView = skyView;
        colourView.environment.skyMode = SkyMode::Colors;
        const bool colourOk = skyGpu->render(colourView, &error) && skyGpu->present(&error);
        require(colourOk, "GPU colour-sky frame failed: " + error);
        const Rgba8Image colours = *skyGpu->readback();
        Rgba8Image diffImage;
        const Diff physicalDiff = compare(reference, physical, diffImage);
        const Diff colourDiff = compare(reference, colours, diffImage);
        std::cout << "physical sky: GPU mean |error| vs CPU " << physicalDiff.meanAbsoluteError
                  << " (colour-sky GPU frame: " << colourDiff.meanAbsoluteError << ")\n";
        if (const char* dir = std::getenv("DVE_PLAYER_GPU_DIFF_DIR")) {
            save_ppm(std::filesystem::path(dir) / "cpu_physical.ppm", reference);
            save_ppm(std::filesystem::path(dir) / "gpu_physical.ppm", physical);
        }
        require(physicalDiff.meanAbsoluteError < 4.0 && physicalDiff.meanAbsoluteError < colourDiff.meanAbsoluteError,
                "GPU physical sky does not match the CPU reference");
    }

    // Same view again: cached meshes, identical frame.
    const bool again = gpu->render(view, &error) && gpu->present(&error);
    require(again, error);
    require(gpu->readback()->pixels == firstGpu.pixels, "unchanged scene rendered differently on the GPU");

    // Destruction: carve the tower's top half away; the GPU frame must change there.
    for (int x = 0; x < 8; ++x)
        for (int z = 0; z < 8; ++z)
            for (int y = 8; y < 16; ++y) (void)scene.tower.set_voxel({x, y, z}, kAirMaterial);
    const bool carvedOk = gpu->render(view, &error) && gpu->present(&error);
    require(carvedOk, error);
    const Rgba8Image& carved = *gpu->readback();
    std::uint64_t changed = 0;
    for (std::size_t i = 0; i < carved.pixels.size(); i += 4U)
        if (std::abs(int(carved.pixels[i]) - int(firstGpu.pixels[i])) > 8) ++changed;
    std::cout << "destruction changed " << changed << " pixels\n";
    require(changed > 200U, "carving the tower did not change the GPU frame (mesh cache not invalidated)");

    // Resizing rebuilds targets and keeps rendering.
    const bool smaller = gpu->resize(96U, 64U, &error) && gpu->render(view, &error) && gpu->present(&error);
    require(smaller, error);
    require(gpu->readback()->width == 96U && gpu->readback()->height == 64U, "resize did not change readback size");

    // A one-metre radius bound projects to 32 px at two metres with a 90° FOV.
    CookedPolygonAsset detailed;
    detailed.materials.emplace_back();
    detailed.materials[0].name = "detail";
    detailed.materialBindings.emplace_back();
    detailed.vertices = {{{-0.6F,-0.8F,0},{0,0,1}}, {{0.6F,-0.8F,0},{0,0,1}},
                         {{0,0.8F,0},{0,0,1}}};
    detailed.indices = {0,1,2};
    detailed.submeshes = {{"test",0,3,0}};
    detailed.bounds = {{-0.6F,-0.8F,0},{0.6F,0.8F,0}};
    detailed.contentHash = polygon_asset_content_hash(detailed);
    auto coarse = detailed;
    coarse.materials[0].baseColor = {0.2F,0.8F,0.2F,1};
    coarse.contentHash = polygon_asset_content_hash(coarse);
    const std::array<PolygonLodLevel,2> levels{{{&coarse,0},{&detailed,32}}};
    GameRenderObject instance;
    instance.kind = GameGeometryKind::Polygon;
    instance.id = 77;
    instance.polygon = &detailed;
    instance.polygonLods = levels;
    auto lodView = view;
    lodView.objects = std::span(&instance,1);
    lodView.camera.target = {0,0,0};
    lodView.camera.verticalFieldOfViewRadians = 1.5707963F;
    const auto select = [&](float depth, bool expectCoarse) {
        lodView.camera.position = {0,0,depth};
        require(gpu->render(lodView,&error) && gpu->present(&error), "LOD frame: " + error);
        require(gpu->last_stats().polygons.lodSelections == (expectCoarse ? 1U : 0U),
                "unexpected polygon LOD at depth " + std::to_string(depth));
    };
    select(3.0F,true);
    select(1.9F,true);
    select(1.6F,false);
    select(2.1F,false);
    select(3.0F,true);
    select(1.01F,false);

    std::cout << "Vulkan player renderer tests passed\n";
    return dve::testing::exit_code(false);
}

} // namespace

// Optional repeatable, headless benchmark. Run each traversal in its own process to
// include the real pipeline and cache setup, but exclude those frames from timing.
int benchmark_transport(const std::filesystem::path& out) {
    std::filesystem::create_directories(out);
    std::ofstream csv(out/"frames.csv");
    require(csv.good(),"benchmark output unavailable");
    csv<<"geometry,variant,mask,round,frame,gpu_ms,wall_ms\n";
    const bool paired=env_is_one("DVE_TRANSPORT_PAIRED");
    const unsigned scale=env_is_one("DVE_TRANSPORT_DOUBLE")?2U:1U;
    const bool smoke=env_is_one("DVE_TRANSPORT_SMOKE");
    const bool profile=env_is_one("DVE_TRANSPORT_PROFILE");
    const auto setMode=[](std::string value) {
#ifdef _WIN32
        _putenv_s("DVE_TRANSPORT",value.c_str());
#else
        if(value.empty()) unsetenv("DVE_TRANSPORT");
        else setenv("DVE_TRANSPORT",value.c_str(),1);
#endif
    };
    struct Trial { const char* name; int mask; };
    std::vector<Trial> tests={{"player",-1},{"control",0},{"profile",1},{"material",2},{"lights",4},
        {"hardware",8},{"temporal",16},{"spatial",32},{"reservoir",48},{"cache",64},
        {"compaction",128},{"sort",1024},{"queue",1152},{"adaptive",256},{"roulette",512},{"all",2046},{"hardware_lights",12},{"hardware_temporal",28},{"hardware_reservoir",60}};
    if(paired) std::erase_if(tests,[](Trial t){return t.mask==1 || t.mask==0;});
    std::string error;
    for(bool triangles:{true,false}) {
        const std::string kind=triangles?"polygon":"voxel";
        Scene scene;
        VoxelObject field{3};
        for(int x=-32;x<=32;x+=5) for(int z=-32;z<=32;z+=5) {
            if(x*x+z*z<120 || (x>0 && z>0)) continue;
            int height=2+((x+32)*31+(z+32)*17)%8;
            for(int y=0;y<height;++y) for(int k=0;k<4;++k)
                (void)field.set_voxel({x+k%2,2*y,z+k/2},5);
        }
        for(int x=-36;x<36;++x) for(int z=-36;z<36;++z)
            (void)scene.ground.set_voxel({x,-1,z},3);
        auto blocks=scene.objects[1];
        blocks.id=3; blocks.voxels=&field; blocks.transform.position={};
        scene.objects.push_back(blocks);
        std::vector<VoxelMaterialDefinition> palette(10);
        for(unsigned i=0;i<10;++i) {
            palette[i]=default_voxel_material(static_cast<MaterialId>(i));
            palette[i].roughness=0.8F;
            palette[i].metallic=0;
        }
        palette[3].baseColor={0.55F,0.5F,0.45F,1};
        palette[5].baseColor={0.28F,0.52F,0.68F,1};
        palette[9].transmission=0.95F;
        palette[9].baseColor={0.92F,0.96F,1,1};
        palette[9].roughness=0.04F;
        std::array<CookedPolygonAsset,3> assets;
        for(unsigned i=0;i<3;++i) {
            auto& o=scene.objects[i];
            if(!triangles) { o.materials=palette; continue; }
            render::VoxelSurfaceMeshOptions mesh;
            mesh.cellSizeMeters={0.1F,0.1F,0.1F}; mesh.objectId=o.id;
            require(render::build_voxel_surface_mesh(*o.voxels,palette,mesh,assets[i],nullptr,&error),error);
            assets[i].contentHash=polygon_asset_content_hash(assets[i]);
            o.kind=GameGeometryKind::Polygon; o.polygon=&assets[i]; o.voxels=nullptr;
        }
        auto view=scene.view(16.F/9.F);
        view.camera.position={3.7F,2.8F,4.2F};
        auto& env=view.environment;
        env.pathTraceBounces=3; env.pathTraceSamples=2; env.pathTraceRoulette=false;
        env.globalIlluminationIntensity=1; env.globalIlluminationMaxDistanceMeters=40;
        env.shadowMode=ShadowMode::Hard;
        env.localLightSamples=1;
        for(int i=0;i<24;++i) {
            SceneLight l;
            l.kind=i%2?SceneLightKind::Disc:SceneLightKind::Quad;
            l.positionMeters={float(i%6)-2.5F,3.2F,float(i/6)-1.5F};
            l.edgeU={0.3F,0,0}; l.edgeV={0,0,0.3F};
            l.intensity=1.25F;
            env.lights.push_back(l);
        }
        VulkanPlayerRendererOptions options;
        options.quality=CpuRenderQuality::Reference;
        options.temporalAntiAliasing=false;
        auto gpu=make_vulkan_player_renderer(options,&error);
        require(gpu && gpu->resize(320*scale,180*scale,&error),error);
        if (env_is_one("DVE_TRANSPORT_MOTION")) {
            // A translated camera, then a moving orbit, a cut, a stationary
            // frame and independent edits. Keep the same seeds in every trial.
            const auto initial=view.camera;
            const auto pose=scene.objects[1].transform.position;
            const auto motion=[&](int i) {
                view.camera=initial;
                const float slide=0.055F*(std::min(i,15)-8);
                view.camera.position.x+=slide;
                view.camera.position.z-=slide;
                view.camera.target.x+=slide;
                view.camera.target.z-=slide;
                if(i>=16) {
                    const float t=0.018F*(i-15);
                    view.camera.position.x=slide+3.7F*std::cos(t)-4.2F*std::sin(t);
                    view.camera.position.z=-slide+4.2F*std::cos(t)+3.7F*std::sin(t);
                    view.camera.position.y-=0.35F*std::sin(t);
                }
                if(i>=32) {
                    view.camera.position={-3.2F,2.8F,4.2F};
                    view.camera.target=initial.target;
                    if(i>=35) view.camera.position.x+=0.035F*(i-34);
                }
                env.lights[0].intensity=i>=34 ? 4.5F : 1.25F;
                scene.objects[1].transform.position=pose;
                if(i>=36) scene.objects[1].transform.position.x+=0.3F;
            };
            std::vector<Trial> modes={{"off",12},{"temporal",28},{"spatial",44},{"both",60}};
            if(smoke) modes={{"off",12},{"both",60},{"software",48}};
            const bool timing=env_is_one("DVE_TRANSPORT_MOTION_TIMING");
            const bool savings=env_is_one("DVE_TRANSPORT_SAVINGS");
            if (savings) modes={{"both",60},{"shared",2108},{"reuse",4156},{"temporalReuse",4124}};
            const bool filter=env_is_one("DVE_TRANSPORT_FILTER");
            if (filter) modes={{"shared",2108},{"reuse",4156},{"filtered",18492},{"adaptive",51228},{"steady",53276}};
            std::array<Rgba8Image,4> controls;
            const auto trial=[&](Trial test,int round,bool reference) {
                const int mask=profile?(test.mask|1):test.mask;
                setMode(std::to_string(mask));
                env.pathTraceSamples=reference?64U:2U;
                std::cout<<"motion "<<kind<<" "<<test.name<<" "<<round<<std::endl;
                for(int i=0;i<(timing?32:38);++i) {
                    motion(i);
                    auto start=std::chrono::steady_clock::now();
                    require(gpu->render(view,&error) && gpu->present(&error) && gpu->readback(),error);
                    const double wall=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
                    const double ms=gpu->last_stats().gpu.effectsMs;
                    require(ms>0,"Missing transport timestamp");
                    csv<<kind<<','<<test.name<<','<<mask<<','<<round<<','<<i<<','<<ms<<','<<wall<<std::endl;
                    if(!round && !profile && !timing && !reference && (i==0 || i==15 || i==32 || i==34)) {
                        auto& base=controls[i==0?0:i==15?1:i==32?2:3];
                        if (filter) {
                            if (test.mask==2108) base=*gpu->readback();
                            else if (test.mask==18492) {
                                if (i==15) require(base.pixels!=gpu->readback()->pixels,"filter inactive during motion");
                                base=*gpu->readback();
                            } else if (i!=15) {
                                require(base.pixels==gpu->readback()->pixels,"adaptive tracing survived a reset");
                            } else if (test.mask==51228) {
                                require(base.pixels!=gpu->readback()->pixels,"adaptive variant inactive during motion");
                            }
                        } else if(savings) {
                            if(test.mask==60) base=*gpu->readback();
                            else if(test.mask==2108 || i!=15)
                                require(base.pixels==gpu->readback()->pixels,"shared visibility or history reset changed image");
                        } else if(test.mask==12) base=*gpu->readback();
                        else if(test.mask==60) {
                            const bool same=base.pixels==gpu->readback()->pixels;
                            require(i==15?!same:same, i==15?"no moving reuse":"history survived a reset");
                        }
                    }
                    if(!round && !profile && !timing && (i>=6 || i==0))
                        save_ppm(out/(kind+"_"+test.name+"_"+std::to_string(i)+".ppm"),*gpu->readback());
                }
            };
            if(timing) {
                // Bracket each measured run with identical moving-camera
                // controls so shifts in GPU clock do not favor a variant.
                const auto control=modes.front();
                modes.erase(modes.begin());
                int index=0;
                trial(control,index,false);
                for(int round=0;round<6;++round) {
                    for(auto test:modes) {
                        trial(test,index,false);
                        trial(control,++index,false);
                    }
                    std::rotate(modes.begin(),modes.begin()+1,modes.end());
                }
                continue;
            }
            for(int round=0;round<(profile||smoke||savings||filter?1:3);++round) {
                for(auto test:modes) trial(test,round,false);
                std::rotate(modes.begin(),modes.begin()+1,modes.end());
            }
            if(!smoke && !profile) trial({"reference",12},0,true);
            continue;
        }
        auto order=tests;
        for(int r=0;r<(smoke||profile?1:3);++r) {
            for(auto candidate:order) for(int pair=0;pair<(paired?2:1);++pair) {
                auto test=candidate;
                if(paired && pair==0) test={"control",0};
                if(profile && test.mask<0) continue;
                const int mask=profile?(test.mask|1):test.mask;
                if(profile && test.mask==1) continue;
                setMode(mask<0?"":std::to_string(mask));
                std::cout<<kind<<" "<<test.name<<" "<<r<<std::endl;
                for(int i=0;i<(smoke?4:profile?7:22);++i) {
                    auto start=std::chrono::steady_clock::now();
                    require(gpu->render(view,&error) && gpu->present(&error) && gpu->readback(),error);
                    double wall=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
                    double ms=gpu->last_stats().gpu.effectsMs;
                    require(ms>0,"Missing GPU timestamp");
                    csv<<kind<<','<<test.name<<','<<mask<<','<<r<<','<<i<<','<<ms<<','<<wall<<std::endl;
                }
                if(!r) save_ppm(out/(kind+"_"+test.name+".ppm"),*gpu->readback());
            }
            if(!r) { std::reverse(order.begin(),order.end()); std::rotate(order.begin(),order.begin()+1,order.end()); }
            else std::rotate(order.begin(),order.begin()+5,order.end());
        }
        if (profile) {
            // Reproject across a viewpoint change and reset after a light edit.
            setMode("113");
            for(int frame=0;frame<6;++frame) {
                if(frame==3) view.camera.position.x+=0.2F;
                if(frame==5) env.lights[0].intensity*=2;
                require(gpu->render(view,&error) && gpu->present(&error) && gpu->readback(),error);
            }
        }
        if(!smoke && !profile) {
            setMode("0"); env.pathTraceSamples=64;
            require(gpu->render(view,&error) && gpu->present(&error) && gpu->readback(),error);
            save_ppm(out/(kind+"_reference.ppm"),*gpu->readback());
        }
    }
    setMode("");
    return 0;
}

// Separate geometry classes, identical camera motion and lighting. Repeated
// edits of one object exercise invalidation while static shapes stay resident.
int benchmark_virtual(const std::filesystem::path& out) {
    std::filesystem::create_directories(out);
    std::ofstream csv(out/"frames.csv");
    csv<<"scene,frame,effects_ms,wall_ms\n";
    require(csv.good(),"Cannot write virtual benchmark");
    VulkanPlayerRendererOptions options;
    options.quality=CpuRenderQuality::Reference;
    options.temporalAntiAliasing=false;
    std::string error;
    auto gpu=make_vulkan_player_renderer(options,&error);
    require(gpu && gpu->resize(384,216,&error),error);
    Scene scene;
    std::vector<std::uint8_t> rgba;
    for (unsigned y=0;y<128;++y) for(unsigned x=0;x<128;++x) {
        const auto a=static_cast<std::uint8_t>(((x/8+y/8)%2)?210:85);
        rgba.insert(rgba.end(),{a,static_cast<std::uint8_t>(100+x),static_cast<std::uint8_t>(90+y),255});
    }
    std::vector<VoxelMaterialDefinition> palette(10);
    for(unsigned i : {3U,9U}) {
        palette[i]=default_voxel_material(i);
        palette[i].baseColorMap=make_voxel_image("checks",128,128,rgba,VoxelImageRole::Color);
        palette[i].textureTileMeters=1.F;
    }
    auto floor=bent_post(0);
    floor.indices.clear(); floor.vertices.clear();
    floor.images[0]={"checks","image/raw",128U,128U,rgba};
    floor.bounds.minimum={-4,0,-4}; floor.bounds.maximum={4,0,4};
    for(int x=-16;x<16;++x) for(int z=-16;z<16;++z) {
        unsigned first=static_cast<unsigned>(floor.vertices.size());
        for(unsigned i : {0U,1U,3U,2U}) {
            PolygonVertex v;
            v.position={.25F*float(x+int(i>>1)),0,.25F*float(z+int(i&1))};
            v.normal={0,1,0}; v.tangent={1,0,0,1}; v.color={1,1,1,1};
            v.texcoord={.125F*float((x+16)/4),.125F*float((z+16)/4)};
            floor.vertices.push_back(v);
        }
        for(unsigned i:{0U,1U,2U,0U,2U,3U}) floor.indices.push_back(first+i);
    }
    floor.submeshes[0].indexCount=static_cast<unsigned>(floor.indices.size());
    floor.contentHash=polygon_asset_content_hash(floor);
    auto post=bent_post(0);
    post.images[0]=floor.images[0];
    post.contentHash=polygon_asset_content_hash(post);
    const char* carveEnv=std::getenv("DVE_VIRTUAL_CARVE_FIELD");
    const bool carveField=carveEnv && std::strcmp(carveEnv,"1")==0;
    VoxelObject field{12};
    for(int x=-30;x<=30;x+=5) for(int z=-30;z<=30;z+=5)
        if(x*x+z*z>250) for(int y=0;y<3+((x+z+60)%9);++y)
            (void)field.set_voxel({x,y,z},9);
    for(int x=-32;x<32;++x) for(int z=-32;z<32;++z) (void)scene.ground.set_voxel({x,-1,z},3);
    for(auto& o:scene.objects) {o.materials=palette; o.voxelSizeMeters=.125F;}
    auto objects=scene.objects;
    auto fence=objects.back(); fence.id=12; fence.voxels=&field; fence.transform.position={};
    objects.push_back(fence);
    for(bool voxels:{false,true}) {
        auto view=scene.view(16.F/9.F);
        auto& e=view.environment;
        e.pathTraceBounces=3; e.pathTraceSamples=2; e.pathTraceRoulette=false;
        e.globalIlluminationIntensity=1; e.globalIlluminationMaxDistanceMeters=40;
        e.shadowMode=ShadowMode::Hard;
        view.weather=::rtp::atmo::WeatherPreset::Storm;
        view.weatherSeconds=8;
        std::vector<GameRenderObject> items;
        const std::string name=voxels ? "voxels" : "polygons";
        if(voxels) items=objects;
        else {
            GameRenderObject mesh;
            mesh.kind=GameGeometryKind::Polygon; mesh.id=20; mesh.polygon=&floor;
            items.push_back(mesh);
            mesh.polygon=&post;
            for(int i=-3;i<=3;++i) {
                ++mesh.id; mesh.transform.position={float(i)*.7F,0,-.6F};
                items.push_back(mesh);
            }
            ++mesh.id; mesh.transform.position={.4F,0,.5F};
            items.push_back(mesh);
        }
        CookedPolygonAsset pose;
        for(int i=-5;i<18;++i) {
            const bool edit=i>=0 && i%3==0;
            if(edit && voxels) {
                if(carveField) {
                    // Six different columns in the same sparse multi-brick object.
                    const int x=-15+5*(i/3);
                    for(int y=0;y<12;++y) (void)field.set_voxel({x,y,-20},kAirMaterial);
                } else {
                    for(int j=0;j<8;++j) (void)scene.tower.set_voxel({j,15-i/3,7},kAirMaterial);
                }
            } else if(edit) {
                pose=bent_post(.06F*float(1+i/3));
                pose.images[0]=floor.images[0];
                pose.contentHash=polygon_asset_content_hash(pose);
                items.back().polygon=&pose;
            }
            view.objects=items;
            view.camera.position={2.6F+.025F*float(i),2.F,3.4F};
            view.weatherSeconds=8.+.032*double(i);
            const auto begin=std::chrono::steady_clock::now();
            require(gpu->render(view,&error) && gpu->present(&error) && gpu->readback(),error);
            const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
            const auto timing=gpu->last_stats().gpu.effectsMs;
            require(timing>0,"Enable DVE_GPU_TIMESTAMPS=1");
            csv<<name<<','<<i<<','<<timing<<','<<ms<<std::endl;
            if(i>=0) save_ppm(out/(name+std::to_string(i)+".ppm"),*gpu->readback());
        }
    }
    return 0;
}

int benchmark_paths(const std::filesystem::path& out) {
    std::filesystem::create_directories(out);
    std::ofstream csv(out / "frames.csv");
    require(csv.good(), "cannot write benchmark CSV");
    csv << "scene,frame,effects_ms,wall_ms\n";
    std::string error;
    VulkanPlayerRendererOptions options;
    options.quality = CpuRenderQuality::Reference;
    options.temporalAntiAliasing = false;
    auto gpu = make_vulkan_player_renderer(options, &error);
    require(gpu && gpu->resize(640U, 360U, &error), error);
    Scene scene;
    auto view = scene.view(16.0F / 9.0F);
    auto& env = view.environment;
    env.pathTraceBounces = 3U;
    env.pathTraceSamples = 2U;
    env.pathTraceRoulette = false;
    env.globalIlluminationIntensity = 1.0F;
    env.globalIlluminationMaxDistanceMeters = 40.0F;
    env.shadowMode = ShadowMode::Hard;
    const auto measure = [&](const char* name) {
        view.objects = scene.objects;
        std::cout << "640x360 reference 3 bounces 2 paths " << name << std::endl;
        for (int i = -12; i < 48; ++i) {
            const auto start = std::chrono::steady_clock::now();
            require(gpu->render(view, &error) && gpu->present(&error) && gpu->readback(), error);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            const auto g = gpu->last_stats().gpu;
            require(g.effectsMs > 0.0, "need DVE_GPU_TIMESTAMPS=1 and traced lighting");
            csv << name << ',' << i << ',' << g.effectsMs << ',' << ms << std::endl;
        }
        save_ppm(out / (std::string(name) + ".ppm"), *gpu->readback());
    };
    measure("solid");
    // One destructible object with distant clusters of small blocks and broad voids.
    VoxelObject field{3};
    for (int x = -42; x <= 42; x += 6)
        for (int z = -42; z <= 42; z += 6) {
            if ((x * x + z * z) < 300 || (x > 0 && z > 0)) continue;
            const int h = 3 + ((x + 45) * 31 + (z + 45) * 17) % 11;
            for (int y = 0; y < h; ++y)
                for (int k = 0; k < 4; ++k)
                    (void)field.set_voxel({x + k % 2, 3 * y, z + k / 2}, 9);
        }
    GameRenderObject blocks = scene.objects[1];
    blocks.id = 3; blocks.voxels = &field; blocks.transform.position = {};
    scene.objects.push_back(blocks);
    for (int x = -50; x <= 50; ++x)
        for (int z = -50; z <= 50; ++z) (void)scene.ground.set_voxel({x, -1, z}, 3);
    view.camera.position = {4.8F, 2.9F, 5.4F};
    measure("sparse");
    const auto post = bent_post(0.25F);
    GameRenderObject mesh;
    mesh.id = 4; mesh.kind = GameGeometryKind::Polygon; mesh.polygon = &post;
    mesh.transform.position = {0.9F, 0.0F, 0.8F};
    scene.objects.push_back(mesh);
    std::vector<VoxelMaterialDefinition> palette(10);
    palette[9].transmission = 0.95F;
    palette[9].roughness = 0.05F;
    palette[9].baseColor = {0.9F, 0.98F, 1.0F, 1.0F};
    scene.objects[1].materials = palette;
    scene.objects[2].transform.position.x = 0.2F;
    for (int x = -20; x < 20; ++x)
        for (int z = -42; z <= 0; ++z)
            for (int y = 0; y < 40; y += 3) (void)field.set_voxel({x, y, z}, kAirMaterial);
    view.camera.position = {2.0F, 1.5F, 2.8F};
    measure("carved_glass");
    return 0;
}

static void check_visibility_selection() {
    for(double reduced : {1.05,.99,.80}) {
        dve::player::GiSelector budget;
        for(unsigned i=1;i<=34;++i) {
            const bool cheap=budget.select(i,67644,640,360);
            budget.record(cheap ? reduced : 1.);
        }
        require(!budget.probing() && budget.select(35,67644,640,360)==(reduced<.975),"wrong GI selection");
        require(!budget.select(37,67644,640,360) && budget.probing(),"stale GI timings after cut");
    }
    using Selector=dve::player::VisibilitySelector;
    for(unsigned count=2;count<=4;++count) {
        Selector selector;
        for(unsigned i=0;i<7*count;++i) {
            const auto mode=selector.select(640,360,100,count>=3,count==4);
            require(mode==i/7,"unavailable visibility mode or incomplete trial");
            require(selector.sampleIndirect()==(mode>=Selector::HiZ && i%7==1),"unexpected stats readback");
            selector.record(i%7<2 ? 100.0 : 5.0-static_cast<unsigned>(mode),100,25,200,100);
        }
        require(selector.select(640,360,100,count>=3,count==4)==count-1,"missed faster mode");
        require(selector.select(640,360,2,true,true)==Selector::Direct,"tiny pass should draw directly");
    }
    Selector selector;
    for(unsigned i=0;i<28;++i) {
        auto mode=selector.select(640,360,50,true,true);
        selector.record(mode==Selector::Direct ? 1. : mode==Selector::Frustum ? 1.3 : .94,50,1,50,0);
    }
    require(selector.winner()==Selector::Direct,"unjustified GPU culling with zero rejection");
    for(unsigned i=0;i<240;++i) {
        require(selector.select(640,360,50,true,true)==Selector::Direct,"lost incumbent");
        selector.record(1.,0,0,0,0);
    }
    // The selector starts the next trial at the next frame boundary.
    require(selector.select(640,360,50,true,true)==Selector::Direct && selector.probing(),
            "periodic recalibration missing");
    for(unsigned i=0;i<28;++i) {
        const auto mode=selector.select(640,360,50,true,true);
        selector.record(mode==Selector::Frustum ? 1. : mode==Selector::Direct ? 2. : .1,50,25,0,0);
    }
    require(selector.winner()==Selector::Frustum,"unavailable indirect modes must not win");
    for(unsigned i=0;i<48;++i) {
        selector.select(640,360,50,true,true);
        selector.record(1.,50,0,0,0);
    }
    require(selector.probing(),"persistent visibility change did not trigger recalibration");
}

int main() {
    try {
        check_visibility_selection();
        if(const char* dir=std::getenv("DVE_TRANSPORT_BENCH_DIR"); dir && *dir) return benchmark_transport(dir);
        if (const char* dir = std::getenv("DVE_VIRTUAL_BENCH_DIR"); dir && *dir) return benchmark_virtual(dir);
        if (const char* dir = std::getenv("DVE_PATH_BENCH_DIR"); dir && *dir) return benchmark_paths(dir);
        return run();
    } catch (const std::exception& exception) {
        std::cerr << "dve_vulkan_player_renderer_tests: " << exception.what() << '\n';
        return 1;
    }
}
