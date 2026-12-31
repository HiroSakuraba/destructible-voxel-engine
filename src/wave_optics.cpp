#include "dve/wave_optics.hpp"
#include "dve/caustic_lens.hpp"
#include <algorithm>
#include "dve/job_system.hpp"
#include <atomic>
#include <bit>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace dve::optics {
// Independent rows share a bounded worker pool. Keep small previews serial.
static JobSystem& wave_jobs() {
    static JobSystem jobs(std::min<size_t>(5,JobSystem::default_worker_count()));
    return jobs;
}
template<class Op> void each_row(unsigned n,Op op) {
    if (n<256) {for (unsigned y=0;y<n;++y) op(y);return;}
    wave_jobs().parallel_for(n,[&](size_t y){op(unsigned(y));});
}
constexpr double tau=2*std::numbers::pi;
static void need(bool ok,const char* reason) {
    if (!ok) throw std::invalid_argument(reason);
}
void check_grid(unsigned n,size_t size) {
    need(n>=32 && n<=2048 && std::has_single_bit(n) && size==size_t(n)*n,
         "Expected a square power-of-two field from 32 to 2048.");
}
void CpuFourier::transform(std::span<Complex> data,unsigned n,bool inverse) {
    check_grid(n,data.size());
    Field roots(n/2),scratch(n*n);
    for (unsigned i=0;i<n/2;++i) roots[i]=std::polar(1.,(inverse?tau:-tau)*i/n);
    for (int pass=0;pass<2;++pass) {
        for (unsigned y=0;y<n;++y) {
            auto row=data.subspan(y*n,n);
            for (unsigned i=1,j=0;i<n;++i) {
                unsigned bit=n/2;
                while (j&bit) {j^=bit;bit>>=1;}
                j^=bit;
                if (i<j) std::swap(row[i],row[j]);
            }
            for (unsigned m=1;m<n;m*=2)
                for (unsigned a=0;a<n;a+=2*m)
                    for (unsigned j=0;j<m;++j) {
                        const auto u=row[a+j],v=row[a+j+m]*roots[j*(n/(2*m))];
                        row[a+j]=u+v; row[a+j+m]=u-v;
                    }
            for (unsigned x=0;x<n;++x) scratch[x*n+y]=row[x]*(inverse?1./n:1.);
        }
        std::copy(scratch.begin(),scratch.end(),data.begin());
    }
}

// Sellmeier coefficients, wavelengths in micrometres. See docs/FORGE_OPTICS.md.
double index_at(Glass glass,double nm) {
    need(nm>=380 && nm<=780,"Wavelength must be 380 to 780 nm.");
    const double q=nm*nm*1.e-6;
    const auto term=[q](double b,double c){return b*q/(q-c);};
    switch (glass) {
    case Glass::Crown: return std::sqrt(1+term(1.03961212,.00600069867)+term(.231792344,.0200179144)+term(1.01046945,103.560653));
    case Glass::Flint: return std::sqrt(1+term(1.73759695,.013188707)+term(.313747346,.0623068142)+term(1.89878101,155.23629));
    case Glass::Silica: return std::sqrt(1+term(.6961663,.0684043*.0684043)+term(.4079426,.1162414*.1162414)+term(.8974794,9.896161*9.896161));
    }
    throw std::invalid_argument("Unknown material.");
}

void propagate(Field& f,unsigned n,double dx,double nm,double z,double na,Fourier& fft) {
    check_grid(n,f.size());
    need(dx>0 && std::isfinite(dx) && nm>=380 && nm<=780 && std::isfinite(z) && na>=0 && na<=1,"Invalid propagation parameters.");
    if (z==0 && na==0) return;
    fft.transform(f,n,false);
    const double lambda=nm*.001,limit=na>0?na*na:1;
    const auto sq=[&](unsigned i) {
        const double u=(i<n/2?int(i):int(i)-int(n))*lambda/(n*dx);
        return u*u;
    };
    each_row(n,[&](unsigned y) { for (unsigned x=0;x<n;++x) {
        const double r=sq(x)+sq(y);
        // Remove the common carrier. Rationalize sqrt(1-r)-1 near DC.
        if (r>limit) f[y*n+x]=0;
        else f[y*n+x]*=std::polar(1.,-tau*z/lambda*r/(1+std::sqrt(1-r)));
    }});
    fft.transform(f,n,true);
}

