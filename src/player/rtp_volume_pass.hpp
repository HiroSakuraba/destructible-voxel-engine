#pragma once

// RealTimeParticle volume in the player renderers. The CPU pass marches the volume straight into
// the HDR target; the Vulkan pass (shaders/player_rtp_volume_ps.hlsl) runs the same integral from
// the constants built here. Both stop at the scene's depth and work in linear radiance, before
// exposure and tonemapping.

#include <array>
#include <cstdint>
#include <vector>

#include "dve/render/polygon_renderer.hpp"
#include "dve/render_environment.hpp"
#include "dve/rtp_volume_view.hpp"

namespace dve::player {

using RtpFloat4 = std::array<float, 4>;

// cbuffer RtpVolumeConstants in player_rtp_volume_ps.hlsl.
inline constexpr unsigned kVolumeLights=12U; // up to four flame clusters plus eight scene lamps
struct alignas(16) RtpVolumeConstants {
    std::array<float, 16> inverseViewProjection{};   // set by the Vulkan renderer
    RtpFloat4 cameraPosition{};      // xyz, w largest number of march steps
    RtpFloat4 boundsMinimumCell{};   // xyz, w cell size in metres
    RtpFloat4 boundsMaximumEmission{};   // xyz, w blackbody radiance scale
    std::array<std::uint32_t, 4> gridLights{};   // cells x, y, z, flame light count
    RtpFloat4 extinction{};          // x smoke, y flame (1/m), z table minimum K, w table range K
    RtpFloat4 smokeAlbedo{};
    RtpFloat4 flameGlow{};
    RtpFloat4 sunRadiance{};         // sun colour x intensity (irradiance / pi)
    RtpFloat4 skyRadiance{};         // light from above and below, same convention as surfaces
    RtpFloat4 groundRadiance{};
    std::array<RtpFloat4,kVolumeLights> lightPositionRadius{}, lightIntensity{}, lightAxis{};
    RtpFloat4 cloudShade{}, cloudField{}, sunDirection{};
    std::array<unsigned,4> tiles{}; // header, columns, particle base, count
    std::array<RtpFloat4, 96> blackbody{};
    std::array<unsigned,4> photons{}; // mode, root word, end word, interfaces
    std::array<unsigned,4> integration{}; // smoke bricks, history length, emitter phase, adaptive beams
    RtpFloat4 optics{}; // IOR, fog, sin and cos of turn

};
static_assert(sizeof(RtpVolumeConstants) == 2448U);

[[nodiscard]] RtpVolumeConstants make_rtp_volume_constants(const rtp::RtpVolumeView& volume,
                                                           const RenderEnvironment& environment);

// Two words per cell for the GPU: half density | half flame << 16, then
// unorm16 kelvin / 4096 | unorm8 sun << 16 | unorm8 sky << 24.
void pack_rtp_volume_cells(const rtp::RtpVolumeView& volume, std::vector<std::uint32_t>& words);

// Pack a front-to-back list for every occupied 16 by 16 screen tile.
void append_rtp_particles(const rtp::RtpVolumeView&, const std::array<float,16>& viewProjection,
                          unsigned width,unsigned height,RtpVolumeConstants&,std::vector<std::uint32_t>&);

// Marches the volume over an HDR frame whose camera and depth are in units of metersPerUnit.
// Returns the pixels changed.
std::uint64_t composite_rtp_volume_hdr(const rtp::RtpVolumeView& volume,
                                       const render::PolygonCamera& camera,
                                       const RenderEnvironment& environment,
                                       render::PolygonRenderTarget& target,
                                       float metersPerUnit, std::uint32_t threadCount = 0U);

// The flame as scene lights, for the CPU light integrator.
void append_flame_lights(const rtp::RtpVolumeView& volume, std::vector<SceneLight>& lights);

} // namespace dve::player
