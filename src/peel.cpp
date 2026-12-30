#include "dve/peel.hpp"
#include "dve/mapsynth.hpp"
#include "dve/voxel_textures.hpp"

#include <zlib.h>
#include <algorithm>
#include <fstream>
#include <map>
#include <stdexcept>

namespace dve {
namespace {
using Bytes = std::vector<std::byte>;
using Files = std::map<std::string,Bytes>;
namespace fs = std::filesystem;
constexpr std::size_t limit = 384U*1024U*1024U;

Bytes read_file(const fs::path& path) {
    std::ifstream input(path,std::ios::binary|std::ios::ate);
    const auto size=input.tellg();
    if (!input || size<=0 || size>static_cast<std::streamoff>(limit))
        throw std::runtime_error("Cannot read Peel file: "+path.string());
    Bytes bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()),bytes.size()))
        throw std::runtime_error("Incomplete Peel file");
    return bytes;
}

// Peel's fflate export writes the sizes in each local header. Work entirely
// in memory, with no extraction to filesystem paths from the archive.
Files read_zip(const fs::path& path) {
    auto data=read_file(path);
    const auto get=[&](std::size_t offset,unsigned count) {
        if (offset+count>data.size()) throw std::runtime_error("Truncated Peel ZIP");
        std::uint32_t value=0;
        for (unsigned i=0;i<count;++i) value |= std::to_integer<std::uint32_t>(data[offset+i])<<(8*i);
        return value;
    };
    Files files;
    std::size_t cursor=0, total=0;
    while (get(cursor,4)==0x04034b50U) {
        const auto flags=get(cursor+6,2), method=get(cursor+8,2);
        const auto checksum=get(cursor+14,4), compressed=get(cursor+18,4), size=get(cursor+22,4);
        const auto length=get(cursor+26,2), extra=get(cursor+28,2);
        const auto start=cursor+30+length+extra;
        if ((flags&9U) || start+compressed>data.size() || size>limit-total ||
            files.size()>=256 || !length || !size || (method!=0 && method!=8))
            throw std::runtime_error("Unsupported or oversized Peel ZIP entry");
        std::string name(reinterpret_cast<const char*>(data.data()+cursor+30),length);
        if (name.find_first_of("/\\")!=std::string::npos || !name.ends_with(".png"))
            throw std::runtime_error("Expected flat PNG files from Peel's texture export");
        auto [it,inserted]=files.emplace(name,Bytes(size));
        if (!inserted) throw std::runtime_error("Duplicate Peel ZIP entry");
        auto& result=it->second;
        if (method==0) {
            if (compressed!=size) throw std::runtime_error("Invalid stored ZIP size");
            std::copy_n(data.begin()+start,size,result.begin());
        } else {
            z_stream stream{};
            stream.next_in=reinterpret_cast<Bytef*>(data.data()+start);
            stream.avail_in=compressed;
            stream.next_out=reinterpret_cast<Bytef*>(result.data());
            stream.avail_out=size;
            if (inflateInit2(&stream,-MAX_WBITS)!=Z_OK) throw std::runtime_error("ZIP decoder unavailable");
            const auto status=inflate(&stream,Z_FINISH);
            inflateEnd(&stream);
            if (status!=Z_STREAM_END || stream.total_out!=size || stream.total_in!=compressed)
                throw std::runtime_error("Invalid compressed Peel entry");
        }
        if (crc32(0,reinterpret_cast<const Bytef*>(result.data()),size)!=checksum)
            throw std::runtime_error("Peel ZIP checksum mismatch");
        total+=size;
        cursor=start+compressed;
    }
    if (get(cursor,4)!=0x02014b50U || files.empty()) throw std::runtime_error("Invalid Peel ZIP");
    return files;
}
} // namespace

