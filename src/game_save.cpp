#include "dve/game_save.hpp"
#include "dve/voxel_normal_map.hpp"
#include "dve/voxel_textures.hpp"
#include "dve/voxel_metric.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <set>
#include <type_traits>
#include <utility>
#include <variant>

#include "dve/camera_runtime.hpp"
#include "dve/dvox.hpp"
#include "dve/polygon_asset.hpp"
#include "dve/rigged_model.hpp"
#include "dve/solid_graph_asset.hpp"
#include "dve/version.hpp"

namespace dve {
namespace {

constexpr std::string_view kMetaSection = "dve.meta";
constexpr std::string_view kWorldSection = "dve.world";
constexpr std::string_view kVoxelSection = "dve.voxels";
constexpr std::string_view kPhysicsSection = "dve.physics";
constexpr std::string_view kScriptSection = "dve.script";
constexpr std::string_view kGameplaySection = "dve.gameplay";
constexpr std::string_view kCameraSection = "dve.cameras";
constexpr std::string_view kAnimationSection = "dve.animation";
constexpr std::string_view kRagdollSection = "dve.ragdolls";
constexpr std::string_view kHairSection = "dve.hair";
constexpr std::string_view kAxisSection = "dve.voxel_axes";
constexpr std::string_view kClockSection = "dve.clock";
constexpr std::string_view kRootMotionSection = "dve.root-motion";
// v5: optics (transmission, IOR, attenuation) of inline materials that have them. Optional, so
// v4 documents and materials without optics keep their bytes.
constexpr std::string_view kMaterialOpticsSection = "dve.material_optics";
// Sheen (KHR_materials_sheen) of inline materials that have it. An optional section like the
// normal-map and surface-detail ones: documents without it are unaffected, so the schema
// version does not move (a reader predating the section refuses saves that carry it, exactly
// as with those two).
constexpr std::string_view kMaterialSheenSection = "dve.material_sheen";
// Iridescence (KHR_materials_iridescence) of inline materials: another optional section.
constexpr std::string_view kMaterialIridescenceSection = "dve.material_iridescence";
// Scratches, flakes, wax and the like (dve/surface_wear.hpp) of inline materials.
constexpr std::string_view kMaterialTransmissionShape = "dve.material_transmission_shape";
constexpr std::string_view kMaterialWearSection = "dve.material_wear";
constexpr std::string_view kMaterialSurfaceDetailSection = "dve.material_surface_detail";
constexpr std::string_view kMaterialNormalMapSection = "dve.material_normal_maps";
constexpr std::string_view kMaterialTextureSection = "dve.material_textures";
constexpr std::string_view kMaterialDisplacementSection = "dve.material_displacement";
constexpr std::string_view kMaterialRulesSection = "dve.material_rules";
// Rigged models (.dverig): bone offsets, running clips, material changes and hidden parts. Only in saves with rigs.
constexpr std::string_view kRigSection = "dve.rigs";
constexpr std::string_view kGroundSection = "dve.ground";
constexpr std::string_view kSurfaceMarksSection = "dve.surface_marks";
constexpr std::string_view kReservedPrefix = "dve.";

constexpr std::uint8_t kFlagDynamic = 1U << 0U;
constexpr std::uint8_t kFlagStructural = 1U << 1U;
constexpr std::uint8_t kFlagVisualOnly = 1U << 2U;
constexpr std::uint8_t kFlagHasBody = 1U << 3U;
constexpr std::uint8_t kFlagEnabled = 1U << 4U;

constexpr std::uint8_t kMaterialsInline = 0U;
constexpr std::uint8_t kMaterialsFromSource = 1U;

constexpr std::uint8_t kVoxelsFull = 0U;
constexpr std::uint8_t kVoxelsDelta = 1U;

constexpr std::uint8_t kBrickRaw = 0U;
constexpr std::uint8_t kBrickRuns = 1U;

bool fail(std::string* error, std::string message) {
    if (error) *error = std::move(message);
    return false;
}

class Writer {
public:
    explicit Writer(const GameSaveLimits& limits) : limits_(limits) {}
    void u8(std::uint8_t value) { bytes_.push_back(static_cast<std::byte>(value)); }
    void u16(std::uint16_t value) { for (unsigned s = 0; s < 16U; s += 8U) u8(static_cast<std::uint8_t>(value >> s)); }
    void u32(std::uint32_t value) { for (unsigned s = 0; s < 32U; s += 8U) u8(static_cast<std::uint8_t>(value >> s)); }
    void u64(std::uint64_t value) { for (unsigned s = 0; s < 64U; s += 8U) u8(static_cast<std::uint8_t>(value >> s)); }
    void i32(std::int32_t value) { u32(std::bit_cast<std::uint32_t>(value)); }
    void i64(std::int64_t value) { u64(std::bit_cast<std::uint64_t>(value)); }
    void f32(float value) { u32(std::bit_cast<std::uint32_t>(value)); }
    void f64(double value) { u64(std::bit_cast<std::uint64_t>(value)); }
    void boolean(bool value) { u8(value ? 1U : 0U); }
    void float3(Float3 value) { f32(value.x); f32(value.y); f32(value.z); }
    void float4(Float4 value) { f32(value.x); f32(value.y); f32(value.z); f32(value.w); }
    void quat(Quaternion value) { f32(value.x); f32(value.y); f32(value.z); f32(value.w); }
    void transform(const RigidTransform& value) { float3(value.position); quat(value.rotation); }
    void string(std::string_view text) {
        if (text.size() > limits_.maximumStringBytes && !failed_) {
            failed_ = true;
            failure_ = "string of " + std::to_string(text.size()) + " bytes is over the save limit";
        }
        u32(static_cast<std::uint32_t>(text.size()));
        for (const char c : text) u8(static_cast<std::uint8_t>(c));
    }
    void property_string(std::string_view text) {
        if (text.size() > limits_.maximumPropertyValueBytes && !failed_) {
            failed_ = true;
            failure_ = "property string of " + std::to_string(text.size()) + " bytes is over the save limit";
        }
        u32(static_cast<std::uint32_t>(text.size()));
        for (const char c : text) u8(static_cast<std::uint8_t>(c));
    }
    void count(std::size_t value, std::uint64_t limit, std::string_view what) {
        if (value > limit && !failed_) {
            failed_ = true;
            failure_ = std::string(what) + " count " + std::to_string(value) + " is over the save limit of " + std::to_string(limit);
        }
        u32(static_cast<std::uint32_t>(std::min<std::size_t>(value, 0xFFFFFFFFU)));
    }
    [[nodiscard]] bool failed() const noexcept { return failed_; }
    [[nodiscard]] const std::string& failure() const noexcept { return failure_; }
    [[nodiscard]] std::vector<std::byte>& bytes() noexcept { return bytes_; }
private:
    const GameSaveLimits& limits_;
    std::vector<std::byte> bytes_;
    bool failed_{};
    std::string failure_;
};

class Reader {
public:
    Reader(std::span<const std::byte> bytes, std::string_view section, const GameSaveLimits& limits)
        : bytes_(bytes), section_(section), limits_(limits) {}
    bool u8(std::uint8_t& value) {
        if (!need(1U)) return false;
        value = std::to_integer<std::uint8_t>(bytes_[offset_++]);
        return true;
    }
    bool u16(std::uint16_t& value) { return integer(value); }
    bool u32(std::uint32_t& value) { return integer(value); }
    bool u64(std::uint64_t& value) { return integer(value); }
    bool i32(std::int32_t& value) { std::uint32_t raw{}; if (!u32(raw)) return false; value = std::bit_cast<std::int32_t>(raw); return true; }
    bool i64(std::int64_t& value) { std::uint64_t raw{}; if (!u64(raw)) return false; value = std::bit_cast<std::int64_t>(raw); return true; }
    bool f32(float& value) { std::uint32_t raw{}; if (!u32(raw)) return false; value = std::bit_cast<float>(raw); return true; }
    bool f64(double& value) { std::uint64_t raw{}; if (!u64(raw)) return false; value = std::bit_cast<double>(raw); return true; }
    bool boolean(bool& value) {
        std::uint8_t raw{};
        if (!u8(raw)) return false;
        if (raw > 1U) return bad("invalid boolean");
        value = raw == 1U;
        return true;
    }
    bool float3(Float3& v) { return f32(v.x) && f32(v.y) && f32(v.z); }
    bool float4(Float4& v) { return f32(v.x) && f32(v.y) && f32(v.z) && f32(v.w); }
    bool quat(Quaternion& v) { return f32(v.x) && f32(v.y) && f32(v.z) && f32(v.w); }
    bool transform(RigidTransform& v) { return float3(v.position) && quat(v.rotation); }
    bool string(std::string& text) {
        std::uint32_t size{};
        if (!u32(size)) return false;
        if (size > limits_.maximumStringBytes) return bad("string of " + std::to_string(size) + " bytes is over the limit");
        if (!need(size)) return false;
        text.assign(reinterpret_cast<const char*>(bytes_.data() + offset_), size);
        offset_ += size;
        return true;
    }
    bool property_string(std::string& text) {
        std::uint32_t size{};
        if (!u32(size)) return false;
        if (size > limits_.maximumPropertyValueBytes) return bad("property string of " + std::to_string(size) + " bytes is over the limit");
        if (!need(size)) return false;
        text.assign(reinterpret_cast<const char*>(bytes_.data() + offset_), size);
        offset_ += size;
        return true;
    }
    bool count(std::uint32_t& value, std::uint64_t limit, std::string_view what) {
        if (!u32(value)) return false;
        if (value > limit) return bad(std::string(what) + " count " + std::to_string(value) + " is over the limit of " + std::to_string(limit));
        // Every element takes at least one byte: a count larger than the rest is a lie.
        if (value > remaining()) return bad(std::string(what) + " count " + std::to_string(value) + " exceeds the section size");
        return true;
    }
    bool raw(std::span<const std::byte>& out, std::size_t size) {
        if (!need(size)) return false;
        out = bytes_.subspan(offset_, size);
        offset_ += size;
        return true;
    }
    bool bad(std::string message) {
        if (error_.empty()) error_ = std::move(message);
        return false;
    }
    [[nodiscard]] std::size_t remaining() const noexcept { return bytes_.size() - offset_; }
    [[nodiscard]] bool finish() {
        if (remaining() != 0U) return bad(std::to_string(remaining()) + " unexpected trailing bytes");
        return true;
    }
    [[nodiscard]] std::string message() const {
        return "save section '" + std::string(section_) + "' is corrupt at byte " + std::to_string(offset_) + ": " +
               (error_.empty() ? std::string("truncated") : error_);
    }
private:
    bool need(std::size_t size) {
        if (remaining() < size) return bad("truncated");
        return true;
    }
    template <class T>
    bool integer(T& value) {
        if (!need(sizeof(T))) return false;
        T result{};
        for (std::size_t i = 0; i < sizeof(T); ++i)
            result = static_cast<T>(result | (static_cast<T>(std::to_integer<std::uint8_t>(bytes_[offset_ + i])) << (8U * i)));
        offset_ += sizeof(T);
        value = result;
        return true;
    }
    std::span<const std::byte> bytes_;
    std::size_t offset_{};
    std::string_view section_;
    const GameSaveLimits& limits_;
    std::string error_;
};

// --- materials ------------------------------------------------------------------------------

void write_material(Writer& w, const VoxelMaterialDefinition& m) {
    w.string(m.name);
    w.float4(m.baseColor);
    w.float3(m.emissive);
    w.f32(m.metallic); w.f32(m.roughness); w.f32(m.specular);
    w.u8(static_cast<std::uint8_t>(m.shadingModel));
    w.u8(static_cast<std::uint8_t>(m.blendMode));
    w.f32(m.subsurfaceScatterDistanceMeters); w.float3(m.subsurfaceColor);
    w.f32(m.clearCoat); w.f32(m.clearCoatRoughness);
    w.float3(m.foliageColor); w.f32(m.foliageTransmittance); w.f32(m.foliageWrap);
    w.count(m.layers.size(), kMaximumVoxelMaterialLayers, "material layer");
    for (const VoxelMaterialLayer& layer : m.layers) {
        w.u8(layer.sourceMaterial); w.f32(layer.weight);
        w.u8(static_cast<std::uint8_t>(layer.blendMode)); w.boolean(layer.enabled);
    }
    w.f32(m.densityKilogramsPerCubicMeter); w.f32(m.structuralStrength); w.f32(m.fractureResistance);
    w.f32(m.flammability); w.f32(m.thermalConductivity); w.boolean(m.transparent); w.boolean(m.structural);
}

bool read_material(Reader& r, VoxelMaterialDefinition& m) {
    std::uint8_t shading{}, blend{};
    std::uint32_t layers{};
    if (!(r.string(m.name) && r.float4(m.baseColor) && r.float3(m.emissive) && r.f32(m.metallic) &&
          r.f32(m.roughness) && r.f32(m.specular) && r.u8(shading) && r.u8(blend) &&
          r.f32(m.subsurfaceScatterDistanceMeters) && r.float3(m.subsurfaceColor) && r.f32(m.clearCoat) &&
          r.f32(m.clearCoatRoughness) && r.float3(m.foliageColor) && r.f32(m.foliageTransmittance) &&
          r.f32(m.foliageWrap) && r.count(layers, kMaximumVoxelMaterialLayers, "material layer")))
        return false;
    if (shading > static_cast<std::uint8_t>(MaterialShadingModel::ClearCoat) ||
        blend > static_cast<std::uint8_t>(MaterialBlendMode::Translucent))
        return r.bad("invalid material enum");
    m.shadingModel = static_cast<MaterialShadingModel>(shading);
    m.blendMode = static_cast<MaterialBlendMode>(blend);
    m.layers.resize(layers);
    for (VoxelMaterialLayer& layer : m.layers) {
        std::uint8_t mode{};
        if (!(r.u8(layer.sourceMaterial) && r.f32(layer.weight) && r.u8(mode) && r.boolean(layer.enabled))) return false;
        if (mode > static_cast<std::uint8_t>(MaterialLayerBlendMode::Additive)) return r.bad("invalid layer blend mode");
        layer.blendMode = static_cast<MaterialLayerBlendMode>(mode);
    }
    return r.f32(m.densityKilogramsPerCubicMeter) && r.f32(m.structuralStrength) && r.f32(m.fractureResistance) &&
           r.f32(m.flammability) && r.f32(m.thermalConductivity) && r.boolean(m.transparent) && r.boolean(m.structural);
}

void write_material_optics(Writer& w, const VoxelMaterialDefinition& m) {
    w.f32(m.transmission); w.f32(m.indexOfRefraction); w.float3(m.attenuationColor); w.f32(m.attenuationDistanceMeters);
}

std::vector<std::byte> material_bytes(const std::vector<VoxelMaterialDefinition>& materials) {
    GameSaveLimits unlimited;
    unlimited.maximumStringBytes = 0xFFFFFFFFU;
    Writer w(unlimited);
    w.u32(static_cast<std::uint32_t>(materials.size()));
    for (const auto& m : materials) {
        write_material(w, m);
        if(m.surfaceDetail.pattern!=SurfacePattern::NoPattern)w.u64(material_surface_detail_hash(m.surfaceDetail));
        // Only for the "same as the source" comparison: optics and normal maps count too.
        if (material_has_optics(m)) write_material_optics(w, m);
        if (material_has_transmission_anisotropy(m)) {
            w.f32(m.transmissionAnisotropy);
            w.f32(m.transmissionRotationDegrees);
        }
        if (material_has_sheen(m)) { w.float3(m.sheenColor); w.f32(m.sheenRoughness); }
        if (material_has_iridescence(m)) { w.f32(m.iridescence); w.f32(m.iridescenceIor); w.f32(m.iridescenceThicknessNm); }
        if (material_has_normal_map(m)) {
            w.u64(m.normalMap->contentHash); w.f32(m.normalMapTileMeters); w.f32(m.normalMapStrength); w.f32(m.normalMapSharpness);
        }
        if (material_has_textures(m)) {
            for (const auto* map : {m.baseColorMap.get(), m.ormMap.get(), m.heightMap.get(), m.emissiveMap.get()}) w.u64(map ? map->contentHash : 0U);
            w.f32(m.textureTileMeters); w.f32(m.textureSharpness);
        }
        if (material_has_displacement_settings(m)) { w.f32(m.displacementDepthMeters); w.u8(m.displacementMode); }
        if (material_has_rules(m)) w.u64(material_rules_hash(m));
        if (material_has_wear(m)) w.u64(surface_wear_hash(m.wear));
    }
    return std::move(w.bytes());
}

// --- bricks ---------------------------------------------------------------------------------

void write_brick(Writer& w, const GameWorldBrickState& brick) {
    w.i32(brick.key.x); w.i32(brick.key.y); w.i32(brick.key.z);
    w.u32(brick.generation);
    std::vector<std::pair<std::uint8_t, MaterialId>> runs;   // (length - 1, material)
    for (std::size_t i = 0; i < brick.materials.size();) {
        std::size_t j = i + 1U;
        while (j < brick.materials.size() && brick.materials[j] == brick.materials[i] && j - i < 256U) ++j;
        runs.emplace_back(static_cast<std::uint8_t>(j - i - 1U), brick.materials[i]);
        i = j;
    }
    if (2U + runs.size() * 2U < brick.materials.size()) {
        w.u8(kBrickRuns);
        w.u16(static_cast<std::uint16_t>(runs.size()));
        for (const auto& [length, material] : runs) { w.u8(length); w.u8(material); }
    } else {
        w.u8(kBrickRaw);
        for (const MaterialId material : brick.materials) w.u8(material);
    }
}

bool read_brick(Reader& r, GameWorldBrickState& brick) {
    std::uint8_t mode{};
    if (!(r.i32(brick.key.x) && r.i32(brick.key.y) && r.i32(brick.key.z) && r.u32(brick.generation) && r.u8(mode)))
        return false;
    if (mode == kBrickRaw) {
        std::span<const std::byte> raw;
        if (!r.raw(raw, brick.materials.size())) return false;
        for (std::size_t i = 0; i < raw.size(); ++i) brick.materials[i] = std::to_integer<MaterialId>(raw[i]);
        return true;
    }
    if (mode != kBrickRuns) return r.bad("unknown brick encoding " + std::to_string(mode));
    std::uint16_t runs{};
    if (!r.u16(runs)) return false;
    if (runs == 0U || runs > brick.materials.size()) return r.bad("invalid brick run count");
    std::size_t offset = 0U;
    for (std::uint16_t i = 0; i < runs; ++i) {
        std::uint8_t length{}, material{};
        if (!(r.u8(length) && r.u8(material))) return false;
        const std::size_t count = static_cast<std::size_t>(length) + 1U;
        if (offset + count > brick.materials.size()) return r.bad("brick runs overflow the brick");
        std::fill_n(brick.materials.begin() + static_cast<std::ptrdiff_t>(offset), count, material);
        offset += count;
    }
    if (offset != brick.materials.size()) return r.bad("brick runs do not cover the brick");
    return true;
}

// --- components -----------------------------------------------------------------------------

void write_component(Writer& w, const Component& component, const GameSaveLimits& limits) {
    w.u64(component.id);
    w.string(component.type);
    w.boolean(component.enabled);
    w.count(component.properties.size(), limits.maximumPropertiesPerComponent, "component property");
    for (const auto& [key, value] : component.properties) {
        w.string(key);
        w.u8(static_cast<std::uint8_t>(value.index()));
        std::visit([&](const auto& item) {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, bool>) w.boolean(item);
            else if constexpr (std::is_same_v<T, std::int64_t>) w.i64(item);
            else if constexpr (std::is_same_v<T, double>) w.f64(item);
            else if constexpr (std::is_same_v<T, std::string>) w.property_string(item);
            else if constexpr (std::is_same_v<T, Float3>) w.float3(item);
            else w.quat(item);
        }, value);
    }
}

bool read_component(Reader& r, Component& component, const GameSaveLimits& limits) {
    std::uint32_t properties{};
    if (!(r.u64(component.id) && r.string(component.type) && r.boolean(component.enabled) &&
          r.count(properties, limits.maximumPropertiesPerComponent, "component property")))
        return false;
    for (std::uint32_t i = 0; i < properties; ++i) {
        std::string key;
        std::uint8_t index{};
        if (!(r.string(key) && r.u8(index))) return false;
        ComponentValue value;
        bool ok = false;
        switch (index) {
        case 0: { bool v{}; ok = r.boolean(v); value = v; break; }
        case 1: { std::int64_t v{}; ok = r.i64(v); value = v; break; }
        case 2: { double v{}; ok = r.f64(v); value = v; break; }
        case 3: { std::string v; ok = r.property_string(v); value = std::move(v); break; }
        case 4: { Float3 v{}; ok = r.float3(v); value = v; break; }
        case 5: { Quaternion v{}; ok = r.quat(v); value = v; break; }
        default: return r.bad("unknown component value type");
        }
        if (!ok) return false;
        if (!component.properties.emplace(std::move(key), std::move(value)).second) return r.bad("duplicate component property");
    }
    return true;
}

// --- sources --------------------------------------------------------------------------------

struct DecodedSource {
    std::uint64_t hash{};
    std::optional<CookedVoxelAsset> voxel;
    std::shared_ptr<const CookedPolygonAsset> polygon;
    std::shared_ptr<const RiggedModelAsset> rig;
};

bool is_polygon_path(std::string_view path) {
    return path.size() >= 6U && (path.ends_with(".dmesh") || path.ends_with(".DMESH"));
}

class SourceCache {
public:
    SourceCache(const GameSaveSourceReader& reader, const GameSaveLimits& limits) : reader_(reader), limits_(limits) {}
    const DecodedSource* get(const GameObjectSource& source, std::string* error) {
        if (const auto it = cache_.find(source.path); it != cache_.end()) {
            if (it->second.hash != source.contentHash) {
                fail(error, "source asset '" + source.path + "' does not match the save (the game content changed)");
                return nullptr;
            }
            return &it->second;
        }
        if (!reader_) {
            fail(error, "no source reader to resolve asset '" + source.path + "'");
            return nullptr;
        }
        std::string readError;
        std::optional<SolidGraphSource> graph;
        if (is_solid_graph_source(source.path)) {
            graph = parse_solid_graph_source(source.path, &readError);
            if (!graph) {
                fail(error, "cannot read source asset '" + source.path + "': " + readError);
                return nullptr;
            }
        }
        auto bytes = reader_(graph ? graph->path : source.path, limits_.maximumSourceAssetBytes, &readError);
        if (!bytes) {
            fail(error, "cannot read source asset '" + source.path + "': " + readError);
            return nullptr;
        }
        DecodedSource decoded;
        decoded.hash = graph ? solid_graph_content_hash(*bytes) : game_save_content_hash(*bytes);
        if (decoded.hash != source.contentHash) {
            fail(error, "source asset '" + source.path + "' does not match the save (the game content changed)");
            return nullptr;
        }
        if (graph) {
            SolidGraphCookResult cooked = cook_solid_graph(
                {reinterpret_cast<const char*>(bytes->data()), bytes->size()}, graph->use, graph->output, graph->objectId);
            if (!cooked) {
                fail(error, "source asset '" + source.path + "': " + cooked.error);
                return nullptr;
            }
            decoded.voxel = std::move(cooked.voxels);
            if (cooked.polygons) decoded.polygon = std::make_shared<const CookedPolygonAsset>(std::move(*cooked.polygons));
        } else if (is_polygon_path(source.path)) {
            PolygonAssetReadResult result = read_dmesh(*bytes);
            if (!result) {
                fail(error, "source asset '" + source.path + "': " + result.error);
                return nullptr;
            }
            decoded.polygon = std::make_shared<const CookedPolygonAsset>(std::move(result.asset));
        } else if (source.path.ends_with(".dverig") || source.path.ends_with(".DVERIG")) {
            RiggedModelReadResult result = read_dverig(*bytes);
            if (!result) {
                fail(error, "source asset '" + source.path + "': " + result.error);
                return nullptr;
            }
            decoded.rig = std::make_shared<const RiggedModelAsset>(std::move(result.asset));
            decoded.polygon = std::make_shared<const CookedPolygonAsset>(make_rigged_rest_mesh(*decoded.rig));
        } else {
            DvoxReadResult result = read_dvox(*bytes, limits_.maximumSourceAssetBytes);
            if (!result.success) {
                fail(error, "source asset '" + source.path + "': " + result.error);
                return nullptr;
            }
            decoded.voxel.emplace(std::move(result.asset));
        }
        return &cache_.emplace(source.path, std::move(decoded)).first->second;
    }
private:
    const GameSaveSourceReader& reader_;
    const GameSaveLimits& limits_;
    std::map<std::string, DecodedSource, std::less<>> cache_;
};

std::vector<GameWorldBrickState> bricks_of(const VoxelObject& voxels) {
    std::vector<GameWorldBrickState> bricks;
    bricks.reserve(voxels.brick_count());
    for (const auto& [key, brick] : voxels.bricks()) bricks.push_back({key, brick.generation(), brick.materials()});
    return bricks;
}

bool same_brick(const GameWorldBrickState& a, const GameWorldBrickState& b) {
    return a.key == b.key && a.generation == b.generation && a.materials == b.materials;
}

} // namespace

