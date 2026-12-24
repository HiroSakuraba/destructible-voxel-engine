#pragma once

#include "geology_math.hpp"
#include "mineral_micro_optics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dve::geo {

// ============================================================================
// Mineral Crystal Structure, Morphology & Cleavage Descriptors
// ============================================================================
enum class CrystalSystem : std::uint8_t {
    Amorphous = 0, // volcanic glass (obsidian), opal, limonite
    Isometric,     // cubic (pyrite, galena, fluorite, halite, garnet, magnetite)
    Tetragonal,    // chalcopyrite, zircon, rutile
    Hexagonal,     // beryl, apatite, graphite, columnar cooling joints
    Trigonal,      // quartz, calcite, dolomite, tourmaline, hematite, cinnabar
    Orthorhombic,  // olivine, barite, aragonite, sulfur, topaz
    Monoclinic,    // orthoclase, muscovite, biotite, gypsum, malachite, azurite, hornblende, epidote
    Triclinic,     // plagioclase (albite, labradorite), microcline, kyanite, rhodonite
};

enum class CrystalHabit : std::uint8_t {
    Massive = 0,
    Foliated,      // schist, phyllite, graphite
    Lamellar,      // fissile shale, slate, sheet micas
    Prismatic,     // quartz, hornblende, kyanite, tourmaline
    Columnar,      // columnar basalt, cooling prisms
    Cubic,         // pyrite, galena, halite
    Rhombohedral,  // calcite, dolomite, siderite
    Octahedral,    // fluorite, magnetite
    Fibrous,       // selenite, tiger's eye, serpentine
    Acicular,      // actinolite, radiating epidote
    Botryoidal,    // malachite, hematite kidney ore, chalcedony
    Drusy,         // vein quartz, amethyst vugs
    Banded,        // gneiss, travertine, BIF, flow-banded rhyolite
    Porphyritic,   // andesite/granite phenocrysts
    Vesicular,     // scoria, vesicular basalt
    Conchoidal,    // obsidian, chert, jasper, quartz fracture
    Granular,      // sandstone, granite, gabbro, quartzite, marble
    Oolitic,       // oolitic limestone
};

enum class CleavageType : std::uint8_t {
    NoneConchoidal = 0, // quartz, obsidian, garnet, chert
    Basal1Plane,        // {001} perfect: muscovite, biotite, lepidolite, graphite, chlorite
    Prismatic2Plane90,  // ~90 deg: feldspars, pyroxenes
    Prismatic2Plane56,  // 56/124 deg: amphiboles (hornblende, glaucophane, actinolite)
    Cubic3Plane90,      // {100} 3x90 deg: galena, halite
    Rhombohedral3Plane, // {10-11} 74.9 deg: calcite, dolomite, rhodochrosite
    Octahedral4Plane,   // {111} 4 planes: fluorite
    Dodecahedral6Plane, // {110} 6 planes: sphalerite
    FissileBedding,     // sedimentary/low-grade metamorphic parting: shale, slate, phyllite
};

enum class LusterKind : std::uint8_t {
    Earthy = 0,
    Waxy,
    Vitreous,
    Pearly,
    Silky,
    Resinous,
    Adamantine,
    Submetallic,
    Metallic,
};

enum class OpticalPhenomenon : std::uint8_t {
    None = 0,
    MicaGlints,        // Deliot-Belcour micro-platelet specular sparkles
    Labradorescence,   // Belcour-Barla Airy thin-film exsolution schiller
    IridescentTarnish, // bornite/chalcopyrite oxide thin-film tarnish
    Chatoyancy,        // fibrous silky cat's-eye anisotropic sheen (tiger's eye, selenite)
    Adularescence,     // moonstone bluish-white lamellar sheen
    Aventurescence,    // fuchsite/hematite spangle inclusions in quartz
    DoubleRefraction,  // high-birefringence calcite clarity
    SubsurfaceGlow,    // shallow SSS in quartz, marble, alabaster, jade
};

enum class RockCategory : std::uint8_t {
    Sedimentary = 0,
    Igneous,
    Metamorphic,
    RockFormingSilicate,
    AccessoryAndCarbonate,
    OreAndNative,
};

struct MineralMorphology {
    CrystalSystem     crystal_system{CrystalSystem::Trigonal};
    CrystalHabit      habit{CrystalHabit::Granular};
    CleavageType      cleavage{CleavageType::NoneConchoidal};
    LusterKind        luster{LusterKind::Vitreous};
    OpticalPhenomenon optics{OpticalPhenomenon::None};
    float             mohs_hardness{6.0f};      // 1.0 (talc) .. 10.0 (diamond)
    float             density_g_cm3{2.65f};     // specific gravity
    float             refractive_index{1.55f};  // dielectric n (ignored when metallic)
    float             grain_size_mm{2.0f};      // characteristic crystal/grain scale
    float             cleavage_anisotropy{0.2f};// [0, 1] strength of directional fracture bias
};

