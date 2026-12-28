#include "dve/render/object_sdf.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace dve::render;
namespace {
void check(bool ok, const char* label) {
    if (!ok) {
        std::cerr << "FAIL " << label << '\n';
        std::exit(1);
    }
}
double sphere(double x, double y, double z) { return std::hypot(x,y,z)-1; }
}

int main() {
    const auto field = bake_object_sdf({-2,-2,-2},{8,8,8},0.0625f,1e-12,sphere,512);
    check(field && !field->bricks.empty() && field->bricks.size()<512,"sparse allocation");
    check(!bake_object_sdf({-2,-2,-2},{8,8,8},0.0625f,1e-12,sphere,1),"budget");
    check(!bake_object_sdf({},{1,1,1},0,0,sphere,1),"invalid pitch");
    check(trace_object_sdf(*field,{-3,0,0},{1,0,0},0,1.9,128).result==FieldTraceResult::Miss,
          "opaque clipping");
    check(trace_object_sdf(*field,{-3,0,0},{1,0,0},0,6,1).result==FieldTraceResult::Unresolved,
          "exhausted budget");
    for (int direction : {-1,1}) {
        for (int i=-100; i<=100; ++i) {
            const float y = i/100.f;
            const double expected = 3-std::sqrt(1-double(y)*y);
            double start=0;
            bool found=false;
            for (int interval=0; interval<12; ++interval) {
                const auto hit=trace_object_sdf(*field,{-3.f*direction,y,0},
                                               {float(direction),0,0},start,6,128);
                check(hit.result==FieldTraceResult::Refine,"surface interval");
                check(hit.startMeters<=expected+1e-9,"no skipped surface");
                if (hit.endMeters>=expected-1e-9) { found=true; break; }
                start=hit.endMeters;
            }
            check(found,"nearest intersection");
        }
    }
    auto missing=*field;
    for (auto& page : missing.pages) if (page >= 0) page=ObjectSdf::unavailable;
    check(trace_object_sdf(missing,{-3,0,0},{1,0,0},0,6,128).result==FieldTraceResult::Unresolved,
          "missing page fallback");
    check(trace_object_sdf(*field,{-3,1.4f,0},{1,0,0},0,6,128).result==FieldTraceResult::Miss,
          "clear ray");
    std::cout << "Object SDF tests passed, " << field->bricks.size() << " / 512 bricks, 402 rays\n";
}
