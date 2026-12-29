#pragma once

// Trees, shrubs, flowers, grasses, crops and ferns: grown, scattered and handed to a renderer.
//
//   PlantSpec  -> grow_plant()       -> PlantAsset (levels of detail, maps, far-away pictures)
//   PlantAsset -> voxelize_plant()   -> CookedVoxelAsset (.dvox: can be placed and destroyed like any voxel object)
//              -> plant_to_polygons()-> CookedPolygonAsset (.dmesh)
//   .veg text  -> load_vegetation()  -> VegetationField (ground, plants, where each one stands)
//
// Species come from two generators, by name:
//   "Silver Birch"   treegen-native (MIT): 1,837 trees, shrubs, flowers, ferns, crops, grasses...
//   "weeds:poppy"    WeedsJS (MIT), packed by tools/vegetation/bake_weedsjs.mjs: 180 plants
//   "turf:meadow"    a round piece of treegen turf: meadow, lawn, pasture, tussock, prairie, sedge, woodland, alpine
// Placement uses the core of terrain3d_scatter (MIT). See docs/VEGETATION.md for the .veg format and all dials.

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "dve/asset_cooker.hpp"
#include "dve/polygon_asset.hpp"
#include "dve/render_environment.hpp"
#include "dve/types.hpp"

namespace dve::geo { struct SpecimenScene; }
namespace dve::vegetation {

// Game: cards for leaves, 512-texel maps, four levels of detail. Film: leaf models near the eye, 2048-texel maps, and
// full detail much farther away; for stills, not for playing.
enum class PlantQuality : std::uint8_t { Game, Film };

struct PlantSpec {
    std::string species{"Silver Birch"};
    std::uint32_t seed{1};
    float heightMeters{};  // 0: what is natural for the species
    PlantQuality quality{PlantQuality::Game};
    // Leaf dials for every generator: wax=0..1, translucence=0..2, roughness=0..1 (not set: natural for the kind).
    // Autumn: autumn=0..1 (its own season), autumn_spread, yellow, orange, red, purple, brown, wear, curl, shed.
    // Any further treegen setting by its own name: habit=old, spread=1.2, leaf=#4e752d, density=0.8 ...
    // leaf:, sprig:, litter: and aroid: plants (leaf_plant.cpp) also take veins, vein_net, relief, mottle, hairs,
    // hair_length, leaf_size, leaves, and gall=finger|bead|cup|moss|horned|spiny|pouch|cone with gall_density,
    // gall_spacing, gall_clusters, gall_share, gall_size, gall_spikes, gall_hairs, gall_bend, gall_both.
    std::map<std::string, std::string> settings;
};

// 32 bytes, read by the vertex shader from a storage buffer.
struct PlantVertex {
    float x{}, y{}, z{};
    std::uint32_t normal{};    // octahedral, two signed 16-bit numbers
    float u{}, v{};            // v grows downwards, as in the maps
    std::uint32_t color{};     // sqrt(linear / 2) red, green, blue; share of light let through
    std::uint32_t shade{};     // sky seen through the crown; flutter; sway; phase
};
static_assert(sizeof(PlantVertex) == 32U);

enum class PlantMapFormat : std::uint8_t { Rgba8Srgb, Rgba8, Bc3Srgb, Bc3, Bc5 };
struct PlantMap {
    PlantMapFormat format{PlantMapFormat::Rgba8};
    std::uint32_t width{}, height{}, levels{};
    std::vector<std::uint8_t> texels;  // all levels, widest first
    [[nodiscard]] bool empty() const noexcept { return texels.empty(); }
};
// Plain texels of a material, for what is made on the processor: voxels and far pictures.
struct PlantTexel { Float3 color{1.0F, 1.0F, 1.0F}; float alpha{1.0F}; Float3 scatter{}; float light{}; };
struct PlantTexels {
    std::uint32_t width{}, height{};
    std::vector<std::uint8_t> color, scatter;  // rgba8, sRGB; empty: none
    [[nodiscard]] PlantTexel at(float u, float v) const noexcept;
};
struct PlantMaterial {
    bool leaf{};              // cut out by alpha, lit from both sides
    float roughness{0.8F};    // used without a mask
    // Leaves: the waxy skin. 0 is dull and wets like cloth; 1 shines, and water stands on it in beads and rolls off.
    float wax{0.35F};
    float translucence{1.0F}; // of the light that shines through, how much is kept
    float fuzz{};             // tiny hairs that catch the light at the rim
    float thin{};             // petals and blades without a map of the light that crosses them: how much brighter and purer it comes out than what they send back; the mask's third channel says where they are thick
    bool ages{true};          // leaves turn and dry with the season; stalks and galls do not
    // Bark, stone and other solids
    float relief{};           // metres between the lowest and the highest point of the map; the mask's fourth channel is the height. 0: no shadows from the map
    bool metal{};             // solids: the mask's third channel says how much of each place is bare metal
    bool gathered{};          // the light that the points carry was gathered from all around, as in a cave: it falls on every side alike
    float soak{};             // light that enters and comes out beside: marble, jade, wax
    bool skin{};              // fruit: what soaks in is taken from what is thrown back, red goes furthest, and the shine is that of thin wax
    float depth{};            // skins with a map of the light that crosses them (cut fruit): metres to the other side
    PlantMap baseColor;       // alpha: coverage
    PlantMap normal;
    PlantMap mask;            // roughness, occlusion, distance from the outline (1: a quarter of the leaf), height
    PlantTexels plain;
    PlantMap scatter;         // colour of the light that shines through, and how much
};
struct PlantDraw { std::uint32_t firstIndex{}, indexCount{}, material{}; };
struct PlantLevel {
    std::vector<PlantVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<PlantDraw> draws;
    float minimumPixels{};    // used while the plant is at least this tall on screen
};
// Pictures of the whole plant from around it, for far away.
struct PlantPicture {
    std::uint32_t views{};
    float halfWidth{}, bottom{}, top{};  // metres that one picture covers
    PlantMap color;    // alpha: coverage
    PlantMap normal;   // of the plant, not of the picture; alpha: sky seen
    PlantMap scatter;
};
// Autumn. The season runs from 0 (all green) over about 0.45 (full colour) to 1 (dry and brown).
struct PlantAutumn {
    float season{-1.0F};      // its own; -1: the field's. 0 for evergreens
    float spread{0.6F};       // how far leaves differ in age
    float yellow{1.0F}, orange{0.5F}, red{}, purple{}, brown{1.0F};   // the mixer: shares of the colours
    float wear{0.7F}, curl{0.6F}, shed{};
    float tiles{1.0F};        // leaves along a side of the map; -1: ice, whose vertices use the bytes of the wind for other things
    bool sized{};             // vertices carry the size of their leaf (shade, second byte)
    bool still{};             // lies on the ground: no wind
};
// What a solid is made of below its surface, for voxels: minerals of a rock, inner bark and wood of a trunk.
struct PlantInside { Float3 color{0.35F, 0.22F, 0.12F}; bool stone{}, metal{}; bool air{}, ice{}; };
// Clear crystals that grow on a rock face, in its own metres: point p of the scene lies at p * unit. The player draws
// them with its crystal pass, beside the plant that carries them.
struct PlantCrystals {
    std::shared_ptr<const geo::SpecimenScene> scene; float unit{0.1F};
    std::function<bool(Float3)> keep; // for water: where in its body a voxel of it belongs, in the metres of the plant
    std::shared_ptr<const geo::SpecimenScene> whole; // the same crystals first, then the rock and the crystals that light does not pass; null: there are none
    bool casts{};  // it throws a shadow, with the light that comes through it; else all light passes, as through water
    float fine{}; // cut stones: their largest voxel, metres; larger ones would lose the facets
    float share{}; // stones grown into a plant: how wide their cubes are against those of the plant; 0: a fifth, up to 12 mm
    std::vector<std::shared_ptr<const PlantCrystals>> more; // other stones of the same thing, each set drawn by the shader of its kind
};
// How a point of a place with gathered light is lit
struct PlantLit { float all{}, sky{}; bool ice{}; Float3 glow{}; std::uint32_t code{}; }; // ice: the light that comes through it, and the whole `shade` of its vertex
// Water that drips from the tips in a cave, rain or not. Metres of the plant.
struct PlantDrip {
    Float3 tip; float land{};        // where a drop hangs, and the height it falls to
    float size{1}, period{4};        // of drops 5 mm wide; seconds from one drop to the next
    float light{1}, splash{1};       // how much of the light around reaches it; droplets that fly up, 0 none
    bool pool{}, hidden{};           // it lands in water; it comes from above, out of sight
};
[[nodiscard]] float drip_seconds(float fall) noexcept; // that a drop takes for so many metres
} // namespace dve::vegetation
namespace dve::lapidary { struct GemOnBench; }
namespace dve::vegetation {
struct PlantAsset {
    std::string species;
    std::vector<PlantMaterial> materials;
    std::vector<PlantLevel> levels;      // finest first
    PlantPicture picture;
    PlantAutumn autumn;
    std::vector<Float3> tips;            // lowest points of leaves, where drops fall from
    float damp{};                        // 0..1, how wet the stone of a cave is where nothing drips
    std::vector<PlantDrip> drips;        // of a cave; where there are any, the last byte of `shade` says how wet a solid point is
    std::function<PlantInside(Float3)> inside;  // empty: plain wood
    std::function<PlantLit(Float3, Float3)> light; // for materials with `gathered`: how much light a point facing that way gets, and whether it sees the sky
    bool stone{};                        // its surface is stone, not wood
    float sunk{};                        // metres by which it must stand higher, so that the ground does not hide its water
    float square{};                      // metres along a side, for ground whose edges fit together; 0: no such thing
    bool drawn{};                        // points whose phase is 255 are thin lines drawn on a surface: voxels leave out those narrower than half a cube
    float crevices{};                    // 0..1: voxels in narrow places are painted darker, so that small round things show
    std::shared_ptr<const PlantCrystals> crystals; // null: none
    std::shared_ptr<const lapidary::GemOnBench> gem; // a single gem that can be worked on (dve/lapidary.hpp)
    Float3 minimum{}, maximum{};
    float heightMeters{};
    [[nodiscard]] std::size_t triangles(std::size_t level) const noexcept {
        return level < levels.size() ? levels[level].indices.size() / 3U : 0U;
    }
};

struct SpeciesInfo { std::string name, kind; };
[[nodiscard]] std::vector<SpeciesInfo> plant_species();

// Where weedsjs.dveplants lies; empty: next to the program or in assets/vegetation.
void set_plant_pack(const std::filesystem::path& path);

// Ready-made settings with a name, from the .presets files in assets/vegetation/presets (docs/PRESETS.md).
// `preset:NAME` works wherever a species does: grow_plant(), `plant` and `place` lines, dve_grow_plant.
struct PlantPreset {
    std::string name, group, about;     // group: the file it stands in, such as crystals or caves
    std::vector<std::string> tags;
    PlantSpec spec;                     // what it makes; settings that are given beside its name win over these
    float voxelMeters{};                // a voxel size that suits it; 0: none written
    std::string scene;                  // lines of a .veg file that show it well: light, ground, view
};
[[nodiscard]] std::vector<PlantPreset> plant_presets(std::string* problem = nullptr);
// Best match first; every word should match its name, tags, group or description. No words: all.
[[nodiscard]] std::vector<PlantPreset> find_presets(std::string_view words);
[[nodiscard]] std::optional<PlantPreset> plant_preset(std::string_view name, std::string* error = nullptr); // with or without "preset:"
[[nodiscard]] std::string preset_line(const PlantPreset& preset);   // `species key=value ...`, for a `place` line
[[nodiscard]] std::string preset_scene(const PlantPreset& preset, float voxelMeters = 0.0F, bool film = false, const PlantSpec* overrides = nullptr); // a whole .veg file with a camera that fits; overrides (seed, height, settings) win over the preset, as beside its name
void add_preset_folder(const std::filesystem::path& folder);        // one's own .presets files, beside those of the engine
void add_picture_folder(const std::filesystem::path& folder);       // where glass:picture-disc looks for picture=FILE and lens=FILE

[[nodiscard]] bool grow_plant(const PlantSpec& spec, PlantAsset& out, std::string* error = nullptr);

// ---- Grown plants on disk ----
// Growing a tree takes seconds to a minute; reading a grown one takes milliseconds. Once a store is set, landscapes look there first
// and keep what they grow. A file's name holds the recipe and the generators it was made by, so an old one is never used.
// No more than so many triangles in the finest level, and a third of the one before in each further one. 0: as it is
void limit_plant(PlantAsset& plant, std::size_t most);
struct PlantStore {
    std::function<std::optional<std::vector<std::byte>>(const std::string& name)> read; // for example from the game's content
    std::filesystem::path folder;                                                      // looked into second; new ones go here. Empty: none are kept
};
void set_plant_store(PlantStore store);
[[nodiscard]] std::string plant_store_name(const PlantSpec& spec, std::size_t mostTriangles = 0U);
[[nodiscard]] std::vector<std::byte> write_plant(const PlantAsset& plant); // empty: it has crystals or gathered light, which cannot be kept
[[nodiscard]] bool read_plant(std::span<const std::byte> bytes, PlantAsset& out);
// grow_plant through the store. What `PlantAsset::inside` says of its wood is missing from a plant that was read.
[[nodiscard]] bool grow_or_fetch_plant(const PlantSpec& spec, PlantAsset& out, std::string* error = nullptr, std::size_t mostTriangles = 0U);

[[nodiscard]] std::optional<CookedVoxelAsset> voxelize_plant(const PlantAsset& plant, float voxelSizeMeters,
                                                             std::uint64_t objectId, std::string* error = nullptr);
// The same plant built of cubes: levels of detail, crown shade, far pictures and leaf dials as before.
[[nodiscard]] bool plant_of_voxels(const PlantAsset& plant, const CookedVoxelAsset& voxels, PlantAsset& out, std::string* error = nullptr);
[[nodiscard]] CookedPolygonAsset plant_to_polygons(const PlantAsset& plant, std::size_t level, std::uint64_t objectId);

[[nodiscard]] std::shared_ptr<const CookedPolygonAsset> crystals_to_polygons(const PlantCrystals& crystals, std::uint64_t objectId);
// The same clear crystals at another size: geometry and optical placement scaled together, so a copy
// of a rock and its crystals stay together. A scale of 1 returns the asset itself.
[[nodiscard]] std::shared_ptr<const CookedPolygonAsset> scaled_crystal_polygons(
    const std::shared_ptr<const CookedPolygonAsset>& asset, float scale);
// mostFaces: 0 keeps the cubes large enough that few fill the memory; above it only the outer faces of the cubes are counted, which allows far smaller ones
[[nodiscard]] std::shared_ptr<const CookedVoxelAsset> crystals_to_voxels(const PlantCrystals& crystals, float voxelSizeMeters, std::uint64_t objectId, std::uint64_t mostFaces = 0U);

// ---- Fields ----------------------------------------------------------------------------------------------------

struct PlantInstance {      // 48 bytes, read by the vertex shader
    float x{}, y{}, z{}, scale{1.0F};
    float qx{}, qy{}, qz{}, qw{1.0F};
    float red{1.0F}, green{1.0F}, blue{1.0F}, phase{};
};
static_assert(sizeof(PlantInstance) == 48U);

// What a thing gives back under ultraviolet. docs/VEGETATION.md, "Black light".
struct PlantGlow {
    Float3 color{}, shortColor{}, seam{}, spot{};  // by longwave, by shortwave, and two more minerals in patches
    float strength{1.0F}, patchMeters{}, share{0.35F}, afterSeconds{};
    Float3 crystal{}, crystalShort{}; float crystalAfter{-1.0F}; // its see-through crystals; after below 0: as their material says
    bool paleOnly{};                               // only what is pale glows: dripstone, not the rock behind it
};
struct PlantGroup {         // every copy of one plant, sorted into square cells
    std::shared_ptr<const PlantAsset> plant;
    std::shared_ptr<const CookedVoxelAsset> voxels;  // when the field asks for voxels
    // Clear crystals of the plant, as polygons or, when the field asks for voxels, as voxels. Every copy carries them.
    std::shared_ptr<const CookedPolygonAsset> crystalPolygons;
    std::shared_ptr<const CookedVoxelAsset> crystalVoxels;
    float mineralVoxel{}; // gem_voxels as asked for; the cubes of crystalVoxels are larger where that would fill the memory
    std::vector<PlantInstance> instances;
    struct Cell { std::uint32_t first{}, count{}; Float3 minimum{}, maximum{}; };
    std::vector<Cell> cells;
    float drawDistance{1.0e9F};
    bool castsShadow{true};
    std::string layer;
    PlantGlow glow;
    float heatCelsius{}, emissivity{}, infrared{-1.0F}; // for other eyes: warmer than the air by; 0 by kind; below 0 by its look
};

struct VegetationWind { float speed{2.0F}, gust{0.5F}, directionRadians{0.6F}; };

// The light that a field is meant to be seen in; players may use the scene's own instead.
struct VegetationLight {
    std::optional<float> azimuthDegrees; // of the sun, clockwise from north (-z); none: the scene's sun
    float heightDegrees{45.0F};
    float sun{1.0F};                     // times the scene's sun
    float exposure{1.0F};                // times the scene's exposure
    bool physicalSky{};
    bool cave{};                         // one warm lamp in the dark: for looking at caves
    float haze{};                        // the air is water: share of the light lost in a metre, 0 none
    Float3 hazeColor{0.028F, 0.115F, 0.190F}; // linear; what is left of light that came a long way
    float fog{}, fogFalloff{0.05F}, fogBase{}, fogForward{0.6F}; // air that shows the sun's rays: density a metre, how fast it thins above its base height, share thrown forward
    float mist{}; Float3 mistColor{0.55F, 0.62F, 0.70F}; // plain distance fog: density a metre, linear colour
    RenderEnvironment::BlackLight uv; float dark{}, roomLamps{1.0F}; RenderEnvironment::Vision vision; RenderEnvironment::Lamp lamp; RenderEnvironment::LightKind kind{}; float level{1.0F}, whiteKelvin{}, fill{1.0F}, nightBlue{0.8F}, stars{1.0F}; // a black light, the share of all other light that is gone, and who looks
    std::array<RenderEnvironment::MoreLamp, 3> moreLamps{};
    RenderEnvironment::ShadowFilter shadowFilter{RenderEnvironment::ShadowFilter::Pcss}; std::uint32_t shadowTaps{}; float contactMeters{0.12F}, sunSize{0.7F}, shadowMeters{0.0F}; // edges of shadows; 0 taps: by the quality; degrees; how far the maps of the sun reach, 0: by the scene
    bool shadowMaps{true}, virtualShadows{}; bool stencilShadows{}, rayShadows{}; float gemLight{1.0F}, gemTexels{}, shadowRays{4.0F}, bakedCell{}, bakedCorners{1.0F}; float virtualDetail{1.0F}, fieldMeters{}, fieldCell{0.1F}, blobs{}, planar{}, planarHeight{}, probeMeters{}, probeBounces{3.0F}; // other ways to shadow, as in RenderEnvironment
    WeatherSettings weather; float cloudSteps{}; // clouds and rain, dve/weather_settings.hpp
    bool jewel{};                        // with studio: many small lamps in a dim room, for cut stones
    bool lightBox{};                     // with studio: a bright white panel behind everything (towards -z)
    bool studio{};                       // soft white light from above, dark below: for looking at one piece
};
// A place to look from, for stills that can be repeated.
struct VegetationViewpoint { std::string name; Float3 position{}, target{}; float verticalFieldOfViewRadians{0.7F}; VegetationLight light; };

struct VegetationField {
    std::vector<VegetationViewpoint> viewpoints;
    std::vector<PlantGroup> groups;
    std::shared_ptr<const CookedPolygonAsset> ground;  // null: the scene has its own
    std::shared_ptr<const CookedPolygonAsset> water;   // the surface of its rivers, in the world; null without
    VegetationWind wind;
    VegetationLight light;
    PlantQuality quality{PlantQuality::Game};
    float detail{1.0F};      // above 1: finer levels are kept farther away
    float leafLight{1.0F};   // strength of light through leaves
    float wetness{};         // 0 dry .. 1 soaked: beads on waxy leaves, a dark film on dull ones
    float rain{};            // 0 none .. 1 heavy: water runs down the leaves and drips from their tips
    float season{};           // 0 summer .. 0.45 full colour .. 1 bare and brown; may change while running
    std::uint64_t revision{1};
    [[nodiscard]] std::size_t instance_count() const noexcept {
        std::size_t n = 0; for (const auto& g : groups) n += g.instances.size(); return n;
    }
    // Height of the generated ground.
    std::uint32_t gridSize{};
    float gridSpacing{1.0F};
    Float3 origin{};
    std::vector<float> heights;
    [[nodiscard]] float height_at(float worldX, float worldZ) const noexcept;
};

// `quality` overrides what the file asks for.
[[nodiscard]] std::unique_ptr<VegetationField> load_vegetation(std::string_view text,
                                                               std::optional<PlantQuality> quality = std::nullopt,
                                                               std::string* error = nullptr);

} // namespace dve::vegetation