std::optional<VoxelMaterialDefinition> import_peel(const fs::path& path, float tileMeters,
    std::string* error, std::string_view stem, bool flipGreen) {
    try {
        if (!(tileMeters>=0.0001F && tileMeters<=10000.0F))
            throw std::runtime_error("Invalid Peel tile width");
        std::string name(stem);
        Files files;
        if (path.extension()==".zip") {
            files=read_zip(path);
            if (name.empty()) {
                for (const auto& entry:files) {
                    const auto& file=entry.first;
                    if (!file.ends_with("_normal.png")) continue;
                    if (!name.empty()) throw std::runtime_error("Multiple Peel surfaces. Choose a stem with --set or import a loose color PNG.");
                    name=file.substr(0,file.size()-11);
                }
            }
        } else {
            if (path.extension()!=".png" || !stem.empty()) throw std::runtime_error("Select a Peel color PNG or ZIP");
            name=path.stem().string();
            for (const auto* suffix:{"","_normal","_roughness","_ao","_height"}) {
                const auto file=name+suffix+".png";
                files.emplace(file,read_file(path.parent_path()/file));
            }
        }
        if (name.empty()) throw std::runtime_error("No Peel relief set found");
        std::string message;
        auto decode=[&](const char* suffix,VoxelImageRole role) {
            const auto key=name+suffix+".png";
            const auto it=files.find(key);
            if (it==files.end()) throw std::runtime_error("Missing "+key);
            auto map=role==VoxelImageRole::Normal ?
                decode_voxel_normal_map(it->second,key,&message,flipGreen) :
                decode_voxel_texture(it->second,key,static_cast<std::uint8_t>(role),&message);
            if (!map) throw std::runtime_error(key+": "+message);
            return map;
        };
        VoxelMaterialDefinition surface;
        surface.name="Peel "+name;
        surface.textureTileMeters=surface.normalMapTileMeters=tileMeters;
        surface.baseColorMap=decode("",VoxelImageRole::Color);
        surface.normalMap=decode("_normal",VoxelImageRole::Normal);
        surface.heightMap=decode("_height",VoxelImageRole::Data);
        auto rough=decode("_roughness",VoxelImageRole::Data);
        auto ao=decode("_ao",VoxelImageRole::Data);
        const auto width=surface.baseColorMap->width, height=surface.baseColorMap->height;
        for (auto* map : {surface.normalMap.get(),surface.heightMap.get(),rough.get(),ao.get()})
            if (map->width!=width || map->height!=height)
                throw std::runtime_error("Peel maps must have matching dimensions");
        std::vector<std::uint8_t> orm(ao->rgba8.size());
        for (std::size_t i=0;i<orm.size();i+=4) {
            orm[i]=ao->rgba8[i];
            orm[i+1]=rough->rgba8[i];
            orm[i+2]=0;
            orm[i+3]=255;
        }
        surface.ormMap=make_voxel_image(name+"_orm",width,height,std::move(orm),VoxelImageRole::Data,&message);
        if (!surface.ormMap) throw std::runtime_error(message);
        return surface;
    } catch (const std::exception& e) {
        if (error) *error=e.what();
        return {};
    }
}

std::vector<VoxelMaterialDefinition> split_peel_atlas(
    const VoxelMaterialDefinition& atlas, unsigned columns, unsigned rows) {
    if (!columns || !rows || columns > 255 || rows > 255 || columns * rows > 255 ||
        !atlas.baseColorMap || !atlas.normalMap || !atlas.ormMap || !atlas.heightMap ||
        atlas.baseColorMap->width % columns || atlas.baseColorMap->height % rows)
        throw std::invalid_argument("Peel atlas needs a regular grid of up to 255 tiles");
    const auto w = atlas.baseColorMap->width / columns;
    const auto h = atlas.baseColorMap->height / rows;
    std::vector<VoxelMaterialDefinition> tiles;
    tiles.reserve(columns * rows);
    for (unsigned y = 0; y < rows; ++y) {
        for (unsigned x = 0; x < columns; ++x) {
            auto& tile = tiles.emplace_back(atlas);
            const auto suffix = "_" + std::to_string(x) + "_" + std::to_string(y);
            tile.name += suffix;
            const auto crop = [&](const VoxelNormalMap& image, VoxelImageRole role) {
                if (image.width != w * columns || image.height != h * rows ||
                    image.rgba8.size() != std::size_t(image.width) * image.height * 4U)
                    throw std::invalid_argument("Peel atlas channel dimensions differ");
                std::vector<std::uint8_t> pixels(std::size_t(w) * h * 4U);
                for (unsigned row = 0; row < h; ++row) {
                    const auto index = (std::size_t(y * h + row) * image.width + x * w) * 4U;
                    std::copy_n(image.rgba8.begin() + index, w * 4U, pixels.begin() + std::size_t(row) * w * 4U);
                }
                std::string error;
                auto map = make_voxel_image(image.name + suffix, w, h, std::move(pixels), role, &error);
                if (!map) throw std::runtime_error(error);
                return map;
            };
            tile.baseColorMap = crop(*atlas.baseColorMap, VoxelImageRole::Color);
            tile.normalMap = crop(*atlas.normalMap, VoxelImageRole::Normal);
            tile.ormMap = crop(*atlas.ormMap, VoxelImageRole::Data);
            tile.heightMap = crop(*atlas.heightMap, VoxelImageRole::Data);
        }
    }
    return tiles;
}

void convert_peel_normals(CookedPolygonAsset& asset) {
    std::map<std::uint32_t,std::uint32_t> converted;
    for (auto& binding : asset.materialBindings) {
        if (!binding.normal.texture) continue;
        const auto index = *binding.normal.texture;
        const auto found=converted.find(index);
        if (found!=converted.end()) {
            binding.normal.texture=found->second;
            continue;
        }
        auto texture=asset.textures.at(index);
        auto image=asset.images.at(texture.imageIndex);
        for (std::size_t i=1;i<image.rgba8.size();i+=4) image.rgba8[i]=255-image.rgba8[i];
        image.name+="_peel";
        texture.name+="_peel";
        texture.imageIndex=static_cast<std::uint32_t>(asset.images.size());
        asset.images.push_back(std::move(image));
        const auto id=static_cast<std::uint32_t>(asset.textures.size());
        asset.textures.push_back(std::move(texture));
        converted.emplace(index,id);
        binding.normal.texture=id;
    }
    asset.contentHash=polygon_asset_content_hash(asset);
}

bool apply_peel(CookedPolygonAsset& asset,std::size_t slot,
                const VoxelMaterialDefinition& surface,std::string* error) {
    if (!apply_mapsynth(asset,slot,surface,error)) return false;
    asset.materialBindings[slot].ormOcclusionStrength=1.0F;
    asset.contentHash=polygon_asset_content_hash(asset);
    return true;
}
} // namespace dve
