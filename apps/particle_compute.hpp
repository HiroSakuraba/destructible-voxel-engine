#pragma once
#include "dve/grid_fluid.hpp"
#include "dve/voxel_object.hpp"
#include "dve/rtp_volume_view.hpp"
#include <filesystem>
#include <memory>
namespace dve::player {
class FoundryCompute {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    FoundryCompute(const std::filesystem::path&,bool gpu,bool report);
    ~FoundryCompute();
    GridFluidTelemetry advance(GridFluidState&,float dt);
    void emit(float clock,unsigned mask,std::vector<rtp::LitParticle>&);
    void setApron(const VoxelObject&);
    void coolant(double seconds,bool gpu,std::vector<rtp::LitParticle>&);
};
}
