#include "dve/inverse_mask.hpp"
#include <iostream>

int main(int argc, char** argv) {
    if (argc!=3 && argc!=7 && argc!=8) {
        std::cerr<<"Usage: dve_cook_inverse picture output_folder [size steps cutoff width_cm [negative]]\n";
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
    std::cout<<result.folder<<" errors "<<result.before<<" -> "<<result.best
             <<" at step "<<result.iteration<<", last "<<result.last
             <<", fixed exposure "<<result.exposureError<<'\n';
}
