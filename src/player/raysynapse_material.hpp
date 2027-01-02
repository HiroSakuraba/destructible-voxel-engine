#pragma once

#include "dve/polygon_asset.hpp"
#include <engine/render/scene.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <utility>
#include <vector>

namespace dve::player::rs_material {
namespace rs = engine::render;

inline const PolygonMaterialBinding& binding(const CookedPolygonAsset& mesh, std::size_t i) {
    static const PolygonMaterialBinding empty;
    return i < mesh.materialBindings.size() ? mesh.materialBindings[i] : empty;
}

// Stock RaySynapse has one UV attribute. Prefer the base map, then the
// silhouette and normal maps, if channels disagree within a single material.
struct Mapping {
    bool second{};
    TextureTransform2D transform{};
    Float2 apply(const PolygonVertex& v) const {
        return transform_texture_coordinates(second ? v.texcoord1 : v.texcoord,transform);
    }
    bool operator==(const Mapping& b) const {
        return second==b.second && transform.scale.x==b.transform.scale.x &&
            transform.scale.y==b.transform.scale.y && transform.offset.x==b.transform.offset.x &&
            transform.offset.y==b.transform.offset.y && transform.rotationRadians==b.transform.rotationRadians;
    }
};

inline Mapping mapping(const PolygonMaterialBinding& b) {
    bool second=b.mapping.mappingMode==MaterialMappingMode::UV1;
    for (const auto* channel : {&b.baseColor,&b.opacity,&b.normal,&b.metallicRoughness,&b.emissive,&b.occlusion}) {
        if (channel->texture) {
            second=second || channel->texcoord==1;
            break;
        }
    }
    return {second,b.mapping.baseTransform};
}

// Keep the ordinary index layout intact. Split shared vertices at material
// seams only when two draws require different UVs. Retain the source index
// for subsequent pose updates.
struct Layout {
    struct Source { std::uint32_t vertex, material; };
    Mapping common{};
    // Per-material mappings frozen at append time. The initial build may
    // run on a texture-bound copy of the mesh while pose updates run on
    // the original; recomputing the mapping then could flip UV0/UV1.
    std::vector<Mapping> mappings;
    std::vector<Source> sources;
    std::size_t count(const CookedPolygonAsset& mesh) const {
        return sources.empty() ? mesh.vertices.size() : sources.size();
    }
    Source source(std::size_t index) const {
        return sources.empty() ? Source{static_cast<std::uint32_t>(index),0U} : sources[index];
    }
    Float2 uv(const CookedPolygonAsset& mesh, Source ref) const {
        const Mapping& chosen = sources.empty() || ref.material >= mappings.size()
            ? common : mappings[ref.material];
        return chosen.apply(mesh.vertices.at(ref.vertex));
    }
    void append(const CookedPolygonAsset& mesh, std::vector<std::uint32_t>& indices, std::uint32_t base) {
        sources.clear();
        mappings.clear();
        common={};
        for (const auto& part : mesh.submeshes)
            if (part.materialIndex >= mappings.size()) mappings.resize(part.materialIndex+1U);
        for (std::size_t i=0;i<mappings.size();++i) mappings[i]=mapping(binding(mesh,i));
        if (!mesh.submeshes.empty()) common=mappings[mesh.submeshes.front().materialIndex];
        const bool uniform=std::all_of(mesh.submeshes.begin(),mesh.submeshes.end(),[&](const auto& part) {
            return common==mapping(binding(mesh,part.materialIndex));
        });
        if (uniform) {
            for (auto idx : mesh.indices) {
                (void)mesh.vertices.at(idx); // a bad index is an error, not a later OOB read
                indices.push_back(base+idx);
            }
            return;
        }
        std::map<std::pair<std::uint32_t,std::uint32_t>,std::uint32_t> remap;
        const auto start=indices.size();
        indices.resize(start+mesh.indices.size(),base);
        for (const auto& part : mesh.submeshes) {
            for (std::size_t j=0;j<part.indexCount;++j) {
                const auto at=part.firstIndex+j;
                auto id=mesh.indices.at(at);
                (void)mesh.vertices.at(id);
                auto [it,added]=remap.try_emplace(std::pair{id,part.materialIndex},
                    base+static_cast<std::uint32_t>(sources.size()));
                if (added) sources.push_back({id,part.materialIndex});
                indices[start+at]=it->second;
            }
        }
    }
};

inline const PolygonImage* image(const CookedPolygonAsset& mesh, const PolygonTextureBinding& binding) {
    if (!binding.texture) return nullptr;
    return &mesh.images.at(mesh.textures.at(*binding.texture).imageIndex);
}

inline int texture(rs::Scene& scene, const PolygonImage& image, rs::Format format) {
    const auto index = static_cast<int>(scene.textures.size());
    scene.textures.push_back({image.name, image.width, image.height, 1, format, image.rgba8});
    return index;
}


// Sample pixel centres when packing maps of different sizes. Select the
// largest source by texel count to bound memory for mismatched aspect ratios.
inline const PolygonImage* largest(std::initializer_list<const PolygonImage*> maps) {
    const PolygonImage* result=nullptr;
    for (auto* map : maps)
        if (map && (!result || map->rgba8.size()>result->rgba8.size())) result=map;
    return result;
}
inline const std::uint8_t* texel(const PolygonImage& image, const PolygonImage& dst, std::size_t i) {
    const auto x=((2*(i%dst.width)+1)*image.width)/(2*dst.width);
    const auto y=((2*(i/dst.width)+1)*image.height)/(2*dst.height);
    return image.rgba8.data()+4*(y*image.width+x);
}

inline int albedo(rs::Scene& scene, const CookedPolygonAsset& mesh, const PolygonMaterialBinding& b) {
    const auto* color=image(mesh,b.baseColor);
    const auto* opacity=image(mesh,b.opacity);
    const auto format=b.baseColor.colorSpace==PolygonTextureColorSpace::Srgb ? rs::Format::srgb8 : rs::Format::rgba8;
    if (!opacity) return color ? texture(scene,*color,format) : -1;
    PolygonImage dst=*largest({color,opacity});
    constexpr std::uint8_t white[]={255,255,255,255};
    for (std::size_t i=0;i<dst.rgba8.size()/4;++i) {
        const auto* c=color ? texel(*color,dst,i) : white;
        const auto alpha=texel(*opacity,dst,i)[0];
        std::copy_n(c,3,dst.rgba8.data()+4*i);
        dst.rgba8[4*i+3]=static_cast<std::uint8_t>((c[3]*alpha+127)/255);
    }
    return texture(scene,dst,format);
}

inline int orm(rs::Scene& scene, const CookedPolygonAsset& mesh, const PolygonMaterialBinding& b,
               glm::vec3& emission) {
    const auto* mr=image(mesh,b.metallicRoughness);
    const auto* ao=image(mesh,b.occlusion);
    const auto* glow=image(mesh,b.emissive);
    if (!ao && b.ormOcclusionStrength>0) ao=mr;
    const auto* source=largest({mr,ao,glow});
    if (!source) return -1;
    PolygonImage map=*source;
    // Both raster and secondary DXR hits multiply emission by ORM alpha.
    // A constant-hue map factors into an RGB peak and a linear scalar mask.
    std::array<float,256> linear{};
    glm::vec3 peak(0);
    if (glow) {
        for (unsigned i=0;i<linear.size();++i) {
            const float x=float(i)/255;
            linear[i]=b.emissive.colorSpace==PolygonTextureColorSpace::Linear ? x :
                x<=.04045F ? x/12.92F : std::pow((x+.055F)/1.055F,2.4F);
        }
        for (std::size_t i=0;i<glow->rgba8.size();i+=4)
            for (int k=0;k<3;++k) peak[k]=std::max(peak[k],linear[glow->rgba8[i+k]]);
        emission*=peak;
    }
    for (std::size_t i=0;i<map.rgba8.size()/4;++i) {
        const auto* m=mr ? texel(*mr,map,i) : nullptr;
        const float red=ao ? float(texel(*ao,map,i)[0]) : 255.F;
        auto* out=map.rgba8.data()+4*i;
        out[0]=static_cast<std::uint8_t>(std::lround(255+(red-255)*std::clamp(b.ormOcclusionStrength,0.0F,1.0F)));
        out[1]=m ? m[1] : 255;
        out[2]=m ? m[2] : 255;
        out[3]=255;
        if (glow) {
            const auto* e=texel(*glow,map,i);
            float mask=0;
            for (int k=0;k<3;++k) if (emission[k]>0) mask=std::max(mask,linear[e[k]]/peak[k]);
            out[3]=static_cast<std::uint8_t>(std::lround(255*std::clamp(mask,0.0F,1.0F)));
        }
    }
    return texture(scene,map,rs::Format::rgba8);
}

inline rs::Material material(rs::Scene& scene, const CookedPolygonAsset& mesh, std::size_t index) {
    const auto& m = mesh.materials[index];
    const auto& b = binding(mesh,index);
    rs::Material result;
    result.name = m.name;
    result.base = glm::clamp(glm::vec4(m.baseColor.x,m.baseColor.y,m.baseColor.z,m.baseColor.w), 0.0F, 1.0F);
    result.emissive = glm::clamp(glm::vec3(m.emissive.x,m.emissive.y,m.emissive.z), 0.0F, 65504.0F);
    result.roughness = m.roughness;
    result.metallic = m.metallic;
    result.normalScale = b.normalScale;
    result.cutoff = m.blendMode == MaterialBlendMode::Masked ? b.alphaCutoff : 0;
    result.blend = m.blendMode == MaterialBlendMode::Translucent || m.transmission > 0;
    result.doubleSided = b.doubleSided;
    result.unlit=m.shadingModel==MaterialShadingModel::Unlit || m.shadingModel==MaterialShadingModel::Emissive;
    if (m.shadingModel==MaterialShadingModel::Unlit) result.emissive=glm::vec3(0);
    if (m.shadingModel==MaterialShadingModel::ClearCoat) result.coat=m.clearCoat;
    result.albedo=albedo(scene,mesh,b);
    if (const auto* normal = image(mesh, b.normal)) result.normal = texture(scene, *normal, rs::Format::rgba8);
    result.orm = orm(scene, mesh, b, result.emissive);
    return result;
}

} // namespace dve::player::rs_material
