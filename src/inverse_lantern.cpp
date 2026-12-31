#include "inverse_optics_internal.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace dve::optics {
namespace {
// Units of the shade radius. The receiver is z=distance, with width and
// height 1.6*distance. Trace from each lamp through both skins of the shade.
struct Ray { int inner,outer; };
Ray ray(double source,double x,double y,double distance,int n) {
    const double dx=x-source,den=dx*dx+distance*distance;
    auto cell=[&](double radius) {
        const double t=(std::sqrt(den*radius*radius-distance*distance*source*source)-source*dx)/den;
        const double angle=std::atan2(source+t*dx,t*distance);
        const int col=int(std::floor(n*(.5+angle*1.5/std::numbers::pi)));
        const int row=int(std::floor(n*(.5+.5*t*y)));
        return col>=0 && col<n && row>=0 && row<n ? row*n+col : -1;
    };
    return {cell(.98),cell(1.)};
}
bool through(const Bytes& open,Ray r) {
    return r.inner>=0 && r.outer>=0 && open[r.inner] && open[r.outer];
}

// Anchor floating islands to the rim, then eliminate diagonal-only contact
// between cutouts. All operations add solid material.
void reinforce(Bytes& open,int n) {
    Bytes seen(open.size());
    std::vector<int> todo;
    auto visit=[&](int i) {
        if (!open[i] && !seen[i]) {seen[i]=1;todo.push_back(i);}
    };
    auto flood=[&] {
        while (!todo.empty()) {
            int i=todo.back();
            todo.pop_back();
            if (i%n) visit(i-1);
            if (i%n<n-1) visit(i+1);
            if (i>=n) visit(i-n);
            if (i<n*n-n) visit(i+n);
        }
    };
    visit(0);
    flood();
    for (int i=0;i<n*n;++i) if (!open[i] && !seen[i]) {
        for (int k=i;!seen[k];k-=n) {open[k]=0;visit(k);}
        flood();
    }
    bool again=true;
    while (again) {
        again=false;
        for (int y=0;y<n-1;++y) for (int x=0;x<n-1;++x) {
            int i=y*n+x;
            if (open[i]==open[i+n+1] && open[i+1]==open[i+n] && open[i]!=open[i+1]) {
                open[i+(open[i]?0:1)]=0;
                again=true;
            }
        }
    }
}

ImportedMesh drum(const Bytes& open,int n,double width) {
    ImportedMesh mesh;
    mesh.name="Lantern";
    const int cols=3*n;
    auto hole=[&](int x,int y) {
        return x>=n && x<2*n && y>=0 && y<n && open[y*n+x-n];
    };
    // Shared vertices across the seam and cut edges. Separate inner and
    // outer rings are joined around the openings and at both ends.
    std::vector<unsigned> ids(2*cols*(n+1),~0U);
    auto vertex=[&](int x,int y,int inner) {
        x%=cols;
        auto& k=ids[(inner*(n+1)+y)*cols+x];
        if (k==~0U) {
            const double angle=std::numbers::pi*(2.*x/cols-1.);
            const double r=width*(inner?.49:.5);
            k=static_cast<unsigned>(mesh.vertices.size());
            mesh.vertices.push_back({{float(r*std::sin(angle)),float(width*(1.-double(y)/n)),
                                     float(r*std::cos(angle))},{},{float(x)/cols,float(y)/n}});
        }
        return k;
    };
    for (int y=0;y<n;++y) for(int x=0;x<cols;++x) {
        if (hole(x,y)) continue;
        auto a=vertex(x,y,0), b=vertex(x+1,y,0), c=vertex(x+1,y+1,0), d=vertex(x,y+1,0);
        auto A=vertex(x,y,1), B=vertex(x+1,y,1), C=vertex(x+1,y+1,1), D=vertex(x,y+1,1);
        quad(mesh,a,d,c,b);
        quad(mesh,A,B,C,D);
        if (!y || hole(x,y-1)) quad(mesh,a,b,B,A);
        if (y==n-1 || hole(x,y+1)) quad(mesh,c,d,D,C);
        if (hole(x-1,y)) quad(mesh,d,a,A,D);
        if (hole(x+1,y)) quad(mesh,b,c,C,B);
    }
    return mesh;
}
} // namespace