namespace {

// --- v2 sub-runtime sections --------------------------------------------------------------

void write_pose(Writer& w, const LocalPose& pose, const GameSaveLimits& limits) {
    w.count(pose.size(), limits.maximumRuntimeEntries, "pose bone");
    for (const RigidTransform& bone : pose) w.transform(bone);
}

bool read_pose(Reader& r, LocalPose& pose, const GameSaveLimits& limits) {
    std::uint32_t count{};
    if (!r.count(count, limits.maximumRuntimeEntries, "pose bone")) return false;
    pose.resize(count);
    for (RigidTransform& bone : pose) if (!r.transform(bone)) return false;
    return true;
}

void write_rig_state(Writer& w, const RigSaveState& state, const GameSaveLimits& limits) {
    w.u64(state.modelHash);
    w.count(state.offsets.size(), limits.maximumRuntimeEntries, "bone offset");
    for (const auto& [bone, offset] : state.offsets) { w.u16(bone); w.float3(offset.translation); w.quat(offset.rotation); w.float3(offset.scale); }
    w.count(state.layers.size(), limits.maximumRuntimeEntries, "rig clip");
    for (const RigLayerState& layer : state.layers) {
        w.string(layer.clip); w.f32(layer.time); w.f32(layer.speed); w.f32(layer.weight);
        w.f32(layer.fade); w.f32(layer.fadeRate); w.boolean(layer.loop);
    }
    w.count(state.materials.size(), limits.maximumRuntimeEntries, "rig material");
    for (const auto& [name, change] : state.materials) {
        w.string(name);
        w.boolean(change.baseColor.has_value()); w.float4(change.baseColor.value_or(Float4{}));
        w.boolean(change.emissive.has_value()); w.float3(change.emissive.value_or(Float3{}));
        w.boolean(change.text.has_value()); w.string(change.text.value_or(std::string{})); w.float3(change.textColor);
    }
    w.count(state.hiddenParts.size(), limits.maximumRuntimeEntries, "hidden rig part");
    for (const std::string& name : state.hiddenParts) w.string(name);
}

bool read_rig_state(Reader& r, RigSaveState& state, const GameSaveLimits& limits) {
    std::uint32_t count{};
    if (!r.u64(state.modelHash) || !r.count(count, limits.maximumRuntimeEntries, "bone offset")) return false;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint16_t bone{};
        BoneOffset offset;
        if (!(r.u16(bone) && r.float3(offset.translation) && r.quat(offset.rotation) && r.float3(offset.scale))) return false;
        state.offsets.insert_or_assign(bone, offset);
    }
    if (!r.count(count, limits.maximumRuntimeEntries, "rig clip")) return false;
    for (std::uint32_t i = 0; i < count; ++i) {
        RigLayerState layer;
        if (!(r.string(layer.clip) && r.f32(layer.time) && r.f32(layer.speed) && r.f32(layer.weight) &&
              r.f32(layer.fade) && r.f32(layer.fadeRate) && r.boolean(layer.loop))) return false;
        state.layers.push_back(std::move(layer));
    }
    if (!r.count(count, limits.maximumRuntimeEntries, "rig material")) return false;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::string name, text;
        RigMaterialOverride change;
        Float4 base{};
        Float3 emissive{};
        bool hasBase{}, hasEmissive{}, hasText{};
        if (!(r.string(name) && r.boolean(hasBase) && r.float4(base) && r.boolean(hasEmissive) && r.float3(emissive) &&
              r.boolean(hasText) && r.string(text) && r.float3(change.textColor))) return false;
        if (hasBase) change.baseColor = base;
        if (hasEmissive) change.emissive = emissive;
        if (hasText) change.text = std::move(text);
        state.materials.insert_or_assign(std::move(name), std::move(change));
    }
    if (!r.count(count, limits.maximumRuntimeEntries, "hidden rig part")) return false;
    for (std::uint32_t i = 0; i < count; ++i) if (!r.string(state.hiddenParts.emplace_back())) return false;
    return true;
}

void write_input(Writer& w, const CharacterInput& input) {
    w.float3(input.move); w.boolean(input.jumpPressed); w.boolean(input.crouchHeld);
}

bool read_input(Reader& r, CharacterInput& input) {
    return r.float3(input.move) && r.boolean(input.jumpPressed) && r.boolean(input.crouchHeld);
}

void write_replay(Writer& w, const CharacterReplay& replay, const GameSaveLimits& limits) {
    w.count(replay.frames.size(), limits.maximumRuntimeEntries, "replay frame");
    for (const CharacterReplayFrame& frame : replay.frames) { w.u64(frame.tick); write_input(w, frame.input); }
}

bool read_replay(Reader& r, CharacterReplay& replay, const GameSaveLimits& limits) {
    std::uint32_t count{};
    if (!r.count(count, limits.maximumRuntimeEntries, "replay frame")) return false;
    replay.frames.resize(count);
    for (CharacterReplayFrame& frame : replay.frames) if (!(r.u64(frame.tick) && read_input(r, frame.input))) return false;
    return true;
}

std::vector<std::byte> write_gameplay(const GameplaySaveState& state, const GameSaveLimits& limits, std::string* failure) {
    Writer w(limits);
    w.count(state.characters.size(), limits.maximumRuntimeEntries, "character");
    for (const GameplaySaveCharacter& c : state.characters) {
        w.u64(c.pawn);
        const CharacterControllerConfig& k = c.config;
        for (const float value : {k.standingHeightMeters, k.crouchedHeightMeters, k.radiusMeters, k.skinMeters,
                                  k.maximumGroundSpeedMetersPerSecond, k.groundAccelerationMetersPerSecondSquared,
                                  k.airAccelerationMetersPerSecondSquared, k.groundBrakingMetersPerSecondSquared,
                                  k.gravityMetersPerSecondSquared, k.jumpSpeedMetersPerSecond,
                                  k.maximumFallSpeedMetersPerSecond, k.maximumSlopeDegrees, k.stepHeightMeters,
                                  k.groundProbeMeters, k.coyoteTimeSeconds, k.jumpBufferSeconds})
            w.f32(value);
        w.u32(k.maximumSlideIterations);
        const CharacterControllerState& st = c.state;
        w.float3(st.velocity); w.boolean(st.grounded); w.u64(st.supportObject); w.float3(st.groundNormal);
        w.u8(static_cast<std::uint8_t>(st.stance)); w.f32(st.coyoteRemainingSeconds); w.f32(st.jumpBufferRemainingSeconds);
        w.u64(st.fixedTick);
        write_input(w, c.input);
    }
    w.count(state.players.size(), limits.maximumRuntimeEntries, "player");
    for (const GamePlayerState& p : state.players) {
        w.u32(p.id); w.string(p.name); w.boolean(p.local); w.u64(p.pawn); write_input(w, p.input);
    }
    w.count(state.triggers.size(), limits.maximumRuntimeEntries, "trigger");
    for (const GameplaySaveTrigger& t : state.triggers) {
        w.u64(t.id); w.string(t.desc.name); w.u8(static_cast<std::uint8_t>(t.desc.shape)); w.transform(t.desc.transform);
        w.float3(t.desc.halfExtents); w.f32(t.desc.radiusMeters); w.boolean(t.desc.enabled); w.boolean(t.desc.oneShot);
        w.boolean(t.desc.charactersOnly); w.string(t.desc.requiredTag);
        w.count(t.occupants.size(), limits.maximumObjects, "trigger occupant");
        for (const GameObjectId id : t.occupants) w.u64(id);
        w.boolean(t.fired);
    }
    w.count(state.recordings.size(), limits.maximumRuntimeEntries, "recording");
    for (const GameplaySaveRecording& rec : state.recordings) { w.u32(rec.player); write_replay(w, rec.replay, limits); }
    w.count(state.playbacks.size(), limits.maximumRuntimeEntries, "playback");
    for (const GameplaySavePlayback& pb : state.playbacks) {
        w.u32(pb.player); write_replay(w, pb.replay, limits); w.u64(pb.nextFrame); w.boolean(pb.loop);
        w.u64(pb.playbackStartTick); w.u64(pb.replayFirstTick);
    }
    w.u32(state.nextPlayerId); w.u64(state.nextTriggerId); w.u64(state.fixedTick);
    if (w.failed() && failure) *failure = w.failure();
    return std::move(w.bytes());
}

