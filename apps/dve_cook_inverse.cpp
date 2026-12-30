#include "dve/inverse_mask.hpp"
#include <iostream>

int main(int argc, char** argv) {
    if (argc<3) {
        std::cerr<<"Usage: dve_cook_inverse picture output_folder [size steps cutoff width_cm [negative]]\nOr append shadow size width_cm [side.png] or litho size width_cm thin_mm thick_mm absorption\nOr lantern size diameter_cm wall_cm separation_mm or engrave size width_cm depth_mm azimuth elevation\n";
        return 2;
    }
    dve::InverseMaskSettings settings;
    dve::InverseMaskResult result;
    std::string error, args;
    for (int i=3; i<argc; ++i) args+=std::string(" ")+argv[i];
    if ((!args.empty() && !dve::parse_inverse_mask(args,settings,error)) ||
        !dve::bake_inverse_mask(argv[1],argv[2],settings,result,error)) {
        std::cerr<<error<<'\n';
        return 1;
    }
    if (!result.summary.empty()) { std::cout<<result.folder<<" "<<result.summary<<'\n'; return 0; }
    std::cout<<result.folder<<" errors "<<result.before<<" -> "<<result.best
             <<" at step "<<result.iteration<<", last "<<result.last
             <<", fixed exposure "<<result.exposureError<<'\n';
}