void lantern(const Grid& image,const InverseMaskSettings& s,InverseMaskResult& result,
             std::ostream& html,const Progress& progress) {
    const int n=int(s.size),count=n*n;
    const double distance=s.distanceCm*2/s.widthCm, offset=s.separationMm/(10*s.widthCm);
    using Pair=std::array<Ray,2>;
    std::vector<Pair> traces(count);
    std::vector<std::vector<int>> affected(count);
    Bytes open(count);
    Grid votes(count),weights(count),target(count),prediction(count);
    for (int i=0;i<count;++i) {
        target[i]=image[i]>=.5;
        const double x=1.6*distance*((i%n+.5)/n-.5),y=1.6*distance*((i/n+.5)/n-.5);
        traces[i]={ray(-offset,x,y,distance,n),ray(offset,x,y,distance,n)};
        for (const auto r:traces[i]) {
            if (r.inner<0 || r.outer<0) continue;
            for (int k:{r.inner,r.outer}) {
                votes[k]+=target[i]; weights[k]+=1;
                if (affected[k].empty() || affected[k].back()!=i) affected[k].push_back(i);
            }
        }
    }
    auto exposure=[&](int i){return .5*(int(through(open,traces[i][0]))+int(through(open,traces[i][1])));};
    auto loss=[&](int i){double d=exposure(i)-target[i];return d*d;};
    auto interior=[&](int i){return i%n>0 && i%n<n-1 && i/n>0 && i/n<n-1;};
    for (int i=0;i<count;++i) open[i]=interior(i) && target[i];
    auto rms=[&] {
        double sum=0;
        for (int i=0;i<count;++i) sum+=loss(i);
        return std::sqrt(sum/count);
    };
    result.initialRmse=rms();
    Bytes best;
    result.finalRmse=2;
    // Compare a plain wrap to back-projected votes. Keep the best supported
    // shade after paired-light coordinate descent from each initialization.
    for(int seed=0;seed<2;++seed) {
        if(seed) for(int i=0;i<count;++i) open[i]=interior(i) && weights[i] && votes[i]*2>=weights[i];
        for (int pass=0;pass<6;++pass) {
            tick(progress,.14F+.05F*(seed*6+pass));
            auto trial=open;
            reinforce(trial,n);
            trial.swap(open);
            double score=rms();
            if (score<result.finalRmse && std::any_of(open.begin(),open.end(),[](auto v){return v!=0;})) {best=open; result.finalRmse=score;}
            trial.swap(open);
            if (pass==5) break;
            bool changed=false;
            for (int i=0;i<count;++i) if (interior(i)) {
                double delta=0;
                for (int j:affected[i]) delta-=loss(j);
                open[i]^=1;
                for (int j:affected[i]) delta+=loss(j);
                if (delta<0) changed=true;
                else open[i]^=1;
            }
            if (!changed) break;
        }
    }
    open=std::move(best);
    if (open.empty())
        throw std::runtime_error("No openings remain. Try a brighter picture or closer lights.");
    for (int i=0;i<count;++i) prediction[i]=exposure(i);
    const auto& folder=result.folder;
    result.mesh="lantern.dmesh";
    png(folder/"target.png",n,target);
    png(folder/"openings.png",n,Grid(open.begin(),open.end()));
    png(folder/"preview.png",n,prediction);
    auto mesh=drum(open,n,s.widthCm*.01);
    stl(folder/"lantern.stl",mesh);
    tick(progress,.85F);
    std::ostringstream summary;
    summary.precision(4);
    summary<<"Plain / fitted wall RMSE "<<result.initialRmse<<" / "<<result.finalRmse;
    result.summary=summary.str();
    html<<"<p>"<<result.summary<<" · diameter and height "<<s.widthCm<<" cm · wall thickness "
        <<.1*s.widthCm<<" mm</p>"
        <<R"HTML(<label>Lamp spacing (mm)<input type="range" id="spacing" min="0" step="any" max=")HTML"
        <<5*s.widthCm<<"\" value=\""<<s.separationMm<<R"HTML("></label>
<label>Right lamp share<input type="range" id="mix" min="0" max="100" value="50"></label>
<label>Wall distance (cm)<input type="range" id="wall" step="any" min=")HTML"<<s.widthCm
        <<"\" max=\""<<std::max(s.widthCm*10,2*s.distanceCm)<<"\" value=\""<<s.distanceCm<<R"HTML("></label>
<button id="reset">Design lighting</button>
<p>Both point lamps are at mid-height on the X axis. The square wall faces the shade along +Z. Its side is 1.6 times the original distance from the axis. The preview measures light passing through the shade at each pixel centre. It ignores falloff, scattering and stray light from the open ends.</p>
<p><a href="openings.png">Cut pattern</a> · <a href="lantern.stl">STL in mm</a> · <a href="lantern.dmesh">Mesh</a></p>
<script>const diameter=)HTML"<<s.widthCm<<",original="<<distance<<",holes='";
    for (int b:open) html<<b;
    html<<R"HTML(';
function draw(){
 const offset=+$('spacing').value/(10*diameter),mix=+$('mix').value/100,d=2*$('wall').value/diameter;
 const f=ctx.createImageData(n,n);
 function ray(q,x,y){
  const dx=x-q,den=dx*dx+d*d;
  for(const r of [.98,1]){
   const t=(Math.sqrt(den*r*r-d*d*q*q)-q*dx)/den;
   const u=Math.floor(n*(.5+Math.atan2(q+t*dx,t*d)*1.5/Math.PI)),v=Math.floor(n*(.5+.5*t*y));
   if(u<0||u>=n||v<0||v>=n||holes[v*n+u]!=='1')return 0;
  }
  return 1;
 }
 for(let i=0;i<n*n;i++){
  const x=1.6*original*((i%n+.5)/n-.5), y=1.6*original*((Math.floor(i/n)+.5)/n-.5);
  const val=Math.round(255*((1-mix)*ray(-offset,x,y)+mix*ray(offset,x,y)));
  f.data.set([val,val,val,255],4*i);
 }
 ctx.putImageData(f,0,0);
 $('read').textContent='Spacing '+Number($('spacing').value).toFixed(1)+' mm · Right '+Math.round(mix*100)+'% · Wall '+Number($('wall').value).toFixed(1)+' cm';
}
$('reset').onclick=()=>{for(const id of ['spacing','mix','wall']) $(id).value=$(id).defaultValue;draw()};
</script>)HTML";
    viewer(html,mesh,.01*s.widthCm,false);
    tick(progress,.95F);
    meshFile(folder/result.mesh,std::move(mesh),false);
}
} // namespace dve::optics
