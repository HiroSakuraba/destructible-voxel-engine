#pragma once

#include "geology_field.hpp"
#include "geology_weathering_destruction.hpp"
#include "mineral_assemblages.hpp"
#include "mineral_chemistry.hpp"
#include "mineral_habits.hpp"
#include "mineral_micro_optics.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace dve::geo {

constexpr std::size_t kMineralPresetCount = 90U;

struct MineralPresetDesc {
    std::uint16_t         id{0U};
    std::string_view      name{};
    std::string_view      formula{};
    RockCategory          category{RockCategory::Sedimentary};
    LithologyKind         lithology{LithologyKind::FissileShale};
    FractureStyle         fracture_style{FractureStyle::Tabular};
    MineralSurfacePattern pattern{MineralSurfacePattern::FissileShale};
    ElementalComposition  chemistry{};
    MineralMorphology     morphology{};
    float                 anisotropy{0.0f};
    float                 glint_density{0.0f};
    float                 thin_film_nm{0.0f};
    float                 thin_film_weight{0.0f};
    float                 sss_distance_m{0.0f};
};

// Packed 64-byte GPU-ready record (matches MineralPresetGPU in shaders/common/mineral_patterns_3d.hlsli)
struct alignas(16) MineralPresetGPU {
    float albedo_rgb_f0[4];         // xyz = chemistry-synthesized linear RGB, w = dielectric F0
    float rough_metal_aniso_sss[4]; // x = roughness, y = metallic, z = anisotropy, w = sss_distance_m
    float glint_film[4];            // x = glint_density, y = thin_film_nm, z = thin_film_ior, w = thin_film_weight
    float grain_pattern_mohs_cleav[4]; // x = grain_size_mm, y = pattern_id, z = mohs_hardness, w = cleavage_anisotropy
};

namespace detail {

// Compact helpers to keep all 90 physically grounded entries readable and warning-free
constexpr ElementalComposition make_chem(
    float host, float fe2, float fe3, float fe3_yel, float ivct_fe, float ivct_ti,
    float cu2, float cu_blue, float cr3, float mn2, float mn3, float s3, float org_c) noexcept {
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
    c.s_ultramarine = s3;
    c.organic_carbon = org_c;
    return c;
}

constexpr ElementalComposition make_metal(float metallic, Vec3 f0) noexcept {
    ElementalComposition c{};
    c.metallic = metallic;
    c.band_gap_ev = 0.2f;
    c.conductor_f0 = f0;
    return c;
}

constexpr ElementalComposition make_semiconductor(float band_gap_ev) noexcept {
    ElementalComposition c{};
    c.metallic = 0.0f;
    c.band_gap_ev = band_gap_ev;
    return c;
}

constexpr MineralMorphology make_morph(
    CrystalSystem sys, CrystalHabit hab, CleavageType clv, LusterKind lus, OpticalPhenomenon opt,
    float mohs, float density, float ior, float grain_mm, float clv_aniso) noexcept {
    return {sys, hab, clv, lus, opt, mohs, density, ior, grain_mm, clv_aniso};
}

} // namespace detail

