#pragma once
#include "cycles_api.hpp"
#include <charconv>
#include <string_view>
#include <string>

namespace dve::player {
struct CyclesOptions {
    dve_cycles::Lens lens;
    dve_cycles::Shutter shutter;
    dve_cycles::Transport transport;
    int samples=0, bounces=-1;
    dve_cycles::Film film;
    std::string exrPath, shadowCatcher;
    bool outputOptions=false, initialPreview=false;
    int firstFrame=1;

    std::string framePath(int frame) const {
        std::string path=exrPath;
        if (auto at=path.find("{frame}"); at!=std::string::npos) {
            const auto n=std::to_string(frame);
            path.replace(at,7,std::string(n.size()<4 ? 4-n.size() : 0,'0')+n);
        }
        return path;
    }

    // Parse one explicit override. Leave defaults unchanged on invalid input.
    bool set(std::string_view key,std::string_view value) {
        const auto number=[&]<typename T>(T& field,T lo,T hi) {
            T n{};
            const auto end=value.data()+value.size();
            const auto result=std::from_chars(value.data(),end,n);
            if (result.ec!=std::errc{} || result.ptr!=end || !(n>=lo && n<=hi)) return false;
            field=n;
            return true;
        };
        const auto toggle=[&](bool& field) {
            if (value!="on" && value!="off") return false;
            field=value=="on";
            return true;
        };
        if (key=="shutter") return number(shutter.angle,0.f,360.f);
        if (key=="rolling-shutter") return number(shutter.rolling,0.f,1.f);
        if (key=="exr") {
            if (value.size()<5 || !value.ends_with(".exr") || value.starts_with("--")) return false;
            const auto pos=value.find("{frame}");
            if (pos!=std::string_view::npos) {
                if (value.find_first_of("{}",pos+7)!=std::string_view::npos ||
                    value.find_first_of("{}")!=pos) return false;
            } else if (value.find_first_of("{}")!=std::string_view::npos) return false;
            exrPath=value;
            return true;
        }
        if (key=="exr-precision") {
            if (value!="half" && value!="float") return false;
            film.fullFloat=value=="float";
            outputOptions=true;
            return true;
        }
        if (key=="passes") {
            unsigned mask=0;
            if (value=="all") mask=dve_cycles::All;
            else if (value!="beauty") {
                for (;;) {
                    auto comma=value.find(',');
                    auto group=value.substr(0,comma);
                    if (group=="data") mask|=dve_cycles::Data;
                    else if (group=="lighting") mask|=dve_cycles::Lighting;
                    else if (group=="denoise") mask|=dve_cycles::Denoising;
                    else if (group=="crypto") mask|=dve_cycles::Mattes;
                    else if (group=="groups") mask|=dve_cycles::Groups;
                    else if (group=="aov") mask|=dve_cycles::MaterialAOVs;
                    else return false;
                    if (comma==std::string_view::npos) break;
                    value.remove_prefix(comma+1);
                }
            }
            film.passes=mask;
            outputOptions=true;
            return true;
        }
        if (key=="shadow-catcher") {
            if (value.empty() || value.starts_with("--")) return false;
            shadowCatcher=value;
            return true;
        }
        if (key=="resume") return toggle(film.resume);
        if (key=="frame-start") return number(firstFrame,1,1000000);
        if (key=="film-transparent") return toggle(film.transparent);
        if (key=="mist-start") return number(film.mistStart,0.f,1.e8f);
        if (key=="mist-depth") return number(film.mistDepth,.001f,1.e8f);
        if (key=="sensor-height") return number(lens.sensorHeightMm,1.f,200.f);
        if (key=="focus") return number(lens.focusMetres,.001f,1.e7f);
        if (key=="fstop") {
            float n{};
            if (!number(n,0.f,256.f) || (n>0 && n<.1f)) return false;
            lens.fStop=n;
            return true;
        }
        if (key=="blades") {
            int n{};
            if (!number(n,0,64) || n==1 || n==2) return false;
            lens.blades=n;
            return true;
        }
        if (key=="blade-rotation") return number(lens.rotationDegrees,-360.f,360.f);
        if (key=="aperture-ratio") return number(lens.ratio,.01f,100.f);
        if (key=="samples") return number(samples,1,1048576);
        if (key=="bounces") return number(bounces,0,64);
        if (key=="diffuse") return number(transport.diffuse,0,64);
        if (key=="glossy") return number(transport.glossy,0,64);
        if (key=="transmission") return number(transport.transmission,0,64);
        if (key=="transparent") return number(transport.transparent,0,64);
        if (key=="volume") return number(transport.volume,0,64);
        if (key=="seed") return number(transport.seed,0,2147483647);
        if (key=="min-samples") return number(transport.minSamples,0,1048576);
        if (key=="threshold") return number(transport.threshold,0.f,1.f);
        if (key=="clamp-direct") return number(transport.clampDirect,0.f,1.e9f);
        if (key=="clamp-indirect") return number(transport.clampIndirect,0.f,1.e9f);
        if (key=="seconds") return number(transport.seconds,0.f,86400.f);
        if (key=="adaptive") return toggle(transport.adaptive);
        if (key=="reflective-caustics") return toggle(transport.reflective);
        if (key=="refractive-caustics") return toggle(transport.refractive);
        if (key=="light-tree") return toggle(transport.lightTree);
        return false;
    }
};
} // namespace dve::player
