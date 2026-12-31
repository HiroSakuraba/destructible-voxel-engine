#pragma once
#include <complex>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace dve::optics {
using Complex=std::complex<double>;
using Field=std::vector<Complex>;
// Unshifted, row-major square fields. Inverse includes 1/N^2.
struct Fourier {
    virtual ~Fourier()=default;
    virtual void transform(std::span<Complex>,unsigned n,bool inverse)=0;
};
void check_grid(unsigned n,size_t size);
struct CpuFourier final : Fourier {
    void transform(std::span<Complex>,unsigned,bool) override;
};
#ifdef DVE_WAVE_VULKAN
std::unique_ptr<Fourier> vulkan_fourier();
#endif
enum class Glass { Crown, Flint, Silica };
double index_at(Glass,double wavelengthNm);
struct Element {
    std::string type;
    double a{},b{};
    Glass glass{};
    std::filesystem::path file;
};
struct Bench {
    unsigned n=256;
    double pitchUm=1;
    std::vector<Element> elements;
};
struct Result {
    Field field;
    std::vector<std::string> warnings;
};
Result simulate(const Bench&, double wavelengthNm, Fourier&);
// Coherent transfer function. A zero NA means free propagation in air.
void propagate(Field&,unsigned n,double pitchUm,double wavelengthNm,double zUm,double na,Fourier&);
}
