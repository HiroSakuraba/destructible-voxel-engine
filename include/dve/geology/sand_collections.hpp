#pragma once
// ============================================================================
// DVE-ProceduralGeology — Biogenic & Mineral Sand Collections + Generators (MIT)
// Clean-room C++23 implementation inspired by global microscopic sand taxonomy:
//   - 28 individual sand grain species (14 biogenic creature-derived morphologies
//     + 14 abiogenic mineral/volcanic/evaporite/chemical morphologies)
//   - 24 world sand collections (multi-species weighted mixtures: Taketomi Star
//     Sand, Bermuda Pink, Trunk Bay, Papakolea Olivine, Reynisfjara Black, etc.)
//     Which grains each beach contains was checked against magnifiedsand.com where it
//     describes that beach; the exact shares are estimates.
//   - Macro/meso generators: asymmetric aeolian wind ripples with crest sorting,
//     hydrodynamic heavy-mineral placer striping, capillary swash wetness, and
//     3D packed micro-grain evaluation with nacre thin-film & quartz/mica glints
// ============================================================================

#include "geology_math.hpp"
#include "mineral_chemistry.hpp"
#include "mineral_habits.hpp"
#include "mineral_micro_optics.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <string_view>

namespace dve::geo {

// ============================================================================
// 1. Sand Grain Species & Creature-Derived Morphologies (28 Species)
// ============================================================================
enum class SandGrainOrigin : std::uint8_t {
    BiogenicCreature = 0, // skeletal remains of marine organisms (CaCO3 / opaline SiO2)
    TerrigenousMineral,   // eroded continental rock-forming minerals
    Volcanic,             // basalt, scoria, volcanic glass, olivine phenocrysts
    ChemicalEvaporite,    // precipitated ooids, gypsum evaporites
};

enum class BiogenicForm : std::uint8_t {
    None = 0,
    StellateTest,      // 5-7 rayed star foraminifera (Baculogypsina sphaerulata)
    TuberculateRedTest,// vivid pink-red benthic foraminifera (Homotrema rubrum)
    SpiralChambered,   // multi-chambered Globigerina / micro-gastropod whorl
    PorousCorallite,   // stony coral aragonite with polygonal polyp pits
    SegmentedAlgaeRod, // coralline / Halimeda calcified algae plates & rods
    CurvedNacreShell,  // grooved/striped bivalve shell shard with aragonite nacre
    FlutedUrchinSpine, // cylindrical sea urchin spine with radial flutes
    TriaxonSpicule,    // Y-shaped glassy opaline silica sponge spicule
    RibbedBarnacle,    // trapezoidal ribbed calcite barnacle wall plate
    FenestratedMesh,   // honeycomb perforated bryozoan lattice rod
    PerforatedFrustule,// centric/pennate opaline silica diatom frustule
    ConcentricOoid,    // chemically precipitated concentric aragonite sphere
    ArmedTest,         // round foraminifera with stubby arms (Calcarina)
    DiscTest,          // flat disc foraminifera with rings of tiny chambers (Marginopora)
};

enum class SandGrainKind : std::uint8_t {
    // --- 12 Biogenic Creature-Derived Grains (0..11) ---
    StarForamBaculogypsina = 0,
    RedForamHomotrema,
    SpiralForamGlobigerina,
    CoralAragonite,
    CorallineAlgaeRod,
    BivalveShellNacre,
    MicroGastropod,
    SeaUrchinSpine,
    SpongeSpiculeTriaxon,
    BarnaclePlate,
    BryozoanLattice,
    DiatomFrustule,
    // --- 12 Abiogenic / Volcanic / Chemical Grains (12..23) ---
    ClearQuartz,
    FrostedAeolianQuartz,
    IronStainedQuartz,
    AlkaliFeldspar,
    BlackBasalt,
    VesicularScoria,
    VolcanicOlivine,
    AlmandineGarnet,
    MagnetiteIron,
    OoliticAragonite,
    GypsumEvaporite,
    GlauconitePellet,
    // --- Added after comparison with magnifiedsand.com (24..27) ---
    CalcarinaForam,
    MarginoporaDisc,
    RedJasper,
    DarkLithic,
};

constexpr std::size_t kSandGrainSpeciesCount = 28U;
constexpr std::size_t kSandCollectionCount   = 24U;
constexpr std::size_t kMaxSandComponents     = 6U;

struct SandGrainSpeciesDesc {
    SandGrainKind        kind{SandGrainKind::ClearQuartz};
    std::string_view     name{};
    std::string_view     composition{};
    SandGrainOrigin      origin{SandGrainOrigin::TerrigenousMineral};
    BiogenicForm         bio_form{BiogenicForm::None};
    ElementalComposition chemistry{};
    float                mean_diameter_mm{0.45f}; // Wentworth sand range: 0.0625 .. 2.0 mm
    float                density_g_cm3{2.65f};    // drives hydrodynamic placer sorting
    float                refractive_index{1.544f};
    float                sphericity{0.75f};       // [0.15 acicular .. 0.95 spherical]
    float                roundness{0.65f};        // Powers roundness [0.1 angular .. 0.95 well-rounded]
    float                base_roughness{0.35f};
    float                glint_weight{0.25f};     // facet sparkle strength
    float                nacre_thin_film_nm{0.0f};// >0 for nacreous bivalve shells
    float                sss_distance_m{0.004f};
};

namespace sand_detail {

constexpr ElementalComposition schem(
    float host, float fe2, float fe3, float fe3_yel, float ivct_fe, float ivct_ti,
    float cu2, float cu_blue, float cr3, float mn2, float mn3, float org_c) noexcept {
    ElementalComposition c{};
    c.host_albedo = host;
    c.fe2_oct = fe2;
    c.fe3_oxide = fe3;
    c.fe3_yellow_shift = fe3_yel;
    c.fe2_fe3_ivct = ivct_fe;
    c.fe2_ti4_ivct = ivct_ti;
    c.cu2_ion = cu2;
    c.cu2_blue_shift = cu_blue;
    c.cr3_ion = cr3;
    c.mn2_ion = mn2;
    c.mn3_violet = mn3;
    c.organic_carbon = org_c;
    return c;
}

constexpr ElementalComposition smetal(float metallic, Vec3 f0) noexcept {
    ElementalComposition c{};
    c.metallic = metallic;
    c.band_gap_ev = 0.2f;
    c.conductor_f0 = f0;
    return c;
}

} // namespace sand_detail

[[nodiscard]] inline const std::array<SandGrainSpeciesDesc, kSandGrainSpeciesCount>& sand_grain_species() noexcept {
    using GK = SandGrainKind;
    using GO = SandGrainOrigin;
    using BF = BiogenicForm;
    using sand_detail::schem;
    using sand_detail::smetal;

    static const std::array<SandGrainSpeciesDesc, kSandGrainSpeciesCount> kSpecies = {{
        // ==================== 12 BIOGENIC CREATURE-DERIVED GRAINS ====================
        {GK::StarForamBaculogypsina, "Star Foraminifera (Baculogypsina)", "High-Mg CaCO3 calcite test",
         GO::BiogenicCreature, BF::StellateTest,
         schem(0.88f, 0.0f, 0.14f, 0.85f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         1.35f, 2.68f, 1.658f, 0.48f, 0.40f, 0.56f, 0.12f, 0.0f, 0.004f},

        {GK::RedForamHomotrema, "Red Foraminifera (Homotrema rubrum)", "CaCO3 + carotenoid-protein pigment",
         GO::BiogenicCreature, BF::TuberculateRedTest,
         schem(0.84f, 0.0f, 0.58f, 0.08f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.45f, 0.0f, 0.0f),
         0.85f, 2.70f, 1.658f, 0.65f, 0.55f, 0.48f, 0.15f, 0.0f, 0.005f},

        {GK::SpiralForamGlobigerina, "Globigerina Foraminifera", "CaCO3 planktonic chambered test",
         GO::BiogenicCreature, BF::SpiralChambered,
         schem(0.86f, 0.0f, 0.22f, 0.88f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         0.42f, 2.55f, 1.658f, 0.78f, 0.72f, 0.52f, 0.10f, 0.0f, 0.006f},

        {GK::CoralAragonite, "Stony Coral Fragment", "CaCO3 aragonite porous skeleton",
         GO::BiogenicCreature, BF::PorousCorallite,
         schem(0.90f, 0.0f, 0.08f, 0.78f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.04f, 0.0f, 0.0f),
         0.95f, 2.60f, 1.680f, 0.62f, 0.52f, 0.68f, 0.08f, 0.0f, 0.003f},

        {GK::CorallineAlgaeRod, "Coralline Algae (Halimeda / Maerl)", "High-Mg CaCO3 calcified thallus",
         GO::BiogenicCreature, BF::SegmentedAlgaeRod,
         schem(0.88f, 0.0f, 0.06f, 0.65f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.12f, 0.0f, 0.0f),
         0.80f, 2.45f, 1.650f, 0.42f, 0.48f, 0.72f, 0.06f, 0.0f, 0.003f},

        {GK::BivalveShellNacre, "Bivalve / Mollusk Shell Shard", "CaCO3 aragonite + prismatic nacre",
         GO::BiogenicCreature, BF::CurvedNacreShell,
         schem(0.86f, 0.0f, 0.14f, 0.45f, 0.04f, 0.0f, 0.0f, 0.0f, 0.0f, 0.05f, 0.05f, 0.0f),
         1.10f, 2.75f, 1.680f, 0.38f, 0.60f, 0.28f, 0.40f, 485.0f, 0.007f},

        {GK::MicroGastropod, "Micro-Gastropod Shell", "CaCO3 aragonite spiral shell",
         GO::BiogenicCreature, BF::SpiralChambered,
         schem(0.84f, 0.0f, 0.25f, 0.68f, 0.04f, 0.0f, 0.0f, 0.0f, 0.0f, 0.10f, 0.0f, 0.0f),
         1.25f, 2.72f, 1.680f, 0.58f, 0.65f, 0.30f, 0.32f, 420.0f, 0.006f},

        {GK::SeaUrchinSpine, "Sea Urchin Spine Fragment", "Single-crystal high-Mg CaCO3 calcite",
         GO::BiogenicCreature, BF::FlutedUrchinSpine,
         schem(0.76f, 0.12f, 0.10f, 0.30f, 0.08f, 0.0f, 0.0f, 0.0f, 0.0f, 0.16f, 0.22f, 0.0f),
         0.90f, 2.65f, 1.658f, 0.24f, 0.50f, 0.40f, 0.22f, 0.0f, 0.005f},

        {GK::SpongeSpiculeTriaxon, "Sponge Spicule (Triaxon)", "SiO2*nH2O biogenic opaline silica",
         GO::BiogenicCreature, BF::TriaxonSpicule,
         schem(0.92f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         0.55f, 2.05f, 1.445f, 0.18f, 0.35f, 0.14f, 0.65f, 0.0f, 0.018f},

        {GK::BarnaclePlate, "Barnacle Wall Plate", "CaCO3 calcite ribbed plate",
         GO::BiogenicCreature, BF::RibbedBarnacle,
         schem(0.84f, 0.0f, 0.06f, 0.70f, 0.08f, 0.0f, 0.0f, 0.0f, 0.0f, 0.06f, 0.0f, 0.0f),
         1.20f, 2.71f, 1.658f, 0.45f, 0.45f, 0.62f, 0.10f, 0.0f, 0.002f},

        {GK::BryozoanLattice, "Bryozoan Colony Fragment", "CaCO3 fenestrated skeletal mesh",
         GO::BiogenicCreature, BF::FenestratedMesh,
         schem(0.86f, 0.0f, 0.12f, 0.80f, 0.02f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         0.95f, 2.50f, 1.658f, 0.40f, 0.38f, 0.66f, 0.08f, 0.0f, 0.002f},

        {GK::DiatomFrustule, "Diatom Frustule", "SiO2*nH2O perforated micro-algae shell",
         GO::BiogenicCreature, BF::PerforatedFrustule,
         schem(0.90f, 0.0f, 0.02f, 0.75f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         0.12f, 2.00f, 1.440f, 0.70f, 0.82f, 0.24f, 0.45f, 380.0f, 0.014f},

        // ==================== 12 ABIOGENIC / VOLCANIC / CHEMICAL GRAINS ====================
        {GK::ClearQuartz, "Clear Coastal Quartz", "SiO2 crystalline quartz",
         GO::TerrigenousMineral, BF::None,
         schem(0.90f, 0.0f, 0.03f, 0.80f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         0.42f, 2.65f, 1.544f, 0.78f, 0.68f, 0.16f, 0.78f, 0.0f, 0.016f},

        {GK::FrostedAeolianQuartz, "Frosted Aeolian Quartz", "SiO2 wind-abraded frosted grain",
         GO::TerrigenousMineral, BF::None,
         schem(0.86f, 0.0f, 0.16f, 0.88f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         0.28f, 2.65f, 1.544f, 0.88f, 0.90f, 0.44f, 0.42f, 0.0f, 0.010f},

        {GK::IronStainedQuartz, "Hematite-Coated Desert Quartz", "SiO2 + Fe2O3 desert varnish",
         GO::TerrigenousMineral, BF::None,
         schem(0.82f, 0.0f, 0.68f, 0.55f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         0.30f, 2.66f, 1.550f, 0.86f, 0.88f, 0.50f, 0.35f, 0.0f, 0.006f},

        {GK::AlkaliFeldspar, "Alkali Feldspar Grain", "KAlSi3O8 sub-angular cleavage grain",
         GO::TerrigenousMineral, BF::None,
         schem(0.82f, 0.0f, 0.18f, 0.40f, 0.02f, 0.0f, 0.0f, 0.0f, 0.0f, 0.32f, 0.0f, 0.0f),
         0.55f, 2.56f, 1.522f, 0.64f, 0.42f, 0.38f, 0.36f, 0.0f, 0.004f},

        {GK::BlackBasalt, "Black Basalt Volcanic Grain", "Ca-Plagioclase + Augite + Fe3O4",
         GO::Volcanic, BF::None,
         schem(0.36f, 0.14f, 0.0f, 0.0f, 0.82f, 0.08f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.10f),
         0.58f, 2.95f, 1.620f, 0.70f, 0.62f, 0.48f, 0.20f, 0.0f, 0.0f},

        {GK::VesicularScoria, "Red-Black Vesicular Scoria", "Basaltic glass + Fe2O3 + vesicles",
         GO::Volcanic, BF::None,
         schem(0.44f, 0.04f, 0.52f, 0.10f, 0.50f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.08f),
         0.85f, 2.30f, 1.580f, 0.56f, 0.32f, 0.76f, 0.05f, 0.0f, 0.0f},

        {GK::VolcanicOlivine, "Translucent Olivine (Peridot)", "(Mg,Fe)2SiO4 volcanic phenocryst",
         GO::Volcanic, BF::None,
         schem(0.80f, 0.96f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.06f, 0.0f, 0.0f, 0.0f),
         0.62f, 3.32f, 1.670f, 0.74f, 0.66f, 0.16f, 0.85f, 0.0f, 0.014f},

        {GK::AlmandineGarnet, "Placer Almandine Garnet", "Fe3Al2(SiO4)3 heavy mineral",
         GO::TerrigenousMineral, BF::None,
         schem(0.70f, 0.08f, 0.88f, 0.04f, 0.14f, 0.0f, 0.0f, 0.0f, 0.0f, 0.28f, 0.25f, 0.0f),
         0.36f, 4.18f, 1.790f, 0.84f, 0.78f, 0.18f, 0.82f, 0.0f, 0.008f},

        {GK::MagnetiteIron, "Magnetite Iron Sand", "Fe3O4 ferrimagnetic heavy mineral",
         GO::Volcanic, BF::None,
         smetal(0.78f, {0.20f, 0.20f, 0.22f}),
         0.24f, 5.18f, 2.420f, 0.82f, 0.74f, 0.26f, 0.70f, 0.0f, 0.0f},

        {GK::OoliticAragonite, "Oolitic Aragonite Ooid", "CaCO3 concentric precipitated sphere",
         GO::ChemicalEvaporite, BF::ConcentricOoid,
         schem(0.92f, 0.0f, 0.04f, 0.82f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         0.38f, 2.88f, 1.680f, 0.94f, 0.95f, 0.22f, 0.55f, 0.0f, 0.010f},

        {GK::GypsumEvaporite, "Gypsum Evaporite Grain", "CaSO4*2H2O silky cleavage grain",
         GO::ChemicalEvaporite, BF::None,
         schem(0.94f, 0.0f, 0.01f, 0.85f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         0.34f, 2.32f, 1.520f, 0.72f, 0.68f, 0.26f, 0.62f, 0.0f, 0.020f},

        {GK::GlauconitePellet, "Glauconite Green Pellet", "(K,Na)(Fe3+,Al,Mg)2(Si,Al)4O10(OH)2",
         GO::TerrigenousMineral, BF::None,
         schem(0.64f, 0.84f, 0.08f, 0.50f, 0.14f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         0.32f, 2.60f, 1.590f, 0.82f, 0.84f, 0.58f, 0.12f, 0.0f, 0.002f},

        {GK::CalcarinaForam, "Armed Foraminifera (Calcarina)", "High-Mg CaCO3 calcite test",
         GO::BiogenicCreature, BF::ArmedTest,
         schem(0.80f, 0.0f, 0.22f, 0.70f, 0.03f, 0.0f, 0.0f, 0.0f, 0.0f, 0.06f, 0.0f, 0.0f),
         1.50f, 2.68f, 1.658f, 0.60f, 0.60f, 0.54f, 0.10f, 0.0f, 0.004f},

        {GK::MarginoporaDisc, "Disc Foraminifera (Marginopora)", "High-Mg CaCO3 calcite test",
         GO::BiogenicCreature, BF::DiscTest,
         schem(0.86f, 0.0f, 0.06f, 0.70f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         1.90f, 2.60f, 1.658f, 0.40f, 0.70f, 0.55f, 0.10f, 0.0f, 0.004f},

        {GK::RedJasper, "Red Jasper Grain", "SiO2 microcrystalline + Fe2O3",
         GO::TerrigenousMineral, BF::None,
         schem(0.74f, 0.0f, 0.90f, 0.10f, 0.10f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         0.50f, 2.65f, 1.540f, 0.68f, 0.50f, 0.40f, 0.10f, 0.0f, 0.001f},

        {GK::DarkLithic, "Dark Rock Fragment", "Fine-grained volcanic or metamorphic rock",
         GO::TerrigenousMineral, BF::None,
         schem(0.50f, 0.0f, 0.18f, 0.20f, 0.60f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.10f),
         0.50f, 2.75f, 1.580f, 0.70f, 0.60f, 0.58f, 0.05f, 0.0f, 0.0f},
    }};
    return kSpecies;
}

[[nodiscard]] inline const SandGrainSpeciesDesc& find_sand_species(SandGrainKind kind) noexcept {
    const auto& all = sand_grain_species();
    return all[std::min<std::size_t>(static_cast<std::size_t>(kind), all.size() - 1U)];
}

[[nodiscard]] inline SynthesizedMineralOptics sand_species_optics(const SandGrainSpeciesDesc& sp) noexcept {
    MineralMorphology m{};
    m.refractive_index = sp.refractive_index;
    m.grain_size_mm = sp.mean_diameter_mm;
    m.luster = (sp.chemistry.metallic > 0.5f) ? LusterKind::Metallic : LusterKind::Vitreous;
    return synthesize_mineral_optics(sp.chemistry, m);
}

// Grain-to-grain differences: colour_spread runs from the species colour toward tan or grey,
// speckle is the share of small pale crystals or dark specks inside a grain.
struct SandGrainLook {
    float color_spread{0.12f};
    float speckle{0.0f};
};

[[nodiscard]] inline constexpr SandGrainLook sand_grain_look(SandGrainKind k) noexcept {
    switch (k) {
        case SandGrainKind::BivalveShellNacre:
        case SandGrainKind::MicroGastropod: return {0.85f, 0.0f};
        case SandGrainKind::SeaUrchinSpine: return {0.70f, 0.0f};
        case SandGrainKind::StarForamBaculogypsina:
        case SandGrainKind::CalcarinaForam:
        case SandGrainKind::CorallineAlgaeRod:
        case SandGrainKind::CoralAragonite: return {0.40f, 0.0f};
        case SandGrainKind::AlkaliFeldspar: return {0.55f, 0.03f};
        case SandGrainKind::BlackBasalt: return {0.30f, 0.12f};
        case SandGrainKind::VesicularScoria: return {0.45f, 0.06f};
        case SandGrainKind::DarkLithic: return {0.70f, 0.10f};
        case SandGrainKind::RedJasper: return {0.40f, 0.05f};
        case SandGrainKind::ClearQuartz: return {0.18f, 0.02f};
        default: return {};
    }
}

// ============================================================================
// 2. World Sand Collections (24 Multi-Species Beach, Dune & Seafloor Mixtures)
// ============================================================================
struct SandComponentWeight {
    SandGrainKind kind{SandGrainKind::ClearQuartz};
    float         weight{0.0f}; // volume fraction [0, 1]; active components sum to 1.0
};

struct SandCollectionDesc {
    std::uint16_t                          id{0U};
    std::string_view                       name{};
    std::string_view                       locality{};
    std::array<SandComponentWeight, kMaxSandComponents> components{};
    std::uint8_t                           component_count{1U};
    float                                  mean_grain_mm{0.45f};
    float                                  sorting_sigma_phi{0.45f}; // lower = better sorted (singing sand ~0.25)
    float                                  ripple_wavelength_m{0.18f};
    float                                  ripple_amplitude_m{0.012f};
    float                                  placer_striping{0.15f};   // heavy-mineral swash sorting strength
    float                                  wear{0.5f};               // 0 = fresh and sharp, 1 = tumbled smooth
};

// Packed 64-byte GPU record for HLSL StructuredBuffer<SandCollectionGPU>
struct alignas(16) SandCollectionGPU {
    float mean_albedo_rgb_f0[4];     // xyz = mixture-weighted linear RGB, w = mean dielectric F0
    float rough_metal_glint_sss[4];  // x = mean roughness, y = mean metallic, z = glint density, w = mean SSS
    float grain_sort_ripple[4];      // x = mean_grain_mm, y = sorting_sigma_phi, z = ripple_wavelength_m, w = ripple_amplitude_m
    float bio_placer_nacre_ior[4];   // x = biogenic_fraction, y = placer_striping, z = nacre_weight, w = mean_ior
};

// Per-species GPU record so each grain keeps its own colour (matches SandSpeciesSetGPU in HLSL)
struct alignas(16) SandSpeciesSetGPU {
    float rgb_weight[6][4];             // w = share of the mixture
    float rough_metal_form_glint[6][4]; // z = BiogenicForm
    float film_sss_round_dense[6][4];   // x = nacre film (nm), w = density (g/cm3)
    float spread_speck_ior[6][4];
    float info[4];                      // x = component count, y = wear, z = collection id
};

[[nodiscard]] inline const std::array<SandCollectionDesc, kSandCollectionCount>& sand_collections() noexcept {
    using GK = SandGrainKind;
    static const std::array<SandCollectionDesc, kSandCollectionCount> kCols = {{
        {0, "Taketomi Star Sand", "Taketomi Island, Okinawa, Japan",
         {{{GK::StarForamBaculogypsina, 0.34f}, {GK::CalcarinaForam, 0.24f}, {GK::MarginoporaDisc, 0.08f}, {GK::CoralAragonite, 0.14f}, {GK::CorallineAlgaeRod, 0.10f}, {GK::BivalveShellNacre, 0.10f}}},
         6, 1.15f, 0.55f, 0.22f, 0.010f, 0.05f, 0.25f},

        {1, "Gun Beach Foraminifera Sand", "Guam, Oceania",
         {{{GK::StarForamBaculogypsina, 0.50f}, {GK::CoralAragonite, 0.16f}, {GK::CorallineAlgaeRod, 0.12f}, {GK::CalcarinaForam, 0.08f}, {GK::SeaUrchinSpine, 0.08f}, {GK::BryozoanLattice, 0.06f}}},
         6, 1.05f, 0.52f, 0.20f, 0.010f, 0.05f, 0.90f},

        {2, "Bermuda Pink Sand", "Horseshoe Bay, Bermuda",
         {{{GK::CoralAragonite, 0.44f}, {GK::RedForamHomotrema, 0.30f}, {GK::CorallineAlgaeRod, 0.16f}, {GK::SeaUrchinSpine, 0.06f}, {GK::BivalveShellNacre, 0.04f}}},
         5, 0.65f, 0.40f, 0.16f, 0.008f, 0.08f},

        {3, "Trunk Bay Reef Biogenic Sand", "St. John, US Virgin Islands",
         {{{GK::BivalveShellNacre, 0.34f}, {GK::CorallineAlgaeRod, 0.28f}, {GK::CoralAragonite, 0.24f}, {GK::RedForamHomotrema, 0.10f}, {GK::BlackBasalt, 0.03f}, {GK::SpongeSpiculeTriaxon, 0.01f}}},
         6, 0.72f, 0.45f, 0.18f, 0.009f, 0.05f, 0.50f},

        {4, "Yonehara Pure Calcareous Sand", "Ishigaki Island, Japan",
         {{{GK::CoralAragonite, 0.36f}, {GK::CalcarinaForam, 0.24f}, {GK::BivalveShellNacre, 0.20f}, {GK::CorallineAlgaeRod, 0.16f}, {GK::BryozoanLattice, 0.04f}}},
         5, 0.68f, 0.42f, 0.18f, 0.008f, 0.04f, 0.80f},

        {5, "Hapuna Kohala Biogenic-Basalt Sand", "Big Island, Hawaii, USA",
         {{{GK::CoralAragonite, 0.34f}, {GK::BivalveShellNacre, 0.28f}, {GK::CorallineAlgaeRod, 0.14f}, {GK::SpiralForamGlobigerina, 0.08f}, {GK::SeaUrchinSpine, 0.08f}, {GK::BlackBasalt, 0.08f}}},
         6, 0.58f, 0.48f, 0.18f, 0.010f, 0.22f, 0.60f},

        {6, "Wailea Volcanic-Biogenic Sand", "Maui, Hawaii, USA",
         {{{GK::CoralAragonite, 0.42f}, {GK::BivalveShellNacre, 0.34f}, {GK::CorallineAlgaeRod, 0.14f}, {GK::SeaUrchinSpine, 0.05f}, {GK::VolcanicOlivine, 0.03f}, {GK::MagnetiteIron, 0.02f}}},
         6, 0.62f, 0.50f, 0.19f, 0.011f, 0.32f, 0.60f},

        {7, "Papakolea Green Olivine Sand", "South Point, Big Island, Hawaii",
         {{{GK::VolcanicOlivine, 0.68f}, {GK::BlackBasalt, 0.22f}, {GK::VesicularScoria, 0.06f}, {GK::CoralAragonite, 0.04f}, {GK::ClearQuartz, 0.0f}}},
         4, 0.64f, 0.44f, 0.20f, 0.012f, 0.45f},

        {8, "Reynisfjara Black Volcanic Sand", "Vik, Iceland",
         {{{GK::BlackBasalt, 0.80f}, {GK::VesicularScoria, 0.06f}, {GK::ClearQuartz, 0.06f}, {GK::RedJasper, 0.05f}, {GK::MagnetiteIron, 0.03f}}},
         5, 0.72f, 0.56f, 0.24f, 0.014f, 0.28f, 0.10f},

        {9, "Diamond Beach Glacial-Basalt Sand", "Jokulsarlon, Iceland",
         {{{GK::BlackBasalt, 0.80f}, {GK::DarkLithic, 0.08f}, {GK::ClearQuartz, 0.06f}, {GK::RedJasper, 0.04f}, {GK::MagnetiteIron, 0.02f}}},
         5, 0.55f, 0.46f, 0.18f, 0.008f, 0.25f, 0.50f},

        {10, "Raudasandsvegur Golden Shell Sand", "Westfjords, Iceland",
         {{{GK::BivalveShellNacre, 0.84f}, {GK::BarnaclePlate, 0.06f}, {GK::MicroGastropod, 0.06f}, {GK::BlackBasalt, 0.04f}}},
         4, 0.92f, 0.58f, 0.22f, 0.010f, 0.18f, 0.70f},

        {11, "Wakanoura Diverse Marine Sand", "Wakayama Prefecture, Japan",
         {{{GK::BivalveShellNacre, 0.34f}, {GK::BarnaclePlate, 0.18f}, {GK::DarkLithic, 0.14f}, {GK::SeaUrchinSpine, 0.12f}, {GK::ClearQuartz, 0.12f}, {GK::MicroGastropod, 0.10f}}},
         6, 0.88f, 0.64f, 0.20f, 0.011f, 0.16f, 0.50f},

        {12, "Plage d'Essaouira Urchin-Shell Sand", "Essaouira, Morocco",
         {{{GK::BivalveShellNacre, 0.32f}, {GK::SeaUrchinSpine, 0.24f}, {GK::IronStainedQuartz, 0.14f}, {GK::SpiralForamGlobigerina, 0.12f}, {GK::DarkLithic, 0.10f}, {GK::CoralAragonite, 0.08f}}},
         6, 0.74f, 0.52f, 0.18f, 0.010f, 0.14f, 0.50f},

        {13, "Ramla Bay Globigerina Golden Sand", "Gozo, Malta",
         {{{GK::SpiralForamGlobigerina, 0.56f}, {GK::IronStainedQuartz, 0.18f}, {GK::BivalveShellNacre, 0.12f}, {GK::SeaUrchinSpine, 0.08f}, {GK::CoralAragonite, 0.06f}}},
         5, 0.46f, 0.38f, 0.16f, 0.010f, 0.12f, 0.50f},

        {14, "Alexandria Shell and Quartz Sand", "Alexandria, Egypt",
         {{{GK::BivalveShellNacre, 0.58f}, {GK::ClearQuartz, 0.22f}, {GK::AlkaliFeldspar, 0.08f}, {GK::BlackBasalt, 0.05f}, {GK::SeaUrchinSpine, 0.04f}, {GK::OoliticAragonite, 0.03f}}},
         6, 0.40f, 0.32f, 0.15f, 0.009f, 0.08f, 0.20f},

        {15, "Kotohikihama Singing Quartz Sand", "Kyoto Prefecture, Japan",
         {{{GK::ClearQuartz, 0.70f}, {GK::AlkaliFeldspar, 0.12f}, {GK::FrostedAeolianQuartz, 0.10f}, {GK::DarkLithic, 0.06f}, {GK::RedJasper, 0.02f}}},
         5, 0.38f, 0.24f, 0.14f, 0.009f, 0.06f, 0.80f},

        {16, "Tottori Aeolian Dune Sand", "Tottori Prefecture, Japan",
         {{{GK::ClearQuartz, 0.44f}, {GK::AlkaliFeldspar, 0.28f}, {GK::DarkLithic, 0.18f}, {GK::RedJasper, 0.06f}, {GK::MagnetiteIron, 0.04f}}},
         5, 0.30f, 0.28f, 0.13f, 0.015f, 0.22f, 0.75f},

        {17, "Sahara Erg Red-Gold Aeolian Sand", "Erg Chebbi, North Africa",
         {{{GK::IronStainedQuartz, 0.72f}, {GK::FrostedAeolianQuartz, 0.22f}, {GK::AlkaliFeldspar, 0.04f}, {GK::MagnetiteIron, 0.02f}, {GK::ClearQuartz, 0.0f}}},
         4, 0.26f, 0.26f, 0.12f, 0.016f, 0.10f},

        {18, "Plum Island Garnet Placer Sand", "Massachusetts / Pfeiffer Beach, USA",
         {{{GK::AlmandineGarnet, 0.46f}, {GK::ClearQuartz, 0.36f}, {GK::MagnetiteIron, 0.10f}, {GK::AlkaliFeldspar, 0.08f}, {GK::BivalveShellNacre, 0.0f}}},
         4, 0.38f, 0.34f, 0.16f, 0.008f, 0.82f},

        {19, "LaPush Volcanic-Quartz Sand", "Olympic Peninsula, Washington, USA",
         {{{GK::ClearQuartz, 0.46f}, {GK::BlackBasalt, 0.30f}, {GK::AlkaliFeldspar, 0.14f}, {GK::DarkLithic, 0.07f}, {GK::RedJasper, 0.03f}}},
         5, 0.48f, 0.46f, 0.18f, 0.010f, 0.35f, 0.50f},

        {20, "Outer Banks Quartz-Shell Sand", "North Carolina, USA",
         {{{GK::ClearQuartz, 0.72f}, {GK::BivalveShellNacre, 0.14f}, {GK::AlkaliFeldspar, 0.08f}, {GK::MagnetiteIron, 0.06f}}},
         4, 0.44f, 0.38f, 0.16f, 0.010f, 0.18f, 0.60f},

        {21, "White Sands Gypsum Dune Sand", "Tularosa Basin, New Mexico, USA",
         {{{GK::GypsumEvaporite, 0.94f}, {GK::FrostedAeolianQuartz, 0.06f}, {GK::ClearQuartz, 0.0f}, {GK::AlkaliFeldspar, 0.0f}, {GK::OoliticAragonite, 0.0f}}},
         2, 0.34f, 0.26f, 0.14f, 0.016f, 0.02f},

        {22, "Taranaki Magnetite Iron Sand", "North Island, New Zealand",
         {{{GK::MagnetiteIron, 0.62f}, {GK::BlackBasalt, 0.24f}, {GK::ClearQuartz, 0.10f}, {GK::VolcanicOlivine, 0.04f}, {GK::AlkaliFeldspar, 0.0f}}},
         4, 0.26f, 0.30f, 0.15f, 0.010f, 0.78f},

        {23, "Abyssal Globigerina-Diatom Ooze", "Deep Pelagic Seafloor",
         {{{GK::SpiralForamGlobigerina, 0.48f}, {GK::DiatomFrustule, 0.34f}, {GK::SpongeSpiculeTriaxon, 0.12f}, {GK::GlauconitePellet, 0.06f}, {GK::ClearQuartz, 0.0f}}},
         4, 0.18f, 0.42f, 0.26f, 0.006f, 0.04f},
    }};
    return kCols;
}

[[nodiscard]] inline const SandCollectionDesc& find_sand_collection(std::uint16_t id) noexcept {
    const auto& all = sand_collections();
    return all[std::min<std::size_t>(id, all.size() - 1U)];
}

// ============================================================================
// 3. Macro/Meso Sand Generators: Aeolian Ripples, Placer Striping, Wetness
// ============================================================================
struct SandRippleSample {
    float height_m{0.0f};
    Vec3  normal{0.0f, 1.0f, 0.0f};
    float crest_mask{0.0f}; // [0, 1] 1.0 at ripple crest (coarser/heavier grains concentrate here)
};

// Asymmetric aeolian saltation / wave ripple profile (stoss gentler than lee slip-face)
[[nodiscard]] inline SandRippleSample eval_sand_ripples(
    Vec3 world_pos_m,
    Vec3 wind_dir_xz,
    float wavelength_m,
    float amplitude_m,
    std::uint32_t seed = 101U) noexcept {
    SandRippleSample out{};
    const float wl = std::max(0.04f, wavelength_m);
    const Vec3 wd = normalize3({wind_dir_xz.x, 0.0f, wind_dir_xz.z});
    const Vec3 perp{-wd.z, 0.0f, wd.x};

    const float u = dot3(world_pos_m, wd);
    const float v = dot3(world_pos_m, perp);

    // Subtle bifurcation & meandering phase warp along crestline
    const float warp = 0.35f * wl * fbm_3d({u * 0.45f, 0.0f, v * 0.85f}, 2, seed);
    const float phase = (2.0f * std::numbers::pi_v<float>) * (u + warp) / wl;

    // 2-harmonic skewed wave: steeper lee face, gentler windward stoss slope
    const float s1 = std::sin(phase);
    const float c1 = std::cos(phase);
    const float s2 = std::sin(2.0f * phase - 0.45f);
    const float c2 = std::cos(2.0f * phase - 0.45f);

    const float h_norm = 0.78f * s1 + 0.22f * s2;
    const float dh_du = (2.0f * std::numbers::pi_v<float> / wl) * amplitude_m * (0.78f * c1 + 0.44f * c2);

    out.height_m = amplitude_m * h_norm;
    out.normal = normalize3({-wd.x * dh_du, 1.0f, -wd.z * dh_du});
    out.crest_mask = smoothstep(0.35f, 0.92f, h_norm);
    return out;
}

// ============================================================================
// 4. Micro-Grain 3D Creature Morphology & Packed Grain Evaluator
// ============================================================================
struct BiogenicGrainDetail {
    float relief{0.5f};   // [0, 1] local height (pores < 0.3, ridges/rays > 0.7)
    float pore_ao{1.0f};  // [0.35, 1.0] corallite / honeycomb / flute occlusion
    Vec3  normal_offset{0.0f, 0.0f, 0.0f};
};

// Procedural 3D creature-derived grain surface detail (foram star rays, urchin flutes,
// sponge spicule triaxon arms, coral/bryozoan pores, spiral chambers, bivalve ribs)
[[nodiscard]] inline BiogenicGrainDetail eval_biogenic_grain_detail(
    BiogenicForm form,
    Vec3 local_grain_pos, // position inside the grain, about [-1, 1]^3, with y along cell_axis
    Vec3 cell_axis) noexcept {
    BiogenicGrainDetail d{};
    const float r = std::max(1.0e-4f, length3(local_grain_pos));
    const float theta = std::atan2(local_grain_pos.z, local_grain_pos.x);

    switch (form) {
        case BiogenicForm::DiscTest: {
            // Rings of tiny chambers around a flat disc
            const float rings = 0.5f + 0.5f * std::cos(30.0f * r) * (0.6f + 0.4f * std::cos(40.0f * theta));
            d.relief = 0.45f + 0.40f * rings;
            d.pore_ao = 0.70f + 0.30f * rings;
            d.normal_offset = cell_axis * ((rings - 0.5f) * 0.25f);
            break;
        }
        case BiogenicForm::ArmedTest:
        case BiogenicForm::StellateTest: {
            // 6-rayed Baculogypsina star foraminifera + tuberculate micro-bumps
            const float star = 0.5f + 0.5f * std::cos(6.0f * theta);
            const float ray_h = smoothstep(0.15f, 0.95f, star * (1.0f - 0.65f * r));
            const float pores = 0.5f + 0.5f * std::sin(18.0f * local_grain_pos.x) * std::sin(18.0f * local_grain_pos.z);
            d.relief = clamp01(0.35f + 0.50f * ray_h + 0.15f * pores);
            d.pore_ao = 0.65f + 0.35f * ray_h;
            d.normal_offset = cell_axis * ((ray_h - 0.5f) * 0.45f);
            break;
        }
        case BiogenicForm::FlutedUrchinSpine: {
            // Longitudinal radial flutes around cylindrical spine axis
            const float flutes = 0.5f + 0.5f * std::cos(14.0f * theta);
            d.relief = 0.30f + 0.65f * flutes;
            d.pore_ao = 0.58f + 0.42f * flutes;
            d.normal_offset = normalize3({std::cos(theta), 0.15f, std::sin(theta)}) * ((flutes - 0.5f) * 0.42f);
            break;
        }
        case BiogenicForm::TriaxonSpicule: {
            // 3-ray Y-shaped glassy opaline silica needle
            const float y_rays = std::max(0.0f, std::cos(3.0f * theta));
            const float arm = smoothstep(0.45f, 0.95f, y_rays);
            d.relief = 0.25f + 0.72f * arm;
            d.pore_ao = 0.85f + 0.15f * arm;
            d.normal_offset = cell_axis * (arm * 0.35f);
            break;
        }
        case BiogenicForm::PorousCorallite:
        case BiogenicForm::FenestratedMesh: {
            // Polygonal corallite polyp pits / bryozoan honeycomb perforations
            const float freq = (form == BiogenicForm::FenestratedMesh) ? 14.0f : 9.0f;
            const auto pits = voronoi_3d(local_grain_pos * freq, 0.85f, 0xC02A1U);
            const float wall = smoothstep(0.18f, 0.34f, pits.f1);
            d.relief = 0.20f + 0.75f * wall;
            d.pore_ao = 0.42f + 0.58f * wall;
            d.normal_offset = pits.cell_axis * ((1.0f - wall) * 0.38f);
            break;
        }
        case BiogenicForm::SpiralChambered: {
            // Logarithmic spiral chamber sutures (Globigerina / micro-gastropod)
            const float spiral = std::sin(4.0f * theta - 7.0f * std::log(r + 0.18f));
            const float chamber = 0.5f + 0.5f * spiral;
            d.relief = 0.30f + 0.62f * chamber;
            d.pore_ao = 0.62f + 0.38f * chamber;
            d.normal_offset = cell_axis * ((chamber - 0.5f) * 0.36f);
            break;
        }
        case BiogenicForm::CurvedNacreShell:
        case BiogenicForm::RibbedBarnacle: {
            // Parallel growth-ring grooves / barnacle ribs
            const float freq = (form == BiogenicForm::RibbedBarnacle) ? 16.0f : 11.0f;
            const float ribs = 0.5f + 0.5f * std::sin(local_grain_pos.x * freq);
            d.relief = 0.35f + 0.55f * ribs;
            d.pore_ao = 0.70f + 0.30f * ribs;
            d.normal_offset = cell_axis * ((ribs - 0.5f) * 0.32f);
            break;
        }
        case BiogenicForm::PerforatedFrustule: {
            // Concentric radial diatom silica pores
            const float rings = 0.5f + 0.5f * std::cos(22.0f * r) * std::cos(12.0f * theta);
            d.relief = 0.35f + 0.55f * rings;
            d.pore_ao = 0.68f + 0.32f * rings;
            d.normal_offset = cell_axis * ((rings - 0.5f) * 0.25f);
            break;
        }
        case BiogenicForm::ConcentricOoid: {
            // Smooth pearly aragonite sphere
            d.relief = clamp01(1.0f - 0.55f * r * r);
            d.pore_ao = 0.90f + 0.10f * d.relief;
            d.normal_offset = normalize3(local_grain_pos) * 0.20f;
            break;
        }
        default: {
            d.relief = clamp01(0.65f - 0.35f * r);
            d.pore_ao = 0.80f + 0.20f * d.relief;
            d.normal_offset = cell_axis * 0.18f;
            break;
        }
    }
    return d;
}

struct SandSurfaceEval {
    MineralSurfaceEval surface{};
    SandGrainKind      dominant_grain{SandGrainKind::ClearQuartz};
    float              ripple_height_m{0.0f};
    float              wetness_applied{0.0f};
};

// Full 3D sand evaluator: ripples + hydrodynamic placer sorting + packed grain species
// + creature morphology detail + nacre thin-film / quartz glints + capillary swash wetness
[[nodiscard]] inline SandSurfaceEval eval_sand_surface_3d(
    std::uint16_t collection_id,
    Vec3 world_pos_m,
    Vec3 wind_dir_xz,
    float swash_wetness, // [0 = dry dune, 1 = saturated swash-zone water film]
    std::uint32_t seed = 1U,
    float footprint_m = 0.0f) noexcept { // pixel size; grains smaller than it fade to their average
    const auto& col = find_sand_collection(collection_id);
    const auto rip = eval_sand_ripples(world_pos_m, wind_dir_xz, col.ripple_wavelength_m, col.ripple_amplitude_m, seed);

    // Packed 3D Voronoi grain cells scaled to collection mean grain diameter (mm -> m)
    // Poorly sorted sand has more uneven grain sizes
    const float cell_freq = 1000.0f / std::max(0.10f, col.mean_grain_mm * 1.45f);
    const float jitter = std::clamp(0.50f + 0.80f * col.sorting_sigma_phi, 0.55f, 0.98f);
    const auto grains = voronoi_3d(world_pos_m * cell_freq, jitter, seed ^ (collection_id * 0x9E3779B9U));
    float u_species = u32_to_unit(grains.cell_id);

    // Hydrodynamic heavy-mineral placer striping (concentrates denser grains in swash bands & ripple crests)
    const float band = 0.5f + 0.5f * fbm_3d({world_pos_m.x * 1.4f, 0.0f, world_pos_m.z * 0.35f}, 2, seed ^ 0x51A7U);
    const float heavy_boost = col.placer_striping * (0.60f * band + 0.40f * rip.crest_mask);

    // Select grain species using density-biased cumulative weights
    float total_w = 0.0f;
    std::array<float, kMaxSandComponents> eff_w{};
    for (std::uint8_t i = 0; i < col.component_count; ++i) {
        const auto& sp = find_sand_species(col.components[i].kind);
        const float dens_factor = (sp.density_g_cm3 > 3.1f) ? (1.0f + 2.2f * heavy_boost) : 1.0f;
        eff_w[i] = col.components[i].weight * dens_factor;
        total_w += eff_w[i];
    }

    SandGrainKind chosen_kind = col.components[0].kind;
    float accum = 0.0f;
    const float target = u_species * std::max(1.0e-5f, total_w);
    for (std::uint8_t i = 0; i < col.component_count; ++i) {
        accum += eff_w[i];
        if (target <= accum) {
            chosen_kind = col.components[i].kind;
            break;
        }
    }

    const auto& sp = find_sand_species(chosen_kind);
    const auto syn = sand_species_optics(sp);

    // Cell-local position for biogenic grain micro-geometry
    const CrystalFrame frame = crystal_frame(grains.cell_axis);
    const Vec3 local_p = frame.to_local(world_pos_m * cell_freq - grains.cell_center) * 1.8f;
    auto bio = eval_biogenic_grain_detail(sp.bio_form, local_p, grains.cell_axis);
    // Tumbled grains lose their relief; fresh ones keep sharp, tilted faces
    const float fresh = 1.0f - clamp01(col.wear);
    if (sp.bio_form != BiogenicForm::None) {
        const float keep = 0.45f + 0.55f * fresh;
        bio.relief = 0.5f + (bio.relief - 0.5f) * keep;
        bio.pore_ao = 1.0f + (bio.pore_ao - 1.0f) * keep;
        bio.normal_offset = bio.normal_offset * keep;
    } else {
        bio.normal_offset = grains.cell_axis * (0.08f + 0.45f * (1.0f - sp.roundness) * (0.4f + 0.6f * fresh));
    }

    SandSurfaceEval out{};
    out.dominant_grain = chosen_kind;
    out.ripple_height_m = rip.height_m;
    out.wetness_applied = clamp01(swash_wetness);

    // Each grain has its own shade, drifting toward tan or grey, and may hold small specks
    const auto look = sand_grain_look(chosen_kind);
    const float u_shade = u32_to_unit(pcg_u32(grains.cell_id ^ 0xA5A5U));
    const float u_tint = u32_to_unit(pcg_u32(grains.cell_id ^ 0x71F7U));
    const Vec3 toward = u_tint < 0.65f ? Vec3{0.74f, 0.52f, 0.34f} : Vec3{0.60f, 0.60f, 0.62f};
    Vec3 tint = lerp3({1.0f, 1.0f, 1.0f}, toward, look.color_spread * u_shade * u_shade);
    tint = tint * (0.88f + 0.24f * u32_to_unit(pcg_u32(grains.cell_id ^ 0x3B1DU)));
    Vec3 color = syn.linear_albedo * tint;
    if (look.speckle > 0.0f) {
        const auto speck = voronoi_3d(world_pos_m * (cell_freq * 6.0f), 0.9f, seed ^ 0x5BECU);
        if (u32_to_unit(speck.cell_id) < look.speckle && speck.f1 < 0.45f) {
            const float bright = color.y < 0.25f ? 1.0f : 0.0f; // pale crystals in dark grains, dark specks in pale ones
            color = lerp3({0.05f, 0.045f, 0.04f}, {0.42f, 0.36f, 0.24f}, bright);
        }
    }
    out.surface.base_color = {clamp01(color.x), clamp01(color.y), clamp01(color.z)};
    out.surface.metallic = syn.metallic;
    out.surface.roughness = sp.base_roughness;
    out.surface.micro_ao = bio.pore_ao * (0.70f + 0.30f * smoothstep(0.02f, 0.14f, grains.f2 - grains.f1));
    out.surface.height = clamp01(0.5f * bio.relief + 0.5f * clamp01(0.5f + rip.height_m * 25.0f));
    out.surface.normal = normalize3(rip.normal + bio.normal_offset);
    Vec3 bitan{};
    build_tangent_basis(out.surface.normal, wind_dir_xz, out.surface.tangent, bitan);

    // Micro-optics: quartz/olivine/calcite glints + nacreous bivalve shell Airy iridescence
    out.surface.glint_density = sp.glint_weight * 6.0e5f;
    out.surface.glint_roughness = 0.08f;
    out.surface.thin_film_nm = sp.nacre_thin_film_nm;
    out.surface.thin_film_ior = sp.refractive_index;
    out.surface.thin_film_weight = (sp.nacre_thin_film_nm > 1.0f) ? 0.65f : 0.0f;
    out.surface.sss_distance_m = sp.sss_distance_m;

    // Seen from far away, individual grains average out
    const float fade = smoothstep(0.4f, 2.0f, footprint_m * cell_freq);
    if (fade > 0.0f) {
        Vec3 mean{};
        float mean_rough = 0.0f, mean_metal = 0.0f;
        for (std::uint8_t i = 0; i < col.component_count; ++i) {
            const auto& s = find_sand_species(col.components[i].kind);
            const auto o = sand_species_optics(s);
            const float w = eff_w[i] / std::max(1.0e-5f, total_w);
            mean = mean + o.linear_albedo * w;
            mean_rough += s.base_roughness * w;
            mean_metal += o.metallic * w;
        }
        out.surface.base_color = lerp3(out.surface.base_color, mean, fade);
        out.surface.roughness += (mean_rough - out.surface.roughness) * fade;
        out.surface.metallic += (mean_metal - out.surface.metallic) * fade;
        out.surface.micro_ao += (1.0f - out.surface.micro_ao) * fade;
        out.surface.normal = normalize3(lerp3(out.surface.normal, rip.normal, fade));
    }

    // Capillary swash-zone wetness physics: internal-reflection albedo darkening + glossy water film
    if (out.wetness_applied > 0.0f) {
        const float w = out.wetness_applied;
        out.surface.base_color = out.surface.base_color * (1.0f - 0.56f * w);
        out.surface.roughness = std::max(0.08f, out.surface.roughness * (1.0f - 0.78f * w));
        // Saturated surface water film suppresses individual dry grain facets
        out.surface.glint_density *= (1.0f - 0.85f * smoothstep(0.55f, 1.0f, w));
    }
    return out;
}

// Pack any of the 24 sand collections into a 64-byte GPU record for HLSL
[[nodiscard]] inline SandCollectionGPU pack_sand_collection_for_gpu(const SandCollectionDesc& col) noexcept {
    Vec3 avg_rgb{0.0f, 0.0f, 0.0f};
    float avg_f0 = 0.0f, avg_rough = 0.0f, avg_metal = 0.0f, avg_glint = 0.0f;
    float avg_sss = 0.0f, bio_frac = 0.0f, nacre_w = 0.0f, avg_ior = 0.0f;

    for (std::uint8_t i = 0; i < col.component_count; ++i) {
        const float w = col.components[i].weight;
        const auto& sp = find_sand_species(col.components[i].kind);
        const auto syn = sand_species_optics(sp);

        avg_rgb = avg_rgb + syn.linear_albedo * w;
        avg_f0 += syn.dielectric_f0 * w;
        avg_rough += sp.base_roughness * w;
        avg_metal += syn.metallic * w;
        avg_glint += sp.glint_weight * 6.0e5f * w;
        avg_sss += sp.sss_distance_m * w;
        avg_ior += sp.refractive_index * w;
        if (sp.origin == SandGrainOrigin::BiogenicCreature) bio_frac += w;
        if (sp.nacre_thin_film_nm > 1.0f) nacre_w += w;
    }

    SandCollectionGPU gpu{};
    gpu.mean_albedo_rgb_f0[0] = clamp01(avg_rgb.x);
    gpu.mean_albedo_rgb_f0[1] = clamp01(avg_rgb.y);
    gpu.mean_albedo_rgb_f0[2] = clamp01(avg_rgb.z);
    gpu.mean_albedo_rgb_f0[3] = avg_f0;

    gpu.rough_metal_glint_sss[0] = avg_rough;
    gpu.rough_metal_glint_sss[1] = avg_metal;
    gpu.rough_metal_glint_sss[2] = avg_glint;
    gpu.rough_metal_glint_sss[3] = avg_sss;

    gpu.grain_sort_ripple[0] = col.mean_grain_mm;
    gpu.grain_sort_ripple[1] = col.sorting_sigma_phi;
    gpu.grain_sort_ripple[2] = col.ripple_wavelength_m;
    gpu.grain_sort_ripple[3] = col.ripple_amplitude_m;

    gpu.bio_placer_nacre_ior[0] = bio_frac;
    gpu.bio_placer_nacre_ior[1] = col.placer_striping;
    gpu.bio_placer_nacre_ior[2] = nacre_w;
    gpu.bio_placer_nacre_ior[3] = avg_ior;
    return gpu;
}

[[nodiscard]] inline SandSpeciesSetGPU pack_sand_species_for_gpu(const SandCollectionDesc& col) noexcept {
    SandSpeciesSetGPU g{};
    for (std::uint8_t i = 0; i < col.component_count; ++i) {
        const auto& sp = find_sand_species(col.components[i].kind);
        const auto syn = sand_species_optics(sp);
        const auto look = sand_grain_look(sp.kind);
        const auto put = [](float (&d)[4], float x, float y, float z, float w) { d[0] = x; d[1] = y; d[2] = z; d[3] = w; };
        put(g.rgb_weight[i], syn.linear_albedo.x, syn.linear_albedo.y, syn.linear_albedo.z, col.components[i].weight);
        put(g.rough_metal_form_glint[i], sp.base_roughness, syn.metallic, static_cast<float>(sp.bio_form), sp.glint_weight * 6.0e5f);
        put(g.film_sss_round_dense[i], sp.nacre_thin_film_nm, sp.sss_distance_m, sp.roundness, sp.density_g_cm3);
        put(g.spread_speck_ior[i], look.color_spread, look.speckle, sp.refractive_index, 0.0f);
    }
    g.info[0] = static_cast<float>(col.component_count);
    g.info[1] = col.wear;
    g.info[2] = static_cast<float>(col.id);
    return g;
}

} // namespace dve::geo
