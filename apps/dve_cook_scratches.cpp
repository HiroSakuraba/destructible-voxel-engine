#include "dve/scratch_finish.hpp"
#include "dve/mapsynth.hpp"
#include "dve/editor_materials.hpp"
#include <charconv>
#include <iostream>
#include <stdexcept>

namespace {
template<class T> T number(std::string_view text) {
    T value{};
    const auto parsed=std::from_chars(text.data(),text.data()+text.size(),value);
    if (parsed.ec!=std::errc{} || parsed.ptr!=text.data()+text.size())
        throw std::invalid_argument("Invalid number: "+std::string(text));
    return value;
}
}

int main(int argc,char** argv) {
    using namespace dve;
    namespace fs=std::filesystem;
    try {
        if (argc==1 || std::string_view(argv[1])=="--help") {
            std::cout<<"dve_cook_scratches --output finish.dvematerials [--style 0..7] [--seed N] [--size 512|1024|2048] [--tile-m M]\n"
                       "For a mesh use --input original.dmesh --slot N --output scratched.dmesh\n";
            for (unsigned i=0;i<scratch_styles.size();++i) std::cout<<i<<" "<<scratch_styles[i]<<"\n";
            std::cout<<"Wear without pictures (docs/SURFACE_WEAR.md): --look NAME, more dials with --set \"wax=.5 flakes=.8\";\n"
                       "with a mesh, --keep 1 leaves the slot's own colour and textures and only wears them\n";
            for (const auto& look : surface_wear_looks()) std::cout<<look.name<<"  "<<look.label<<" ("<<look.family<<")\n";
            return 0;
        }
        fs::path input,output;
        unsigned style=0,slot=0,side=1024;
        std::uint64_t seed=7;
        float tile=0;
        std::string look,dials;
        bool keep=false;
        for (int i=1;i<argc;++i) {
            const std::string_view flag=argv[i];
            if (++i>=argc) throw std::invalid_argument("Missing option value");
            if (flag=="--input") input=argv[i];
            else if (flag=="--output") output=argv[i];
            else if (flag=="--style") style=number<unsigned>(argv[i]);
            else if (flag=="--seed") seed=number<std::uint64_t>(argv[i]);
            else if (flag=="--slot") slot=number<unsigned>(argv[i]);
            else if (flag=="--size") side=number<unsigned>(argv[i]);
            else if (flag=="--tile-m") tile=number<float>(argv[i]);
            else if (flag=="--look") look=argv[i];
            else if (flag=="--set") dials+=std::string(" ")+argv[i];
            else if (flag=="--keep") keep=number<unsigned>(argv[i])!=0;
            else throw std::invalid_argument("Unexpected option: "+std::string(flag));
        }
        if (output.extension()!=(input.empty()?".dvematerials":".dmesh") || fs::exists(output))
            throw std::invalid_argument("Choose a new output path with the appropriate extension");
        if (!look.empty() || !dials.empty()) {
            std::string error;
            VoxelMaterialDefinition finish;
            finish.name="Worn surface";
            if (!look.empty()) {
                const auto* known=find_surface_wear_look(look);
                if (!known) throw std::invalid_argument("There is no look '"+look+"'; --help lists them");
                finish=make_surface_wear_material(*known);
            }
            if (input.empty()) {
                if (!parse_surface_wear(dials,finish.wear,&finish,&error)) throw std::invalid_argument(error);
                auto library=editor::EditorMaterialLibrary::make_default();
                if (!library.upsert({library.next_available_id(),std::move(finish),false},&error) || !library.save(output,&error)) throw std::runtime_error(error);
            } else {
                auto mesh=read_dmesh(input);
                if (!mesh) throw std::runtime_error(mesh.error);
                if (slot>=mesh.asset.materials.size()) throw std::invalid_argument("Invalid mesh slot");
                auto& material=mesh.asset.materials[slot];
                if (keep) material.wear=finish.wear;
                else {
                    material.name=finish.name; material.baseColor=finish.baseColor; material.metallic=finish.metallic; material.roughness=finish.roughness;
                    material.shadingModel=finish.shadingModel; material.clearCoat=finish.clearCoat; material.clearCoatRoughness=finish.clearCoatRoughness; material.wear=finish.wear;
                }
                if (!parse_surface_wear(dials,material.wear,keep?nullptr:&material,&error)) throw std::invalid_argument(error);
                mesh.asset.contentHash=polygon_asset_content_hash(mesh.asset);
                if (!write_dmesh(output,mesh.asset,&error)) throw std::runtime_error(error);
            }
            std::cout<<"Saved "<<output<<"\n";
            return 0;
        }
        auto surface=scratch_base(style);
        if (tile!=0) surface.textureTileMeters=tile;
        if (!(surface.textureTileMeters>=.0001F && surface.textureTileMeters<=10000.0F))
            throw std::invalid_argument("Invalid tile width");
        std::string error;
        if (input.empty()) {
            auto library=editor::EditorMaterialLibrary::make_default();
            auto finish=make_scratch_finish(surface,style,seed,side);
            if (!library.upsert({library.next_available_id(),std::move(finish),false},&error) ||
                !library.save(output,&error)) throw std::runtime_error(error);
        } else {
            auto mesh=read_dmesh(input);
            if (!mesh) throw std::runtime_error(mesh.error);
            if (slot>=mesh.asset.materials.size()) throw std::invalid_argument("Invalid mesh slot");
            const auto& old=mesh.asset.materials[slot];
            const auto& binding=mesh.asset.materialBindings[slot];
            if (binding.baseColor.texture || binding.normal.texture || binding.metallicRoughness.texture ||
                binding.emissive.texture || binding.opacity.texture || binding.height.texture ||
                !old.layers.empty() || material_has_textures(old) || old.normalMap)
                throw std::invalid_argument("Use a plain material slot to avoid replacing existing texture bindings");
            if (style<4) {
                surface.baseColor=old.baseColor;
                surface.metallic=old.metallic;
                surface.roughness=old.roughness;
            }
            auto finish=make_scratch_finish(surface,style,seed,side);
            if (!apply_mapsynth(mesh.asset,slot,finish,&error) || !write_dmesh(output,mesh.asset,&error))
                throw std::runtime_error(error);
        }
        std::cout<<"Saved "<<output<<"\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<"dve_cook_scratches: "<<e.what()<<"\n";
        return 1;
    }
}
