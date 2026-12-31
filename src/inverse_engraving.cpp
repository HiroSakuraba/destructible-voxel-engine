#include "inverse_optics_internal.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <sstream>
#include <utility>

namespace dve::optics {
// Heights are in pixel pitches during optimization. The normalized normal
// (-dx,1,-dz) gives an analytic derivative for each sample and its neighbours.
void engrave(const Grid& image,const InverseMaskSettings& s,InverseMaskResult& result,
             std::ostream& html,const Progress& progress) {
    const unsigned n=s.size,count=n*n;
    const double pitch=s.widthCm*10/(n-1),limit=s.depthMm/pitch;
    const double az=s.azimuth*std::numbers::pi/180,el=s.elevation*std::numbers::pi/180;
    const double lx=std::cos(az)*std::cos(el),ly=std::sin(el),lz=std::sin(az)*std::cos(el);
    Grid height(count,.5*limit),candidate(count),gradient(count),prediction(count);
    auto evaluate=[&](const Grid& h,bool differentiate) {
        if (differentiate) std::fill(gradient.begin(),gradient.end(),0.);
        double sum=0;
        for (unsigned i=0;i<count;++i) {
            // The plate diagonal runs from the top left to the bottom right.
            // Evaluate both triangles of the nearest quad, including its last row/column.
            const unsigned a=i-(i%n==n-1)-(i>=count-n?n:0);
            const unsigned b=a+1,c=a+n;
            prediction[i]=0;
            auto triangle=[&](unsigned left,unsigned top) {
                const double x=h[left+1]-h[left],z=h[top+n]-h[top];
                const double inv=1/std::sqrt(1+x*x+z*z);
                const double intensity=(ly-lx*x-lz*z)*inv;
                const double error=intensity-image[i];
                prediction[i]+=.5*std::max(0.,intensity);
                constexpr double smooth=.003;
                sum+=.5*(error*error+smooth*(x*x+z*z));
                if (differentiate) {
                    const double dx=.5*(error*(-lx*inv-intensity*x*inv*inv)+smooth*x);
                    const double dz=.5*(error*(-lz*inv-intensity*z*inv*inv)+smooth*z);
                    gradient[left]-=dx; gradient[left+1]+=dx;
                    gradient[top]-=dz; gradient[top+n]+=dz;
                }
            };
            triangle(c,a);
            triangle(a,b);
        }
        return sum;
    };
    double loss=evaluate(height,true),step=.22;
    result.initialRmse=std::sqrt(loss/count);
    for (unsigned iteration=0;iteration<180;++iteration) {
        if (iteration%4==0) tick(progress,.12F+.6F*iteration/180);
        for (unsigned i=0;i<count;++i)
            candidate[i]=std::clamp(height[i]-step*gradient[i],0.,limit);
        const double trial=evaluate(candidate,false);
        if (trial>=loss) {
            step*=.5;
            if (step<1.e-6) break;
            continue;
        }
        height.swap(candidate);
        step=std::min(.65,step*1.04);
        loss=evaluate(height,true);
        result.iteration=iteration+1;
    }
    // The optimizer penalizes negative dot products to avoid stuck shadows.
    // Report the actual clamped diffuse prediction.
    evaluate(height,false);
    double squared=0;
    Grid mm(count),normalized(count);
    for (unsigned i=0;i<count;++i) {
        squared+=(prediction[i]-image[i])*(prediction[i]-image[i]);
        mm[i]=1.+pitch*height[i]; // leave a one millimetre backing
        normalized[i]=height[i]/limit;
    }
    result.finalRmse=std::sqrt(squared/count);
    std::ostringstream summary;
    summary.precision(4);
    summary<<"Shading RMSE "<<result.initialRmse<<" -> "<<result.finalRmse;
    result.summary=summary.str();
    const auto& folder=result.folder;
    result.mesh="engraving.dmesh";
    const float width=float(.01*s.widthCm);
    tick(progress,.76F);
    auto m=plate(mm,n,width,"Engraving");
    png(folder/"height.png",n,normalized);
    png(folder/"target.png",n,image);
    png(folder/"preview.png",n,prediction);
    stl(folder/"engraving.stl",m);
    html<<"<p>"<<result.summary<<" Â· "<<s.widthCm<<" cm across Â· "<<s.depthMm
        <<" mm depth budget Â· 1 mm backing</p>"
        <<R"HTML(<label>Light azimuth <input id="az" type="range" min="0" max="360" step="any" value=")HTML"
        <<s.azimuth<<R"HTML("></label>
<label>Light elevation <input id="el" type="range" min="5" max="85" step="any" value=")HTML"
        <<s.elevation<<R"HTML("></label>
<button id="reset">Design light</button>
<p>Azimuth turns from +X toward +Z. A diffuse slope model predicts local brightness in linear light. Cast shadows, reflections and ambient light are excluded. The height map spans the full depth budget.</p>
<p><a href="height.png">Height</a> Â· <a href="engraving.stl">STL in mm</a> Â· <a href="engraving.dmesh">Mesh</a></p>
<script>const h=[)HTML";
    for (double v:height) html<<v<<',';
    html<<R"HTML(];
function draw(){
 const a=+$('az').value*Math.PI/180,e=+$('el').value*Math.PI/180;
 const f=ctx.createImageData(n,n);
 for(let i=0;i<n*n;i++){
  const u=i-Number(i%n===n-1)-(i>=n*n-n?n:0);
  const shade=(x,z)=>Math.max(0,(Math.sin(e)-Math.cos(e)*(Math.cos(a)*x+Math.sin(a)*z))/Math.hypot(1,x,z));
  const val=127.5*(shade(h[u+n+1]-h[u+n],h[u+n]-h[u])+shade(h[u+1]-h[u],h[u+n+1]-h[u+1]));
  f.data.set([val,val,val,255],4*i);
 }
 ctx.putImageData(f,0,0);
 $('read').textContent='Azimuth '+$('az').value+'Â° Â· Elevation '+$('el').value+'Â°';
}
$('reset').onclick=()=>{for(const key of ['az','el']) $(key).value=$(key).defaultValue;draw()};
</script>)HTML";
    viewer(html,m,std::max(double(width),.002*(1+s.depthMm)),true);
    tick(progress,.94F);
    meshFile(folder/result.mesh,std::move(m),false);
}
} // namespace dve::optics