Result simulate(const Bench& bench,double nm,Fourier& fft) {
    const unsigned n=bench.n;
    check_grid(n,size_t(n)*n);
    const double dx=bench.pitchUm,lambda=nm*.001;
    need(dx>=.01 && dx<=10000 && nm>=380 && nm<=780 && bench.elements.size()<=32,"Invalid bench dimensions.");
    Result out{Field(n*n,1.)};
    auto warn=[&](std::string s) {
        if (std::find(out.warnings.begin(),out.warnings.end(),s)==out.warnings.end()) out.warnings.push_back(s);
    };
    const double span=n*dx;
    for (const auto& e:bench.elements) {
        const double a=e.a,b=e.b;
        need(std::isfinite(a)&&std::isfinite(b)&&std::abs(a)<=1.e8&&std::abs(b)<=1.e8,"Invalid component settings.");
        const auto& t=e.type;
        if (t=="space" || t=="objective") {
            if (t=="objective") {
                need(b>0 && b<=1,"Objective NA must be in (0,1].");
                if (b>lambda/(2*dx)) warn("Pupil undersampled. Reduce pitch.");
            }
            if (std::abs(a)*lambda>n*dx*dx) warn("Long propagation. Check convergence on a larger grid.");
            propagate(out.field,n,dx,nm,a,t=="objective"?b:0,fft);
            continue;
        }
        CausticPicture image;
        CausticLens plate;
        std::string error;
        if (t=="image" && !read_caustic_picture(e.file,image,&error)) throw std::runtime_error(error);
        if (t=="plate") {
            if (!load_caustic_lens(e.file,plate,&error)) throw std::runtime_error(error);
            need(plate.cells && plate.inside.size()==size_t(plate.cells)*plate.cells &&
                 plate.depth.size()==size_t(plate.cells+1)*(plate.cells+1),"Incomplete plate.");
            need(plate.settings.widthMeters>0,"Invalid plate scale.");
            if (plate.settings.widthMeters*1.e6>span) warn("Plate cropped to field. Increase pitch or grid.");
            warn("Imported plate uses normal incidence and selected glass.");
        }
        if (t=="slits" || t=="blaze" || t=="phasegrating" || t=="grating" || t=="target" || t=="relief") {
            need(a>0,"Spacing must be positive.");
            if (a<2*dx) warn("Pattern undersampled. Reduce pitch.");
        }
        if (t=="slits") need(b>0 && b<a,"Slit width must be smaller than spacing.");
        if (t=="aperture") need(a>0 && b>=0 && b<a,"Invalid aperture diameters.");
        if (t=="beam") need(a>0,"Beam radius must be positive.");
        if (t=="lens") need(a!=0 && b>0,"Set nonzero focal length and positive diameter.");
        const bool rings=t=="fresnel" || t=="zones";
        if (rings) {
            need(a>0 && b>0,"Set positive focal length and diameter.");
            if (dx*std::min(span,b)*2>.532*a) warn("Outer zones undersampled. Reduce pitch.");
        }
        const double eta=index_at(e.glass,nm)-1;
        // Physical relief depth for a 2 pi phase change at the design wavelength.
        const double cycles=.532*eta/(lambda*(index_at(e.glass,532)-1));
        const double power=t=="lens"?eta/(index_at(e.glass,587.56)-1)/a:0;
        if ((t=="lens" && std::abs(power)*std::min(span,b)*dx>lambda) ||
            (t=="wedge" && std::abs(eta*a*.001)*dx>lambda*.5))
            warn("Phase gradient aliases. Reduce pitch.");
        if (t=="relief" && tau*eta*std::abs(b)*dx/a>lambda*.5)
            warn("Relief undersampled. Reduce pitch.");
        const double angle=b*tau/360;
        const double cs=std::cos(angle),sn=std::sin(angle);
        std::atomic<bool> undersampled{};
        each_row(n,[&](unsigned j) { for (unsigned i=0;i<n;++i) {
            const double x=(i-n*.5+.5)*dx,y=(n*.5-j-.5)*dx,r2=x*x+y*y;
            auto& v=out.field[j*n+i];
            if (t=="beam") v*=std::exp(-r2/(a*a));
            else if (t=="aperture") { if (4*r2>a*a || 4*r2<b*b) v=0; }
            else if (t=="slits") { if (std::abs(std::abs(x)-a*.5)>b*.5) v=0; }
            else if (t=="grating") v*=.5+.5*std::cos(tau*(x*cs+y*sn)/a);
            else if (rings) {
                // Stable spherical path difference. Half-wave zones block
                // alternate rings. A kinoform wraps the OPD at one wavelength.
                const double path=r2/(std::sqrt(a*a+r2)+a);
                const double zone=path/.532;
                if (4*r2>b*b) v=0;
                else if (t=="zones") {
                    if (zone-std::floor(zone)>=.5) v=0;
                } else v*=std::polar(1.,tau*cycles*(std::ceil(zone)-zone));
            } else if (t=="blaze" || t=="phasegrating") {
                const double u=(x*cs+y*sn)/a;
                const double height=t=="blaze"?u-std::floor(u):.25*(1.+std::cos(tau*u));
                v*=std::polar(1.,tau*cycles*height);
            }
            else if (t=="relief") {
                const double u=tau*x/a,w=tau*y/a;
                v*=std::polar(1.,tau*eta*b/lambda*.5*(std::cos(u)+std::cos(w+.7*std::sin(u))));
            }
            else if (t=="target") {
                const unsigned col=i*3/n,row=j*3/n;
                const double u=x-(int(col)-1)*span/3,w=y+(int(row)-1)*span/3;
                const double pitch=a*(1.5-.25*row);
                v*=std::max(std::abs(u),std::abs(w))<span*.123 ?
                    .5+.48*std::cos(tau*(col==(row+1)%3?u:w)/pitch) : 0.;
            } else if (t=="lens") {
                if (4*r2>b*b) v=0;
                else v*=std::polar(1.,-.5*tau*power*r2/lambda);
            } else if (t=="wedge") v*=std::polar(1.,tau*eta*a*.001*(x*cs+y*sn)/lambda);
            else if (t=="image") {
                const auto ix=size_t(i)*image.width/n,iy=size_t(j)*image.height/n;
                v*=std::sqrt(std::max(0.F,image.light[iy*image.width+ix]));
            } else if (t=="plate") {
                const unsigned m=plate.cells;
                const double scale=m/(plate.settings.widthMeters*1.e6);
                const double u=x*scale+m*.5,w=y*scale+m*.5;
                if (u<0||w<0||u>=m||w>=m) {v=0;continue;}
                const auto ix=unsigned(u),iy=unsigned(w);
                if (!plate.inside[iy*m+ix]) {v=0;continue;}
                const auto k=iy*(m+1)+ix;
                const auto* d=plate.depth.data()+k;
                const double h=std::lerp(std::lerp(double(d[0]),double(d[1]),u-ix),
                    std::lerp(double(d[m+1]),double(d[m+2]),u-ix),w-iy);
                if (std::max(std::abs(d[1]-d[0]),std::abs(d[m+1]-d[0]))*1.e6*scale*dx*eta>lambda*.5)
                    undersampled.store(true,std::memory_order_relaxed);
                v*=std::polar(1.,tau*eta*(h-plate.settings.thicknessMeters)*1.e6/lambda);
            } else throw std::invalid_argument("Unknown optical element: "+t);
        }});
        if (undersampled) warn("Plate undersampled. Treat output as illustrative.");
    }
    return out;
}
}
