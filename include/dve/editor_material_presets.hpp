#pragma once
#include "dve/editor_materials.hpp"
#include <array>
#include <set>
#include <span>
namespace dve::editor {
enum class MaterialPresetFeature : unsigned { Opaque, SolidTransmission, RoughTransmission, ClearCoat, NormalDetail, SurfaceDetail, Subsurface, Sheen, Iridescence };
enum class MaterialPresetBackend : unsigned { CpuReference, CpuPlayer, NativePreview, Gpu };
enum class MaterialPresetSupport : unsigned { Supported, Approximate, Unavailable };
struct MaterialPresetCapability { MaterialPresetSupport support; std::string reason; };
enum class MaterialPresetProperty : unsigned {
    ColorR, ColorG, ColorB, Roughness, Metallic, Specular, Coverage, Transmission, Ior,
    AbsorptionR, AbsorptionG, AbsorptionB, AbsorptionDistance, Coat, CoatRoughness,
    DetailScale, DetailStrength, Pattern, DetailSpace, PatternScale,
    PatternRotationX, PatternRotationY, PatternRotationZ, GrainStretch, ColorVariation,
    RoughnessVariation, BumpHeight, PatternSeed, UvTileMeters, ScatterDistance, ScatterR, ScatterG, ScatterB, SheenR, SheenG, SheenB, SheenRoughness, Iridescence, FilmIor, FilmThickness, TransmissionAnisotropy, TransmissionRotation,
    TextureTile, TextureSharpness, TextureAntiTiling, DisplacementDepth, DisplacementMode,
    Wear, // the first of the dials of dve/surface_wear.hpp, in their order
    Count = Wear + unsigned(kSurfaceWearFloatCount)
};
// The bit of MaterialPresetOrigin::overrides that says a value was changed by hand. The last wear dials share one.
[[nodiscard]] constexpr std::uint64_t material_preset_override_bit(MaterialPresetProperty p) noexcept {
    // Preserve the persisted texture and wear bits. The two glass controls
    // share the transmission override, just as late wear dials share bit 63.
    if (p == MaterialPresetProperty::TransmissionAnisotropy || p == MaterialPresetProperty::TransmissionRotation)
        p = MaterialPresetProperty::Transmission;
    const unsigned bit = unsigned(p) - (p >= MaterialPresetProperty::TextureTile ? 2U : 0U);
    return std::uint64_t(1) << (bit < 63U ? bit : 63U);
}
struct MaterialPresetControl {
    MaterialPresetProperty property;
    std::string_view label, unit, help;
    float minimum, maximum, step;
    bool advanced{};
};
struct MaterialPresetAsset {
    unsigned schema{1}, revision{1};
    std::string id, name, family, tags, description;
    std::string provenance{"DVE original artistic defaults; not measured material fits"};
    std::string mappingUnits{"meters"};
    unsigned thumbnailRevision{1};
    VoxelMaterialDefinition defaults;
    std::vector<MaterialPresetFeature> requirements;
    std::vector<std::string> dependencies;
};
class MaterialPresetCatalog {
public:
    [[nodiscard]] static MaterialPresetCatalog starter();
    [[nodiscard]] bool add(MaterialPresetAsset, std::string* error = nullptr);
    [[nodiscard]] const MaterialPresetAsset* find(std::string_view id) const;
    [[nodiscard]] const std::vector<MaterialPresetAsset>& entries() const noexcept { return entries_; }
    [[nodiscard]] std::vector<const MaterialPresetAsset*> search(std::string_view query, std::string_view family = {}) const;
private:
    std::vector<MaterialPresetAsset> entries_;
};
[[nodiscard]] MaterialPresetCapability material_preset_capability(const MaterialPresetAsset&, MaterialPresetBackend);
[[nodiscard]] std::string_view material_preset_support_label(MaterialPresetSupport);
[[nodiscard]] std::span<const MaterialPresetControl> material_preset_controls();
[[nodiscard]] float material_preset_value(const VoxelMaterialDefinition&, MaterialPresetProperty);
[[nodiscard]] bool set_material_preset_value(VoxelMaterialDefinition&, MaterialPresetProperty, float, std::string* error = nullptr);
// Preserve physical gameplay properties; a preset replaces the complete visual definition.
[[nodiscard]] VoxelMaterialDefinition instantiate_material_preset(const MaterialPresetAsset&, const VoxelMaterialDefinition& physical);
[[nodiscard]] bool reset_material_preset_property(VoxelMaterialDefinition&, const MaterialPresetCatalog&, MaterialPresetProperty, std::string* error = nullptr);
[[nodiscard]] bool update_material_preset(VoxelMaterialDefinition&, const MaterialPresetAsset&, bool preserveOverrides, std::string* error = nullptr);
[[nodiscard]] bool write_material_preset(const std::filesystem::path&, const MaterialPresetAsset&, std::string* error = nullptr);
[[nodiscard]] std::optional<MaterialPresetAsset> read_material_preset(const std::filesystem::path&, std::string* error = nullptr);
[[nodiscard]] bool validate_material_preset(const MaterialPresetAsset&, std::string* error = nullptr);
}
