#pragma once
#include "dve/types.hpp"
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>

namespace dve::player {
// A world-space beam in metres. The caller owns the emitters for the draw.
struct LaserEmitter {
    Float3 origin{}, direction{0, 0, -1}, power{1, 1, 1};
    float width{0.01F}, range{12.0F};
};

struct BeamLighting {
    bool sun{};
    float density{.045F};
    std::array<std::optional<LaserEmitter>,8> slots{};
    std::string row(size_t i) const {
        std::ostringstream out;
        out<<std::setprecision(9);
        if (!i) out<<sun<<' '<<density;
        else if (const auto& l=slots.at(i-1))
            out<<l->origin.x<<' '<<l->origin.y<<' '<<l->origin.z<<' '
               <<l->direction.x<<' '<<l->direction.y<<' '<<l->direction.z<<' '
               <<l->power.x<<' '<<l->power.y<<' '<<l->power.z<<' '<<l->width<<' '<<l->range;
        else out<<"off";
        return out.str();
    }
    bool parse(size_t i,const std::string& text) {
        std::istringstream in(text);
        std::string extra;
        if (!i) {
            bool enabled; float d;
            if (!(in>>enabled>>d) || !(d>=.0001F && d<=2) || in>>extra) return false;
            sun=enabled; density=d;
        } else {
            if (i>slots.size()) return false;
            if (text=="off") { slots[i-1].reset(); return true; }
            LaserEmitter l;
            auto& a=l.origin; auto& v=l.direction; auto& p=l.power;
            if (!(in>>a.x>>a.y>>a.z>>v.x>>v.y>>v.z>>p.x>>p.y>>p.z>>l.width>>l.range) || in>>extra) return false;
            const float len=std::hypot(v.x,v.y,v.z);
            if (!(len>1.e-6F && len<1.e6F && std::hypot(a.x,a.y,a.z)<1.e7F &&
                p.x>=0 && p.y>=0 && p.z>=0 && p.x+p.y+p.z<=1.e6F &&
                l.width>=.001F && l.width<=1 && l.range>0 && l.range<=10000)) return false;
            slots[i-1]=l;
        }
        return true;
    }
    static std::filesystem::path file(const std::filesystem::path& root) { return root/"beam_lighting.txt"; }
    bool load(const std::filesystem::path& root) {
        std::ifstream in(file(root));
        std::string line;
        BeamLighting tmp;
        if (!std::getline(in,line) || line!="DVE_BEAMS_1") return false;
        for (size_t i=0;i<=slots.size();++i)
            if (!std::getline(in,line) || !tmp.parse(i,line)) return false;
        if (in>>line) return false;
        *this=tmp;
        return true;
    }
    bool save(const std::filesystem::path& root) const {
        auto dest=file(root), temp=dest;
        temp+=".tmp";
        std::ofstream out(temp);
        out<<"DVE_BEAMS_1\n";
        for (size_t i=0;i<=slots.size();++i) out<<row(i)<<'\n';
        out.close();
        if (!out) return false;
        std::error_code ec;
        std::filesystem::rename(temp,dest,ec);
        return !ec;
    }
};
} // namespace dve::player
