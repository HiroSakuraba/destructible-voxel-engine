// Forge sends a cubic mask in Y,Z,X order (Y up) via the job directory.
// Reuse DVE's mesh, relief and voxel writers. Verify assets before publishing.
#include "inverse_optics_internal.hpp"
#include "dve/dvox.hpp"
#include "dve/polygon_asset.hpp"
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

int main() try {
    using namespace dve;
    unsigned n{};
    float widthMm{};
    bool polygon{}, voxel{}, relief{}, printPlate{};
    std::ifstream job("geometry.txt");
    if (!(job >> n >> widthMm >> polygon >> voxel >> relief >> printPlate) ||
        n < 8 || n > 256 || !(widthMm >= 1 && widthMm <= 5000))
        throw std::runtime_error("Invalid geometry settings");
    const float pitch = widthMm / (1000.F * n);
    optics::Bytes solid;
    if (voxel || ((polygon || printPlate) && !relief)) {
        solid.resize(n*n*n);
        std::ifstream f("solid.raw",std::ios::binary);
        if (!f.read(reinterpret_cast<char*>(solid.data()),solid.size()) || f.peek()!=EOF)
            throw std::runtime_error("Invalid voxel count");
    }
    if (voxel) {
        CookedVoxelAsset vox;
        vox.voxelSizeMeters=pitch;
        auto& air=vox.materials.emplace_back();
        air.name="Air"; air.baseColor={0,0,0,0}; air.structural=false; air.densityKilogramsPerCubicMeter=0;
        auto& metal=vox.materials.emplace_back();
        metal.name="Shadow bronze"; metal.baseColor={.24F,.12F,.06F,1};
        metal.metallic=.8F; metal.roughness=.35F; metal.densityKilogramsPerCubicMeter=8500;
        for (unsigned i=0;i<solid.size();++i) if (solid[i])
            vox.object.set_voxel({int(i%n)-int(n/2),int(i/(n*n)),int(i/n%n)-int(n/2)},1);
        std::string error;
        if (!write_dvox("design.dvox",vox,{},&error)) throw std::runtime_error(error);
        const auto check=read_dvox("design.dvox");
        if (!check.success || check.asset.object.occupied_voxel_count()!=vox.object.occupied_voxel_count())
            throw std::runtime_error("Voxel verification failed: "+check.error);
    }
    if (polygon || printPlate) {
        ImportedMesh mesh;
        if (relief) {
            optics::Grid heights(n*n);
            for (auto& h:heights)
                if (!(job>>h) || !(h>0 && h<=5000)) throw std::runtime_error("Invalid relief thickness");
            mesh=optics::plate(heights,n,widthMm*.001F,"Inverse relief");
            if (printPlate) optics::stl("design.stl",mesh);
        } else mesh=optics::shell(solid,n,pitch,{});
        if (polygon) {
            optics::meshFile("design.dmesh",std::move(mesh),false);
            if (auto check=read_dmesh("design.dmesh"); !check)
                throw std::runtime_error("Mesh verification failed: "+check.error);
        }
    }
    return 0;
} catch (const std::exception& ex) {
    std::cerr<<ex.what()<<'\n';
    return 1;
}
