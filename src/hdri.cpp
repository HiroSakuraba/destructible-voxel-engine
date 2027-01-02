#include "dve/hdri.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <numbers>
#include <sstream>
#include <stdexcept>

namespace dve {
namespace {
constexpr float pi=std::numbers::pi_v<float>;

Float2 uv(Float3 d) noexcept {
    const float n=std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z);
    if (!(n>0) || !std::isfinite(n)) return {.5F,.5F};
    return {.5F+std::atan2(d.z,d.x)/(2*pi),std::acos(std::clamp(d.y/n,-1.F,1.F))/pi};
}

Float3 direction(unsigned x,unsigned y,unsigned w,unsigned h) {
    const float phi=2*pi*((float(x)+.5F)/float(w)-.5F);
    const float theta=pi*(float(y)+.5F)/float(h);
    return {std::sin(theta)*std::cos(phi),std::cos(theta),std::sin(theta)*std::sin(phi)};
}

// Integrate every source pixel, including small emitters that a point-sampled
// sky table would miss. Weight by the solid angle of the latitude row.
EnvironmentImage2D reduce(const EnvironmentImage2D& src) {
    const unsigned w=std::min(128U,src.width),h=std::min(64U,src.height);
    EnvironmentImage2D dst{w,h,{}};
    dst.pixels.reserve(w*h);
    for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
        double r=0,g=0,b=0,total=0;
        for (unsigned j=y*src.height/h;j<(y+1)*src.height/h;++j) {
            const double weight=std::sin(std::numbers::pi*(j+.5)/src.height);
            for (unsigned i=x*src.width/w;i<(x+1)*src.width/w;++i) {
                const auto c=src.pixels[std::size_t(j)*src.width+i];
                r+=c.x*weight; g+=c.y*weight; b+=c.z*weight;
                total+=weight;
            }
        }
        dst.pixels.push_back({float(r/total),float(g/total),float(b/total)});
    }
    return dst;
}

EnvironmentImage2D convolve(const EnvironmentImage2D& src) {
    std::vector<Float3> dirs;
    for (unsigned y=0;y<src.height;++y) for (unsigned x=0;x<src.width;++x) {
        auto d=direction(x,y,src.width,src.height);
        const float area=std::sin(pi*(float(y)+.5F)/float(src.height));
        dirs.push_back({area*d.x,area*d.y,area*d.z});
    }
    EnvironmentImage2D dst{64,32,{}};
    for (unsigned y=0;y<dst.height;++y) for (unsigned x=0;x<dst.width;++x) {
        const auto n=direction(x,y,dst.width,dst.height);
        double r=0,g=0,b=0,total=0;
        for (std::size_t i=0;i<dirs.size();++i) {
            const auto d=dirs[i];
            const double weight=std::max(0.F,n.x*d.x+n.y*d.y+n.z*d.z);
            const auto c=src.pixels[i];
            r+=c.x*weight; g+=c.y*weight; b+=c.z*weight;
            total+=weight;
        }
        dst.pixels.push_back(total>0 ? Float3{float(r/total),float(g/total),float(b/total)} : Float3{});
    }
    return dst;
}
} // namespace

Float3 Hdri::radiance(Float3 d) const noexcept { return sample_environment_image(radiance_,uv(d)); }
Float3 Hdri::filtered(Float3 d) const noexcept { return sample_environment_image(filtered_,uv(d)); }
Float3 Hdri::diffuse(Float3 n) const noexcept { return sample_environment_image(diffuse_,uv(n)); }

std::shared_ptr<const Hdri> Hdri::make(EnvironmentImage2D image,float strength,float yawDegrees) {
    if (!image.validate() || image.width<4 || image.height<2 || image.width>32768 || image.height>32768 ||
        !std::isfinite(strength) || strength<0 || !std::isfinite(yawDegrees))
        throw std::invalid_argument("Invalid HDR environment image, strength or rotation");
    for (auto& c:image.pixels) {
        const auto scale=[strength](float v) {
            const float result=std::max(0.F,v)*strength;
            if (!std::isfinite(result)) throw std::invalid_argument("HDR environment strength overflow");
            return result;
        };
        c={scale(c.x),scale(c.y),scale(c.z)};
    }
    const float shift=std::fmod(yawDegrees,360.F)/360.F*float(image.width);
    if (shift!=0) {
        std::vector<Float3> row(image.width);
        const auto whole=int(std::floor(shift));
        const float t=shift-float(whole);
        for (auto it=image.pixels.begin();it!=image.pixels.end();it+=image.width) {
            std::copy_n(it,image.width,row.begin());
            for (unsigned x=0;x<image.width;++x) {
                const auto i=unsigned(int(x)+int(image.width)-whole)%image.width;
                const auto a=row[i],b=row[(i+image.width-1)%image.width];
                it[x]={std::lerp(a.x,b.x,t),std::lerp(a.y,b.y,t),std::lerp(a.z,b.z,t)};
            }
        }
    }
    auto result=std::shared_ptr<Hdri>(new Hdri);
    // Hash the final image once. Large maps stay out of the per-frame film key.
    for (const auto c:image.pixels)
        for (const float f:{c.x,c.y,c.z})
            result->key_=(result->key_^std::bit_cast<std::uint32_t>(f))*1099511628211ULL;
    result->radiance_=std::move(image);
    result->filtered_=reduce(result->radiance_);
    result->diffuse_=convolve(result->filtered_);
    return result;
}

