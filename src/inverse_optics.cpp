#include "inverse_optics_internal.hpp"
#include "dve/caustic_lens.hpp"
#include "dve/dvox.hpp"
#include "dve/polygon_asset.hpp"
#include "dve/rgba8_png.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <fstream>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <vector>
#include <cstddef>
#include <cstdint>
#include <string>
#include <system_error>
#include <utility>

namespace dve {
namespace optics {
void tick(const Progress& callback, float value) {
    if (callback && !callback(value)) throw std::runtime_error("Cancelled");
}

Grid sample(const fs::path& path, unsigned n) {
    CausticPicture pic;
    std::string error;
    if (!import_caustic_picture(path,pic,&error) || !pic.width || !pic.height)
        throw std::runtime_error("Cannot read picture: "+error);
    Grid pixels(n*n);
    const double scale=double(std::max(pic.width,pic.height))/n;
    for (unsigned y=0;y<n;++y) for (unsigned x=0;x<n;++x) {
        const double u=(x+.5-n*.5)*scale+pic.width*.5;
        const double v=(y+.5-n*.5)*scale+pic.height*.5;
        if (u>=0 && v>=0 && u<pic.width && v<pic.height)
            pixels[y*n+x]=std::clamp(double(pic.light[std::size_t(v)*pic.width+std::size_t(u)]),0.,1.);
    }
    return pixels;
}

void png(const fs::path& path, unsigned n, const Grid& values) {
    Bytes rgba(n*n*4,255);
    for (unsigned i=0;i<n*n;++i) {
        const auto v=std::uint8_t(std::lround(255*std::clamp(values[i],0.,1.)));
        rgba[4*i]=rgba[4*i+1]=rgba[4*i+2]=v;
    }
    std::string error;
    if (!write_rgba8_png(path,n,n,rgba,&error)) throw std::runtime_error(error);
}

void meshFile(const fs::path& path, ImportedMesh mesh, bool resin, std::vector<ImportedMaterial> palette) {
    ImportedScene scene;
    scene.name=mesh.name;
    ImportedMaterial mat;
    mat.name=resin?"Ivory resin":"Shadow bronze";
    mat.baseColorFactor=resin?Float4{.95F,.87F,.74F,1}:Float4{.24F,.12F,.06F,1};
    mat.metallicFactor=resin?0.F:.8F;
    mat.roughnessFactor=.45F;
    scene.materials=std::move(palette);
    if (scene.materials.empty()) scene.materials.push_back(mat);
    scene.meshes.push_back(std::move(mesh));
    ImportedNode node;
    node.name=scene.name;
    node.mesh=0;
    scene.nodes.push_back(node);
    scene.roots={0};
    auto asset=cook_polygon_scene(scene);
    if (resin) {
        for (auto& m:asset.materials) { m.transmission=.65F; m.indexOfRefraction=1.47F; }
        asset.contentHash=polygon_asset_content_hash(asset);
    }
    std::string error;
    if (!write_dmesh(path,asset,&error)) throw std::runtime_error(error);
}

void quad(ImportedMesh& mesh,unsigned a,unsigned b,unsigned c,unsigned d) {
    mesh.triangles.push_back({{a,b,c},0,0});
    mesh.triangles.push_back({{a,c,d},0,0});
}

// Closed grid, including the underside. STL coordinates are millimetres with Z up.
void stl(const fs::path& path,const ImportedMesh& m) {
    std::ofstream f(path,std::ios::binary);
    f.exceptions(std::ios::badbit|std::ios::failbit);
    auto word=[&](std::uint32_t v) {
        for (unsigned i=0;i<4;++i) f.put(char((v>>(8*i))&255));
    };
    auto value=[&](float x) { word(std::bit_cast<std::uint32_t>(x)); };
    f.write(std::string(80,' ').data(),80);
    word(static_cast<unsigned>(m.triangles.size()));
    for (const auto& t:m.triangles) {
        const auto vertex=[&](unsigned k){return m.vertices[t.indices[k]].position;};
        const auto a=vertex(0), b=vertex(1), c=vertex(2);
        const Float3 u{b.x-a.x,b.y-a.y,b.z-a.z}, v{c.x-a.x,c.y-a.y,c.z-a.z};
        const Float3 normal{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};
        const auto len=std::hypot(normal.x,normal.y,normal.z);
        value(normal.x/len); value(-normal.z/len); value(normal.y/len);
        for (const auto p:{a,b,c}) { value(p.x*1000); value(-p.z*1000); value(p.y*1000); }
        f.put(0); f.put(0);
    }
    f.close();
}

// Embed the actual indexed triangle positions. No local file fetches are needed.
void viewer(std::ostream& html,const ImportedMesh& mesh,double width,bool relief) {
    html<<R"VIEW(<section class="viewer"><canvas id="shape" width="640" height="640" style="touch-action:none;cursor:grab" aria-label="Rotate model"></canvas>
<div><small>GEOMETRY</small><h2>Inspect the mesh</h2><p id="shapeStatus">Drag to turn the model. Dimensions are shown at true proportions.</p>
<label>Turn <input id="yaw" type="range" min="-180" max="180" value="32"></label>
<label>Tilt <input id="pitch" type="range" min="-90" max="90" value=")VIEW"
        <<(relief?58:20)<<R"VIEW("></label>
<p>)VIEW"<<mesh.triangles.size()<<R"VIEW( triangles</p></div></section>
<style>.viewer{margin:28px 0;align-items:center}.viewer canvas{background:radial-gradient(ellipse at 50% 35%,#334854,#19232e)}
@media(max-width:620px){section.viewer{grid-template-columns:1fr}}</style>
<script>
(()=>{
 const canvas=$('shape'),gl=canvas.getContext('webgl2',{antialias:true,alpha:true});
 if(!gl){$('shapeStatus').textContent='WebGL 2 unavailable. Open the mesh in DVE.';return}
 const positions=new Float32Array([)VIEW";
    for (const auto& v:mesh.vertices)
        html<<v.position.x/width<<','<<v.position.y/width-(relief?0.:.5)<<','<<v.position.z/width<<',';
    html<<"]);const index=new Uint32Array([";
    for (const auto& t:mesh.triangles) html<<t.indices[0]<<','<<t.indices[1]<<','<<t.indices[2]<<',';
    html<<"]);const resin="<<(relief?"true":"false")<<R"VIEW(;
 const program=gl.createProgram();
 function shader(kind,source){
  const sh=gl.createShader(kind);gl.shaderSource(sh,source);gl.compileShader(sh);
  if(!gl.getShaderParameter(sh,gl.COMPILE_STATUS))throw Error(gl.getShaderInfoLog(sh));
  gl.attachShader(program,sh);
 }
 shader(gl.VERTEX_SHADER,`#version 300 es
 layout(location=0) in vec3 position;
 uniform vec2 angles;
 out vec3 world;
 void main(){
  vec2 c=cos(angles),s=sin(angles);
  vec3 p=vec3(c.x*position.x+s.x*position.z,position.y,-s.x*position.x+c.x*position.z);
  world=vec3(p.x,c.y*p.y-s.y*p.z,s.y*p.y+c.y*p.z);
  gl_Position=vec4(world.xy*1.14,-world.z,1.);
 }`);
 shader(gl.FRAGMENT_SHADER,`#version 300 es
 precision highp float;
 in vec3 world;
 uniform vec3 base;
 out vec4 frag;
 void main(){
  vec3 n=normalize(cross(dFdx(world),dFdy(world)));
  vec3 l=normalize(vec3(-.5,.75,.45));
  float light=.22+.83*max(dot(n,l),0.)+.18*max(-n.y,0.);
  float spec=pow(max(0.,dot(n,normalize(l+vec3(0.,0.,1.)))),24.);
  frag=vec4(sqrt(base*light+vec3(.34*spec)),1.);
 }`);
 gl.linkProgram(program);if(!gl.getProgramParameter(program,gl.LINK_STATUS))throw Error(gl.getProgramInfoLog(program));
 gl.useProgram(program);gl.enable(gl.DEPTH_TEST);
 function bind(t,data){gl.bindBuffer(t,gl.createBuffer());gl.bufferData(t,data,gl.STATIC_DRAW)}
 bind(gl.ARRAY_BUFFER,positions);gl.vertexAttribPointer(0,3,gl.FLOAT,false,0,0);gl.enableVertexAttribArray(0);
 bind(gl.ELEMENT_ARRAY_BUFFER,index);
 gl.uniform3fv(gl.getUniformLocation(program,'base'),resin?[.96,.83,.65]:[.74,.35,.13]);
 const a=gl.getUniformLocation(program,'angles'),yaw=$('yaw'),pitch=$('pitch');
 function paint(){
  gl.clear(gl.COLOR_BUFFER_BIT|gl.DEPTH_BUFFER_BIT);
  gl.uniform2f(a,yaw.value*Math.PI/180,pitch.value*Math.PI/180);
  gl.drawElements(gl.TRIANGLES,index.length,gl.UNSIGNED_INT,0);
 }
 yaw.addEventListener('input',paint);pitch.addEventListener('input',paint);
 canvas.onpointerdown=e=>canvas.setPointerCapture(e.pointerId);
 canvas.onpointermove=e=>{
  if(!canvas.hasPointerCapture(e.pointerId))return;
  yaw.value=((+yaw.value+e.movementX+540)%360)-180;pitch.value=+pitch.value+e.movementY;paint();
 };
 paint();
})();
</script>)VIEW";
}

ImportedMesh plate(const Grid& mm,unsigned n,float width,const char* name) {
    ImportedMesh m;
    m.name=name;
    const unsigned offset=n*n;
    for (unsigned layer=0;layer<2;++layer) {
        for (unsigned y=0;y<n;++y) for (unsigned x=0;x<n;++x) {
            unsigned i=y*n+x;
            double t=mm[i];
            float u=float(x)/(n-1), v=float(y)/(n-1);
            m.vertices.push_back({{(u-.5F)*width,layer?0.F:float(.001*t),(v-.5F)*width},{},{u,v}});
        }
    }
    for (unsigned y=0;y+1<n;++y) for (unsigned x=0;x+1<n;++x) {
        const auto i=y*n+x,j=i+offset;
        quad(m,i,i+n,i+n+1,i+1);
        quad(m,j,j+1,j+n+1,j+n);
    }
    auto wall=[&](unsigned a,unsigned b){quad(m,b,a,a+offset,b+offset);};
    for (unsigned k=0;k+1<n;++k) {
        wall(k+1,k);
        wall(offset-n+k,offset-n+k+1);
        wall(k*n,(k+1)*n);
        wall((k+2)*n-1,(k+1)*n-1);
    }
    return m;
}

void litho(const Grid& light,const InverseMaskSettings& s,InverseMaskResult& result,
           std::ostream& html,const Progress& progress) {
    const auto n=s.size, offset=n*n;
    const double bright=std::exp(-s.absorption*s.thinMm), dark=std::exp(-s.absorption*s.thickMm);
    const float width=float(s.widthCm*.01);
    Grid prediction(offset),mm(offset);
    for (unsigned i=0;i<offset;++i) {
        mm[i]=-std::log(dark+(bright-dark)*light[i])/s.absorption;
        prediction[i]=std::exp(-s.absorption*mm[i]);
    }
    auto m=plate(mm,n,width,"Lithophane");
    tick(progress,.56F);
    result.mesh="lithophane.dmesh";
    const auto& folder=result.folder;
    png(folder/"target.png",n,light);
    png(folder/"preview.png",n,prediction);
    stl(folder/"lithophane.stl",m);
    html << "<p>Thickness " << s.thinMm << "–" << s.thickMm << " mm · width " << s.widthCm
         << " cm. Adjust the backlight and absorption to inspect the same plate.</p>"
         << R"VIEW(<label>Backlight <input id="gain" type="range" min="0" max="10" step=".05" value="2"></label>
<label>Absorption / mm <input id="mu" type="range" min=".05" max="10" step=".01" value=")VIEW"
         << s.absorption << R"VIEW("></label>
<p><a href="lithophane.stl">STL in mm</a> · <a href="lithophane.dmesh">DVE mesh</a> · <a href="preview.png">Linear transmission</a></p>
<p>Beer–Lambert estimate in linear light, displayed with gamma correction. The scene material is approximate. Check a sample of your resin before printing.</p>
<script>const heights=[)VIEW";
    for (unsigned i=0;i<offset;++i) html<<1000*m.vertices[i].position.y<<',';
    html<<R"VIEW(];
function draw(){
 const gain=+$('gain').value, mu=+$('mu').value, a=ctx.createImageData(n,n);
 for(let i=0;i<n*n;i++){
  const v=255*Math.pow(Math.min(1,gain*Math.exp(-mu*heights[i])),1/2.2);
  a.data.set([v,.93*v,.8*v,255],4*i);
 }
 ctx.putImageData(a,0,0);
 $('read').textContent='Backlight ×'+gain.toFixed(2)+'   /   Absorption '+mu.toFixed(2)+' per mm';
}</script>)VIEW";
    result.summary="Closed lithophane with millimetre STL";
    tick(progress,.9F);
    viewer(html,m,width,true);
    meshFile(folder/result.mesh,std::move(m),true);
}

// Decompose each row into runs. Intersecting two back-projected silhouettes
// gives a Cartesian product of runs in each horizontal slice.
using Run=std::pair<unsigned,unsigned>;
std::vector<Run> runs(const Grid& image,unsigned row,unsigned n) {
    std::vector<Run> out;
    for (unsigned x=0;x<n;) {
        if (image[row*n+x]<.5) {++x; continue;}
        const auto a=x++;
        while (x<n && image[row*n+x]>=.5) ++x;
        out.emplace_back(a,x);
    }
    return out;
}

// Greedy surface quads. Cyclic order gives u cross v = outward axis.
ImportedMesh shell(const Bytes& solid,unsigned n,float pitch,const Progress& progress) {
    ImportedMesh mesh;
    mesh.name="Shadow sculpture";
    using Point=std::array<unsigned,3>;
    auto material=[&](Point a){return solid[(a[1]*n+a[2])*n+a[0]];};
    std::vector<int> faces(n*n);
    for (unsigned axis=0;axis<3;++axis) {
        const unsigned u=(axis+1)%3,v=(axis+2)%3;
        for (unsigned plane=0;plane<=n;++plane) {
            tick(progress,.4F+.45F*(axis+float(plane)/n)/3);
            Point p{};
            for (unsigned y=0;y<n;++y) for (unsigned x=0;x<n;++x) {
                p[u]=x; p[v]=y;
                p[axis]=plane?plane-1:0;
                const int left=plane ? material(p) : 0;
                p[axis]=plane;
                const int right=plane<n ? material(p) : 0;
                // Hide interfaces and merge exposed faces only within one finish.
                faces[y*n+x]=(left && right) ? 0 : left-right;
            }
            for (unsigned y=0;y<n;++y) for (unsigned x=0;x<n;++x) {
                const int sign=faces[y*n+x];
                if (!sign) continue;
                unsigned hi=x+1,end=y;
                while (hi<n && faces[y*n+hi]==sign) ++hi;
                while (end<n) {
                    unsigned k=x;
                    while (k<hi && faces[end*n+k]==sign) ++k;
                    if (k<hi) break;
                    std::fill(faces.begin()+end*n+x,faces.begin()+end*n+hi,0);
                    ++end;
                }
                if (mesh.vertices.size()>=1000000) throw std::runtime_error("Too many faces. Reduce shadow resolution.");
                const unsigned i=static_cast<unsigned>(mesh.vertices.size());
                auto add=[&](unsigned a,unsigned b,float s,float t) {
                    p[u]=a; p[v]=b;
                    const float half=float(n/2);
                    const Float3 pos{(p[0]-half)*pitch,p[1]*pitch,(p[2]-half)*pitch};
                    std::array<float,3> normal{};
                    normal[axis]=sign>0 ? 1.F : -1.F;
                    mesh.vertices.push_back({pos,{normal[0],normal[1],normal[2]},{s,t}});
                };
                add(x,y,0,0); add(hi,y,1,0); add(hi,end,1,1); add(x,end,0,1);
                if (sign>0) quad(mesh,i,i+1,i+2,i+3);
                else quad(mesh,i,i+3,i+2,i+1);
                const auto slot=static_cast<unsigned>(std::abs(sign)-1);
                mesh.triangles.back().materialIndex=slot;
                mesh.triangles[mesh.triangles.size()-2].materialIndex=slot;
            }
        }
    }
    return mesh;
}

void shadow(Grid front,Grid side,const InverseMaskSettings& s,InverseMaskResult& result,
            std::ostream& html,const Progress& progress) {
    const unsigned n=s.size;
    Bytes solid(n*n*n);
    Grid a(n*n),b(n*n);
    CookedVoxelAsset vox;
    vox.voxelSizeMeters=float(s.widthCm/(100*n));
    auto& air=vox.materials.emplace_back();
    air.name="Air"; air.baseColor={0,0,0,0}; air.structural=false; air.densityKilogramsPerCubicMeter=0;
    auto& metal=vox.materials.emplace_back();
    metal.name="Shadow bronze"; metal.baseColor={.24F,.12F,.06F,1};
    metal.metallic=.8F; metal.roughness=.35F; metal.densityKilogramsPerCubicMeter=8500;
    for (auto* g:{&front,&side}) for (auto& pixel:*g) pixel=pixel>=.5;
    std::ostringstream blocks;
    for (unsigned row=0;row<n;++row) {
        tick(progress,.1F+.3F*row/n);
        const auto xs=runs(front,row,n),zs=runs(side,row,n);
        const auto y=n-1-row;
        for (auto [l,r]:xs) for (auto [nearZ,farZ]:zs) {
            blocks<<row<<','<<l<<','<<r<<','<<nearZ<<','<<farZ<<',';
            for (auto z=nearZ;z<farZ;++z) for (auto x=l;x<r;++x) {
                solid[(y*n+z)*n+x]=1;
                vox.object.set_voxel({int(x)-int(n/2),int(y),int(z)-int(n/2)},1);
                a[row*n+x]=b[row*n+z]=1;
            }
        }
    }
    if (!vox.object.occupied_voxel_count()) throw std::runtime_error("No shared bright rows. Align the silhouettes vertically.");
    for (unsigned i=0;i<n*n;++i) {
        result.frontMiss+=a[i]!=front[i];
        result.sideMiss+=b[i]!=side[i];
    }
    result.summary="Missing pixels on front / side: "+std::to_string(result.frontMiss)+" / "+std::to_string(result.sideMiss);
    result.mesh="sculpture.dmesh";
    auto mesh=shell(solid,n,vox.voxelSizeMeters,progress);
    const auto& folder=result.folder;
    png(folder/"target.png",n,front);
    png(folder/"side.png",n,side);
    png(folder/"preview.png",n,a);
    png(folder/"side-print.png",n,b);
    std::string error;
    if (!write_dvox(folder/"sculpture.dvox",vox,{},&error)) throw std::runtime_error(error);
    tick(progress,.92F);
    html<<"<p>"<<result.summary<<" · width "<<s.widthCm<<" cm</p>"<<R"VIEW(
<label>First azimuth <input type="range" id="angle" min="0" max="360" value="0"></label>
<label>Second azimuth <input type="range" id="other" min="0" max="360" value="90"></label>
<label>Second light share <input type="range" id="mix" min="0" max="100" value="0"></label>
<button id="front">Front</button> <button id="side">Side</button>
<p>Two parallel-light projections are blended in the same centred frame. Each uses a receiver perpendicular to its light. White shows blocked light. At diagonal angles the preview crops to the design square.</p>
<p><a href="sculpture.dmesh">Mesh</a> · <a href="sculpture.dvox">Voxels</a> · <a href="preview.png">Front print</a> · <a href="side-print.png">Side print</a></p>
<script>const blocks=[)VIEW"<<blocks.str()<<R"VIEW(];
function project(angle){
 const r=angle*Math.PI/180,c=Math.cos(r),s=Math.sin(r),h=Math.floor(n/2);
 const a=new Uint8Array(n*n);
 for(let i=0;i<blocks.length;i+=5){
  const y=blocks[i], x0=(blocks[i+1]-h)*c,x1=(blocks[i+2]-h)*c;
  const z0=(blocks[i+3]-h)*s,z1=(blocks[i+4]-h)*s;
  const l=Math.max(0,Math.ceil(h+Math.min(x0,x1)+Math.min(z0,z1)-.5));
  const end=Math.min(n,Math.ceil(h+Math.max(x0,x1)+Math.max(z0,z1)-.5));
  if(end>l)a.fill(1,y*n+l,y*n+end);
 }
 return a;
}
function draw(){
 const alpha=+$('angle').value,beta=+$('other').value,w=+$('mix').value/100;
 const a=project(alpha),b=project(beta),f=ctx.createImageData(n,n);
 for(let i=0;i<n*n;i++){
  const v=255*((1-w)*a[i]+w*b[i]);
  f.data.set([v,v,v,255],i*4);
 }
 ctx.putImageData(f,0,0);
 $('target').src=(w>=.5?beta:alpha)===90?'side.png':'target.png';
 $('read').textContent=alpha+'° / '+beta+'° · Second light '+Math.round(w*100)+'%';
}
$('front').onclick=()=>{$('angle').value=0;$('mix').value=0;draw()};
$('side').onclick=()=>{$('other').value=90;$('mix').value=100;draw()};
</script>)VIEW";
    viewer(html,mesh,s.widthCm*.01,false);
    meshFile(folder/result.mesh,std::move(mesh),false);
}
} // namespace optics

using namespace optics;
bool bake_inverse_optics(const fs::path& image,const fs::path& parent,
        const InverseMaskSettings& s, InverseMaskResult& out,std::string& error,
        const Progress& progress) {
    InverseMaskResult result;
    error.clear();
    try {
        const bool sculpt=s.mode==InverseMode::Shadow;
        const bool lamp=s.mode==InverseMode::Lantern, relief=s.mode==InverseMode::Engraving;
        if (lamp || relief) {
            if (!valid_optical_design(s)) throw std::runtime_error("Invalid design settings");
        } else if (!(s.widthCm>=1 && s.widthCm<=500 && s.size>=32 && s.size<=(sculpt?96U:256U)) ||
            (!sculpt && !(s.thinMm>=.1 && s.thickMm>s.thinMm && s.thickMm<=20 &&
                           s.absorption>=.05 && s.absorption<=10)))
            throw std::runtime_error("Invalid optical settings");
        tick(progress,0);
        auto front=sample(image,s.size);
        Grid side;
        if (sculpt) {
            if (s.sideImage.find_first_of("/\\:")!=std::string::npos || s.sideImage=="." || s.sideImage=="..")
                throw std::runtime_error("Choose a second picture from the same directory");
            side=s.sideImage.empty()?front:sample(image.parent_path()/s.sideImage,s.size);
        }
        tick(progress,.1F);
        fs::create_directories(parent);
        const std::string name=lamp?"Lantern":relief?"Engraving":sculpt?"Shadow":"Lithophane";
        for (int i=1;i<=9999;++i) {
            auto dir=parent/image.stem();
            dir+=" "+name;
            if (i>1) dir+=" "+std::to_string(i);
            if (fs::create_directory(dir)) {result.folder=dir; break;}
        }
        if (result.folder.empty()) throw std::runtime_error("No free output folder");
        std::ofstream html(result.folder/"review.html");
        html.exceptions(std::ios::failbit|std::ios::badbit);
        html.imbue(std::locale::classic());
        html<<R"VIEW(<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Inverse Designer · DVE</title>
<style>body{max-width:920px;margin:3vh auto;padding:0 4%;background:#10161d;color:#edf4ef;font:16px/1.5 system-ui}
a,small,output{color:#8be7d4}h1{font-size:clamp(34px,5vw,60px);margin:12px 0}
section{display:grid;grid-template-columns:1fr 1fr;gap:20px}section:first-of-type{max-width: min(100%, 85vh)}figure{margin:0}
canvas,img{width:100%;border-radius:8px;image-rendering:pixelated}p{color:#c4d2dd}
label{display:grid;grid-template-columns:40% 60%;margin:14px 0}input{accent-color:#f8d390}
button{background:#aaf2e4;color:#132b32;padding:8px 24px;border:0;border-radius:8px;cursor:pointer}
</style><small>DVE &nbsp; / &nbsp; INVERSE DESIGNER</small><h1>)VIEW"<<name<<R"VIEW( review</h1>
<section><figure>Target<img id="target" src="target.png" alt="Target"></figure>
<figure>Optical preview<canvas id="preview"></canvas></figure></section><output id="read"></output>
<script>const $=id=>document.getElementById(id),n=)VIEW"<<s.size<<R"VIEW(;
const previewCanvas=$('preview');previewCanvas.width=previewCanvas.height=n;
const ctx=previewCanvas.getContext('2d');</script>)VIEW";
        if (lamp) lantern(front,s,result,html,progress);
        else if (relief) engrave(front,s,result,html,progress);
        else if (sculpt) shadow(std::move(front),std::move(side),s,result,html,progress);
        else litho(front,s,result,html,progress);
        html<<"<script>document.querySelectorAll('body > label input').forEach(el=>el.oninput=draw);draw()</script></html>";
        html.close();
        std::ofstream settings(result.folder/"settings.txt");
        settings.exceptions(std::ios::badbit|std::ios::failbit);
        settings.imbue(std::locale::classic());
        settings<<(lamp?"lantern ":relief?"engrave ":sculpt?"shadow ":"litho ")<<s.size<<" "<<s.widthCm;
        if (lamp) settings<<" "<<s.distanceCm<<" "<<s.separationMm;
        else if (relief) settings<<" "<<s.depthMm<<" "<<s.azimuth<<" "<<s.elevation;
        else if (!sculpt) settings<<" "<<s.thinMm<<" "<<s.thickMm<<" "<<s.absorption;
        else if (!s.sideImage.empty()) settings<<" "<<s.sideImage;
        settings<<"\n"<<result.summary<<"\n";
        settings.close();
        tick(progress,1);
        out=std::move(result);
        return true;
    } catch (const std::exception& e) {
        error=e.what();
        if (!result.folder.empty()) {
            std::error_code ec;
            for (auto file:{"lantern.dmesh","lantern.stl","openings.png","engraving.stl","engraving.dmesh",
                            "height.png","settings.txt","review.html","target.png","preview.png","side.png",
                            "side-print.png","sculpture.dvox","sculpture.dmesh","lithophane.stl","lithophane.dmesh"})
                fs::remove(result.folder/file,ec);
            fs::remove(result.folder,ec);
        }
        return false;
    }
}
} // namespace dve
