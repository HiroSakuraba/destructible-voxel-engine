// Headless CLI and persistent back end for tools/forge_optics.py.
#include "dve/wave_optics.hpp"
#include "dve/rgba8_png.hpp"
#include "dve/caustic_lens.hpp"
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#include "dve/job_system.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <sstream>
#include <iomanip>
#include <numbers>
#include <stdexcept>
using namespace dve::optics;
namespace fs=std::filesystem;
namespace {
struct Job {
    Bench bench;
    double wavelength{},ev{};
    std::string backend;
};
Job parse(std::istream& in,const fs::path& root) {
    std::string magic,line;
    Job job;
    if (!(in>>magic>>job.bench.n>>job.bench.pitchUm>>job.wavelength>>job.ev>>job.backend) ||
        magic!="DVE_WAVE_1" || !(job.ev>=-24 && job.ev<=24) ||
        (job.backend!="auto" && job.backend!="vulkan" && job.backend!="cpu"))
        throw std::runtime_error("Invalid bench header");
    std::getline(in,line);
    while (std::getline(in,line)) {
        if (!line.empty() && line.back()=='\r') line.pop_back();
        const auto first=line.find_first_not_of(" \t");
        if (first==std::string::npos || line[first]=='#') continue;
        Element e;
        int glass;
        std::istringstream row(line.substr(first));
        std::string path;
        if (!(row>>e.type>>e.a>>e.b>>glass) || glass<0 || glass>2 || job.bench.elements.size()>=32)
            throw std::runtime_error("Invalid component or more than 32 elements");
        row>>std::ws;
        std::getline(row,path);
        while (!path.empty() && (path.back()=='\r' || path.back()==' ' || path.back()=='\t')) path.pop_back();
        if (!path.empty()) e.file=root/fs::u8path(path);
        e.glass=static_cast<Glass>(glass);
        job.bench.elements.push_back(e);
    }
    return job;
}
struct Engine {
    CpuFourier cpu;
    dve::JobSystem jobs{std::min<size_t>(5,dve::JobSystem::default_worker_count())};
    std::unique_ptr<Fourier> gpu;
    std::string gpuError;
    void run(const fs::path& recipe,const fs::path& output) {
        std::ifstream file(recipe);
        const auto job=parse(file,recipe.parent_path());
        if (job.backend!="cpu" && !gpu && gpuError.empty()) {
#ifdef DVE_WAVE_VULKAN
            try {gpu=vulkan_fourier();} catch (const std::exception& e) {gpuError=e.what();}
#else
            gpuError="CPU build";
#endif
        }
        if (job.backend=="vulkan" && !gpu) throw std::runtime_error(gpuError);
        Fourier* solver=job.backend!="cpu" && gpu?gpu.get():&cpu;
        const auto start=std::chrono::steady_clock::now();
        const unsigned n=job.bench.n;
        check_grid(n,size_t(n)*n);
        const bool rgb=job.wavelength==0;
        std::vector<std::array<float,3>> intensity(n*n);
        std::vector<uint8_t> phase(n*n*4,255),pixels(n*n*4,255);
        std::vector<std::string> notes;
        double total=0,peak=0,edge=0;
        constexpr double bands[]={638,532,450};
        for (int k=0;k<(rgb?3:1);++k) {
            auto result=simulate(job.bench,rgb?bands[k]:job.wavelength,*solver);
            for (auto& warning:result.warnings)
                if (std::find(notes.begin(),notes.end(),warning)==notes.end()) notes.push_back(warning);
            std::vector<double> sums(n),peaks(n),edges(n);
            jobs.parallel_for(n,[&](size_t row) {
              for (size_t i=row*n;i<(row+1)*n;++i) {
                auto v=result.field[i];
                double power=std::norm(v);
                if (!std::isfinite(power)) throw std::runtime_error("Non-finite field");
                if (rgb) intensity[i][k]=float(power);
                else intensity[i].fill(float(power));
                sums[row]+=power;
                peaks[row]=std::max(peaks[row],power);
                if (i%n<n/32 || i%n>=n-n/32 || i/n<n/32 || i/n>=n-n/32) edges[row]+=power;
                if (k==(rgb?1:0)) {
                    const double angle=std::arg(v);
                    for (int c=0;c<3;++c)
                        phase[4*i+c]=power<1.e-10?0:uint8_t(128+115*std::cos(angle-2*std::numbers::pi*c/3));
                }
              }
            });
            for (unsigned j=0;j<n;++j) {
                total+=sums[j]; edge+=edges[j]; peak=std::max(peak,peaks[j]);
            }
        }
        const double gain=std::exp2(job.ev);
        jobs.parallel_for(n,[&](size_t row) {
            for (size_t i=row*n;i<(row+1)*n;++i) for (int c=0;c<3;++c) {
                const double x=intensity[i][c]*gain;
                pixels[i*4+c]=uint8_t(255*std::pow(std::isfinite(x)?x/(1+x):1.,1./2.2)+.5);
            }
        });
        const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        fs::create_directories(output);
        std::string error;
        if (!dve::write_rgba8_png(output/"sensor.png",n,n,pixels,&error) ||
            !dve::write_rgba8_png(output/"phase.png",n,n,phase,&error)) throw std::runtime_error(error);
        // Only compare a single plate followed by free space. Match the
        // detector extent, source angle, index and display exposure.
        const auto& parts=job.bench.elements;
        const bool compare=parts.size()==2 && parts[0].type=="plate" && parts[1].type=="space" && parts[1].a>0;
        if (compare) {
            dve::CausticLens lens;
            if (!dve::load_caustic_lens(parts[0].file,lens,&error)) throw std::runtime_error(error);
            auto& s=lens.settings;
            s.lightFrom=s.groundUp={0,0,1};
            s.lampMeters=0;
            s.distanceMeters=float(parts[1].a*1.e-6);
            s.indexOfRefraction=float(index_at(parts[0].glass,rgb?532:job.wavelength));
            auto rays=dve::throw_caustic_picture(lens,n,float(n*job.bench.pitchUm*1.e-6));
            jobs.parallel_for(n,[&](size_t row) {
              for (size_t i=row*n;i<(row+1)*n;++i) {
                const double x=rays.light[i]*gain;
                const auto v=uint8_t(255*std::pow(std::isfinite(x)?x/(1+x):(x>0?1.:0.),1./2.2)+.5);
                pixels[4*i]=pixels[4*i+1]=pixels[4*i+2]=v;
            }
            });
            if (!dve::write_rgba8_png(output/"rays.png",n,n,pixels,&error)) throw std::runtime_error(error);
        }
        std::ofstream data(output/"sensor.f32",std::ios::binary);
        data.write(reinterpret_cast<const char*>(intensity.data()),intensity.size()*sizeof(intensity[0]));
        data.close();
        if (!data) throw std::runtime_error("Failed to write linear intensities");
        std::ofstream info(output/"report.txt");
        info<<(solver==&cpu?"CPU FP64":"Vulkan FFT")<<'\n'<<ms<<'\n'<<peak<<'\n'<<total/(n*n*(rgb?3:1))<<'\n';
        if (compare) info<<"Geometric comparison available.\n";
        if (job.backend=="auto" && !gpu) info<<"CPU fallback. "<<gpuError<<'\n';
        if (edge>.18*total) info<<"High boundary energy. Enlarge field to check wraparound.\n";
        for (auto& w:notes) info<<w<<'\n';
        info.close();
        if (!info) throw std::runtime_error("Failed to write report");
    }
};
}
int main(int argc,char** argv) try {
    Engine engine;
    if (argc==3 && std::string(argv[1])=="--serve") {
        const auto folder=fs::path(argv[2]);
        std::string line;
        while (std::getline(std::cin,line)) {
            if (line=="quit") break;
            try {engine.run(folder/"input.bench",folder);std::cout<<"OK"<<std::endl;}
            catch(const std::exception& e) {
                std::string message=e.what();
                std::replace(message.begin(),message.end(),'\n',' ');
                std::cout<<"ERROR "<<message<<std::endl;
            }
        }
        return 0;
    }
    if (argc!=3) {std::cerr<<"Usage: dve_optics file.bench output_folder\n";return 2;}
    engine.run(argv[1],argv[2]);
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