bool read_gameplay(Reader& r, GameplaySaveState& state, const GameSaveLimits& limits) {
    std::uint32_t count{};
    if (!r.count(count, limits.maximumRuntimeEntries, "character")) return false;
    state.characters.resize(count);
    for (GameplaySaveCharacter& c : state.characters) {
        CharacterControllerConfig& k = c.config;
        std::uint8_t stance{};
        if (!r.u64(c.pawn)) return false;
        for (float* value : {&k.standingHeightMeters, &k.crouchedHeightMeters, &k.radiusMeters, &k.skinMeters,
                             &k.maximumGroundSpeedMetersPerSecond, &k.groundAccelerationMetersPerSecondSquared,
                             &k.airAccelerationMetersPerSecondSquared, &k.groundBrakingMetersPerSecondSquared,
                             &k.gravityMetersPerSecondSquared, &k.jumpSpeedMetersPerSecond,
                             &k.maximumFallSpeedMetersPerSecond, &k.maximumSlopeDegrees, &k.stepHeightMeters,
                             &k.groundProbeMeters, &k.coyoteTimeSeconds, &k.jumpBufferSeconds})
            if (!r.f32(*value)) return false;
        CharacterControllerState& st = c.state;
        if (!(r.u32(k.maximumSlideIterations) && r.float3(st.velocity) && r.boolean(st.grounded) &&
              r.u64(st.supportObject) && r.float3(st.groundNormal) && r.u8(stance) && r.f32(st.coyoteRemainingSeconds) &&
              r.f32(st.jumpBufferRemainingSeconds) && r.u64(st.fixedTick) && read_input(r, c.input)))
            return false;
        if (stance > static_cast<std::uint8_t>(CharacterStance::Crouched)) return r.bad("invalid character stance");
        st.stance = static_cast<CharacterStance>(stance);
        st.pawn = c.pawn;
    }
    if (!r.count(count, limits.maximumRuntimeEntries, "player")) return false;
    state.players.resize(count);
    for (GamePlayerState& p : state.players)
        if (!(r.u32(p.id) && r.string(p.name) && r.boolean(p.local) && r.u64(p.pawn) && read_input(r, p.input))) return false;
    if (!r.count(count, limits.maximumRuntimeEntries, "trigger")) return false;
    state.triggers.resize(count);
    for (GameplaySaveTrigger& t : state.triggers) {
        std::uint8_t shape{};
        std::uint32_t occupants{};
        if (!(r.u64(t.id) && r.string(t.desc.name) && r.u8(shape) && r.transform(t.desc.transform) &&
              r.float3(t.desc.halfExtents) && r.f32(t.desc.radiusMeters) && r.boolean(t.desc.enabled) &&
              r.boolean(t.desc.oneShot) && r.boolean(t.desc.charactersOnly) && r.string(t.desc.requiredTag) &&
              r.count(occupants, limits.maximumObjects, "trigger occupant")))
            return false;
        if (shape > static_cast<std::uint8_t>(TriggerShape::Sphere)) return r.bad("invalid trigger shape");
        t.desc.shape = static_cast<TriggerShape>(shape);
        t.occupants.resize(occupants);
        for (GameObjectId& id : t.occupants) if (!r.u64(id)) return false;
        if (!r.boolean(t.fired)) return false;
    }
    if (!r.count(count, limits.maximumRuntimeEntries, "recording")) return false;
    state.recordings.resize(count);
    for (GameplaySaveRecording& rec : state.recordings)
        if (!(r.u32(rec.player) && read_replay(r, rec.replay, limits))) return false;
    if (!r.count(count, limits.maximumRuntimeEntries, "playback")) return false;
    state.playbacks.resize(count);
    for (GameplaySavePlayback& pb : state.playbacks)
        if (!(r.u32(pb.player) && read_replay(r, pb.replay, limits) && r.u64(pb.nextFrame) && r.boolean(pb.loop) &&
              r.u64(pb.playbackStartTick) && r.u64(pb.replayFirstTick)))
            return false;
    return r.u32(state.nextPlayerId) && r.u64(state.nextTriggerId) && r.u64(state.fixedTick);
}

constexpr std::uint8_t kParameterBool = 0U, kParameterInteger = 1U, kParameterDouble = 2U;

std::vector<std::byte> write_animation(const GameSaveRuntimeState& state, const GameSaveLimits& limits, std::string* failure) {
    Writer w(limits);
    w.boolean(state.animation.has_value());
    if (state.animation) {
        w.count(state.animation->instances.size(), limits.maximumRuntimeEntries, "animation instance");
        for (const SkeletalAnimationInstanceSaveState& a : state.animation->instances) {
            w.u64(a.objectId); w.u64(a.skeletonHash); w.string(a.activeClip); w.f32(a.time); w.string(a.targetClip);
            w.f32(a.targetTime); w.f32(a.fadeElapsed); w.f32(a.fadeDuration); w.f32(a.playbackSpeed);
            w.boolean(a.rootMotionEnabled); w.boolean(a.rootMotionPending); w.transform(a.rootMotionAccum);
            write_pose(w, a.pose, limits);
        }
    }
    w.boolean(state.animationControllers.has_value());
    if (state.animationControllers) {
        w.count(state.animationControllers->instances.size(), limits.maximumRuntimeEntries, "animation controller");
        for (const AnimationControllerInstanceSaveState& c : state.animationControllers->instances) {
            w.u64(c.objectId); w.string(c.controller); w.string(c.state); w.f32(c.stateTime);
            w.count(c.parameters.size(), limits.maximumRuntimeEntries, "animation parameter");
            for (const auto& [name, value] : c.parameters) {
                w.string(name);
                if (const bool* b = std::get_if<bool>(&value)) { w.u8(kParameterBool); w.boolean(*b); }
                else if (const std::int64_t* i = std::get_if<std::int64_t>(&value)) { w.u8(kParameterInteger); w.i64(*i); }
                else { w.u8(kParameterDouble); w.f64(std::get<double>(value)); }
            }
            w.count(c.triggers.size(), limits.maximumRuntimeEntries, "animation trigger");
            for (const auto& [name, value] : c.triggers) { w.string(name); w.boolean(value); }
        }
    }
    w.boolean(state.controlRigs.has_value());
    if (state.controlRigs) {
        w.count(state.controlRigs->instances.size(), limits.maximumRuntimeEntries, "control rig");
        for (const ControlRigInstanceSaveState& c : state.controlRigs->instances) {
            w.u64(c.objectId); w.u64(c.rigHash); w.boolean(c.enabled);
            w.count(c.controls.size(), limits.maximumRuntimeEntries, "control rig control");
            for (const auto& [id, local] : c.controls) { w.u64(id); w.transform(local); }
        }
    }
    if (w.failed() && failure) *failure = w.failure();
    return std::move(w.bytes());
}

bool read_animation(Reader& r, GameSaveRuntimeState& state, const GameSaveLimits& limits) {
    bool present{};
    std::uint32_t count{};
    if (!r.boolean(present)) return false;
    if (present) {
        if (!r.count(count, limits.maximumRuntimeEntries, "animation instance")) return false;
        state.animation.emplace().instances.resize(count);
        for (SkeletalAnimationInstanceSaveState& a : state.animation->instances)
            if (!(r.u64(a.objectId) && r.u64(a.skeletonHash) && r.string(a.activeClip) && r.f32(a.time) &&
                  r.string(a.targetClip) && r.f32(a.targetTime) && r.f32(a.fadeElapsed) && r.f32(a.fadeDuration) &&
                  r.f32(a.playbackSpeed) && r.boolean(a.rootMotionEnabled) && r.boolean(a.rootMotionPending) &&
                  r.transform(a.rootMotionAccum) && read_pose(r, a.pose, limits)))
                return false;
    }
    if (!r.boolean(present)) return false;
    if (present) {
        if (!r.count(count, limits.maximumRuntimeEntries, "animation controller")) return false;
        state.animationControllers.emplace().instances.resize(count);
        for (AnimationControllerInstanceSaveState& c : state.animationControllers->instances) {
            std::uint32_t entries{};
            if (!(r.u64(c.objectId) && r.string(c.controller) && r.string(c.state) && r.f32(c.stateTime) &&
                  r.count(entries, limits.maximumRuntimeEntries, "animation parameter")))
                return false;
            for (std::uint32_t i = 0; i < entries; ++i) {
                std::string name;
                std::uint8_t kind{};
                if (!(r.string(name) && r.u8(kind))) return false;
                AnimationParameterValue value{false};
                if (kind == kParameterBool) { bool b{}; if (!r.boolean(b)) return false; value = b; }
                else if (kind == kParameterInteger) { std::int64_t i64{}; if (!r.i64(i64)) return false; value = i64; }
                else if (kind == kParameterDouble) { double d{}; if (!r.f64(d)) return false; value = d; }
                else return r.bad("invalid animation parameter type");
                c.parameters.insert_or_assign(std::move(name), value);
            }
            if (!r.count(entries, limits.maximumRuntimeEntries, "animation trigger")) return false;
            for (std::uint32_t i = 0; i < entries; ++i) {
                std::string name;
                bool value{};
                if (!(r.string(name) && r.boolean(value))) return false;
                c.triggers.insert_or_assign(std::move(name), value);
            }
        }
    }
    if (!r.boolean(present)) return false;
    if (present) {
        if (!r.count(count, limits.maximumRuntimeEntries, "control rig")) return false;
        state.controlRigs.emplace().instances.resize(count);
        for (ControlRigInstanceSaveState& c : state.controlRigs->instances) {
            std::uint32_t controls{};
            if (!(r.u64(c.objectId) && r.u64(c.rigHash) && r.boolean(c.enabled) &&
                  r.count(controls, limits.maximumRuntimeEntries, "control rig control")))
                return false;
            c.controls.resize(controls);
            for (auto& [id, local] : c.controls) if (!(r.u64(id) && r.transform(local))) return false;
        }
    }
    return true;
}

void write_body_state(Writer& w, const RigidBodyState& body) {
    w.transform(body.previousTransform); w.transform(body.currentTransform);
    w.float3(body.linearVelocity); w.float3(body.angularVelocity); w.boolean(body.sleeping);
}

bool read_body_state(Reader& r, RigidBodyState& body) {
    return r.transform(body.previousTransform) && r.transform(body.currentTransform) && r.float3(body.linearVelocity) &&
           r.float3(body.angularVelocity) && r.boolean(body.sleeping);
}

std::vector<std::byte> write_ragdolls(const RagdollSaveState& state, const GameSaveLimits& limits, std::string* failure) {
    Writer w(limits);
    w.count(state.instances.size(), limits.maximumRuntimeEntries, "ragdoll");
    for (const RagdollInstanceSaveState& g : state.instances) {
        w.u64(g.objectId); w.u32(g.bodyCount); w.u32(g.jointCount); w.u8(static_cast<std::uint8_t>(g.state));
        w.f32(g.blendWeight); w.f32(g.blendTargetWeight); w.f32(g.blendRatePerSecond); w.f32(g.quietSeconds);
        w.boolean(g.settled); write_pose(w, g.recoveryStart, limits); write_pose(w, g.recoveryTarget, limits);
        w.f32(g.recoveryElapsed); w.f32(g.recoveryDuration); w.f32(g.resumePlaybackSpeed);
        w.u8(g.facing ? static_cast<std::uint8_t>(1U + static_cast<unsigned>(*g.facing)) : 0U);
        write_pose(w, g.activationPose, limits); w.transform(g.activationObjectWorld); w.boolean(g.useContinuousCollision);
        w.count(g.bodies.size(), limits.maximumRuntimeEntries, "ragdoll body");
        for (const RigidBodyState& body : g.bodies) write_body_state(w, body);
    }
    if (w.failed() && failure) *failure = w.failure();
    return std::move(w.bytes());
}

bool read_ragdolls(Reader& r, RagdollSaveState& state, const GameSaveLimits& limits) {
    std::uint32_t count{};
    if (!r.count(count, limits.maximumRuntimeEntries, "ragdoll")) return false;
    state.instances.resize(count);
    for (RagdollInstanceSaveState& g : state.instances) {
        std::uint8_t kind{}, facing{};
        std::uint32_t bodies{};
        if (!(r.u64(g.objectId) && r.u32(g.bodyCount) && r.u32(g.jointCount) && r.u8(kind) && r.f32(g.blendWeight) &&
              r.f32(g.blendTargetWeight) && r.f32(g.blendRatePerSecond) && r.f32(g.quietSeconds) && r.boolean(g.settled) &&
              read_pose(r, g.recoveryStart, limits) && read_pose(r, g.recoveryTarget, limits) && r.f32(g.recoveryElapsed) &&
              r.f32(g.recoveryDuration) && r.f32(g.resumePlaybackSpeed) && r.u8(facing) &&
              read_pose(r, g.activationPose, limits) && r.transform(g.activationObjectWorld) &&
              r.boolean(g.useContinuousCollision) && r.count(bodies, limits.maximumRuntimeEntries, "ragdoll body")))
            return false;
        if (kind > static_cast<std::uint8_t>(RagdollRuntimeState::Recovering)) return r.bad("invalid ragdoll state");
        if (facing > 2U) return r.bad("invalid ragdoll facing");
        g.state = static_cast<RagdollRuntimeState>(kind);
        if (facing != 0U) g.facing = static_cast<RagdollRecoveryFacing>(facing - 1U);
        g.bodies.resize(bodies);
        for (RigidBodyState& body : g.bodies) if (!read_body_state(r, body)) return false;
    }
    return true;
}

#if defined(DVE_ENABLE_CPU_HAIR)
void write_points(Writer& w, const std::vector<Float3>& points, const GameSaveLimits& limits) {
    w.count(points.size(), limits.maximumHairPoints, "hair point");
    for (const Float3 point : points) w.float3(point);
}

bool read_points(Reader& r, std::vector<Float3>& points, const GameSaveLimits& limits) {
    std::uint32_t count{};
    if (!r.count(count, limits.maximumHairPoints, "hair point")) return false;
    points.resize(count);
    for (Float3& point : points) if (!r.float3(point)) return false;
    return true;
}

std::vector<std::byte> write_hair(const CpuHairSaveState& state, const GameSaveLimits& limits, std::string* failure) {
    Writer w(limits);
    w.count(state.owners.size(), limits.maximumRuntimeEntries, "hair instance");
    for (const CpuHairOwnerSaveState& owner : state.owners) {
        const CpuHairDynamicState& h = owner.state;
        w.u64(owner.owner); w.u64(h.assetHash); w.boolean(h.running); w.boolean(h.visible); w.float3(h.gravity);
        w.float3(h.windVelocity); w.transform(h.rootTransform); w.transform(h.pendingRootTransform);
        w.transform(h.previousRootTransform); w.f32(h.accumulatorSeconds); w.u64(h.simulationFrame);
        write_points(w, h.positions, limits); write_points(w, h.previousPositions, limits); write_points(w, h.velocities, limits);
        w.count(h.sleeping.size(), limits.maximumHairPoints, "hair guide");
        for (std::size_t i = 0; i < h.sleeping.size(); ++i) w.u8(h.sleeping[i]);
        w.count(h.sleepCounters.size(), limits.maximumHairPoints, "hair guide");
        for (const std::uint32_t counter : h.sleepCounters) w.u32(counter);
        write_points(w, h.rootTargetOverrides, limits);
        w.count(h.hasRootTargetOverride.size(), limits.maximumHairPoints, "hair guide");
        for (const std::uint8_t flag : h.hasRootTargetOverride) w.u8(flag);
    }
    if (w.failed() && failure) *failure = w.failure();
    return std::move(w.bytes());
}

bool read_hair(Reader& r, CpuHairSaveState& state, const GameSaveLimits& limits) {
    std::uint32_t count{};
    if (!r.count(count, limits.maximumRuntimeEntries, "hair instance")) return false;
    state.owners.resize(count);
    for (CpuHairOwnerSaveState& owner : state.owners) {
        CpuHairDynamicState& h = owner.state;
        std::uint32_t entries{};
        if (!(r.u64(owner.owner) && r.u64(h.assetHash) && r.boolean(h.running) && r.boolean(h.visible) &&
              r.float3(h.gravity) && r.float3(h.windVelocity) && r.transform(h.rootTransform) &&
              r.transform(h.pendingRootTransform) && r.transform(h.previousRootTransform) && r.f32(h.accumulatorSeconds) &&
              r.u64(h.simulationFrame) && read_points(r, h.positions, limits) && read_points(r, h.previousPositions, limits) &&
              read_points(r, h.velocities, limits) && r.count(entries, limits.maximumHairPoints, "hair guide")))
            return false;
        h.sleeping.resize(entries);
        for (std::uint8_t& flag : h.sleeping) if (!r.u8(flag)) return false;
        if (!r.count(entries, limits.maximumHairPoints, "hair guide")) return false;
        h.sleepCounters.resize(entries);
        for (std::uint32_t& counter : h.sleepCounters) if (!r.u32(counter)) return false;
        if (!(read_points(r, h.rootTargetOverrides, limits) && r.count(entries, limits.maximumHairPoints, "hair guide")))
            return false;
        h.hasRootTargetOverride.resize(entries);
        for (std::uint8_t& flag : h.hasRootTargetOverride) if (!r.u8(flag)) return false;
    }
    return true;
}
#endif

