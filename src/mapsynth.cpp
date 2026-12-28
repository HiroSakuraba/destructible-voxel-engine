#include "dve/mapsynth.hpp"
#include "dve/voxel_textures.hpp"

#include <png.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace dve {
namespace {
using Image = std::shared_ptr<const VoxelNormalMap>;

} // namespace

std::vector<std::uint16_t> read_mapsynth_unorm16(const std::filesystem::path& path, std::uint32_t side) {
    // The ordinary RGBA8 PNG path would apply a transfer curve here.
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input || input.tellg() <= 0 || input.tellg() > 128 * 1024 * 1024)
        throw std::runtime_error("cannot read displacement PNG");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(input.tellg()));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("incomplete displacement PNG");
    struct Png {
        png_image image{};
        ~Png() { png_image_free(&image); }
    } png;
    auto& image = png.image;
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&image, bytes.data(), bytes.size()))
        throw std::runtime_error(image.message);
    if (image.width != side || image.height != side || image.format != PNG_FORMAT_LINEAR_Y)
        throw std::runtime_error("expected a matching 16-bit grayscale displacement PNG");
    const auto count = std::size_t(side) * side;
    std::vector<std::uint16_t> linear(count);
    if (!png_image_finish_read(&image, nullptr, linear.data(), 0, nullptr))
        throw std::runtime_error(image.message);
    return linear;
}

namespace {
Image read_height(const std::filesystem::path& path, std::uint32_t side) {
    const auto linear = read_mapsynth_unorm16(path, side);
    const auto count = linear.size();
    std::vector<std::uint8_t> rgba(count * 4);
    for (std::size_t i = 0; i < count; ++i) {
        const auto value = static_cast<std::uint8_t>((linear[i] + 128U) / 257U);
        rgba[4*i] = rgba[4*i+1] = rgba[4*i+2] = value;
        rgba[4*i+3] = 255;
    }
    return make_voxel_image(path.stem().string(), side, side, std::move(rgba), VoxelImageRole::Data);
}
}

std::optional<float> mapsynth_tile_meters(const std::filesystem::path& diffuse) {
    const auto name = diffuse.filename().string();
    for (const auto& preset : mapsynth_presets)
        if (name.starts_with(std::string(preset.stem) + "_diff_")) return preset.tileMeters;
    return std::nullopt;
}

std::optional<VoxelMaterialDefinition> import_mapsynth(
    const std::filesystem::path& diffuse, float tileMeters, std::string* error) {
    try {
        const auto name = diffuse.stem().string();
        const auto separator = name.rfind("_diff_");
        if (diffuse.extension() != ".png" || separator == std::string::npos ||
            separator == 0 || separator + 6 >= name.size())
            throw std::runtime_error("expected <stem>_diff_<size>.png");
        const auto stem = name.substr(0, separator);
        const auto suffix = name.substr(separator + 6);
        const auto file = [&](const char* channel) {
            return diffuse.parent_path() / (stem + "_" + channel + "_" + suffix + ".png");
        };
        if (!std::isfinite(tileMeters) || tileMeters < 0.0001F || tileMeters > 10000.0F)
            throw std::runtime_error("tile size must be in [0.0001, 10000] metres");
        std::string message;
        const auto load = [&](const std::filesystem::path& path, VoxelImageRole role) {
            auto image = import_voxel_texture(path, static_cast<std::uint8_t>(role), &message);
            if (!image) throw std::runtime_error(path.string() + ": " + message);
            return image;
        };
        VoxelMaterialDefinition result;
        result.name = "MapSynth " + stem;
        result.textureTileMeters = result.normalMapTileMeters = tileMeters;
        result.baseColorMap = load(diffuse, VoxelImageRole::Color);
        const auto side = result.baseColorMap->width;
        result.normalMap = import_voxel_normal_map(file("nor_gl"), &message, false);
        if (!result.normalMap) throw std::runtime_error(file("nor_gl").string() + ": " + message);
        auto rough = load(file("rough"), VoxelImageRole::Data);
        for (const auto* image : {result.baseColorMap.get(), result.normalMap.get(), rough.get()})
            if (image->width != side || image->height != side)
                throw std::runtime_error("all MapSynth maps must have the same square dimensions");
        std::vector<std::uint8_t> orm = rough->rgba8;
        for (std::size_t i = 0; i < orm.size(); i += 4) {
            orm[i+1] = orm[i];
            orm[i] = orm[i+3] = 255;
            orm[i+2] = 0;
        }
        result.ormMap = make_voxel_image(stem + "_orm_" + suffix, side, side,
                                         std::move(orm), VoxelImageRole::Data);
        result.heightMap = read_height(file("disp"), side);
        if (!result.heightMap || !result.ormMap) throw std::runtime_error("invalid material maps");
        return result;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return std::nullopt;
    }
}

