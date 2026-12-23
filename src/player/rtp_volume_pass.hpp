#pragma once

// ============================================================================
// RealTimeParticle (2026) — DVE Player Volumetric Composite Pass
// Raymarches an RtpVolumeView through the active PolygonCamera with
// Beer-Lambert transmittance + Planckian blackbody emission and composites
// into the DVE player Rgba8Image (shared by CPU and Vulkan readback paths).
// ============================================================================

#include "dve/player/frame_image.hpp"
#include "dve/render/polygon_renderer.hpp"
#include "dve/rtp_volume_view.hpp"

namespace dve::player {

void composite_rtp_volume_rgba8(const dve::rtp::RtpVolumeView& volume,
                                const dve::render::PolygonCamera& camera,
                                Rgba8Image& image) noexcept;

} // namespace dve::player