// v1 -> v2: v2 only adds optional sections, so a v1 document is a valid v2 document once
// its version is bumped. The step still checks that the v1 shape is what we expect (no
// engine section that v1 did not define), so a mislabelled document is refused here.
bool migrate_v1_to_v2(SaveGameDocument& document, std::string* error) {
    for (const std::string_view required : {kMetaSection, kWorldSection, kVoxelSection, kPhysicsSection}) {
        if (!document.sections.contains(required)) {
            if (error) *error = "v1 save is missing section '" + std::string(required) + "'";
            return false;
        }
    }
    for (const auto& [name, bytes] : document.sections) {
        (void)bytes;
        if (name.starts_with(kReservedPrefix) && name != kMetaSection && name != kWorldSection &&
            name != kVoxelSection && name != kPhysicsSection && name != kScriptSection) {
            if (error) *error = "v1 save has an engine section '" + name + "' that v1 did not define";
            return false;
        }
    }
    document.schemaVersion = 2U;
    return true;
}

} // namespace

[[nodiscard]] std::uint64_t material_entry_limit(
    const GameSaveLimits& limits, std::uint32_t factor = 1U) noexcept {
    return static_cast<std::uint64_t>(limits.maximumObjects) *
           static_cast<std::uint64_t>(limits.maximumMaterialsPerObject) *
           static_cast<std::uint64_t>(factor);
}

GameSaveRuntimeState capture_game_runtime_state(const GameWorld& world) {
    GameSaveRuntimeState state;
    state.gameplay = world.gameplay().capture_save_state();
    state.cameras = world.cameras().serialize_state();
    state.animation = world.animation().capture_save_state();
    state.animationControllers = world.animation_controllers().capture_save_state();
    state.controlRigs = world.control_rigs().capture_save_state();
    state.ragdolls = world.ragdolls().capture_save_state();
#if defined(DVE_ENABLE_CPU_HAIR)
    state.hair = world.cpu_hair().capture_save_state();
#endif
    return state;
}

bool restore_game_runtime_state(
    GameWorld& world, const GameSaveRuntimeState& state, GameSaveRuntimeReport* report, std::string* error) {
    GameSaveRuntimeReport local;
    if (state.gameplay) {
        std::string gameplayError;
        if (!world.gameplay().restore_save_state(*state.gameplay, &gameplayError)) {
            if (error) *error = "could not restore characters/triggers: " + gameplayError;
            if (report) *report = std::move(local);
            return false;
        }
        local.gameplayRestored = true;
    }
    if (state.animation) local.animationsRestored = world.animation().restore_save_state(*state.animation, &local.warnings);
    if (state.animationControllers)
        local.controllersRestored = world.animation_controllers().restore_save_state(*state.animationControllers, &local.warnings);
    if (state.controlRigs) local.controlRigsRestored = world.control_rigs().restore_save_state(*state.controlRigs, &local.warnings);
    if (state.ragdolls) local.ragdollsRestored = world.ragdolls().restore_save_state(*state.ragdolls, &local.warnings);
#if defined(DVE_ENABLE_CPU_HAIR)
    if (state.hair) local.hairRestored = world.cpu_hair().restore_save_state(*state.hair, &local.warnings);
#endif
    if (state.cameras) {
        std::string cameraError;
        if (world.cameras().restore_state(*state.cameras, &cameraError)) local.camerasRestored = true;
        else local.warnings.push_back("cameras: " + cameraError);
    }
    if (report) *report = std::move(local);
    return true;
}

std::uint64_t game_save_content_hash(std::span<const std::byte> bytes) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const std::byte value : bytes) {
        hash ^= std::to_integer<std::uint8_t>(value);
        hash *= 1099511628211ULL;
    }
    return hash;
}

GameSaveCodec::GameSaveCodec(GameSaveSourceReader sources, GameSaveLimits limits)
    : sources_(std::move(sources)), limits_(limits),
      store_(kGameSaveSchemaVersion, SaveGameLimits{limits.maximumFileBytes, 64U + limits.maximumGameSections, 256U,
                                                    limits.maximumFileBytes}) {
    std::string ignored;
    (void)store_.register_migration(1U, migrate_v1_to_v2, &ignored);
    (void)store_.register_migration(2U, [](SaveGameDocument& document, std::string*) {
        // Legacy float schedules are converted once by restore_save_state. The optional
        // section is absent, so no inferred tick values can override the legacy data.
        document.schemaVersion = 3U;
        return true;
    }, &ignored);
    (void)store_.register_migration(3U, [](SaveGameDocument& document,std::string*) {
        // Legacy grids have unit axes; the new optional section is absent.
        document.schemaVersion=4U; return true;
    }, &ignored);
    (void)store_.register_migration(4U, [](SaveGameDocument& document, std::string*) {
        // Materials before v5 have no optics; the optional dve.material_optics section is absent.
        document.schemaVersion = 5U;
        return true;
    }, &ignored);
}

bool GameSaveCodec::register_migration(std::uint32_t fromVersion, SaveGameMigration migration, std::string* error) {
    return store_.register_migration(fromVersion, std::move(migration), error);
}