std::optional<VoxelMaterialDefinition> import_mapsynth_flora(
    const std::filesystem::path& albedo, const std::filesystem::path& normal,
    float tileMeters, std::string* error) {
    if (!std::isfinite(tileMeters) || tileMeters < 0.0001F || tileMeters > 10000.0F) {
        if (error) *error = "invalid Flora tile size";
        return {};
    }
    auto color = import_voxel_texture(albedo, 1, error);
    if (!color) return {};
    auto vectors = import_voxel_normal_map(normal, error, false);
    if (!vectors) return {};
    const auto side = color->width;
    if (side != color->height || vectors->width != side || vectors->height != side) {
        if (error) *error = "Flora maps must have matching square dimensions";
        return {};
    }
    auto rgb = color->rgba8;
    std::vector<std::uint8_t> orm(rgb.size(), 255);
    for (std::size_t i = 0; i < rgb.size(); i += 4) {
        orm[i+1] = rgb[i+3];
        orm[i+2] = 0;
        rgb[i+3] = 255;
    }
    VoxelMaterialDefinition surface;
    surface.name = "Flora " + albedo.stem().string();
    surface.normalMapTileMeters = surface.textureTileMeters = tileMeters;
    surface.normalMap = std::move(vectors);
    surface.baseColorMap = make_voxel_image(color->name, side, side, std::move(rgb), VoxelImageRole::Color, error);
    surface.ormMap = make_voxel_image(color->name + "_orm", side, side, std::move(orm), VoxelImageRole::Data, error);
    if (!surface.baseColorMap || !surface.ormMap) return {};
    return surface;
}

bool apply_mapsynth(CookedPolygonAsset& asset, std::size_t slot,
                    const VoxelMaterialDefinition& surface, std::string* error) {
    if (slot >= asset.materials.size() || slot >= asset.materialBindings.size() ||
        !surface.baseColorMap || !surface.ormMap || !surface.normalMap ||
        !material_textures_valid(surface) || !material_normal_map_valid(surface)) {
        if (error) *error = "invalid material slot or incomplete MapSynth surface";
        return false;
    }
    // Stage the change so invalid bindings leave the input intact.
    auto updated = asset;
    const auto& old = asset.materials[slot];
    auto& material = updated.materials[slot];
    material = surface;
    material.densityKilogramsPerCubicMeter = old.densityKilogramsPerCubicMeter;
    material.structuralStrength = old.structuralStrength;
    material.fractureResistance = old.fractureResistance;
    material.flammability = old.flammability;
    material.thermalConductivity = old.thermalConductivity;
    material.structural = old.structural;
    auto& binding = updated.materialBindings[slot];
    const bool doubleSided = binding.doubleSided;
    binding = {};
    binding.doubleSided = doubleSided;
    binding.mapping.mappingMode = MaterialMappingMode::ObjectTriplanar;
    binding.mapping.triplanarScale = 1.0F / surface.textureTileMeters;
    binding.mapping.triplanarBlendSharpness = surface.textureSharpness;
    binding.normalScale = surface.normalMapStrength;
    const auto sampler = static_cast<std::uint32_t>(updated.samplers.size());
    updated.samplers.emplace_back();
    const auto bind = [&](const Image& map, PolygonTextureBinding& channel) {
        const auto index = static_cast<std::uint32_t>(updated.images.size());
        updated.images.push_back({map->name, "image/raw", map->width, map->height, map->rgba8});
        channel.texture = static_cast<std::uint32_t>(updated.textures.size());
        updated.textures.push_back({map->name,index,sampler});
    };
    bind(surface.baseColorMap, binding.baseColor);
    bind(surface.normalMap, binding.normal);
    bind(surface.ormMap, binding.metallicRoughness);
    if (surface.heightMap) bind(surface.heightMap, binding.height);
    // The height channel is bound for authoring. The normalized export has
    // no physical depth, so leave parallax disabled until the artist sets it.
    material.baseColorMap.reset();
    material.normalMap.reset();
    material.ormMap.reset();
    material.heightMap.reset();
    updated.contentHash = polygon_asset_content_hash(updated);
    const auto valid = validate_polygon_asset(updated);
    if (!valid) {
        if (error) *error = valid.message;
        return false;
    }
    asset = std::move(updated);
    return true;
}
} // namespace dve