// ============================================================================
// 90 Physically Parameterized Rock & Mineral Presets
// 18 Sedimentary + 18 Igneous + 16 Metamorphic + 14 Rock-Forming Silicates
// + 12 Accessory/Carbonates/Halides/Sulfates + 12 Ores/Sulfides/Oxides/Metals
// ============================================================================
[[nodiscard]] inline const std::array<MineralPresetDesc, kMineralPresetCount>& mineral_presets() noexcept {
    using CS = CrystalSystem;
    using CH = CrystalHabit;
    using CL = CleavageType;
    using LK = LusterKind;
    using OP = OpticalPhenomenon;
    using RC = RockCategory;
    using LT = LithologyKind;
    using FS = FractureStyle;
    using MP = MineralSurfacePattern;
    using detail::make_chem;
    using detail::make_metal;
    using detail::make_semiconductor;
    using detail::make_morph;

    static const std::array<MineralPresetDesc, kMineralPresetCount> kPresets = {{
        // ==================== 1. SEDIMENTARY ROCKS (0..17) ====================
        {0, "Black Organic Shale", "Al2Si2O5(OH)4 + C (kerogen)", RC::Sedimentary, LT::FissileShale, FS::Tabular, MP::FissileShale,
         make_chem(0.55f, 0.0f, 0.0f, 0.0f, 0.15f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.85f),
         make_morph(CS::Monoclinic, CH::Lamellar, CL::FissileBedding, LK::Earthy, OP::None, 2.5f, 2.45f, 1.56f, 0.05f, 0.85f),
         0.50f, 0.0f, 0.0f, 0.0f, 0.0f},

        {1, "Grey Fissile Shale", "Illite + SiO2 + Fe2+/Fe3+", RC::Sedimentary, LT::FissileShale, FS::Tabular, MP::FissileShale,
         make_chem(0.62f, 0.05f, 0.0f, 0.0f, 0.32f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.20f),
         make_morph(CS::Monoclinic, CH::Lamellar, CL::FissileBedding, LK::Earthy, OP::None, 3.0f, 2.55f, 1.56f, 0.06f, 0.82f),
         0.55f, 0.0f, 0.0f, 0.0f, 0.0f},

        {2, "Red Ferruginous Shale", "Illite + Fe2O3 (hematite)", RC::Sedimentary, LT::FissileShale, FS::Tabular, MP::FissileShale,
         make_chem(0.65f, 0.0f, 0.65f, 0.12f, 0.05f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.05f),
         make_morph(CS::Monoclinic, CH::Lamellar, CL::FissileBedding, LK::Earthy, OP::None, 3.0f, 2.62f, 1.58f, 0.06f, 0.80f),
         0.48f, 0.0f, 0.0f, 0.0f, 0.0f},

        {3, "Oil Shale (Marlstone)", "CaCO3 + Kerogen + Clay", RC::Sedimentary, LT::FissileShale, FS::Tabular, MP::FissileShale,
         make_chem(0.58f, 0.0f, 0.18f, 0.65f, 0.10f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.55f),
         make_morph(CS::Monoclinic, CH::Lamellar, CL::FissileBedding, LK::Waxy, OP::None, 2.5f, 2.20f, 1.55f, 0.08f, 0.78f),
         0.40f, 0.0f, 0.0f, 0.0f, 0.0f},

        {4, "Green Glauconitic Shale", "(K,Na)(Fe3+,Al,Mg)2(Si,Al)4O10(OH)2", RC::Sedimentary, LT::FissileShale, FS::Tabular, MP::FissileShale,
         make_chem(0.60f, 0.72f, 0.05f, 0.5f, 0.12f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.05f),
         make_morph(CS::Monoclinic, CH::Lamellar, CL::FissileBedding, LK::Earthy, OP::None, 2.8f, 2.58f, 1.59f, 0.08f, 0.75f),
         0.42f, 0.0f, 0.0f, 0.0f, 0.0f},

        {5, "Buff Siltstone", "SiO2 + Clay + FeO(OH)", RC::Sedimentary, LT::RedSandstone, FS::Tabular, MP::FissileShale,
         make_chem(0.76f, 0.0f, 0.35f, 0.80f, 0.04f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Granular, CL::FissileBedding, LK::Earthy, OP::None, 4.5f, 2.52f, 1.54f, 0.12f, 0.55f),
         0.20f, 0.0f, 0.0f, 0.0f, 0.0f},

        {6, "Red Navajo Sandstone", "SiO2 + Fe2O3 grain coatings", RC::Sedimentary, LT::RedSandstone, FS::Tabular, MP::FissileShale,
         make_chem(0.78f, 0.0f, 0.78f, 0.22f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Granular, CL::FissileBedding, LK::Earthy, OP::None, 6.2f, 2.42f, 1.54f, 0.45f, 0.45f),
         0.10f, 2.5e4f, 0.0f, 0.0f, 0.0f},

        {7, "Buff Quartz Arenite", "SiO2 (>95%) + trace FeO(OH)", RC::Sedimentary, LT::RedSandstone, FS::Tabular, MP::FissileShale,
         make_chem(0.84f, 0.0f, 0.24f, 0.85f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Granular, CL::FissileBedding, LK::Earthy, OP::None, 6.5f, 2.48f, 1.54f, 0.50f, 0.35f),
         0.08f, 3.5e4f, 0.0f, 0.0f, 0.0f},

        {8, "Pink Arkose Sandstone", "SiO2 + KAlSi3O8 (>25%) + Mn2+", RC::Sedimentary, LT::RedSandstone, FS::Tabular, MP::GraniteVoronoi,
         make_chem(0.78f, 0.0f, 0.22f, 0.25f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.45f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Granular, CL::FissileBedding, LK::Earthy, OP::None, 6.0f, 2.52f, 1.53f, 1.20f, 0.30f),
         0.0f, 2.0e4f, 0.0f, 0.0f, 0.0f},

        {9, "Green Glauconite Sandstone", "SiO2 + Glauconite (Fe2+/Fe3+)", RC::Sedimentary, LT::RedSandstone, FS::Tabular, MP::FissileShale,
         make_chem(0.68f, 0.80f, 0.12f, 0.55f, 0.08f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Granular, CL::FissileBedding, LK::Earthy, OP::None, 5.5f, 2.50f, 1.56f, 0.40f, 0.35f),
         0.0f, 0.0f, 0.0f, 0.0f, 0.0f},

        {10, "Dark Greywacke", "SiO2 + Lithics + Chlorite + Clay", RC::Sedimentary, LT::RedSandstone, FS::Tabular, MP::GraniteVoronoi,
         make_chem(0.56f, 0.22f, 0.0f, 0.0f, 0.38f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.18f),
         make_morph(CS::Trigonal, CH::Granular, CL::NoneConchoidal, LK::Earthy, OP::None, 5.8f, 2.64f, 1.55f, 0.80f, 0.25f),
         0.0f, 1.5e4f, 0.0f, 0.0f, 0.0f},

        {11, "Karst Micritic Limestone", "CaCO3 (>90%)", RC::Sedimentary, LT::KarstLimestone, FS::Tabular, MP::CalciteCleavage,
         make_chem(0.80f, 0.0f, 0.08f, 0.75f, 0.06f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.04f),
         make_morph(CS::Trigonal, CH::Massive, CL::Rhombohedral3Plane, LK::Earthy, OP::None, 3.2f, 2.68f, 1.66f, 0.05f, 0.45f),
         0.0f, 0.0f, 0.0f, 0.0f, 0.0f},

        {12, "Oolitic Limestone", "CaCO3 concentric ooids", RC::Sedimentary, LT::KarstLimestone, FS::Tabular, MP::CalciteCleavage,
         make_chem(0.84f, 0.0f, 0.14f, 0.85f, 0.02f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Oolitic, CL::Rhombohedral3Plane, LK::Earthy, OP::None, 3.5f, 2.55f, 1.66f, 0.85f, 0.35f),
         0.0f, 0.0f, 0.0f, 0.0f, 0.0f},

        {13, "White Chalk", "CaCO3 (coccolithophores)", RC::Sedimentary, LT::KarstLimestone, FS::Tabular, MP::CalciteCleavage,
         make_chem(0.90f, 0.0f, 0.02f, 0.80f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Massive, CL::NoneConchoidal, LK::Earthy, OP::None, 1.8f, 2.10f, 1.60f, 0.02f, 0.15f),
         0.0f, 0.0f, 0.0f, 0.0f, 0.0f},

        {14, "Banded Travertine", "CaCO3 (hydrothermal) + FeO(OH)", RC::Sedimentary, LT::KarstLimestone, FS::Tabular, MP::FissileShale,
         make_chem(0.84f, 0.0f, 0.22f, 0.78f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.05f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Banded, CL::FissileBedding, LK::Waxy, OP::SubsurfaceGlow, 3.5f, 2.50f, 1.66f, 0.35f, 0.50f),
         0.15f, 0.0f, 0.0f, 0.0f, 0.006f},

        {15, "Dolostone (Dolomite)", "CaMg(CO3)2 + trace Fe2+/Mn2+", RC::Sedimentary, LT::Dolomite, FS::Tabular, MP::CalciteCleavage,
         make_chem(0.76f, 0.0f, 0.12f, 0.55f, 0.08f, 0.0f, 0.0f, 0.0f, 0.0f, 0.15f, 0.0f, 0.0f, 0.02f),
         make_morph(CS::Trigonal, CH::Rhombohedral, CL::Rhombohedral3Plane, LK::Pearly, OP::None, 3.8f, 2.85f, 1.68f, 0.60f, 0.50f),
         0.0f, 2.0e4f, 0.0f, 0.0f, 0.0f},

        {16, "Banded Iron Formation", "Fe2O3 (hematite) + SiO2 (jasper) + Fe3O4", RC::Sedimentary, LT::RedSandstone, FS::Tabular, MP::FissileShale,
         make_chem(0.66f, 0.0f, 0.92f, 0.05f, 0.25f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Banded, CL::FissileBedding, LK::Submetallic, OP::None, 6.5f, 3.85f, 1.95f, 0.15f, 0.62f),
         0.25f, 4.0e4f, 0.0f, 0.0f, 0.0f},

        {17, "Red Jasper (Chert)", "SiO2 microcrystalline + Fe2O3", RC::Sedimentary, LT::Quartzite, FS::Polyhedral, MP::HydrothermalVein,
         make_chem(0.74f, 0.0f, 0.88f, 0.08f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Conchoidal, CL::NoneConchoidal, LK::Waxy, OP::None, 7.0f, 2.65f, 1.54f, 0.02f, 0.05f),
         0.0f, 0.0f, 0.0f, 0.0f, 0.002f},

        // ==================== 2. IGNEOUS ROCKS (18..35) ====================
        {18, "Pink Biotite Granite", "SiO2 + KAlSi3O8 + NaAlSi3O8 + Biotite", RC::Igneous, LT::Granite, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.76f, 0.0f, 0.16f, 0.20f, 0.08f, 0.0f, 0.0f, 0.0f, 0.0f, 0.35f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Granular, CL::Prismatic2Plane90, LK::Vitreous, OP::MicaGlints, 6.5f, 2.67f, 1.54f, 5.5f, 0.25f),
         0.0f, 1.8e5f, 0.0f, 0.0f, 0.005f},

        {19, "Grey Hornblende Granite", "SiO2 + Plagioclase + Hornblende + Biotite", RC::Igneous, LT::Granite, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.74f, 0.08f, 0.0f, 0.0f, 0.22f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.05f),
         make_morph(CS::Monoclinic, CH::Granular, CL::Prismatic2Plane90, LK::Vitreous, OP::MicaGlints, 6.5f, 2.69f, 1.55f, 4.5f, 0.25f),
         0.0f, 2.1e5f, 0.0f, 0.0f, 0.004f},

        {20, "Coarse Pegmatite", "SiO2 + KAlSi3O8 + Muscovite (giant crystals)", RC::Igneous, LT::Pegmatite, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.84f, 0.0f, 0.06f, 0.30f, 0.02f, 0.0f, 0.0f, 0.0f, 0.0f, 0.18f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Porphyritic, CL::Prismatic2Plane90, LK::Pearly, OP::MicaGlints, 6.2f, 2.63f, 1.54f, 22.0f, 0.35f),
         0.10f, 3.2e5f, 0.0f, 0.0f, 0.008f},

        {21, "Rapakivi Granite", "KAlSi3O8 ovoids rimmed by Na-Plagioclase", RC::Igneous, LT::Granite, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.74f, 0.0f, 0.42f, 0.18f, 0.12f, 0.0f, 0.0f, 0.0f, 0.0f, 0.25f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Porphyritic, CL::Prismatic2Plane90, LK::Vitreous, OP::MicaGlints, 6.2f, 2.66f, 1.54f, 14.0f, 0.22f),
         0.0f, 1.5e5f, 0.0f, 0.0f, 0.004f},

        {22, "Granodiorite", "Plagioclase + SiO2 + Biotite + Hornblende", RC::Igneous, LT::Granite, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.70f, 0.12f, 0.0f, 0.0f, 0.28f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.05f),
         make_morph(CS::Triclinic, CH::Granular, CL::Prismatic2Plane90, LK::Vitreous, OP::MicaGlints, 6.4f, 2.74f, 1.56f, 4.0f, 0.22f),
         0.0f, 1.9e5f, 0.0f, 0.0f, 0.0f},

        {23, "Diorite (Salt & Pepper)", "Na-Ca Plagioclase + Hornblende", RC::Igneous, LT::Granite, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.64f, 0.18f, 0.0f, 0.0f, 0.42f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.08f),
         make_morph(CS::Monoclinic, CH::Granular, CL::Prismatic2Plane56, LK::Vitreous, OP::MicaGlints, 6.2f, 2.85f, 1.59f, 3.8f, 0.28f),
         0.0f, 1.4e5f, 0.0f, 0.0f, 0.0f},

        {24, "Coarse Gabbro", "Ca-Plagioclase + Augite Pyroxene + Fe-Ti Oxide", RC::Igneous, LT::ColumnarBasalt, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.48f, 0.28f, 0.0f, 0.0f, 0.62f, 0.12f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.05f),
         make_morph(CS::Monoclinic, CH::Granular, CL::Prismatic2Plane90, LK::Vitreous, OP::MicaGlints, 6.3f, 3.00f, 1.64f, 5.0f, 0.25f),
         0.0f, 1.1e5f, 0.0f, 0.0f, 0.0f},

        {25, "Labradorite Anorthosite", "(Ca,Na)(Al,Si)4O8 (>90% Plagioclase)", RC::Igneous, LT::LabradoriteAnorthosite, FS::Polyhedral, MP::LabradoriteTwin,
         make_chem(0.50f, 0.05f, 0.0f, 0.0f, 0.48f, 0.22f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.05f),
         make_morph(CS::Triclinic, CH::Granular, CL::Prismatic2Plane90, LK::Vitreous, OP::Labradorescence, 6.2f, 2.72f, 1.56f, 8.0f, 0.42f),
         0.10f, 8.0e4f, 430.0f, 0.78f, 0.0f},

        {26, "Dunite (Olivine Rock)", "(Mg,Fe)2SiO4 (>90% Forsterite)", RC::Igneous, LT::Granite, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.72f, 0.88f, 0.0f, 0.0f, 0.04f, 0.0f, 0.0f, 0.0f, 0.08f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Orthorhombic, CH::Granular, CL::NoneConchoidal, LK::Vitreous, OP::SubsurfaceGlow, 6.8f, 3.30f, 1.67f, 2.5f, 0.12f),
         0.0f, 6.0e4f, 0.0f, 0.0f, 0.005f},

        {27, "Peridotite (Lherzolite)", "Olivine + Orthopyroxene + Cr-Diopside", RC::Igneous, LT::Granite, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.64f, 0.82f, 0.0f, 0.0f, 0.18f, 0.0f, 0.0f, 0.0f, 0.22f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Orthorhombic, CH::Granular, CL::Prismatic2Plane90, LK::Vitreous, OP::None, 6.6f, 3.32f, 1.68f, 3.5f, 0.18f),
         0.0f, 5.0e4f, 0.0f, 0.0f, 0.003f},

        {28, "Alkali Syenite", "KAlSi3O8 + Na-Plagioclase (quartz-poor)", RC::Igneous, LT::Granite, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.76f, 0.0f, 0.28f, 0.15f, 0.08f, 0.0f, 0.0f, 0.0f, 0.0f, 0.30f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Granular, CL::Prismatic2Plane90, LK::Vitreous, OP::None, 6.1f, 2.68f, 1.53f, 4.5f, 0.30f),
         0.0f, 9.0e4f, 0.0f, 0.0f, 0.0f},

        {29, "Columnar Tholeiitic Basalt", "Ca-Plagioclase + Augite + Fe3O4", RC::Igneous, LT::ColumnarBasalt, FS::Prismatic, MP::ColumnarBasalt,
         make_chem(0.42f, 0.16f, 0.0f, 0.0f, 0.72f, 0.08f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.05f),
         make_morph(CS::Hexagonal, CH::Columnar, CL::Prismatic2Plane90, LK::Earthy, OP::None, 6.0f, 2.95f, 1.62f, 0.35f, 0.72f),
         0.0f, 4.0e4f, 0.0f, 0.0f, 0.0f},

        {30, "Vesicular Scoria Basalt", "Basaltic glass + Fe2O3 oxidation + vesicles", RC::Igneous, LT::VesicularBasalt, FS::Prismatic, MP::ColumnarBasalt,
         make_chem(0.45f, 0.05f, 0.45f, 0.10f, 0.55f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.05f),
         make_morph(CS::Amorphous, CH::Vesicular, CL::NoneConchoidal, LK::Earthy, OP::None, 5.2f, 2.25f, 1.58f, 0.20f, 0.15f),
         0.0f, 0.0f, 0.0f, 0.0f, 0.0f},

        {31, "Pahoehoe Ropy Basalt", "Glassy basaltic crust + Fe2+/Fe3+", RC::Igneous, LT::ColumnarBasalt, FS::Prismatic, MP::ColumnarBasalt,
         make_chem(0.40f, 0.10f, 0.0f, 0.0f, 0.78f, 0.10f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.10f),
         make_morph(CS::Amorphous, CH::Banded, CL::NoneConchoidal, LK::Resinous, OP::IridescentTarnish, 5.8f, 2.85f, 1.60f, 0.15f, 0.25f),
         0.30f, 3.0e4f, 310.0f, 0.22f, 0.0f},

        {32, "Andesite Porphyry", "Plagioclase phenocrysts + Hornblende matrix", RC::Igneous, LT::Granite, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.60f, 0.12f, 0.0f, 0.0f, 0.36f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.04f),
         make_morph(CS::Triclinic, CH::Porphyritic, CL::Prismatic2Plane90, LK::Earthy, OP::None, 6.0f, 2.75f, 1.57f, 1.8f, 0.20f),
         0.0f, 3.0e4f, 0.0f, 0.0f, 0.0f},

        {33, "Flow-Banded Rhyolite", "SiO2 + K-Feldspar felsic lava + Fe2O3", RC::Igneous, LT::RedSandstone, FS::Polyhedral, MP::FissileShale,
         make_chem(0.80f, 0.0f, 0.22f, 0.25f, 0.05f, 0.0f, 0.0f, 0.0f, 0.0f, 0.22f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Banded, CL::NoneConchoidal, LK::Waxy, OP::None, 6.5f, 2.50f, 1.52f, 0.12f, 0.30f),
         0.20f, 0.0f, 0.0f, 0.0f, 0.0f},

        {34, "Black Obsidian", "SiO2 (>70% volcanic glass) + Fe3O4 nanolites", RC::Igneous, LT::Quartzite, FS::Polyhedral, MP::HydrothermalVein,
         make_chem(0.30f, 0.0f, 0.0f, 0.0f, 0.65f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.65f),
         make_morph(CS::Amorphous, CH::Conchoidal, CL::NoneConchoidal, LK::Vitreous, OP::None, 5.5f, 2.40f, 1.49f, 0.01f, 0.02f),
         0.0f, 0.0f, 0.0f, 0.0f, 0.0f},

        {35, "Mahogany Obsidian", "SiO2 volcanic glass + Fe2O3 hematite swirls", RC::Igneous, LT::Quartzite, FS::Polyhedral, MP::HydrothermalVein,
         make_chem(0.48f, 0.0f, 0.65f, 0.08f, 0.35f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.20f),
         make_morph(CS::Amorphous, CH::Conchoidal, CL::NoneConchoidal, LK::Vitreous, OP::None, 5.5f, 2.42f, 1.50f, 0.02f, 0.02f),
         0.0f, 0.0f, 0.0f, 0.0f, 0.0f},

        // ==================== 3. METAMORPHIC ROCKS (36..51) ====================
        {36, "Blue-Grey Roofing Slate", "Muscovite + Quartz + Chlorite + Fe2+/Fe3+", RC::Metamorphic, LT::Slate, FS::Sheared, MP::FissileShale,
         make_chem(0.58f, 0.08f, 0.0f, 0.0f, 0.46f, 0.14f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.12f),
         make_morph(CS::Monoclinic, CH::Lamellar, CL::FissileBedding, LK::Silky, OP::None, 3.8f, 2.75f, 1.58f, 0.04f, 0.90f),
         0.60f, 4.0e4f, 0.0f, 0.0f, 0.0f},

        {37, "Green Chlorite Slate", "(Mg,Fe)5Al(Si3Al)O10(OH)8 + SiO2", RC::Metamorphic, LT::Slate, FS::Sheared, MP::FissileShale,
         make_chem(0.62f, 0.78f, 0.0f, 0.0f, 0.18f, 0.0f, 0.0f, 0.0f, 0.05f, 0.0f, 0.0f, 0.0f, 0.04f),
         make_morph(CS::Monoclinic, CH::Lamellar, CL::FissileBedding, LK::Silky, OP::None, 3.6f, 2.76f, 1.59f, 0.05f, 0.88f),
         0.58f, 4.5e4f, 0.0f, 0.0f, 0.0f},

        {38, "Red Hematite Slate", "Muscovite + Quartz + Fe2O3", RC::Metamorphic, LT::Slate, FS::Sheared, MP::FissileShale,
         make_chem(0.64f, 0.0f, 0.72f, 0.08f, 0.12f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.04f),
         make_morph(CS::Monoclinic, CH::Lamellar, CL::FissileBedding, LK::Silky, OP::None, 3.8f, 2.78f, 1.60f, 0.05f, 0.88f),
         0.55f, 3.5e4f, 0.0f, 0.0f, 0.0f},

        {39, "Silvery Phyllite", "Fine Sericite Mica + Quartz (crenulated)", RC::Metamorphic, LT::Phyllite, FS::Sheared, MP::MicaSchist,
         make_chem(0.76f, 0.04f, 0.0f, 0.0f, 0.18f, 0.04f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.05f),
         make_morph(CS::Monoclinic, CH::Foliated, CL::FissileBedding, LK::Silky, OP::MicaGlints, 3.5f, 2.74f, 1.58f, 0.20f, 0.88f),
         0.72f, 3.5e5f, 340.0f, 0.25f, 0.0f},

        {40, "Muscovite Mica Schist", "KAl2(AlSi3O10)(OH)2 + SiO2", RC::Metamorphic, LT::MicaSchist, FS::Sheared, MP::MicaSchist,
         make_chem(0.80f, 0.0f, 0.06f, 0.65f, 0.08f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.02f),
         make_morph(CS::Monoclinic, CH::Foliated, CL::Basal1Plane, LK::Pearly, OP::MicaGlints, 3.2f, 2.80f, 1.58f, 2.8f, 0.92f),
         0.45f, 5.2e5f, 390.0f, 0.38f, 0.0f},

        {41, "Biotite-Garnet Schist", "K(Mg,Fe)3AlSi3O10(OH)2 + Fe3Al2(SiO4)3", RC::Metamorphic, LT::MicaSchist, FS::Sheared, MP::MicaSchist,
         make_chem(0.52f, 0.15f, 0.14f, 0.15f, 0.56f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.10f),
         make_morph(CS::Monoclinic, CH::Foliated, CL::Basal1Plane, LK::Pearly, OP::MicaGlints, 4.2f, 2.95f, 1.63f, 3.2f, 0.88f),
         0.40f, 4.8e5f, 0.0f, 0.0f, 0.0f},

        {42, "Fuchsite (Cr-Mica) Schist", "K(Al,Cr)2(AlSi3O10)(OH)2", RC::Metamorphic, LT::MicaSchist, FS::Sheared, MP::MicaSchist,
         make_chem(0.76f, 0.12f, 0.0f, 0.0f, 0.04f, 0.0f, 0.0f, 0.0f, 0.72f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Foliated, CL::Basal1Plane, LK::Pearly, OP::MicaGlints, 3.0f, 2.82f, 1.59f, 2.4f, 0.90f),
         0.42f, 5.0e5f, 460.0f, 0.32f, 0.0f},

        {43, "Glaucophane Blueschist", "Na2(Mg,Fe)3Al2Si8O22(OH)2", RC::Metamorphic, LT::MicaSchist, FS::Sheared, MP::MicaSchist,
         make_chem(0.62f, 0.12f, 0.0f, 0.0f, 0.25f, 0.65f, 0.0f, 0.0f, 0.0f, 0.0f, 0.12f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Foliated, CL::Prismatic2Plane56, LK::Silky, OP::MicaGlints, 5.5f, 3.08f, 1.63f, 2.2f, 0.78f),
         0.50f, 2.2e5f, 0.0f, 0.0f, 0.0f},

        {44, "Actinolite Greenschist", "Ca2(Mg,Fe)5Si8O22(OH)2 + Epidote + Chlorite", RC::Metamorphic, LT::MicaSchist, FS::Sheared, MP::MicaSchist,
         make_chem(0.64f, 0.85f, 0.0f, 0.0f, 0.12f, 0.0f, 0.0f, 0.0f, 0.15f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Acicular, CL::Prismatic2Plane56, LK::Silky, OP::MicaGlints, 5.2f, 3.00f, 1.64f, 2.0f, 0.76f),
         0.52f, 2.0e5f, 0.0f, 0.0f, 0.0f},

        {45, "Banded Orthogneiss", "Quartz-Feldspar leucosome + Biotite melanosome", RC::Metamorphic, LT::Gneiss, FS::Sheared, MP::FissileShale,
         make_chem(0.70f, 0.06f, 0.08f, 0.25f, 0.24f, 0.0f, 0.0f, 0.0f, 0.0f, 0.10f, 0.0f, 0.0f, 0.06f),
         make_morph(CS::Monoclinic, CH::Banded, CL::FissileBedding, LK::Vitreous, OP::MicaGlints, 6.4f, 2.75f, 1.56f, 3.5f, 0.62f),
         0.35f, 1.8e5f, 0.0f, 0.0f, 0.0f},

        {46, "Swirled Migmatite", "Partial-melt Granitic + Biotite Gneiss", RC::Metamorphic, LT::Gneiss, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.72f, 0.05f, 0.12f, 0.20f, 0.22f, 0.0f, 0.0f, 0.0f, 0.0f, 0.22f, 0.0f, 0.0f, 0.05f),
         make_morph(CS::Monoclinic, CH::Banded, CL::Prismatic2Plane90, LK::Vitreous, OP::MicaGlints, 6.5f, 2.72f, 1.55f, 5.0f, 0.45f),
         0.20f, 2.0e5f, 0.0f, 0.0f, 0.004f},

        {47, "White Carrara Marble", "CaCO3 recrystallized mosaic", RC::Metamorphic, LT::KarstLimestone, FS::Polyhedral, MP::CalciteCleavage,
         make_chem(0.90f, 0.0f, 0.0f, 0.0f, 0.03f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.02f),
         make_morph(CS::Trigonal, CH::Granular, CL::Rhombohedral3Plane, LK::Vitreous, OP::SubsurfaceGlow, 3.5f, 2.71f, 1.66f, 1.2f, 0.30f),
         0.0f, 4.5e4f, 0.0f, 0.0f, 0.014f},

        {48, "Verde Antico Serpentine", "Mg3Si2O5(OH)4 + CaCO3 veins + Cr3+", RC::Metamorphic, LT::KarstLimestone, FS::Sheared, MP::HydrothermalVein,
         make_chem(0.60f, 0.72f, 0.0f, 0.0f, 0.16f, 0.0f, 0.0f, 0.0f, 0.38f, 0.0f, 0.0f, 0.0f, 0.05f),
         make_morph(CS::Monoclinic, CH::Fibrous, CL::Basal1Plane, LK::Waxy, OP::SubsurfaceGlow, 3.5f, 2.58f, 1.56f, 0.8f, 0.55f),
         0.35f, 0.0f, 0.0f, 0.0f, 0.008f},

        {49, "Rose Quartzite", "SiO2 fused + Mn2+/Ti4+ trace", RC::Metamorphic, LT::Quartzite, FS::Polyhedral, MP::HydrothermalVein,
         make_chem(0.84f, 0.0f, 0.05f, 0.20f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.42f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Granular, CL::NoneConchoidal, LK::Vitreous, OP::SubsurfaceGlow, 7.0f, 2.65f, 1.54f, 0.9f, 0.08f),
         0.0f, 6.0e4f, 0.0f, 0.0f, 0.008f},

        {50, "Green Aventurine Quartzite", "SiO2 + Fuchsite Cr-mica spangles", RC::Metamorphic, LT::Quartzite, FS::Polyhedral, MP::MicaSchist,
         make_chem(0.76f, 0.15f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.62f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Granular, CL::NoneConchoidal, LK::Vitreous, OP::Aventurescence, 7.0f, 2.66f, 1.55f, 1.0f, 0.10f),
         0.0f, 3.2e5f, 490.0f, 0.20f, 0.010f},

        {51, "Eclogite (Omphacite-Garnet)", "(Ca,Na)(Mg,Fe,Al)Si2O6 + Pyrope-Almandine", RC::Metamorphic, LT::Granite, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.62f, 0.65f, 0.25f, 0.05f, 0.08f, 0.0f, 0.0f, 0.0f, 0.25f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Granular, CL::Prismatic2Plane90, LK::Vitreous, OP::None, 7.0f, 3.45f, 1.72f, 4.0f, 0.18f),
         0.0f, 7.0e4f, 0.0f, 0.0f, 0.0f},

        // ==================== 4. ROCK-FORMING SILICATES (52..65) ====================
        {52, "Milky Vein Quartz", "SiO2 + microscopic fluid inclusions", RC::RockFormingSilicate, LT::VeinQuartz, FS::Polyhedral, MP::HydrothermalVein,
         make_chem(0.90f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Drusy, CL::NoneConchoidal, LK::Vitreous, OP::SubsurfaceGlow, 7.0f, 2.65f, 1.544f, 6.0f, 0.05f),
         0.0f, 7.0e4f, 0.0f, 0.0f, 0.015f},

        {53, "Smoky Quartz", "SiO2 + [AlO4]0 radiation hole center", RC::RockFormingSilicate, LT::VeinQuartz, FS::Polyhedral, MP::HydrothermalVein,
         make_chem(0.62f, 0.0f, 0.18f, 0.60f, 0.25f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.35f),
         make_morph(CS::Trigonal, CH::Prismatic, CL::NoneConchoidal, LK::Vitreous, OP::SubsurfaceGlow, 7.0f, 2.65f, 1.544f, 12.0f, 0.05f),
         0.0f, 4.0e4f, 0.0f, 0.0f, 0.018f},

        {54, "Amethyst Quartz", "SiO2 + Fe4+ irradiated color center", RC::RockFormingSilicate, LT::VeinQuartz, FS::Polyhedral, MP::HydrothermalVein,
         make_chem(0.80f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.85f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Drusy, CL::NoneConchoidal, LK::Vitreous, OP::SubsurfaceGlow, 7.0f, 2.65f, 1.544f, 10.0f, 0.05f),
         0.0f, 8.5e4f, 0.0f, 0.0f, 0.016f},

        {55, "Citrine Quartz", "SiO2 + colloidal Fe3+ hydroxide", RC::RockFormingSilicate, LT::VeinQuartz, FS::Polyhedral, MP::HydrothermalVein,
         make_chem(0.86f, 0.0f, 0.65f, 0.92f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Prismatic, CL::NoneConchoidal, LK::Vitreous, OP::SubsurfaceGlow, 7.0f, 2.65f, 1.544f, 10.0f, 0.05f),
         0.0f, 5.0e4f, 0.0f, 0.0f, 0.018f},

        {56, "Rose Quartz", "SiO2 + Dumortierite / Mn2+-Ti4+ trace", RC::RockFormingSilicate, LT::VeinQuartz, FS::Polyhedral, MP::HydrothermalVein,
         make_chem(0.86f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.58f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Massive, CL::NoneConchoidal, LK::Vitreous, OP::SubsurfaceGlow, 7.0f, 2.65f, 1.544f, 8.0f, 0.05f),
         0.0f, 3.0e4f, 0.0f, 0.0f, 0.020f},

        {57, "Tiger's Eye Quartz", "SiO2 pseudomorph after FeO(OH) crocidolite", RC::RockFormingSilicate, LT::VeinQuartz, FS::Sheared, MP::FissileShale,
         make_chem(0.76f, 0.0f, 0.72f, 0.82f, 0.14f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.08f),
         make_morph(CS::Trigonal, CH::Fibrous, CL::NoneConchoidal, LK::Silky, OP::Chatoyancy, 7.0f, 2.68f, 1.544f, 0.5f, 0.65f),
         0.88f, 1.2e5f, 540.0f, 0.25f, 0.004f},

        {58, "Pink Orthoclase Feldspar", "KAlSi3O8 + Fe3+ / Mn2+ trace", RC::RockFormingSilicate, LT::Pegmatite, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.82f, 0.0f, 0.18f, 0.22f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.40f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Prismatic, CL::Prismatic2Plane90, LK::Vitreous, OP::None, 6.0f, 2.56f, 1.522f, 12.0f, 0.55f),
         0.15f, 4.0e4f, 0.0f, 0.0f, 0.004f},

        {59, "Amazonite Microcline", "KAlSi3O8 + Pb2+/H2O + Cu2+ trace", RC::RockFormingSilicate, LT::Pegmatite, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.80f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.58f, 0.42f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Triclinic, CH::Prismatic, CL::Prismatic2Plane90, LK::Vitreous, OP::None, 6.2f, 2.56f, 1.522f, 10.0f, 0.55f),
         0.18f, 4.5e4f, 0.0f, 0.0f, 0.005f},

        {60, "Adularescent Moonstone", "(Na,K)AlSi3O8 exsolution lamellae", RC::RockFormingSilicate, LT::LabradoriteAnorthosite, FS::Polyhedral, MP::LabradoriteTwin,
         make_chem(0.86f, 0.0f, 0.0f, 0.0f, 0.0f, 0.08f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Lamellar, CL::Prismatic2Plane90, LK::Pearly, OP::Adularescence, 6.2f, 2.58f, 1.525f, 6.0f, 0.52f),
         0.20f, 0.0f, 380.0f, 0.72f, 0.016f},

        {61, "Schiller Labradorite", "(Ca,Na)(Al,Si)4O8 (An50-An70 Boggild)", RC::RockFormingSilicate, LT::LabradoriteAnorthosite, FS::Polyhedral, MP::LabradoriteTwin,
         make_chem(0.42f, 0.04f, 0.0f, 0.0f, 0.52f, 0.24f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.05f),
         make_morph(CS::Triclinic, CH::Lamellar, CL::Prismatic2Plane90, LK::Vitreous, OP::Labradorescence, 6.2f, 2.70f, 1.565f, 9.0f, 0.55f),
         0.12f, 6.0e4f, 465.0f, 0.94f, 0.0f},

        {62, "Muscovite Sheet Mica", "KAl2(AlSi3O10)(OH)2", RC::RockFormingSilicate, LT::MicaSchist, FS::Sheared, MP::MicaSchist,
         make_chem(0.84f, 0.0f, 0.08f, 0.72f, 0.04f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Lamellar, CL::Basal1Plane, LK::Pearly, OP::MicaGlints, 2.5f, 2.82f, 1.582f, 6.0f, 0.96f),
         0.35f, 6.0e5f, 360.0f, 0.45f, 0.004f},

        {63, "Biotite Black Mica", "K(Mg,Fe)3(AlSi3O10)(OH,F)2", RC::RockFormingSilicate, LT::MicaSchist, FS::Sheared, MP::MicaSchist,
         make_chem(0.45f, 0.20f, 0.0f, 0.0f, 0.78f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.15f),
         make_morph(CS::Monoclinic, CH::Lamellar, CL::Basal1Plane, LK::Pearly, OP::MicaGlints, 2.8f, 3.09f, 1.620f, 5.0f, 0.96f),
         0.35f, 5.5e5f, 0.0f, 0.0f, 0.0f},

        {64, "Lepidolite (Li-Mn Mica)", "K(Li,Al)3(Al,Si,Rb)4O10(F,OH)2", RC::RockFormingSilicate, LT::MicaSchist, FS::Sheared, MP::MicaSchist,
         make_chem(0.82f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.25f, 0.52f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Lamellar, CL::Basal1Plane, LK::Pearly, OP::MicaGlints, 2.8f, 2.85f, 1.560f, 3.5f, 0.94f),
         0.38f, 5.8e5f, 390.0f, 0.30f, 0.0f},

        {65, "Olivine (Peridot)", "(Mg0.9,Fe0.1)2SiO4", RC::RockFormingSilicate, LT::Granite, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.78f, 0.95f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.06f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Orthorhombic, CH::Granular, CL::NoneConchoidal, LK::Vitreous, OP::SubsurfaceGlow, 6.8f, 3.32f, 1.670f, 3.5f, 0.10f),
         0.0f, 5.5e4f, 0.0f, 0.0f, 0.012f},

        // ==================== 5. ACCESSORY, CARBONATES, HALIDES & SULFATES (66..77) ====================
        {66, "Almandine Garnet", "Fe3Al2(SiO4)3", RC::AccessoryAndCarbonate, LT::Granite, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.66f, 0.10f, 0.95f, 0.02f, 0.18f, 0.0f, 0.0f, 0.0f, 0.0f, 0.15f, 0.12f, 0.0f, 0.0f),
         make_morph(CS::Isometric, CH::Octahedral, CL::NoneConchoidal, LK::Vitreous, OP::SubsurfaceGlow, 7.5f, 4.18f, 1.790f, 8.0f, 0.05f),
         0.0f, 4.0e4f, 0.0f, 0.0f, 0.006f},

        {67, "Blue Blade Kyanite", "Al2SiO5 + Fe2+/Ti4+ IVCT", RC::AccessoryAndCarbonate, LT::MicaSchist, FS::Sheared, MP::FissileShale,
         make_chem(0.80f, 0.0f, 0.0f, 0.0f, 0.04f, 0.82f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Triclinic, CH::Prismatic, CL::Basal1Plane, LK::Pearly, OP::None, 5.8f, 3.60f, 1.720f, 14.0f, 0.85f),
         0.68f, 1.2e5f, 0.0f, 0.0f, 0.006f},

        {68, "Pistachio Epidote", "Ca2(Al2,Fe3+)(SiO4)(Si2O7)O(OH)", RC::AccessoryAndCarbonate, LT::Granite, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.74f, 0.85f, 0.22f, 0.90f, 0.05f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Prismatic, CL::Basal1Plane, LK::Vitreous, OP::None, 6.5f, 3.40f, 1.745f, 4.0f, 0.55f),
         0.25f, 9.0e4f, 0.0f, 0.0f, 0.004f},

        {69, "Black Hornblende", "Ca2(Mg,Fe,Al)5(Al,Si)8O22(OH)2", RC::AccessoryAndCarbonate, LT::ColumnarBasalt, FS::Sheared, MP::ColumnarBasalt,
         make_chem(0.36f, 0.22f, 0.0f, 0.0f, 0.88f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.12f),
         make_morph(CS::Monoclinic, CH::Prismatic, CL::Prismatic2Plane56, LK::Vitreous, OP::None, 5.5f, 3.22f, 1.665f, 6.0f, 0.72f),
         0.42f, 8.0e4f, 0.0f, 0.0f, 0.0f},

        {70, "Botryoidal Malachite", "Cu2CO3(OH)2", RC::AccessoryAndCarbonate, LT::KarstLimestone, FS::Polyhedral, MP::FissileShale,
         make_chem(0.76f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.95f, 0.05f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Botryoidal, CL::Basal1Plane, LK::Silky, OP::None, 3.8f, 4.00f, 1.850f, 1.5f, 0.35f),
         0.45f, 0.0f, 0.0f, 0.0f, 0.002f},

        {71, "Deep Blue Azurite", "Cu3(CO3)2(OH)2", RC::AccessoryAndCarbonate, LT::KarstLimestone, FS::Polyhedral, MP::CalciteCleavage,
         make_chem(0.74f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.95f, 0.96f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Prismatic, CL::Prismatic2Plane90, LK::Vitreous, OP::None, 3.8f, 3.77f, 1.758f, 4.5f, 0.45f),
         0.0f, 8.0e4f, 0.0f, 0.0f, 0.003f},

        {72, "Iceland Spar Calcite", "CaCO3 (optical rhombohedron)", RC::AccessoryAndCarbonate, LT::KarstLimestone, FS::Polyhedral, MP::CalciteCleavage,
         make_chem(0.92f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Rhombohedral, CL::Rhombohedral3Plane, LK::Vitreous, OP::DoubleRefraction, 3.0f, 2.71f, 1.658f, 14.0f, 0.85f),
         0.0f, 6.0e4f, 0.0f, 0.0f, 0.025f},

        {73, "Pink Rhodochrosite", "MnCO3 (banded stalactitic)", RC::AccessoryAndCarbonate, LT::KarstLimestone, FS::Tabular, MP::CalciteCleavage,
         make_chem(0.84f, 0.0f, 0.08f, 0.05f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.92f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Trigonal, CH::Rhombohedral, CL::Rhombohedral3Plane, LK::Pearly, OP::SubsurfaceGlow, 3.8f, 3.70f, 1.780f, 5.0f, 0.72f),
         0.15f, 5.0e4f, 0.0f, 0.0f, 0.010f},

        {74, "Selenite Satin Spar Gypsum", "CaSO4*2H2O", RC::AccessoryAndCarbonate, LT::KarstLimestone, FS::Sheared, MP::FissileShale,
         make_chem(0.92f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Monoclinic, CH::Fibrous, CL::Basal1Plane, LK::Silky, OP::Chatoyancy, 2.0f, 2.32f, 1.520f, 1.0f, 0.90f),
         0.85f, 0.0f, 0.0f, 0.0f, 0.022f},

        {75, "Purple Octahedral Fluorite", "CaF2 + F-center color defect", RC::AccessoryAndCarbonate, LT::VeinQuartz, FS::Polyhedral, MP::CalciteCleavage,
         make_chem(0.80f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.90f, 0.0f, 0.0f),
         make_morph(CS::Isometric, CH::Octahedral, CL::Octahedral4Plane, LK::Vitreous, OP::SubsurfaceGlow, 4.0f, 3.18f, 1.434f, 10.0f, 0.78f),
         0.0f, 4.0e4f, 0.0f, 0.0f, 0.020f},

        {76, "Pink Cubic Halite", "NaCl + trace Fe2O3 / halobacteria", RC::AccessoryAndCarbonate, LT::KarstLimestone, FS::Polyhedral, MP::CalciteCleavage,
         make_chem(0.88f, 0.0f, 0.14f, 0.25f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.24f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Isometric, CH::Cubic, CL::Cubic3Plane90, LK::Vitreous, OP::SubsurfaceGlow, 2.5f, 2.16f, 1.544f, 8.0f, 0.85f),
         0.0f, 3.0e4f, 0.0f, 0.0f, 0.018f},

        {77, "Lapis Lazuli", "(Na,Ca)8(AlSiO4)6(SO4,S,Cl)2 + FeS2 flecks", RC::AccessoryAndCarbonate, LT::KarstLimestone, FS::Polyhedral, MP::GraniteVoronoi,
         make_chem(0.76f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.95f, 0.0f),
         make_morph(CS::Isometric, CH::Granular, CL::NoneConchoidal, LK::Vitreous, OP::MicaGlints, 5.5f, 2.75f, 1.500f, 1.2f, 0.12f),
         0.0f, 1.4e5f, 0.0f, 0.0f, 0.002f},

        // ==================== 6. ORE MINERALS, SULFIDES, OXIDES & METALS (78..89) ====================
        {78, "Cubic Pyrite", "FeS2 (Fool's Gold)", RC::OreAndNative, LT::PyriteOre, FS::Polyhedral, MP::PyriteCubic,
         make_metal(0.95f, {0.72f, 0.62f, 0.34f}),
         make_morph(CS::Isometric, CH::Cubic, CL::NoneConchoidal, LK::Metallic, OP::None, 6.5f, 5.01f, 2.50f, 8.0f, 0.15f),
         0.28f, 1.8e5f, 0.0f, 0.0f, 0.0f},

        {79, "Chalcopyrite Ore", "CuFeS2", RC::OreAndNative, LT::PyriteOre, FS::Polyhedral, MP::PyriteCubic,
         make_metal(0.92f, {0.74f, 0.58f, 0.22f}),
         make_morph(CS::Tetragonal, CH::Massive, CL::NoneConchoidal, LK::Metallic, OP::IridescentTarnish, 3.8f, 4.20f, 2.50f, 5.0f, 0.15f),
         0.18f, 1.4e5f, 410.0f, 0.35f, 0.0f},

        {80, "Bornite (Peacock Ore)", "Cu5FeS4 + Cu2O/Fe2O3 iridescent tarnish", RC::OreAndNative, LT::PyriteOre, FS::Polyhedral, MP::PyriteCubic,
         make_metal(0.88f, {0.58f, 0.34f, 0.28f}),
         make_morph(CS::Orthorhombic, CH::Massive, CL::NoneConchoidal, LK::Metallic, OP::IridescentTarnish, 3.2f, 5.08f, 2.50f, 4.0f, 0.12f),
         0.10f, 1.2e5f, 480.0f, 0.90f, 0.0f},

        {81, "Cubic Galena", "PbS (perfect 3x90 deg cleavage)", RC::OreAndNative, LT::PyriteOre, FS::Polyhedral, MP::PyriteCubic,
         make_metal(0.96f, {0.62f, 0.63f, 0.66f}),
         make_morph(CS::Isometric, CH::Cubic, CL::Cubic3Plane90, LK::Metallic, OP::None, 2.5f, 7.58f, 2.80f, 10.0f, 0.92f),
         0.10f, 2.0e5f, 0.0f, 0.0f, 0.0f},

        {82, "Resinous Sphalerite", "(Zn,Fe)S", RC::OreAndNative, LT::PyriteOre, FS::Polyhedral, MP::CalciteCleavage,
         make_chem(0.55f, 0.0f, 0.72f, 0.55f, 0.28f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.12f),
         make_morph(CS::Isometric, CH::Massive, CL::Dodecahedral6Plane, LK::Resinous, OP::None, 3.8f, 4.05f, 2.370f, 6.0f, 0.65f),
         0.0f, 9.0e4f, 0.0f, 0.0f, 0.004f},

        {83, "Vermilion Cinnabar", "HgS (2.0 eV direct semiconductor band gap)", RC::OreAndNative, LT::PyriteOre, FS::Polyhedral, MP::HydrothermalVein,
         make_semiconductor(2.00f),
         make_morph(CS::Trigonal, CH::Rhombohedral, CL::Prismatic2Plane90, LK::Adamantine, OP::None, 2.2f, 8.10f, 2.850f, 3.0f, 0.45f),
         0.0f, 8.0e4f, 0.0f, 0.0f, 0.002f},

        {84, "Specular Hematite", "Fe2O3 (micaceous steel-grey plates)", RC::OreAndNative, LT::PyriteOre, FS::Sheared, MP::MicaSchist,
         make_metal(0.85f, {0.42f, 0.40f, 0.42f}),
         make_morph(CS::Trigonal, CH::Foliated, CL::NoneConchoidal, LK::Metallic, OP::MicaGlints, 6.0f, 5.26f, 2.90f, 2.5f, 0.68f),
         0.35f, 5.2e5f, 0.0f, 0.0f, 0.0f},

        {85, "Octahedral Magnetite", "Fe3O4 (ferrimagnetic spinel)", RC::OreAndNative, LT::PyriteOre, FS::Polyhedral, MP::PyriteCubic,
         make_metal(0.76f, {0.22f, 0.22f, 0.24f}),
         make_morph(CS::Isometric, CH::Octahedral, CL::NoneConchoidal, LK::Submetallic, OP::None, 6.0f, 5.18f, 2.42f, 4.5f, 0.15f),
         0.0f, 1.1e5f, 0.0f, 0.0f, 0.0f},

        {86, "Goethite / Limonite Ochre", "FeO(OH)*nH2O", RC::OreAndNative, LT::RedSandstone, FS::Tabular, MP::FissileShale,
         make_chem(0.78f, 0.0f, 0.92f, 0.95f, 0.06f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f),
         make_morph(CS::Orthorhombic, CH::Botryoidal, CL::NoneConchoidal, LK::Earthy, OP::None, 4.8f, 3.80f, 2.15f, 0.10f, 0.15f),
         0.0f, 0.0f, 0.0f, 0.0f, 0.0f},

        {87, "Foliated Graphite", "C (hexagonal sp2 sheets)", RC::OreAndNative, LT::MicaSchist, FS::Sheared, MP::MicaSchist,
         make_metal(0.72f, {0.16f, 0.16f, 0.17f}),
         make_morph(CS::Hexagonal, CH::Foliated, CL::Basal1Plane, LK::Submetallic, OP::MicaGlints, 1.5f, 2.23f, 2.00f, 2.0f, 0.96f),
         0.55f, 3.0e5f, 0.0f, 0.0f, 0.0f},

        {88, "Native Copper", "Cu (cubic native metal)", RC::OreAndNative, LT::PyriteOre, FS::Polyhedral, MP::PyriteCubic,
         make_metal(0.98f, {0.95f, 0.64f, 0.54f}),
         make_morph(CS::Isometric, CH::Massive, CL::NoneConchoidal, LK::Metallic, OP::IridescentTarnish, 2.8f, 8.96f, 2.50f, 6.0f, 0.05f),
         0.10f, 0.0f, 340.0f, 0.18f, 0.0f},

        {89, "Native Gold in Quartz", "Au (cubic native metal) + SiO2 host", RC::OreAndNative, LT::PyriteOre, FS::Polyhedral, MP::PyriteCubic,
         make_metal(0.99f, {1.00f, 0.78f, 0.34f}),
         make_morph(CS::Isometric, CH::Massive, CL::NoneConchoidal, LK::Metallic, OP::None, 2.8f, 19.30f, 2.50f, 4.0f, 0.05f),
         0.08f, 1.2e5f, 0.0f, 0.0f, 0.0f},
    }};
    return kPresets;
}

