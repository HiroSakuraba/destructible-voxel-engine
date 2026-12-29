#include "player_shader_blobs.hpp"
// Linked when the build had no DXC with SPIR-V output: the Vulkan player renderer reports
// itself unavailable instead of failing at pipeline creation.
namespace dve::player::shader_blobs {
bool available() noexcept { return false; }
std::span<const std::byte> live_ibl_material_vs() noexcept { return {}; }
std::span<const std::byte> live_ibl_material_ps() noexcept { return {}; }
std::span<const std::byte> live_environment_skybox_vs() noexcept { return {}; }
std::span<const std::byte> live_environment_skybox_ps() noexcept { return {}; }
std::span<const std::byte> live_csm_caster_vs() noexcept { return {}; }
std::span<const std::byte> live_csm_caster_ps() noexcept { return {}; }
std::span<const std::byte> player_present_vs() noexcept { return {}; }
std::span<const std::byte> player_present_ps() noexcept { return {}; }
std::span<const std::byte> player_cloud_ps() noexcept { return {}; }
std::span<const std::byte> player_rtp_volume_ps() noexcept { return {}; }
std::span<const std::byte> player_fog_ps() noexcept { return {}; }
std::span<const std::byte> player_screen_shadow_ps() noexcept { return {}; }
std::span<const std::byte> player_wet_map_ps() noexcept { return {}; }
std::span<const std::byte> player_lightning_vs() noexcept { return {}; }
std::span<const std::byte> player_lightning_ps() noexcept { return {}; }
std::span<const std::byte> player_ray_shadow_ps() noexcept { return {}; }
std::span<const std::byte> player_stencil_volume_vs() noexcept { return {}; }
std::span<const std::byte> player_stencil_depth_ps() noexcept { return {}; }
std::span<const std::byte> player_stencil_mark_ps() noexcept { return {}; }
std::span<const std::byte> player_virtual_shadow_pages_cs() noexcept { return {}; }
std::span<const std::byte> player_finish_ps() noexcept { return {}; }
std::span<const std::byte> player_effects_ps() noexcept { return {}; }
std::span<const std::byte> player_effects_worn_ps() noexcept { return {}; }
std::span<const std::byte> player_crystal_vs() noexcept { return {}; }
std::span<const std::byte> player_crystal_ps() noexcept { return {}; }
std::span<const std::byte> player_stone_ps() noexcept { return {}; }
std::span<const std::byte> player_clear_ps() noexcept { return {}; }
std::span<const std::byte> player_gem_ps() noexcept { return {}; }
std::span<const std::byte> player_opal_ps() noexcept { return {}; }
std::span<const std::byte> player_crystal_light_cs() noexcept { return {}; }
std::span<const std::byte> player_crystal_guide_ps() noexcept { return {}; }
std::span<const std::byte> player_crystal_depth_ps() noexcept { return {}; }
std::span<const std::byte> player_crystal_copy_ps() noexcept { return {}; }
std::span<const std::byte> player_foliage_vs() noexcept { return {}; }
std::span<const std::byte> player_foliage_shadow_vs() noexcept { return {}; }
std::span<const std::byte> player_foliage_depth_ps() noexcept { return {}; }
std::span<const std::byte> player_foliage_ps() noexcept { return {}; }
std::span<const std::byte> player_temporal_aa_ps() noexcept { return {}; }
std::span<const std::byte> player_motion_vs() noexcept { return {}; }
std::span<const std::byte> player_motion_ps() noexcept { return {}; }
std::span<const std::byte> player_ssao_ps() noexcept { return {}; }
std::span<const std::byte> player_traced_ao_ps() noexcept { return {}; }
std::span<const std::byte> player_traced_gi_ps() noexcept { return {}; }
std::span<const std::byte> player_rc_cascade_ps() noexcept { return {}; }
std::span<const std::byte> player_rc_gather_ps() noexcept { return {}; }
std::span<const std::byte> player_gi_temporal_ps() noexcept { return {}; }
std::span<const std::byte> player_gi_upsample_ps() noexcept { return {}; }
std::span<const std::byte> player_split_rc_surface_cs() noexcept { return {}; }
std::span<const std::byte> player_split_rc_trace_cs() noexcept { return {}; }
std::span<const std::byte> player_split_rc_upsample_cs() noexcept { return {}; }
std::span<const std::byte> player_split_rc_clear_cs() noexcept { return {}; }
std::span<const std::byte> player_split_rc_prepare_cs() noexcept { return {}; }
std::span<const std::byte> player_split_rc_weighted_merge_cs() noexcept { return {}; }
std::span<const std::byte> split_rc_probe_assign_cs() noexcept { return {}; }
std::span<const std::byte> split_rc_intervals_cs() noexcept { return {}; }
std::span<const std::byte> split_rc_compact_offsets_cs() noexcept { return {}; }
std::span<const std::byte> split_rc_build_queries_cs() noexcept { return {}; }
std::span<const std::byte> split_rc_accumulate_cs() noexcept { return {}; }
std::span<const std::byte> split_rc_resolve_cs() noexcept { return {}; }
std::span<const std::byte> split_rc_spatial_merge_cs() noexcept { return {}; }
std::span<const std::byte> split_rc_scatter_cs() noexcept { return {}; }
std::span<const std::byte> split_rc_diffuse_gather_cs() noexcept { return {}; }
} // namespace dve::player::shader_blobs
