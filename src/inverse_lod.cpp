#include "dve/inverse_lod.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include <cstddef>
#include <cstdint>
#include <span>

namespace dve {
namespace {
struct Tap { unsigned a,b; float t; };
std::vector<Tap> taps(unsigned n, unsigned m) {
    std::vector<Tap> result(n);
    for (unsigned x=0; x<n; ++x) {
        const float p=std::clamp((float(x)+.5F)*float(m)/float(n)-.5F,0.F,float(m-1));
        const auto a=unsigned(p);
        result[x]={a,std::min(a+1,m-1),p-float(a)};
    }
    return result;
}
}

AlphaFit fit_lod_alpha(std::span<const std::uint8_t> fine, unsigned width, unsigned height,
                       std::span<std::uint8_t> coarse, unsigned views) {
    AlphaFit stats;
    const unsigned w=std::max(1U,width/2), h=std::max(1U,height/2);
    if (!width || !height || !views || width%views || w%views ||
        fine.size()%4 || coarse.size()%4 || fine.size()/4!=std::size_t(width)*height ||
        coarse.size()/4!=std::size_t(w)*h) return stats;
    const unsigned n=width/views, m=w/views;
    const auto tx=taps(n,m), ty=taps(height,h);
    const auto count=std::size_t(m)*h;
    std::vector<float> a(count), grad(count);
    for (unsigned view=0;view<views;++view) {
        auto alpha=[&](std::size_t i)->std::uint8_t& {
            return coarse[4*((i/m)*w+view*m+i%m)+3];
        };
        for (std::size_t i=0;i<count;++i) a[i]=float(alpha(i))/255;
        bool improved=false;
        double best=0, bestCoverage=0;
        std::int64_t maxSwing=0;
        for (unsigned pass=0;pass<=5;++pass) {
            std::fill(grad.begin(),grad.end(),0.F);
            double loss=0;
            std::int64_t drift=0;
            std::array<std::int64_t,4> phases{};
            for (unsigned y=0;y<height;++y) {
                const auto [top,bottom,v]=ty[y];
                for (unsigned x=0;x<n;++x) {
                    const auto [left,right,u]=tx[x];
                    const auto i=std::size_t(top)*m, j=std::size_t(bottom)*m;
                    const float target=float(fine[4*(std::size_t(y)*width+view*n+x)+3])/255;
                    const float prediction=std::lerp(std::lerp(a[i+left],a[i+right],u),
                                                     std::lerp(a[j+left],a[j+right],u),v);
                    const float d=prediction-target;
                    loss+=d*d;
                    drift+=int(prediction>=.5F)-int(target>=.5F);
                    phases[(x&1)+2*(y&1)]+=int(prediction>=.5F);
                    // Transpose of bilinear filtering applied to the residual.
                    grad[i+left]+=d*(1-u)*(1-v); grad[i+right]+=d*u*(1-v);
                    grad[j+left]+=d*(1-u)*v; grad[j+right]+=d*u*v;
                }
            }
            const double coverage=std::abs(double(drift));
            // For exact 2:1 levels, the four subpixel sampling phases have equal size.
            const auto range=std::minmax_element(phases.begin(),phases.end());
            const auto swing=n==2*m && height==2*h ? *range.second-*range.first : 0;
            if (!pass) {
                maxSwing=swing;
                stats.before+=loss;
                best=loss; bestCoverage=coverage;
            } else if (loss<best && coverage<=bestCoverage && swing<=maxSwing) {
                improved=true;
                best=loss; bestCoverage=coverage;
                for (std::size_t i=0;i<count;++i) alpha(i)=std::uint8_t(a[i]*255+.5F);
            }
            if (pass==5 || best==0) break;
            for (std::size_t i=0;i<count;++i)
                a[i]=std::round(255*std::clamp(a[i]-.18F*grad[i],0.F,1.F))/255;
        }
        stats.after+=best;
        if (improved) ++stats.improvedViews;
    }
    const double pixels=double(width)*height;
    stats.before/=pixels; stats.after/=pixels;
    return stats;
}
}