[[nodiscard]] inline const MineralPresetDesc& find_mineral_preset(std::uint16_t id) noexcept {
    const auto& all = mineral_presets();
    return all[std::min<std::size_t>(id, all.size() - 1U)];
}

// Pack any of the 90 presets into a 64-byte GPU record for HLSL StructuredBuffer<MineralPresetGPU>
[[nodiscard]] inline MineralPresetGPU pack_preset_for_gpu(const MineralPresetDesc& preset) noexcept {
    const auto syn = synthesize_mineral_optics(preset.chemistry, preset.morphology);
    MineralPresetGPU gpu{};
    gpu.albedo_rgb_f0[0] = syn.linear_albedo.x;
    gpu.albedo_rgb_f0[1] = syn.linear_albedo.y;
    gpu.albedo_rgb_f0[2] = syn.linear_albedo.z;
    gpu.albedo_rgb_f0[3] = syn.dielectric_f0;

    gpu.rough_metal_aniso_sss[0] = syn.roughness;
    gpu.rough_metal_aniso_sss[1] = syn.metallic;
    gpu.rough_metal_aniso_sss[2] = preset.anisotropy;
    gpu.rough_metal_aniso_sss[3] = preset.sss_distance_m;

    gpu.glint_film[0] = preset.glint_density;
    gpu.glint_film[1] = preset.thin_film_nm;
    gpu.glint_film[2] = preset.morphology.refractive_index;
    gpu.glint_film[3] = preset.thin_film_weight;

    gpu.grain_pattern_mohs_cleav[0] = preset.morphology.grain_size_mm;
    gpu.grain_pattern_mohs_cleav[1] = static_cast<float>(preset.pattern);
    gpu.grain_pattern_mohs_cleav[2] = preset.morphology.mohs_hardness;
    gpu.grain_pattern_mohs_cleav[3] = preset.morphology.cleavage_anisotropy;
    return gpu;
}

