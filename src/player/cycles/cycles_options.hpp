#pragma once
#include "cycles_api.hpp"
#include <charconv>
#include <string_view>

namespace dve::player {
struct CyclesOptions {
    dve_cycles::Lens lens;
    dve_cycles::Transport transport;
    int samples=0, bounces=-1;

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
