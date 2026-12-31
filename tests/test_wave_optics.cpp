#include "dve/wave_optics.hpp"
#include "dve/caustic_lens.hpp"
#include <cmath>
#include <cstddef>
#include <memory>
#include <iostream>
#include <numbers>
#include <random>
#include <stdexcept>
#include <cstdlib>
using namespace dve::optics;
static void require(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }
static double error(const Field& a,const Field& b) {
    double diff=0,ref=0;
    for (size_t i=0;i<a.size();++i) {diff+=std::norm(a[i]-b[i]);ref+=std::norm(b[i]);}
    return std::sqrt(diff/ref);
}
int main(int argc,char**) try {
    std::unique_ptr<Fourier> gpu;
#ifdef DVE_WAVE_VULKAN
    if (argc>1) {
        try {gpu=vulkan_fourier();}
        catch (const std::exception& e) {
            if (std::getenv("DVE_REQUIRE_VULKAN")) throw;
            std::cerr<<e.what()<<'\n'; return 77;
        }
    }
#endif
    CpuFourier cpu;
    Fourier& fft=gpu?*gpu:static_cast<Fourier&>(cpu);
    std::mt19937 gen(123);
    std::normal_distribution<double> normal;
    for (unsigned n:{32,256,512,1024,2048}) {
        Field data(n*n);
        for (auto& v:data) v={normal(gen),normal(gen)};
        auto f=data;
        fft.transform(f,n,false);
        if (n==32) {
            for (unsigned y=0;y<n;++y) for (unsigned x=0;x<n;++x) {
                Complex z{};
                for (unsigned j=0;j<n;++j) for (unsigned i=0;i<n;++i)
                    z+=data[j*n+i]*std::polar(1.,-2.*std::numbers::pi*(x*i+y*j)/n);
                require(std::abs(f[y*n+x]-z)<(gpu?1.e-4:1.e-9),"direct DFT");
            }
        }
        if (gpu) {
            auto ref=data; cpu.transform(ref,n,false);
            std::cout<<n<<" forward relative L2 "<<error(f,ref)<<'\n';
            require(error(f,ref)<1.e-5,"GPU vs CPU");
        }
        fft.transform(f,n,true);
        require(error(f,data)<(gpu?1.e-5:1.e-12),"round trip");
    }
    Field bad(100);
    try {fft.transform(bad,10,false);return 1;} catch(const std::invalid_argument&) {}
    require(std::abs(index_at(Glass::Crown,587.56)-1.5168)<.0001,"crown index");
    require(std::abs(index_at(Glass::Flint,587.56)-1.78472)<.0001,"flint index");
    require(std::abs(index_at(Glass::Silica,587.56)-1.45846)<.0001,"silica index");
    for (const auto type:{"fresnel","zones"}) {
        Bench focus{256,.5,{{type,220,90},{"space",220}}};
        auto target=simulate(focus,532,fft);
        require(std::norm(target.field[128*256+128])>40,"diffractive focus");
        focus.elements.back().a=175;
        auto missed=simulate(focus,532,fft);
        require(std::norm(target.field[128*256+128])>8*std::norm(missed.field[128*256+128]),"diffractive defocus");
    }
    for (const auto type:{"blaze","phasegrating"}) {
        Bench gr{128,.5,{{type,8,0}}};
        auto result=simulate(gr,532,fft);
        for (auto v:result.field) require(std::abs(std::norm(v)-1)<1.e-5,"phase mask lost energy");
        fft.transform(result.field,128,false);
        const auto power=[&](unsigned x){ return std::norm(result.field[x])/(16384.*16384.); };
        if (gr.elements[0].type=="blaze") require(power(8)>.99,"blaze first order");
        else require(power(8)>.25 && std::abs(power(8)-power(120))<1.e-4,"symmetric phase orders");
    }
    Bench bench{256,.1,{{"grating",1.6,0},{"objective",0,.25}}};
    auto low=simulate(bench,532,fft);
    for (auto v:low.field) require(std::abs(v-Complex(.5))<1.e-5,"objective cutoff");
    bench.elements.back().b=.45;
    auto high=simulate(bench,532,fft);
    require(std::norm(high.field[0])>.97,"resolved grating");
    bench={256,1,{{"aperture",100,0},{"lens",300,110},{"space",300,0}}};
    auto focused=simulate(bench,532,fft);
    bench.elements.back().a=150;
    auto near=simulate(bench,532,fft);
    require(std::norm(focused.field[128*256+128])>10*std::norm(near.field[128*256+128]),"lens focus");
    bench={256,.25,{{"slits",12,3},{"space",24,0},{"wedge",70,0,Glass::Flint},{"space",18,0}}};
    require(error(simulate(bench,450,fft).field,simulate(bench,450,cpu).field)<1.e-5,"composed field");
    bench={512,6.25,{{"plate",0,0,Glass::Crown,DVE_TEST_GLASS},{"space",12000}}};
    const auto projected=simulate(bench,532,fft);
    double ring=0,gap=0,sum=0;
    unsigned nr=0,ng=0;
    for (unsigned i=0;i<512*512;++i) {
        const auto r=std::hypot(i%512-255.5,i/512-255.5)*6.25/1280;
        const double intensity=std::norm(projected.field[i]);
        sum+=intensity;
        if (std::abs(r-.75)<.035) {ring+=intensity; ++nr;}
        if (std::abs(r-.9)<.035) {gap+=intensity; ++ng;}
    }
    require(ring/nr>1.6*gap/ng,"iris ring contrast");
    require(std::abs(sum/(512*512)-std::numbers::pi*.16)<.01,"plate throughput");
    std::cout<<"Wave optics passed\n";
    return 0;
} catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
