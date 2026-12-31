#include "dve/inverse_mask.hpp"
#include "dve/asset_cooker.hpp"
#include "dve/dvox.hpp"
#include "dve/caustic_lens.hpp"
#include "dve/polygon_asset.hpp"
#include "dve/rgba8_png.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cctype>
#include <complex>
#include <cstdint>
#include <fstream>
#include <locale>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <vector>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <system_error>
#include <utility>

namespace dve {
bool bake_inverse_optics(const std::filesystem::path&, const std::filesystem::path&,
                         const InverseMaskSettings&, InverseMaskResult&, std::string&,
                         const std::function<bool(float)>&);
namespace {
using Pixels = std::vector<unsigned char>;
using Complex = std::complex<double>;
bool valid(const InverseMaskSettings& s) {
    return std::has_single_bit(s.size) && s.size >= 64 && s.size <= 512 &&
        s.steps >= 1 && s.steps <= 288 && s.cutoff >= .01 && s.cutoff <= .45 &&
        s.widthCm >= 1 && s.widthCm <= 500;
}

// Separable radix-2 FFT. Only transform columns intersecting the circular pupil.
class Pupil {
    unsigned n;
    std::vector<Complex> roots, field, column;
    std::vector<unsigned> reverse, frequency;
    double radius2;
    void fft(Complex* a, bool inverse) const {
        for (unsigned j=0; j<n; ++j)
            if (reverse[j]>j) std::swap(a[j],a[reverse[j]]);
        for (unsigned half=1; half<n; half*=2) {
            const unsigned step=n/(2*half);
            for (unsigned i=0; i<n; i+=2*half)
                for (unsigned j=0; j<half; ++j) {
                    const auto w=roots[j*step];
                    const auto t=a[i+j+half]*(inverse ? std::conj(w) : w);
                    a[i+j+half]=a[i+j]-t;
                    a[i+j]+=t;
                }
        }
    }
public:
    explicit Pupil(const InverseMaskSettings& s) : n(s.size), roots(n), field(n*n),
        column(n), reverse(n), frequency(n), radius2(s.cutoff*s.cutoff*n*n) {
        for (unsigned i=0; i<n; ++i) {
            roots[i]=std::polar(1.,-2.*std::numbers::pi*i/n);
            reverse[i]=(reverse[i/2]>>1) | ((i&1)*(n/2));
            unsigned k=std::min(i,n-i);
            frequency[i]=k*k;
        }
    }
    void filter(std::vector<double>& data) {
        std::copy(data.begin(),data.end(),field.begin());
        for (unsigned i=0; i<n; ++i) fft(field.data()+i*n,false);
        for (unsigned x=0; x<n; ++x) {
            if (frequency[x]>=radius2) {
                for (unsigned y=0; y<n; ++y) field[y*n+x]=0.;
                continue;
            }
            for (unsigned y=0; y<n; ++y) column[y]=field[y*n+x];
            fft(column.data(),false);
            for (unsigned y=0; y<n; ++y)
                if (frequency[y]+frequency[x]>=radius2) column[y]=0.;
            fft(column.data(),true);
            for (unsigned y=0; y<n; ++y) field[y*n+x]=column[y];
        }
        for (unsigned i=0; i<n; ++i) fft(field.data()+i*n,true);
        for (unsigned i=0; i<n*n; ++i) data[i]=field[i].real()/(n*n);
    }
};

Pixels fit(const CausticPicture& image, const InverseMaskSettings& s) {
    const unsigned n=s.size;
    Pixels x(n*n);
    const auto w=image.width, h=image.height;
    if (!w || !h || image.light.size()!=std::size_t(w)*h) throw std::runtime_error("Invalid source image");
    const double scale=double(std::max(w,h))/n;
    for (unsigned y=0; y<n; ++y) for (unsigned i=0; i<n; ++i) {
        const double u=(i+.5-n*.5)*scale+w*.5, v=(y+.5-n*.5)*scale+h*.5;
        if (u>=0 && v>=0 && u<w && v<h)
            x[y*n+i]=(image.light[std::size_t(v)*w+std::size_t(u)]>=.5F)!=s.negative;
    }
    if (std::all_of(x.begin(),x.end(),[&](auto p){return p==x[0];}))
        throw std::runtime_error("Use a picture with both dark and light areas at this resolution");
    return x;
}

// White transmits. Merge adjacent solid runs and emit only exposed side walls.
CookedPolygonAsset stencil(const Pixels& mask, unsigned n, float width) {
    ImportedScene scene;
    scene.name="Inverse stencil";
    ImportedMaterial metal;
    metal.name="Dark steel";
    metal.baseColorFactor={.12F,.16F,.19F,1};
    metal.metallicFactor=.8F;
    metal.roughnessFactor=.35F;
    scene.materials.push_back(metal);
    ImportedMesh mesh;
    mesh.name=scene.name;
    const float pitch=width/n, t=width*.005F;
    auto pos=[&](unsigned i){return i*pitch-width*.5F;};
    auto quad=[&](Float3 a, Float3 b, Float3 c, Float3 d, Float3 normal) {
        if (mesh.vertices.size()>=1000000) throw std::runtime_error("Too many edges. Try a lower resolution");
        const auto k=static_cast<unsigned>(mesh.vertices.size());
        mesh.vertices.push_back({a,normal,{0,0}});
        mesh.vertices.push_back({b,normal,{1,0}});
        mesh.vertices.push_back({c,normal,{1,1}});
        mesh.vertices.push_back({d,normal,{0,1}});
        mesh.triangles.push_back({{k,k+1,k+2},0,0});
        mesh.triangles.push_back({{k,k+2,k+3},0,0});
    };
    Pixels used(n*n);
    for (unsigned y=0; y<n; ++y) for (unsigned x=0; x<n; ++x) {
        if (mask[y*n+x] || used[y*n+x]) continue;
        unsigned r=x+1, end=y;
        while (r<n && !mask[y*n+r] && !used[y*n+r]) ++r;
        while (end<n) {
            unsigned k=x;
            while (k<r && !mask[end*n+k] && !used[end*n+k]) ++k;
            if (k!=r) break;
            std::fill(used.begin()+end*n+x,used.begin()+end*n+r,1);
            ++end;
        }
        const float l=pos(x), h=pos(r), a=pos(y), b=pos(end);
        quad({l,t,a},{l,t,b},{h,t,b},{h,t,a},{0,1,0});
        quad({l,0,a},{h,0,a},{h,0,b},{l,0,b},{0,-1,0});
    }
    for (bool swap : {false,true}) for (unsigned y=0; y<=n; ++y) {
        auto edge=[&](unsigned x) {
            const auto solid=[&](unsigned row){return !mask[swap ? x*n+row : row*n+x];};
            return int(y && solid(y-1))-int(y<n && solid(y));
        };
        for (unsigned x=0; x<n;) {
            int sign=edge(x);
            if (!sign) {++x; continue;}
            unsigned start=x++;
            while (x<n && edge(x)==sign) ++x;
            float a=pos(start),b=pos(x),z=pos(y),d=float(sign);
            if ((sign<0)!=swap) std::swap(a,b);
            if (swap) quad({z,0,a},{z,0,b},{z,t,b},{z,t,a},{d,0,0});
            else quad({a,0,z},{b,0,z},{b,t,z},{a,t,z},{0,0,d});
        }
    }
    scene.meshes.push_back(std::move(mesh));
    ImportedNode node;
    node.name=scene.name;
    node.mesh=0U;
    scene.nodes.push_back(node);
    scene.roots={0U};
    return cook_polygon_scene(scene);
}
} // namespace

bool parse_inverse_mask(std::string_view text, InverseMaskSettings& settings, std::string& error) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    std::istringstream in{std::string(text)};
    in.imbue(std::locale::classic());
    InverseMaskSettings s;
    std::string mode, extra;
    if (text.starts_with("lantern") || text.starts_with("engrave")) {
        const bool lamp=text.starts_with("lantern");
        s.mode=lamp?InverseMode::Lantern:InverseMode::Engraving;
        if ((in>>mode>>s.size>>s.widthCm) && (lamp ?
                (mode=="lantern" && (in>>s.distanceCm>>s.separationMm)) :
                (mode=="engrave" && (in>>s.depthMm>>s.azimuth>>s.elevation))) &&
                !(in>>extra) && valid_optical_design(s)) {
            settings=s;
            return true;
        }
        error=lamp?"Try lantern 96 16 80 2. Wall distance must exceed diameter. Light spacing up to half the diameter."
                  :"Try engrave 192 12 4 240 6. Depth 0.1-20 mm, azimuth 0-360, elevation 5-85.";
        return false;
    }
    if (text.starts_with("shadow") || text.starts_with("litho")) {
        if (in>>mode>>s.size>>s.widthCm && s.widthCm>=1 && s.widthCm<=500 && s.size>=32) {
            if (mode=="shadow" && s.size<=96) {
                s.mode=InverseMode::Shadow;
                std::getline(in>>std::ws,s.sideImage);
                const auto& name=s.sideImage;
                if (name.find_first_of("/\\:")==std::string::npos && name!="." && name!="..") {
                    settings=s;
                    return true;
                }
            }
            if (mode=="litho" && s.size<=256 && (in>>s.thinMm>>s.thickMm>>s.absorption)
                && s.thinMm>=.1 && s.thickMm>s.thinMm && s.thickMm<=20 && s.absorption>=.05
                && s.absorption<=10 && !(in>>extra)) {
                s.mode=InverseMode::Lithophane;
                settings=s;
                return true;
            }
        }
        error="Try shadow 64 20 [side.png] or litho 128 15 0.8 3.2 1.2";
        return false;
    }
    if (!(in>>s.size>>s.steps>>s.cutoff>>s.widthCm) || !valid(s) ||
        ((in>>mode) && (mode!="negative" || (in>>extra)))) {
        error="Use size 64/128/256/512, steps 1-288, cutoff 0.01-0.45, width 1-500 cm and optional negative";
        return false;
    }
    s.negative=mode=="negative";
    settings=s;
    return true;
}

