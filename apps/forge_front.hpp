#pragma once

#include "dve/player/player_renderer.hpp"
#include "dve/voxel_object.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace dve::player {

// Standalone Y-up Forge preview. The arrival field is baked once, then only
// cells crossing an event boundary are edited on the native voxel object.
class FrontPreview {
    struct Event { unsigned tick, index; MaterialId material; };
    VoxelObject solid_{806};
    GameRenderObject object_{};
    std::array<VoxelMaterialDefinition,4> palette_{};
    std::vector<Event> events_;
    std::vector<unsigned> stock_;
    std::size_t cursor_{};
    unsigned n_{}, mode_{}, duration_{};
    int previous_{-1};

    void write(unsigned i, MaterialId id) {
        (void)solid_.set_voxel({int(i%n_),int(i/n_/n_),int(i/n_%n_)},id);
    }

public:
    explicit FrontPreview(const std::filesystem::path& path) {
        std::ifstream in(path,std::ios::binary);
        char tag[8];
        if (!in.read(tag,8) || std::string_view(tag,8)!="DVEFRNT1")
            throw std::runtime_error("Invalid front header");
        auto word=[&]() -> unsigned {
            unsigned char bytes[2];
            if (!in.read(reinterpret_cast<char*>(bytes),2)) throw std::runtime_error("Truncated front");
            return bytes[0]+256U*bytes[1];
        };
        n_=word(); mode_=word(); duration_=word();
        if (n_<8 || n_>96 || mode_>4 || duration_<1 || duration_>120)
            throw std::runtime_error("Invalid front dimensions, mode or playback length");
        for (unsigned i=0;i<n_*n_*n_;++i) {
            const auto arrival=word();
            if (arrival==65535) continue; // air
            stock_.push_back(i);
            write(i,1);
            if (arrival==65534) continue; // protected, isolated or beyond the selected time
            events_.push_back({arrival,i,2});
            events_.push_back({arrival+3600,i,MaterialId(mode_==1 || mode_==3 ? 3 : 0)});
            if (mode_==3) events_.push_back({arrival+11000,i,0});
        }
        if (stock_.empty() || in.peek()!=EOF) throw std::runtime_error("Empty or oversized front");
        std::sort(events_.begin(),events_.end(),[](auto a,auto b){ return a.tick<b.tick; });
        constexpr Float4 base[]={{.55F,.21F,.06F,1},{.41F,.48F,.55F,1},{.68F,.54F,.37F,1},
                                 {.36F,.15F,.05F,1},{.36F,.71F,.94F,1}};
        constexpr Float4 edge[]={{.16F,.53F,.31F,1},{.77F,.27F,.05F,1},{.24F,.16F,.09F,1},
                                 {1,.32F,.02F,1},{.08F,.36F,.62F,1}};
        palette_[1].baseColor=base[mode_];
        palette_[1].metallic=mode_<2 ? .68F : 0.F;
        palette_[1].roughness=mode_==4 ? .14F : .46F;
        palette_[2].baseColor=edge[mode_];
        palette_[3].baseColor=mode_==1 ? Float4{.31F,.055F,.014F,1} : Float4{.018F,.011F,.009F,1};
        palette_[3].roughness=.94F;
        if (mode_==3) palette_[2].emissive={4.F,.45F,.025F};
        object_.kind=GameGeometryKind::Voxel;
        object_.id=806;
        object_.voxels=&solid_;
        object_.materials=palette_;
        object_.voxelSizeMeters=2.F/n_;
        object_.transform.position={-1,-1,-1};
    }

    void apply(PlayerRenderView& view,double seconds) {
        const double cycle=std::fmod(std::max(0.,seconds),duration_+1.);
        const int tick=int(65533.*std::floor(cycle*12.)/(12.*duration_));
        if (tick<previous_) {
            for (auto i:stock_) write(i,1);
            cursor_=0;
        }
        previous_=tick;
        while (cursor_<events_.size() && events_[cursor_].tick<=unsigned(tick)) {
            const auto& event=events_[cursor_++];
            write(event.index,event.material);
        }
        view.objects=solid_.bricks().empty() ? std::span<const GameRenderObject>{} : std::span(&object_,1);
        view.camera={{2.3F,2.15F,3.3F},{0,-.12F,0},{0,1,0},.68F,.05F,35.F};
        if (mode_==2) view.camera.position={-4.0F,1.35F,1.65F};
        if (mode_==3) view.camera.position={-2.3F,1.65F,3.05F};
        view.environment.sunDirection={-.45F,.8F,.35F};
        view.environment.sunIntensity=mode_==3 ? 1.25F : 2.2F;
        view.environment.skyColor={.07F,.105F,.17F};
        view.environment.groundColor={.12F,.10F,.09F};
    }
};

} // namespace dve::player
