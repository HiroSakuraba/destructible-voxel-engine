#pragma once
#include "dve/material_preset_origin.hpp"
#include "dve/material_layer_rules.hpp"
#include "dve/material_surface_detail.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "dve/crystal_optics.hpp"
#include "dve/types.hpp"
#include "dve/voxel_object.hpp"
#include "dve/surface_wear.hpp"

namespace dve {

struct Float4 {
    float x{};
    float y{};
    float z{};
    float w{1.0F};
};

struct VoxelMaterialLayer {
    MaterialId sourceMaterial{kAirMaterial};
    float weight{0.0F};
    MaterialLayerBlendMode blendMode{MaterialLayerBlendMode::Lerp};
    bool enabled{true};
    // Where the layer covers the surface (slope, height, occlusion, edges, base height, noise;
    // dve/material_layer_rules.hpp). Disabled (the default): the uniform weight. CPU reference
    // renderers only; GPU material tables resolve the uniform weight.
    MaterialLayerRules rules{};
};

inline constexpr std::size_t kMaximumVoxelMaterialLayers = 4;

// Column-major 4x4 matrix, matching glTF's matrix representation.
struct Matrix4 {
    std::array<float, 16> values{};

    [[nodiscard]] static Matrix4 identity() noexcept;
};

[[nodiscard]] Matrix4 multiply(const Matrix4& a, const Matrix4& b) noexcept;
[[nodiscard]] Float3 transform_point(const Matrix4& matrix, Float3 point) noexcept;
[[nodiscard]] Float3 transform_vector(const Matrix4& matrix, Float3 vector) noexcept;

struct ImportedVertex {
    Float3 position{};
    Float3 normal{};
    Float2 texcoord{};
    Float4 color{1.0F, 1.0F, 1.0F, 1.0F};
    Float2 texcoord1{};
};

struct ImportedTriangle {
    std::array<std::uint32_t, 3> indices{};
    std::uint32_t materialIndex{};
    std::uint32_t sourcePrimitive{};
};

enum class ImportedAlphaMode : std::uint8_t {
    Opaque,
    Mask,
    Blend,
};

enum class ImportedWrapMode : std::uint16_t {
    ClampToEdge = 33071,
    MirroredRepeat = 33648,
    Repeat = 10497,
};

enum class ImportedTextureFilter : std::uint16_t {
    Nearest = 9728,
    Linear = 9729,
};

struct ImportedImage {
    std::string name;
    std::string mimeType;
    std::uint32_t width{};
    std::uint32_t height{};
    // Canonical top-left-origin RGBA8 pixels used directly by glTF UV sampling.
    std::vector<std::uint8_t> rgba8;
};

struct ImportedSampler {
    ImportedWrapMode wrapS{ImportedWrapMode::Repeat};
    ImportedWrapMode wrapT{ImportedWrapMode::Repeat};
    ImportedTextureFilter minFilter{ImportedTextureFilter::Linear};
    ImportedTextureFilter magFilter{ImportedTextureFilter::Linear};
};

struct ImportedTexture {
    std::string name;
    std::uint32_t imageIndex{};
    std::optional<std::uint32_t> samplerIndex;
};

struct ImportedMaterial {
    std::string name;
    Float4 baseColorFactor{1.0F, 1.0F, 1.0F, 1.0F};
    Float3 emissiveFactor{};
    float metallicFactor{1.0F};
    float roughnessFactor{1.0F};
    ImportedAlphaMode alphaMode{ImportedAlphaMode::Opaque};
    float alphaCutoff{0.5F};
    bool doubleSided{};
    std::optional<std::uint32_t> baseColorTexture;
    std::uint32_t baseColorTexcoord{};
    std::optional<std::uint32_t> metallicRoughnessTexture;
    std::uint32_t metallicRoughnessTexcoord{};
    std::optional<std::uint32_t> normalTexture;
    std::uint32_t normalTexcoord{};
    float normalScale{1.0F};
    std::optional<std::uint32_t> emissiveTexture;
    std::uint32_t emissiveTexcoord{};
    // glTF normally carries opacity in base-color alpha. This optional channel is retained for
    // imported formats and DVE-authored materials that provide a dedicated mask.
    std::optional<std::uint32_t> opacityTexture;
    std::uint32_t opacityTexcoord{};
    // KHR_materials_transmission / _ior / _volume (attenuationDistance: 0 = infinite = clear).
    float transmissionFactor{0.0F};
    float ior{1.5F};
    Float3 attenuationColor{1.0F, 1.0F, 1.0F};
    float attenuationDistance{0.0F};
    std::optional<std::uint32_t> occlusionTexture;
    std::uint32_t occlusionTexcoord{};
    float occlusionStrength{1.0F};
};

// Up to four joints of the mesh's skin (indices into ImportedSkin::joints) and their weights.
struct ImportedVertexSkin {
    std::array<std::uint16_t, 4> joints{};
    std::array<float, 4> weights{};
};

struct ImportedMesh {
    std::string name;
    std::vector<ImportedVertex> vertices;
    std::vector<ImportedTriangle> triangles;
    std::vector<ImportedVertexSkin> skin;   // one per vertex, or empty (ModelImportOptions::importSkinning)
};

struct ImportedNode {
    std::string name;
    Matrix4 localTransform{Matrix4::identity()};
    Matrix4 worldTransform{Matrix4::identity()};
    std::optional<std::uint32_t> parent;
    std::vector<std::uint32_t> children;
    std::optional<std::uint32_t> mesh;
    // Canonical JSON for the node's extras value. Empty when extras are absent.
    std::string extrasJson;
    std::optional<std::uint32_t> skin;      // with ModelImportOptions::importSkinning
};

struct ImportedSkin {
    std::string name;
    std::vector<std::uint32_t> joints;      // node indices
    std::vector<Matrix4> inverseBinds;      // one per joint
};

enum class ImportedAnimationPath : std::uint8_t { Translation, Rotation, Scale };

// Keys are linear: stepped and cubic glTF samplers are converted while importing.
struct ImportedAnimationChannel {
    std::uint32_t node{};
    ImportedAnimationPath path{ImportedAnimationPath::Translation};
    std::vector<float> times;
    std::vector<Float4> values;             // xyz, or a quaternion
};

struct ImportedAnimation {
    std::string name;
    std::vector<ImportedAnimationChannel> channels;
};

struct ImportedScene {
    std::string name;
    std::vector<ImportedImage> images;
    std::vector<ImportedSampler> samplers;
    std::vector<ImportedTexture> textures;
    std::vector<ImportedMaterial> materials;
    std::vector<ImportedMesh> meshes;
    std::vector<ImportedNode> nodes;
    std::vector<std::uint32_t> roots;
    std::vector<ImportedSkin> skins;            // with ModelImportOptions::importSkinning
    std::vector<ImportedAnimation> animations;  // likewise
};

enum class VoxelizationMode : std::uint8_t {
    Solid,
    Shell,
    SurfaceOnly,
};

// A tangent-space normal map for voxel materials (dve/voxel_normal_map.hpp). Immutable once made
// with make_voxel_normal_map and shared between material copies. Texels are RGBA8, top row first;
// xyz = 2 x rgb - 1 with +y up (the OpenGL / glTF convention). contentHash covers the size and
// texels, so material hashes do not rehash the image.
// One reduced level of a voxel image (half the size of the level above, at least 1 x 1).
struct VoxelImageLevel {
    std::uint32_t width{};
    std::uint32_t height{};
    std::vector<std::uint8_t> rgba8;
};

// Voxel material images (normal maps and the texture sets of dve/voxel_textures.hpp) share this
// type. role: 0 normal (tangent-space vectors), 1 sRGB colour, 2 raw data; mips holds levels 1..n
// (filled by make_voxel_image; normal maps made by make_voxel_normal_map keep level 0 only).
struct VoxelNormalMap {
    std::string name;
    std::uint32_t width{};
    std::uint32_t height{};
    std::vector<std::uint8_t> rgba8;
    std::uint64_t contentHash{};
    std::uint8_t role{};
    std::vector<VoxelImageLevel> mips;
};

struct VoxelMaterialDefinition {
    MaterialPresetOrigin preset;
    MaterialSurfaceDetail surfaceDetail;
    std::string name;
    // Linear RGBA. Base-color image texels are decoded from sRGB before multiplication.
    Float4 baseColor{1.0F, 1.0F, 1.0F, 1.0F};
    Float3 emissive{};
    float metallic{};
    float roughness{1.0F};
    // Dielectric F0 control; 0.5 corresponds to roughly four-percent reflectance.
    float specular{0.5F};
    MaterialShadingModel shadingModel{MaterialShadingModel::StandardPBR};
    MaterialBlendMode blendMode{MaterialBlendMode::Opaque};
    float subsurfaceScatterDistanceMeters{0.0F};
    Float3 subsurfaceColor{1.0F, 1.0F, 1.0F};
    // Clear-coat is a second dielectric lobe layered above the base BRDF.
    float clearCoat{0.0F};
    float clearCoatRoughness{0.1F};
    // Sheen (glTF KHR_materials_sheen): a retroreflective velvet layer over the base BRDF —
    // cloth, fabric, peach fuzz. Black, the default, disables it entirely; formats and hashes
    // include it only when present (material_has_sheen), so sheen-free materials keep their
    // old bytes and hashes.
    Float3 sheenColor{0.0F, 0.0F, 0.0F};
    float sheenRoughness{0.0F};
    // Iridescence (glTF KHR_materials_iridescence): a thin film over the base whose
    // interference colours modulate the specular reflection. The factor 0, the default,
    // disables it; formats and hashes include it only when present
    // (material_has_iridescence), so film-free materials keep their old bytes and hashes.
    // Thickness is the film thickness in nanometres (DVE artistic default: 100).
    float iridescence{0.0F};
    float iridescenceIor{1.3F};
    float iridescenceThicknessNm{100.0F};
    // Two-sided foliage uses a view-facing normal for the front lobe and a back-light
    // transmission term colored independently from the ordinary base color.
    Float3 foliageColor{0.5F, 0.8F, 0.35F};
    float foliageTransmittance{0.5F};
    float foliageWrap{0.35F};
    // Up to four uniform-weight material layers. Runtime/editor code resolves these into an
    // effective material record before upload; the stack remains here for persistence and
    // live weight editing.
    std::vector<VoxelMaterialLayer> layers;
    // Light passing through the material: glass, water, gems (glTF KHR_materials_transmission,
    // KHR_materials_ior and KHR_materials_volume). transmission 0, the default, keeps every older
    // behaviour; above 0 the surface refracts (Snell, Fresnel from indexOfRefraction) and bends
    // sunlight into caustics. Light inside is tinted toward attenuationColor, reached after
    // attenuationDistanceMeters of travel (Beer-Lambert); 0 there means clear.
    float transmission{0.0F};               // 0..1
    float indexOfRefraction{1.5F};          // 1..3 (water 1.33, glass 1.5, diamond 2.42)
    Float3 attenuationColor{1.0F, 1.0F, 1.0F};
    float attenuationDistanceMeters{0.0F};  // 0 = no absorption
    float densityKilogramsPerCubicMeter{1000.0F};
    float structuralStrength{1.0F};
    float fractureResistance{1.0F};
    float flammability{};
    float thermalConductivity{};
    bool transparent{};
    bool structural{true};
    // Optional surface detail: a tangent-space normal map projected triplanar in object space
    // (no UVs on voxels). One repeat spans normalMapTileMeters; strength scales the tilt (0 = flat,
    // 1 = as authored, up to 4); sharpness is the triplanar blend exponent (1 soft .. 64 hard).
    // Written by formats and hashed only when a map is present, so older bytes are unchanged.
    std::shared_ptr<const VoxelNormalMap> normalMap;
    float normalMapTileMeters{1.0F};
    float normalMapStrength{1.0F};
    float normalMapSharpness{4.0F};
    // Texture set (dve/voxel_textures.hpp): base colour (sRGB, x baseColor), ORM (R occlusion, G
    // roughness, B metallic: multipliers, as in glTF), height (R: 0 deepest .. 1 highest; parallax and
    // displacement) and emission (sRGB, x emissive). Projected triplanar in object space; one repeat
    // spans textureTileMeters, textureSharpness is the blend exponent. Written and hashed only when a
    // map is present.
    std::shared_ptr<const VoxelNormalMap> baseColorMap;
    std::shared_ptr<const VoxelNormalMap> ormMap;
    std::shared_ptr<const VoxelNormalMap> heightMap;
    std::shared_ptr<const VoxelNormalMap> emissiveMap;
    float textureTileMeters{1.0F};
    float textureSharpness{4.0F};
    // Anti-tiling for the texture set (not the normal map): each tile of every projection is
    // offset at random (the same offset for all maps, so colour and height stay aligned), and
    // neighbouring tiles blend across a band this wide, in tiles: 0 (off) .. 0.5.
    float textureAntiTiling{0.0F};
    // Displacement by the height map (dve/voxel_displacement.hpp): how deep h = 0 lies below the
    // original face (0 = none; capped at half a voxel when drawn). Traced (0) reshapes the voxel in
    // the tracer (outlines, shadows, AO, depth); Parallax (1) shifts only the shading.
    float displacementDepthMeters{0.0F};
    std::uint8_t displacementMode{0};
    // Scratches, flakes, wax, chips and the rest of what use and paint do (dve/surface_wear.hpp).
    // Written and hashed only when there is something to see.
    SurfaceWear wear;
    // Rough dielectric interface. Zero preserves isotropic glass. Rotation is measured
    // in the normal-derived surface frame, with 180 degrees equivalent to zero.
    float transmissionAnisotropy{};         // 0..1
    float transmissionRotationDegrees{};   // 0..180
};

[[nodiscard]] inline bool material_has_transmission_anisotropy(const VoxelMaterialDefinition& m) noexcept {
    return m.transmissionAnisotropy != 0 || m.transmissionRotationDegrees != 0;
}

// True when any optical field differs from its default (formats write the optics block, hashes
// include it, only then, so materials without optics keep their old bytes and hashes).
[[nodiscard]] inline bool material_has_optics(const VoxelMaterialDefinition& m) noexcept {
    return material_has_transmission_anisotropy(m) || m.transmission != 0.0F || m.indexOfRefraction != 1.5F || m.attenuationColor.x != 1.0F ||
           m.attenuationColor.y != 1.0F || m.attenuationColor.z != 1.0F || m.attenuationDistanceMeters != 0.0F;
}
// Sheen is present (any non-black sheen colour). Written and hashed only then.
[[nodiscard]] inline bool material_has_sheen(const VoxelMaterialDefinition& m) noexcept {
    return m.sheenColor.x != 0.0F || m.sheenColor.y != 0.0F || m.sheenColor.z != 0.0F;
}
// Sheen fields in range: colour components 0..1, roughness 0..1, all finite (NaN fails the range test).
[[nodiscard]] inline bool material_sheen_valid(const VoxelMaterialDefinition& m) noexcept {
    const auto in = [](float v, float lo, float hi) { return v >= lo && v <= hi; };
    return in(m.sheenColor.x, 0.0F, 1.0F) && in(m.sheenColor.y, 0.0F, 1.0F) && in(m.sheenColor.z, 0.0F, 1.0F) &&
           in(m.sheenRoughness, 0.0F, 1.0F);
}
// Iridescence is present (a non-zero factor). Written and hashed only then.
[[nodiscard]] inline bool material_has_iridescence(const VoxelMaterialDefinition& m) noexcept {
    return m.iridescence != 0.0F;
}
// Iridescence fields in range: factor 0..1, film IOR 1..3, thickness 0..100000 nm, all finite.
[[nodiscard]] inline bool material_iridescence_valid(const VoxelMaterialDefinition& m) noexcept {
    const auto in = [](float v, float lo, float hi) { return v >= lo && v <= hi; };
    return in(m.iridescence, 0.0F, 1.0F) && in(m.iridescenceIor, 1.0F, 3.0F) &&
           in(m.iridescenceThicknessNm, 0.0F, 100000.0F);
}
// A normal map is attached.
[[nodiscard]] inline bool material_has_normal_map(const VoxelMaterialDefinition& m) noexcept {
    return m.normalMap != nullptr;
}
inline constexpr std::uint32_t kMaximumVoxelNormalMapDimension = 4096U;
// No map, or a well-formed one with parameters in range.
[[nodiscard]] inline bool material_normal_map_valid(const VoxelMaterialDefinition& m) noexcept {
    if (!m.normalMap) return true;
    const VoxelNormalMap& map = *m.normalMap;
    const auto in = [](float v, float lo, float hi) { return v >= lo && v <= hi; };   // false for NaN
    return map.width >= 1U && map.height >= 1U && map.width <= kMaximumVoxelNormalMapDimension &&
           map.height <= kMaximumVoxelNormalMapDimension &&
           map.rgba8.size() == static_cast<std::size_t>(map.width) * map.height * 4U && in(m.normalMapTileMeters, 1.0e-4F, 1.0e4F) &&
           in(m.normalMapStrength, 0.0F, 4.0F) && in(m.normalMapSharpness, 1.0F, 64.0F);
}
// Any texture-set map is attached.
[[nodiscard]] inline bool material_has_textures(const VoxelMaterialDefinition& m) noexcept {
    return m.baseColorMap || m.ormMap || m.heightMap || m.emissiveMap;
}
// No texture set, or well-formed maps with parameters in range.
[[nodiscard]] inline bool material_textures_valid(const VoxelMaterialDefinition& m) noexcept {
    const auto in = [](float v, float lo, float hi) { return v >= lo && v <= hi; };   // false for NaN
    const auto ok = [](const std::shared_ptr<const VoxelNormalMap>& map) {
        return !map || (map->width >= 1U && map->height >= 1U && map->width <= kMaximumVoxelNormalMapDimension &&
                        map->height <= kMaximumVoxelNormalMapDimension &&
                        map->rgba8.size() == static_cast<std::size_t>(map->width) * map->height * 4U);
    };
    if (!material_has_textures(m)) return true;
    return ok(m.baseColorMap) && ok(m.ormMap) && ok(m.heightMap) && ok(m.emissiveMap) && in(m.textureTileMeters, 1.0e-4F, 1.0e4F) &&
           in(m.textureSharpness, 1.0F, 64.0F);
}
// Rule-driven layers and anti-tiling (written and hashed only when used).
[[nodiscard]] inline bool material_has_rules(const VoxelMaterialDefinition& m) noexcept {
    if (m.textureAntiTiling != 0.0F) return true;
    for (const VoxelMaterialLayer& layer : m.layers)
        if (layer.rules.enabled) return true;
    return false;
}
// Content hash of the rules and anti-tiling (0 when material_has_rules is false).
[[nodiscard]] std::uint64_t material_rules_hash(const VoxelMaterialDefinition& m) noexcept;
[[nodiscard]] inline bool material_rules_valid(const VoxelMaterialDefinition& m) noexcept {
    if (!(m.textureAntiTiling >= 0.0F && m.textureAntiTiling <= 0.5F)) return false;
    for (const VoxelMaterialLayer& layer : m.layers)
        if (!material_layer_rules_valid(layer.rules)) return false;
    return true;
}
// Displacement fields in range: depth 0..10 m, mode 0 (traced) or 1 (parallax). They are written
// and hashed only when the depth is non-zero.
[[nodiscard]] inline bool material_displacement_settings_valid(const VoxelMaterialDefinition& m) noexcept {
    return m.displacementDepthMeters >= 0.0F && m.displacementDepthMeters <= 10.0F && m.displacementMode <= 1U;
}
[[nodiscard]] inline bool material_has_displacement_settings(const VoxelMaterialDefinition& m) noexcept {
    return m.displacementDepthMeters != 0.0F || m.displacementMode != 0U;
}
[[nodiscard]] inline bool material_has_wear(const VoxelMaterialDefinition& m) noexcept { return surface_wear_present(m.wear); }
// Light enters the material (refraction, caustics).
[[nodiscard]] inline bool material_is_refractive(const VoxelMaterialDefinition& m) noexcept {
    return m.transmission > 0.0F;
}
// Optical fields in range: transmission 0..1, IOR 1..3, colour 0..1, distance >= 0, all finite.
[[nodiscard]] inline bool material_optics_valid(const VoxelMaterialDefinition& m) noexcept {
    const auto in = [](float v, float lo, float hi) { return v >= lo && v <= hi; };   // false for NaN
    return in(m.transmissionAnisotropy, 0.F, 1.F) && in(m.transmissionRotationDegrees, 0.F, 180.F) &&
           in(m.transmission, 0.0F, 1.0F) && in(m.indexOfRefraction, 1.0F, 3.0F) && in(m.attenuationColor.x, 0.0F, 1.0F) &&
           in(m.attenuationColor.y, 0.0F, 1.0F) && in(m.attenuationColor.z, 0.0F, 1.0F) &&
           in(m.attenuationDistanceMeters, 0.0F, 3.4e38F);
}

struct ModelImportOptions {
    bool strict{true};
    bool preserveNodeHierarchy{true};
    std::uint32_t maximumMaterials{255};
    std::uint32_t maximumImageDimension{16384};
    std::uint64_t maximumDecodedImageBytes{512ULL * 1024ULL * 1024ULL};
    // glTF skins, vertex weights and animations (dve/rig_cooker.hpp needs them; other cooks do not).
    bool importSkinning{};
};

struct VoxelizeSettings {
    VoxelizationMode mode{VoxelizationMode::Solid};
    float voxelSizeMeters{0.10F};
    std::uint32_t shellThicknessVoxels{1};
    std::uint32_t supersampleFactor{1};
    float downsampleCoverageThreshold{0.125F};
    MaterialId interiorMaterial{kAirMaterial};
    std::uint64_t objectId{1};
    std::uint64_t maximumWorkingVoxels{128ULL * 1024ULL * 1024ULL};
    bool preserveThinSurface{true};
    // Includes air. Valid range is [2, 256]. The cooker deterministically reduces
    // texture-derived color variants to this limit without merging physical source materials.
    std::uint32_t maximumPaletteMaterials{256};
};

struct ImportDiagnostic {
    enum class Severity : std::uint8_t { Info, Warning, Error };
    Severity severity{Severity::Info};
    std::string code;
    std::string message;
};

struct AssetCookerStats {
    std::uint64_t sourceVertices{};
    std::uint64_t sourceTriangles{};
    std::uint64_t degenerateTriangles{};
    std::uint64_t unsupportedPrimitives{};
    std::uint64_t boundaryEdges{};
    std::uint64_t nonManifoldEdges{};
    std::uint64_t meshIslands{};
    std::uint64_t decodedImages{};
    std::uint64_t decodedImageBytes{};
    std::uint64_t textureSamples{};
    std::uint64_t alphaRejectedSamples{};
    std::uint64_t uniqueMaterialSamples{};
    std::uint64_t paletteMaterials{};
    std::uint64_t surfaceVoxels{};
    std::uint64_t interiorVoxels{};
    std::uint64_t outputVoxels{};
    std::uint64_t outputBricks{};
    Int3 minimumVoxel{};
    Int3 maximumVoxel{};
};

struct ImportedModelResult {
    ImportedScene scene;
    std::vector<ImportDiagnostic> diagnostics;
    // External files that affect the import (for example glTF buffers and images).
    // Embedded/data-URI resources are part of the source file and are omitted.
    std::vector<std::filesystem::path> sourceDependencies;
    bool success{};
};

struct CookedVoxelAsset {
    float voxelSizeMeters{0.10F};
    Float3 voxelScale{1,1,1};
    std::vector<VoxelMaterialDefinition> materials;
    VoxelObject object;
    AssetCookerStats stats;
    std::vector<ImportDiagnostic> diagnostics;
    std::shared_ptr<const CrystalOptics> crystals; // see-through crystals of a solid graph; not stored in .dvox