bool bake_inverse_mask(const std::filesystem::path& image, const std::filesystem::path& parent,
                       const InverseMaskSettings& s, InverseMaskResult& out,
                       std::string& error, const std::function<bool(float)>& progress) {
    if (s.mode!=InverseMode::Stencil)
        return bake_inverse_optics(image,parent,s,out,error,progress);
    std::filesystem::path created;
    error.clear();
    try {
        if (!valid(s)) throw std::runtime_error("Invalid inverse mask settings");
        auto report=[&](float p) {
            if (progress && !progress(p)) throw std::runtime_error("Cancelled");
        };
        report(0);
        CausticPicture source;
        if (!import_caustic_picture(image,source,&error)) return false;
        const auto x=fit(source,s);
        const auto n=s.size, count=n*n;
        InverseMaskResult result;
        Pupil pupil(s);
        std::vector<double> score(x.begin(),x.end()), field(count);
        Pixels plain(count), mask(count), printed(count);
        result.best=count+1;
        for (unsigned step=0; step<=s.steps; ++step) {
            report(.88F*step/s.steps);
            for (unsigned i=0; i<count; ++i) field[i]=score[i]>0;
            pupil.filter(field);
            unsigned wrong=0;
            for (unsigned i=0; i<count; ++i) {
                bool lit=29*field[i]>14+x[i];
                if (!step) plain[i]=lit;
                wrong+=lit!=(x[i]!=0);
            }
            if (!step) result.before=wrong;
            result.last=wrong;
            if (wrong<result.best) {
                result.best=wrong;
                result.iteration=step;
                result.exposureError=0;
                for (unsigned i=0; i<count; ++i) {
                    mask[i]=score[i]>0;
                    printed[i]=29*field[i]>14+x[i];
                    result.exposureError+=(field[i]>.5)!=(x[i]!=0);
                }
            }
            if (!wrong || step==s.steps) break;
            for (unsigned i=0; i<count; ++i) field[i]=x[i]-int(29*field[i]>14+x[i]);
            pupil.filter(field);
            for (unsigned i=0; i<count; ++i) score[i]+=(s.steps-step)/400.*field[i];
        }
        report(.9F);
        auto mesh=stencil(mask,n,static_cast<float>(s.widthCm/100.));
        report(.93F);
        CookedVoxelAsset vox;
        vox.voxelSizeMeters=static_cast<float>(s.widthCm/(100*n));
        auto& air=vox.materials.emplace_back();
        air.name="Air";
        air.baseColor={0,0,0,0};
        air.structural=false;
        air.densityKilogramsPerCubicMeter=0;
        auto& steel=vox.materials.emplace_back();
        steel.name="Stencil steel";
        steel.baseColor={.12F,.16F,.19F,1};
        steel.roughness=.35F;
        steel.densityKilogramsPerCubicMeter=7850;
        const int side=static_cast<int>(n);
        const int layers=std::max(1,(side+100)/200);
        for (int z=0; z<side; ++z) for (int col=0; col<side; ++col)
            if (!mask[static_cast<unsigned>(z*side+col)])
                for (int y=0; y<layers; ++y)
                    vox.object.set_voxel({col-side/2,y,z-side/2},1);
        report(.95F);
        std::filesystem::create_directories(parent);
        for (unsigned id=1; id<=9999; ++id) {
            auto dir=parent/image.stem();
            if (id>1) dir+=" "+std::to_string(id);
            if (std::filesystem::create_directory(dir)) {created=dir; break;}
        }
        if (created.empty()) throw std::runtime_error("No free output directory");
        result.folder=created;
        Pixels panel(count*16,255), binary(count*4,255), diff(count*4,255);
        for (unsigned i=0; i<count; ++i) {
            unsigned pane=0;
            for (unsigned char on : {x[i],plain[i],mask[i],printed[i]}) {
                unsigned j=4*((i/n)*4*n+pane++*n+i%n);
                panel[j]=on?255:15; panel[j+1]=on?217:22; panel[j+2]=on?135:29;
            }
            unsigned j=i*4;
            binary[j]=binary[j+1]=binary[j+2]=mask[i]?255:0;
            diff[j]=x[i]>printed[i]?255:0;
            diff[j+1]=diff[j+2]=printed[i]>x[i]?255:0;
        }
        if (!write_rgba8_png(created/"mask.png",n,n,binary,&error) ||
            !write_rgba8_png(created/"preview.png",4*n,n,panel,&error) ||
            !write_rgba8_png(created/"error.png",n,n,diff,&error) ||
            !write_dvox(created/"stencil.dvox",vox,{},&error) ||
            !write_dmesh(created/"stencil.dmesh",mesh,&error))
            throw std::runtime_error(error.empty()?"Could not write stencil files":error);
        for (unsigned i=0; i<count; ++i)
            binary[i*4]=binary[i*4+1]=binary[i*4+2]=x[i]?255:0;
        if (!write_rgba8_png(created/"target.png",n,n,binary,&error))
            throw std::runtime_error(error.empty()?"Could not save target":error);
        std::ofstream log(created/"settings.txt");
        log.imbue(std::locale::classic());
        log.precision(12);
        log<<s.size<<" "<<s.steps<<" "<<s.cutoff<<" "<<s.widthCm<<(s.negative?" negative":"")
           <<"\nPreview from left to right: target, plain print, best mask, corrected print."
           <<"\nErrors: red = missing, cyan = extra. White mask pixels transmit."
           <<"\nPlain errors "<<result.before<<"\nBest errors "<<result.best
           <<"\nBest iteration "<<result.iteration<<"\nLast errors "<<result.last
           <<"\nFixed 0.5 exposure errors "<<result.exposureError<<"\n";
        log.close();
        if (!log) throw std::runtime_error("Could not save stencil settings");
        std::ofstream page(created/"review.html");
        page << R"HTML(<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Stencil review | DVE</title><style>
body{margin:4%;background:#0f161d;color:#e1f1ed;font:16px/1.6 system-ui}
h1{line-height:1.1;font-size:clamp(2rem,5vw,4rem)}small,a{color:#92e8ce}
header,figcaption{display:grid;grid-template-columns:repeat(4,1fr);gap:8px}
figure{margin:2rem 0}img{display:block;width:100%;image-rendering:pixelated}
figure img{border:1px solid #405360}b{display:block;font-size:1.4rem;color:#ffd987}
details{margin:1em 0}summary{cursor:pointer}details img{max-width:600px}
@media(max-width:560px){header{grid-template-columns:repeat(2,1fr)}figcaption{font-size:12px}}
</style><small>DVE / INVERSE DESIGNER</small><h1>Stencil review</h1><header>)HTML"
             << "<div>Plain errors<b>" << result.before << "</b></div><div>Best errors<b>" << result.best
             << "</b></div><div>Best step<b>" << result.iteration << "</b></div><div>Fixed exposure errors<b>"
             << result.exposureError << "</b></div></header>";
        if (!result.iteration) page << "<p>No step improved the design score. The original mask was retained.</p>";
        page << R"HTML(<figure><figcaption><span>Target</span><span>Plain print</span><span>Best mask</span><span>Corrected print</span></figcaption>
<img src="preview.png" alt="Target and simulated prints"></figure>
<p>The design score uses a threshold of 15/29 inside the target and 14/29 outside it. Fixed exposure uses 0.5 everywhere.</p>
<details open><summary>Error map · red pixels are missing, cyan pixels are extra</summary><img src="error.png" alt="Design errors"></details>
<a href="target.png">Binary target</a> · <a href="mask.png">Mask</a> · <a href="stencil.dmesh">DVE mesh</a> · <a href="stencil.dvox">Voxel stencil</a> · <a href="settings.txt">Settings</a>
<p>White mask pixels transmit. The simulation assumes a periodic image and an ideal filter. Check disconnected islands before fabrication.</p></html>)HTML";
        page.close();
        if (!page) throw std::runtime_error("Could not save stencil review");
        report(1);
        out=std::move(result);
        return true;
    } catch (const std::exception& ex) {
        error=ex.what();
        if (!created.empty()) {
            std::error_code ec;
            for (auto name : {"target.png","mask.png","error.png","preview.png","stencil.dmesh","stencil.dvox","settings.txt","review.html"})
                std::filesystem::remove(created/name,ec);
            std::filesystem::remove(created,ec);
        }
        return false;
    }
}
} // namespace dve
