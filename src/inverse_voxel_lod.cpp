#include "dve/inverse_voxel_lod.hpp"
#include <algorithm>
#include <array>
#include <map>

namespace dve {
namespace {
struct Cell {
    std::array<MaterialId,8> ids{};
    unsigned count{}, mask{};
    bool keep{}, optional{};
};
using Column = std::array<int,2>;
auto columns(Int3 p) {
    return std::array<Column,3>{{{p.x,p.y},{p.y,p.z},{p.z,p.x}}};
}
}

VoxelLodFit fit_voxel_lod(const CookedVoxelAsset& source) {
    VoxelLodFit out(source.object.id());
    out.proxy.materials=source.materials;
    out.proxy.voxelSizeMeters=source.voxelSizeMeters*2;
    out.proxy.voxelScale=source.voxelScale;
    std::map<Int3,Cell> cells;
    for (const auto& [key,brick] : source.object.bricks()) {
        brick.occupancy().for_each_set([&](std::uint16_t index) {
            const auto p=global_from_local(key,local_from_index_unchecked(index));
            auto& c=cells[{floor_div(p.x,2),floor_div(p.y,2),floor_div(p.z,2)}];
            const unsigned bit=(unsigned(p.x)&1U) | ((unsigned(p.y)&1U)<<1) | ((unsigned(p.z)&1U)<<2);
            c.mask |= 1U<<bit;
            c.ids[c.count++]=brick.material(index);
        });
    }
    out.candidates=cells.size();
    std::array<std::map<Column,unsigned>,3> projections;
    auto update=[&](Int3 p,bool add) {
        const auto keys=columns(p);
        for (unsigned axis=0;axis<3;++axis) {
            auto& n=projections[axis][keys[axis]];
            if (add) ++n;
        }
    };
    auto misses=[&]() {
        std::size_t n=0;
        for (const auto& view:projections)
            for (const auto& entry:view) n+=entry.second==0;
        return n;
    };
    for (auto& [p,c]:cells) {
        c.keep=c.count>=4;
        out.majority+=c.keep;
        update(p,c.keep);
    }
    out.missingBefore=misses();
    // Preserve every face-connected coarse path, including across brick boundaries.
    const auto lock=[&](Int3 p,Cell& c) {
        if (c.keep) return;
        c.keep=true;
        ++out.bridges;
        update(p,true);
    };
    for (auto& [p,c]:cells) {
        constexpr Int3 offsets[]={{1,0,0},{0,1,0},{0,0,1}};
        constexpr unsigned faces[]={0xaa,0xcc,0xf0};
        for (unsigned axis=0;axis<3;++axis) {
            const auto d=offsets[axis];
            const auto q=cells.find({p.x+d.x,p.y+d.y,p.z+d.z});
            if (q==cells.end()) continue;
            if (((c.mask & faces[axis]) >> (1U<<axis)) & q->second.mask) {
                lock(p,c);
                lock(q->first,q->second);
            }
        }
    }
    // Greedy coordinate descent on missed silhouette pixels plus a cell cost.
    // A coarse cell can supply at most three missing rays. Resolve ties in XYZ order.
    for (unsigned gain=3;gain>0;--gain) {
        for (auto& [p,c]:cells) {
            if (c.keep) continue;
            const auto keys=columns(p);
            unsigned saved=0;
            for (unsigned axis=0;axis<3;++axis) saved+=projections[axis].at(keys[axis])==0;
            if (saved<gain) continue;
            c.optional=c.keep=true;
            update(p,true);
        }
    }
    // A later choice may have made an earlier ray cover redundant.
    for (auto& [p,c]:cells) {
        if (!c.optional) continue;
        const auto keys=columns(p);
        if (projections[0].at(keys[0])>1 && projections[1].at(keys[1])>1 &&
            projections[2].at(keys[2])>1) {
            c.keep=false;
            for (unsigned axis=0;axis<3;++axis) --projections[axis].at(keys[axis]);
        }
    }
    for (auto& [p,c]:cells) {
        if (!c.keep) continue;
        MaterialId chosen=kAirMaterial;
        unsigned most=0;
        for (unsigned i=0;i<c.count;++i) {
            const auto id=c.ids[i];
            const auto votes=unsigned(std::count(c.ids.begin(),c.ids.begin()+c.count,id));
            if (votes>most || (votes==most && id<chosen)) { chosen=id; most=votes; }
        }
        (void)out.proxy.object.set_voxel(p,chosen);
        ++out.selected;
    }
    out.missingAfter=misses();
    return out;
}
} // namespace dve
