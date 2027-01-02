#pragma once
// SPIR-V for the Vulkan player renderer, compiled by DXC at build time and embedded by
// cmake/DveEmbedSpirv.cmake (dve_player_shader_blobs.cpp). Without DXC the build links
// player_shader_blobs_missing.cpp instead: available() is false and every span is empty.
#include <cstddef>
#include <span>

namespace dve::player::shader_blobs {
[[nodiscard]] bool available() noexcept;
[[nodiscard]] std::span<const std::byte> live_ibl_material_vs() noexcept;
[[nodiscard]] std::span<const std::byte> live_ibl_material_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_foundry_ps() noexcept;
[[nodiscard]] std::span<const std::byte> live_environment_skybox_vs() noexcept;
[[nodiscard]] std::span<const std::byte> live_environment_skybox_ps() noexcept;
[[nodiscard]] std::span<const std::byte> live_csm_caster_vs() noexcept;
[[nodiscard]] std::span<const std::byte> live_csm_caster_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_present_vs() noexcept;
[[nodiscard]] std::span<const std::byte> player_present_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_cloud_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_rtp_volume_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_photon_clear_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_photon_trace_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_photon_resolve_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_fog_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_r3v_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_r3v_field_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_screen_shadow_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_wet_map_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_lightning_vs() noexcept;
[[nodiscard]] std::span<const std::byte> player_hud_vs() noexcept;
[[nodiscard]] std::span<const std::byte> player_lightning_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_hud_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_ray_shadow_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_stencil_volume_vs() noexcept;
[[nodiscard]] std::span<const std::byte> player_stencil_depth_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_stencil_mark_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_virtual_shadow_pages_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_finish_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_effects_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_effects_hybrid_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_transport_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_transport_hw_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_transport_virtual_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_transport_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_effects_worn_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_effects_hybrid_worn_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_crystal_vs() noexcept;
[[nodiscard]] std::span<const std::byte> player_crystal_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_stone_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_clear_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_gem_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_opal_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_crystal_light_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_crystal_guide_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_crystal_depth_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_crystal_copy_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_ssao_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_traced_ao_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_traced_gi_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_rc_cascade_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_rc_gather_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_gi_temporal_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_gi_upsample_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_gi_half_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_split_rc_surface_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_split_rc_trace_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_split_rc_upsample_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_split_rc_clear_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_split_rc_prepare_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_split_rc_weighted_merge_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_scatter_cs() noexcept;
[[nodiscard]] std::span<const std::byte> split_rc_probe_assign_cs() noexcept;
[[nodiscard]] std::span<const std::byte> split_rc_intervals_cs() noexcept;
[[nodiscard]] std::span<const std::byte> split_rc_compact_offsets_cs() noexcept;
[[nodiscard]] std::span<const std::byte> split_rc_build_queries_cs() noexcept;
[[nodiscard]] std::span<const std::byte> split_rc_accumulate_cs() noexcept;
[[nodiscard]] std::span<const std::byte> split_rc_resolve_cs() noexcept;
[[nodiscard]] std::span<const std::byte> split_rc_spatial_merge_cs() noexcept;
[[nodiscard]] std::span<const std::byte> split_rc_scatter_cs() noexcept;
[[nodiscard]] std::span<const std::byte> split_rc_diffuse_gather_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_foliage_vs() noexcept;
[[nodiscard]] std::span<const std::byte> player_foliage_shadow_vs() noexcept;
[[nodiscard]] std::span<const std::byte> player_foliage_depth_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_foliage_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_temporal_aa_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_motion_vs() noexcept;
[[nodiscard]] std::span<const std::byte> player_motion_ps() noexcept;
[[nodiscard]] std::span<const std::byte> openpbr_restir_shade_cs() noexcept;
[[nodiscard]] std::span<const std::byte> water_whitewater_fx_cs() noexcept;
[[nodiscard]] std::span<const std::byte> atmosphere_sky_irradiance() noexcept;
[[nodiscard]] std::span<const std::byte> player_bubble_vs() noexcept;
[[nodiscard]] std::span<const std::byte> player_bubble_ps() noexcept;
[[nodiscard]] std::span<const std::byte> player_bubble_film_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_hiz_build_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_cull_indirect_cs() noexcept;
[[nodiscard]] std::span<const std::byte> player_restir_gi_ps() noexcept;
} // namespace dve::player::shader_blobs
