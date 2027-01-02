#pragma once
#include "cycles_api.hpp"
#include "dve/asset_cooker.hpp"
#include <algorithm>
#include <cmath>

namespace dve::player {
inline dve_cycles::Material cycles_material(const VoxelMaterialDefinition& p) {
    const auto c=p.baseColor;
    dve_cycles::Material a{};
    a.color={c.x,c.y,c.z};
    a.emission={p.emissive.x,p.emissive.y,p.emissive.z};
    a.metallic=p.metallic;
    a.roughness=p.roughness;
    a.alpha=c.w;
    a.normalScale=1;
    a.cutoff=p.blendMode==MaterialBlendMode::Masked ? .5f :
             p.blendMode==MaterialBlendMode::Translucent ? -1.f : -2.f;
    a.specular=p.specular;
    a.ior=p.indexOfRefraction;
    a.transmission=p.transmission;
    if (a.transmission>0) {
        a.anisotropy=p.transmissionAnisotropy;
        a.rotationDegrees=p.transmissionRotationDegrees;
        if (p.attenuationDistanceMeters>0) {
            const auto absorb=[&](float v) {
                return -std::log(std::clamp(v,1.e-8f,1.f))/p.attenuationDistanceMeters;
            };
            a.sigmaA={absorb(p.attenuationColor.x),absorb(p.attenuationColor.y),absorb(p.attenuationColor.z)};
        }
    }
    if (p.shadingModel==MaterialShadingModel::ClearCoat) {
        a.coat=p.clearCoat;
        a.coatRoughness=p.clearCoatRoughness;
    }
    if (p.shadingModel==MaterialShadingModel::Subsurface) {
        a.scatterMetres=p.subsurfaceScatterDistanceMeters;
        a.scatterColor={p.subsurfaceColor.x,p.subsurfaceColor.y,p.subsurfaceColor.z};
    }
    a.sheen={p.sheenColor.x,p.sheenColor.y,p.sheenColor.z};
    a.sheenRoughness=p.sheenRoughness;
    a.film=p.iridescence;
    a.filmIor=p.iridescenceIor;
    a.filmNm=p.iridescenceThicknessNm;
    return a;
}
} // namespace dve::player