std::optional<SaveGameDocument> GameSaveCodec::to_document(
    const GameSaveData& data, GameSaveStats* stats, std::string* error) const {
    GameSaveStats local;
    const GameWorldSaveState& world = data.world;
    if (world.objects.size() > limits_.maximumObjects)
        return fail(error, "the world has " + std::to_string(world.objects.size()) + " objects, over the save limit of " +
                               std::to_string(limits_.maximumObjects)), std::nullopt;
    if (data.scriptState && data.scriptState->size() > limits_.maximumScriptStateBytes)
        return fail(error, "script state is " + std::to_string(data.scriptState->size()) + " bytes, over the save limit"),
               std::nullopt;
    if (data.gameSections.size() > limits_.maximumGameSections) return fail(error, "too many game save sections"), std::nullopt;
    for (const auto& [name, bytes] : data.gameSections) {
        (void)bytes;
        if (name.empty() || name.size() > 64U || name.starts_with(kReservedPrefix))
            return fail(error, "invalid game save section name '" + name + "' (1-64 bytes, not starting with 'dve.')"),
                   std::nullopt;
    }

    SourceCache sources(sources_, limits_);
    Writer meta(limits_), objects(limits_), voxels(limits_), physics(limits_);
    std::set<GameObjectId> inlineMaterials;   // objects whose material table is written inline
    // A from-source table with optics needs its v1.4 DVOX source, which pre-optics builds cannot
    // read: such a save stays at version 5 even with no optics section.
    bool sourceOptics = false;

    meta.string(kVersionString);
    meta.string(data.metadata.gameName);
    meta.string(data.metadata.gameVersion);
    meta.string(data.metadata.scenePath);
    meta.u64(data.metadata.tickCount);
    meta.u64(data.metadata.worldStateHash);
    meta.count(data.metadata.info.size(), 256U, "metadata entry");
    for (const auto& [key, value] : data.metadata.info) { meta.string(key); meta.string(value); }

    objects.u64(world.nextObjectId);
    objects.u64(world.nextPoolId);
    objects.u64(world.nextTimerId);
    objects.f32(world.elapsedSeconds);
    objects.count(world.objects.size(), limits_.maximumObjects, "object");
    std::size_t voxelObjects = 0U;
    std::size_t bodies = 0U;
    std::uint64_t totalBricks = 0U;
    for (const GameWorldObjectState& object : world.objects) {
        if (object.kind == GameGeometryKind::Voxel) ++voxelObjects;
        if (object.hasBody) ++bodies;
    }
    voxels.count(voxelObjects, limits_.maximumObjects, "voxel object");
    physics.count(bodies, limits_.maximumObjects, "body");
    for (const GameWorldObjectState& object : world.objects) {
        const std::string label = "object " + std::to_string(object.id) + " ('" + object.name + "')";
        if (object.kind != GameGeometryKind::Marker && object.kind != GameGeometryKind::Voxel &&
            object.kind != GameGeometryKind::Polygon)
            return fail(error, label + " has an unsupported geometry kind"), std::nullopt;
        if (object.kind == GameGeometryKind::Polygon && !object.source)
            return fail(error, label + " is a polygon object without a source asset; it cannot be saved"), std::nullopt;
        objects.u64(object.id);
        objects.string(object.name);
        objects.count(object.tags.size(), limits_.maximumTagsPerObject, "tag");
        for (const auto& tag : object.tags) objects.string(tag);
        objects.count(object.groups.size(), limits_.maximumTagsPerObject, "group");
        for (const auto& group : object.groups) objects.string(group);
        objects.u32(object.layer);
        objects.count(object.components.size(), limits_.maximumComponentsPerObject, "component");
        for (const Component& component : object.components) write_component(objects, component, limits_);
        std::uint8_t flags = 0U;
        if (object.dynamic) flags |= kFlagDynamic;
        if (object.structural) flags |= kFlagStructural;
        if (object.visualOnly) flags |= kFlagVisualOnly;
        if (object.hasBody) flags |= kFlagHasBody;
        if (object.enabled) flags |= kFlagEnabled;
        objects.u8(flags);
        objects.u8(static_cast<std::uint8_t>(object.kind));
        objects.boolean(object.attachment.has_value());
        if (object.attachment) {
            objects.u64(object.attachment->parent);
            objects.transform(object.attachment->localTransform);
            objects.string(object.attachment->socket);
            objects.boolean(object.attachment->inheritPosition);
            objects.boolean(object.attachment->inheritRotation);
        }
        objects.transform(object.authoredTransform);
        objects.f32(object.voxelSizeMeters);
        objects.boolean(object.source.has_value());
        if (object.source) {
            objects.string(object.source->path);
            objects.u64(object.source->contentHash);
            objects.boolean(object.source->derived);
        }
        objects.boolean(object.pool.has_value());
        if (object.pool) objects.u64(*object.pool);
        // Density table (256 x u16): run-length encoded as u32 runs x {u8 length-1, u16 units}.
        {
            std::vector<std::pair<std::uint8_t, std::uint16_t>> runs;
            for (std::size_t i = 0; i < object.densityUnits.size();) {
                std::size_t j = i + 1U;
                while (j < object.densityUnits.size() && object.densityUnits[j] == object.densityUnits[i]) ++j;
                runs.emplace_back(static_cast<std::uint8_t>(j - i - 1U), object.densityUnits[i]);
                i = j;
            }
            objects.u32(static_cast<std::uint32_t>(runs.size()));
            for (const auto& [length, units] : runs) { objects.u8(length); objects.u16(units); }
        }
        objects.f64(object.densityQuantumKilogramsPerCubicMeter);

        // Material table: from the source when identical, else inline.
        const DecodedSource* decoded = nullptr;
        if (object.source) {
            std::string sourceError;
            decoded = sources.get(*object.source, &sourceError);
            if (!decoded) return fail(error, label + ": " + sourceError), std::nullopt;
        }
        const std::vector<VoxelMaterialDefinition>* sourceMaterials =
            decoded && decoded->voxel ? &decoded->voxel->materials : nullptr;
        if (object.kind == GameGeometryKind::Voxel && sourceMaterials &&
            material_bytes(*sourceMaterials) == material_bytes(object.materials)) {
            objects.u8(kMaterialsFromSource);   // optics included: restored from the source
            sourceOptics = sourceOptics || std::any_of(object.materials.begin(), object.materials.end(),
                                                       [](const VoxelMaterialDefinition& m) { return material_has_optics(m); });
        } else {
            inlineMaterials.insert(object.id);
            objects.u8(kMaterialsInline);
            objects.count(object.materials.size(), limits_.maximumMaterialsPerObject, "material");
            for (const auto& material : object.materials) write_material(objects, material);
        }

        if (object.kind == GameGeometryKind::Voxel) {
            ++local.voxelObjects;
            voxels.u64(object.id);
            voxels.u64(object.voxelObjectId);
            // Delta against the source when this object *is* the source asset (not a fragment)
            // and its brick storage still starts with the source's bricks in order.
            std::optional<std::vector<const GameWorldBrickState*>> delta;
            std::vector<GameWorldBrickState> sourceBricks;
            if (decoded && decoded->voxel && !object.source->derived &&
                decoded->voxel->object.id() == object.voxelObjectId) {
                sourceBricks = bricks_of(decoded->voxel->object);
                if (sourceBricks.size() <= object.bricks.size()) {
                    std::vector<const GameWorldBrickState*> changed;
                    bool prefix = true;
                    for (std::size_t i = 0; i < object.bricks.size() && prefix; ++i) {
                        if (i < sourceBricks.size()) {
                            if (object.bricks[i].key != sourceBricks[i].key) prefix = false;
                            else if (!same_brick(object.bricks[i], sourceBricks[i])) changed.push_back(&object.bricks[i]);
                        } else {
                            changed.push_back(&object.bricks[i]);
                        }
                    }
                    if (prefix) delta = std::move(changed);
                }
            }
            if (delta) {
                voxels.u8(kVoxelsDelta);
                voxels.u32(static_cast<std::uint32_t>(sourceBricks.size()));
                voxels.u32(static_cast<std::uint32_t>(delta->size()));
                // Each record carries its storage index so new bricks keep their order.
                for (const GameWorldBrickState* brick : *delta) {
                    voxels.u32(static_cast<std::uint32_t>(brick - object.bricks.data()));
                    write_brick(voxels, *brick);
                }
                ++local.deltaObjects;
                local.deltaBricks += delta->size();
                local.unchangedBricks += object.bricks.size() - delta->size();
                totalBricks += object.bricks.size();
            } else {
                voxels.u8(kVoxelsFull);
                voxels.u32(static_cast<std::uint32_t>(object.bricks.size()));
                for (const GameWorldBrickState& brick : object.bricks) write_brick(voxels, brick);
                ++local.fullObjects;
                local.fullBricks += object.bricks.size();
                totalBricks += object.bricks.size();
            }
        }
        if (object.hasBody) {
            physics.u64(object.id);
            physics.transform(object.body.previousTransform);
            physics.transform(object.body.currentTransform);
            physics.float3(object.body.linearVelocity);
            physics.float3(object.body.angularVelocity);
            physics.boolean(object.body.sleeping);
            physics.float3(object.localCenterOfMassMeters);
        }
    }
    if (totalBricks > limits_.maximumTotalBricks)
        return fail(error, "the world has " + std::to_string(totalBricks) + " voxel bricks, over the save limit of " +
                               std::to_string(limits_.maximumTotalBricks)), std::nullopt;
    objects.count(world.timers.size(), limits_.maximumTimers, "timer");
    for (const GameWorldTimerState& timer : world.timers) {
        objects.u64(timer.id); objects.f32(timer.fireAtSeconds); objects.f32(timer.intervalSeconds);
    }
    objects.count(world.pools.size(), limits_.maximumPools, "pool");
    for (const GameWorldPoolState& pool : world.pools) {
        objects.u64(pool.id); objects.string(pool.name); objects.u64(pool.capacity);
        objects.count(pool.freeIds.size(), limits_.maximumObjects, "pool slot");
        for (const GameObjectId id : pool.freeIds) objects.u64(id);
    }
    for (const Writer* writer : {&meta, &objects, &voxels, &physics}) {
        if (writer->failed()) return fail(error, writer->failure()), std::nullopt;
    }

    SaveGameDocument document;
    document.schemaVersion = kGameSaveSchemaVersion;
    document.sequence = data.metadata.tickCount;
    document.sections.emplace(std::string(kMetaSection), std::move(meta.bytes()));
    document.sections.emplace(std::string(kWorldSection), std::move(objects.bytes()));
    document.sections.emplace(std::string(kVoxelSection), std::move(voxels.bytes()));
    document.sections.emplace(std::string(kPhysicsSection), std::move(physics.bytes()));
    Writer axes(limits_);
    axes.count(world.objects.size(),limits_.maximumObjects,"axis scale");
    for (const auto& object:world.objects) {
        if (!valid_voxel_metric(object.voxelScale)) return fail(error,"invalid object axis scale"),std::nullopt;
        axes.u64(object.id); axes.float3(object.voxelScale);
    }
    if (axes.failed()) return fail(error,axes.failure()),std::nullopt;
    document.sections.emplace(std::string(kAxisSection),std::move(axes.bytes()));
    {
        // Inline materials with optics. From-source tables carry theirs in the source asset, so
        // they get no entries (many copies of one source would otherwise repeat them all).
        std::vector<std::tuple<GameObjectId, std::uint32_t, const VoxelMaterialDefinition*>> optics;
        for (const auto& object : world.objects) {
            if (!inlineMaterials.contains(object.id)) continue;
            for (std::size_t i = 0; i < object.materials.size(); ++i)
                if (material_has_optics(object.materials[i])) {
                    if (!material_optics_valid(object.materials[i])) return fail(error, "invalid material optics"), std::nullopt;
                    optics.emplace_back(object.id, static_cast<std::uint32_t>(i), &object.materials[i]);
                }
        }
        if (!optics.empty()) {
            Writer w(limits_);
            w.count(optics.size(), material_entry_limit(limits_), "material optics");
            for (const auto& [id, index, material] : optics) { w.u64(id); w.u32(index); write_material_optics(w, *material); }
            if (w.failed()) return fail(error, w.failure()), std::nullopt;
            document.sections.emplace(std::string(kMaterialOpticsSection), std::move(w.bytes()));
            const auto shaped = std::count_if(optics.begin(), optics.end(), [](const auto& entry) {
                return material_has_transmission_anisotropy(*std::get<2>(entry));
            });
            if (shaped > 0) {
                Writer shape(limits_);
                shape.count(static_cast<std::size_t>(shaped), limits_.maximumObjects * limits_.maximumMaterialsPerObject, "transmission anisotropy");
                for (const auto& [id, index, material] : optics) {
                    if (!material_has_transmission_anisotropy(*material)) continue;
                    shape.u64(id);
                    shape.u32(index);
                    shape.f32(material->transmissionAnisotropy);
                    shape.f32(material->transmissionRotationDegrees);
                }
                if (shape.failed()) return fail(error, shape.failure()), std::nullopt;
                document.sections.emplace(std::string(kMaterialTransmissionShape), std::move(shape.bytes()));
            }
        } else if (!sourceOptics) {
            document.schemaVersion = kGameSaveSchemaVersionWithoutOptics;   // readable by older builds
        }
    }
    {
        // Inline materials with sheen. From-source tables carry theirs in the source asset.
        std::vector<std::tuple<GameObjectId, std::uint32_t, const VoxelMaterialDefinition*>> sheen;
        for (const auto& object : world.objects) {
            if (!inlineMaterials.contains(object.id)) continue;
            for (std::size_t i = 0; i < object.materials.size(); ++i)
                if (material_has_sheen(object.materials[i])) {
                    if (!material_sheen_valid(object.materials[i])) return fail(error, "invalid material sheen"), std::nullopt;
                    sheen.emplace_back(object.id, static_cast<std::uint32_t>(i), &object.materials[i]);
                }
        }
        if (!sheen.empty()) {
            Writer w(limits_);
            w.count(sheen.size(), material_entry_limit(limits_), "material sheen");
            for (const auto& [id, index, material] : sheen) { w.u64(id); w.u32(index); w.float3(material->sheenColor); w.f32(material->sheenRoughness); }
            if (w.failed()) return fail(error, w.failure()), std::nullopt;
            document.sections.emplace(std::string(kMaterialSheenSection), std::move(w.bytes()));
        }
    }
    {
        // Inline materials with iridescence. From-source tables carry theirs in the source asset.
        std::vector<std::tuple<GameObjectId, std::uint32_t, const VoxelMaterialDefinition*>> iridescent;
        for (const auto& object : world.objects) {
            if (!inlineMaterials.contains(object.id)) continue;
            for (std::size_t i = 0; i < object.materials.size(); ++i)
                if (material_has_iridescence(object.materials[i])) {
                    if (!material_iridescence_valid(object.materials[i])) return fail(error, "invalid material iridescence"), std::nullopt;
                    iridescent.emplace_back(object.id, static_cast<std::uint32_t>(i), &object.materials[i]);
                }
        }
        if (!iridescent.empty()) {
            Writer w(limits_);
            w.count(iridescent.size(), material_entry_limit(limits_), "material iridescence");
            for (const auto& [id, index, material] : iridescent) { w.u64(id); w.u32(index); w.f32(material->iridescence); w.f32(material->iridescenceIor); w.f32(material->iridescenceThicknessNm); }
            if (w.failed()) return fail(error, w.failure()), std::nullopt;
            document.sections.emplace(std::string(kMaterialIridescenceSection), std::move(w.bytes()));
        }
    }
    {
        // Inline materials with wear. From-source tables carry theirs in the source asset.
        std::vector<std::tuple<GameObjectId, std::uint32_t, const VoxelMaterialDefinition*>> worn;
        for (const auto& object : world.objects) {
            if (!inlineMaterials.contains(object.id)) continue;
            for (std::size_t i = 0; i < object.materials.size(); ++i)
                if (material_has_wear(object.materials[i])) {
                    if (!surface_wear_valid(object.materials[i].wear)) return fail(error, "invalid material wear"), std::nullopt;
                    worn.emplace_back(object.id, static_cast<std::uint32_t>(i), &object.materials[i]);
                }
        }
        if (!worn.empty()) {
            Writer w(limits_);
            w.count(worn.size(), material_entry_limit(limits_), "material wear");
            for (const auto& [id, index, material] : worn) { w.u64(id); w.u32(index); for (const float v : surface_wear_values(material->wear)) w.f32(v); }
            if (w.failed()) return fail(error, w.failure()), std::nullopt;
            document.sections.emplace(std::string(kMaterialWearSection), std::move(w.bytes()));
        }
    }
    {
        std::vector<const GameWorldObjectState*> rigs;
        for (const auto& object : world.objects) if (object.rigState) rigs.push_back(&object);
        if (!rigs.empty()) {
            Writer w(limits_);
            w.count(rigs.size(), limits_.maximumObjects, "rigged object");
            for (const GameWorldObjectState* object : rigs) { w.u64(object->id); write_rig_state(w, *object->rigState, limits_); }
            if (w.failed()) return fail(error, w.failure()), std::nullopt;
            document.sections.emplace(std::string(kRigSection), std::move(w.bytes()));
        }
    }
    {
        // Inline materials with normal maps: each distinct image once, then the references.
        std::vector<const VoxelNormalMap*> images;
        std::vector<std::tuple<GameObjectId, std::uint32_t, std::uint32_t, const VoxelMaterialDefinition*>> uses;
        for (const auto& object : world.objects)
            for (std::size_t i = 0; i < object.materials.size(); ++i) {
                const VoxelMaterialDefinition& m = object.materials[i];
                if (!material_has_normal_map(m)) continue;
                if (!material_normal_map_valid(m)) return fail(error, "invalid material normal map"), std::nullopt;
                std::uint32_t image = 0U;
                while (image < images.size() && images[image] != m.normalMap.get() &&
                       (images[image]->contentHash != m.normalMap->contentHash || images[image]->rgba8 != m.normalMap->rgba8 ||
                        images[image]->width != m.normalMap->width))
                    ++image;
                if (image == images.size()) images.push_back(m.normalMap.get());
                uses.emplace_back(object.id, static_cast<std::uint32_t>(i), image, &m);
            }
        if (!uses.empty()) {
            Writer w(limits_);
            w.count(images.size(), material_entry_limit(limits_), "normal map image");
            for (const VoxelNormalMap* map : images) {
                w.string(map->name); w.u32(map->width); w.u32(map->height);
                for (const std::uint8_t b : map->rgba8) w.u8(b);
            }
            w.count(uses.size(), material_entry_limit(limits_), "material normal map");
            for (const auto& [id, index, image, material] : uses) {
                w.u64(id); w.u32(index); w.u32(image);
                w.f32(material->normalMapTileMeters); w.f32(material->normalMapStrength); w.f32(material->normalMapSharpness);
            }
            if (w.failed()) return fail(error, w.failure()), std::nullopt;
            document.sections.emplace(std::string(kMaterialNormalMapSection), std::move(w.bytes()));
        }
    }
    {
        // Inline texture sets: each distinct image once (with its role), then per material the four
        // slots (image index or none) and the projection.
        std::vector<const VoxelNormalMap*> images;
        struct Use { GameObjectId id; std::uint32_t index; std::uint32_t slot[4]; const VoxelMaterialDefinition* material; };
        std::vector<Use> uses;
        const auto image_index = [&](const VoxelNormalMap* map) -> std::uint32_t {
            if (!map) return 0xFFFFFFFFU;
            for (std::uint32_t k = 0; k < images.size(); ++k)
                if (images[k] == map || (images[k]->contentHash == map->contentHash && images[k]->role == map->role &&
                                         images[k]->width == map->width && images[k]->rgba8 == map->rgba8))
                    return k;
            images.push_back(map);
            return static_cast<std::uint32_t>(images.size() - 1U);
        };
        for (const auto& object : world.objects)
            for (std::size_t i = 0; i < object.materials.size(); ++i) {
                const VoxelMaterialDefinition& m = object.materials[i];
                if (!material_has_textures(m)) continue;
                if (!material_textures_valid(m)) return fail(error, "invalid material texture set"), std::nullopt;
                uses.push_back({object.id, static_cast<std::uint32_t>(i),
                                {image_index(m.baseColorMap.get()), image_index(m.ormMap.get()), image_index(m.heightMap.get()),
                                 image_index(m.emissiveMap.get())},
                                &m});
            }
        if (!uses.empty()) {
            Writer w(limits_);
            w.count(images.size(), material_entry_limit(limits_, 4U), "texture image");
            for (const VoxelNormalMap* map : images) {
                w.string(map->name); w.u8(map->role); w.u32(map->width); w.u32(map->height);
                for (const std::uint8_t b : map->rgba8) w.u8(b);
            }
            w.count(uses.size(), material_entry_limit(limits_), "material texture set");
            for (const Use& use : uses) {
                w.u64(use.id); w.u32(use.index);
                for (const std::uint32_t slot : use.slot) w.u32(slot);
                w.f32(use.material->textureTileMeters); w.f32(use.material->textureSharpness);
            }
            if (w.failed()) return fail(error, w.failure()), std::nullopt;
            document.sections.emplace(std::string(kMaterialTextureSection), std::move(w.bytes()));
        }
    }
    {
        // Displacement settings of inline materials.
        Writer w(limits_);
        std::uint32_t count = 0U;
        for (const auto& object : world.objects)
            for (const VoxelMaterialDefinition& m : object.materials) count += material_has_displacement_settings(m) ? 1U : 0U;
        if (count != 0U) {
            w.count(count, material_entry_limit(limits_), "material displacement");
            for (const auto& object : world.objects)
                for (std::size_t i = 0; i < object.materials.size(); ++i) {
                    const VoxelMaterialDefinition& m = object.materials[i];
                    if (!material_has_displacement_settings(m)) continue;
                    if (!material_displacement_settings_valid(m)) return fail(error, "invalid material displacement"), std::nullopt;
                    w.u64(object.id); w.u32(static_cast<std::uint32_t>(i)); w.f32(m.displacementDepthMeters); w.u8(m.displacementMode);
                }
            if (w.failed()) return fail(error, w.failure()), std::nullopt;
            document.sections.emplace(std::string(kMaterialDisplacementSection), std::move(w.bytes()));
        }
    }
    {
        // Layer rules and texture anti-tiling of inline materials.
        Writer w(limits_);
        std::uint32_t count = 0U;
        for (const auto& object : world.objects)
            for (const VoxelMaterialDefinition& m : object.materials) count += material_has_rules(m) ? 1U : 0U;
        if (count != 0U) {
            w.count(count, material_entry_limit(limits_), "material rules");
            for (const auto& object : world.objects)
                for (std::size_t i = 0; i < object.materials.size(); ++i) {
                    const VoxelMaterialDefinition& m = object.materials[i];
                    if (!material_has_rules(m)) continue;
                    if (!material_rules_valid(m)) return fail(error, "invalid material rules"), std::nullopt;
                    w.u64(object.id); w.u32(static_cast<std::uint32_t>(i)); w.f32(m.textureAntiTiling);
                    w.u8(static_cast<std::uint8_t>(m.layers.size()));
                    for (const VoxelMaterialLayer& layer : m.layers) {
                        w.boolean(layer.rules.enabled);
                        if (!layer.rules.enabled) continue;
                        w.u32(layer.rules.seed);
                        for (const float v : material_layer_rule_values(layer.rules)) w.f32(v);
                    }
                }
            if (w.failed()) return fail(error, w.failure()), std::nullopt;
            document.sections.emplace(std::string(kMaterialRulesSection), std::move(w.bytes()));
        }
    }
    if (world.ground) {
        Writer w(limits_);
        const auto& g=*world.ground;
        w.u8(1);
        w.u64(g.now_); w.u64(world.groundOffset); w.boolean(world.groundOverride);
        for (float x : world.groundFinish) w.f32(x);
        w.f32(world.groundBlend);
        const auto point=[&](Float3 p){ w.f32(p.x); w.f32(p.y); w.f32(p.z); };
        point(world.groundSeam);
        const auto weather=[&](const GroundWeatherSegment& s) {
            w.u64(s.startSecond); w.u8(s.rain); w.u8(s.snowfall);
            w.u8(std::bit_cast<std::uint8_t>(s.airCelsius)); w.u8(s.sun);
        };
        const auto& t=world.transition;
        w.boolean(t.active); w.f32(t.elapsed); w.f32(t.duration);
        weather(t.from); weather(t.target); weather(t.current);
        w.count(g.weather_.size(),g.settings_.maximumWeatherSegments,"ground weather");
        for (const auto& s : g.weather_) weather(s);
        w.count(g.index_.size(),g.settings_.maximumPages,"ground pages");
        for (const auto& page : g.pages_) {
            const auto& key=page.key;
            if (!key.objectId || !g.index_.contains(key)) continue;
            w.u64(key.objectId); w.i32(key.brick.x); w.i32(key.brick.y); w.i32(key.brick.z);
            w.u8(key.face); w.u32(page.lastTouch); point(page.worldCenter);
            w.count(page.cells.size(),512,"ground cells");
            for (const auto& c : page.cells) {
                w.u16(c.local); w.u8(c.material); w.u8(c.flags); w.u16(c.traffic);
                w.u8(std::bit_cast<std::uint8_t>(c.headX)); w.u8(std::bit_cast<std::uint8_t>(c.headY));
                w.u16(c.film); w.u16(c.soak); w.u16(c.compaction); w.u8(c.snow); w.u8(c.snowClock);
                w.u16(c.snowDepthMm); w.u32(c.lastSecond);
                w.boolean(c.tile!=0xffffU);
                if (c.tile!=0xffffU) {
                    for (auto x:g.tiles_[c.tile].sink) w.u8(x);
                    for (auto x:g.tiles_[c.tile].rim) w.u8(x);
                }
            }
        }
        if (w.failed()) return fail(error,w.failure()),std::nullopt;
        document.sections.emplace(std::string(kGroundSection),std::move(w.bytes()));
    }
    if (!world.surfaceMarks.empty() || world.nextSurfaceMarkSeed != 1U || !(world.surfaceMarkSettings == SurfaceMarkSettings{})) {
        // Damage marks: settings, seed counter, then every mark (oldest first).
        const SurfaceMarkSettings& settings = world.surfaceMarkSettings;
        if (!surface_mark_settings_valid(settings)) return fail(error, "invalid surface mark settings"), std::nullopt;
        Writer w(limits_);
        w.boolean(settings.enabled);
        w.f32(settings.exposure); w.f32(settings.scorch); w.f32(settings.cracks); w.f32(settings.reachScale); w.f32(settings.crackReach);
        w.u32(static_cast<std::uint32_t>(settings.maximumMarks));
        w.u32(world.nextSurfaceMarkSeed);
        w.count(world.surfaceMarks.size(), 65536U, "surface mark");
        for (const SurfaceMark& m : world.surfaceMarks) {
            if (!surface_mark_valid(m)) return fail(error, "invalid surface mark"), std::nullopt;
            w.u64(m.objectId); w.float3(m.centerMeters);
            w.f32(m.radiusMeters); w.f32(m.exposure); w.f32(m.scorch); w.f32(m.cracks); w.f32(m.reachScale); w.f32(m.crackReach);
            w.u32(m.seed);
        }
        if (w.failed()) return fail(error, w.failure()), std::nullopt;
        document.sections.emplace(std::string(kSurfaceMarksSection), std::move(w.bytes()));
    }
    {
        Writer w(limits_);std::uint32_t count=0;
        for(const auto& object:world.objects)for(const auto& m:object.materials)if(m.surfaceDetail.pattern!=SurfacePattern::NoPattern)++count;
        if(count){w.u32(count);for(const auto& object:world.objects)for(std::size_t i=0;i<object.materials.size();++i){const auto& d=object.materials[i].surfaceDetail;if(d.pattern==SurfacePattern::NoPattern)continue;
            if(!material_surface_detail_valid(d))return fail(error,"invalid surface-detail settings"),std::nullopt;
            w.u64(object.id);w.u32(static_cast<std::uint32_t>(i));w.u8(static_cast<std::uint8_t>(d.pattern));w.u8(static_cast<std::uint8_t>(d.space));w.u32(d.seed);for(float v:surface_detail_values(d))w.f32(v);}
            if(w.failed())return fail(error,w.failure()),std::nullopt;
            document.sections.emplace(std::string(kMaterialSurfaceDetailSection),std::move(w.bytes()));
        }
    }
    if (world.integerClock) {
        Writer clock(limits_);
        clock.u64(world.tickCount); clock.f32(world.fixedDeltaSeconds);
        clock.count(world.timers.size(), limits_.maximumTimers, "clock timer");
        for (const auto& timer : world.timers) {
            clock.u64(timer.id); clock.u64(timer.fireAtTick); clock.u64(timer.intervalTicks);
            clock.u64(timer.intervalNanoseconds); clock.u64(timer.originTick); clock.u64(timer.releaseIndex);
        }
        clock.u64(world.nextDestructionId); clock.u32(world.destructionUnitsPerTick);
        clock.count(world.pendingDestruction.size(), 64U, "pending destruction");
        for (const auto& pending : world.pendingDestruction) {
            clock.u64(pending.requestId); clock.u64(pending.objectId); clock.float3(pending.worldCenter);
            clock.f32(pending.radius); clock.float3(pending.localCenterVoxels);
            clock.f32(pending.localRadiusVoxels); clock.u64(pending.workUnits); clock.boolean(pending.stale);
        }
        clock.boolean(world.session.has_value());
        if (world.session) {
            const auto& session = *world.session;
            clock.u64(session.debrisLimit); clock.u64(session.nextDebrisSequence); clock.u64(session.rejectedDestruction);
            clock.count(session.debris.size(), limits_.maximumObjects, "debris");
            for (const auto& [id, sequence] : session.debris) { clock.u64(id); clock.u64(sequence); }
            clock.count(session.actions.size(), limits_.maximumRuntimeEntries, "input action");
            for (const auto& [name, value] : session.actions) { clock.string(name); clock.boolean(value); }
            clock.count(session.axes.size(), limits_.maximumRuntimeEntries, "input axis");
            for (const auto& [name, value] : session.axes) { clock.string(name); clock.f32(value); }
            clock.count(session.pendingLoads.size(), limits_.maximumObjects, "pending solver loads");
            for (const auto& [id, loads] : session.pendingLoads) {
                clock.u64(id); clock.float3(loads.force); clock.float3(loads.torque);
            }
        }
        if (clock.failed()) return fail(error, clock.failure()), std::nullopt;
        document.sections.emplace(std::string(kClockSection), std::move(clock.bytes()));
    }
    if (data.runtimes.gameplay && !data.runtimes.gameplay->pendingRootMotion.empty()) {
        Writer motion(limits_);
        motion.count(data.runtimes.gameplay->pendingRootMotion.size(), limits_.maximumRuntimeEntries, "root motion");
        for (const auto& [pawn, displacement] : data.runtimes.gameplay->pendingRootMotion) {
            motion.u64(pawn); motion.float3(displacement);
        }
        if (motion.failed()) return fail(error, motion.failure()), std::nullopt;
        document.sections.emplace(std::string(kRootMotionSection), std::move(motion.bytes()));
    }
    if (data.scriptState) document.sections.emplace(std::string(kScriptSection), *data.scriptState);
    {
        const GameSaveRuntimeState& runtimes = data.runtimes;
        std::string failure;
        if (runtimes.gameplay)
            document.sections.emplace(std::string(kGameplaySection), write_gameplay(*runtimes.gameplay, limits_, &failure));
        if (runtimes.cameras) {
            if (runtimes.cameras->size() > limits_.maximumScriptStateBytes) failure = "camera state is over the save limit";
            const auto* begin = reinterpret_cast<const std::byte*>(runtimes.cameras->data());
            document.sections.emplace(std::string(kCameraSection), std::vector<std::byte>(begin, begin + runtimes.cameras->size()));
        }
        if (runtimes.animation || runtimes.animationControllers || runtimes.controlRigs)
            document.sections.emplace(std::string(kAnimationSection), write_animation(runtimes, limits_, &failure));
        if (runtimes.ragdolls)
            document.sections.emplace(std::string(kRagdollSection), write_ragdolls(*runtimes.ragdolls, limits_, &failure));
#if defined(DVE_ENABLE_CPU_HAIR)
        if (runtimes.hair) document.sections.emplace(std::string(kHairSection), write_hair(*runtimes.hair, limits_, &failure));
#endif
        if (!failure.empty()) return fail(error, failure), std::nullopt;
    }
    for (const auto& [name, bytes] : data.gameSections) document.sections.emplace(name, bytes);
    local.objects = world.objects.size();
    std::uint64_t total = 8U + 4U + 8U + 4U + 8U;
    for (const auto& [name, bytes] : document.sections) {
        local.sectionBytes[name] = bytes.size();
        total += 4U + 8U + 8U + name.size() + bytes.size();
    }
    local.fileBytes = total;
    if (total > limits_.maximumFileBytes)
        return fail(error, "the save would be " + std::to_string(total) + " bytes, over the " +
                               std::to_string(limits_.maximumFileBytes) + "-byte limit"), std::nullopt;
    if (stats) *stats = std::move(local);
    return document;
}

