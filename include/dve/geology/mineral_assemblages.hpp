#pragma once
// ============================================================================
// DVE-ProceduralGeology — Mineral assemblages (MIT)
// A rock such as granite is a mix of differently coloured minerals. These tables
// give each multi-mineral preset its grains (colour, share, roughness) so the mix
// stays visible instead of being averaged into one flat colour.
// Shares are typical textbook proportions, chosen for appearance, not assays.
// ============================================================================

#include "geology_math.hpp"

#include <array>
#include <cstdint>

namespace dve::geo {

struct MineralPhase {
    Vec3  color{0.4f, 0.4f, 0.4f}; // linear RGB
    float fraction{0.0f};
    float roughness{0.5f};
};

struct MineralAssemblage {
    std::uint16_t               preset_id{0U};
    float                       banding{0.0f}; // [0, 1] gathers the last (dark) phase into gneiss-like bands
    std::array<MineralPhase, 4> phases{};      // fractions sum to 1; darkest / accessory phase last
};

// 96-byte GPU record: matches MineralPhaseSetGPU in shaders/common/mineral_patterns_3d.hlsli.
// grain_band_active.z is 0 for presets without an assemblage.
struct alignas(16) MineralPhaseSetGPU {
    float rgb_cumulative[4][4]; // xyz = linear RGB, w = cumulative fraction
    float roughness[4];
    float grain_band_active[4]; // x = grain size (mm), y = banding, z = active flag, w = unused
};

namespace phase_detail {
inline constexpr MineralPhase quartz(float f) noexcept      { return {{0.31f, 0.305f, 0.29f}, f, 0.24f}; }
inline constexpr MineralPhase pink_kspar(float f) noexcept  { return {{0.56f, 0.32f, 0.25f}, f, 0.50f}; }
inline constexpr MineralPhase grey_kspar(float f) noexcept  { return {{0.50f, 0.49f, 0.46f}, f, 0.50f}; }
inline constexpr MineralPhase plagioclase(float f) noexcept { return {{0.63f, 0.61f, 0.57f}, f, 0.48f}; }
inline constexpr MineralPhase biotite(float f) noexcept     { return {{0.035f, 0.032f, 0.032f}, f, 0.18f}; }
inline constexpr MineralPhase muscovite(float f) noexcept   { return {{0.56f, 0.53f, 0.46f}, f, 0.16f}; }
inline constexpr MineralPhase hornblende(float f) noexcept  { return {{0.035f, 0.045f, 0.040f}, f, 0.30f}; }
inline constexpr MineralPhase pyroxene(float f) noexcept    { return {{0.055f, 0.065f, 0.048f}, f, 0.36f}; }
inline constexpr MineralPhase olivine(float f) noexcept     { return {{0.24f, 0.31f, 0.08f}, f, 0.26f}; }
inline constexpr MineralPhase garnet(float f) noexcept      { return {{0.23f, 0.030f, 0.035f}, f, 0.24f}; }
inline constexpr MineralPhase omphacite(float f) noexcept   { return {{0.15f, 0.29f, 0.11f}, f, 0.36f}; }
inline constexpr MineralPhase lazurite(float f) noexcept    { return {{0.025f, 0.065f, 0.40f}, f, 0.42f}; }
inline constexpr MineralPhase calcite(float f) noexcept     { return {{0.72f, 0.71f, 0.67f}, f, 0.30f}; }
inline constexpr MineralPhase pyrite(float f) noexcept      { return {{0.60f, 0.50f, 0.26f}, f, 0.22f}; }
inline constexpr MineralPhase rock_chip(float f) noexcept   { return {{0.12f, 0.12f, 0.115f}, f, 0.62f}; }
inline constexpr MineralPhase iron_oxide(float f) noexcept  { return {{0.33f, 0.12f, 0.05f}, f, 0.72f}; }
inline constexpr MineralPhase groundmass(float f) noexcept  { return {{0.21f, 0.21f, 0.205f}, f, 0.66f}; }
} // namespace phase_detail

[[nodiscard]] inline const std::array<MineralAssemblage, 19>& mineral_assemblages() noexcept {
    namespace m = phase_detail;
    static const std::array<MineralAssemblage, 19> kAll = {{
        {8,  0.0f, {{m::quartz(0.45f), m::pink_kspar(0.35f), m::plagioclase(0.10f), m::iron_oxide(0.10f)}}},     // arkose
        {10, 0.0f, {{m::quartz(0.35f), m::plagioclase(0.17f), m::rock_chip(0.40f), m::biotite(0.08f)}}},         // greywacke
        {18, 0.0f, {{m::quartz(0.30f), m::pink_kspar(0.42f), m::plagioclase(0.20f), m::biotite(0.08f)}}},        // pink biotite granite
        {19, 0.0f, {{m::quartz(0.27f), m::grey_kspar(0.25f), m::plagioclase(0.35f), m::hornblende(0.13f)}}},     // grey hornblende granite
        {20, 0.0f, {{m::quartz(0.32f), m::pink_kspar(0.38f), m::plagioclase(0.22f), m::biotite(0.08f)}}},        // pegmatite
        {21, 0.0f, {{m::quartz(0.28f), m::pink_kspar(0.45f), m::plagioclase(0.17f), m::hornblende(0.10f)}}},     // rapakivi granite
        {22, 0.0f, {{m::quartz(0.25f), m::grey_kspar(0.12f), m::plagioclase(0.45f), m::biotite(0.18f)}}},        // granodiorite
        {23, 0.0f, {{m::plagioclase(0.58f), m::quartz(0.03f), m::biotite(0.07f), m::hornblende(0.32f)}}},        // diorite
        {24, 0.0f, {{m::plagioclase(0.48f), m::olivine(0.06f), m::hornblende(0.04f), m::pyroxene(0.42f)}}},      // gabbro
        {26, 0.0f, {{m::olivine(0.60f), m::olivine(0.32f), m::pyroxene(0.05f), m::biotite(0.03f)}}},             // dunite
        {27, 0.0f, {{m::olivine(0.62f), m::garnet(0.03f), m::biotite(0.02f), m::pyroxene(0.33f)}}},              // peridotite
        {28, 0.0f, {{m::pink_kspar(0.70f), m::grey_kspar(0.12f), m::plagioclase(0.05f), m::hornblende(0.13f)}}}, // syenite
        {32, 0.0f, {{m::groundmass(0.40f), m::groundmass(0.28f), m::plagioclase(0.22f), m::hornblende(0.10f)}}}, // andesite porphyry
        {40, 0.4f, {{m::muscovite(0.62f), m::quartz(0.25f), m::plagioclase(0.03f), m::biotite(0.10f)}}},         // muscovite schist
        {41, 0.5f, {{m::quartz(0.30f), m::plagioclase(0.12f), m::garnet(0.08f), m::biotite(0.50f)}}},            // biotite-garnet schist
        {45, 1.0f, {{m::quartz(0.30f), m::pink_kspar(0.22f), m::plagioclase(0.26f), m::biotite(0.22f)}}},        // banded gneiss
        {46, 0.8f, {{m::quartz(0.28f), m::plagioclase(0.30f), m::pink_kspar(0.17f), m::biotite(0.25f)}}},        // migmatite
        {51, 0.0f, {{m::omphacite(0.60f), m::quartz(0.03f), m::muscovite(0.02f), m::garnet(0.35f)}}},            // eclogite
        {77, 0.0f, {{m::lazurite(0.50f), m::lazurite(0.28f), m::calcite(0.15f), m::pyrite(0.07f)}}},             // lapis lazuli
    }};
    return kAll;
}

[[nodiscard]] inline const MineralAssemblage* find_mineral_assemblage(std::uint16_t preset_id) noexcept {
    for (const auto& a : mineral_assemblages())
        if (a.preset_id == preset_id) return &a;
    return nullptr;
}

[[nodiscard]] inline Vec3 assemblage_mean_color(const MineralAssemblage& a) noexcept {
    Vec3 c{};
    for (const auto& p : a.phases) c = c + p.color * p.fraction;
    return c;
}

[[nodiscard]] inline MineralPhaseSetGPU pack_phases_for_gpu(std::uint16_t preset_id, float grain_size_mm) noexcept {
    MineralPhaseSetGPU g{};
    const auto* a = find_mineral_assemblage(preset_id);
    if (a == nullptr) return g;
    float sum = 0.0f;
    for (std::size_t i = 0; i < a->phases.size(); ++i) {
        const auto& p = a->phases[i];
        sum += p.fraction;
        g.rgb_cumulative[i][0] = p.color.x;
        g.rgb_cumulative[i][1] = p.color.y;
        g.rgb_cumulative[i][2] = p.color.z;
        g.rgb_cumulative[i][3] = sum;
        g.roughness[i] = p.roughness;
    }
    g.grain_band_active[0] = grain_size_mm;
    g.grain_band_active[1] = a->banding;
    g.grain_band_active[2] = 1.0f;
    return g;
}

} // namespace dve::geo