// Evaluate any of the 90 rock/mineral presets in 3D world space with full micro-optics
[[nodiscard]] inline MineralSurfaceEval eval_mineral_preset(
    std::uint16_t preset_id,
    Vec3 world_pos_m,
    Vec3 macro_normal,
    const GeologySample& geo,
    std::uint32_t seed = 1U,
    float footprint_m = 0.0f) noexcept { // pixel size on the surface; grains smaller than it fade to their average
    const auto& preset = find_mineral_preset(preset_id);
    const auto syn = synthesize_mineral_optics(preset.chemistry, preset.morphology);

    // Scale spatial evaluation frequency inversely with characteristic grain size (2 mm reference)
    const float grain_scale = std::clamp(2.0f / std::max(0.05f, preset.morphology.grain_size_mm), 0.15f, 8.0f);
    MineralSurfaceEval m = eval_mineral_surface(preset.pattern, world_pos_m * grain_scale, macro_normal, geo, seed ^ (preset_id * 2654435761U));

    // Blend pattern micro-variation luminance onto the chemistry-synthesized linear RGB albedo
    const float pat_lum = std::max(0.08f, 0.2126f * m.base_color.x + 0.7152f * m.base_color.y + 0.0722f * m.base_color.z);
    const float micro_mod = std::clamp(0.75f + 0.50f * pat_lum, 0.65f, 1.35f);
    m.base_color = {
        clamp01(syn.linear_albedo.x * micro_mod),
        clamp01(syn.linear_albedo.y * micro_mod),
        clamp01(syn.linear_albedo.z * micro_mod)
    };
    m.roughness = std::clamp(0.55f * syn.roughness + 0.45f * m.roughness, 0.06f, 0.96f);
    m.metallic = syn.metallic;
    m.anisotropy = std::clamp(preset.anisotropy, -1.0f, 1.0f);
    m.glint_density = preset.glint_density;
    m.thin_film_nm = preset.thin_film_nm;
    m.thin_film_ior = preset.morphology.refractive_index;
    m.thin_film_weight = preset.thin_film_weight;
    m.sss_distance_m = preset.sss_distance_m;

    if (const auto* habit = find_mineral_habit(preset_id)) {
        m.normal = normalize3(macro_normal);
        apply_mineral_habit(m, *habit, world_pos_m, geo.bedding_coord, seed, footprint_m);
    }

    // Rocks made of several minerals show each one as its own grain
    if (const auto* mix = find_mineral_assemblage(preset_id)) {
        const float grain_m = std::max(preset.morphology.grain_size_mm, 0.05f) * 0.001f;
        const auto grain = voronoi_3d(world_pos_m * (1.0f / grain_m), 0.88f, seed ^ 0x62A4U);
        float pick = u32_to_unit(grain.cell_id);
        if (mix->banding > 0.0f) {
            // Shift the choice toward or away from the dark last phase in layers ~40 grains apart
            const float wave = std::sin(geo.bedding_coord * (0.157f / grain_m) + 2.5f * fbm_3d(world_pos_m * 3.0f, 2, seed));
            pick = clamp01(pick + 0.45f * mix->banding * wave * pick);
        }
        Vec3 color = mix->phases[3].color;
        float rough = mix->phases[3].roughness;
        float sum = 0.0f;
        for (const auto& phase : mix->phases) {
            sum += phase.fraction;
            if (pick < sum) { color = phase.color; rough = phase.roughness; break; }
        }
        color = color * (0.90f + 0.20f * u32_to_unit(pcg_u32(grain.cell_id ^ 0xA5A5U)));
        const Vec3 mean = assemblage_mean_color(*mix);
        float mean_rough = 0.0f;
        for (const auto& phase : mix->phases) mean_rough += phase.roughness * phase.fraction;
        const float fade = smoothstep(0.5f, 2.5f, footprint_m / grain_m);
        m.base_color = lerp3(color, mean, fade);
        m.roughness = rough + (mean_rough - rough) * fade;
        m.micro_ao = 0.80f + 0.20f * std::max(fade, smoothstep(0.01f, 0.06f, grain.edge_distance));
        m.normal = normalize3(normalize3(macro_normal) + grain.cell_axis * (0.12f * (1.0f - fade)));
        m.height = 0.5f + 0.2f * (u32_to_unit(pcg_u32(grain.cell_id)) - 0.5f) * (1.0f - fade);
        m.glint_density = (rough < 0.30f) ? preset.glint_density : 0.25f * preset.glint_density;
        m.thin_film_weight = (rough < 0.20f) ? preset.thin_film_weight : 0.0f;
    }
    return m;
}

struct CleavageDestructionProfile {
    float base_tensile_strength{1.0f}; // Mohs-derived voxel tensile resistance [0.25, 3.0]
    float cleavage_weakness{0.0f};     // [0, 0.85] cleavage anisotropy strength
    float joint_weakness{0.45f};       // [0, 1] fracture block boundary weakness
};

// Derive cleavage-guided voxel destruction parameters directly from morphology & Mohs hardness
[[nodiscard]] inline CleavageDestructionProfile make_destruction_profile(const MineralPresetDesc& preset) noexcept {
    CleavageDestructionProfile prof{};
    // Mohs 1..10 -> tensile resistance multiplier [0.25, 3.0]
    const float hard_norm = clamp01((preset.morphology.mohs_hardness - 1.0f) / 9.0f);
    prof.base_tensile_strength = 0.25f + 2.75f * hard_norm * hard_norm;
    prof.cleavage_weakness = std::clamp(preset.morphology.cleavage_anisotropy * 0.85f, 0.0f, 0.85f);
    prof.joint_weakness = (preset.fracture_style == FractureStyle::Prismatic || preset.fracture_style == FractureStyle::Tabular)
                          ? 0.72f : 0.45f;
    return prof;
}

} // namespace dve::geo