// ============================================================================
// Elemental Chemistry -> Physically Grounded Linear RGB & Fresnel F0
// Based on ligand-field 3d transitions, intervalence charge transfer (IVCT),
// color centers, and sulfide/native-metal band-gap reflectance.
// ============================================================================
struct ElementalComposition {
    // Host matrix whiteness / scattering baseline [0, 1] (SiO2, CaCO3, Al2O3, CaSO4)
    float host_albedo{0.78f};

    // First-row transition-metal chromophores & charge-transfer terms [0, 1]
    float fe2_oct{0.0f};        // Fe2+ octahedral crystal field -> olive / dark green (olivine, chlorite, epidote)
    float fe3_oxide{0.0f};      // Fe3+ O2-->Fe3+ LMCT -> brick red / ochre / rust (hematite, limonite, red beds)
    float fe3_yellow_shift{0.0f}; // 0 = hematite red (Fe2O3), 1 = goethite/limonite yellow-ochre (FeO(OH))
    float fe2_fe3_ivct{0.0f};   // Fe2+ <-> Fe3+ IVCT -> blue-black / slate / biotite / basalt darkening
    float fe2_ti4_ivct{0.0f};   // Fe2+ <-> Ti4+ IVCT -> sapphire blue / blue-grey (kyanite, glaucophane, anorthosite)
    float cu2_ion{0.0f};        // Cu2+ d-d transitions -> malachite green / azurite blue
    float cu2_blue_shift{0.0f}; // 0 = malachite green, 1 = azurite / chrysocolla deep blue
    float cr3_ion{0.0f};        // Cr3+ octahedral -> emerald / fuchsite / serpentine green
    float mn2_ion{0.0f};        // Mn2+ -> rose pink / pale salmon (rhodochrosite, orthoclase, rose quartz)
    float mn3_violet{0.0f};     // Mn3+ / Fe4+ -> violet / purple (amethyst, lepidolite, fluorite)
    float s_ultramarine{0.0f};  // S3- polysulfide radical -> deep lapis blue (lazurite)
    float organic_carbon{0.0f}; // C / kerogen / graphite broad-spectrum absorption -> dark grey to black

    // Semiconducting sulfide / native-metal band-gap parameters
    float metallic{0.0f};       // 0.0 for silicates/carbonates/halides; 0.75..1.0 for sulfides/oxides/metals
    float band_gap_ev{5.0f};    // >3.2 eV transparent dielectric; ~2.0 eV cinnabar red; <1.0 eV metallic
    Vec3  conductor_f0{0.04f, 0.04f, 0.04f}; // measured linear reflectance for metals/sulfides when metallic > 0.5
};

struct SynthesizedMineralOptics {
    Vec3  linear_albedo{0.4f, 0.4f, 0.4f};
    float dielectric_f0{0.045f};
    float roughness{0.50f};
    float metallic{0.0f};
};

// Dielectric normal-incidence Fresnel reflectance from refractive index n
[[nodiscard]] constexpr float dielectric_f0_from_ior(float n) noexcept {
    const float r = (n - 1.0f) / (n + 1.0f);
    return r * r;
}

