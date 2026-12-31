#include "dve/inverse_voxel_lod.hpp"
#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <limits>
#include <cstddef>
#include <cstdint>

namespace dve {
namespace {
struct Cell {
    std::array<MaterialId,8> ids{};
    unsigned count{}, mask{};
    bool keep{}, optional{};
};
using Column = std::array<std::int64_t,2>;
constexpr unsigned views=9;
auto columns(Int3 p) {
    // Six diagonal views disambiguate cells hidden in all three cardinal projections.
    const std::int64_t x=p.x,y=p.y,z=p.z;
    return std::array<Column,views>{{{x,y},{y,z},{z,x},{x+y,z},{x-y,z},
                                      {y+z,x},{y-z,x},{z+x,y},{z-x,y}}};
}

void collect(std::map<Int3,Cell>& cells, BrickKey key, const Brick& brick) {
    brick.occupancy().for_each_set([&](std::uint16_t index) {
        const auto p=global_from_local(key,local_from_index_unchecked(index));
        auto& c=cells[{floor_div(p.x,2),floor_div(p.y,2),floor_div(p.z,2)}];
        const unsigned bit=(unsigned(p.x)&1U) | ((unsigned(p.y)&1U)<<1) | ((unsigned(p.z)&1U)<<2);
        c.mask |= 1U<<bit;
        c.ids[c.count++]=brick.material(index);
    });
}

void solve(std::map<Int3,Cell>& cells,VoxelLodFit& out) {
    out.candidates=cells.size();
    std::array<std::map<Column,unsigned>,views> projections;
    auto update=[&](Int3 p,bool add) {
        const auto keys=columns(p);
        for (unsigned axis=0;axis<views;++axis) {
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
        c.keep=c.keep || c.count>=4;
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
    // A coarse cell can supply at most nine missing rays. Resolve ties in XYZ order.
    for (unsigned gain=views;gain>0;--gain) {
        for (auto& [p,c]:cells) {
            if (c.keep) continue;
            const auto keys=columns(p);
            unsigned saved=0;
            for (unsigned axis=0;axis<views;++axis) saved+=projections[axis].at(keys[axis])==0;
            if (saved<gain) continue;
            c.optional=c.keep=true;
            update(p,true);
        }
    }
    // A later choice may have made an earlier ray cover redundant.
    for (auto& [p,c]:cells) {
        if (!c.optional) continue;
        const auto keys=columns(p);
        bool redundant=true;
        for (unsigned axis=0;axis<views;++axis)
            if (projections[axis].at(keys[axis])<=1) { redundant=false; break; }
        if (redundant) {
            c.keep=false;
            for (unsigned axis=0;axis<views;++axis) --projections[axis].at(keys[axis]);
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
}
}

VoxelLodFit fit_voxel_lod(const CookedVoxelAsset& source) {
    VoxelLodFit out(source.object.id());
    out.proxy.materials=source.materials;
    out.proxy.voxelSizeMeters=source.voxelSizeMeters*2;
    out.proxy.voxelScale=source.voxelScale;
    std::map<Int3,Cell> cells;
    for (const auto& [key,brick] : source.object.bricks()) {
        collect(cells,key,brick);
    }
    solve(cells,out);
    return out;
}

std::size_t VisualVoxelCache::update(const VoxelObject& source) {
    if (source.revision()==revision_) return 0;
    constexpr BrickKey directions[]={{-1,0,0},{1,0,0},{0,-1,0},{0,1,0},{0,0,-1},{0,0,1}};
    std::set<BrickKey> dirty;
    auto mark=[&](BrickKey k) {
        dirty.insert(k);
        for (auto d:directions) {
            BrickKey next{k.x+d.x,k.y+d.y,k.z+d.z};
            if (source.find_brick(next)) dirty.insert(next);
        }
    };
    for (auto it=snapshot_.begin();it!=snapshot_.end();) {
        if (source.find_brick(it->first)) { ++it; continue; }
        mark(it->first);
        it=snapshot_.erase(it);
    }
    for (const auto& [key,brick]:source.bricks()) {
        const auto ids=brick.materials();
        auto [it,added]=snapshot_.try_emplace(key,ids);
        if (added || it->second!=ids) {
            it->second=ids;
            mark(key);
        }
    }
    for (auto key:dirty) {
        std::map<Int3,Cell> cells;
        if (const auto* brick=source.find_brick(key)) {
            collect(cells,key,*brick);
            // Pin parents with a child touching a solid in a neighbouring brick.
            for (auto& [p,c]:cells) {
                if (c.count>=4) continue;
                for (unsigned bit=0;bit<8 && !c.keep;++bit) {
                    if (!(c.mask & (1U<<bit))) continue;
                    const Int3 q{p.x*2+int(bit&1),p.y*2+int((bit>>1)&1),p.z*2+int(bit>>2)};
                    for (auto d:directions) {
                        const auto fits=[](int x,int step) {
                            return !(step<0 && x==std::numeric_limits<int>::min()) &&
                                   !(step>0 && x==std::numeric_limits<int>::max());
                        };
                        if (!fits(q.x,d.x) || !fits(q.y,d.y) || !fits(q.z,d.z)) continue;
                        const Int3 n{q.x+d.x,q.y+d.y,q.z+d.z};
                        if (brick_key_from_voxel(n)!=key && source.occupied_at(n)) { c.keep=true; break; }
                    }
                }
            }
        }
        VoxelLodFit local(source.id());
        solve(cells,local);
        // Eight fine bricks share a proxy brick. Touch only this 4x4x4 region.
        for (int z=0;z<4;++z) for (int y=0;y<4;++y) for (int x=0;x<4;++x) {
            const Int3 p{key.x*4+x,key.y*4+y,key.z*4+z};
            const auto id=local.proxy.object.material_at(p);
            if (proxy_.material_at(p)!=id) (void)proxy_.set_voxel(p,id);
        }
    }
    revision_=source.revision();
    return dirty.size();
}
} // namespace dve