std::optional<GameSaveData> GameSaveCodec::from_document(const SaveGameDocument& document, std::string* error) const {
    // Version 4 is version 5 without the optional optics section (see to_document).
    const bool withoutOptics = document.schemaVersion == kGameSaveSchemaVersionWithoutOptics &&
                               !document.sections.contains(kMaterialOpticsSection);
    if (document.schemaVersion != kGameSaveSchemaVersion && !withoutOptics)
        return fail(error, "save document is schema version " + std::to_string(document.schemaVersion) +
                               ", expected " + std::to_string(kGameSaveSchemaVersion)), std::nullopt;
    const auto section = [&](std::string_view name) -> const std::vector<std::byte>* {
        const auto it = document.sections.find(name);
        return it == document.sections.end() ? nullptr : &it->second;
    };
    for (const std::string_view required : {kMetaSection, kWorldSection, kVoxelSection, kPhysicsSection}) {
        if (!section(required)) return fail(error, "save is missing section '" + std::string(required) + "'"), std::nullopt;
    }
    GameSaveData data;
    const auto corrupt = [&](const Reader& reader) { return fail(error, reader.message()), std::nullopt; };

    {
        Reader r(*section(kMetaSection), kMetaSection, limits_);
        std::uint32_t entries{};
        if (!(r.string(data.metadata.engineVersion) && r.string(data.metadata.gameName) &&
              r.string(data.metadata.gameVersion) && r.string(data.metadata.scenePath) &&
              r.u64(data.metadata.tickCount) && r.u64(data.metadata.worldStateHash) && r.count(entries, 256U, "metadata entry")))
            return corrupt(r);
        for (std::uint32_t i = 0; i < entries; ++i) {
            std::string key, value;
            if (!(r.string(key) && r.string(value))) return corrupt(r);
            data.metadata.info[std::move(key)] = std::move(value);
        }
        if (!r.finish()) return corrupt(r);
    }

    SourceCache sources(sources_, limits_);
    GameWorldSaveState& world = data.world;
    std::map<GameObjectId, std::size_t> indexById;
    std::vector<bool> materialsFromSource;
    {
        Reader r(*section(kWorldSection), kWorldSection, limits_);
        std::uint32_t objectCount{};
        if (!(r.u64(world.nextObjectId) && r.u64(world.nextPoolId) && r.u64(world.nextTimerId) &&
              r.f32(world.elapsedSeconds) && r.count(objectCount, limits_.maximumObjects, "object")))
            return corrupt(r);
        world.objects.resize(objectCount);
        materialsFromSource.resize(objectCount);
        for (std::uint32_t index = 0; index < objectCount; ++index) {
            GameWorldObjectState& object = world.objects[index];
            std::uint32_t tags{}, groups{}, components{}, densityEntries{};
            std::uint8_t flags{}, kind{}, materialsMode{};
            bool hasAttachment{}, hasSource{}, hasPool{};
            if (!(r.u64(object.id) && r.string(object.name) && r.count(tags, limits_.maximumTagsPerObject, "tag")))
                return corrupt(r);
            object.tags.resize(tags);
            for (auto& tag : object.tags) if (!r.string(tag)) return corrupt(r);
            if (!r.count(groups, limits_.maximumTagsPerObject, "group")) return corrupt(r);
            object.groups.resize(groups);
            for (auto& group : object.groups) if (!r.string(group)) return corrupt(r);
            if (!(r.u32(object.layer) && r.count(components, limits_.maximumComponentsPerObject, "component")))
                return corrupt(r);
            object.components.resize(components);
            for (Component& component : object.components) if (!read_component(r, component, limits_)) return corrupt(r);
            if (!(r.u8(flags) && r.u8(kind) && r.boolean(hasAttachment))) return corrupt(r);
            if (flags > 0x1FU) { r.bad("unknown object flags"); return corrupt(r); }
            if (kind != static_cast<std::uint8_t>(GameGeometryKind::Marker) &&
                kind != static_cast<std::uint8_t>(GameGeometryKind::Voxel) &&
                kind != static_cast<std::uint8_t>(GameGeometryKind::Polygon)) { r.bad("unknown geometry kind"); return corrupt(r); }
            object.kind = static_cast<GameGeometryKind>(kind);
            object.dynamic = (flags & kFlagDynamic) != 0U;
            object.structural = (flags & kFlagStructural) != 0U;
            object.visualOnly = (flags & kFlagVisualOnly) != 0U;
            object.hasBody = (flags & kFlagHasBody) != 0U;
            object.enabled = (flags & kFlagEnabled) != 0U;
            if (hasAttachment) {
                GameObjectAttachment attachment;
                if (!(r.u64(attachment.parent) && r.transform(attachment.localTransform) && r.string(attachment.socket) &&
                      r.boolean(attachment.inheritPosition) && r.boolean(attachment.inheritRotation)))
                    return corrupt(r);
                object.attachment = std::move(attachment);
            }
            if (!(r.transform(object.authoredTransform) && r.f32(object.voxelSizeMeters) && r.boolean(hasSource)))
                return corrupt(r);
            if (hasSource) {
                GameObjectSource source;
                if (!(r.string(source.path) && r.u64(source.contentHash) && r.boolean(source.derived))) return corrupt(r);
                object.source = std::move(source);
            }
            if (!r.boolean(hasPool)) return corrupt(r);
            if (hasPool) {
                GameObjectPoolId pool{};
                if (!r.u64(pool)) return corrupt(r);
                object.pool = pool;
            }
            if (!r.count(densityEntries, 256U, "density run")) return corrupt(r);
            {
                std::size_t filled = 0U;
                for (std::uint32_t i = 0; i < densityEntries; ++i) {
                    std::uint8_t length{};
                    std::uint16_t units{};
                    if (!(r.u8(length) && r.u16(units))) return corrupt(r);
                    const std::size_t count = static_cast<std::size_t>(length) + 1U;
                    if (filled + count > object.densityUnits.size()) { r.bad("density runs overflow the table"); return corrupt(r); }
                    std::fill_n(object.densityUnits.begin() + static_cast<std::ptrdiff_t>(filled), count, units);
                    filled += count;
                }
                if (filled != object.densityUnits.size()) { r.bad("density runs do not cover the table"); return corrupt(r); }
            }
            if (!(r.f64(object.densityQuantumKilogramsPerCubicMeter) && r.u8(materialsMode))) return corrupt(r);
            if (materialsMode == kMaterialsFromSource) {
                if (!object.source) { r.bad("materials refer to a missing source"); return corrupt(r); }
                materialsFromSource[index] = true;
            } else if (materialsMode == kMaterialsInline) {
                std::uint32_t materials{};
                if (!r.count(materials, limits_.maximumMaterialsPerObject, "material")) return corrupt(r);
                object.materials.resize(materials);
                for (auto& material : object.materials) if (!read_material(r, material)) return corrupt(r);
            } else {
                r.bad("unknown material table mode");
                return corrupt(r);
            }
            if (!indexById.emplace(object.id, index).second) { r.bad("duplicate object id"); return corrupt(r); }
        }
        std::uint32_t timers{}, pools{};
        if (!r.count(timers, limits_.maximumTimers, "timer")) return corrupt(r);
        world.timers.resize(timers);
        for (auto& timer : world.timers)
            if (!(r.u64(timer.id) && r.f32(timer.fireAtSeconds) && r.f32(timer.intervalSeconds))) return corrupt(r);
        if (!r.count(pools, limits_.maximumPools, "pool")) return corrupt(r);
        world.pools.resize(pools);
        for (auto& pool : world.pools) {
            std::uint32_t slots{};
            if (!(r.u64(pool.id) && r.string(pool.name) && r.u64(pool.capacity) &&
                  r.count(slots, limits_.maximumObjects, "pool slot")))
                return corrupt(r);
            pool.freeIds.resize(slots);
            for (auto& id : pool.freeIds) if (!r.u64(id)) return corrupt(r);
        }
        if (!r.finish()) return corrupt(r);
    }

    if (const auto* bytes=section(kAxisSection)) {
        Reader r(*bytes,kAxisSection,limits_);
        std::uint32_t count{};
        if (!r.count(count,limits_.maximumObjects,"axis scale")) return corrupt(r);
        if (count!=world.objects.size()) return fail(error,"axis scale object count mismatch"),std::nullopt;
        std::set<GameObjectId> seen;
        for (std::uint32_t i=0;i<count;++i) {
            GameObjectId id{}; Float3 axes{};
            if (!(r.u64(id) && r.float3(axes))) return corrupt(r);
            const auto found=indexById.find(id);
            if (found==indexById.end() || !seen.insert(id).second || !valid_voxel_metric(axes))
                return fail(error,"invalid or duplicate axis scale object"),std::nullopt;
            world.objects[found->second].voxelScale=axes;
        }
        if (!r.finish()) return corrupt(r);
    }
    if (const auto* bytes = section(kClockSection)) {
        Reader r(*bytes, kClockSection, limits_);
        std::uint32_t count{};
        if (!(r.u64(world.tickCount) && r.f32(world.fixedDeltaSeconds) &&
            r.count(count, limits_.maximumTimers, "clock timer"))) return corrupt(r);
        if (count != world.timers.size() || !(world.fixedDeltaSeconds > 0.0F) ||
            !std::isfinite(world.fixedDeltaSeconds)) return fail(error, "invalid integer clock"), std::nullopt;
        for (auto& timer : world.timers) {
            std::uint64_t id{};
            if (!(r.u64(id) && r.u64(timer.fireAtTick) && r.u64(timer.intervalTicks) &&
                r.u64(timer.intervalNanoseconds) && r.u64(timer.originTick) && r.u64(timer.releaseIndex))) return corrupt(r);
            if (id != timer.id) return fail(error, "clock timer order mismatch"), std::nullopt;
        }
        std::uint32_t pendingCount{};
        if (!(r.u64(world.nextDestructionId) && r.u32(world.destructionUnitsPerTick) &&
            r.count(pendingCount, 64U, "pending destruction"))) return corrupt(r);
        world.pendingDestruction.resize(pendingCount);
        for (auto& pending : world.pendingDestruction) {
            if (!(r.u64(pending.requestId) && r.u64(pending.objectId) && r.float3(pending.worldCenter) &&
                r.f32(pending.radius) && r.float3(pending.localCenterVoxels) &&
                r.f32(pending.localRadiusVoxels) && r.u64(pending.workUnits) && r.boolean(pending.stale))) return corrupt(r);
            if (!(pending.radius > 0.0F) || !(pending.localRadiusVoxels > 0.0F) ||
                pending.workUnits > 100000000ULL || !pending.requestId || pending.requestId >= world.nextDestructionId)
                return fail(error, "invalid pending destruction request"), std::nullopt;
        }
        bool hasSession{};
        if (!r.boolean(hasSession)) return corrupt(r);
        if (hasSession) {
            auto& session = world.session.emplace();
            if (!(r.u64(session.debrisLimit) && r.u64(session.nextDebrisSequence) && r.u64(session.rejectedDestruction) &&
                r.count(count, limits_.maximumObjects, "debris"))) return corrupt(r);
            for (std::uint32_t i = 0; i < count; ++i) {
                GameObjectId id{}; std::uint64_t sequence{};
                if (!(r.u64(id) && r.u64(sequence))) return corrupt(r);
                if (!indexById.contains(id) || sequence >= session.nextDebrisSequence || !session.debris.emplace(id, sequence).second)
                    return fail(error, "invalid debris bookkeeping"), std::nullopt;
            }
            if (!r.count(count, limits_.maximumRuntimeEntries, "input action")) return corrupt(r);
            for (std::uint32_t i = 0; i < count; ++i) {
                std::string name; bool value{};
                if (!(r.string(name) && r.boolean(value))) return corrupt(r);
                if (!session.actions.emplace(std::move(name), value).second) return fail(error, "duplicate input action"), std::nullopt;
            }
            if (!r.count(count, limits_.maximumRuntimeEntries, "input axis")) return corrupt(r);
            for (std::uint32_t i = 0; i < count; ++i) {
                std::string name; float value{};
                if (!(r.string(name) && r.f32(value))) return corrupt(r);
                if (!session.axes.emplace(std::move(name), value).second) return fail(error, "duplicate input axis"), std::nullopt;
            }
            if (!r.count(count, limits_.maximumObjects, "pending solver loads")) return corrupt(r);
            for (std::uint32_t i = 0; i < count; ++i) {
                GameObjectId id{}; ReferenceRigidBodyWorld::PendingLoads loads;
                if (!(r.u64(id) && r.float3(loads.force) && r.float3(loads.torque))) return corrupt(r);
                if (!indexById.contains(id) || !session.pendingLoads.emplace(id, loads).second)
                    return fail(error, "invalid pending solver loads"), std::nullopt;
            }
        }
        if (!r.finish()) return corrupt(r);
        world.integerClock = true;
    }

    // Sources: material tables and polygon geometry.
    for (std::size_t index = 0; index < world.objects.size(); ++index) {
        GameWorldObjectState& object = world.objects[index];
        if (!object.source || (!materialsFromSource[index] && object.kind != GameGeometryKind::Polygon)) continue;
        std::string sourceError;
        const DecodedSource* decoded = sources.get(*object.source, &sourceError);
        const std::string label = "object " + std::to_string(object.id) + " ('" + object.name + "')";
        if (!decoded) return fail(error, label + ": " + sourceError), std::nullopt;
        if (object.kind == GameGeometryKind::Polygon) {
            if (!decoded->polygon) return fail(error, label + ": source asset is not a polygon asset"), std::nullopt;
            object.polygon = decoded->polygon;
            object.rig = decoded->rig;
        }
        if (materialsFromSource[index]) {
            if (!decoded->voxel) return fail(error, label + ": source asset is not a voxel asset"), std::nullopt;
            object.materials = decoded->voxel->materials;
            object.crystals = decoded->voxel->crystals;
        }
    }

    if (const auto* bytes = section(kMaterialOpticsSection)) {
        Reader r(*bytes, kMaterialOpticsSection, limits_);
        std::uint32_t count{};
        if (!r.count(count, material_entry_limit(limits_), "material optics")) return corrupt(r);
        for (std::uint32_t i = 0; i < count; ++i) {
            GameObjectId id{};
            std::uint32_t materialIndex{};
            VoxelMaterialDefinition optics;
            if (!(r.u64(id) && r.u32(materialIndex) && r.f32(optics.transmission) && r.f32(optics.indexOfRefraction) &&
                  r.float3(optics.attenuationColor) && r.f32(optics.attenuationDistanceMeters))) return corrupt(r);
            const auto found = indexById.find(id);
            if (found == indexById.end() || materialIndex >= world.objects[found->second].materials.size() ||
                !material_optics_valid(optics))
                return fail(error, "invalid material optics entry"), std::nullopt;
            VoxelMaterialDefinition& material = world.objects[found->second].materials[materialIndex];
            material.transmission = optics.transmission;
            material.indexOfRefraction = optics.indexOfRefraction;
            material.attenuationColor = optics.attenuationColor;
            material.attenuationDistanceMeters = optics.attenuationDistanceMeters;
        }
        if (!r.finish()) return corrupt(r);
    }

    if (const auto* bytes = section(kMaterialSheenSection)) {
        Reader r(*bytes, kMaterialSheenSection, limits_);
        std::uint32_t count{};
        if (!r.count(count, material_entry_limit(limits_), "material sheen")) return corrupt(r);
        for (std::uint32_t i = 0; i < count; ++i) {
            GameObjectId id{};
            std::uint32_t materialIndex{};
            VoxelMaterialDefinition sheen;
            if (!(r.u64(id) && r.u32(materialIndex) && r.float3(sheen.sheenColor) && r.f32(sheen.sheenRoughness)))
                return corrupt(r);
            const auto found = indexById.find(id);
            if (found == indexById.end() || materialIndex >= world.objects[found->second].materials.size() ||
                !material_sheen_valid(sheen))
                return fail(error, "invalid material sheen entry"), std::nullopt;
            VoxelMaterialDefinition& material = world.objects[found->second].materials[materialIndex];
            material.sheenColor = sheen.sheenColor;
            material.sheenRoughness = sheen.sheenRoughness;
        }
        if (!r.finish()) return corrupt(r);
    }

    if (const auto* bytes = section(kRigSection)) {
        Reader r(*bytes, kRigSection, limits_);
        std::uint32_t count{};
        if (!r.count(count, limits_.maximumObjects, "rigged object")) return corrupt(r);
        for (std::uint32_t i = 0; i < count; ++i) {
            GameObjectId id{};
            RigSaveState state;
            if (!r.u64(id) || !read_rig_state(r, state, limits_)) return corrupt(r);
            const auto found = indexById.find(id);
            if (found == indexById.end() || world.objects[found->second].kind != GameGeometryKind::Polygon ||
                world.objects[found->second].rigState)
                return fail(error, "invalid rigged object entry"), std::nullopt;
            world.objects[found->second].rigState = std::make_shared<const RigSaveState>(std::move(state));
        }
        if (!r.finish()) return corrupt(r);
    }

    if (const auto* bytes = section(kMaterialIridescenceSection)) {
        Reader r(*bytes, kMaterialIridescenceSection, limits_);
        std::uint32_t count{};
        if (!r.count(count, material_entry_limit(limits_), "material iridescence")) return corrupt(r);
        for (std::uint32_t i = 0; i < count; ++i) {
            GameObjectId id{};
            std::uint32_t materialIndex{};
            VoxelMaterialDefinition film;
            if (!(r.u64(id) && r.u32(materialIndex) && r.f32(film.iridescence) && r.f32(film.iridescenceIor) &&
                  r.f32(film.iridescenceThicknessNm)))
                return corrupt(r);
            const auto found = indexById.find(id);
            if (found == indexById.end() || materialIndex >= world.objects[found->second].materials.size() ||
                !material_iridescence_valid(film))
                return fail(error, "invalid material iridescence entry"), std::nullopt;
            VoxelMaterialDefinition& material = world.objects[found->second].materials[materialIndex];
            material.iridescence = film.iridescence;
            material.iridescenceIor = film.iridescenceIor;
            material.iridescenceThicknessNm = film.iridescenceThicknessNm;
        }
        if (!r.finish()) return corrupt(r);
    }

    if (const auto* bytes = section(kMaterialTransmissionShape)) {
        Reader r(*bytes, kMaterialTransmissionShape, limits_);
        std::uint32_t count{};
        if (!r.count(count, limits_.maximumObjects * limits_.maximumMaterialsPerObject, "transmission anisotropy")) return corrupt(r);
        for (std::uint32_t i = 0; i < count; ++i) {
            GameObjectId id{};
            std::uint32_t index{};
            if (!(r.u64(id) && r.u32(index))) return corrupt(r);
            const auto found = indexById.find(id);
            if (found == indexById.end() || index >= world.objects[found->second].materials.size())
                return fail(error, "invalid transmission material index"), std::nullopt;
            auto& m = world.objects[found->second].materials[index];
            if (!(r.f32(m.transmissionAnisotropy) && r.f32(m.transmissionRotationDegrees))) return corrupt(r);
            if (!material_optics_valid(m)) return fail(error, "invalid transmission anisotropy"), std::nullopt;
        }
        if (!r.finish()) return corrupt(r);
    }

    if (const auto* bytes = section(kMaterialWearSection)) {
        Reader r(*bytes, kMaterialWearSection, limits_);
        std::uint32_t count{};
        if (!r.count(count, material_entry_limit(limits_), "material wear")) return corrupt(r);
        for (std::uint32_t i = 0; i < count; ++i) {
            GameObjectId id{};
            std::uint32_t materialIndex{};
            std::array<float, kSurfaceWearFloatCount> values{};
            if (!(r.u64(id) && r.u32(materialIndex))) return corrupt(r);
            for (float& v : values) if (!r.f32(v)) return corrupt(r);
            SurfaceWear wear;
            set_surface_wear_values(wear, values);
            const auto found = indexById.find(id);
            if (found == indexById.end() || materialIndex >= world.objects[found->second].materials.size() || !surface_wear_valid(wear))
                return fail(error, "invalid material wear entry"), std::nullopt;
            world.objects[found->second].materials[materialIndex].wear = wear;
        }
        if (!r.finish()) return corrupt(r);
    }

    if (const auto* bytes = section(kMaterialNormalMapSection)) {
        Reader r(*bytes, kMaterialNormalMapSection, limits_);
        std::uint32_t count{};
        if (!r.count(count, material_entry_limit(limits_), "normal map image")) return corrupt(r);
        std::vector<std::shared_ptr<const VoxelNormalMap>> images;
        for (std::uint32_t i = 0; i < count; ++i) {
            std::string name;
            std::uint32_t width{}, height{};
            if (!(r.string(name) && r.u32(width) && r.u32(height))) return corrupt(r);
            if (width == 0U || height == 0U || width > kMaximumVoxelNormalMapDimension || height > kMaximumVoxelNormalMapDimension)
                return fail(error, "invalid material normal map size"), std::nullopt;
            std::span<const std::byte> texels;
            if (!r.raw(texels, static_cast<std::size_t>(width) * height * 4U)) return corrupt(r);
            std::vector<std::uint8_t> rgba(texels.size());
            for (std::size_t b = 0; b < texels.size(); ++b) rgba[b] = std::to_integer<std::uint8_t>(texels[b]);
            images.push_back(make_voxel_normal_map(std::move(name), width, height, std::move(rgba)));
        }
        if (!r.count(count, material_entry_limit(limits_), "material normal map")) return corrupt(r);
        for (std::uint32_t i = 0; i < count; ++i) {
            GameObjectId id{};
            std::uint32_t materialIndex{}, image{};
            VoxelMaterialDefinition use;
            if (!(r.u64(id) && r.u32(materialIndex) && r.u32(image) && r.f32(use.normalMapTileMeters) &&
                  r.f32(use.normalMapStrength) && r.f32(use.normalMapSharpness))) return corrupt(r);
            const auto found = indexById.find(id);
            if (found == indexById.end() || materialIndex >= world.objects[found->second].materials.size() || image >= images.size())
                return fail(error, "invalid material normal map entry"), std::nullopt;
            use.normalMap = images[image];
            if (!material_normal_map_valid(use)) return fail(error, "invalid material normal map entry"), std::nullopt;
            VoxelMaterialDefinition& material = world.objects[found->second].materials[materialIndex];
            material.normalMap = use.normalMap;
            material.normalMapTileMeters = use.normalMapTileMeters;
            material.normalMapStrength = use.normalMapStrength;
            material.normalMapSharpness = use.normalMapSharpness;
        }
        if (!r.finish()) return corrupt(r);
    }

    if (const auto* bytes = section(kMaterialDisplacementSection)) {
        Reader r(*bytes, kMaterialDisplacementSection, limits_);
        std::uint32_t count{};
        if (!r.count(count, material_entry_limit(limits_), "material displacement")) return corrupt(r);
        for (std::uint32_t i = 0; i < count; ++i) {
            GameObjectId id{};
            std::uint32_t materialIndex{};
            VoxelMaterialDefinition use;
            if (!(r.u64(id) && r.u32(materialIndex) && r.f32(use.displacementDepthMeters) && r.u8(use.displacementMode))) return corrupt(r);
            const auto found = indexById.find(id);
            if (found == indexById.end() || materialIndex >= world.objects[found->second].materials.size() ||
                !material_displacement_settings_valid(use))
                return fail(error, "invalid material displacement entry"), std::nullopt;
            VoxelMaterialDefinition& material = world.objects[found->second].materials[materialIndex];
            material.displacementDepthMeters = use.displacementDepthMeters;
            material.displacementMode = use.displacementMode;
        }
        if (!r.finish()) return corrupt(r);
    }
    if (const auto* bytes = section(kGroundSection)) {
        Reader r(*bytes,kGroundSection,limits_);
        auto g=std::make_shared<GroundFields>();
        auto& t=world.transition;
        auto finite=[&](float& x){ return r.f32(x) && std::isfinite(x); };
        auto point=[&](Float3& p){ return finite(p.x)&&finite(p.y)&&finite(p.z); };
        auto weather=[&](GroundWeatherSegment& s){
            std::uint8_t air{};
            if (!r.u64(s.startSecond)||!r.u8(s.rain)||!r.u8(s.snowfall)||!r.u8(air)||!r.u8(s.sun)) return false;
            s.airCelsius=std::bit_cast<std::int8_t>(air);
            return s.startSecond<=g->now_;
        };
        const auto readGround=[&]() -> bool {
            std::uint8_t version{};
            if (!r.u8(version)||version!=1||!r.u64(g->now_)||g->now_>UINT32_MAX||
                !r.u64(world.groundOffset)||world.groundOffset>g->now_||!r.boolean(world.groundOverride)) return false;
            for (float& x:world.groundFinish) if (!finite(x)||x< -1||x>1) return false;
            if (!finite(world.groundBlend)||world.groundBlend<0||world.groundBlend>1||!point(world.groundSeam)||
                !r.boolean(t.active)||!finite(t.elapsed)||!finite(t.duration)||t.elapsed<0||t.elapsed>t.duration||
                t.duration>86400||!weather(t.from)||!weather(t.target)||!weather(t.current)) return false;
            std::uint32_t n{};
            if (!r.count(n,g->settings_.maximumWeatherSegments,"ground weather")) return false;
            for (unsigned i=0;i<n;++i) {
                GroundWeatherSegment s;
                if (!weather(s)||(i && s.startSecond<=g->weather_.back().startSecond)) return false;
                g->weather_.push_back(s);
            }
            if (!r.count(n,g->settings_.maximumPages,"ground pages")) return false;
            for (unsigned i=0;i<n;++i) {
                auto& page=g->pages_.emplace_back();
                auto& key=page.key;
                auto coord=[&](auto& x){return r.i32(x)&&x>=-260000000&&x<=260000000;};
                if (!r.u64(key.objectId)||!indexById.contains(key.objectId)||!coord(key.brick.x)||
                    !coord(key.brick.y)||!coord(key.brick.z)||!r.u8(key.face)||key.face>5||
                    !g->index_.emplace(key,i).second||!r.u32(page.lastTouch)||!point(page.worldCenter)) return false;
                page.suspect=true;
                std::uint32_t count{};
                if (!r.count(count,512,"ground cells")||g->cellCount_+count>g->settings_.maximumCells) return false;
                g->cellCount_+=count;
                page.cells.resize(count);
                int prev=-1;
                for (auto& c:page.cells) {
                    std::uint8_t hx{},hy{};
                    bool printed{};
                    if (!r.u16(c.local)||c.local>=512||c.local<=prev||!r.u8(c.material)||!c.material||
                        !r.u8(c.flags)||!r.u16(c.traffic)||!r.u8(hx)||!r.u8(hy)||!r.u16(c.film)||
                        !r.u16(c.soak)||!r.u16(c.compaction)||!r.u8(c.snow)||c.snow>=static_cast<unsigned>(SnowState::Count)||
                        !r.u8(c.snowClock)||!r.u16(c.snowDepthMm)||!r.u32(c.lastSecond)||c.lastSecond>g->now_||
                        !r.boolean(printed)) return false;
                    prev=c.local;
                    page.present[c.local/64]|=1ULL<<(c.local%64);
                    c.headX=std::bit_cast<std::int8_t>(hx); c.headY=std::bit_cast<std::int8_t>(hy);
                    if (printed) {
                        if (g->tilesUsed_>=g->settings_.maximumTiles) return false;
                        c.tile=static_cast<std::uint16_t>(g->tilesUsed_++);
                        auto& tile=g->tiles_.emplace_back();
                        for (auto& x:tile.sink) if (!r.u8(x)) return false;
                        for (auto& x:tile.rim) if (!r.u8(x)) return false;
                    }
                }
            }
            return r.finish();
        };
        if (!readGround()) return fail(error,"invalid ground history"),std::nullopt;
        world.ground=std::move(g);
    }
    if (const auto* bytes = section(kSurfaceMarksSection)) {
        Reader r(*bytes, kSurfaceMarksSection, limits_);
        SurfaceMarkSettings settings;
        std::uint32_t maximum{}, seed{}, count{};
        if (!(r.boolean(settings.enabled) && r.f32(settings.exposure) && r.f32(settings.scorch) && r.f32(settings.cracks) &&
              r.f32(settings.reachScale) && r.f32(settings.crackReach) && r.u32(maximum) && r.u32(seed) &&
              r.count(count, 65536U, "surface mark")))
            return corrupt(r);
        settings.maximumMarks = maximum;
        if (!surface_mark_settings_valid(settings)) return fail(error, "invalid surface mark settings"), std::nullopt;
        world.surfaceMarkSettings = settings;
        world.nextSurfaceMarkSeed = seed;
        world.surfaceMarks.resize(count);
        for (SurfaceMark& m : world.surfaceMarks) {
            if (!(r.u64(m.objectId) && r.float3(m.centerMeters) && r.f32(m.radiusMeters) && r.f32(m.exposure) && r.f32(m.scorch) &&
                  r.f32(m.cracks) && r.f32(m.reachScale) && r.f32(m.crackReach) && r.u32(m.seed)))
                return corrupt(r);
            if (!surface_mark_valid(m) || !indexById.contains(m.objectId)) return fail(error, "invalid surface mark"), std::nullopt;
        }
        if (!r.finish()) return corrupt(r);
    }
    if (const auto* bytes = section(kMaterialRulesSection)) {
        Reader r(*bytes, kMaterialRulesSection, limits_);
        std::uint32_t count{};
        if (!r.count(count, material_entry_limit(limits_), "material rules")) return corrupt(r);
        for (std::uint32_t i = 0; i < count; ++i) {
            GameObjectId id{};
            std::uint32_t materialIndex{};
            float antiTiling{};
            std::uint8_t layers{};
            if (!(r.u64(id) && r.u32(materialIndex) && r.f32(antiTiling) && r.u8(layers))) return corrupt(r);
            const auto found = indexById.find(id);
            if (found == indexById.end() || materialIndex >= world.objects[found->second].materials.size())
                return fail(error, "invalid material rules entry"), std::nullopt;
            VoxelMaterialDefinition& material = world.objects[found->second].materials[materialIndex];
            if (layers != material.layers.size()) return fail(error, "material rules do not match the layers"), std::nullopt;
            material.textureAntiTiling = antiTiling;
            for (VoxelMaterialLayer& layer : material.layers) {
                if (!r.boolean(layer.rules.enabled)) return corrupt(r);
                if (!layer.rules.enabled) continue;
                std::array<float, kMaterialLayerRuleFloatCount> values{};
                if (!r.u32(layer.rules.seed)) return corrupt(r);
                for (float& v : values)
                    if (!r.f32(v)) return corrupt(r);
                set_material_layer_rule_values(layer.rules, values);
            }
            if (!material_rules_valid(material)) return fail(error, "invalid material rules entry"), std::nullopt;
        }
        if (!r.finish()) return corrupt(r);
    }
    if (const auto* bytes = section(kMaterialTextureSection)) {
        Reader r(*bytes, kMaterialTextureSection, limits_);
        std::uint32_t count{};
        if (!r.count(count, material_entry_limit(limits_, 4U), "texture image")) return corrupt(r);
        std::vector<std::shared_ptr<const VoxelNormalMap>> images;
        for (std::uint32_t i = 0; i < count; ++i) {
            std::string name;
            std::uint8_t role{};
            std::uint32_t width{}, height{};
            if (!(r.string(name) && r.u8(role) && r.u32(width) && r.u32(height))) return corrupt(r);
            if (role > 2U || width == 0U || height == 0U || width > kMaximumVoxelNormalMapDimension || height > kMaximumVoxelNormalMapDimension)
                return fail(error, "invalid material texture image"), std::nullopt;
            std::span<const std::byte> texels;
            if (!r.raw(texels, static_cast<std::size_t>(width) * height * 4U)) return corrupt(r);
            std::vector<std::uint8_t> rgba(texels.size());
            for (std::size_t b = 0; b < texels.size(); ++b) rgba[b] = std::to_integer<std::uint8_t>(texels[b]);
            images.push_back(make_voxel_image(std::move(name), width, height, std::move(rgba), static_cast<VoxelImageRole>(role)));
        }
        if (!r.count(count, material_entry_limit(limits_), "material texture set")) return corrupt(r);
        for (std::uint32_t i = 0; i < count; ++i) {
            GameObjectId id{};
            std::uint32_t materialIndex{}, slot[4]{};
            VoxelMaterialDefinition use;
            if (!(r.u64(id) && r.u32(materialIndex) && r.u32(slot[0]) && r.u32(slot[1]) && r.u32(slot[2]) && r.u32(slot[3]) &&
                  r.f32(use.textureTileMeters) && r.f32(use.textureSharpness))) return corrupt(r);
            const auto found = indexById.find(id);
            if (found == indexById.end() || materialIndex >= world.objects[found->second].materials.size())
                return fail(error, "invalid material texture set entry"), std::nullopt;
            std::shared_ptr<const VoxelNormalMap>* targets[4] = {&use.baseColorMap, &use.ormMap, &use.heightMap, &use.emissiveMap};
            for (int k = 0; k < 4; ++k) {
                if (slot[k] == 0xFFFFFFFFU) continue;
                if (slot[k] >= images.size()) return fail(error, "invalid material texture set entry"), std::nullopt;
                *targets[k] = images[slot[k]];
            }
            if (!material_has_textures(use) || !material_textures_valid(use)) return fail(error, "invalid material texture set entry"), std::nullopt;
            VoxelMaterialDefinition& material = world.objects[found->second].materials[materialIndex];
            material.baseColorMap = use.baseColorMap; material.ormMap = use.ormMap; material.heightMap = use.heightMap;
            material.emissiveMap = use.emissiveMap; material.textureTileMeters = use.textureTileMeters;
            material.textureSharpness = use.textureSharpness;
        }
        if (!r.finish()) return corrupt(r);
    }

    if(const auto* bytes=section(kMaterialSurfaceDetailSection)){
        Reader r(*bytes,kMaterialSurfaceDetailSection,limits_);std::uint32_t count{};
        if(!r.count(count,limits_.maximumObjects*limits_.maximumMaterialsPerObject,"surface-detail entry"))return corrupt(r);
        std::set<std::pair<GameObjectId,std::uint32_t>> seen;
        for(std::uint32_t i=0;i<count;++i){GameObjectId id{};std::uint32_t index{};std::uint8_t pattern{},space{};MaterialSurfaceDetail d;
            if(!(r.u64(id)&&r.u32(index)&&r.u8(pattern)&&r.u8(space)&&r.u32(d.seed)))return corrupt(r);
            d.pattern=SurfacePattern(pattern);d.space=SurfaceDetailSpace(space);std::array<float,kSurfaceDetailFloatCount> values{};for(float& v:values)if(!r.f32(v))return corrupt(r);set_surface_detail_values(d,values);
            const auto it=indexById.find(id);if(it==indexById.end()||index>=world.objects[it->second].materials.size()||!seen.emplace(id,index).second||!material_surface_detail_valid(d))return fail(error,"invalid surface-detail entry"),std::nullopt;
            world.objects[it->second].materials[index].surfaceDetail=d;
        }if(!r.finish())return corrupt(r);
    }

    {
        Reader r(*section(kVoxelSection), kVoxelSection, limits_);
        std::uint32_t count{};
        if (!r.count(count, limits_.maximumObjects, "voxel object")) return corrupt(r);
        std::uint64_t totalBricks = 0U;
        std::set<GameObjectId> seen;
        for (std::uint32_t i = 0; i < count; ++i) {
            GameObjectId id{};
            std::uint64_t voxelObjectId{};
            std::uint8_t mode{};
            if (!(r.u64(id) && r.u64(voxelObjectId) && r.u8(mode))) return corrupt(r);
            const auto found = indexById.find(id);
            if (found == indexById.end() || !seen.insert(id).second) { r.bad("voxels for an unknown object"); return corrupt(r); }
            GameWorldObjectState& object = world.objects[found->second];
            if (object.kind != GameGeometryKind::Voxel) { r.bad("voxels for a non-voxel object"); return corrupt(r); }
            object.voxelObjectId = voxelObjectId;
            if (mode == kVoxelsFull) {
                std::uint32_t bricks{};
                if (!r.u32(bricks)) return corrupt(r);
                totalBricks += bricks;
                if (totalBricks > limits_.maximumTotalBricks) { r.bad("brick count is over the limit"); return corrupt(r); }
                if (bricks > r.remaining() / 21U) { r.bad("brick count exceeds the section size"); return corrupt(r); }
                object.bricks.resize(bricks);
                for (auto& brick : object.bricks) if (!read_brick(r, brick)) return corrupt(r);
            } else if (mode == kVoxelsDelta) {
                std::uint32_t sourceCount{}, records{};
                if (!(r.u32(sourceCount) && r.u32(records))) return corrupt(r);
                if (!object.source || object.source->derived) { r.bad("delta without a source asset"); return corrupt(r); }
                if (records > r.remaining() / 25U) { r.bad("delta record count exceeds the section size"); return corrupt(r); }
                std::string sourceError;
                const DecodedSource* decoded = sources.get(*object.source, &sourceError);
                if (!decoded || !decoded->voxel)
                    return fail(error, "object " + std::to_string(object.id) + " ('" + object.name + "'): " +
                                           (decoded ? std::string("source asset is not a voxel asset") : sourceError)),
                           std::nullopt;
                if (decoded->voxel->object.id() != voxelObjectId || decoded->voxel->object.brick_count() != sourceCount)
                    return fail(error, "object " + std::to_string(object.id) + " ('" + object.name +
                                           "'): source asset '" + object.source->path + "' does not match the saved delta"),
                           std::nullopt;
                object.bricks = bricks_of(decoded->voxel->object);
                std::uint32_t previousIndex = 0U;
                for (std::uint32_t k = 0; k < records; ++k) {
                    std::uint32_t storageIndex{};
                    GameWorldBrickState brick;
                    if (!(r.u32(storageIndex) && read_brick(r, brick))) return corrupt(r);
                    if (k > 0U && storageIndex <= previousIndex) { r.bad("delta records out of order"); return corrupt(r); }
                    previousIndex = storageIndex;
                    if (storageIndex < object.bricks.size()) {
                        if (object.bricks[storageIndex].key != brick.key) { r.bad("delta brick key mismatch"); return corrupt(r); }
                        object.bricks[storageIndex] = brick;
                    } else if (storageIndex == object.bricks.size()) {
                        object.bricks.push_back(brick);
                    } else {
                        r.bad("delta brick index skips storage");
                        return corrupt(r);
                    }
                }
                totalBricks += object.bricks.size();
                if (totalBricks > limits_.maximumTotalBricks) { r.bad("brick count is over the limit"); return corrupt(r); }
            } else {
                r.bad("unknown voxel storage mode");
                return corrupt(r);
            }
        }
        for (const GameWorldObjectState& object : world.objects) {
            if (object.kind == GameGeometryKind::Voxel && !seen.contains(object.id))
                return fail(error, "save has no voxels for object " + std::to_string(object.id)), std::nullopt;
        }
        if (!r.finish()) return corrupt(r);
    }

    {
        Reader r(*section(kPhysicsSection), kPhysicsSection, limits_);
        std::uint32_t count{};
        if (!r.count(count, limits_.maximumObjects, "body")) return corrupt(r);
        std::set<GameObjectId> seen;
        for (std::uint32_t i = 0; i < count; ++i) {
            GameObjectId id{};
            if (!r.u64(id)) return corrupt(r);
            const auto found = indexById.find(id);
            if (found == indexById.end() || !seen.insert(id).second) { r.bad("body for an unknown object"); return corrupt(r); }
            GameWorldObjectState& object = world.objects[found->second];
            if (!object.hasBody) { r.bad("body for an object without one"); return corrupt(r); }
            if (!(r.transform(object.body.previousTransform) && r.transform(object.body.currentTransform) &&
                  r.float3(object.body.linearVelocity) && r.float3(object.body.angularVelocity) &&
                  r.boolean(object.body.sleeping) && r.float3(object.localCenterOfMassMeters)))
                return corrupt(r);
        }
        for (const GameWorldObjectState& object : world.objects) {
            if (object.hasBody && !seen.contains(object.id))
                return fail(error, "save has no body state for object " + std::to_string(object.id)), std::nullopt;
        }
        if (!r.finish()) return corrupt(r);
    }

    if (const auto* script = section(kScriptSection)) {
        if (script->size() > limits_.maximumScriptStateBytes) return fail(error, "script state is over the save limit"), std::nullopt;
        data.scriptState = *script;
    }
    if (const auto* bytes = section(kGameplaySection)) {
        Reader r(*bytes, kGameplaySection, limits_);
        if (!read_gameplay(r, data.runtimes.gameplay.emplace(), limits_) || !r.finish()) return corrupt(r);
    }
    if (const auto* bytes = section(kRootMotionSection)) {
        if (!data.runtimes.gameplay) return fail(error, "root motion requires gameplay state"), std::nullopt;
        Reader r(*bytes, kRootMotionSection, limits_);
        std::uint32_t count{};
        if (!r.count(count, limits_.maximumRuntimeEntries, "root motion")) return corrupt(r);
        for (std::uint32_t i = 0; i < count; ++i) {
            GameObjectId pawn{}; Float3 displacement{};
            if (!(r.u64(pawn) && r.float3(displacement))) return corrupt(r);
            if (!data.runtimes.gameplay->pendingRootMotion.emplace(pawn, displacement).second)
                return fail(error, "duplicate pending root motion"), std::nullopt;
        }
        if (!r.finish()) return corrupt(r);
    }
    if (const auto* bytes = section(kCameraSection)) {
        if (bytes->size() > limits_.maximumScriptStateBytes) return fail(error, "camera state is over the save limit"), std::nullopt;
        data.runtimes.cameras.emplace(reinterpret_cast<const char*>(bytes->data()), bytes->size());
    }
    if (const auto* bytes = section(kAnimationSection)) {
        Reader r(*bytes, kAnimationSection, limits_);
        if (!read_animation(r, data.runtimes, limits_) || !r.finish()) return corrupt(r);
    }
    if (const auto* bytes = section(kRagdollSection)) {
        Reader r(*bytes, kRagdollSection, limits_);
        if (!read_ragdolls(r, data.runtimes.ragdolls.emplace(), limits_) || !r.finish()) return corrupt(r);
    }
#if defined(DVE_ENABLE_CPU_HAIR)
    if (const auto* bytes = section(kHairSection)) {
        Reader r(*bytes, kHairSection, limits_);
        if (!read_hair(r, data.runtimes.hair.emplace(), limits_) || !r.finish()) return corrupt(r);
    }
#endif
    // (A build without DVE_ENABLE_CPU_HAIR accepts and ignores dve.hair.)
    for (const auto& [name, bytes] : document.sections) {
        if (name.starts_with(kReservedPrefix)) {
            if (name != kMetaSection && name != kWorldSection && name != kVoxelSection && name != kPhysicsSection &&
                name != kScriptSection && name != kGameplaySection && name != kCameraSection &&
                name != kAnimationSection && name != kRagdollSection && name != kHairSection && name != kClockSection && name != kRootMotionSection && name != kAxisSection &&
                name != kMaterialOpticsSection && name != kMaterialNormalMapSection && name != kMaterialTextureSection && name != kMaterialDisplacementSection && name != kMaterialRulesSection && name != kGroundSection && name != kSurfaceMarksSection && name != kMaterialSurfaceDetailSection &&
                name != kMaterialSheenSection && name != kMaterialIridescenceSection && name != kMaterialTransmissionShape && name != kMaterialWearSection && name != kRigSection)
                return fail(error, "save has an unknown engine section '" + name + "'"), std::nullopt;
            continue;
        }
        data.gameSections.emplace(name, bytes);
    }
    return data;
}