// Compute linear RGB color from elemental chromophore absorption (Beer-Lambert transmittance
// in RGB bands + band-gap / conductor reflectance) and morphology luster -> roughness.
[[nodiscard]] inline SynthesizedMineralOptics synthesize_mineral_optics(
    const ElementalComposition& chem,
    const MineralMorphology& morph) noexcept {
    SynthesizedMineralOptics out{};
    out.metallic = clamp01(chem.metallic);
    out.dielectric_f0 = dielectric_f0_from_ior(std::clamp(morph.refractive_index, 1.30f, 3.00f));

    if (out.metallic > 0.5f) {
        // Metallic / submetallic conductors and narrow-gap sulfides (pyrite, galena, gold, copper, specularite)
        out.linear_albedo = {
            clamp01(chem.conductor_f0.x),
            clamp01(chem.conductor_f0.y),
            clamp01(chem.conductor_f0.z)
        };
    } else if (chem.band_gap_ev < 2.6f) {
        // Direct semiconductor band-gap absorption (e.g. cinnabar HgS ~2.0 eV -> vivid vermilion red)
        const float cut = clamp01((chem.band_gap_ev - 1.7f) / 0.9f);
        out.linear_albedo = {
            clamp01(0.62f + 0.16f * (1.0f - cut)),
            clamp01(0.05f + 0.45f * cut),
            clamp01(0.03f + 0.06f * cut)
        };
    } else {
        // Dielectric Beer-Lambert optical absorption per R(630nm), G(532nm), B(465nm) band
        // Each chromophore adds optical depth sigma_rgb * concentration
        Vec3 tau{0.0f, 0.0f, 0.0f};

        // Fe2+ octahedral: absorbs red & blue modestly, transmits olive green
        tau = tau + Vec3{1.45f, 0.72f, 2.05f} * chem.fe2_oct;

        // Fe3+ LMCT: strong blue+green absorption (hematite red) or blue-dominant (goethite ochre)
        const Vec3 fe3_red{0.58f, 2.65f, 3.40f};
        const Vec3 fe3_yel{0.38f, 0.92f, 3.10f};
        tau = tau + lerp3(fe3_red, fe3_yel, clamp01(chem.fe3_yellow_shift)) * chem.fe3_oxide;

        // Fe2+ <-> Fe3+ IVCT: broad red/green absorption leaving cool slate/basalt dark grey-blue
        tau = tau + Vec3{2.45f, 2.25f, 1.90f} * chem.fe2_fe3_ivct;

        // Fe2+ <-> Ti4+ IVCT: strong red+green absorption -> deep sapphire / kyanite blue
        tau = tau + Vec3{3.10f, 1.85f, 0.38f} * chem.fe2_ti4_ivct;

        // Cu2+: malachite (absorbs red & blue -> emerald-teal green) vs azurite (absorbs red & green -> deep blue)
        const Vec3 cu_green{3.35f, 0.55f, 1.85f};
        const Vec3 cu_blue{3.60f, 1.95f, 0.35f};
        tau = tau + lerp3(cu_green, cu_blue, clamp01(chem.cu2_blue_shift)) * chem.cu2_ion;

        // Cr3+: emerald/fuchsite green (strong red+blue absorption, clean green transmission)
        tau = tau + Vec3{2.85f, 0.48f, 2.30f} * chem.cr3_ion;

        // Mn2+: absorbs green & blue -> rose-pink / salmon
        tau = tau + Vec3{0.22f, 1.38f, 1.05f} * chem.mn2_ion;

        // Mn3+ / Fe4+ radiation center: absorbs green strongly -> violet/purple
        tau = tau + Vec3{0.85f, 2.45f, 0.42f} * chem.mn3_violet;

        // S3- polysulfide radical: very strong red+green absorption -> ultramarine lapis blue
        tau = tau + Vec3{3.80f, 2.55f, 0.32f} * chem.s_ultramarine;

        // Organic carbon / graphite: broadband neutral darkening
        tau = tau + Vec3{2.80f, 2.78f, 2.72f} * chem.organic_carbon;

        // Grain-size Kubelka-Munk path factor: coarser crystals have slightly deeper internal absorption
        const float grain_scale = std::clamp(0.82f + 0.14f * std::log2(std::max(0.25f, morph.grain_size_mm)), 0.65f, 1.35f);
        const float base = std::clamp(chem.host_albedo, 0.08f, 0.92f);

        out.linear_albedo = {
            std::clamp(base * std::exp(-tau.x * grain_scale), 0.015f, 0.92f),
            std::clamp(base * std::exp(-tau.y * grain_scale), 0.015f, 0.92f),
            std::clamp(base * std::exp(-tau.z * grain_scale), 0.015f, 0.92f)
        };
    }

    // Luster -> base PBR microfacet roughness
    switch (morph.luster) {
        case LusterKind::Earthy:      out.roughness = 0.84f; break;
        case LusterKind::Waxy:        out.roughness = 0.42f; break;
        case LusterKind::Vitreous:    out.roughness = 0.24f; break;
        case LusterKind::Pearly:      out.roughness = 0.20f; break;
        case LusterKind::Silky:       out.roughness = 0.30f; break;
        case LusterKind::Resinous:    out.roughness = 0.28f; break;
        case LusterKind::Adamantine:  out.roughness = 0.10f; break;
        case LusterKind::Submetallic: out.roughness = 0.34f; break;
        case LusterKind::Metallic:    out.roughness = 0.18f; break;
    }

    // Sub-millimeter fine-grained / earthy rocks scatter slightly rougher than euhedral crystals
    if (morph.habit == CrystalHabit::Granular && morph.grain_size_mm < 1.5f) {
        out.roughness = std::min(0.88f, out.roughness + 0.28f);
    } else if (morph.habit == CrystalHabit::Vesicular) {
        out.roughness = std::min(0.86f, out.roughness + 0.32f);
    }

    return out;
}

} // namespace dve::geo
