#pragma once
#include "dve/rtp_volume_view.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <vector>

namespace dve::player {
// CPU construction, GPU traversal. Four primitives per leaf. Each node
// stores bounds and an escape offset, so a ray needs no traversal stack.
class PhotonTree {
    using V=std::array<float,3>;
    struct Vertex { V p,n; };
    struct Primitive { V lo,hi; unsigned index; };
    std::vector<Primitive> items;
    std::vector<Vertex> vertices;
    std::vector<std::array<unsigned short,3>> indices;
    std::vector<std::array<float,4>> drops;
    void node(std::vector<unsigned>& dst,size_t begin,size_t end) {
        V low=items[begin].lo, high=items[begin].hi;
        for(size_t i=begin+1;i<end;i++) for(int j=0;j<3;j++) {
            low[j]=std::min(low[j],items[i].lo[j]);
            high[j]=std::max(high[j],items[i].hi[j]);
        }
        const auto start=dst.size();
        auto emit=[&](const auto& v){for(float f:v) dst.push_back(std::bit_cast<unsigned>(f));};
        emit(low); emit(high); dst.push_back(0); dst.push_back(0);
        if(end-begin<=4) {
            dst[start+7]=unsigned(end-begin);
            for(size_t i=begin;i<end;i++) {
                const unsigned id=items[i].index;
                if(!drops.empty()) emit(drops[id]);
                else for(auto j:indices[id]) {emit(vertices[j].p); emit(vertices[j].n);}
            }
        } else {
            int axis=0;
            for(int j=1;j<3;j++) if(high[j]-low[j]>high[axis]-low[axis]) axis=j;
            auto mid=(begin+end)/2;
            std::nth_element(items.begin()+begin,items.begin()+mid,items.begin()+end,[axis](const auto& a,const auto& b){
                return a.lo[axis]+a.hi[axis]<b.lo[axis]+b.hi[axis];
            });
            node(dst,begin,mid); node(dst,mid,end);
        }
        dst[start+6]=unsigned(dst.size()-start);
    }
public:
    bool glass(const std::filesystem::path& path,rtp::PhotonScene& scene) {
        std::ifstream stream(path,std::ios::binary);
        unsigned counts[2]{};
        if(!stream.read(reinterpret_cast<char*>(counts),8) || !counts[0] || counts[0]>65535 ||
           !counts[1] || counts[1]>65536) return false;
        vertices.resize(counts[0]); indices.resize(counts[1]);
        static_assert(sizeof(Vertex)==24 && sizeof(indices[0])==6);
        if(!stream.read(reinterpret_cast<char*>(vertices.data()),24*counts[0]) ||
           !stream.read(reinterpret_cast<char*>(indices.data()),6*counts[1])) return false;
        for(auto& v:vertices) for(int k=0;k<3;k++) {
            if(!(std::abs(v.p[k])<4 && std::abs(v.n[k])<=1.001F)) return false;
            v.p[k]*=.47F;
        }
        items.clear(); drops.clear();
        for(unsigned i=0;i<indices.size();i++) {
            V lo{5,5,5}, hi{-5,-5,-5};
            for(auto j:indices[i]) {
                if(j>=vertices.size()) return false;
                for(int k=0;k<3;k++) {
                    lo[k]=std::min(lo[k],vertices[j].p[k]-.00001F);
                    hi[k]=std::max(hi[k],vertices[j].p[k]+.00001F);
                }
            }
            items.push_back({lo,hi,i});
        }
        scene.tree.clear();
        node(scene.tree,0,items.size());
        return true;
    }
    void water(rtp::RtpVolumeView& view) {
        items.clear(); drops.clear();
        std::array<float,64*64> film{};
        bool pooled=false;
        for(const auto& p:view.particles) {
            if(p.kind!=rtp::ParticleKind::Droplet && p.kind!=rtp::ParticleKind::Liquid) continue;
            const float r=p.kind==rtp::ParticleKind::Liquid ? .025F : p.radius;
            const auto [x,y,z]=p.center;
            if(p.kind==rtp::ParticleKind::Liquid && y<.085F) {
                // Reconstruct the shallow sheet from projected particle volume.
                // A radial cubic kernel spans three 3.5 cm samples in each direction.
                pooled=true;
                float u=(x-.15F)/.035F, v=(z+.45F)/.035F;
                for(int j=std::max(0,int(v)-3);j<=std::min(63,int(v)+3);++j)
                    for(int i=std::max(0,int(u)-3);i<=std::min(63,int(u)+3);++i) {
                        float a=std::max(0.F,1.F-((u-i)*(u-i)+(v-j)*(v-j))/9.F);
                        film[j*64+i]+=.0068F*a*a*a;
                    }
                continue;
            }
            items.push_back({{x-r,y-r,z-r},{x+r,y+r,z+r},unsigned(drops.size())});
            drops.push_back({x,y,z,r});
        }
        auto& tree=view.photons.tree;
        tree.clear();
        if(items.empty() && !pooled) return;
        tree.push_back(pooled?4097U:1U);
        if(pooled) for(float h:film) tree.push_back(std::bit_cast<unsigned>(std::min(h,.082F)));
        if(!items.empty()) node(tree,0,items.size());
    }
};
} // namespace dve::player
