#include "dve/inverse_mask.hpp"
#include <iostream>
#include "dve/inverse_voxel_lod.hpp"
#include "dve/dvox.hpp"
#ifdef DVE_INVERSE_MIPS
#include "dve/render/texture_residency.hpp"
#include "dve/rgba8_png.hpp"
#include <png.h>
#ifdef DVE_ALPHA_SPV
void gpu_fit_levels(dve::render::PolygonTextureMipChain&);
#endif
#include <fstream>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>
#endif

namespace {
namespace fs=std::filesystem;
int cook_lod(const fs::path& path, const fs::path& folder, bool voxel, bool gpu) try {
    std::string error;
    if (fs::exists(folder)) throw std::runtime_error("Choose a new LOD folder");
    if (voxel) {
        const auto input=dve::read_dvox(path);
        if (!input.success) throw std::runtime_error(input.error);
        const auto fit=dve::fit_voxel_lod(input.asset);
        if (!fs::create_directories(folder) || !dve::write_dvox(folder/"visual.dvox",fit.proxy,{},&error))
            throw std::runtime_error("Cannot export proxy "+error);
        std::cout<<"Half resolution, visual only. Majority cells "<<fit.majority<<", protected "<<fit.bridges
                 <<", selected "<<fit.selected<<" of "<<fit.candidates<<", missing projected pixels "
                 <<fit.missingBefore<<" -> "<<fit.missingAfter<<'\n';
        return 0;
    }
#ifdef DVE_INVERSE_MIPS
    const auto size=fs::file_size(path);
    if (!size || size>128*1024*1024) throw std::runtime_error("Expected PNG up to 128 MiB");
    std::vector<unsigned char> bytes(size);
    std::ifstream input(path,std::ios::binary);
    if (!input.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(size)))
        throw std::runtime_error("Cannot read input");
    struct Reader { png_image png{}; ~Reader(){ png_image_free(&png); } } reader;
    auto& png=reader.png;
    png.version=PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&png,bytes.data(),bytes.size())) throw std::runtime_error(png.message);
    if (std::uint64_t(png.width)*png.height>16777216 || !(png.format & PNG_FORMAT_FLAG_ALPHA))
        throw std::runtime_error("Use a PNG with an alpha channel up to 16 megapixels");
    png.format=PNG_FORMAT_RGBA;
    dve::PolygonImage image;
    image.width=png.width; image.height=png.height; image.rgba8.resize(PNG_IMAGE_SIZE(png));
    if (!png_image_finish_read(&png,nullptr,image.rgba8.data(),0,nullptr)) throw std::runtime_error(png.message);
    auto chain=gpu ? dve::render::generate_texture_mips(image) :
        dve::render::generate_semantic_texture_mips(image,dve::render::TextureSemantic::Opacity);
    if (gpu) {
#ifdef DVE_ALPHA_SPV
        gpu_fit_levels(chain);
#else
        throw std::runtime_error("GPU baking needs Vulkan and DXC");
#endif
    }
    if (chain.levels.empty() || !fs::create_directories(folder)) throw std::runtime_error("Cannot create mip chain");
    unsigned level=0;
    for (const auto& mip:chain.levels) {
        if (!dve::write_rgba8_png(folder/("mip-"+std::to_string(level++)+".png"),mip.width,mip.height,mip.rgba8,&error))
            throw std::runtime_error(error);
    }
    std::cout<<level<<" opacity levels in "<<folder<<'\n';
    return 0;
#else
    throw std::runtime_error("Mip export requires render_bridge");
#endif
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
}

int main(int argc, char** argv) {
    if (argc==4 && (std::string_view(argv[3])=="voxel-lod" || std::string_view(argv[3])=="mips" || std::string_view(argv[3])=="gpu-mips"))
        return cook_lod(argv[1],argv[2],std::string_view(argv[3])=="voxel-lod",std::string_view(argv[3])=="gpu-mips");
    if (argc<3) {
        std::cerr<<"Usage: dve_cook_inverse alpha.png new_folder mips|gpu-mips | input.dvox new_folder voxel-lod\nOr dve_cook_inverse picture output_folder [size steps cutoff width_cm [negative]]\nOr append shadow size width_cm [side.png] or litho size width_cm thin_mm thick_mm absorption\nOr lantern size diameter_cm wall_cm separation_mm or engrave size width_cm depth_mm azimuth elevation\n";
        return 2;
    }
    dve::InverseMaskSettings settings;
    dve::InverseMaskResult result;
    std::string error, args;
    for (int i=3; i<argc; ++i) args+=std::string(" ")+argv[i];
    if ((!args.empty() && !dve::parse_inverse_mask(args,settings,error)) ||
        !dve::bake_inverse_mask(argv[1],argv[2],settings,result,error)) {
        std::cerr<<error<<'\n';
        return 1;
    }
    if (!result.summary.empty()) { std::cout<<result.folder<<" "<<result.summary<<'\n'; return 0; }
    std::cout<<result.folder<<" errors "<<result.before<<" -> "<<result.best
             <<" at step "<<result.iteration<<", last "<<result.last
             <<", fixed exposure "<<result.exposureError<<'\n';
}