    explicit CookedVoxelAsset(std::uint64_t objectId = 1) : object(objectId) {}
};

struct NodeCookSettings {
    bool ignore{};
    std::optional<VoxelizationMode> mode;
    std::optional<float> voxelSizeMeters;
    std::optional<std::uint32_t> shellThicknessVoxels;
    std::optional<MaterialId> interiorMaterial;
    std::optional<std::uint64_t> objectId;
    std::optional<bool> anchored;
    std::optional<bool> structural;
    std::optional<bool> generateCollision;
};

struct SceneCookSettings {
    VoxelizeSettings defaults{};
    bool splitByNode{true};
    std::map<std::string, NodeCookSettings, std::less<>> nodeOverrides;
};

struct CookedVoxelObject {
    std::string name;
    std::string nodePath;
    std::uint32_t sourceNode{};
    std::optional<std::uint32_t> parentObject;
    Matrix4 worldTransform{Matrix4::identity()};
    bool anchored{};
    bool structural{true};
    bool generateCollision{true};
    CookedVoxelAsset asset;

    explicit CookedVoxelObject(std::uint64_t objectId = 1) : asset(objectId) {}
};

struct CookedVoxelScene {
    std::string name;
    std::vector<CookedVoxelObject> objects;
    std::vector<ImportDiagnostic> diagnostics;
    bool success{};
};

[[nodiscard]] ImportedModelResult import_model(
    const std::filesystem::path& sourcePath,
    const ModelImportOptions& options = {});

// Normal maps for voxel materials (VoxelMaterialDefinition::normalMap): a PNG or JPEG decoded
// with no colour conversion (normal maps are data, not sRGB colour). Null, with *error, when the
// image cannot be decoded or is larger than kMaximumVoxelNormalMapDimension.
// flipGreenChannel converts a DirectX-style map (Y-, green = down) to the engine's OpenGL
// convention (Y+, green = up) by inverting the green channel BEFORE the map (and its content
// hash) is built, so a flipped import is indistinguishable from an OpenGL-authored original.
[[nodiscard]] std::shared_ptr<const VoxelNormalMap> import_voxel_normal_map(const std::filesystem::path& path,
                                                                            std::string* error = nullptr,
                                                                            bool flipGreenChannel = false);
[[nodiscard]] std::shared_ptr<const VoxelNormalMap> decode_voxel_normal_map(std::span<const std::byte> bytes, std::string name,
                                                                            std::string* error = nullptr,
                                                                            bool flipGreenChannel = false);
// Texture-set maps (dve/voxel_textures.hpp), decoded the same way; role (VoxelImageRole as a byte:
// 1 colour for base colour and emission, 2 data for ORM and height) decides the mip reduction.
[[nodiscard]] std::shared_ptr<const VoxelNormalMap> import_voxel_texture(const std::filesystem::path& path, std::uint8_t role,
                                                                         std::string* error = nullptr);
[[nodiscard]] std::shared_ptr<const VoxelNormalMap> decode_voxel_texture(std::span<const std::byte> bytes, std::string name,
                                                                         std::uint8_t role, std::string* error = nullptr);

[[nodiscard]] CookedVoxelAsset voxelize_scene(
    const ImportedScene& scene,
    const VoxelizeSettings& settings = {});

[[nodiscard]] CookedVoxelAsset cook_model(
    const std::filesystem::path& sourcePath,
    const ModelImportOptions& importOptions = {},
    const VoxelizeSettings& voxelizeSettings = {});

[[nodiscard]] CookedVoxelScene voxelize_scene_objects(
    const ImportedScene& scene,
    const SceneCookSettings& settings = {});

[[nodiscard]] CookedVoxelScene cook_model_scene(
    const std::filesystem::path& sourcePath,
    const ModelImportOptions& importOptions = {},
    const SceneCookSettings& settings = {});

// Applies global offline-cooker defaults from a JSON sidecar. Command-line or editor
// overrides can be layered afterward.
[[nodiscard]] bool apply_voxelize_settings_json(
    const std::filesystem::path& path,
    VoxelizeSettings& settings,
    std::string* error = nullptr);

// Applies defaults plus sidecar node rules. Node rules are keyed by exact imported node name.
[[nodiscard]] bool apply_scene_cook_settings_json(
    const std::filesystem::path& path,
    SceneCookSettings& settings,
    std::string* error = nullptr);

[[nodiscard]] bool write_import_report_html(
    const std::filesystem::path& path,
    std::string_view sourceName,
    const CookedVoxelAsset& asset,
    std::string* error = nullptr);

// Writes one .dvox file per cooked object plus a deterministic JSON scene manifest.
// manifestPath is normally <asset>.dvoxscene.json.
[[nodiscard]] bool write_dvox_scene_package(
    const std::filesystem::path& manifestPath,
    const CookedVoxelScene& scene,
    std::string* error = nullptr);

[[nodiscard]] const char* to_string(VoxelizationMode mode) noexcept;
[[nodiscard]] const char* to_string(ImportDiagnostic::Severity severity) noexcept;

// For glass that throws a picture (dve/caustic_lens.hpp): any .png, .jpg, .ppm or .pgm
struct CausticPicture;
[[nodiscard]] bool import_caustic_picture(const std::filesystem::path& path, CausticPicture& out, std::string* error = nullptr);

} // namespace dve