std::optional<std::vector<std::byte>> GameSaveCodec::encode(
    const GameSaveData& data, GameSaveStats* stats, std::string* error) const {
    auto document = to_document(data, stats, error);
    if (!document) return std::nullopt;
    return encode_save_game_document(*document);
}

std::optional<GameSaveData> GameSaveCodec::decode(
    std::span<const std::byte> bytes, SaveGameReadReport* report, std::string* error) const {
    auto document = store_.decode(bytes, report, error);
    if (!document) return std::nullopt;
    return from_document(*document, error);
}

bool GameSaveCodec::write_file(
    const std::filesystem::path& path, const GameSaveData& data, GameSaveStats* stats, std::string* error) const {
    GameSaveStats local;
    auto document = to_document(data, &local, error);
    if (!document) return false;
    std::uint64_t written = 0U;
    if (!store_.write_atomic(path, std::move(*document), error, &written, true)) return false;
    local.fileBytes = written;
    if (stats) *stats = std::move(local);
    return true;
}

std::optional<GameSaveData> GameSaveCodec::read_file(
    const std::filesystem::path& path, const SaveGameReadOptions& options, SaveGameReadReport* report,
    std::string* error) const {
    auto document = store_.read(path, options, report, error);
    if (!document) return std::nullopt;
    return from_document(*document, error);
}

} // namespace dve