EnvironmentImage2D read_radiance_hdr(std::span<const std::byte> bytes) {
    std::size_t cursor=0;
    const auto byte=[&] {
        if (cursor==bytes.size()) throw std::runtime_error("Truncated Radiance HDR");
        return std::to_integer<unsigned char>(bytes[cursor++]);
    };
    const auto line=[&] {
        std::string s;
        for (;;) {
            const auto c=byte();
            if (c=='\n') return s;
            if (s.size()>=4096) throw std::runtime_error("Oversized HDR header line");
            if (c!='\r') s+=char(c);
        }
    };
    const auto signature=line();
    if (signature!="#?RADIANCE" && signature!="#?RGBE") throw std::runtime_error("Expected a Radiance HDR file");
    bool format=false;
    for (auto s=line();!s.empty();s=line()) {
        if (s=="FORMAT=32-bit_rle_rgbe") format=true;
        if (cursor>65536) throw std::runtime_error("Oversized HDR header");
    }
    std::istringstream dimensions(line());
    std::string row,col,extra;
    unsigned w=0,h=0;
    if (!format || !(dimensions>>row>>h>>col>>w) || dimensions>>extra ||
        (row!="-Y" && row!="+Y") || (col!="+X" && col!="-X") ||
        w<4 || h<2 || w>32768 || h>32768 || std::uint64_t(w)*h>67108864)
        throw std::runtime_error("Expected a Y-major RGBE panorama up to 64 megapixels");
    EnvironmentImage2D image{w,h,{}};
    image.pixels.resize(std::size_t(w)*h);
    using Pixel=std::array<unsigned char,4>;
    std::vector<Pixel> scan(w);
    for (unsigned y=0;y<h;++y) {
        const Pixel first{byte(),byte(),byte(),byte()};
        if (w>=8 && w<32768 && first[0]==2 && first[1]==2 && first[2]<128) {
            if (256U*first[2]+first[3]!=w) throw std::runtime_error("Invalid HDR scanline width");
            for (unsigned c=0;c<4;++c) for (unsigned x=0;x<w;) {
                const unsigned code=byte(),count=code>128 ? code-128 : code;
                if (!count || count>w-x) throw std::runtime_error("Invalid HDR run length");
                const auto value=code>128 ? byte() : 0;
                for (unsigned i=0;i<count;++i) scan[x++][c]=code>128 ? static_cast<unsigned char>(value) : byte();
            }
        } else {
            unsigned shift=0;
            for (unsigned x=0;x<w;) {
                const Pixel p=x ? Pixel{byte(),byte(),byte(),byte()} : first;
                if (p[0]==1 && p[1]==1 && p[2]==1) {
                    if (!x || shift>8 || (unsigned(p[3])<<shift)>w-x) throw std::runtime_error("Invalid old HDR run");
                    const auto prev=scan[x-1];
                    const unsigned count=unsigned(p[3])<<shift;
                    std::fill_n(scan.begin()+x,count,prev);
                    x+=count;
                    shift+=8;
                } else {
                    scan[x++]=p;
                    shift=0;
                }
            }
        }
        for (unsigned x=0;x<w;++x) {
            const auto p=scan[x];
            const float scale=p[3] ? std::ldexp(1.F,int(p[3])-136) : 0.F;
            image.pixels[std::size_t(row=="-Y" ? y : h-1-y)*w+(col=="+X" ? x : w-1-x)] =
                {p[0]*scale,p[1]*scale,p[2]*scale};
        }
    }
    return image;
}
} // namespace dve
