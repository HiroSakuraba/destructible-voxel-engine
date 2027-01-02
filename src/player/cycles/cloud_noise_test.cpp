// Compare DVE's bounded specialization with the pinned Cycles implementation.
// Both are compiled in this translation unit with the same CPU math settings.
#include "kernel/svm/fractal_noise.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>

int main()
{
    using namespace ccl;
    int errors=0;
    float worst=0;
    const auto test=[&](float3 p, float detail=4.f, float roughness=.56f,
                        float lacunarity=2.f, bool normalized=true) {
        const float ref=dve_generic_noise_fbm(p,detail,roughness,lacunarity,normalized);
        const float value=noise_fbm(p,detail,roughness,lacunarity,normalized);
        worst=std::max(worst,std::abs(ref-value));
        if (!std::isfinite(value) || value!=ref) ++errors;
    };
    std::mt19937 generator(0xB580);
    std::uniform_real_distribution<float> coord(-6249.f,6249.f);
    for (int i=0;i<100000;++i) {
        const float3 p=make_float3(coord(generator),coord(generator),coord(generator));
        test(p);
        if (i%100==0) {
            test(p,3.5f); test(p,4.f,.5f);
            test(p,4.f,.56f,3.f); test(p,4.f,.56f,2.f,false);
        }
    }
    for (float x : {0.f, std::nextafter(6250.f,0.f),6250.f,6250.5f,100000.f,1000001.f}) {
        for (float v : {x,-x}) {
            test(make_float3(v,.3f,.4f)); test(make_float3(.3f,v,.4f)); test(make_float3(.3f,.4f,v));
        }
    }
    std::printf("Cloud density input mismatches %d, max error %.9g\n",errors,worst);
    return errors ? 1 : 0;
}
