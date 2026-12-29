#include "dve/scratch_finish.hpp"
#include "dve/voxel_textures.hpp"
#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>

namespace dve {
namespace {
struct Wear {
    float dx{}, dy{}, roughness{};
};

struct Stroke {
    float x, y, angle, length, curve, width, slope, wear;
};

// A tapered, curved cut with two opposing slopes. Integrate across a pixel
// footprint so a hairline cut does not become a row of isolated bright dots.
void engrave(std::vector<Wear>& surface, int side, const Stroke& stroke) {
    const float c=std::cos(stroke.angle), s=std::sin(stroke.angle);
    const float half=stroke.length*0.5F;
    const float sigma=std::sqrt(stroke.width*stroke.width+0.25F);
    const float extent=std::abs(stroke.curve)*half*half+3*sigma;
    const float rx=std::abs(c)*half+std::abs(s)*extent;
    const float ry=std::abs(s)*half+std::abs(c)*extent;
    const int left=int(std::floor(stroke.x-rx)), right=int(std::ceil(stroke.x+rx));
    const int top=int(std::floor(stroke.y-ry)), bottom=int(std::ceil(stroke.y+ry));
    for (int y=top; y<=bottom; ++y) {
        for (int x=left; x<=right; ++x) {
            const float px=x+0.5F-stroke.x, py=y+0.5F-stroke.y;
            const float along=px*c+py*s;
            if (std::abs(along)>=half) continue;
            const float bend=2*stroke.curve*along;
            const float cross=py*c-px*s-stroke.curve*along*along;
            const float r=cross/sigma;
            if (std::abs(r)>3) continue;
            const float taper=std::min(1.0F,5*(1-std::abs(along)/half));
            const float profile=std::exp(-0.5F*r*r)*taper;
            const float slope=stroke.slope*profile*r*stroke.width/sigma;
            auto& pixel=surface[std::size_t((y+side)%side)*side+(x+side)%side];
            pixel.dx-=slope*(s+c*bend);
            pixel.dy+=slope*(c-s*bend);
            pixel.roughness+=stroke.wear*profile;
        }
    }
}

std::uint8_t unorm(float value) {
    return static_cast<std::uint8_t>(std::lround(std::clamp(value,0.0F,1.0F)*255));
}
} // namespace

VoxelMaterialDefinition make_scratch_finish(VoxelMaterialDefinition base, unsigned style,
                                            std::uint64_t seed, unsigned side) {
    if (style>=scratch_styles.size() || (side!=512 && side!=1024 && side!=2048))
        throw std::invalid_argument("Invalid scratch style or resolution");
    const float scale=side/1024.0F;
    std::vector<Wear> surface(std::size_t(side)*side);
    std::mt19937_64 random(seed);
    const auto unit=[&](){return float(random()>>40)*0x1p-24F;};
    constexpr float tau=6.28318530718F;
    // Shared tool motion in each group gives the fine cuts a common direction.
    // Independently placed, longer cuts break up the polishing pattern.
    const unsigned groups=style==3 ? 340 : 220;
    for (unsigned group=0; group<groups; ++group) {
        const float x=unit()*side, y=unit()*side;
        const float angle=style==1 ? (unit()-.5F)*.20F : unit()*tau;
        const float curvature=style==0 ? (unit()-.5F)*.012F : (unit()-.5F)*.001F;
        const unsigned strokes=style==3 ? 30 : 12;
        for (unsigned i=0; i<strokes; ++i) {
            const float dx=(unit()-.5F)*135, dy=(unit()-.5F)*115;
            const float tilt=angle+(unit()-.5F)*(style==1?.06F:.52F);
            const float length=style==1 ? 90+unit()*150 : 12+unit()*75;
            engrave(surface,int(side),{x+dx*scale,y+dy*scale,tilt,length*scale,
                curvature/scale,(.16F+unit()*.39F)*scale,.05F+unit()*.14F,.03F+unit()*.13F});
        }
    }
    // Fine, scattered abrasion fills the spaces between tool marks.
    for (unsigned i=0; i<8000; ++i) {
        const float angle=style==1 ? (unit()-.5F)*.32F : unit()*tau;
        engrave(surface,int(side),{unit()*side,unit()*side,angle,(6+unit()*38)*scale,
            (unit()-.5F)*.009F/scale,(.12F+unit()*.21F)*scale,.035F+unit()*.10F,.025F+unit()*.06F});
    }
    const unsigned deep=style==2 ? 220 : 58;
    for (unsigned i=0;i<deep;++i) {
        const float angle=style==1 ? (unit()-.5F)*.3F : unit()*tau;
        engrave(surface,int(side),{unit()*side,unit()*side,angle,(45+unit()*175)*scale,
            (unit()-.5F)*.0015F/scale,(.35F+unit()*.66F)*scale,.14F+unit()*.32F,.12F+unit()*.24F});
    }
    std::vector<std::uint8_t> normals(surface.size()*4), orm(normals.size());
    const float gloss=std::clamp(base.roughness,.04F,.85F);
    for (std::size_t i=0; i<surface.size(); ++i) {
        const auto& pixel=surface[i];
        const float nz=1/std::sqrt(1+pixel.dx*pixel.dx+pixel.dy*pixel.dy);
        normals[4*i]=unorm(.5F-.5F*pixel.dx*nz);
        normals[4*i+1]=unorm(.5F-.5F*pixel.dy*nz);
        normals[4*i+2]=unorm(.5F+.5F*nz);
        normals[4*i+3]=255;
        orm[4*i]=orm[4*i+2]=orm[4*i+3]=255;
        orm[4*i+1]=unorm(gloss+pixel.roughness);
    }
    base.name=scratch_styles[style];
    base.preset={};
    base.roughness=1;
    base.normalMapTileMeters=base.textureTileMeters;
    base.normalMapSharpness=base.textureSharpness;
    if (!base.baseColorMap)
        base.baseColorMap=make_voxel_image("Neutral tint",1,1,{255,255,255,255},VoxelImageRole::Color);
    base.normalMap=make_voxel_image(base.name+" normal",side,side,std::move(normals),VoxelImageRole::Normal);
    base.ormMap=make_voxel_image(base.name+" roughness",side,side,std::move(orm),VoxelImageRole::Data);
    if (!base.normalMap || !base.ormMap) throw std::runtime_error("Could not bake scratch maps");
    return base;
}
} // namespace dve
