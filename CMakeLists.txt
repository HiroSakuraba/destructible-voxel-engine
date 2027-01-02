cmake_minimum_required(VERSION 3.24)
project(destructible_voxel_engine_core VERSION 2.35.3 LANGUAGES CXX)

if(WIN32)
    add_compile_definitions(NOMINMAX)
endif()
if(MSVC)
    add_compile_options(/utf-8)
    # Match the Linux test environment's stack reserve for the large synth state.
    add_link_options(/STACK:8388608)
endif()

# DVE's libraries are static by design. Declare the default before third_party/manifold's
# option(BUILD_SHARED_LIBS ... ON) can write ON into the cache, which would turn every later
# add_library() (e.g. dve_player_runtime) into a non-PIC shared library on a fresh configure.
option(BUILD_SHARED_LIBS "Build shared libraries (DVE's own libraries are designed to be static)" OFF)
include(GNUInstallDirs)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
# Single version source: project(VERSION) -> generated dve/version.hpp (DVE_VERSION_*).
include(DveVersion)

option(DVE_BUILD_TESTS "Build the headless correctness tests" ON)
option(DVE_BUILD_OPENXR_PROBE "Build the experimental OpenXR runtime discovery probe" OFF)
option(DVE_BUILD_OPENXR_VULKAN_BRIDGE "Build experimental OpenXR Vulkan interoperability helpers" OFF)
set(DVE_VULKAN_INCLUDE_DIR "" CACHE PATH "Vulkan-Headers include directory containing vulkan/vulkan.h")
set(DVE_OPENXR_INCLUDE_DIR "" CACHE PATH "OpenXR SDK include directory containing openxr/openxr.h")
option(DVE_BUILD_BENCHMARK "Build the headless benchmark" ON)
option(DVE_BUILD_ASSET_COOKER "Build the offline model-to-voxel asset cooker" ON)
option(DVE_BUILD_ASSET_PIPELINE_TESTS "Build PNG/JPEG asset-pipeline tests when tests are enabled" ON)
option(DVE_BUILD_EDITOR "Build the human-centered editor foundation and demo" ON)
option(DVE_BUILD_NATIVE_EDITOR "Build the native desktop editor shell when a supported window system is available" ON)
option(DVE_BUILD_PLATFORM "Build the shared application-host abstraction" ON)
option(DVE_BUILD_RHI "Build the Render Hardware Interface and validation backend" ON)
option(DVE_BUILD_DEVICE_TEST_RUNNER "Build the headless simulation/device evidence runner" ON)
option(DVE_BUILD_AUDIO_SYNTH "Build the synthesizer, MIDI, game-audio mixer, events, and acoustics" ON)
option(DVE_ENABLE_RTMIDI "Enable native MIDI input/output when RtMidi is available" ON)
option(DVE_ENABLE_FFMPEG_CLI_IMPORT "Enable broad authoring-time media import through an installed FFmpeg executable" ON)
option(DVE_ENABLE_STEAM_AUDIO "Build the native Steam Audio HRTF adapter when the SDK is available" ON)
set(DVE_STEAM_AUDIO_ROOT "" CACHE PATH "Steam Audio SDK root containing include/phonon.h and platform libraries")
option(DVE_FETCH_RTMIDI "Fetch the pinned RtMidi 6.0.0 source when no installed package is available" OFF)
option(DVE_BUILD_LEGACY_X11_HOST "Retain the v1.14 X11 host as a comparison oracle during migration" ON)
option(DVE_ENABLE_SDL3_HOST "Build the shared SDL3 desktop host when SDL3 is available" ON)
option(DVE_ENABLE_SDL3_TTF "Use SDL3_ttf for scalable editor text in the SDL host when available (falls back to scaled debug text)" ON)
option(DVE_ENABLE_XFT "Use Xft for scalable editor text in the X11 host when available (falls back to core bitmap fonts)" ON)
option(DVE_FETCH_SDL3 "Fetch the pinned SDL 3.4.12 source when no installed package is available" OFF)
option(DVE_SDL3_PREFER_FETCH "With DVE_FETCH_SDL3, build the pinned SDL statically even when an installed SDL3 exists" OFF)
option(DVE_BUILD_PLAYER "Build the dve_player runtime library and the SDL3 dve_player executable" ON)
set(RAYSYNAPSE_ROOT "" CACHE PATH "Optional RaySynapse checkout for the Windows D3D12 player")
option(DVE_BUILD_SDL3_CONTRACT_TESTS "Compile and execute SDL host/editor logic against the deterministic SDL API shim" ON)
option(DVE_ENABLE_VULKAN_BUFFER_BACKEND "Build the dynamically loaded Vulkan offscreen graphics backend" ON)
option(DVE_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
include(DveSanitizers)
option(DVE_ENABLE_TRACY "Enable optional Tracy Profiler instrumentation when Tracy is installed" OFF)
option(DVE_ENABLE_FLUODDITY "Build the native Fluoddity rule, preset, and simulation-contract module" ON)
option(DVE_ENABLE_SOFT_BODIES "Build native cloth, rope, vegetation, and deformable soft-body foundations" ON)
option(DVE_ENABLE_CPU_HAIR "Build the batched multithreaded CPU guide-hair runtime and Sisir PLY importer" ON)
option(DVE_ENABLE_VFX_PARTICLES "Build the authored visual-effects particle graph and runtime" ON)
option(DVE_ENABLE_PBF_LIQUID "Build the bounded PBF/XPBD liquid prototype" ON)
option(DVE_ENABLE_SIMULATION_ENERGY_COMPILER "Build the native relational simulation-energy compiler" ON)
option(DVE_ENABLE_BSPLINE_CLOTH "Build the quadratic B-spline cloth proxy and FEM foundation" ON)
option(DVE_ENABLE_GRID_FLUIDS "Build the native MAC-grid smoke, fire, and FLIP-transfer foundation" ON)
option(DVE_ENABLE_RTP_PLUGIN "Build RealTimeParticle (2026) plugin & Slang Xe2 kernels for Intel Arc B570 XPU" ON)
option(DVE_ENABLE_FLIP_LIQUIDS "Build the free-surface FLIP/APIC liquid foundation" ON)
option(DVE_ENABLE_BOX2D "Build the optional Box2D 3.1+ sprite/2D rigid-body backend" OFF)
option(DVE_FETCH_BOX2D "Fetch the pinned supported Box2D source when no installed/source target is supplied" OFF)
option(DVE_BUILD_BOX2D_CONTRACT_TESTS "Compile the Box2D adapter against a deterministic API contract shim" ON)
set(DVE_BOX2D_SOURCE_DIR "" CACHE PATH "Path to a Box2D 3.1+ source checkout")
set(BOX2D_INCLUDE_DIR "" CACHE PATH "Legacy: Box2D include root containing box2d/box2d.h")
set(BOX2D_LIBRARY "" CACHE FILEPATH "Legacy: built Box2D library")
set(DVE_BOX2D_LEGACY_VERSION "3.1.1" CACHE STRING "Version of a legacy Box2D include/library pair")
option(DVE_ENABLE_BOX3D "Build the optional Box3D 0.1.x three-dimensional rigid-body backend" OFF)
option(DVE_FETCH_BOX3D "Fetch the pinned Box3D source when no installed/source target is supplied" OFF)
set(DVE_BOX3D_SOURCE_DIR "" CACHE PATH "Path to a Box3D 0.1.x source checkout")
set(BOX3D_INCLUDE_DIR "" CACHE PATH "Legacy: Box3D include root containing box3d/box3d.h")
set(BOX3D_LIBRARY "" CACHE FILEPATH "Legacy: built Box3D library")
set(DVE_BOX3D_LEGACY_VERSION "0.1.0" CACHE STRING "Version of a legacy Box3D include/library pair")
option(DVE_ENABLE_JOLT "Build the Jolt Physics rigid-body backend (WP-4.4)" OFF)
option(DVE_BUILD_JOLT_SMOKE "Build native Jolt rigid-body integration smoke tests" ON)
option(DVE_ENABLE_JOLT_DEBUG_DRAW "Compile Jolt debug-render capture into the DVE backend" ON)
option(DVE_ENABLE_LUA "Build the Lua 5.4 gameplay scripting binding" OFF)
option(DVE_FETCH_LUA "Build the pinned Lua 5.4.9 source as a static library when no installed Lua 5.4 is found (the Windows build)" OFF)
option(DVE_FETCH_JOLT "Fetch the pinned Jolt v5.6.0 source when no installed/source target is supplied" OFF)
set(DVE_JOLT_SOURCE_DIR "" CACHE PATH "Path to a JoltPhysics 5.5.x-5.6.x source checkout")
set(JOLT_INCLUDE_DIR "" CACHE PATH "Legacy: Jolt checkout root containing Jolt/Jolt.h")
set(JOLT_LIBRARY "" CACHE FILEPATH "Legacy: built libJolt.a or Jolt.lib")
set(DVE_JOLT_LEGACY_VERSION "" CACHE STRING "Required version for legacy Jolt include/library pairs (supported: 5.5.x-5.6.x)")
option(DVE_ENABLE_MESH_AUTHORING "Build Manifold mesh Boolean and convex-hull authoring" ON)
option(DVE_ENABLE_PRINT_EXPORT "Build the manifold-based watertight print export (STL)" ON)
set(DVE_MANIFOLD_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/manifold" CACHE PATH "Path to a manifold3d v3.5.x source checkout")

# Geometry product profile. HYBRID is the general-purpose build: destructible voxel objects and
# ordinary indexed polygon meshes coexist and share materials, transforms, scripting, physics,
# and packaging. VOXEL and POLYGON profiles reject publication of the other geometry kind while
# retaining source compatibility for tools and common data structures.
set(DVE_GEOMETRY_MODE "HYBRID" CACHE STRING "Geometry profile: VOXEL, POLYGON, or HYBRID")
set_property(CACHE DVE_GEOMETRY_MODE PROPERTY STRINGS VOXEL POLYGON HYBRID)
string(TOUPPER "${DVE_GEOMETRY_MODE}" DVE_GEOMETRY_MODE_NORMALIZED)
if(NOT DVE_GEOMETRY_MODE_NORMALIZED STREQUAL "VOXEL" AND
   NOT DVE_GEOMETRY_MODE_NORMALIZED STREQUAL "POLYGON" AND
   NOT DVE_GEOMETRY_MODE_NORMALIZED STREQUAL "HYBRID")
    message(FATAL_ERROR "DVE_GEOMETRY_MODE must be VOXEL, POLYGON, or HYBRID")
endif()
message(STATUS "DVE geometry profile: ${DVE_GEOMETRY_MODE_NORMALIZED}")

add_library(dve_core
    src/cryo/snowflake_physics.cpp
    src/cryo/snowflake_grow.cpp
    src/cryo/snowflake_planar.cpp
    src/render/wavelet_env_sampler.cpp
    src/render/lighting_options.cpp
    src/render/regional_light_importance.cpp
    src/material_surface_detail.cpp
    src/compressed_texture.cpp
    src/nntc_material.cpp
    src/deformable_ground.cpp
    src/terrain_erosion.cpp
    src/point_cloud_sdf.cpp
    src/material_carving.cpp
    src/uv_auto_pack.cpp
    src/ppf_contact_solver.cpp
    src/terrain_locomotion.cpp
    src/surface_fractal_dither.cpp
    src/lightweight_rigid_solver.cpp
    src/openpbr_surface.cpp
    src/material_graph_designer.cpp
    src/material_painter_core.cpp
    src/restir_path_tracer.cpp
    src/camera_rig_weights.cpp
    src/water_whitewater.cpp
    src/gaussian_splat_lod.cpp
    src/stylized_fx_recipes.cpp
    src/gait_motion_synth.cpp
    src/symplectic_integrator.cpp
    src/editor_material_studio.cpp
    src/xpbd_fracture_cloth.cpp
    src/texture_native_cook.cpp
    src/brick.cpp
    src/inverse_voxel_lod.cpp
    src/inverse_lod.cpp
    src/voxel_object.cpp
    src/damage.cpp
    src/resumable_destruction.cpp
    src/destruction_material.cpp
    src/surface.cpp
    src/connectivity.cpp
    src/query.cpp
    src/transform.cpp
    src/animation.cpp
    src/rigged_model.cpp
    src/animation_controller.cpp
    src/ragdoll_runtime.cpp
    src/marionette_runtime.cpp
    src/control_rig.cpp
    src/control_rig_authoring.cpp
    src/component.cpp
    src/camera_system.cpp
    src/camera_runtime.cpp
    src/camera_sequence.cpp
    src/collision_proxy.cpp
    src/voxel_boolean.cpp
    src/fragment.cpp
    src/work_debt.cpp
    src/job_system.cpp
    src/render/blackbody.cpp
    src/render/light_kinds.cpp
    src/derived_jobs.cpp
    src/gpu_brick_mirror.cpp
    src/packed_brickmap.cpp
    src/rigid_body_adapter.cpp
    src/physics3d_backend.cpp
    src/sprite2d.cpp
    src/display_presentation.cpp
    src/local_multiplayer_presentation.cpp
    src/sprite_animation.cpp
    src/sprite_rig2d.cpp
    src/sprite_diagnostics.cpp
    src/render3d_diagnostics.cpp
    src/voxel_material_policy.cpp
    src/brick_palette.cpp
    src/brick_palette_asset_cooker.cpp
    src/render/brick_palette_shading.cpp
    src/render/radiance_cascades_2d.cpp
    src/voxel_material_switcher.cpp
    src/sprite_palette.cpp
    src/sprite_authoring.cpp
    src/tilemap2d.cpp
    src/tilemap_authoring.cpp
    src/physics2d.cpp
    src/character_controller2d.cpp
    src/game_world.cpp
    src/ground_query.cpp
    src/ground_fields.cpp
    src/ground_puddles.cpp
    src/voxel_textures_vp.cpp
    src/gameplay_runtime.cpp
    src/prototype_components.cpp
    src/racing_game.cpp
    src/water_ocean.cpp
    src/water_hydrodynamics.cpp
    src/water_volume.cpp
    src/underwater_optics.cpp
    src/submarine_dynamics.cpp
    src/water_wake.cpp
    src/water_coast.cpp
    src/water_surf.cpp
    src/water_vessel_dynamics.cpp
    src/water_game.cpp
    src/flying_game.cpp
    src/mecha_game.cpp
    src/mecha_leg_ik.cpp
    src/mecha_navigation.cpp
    src/flight_wind.cpp
    src/flight_aerodynamics.cpp
    src/prototype_game.cpp
    src/prototype_hud.cpp
    src/replication_contract.cpp
    src/network_simulation.cpp
    src/network_crypto.cpp
    src/network_udp.cpp
    src/network_runtime_services.cpp
    src/game_ui.cpp
    src/platform/game_settings_file.cpp
    src/game_ui_asset.cpp
    src/game_ui_localization.cpp
    src/material_parameter_collection.cpp
    src/material_mapping.cpp
    src/voxel_normal_map.cpp
    src/voxel_textures.cpp
    src/voxel_displacement.cpp
    src/material_layer_rules.cpp
    src/surface_marks.cpp
    src/weathering.cpp
    src/dashr_surface.cpp
    src/dashr_seam_map.cpp
    src/material_layers.cpp
    src/rgba8_png.cpp
    src/material_decal.cpp
    src/material_displacement.cpp
    src/procedural_noise.cpp
    src/material_authoring.cpp
    src/environment_lighting.cpp
    src/hdri.cpp
    src/spherical_harmonic_exponentials.cpp
    src/environment_lighting_asset.cpp
    src/gpu_material_parameter_collection.cpp
    src/master_material.cpp
    src/surface_wear.cpp
    src/caustic_lens.cpp
    src/caustic_picture.cpp
    src/gpu_material_buffer.cpp
    src/gpu_material_surface_detail.cpp
    src/gpu_material_mapping.cpp
    src/render_environment.cpp
    src/scene_looks.cpp
    src/material_bake_options.cpp
    src/gpu_render_environment.cpp
    src/dvox.cpp
    src/matrix4.cpp
    src/nurbs.cpp
    src/nurbs_construction.cpp
    src/nurbs_topology.cpp
    src/nurbs_modeling.cpp
    src/nurbs_attachment.cpp
    src/nurbs_curvature.cpp
    src/nurbs_tessellation.cpp
    src/nurbs_trimming.cpp
    src/nurbs_queries.cpp
    src/nurbs_degree.cpp
    src/polygon_asset.cpp
    src/polygon_tangents.cpp
    third_party/mikktspace/mikktspace.c
    src/text3d.cpp
    src/game_hud.cpp
    src/gabor_volume.cpp
    src/runtime_mesh_world.cpp
    src/runtime_text3d_world.cpp
    src/runtime_gabor_volume_world.cpp
    src/hybrid_geometry_world.cpp
    src/polygon_collision.cpp
    src/collision_hull.cpp
    src/collision_convex_set.cpp
    src/polygon_bvh.cpp
    src/hybrid_scene_manifest.cpp
    src/runtime_scene.cpp
    src/navigation_mesh.cpp
    src/navigation_geometry.cpp
    src/editable_mesh.cpp
    src/geometry_graph.cpp
    src/runtime_brickmap_world.cpp
    src/persistent_byte_heap.cpp
    src/ai/json.cpp
    src/ai/assistant.cpp
    src/ai/project_patch.cpp
    src/ai/named_tasks.cpp
    src/ai/mcp.cpp
    src/ai/live_editor_mcp.cpp
    src/ai/openai_responses.cpp
    src/editor_ai_assistant.cpp
    src/editor_tasks.cpp
    src/simulation_quality.cpp
    src/simulation_validation.cpp
    src/v235_foundations.cpp
    src/content_source.cpp
    src/game_manifest.cpp
    src/game_scene_loader.cpp
    src/solid_graph_asset.cpp
    src/game_save.cpp
    src/runtime_replay.cpp
)
add_library(dve::core ALIAS dve_core)
# mikktspace.c is ISO C in a CXX-only project; it compiles cleanly as C++.
set_source_files_properties(third_party/mikktspace/mikktspace.c PROPERTIES LANGUAGE CXX)
target_include_directories(dve_core PUBLIC $<BUILD_INTERFACE:${DVE_GENERATED_INCLUDE_DIR}>)
if(DVE_ENABLE_FLUODDITY)
    target_sources(dve_core PRIVATE src/fluoddity.cpp src/fluoddity_solver.cpp src/runtime_fluoddity_world.cpp)
    target_compile_definitions(dve_core PUBLIC DVE_ENABLE_FLUODDITY=1)
endif()
if(DVE_ENABLE_SOFT_BODIES)
    target_sources(dve_core PRIVATE src/soft_body.cpp src/soft_body_asset.cpp)
    target_compile_definitions(dve_core PUBLIC DVE_ENABLE_SOFT_BODIES=1)
endif()
if(DVE_ENABLE_CPU_HAIR)
    target_sources(dve_core PRIVATE src/cpu_hair.cpp src/cpu_hair_runtime.cpp)
    target_compile_definitions(dve_core PUBLIC DVE_ENABLE_CPU_HAIR=1)
endif()
if(DVE_ENABLE_VFX_PARTICLES)
    target_sources(dve_core PRIVATE src/vfx_particle_graph.cpp src/sprite_particle_renderer.cpp)
    target_compile_definitions(dve_core PUBLIC DVE_ENABLE_VFX_PARTICLES=1)
endif()
if(DVE_ENABLE_PBF_LIQUID)
    target_sources(dve_core PRIVATE src/liquid_pbf.cpp)
    target_compile_definitions(dve_core PUBLIC DVE_ENABLE_PBF_LIQUID=1)
endif()
if(DVE_ENABLE_SIMULATION_ENERGY_COMPILER)
    target_sources(dve_core PRIVATE src/simulation_energy.cpp)
    target_compile_definitions(dve_core PUBLIC DVE_ENABLE_SIMULATION_ENERGY_COMPILER=1)
endif()
if(DVE_ENABLE_BSPLINE_CLOTH)
    target_sources(dve_core PRIVATE src/bspline_cloth.cpp)
    target_compile_definitions(dve_core PUBLIC DVE_ENABLE_BSPLINE_CLOTH=1)
endif()
if(DVE_ENABLE_SOFT_BODIES AND DVE_ENABLE_BSPLINE_CLOTH)
    target_sources(dve_core PRIVATE src/deformable_runtime.cpp)
    target_compile_definitions(dve_core PUBLIC DVE_ENABLE_DEFORMABLE_RUNTIME=1)
endif()
if(DVE_ENABLE_GRID_FLUIDS)
    target_sources(dve_core PRIVATE src/grid_fluid.cpp)
    target_compile_definitions(dve_core PUBLIC DVE_ENABLE_GRID_FLUIDS=1)
endif()
if(DVE_ENABLE_RTP_PLUGIN AND NOT DVE_ENABLE_GRID_FLUIDS)
    message(STATUS "DVE_ENABLE_RTP_PLUGIN requires DVE_ENABLE_GRID_FLUIDS; disabling the RTP plugin for this configure")
    set(DVE_ENABLE_RTP_PLUGIN OFF)
endif()
if(DVE_ENABLE_RTP_PLUGIN)
    target_sources(dve_core PRIVATE src/rtp_plugin.cpp src/rtp_effect_timeline.cpp)
    target_compile_definitions(dve_core PUBLIC DVE_ENABLE_RTP_PLUGIN=1)
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/DveSlangShaders.cmake")
    dve_add_slang_shader_suite(dve_rtp_slang_shaders "${CMAKE_CURRENT_SOURCE_DIR}/shaders/rtp_shaders.slang")
endif()
if(DVE_ENABLE_FLIP_LIQUIDS)
    if(NOT DVE_ENABLE_GRID_FLUIDS)
        message(FATAL_ERROR "DVE_ENABLE_FLIP_LIQUIDS requires DVE_ENABLE_GRID_FLUIDS")
    endif()
    target_sources(dve_core PRIVATE src/flip_liquid.cpp)
    target_compile_definitions(dve_core PUBLIC DVE_ENABLE_FLIP_LIQUIDS=1)
endif()
if(DVE_GEOMETRY_MODE_NORMALIZED STREQUAL "VOXEL")
    target_compile_definitions(dve_core PUBLIC DVE_GEOMETRY_MODE_VOXEL=1)
elseif(DVE_GEOMETRY_MODE_NORMALIZED STREQUAL "POLYGON")
    target_compile_definitions(dve_core PUBLIC DVE_GEOMETRY_MODE_POLYGON=1)
else()
    target_compile_definitions(dve_core PUBLIC DVE_GEOMETRY_MODE_HYBRID=1)
endif()

add_executable(dve_material_system_demo apps/material_system_demo.cpp)
target_link_libraries(dve_material_system_demo PRIVATE dve::core)
add_executable(dve_pack apps/dve_pack.cpp)
target_link_libraries(dve_pack PRIVATE dve::core)
# Radiance Cascades Phase 1: CPU 2D reference bench (PNG shots + timing/error tables).
add_executable(dve_rc2d_bench apps/rc2d_bench.cpp)
target_link_libraries(dve_rc2d_bench PRIVATE dve::core)
add_executable(dve_material_audit apps/material_audit_v174.cpp)
target_link_libraries(dve_material_audit PRIVATE dve::core)
add_executable(dve_generate_sprite_assets_v218 apps/generate_sprite_assets_v218.cpp)
target_link_libraries(dve_generate_sprite_assets_v218 PRIVATE dve::core)
add_executable(dve_display_presentation_v221_demo apps/display_presentation_v221_demo.cpp)
target_link_libraries(dve_display_presentation_v221_demo PRIVATE dve::core)
add_executable(dve_render3d_diagnostics_v223_demo apps/render3d_diagnostics_v223_demo.cpp)
target_link_libraries(dve_render3d_diagnostics_v223_demo PRIVATE dve::core)
target_compile_definitions(dve_render3d_diagnostics_v223_demo PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
add_executable(dve_voxel_material_policy_v224_demo apps/voxel_material_policy_v224_demo.cpp)
target_link_libraries(dve_voxel_material_policy_v224_demo PRIVATE dve::core)
target_compile_definitions(dve_voxel_material_policy_v224_demo PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
add_executable(dve_cook_text3d apps/dve_cook_text3d.cpp)
target_link_libraries(dve_cook_text3d PRIVATE dve::core)
add_executable(dve_cook_gabor apps/dve_cook_gabor.cpp)
target_link_libraries(dve_cook_gabor PRIVATE dve::core)
add_executable(dve_erode_terrain apps/dve_erode_terrain.cpp)
target_link_libraries(dve_erode_terrain PRIVATE dve::core)
add_executable(dve_pointcloud_to_sdf apps/dve_pointcloud_to_sdf.cpp)
target_link_libraries(dve_pointcloud_to_sdf PRIVATE dve::core)
if(DVE_ENABLE_FLUODDITY)
    add_executable(dve_cook_fluoddity apps/dve_cook_fluoddity.cpp)
    target_link_libraries(dve_cook_fluoddity PRIVATE dve::core)
endif()
if(DVE_ENABLE_CPU_HAIR)
    add_executable(dve_cook_hair apps/dve_cook_hair.cpp)
    target_link_libraries(dve_cook_hair PRIVATE dve::core)
endif()

add_executable(dve_mcp_server apps/dve_mcp_server.cpp)
target_link_libraries(dve_mcp_server PRIVATE dve::core)
add_executable(dve_live_editor_mcp_proxy apps/dve_live_editor_mcp_proxy.cpp)
target_link_libraries(dve_live_editor_mcp_proxy PRIVATE dve::core)
add_executable(dve_ai_assistant_demo apps/ai_assistant_v139_demo.cpp)
target_link_libraries(dve_ai_assistant_demo PRIVATE dve::core)
add_executable(dve_playable_runtime_v145_demo apps/playable_runtime_v145_demo.cpp)
target_link_libraries(dve_playable_runtime_v145_demo PRIVATE dve::core)
add_executable(dve_network_simulation_v146_demo apps/network_simulation_v146_demo.cpp)
target_link_libraries(dve_network_simulation_v146_demo PRIVATE dve::core)
add_executable(dve_network_runtime_v147_demo apps/network_runtime_v147_demo.cpp)
target_link_libraries(dve_network_runtime_v147_demo PRIVATE dve::core)
add_executable(dve_network_transport_v148_demo apps/network_transport_v148_demo.cpp)
target_link_libraries(dve_network_transport_v148_demo PRIVATE dve::core)

find_package(Threads REQUIRED)
target_link_libraries(dve_core PUBLIC Threads::Threads)
if(WIN32)
    target_link_libraries(dve_core PUBLIC ws2_32)
endif()
if(DVE_ENABLE_TRACY)
    find_package(Tracy CONFIG REQUIRED)
    target_link_libraries(dve_core PUBLIC Tracy::TracyClient)
    target_compile_definitions(dve_core PUBLIC DVE_HAVE_TRACY=1 TRACY_ENABLE=1)
    message(STATUS "Tracy Profiler enabled (Tracy::TracyClient)")
endif()

if(DVE_BUILD_AUDIO_SYNTH)
    add_library(dve_audio_synth
        src/audio/midi.cpp
        src/audio/midi_input_session.cpp
        src/audio/midi_output_session.cpp
        src/audio/sample_map.cpp
        src/audio/sample_map_recipe.cpp
        src/audio/synthesizer.cpp
        src/audio/sequencer.cpp
        src/audio/synth_patch.cpp
        src/audio/sequencer.cpp
        src/audio/patch_genetics.cpp
        src/audio/patch_search.cpp  # Phase 6: evolutionary patch search (SYN-016)
        src/audio/attractor.cpp
        src/audio/generative_conductor.cpp
        src/audio/granular.cpp  # Phase 4: granular generator core (SYN-014)
        src/audio/spectral_analyzer.cpp  # Phase 5: offline spectral analyzer (SYN-015)
        src/audio/spectral.cpp  # Phase 5: spectral resynthesis oscillator (SYN-015)
        src/audio/spectral_profiler.cpp  # Phase 5: spectral CPU budgeting (SYN-015)
        src/audio/audio_features.cpp  # Phase 6: audio-to-synth feature extractor (SYN-016)
        src/audio/patch_evaluator.cpp  # Phase 6: offline render evaluator (SYN-016)
        src/audio/patch_search_browser.cpp  # Phase 6: candidate browser (SYN-016)
        src/audio/wavetable.cpp
        src/audio/wavetable_builder.cpp
        src/audio/physics_modulation.cpp
        src/audio/chiptune.cpp
        src/audio/chiptune_authoring.cpp
        src/audio/spatializer.cpp
        src/audio/ambisonics.cpp
        src/audio/spatial_transition.cpp
        src/audio/mixer.cpp
        src/audio/event_graph.cpp
        src/audio/destruction_audio.cpp
        src/audio/acoustics.cpp
        src/audio/audio_asset.cpp
        src/audio/audio_edit.cpp
        src/audio/audio_analysis.cpp
        src/audio/audio_recovery.cpp
        src/audio/interactive_music.cpp
        src/audio/audio_recorder.cpp
        src/audio/audio_device_capture.cpp
        src/audio/audio_metering.cpp
        src/audio/audio_repair.cpp
        src/audio/audio_time_stretch.cpp
        src/audio/audio_effects.cpp
        src/audio/clap_host.cpp
        src/audio/destruction_runtime.cpp
        src/audio/destruction_ingress.cpp
        src/audio/destruction_commit_coordinator.cpp
        src/audio/physics_contact_audio_accumulator.cpp
        src/audio/physics_contact_sink_adapter.cpp
        src/audio/reflection_runtime.cpp
        src/audio/acoustic_runtime.cpp
        src/audio/steam_audio.cpp
        src/audio/vehicle_audio.cpp
        src/audio/procedural/propulsion.cpp
        src/audio/procedural/solids.cpp
        src/audio/procedural/environment.cpp
        src/audio/procedural/voices.cpp
        src/audio/procedural/presets.cpp
        src/audio/firing_order.cpp
    src/audio/procedural/procedural_sound.cpp)
    add_library(dve::audio_synth ALIAS dve_audio_synth)
    target_include_directories(dve_audio_synth PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_compile_features(dve_audio_synth PUBLIC cxx_std_23)
    target_link_libraries(dve_audio_synth PUBLIC Threads::Threads)
    if(MSVC)
        target_compile_options(dve_audio_synth PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_audio_synth PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()

    # libsndfile: the pinned no-MPEG build by default, else the system one (cmake/DveSndFile.cmake).
    include(DveSndFile)
    if(DVE_SNDFILE_LINK)
        target_sources(dve_audio_synth PRIVATE src/audio/sndfile_decoder.cpp)
        target_link_libraries(dve_audio_synth PRIVATE ${DVE_SNDFILE_LINK})
        target_compile_definitions(dve_audio_synth PRIVATE DVE_HAVE_SNDFILE=1)
        message(STATUS "libsndfile (${DVE_SNDFILE_PROVIDER}): FLAC/Ogg/WAV import enabled")
    else()
        message(STATUS "libsndfile not found: native WAV import remains available")
    endif()

    if(DVE_ENABLE_FFMPEG_CLI_IMPORT)
        find_program(DVE_FFMPEG_EXECUTABLE NAMES ffmpeg)
        if(DVE_FFMPEG_EXECUTABLE)
            target_sources(dve_audio_synth PRIVATE src/audio/ffmpeg_cli_decoder.cpp)
            target_compile_definitions(dve_audio_synth PRIVATE
                DVE_HAVE_FFMPEG_CLI=1
                DVE_FFMPEG_EXECUTABLE_PATH="${DVE_FFMPEG_EXECUTABLE}")
            message(STATUS "FFmpeg found: MP3/MP4/M4A/AAC/Opus/WebM and broad media import enabled")
        else()
            message(STATUS "FFmpeg not found: native WAV and optional libsndfile import remain available")
        endif()
    endif()

    add_executable(dve_cook_audio apps/dve_cook_audio.cpp)
    target_link_libraries(dve_cook_audio PRIVATE dve::audio_synth)
    add_executable(dve_sound apps/dve_sound.cpp)
    target_link_libraries(dve_sound PRIVATE dve::audio_synth)
    add_executable(dve_bake_engine_audio apps/dve_bake_engine_audio.cpp)
    target_link_libraries(dve_bake_engine_audio PRIVATE dve::audio_synth)
    add_executable(dve_cook_chiptune apps/dve_cook_chiptune.cpp)
    target_link_libraries(dve_cook_chiptune PRIVATE dve::audio_synth)
    add_executable(dve_chiptune_tests tests/test_chiptune.cpp)
    target_link_libraries(dve_chiptune_tests PRIVATE dve::audio_synth)
    add_test(NAME dve_chiptune_tests COMMAND dve_chiptune_tests)
    add_executable(dve_chiptune_authoring_tests tests/test_chiptune_authoring_v217.cpp)
    target_link_libraries(dve_chiptune_authoring_tests PRIVATE dve::audio_synth)
    add_test(NAME dve_chiptune_authoring_tests COMMAND dve_chiptune_authoring_tests)

    add_library(dve_chiptune_vertical_slice src/chiptune_vertical_slice.cpp)
    add_library(dve::chiptune_vertical_slice ALIAS dve_chiptune_vertical_slice)
    target_include_directories(dve_chiptune_vertical_slice PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_compile_features(dve_chiptune_vertical_slice PUBLIC cxx_std_23)
    target_link_libraries(dve_chiptune_vertical_slice PUBLIC dve::core dve::audio_synth)
    if(MSVC)
        target_compile_options(dve_chiptune_vertical_slice PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_chiptune_vertical_slice PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()
    add_executable(dve_chiptune_vertical_slice_tests tests/test_chiptune_vertical_slice_v217.cpp)
    target_link_libraries(dve_chiptune_vertical_slice_tests PRIVATE dve::chiptune_vertical_slice)
    target_compile_definitions(dve_chiptune_vertical_slice_tests PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME dve_chiptune_vertical_slice_tests COMMAND dve_chiptune_vertical_slice_tests)
    add_executable(dve_chiptune_vertical_slice_demo apps/chiptune_vertical_slice_v217_demo.cpp)
    target_link_libraries(dve_chiptune_vertical_slice_demo PRIVATE dve::chiptune_vertical_slice)
    target_compile_definitions(dve_chiptune_vertical_slice_demo PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    if(DVE_ENABLE_VFX_PARTICLES)
        add_library(dve_sprite_vertical_slice_presentation src/sprite_vertical_slice_presentation.cpp)
        add_library(dve::sprite_vertical_slice_presentation ALIAS dve_sprite_vertical_slice_presentation)
        target_include_directories(dve_sprite_vertical_slice_presentation PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
        target_compile_features(dve_sprite_vertical_slice_presentation PUBLIC cxx_std_23)
        target_link_libraries(dve_sprite_vertical_slice_presentation PUBLIC dve::chiptune_vertical_slice dve::core)
        if(MSVC)
            target_compile_options(dve_sprite_vertical_slice_presentation PRIVATE /W4 /permissive-)
        else()
            target_compile_options(dve_sprite_vertical_slice_presentation PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
        endif()
        add_executable(dve_sprite_vertical_slice_v218_demo apps/sprite_vertical_slice_v218_demo.cpp)
        target_link_libraries(dve_sprite_vertical_slice_v218_demo PRIVATE dve::sprite_vertical_slice_presentation)
        target_compile_definitions(dve_sprite_vertical_slice_v218_demo PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
    add_executable(dve_cook_sample_map apps/dve_cook_sample_map.cpp)
    target_link_libraries(dve_cook_sample_map PRIVATE dve::audio_synth)
    add_executable(dve_wall_collapse_audio_demo apps/wall_collapse_audio_demo.cpp)
    target_link_libraries(dve_wall_collapse_audio_demo PRIVATE dve::audio_synth)
    add_executable(dve_audio_edit_demo apps/audio_edit_demo.cpp)
    target_link_libraries(dve_audio_edit_demo PRIVATE dve::audio_synth)

    if(DVE_ENABLE_RTMIDI)
        set(DVE_RTMIDI_TARGET "")
        find_package(RtMidi 6 CONFIG QUIET)
        if(TARGET RtMidi::rtmidi)
            set(DVE_RTMIDI_TARGET RtMidi::rtmidi)
        elseif(TARGET rtmidi)
            set(DVE_RTMIDI_TARGET rtmidi)
        endif()

        if(NOT DVE_RTMIDI_TARGET)
            find_path(RTMIDI_INCLUDE_DIR RtMidi.h PATH_SUFFIXES rtmidi)
            find_library(RTMIDI_LIBRARY NAMES rtmidi RtMidi)
            if(RTMIDI_INCLUDE_DIR AND RTMIDI_LIBRARY)
                add_library(dve_rtmidi_imported UNKNOWN IMPORTED)
                set_target_properties(dve_rtmidi_imported PROPERTIES
                    IMPORTED_LOCATION "${RTMIDI_LIBRARY}"
                    INTERFACE_INCLUDE_DIRECTORIES "${RTMIDI_INCLUDE_DIR}")
                set(DVE_RTMIDI_TARGET dve_rtmidi_imported)
            endif()
        endif()

        if(NOT DVE_RTMIDI_TARGET AND DVE_FETCH_RTMIDI)
            include(FetchContent)
            set(RTMIDI_BUILD_TESTING OFF CACHE BOOL "" FORCE)
            set(RTMIDI_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
            set(RTMIDI_BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
            set(RTMIDI_BUILD_MODULES OFF CACHE BOOL "" FORCE)
            FetchContent_Declare(RtMidi
                GIT_REPOSITORY https://github.com/thestk/rtmidi.git
                GIT_TAG 6.0.0
                GIT_SHALLOW TRUE)
            FetchContent_MakeAvailable(RtMidi)
            if(TARGET rtmidi)
                set(DVE_RTMIDI_TARGET rtmidi)
            endif()
        endif()

        if(DVE_RTMIDI_TARGET)
            target_sources(dve_audio_synth PRIVATE src/audio/rtmidi_backend.cpp)
            target_link_libraries(dve_audio_synth PRIVATE ${DVE_RTMIDI_TARGET})
            target_compile_definitions(dve_audio_synth PRIVATE DVE_HAVE_RTMIDI=1)
            message(STATUS "RtMidi found: native MIDI input/output enabled")
        else()
            message(STATUS "RtMidi not found: deterministic virtual MIDI remains available")
        endif()
    endif()

    if(DVE_ENABLE_STEAM_AUDIO)
        find_path(DVE_STEAM_AUDIO_INCLUDE_DIR phonon.h
            HINTS "${DVE_STEAM_AUDIO_ROOT}" "${DVE_STEAM_AUDIO_ROOT}/include"
            PATH_SUFFIXES include)
        find_library(DVE_STEAM_AUDIO_LIBRARY NAMES phonon steamaudio
            HINTS "${DVE_STEAM_AUDIO_ROOT}" "${DVE_STEAM_AUDIO_ROOT}/lib"
            PATH_SUFFIXES lib lib/linux-x64 lib/windows-x64 lib/osx)
        if(DVE_STEAM_AUDIO_INCLUDE_DIR AND DVE_STEAM_AUDIO_LIBRARY)
            add_library(dve_audio_spatial_steam src/audio/steam_audio_native.cpp)
            add_library(dve::audio_spatial_steam ALIAS dve_audio_spatial_steam)
            target_include_directories(dve_audio_spatial_steam PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS} PRIVATE ${DVE_STEAM_AUDIO_INCLUDE_DIR})
            target_compile_features(dve_audio_spatial_steam PUBLIC cxx_std_23)
            target_link_libraries(dve_audio_spatial_steam PUBLIC dve::audio_synth PRIVATE ${DVE_STEAM_AUDIO_LIBRARY})
            if(MSVC)
                target_compile_options(dve_audio_spatial_steam PRIVATE /W4 /permissive-)
            else()
                target_compile_options(dve_audio_spatial_steam PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
            endif()
            message(STATUS "Steam Audio SDK found: native HRTF adapter enabled")
        else()
            message(STATUS "Steam Audio SDK not found: neutral contract and fake-ABI tests remain enabled")
        endif()
    endif()
endif()

if(DVE_BUILD_PLATFORM)
    add_library(dve_platform
        src/platform/application_host.cpp
        src/platform/headless_application_host.cpp)
    add_library(dve::platform ALIAS dve_platform)
    target_include_directories(dve_platform PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_compile_features(dve_platform PUBLIC cxx_std_23)
    if(MSVC)
        target_compile_options(dve_platform PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_platform PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()
endif()

# SDL 3.4.12 is the pinned portability dependency. Installed packages are preferred; source
# fetching is explicit so offline and distro builds remain deterministic.
set(DVE_SDL3_TARGET "")
set(DVE_SDL3_FETCHED OFF)
if(DVE_BUILD_PLATFORM AND DVE_ENABLE_SDL3_HOST)
    # DVE_SDL3_PREFER_FETCH (with DVE_FETCH_SDL3) skips the installed package and links the
    # pinned SDL statically, so a shipped dve_player has no libSDL3.so dependency (decision D3).
    if(NOT (DVE_FETCH_SDL3 AND DVE_SDL3_PREFER_FETCH))
        find_package(SDL3 3.2 CONFIG QUIET)
    endif()
    if(TARGET SDL3::SDL3)
        set(DVE_SDL3_TARGET SDL3::SDL3)
    elseif(DVE_FETCH_SDL3)
        include(FetchContent)
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
        set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
        set(SDL_TESTS OFF CACHE BOOL "" FORCE)
        # SDL 3.4 hard-requires the XTest header when X11 is on; it is only used for
        # synthetic input, so build without it on hosts that lack libxtst-dev.
        if(UNIX AND NOT APPLE AND NOT DEFINED SDL_X11_XTEST)
            find_path(DVE_XTEST_INCLUDE_DIR X11/extensions/XTest.h)
            if(NOT DVE_XTEST_INCLUDE_DIR)
                message(STATUS "SDL3: X11/extensions/XTest.h not found, building with SDL_X11_XTEST=OFF")
                set(SDL_X11_XTEST OFF CACHE BOOL "" FORCE)
            endif()
        endif()
        FetchContent_Declare(SDL3
            URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.12/SDL3-3.4.12.tar.gz
            URL_HASH SHA256=f07b958a9ac5020fb7a44cadb957f658b2149c3c8abb4f63145fac9303249db7)
        FetchContent_MakeAvailable(SDL3)
        set(DVE_SDL3_FETCHED ON)
        if(TARGET SDL3::SDL3)
            set(DVE_SDL3_TARGET SDL3::SDL3)
        elseif(TARGET SDL3::SDL3-static)
            set(DVE_SDL3_TARGET SDL3::SDL3-static)
        endif()
    endif()

    if(DVE_SDL3_TARGET)
        add_library(dve_platform_sdl3 src/platform/sdl_application_host.cpp)
        add_library(dve::platform_sdl3 ALIAS dve_platform_sdl3)
        target_include_directories(dve_platform_sdl3 PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
        target_compile_features(dve_platform_sdl3 PUBLIC cxx_std_23)
        target_link_libraries(dve_platform_sdl3 PUBLIC dve::platform ${DVE_SDL3_TARGET})
        if(MSVC)
            target_compile_options(dve_platform_sdl3 PRIVATE /W4 /permissive-)
        else()
            target_compile_options(dve_platform_sdl3 PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
        endif()
        # SDL audio output/input devices. Shared by the desktop editor and dve_player.
        if(TARGET dve_audio_synth)
            add_library(dve_audio_sdl3 src/audio/sdl_synth_audio_device.cpp src/audio/sdl_audio_input_device.cpp)
            add_library(dve::audio_sdl3 ALIAS dve_audio_sdl3)
            target_include_directories(dve_audio_sdl3 PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
            target_compile_features(dve_audio_sdl3 PUBLIC cxx_std_23)
            target_link_libraries(dve_audio_sdl3 PUBLIC dve::audio_synth ${DVE_SDL3_TARGET})
            if(MSVC)
                target_compile_options(dve_audio_sdl3 PRIVATE /W4 /permissive-)
            else()
                target_compile_options(dve_audio_sdl3 PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
            endif()
            add_executable(dve_sound_lab apps/dve_sound_lab.cpp)
            target_link_libraries(dve_sound_lab PRIVATE dve::audio_sdl3)
        endif()
    else()
        message(STATUS "SDL3 3.2+ was not found; dve_desktop_editor is disabled (contract shim remains available to tests)")
    endif()
endif()

if(DVE_BUILD_RHI)
    add_library(dve_rhi
        src/rhi/device.cpp
        src/rhi/null_device.cpp
        src/rhi/pipeline_preparation.cpp)
    add_library(dve::rhi ALIAS dve_rhi)
    target_include_directories(dve_rhi PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_compile_features(dve_rhi PUBLIC cxx_std_23)
    if(MSVC)
        target_compile_options(dve_rhi PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_rhi PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()
    # UBSan vptr checks need IDevice's key function and typeinfo, which live in
    # dve_rhi. Core tests that only link dve_core would otherwise fail to link.
    if(DVE_SANITIZERS_ACTIVE)
        target_link_libraries(dve_core PUBLIC dve::rhi)
    endif()
endif()

if(DVE_BUILD_RHI AND DVE_ENABLE_VULKAN_BUFFER_BACKEND)
    add_library(dve_rhi_vulkan src/rhi/vulkan_device.cpp)
    add_library(dve::rhi_vulkan ALIAS dve_rhi_vulkan)
    target_include_directories(dve_rhi_vulkan PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS} PRIVATE src/rhi)
    target_compile_features(dve_rhi_vulkan PUBLIC cxx_std_23)
    target_link_libraries(dve_rhi_vulkan PUBLIC dve::rhi PRIVATE ${CMAKE_DL_LIBS})
    if(MSVC)
        target_compile_options(dve_rhi_vulkan PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_rhi_vulkan PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()
endif()

if(DVE_BUILD_DEVICE_TEST_RUNNER AND DVE_BUILD_RHI)
    add_library(dve_simulation_device_validation
        src/simulation_kernel_conformance.cpp
        src/simulation_production_conformance.cpp)
    add_library(dve::simulation_device_validation ALIAS dve_simulation_device_validation)
    target_include_directories(dve_simulation_device_validation PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_compile_features(dve_simulation_device_validation PUBLIC cxx_std_23)
    target_link_libraries(dve_simulation_device_validation PUBLIC dve::core dve::rhi)
    if(MSVC)
        target_compile_options(dve_simulation_device_validation PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_simulation_device_validation PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()

    add_executable(dve_device_test_runner apps/dve_device_test_runner.cpp)
    target_link_libraries(dve_device_test_runner PRIVATE dve::simulation_device_validation)
    target_compile_definitions(dve_device_test_runner PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    if(TARGET dve_rhi_vulkan)
        target_link_libraries(dve_device_test_runner PRIVATE dve::rhi_vulkan)
        target_compile_definitions(dve_device_test_runner PRIVATE DVE_DEVICE_RUNNER_HAS_VULKAN=1)
    endif()
endif()

if(DVE_BUILD_RHI)
    add_library(dve_render_bridge
        src/render/image_denoiser.cpp
    src/render/octahedral_impostor.cpp
    src/render/spatiotemporal_noise.cpp
    src/render/heightfield_gpu_sync.cpp
        src/render/brick_palette_rhi.cpp
        src/render/brick_palette_gpu_resolve.cpp
        src/render/brickmap_rhi_mirror.cpp
        src/render/rdv_bbv.cpp
        src/render/rdv_viewport.cpp
        src/render/mesh_rhi_mirror.cpp
        src/render/voxel_surface_mesher.cpp
        src/render/scene_voxel_grid.cpp
        src/render/dashr_atlas.cpp
        src/render/dashr_shell.cpp
        src/render/dashr_live_surface.cpp
        src/render/mesh_heap.cpp
        src/render/polygon_renderer.cpp
        src/render/texture_mips.cpp
        src/render/material_texture_bake.cpp
        src/render/material_bake_atlas.cpp
        src/render/layered_surface.cpp
        src/render/cpu_fog.cpp
        src/render/cpu_fog_cache.cpp
        src/render/sprite_renderer.cpp
        src/render/texture_residency.cpp
        src/render/material_bake_residency.cpp
        src/render/normal_bc5_codec.cpp
        src/render/texture_preview.cpp
        src/render/text3d_renderer.cpp
        src/render/gabor_volume_renderer.cpp
        src/render/camera_frame_graph.cpp
        src/render/multi_surface_presenter.cpp
        src/render/voxel_lighting_plan.cpp
        src/render/cascaded_shadow_map.cpp
        src/render/distance_field.cpp
        src/render/object_sdf.cpp
        src/render/shadow_triangles.cpp
        src/render/baked_shadows.cpp
        src/render/shadow_volumes.cpp
        src/render/virtual_shadow_map.cpp
        src/render/light_probe_bake.cpp
        src/render/bitmask_soft_shadow.cpp
        src/render/cascaded_shadow_atlas.cpp
        src/render/environment_lighting_gpu.cpp
        src/render/ray_lighting_reference.cpp
        src/render/ambient_occlusion.cpp
        src/render/surface_shading.cpp
        src/render/paint_wear.cpp
        src/render/atmosphere.cpp
        src/render/scene_lighting.cpp
        src/render/ies_profile.cpp
        src/render/material_bsdf.cpp
        src/render/volumetric_fog.cpp
        src/render/ambient_occlusion_gpu.cpp
        src/render/atmosphere_gpu.cpp
        src/render/live_environment_renderer.cpp
        src/render/live_optical_scene.cpp
        src/render/material_resource_residency.cpp
        src/render/main_material_table.cpp
        src/render/shadow_material_table.cpp
        src/render/voxel_reference_renderer.cpp
        src/render/radiance_cascades_spwi.cpp
        src/render/optical_scene.cpp
        src/render/spectral_thin_film.cpp
        src/render/caustic_photons.cpp
        src/render/caustic_map.cpp
        src/render/subsurface.cpp
        src/render/subsurface_random_walk.cpp
        src/render/subsurface_transmission.cpp
        src/render/radiance_cascade_gpu_probes.cpp
        src/render/simulation_gpu.cpp)
    if(DVE_ENABLE_CPU_HAIR)
        target_sources(dve_render_bridge PRIVATE src/render/cpu_hair_renderer.cpp)
    endif()
    add_library(dve::render_bridge ALIAS dve_render_bridge)

    add_executable(dve_bake_material apps/dve_bake_material.cpp)
    target_link_libraries(dve_bake_material PRIVATE dve::render_bridge)
    add_executable(dve_thin_film_swatches tools/render_thin_film_swatches.cpp)
    target_link_libraries(dve_thin_film_swatches PRIVATE dve::render_bridge)
    add_executable(dve_cpu_fog_bench apps/cpu_fog_bench.cpp)
    target_link_libraries(dve_cpu_fog_bench PRIVATE dve::render_bridge)
    target_include_directories(dve_render_bridge PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_compile_features(dve_render_bridge PUBLIC cxx_std_23)
    target_link_libraries(dve_render_bridge PUBLIC dve::core dve::rhi PRIVATE ${CMAKE_DL_LIBS})
    if(DVE_ENABLE_VFX_PARTICLES)
        target_sources(dve_render_bridge PRIVATE src/render/vfx_gpu_executor.cpp)
    endif()
    target_sources(dve_render_bridge PRIVATE
        src/render/openpbr_restir_gpu_executor.cpp
        src/render/water_whitewater_gpu_executor.cpp
        src/render/terrain_erosion_gpu.cpp
        src/render/xpbd_cloth_gpu.cpp
        src/render/grid_fluid_gpu.cpp
        src/render/hair_strand_gpu.cpp
        src/render/bspline_cloth_gpu.cpp
        src/render/rigid_debris_gpu.cpp
        src/render/deformable_ground_gpu.cpp)
    if(MSVC)
        target_compile_options(dve_render_bridge PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_render_bridge PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()
    add_executable(dve_gabor_volume_v151_demo apps/gabor_volume_v151_demo.cpp)
    target_link_libraries(dve_gabor_volume_v151_demo PRIVATE dve::render_bridge)
    add_executable(dve_material_preview apps/material_preview_v174.cpp)
    target_link_libraries(dve_material_preview PRIVATE dve::render_bridge)
    add_executable(dve_rc_spwi_bench apps/rc_spwi_bench.cpp)
    target_link_libraries(dve_rc_spwi_bench PRIVATE dve::render_bridge)
endif()

if(DVE_BUILD_ASSET_COOKER OR DVE_BUILD_BENCHMARK OR DVE_BUILD_EDITOR OR DVE_BUILD_TESTS)
    add_executable(dve_geometry_graph_bake apps/dve_geometry_graph_bake.cpp)
    target_link_libraries(dve_geometry_graph_bake PRIVATE dve::core)
endif()

if(DVE_BUILD_ASSET_COOKER OR DVE_BUILD_BENCHMARK OR DVE_BUILD_EDITOR OR
   (DVE_BUILD_TESTS AND DVE_BUILD_ASSET_PIPELINE_TESTS))
    find_package(PNG REQUIRED)
    find_package(JPEG REQUIRED)
    add_library(dve_meshoptimizer_remesh STATIC
        third_party/meshoptimizer_v1_3/src/allocator.cpp
        third_party/meshoptimizer_v1_3/src/indexgenerator.cpp
        third_party/meshoptimizer_v1_3/src/remesher.cpp
        third_party/meshoptimizer_v1_3/src/tangentspace.cpp)
    target_include_directories(dve_meshoptimizer_remesh PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/meshoptimizer_v1_3/src)
    target_compile_features(dve_meshoptimizer_remesh PUBLIC cxx_std_11)

    add_library(dve_asset_pipeline
        src/asset_cooker.cpp
        src/inverse_mask.cpp
        src/inverse_optics.cpp
        src/manufacturing.cpp
        src/inverse_lantern.cpp
        src/inverse_engraving.cpp
        src/mapsynth.cpp
        src/mapsynth_relief.cpp
        src/peel.cpp
        src/scratch_finish.cpp
        src/mapsynth_generator.cpp
        src/editor_materials.cpp
        src/polygon_cooker.cpp
        src/rig_cooker.cpp
        src/brick_palette_asset_pipeline.cpp
        src/heightmap_terrain.cpp
        src/mesh_remesh.cpp)
    add_library(dve::asset_pipeline ALIAS dve_asset_pipeline)
    target_include_directories(dve_asset_pipeline PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_compile_features(dve_asset_pipeline PUBLIC cxx_std_23)
    target_link_libraries(dve_asset_pipeline PUBLIC dve::core PNG::PNG JPEG::JPEG ZLIB::ZLIB
        PRIVATE dve_meshoptimizer_remesh)
    if(MSVC)
        target_compile_options(dve_asset_pipeline PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_asset_pipeline PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()

    add_library(dve_sprite_tools
        src/editor_sprite_authoring.cpp
        src/sprite_palette_authoring.cpp
        src/sprite_animation_authoring.cpp
        src/sprite_animation_graph_renderer.cpp
        src/sprite_production_tools.cpp
        src/sprite_pixel_art.cpp)
    add_library(dve::sprite_tools ALIAS dve_sprite_tools)
    target_include_directories(dve_sprite_tools PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_compile_features(dve_sprite_tools PUBLIC cxx_std_23)
    target_link_libraries(dve_sprite_tools PUBLIC dve::core PNG::PNG JPEG::JPEG)
    if(MSVC)
        target_compile_options(dve_sprite_tools PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_sprite_tools PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()

    add_executable(dve_cook_heightmap apps/dve_cook_heightmap.cpp)
    target_link_libraries(dve_cook_heightmap PRIVATE dve::asset_pipeline)
    add_executable(dve_cook_mote apps/dve_cook_mote.cpp)
    target_link_libraries(dve_cook_mote PRIVATE dve::asset_pipeline)

    # Solid node graphs (docs/SOLID_GRAPHS.md): .graph -> .dvox / .dmesh / a project for dve_player
    add_executable(dve_cook_solid_graph apps/dve_cook_solid_graph.cpp)
    target_link_libraries(dve_cook_solid_graph PRIVATE dve::core)
    add_executable(dve_solid_graph_editor apps/dve_solid_graph_editor.cpp) # in the browser, this computer only
    target_link_libraries(dve_solid_graph_editor PRIVATE dve::core)
    if(WIN32)
        target_link_libraries(dve_solid_graph_editor PRIVATE ws2_32)
    endif()

    add_executable(dve_cook_sprite apps/dve_cook_sprite.cpp)
    target_link_libraries(dve_cook_sprite PRIVATE dve::sprite_tools)
    add_executable(dve_sprite_authoring_v222_demo apps/sprite_authoring_v222_demo.cpp)
    target_link_libraries(dve_sprite_authoring_v222_demo PRIVATE dve::sprite_tools)
    target_compile_definitions(dve_sprite_authoring_v222_demo PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_executable(dve_generate_sprite_authoring_assets_v222 apps/generate_sprite_authoring_assets_v222.cpp)
    target_link_libraries(dve_generate_sprite_authoring_assets_v222 PRIVATE dve::sprite_tools)
endif()

if(DVE_BUILD_EDITOR)
    if(NOT DVE_BUILD_AUDIO_SYNTH)
        message(FATAL_ERROR "DVE_BUILD_EDITOR requires DVE_BUILD_AUDIO_SYNTH=ON")
    endif()
    if(NOT DVE_BUILD_PLATFORM)
        message(FATAL_ERROR "DVE_BUILD_EDITOR requires DVE_BUILD_PLATFORM=ON")
    endif()
    add_library(dve_editor
        src/editor_document.cpp
        src/editor_scene_export.cpp
        src/editor_scene_composition.cpp
        src/editor_component_inspector.cpp
        src/editor_control_rig.cpp
        src/editor_prefab.cpp
        src/editor_command.cpp
        src/editor_voxel_slice.cpp
        src/editor_slice_interaction.cpp
        src/editor_voxel_boolean.cpp
        src/editor_voxel_join.cpp
        src/editor_number_field.cpp
        src/editor_duplicate_special.cpp
        src/editor_voxel_selection.cpp
        src/editor_scatter.cpp
        src/editor_polygon.cpp
        src/editor_mirror.cpp
        src/editor_selection_query.cpp
        src/editor_native_select_by_property.cpp
        src/editor_selection_sets.cpp
        src/editor_native_selection_sets.cpp
        src/editor_native_snap_targets.cpp
        src/editor_native_real_scale.cpp
        src/editor_native_pivot_edit.cpp
        src/editor_native_cad_detail.cpp
        src/editor_native_exact_tube.cpp
        src/editor_native_picture_glass.cpp
        src/editor_native_cad_guard.cpp
        src/editor_native_cad_measure.cpp
        src/editor_native_cad_step.cpp
        src/editor_modeling_topology.cpp
        src/editor_nurbs.cpp
        src/editor_nurbs_surface.cpp
        src/editor_native_nurbs_surface.cpp
        src/editor_native_nurbs.cpp
        src/editor_native_nurbs_construction.cpp
        src/editor_native_nurbs_topology.cpp
        src/editor_native_nurbs_curvature.cpp
        src/editor_native_nurbs_transform.cpp
        src/editor_nurbs_tessellation.cpp
        src/editor_nurbs_seam.cpp
        src/editor_nurbs_reuse.cpp
        src/editor_subdivision.cpp
        src/editor_native_polygon.cpp
        src/editor_native_mesh_authoring.cpp
        src/editor_native_selection_filters.cpp
        src/editor_native_selection_shapes.cpp
        src/editor_mesh_boolean.cpp
        src/editor_edge_bevel.cpp
        src/editor_exact_cad.cpp
        src/editor_exact_tube.cpp
        src/editor_topology.cpp
        src/editor_mesh_displacement.cpp
        src/editor_uv.cpp
        src/editor_model_import.cpp
        src/editor_tools.cpp
        src/editor_workspace.cpp
        src/editor_workspace_state.cpp
        src/platform/editor_workspace_file.cpp
        src/editor_play_session.cpp
        src/editor_asset_browser.cpp
        src/editor_ai_tools.cpp
        src/editor_settings.cpp
        src/editor_ui_zoom.cpp
        src/editor_text_encoding.cpp
        src/editor_piano_keyboard.cpp
        src/editor_midi.cpp
        src/editor_shortcuts.cpp
        src/editor_camera_sequencer.cpp
        src/editor_cinematic_camera.cpp
        src/editor_import_workflow.cpp
        src/editor_import_preview.cpp
        src/editor_project.cpp
        src/editor_file_workflow.cpp
        src/editor_material_presets.cpp
        src/editor_racing.cpp
        src/editor_flying.cpp
        src/editor_mecha.cpp
        src/editor_water.cpp
        src/editor_submarine.cpp
        src/editor_prototype.cpp
        src/editor_native_prototype.cpp
        src/editor_material_bake.cpp
        src/editor_material_inspection.cpp
        src/editor_material_preview.cpp
        src/editor_native_materials.cpp
        src/editor_text3d.cpp
        src/editor_viewport.cpp
        src/editor_diagnostics.cpp
        src/editor_diagnostics_background.cpp
        src/editor_accessibility.cpp
        src/editor_native.cpp
        src/editor_native_workspace.cpp
        src/editor_native_renderer.cpp
        src/editor_synth.cpp
        src/editor_chiptune.cpp
        src/editor_audio.cpp
        src/editor_audio_timeline.cpp
        src/editor_audio_workspace.cpp
        src/editor_audio_event.cpp
        src/editor_platform_bridge.cpp)
    if(TARGET dve_render_bridge)
        target_link_libraries(dve_editor PUBLIC dve::render_bridge)
        target_compile_definitions(dve_editor PRIVATE DVE_EDITOR_MATERIAL_PREVIEW_RENDERER=1)
    endif()
    add_library(dve::editor ALIAS dve_editor)
    add_executable(dve_create_racing apps/dve_create_racing.cpp)
    target_link_libraries(dve_create_racing PRIVATE dve::editor)
    add_executable(dve_create_submarine apps/dve_create_submarine.cpp)
    target_link_libraries(dve_create_submarine PRIVATE dve::editor)
    add_executable(dve_create_water apps/dve_create_water.cpp)
    target_link_libraries(dve_create_water PRIVATE dve::editor)
    add_executable(dve_create_mecha apps/dve_create_mecha.cpp)
    target_link_libraries(dve_create_mecha PRIVATE dve::editor)
    add_executable(dve_create_flying apps/dve_create_flying.cpp)
    target_link_libraries(dve_create_flying PRIVATE dve::editor)
    add_executable(dve_create_prototype apps/dve_create_prototype.cpp)
    target_link_libraries(dve_create_prototype PRIVATE dve::editor)
    target_include_directories(dve_editor PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_compile_features(dve_editor PUBLIC cxx_std_23)
    target_link_libraries(dve_editor PUBLIC dve::core dve::asset_pipeline dve::sprite_tools dve::platform dve::audio_synth)
    if(TARGET dve_sprite_vertical_slice_presentation)
        target_link_libraries(dve_editor PUBLIC dve::sprite_vertical_slice_presentation)
    endif()
    if(MSVC)
        target_compile_options(dve_editor PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_editor PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()
    if(TARGET dve_render_bridge)
        add_executable(dve_material_preset_gallery apps/material_preset_gallery.cpp)
        target_link_libraries(dve_material_preset_gallery PRIVATE dve::editor)
    endif()
    add_executable(dve_editor_demo apps/dve_editor_demo.cpp)
    target_link_libraries(dve_editor_demo PRIVATE dve::editor)
    add_executable(dve_asset_index apps/dve_asset_index.cpp)
    target_link_libraries(dve_asset_index PRIVATE dve::editor)
    add_executable(dve_prefab_tool apps/dve_prefab_tool.cpp)
    target_link_libraries(dve_prefab_tool PRIVATE dve::editor)
    # Offline editor-scene -> DVOXSCENE + .dvox exporter (packaging Phase 4, decision D2).
    add_executable(dve_export_scene apps/dve_export_scene.cpp)
    target_link_libraries(dve_export_scene PRIVATE dve::editor)
    add_executable(dve_camera_settings_v135_demo apps/camera_settings_v135_demo.cpp)
    target_link_libraries(dve_camera_settings_v135_demo PRIVATE dve::editor)
    add_executable(dve_camera_runtime_v136_demo apps/camera_runtime_v136_demo.cpp)
    target_link_libraries(dve_camera_runtime_v136_demo PRIVATE dve::editor)
    add_executable(dve_camera_render_v137_demo apps/camera_render_v137_demo.cpp)
    target_link_libraries(dve_camera_render_v137_demo PRIVATE dve::editor dve::render_bridge)
    add_executable(dve_shortcut_system_v138_demo apps/shortcut_system_v138_demo.cpp)
    target_link_libraries(dve_shortcut_system_v138_demo PRIVATE dve::editor)
    add_executable(dve_ai_assistant_editor_v139_demo apps/ai_assistant_editor_v139_demo.cpp)
    target_link_libraries(dve_ai_assistant_editor_v139_demo PRIVATE dve::editor)
    add_executable(dve_audio_workstation_v130_demo apps/audio_workstation_v130_demo.cpp)
    target_link_libraries(dve_audio_workstation_v130_demo PRIVATE dve::editor)

    if(DVE_BUILD_NATIVE_EDITOR AND TARGET dve_platform_sdl3)
        add_library(dve_editor_sdl_canvas src/editor_sdl_canvas.cpp)
        add_library(dve::editor_sdl_canvas ALIAS dve_editor_sdl_canvas)
        target_include_directories(dve_editor_sdl_canvas PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
        target_compile_features(dve_editor_sdl_canvas PUBLIC cxx_std_23)
        target_link_libraries(dve_editor_sdl_canvas PUBLIC dve::editor dve::platform_sdl3 ${DVE_SDL3_TARGET})
        # Optional scalable text for UI zoom. Without SDL3_ttf the canvas uses SDL's debug font
        # with integer magnification (still zoomed and legible, just blockier).
        if(DVE_ENABLE_SDL3_TTF AND DVE_SDL3_FETCHED)
            # An installed SDL3_ttf links the installed (shared) SDL3, which cannot be mixed
            # with the pinned static SDL.
            message(STATUS "DVE SDL editor text: SDL3_ttf skipped with the fetched static SDL3, using scaled debug text")
        elseif(DVE_ENABLE_SDL3_TTF)
            find_package(SDL3_ttf CONFIG QUIET)
            if(TARGET SDL3_ttf::SDL3_ttf)
                target_link_libraries(dve_editor_sdl_canvas PRIVATE SDL3_ttf::SDL3_ttf)
                target_compile_definitions(dve_editor_sdl_canvas PRIVATE DVE_HAVE_SDL_TTF=1)
                message(STATUS "DVE SDL editor text: SDL3_ttf ${SDL3_ttf_VERSION}")
            else()
                message(STATUS "DVE SDL editor text: SDL3_ttf not found, using scaled debug text")
            endif()
        else()
            message(STATUS "DVE SDL editor text: SDL3_ttf disabled, using scaled debug text")
        endif()
        if(MSVC)
            target_compile_options(dve_editor_sdl_canvas PRIVATE /W4 /permissive-)
        else()
            target_compile_options(dve_editor_sdl_canvas PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
        endif()
        add_executable(dve_desktop_editor apps/dve_desktop_editor.cpp)
        target_link_libraries(dve_desktop_editor PRIVATE dve::editor_sdl_canvas dve::audio_sdl3)
    endif()

    if(DVE_BUILD_NATIVE_EDITOR AND DVE_BUILD_LEGACY_X11_HOST AND UNIX AND NOT APPLE)
        find_package(X11 QUIET)
        if(X11_FOUND)
            add_executable(dve_native_editor_x11 apps/dve_native_editor_x11.cpp)
            target_include_directories(dve_native_editor_x11 PRIVATE ${X11_INCLUDE_DIR})
            target_link_libraries(dve_native_editor_x11 PRIVATE dve::editor ${X11_LIBRARIES})
            target_compile_definitions(dve_native_editor_x11 PRIVATE DVE_HAVE_X11=1)
            # UI zoom: crisp scalable text via Xft when available; otherwise the host picks the
            # largest core misc-fixed bitmap face (6x13 .. 10x20) that fits the zoomed text size.
            set(DVE_X11_TEXT "core bitmap fonts")
            if(DVE_ENABLE_XFT)
                find_package(PkgConfig QUIET)
                if(PkgConfig_FOUND)
                    pkg_check_modules(DVE_XFT QUIET IMPORTED_TARGET xft)
                    if(DVE_XFT_FOUND)
                        target_link_libraries(dve_native_editor_x11 PRIVATE PkgConfig::DVE_XFT)
                        target_compile_definitions(dve_native_editor_x11 PRIVATE DVE_HAVE_XFT=1)
                        set(DVE_X11_TEXT "Xft ${DVE_XFT_VERSION}")
                    endif()
                endif()
            endif()
            message(STATUS "DVE X11 editor text: ${DVE_X11_TEXT}")
        else()
            message(STATUS "X11 development files were not found; native editor executable is disabled")
        endif()
    endif()
endif()

if(DVE_BUILD_OPENXR_VULKAN_BRIDGE AND NOT DVE_BUILD_OPENXR_PROBE)
    message(FATAL_ERROR "DVE_BUILD_OPENXR_VULKAN_BRIDGE requires DVE_BUILD_OPENXR_PROBE=ON")
endif()

if(DVE_BUILD_OPENXR_PROBE)
    if(NOT DVE_OPENXR_INCLUDE_DIR)
        find_path(DVE_OPENXR_DISCOVERED_INCLUDE_DIR openxr/openxr.h)
        set(DVE_OPENXR_INCLUDE_DIR "${DVE_OPENXR_DISCOVERED_INCLUDE_DIR}")
    endif()
    if(NOT EXISTS "${DVE_OPENXR_INCLUDE_DIR}/openxr/openxr.h")
        message(FATAL_ERROR "DVE_BUILD_OPENXR_PROBE requires OpenXR headers; set DVE_OPENXR_INCLUDE_DIR to the SDK include directory")
    endif()
    add_library(dve_xr_session_loop STATIC src/xr/session_loop.cpp src/xr/openxr_driver.cpp
        src/xr/openxr_events.cpp src/xr/openxr_views.cpp src/xr/openxr_resources.cpp
        src/xr/openxr_stereo_renderer.cpp src/xr/openxr_configuration.cpp src/xr/projection.cpp)
    target_compile_features(dve_xr_session_loop PUBLIC cxx_std_17)
    target_include_directories(dve_xr_session_loop PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include" "${DVE_OPENXR_INCLUDE_DIR}")
    if(DVE_BUILD_TESTS)
        add_executable(dve_xr_session_loop_tests tests/xr/test_session_loop.cpp)
        target_link_libraries(dve_xr_session_loop_tests PRIVATE dve_xr_session_loop)
        add_test(NAME dve_xr_session_loop_tests COMMAND dve_xr_session_loop_tests)
        add_executable(dve_openxr_driver_tests tests/xr/test_openxr_driver.cpp)
        target_link_libraries(dve_openxr_driver_tests PRIVATE dve_xr_session_loop)
        add_test(NAME dve_openxr_driver_tests COMMAND dve_openxr_driver_tests)
        add_executable(dve_openxr_events_views_tests tests/xr/test_openxr_events_views.cpp)
        target_link_libraries(dve_openxr_events_views_tests PRIVATE dve_xr_session_loop)
        add_test(NAME dve_openxr_events_views_tests COMMAND dve_openxr_events_views_tests)
        add_executable(dve_openxr_resources_tests tests/xr/test_openxr_resources.cpp)
        target_link_libraries(dve_openxr_resources_tests PRIVATE dve_xr_session_loop)
        add_test(NAME dve_openxr_resources_tests COMMAND dve_openxr_resources_tests)
        add_executable(dve_openxr_projection_tests tests/xr/test_projection.cpp)
        target_link_libraries(dve_openxr_projection_tests PRIVATE dve_xr_session_loop)
        add_test(NAME dve_openxr_projection_tests COMMAND dve_openxr_projection_tests)
        add_executable(dve_openxr_stereo_renderer_tests tests/xr/test_openxr_stereo_renderer.cpp)
        target_link_libraries(dve_openxr_stereo_renderer_tests PRIVATE dve_xr_session_loop)
        add_test(NAME dve_openxr_stereo_renderer_tests COMMAND dve_openxr_stereo_renderer_tests)
        add_executable(dve_openxr_configuration_tests tests/xr/test_openxr_configuration.cpp)
        target_link_libraries(dve_openxr_configuration_tests PRIVATE dve_xr_session_loop)
        add_test(NAME dve_openxr_configuration_tests COMMAND dve_openxr_configuration_tests)
    endif()
    add_executable(dve_openxr_probe src/xr/openxr_probe.cpp)
    target_compile_features(dve_openxr_probe PRIVATE cxx_std_17)
    target_include_directories(dve_openxr_probe PRIVATE "${DVE_OPENXR_INCLUDE_DIR}")
    target_link_libraries(dve_openxr_probe PRIVATE ${CMAKE_DL_LIBS})
    if(DVE_BUILD_OPENXR_VULKAN_BRIDGE)
        if(NOT DVE_VULKAN_INCLUDE_DIR)
            find_path(DVE_VULKAN_DISCOVERED_INCLUDE_DIR vulkan/vulkan.h)
            set(DVE_VULKAN_INCLUDE_DIR "${DVE_VULKAN_DISCOVERED_INCLUDE_DIR}")
        endif()
        if(NOT EXISTS "${DVE_VULKAN_INCLUDE_DIR}/vulkan/vulkan.h")
            message(FATAL_ERROR "OpenXR Vulkan bridge requires Vulkan headers; set DVE_VULKAN_INCLUDE_DIR")
        endif()
        add_library(dve_openxr_vulkan STATIC src/xr/openxr_vulkan.cpp)
        target_compile_features(dve_openxr_vulkan PUBLIC cxx_std_17)
        target_include_directories(dve_openxr_vulkan PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include" "${DVE_OPENXR_INCLUDE_DIR}" "${DVE_VULKAN_INCLUDE_DIR}")
        if(DVE_BUILD_TESTS)
            add_executable(dve_openxr_vulkan_tests tests/xr/test_openxr_vulkan.cpp)
            target_link_libraries(dve_openxr_vulkan_tests PRIVATE dve_openxr_vulkan)
            add_test(NAME dve_openxr_vulkan_tests COMMAND dve_openxr_vulkan_tests)
        endif()
    endif()
    if(DVE_BUILD_TESTS AND UNIX)
        find_package(Python3 COMPONENTS Interpreter QUIET)
        if(Python3_Interpreter_FOUND)
            add_library(dve_fake_openxr_loader SHARED tests/xr/fake_openxr_loader.cpp)
            target_compile_features(dve_fake_openxr_loader PRIVATE cxx_std_17)
            target_include_directories(dve_fake_openxr_loader PRIVATE "${DVE_OPENXR_INCLUDE_DIR}")
            add_test(NAME dve_openxr_probe_tests COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/xr/test_probe.py"
                "$<TARGET_FILE:dve_openxr_probe>" "$<TARGET_FILE:dve_fake_openxr_loader>")
        else()
            message(STATUS "OpenXR probe tests skipped: Python3 interpreter unavailable")
        endif()
    endif()
endif()

if(DVE_BUILD_TESTS)
    add_executable(dve_collision_convex_set_tests tests/test_collision_convex_set.cpp)
    target_link_libraries(dve_collision_convex_set_tests PRIVATE dve::core)
    add_test(NAME dve_collision_convex_set_tests COMMAND dve_collision_convex_set_tests)
    add_executable(dve_v235_foundations_tests tests/test_v235_foundations.cpp)
    target_link_libraries(dve_v235_foundations_tests PRIVATE dve::core)
    add_test(NAME dve_v235_foundations_tests COMMAND dve_v235_foundations_tests)
    add_executable(dve_rc2d_tests tests/test_radiance_cascades_2d.cpp)
    target_link_libraries(dve_rc2d_tests PRIVATE dve::core)
    add_test(NAME dve_rc2d_tests COMMAND dve_rc2d_tests)
    set_tests_properties(dve_rc2d_tests PROPERTIES PROCESSORS 2)
    if(TARGET manifold AND DVE_ENABLE_PRINT_EXPORT)
        add_executable(dve_print_export_tests tests/test_print_export.cpp)
        target_link_libraries(dve_print_export_tests PRIVATE dve::core manifold)
        add_test(NAME dve_print_export_tests COMMAND dve_print_export_tests)
    endif()

    enable_testing()

    # Compile the real workers directly so the safety check can run without a full editor build.
    add_executable(dve_worker_safety_tests tests/test_worker_safety.cpp src/job_system.cpp src/editor_tasks.cpp)
    target_include_directories(dve_worker_safety_tests PRIVATE ${DVE_PUBLIC_INCLUDE_DIRS} ${DVE_GENERATED_INCLUDE_DIR})
    target_compile_features(dve_worker_safety_tests PRIVATE cxx_std_23)
    target_link_libraries(dve_worker_safety_tests PRIVATE Threads::Threads)
    add_test(NAME dve_worker_safety_tests COMMAND dve_worker_safety_tests)
    set_tests_properties(dve_worker_safety_tests PROPERTIES TIMEOUT 60)

    add_executable(dve_voxel_concurrency_tests tests/test_voxel_concurrency.cpp)
    target_link_libraries(dve_voxel_concurrency_tests PRIVATE dve::core)
    add_test(NAME dve_voxel_concurrency_tests COMMAND dve_voxel_concurrency_tests)
    set_tests_properties(dve_voxel_concurrency_tests PROPERTIES TIMEOUT 120)

    add_executable(dve_voxel_boolean_tests tests/test_voxel_boolean.cpp)
    target_link_libraries(dve_voxel_boolean_tests PRIVATE dve::core)
    add_test(NAME dve_voxel_boolean_tests COMMAND dve_voxel_boolean_tests)
    add_executable(dve_camera_system_tests tests/test_camera_system.cpp)
    target_link_libraries(dve_camera_system_tests PRIVATE dve::core)
    add_test(NAME dve_camera_system_tests COMMAND dve_camera_system_tests)
    add_executable(dve_tilemap2d_tests tests/test_tilemap2d.cpp)
    target_link_libraries(dve_tilemap2d_tests PRIVATE dve::core)
    add_test(NAME dve_tilemap2d_tests COMMAND dve_tilemap2d_tests)
    add_executable(dve_v213_tilemap_authoring_tests tests/test_tilemap_authoring_v213.cpp)
    target_link_libraries(dve_v213_tilemap_authoring_tests PRIVATE dve::core)
    add_test(NAME dve_v213_tilemap_authoring_tests COMMAND dve_v213_tilemap_authoring_tests)
    if(DVE_ENABLE_CPU_HAIR)
        add_executable(dve_v216_mainline_merge_tests tests/test_v216_mainline_merge.cpp)
        target_link_libraries(dve_v216_mainline_merge_tests PRIVATE dve::core)
        add_test(NAME dve_v216_mainline_merge_tests COMMAND dve_v216_mainline_merge_tests)
    endif()
    add_executable(dve_physics2d_tests tests/test_physics2d.cpp)
    target_link_libraries(dve_physics2d_tests PRIVATE dve::core)
    add_test(NAME dve_physics2d_tests COMMAND dve_physics2d_tests)
    add_executable(dve_character_controller2d_tests tests/test_character_controller2d.cpp)
    target_link_libraries(dve_character_controller2d_tests PRIVATE dve::core)
    add_test(NAME dve_character_controller2d_tests COMMAND dve_character_controller2d_tests)
    if(TARGET dve_sprite_tools)
        add_executable(dve_v204_sprite_authoring_tests tests/test_sprite_authoring_v204.cpp)
        target_link_libraries(dve_v204_sprite_authoring_tests PRIVATE dve::sprite_tools)
        add_test(NAME dve_v204_sprite_authoring_tests COMMAND dve_v204_sprite_authoring_tests)
        add_executable(dve_v205_sprite_cook_tests tests/test_sprite_cook_v205.cpp)
        target_link_libraries(dve_v205_sprite_cook_tests PRIVATE dve::sprite_tools)
        add_test(NAME dve_v205_sprite_cook_tests COMMAND dve_v205_sprite_cook_tests)
        add_executable(dve_v206_sprite_palette_cook_tests tests/test_sprite_palette_cook_v206.cpp)
        target_link_libraries(dve_v206_sprite_palette_cook_tests PRIVATE dve::sprite_tools)
        add_test(NAME dve_v206_sprite_palette_cook_tests COMMAND dve_v206_sprite_palette_cook_tests)
        add_executable(dve_v222_sprite_pixel_art_tests tests/test_sprite_pixel_art_v222.cpp)
        target_link_libraries(dve_v222_sprite_pixel_art_tests PRIVATE dve::sprite_tools)
        target_compile_definitions(dve_v222_sprite_pixel_art_tests PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_v222_sprite_pixel_art_tests COMMAND dve_v222_sprite_pixel_art_tests)
        add_executable(dve_v222_sprite_rig2d_tests tests/test_sprite_rig2d_v222.cpp)
        target_link_libraries(dve_v222_sprite_rig2d_tests PRIVATE dve::core)
        add_test(NAME dve_v222_sprite_rig2d_tests COMMAND dve_v222_sprite_rig2d_tests)
        add_executable(dve_v207_sprite_palette_authoring_tests tests/test_sprite_palette_authoring_v207.cpp)
        target_link_libraries(dve_v207_sprite_palette_authoring_tests PRIVATE dve::sprite_tools)
        add_test(NAME dve_v207_sprite_palette_authoring_tests COMMAND dve_v207_sprite_palette_authoring_tests)
        add_executable(dve_v208_sprite_tracks_tests tests/test_sprite_tracks_v208.cpp)
        target_link_libraries(dve_v208_sprite_tracks_tests PRIVATE dve::sprite_tools)
        add_test(NAME dve_v208_sprite_tracks_tests COMMAND dve_v208_sprite_tracks_tests)
        add_executable(dve_v209_sprite_precision_tests tests/test_sprite_precision_v209.cpp)
        target_link_libraries(dve_v209_sprite_precision_tests PRIVATE dve::sprite_tools)

        add_executable(dve_v210_sprite_animation_tests tests/test_sprite_animation_v210.cpp)
        target_link_libraries(dve_v210_sprite_animation_tests PRIVATE dve::sprite_tools)
        add_executable(dve_v211_sprite_animation_tests tests/test_sprite_animation_v211.cpp)
        target_link_libraries(dve_v211_sprite_animation_tests PRIVATE dve::sprite_tools)
        add_executable(dve_v212_sprite_animation_tests tests/test_sprite_animation_v212.cpp)
        target_link_libraries(dve_v212_sprite_animation_tests PRIVATE dve::sprite_tools)
        add_test(NAME dve_v209_sprite_precision_tests COMMAND dve_v209_sprite_precision_tests)
        add_test(NAME dve_v210_sprite_animation_tests COMMAND dve_v210_sprite_animation_tests)
        add_test(NAME dve_v211_sprite_animation_tests COMMAND dve_v211_sprite_animation_tests)
        add_test(NAME dve_v212_sprite_animation_tests COMMAND dve_v212_sprite_animation_tests)
        add_executable(dve_v218_sprite_production_tests tests/test_sprite_production_v218.cpp)
        target_link_libraries(dve_v218_sprite_production_tests PRIVATE dve::sprite_tools)
        target_compile_definitions(dve_v218_sprite_production_tests PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_v218_sprite_production_tests COMMAND dve_v218_sprite_production_tests)
    endif()
    if(DVE_ENABLE_VFX_PARTICLES)
        add_executable(dve_v218_sprite_particle_tests tests/test_sprite_particle_v218.cpp)
        target_link_libraries(dve_v218_sprite_particle_tests PRIVATE dve::core)
        add_test(NAME dve_v218_sprite_particle_tests COMMAND dve_v218_sprite_particle_tests)
    endif()
    if(TARGET dve_sprite_vertical_slice_presentation)
        add_executable(dve_v218_sprite_vertical_slice_presentation_tests
            tests/test_sprite_vertical_slice_presentation_v218.cpp)
        target_link_libraries(dve_v218_sprite_vertical_slice_presentation_tests
            PRIVATE dve::sprite_vertical_slice_presentation)
        target_compile_definitions(dve_v218_sprite_vertical_slice_presentation_tests
            PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_v218_sprite_vertical_slice_presentation_tests
            COMMAND dve_v218_sprite_vertical_slice_presentation_tests)
    endif()
    add_executable(dve_v223_render3d_diagnostics_tests tests/test_render3d_diagnostics_v223.cpp)
    target_link_libraries(dve_v223_render3d_diagnostics_tests PRIVATE dve::core)
    add_test(NAME dve_v223_render3d_diagnostics_tests COMMAND dve_v223_render3d_diagnostics_tests)
    add_executable(dve_v225_brick_palette_tests tests/test_brick_palette_v225.cpp)
    target_link_libraries(dve_v225_brick_palette_tests PRIVATE dve::core)
    add_test(NAME dve_v225_brick_palette_tests COMMAND dve_v225_brick_palette_tests)

    add_executable(dve_v225_brick_palette_shading_tests tests/test_brick_palette_shading_v225.cpp)
    target_link_libraries(dve_v225_brick_palette_shading_tests PRIVATE dve::core)
    add_test(NAME dve_v225_brick_palette_shading_tests COMMAND dve_v225_brick_palette_shading_tests)

    add_executable(dve_v225_voxel_material_switcher_runtime_tests tests/test_voxel_material_switcher_runtime_v225.cpp)
    target_link_libraries(dve_v225_voxel_material_switcher_runtime_tests PRIVATE dve::core)
    add_test(NAME dve_v225_voxel_material_switcher_runtime_tests COMMAND dve_v225_voxel_material_switcher_runtime_tests)

    add_executable(dve_v226_brick_palette_asset_cooker_tests tests/test_brick_palette_asset_cooker_v226.cpp)
    target_link_libraries(dve_v226_brick_palette_asset_cooker_tests PRIVATE dve::core)
    add_test(NAME dve_v226_brick_palette_asset_cooker_tests COMMAND dve_v226_brick_palette_asset_cooker_tests)

    if(TARGET dve_render_bridge)
        add_executable(dve_v226_brick_palette_rhi_tests tests/test_brick_palette_rhi_v226.cpp)
        target_link_libraries(dve_v226_brick_palette_rhi_tests PRIVATE dve::render_bridge)
        add_test(NAME dve_v226_brick_palette_rhi_tests COMMAND dve_v226_brick_palette_rhi_tests)

        add_executable(dve_v227_brick_palette_gpu_resolve_tests
            tests/test_brick_palette_gpu_resolve_v227.cpp)
        target_link_libraries(dve_v227_brick_palette_gpu_resolve_tests PRIVATE dve::render_bridge)
        target_compile_definitions(dve_v227_brick_palette_gpu_resolve_tests PRIVATE
            DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_v227_brick_palette_gpu_resolve_tests
            COMMAND dve_v227_brick_palette_gpu_resolve_tests)
    endif()

    add_executable(dve_v224_voxel_material_policy_tests tests/test_voxel_material_policy_v224.cpp)
    target_link_libraries(dve_v224_voxel_material_policy_tests PRIVATE dve::core)
    add_test(NAME dve_v224_voxel_material_policy_tests COMMAND dve_v224_voxel_material_policy_tests)
    add_executable(dve_v219_sprite_diagnostics_tests tests/test_sprite_diagnostics_v219.cpp)
    target_link_libraries(dve_v219_sprite_diagnostics_tests PRIVATE dve::core)
    add_test(NAME dve_v219_sprite_diagnostics_tests COMMAND dve_v219_sprite_diagnostics_tests)
    add_executable(dve_v219_tile_world_desktop_tests tests/test_tile_world_desktop_v219.cpp)
    target_link_libraries(dve_v219_tile_world_desktop_tests PRIVATE dve::core)
    target_compile_definitions(dve_v219_tile_world_desktop_tests PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME dve_v219_tile_world_desktop_tests COMMAND dve_v219_tile_world_desktop_tests)
    add_executable(dve_v206_sprite_palette_tests tests/test_sprite_palette_v206.cpp)
    target_link_libraries(dve_v206_sprite_palette_tests PRIVATE dve::core)
    add_test(NAME dve_v206_sprite_palette_tests COMMAND dve_v206_sprite_palette_tests)
    if(TARGET dve_render_bridge)
        add_executable(dve_v207_sprite_indexed_rhi_tests tests/test_sprite_indexed_rhi_v207.cpp)
        target_link_libraries(dve_v207_sprite_indexed_rhi_tests PRIVATE dve::render_bridge)
        add_test(NAME dve_v207_sprite_indexed_rhi_tests COMMAND dve_v207_sprite_indexed_rhi_tests)
    endif()
    add_executable(dve_camera_runtime_tests tests/test_camera_runtime.cpp)
    target_link_libraries(dve_camera_runtime_tests PRIVATE dve::core)
    add_test(NAME dve_camera_runtime_tests COMMAND dve_camera_runtime_tests)
    add_executable(dve_v221_display_presentation_tests tests/test_display_presentation_v221.cpp)
    target_link_libraries(dve_v221_display_presentation_tests PRIVATE dve::core)
    add_test(NAME dve_v221_display_presentation_tests COMMAND dve_v221_display_presentation_tests)
    if(DVE_BUILD_RHI)
        add_executable(dve_rdv_bbv_tests tests/test_rdv_bbv.cpp)
        target_link_libraries(dve_rdv_bbv_tests PRIVATE dve::render_bridge dve::rhi)
        if(TARGET dve_rhi_vulkan)
            target_link_libraries(dve_rdv_bbv_tests PRIVATE dve::rhi_vulkan)
            target_compile_definitions(dve_rdv_bbv_tests PRIVATE DVE_RDV_HAS_VULKAN=1)
        endif()
        add_test(NAME dve_rdv_bbv_tests COMMAND dve_rdv_bbv_tests)
        add_executable(dve_camera_frame_graph_tests tests/test_camera_frame_graph.cpp)
        target_link_libraries(dve_camera_frame_graph_tests PRIVATE dve::render_bridge dve::rhi)
        add_test(NAME dve_camera_frame_graph_tests COMMAND dve_camera_frame_graph_tests)
        add_executable(dve_camera_cinematic_tests tests/test_camera_cinematic.cpp)
        target_link_libraries(dve_camera_cinematic_tests PRIVATE dve::render_bridge dve::rhi)
        add_test(NAME dve_camera_cinematic_tests COMMAND dve_camera_cinematic_tests)
        add_executable(dve_v2291_camera_optics_tests tests/test_camera_optics_v2291.cpp)
        target_link_libraries(dve_v2291_camera_optics_tests PRIVATE dve::render_bridge dve::rhi)
        add_test(NAME dve_v2291_camera_optics_tests COMMAND dve_v2291_camera_optics_tests)
        add_executable(dve_v221_multi_surface_presenter_tests tests/test_multi_surface_presenter_v221.cpp)
        target_link_libraries(dve_v221_multi_surface_presenter_tests PRIVATE dve::render_bridge dve::rhi)
        add_test(NAME dve_v221_multi_surface_presenter_tests COMMAND dve_v221_multi_surface_presenter_tests)
    endif()
    add_executable(dve_camera_sequence_tests tests/test_camera_sequence.cpp)
    target_link_libraries(dve_camera_sequence_tests PRIVATE dve::core)
    add_test(NAME dve_camera_sequence_tests COMMAND dve_camera_sequence_tests)
    add_test(NAME dve_shader_validation
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/scripts/validate_shaders.sh")
    find_program(DVE_PYTHON3_EXECUTABLE python3)
    if(DVE_PYTHON3_EXECUTABLE)
        add_test(NAME dve_shader_contract_validator_self_test
            COMMAND ${DVE_PYTHON3_EXECUTABLE}
                    "${CMAKE_CURRENT_SOURCE_DIR}/tools/validate_shader_contracts.py"
                    --self-test)
        add_test(NAME dve_compiled_shader_reflection_self_test
            COMMAND ${DVE_PYTHON3_EXECUTABLE}
                    "${CMAKE_CURRENT_SOURCE_DIR}/tools/verify_compiled_shader_reflection.py"
                    --self-test)
    endif()
endif()

target_include_directories(dve_core PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
target_compile_features(dve_core PUBLIC cxx_std_23)

if(MSVC)
    target_compile_options(dve_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(dve_core PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endif()

# Optional Box2D 3.1.x/3.2.x backend for sprite games and general 2D rigid-body simulation.
# Dependency paths, in order: installed package, pinned source checkout, explicit FetchContent,
# then a legacy include/library pair. The native deterministic tile solver remains available in
# every build and is still the default backend.
if(DVE_ENABLE_BOX2D)
    set(DVE_BOX2D_TARGET "")
    set(DVE_BOX2D_VERSION_STRING "")

    find_package(box2d 3.1 CONFIG QUIET)
    if(TARGET box2d::box2d)
        set(DVE_BOX2D_TARGET box2d::box2d)
    elseif(TARGET box2d)
        set(DVE_BOX2D_TARGET box2d)
    endif()
    if(DVE_BOX2D_TARGET AND DEFINED box2d_VERSION)
        set(DVE_BOX2D_VERSION_STRING "${box2d_VERSION}")
    endif()

    if(NOT DVE_BOX2D_TARGET AND DVE_BOX2D_SOURCE_DIR)
        if(NOT EXISTS "${DVE_BOX2D_SOURCE_DIR}/include/box2d/box2d.h" OR
           NOT EXISTS "${DVE_BOX2D_SOURCE_DIR}/src/CMakeLists.txt")
            message(FATAL_ERROR "DVE_BOX2D_SOURCE_DIR must point at a Box2D 3.1+ checkout root")
        endif()
        file(STRINGS "${DVE_BOX2D_SOURCE_DIR}/CMakeLists.txt" DVE_BOX2D_VERSION_LINE
            REGEX "^[ \t]*VERSION[ \t]+[0-9]+\.[0-9]+\.[0-9]+")
        string(REGEX MATCH "[0-9]+\.[0-9]+\.[0-9]+" DVE_BOX2D_VERSION_STRING "${DVE_BOX2D_VERSION_LINE}")
        enable_language(C)
        set(BOX2D_SAMPLES OFF CACHE BOOL "" FORCE)
        set(BOX2D_UNIT_TESTS OFF CACHE BOOL "" FORCE)
        set(BOX2D_DOCS OFF CACHE BOOL "" FORCE)
        set(BOX2D_PROFILE OFF CACHE BOOL "" FORCE)
        set(BOX2D_VALIDATE OFF CACHE BOOL "" FORCE)
        set(BOX2D_COMPILE_WARNING_AS_ERROR OFF CACHE BOOL "" FORCE)
        set(BOX2D_AVX2 OFF CACHE BOOL "" FORCE)
        add_subdirectory("${DVE_BOX2D_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/_deps/box2d-build" EXCLUDE_FROM_ALL)
        if(TARGET box2d::box2d)
            set(DVE_BOX2D_TARGET box2d::box2d)
        elseif(TARGET box2d)
            set(DVE_BOX2D_TARGET box2d)
        endif()
    endif()

    if(NOT DVE_BOX2D_TARGET AND DVE_FETCH_BOX2D)
        include(FetchContent)
        enable_language(C)
        set(BOX2D_SAMPLES OFF CACHE BOOL "" FORCE)
        set(BOX2D_UNIT_TESTS OFF CACHE BOOL "" FORCE)
        set(BOX2D_DOCS OFF CACHE BOOL "" FORCE)
        set(BOX2D_PROFILE OFF CACHE BOOL "" FORCE)
        set(BOX2D_VALIDATE OFF CACHE BOOL "" FORCE)
        set(BOX2D_COMPILE_WARNING_AS_ERROR OFF CACHE BOOL "" FORCE)
        set(BOX2D_AVX2 OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(Box2D
            GIT_REPOSITORY https://github.com/erincatto/box2d.git
            GIT_TAG v3.1.1
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(Box2D)
        set(DVE_BOX2D_VERSION_STRING "3.1.1")
        if(TARGET box2d::box2d)
            set(DVE_BOX2D_TARGET box2d::box2d)
        elseif(TARGET box2d)
            set(DVE_BOX2D_TARGET box2d)
        endif()
    endif()

    if(NOT DVE_BOX2D_TARGET AND BOX2D_INCLUDE_DIR AND BOX2D_LIBRARY)
        add_library(dve_box2d_legacy UNKNOWN IMPORTED)
        set_target_properties(dve_box2d_legacy PROPERTIES
            IMPORTED_LOCATION "${BOX2D_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${BOX2D_INCLUDE_DIR}")
        set(DVE_BOX2D_TARGET dve_box2d_legacy)
        set(DVE_BOX2D_VERSION_STRING "${DVE_BOX2D_LEGACY_VERSION}")
    endif()

    if(NOT DVE_BOX2D_TARGET)
        message(FATAL_ERROR
            "DVE_ENABLE_BOX2D requires an installed Box2D 3.1/3.2 package, DVE_BOX2D_SOURCE_DIR, "
            "DVE_FETCH_BOX2D=ON, or the legacy BOX2D_INCLUDE_DIR/BOX2D_LIBRARY pair")
    endif()
    if(NOT DVE_BOX2D_VERSION_STRING OR DVE_BOX2D_VERSION_STRING VERSION_LESS "3.1.0" OR
       NOT DVE_BOX2D_VERSION_STRING VERSION_LESS "3.3.0")
        message(FATAL_ERROR "DVE supports Box2D 3.1.x and 3.2.x; found '${DVE_BOX2D_VERSION_STRING}'")
    endif()

    target_sources(dve_core PRIVATE src/physics_box2d_backend.cpp)
    target_link_libraries(dve_core PUBLIC ${DVE_BOX2D_TARGET})
    target_compile_definitions(dve_core PUBLIC DVE_HAVE_BOX2D=1)
    if(NOT DVE_BOX2D_VERSION_STRING VERSION_LESS "3.2.0")
        target_compile_definitions(dve_core PRIVATE DVE_BOX2D_API_32=1)
    endif()
    message(STATUS "Box2D ${DVE_BOX2D_VERSION_STRING} sprite/2D physics backend enabled")
    if(DVE_BUILD_TESTS)
        add_executable(dve_box2d_backend_smoke tests/test_physics2d_box2d_smoke.cpp)
        target_link_libraries(dve_box2d_backend_smoke PRIVATE dve::core)
        add_test(NAME dve_box2d_backend_smoke COMMAND dve_box2d_backend_smoke)
        add_executable(dve_box2d_upstream_tests tests/test_physics2d_box2d_upstream.cpp)
        target_link_libraries(dve_box2d_upstream_tests PRIVATE dve::core)
        add_test(NAME dve_box2d_upstream_tests COMMAND dve_box2d_upstream_tests)
    endif()
endif()

# The contract shim exercises the complete DVE adapter without requiring a system Box2D install.
# It intentionally mirrors the public Box2D 3.1.x calls used by the adapter; it is not a
# replacement solver and is never linked into shipping engine targets.
if(DVE_BUILD_TESTS AND DVE_BUILD_BOX2D_CONTRACT_TESTS)
    add_library(dve_box2d_contract_backend STATIC
        src/physics2d.cpp
        src/physics_box2d_backend.cpp
        src/tilemap2d.cpp
        tests/box2d_contract/box2d_contract_stub.cpp)
    target_include_directories(dve_box2d_contract_backend
        PRIVATE tests/box2d_contract/include
        PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_compile_features(dve_box2d_contract_backend PUBLIC cxx_std_23)
    target_compile_definitions(dve_box2d_contract_backend PUBLIC DVE_HAVE_BOX2D=1)
    target_link_libraries(dve_box2d_contract_backend PUBLIC Threads::Threads)
    if(MSVC)
        target_compile_options(dve_box2d_contract_backend PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_box2d_contract_backend PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()
    add_executable(dve_box2d_contract_tests tests/test_physics2d_box2d_contract.cpp)
    target_link_libraries(dve_box2d_contract_tests PRIVATE dve_box2d_contract_backend)
    add_test(NAME dve_box2d_contract_tests COMMAND dve_box2d_contract_tests)
endif()


if(WIN32 AND DVE_BUILD_RHI)
    # Platform graphics code is no longer compiled into dve_core. Direct3D 12 is an explicit
    # backend target that can be replaced by Vulkan or Metal without contaminating the core.
    add_library(dve_rhi_d3d12
        src/gpu/d3d12_brickmap_backend.cpp
        src/gpu/d3d12_runtime_brickmap_world.cpp)
    add_library(dve::rhi_d3d12 ALIAS dve_rhi_d3d12)
    target_include_directories(dve_rhi_d3d12 PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_compile_features(dve_rhi_d3d12 PUBLIC cxx_std_23)
    target_link_libraries(dve_rhi_d3d12 PUBLIC dve::core dve::rhi d3d12 dxgi)
    if(MSVC)
        target_compile_options(dve_rhi_d3d12 PRIVATE /W4 /permissive-)
    endif()
    add_executable(dve_d3d12_readback_smoke apps/d3d12_readback_smoke.cpp)
    target_link_libraries(dve_d3d12_readback_smoke PRIVATE dve::rhi_d3d12)
endif()

# Optional Box3D 0.1.x backend for three-dimensional rigid bodies, voxel fragments,
# ragdolls, polygon collision proxies, and general game physics. Jolt remains available and
# the engine-facing IRigidBodyWorld contract is shared by both production solvers.
if(DVE_ENABLE_BOX3D)
    set(DVE_BOX3D_TARGET "")
    set(DVE_BOX3D_VERSION_STRING "")

    find_package(box3d 0.1 CONFIG QUIET)
    if(TARGET box3d::box3d)
        set(DVE_BOX3D_TARGET box3d::box3d)
    elseif(TARGET box3d)
        set(DVE_BOX3D_TARGET box3d)
    endif()
    if(DVE_BOX3D_TARGET AND DEFINED box3d_VERSION)
        set(DVE_BOX3D_VERSION_STRING "${box3d_VERSION}")
    endif()

    if(NOT DVE_BOX3D_TARGET AND DVE_BOX3D_SOURCE_DIR)
        if(NOT EXISTS "${DVE_BOX3D_SOURCE_DIR}/include/box3d/box3d.h" OR
           NOT EXISTS "${DVE_BOX3D_SOURCE_DIR}/src/CMakeLists.txt")
            message(FATAL_ERROR "DVE_BOX3D_SOURCE_DIR must point at a Box3D 0.1.x checkout root")
        endif()
        file(STRINGS "${DVE_BOX3D_SOURCE_DIR}/CMakeLists.txt" DVE_BOX3D_VERSION_LINE
            REGEX "^[ \t]*VERSION[ \t]+[0-9]+\.[0-9]+\.[0-9]+")
        string(REGEX MATCH "[0-9]+\.[0-9]+\.[0-9]+" DVE_BOX3D_VERSION_STRING "${DVE_BOX3D_VERSION_LINE}")
        enable_language(C)
        set(BOX3D_SAMPLES OFF CACHE BOOL "" FORCE)
        set(BOX3D_UNIT_TESTS OFF CACHE BOOL "" FORCE)
        set(BOX3D_BENCHMARKS OFF CACHE BOOL "" FORCE)
        set(BOX3D_DOCS OFF CACHE BOOL "" FORCE)
        set(BOX3D_PROFILE OFF CACHE BOOL "" FORCE)
        set(BOX3D_VALIDATE OFF CACHE BOOL "" FORCE)
        set(BOX3D_COMPILE_WARNING_AS_ERROR OFF CACHE BOOL "" FORCE)
        add_subdirectory("${DVE_BOX3D_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/_deps/box3d-build" EXCLUDE_FROM_ALL)
        if(TARGET box3d::box3d)
            set(DVE_BOX3D_TARGET box3d::box3d)
        elseif(TARGET box3d)
            set(DVE_BOX3D_TARGET box3d)
        endif()
    endif()

    if(NOT DVE_BOX3D_TARGET AND DVE_FETCH_BOX3D)
        include(FetchContent)
        enable_language(C)
        set(BOX3D_SAMPLES OFF CACHE BOOL "" FORCE)
        set(BOX3D_UNIT_TESTS OFF CACHE BOOL "" FORCE)
        set(BOX3D_BENCHMARKS OFF CACHE BOOL "" FORCE)
        set(BOX3D_DOCS OFF CACHE BOOL "" FORCE)
        set(BOX3D_PROFILE OFF CACHE BOOL "" FORCE)
        set(BOX3D_VALIDATE OFF CACHE BOOL "" FORCE)
        set(BOX3D_COMPILE_WARNING_AS_ERROR OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(
            box3d
            GIT_REPOSITORY https://github.com/erincatto/box3d.git
            GIT_TAG 23861418d877fdd97990f35645e845e44a7eb9ec
            GIT_SHALLOW FALSE)
        FetchContent_MakeAvailable(box3d)
        set(DVE_BOX3D_VERSION_STRING "0.1.0")
        if(TARGET box3d::box3d)
            set(DVE_BOX3D_TARGET box3d::box3d)
        elseif(TARGET box3d)
            set(DVE_BOX3D_TARGET box3d)
        endif()
    endif()

    if(NOT DVE_BOX3D_TARGET AND BOX3D_INCLUDE_DIR AND BOX3D_LIBRARY)
        add_library(dve_box3d_legacy UNKNOWN IMPORTED)
        set_target_properties(dve_box3d_legacy PROPERTIES
            IMPORTED_LOCATION "${BOX3D_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${BOX3D_INCLUDE_DIR}")
        set(DVE_BOX3D_TARGET dve_box3d_legacy)
        set(DVE_BOX3D_VERSION_STRING "${DVE_BOX3D_LEGACY_VERSION}")
    endif()

    if(NOT DVE_BOX3D_TARGET)
        message(FATAL_ERROR
            "DVE_ENABLE_BOX3D requires an installed Box3D 0.1 package, DVE_BOX3D_SOURCE_DIR, "
            "DVE_FETCH_BOX3D=ON, or the legacy BOX3D_INCLUDE_DIR/BOX3D_LIBRARY pair")
    endif()
    if(NOT DVE_BOX3D_VERSION_STRING OR DVE_BOX3D_VERSION_STRING VERSION_LESS "0.1.0" OR
       NOT DVE_BOX3D_VERSION_STRING VERSION_LESS "0.2.0")
        message(FATAL_ERROR "DVE supports Box3D 0.1.x; found '${DVE_BOX3D_VERSION_STRING}'")
    endif()

    target_sources(dve_core PRIVATE src/physics_box3d_backend.cpp)
    target_link_libraries(dve_core PUBLIC ${DVE_BOX3D_TARGET})
    target_compile_definitions(dve_core PUBLIC DVE_HAVE_BOX3D=1)
    message(STATUS "Box3D ${DVE_BOX3D_VERSION_STRING} 3D physics backend enabled")

    if(DVE_BUILD_TESTS)
        add_executable(dve_box3d_upstream_tests tests/test_physics_box3d_upstream.cpp)
        target_link_libraries(dve_box3d_upstream_tests PRIVATE dve::core)
        add_test(NAME dve_box3d_upstream_tests COMMAND dve_box3d_upstream_tests)
    endif()
endif()

# Jolt Physics backend (WP-4.4). The preferred dependency paths are, in order:
#   1. an installed Jolt::Jolt package,
#   2. a pinned source checkout passed with DVE_JOLT_SOURCE_DIR,
#   3. optional FetchContent of the immutable v5.6.0 release tag,
#   4. the legacy include/library pair for existing build farms.
#
# Jolt's compile-time feature macros must match between the library and this target. The
# source/FetchContent paths below set the exact low-dependency configuration validated for the
# engine. The legacy path remains available but is deliberately labeled as less reproducible.
if(DVE_ENABLE_JOLT)
    set(DVE_JOLT_TARGET "")

    set(DVE_JOLT_VERSION_STRING "")
    find_package(Jolt 5.5 CONFIG QUIET)
    if(TARGET Jolt::Jolt)
        set(DVE_JOLT_TARGET Jolt::Jolt)
    elseif(TARGET Jolt)
        set(DVE_JOLT_TARGET Jolt)
    endif()
    if(DVE_JOLT_TARGET)
        if(DEFINED Jolt_VERSION)
            set(DVE_JOLT_VERSION_STRING "${Jolt_VERSION}")
        elseif(DEFINED JOLT_VERSION)
            set(DVE_JOLT_VERSION_STRING "${JOLT_VERSION}")
        endif()
        if(DVE_JOLT_VERSION_STRING AND NOT DVE_JOLT_VERSION_STRING MATCHES "^5[.][56][.][0-9]+([.-].*)?$")
            message(FATAL_ERROR "DVE supports installed JoltPhysics 5.5.x-5.6.x; found ${DVE_JOLT_VERSION_STRING}")
        endif()
    endif()

    if(NOT DVE_JOLT_TARGET AND DVE_JOLT_SOURCE_DIR)
        if(NOT EXISTS "${DVE_JOLT_SOURCE_DIR}/Jolt/Jolt.h" OR
           NOT EXISTS "${DVE_JOLT_SOURCE_DIR}/Build/CMakeLists.txt")
            message(FATAL_ERROR "DVE_JOLT_SOURCE_DIR must point at a JoltPhysics 5.5.x-5.6.x checkout root")
        endif()
        file(STRINGS "${DVE_JOLT_SOURCE_DIR}/Jolt/Core/Core.h" DVE_JOLT_MAJOR_LINE
            REGEX "^#define JPH_VERSION_MAJOR ")
        file(STRINGS "${DVE_JOLT_SOURCE_DIR}/Jolt/Core/Core.h" DVE_JOLT_MINOR_LINE
            REGEX "^#define JPH_VERSION_MINOR ")
        file(STRINGS "${DVE_JOLT_SOURCE_DIR}/Jolt/Core/Core.h" DVE_JOLT_PATCH_LINE
            REGEX "^#define JPH_VERSION_PATCH ")
        string(REGEX REPLACE ".*JPH_VERSION_MAJOR[ \t]+([0-9]+).*" "\\1" DVE_JOLT_MAJOR "${DVE_JOLT_MAJOR_LINE}")
        string(REGEX REPLACE ".*JPH_VERSION_MINOR[ \t]+([0-9]+).*" "\\1" DVE_JOLT_MINOR "${DVE_JOLT_MINOR_LINE}")
        string(REGEX REPLACE ".*JPH_VERSION_PATCH[ \t]+([0-9]+).*" "\\1" DVE_JOLT_PATCH "${DVE_JOLT_PATCH_LINE}")
        set(DVE_JOLT_VERSION_STRING "${DVE_JOLT_MAJOR}.${DVE_JOLT_MINOR}.${DVE_JOLT_PATCH}")
        if(NOT DVE_JOLT_VERSION_STRING MATCHES "^5[.][56][.][0-9]+$")
            message(FATAL_ERROR "DVE supports JoltPhysics 5.5.x-5.6.x; found ${DVE_JOLT_VERSION_STRING}")
        endif()
        set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
        set(PROFILER_IN_DISTRIBUTION OFF CACHE BOOL "" FORCE)
        # UBSan's vptr instrumentation requires matching C++ RTTI across the DVE/Jolt boundary.
        # Production builds retain Jolt's lower-overhead no-RTTI default.
        if(DVE_ENABLE_SANITIZERS OR DVE_SANITIZE_NEEDS_RTTI OR DVE_ENABLE_JOLT_DEBUG_DRAW)
            set(CPP_RTTI_ENABLED ON CACHE BOOL "" FORCE)
        else()
            set(CPP_RTTI_ENABLED OFF CACHE BOOL "" FORCE)
        endif()
        set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE ${DVE_ENABLE_JOLT_DEBUG_DRAW} CACHE BOOL "" FORCE)
        set(DEBUG_RENDERER_IN_DISTRIBUTION ${DVE_ENABLE_JOLT_DEBUG_DRAW} CACHE BOOL "" FORCE)
        set(ENABLE_OBJECT_STREAM OFF CACHE BOOL "" FORCE)
        set(ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
        set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
        set(JPH_USE_DX12 OFF CACHE BOOL "" FORCE)
        set(JPH_USE_VK OFF CACHE BOOL "" FORCE)
        set(JPH_USE_MTL OFF CACHE BOOL "" FORCE)
        set(JPH_USE_CPU_COMPUTE OFF CACHE BOOL "" FORCE)
        # MSVC: Jolt defaults to the static CRT (/MT); DVE and every other dependency use the DLL CRT (/MD).
        set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "" FORCE)
        include(cmake/DveJoltMsvcSignFix.cmake)
        dve_check_jolt_msvc_sign_masks("${DVE_JOLT_SOURCE_DIR}")
        add_subdirectory("${DVE_JOLT_SOURCE_DIR}/Build" "${CMAKE_BINARY_DIR}/_deps/jolt-build" EXCLUDE_FROM_ALL)
        set(DVE_JOLT_TARGET Jolt)
    endif()

    if(NOT DVE_JOLT_TARGET AND DVE_FETCH_JOLT)
        include(FetchContent)
        set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
        set(PROFILER_IN_DISTRIBUTION OFF CACHE BOOL "" FORCE)
        # UBSan's vptr instrumentation requires matching C++ RTTI across the DVE/Jolt boundary.
        # Production builds retain Jolt's lower-overhead no-RTTI default.
        if(DVE_ENABLE_SANITIZERS OR DVE_SANITIZE_NEEDS_RTTI OR DVE_ENABLE_JOLT_DEBUG_DRAW)
            set(CPP_RTTI_ENABLED ON CACHE BOOL "" FORCE)
        else()
            set(CPP_RTTI_ENABLED OFF CACHE BOOL "" FORCE)
        endif()
        set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE ${DVE_ENABLE_JOLT_DEBUG_DRAW} CACHE BOOL "" FORCE)
        set(DEBUG_RENDERER_IN_DISTRIBUTION ${DVE_ENABLE_JOLT_DEBUG_DRAW} CACHE BOOL "" FORCE)
        set(ENABLE_OBJECT_STREAM OFF CACHE BOOL "" FORCE)
        set(ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
        set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
        set(JPH_USE_DX12 OFF CACHE BOOL "" FORCE)
        set(JPH_USE_VK OFF CACHE BOOL "" FORCE)
        set(JPH_USE_MTL OFF CACHE BOOL "" FORCE)
        set(JPH_USE_CPU_COMPUTE OFF CACHE BOOL "" FORCE)
        # MSVC: Jolt defaults to the static CRT (/MT); DVE and every other dependency use the DLL CRT (/MD).
        set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(
            JoltPhysics
            GIT_REPOSITORY https://github.com/jrouwe/JoltPhysics.git
            GIT_TAG v5.6.0
            GIT_SHALLOW TRUE
            SOURCE_SUBDIR Build)
        FetchContent_MakeAvailable(JoltPhysics)
        # MSVC 14.52 + /fp:fast drops Jolt 5.6's -0.0f sign masks; backport Jolt 5.7.0's fix.
        include(cmake/DveJoltMsvcSignFix.cmake)
        dve_patch_jolt_msvc_sign_masks("${joltphysics_SOURCE_DIR}")
        set(DVE_JOLT_TARGET Jolt)
    endif()

    if(NOT DVE_JOLT_TARGET AND JOLT_INCLUDE_DIR AND JOLT_LIBRARY)
        if(NOT DVE_JOLT_LEGACY_VERSION MATCHES "^5[.][56][.][0-9]+([.-].*)?$")
            message(FATAL_ERROR "Legacy JOLT_INCLUDE_DIR/JOLT_LIBRARY requires DVE_JOLT_LEGACY_VERSION in the supported 5.5.x-5.6.x range")
        endif()
        set(DVE_JOLT_VERSION_STRING "${DVE_JOLT_LEGACY_VERSION}")
        message(WARNING "Using legacy JOLT_INCLUDE_DIR/JOLT_LIBRARY for Jolt ${DVE_JOLT_VERSION_STRING}; matching feature flags remain the caller's responsibility")
        add_library(dve_jolt_legacy UNKNOWN IMPORTED)
        set_target_properties(dve_jolt_legacy PROPERTIES
            IMPORTED_LOCATION "${JOLT_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${JOLT_INCLUDE_DIR}")
        set(DVE_JOLT_TARGET dve_jolt_legacy)
    endif()

    if(NOT DVE_JOLT_TARGET)
        message(FATAL_ERROR
            "DVE_ENABLE_JOLT requires an installed Jolt 5.5/5.6 package, DVE_JOLT_SOURCE_DIR, "
            "DVE_FETCH_JOLT=ON, or the legacy JOLT_INCLUDE_DIR/JOLT_LIBRARY pair")
    endif()

    if(NOT DVE_JOLT_VERSION_STRING)
        set(DVE_JOLT_VERSION_STRING "5.5.x-5.6.x (compile-time verified)")
    endif()
    message(STATUS "Jolt Physics ${DVE_JOLT_VERSION_STRING} 3D backend enabled")

    target_sources(dve_core PRIVATE src/physics_jolt_backend.cpp src/jolt_replay.cpp)
    target_link_libraries(dve_core PUBLIC ${DVE_JOLT_TARGET})
    target_compile_definitions(dve_core PUBLIC DVE_HAVE_JOLT=1)
    if(NOT MSVC)
        target_compile_options(dve_core PUBLIC -Wno-unused-parameter)
    endif()
    if(DVE_BUILD_JOLT_SMOKE)
        add_executable(dve_jolt_solver_smoke apps/jolt_solver_smoke.cpp)
        target_link_libraries(dve_jolt_solver_smoke PRIVATE dve::core)
        add_executable(dve_jolt_scene_publication_smoke apps/jolt_scene_publication_smoke.cpp)
        target_link_libraries(dve_jolt_scene_publication_smoke PRIVATE dve::core)
        target_compile_definitions(dve_jolt_scene_publication_smoke PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_executable(dve_game_world_jolt_smoke apps/game_world_jolt_smoke.cpp)
        target_link_libraries(dve_game_world_jolt_smoke PRIVATE dve::core)
        if(DVE_BUILD_TESTS)
            add_test(NAME dve_jolt_solver_smoke COMMAND dve_jolt_solver_smoke)
            add_test(NAME dve_jolt_scene_publication_smoke COMMAND dve_jolt_scene_publication_smoke)
            add_test(NAME dve_game_world_jolt_smoke COMMAND dve_game_world_jolt_smoke)
            add_executable(dve_jolt_upstream_tests tests/test_physics_jolt_upstream.cpp)
            target_link_libraries(dve_jolt_upstream_tests PRIVATE dve::core)
            if(NOT MSVC)
                target_compile_options(dve_jolt_upstream_tests PRIVATE -Wall -Wextra -Wconversion -Werror -Wno-unused-parameter)
            endif()
            add_test(NAME dve_jolt_upstream_tests COMMAND dve_jolt_upstream_tests)
            add_executable(dve_jolt_extended_tests tests/test_physics_jolt_extended.cpp)
            target_link_libraries(dve_jolt_extended_tests PRIVATE dve::core)
            if(NOT MSVC)
                target_compile_options(dve_jolt_extended_tests PRIVATE -Wall -Wextra -Wconversion -Werror -Wno-unused-parameter)
            endif()
            add_test(NAME dve_jolt_extended_tests COMMAND dve_jolt_extended_tests)
        endif()
    endif()
    if(DVE_BUILD_BENCHMARK)
        add_executable(dve_jolt_collapse_bench apps/jolt_collapse_bench.cpp)
        target_link_libraries(dve_jolt_collapse_bench PRIVATE dve::core)
    endif()
    if(DVE_BUILD_EDITOR)
        # Simulate mode (v1.14 item 9): only meaningful, and only compiled, when both the
        # editor and a real Jolt backend are present.
        target_sources(dve_editor PRIVATE src/editor_simulation.cpp)
        target_compile_definitions(dve_editor PUBLIC DVE_HAVE_JOLT=1)
        if(DVE_BUILD_TESTS)
            add_executable(dve_editor_jolt_simulation_smoke apps/editor_jolt_simulation_smoke.cpp)
            target_link_libraries(dve_editor_jolt_simulation_smoke PRIVATE dve::editor)
            add_test(NAME dve_editor_jolt_simulation_smoke COMMAND dve_editor_jolt_simulation_smoke)
        endif()
    endif()
endif()

# Optional manifold-based watertight print export. Vendored manifold3d lives in
# third_party/manifold; point DVE_MANIFOLD_SOURCE_DIR elsewhere to use another checkout.
if(DVE_ENABLE_PRINT_EXPORT OR DVE_ENABLE_MESH_AUTHORING)
    if(NOT EXISTS "${DVE_MANIFOLD_SOURCE_DIR}/CMakeLists.txt")
        message(WARNING "DVE_ENABLE_PRINT_EXPORT=ON but no manifold3d sources at ${DVE_MANIFOLD_SOURCE_DIR}; print export disabled")
        set(DVE_ENABLE_PRINT_EXPORT OFF)
    else()
        set(MANIFOLD_TEST OFF CACHE BOOL "" FORCE)
        set(MANIFOLD_PAR OFF CACHE BOOL "" FORCE)
        set(MANIFOLD_CROSS_SECTION OFF CACHE BOOL "" FORCE)
        set(MANIFOLD_CBIND OFF CACHE BOOL "" FORCE)
        set(MANIFOLD_PYBIND OFF CACHE BOOL "" FORCE)
        add_subdirectory("${DVE_MANIFOLD_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/_deps/manifold-build" EXCLUDE_FROM_ALL)
        if(DVE_ENABLE_PRINT_EXPORT)
            target_sources(dve_core PRIVATE src/print_export.cpp)
            target_link_libraries(dve_core PRIVATE manifold)
            target_compile_definitions(dve_core PUBLIC DVE_HAVE_MANIFOLD=1)
        endif()
        if(DVE_ENABLE_MESH_AUTHORING AND TARGET dve_editor)
            target_link_libraries(dve_editor PRIVATE manifold)
            target_compile_definitions(dve_editor PRIVATE DVE_HAVE_MESH_AUTHORING=1)
        endif()
    endif()
endif()

# Optional Lua gameplay scripting. GameWorld is always available in dve_core; Lua only adds
# the script-host binding. Prefer an installed development package, but support Linux systems
# that ship a Lua 5.4 runtime without headers through the narrow bundled ABI declarations.
if(DVE_ENABLE_LUA)
    set(DVE_LUA_TARGET "")
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(DVE_LUA QUIET IMPORTED_TARGET lua5.4)
        if(TARGET PkgConfig::DVE_LUA)
            set(DVE_LUA_TARGET PkgConfig::DVE_LUA)
        endif()
    endif()

    if(NOT DVE_LUA_TARGET)
        find_path(DVE_LUA_INCLUDE_DIR lua5.4/lua.h)
        find_library(DVE_LUA_LIBRARY NAMES lua5.4 lua54 lua)
        if(DVE_LUA_INCLUDE_DIR AND DVE_LUA_LIBRARY)
            add_library(dve_lua54_imported UNKNOWN IMPORTED)
            set_target_properties(dve_lua54_imported PROPERTIES
                IMPORTED_LOCATION "${DVE_LUA_LIBRARY}"
                INTERFACE_INCLUDE_DIRECTORIES "${DVE_LUA_INCLUDE_DIR}")
            set(DVE_LUA_TARGET dve_lua54_imported)
        endif()
    endif()

    if(NOT DVE_LUA_TARGET AND UNIX)
        find_file(DVE_LUA_RUNTIME_LIBRARY
            NAMES liblua5.4.so.0 liblua5.4.dylib
            PATHS /lib /usr/lib /usr/local/lib
            PATH_SUFFIXES x86_64-linux-gnu aarch64-linux-gnu)
        if(DVE_LUA_RUNTIME_LIBRARY)
            add_library(dve_lua54_runtime UNKNOWN IMPORTED)
            set_target_properties(dve_lua54_runtime PROPERTIES
                IMPORTED_LOCATION "${DVE_LUA_RUNTIME_LIBRARY}"
                INTERFACE_INCLUDE_DIRECTORIES
                    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua54_abi/include")
            set(DVE_LUA_TARGET dve_lua54_runtime)
            message(STATUS "Lua 5.4 runtime found without development headers; using ABI fallback declarations")
        endif()
    endif()

    set(DVE_LUA_LICENSE_DIR "")
    if(NOT DVE_LUA_TARGET AND DVE_FETCH_LUA)
        include(DveLua)
    endif()

    if(NOT DVE_LUA_TARGET)
        message(FATAL_ERROR "DVE_ENABLE_LUA requires a Lua 5.4 development package or runtime library (or DVE_FETCH_LUA=ON)")
    endif()

    target_sources(dve_core PRIVATE src/game_script.cpp)
    target_link_libraries(dve_core PUBLIC ${DVE_LUA_TARGET})
    target_compile_definitions(dve_core PUBLIC DVE_HAVE_LUA=1)

    if(DVE_BUILD_TESTS)
        add_executable(dve_game_script_tests tests/test_game_script.cpp)
        target_link_libraries(dve_game_script_tests PRIVATE dve::core)
        add_test(NAME dve_game_script_tests COMMAND dve_game_script_tests)
    endif()

    if(DVE_ENABLE_JOLT AND DVE_BUILD_BENCHMARK)
        add_executable(dve_game_script_jolt_smoke apps/game_script_jolt_smoke.cpp)
        target_link_libraries(dve_game_script_jolt_smoke PRIVATE dve::core)
        if(DVE_BUILD_TESTS)
            add_test(NAME dve_game_script_jolt_smoke COMMAND dve_game_script_jolt_smoke)
        endif()
    endif()

    if(DVE_ENABLE_JOLT AND UNIX AND NOT APPLE)
        find_package(X11 QUIET)
        if(X11_FOUND AND X11_XTest_FOUND)
            add_executable(dve_game_host_x11 apps/game_host_x11.cpp)
            target_include_directories(dve_game_host_x11 PRIVATE ${X11_INCLUDE_DIR})
            target_link_libraries(dve_game_host_x11 PRIVATE dve::core ${X11_LIBRARIES} ${X11_XTest_LIB})
            if(DVE_BUILD_TESTS)
                find_program(DVE_GAME_XVFB_RUN xvfb-run)
                if(DVE_GAME_XVFB_RUN)
                    add_test(NAME dve_game_host_x11_smoke
                        COMMAND ${DVE_GAME_XVFB_RUN} -a $<TARGET_FILE:dve_game_host_x11> --smoke)
                endif()
            endif()
        endif()
    endif()
endif()

# Vegetation: plants grown by treegen-native and WeedsJS, placed by the core of terrain3d_scatter
# (third_party/, all MIT). See docs/VEGETATION.md.
file(GLOB_RECURSE DVE_TREEGEN_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/treegen_native/src/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/treegen_native/pbr/src/*.cpp)
add_library(dve_treegen STATIC ${DVE_TREEGEN_SOURCES})
target_include_directories(dve_treegen
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party/treegen_native/include> $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party/treegen_native/pbr/include>
    PRIVATE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party/treegen_native/src>)
target_compile_features(dve_treegen PRIVATE cxx_std_23)
set_target_properties(dve_treegen PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden)
# Both are normally shared libraries: "building" them is what makes their headers right for a static one
target_compile_definitions(dve_treegen PRIVATE TG_BUILD TG_PBR_BUILD)
if(MSVC)
    target_compile_options(dve_treegen PRIVATE /permissive- /utf-8 /fp:precise /bigobj /W0)
else()
    target_compile_options(dve_treegen PRIVATE -ffp-contract=off -w)
endif()

add_library(dve_vegetation
    src/vegetation/grow_plant.cpp
    src/vegetation/leaf_blade.cpp
    src/vegetation/leaf_plant.cpp
    src/vegetation/bark.cpp
    src/vegetation/bark_birch.cpp
    src/vegetation/granite.cpp
    src/vegetation/marble.cpp
    src/vegetation/slab.cpp
    src/vegetation/snow.cpp
    src/vegetation/lapidary.cpp
    src/vegetation/lapidary_facets.cpp
    src/vegetation/wall.cpp
    src/vegetation/quarry.cpp
    src/vegetation/quarry_paint.cpp
    src/vegetation/rock.cpp
    src/vegetation/cliff.cpp
    src/vegetation/earth.cpp
    src/vegetation/bank.cpp
    src/vegetation/burl.cpp
    src/vegetation/tree_bark.cpp
    src/vegetation/opal_heart.cpp
    src/vegetation/stone_guest.cpp
    src/vegetation/vessel.cpp
    src/vegetation/caustic_plate.cpp
    src/vegetation/studio.cpp
    src/vegetation/roots.cpp
    src/vegetation/root_parts.cpp
    src/vegetation/pocket.cpp
    src/vegetation/specimen.cpp
    src/vegetation/native_metal.cpp
    src/vegetation/cave.cpp
    src/vegetation/cave_drips.cpp
    src/vegetation/hollow.cpp
    src/vegetation/crystal.cpp
    src/vegetation/gem.cpp
    src/vegetation/presets.cpp
    src/vegetation/hollow_build.cpp
    src/vegetation/hollow_ice.cpp
    src/vegetation/lode.cpp
    src/vegetation/ore.cpp
    src/vegetation/pocket_crystals.cpp
    src/vegetation/soil.cpp
    src/vegetation/growth.cpp
    src/vegetation/grass.cpp
    src/vegetation/flower.cpp
    src/vegetation/flower_kinds.cpp
    src/vegetation/flower_tropics.cpp
    src/vegetation/bend.cpp
    src/vegetation/bush.cpp
    src/vegetation/bush_kinds.cpp
    src/vegetation/bush_climbers.cpp
    src/vegetation/bush_parts.cpp
    src/vegetation/plants_crop.cpp
    src/vegetation/plants_agave.cpp
    src/vegetation/plants_dragonfruit.cpp
    src/vegetation/plants_woodland.cpp
    src/vegetation/plants_desert.cpp
    src/vegetation/plants_sea.cpp
    src/vegetation/plants_orchard.cpp
    src/vegetation/cork.cpp
    src/vegetation/produce.cpp
    src/vegetation/produce_fruit.cpp
    src/vegetation/produce_nuts.cpp
    src/vegetation/produce_dragonfruit.cpp
    src/vegetation/produce_kiwi.cpp
    src/vegetation/produce_pineapple.cpp
    src/vegetation/produce_vegetables.cpp
    src/vegetation/fungus.cpp
    src/vegetation/moss_lichen.cpp
    src/vegetation/plant_forms.cpp
    src/vegetation/land_shape.cpp
    src/vegetation/plant_budget.cpp
    src/vegetation/plant_store.cpp
    src/vegetation/vegetation_field.cpp)
# Grown plants on disk belong to the exact generators that made them
file(GLOB _dve_growers CONFIGURE_DEPENDS src/vegetation/*.cpp src/vegetation/*.hpp src/cryo/*.cpp src/cryo/*.hpp include/dve/cryo/*.hpp include/dve/vegetation.hpp include/dve/lapidary.hpp include/dve/geology/*.hpp assets/vegetation/presets/*.presets assets/vegetation/weedsjs.dveplants)
file(GLOB_RECURSE _dve_treegen CONFIGURE_DEPENDS third_party/treegen_native/*.c third_party/treegen_native/*.cpp third_party/treegen_native/*.h third_party/treegen_native/*.hpp third_party/treegen_native/*.inc)
list(APPEND _dve_growers ${_dve_treegen})
list(FILTER _dve_growers EXCLUDE REGEX "/(plant_store|vegetation_field|land_shape)\\.")
list(SORT _dve_growers)
string(REPLACE ";" "\n" _dve_growers_text "${_dve_growers}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/plant_growers.txt" CONTENT "${_dve_growers_text}\n" @ONLY)
set(_dve_growers_header "${CMAKE_CURRENT_BINARY_DIR}/generated/growers/plant_growers_hash.hpp")
add_custom_command(OUTPUT "${_dve_growers_header}"
    COMMAND "${CMAKE_COMMAND}" "-DLIST=${CMAKE_CURRENT_BINARY_DIR}/generated/plant_growers.txt" "-DOUT=${_dve_growers_header}" -DNAME=kPlantGrowers -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/hash_files.cmake"
    DEPENDS ${_dve_growers} "${CMAKE_CURRENT_BINARY_DIR}/generated/plant_growers.txt" cmake/hash_files.cmake
    COMMENT "Hashing the plant generators" VERBATIM)
target_sources(dve_vegetation PRIVATE "${_dve_growers_header}")
target_include_directories(dve_vegetation PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/growers")
add_library(dve::vegetation ALIAS dve_vegetation)
target_include_directories(dve_vegetation PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
target_include_directories(dve_vegetation SYSTEM PRIVATE third_party/terrain3d_scatter/core)
target_compile_features(dve_vegetation PUBLIC cxx_std_23)
target_compile_definitions(dve_vegetation PRIVATE TG_BUILD TG_PBR_BUILD
    DVE_VEGETATION_PACK="${CMAKE_CURRENT_SOURCE_DIR}/assets/vegetation/weedsjs.dveplants"
    DVE_VEGETATION_PRESETS="${CMAKE_CURRENT_SOURCE_DIR}/assets/vegetation/presets")
target_link_libraries(dve_vegetation PUBLIC dve::core PRIVATE dve_treegen Threads::Threads)
if(MSVC)
    target_compile_options(dve_vegetation PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(dve_vegetation PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()
add_executable(dve_grow_plant apps/dve_grow_plant.cpp)
target_link_libraries(dve_grow_plant PRIVATE dve::vegetation)

# dve_player (packaging/player plan, Phase 2): a game runtime that never links dve_editor.
# dve_player_runtime is platform-neutral (no SDL): boot from a ContentSource, fixed-step loop,
# input bindings, Lua when built, and the CPU renderer behind IPlayerRenderer. The dve_player
# executable adds the SDL3 window/texture presenter and the optional audio device.
if(DVE_BUILD_PLAYER AND DVE_BUILD_RHI AND DVE_BUILD_PLATFORM)
    add_executable(dve_polygon_render_bench apps/polygon_render_bench.cpp)
    target_link_libraries(dve_polygon_render_bench PRIVATE dve::render_bridge)
    add_library(dve_player_runtime
        src/player/frame_image.cpp
        src/player/stream_placements.cpp
        src/player/player_input.cpp
        src/player/lapidary_bench.cpp
        src/player/cpu_player_renderer.cpp
        src/player/rtp_volume_pass.cpp
        src/player/player_app.cpp)
    add_library(dve::player_runtime ALIAS dve_player_runtime)
    target_include_directories(dve_player_runtime PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_compile_features(dve_player_runtime PUBLIC cxx_std_23)
    target_link_libraries(dve_player_runtime PUBLIC dve::core dve::render_bridge dve::platform dve::vegetation)
    if(MSVC)
        target_compile_options(dve_player_runtime PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_player_runtime PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()

    # GPU backend (dve_player --renderer vulkan). Its shaders are compiled by DXC (SPIR-V) at
    # build time and embedded in the library, so the player ships no loose .spv files. Without
    # a SPIR-V-capable DXC the backend still links but reports itself unavailable.
    if(TARGET dve_rhi_vulkan)
        target_sources(dve_player_runtime PRIVATE src/player/vulkan_player_renderer.cpp src/player/crystal_pass.cpp src/player/crystal_light_pass.cpp src/player/foliage_pass.cpp src/player/cloud_shapes.cpp src/player/wet_map_pass.cpp src/player/lightning_pass.cpp src/player/hud_pass.cpp
        src/player/fog_pass.cpp src/player/screen_shadow_pass.cpp src/player/shadow_scene.cpp src/player/stencil_shadow_pass.cpp src/player/ray_shadow_pass.cpp src/player/baked_shadow_pass.cpp src/player/virtual_shadow_pass.cpp src/player/effects_scene.cpp src/player/effects_pass.cpp src/player/transport_pass.cpp src/player/finish_pass.cpp src/player/bubble_pass.cpp src/player/bubble_machine.cpp)
        target_sources(dve_player_runtime PRIVATE src/player/motion_pass.cpp src/player/polygon_clusters.cpp)
        if(WIN32 AND MSVC)
            add_library(dve_directxmesh STATIC
                third_party/directxmesh_may2026/DirectXMeshletGenerator.cpp
                third_party/directxmesh_may2026/DirectXMeshAdjacency.cpp)
            target_compile_features(dve_directxmesh PRIVATE cxx_std_17)
            target_link_libraries(dve_player_runtime PRIVATE dve_directxmesh)
        endif()
        if(DVE_BUILD_TESTS)
            add_executable(dve_bubble_machine_slots_tests tests/test_bubble_machine_slots.cpp)
            target_link_libraries(dve_bubble_machine_slots_tests PRIVATE dve_player_runtime)
            add_test(NAME dve_bubble_machine_slots_tests COMMAND dve_bubble_machine_slots_tests)
        endif()
        target_link_libraries(dve_player_runtime PUBLIC dve::rhi_vulkan)
        target_compile_definitions(dve_player_runtime PUBLIC DVE_PLAYER_HAVE_VULKAN=1)
        target_sources(dve_player_runtime PRIVATE src/player/xess.cpp)
        set(DVE_XESS_ROOT "" CACHE PATH "Optional Intel XeSS SDK directory for the Windows Vulkan player")
        if(DVE_XESS_ROOT)
            if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR
               NOT EXISTS "${DVE_XESS_ROOT}/inc/xess/xess_vk.h" OR NOT EXISTS "${DVE_XESS_ROOT}/bin/libxess.dll")
                message(FATAL_ERROR "XeSS requires Windows x64 and DVE_XESS_ROOT pointing at Intel's XeSS SDK")
            endif()
            find_path(DVE_XESS_VULKAN_INCLUDE vulkan/vulkan.h HINTS "$ENV{VULKAN_SDK}/Include" REQUIRED)
            set_property(SOURCE src/player/xess.cpp APPEND PROPERTY COMPILE_DEFINITIONS DVE_HAVE_XESS=1)
            set_property(SOURCE src/player/xess.cpp APPEND PROPERTY INCLUDE_DIRECTORIES
                "${DVE_XESS_ROOT}/inc" "${DVE_XESS_VULKAN_INCLUDE}")
        endif()
        find_program(DVE_DXC_EXECUTABLE NAMES dxc HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")
        set(_dve_player_dxc OFF)
        if(DVE_DXC_EXECUTABLE)
            set(_dve_player_probe "${CMAKE_CURRENT_BINARY_DIR}/player-dxc-probe")
            file(MAKE_DIRECTORY "${_dve_player_probe}")
            file(WRITE "${_dve_player_probe}/probe.hlsl" "float4 main() : SV_Target { return 0; }\n")
            execute_process(COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -T ps_6_0 -E main
                    -Fo "${_dve_player_probe}/probe.spv" "${_dve_player_probe}/probe.hlsl"
                RESULT_VARIABLE _dve_player_probe_result OUTPUT_QUIET ERROR_QUIET)
            if(_dve_player_probe_result EQUAL 0 AND EXISTS "${_dve_player_probe}/probe.spv")
                set(_dve_player_dxc ON)
            endif()
        endif()
        if(_dve_player_dxc)
            set(_dve_player_shader_dir "${CMAKE_CURRENT_BINARY_DIR}/player-shaders")
            file(GLOB _dve_player_shader_headers CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/*.hlsli")
            file(GLOB _dve_player_crystal_headers CONFIGURE_DEPENDS
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/crystal/*.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/crystal/common/*.hlsli")
            set(_dve_player_spv)
            foreach(_shader IN ITEMS live_ibl_material_vs live_ibl_material_ps player_foundry_ps live_environment_skybox_vs
                                     live_environment_skybox_ps live_csm_caster_vs live_csm_caster_ps
                                     player_present_vs player_present_ps player_cloud_ps player_wet_map_ps player_lightning_vs player_lightning_ps player_hud_vs player_hud_ps player_rtp_volume_ps player_photon_clear_cs player_photon_trace_cs player_photon_resolve_cs player_fog_ps player_r3v_ps player_r3v_field_cs player_screen_shadow_ps player_ray_shadow_ps player_stencil_volume_vs player_stencil_depth_ps player_stencil_mark_ps player_virtual_shadow_pages_cs player_crystal_light_cs player_finish_ps player_effects_ps player_effects_worn_ps player_effects_hybrid_ps player_effects_hybrid_worn_ps player_transport_cs player_transport_hw_cs player_transport_virtual_cs player_transport_ps player_crystal_vs player_crystal_ps player_stone_ps player_clear_ps player_gem_ps player_opal_ps player_crystal_guide_ps player_crystal_depth_ps player_crystal_copy_ps player_ssao_ps player_traced_ao_ps player_traced_gi_ps player_rc_cascade_ps player_rc_gather_ps player_gi_temporal_ps player_gi_upsample_ps player_gi_half_ps player_split_rc_surface_cs player_split_rc_trace_cs player_split_rc_upsample_cs player_split_rc_clear_cs player_split_rc_prepare_cs player_split_rc_weighted_merge_cs player_scatter_cs split_rc_probe_assign_cs split_rc_intervals_cs split_rc_compact_offsets_cs split_rc_build_queries_cs split_rc_accumulate_cs split_rc_resolve_cs split_rc_spatial_merge_cs split_rc_scatter_cs split_rc_diffuse_gather_cs player_foliage_vs player_foliage_shadow_vs player_foliage_depth_ps player_foliage_ps player_temporal_aa_ps player_motion_vs player_motion_ps openpbr_restir_shade_cs water_whitewater_fx_cs atmosphere_sky_irradiance player_bubble_vs player_bubble_ps player_bubble_film_cs player_hiz_build_cs player_cull_indirect_cs player_restir_gi_ps)
                if(_shader MATCHES "_vs$")
                    set(_profile vs_6_0)
                elseif(_shader MATCHES "_cs$" OR _shader STREQUAL "atmosphere_sky_irradiance")
                    set(_profile cs_6_0)
                else()
                    set(_profile ps_6_0)
                endif()
                if(_shader MATCHES "^player_transport_(hw|virtual)_cs$")
                    set(_profile cs_6_5)
                endif()
                if(_shader STREQUAL "player_ray_shadow_ps")
                    set(_profile ps_6_5) # ray queries
                endif()
                set(_spv "${_dve_player_shader_dir}/${_shader}.spv")
                set(_shader_defines)
                if(_shader STREQUAL "player_split_rc_upsample_cs")
                    list(APPEND _shader_defines -DDVE_SPLIT_RC_DXC=1)
                endif()
                set(_shader_headers ${_dve_player_shader_headers})
                if(_shader STREQUAL "player_foundry_ps")
                    list(APPEND _shader_headers "${CMAKE_CURRENT_SOURCE_DIR}/shaders/live_ibl_material_ps.hlsl")
                endif()
                if(_shader MATCHES "^player_(crystal_|(clear|gem|opal|stone)_ps$)")
                    list(APPEND _shader_headers ${_dve_player_crystal_headers} "${CMAKE_CURRENT_SOURCE_DIR}/shaders/player_crystal_ps.hlsl")
                    if(NOT _shader STREQUAL "player_stone_ps") # the only one that has the solid stones
                        list(REMOVE_ITEM _shader_headers "${CMAKE_CURRENT_SOURCE_DIR}/shaders/crystal/player_stone.hlsli")
                    endif()
                endif()
                if(_shader MATCHES "^player_(rtp_volume_ps|photon_.*_cs)$")
                    list(APPEND _shader_headers "${CMAKE_CURRENT_SOURCE_DIR}/shaders/particle_optics.hlsli")
                endif()
                if(_shader STREQUAL "player_r3v_ps")
                    list(APPEND _shader_headers "${CMAKE_CURRENT_SOURCE_DIR}/shaders/player_fog_ps.hlsl")
                endif()
                if(_shader STREQUAL "player_gi_half_ps")
                    set(_profile ps_6_2)
                    list(APPEND _shader_defines -enable-16bit-types)
                    list(APPEND _shader_headers "${CMAKE_CURRENT_SOURCE_DIR}/shaders/player_gi_upsample_ps.hlsl")
                endif()
                if(_shader STREQUAL "player_cloud_ps")
                    list(APPEND _shader_headers "${CMAKE_CURRENT_SOURCE_DIR}/shaders/player_present_ps.hlsl")
                endif()
                if(_shader MATCHES "^player_effects_(worn|hybrid|hybrid_worn)_ps$")
                    list(APPEND _shader_headers "${CMAKE_CURRENT_SOURCE_DIR}/shaders/player_effects_ps.hlsl")
                endif()
                if(_shader STREQUAL "player_transport_virtual_cs")
                    list(APPEND _shader_headers "${CMAKE_CURRENT_SOURCE_DIR}/shaders/effects/virtual_pages.hlsli")
                endif()
                if(_shader MATCHES "^player_transport.*_cs$")
                    list(APPEND _shader_headers "${CMAKE_CURRENT_SOURCE_DIR}/shaders/player_effects_ps.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/player_transport_cs.hlsl")
                endif()
                if(_shader MATCHES "^player_(effects|transport)_")
                    list(APPEND _shader_headers "${CMAKE_CURRENT_SOURCE_DIR}/shaders/effects/path_step.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/effects/path_filter.hlsli")
                    list(APPEND _shader_headers "${CMAKE_CURRENT_SOURCE_DIR}/shaders/effects/scene_rays.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/effects/scene_bsdf.hlsli")
                endif()
                add_custom_command(OUTPUT "${_spv}"
                    COMMAND "${CMAKE_COMMAND}" -E make_directory "${_dve_player_shader_dir}"
                    COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout
                        -T ${_profile} -E main -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders" ${_shader_defines}
                        -Fo "${_spv}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${_shader}.hlsl"
                    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${_shader}.hlsl" ${_shader_headers}
                    COMMENT "DXC (SPIR-V) ${_shader}.hlsl for dve_player"
                    VERBATIM)
                list(APPEND _dve_player_spv "${_spv}")
            endforeach()
            set(_dve_player_blobs "${CMAKE_CURRENT_BINARY_DIR}/generated/dve_player_shader_blobs.cpp")
            string(REPLACE ";" "|" _dve_player_spv_arg "${_dve_player_spv}")
            add_custom_command(OUTPUT "${_dve_player_blobs}"
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
                COMMAND "${CMAKE_COMMAND}" "-DDVE_EMBED_OUTPUT=${_dve_player_blobs}"
                    "-DDVE_EMBED_NAMESPACE=dve::player::shader_blobs"
                    "-DDVE_EMBED_INPUTS=${_dve_player_spv_arg}"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/DveEmbedSpirv.cmake"
                DEPENDS ${_dve_player_spv} "${CMAKE_CURRENT_SOURCE_DIR}/cmake/DveEmbedSpirv.cmake"
                COMMENT "Embedding dve_player SPIR-V"
                VERBATIM)
            target_sources(dve_player_runtime PRIVATE "${_dve_player_blobs}")
            target_include_directories(dve_player_runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/player")
            message(STATUS "dve_player: Vulkan renderer enabled (shaders: ${DVE_DXC_EXECUTABLE})")

            # Snow crystals grown on the graphics card, for the programs that grow them
            set(_snow_spv)
            foreach(_job IN ITEMS "snowflake_flux|FluxMain|snowflake_grow" "snowflake_update|UpdateMain|snowflake_grow" "snowflake_picture|PictureMain|snowflake_picture" "snowflake_photons|PhotonMain|snowflake_picture")
                string(REPLACE "|" ";" _job "${_job}")
                list(GET _job 0 _name)
                list(GET _job 1 _entry)
                list(GET _job 2 _source)
                set(_spv "${CMAKE_CURRENT_BINARY_DIR}/shaders/cryo/${_name}.spv")
                add_custom_command(OUTPUT "${_spv}"
                    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/shaders/cryo"
                    COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout -T cs_6_0 -E ${_entry}
                        -Fo "${_spv}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cryo/${_source}.hlsl"
                    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cryo/${_source}.hlsl"
                    COMMENT "DXC (SPIR-V) ${_name}"
                    VERBATIM)
                list(APPEND _snow_spv "${_spv}")
            endforeach()
            set(_snow_blobs "${CMAKE_CURRENT_BINARY_DIR}/generated/snowflake_shader_blobs.cpp")
            string(REPLACE ";" "|" _snow_spv_arg "${_snow_spv}")
            add_custom_command(OUTPUT "${_snow_blobs}"
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
                COMMAND "${CMAKE_COMMAND}" "-DDVE_EMBED_OUTPUT=${_snow_blobs}" "-DDVE_EMBED_NAMESPACE=dve::cryo::shader_blobs"
                    "-DDVE_EMBED_INPUTS=${_snow_spv_arg}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/DveEmbedSpirv.cmake"
                DEPENDS ${_snow_spv} "${CMAKE_CURRENT_SOURCE_DIR}/cmake/DveEmbedSpirv.cmake"
                VERBATIM)
            add_library(dve_cryo_gpu STATIC src/cryo/snowflake_gpu.cpp "${_snow_blobs}")
            add_library(dve::cryo_gpu ALIAS dve_cryo_gpu)
            target_include_directories(dve_cryo_gpu PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/cryo")
            target_link_libraries(dve_cryo_gpu PUBLIC dve::core dve::rhi_vulkan)
            target_compile_definitions(dve_cryo_gpu INTERFACE DVE_HAVE_SNOWFLAKE_GPU=1)
            foreach(_snow_user dve_solid_graph_editor dve_cook_solid_graph dve_grow_plant)
                if(TARGET ${_snow_user})
                    target_link_libraries(${_snow_user} PRIVATE dve::cryo_gpu)
                endif()
            endforeach()

            add_executable(dve_snowflake_timelapse apps/dve_snowflake_timelapse.cpp)
        target_link_libraries(dve_snowflake_timelapse PRIVATE dve::core dve::cryo_gpu)
        add_executable(dve_bubble_machine apps/dve_bubble_machine.cpp)
        target_link_libraries(dve_bubble_machine PRIVATE dve_player_runtime)
            # Game and film pictures for the solid graph editor, which looks for them in render/
            if(WIN32 AND TARGET dve_solid_graph_editor AND TARGET dve_rhi_vulkan)
                set(_crystal_dir "${CMAKE_CURRENT_SOURCE_DIR}/shaders/crystal")
                set(_crystal_out "${CMAKE_CURRENT_BINARY_DIR}/render")
                file(GLOB _crystal_headers CONFIGURE_DEPENDS "${_crystal_dir}/common/*.hlsli")
                set(_crystal_spv)
                foreach(_job IN ITEMS "crystal_specimen|cs_6_0|main|" "crystal_bake|cs_6_0|main|" "crystal_game|vs_6_0|VsMesh|.VsMesh"
                                      "crystal_game|ps_6_0|PsSolid|.PsSolid" "crystal_game|ps_6_0|PsDepth|.PsDepth"
                                      "crystal_game|ps_6_0|PsClear|.PsClear" "crystal_game|vs_6_0|VsFull|.VsFull"
                                      "crystal_game|ps_6_0|PsBackdrop|.PsBackdrop" "crystal_game|ps_6_0|PsCopy|.PsCopy")
                    string(REGEX MATCH "^([^|]*)[|]([^|]*)[|]([^|]*)[|](.*)$" _unused "${_job}")
                    set(_spv "${_crystal_out}/${CMAKE_MATCH_1}${CMAKE_MATCH_4}.spv")
                    add_custom_command(OUTPUT "${_spv}"
                        COMMAND "${CMAKE_COMMAND}" -E make_directory "${_crystal_out}"
                        COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -T ${CMAKE_MATCH_2} -E ${CMAKE_MATCH_3} -HV 2021 -O3
                            "${_crystal_dir}/${CMAKE_MATCH_1}.hlsl" -Fo "${_spv}"
                        DEPENDS "${_crystal_dir}/${CMAKE_MATCH_1}.hlsl" ${_crystal_headers}
                        VERBATIM)
                    list(APPEND _crystal_spv "${_spv}")
                endforeach()
                add_executable(dve_render_specimens apps/dve_render_specimens.cpp ${_crystal_spv})
                target_link_libraries(dve_render_specimens PRIVATE dve::rhi_vulkan dve::render_bridge dve::cryo_gpu)
                set_target_properties(dve_render_specimens PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${_crystal_out}")
            endif()
        else()
            target_sources(dve_player_runtime PRIVATE src/player/player_shader_blobs_missing.cpp)
            message(STATUS "dve_player: Vulkan renderer built without shaders (no DXC with SPIR-V output); --renderer vulkan is unavailable")
        endif()
    endif()

    if(TARGET dve_platform_sdl3)
        add_executable(dve_render_finishes apps/dve_render_finishes.cpp)
        target_link_libraries(dve_render_finishes PRIVATE dve::player_runtime)
        add_executable(dve_player apps/dve_player.cpp apps/rainbow_benchmark.cpp)
        if(DVE_ENABLE_RTP_PLUGIN AND TARGET dve_rhi_vulkan)
            set(_lab_src "${CMAKE_CURRENT_SOURCE_DIR}/assets/particle_lab")
            if(_dve_player_dxc)
                target_sources(dve_player PRIVATE apps/particle_compute.cpp)
                target_compile_definitions(dve_player PRIVATE DVE_FOUNDRY_COMPUTE=1)
                set(_lab_shaders)
                foreach(_effect IN ITEMS particles gas liquid compose)
                    set(_spv "${CMAKE_CURRENT_BINARY_DIR}/foundry-shaders/foundry_${_effect}.spv")
                    set(_source "${CMAKE_CURRENT_SOURCE_DIR}/shaders/foundry_${_effect}.hlsl")
                    add_custom_command(OUTPUT "${_spv}"
                        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/foundry-shaders"
                        COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout
                            -Gis -T cs_6_0 -E main -HV 2021 -O3 "${_source}" -Fo "${_spv}"
                        DEPENDS "${_source}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/foundry_common.hlsli"
                        VERBATIM)
                    list(APPEND _lab_shaders "${_spv}")
                endforeach()
                add_custom_target(dve_foundry_shaders DEPENDS ${_lab_shaders})
                add_dependencies(dve_player dve_foundry_shaders)
                set_property(TARGET dve_player APPEND PROPERTY LINK_DEPENDS ${_lab_shaders})
                add_custom_command(TARGET dve_player POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:dve_player>/particle_lab"
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_lab_shaders} "$<TARGET_FILE_DIR:dve_player>/particle_lab/"
                    VERBATIM)
                install(FILES ${_lab_shaders} DESTINATION bin/particle_lab COMPONENT Runtime)
            endif()
            set(_lab_fire "${CMAKE_CURRENT_SOURCE_DIR}/assets/rtp_presets/110_Campfire.rtpp")
            set_property(TARGET dve_player APPEND PROPERTY LINK_DEPENDS
                "${_lab_fire}" "${_lab_src}/game.dvegame" "${_lab_src}/yard.dvoxscene.json" "${_lab_src}/game_settings.txt")
            add_custom_command(TARGET dve_player POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_directory "${_lab_src}" "$<TARGET_FILE_DIR:dve_player>/particle_lab"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_lab_fire}" "$<TARGET_FILE_DIR:dve_player>/particle_lab/"
                VERBATIM)
            install(DIRECTORY "${_lab_src}/" DESTINATION bin/particle_lab COMPONENT Runtime)
            install(FILES "${_lab_fire}" DESTINATION bin/particle_lab COMPONENT Runtime)
        endif()
        if(WIN32)
            target_sources(dve_player PRIVATE src/player/cycles/cycles_renderer.cpp)
            target_compile_definitions(dve_player PRIVATE DVE_PLAYER_HAVE_CYCLES=1)
            if(DVE_BUILD_TESTS)
                add_executable(dve_cycles_material_tests tests/player/cycles_materials.cpp)
                target_include_directories(dve_cycles_material_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
                target_compile_features(dve_cycles_material_tests PRIVATE cxx_std_20)
                add_test(NAME dve_cycles_options COMMAND dve_cycles_material_tests options)
                add_test(NAME dve_cycles_missing_exr COMMAND dve_player --renderer cycles --cycles-passes all --print-render-settings)
                add_test(NAME dve_cycles_missing_pattern COMMAND dve_player --renderer cycles --cycles-exr still.exr --frames 2 --print-render-settings)
                add_test(NAME dve_cycles_invalid_range COMMAND dve_player --renderer cycles --cycles-frame-start 3
                    --headless --cycles-exr "frame-{frame}.exr" --frames 2 --print-render-settings)
                set_tests_properties(dve_cycles_missing_exr dve_cycles_missing_pattern dve_cycles_invalid_range
                    PROPERTIES WILL_FAIL TRUE)
                if(DVE_CYCLES_RUNTIME)
                    add_test(NAME dve_cycles_material_cpu COMMAND dve_cycles_material_tests
                        "${DVE_CYCLES_RUNTIME}/dve_cycles.dll" cpu)
                    option(DVE_TEST_CYCLES_ONEAPI "Compare CPU and oneAPI Cycles glass on supported hardware" OFF)
                    option(DVE_TEST_CYCLES_FILM "Inspect multilayer EXR with Python OpenEXR, NumPy and Pillow" OFF)
                    if(DVE_TEST_CYCLES_FILM AND DVE_ENABLE_LUA)
                        find_package(Python3 COMPONENTS Interpreter REQUIRED)
                        add_test(NAME dve_cycles_film COMMAND "${Python3_EXECUTABLE}" -B
                            "${CMAKE_CURRENT_SOURCE_DIR}/tests/player/cycles_film.py"
                            --player "$<TARGET_FILE:dve_player>" --output "${CMAKE_CURRENT_BINARY_DIR}/cycles-film"
                            $<$<BOOL:${DVE_TEST_CYCLES_ONEAPI}>:--oneapi> COMMAND_EXPAND_LISTS)
                        set_tests_properties(dve_cycles_film PROPERTIES RUN_SERIAL TRUE)
                        if(DVE_ENABLE_RTP_PLUGIN AND TARGET dve_rhi_vulkan)
                            add_test(NAME dve_cycles_foundry COMMAND "${Python3_EXECUTABLE}" -B
                                "${CMAKE_CURRENT_SOURCE_DIR}/tests/player/cycles_foundry.py"
                                --player "$<TARGET_FILE:dve_player>" --output "${CMAKE_CURRENT_BINARY_DIR}/cycles-foundry"
                                $<$<BOOL:${DVE_TEST_CYCLES_ONEAPI}>:--oneapi> COMMAND_EXPAND_LISTS)
                            set_tests_properties(dve_cycles_foundry PROPERTIES RUN_SERIAL TRUE)
                        endif()
                    endif()
                    if(DVE_TEST_CYCLES_ONEAPI)
                        add_test(NAME dve_cycles_material_parity COMMAND dve_cycles_material_tests
                            "${DVE_CYCLES_RUNTIME}/dve_cycles.dll" compare)
                    endif()
                endif()
            endif()
        endif()
        if(DVE_BUILD_TESTS)
            add_test(NAME dve_xess_invalid COMMAND dve_player --xess unknown --print-render-settings)
            add_test(NAME dve_xess_wrong_renderer COMMAND dve_player --renderer cpu --xess quality --print-render-settings)
            add_test(NAME dve_xess_incompatible COMMAND dve_player --xess quality --aa off --print-render-settings)
            set_tests_properties(dve_xess_invalid dve_xess_wrong_renderer dve_xess_incompatible PROPERTIES WILL_FAIL TRUE)
            if(TARGET dve_rhi_vulkan)
                add_test(NAME dve_xess_profile COMMAND dve_player --xess balanced --render-profile cinematic --print-render-settings)
                set_tests_properties(dve_xess_profile PROPERTIES PASS_REGULAR_EXPRESSION
                    "renderer=vulkan quality=balanced .*xess=balanced aa=on")
            endif()
            add_test(NAME dve_profile_realtime COMMAND dve_player --print-render-settings
                --render-profile realtime --renderer cpu)
            set_tests_properties(dve_profile_realtime PROPERTIES PASS_REGULAR_EXPRESSION
                "profile=realtime renderer=cpu quality=fast samples=scene bounces=scene")
            add_test(NAME dve_profile_cinematic COMMAND dve_player --renderer cpu
                --render-profile cinematic --print-render-settings)
            set_tests_properties(dve_profile_cinematic PROPERTIES PASS_REGULAR_EXPRESSION
                "profile=cinematic renderer=cpu quality=balanced samples=2 bounces=2")
            add_test(NAME dve_profile_override COMMAND dve_player --path-samples 7 --quality reference
                --render-profile cinematic --renderer cpu --path-bounces 3 --print-render-settings)
            set_tests_properties(dve_profile_override PROPERTIES PASS_REGULAR_EXPRESSION
                "profile=cinematic renderer=cpu quality=reference samples=7 bounces=3")
            add_test(NAME dve_profile_unknown COMMAND dve_player --render-profile unknown --print-render-settings)
            set_tests_properties(dve_profile_unknown PROPERTIES WILL_FAIL TRUE)
            if(WIN32)
                add_test(NAME dve_profile_movie COMMAND dve_player --render-profile movie --print-render-settings)
                set_tests_properties(dve_profile_movie PROPERTIES PASS_REGULAR_EXPRESSION
                    "profile=movie renderer=cycles quality=reference samples=128 bounces=6 denoise=intel")
                add_test(NAME dve_profile_reference COMMAND dve_player --render-profile reference --print-render-settings)
                set_tests_properties(dve_profile_reference PROPERTIES PASS_REGULAR_EXPRESSION
                    "profile=reference renderer=cycles quality=reference samples=1024 bounces=8 denoise=off")
                add_test(NAME dve_profile_cycles_override COMMAND dve_player --cycles-samples 512
                    --path-samples 64 --denoise off --render-profile movie --gi off --print-render-settings)
                set_tests_properties(dve_profile_cycles_override PROPERTIES PASS_REGULAR_EXPRESSION
                    "profile=movie renderer=cycles quality=reference samples=512 bounces=0 denoise=off")
            endif()
            add_test(NAME dve_rainbow_list COMMAND dve_player --benchmark rainbow --list)
            set_tests_properties(dve_rainbow_list PROPERTIES
                PASS_REGULAR_EXPRESSION "rs-dxr" FAIL_REGULAR_EXPRESSION "fatal")
            # Match the rejection message itself: WILL_FAIL would also pass
            # on a crash, and the message is only printed on the clean
            # invalid-argument path.
            add_test(NAME dve_rainbow_invalid COMMAND dve_player --benchmark rainbow --preset raster,raster)
            set_tests_properties(dve_rainbow_invalid PROPERTIES
                PASS_REGULAR_EXPRESSION "Unknown or duplicate Rainbow preset")
            if(DVE_ENABLE_LUA)
                add_test(NAME dve_rainbow_scene COMMAND dve_player
                    --project "$<TARGET_FILE_DIR:dve_player>/rainbow" --headless --no-audio
                    --renderer cpu --quality fast --render-size 32x18 --frames 3
                    --fixed-dt 0.033333 --save-dir "${CMAKE_CURRENT_BINARY_DIR}/rainbow_test_saves")
                # Require the success line after the circuit marker too, so
                # a crash mid-flight cannot pass on the marker alone (the
                # regex replaces the exit-code check).
                set_tests_properties(dve_rainbow_scene PROPERTIES
                    PASS_REGULAR_EXPRESSION "CIRCUIT 1(.|\n)*dve_player: PASS" TIMEOUT 120)
            endif()
        endif()
        # Ship the deterministic flight with the Lua player. Keep it separate from
        # game packages so the ordinary player still boots the user's content.
        if(DVE_ENABLE_LUA)
            file(GLOB_RECURSE _rainbow_files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/rainbow/*")
            set_property(TARGET dve_player APPEND PROPERTY LINK_DEPENDS "${_rainbow_files}")
            add_custom_command(TARGET dve_player POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E remove_directory "$<TARGET_FILE_DIR:dve_player>/rainbow"
                COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets/rainbow"
                        "$<TARGET_FILE_DIR:dve_player>/rainbow"
                VERBATIM)
        endif()
        target_link_libraries(dve_player PRIVATE dve::player_runtime dve::platform_sdl3)
        if(TARGET dve_rhi_vulkan AND DVE_XESS_ROOT)
            set(_xess_files "${DVE_XESS_ROOT}/bin/libxess.dll" "${DVE_XESS_ROOT}/LICENSE.txt"
                "${DVE_XESS_ROOT}/third-party-programs.txt")
            add_custom_command(TARGET dve_player POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:dve_player>/xess"
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${_xess_files} "$<TARGET_FILE_DIR:dve_player>/xess"
                VERBATIM)
            install(FILES ${_xess_files} DESTINATION "${CMAKE_INSTALL_BINDIR}/xess" COMPONENT RuntimeDeps)
        endif()
        if(TARGET dve_cryo_gpu) # snow presets grow on the card
            target_link_libraries(dve_player PRIVATE dve::cryo_gpu)
        endif()
        if(RAYSYNAPSE_ROOT)
            if(NOT WIN32 OR NOT EXISTS "${RAYSYNAPSE_ROOT}/engine/CMakeLists.txt")
                message(FATAL_ERROR "RaySynapse needs Windows and a valid RAYSYNAPSE_ROOT checkout")
            endif()
            block()
                set(BUILD_TESTING OFF)
                set(ENGINE_BUILD_DEVICE ON)
                set(ENGINE_EXPERIMENTAL_VULKAN OFF)
                add_subdirectory("${RAYSYNAPSE_ROOT}/engine" raysynapse EXCLUDE_FROM_ALL)
            endblock()
            include(cmake/RaySynapseAtmosphere.cmake)
            find_package(PNG REQUIRED)
            target_sources(dve_player PRIVATE src/player/raysynapse_renderer.cpp)
            target_link_libraries(dve_player PRIVATE engine::device PNG::PNG)
            if(DVE_BUILD_TESTS)
                add_executable(dve_raysynapse_material_tests tests/test_raysynapse_material.cpp)
                target_link_libraries(dve_raysynapse_material_tests PRIVATE dve::player_runtime engine::device)
                add_test(NAME dve_raysynapse_material_tests COMMAND dve_raysynapse_material_tests)
                option(DVE_TEST_RAYSYNAPSE_GPU "Run offscreen RaySynapse glass regressions on D3D12" OFF)
                if(DVE_TEST_RAYSYNAPSE_GPU)
                    add_executable(dve_raysynapse_glass_tests tests/player/raysynapse_glass.cpp
                        src/player/raysynapse_renderer.cpp)
                    target_link_libraries(dve_raysynapse_glass_tests PRIVATE dve::player_runtime engine::device PNG::PNG)
                    add_dependencies(dve_raysynapse_glass_tests dve_player)
                    add_test(NAME dve_raysynapse_glass COMMAND dve_raysynapse_glass_tests
                        "$<TARGET_FILE_DIR:dve_player>/shaders")
                endif()
            endif()
            target_compile_definitions(dve_player PRIVATE DVE_PLAYER_HAVE_RAYSYNAPSE=1)
            engine_stage_pipeline(dve_player)
            engine_stage_photometric(dve_player)
            engine_stage_lobes(dve_player)
            engine_stage_scatter(dve_player)
            engine_stage_sky(dve_player)
            engine_stage_ray_shadows(dve_player)
            # Build a DVE-only entry point against the selected SDK. The SDK
            # checkout and its own staged programs remain unchanged.
            # Honour the exact compiler the user named; a cached find_program
            # result would silently keep a stale one after SLANGC changes.
            if(SLANGC AND EXISTS "${SLANGC}")
                set(DVE_RS_SLANGC "${SLANGC}")
            else()
                find_program(DVE_RS_SLANGC NAMES slangc)
                if(NOT DVE_RS_SLANGC)
                    message(FATAL_ERROR "RaySynapse needs slangc: pass -DSLANGC=<path to slangc> or put slangc on PATH")
                endif()
            endif()
            set(_rs_shaders "${RAYSYNAPSE_ROOT}/engine/device/shaders")
            set(_dve_ray "${CMAKE_CURRENT_BINARY_DIR}/dve-rs-ray.slang")
            add_custom_command(OUTPUT "${_dve_ray}"
                COMMAND "${CMAKE_COMMAND}" "-DSOURCE=${_rs_shaders}/transport.slang"
                    "-DOUTPUT=${_dve_ray}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/RaySynapseTransport.cmake"
                DEPENDS "${_rs_shaders}/transport.slang" cmake/RaySynapseTransport.cmake VERBATIM)
            set(_dve_lobes "${CMAKE_CURRENT_BINARY_DIR}/dve-rs-lobes.slang")
            add_custom_command(OUTPUT "${_dve_lobes}"
                COMMAND "${CMAKE_COMMAND}" "-DSOURCE=${_rs_shaders}" "-DOUTPUT=${_dve_lobes}"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/RaySynapseLobes.cmake"
                DEPENDS "${_rs_shaders}/transport.slang" "${_rs_shaders}/mesh.slang"
                    "${_rs_shaders}/lobes.slang" cmake/RaySynapseLobes.cmake
                    shaders/raysynapse_transmission.slang shaders/common/glass_frame.hlsli VERBATIM)
            function(dve_rs_fragment name source entry)
                set(out "${CMAKE_CURRENT_BINARY_DIR}/dve-rs-${name}.dxil")
                add_custom_command(OUTPUT "${out}"
                    COMMAND "${DVE_RS_SLANGC}" "${source}" -stage fragment -entry "${entry}"
                        -target dxil -matrix-layout-column-major -O2 -profile sm_6_5
                        -DPHOTOMETRIC=1 ${ARGN} -I "${RAYSYNAPSE_ROOT}"
                        -I "${_rs_shaders}" -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
                        -depfile "${out}.d" -o "${out}"
                    # Explicit SDK includes too: the depfile only exists
                    # after the first build, and a spelling mismatch in it
                    # would otherwise leave stale DXIL.
                    DEPENDS "${source}" shaders/raysynapse_reflection.slang
                        shaders/raysynapse_atmosphere.slang
                        shaders/common/player_weather.hlsli
                        shaders/common/cloud_shade.hlsli
                        shaders/common/rain_shelter.hlsli
                        shaders/common/sky_layers.hlsli
                        shaders/common/sky_high.hlsli
                        shaders/common/sky_formations.hlsli
                        shaders/common/sky_cloudscapes.hlsli
                        shaders/common/sky_weather_types.hlsli
                        shaders/common/sky_shapes.hlsli
                        "${_rs_shaders}/resolve.slang"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/tonemap_curves.hlsli"
                    DEPFILE "${out}.d" VERBATIM)
                add_custom_target(dve_rs_${name} DEPENDS "${out}")
                add_dependencies(dve_player dve_rs_${name})
                set_property(TARGET dve_player APPEND PROPERTY LINK_DEPENDS "${out}")
                set(staged "physical-${name}-ps.dxil")
                if(name MATCHES "^lobes-")
                    set(staged "${name}-ps.dxil")
                elseif(name STREQUAL "atmosphere")
                    set(staged "custom-resolve-ps.dxil")
                endif()
                add_custom_command(TARGET dve_player POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${out}"
                        "$<TARGET_FILE_DIR:dve_player>/shaders/${staged}")
            endfunction()
            dve_rs_fragment(lobes-scene "${_dve_lobes}" psScene -DLOBES=1 -DOCCLUSION=1)
            dve_rs_fragment(ray "${_dve_ray}" psScene -DRAY=1)
            dve_rs_fragment(resolve "${CMAKE_CURRENT_SOURCE_DIR}/shaders/raysynapse_resolve.slang" dveResolve)
            dve_rs_fragment(atmosphere "${CMAKE_CURRENT_SOURCE_DIR}/shaders/raysynapse_resolve.slang" dveResolve -DDVE_ATMOSPHERE=1)
            add_custom_command(TARGET dve_player POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${RAYSYNAPSE_ROOT}/LICENSE"
                        "$<TARGET_FILE_DIR:dve_player>/RaySynapse-LICENSE.txt")
        endif()
        if(TARGET dve_audio_sdl3)
            target_link_libraries(dve_player PRIVATE dve::audio_sdl3)
            target_compile_definitions(dve_player PRIVATE DVE_PLAYER_HAVE_AUDIO=1)
        endif()
        if(NOT MSVC)
            target_compile_options(dve_player PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
        endif()
        message(STATUS "dve_player: enabled (SDL3 target ${DVE_SDL3_TARGET})")

        # The player must never link the editor. Walk the link closure at configure time.
        set(_dve_player_closure "")
        set(_dve_player_pending dve_player_runtime dve_platform_sdl3)
        if(TARGET dve_audio_sdl3)
            list(APPEND _dve_player_pending dve_audio_sdl3)
        endif()
        while(_dve_player_pending)
            list(POP_FRONT _dve_player_pending _dve_item)
            if(_dve_item MATCHES "^dve::(.*)$")
                set(_dve_item "dve_${CMAKE_MATCH_1}")
            endif()
            if(NOT TARGET ${_dve_item} OR _dve_item IN_LIST _dve_player_closure)
                continue()
            endif()
            list(APPEND _dve_player_closure ${_dve_item})
            get_target_property(_dve_aliased ${_dve_item} ALIASED_TARGET)
            if(_dve_aliased)
                list(APPEND _dve_player_pending ${_dve_aliased})
            endif()
            foreach(_dve_property LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
                get_target_property(_dve_links ${_dve_item} ${_dve_property})
                if(_dve_links)
                    list(APPEND _dve_player_pending ${_dve_links})
                endif()
            endforeach()
        endwhile()
        if("dve_editor" IN_LIST _dve_player_closure)
            message(FATAL_ERROR "dve_player must not link dve_editor (link closure: ${_dve_player_closure})")
        endif()
        list(JOIN _dve_player_closure "\n" _dve_player_closure_text)
        file(WRITE "${CMAKE_BINARY_DIR}/dve_player_link_closure.txt" "${_dve_player_closure_text}\n")
    else()
        message(STATUS "dve_player: disabled (needs SDL3; dve_player_runtime is still built)")
    endif()
endif()

option(DVE_BUILD_OPTICS "Build the optics bench and shared FFT" ON)
if(DVE_BUILD_OPTICS)
    add_library(dve_wave_optics src/wave_optics.cpp)
    add_library(dve::wave_optics ALIAS dve_wave_optics)
    target_link_libraries(dve_wave_optics PUBLIC dve::core)
    # Some DXC builds (e.g. the Windows SDK copy) lack SPIR-V codegen; probe before using it,
    # as the player and GPU test blocks do. Without it the bench stays CPU-only.
    set(_dve_wave_dxc OFF)
    if(TARGET dve_rhi_vulkan)
        find_program(DVE_DXC_EXECUTABLE NAMES dxc HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")
        if(DVE_DXC_EXECUTABLE)
            set(_wave_probe "${CMAKE_CURRENT_BINARY_DIR}/wave-dxc-probe")
            file(MAKE_DIRECTORY "${_wave_probe}")
            file(WRITE "${_wave_probe}/probe.hlsl" "float4 main() : SV_Target { return 0; }\n")
            execute_process(COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -T ps_6_0 -E main
                    -Fo "${_wave_probe}/probe.spv" "${_wave_probe}/probe.hlsl"
                RESULT_VARIABLE _wave_probe_result OUTPUT_QUIET ERROR_QUIET)
            if(_wave_probe_result EQUAL 0 AND EXISTS "${_wave_probe}/probe.spv")
                set(_dve_wave_dxc ON)
            else()
                message(STATUS "DXC at ${DVE_DXC_EXECUTABLE} has no SPIR-V codegen; Forge FFT stays CPU-only")
            endif()
        endif()
    endif()
    if(_dve_wave_dxc)
        set(_wave_spv "${CMAKE_CURRENT_BINARY_DIR}/wave_fft.spv")
        add_custom_command(OUTPUT "${_wave_spv}"
            COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout
                -T cs_6_0 -E main -Fo "${_wave_spv}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/wave_fft_cs.hlsl"
            DEPENDS shaders/wave_fft_cs.hlsl VERBATIM)
        target_sources(dve_wave_optics PRIVATE src/wave_fft_vulkan.cpp "${_wave_spv}")
        target_compile_definitions(dve_wave_optics PUBLIC DVE_WAVE_VULKAN=1 PRIVATE DVE_WAVE_SPV="${_wave_spv}")
        target_link_libraries(dve_wave_optics PRIVATE dve::rhi_vulkan)
    endif()
    if(TARGET dve_asset_pipeline)
        add_executable(dve_inverse_export apps/dve_inverse_export.cpp)
        target_include_directories(dve_inverse_export PRIVATE src)
        target_link_libraries(dve_inverse_export PRIVATE dve::asset_pipeline)
        if(TARGET dve_desktop_editor)
            add_dependencies(dve_desktop_editor dve_inverse_export)
        endif()
    endif()
    add_executable(dve_optics apps/dve_optics.cpp)
    target_link_libraries(dve_optics PRIVATE dve::wave_optics)
    if(TARGET dve_desktop_editor)
        add_dependencies(dve_desktop_editor dve_optics)
    endif()
    if(DVE_BUILD_TESTS)
        add_executable(dve_wave_optics_tests tests/test_wave_optics.cpp)
        target_link_libraries(dve_wave_optics_tests PRIVATE dve::wave_optics)
        target_compile_definitions(dve_wave_optics_tests PRIVATE DVE_TEST_GLASS="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/forge_optics/iris.dveglass")
        add_test(NAME dve_wave_optics_tests COMMAND dve_wave_optics_tests)
        if(_dve_wave_dxc)
            add_test(NAME dve_wave_optics_vulkan_tests COMMAND dve_wave_optics_tests --vulkan)
            set_tests_properties(dve_wave_optics_vulkan_tests PROPERTIES SKIP_RETURN_CODE 77)
        endif()
        find_package(Python3 COMPONENTS Interpreter QUIET)
        if(Python3_Interpreter_FOUND)
            add_test(NAME dve_forge_camera_tests
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_forge_camera.py)
            add_test(NAME dve_forge_room_tests
                COMMAND ${Python3_EXECUTABLE} -c
                    "import importlib.util, runpy, sys; sys.exit(77) if not (importlib.util.find_spec('numpy') and importlib.util.find_spec('PIL')) else runpy.run_path(sys.argv[1], run_name='__main__')"
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_forge_room.py)
            set_tests_properties(dve_forge_room_tests PROPERTIES SKIP_RETURN_CODE 77)
        endif()
    endif()
endif()

# Manufacturing lives in dve_asset_pipeline, independent of the optics bench;
# keep its test registered when optics is off.
if(DVE_BUILD_TESTS AND TARGET dve_asset_pipeline)
    add_executable(dve_manufacturing_tests tests/test_manufacturing.cpp)
    target_link_libraries(dve_manufacturing_tests PRIVATE dve::asset_pipeline)
    add_test(NAME dve_manufacturing_tests COMMAND dve_manufacturing_tests)
endif()

if(DVE_BUILD_ASSET_COOKER)
    add_executable(dve_cook_model apps/dve_cook_model.cpp)
    target_link_libraries(dve_cook_model PRIVATE dve::asset_pipeline)
    add_executable(dve_cook_mesh apps/dve_cook_mesh.cpp)
    target_link_libraries(dve_cook_mesh PRIVATE dve::asset_pipeline)
    add_executable(dve_cook_mapsynth apps/dve_cook_mapsynth.cpp)
    target_link_libraries(dve_cook_mapsynth PRIVATE dve::asset_pipeline)
    add_executable(dve_cook_inverse apps/dve_cook_inverse.cpp)
    target_link_libraries(dve_cook_inverse PRIVATE dve::asset_pipeline PNG::PNG)
    if(TARGET dve_render_bridge)
        target_link_libraries(dve_cook_inverse PRIVATE dve::render_bridge)
        target_compile_definitions(dve_cook_inverse PRIVATE DVE_INVERSE_MIPS=1)
        if(TARGET dve_rhi_vulkan AND _dve_player_dxc)
            set(_inverse_spv "${CMAKE_CURRENT_BINARY_DIR}/inverse_alpha.spv")
            add_custom_command(OUTPUT "${_inverse_spv}"
                COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout
                    -T cs_6_0 -E main -Fo "${_inverse_spv}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/inverse_alpha_cs.hlsl"
                DEPENDS shaders/inverse_alpha_cs.hlsl VERBATIM)
            target_sources(dve_cook_inverse PRIVATE apps/inverse_alpha_gpu.cpp "${_inverse_spv}")
            target_compile_definitions(dve_cook_inverse PRIVATE DVE_ALPHA_SPV="${_inverse_spv}")
            target_link_libraries(dve_cook_inverse PRIVATE dve::rhi_vulkan)
        endif()
    endif()
    add_executable(dve_cook_caustic apps/dve_cook_caustic.cpp)
    target_link_libraries(dve_cook_caustic PRIVATE dve::asset_pipeline)
    add_executable(dve_cook_scratches apps/dve_cook_scratches.cpp)
    target_link_libraries(dve_cook_scratches PRIVATE dve::asset_pipeline)
    add_executable(dve_cook_rig apps/dve_cook_rig.cpp)
    target_link_libraries(dve_cook_rig PRIVATE dve::asset_pipeline)
    add_executable(dve_remesh_mesh apps/dve_remesh_mesh.cpp)
    target_link_libraries(dve_remesh_mesh PRIVATE dve::asset_pipeline)
endif()

if(DVE_BUILD_BENCHMARK AND DVE_BUILD_RHI)
    add_executable(dve_hybrid_geometry_demo apps/hybrid_geometry_demo.cpp)
    target_link_libraries(dve_hybrid_geometry_demo PRIVATE dve::core dve::render_bridge dve::rhi)
    add_executable(dve_polygon_render_demo apps/polygon_render_demo.cpp)
    target_link_libraries(dve_polygon_render_demo PRIVATE dve::core dve::render_bridge dve::rhi)
endif()

if(DVE_BUILD_TESTS)
    if(DVE_BUILD_PLATFORM AND DVE_BUILD_SDL3_CONTRACT_TESTS)
        add_library(dve_fake_sdl3 STATIC tests/fake_sdl3/fake_sdl3.cpp)
        target_include_directories(dve_fake_sdl3 PUBLIC tests/fake_sdl3)
        target_compile_features(dve_fake_sdl3 PUBLIC cxx_std_23)

        add_library(dve_platform_sdl3_contract STATIC src/platform/sdl_application_host.cpp)
        target_include_directories(dve_platform_sdl3_contract PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS} PRIVATE tests/fake_sdl3)
        target_compile_features(dve_platform_sdl3_contract PUBLIC cxx_std_23)
        target_link_libraries(dve_platform_sdl3_contract PUBLIC dve::platform dve_fake_sdl3)
        if(MSVC)
            target_compile_options(dve_platform_sdl3_contract PRIVATE /W4 /permissive-)
        else()
            target_compile_options(dve_platform_sdl3_contract PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
        endif()

        add_executable(dve_sdl_application_host_tests tests/test_sdl_application_host.cpp)
        target_include_directories(dve_sdl_application_host_tests PRIVATE tests/fake_sdl3)
        target_link_libraries(dve_sdl_application_host_tests PRIVATE dve_platform_sdl3_contract)
        add_test(NAME dve_sdl_application_host_tests COMMAND dve_sdl_application_host_tests)

        if(DVE_BUILD_EDITOR)
            add_library(dve_editor_sdl_canvas_contract STATIC src/editor_sdl_canvas.cpp)
            target_include_directories(dve_editor_sdl_canvas_contract PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS} PRIVATE tests/fake_sdl3)
            target_compile_features(dve_editor_sdl_canvas_contract PUBLIC cxx_std_23)
            target_link_libraries(dve_editor_sdl_canvas_contract PUBLIC dve::editor dve_platform_sdl3_contract dve_fake_sdl3)
            if(MSVC)
                target_compile_options(dve_editor_sdl_canvas_contract PRIVATE /W4 /permissive-)
            else()
                target_compile_options(dve_editor_sdl_canvas_contract PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
            endif()
            add_library(dve_audio_sdl3_contract STATIC src/audio/sdl_synth_audio_device.cpp src/audio/sdl_audio_input_device.cpp)
            target_include_directories(dve_audio_sdl3_contract PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS} PRIVATE tests/fake_sdl3)
            target_compile_features(dve_audio_sdl3_contract PUBLIC cxx_std_23)
            target_link_libraries(dve_audio_sdl3_contract PUBLIC dve::audio_synth dve_fake_sdl3)
            if(MSVC)
                target_compile_options(dve_audio_sdl3_contract PRIVATE /W4 /permissive-)
            else()
                target_compile_options(dve_audio_sdl3_contract PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
            endif()
            add_executable(dve_sdl_synth_audio_tests tests/test_sdl_synth_audio.cpp)
            target_include_directories(dve_sdl_synth_audio_tests PRIVATE tests/fake_sdl3)
            target_link_libraries(dve_sdl_synth_audio_tests PRIVATE dve_audio_sdl3_contract dve_fake_sdl3)
            add_test(NAME dve_sdl_synth_audio_tests COMMAND dve_sdl_synth_audio_tests)

            add_executable(dve_editor_sdl_canvas_zoom_tests tests/test_editor_sdl_canvas_zoom.cpp)
            target_include_directories(dve_editor_sdl_canvas_zoom_tests PRIVATE tests/fake_sdl3)
            target_link_libraries(dve_editor_sdl_canvas_zoom_tests PRIVATE dve_editor_sdl_canvas_contract)
            add_test(NAME dve_editor_sdl_canvas_zoom_tests COMMAND dve_editor_sdl_canvas_zoom_tests)

            add_executable(dve_desktop_editor_contract apps/dve_desktop_editor.cpp)
            target_include_directories(dve_desktop_editor_contract PRIVATE tests/fake_sdl3)
            target_link_libraries(dve_desktop_editor_contract PRIVATE dve_editor_sdl_canvas_contract dve_audio_sdl3_contract)
            add_test(NAME dve_desktop_editor_contract
                COMMAND dve_desktop_editor_contract --smoke
                    --accessibility-dump ${CMAKE_BINARY_DIR}/desktop_editor_accessibility.json)
        endif()
    endif()

    if(DVE_BUILD_PLATFORM AND DVE_BUILD_RHI)
        add_executable(dve_platform_rhi_tests tests/test_platform_rhi.cpp)
        target_link_libraries(dve_platform_rhi_tests PRIVATE dve::platform dve::rhi dve::render_bridge)
        add_test(NAME dve_platform_rhi_tests COMMAND dve_platform_rhi_tests)
    endif()

    if(DVE_BUILD_RHI)
        add_executable(dve_pso2_preparation_tests tests/test_pipeline_preparation.cpp)
        target_link_libraries(dve_pso2_preparation_tests PRIVATE dve::rhi)
        add_test(NAME dve_pso2_preparation_tests COMMAND dve_pso2_preparation_tests)
        add_executable(dve_rhi_mrt_tests tests/test_rhi_mrt.cpp)
        target_link_libraries(dve_rhi_mrt_tests PRIVATE dve::rhi)
        add_test(NAME dve_rhi_mrt_tests COMMAND dve_rhi_mrt_tests)
        add_executable(dve_compressed_texture_tests tests/test_compressed_texture.cpp)
        target_link_libraries(dve_compressed_texture_tests PRIVATE dve::core dve::rhi)
        add_test(NAME dve_compressed_texture_tests COMMAND dve_compressed_texture_tests)
        add_executable(dve_texture_native_cook_tests tests/test_texture_native_cook.cpp)
        target_link_libraries(dve_texture_native_cook_tests PRIVATE dve::core dve::rhi)
        add_test(NAME dve_texture_native_cook_tests COMMAND dve_texture_native_cook_tests)
        add_executable(dve_texture_t1_format_tests tests/test_texture_t1_formats.cpp)
        target_link_libraries(dve_texture_t1_format_tests PRIVATE dve::core dve::rhi)
        add_test(NAME dve_texture_t1_format_tests COMMAND dve_texture_t1_format_tests)
    endif()

    add_executable(dve_nntc_material_tests tests/test_nntc_material.cpp)
    target_link_libraries(dve_nntc_material_tests PRIVATE dve::core)
    add_test(NAME dve_nntc_material_tests COMMAND dve_nntc_material_tests)
    add_executable(dve_deformable_ground_tests tests/test_deformable_ground.cpp)
    target_link_libraries(dve_deformable_ground_tests PRIVATE dve::core)
    add_test(NAME dve_deformable_ground_tests COMMAND dve_deformable_ground_tests)
    add_executable(dve_terrain_erosion_tests tests/test_terrain_erosion.cpp)
    target_link_libraries(dve_terrain_erosion_tests PRIVATE dve::core)
    add_test(NAME dve_terrain_erosion_tests COMMAND dve_terrain_erosion_tests)
    add_executable(dve_point_cloud_sdf_tests tests/test_point_cloud_sdf.cpp)
    target_link_libraries(dve_point_cloud_sdf_tests PRIVATE dve::core)
    add_test(NAME dve_point_cloud_sdf_tests COMMAND dve_point_cloud_sdf_tests)
    add_executable(dve_material_carving_tests tests/test_material_carving.cpp)
    target_link_libraries(dve_material_carving_tests PRIVATE dve::core)
    add_test(NAME dve_material_carving_tests COMMAND dve_material_carving_tests)
    add_executable(dve_uv_auto_pack_tests tests/test_uv_auto_pack.cpp)
    target_link_libraries(dve_uv_auto_pack_tests PRIVATE dve::core)
    add_test(NAME dve_uv_auto_pack_tests COMMAND dve_uv_auto_pack_tests)
    add_executable(dve_ppf_contact_solver_tests tests/test_ppf_contact_solver.cpp)
    target_link_libraries(dve_ppf_contact_solver_tests PRIVATE dve::core)
    add_test(NAME dve_ppf_contact_solver_tests COMMAND dve_ppf_contact_solver_tests)
    add_executable(dve_terrain_locomotion_tests tests/test_terrain_locomotion.cpp)
    target_link_libraries(dve_terrain_locomotion_tests PRIVATE dve::core)
    add_test(NAME dve_terrain_locomotion_tests COMMAND dve_terrain_locomotion_tests)
    add_executable(dve_surface_fractal_dither_tests tests/test_surface_fractal_dither.cpp)
    target_link_libraries(dve_surface_fractal_dither_tests PRIVATE dve::core)
    add_test(NAME dve_surface_fractal_dither_tests COMMAND dve_surface_fractal_dither_tests)
    add_executable(dve_lightweight_rigid_solver_tests tests/test_lightweight_rigid_solver.cpp)
    target_link_libraries(dve_lightweight_rigid_solver_tests PRIVATE dve::core)
    add_test(NAME dve_lightweight_rigid_solver_tests COMMAND dve_lightweight_rigid_solver_tests)
    add_executable(dve_openpbr_surface_tests tests/test_openpbr_surface.cpp)
    target_link_libraries(dve_openpbr_surface_tests PRIVATE dve::core)
    add_test(NAME dve_openpbr_surface_tests COMMAND dve_openpbr_surface_tests)
    add_executable(dve_material_graph_designer_tests tests/test_material_graph_designer.cpp)
    target_link_libraries(dve_material_graph_designer_tests PRIVATE dve::core)
    add_test(NAME dve_material_graph_designer_tests COMMAND dve_material_graph_designer_tests)
    add_executable(dve_material_painter_core_tests tests/test_material_painter_core.cpp)
    target_link_libraries(dve_material_painter_core_tests PRIVATE dve::core)
    add_test(NAME dve_material_painter_core_tests COMMAND dve_material_painter_core_tests)
    add_executable(dve_restir_path_tracer_tests tests/test_restir_path_tracer.cpp)
    target_link_libraries(dve_restir_path_tracer_tests PRIVATE dve::core)
    add_test(NAME dve_restir_path_tracer_tests COMMAND dve_restir_path_tracer_tests)
    add_executable(dve_camera_rig_weights_tests tests/test_camera_rig_weights.cpp)
    target_link_libraries(dve_camera_rig_weights_tests PRIVATE dve::core)
    add_test(NAME dve_camera_rig_weights_tests COMMAND dve_camera_rig_weights_tests)
    add_executable(dve_water_whitewater_tests tests/test_water_whitewater.cpp)
    target_link_libraries(dve_water_whitewater_tests PRIVATE dve::core)
    add_test(NAME dve_water_whitewater_tests COMMAND dve_water_whitewater_tests)
    add_executable(dve_gaussian_splat_lod_tests tests/test_gaussian_splat_lod.cpp)
    target_link_libraries(dve_gaussian_splat_lod_tests PRIVATE dve::core)
    add_test(NAME dve_gaussian_splat_lod_tests COMMAND dve_gaussian_splat_lod_tests)
    add_executable(dve_stylized_fx_recipes_tests tests/test_stylized_fx_recipes.cpp)
    target_link_libraries(dve_stylized_fx_recipes_tests PRIVATE dve::core)
    add_test(NAME dve_stylized_fx_recipes_tests COMMAND dve_stylized_fx_recipes_tests)
    add_executable(dve_gait_motion_synth_tests tests/test_gait_motion_synth.cpp)
    target_link_libraries(dve_gait_motion_synth_tests PRIVATE dve::core)
    add_test(NAME dve_gait_motion_synth_tests COMMAND dve_gait_motion_synth_tests)
    add_executable(dve_symplectic_integrator_tests tests/test_symplectic_integrator.cpp)
    target_link_libraries(dve_symplectic_integrator_tests PRIVATE dve::core)
    add_test(NAME dve_symplectic_integrator_tests COMMAND dve_symplectic_integrator_tests)
    add_executable(dve_editor_material_studio_tests tests/test_editor_material_studio.cpp)
    target_link_libraries(dve_editor_material_studio_tests PRIVATE dve::core)
    add_test(NAME dve_editor_material_studio_tests COMMAND dve_editor_material_studio_tests)
    add_executable(dve_xpbd_fracture_cloth_tests tests/test_xpbd_fracture_cloth.cpp)
    target_link_libraries(dve_xpbd_fracture_cloth_tests PRIVATE dve::core)
    add_test(NAME dve_xpbd_fracture_cloth_tests COMMAND dve_xpbd_fracture_cloth_tests)

    if(TARGET dve_rhi_vulkan)
        add_executable(dve_pso_cache_file_tests tests/test_pipeline_cache_file.cpp)
        target_link_libraries(dve_pso_cache_file_tests PRIVATE dve::rhi_vulkan)
        add_test(NAME dve_pso_cache_file_tests COMMAND dve_pso_cache_file_tests)
        add_executable(dve_vulkan_buffer_tests tests/test_vulkan_buffer_device.cpp)
        target_link_libraries(dve_vulkan_buffer_tests PRIVATE dve::rhi_vulkan dve::render_bridge)
        add_test(NAME dve_vulkan_buffer_tests COMMAND dve_vulkan_buffer_tests)
        add_executable(dve_vulkan_graphics_tests tests/test_vulkan_graphics_device.cpp)
        target_link_libraries(dve_vulkan_graphics_tests PRIVATE dve::rhi_vulkan)
        add_test(NAME dve_vulkan_graphics_tests COMMAND dve_vulkan_graphics_tests)
        add_executable(dve_scene_voxel_grid_tests tests/test_scene_voxel_grid.cpp)
        target_link_libraries(dve_scene_voxel_grid_tests PRIVATE dve::render_bridge dve::core)
        add_test(NAME dve_scene_voxel_grid_tests COMMAND dve_scene_voxel_grid_tests)
        add_executable(dve_vulkan_presentation_tests tests/test_vulkan_presentation.cpp)
        target_link_libraries(dve_vulkan_presentation_tests PRIVATE dve::rhi_vulkan)
        add_test(NAME dve_vulkan_presentation_tests COMMAND dve_vulkan_presentation_tests)
        add_executable(dve_v193_vulkan_sprite_tests tests/test_vulkan_sprite_rhi_v193.cpp)
        target_link_libraries(dve_v193_vulkan_sprite_tests PRIVATE
            dve::rhi_vulkan dve::render_bridge)
        target_compile_definitions(dve_v193_vulkan_sprite_tests PRIVATE
            DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_v193_vulkan_sprite_tests COMMAND dve_v193_vulkan_sprite_tests)
        add_executable(dve_depth_only_rhi_tests tests/test_depth_only_rhi.cpp)
        target_link_libraries(dve_depth_only_rhi_tests PRIVATE dve::rhi_vulkan)
        add_test(NAME dve_depth_only_rhi_tests COMMAND dve_depth_only_rhi_tests)
        add_executable(dve_vulkan_compute_tests tests/test_vulkan_compute_device.cpp)
        target_link_libraries(dve_vulkan_compute_tests PRIVATE dve::rhi_vulkan)
        add_test(NAME dve_vulkan_compute_tests COMMAND dve_vulkan_compute_tests)
        add_executable(dve_vulkan_camera_outputs_tests tests/test_vulkan_camera_outputs.cpp)
        target_link_libraries(dve_vulkan_camera_outputs_tests PRIVATE dve::render_bridge dve::rhi_vulkan)
        add_test(NAME dve_vulkan_camera_outputs_tests COMMAND dve_vulkan_camera_outputs_tests)

        find_program(DVE_DXC_EXECUTABLE NAMES dxc HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")
        set(_dve_dxc_spirv OFF)
        if(DVE_DXC_EXECUTABLE)
            # Some DXC builds (e.g. the Windows SDK copy) lack SPIR-V codegen; probe before using it.
            set(_probe_dir "${CMAKE_CURRENT_BINARY_DIR}/dxc-spirv-probe")
            file(MAKE_DIRECTORY "${_probe_dir}")
            file(WRITE "${_probe_dir}/probe.hlsl" "float4 main() : SV_Target { return 0; }\n")
            execute_process(COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -T ps_6_0 -E main
                    -Fo "${_probe_dir}/probe.spv" "${_probe_dir}/probe.hlsl"
                RESULT_VARIABLE _probe_result OUTPUT_QUIET ERROR_QUIET)
            if(_probe_result EQUAL 0 AND EXISTS "${_probe_dir}/probe.spv")
                set(_dve_dxc_spirv ON)
            else()
                message(STATUS "DXC at ${DVE_DXC_EXECUTABLE} has no SPIR-V codegen; GPU surface shader test will skip")
            endif()
        endif()
        if(TARGET dve_editor)
            add_executable(dve_gpu_material_surfaces_tests tests/test_gpu_material_surfaces.cpp)
            target_link_libraries(dve_gpu_material_surfaces_tests PRIVATE dve::rhi_vulkan dve::editor)
            add_executable(dve_gpu_clear_glass_tests tests/test_gpu_clear_glass.cpp)
            target_link_libraries(dve_gpu_clear_glass_tests PRIVATE dve::rhi_vulkan dve::render_bridge)
            add_test(NAME dve_gpu_clear_glass_tests COMMAND dve_gpu_clear_glass_tests)
            set_tests_properties(dve_gpu_clear_glass_tests PROPERTIES
                FAIL_REGULAR_EXPRESSION "\\[dve vulkan error\\];doesn.t match the VkImageView")
            if(_dve_dxc_spirv)
                set(_split_rc_shader "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_intervals_cs.spv")
                add_custom_command(OUTPUT "${_split_rc_shader}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/split-rc"
                    COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2
                        -T cs_6_0 -E main -Fo "${_split_rc_shader}"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_intervals_cs.hlsl"
                    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_intervals_cs.hlsl"
                    VERBATIM)
                add_custom_target(dve_split_rc_interval_shader DEPENDS "${_split_rc_shader}")
                add_executable(dve_gpu_split_rc_interval_tests tests/test_gpu_split_rc_intervals.cpp)
                target_link_libraries(dve_gpu_split_rc_interval_tests PRIVATE dve::rhi_vulkan)
                add_dependencies(dve_gpu_split_rc_interval_tests dve_split_rc_interval_shader)
                add_test(NAME dve_gpu_split_rc_interval_tests
                    COMMAND dve_gpu_split_rc_interval_tests "${_split_rc_shader}")
                set(_split_rc_probe_shader "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_probe_assign_cs.spv")
                add_custom_command(OUTPUT "${_split_rc_probe_shader}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/split-rc"
                    COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2
                        -T cs_6_0 -E main -Fo "${_split_rc_probe_shader}"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_probe_assign_cs.hlsl"
                    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_probe_assign_cs.hlsl"
                    VERBATIM)
                add_custom_target(dve_split_rc_probe_shader DEPENDS "${_split_rc_probe_shader}")
                add_executable(dve_gpu_split_rc_probe_tests tests/test_gpu_split_rc_probes.cpp)
                target_link_libraries(dve_gpu_split_rc_probe_tests PRIVATE dve::rhi_vulkan)
                add_dependencies(dve_gpu_split_rc_probe_tests dve_split_rc_probe_shader)
                add_test(NAME dve_gpu_split_rc_probe_tests
                    COMMAND dve_gpu_split_rc_probe_tests "${_split_rc_probe_shader}")
                set(_split_rc_merge_shader "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_merge_cs.spv")
                add_custom_command(OUTPUT "${_split_rc_merge_shader}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/split-rc"
                    COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2
                        -T cs_6_0 -E main -Fo "${_split_rc_merge_shader}"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_merge_cs.hlsl"
                    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_merge_cs.hlsl"
                    VERBATIM)
                add_custom_target(dve_split_rc_merge_shader DEPENDS "${_split_rc_merge_shader}")
                set(_split_rc_voxel_shader "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_voxel_trace_cs.spv")
                add_custom_command(OUTPUT "${_split_rc_voxel_shader}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/split-rc"
                    COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2
                        -T cs_6_0 -E main -Fo "${_split_rc_voxel_shader}"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_voxel_trace_cs.hlsl"
                    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_voxel_trace_cs.hlsl"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/scene_voxel_trace.hlsli"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/live_bindings.hlsli"
                    VERBATIM)
                add_custom_target(dve_split_rc_voxel_shader DEPENDS "${_split_rc_voxel_shader}")
                add_executable(dve_gpu_split_rc_voxel_tests tests/test_gpu_split_rc_voxels.cpp)
                target_link_libraries(dve_gpu_split_rc_voxel_tests PRIVATE dve::rhi_vulkan)
                add_dependencies(dve_gpu_split_rc_voxel_tests dve_split_rc_voxel_shader dve_split_rc_interval_shader dve_split_rc_merge_shader)
                add_test(NAME dve_gpu_split_rc_voxel_tests
                    COMMAND dve_gpu_split_rc_voxel_tests "${_split_rc_voxel_shader}" "${_split_rc_shader}" "${_split_rc_merge_shader}")
                set(_split_rc_compact_shader "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_compact_offsets_cs.spv")
                set(_split_rc_accum_shader "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_accumulate_cs.spv")
                set(_split_rc_resolve_shader "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_resolve_cs.spv")
                foreach(_split_stage IN ITEMS accumulate resolve)
                    set(_stage_spv "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_${_split_stage}_cs.spv")
                    add_custom_command(OUTPUT "${_stage_spv}"
                        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/split-rc"
                        COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2
                            -T cs_6_0 -E main -Fo "${_stage_spv}"
                            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_${_split_stage}_cs.hlsl"
                        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_${_split_stage}_cs.hlsl"
                        VERBATIM)
                endforeach()
                add_custom_target(dve_split_rc_accum_shaders DEPENDS "${_split_rc_accum_shader}" "${_split_rc_resolve_shader}")
                add_executable(dve_gpu_split_rc_accum_tests tests/test_gpu_split_rc_accumulation.cpp)
                target_link_libraries(dve_gpu_split_rc_accum_tests PRIVATE dve::rhi_vulkan)
                add_dependencies(dve_gpu_split_rc_accum_tests dve_split_rc_accum_shaders dve_split_rc_probe_shader dve_split_rc_voxel_shader dve_split_rc_interval_shader dve_split_rc_compact_shader)
                add_test(NAME dve_gpu_split_rc_accum_tests
                    COMMAND dve_gpu_split_rc_accum_tests "${_split_rc_probe_shader}" "${_split_rc_accum_shader}" "${_split_rc_resolve_shader}" "${_split_rc_voxel_shader}" "${_split_rc_shader}" "${_split_rc_compact_shader}")
                add_custom_command(OUTPUT "${_split_rc_compact_shader}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/split-rc"
                    COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2
                        -T cs_6_0 -E main -Fo "${_split_rc_compact_shader}"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_compact_offsets_cs.hlsl"
                    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_compact_offsets_cs.hlsl"
                    VERBATIM)
                add_custom_target(dve_split_rc_compact_shader DEPENDS "${_split_rc_compact_shader}")
                set(_split_rc_scatter_shader "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_scatter_cs.spv")
                add_custom_command(OUTPUT "${_split_rc_scatter_shader}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/split-rc"
                    COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2
                        -T cs_6_0 -E main -Fo "${_split_rc_scatter_shader}"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_scatter_cs.hlsl"
                    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_scatter_cs.hlsl"
                    VERBATIM)
                add_custom_target(dve_split_rc_scatter_shader DEPENDS "${_split_rc_scatter_shader}")
                set(_split_rc_spatial_shader "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_spatial_merge_cs.spv")
                add_custom_command(OUTPUT "${_split_rc_spatial_shader}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/split-rc"
                    COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2
                        -T cs_6_0 -E main -Fo "${_split_rc_spatial_shader}"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_spatial_merge_cs.hlsl"
                    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_spatial_merge_cs.hlsl"
                    VERBATIM)
                add_custom_target(dve_split_rc_spatial_shader DEPENDS "${_split_rc_spatial_shader}")
                add_executable(dve_gpu_split_rc_spatial_tests tests/test_gpu_split_rc_spatial_merge.cpp)
                target_link_libraries(dve_gpu_split_rc_spatial_tests PRIVATE dve::rhi_vulkan)
                add_dependencies(dve_gpu_split_rc_spatial_tests dve_split_rc_spatial_shader dve_split_rc_compact_shader dve_split_rc_scatter_shader dve_split_rc_gather_shader)
                add_test(NAME dve_gpu_split_rc_spatial_tests
                    COMMAND dve_gpu_split_rc_spatial_tests "${_split_rc_spatial_shader}" "${_split_rc_compact_shader}" "${_split_rc_scatter_shader}" "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_diffuse_gather_cs.spv")
                set(_split_rc_expand_shader "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_expand_probes_cs.spv")
                set(_split_rc_directions_shader "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_directions_cs.spv")
                foreach(_split_stage IN ITEMS expand_probes directions)
                    set(_stage_spv "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_${_split_stage}_cs.spv")
                    add_custom_command(OUTPUT "${_stage_spv}"
                        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/split-rc"
                        COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2
                            -T cs_6_0 -E main -Fo "${_stage_spv}"
                            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_${_split_stage}_cs.hlsl"
                        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_${_split_stage}_cs.hlsl"
                        VERBATIM)
                endforeach()
                add_custom_target(dve_split_rc_geometry_shaders DEPENDS "${_split_rc_expand_shader}" "${_split_rc_directions_shader}")
                add_executable(dve_gpu_split_rc_geometry_tests tests/test_gpu_split_rc_geometry.cpp)
                target_link_libraries(dve_gpu_split_rc_geometry_tests PRIVATE dve::rhi_vulkan)
                add_dependencies(dve_gpu_split_rc_geometry_tests dve_split_rc_geometry_shaders dve_split_rc_probe_shader)
                add_test(NAME dve_gpu_split_rc_geometry_tests
                    COMMAND dve_gpu_split_rc_geometry_tests "${_split_rc_expand_shader}" "${_split_rc_probe_shader}" "${_split_rc_directions_shader}")
                set(_split_rc_gather_shader "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_diffuse_gather_cs.spv")
                add_custom_command(OUTPUT "${_split_rc_gather_shader}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/split-rc"
                    COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2
                        -T cs_6_0 -E main -Fo "${_split_rc_gather_shader}"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_diffuse_gather_cs.hlsl"
                    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_diffuse_gather_cs.hlsl"
                    VERBATIM)
                add_custom_target(dve_split_rc_gather_shader DEPENDS "${_split_rc_gather_shader}")
                add_executable(dve_gpu_split_rc_gather_tests tests/test_gpu_split_rc_gather.cpp)
                target_link_libraries(dve_gpu_split_rc_gather_tests PRIVATE dve::rhi_vulkan)
                add_dependencies(dve_gpu_split_rc_gather_tests dve_split_rc_gather_shader)
                add_test(NAME dve_gpu_split_rc_gather_tests
                    COMMAND dve_gpu_split_rc_gather_tests "${_split_rc_gather_shader}")
                set(_split_rc_queries_shader "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_build_queries_cs.spv")
                add_custom_command(OUTPUT "${_split_rc_queries_shader}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/split-rc"
                    COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2
                        -T cs_6_0 -E main -Fo "${_split_rc_queries_shader}"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_build_queries_cs.hlsl"
                    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_build_queries_cs.hlsl"
                    VERBATIM)
                add_custom_target(dve_split_rc_queries_shader DEPENDS "${_split_rc_queries_shader}")
                add_executable(dve_gpu_split_rc_hierarchy_tests tests/test_gpu_split_rc_hierarchy.cpp)
                target_link_libraries(dve_gpu_split_rc_hierarchy_tests PRIVATE dve::rhi_vulkan)
                add_dependencies(dve_gpu_split_rc_hierarchy_tests dve_split_rc_queries_shader dve_split_rc_compact_shader dve_split_rc_spatial_shader dve_split_rc_scatter_shader dve_split_rc_gather_shader)
                add_test(NAME dve_gpu_split_rc_hierarchy_tests
                    COMMAND dve_gpu_split_rc_hierarchy_tests "${_split_rc_compact_shader}" "${_split_rc_queries_shader}" "${_split_rc_spatial_shader}" "${_split_rc_scatter_shader}" "${_split_rc_gather_shader}")
                add_executable(dve_gpu_split_rc_scene_tests tests/test_gpu_split_rc_scene_fixture.cpp)
                target_link_libraries(dve_gpu_split_rc_scene_tests PRIVATE dve::rhi_vulkan)
                add_dependencies(dve_gpu_split_rc_scene_tests dve_split_rc_queries_shader dve_split_rc_compact_shader dve_split_rc_spatial_shader dve_split_rc_scatter_shader dve_split_rc_gather_shader dve_split_rc_voxel_shader dve_split_rc_interval_shader dve_split_rc_accum_shaders)
                add_test(NAME dve_gpu_split_rc_scene_tests
                    COMMAND dve_gpu_split_rc_scene_tests "${_split_rc_compact_shader}" "${_split_rc_queries_shader}" "${_split_rc_spatial_shader}" "${_split_rc_scatter_shader}" "${_split_rc_gather_shader}" "${_split_rc_voxel_shader}" "${_split_rc_shader}" "${_split_rc_accum_shader}" "${_split_rc_resolve_shader}")
                add_executable(dve_gpu_split_rc_floor_tests tests/test_gpu_split_rc_floor_fixture.cpp)
                target_link_libraries(dve_gpu_split_rc_floor_tests PRIVATE dve::rhi_vulkan)
                add_dependencies(dve_gpu_split_rc_floor_tests dve_split_rc_queries_shader dve_split_rc_compact_shader dve_split_rc_spatial_shader dve_split_rc_scatter_shader dve_split_rc_gather_shader dve_split_rc_voxel_shader dve_split_rc_interval_shader dve_split_rc_accum_shaders)
                add_test(NAME dve_gpu_split_rc_floor_tests
                    COMMAND dve_gpu_split_rc_floor_tests "${_split_rc_compact_shader}" "${_split_rc_queries_shader}" "${_split_rc_spatial_shader}" "${_split_rc_scatter_shader}" "${_split_rc_gather_shader}" "${_split_rc_voxel_shader}" "${_split_rc_shader}" "${_split_rc_accum_shader}" "${_split_rc_resolve_shader}")
                set(_split_rc_primary_shader "${CMAKE_CURRENT_BINARY_DIR}/split-rc/split_rc_primary_voxel_cs.spv")
                add_custom_command(OUTPUT "${_split_rc_primary_shader}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/split-rc"
                    COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2
                        -T cs_6_0 -E main -Fo "${_split_rc_primary_shader}"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_primary_voxel_cs.hlsl"
                    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/split_rc_primary_voxel_cs.hlsl"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/scene_voxel_trace.hlsli"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/live_bindings.hlsli"
                    VERBATIM)
                add_custom_target(dve_split_rc_primary_shader DEPENDS "${_split_rc_primary_shader}")
                add_executable(dve_gpu_split_rc_camera_tests tests/test_gpu_split_rc_camera_fixture.cpp)
                target_link_libraries(dve_gpu_split_rc_camera_tests PRIVATE dve::rhi_vulkan)
                add_dependencies(dve_gpu_split_rc_camera_tests dve_split_rc_primary_shader dve_split_rc_queries_shader dve_split_rc_compact_shader dve_split_rc_spatial_shader dve_split_rc_scatter_shader dve_split_rc_gather_shader dve_split_rc_voxel_shader dve_split_rc_interval_shader dve_split_rc_accum_shaders)
                add_test(NAME dve_gpu_split_rc_camera_tests
                    COMMAND dve_gpu_split_rc_camera_tests "${_split_rc_compact_shader}" "${_split_rc_queries_shader}" "${_split_rc_spatial_shader}" "${_split_rc_scatter_shader}" "${_split_rc_gather_shader}" "${_split_rc_voxel_shader}" "${_split_rc_shader}" "${_split_rc_accum_shader}" "${_split_rc_resolve_shader}" "${_split_rc_primary_shader}")
                add_executable(dve_gpu_split_rc_voxel_lighting_tests tests/test_gpu_split_rc_voxel_lighting.cpp)
                target_link_libraries(dve_gpu_split_rc_voxel_lighting_tests PRIVATE dve::rhi_vulkan)
                add_dependencies(dve_gpu_split_rc_voxel_lighting_tests dve_split_rc_voxel_shader)
                add_test(NAME dve_gpu_split_rc_voxel_lighting_tests
                    COMMAND dve_gpu_split_rc_voxel_lighting_tests "${_split_rc_voxel_shader}")
                set(_split_rc_screen_shader "${CMAKE_CURRENT_BINARY_DIR}/split-rc/player_split_rc_surface_cs.spv")
                add_custom_command(OUTPUT "${_split_rc_screen_shader}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/split-rc"
                    COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout
                        -T cs_6_0 -E main -Fo "${_split_rc_screen_shader}"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/player_split_rc_surface_cs.hlsl"
                    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/player_split_rc_surface_cs.hlsl"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/player_screen_geometry.hlsli"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/live_bindings.hlsli"
                    VERBATIM)
                add_custom_target(dve_split_rc_screen_shader DEPENDS "${_split_rc_screen_shader}")
                # Compile the exact upsample shader independently of the optional player target
                # so this GPU regression runs in the Vulkan-focused test configuration too.
                set(_split_rc_upsample_shader "${CMAKE_CURRENT_BINARY_DIR}/split-rc/player_split_rc_upsample_cs.spv")
                add_custom_command(OUTPUT "${_split_rc_upsample_shader}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/split-rc"
                    COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout
                        -T cs_6_0 -E main -DDVE_SPLIT_RC_DXC=1 -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
                        -Fo "${_split_rc_upsample_shader}"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/player_split_rc_upsample_cs.hlsl"
                    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/player_split_rc_upsample_cs.hlsl"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/player_screen_geometry.hlsli"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/live_bindings.hlsli"
                    VERBATIM)
                add_custom_target(dve_split_rc_upsample_shader DEPENDS "${_split_rc_upsample_shader}")
                add_executable(dve_gpu_split_rc_screen_tests tests/test_gpu_split_rc_screen_surface.cpp)
                target_link_libraries(dve_gpu_split_rc_screen_tests PRIVATE dve::rhi_vulkan)
                add_dependencies(dve_gpu_split_rc_screen_tests dve_split_rc_screen_shader dve_split_rc_upsample_shader)
                add_test(NAME dve_gpu_split_rc_screen_tests
                    COMMAND dve_gpu_split_rc_screen_tests "${_split_rc_screen_shader}" "${_split_rc_upsample_shader}")
                set(_surface_shader_dir "${CMAKE_CURRENT_BINARY_DIR}/surface-shaders")
                file(GLOB _surface_shader_headers CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/*.hlsli")
                list(APPEND _surface_shader_headers
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/effects/scene_bsdf.hlsli"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/effects/scene_rays.hlsli")
                set(_surface_shader_outputs)
                foreach(_shader IN ITEMS live_ibl_material_vs live_ibl_material_ps live_csm_caster_vs live_csm_caster_ps live_environment_skybox_vs live_environment_skybox_ps material_surface_detail_reference live_clear_glass_ps clear_glass_reference glass_transport_reference)
                    if(_shader MATCHES "_vs$")
                        set(_profile vs_6_0)
                    elseif(_shader MATCHES "_ps$")
                        set(_profile ps_6_0)
                    else()
                        set(_profile cs_6_0)
                    endif()
                    set(_spv "${_surface_shader_dir}/${_shader}.spv")
                    add_custom_command(OUTPUT "${_spv}"
                        COMMAND ${CMAKE_COMMAND} -E make_directory "${_surface_shader_dir}"
                        COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout
                            -T ${_profile} -E main -Fo "${_spv}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${_shader}.hlsl"
                        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${_shader}.hlsl" ${_surface_shader_headers}
                        VERBATIM)
                    list(APPEND _surface_shader_outputs "${_spv}")
                endforeach()
                foreach(_mode IN ITEMS COLOR NORMAL EMISSION CHANNELS)
                    string(TOLOWER "${_mode}" _mode_lower)
                    set(_spv "${_surface_shader_dir}/live_ibl_material_ps_${_mode_lower}.spv")
                    add_custom_command(OUTPUT "${_spv}"
                        COMMAND ${CMAKE_COMMAND} -E make_directory "${_surface_shader_dir}"
                        COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout
                            -T ps_6_0 -E main -D DVE_SURFACE_DEBUG_${_mode}=1 -Fo "${_spv}"
                            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/live_ibl_material_ps.hlsl"
                        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/live_ibl_material_ps.hlsl" ${_surface_shader_headers}
                        VERBATIM)
                    list(APPEND _surface_shader_outputs "${_spv}")
                endforeach()
                add_custom_target(dve_surface_test_shaders DEPENDS ${_surface_shader_outputs})
                add_dependencies(dve_gpu_material_surfaces_tests dve_surface_test_shaders)
                add_dependencies(dve_gpu_clear_glass_tests dve_surface_test_shaders)
                target_compile_definitions(dve_gpu_clear_glass_tests PRIVATE DVE_SURFACE_SHADER_DIR="${_surface_shader_dir}")
                target_compile_definitions(dve_gpu_material_surfaces_tests PRIVATE DVE_SURFACE_SHADER_DIR="${_surface_shader_dir}")
            endif()
            add_test(NAME dve_gpu_material_surfaces_tests COMMAND dve_gpu_material_surfaces_tests)
        endif()
        add_executable(dve_vulkan_environment_lighting_tests tests/test_vulkan_environment_lighting.cpp)
        target_link_libraries(dve_vulkan_environment_lighting_tests PRIVATE dve::rhi_vulkan dve::render_bridge)
        add_test(NAME dve_vulkan_environment_lighting_tests COMMAND dve_vulkan_environment_lighting_tests)
        add_executable(dve_vulkan_live_environment_renderer_tests tests/test_vulkan_live_environment_renderer.cpp)
        target_link_libraries(dve_vulkan_live_environment_renderer_tests PRIVATE dve::rhi_vulkan dve::render_bridge)
        add_test(NAME dve_vulkan_live_environment_renderer_tests COMMAND dve_vulkan_live_environment_renderer_tests)
        add_executable(dve_vulkan_dashr_tests tests/test_vulkan_dashr.cpp)
        target_link_libraries(dve_vulkan_dashr_tests PRIVATE dve::rhi_vulkan dve::render_bridge)
        add_test(NAME dve_vulkan_dashr_tests COMMAND dve_vulkan_dashr_tests)
        add_executable(dve_vulkan_shadow_material_table_tests tests/test_vulkan_shadow_material_table.cpp)
        target_link_libraries(dve_vulkan_shadow_material_table_tests PRIVATE dve::rhi_vulkan dve::render_bridge)
        add_test(NAME dve_vulkan_shadow_material_table_tests COMMAND dve_vulkan_shadow_material_table_tests)
        add_executable(dve_vulkan_main_material_table_tests tests/test_vulkan_main_material_table.cpp)
        target_link_libraries(dve_vulkan_main_material_table_tests PRIVATE dve::rhi_vulkan dve::render_bridge)
        add_test(NAME dve_vulkan_main_material_table_tests COMMAND dve_vulkan_main_material_table_tests)
        add_executable(dve_vulkan_texture_t1_format_tests tests/test_vulkan_texture_t1_formats.cpp)
        target_link_libraries(dve_vulkan_texture_t1_format_tests PRIVATE dve::core dve::rhi_vulkan)
        add_test(NAME dve_vulkan_texture_t1_format_tests COMMAND dve_vulkan_texture_t1_format_tests)
        add_executable(dve_vulkan_bc5_normal_decode_tests tests/test_vulkan_bc5_normal_decode.cpp)
        target_link_libraries(dve_vulkan_bc5_normal_decode_tests PRIVATE dve::rhi_vulkan dve::render_bridge)
        add_test(NAME dve_vulkan_bc5_normal_decode_tests COMMAND dve_vulkan_bc5_normal_decode_tests)
        # Optional GPU decode parity probe: needs a DXC with SPIR-V codegen (not present in CI images).
        find_program(DVE_DXC_EXECUTABLE NAMES dxc HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")
        if(DVE_DXC_EXECUTABLE)
            set(_bc5_probe_dir "${CMAKE_CURRENT_BINARY_DIR}/dxc-bc5-probe")
            file(MAKE_DIRECTORY "${_bc5_probe_dir}")
            file(WRITE "${_bc5_probe_dir}/probe.hlsl" "float4 main() : SV_Target { return 0; }\n")
            execute_process(COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -T ps_6_0 -E main
                    -Fo "${_bc5_probe_dir}/probe.spv" "${_bc5_probe_dir}/probe.hlsl"
                RESULT_VARIABLE _bc5_probe_result OUTPUT_QUIET ERROR_QUIET)
            if(_bc5_probe_result EQUAL 0 AND EXISTS "${_bc5_probe_dir}/probe.spv")
                set(_bc5_shader_dir "${CMAKE_CURRENT_BINARY_DIR}/bc5-shaders")
                file(GLOB _bc5_shader_headers CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/*.hlsli")
                add_custom_command(OUTPUT "${_bc5_shader_dir}/bc5_normal_decode_reference.spv"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${_bc5_shader_dir}"
                    COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout
                        -T cs_6_0 -E main -Fo "${_bc5_shader_dir}/bc5_normal_decode_reference.spv"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/bc5_normal_decode_reference.hlsl"
                    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/bc5_normal_decode_reference.hlsl" ${_bc5_shader_headers}
                    VERBATIM)
                add_custom_target(dve_bc5_test_shaders DEPENDS "${_bc5_shader_dir}/bc5_normal_decode_reference.spv")
                add_dependencies(dve_vulkan_bc5_normal_decode_tests dve_bc5_test_shaders)
                target_compile_definitions(dve_vulkan_bc5_normal_decode_tests PRIVATE DVE_BC5_SHADER_DIR="${_bc5_shader_dir}")
            endif()
        endif()
        if(EXISTS "/usr/lib/chromium/vk_swiftshader_icd.json")
            set_tests_properties(dve_vulkan_buffer_tests dve_vulkan_graphics_tests dve_vulkan_presentation_tests dve_v193_vulkan_sprite_tests dve_depth_only_rhi_tests dve_vulkan_compute_tests dve_vulkan_camera_outputs_tests dve_vulkan_environment_lighting_tests dve_vulkan_live_environment_renderer_tests dve_vulkan_dashr_tests dve_vulkan_shadow_material_table_tests dve_vulkan_main_material_table_tests dve_vulkan_texture_t1_format_tests dve_vulkan_bc5_normal_decode_tests PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=/usr/lib/chromium/vk_swiftshader_icd.json;DVE_REQUIRE_VULKAN=1")
        endif()
    endif()

    add_executable(dve_simulation_validation_tests tests/test_simulation_validation.cpp)
    target_link_libraries(dve_simulation_validation_tests PRIVATE dve::core)
    add_test(NAME dve_simulation_validation_tests COMMAND dve_simulation_validation_tests)

    if(TARGET dve_simulation_device_validation)
        add_executable(dve_simulation_kernel_conformance_tests tests/test_simulation_kernel_conformance.cpp)
        target_link_libraries(dve_simulation_kernel_conformance_tests PRIVATE dve::simulation_device_validation)
        target_compile_definitions(dve_simulation_kernel_conformance_tests PRIVATE
            DVE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_simulation_kernel_conformance_tests COMMAND dve_simulation_kernel_conformance_tests)
    endif()

    if(TARGET dve_device_test_runner)
        add_test(NAME dve_device_test_runner_null
            COMMAND dve_device_test_runner --backend null --suite all
                --output ${CMAKE_BINARY_DIR}/validation_evidence_null
                --source-root ${CMAKE_CURRENT_SOURCE_DIR})
        if(UNIX AND EXISTS "/usr/lib/chromium/vk_swiftshader_icd.json" AND TARGET dve_rhi_vulkan)
            add_test(NAME dve_device_test_runner_swiftshader_production
                COMMAND dve_device_test_runner --backend vulkan --suite device
                    --output ${CMAKE_BINARY_DIR}/validation_evidence_swiftshader_production
                    --source-root ${CMAKE_CURRENT_SOURCE_DIR}
                    --require-backend --require-kernel-readback
                    --require-production-readback --require-timestamps)
            set_tests_properties(dve_device_test_runner_swiftshader_production PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=/usr/lib/chromium/vk_swiftshader_icd.json")
        endif()
    endif()

    add_executable(dve_material_parameter_collection_tests tests/test_material_parameter_collection.cpp)
    target_link_libraries(dve_material_parameter_collection_tests PRIVATE dve::core)
    add_test(NAME dve_material_parameter_collection_tests COMMAND dve_material_parameter_collection_tests)

    add_executable(dve_surface_wear_tests tests/test_surface_wear.cpp)
    target_link_libraries(dve_surface_wear_tests PRIVATE dve::core)
    add_test(NAME dve_surface_wear_tests COMMAND dve_surface_wear_tests)
    add_executable(dve_caustic_lens_tests tests/test_caustic_lens.cpp)
    target_link_libraries(dve_caustic_lens_tests PRIVATE dve::core)
    add_test(NAME dve_caustic_lens_tests COMMAND dve_caustic_lens_tests)

    add_executable(dve_master_material_tests tests/test_master_material.cpp)
    target_link_libraries(dve_master_material_tests PRIVATE dve::core)
    add_test(NAME dve_master_material_tests COMMAND dve_master_material_tests)

    add_executable(dve_gpu_material_buffer_tests tests/test_gpu_material_buffer.cpp)
    target_link_libraries(dve_gpu_material_buffer_tests PRIVATE dve::core)
    target_compile_definitions(dve_gpu_material_buffer_tests PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME dve_gpu_material_buffer_tests COMMAND dve_gpu_material_buffer_tests)
    if(DVE_BUILD_EDITOR)
        add_executable(dve_material_optics_tests tests/test_material_optics.cpp)
        target_link_libraries(dve_material_optics_tests PRIVATE dve::editor)
        add_test(NAME dve_material_optics_tests COMMAND dve_material_optics_tests)
    endif()

    add_executable(dve_render_environment_tests tests/test_render_environment.cpp)
    target_link_libraries(dve_render_environment_tests PRIVATE dve::core)
    add_test(NAME dve_render_environment_tests COMMAND dve_render_environment_tests)

    add_executable(dve_scene_looks_tests tests/test_scene_looks.cpp)
    target_link_libraries(dve_scene_looks_tests PRIVATE dve::core)
    add_test(NAME dve_scene_looks_tests COMMAND dve_scene_looks_tests)

    if(DVE_BUILD_AUDIO_SYNTH)
        add_executable(dve_audio_synth_tests tests/test_audio_synth.cpp)
        target_link_libraries(dve_audio_synth_tests PRIVATE dve::audio_synth)
        target_compile_definitions(dve_audio_synth_tests PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_audio_synth_tests COMMAND dve_audio_synth_tests)
        add_executable(dve_patch_evaluator_tests tests/test_patch_evaluator.cpp)
        target_link_libraries(dve_patch_evaluator_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_patch_evaluator_tests COMMAND dve_patch_evaluator_tests)
        add_executable(dve_audio_synth_preset_tests tests/test_audio_synth_presets.cpp)
        target_link_libraries(dve_audio_synth_preset_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_preset_tests COMMAND dve_audio_synth_preset_tests)
        add_executable(dve_audio_synth_fx_tests tests/test_audio_synth_fx.cpp)
        target_link_libraries(dve_audio_synth_fx_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_fx_tests COMMAND dve_audio_synth_fx_tests)
        add_executable(dve_audio_synth_arp_tests tests/test_audio_synth_arp.cpp)
        target_link_libraries(dve_audio_synth_arp_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_arp_tests COMMAND dve_audio_synth_arp_tests)
        add_executable(dve_audio_synth_profiler_tests tests/test_audio_synth_profiler.cpp)
        target_link_libraries(dve_audio_synth_profiler_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_profiler_tests COMMAND dve_audio_synth_profiler_tests)
        add_executable(dve_audio_synth_patch_tests tests/test_audio_synth_patch.cpp)
        target_link_libraries(dve_audio_synth_patch_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_patch_tests COMMAND dve_audio_synth_patch_tests)
        add_executable(dve_audio_synth_smoothing_tests tests/test_audio_synth_smoothing.cpp)
        target_link_libraries(dve_audio_synth_smoothing_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_smoothing_tests COMMAND dve_audio_synth_smoothing_tests)
        add_executable(dve_audio_synth_modulation_tests tests/test_audio_synth_modulation.cpp)
        target_link_libraries(dve_audio_synth_modulation_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_modulation_tests COMMAND dve_audio_synth_modulation_tests)
        add_executable(dve_audio_synth_wavetable_tests tests/test_audio_synth_wavetable.cpp)
        target_link_libraries(dve_audio_synth_wavetable_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_wavetable_tests COMMAND dve_audio_synth_wavetable_tests)
        add_executable(dve_audio_synth_wavetable_builder_tests tests/test_audio_synth_wavetable_builder.cpp)
        target_link_libraries(dve_audio_synth_wavetable_builder_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_wavetable_builder_tests COMMAND dve_audio_synth_wavetable_builder_tests)
        add_executable(dve_audio_synth_physics_mod_tests tests/test_audio_synth_physics_mod.cpp)
        target_link_libraries(dve_audio_synth_physics_mod_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_physics_mod_tests COMMAND dve_audio_synth_physics_mod_tests)
        add_executable(dve_audio_synth_stereo_tests tests/test_audio_synth_stereo.cpp)
        target_link_libraries(dve_audio_synth_stereo_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_stereo_tests COMMAND dve_audio_synth_stereo_tests)
        add_executable(dve_audio_synth_morph_tests tests/test_audio_synth_morph.cpp)
        target_link_libraries(dve_audio_synth_morph_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_morph_tests COMMAND dve_audio_synth_morph_tests)
        add_executable(dve_audio_synth_genetics_tests tests/test_audio_synth_genetics.cpp)
        target_link_libraries(dve_audio_synth_genetics_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_genetics_tests COMMAND dve_audio_synth_genetics_tests)
        add_executable(dve_audio_synth_patch_search_tests tests/test_patch_search.cpp)
        target_link_libraries(dve_audio_synth_patch_search_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_patch_search_tests COMMAND dve_audio_synth_patch_search_tests)
        add_executable(dve_patch_search_integration_tests tests/test_patch_search_integration.cpp)
        target_link_libraries(dve_patch_search_integration_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_patch_search_integration_tests COMMAND dve_patch_search_integration_tests)

        # Keep the deterministic release acceptance checks in CTest. The
        # polyphony deadline check is excluded because shared CI runner timing
        # is not a reliable real-time performance measurement.
        add_executable(dve_synth_release_acceptance_tests tests/test_synth_release_acceptance.cpp)
        target_link_libraries(dve_synth_release_acceptance_tests PRIVATE dve::audio_synth)
        foreach(check analog_pitch wavetable_continuity physics_determinism stereo_mono_compat morph_no_nan mpe_note_isolation)
            add_test(NAME dve_synth_release_acceptance_${check}
                     COMMAND dve_synth_release_acceptance_tests ${check})
        endforeach()

        add_executable(dve_midi_input_session_tests tests/test_midi_input_session.cpp)
        target_link_libraries(dve_midi_input_session_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_midi_input_session_tests COMMAND dve_midi_input_session_tests)
        add_executable(dve_midi_output_session_tests tests/test_midi_output_session.cpp)
        target_link_libraries(dve_midi_output_session_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_midi_output_session_tests COMMAND dve_midi_output_session_tests)
        add_executable(dve_audio_synth_phase3_serialization_tests tests/test_audio_synth_phase3_serialization.cpp)
        target_link_libraries(dve_audio_synth_phase3_serialization_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_phase3_serialization_tests COMMAND dve_audio_synth_phase3_serialization_tests)
        add_executable(dve_audio_synth_phase3_integration_tests tests/test_audio_synth_phase3_integration.cpp)
        target_link_libraries(dve_audio_synth_phase3_integration_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_phase3_integration_tests COMMAND dve_audio_synth_phase3_integration_tests)
        add_executable(dve_audio_synth_attractor_tests tests/test_audio_synth_attractor.cpp)
        target_link_libraries(dve_audio_synth_attractor_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_attractor_tests COMMAND dve_audio_synth_attractor_tests)
        add_executable(dve_audio_synth_sampler_tests tests/test_audio_synth_sampler.cpp)
        target_link_libraries(dve_audio_synth_sampler_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_sampler_tests COMMAND dve_audio_synth_sampler_tests)
        add_executable(dve_audio_synth_granular_tests tests/test_audio_synth_granular.cpp)
        target_link_libraries(dve_audio_synth_granular_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_granular_tests COMMAND dve_audio_synth_granular_tests)
        add_executable(dve_audio_synth_granular_serialization_tests tests/test_audio_synth_granular_serialization.cpp)
        target_link_libraries(dve_audio_synth_granular_serialization_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_granular_serialization_tests COMMAND dve_audio_synth_granular_serialization_tests)
        add_executable(dve_audio_synth_granular_stereo_tests tests/test_audio_synth_granular_stereo.cpp)
        target_link_libraries(dve_audio_synth_granular_stereo_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_granular_stereo_tests COMMAND dve_audio_synth_granular_stereo_tests)
        add_executable(dve_audio_synth_granular_macros_tests tests/test_audio_synth_granular_macros.cpp)
        target_link_libraries(dve_audio_synth_granular_macros_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_granular_macros_tests COMMAND dve_audio_synth_granular_macros_tests)
        add_executable(dve_audio_synth_spectral_analyzer_tests tests/test_audio_synth_spectral_analyzer.cpp)
        target_link_libraries(dve_audio_synth_spectral_analyzer_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_spectral_analyzer_tests COMMAND dve_audio_synth_spectral_analyzer_tests)
        add_executable(dve_audio_synth_spectral_tests tests/test_audio_synth_spectral.cpp)
        target_link_libraries(dve_audio_synth_spectral_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_spectral_tests COMMAND dve_audio_synth_spectral_tests)
        add_executable(dve_audio_synth_spectral_serialization_tests tests/test_audio_synth_spectral_serialization.cpp)
        target_link_libraries(dve_audio_synth_spectral_serialization_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_spectral_serialization_tests COMMAND dve_audio_synth_spectral_serialization_tests)
        add_executable(dve_audio_synth_spectral_budget_tests tests/test_audio_synth_spectral_budget.cpp)
        target_link_libraries(dve_audio_synth_spectral_budget_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_spectral_budget_tests COMMAND dve_audio_synth_spectral_budget_tests)
        add_executable(dve_audio_synth_spectral_integration_tests tests/test_audio_synth_spectral_integration.cpp)
        target_link_libraries(dve_audio_synth_spectral_integration_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_spectral_integration_tests COMMAND dve_audio_synth_spectral_integration_tests)
        add_executable(dve_audio_synth_features_tests tests/test_audio_synth_features.cpp)
        target_link_libraries(dve_audio_synth_features_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_features_tests COMMAND dve_audio_synth_features_tests)
        add_executable(dve_audio_critique_fixes_tests tests/test_audio_critique_fixes.cpp)
        target_link_libraries(dve_audio_critique_fixes_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_critique_fixes_tests COMMAND dve_audio_critique_fixes_tests)
        add_executable(dve_audio_realtime_handoff_tests tests/test_audio_realtime_handoff.cpp)
        target_link_libraries(dve_audio_realtime_handoff_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_realtime_handoff_tests COMMAND dve_audio_realtime_handoff_tests)
        add_executable(dve_audio_patch_search_browser_tests tests/test_patch_search_browser.cpp)
        target_link_libraries(dve_audio_patch_search_browser_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_patch_search_browser_tests COMMAND dve_audio_patch_search_browser_tests)
        add_executable(dve_audio_synth_resonator_tests tests/test_audio_synth_resonator.cpp)
        target_link_libraries(dve_audio_synth_resonator_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_resonator_tests COMMAND dve_audio_synth_resonator_tests)
        add_executable(dve_audio_synth_filter_tests tests/test_audio_synth_filters.cpp)
        target_link_libraries(dve_audio_synth_filter_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_filter_tests COMMAND dve_audio_synth_filter_tests)
        add_executable(dve_audio_synth_fx_phase2_tests tests/test_audio_synth_fx_phase2.cpp)
        target_link_libraries(dve_audio_synth_fx_phase2_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_fx_phase2_tests COMMAND dve_audio_synth_fx_phase2_tests)
        add_executable(dve_audio_synth_phase2_serialization_tests tests/test_audio_synth_phase2_serialization.cpp)
        target_link_libraries(dve_audio_synth_phase2_serialization_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_phase2_serialization_tests COMMAND dve_audio_synth_phase2_serialization_tests)
        add_executable(dve_audio_synth_sequencer_tests tests/test_audio_synth_sequencer.cpp)
        target_link_libraries(dve_audio_synth_sequencer_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_synth_sequencer_tests COMMAND dve_audio_synth_sequencer_tests)
        add_executable(dve_physical_model_tests tests/test_physical_model.cpp)
        target_link_libraries(dve_physical_model_tests PRIVATE dve::audio_synth)
        target_compile_definitions(dve_physical_model_tests PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_physical_model_tests COMMAND dve_physical_model_tests)
        add_executable(dve_audio_sample_map_tests tests/test_audio_sample_map.cpp)
        target_link_libraries(dve_audio_sample_map_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_sample_map_tests COMMAND dve_audio_sample_map_tests)
        add_executable(dve_sample_map_recipe_tests tests/test_sample_map_recipe.cpp)
        target_link_libraries(dve_sample_map_recipe_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_sample_map_recipe_tests COMMAND dve_sample_map_recipe_tests)
        add_executable(dve_audio_runtime_tests tests/test_audio_runtime.cpp)
        target_link_libraries(dve_audio_runtime_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_runtime_tests COMMAND dve_audio_runtime_tests)
        add_executable(dve_audio_mixer_start_tests tests/test_audio_mixer_scheduled_starts.cpp)
        target_link_libraries(dve_audio_mixer_start_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_mixer_start_tests COMMAND dve_audio_mixer_start_tests)
        add_executable(dve_procedural_sound_tests tests/test_procedural_sound.cpp)
        target_link_libraries(dve_procedural_sound_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_procedural_sound_tests COMMAND dve_procedural_sound_tests)
        add_executable(dve_firing_order_tests tests/test_firing_order.cpp)
        target_link_libraries(dve_firing_order_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_firing_order_tests COMMAND dve_firing_order_tests)
        add_executable(dve_thunder_tests tests/test_thunder.cpp)
        target_link_libraries(dve_thunder_tests PRIVATE dve::audio_synth dve_core)
        add_test(NAME dve_thunder_tests COMMAND dve_thunder_tests)
        add_executable(dve_audio_production_tests tests/test_audio_production.cpp)
        target_link_libraries(dve_audio_production_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_production_tests COMMAND dve_audio_production_tests)
        add_executable(dve_audio_edit_tests tests/test_audio_edit.cpp)
        target_link_libraries(dve_audio_edit_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_edit_tests COMMAND dve_audio_edit_tests)
        # WAV/FLAC/Ogg Vorbis/Ogg Opus decoding and "MP3 is not needed at run time" (DVE_FETCH_SNDFILE).
        add_executable(dve_audio_sndfile_format_tests tests/test_audio_sndfile_formats.cpp)
        target_link_libraries(dve_audio_sndfile_format_tests PRIVATE dve::audio_synth)
        target_compile_definitions(dve_audio_sndfile_format_tests PRIVATE
            DVE_TEST_SNDFILE_PROVIDER="${DVE_SNDFILE_PROVIDER}"
            $<$<BOOL:${DVE_SNDFILE_LINK}>:DVE_HAVE_SNDFILE=1>)
        add_test(NAME dve_audio_sndfile_format_tests
            COMMAND dve_audio_sndfile_format_tests ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/audio_formats)
        add_executable(dve_audio_workstation_tests tests/test_audio_workstation.cpp)
        target_link_libraries(dve_audio_workstation_tests PRIVATE dve::audio_synth)
        if(DVE_BUILD_EDITOR)
            target_link_libraries(dve_audio_workstation_tests PRIVATE dve::editor)
            target_compile_definitions(dve_audio_workstation_tests PRIVATE DVE_HAVE_EDITOR_TIMELINE=1)
        endif()
        add_test(NAME dve_audio_workstation_tests COMMAND dve_audio_workstation_tests)
        add_executable(dve_audio_wall_collapse_tests tests/test_audio_wall_collapse.cpp)
        target_link_libraries(dve_audio_wall_collapse_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_wall_collapse_tests COMMAND dve_audio_wall_collapse_tests)
        add_executable(dve_audio_reflection_tests tests/test_audio_reflections.cpp)
        target_link_libraries(dve_audio_reflection_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_reflection_tests COMMAND dve_audio_reflection_tests)
        add_executable(dve_audio_ambisonics_tests tests/test_audio_ambisonics.cpp)
        target_link_libraries(dve_audio_ambisonics_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_audio_ambisonics_tests COMMAND dve_audio_ambisonics_tests)
        add_executable(dve_physics_contact_sink_tests tests/test_physics_contact_sink.cpp)
        target_link_libraries(dve_physics_contact_sink_tests PRIVATE dve::audio_synth)
        add_test(NAME dve_physics_contact_sink_tests COMMAND dve_physics_contact_sink_tests)

        # Compile the production phonon.h adapter against a deterministic ABI-compatible shim.
        # This catches signature/lifetime/block-size regressions even when the external SDK
        # binaries are unavailable on the CI host.
        add_executable(dve_steam_audio_native_contract_tests
            tests/test_steam_audio_native.cpp
            tests/fake_steam_audio/fake_phonon.cpp
            src/audio/steam_audio_native.cpp)
        target_include_directories(dve_steam_audio_native_contract_tests PRIVATE
            include tests/fake_steam_audio)
        target_compile_features(dve_steam_audio_native_contract_tests PRIVATE cxx_std_23)
        target_link_libraries(dve_steam_audio_native_contract_tests PRIVATE dve::audio_synth)
        if(MSVC)
            target_compile_options(dve_steam_audio_native_contract_tests PRIVATE /W4 /permissive-)
        else()
            target_compile_options(dve_steam_audio_native_contract_tests PRIVATE
                -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
        endif()
        add_test(NAME dve_steam_audio_native_contract_tests COMMAND dve_steam_audio_native_contract_tests)
        if(DVE_BUILD_BENCHMARK)
            add_executable(dve_steam_audio_source_pool_contract_bench
                apps/steam_audio_source_pool_contract_bench.cpp
                tests/fake_steam_audio/fake_phonon.cpp
                src/audio/steam_audio_native.cpp)
            target_include_directories(dve_steam_audio_source_pool_contract_bench PRIVATE
                include tests/fake_steam_audio)
            target_compile_features(dve_steam_audio_source_pool_contract_bench PRIVATE cxx_std_23)
            target_link_libraries(dve_steam_audio_source_pool_contract_bench PRIVATE dve::audio_synth)
            if(NOT MSVC)
                target_compile_options(dve_steam_audio_source_pool_contract_bench PRIVATE
                    -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
            endif()
        endif()
    endif()

    add_executable(dve_tests tests/test_main.cpp)
    target_link_libraries(dve_tests PRIVATE dve::core)
    add_test(NAME dve_tests COMMAND dve_tests)
    add_executable(dve_physics_critique_fixes_tests tests/test_physics_critique_fixes.cpp)
    target_link_libraries(dve_physics_critique_fixes_tests PRIVATE dve::core)
    add_test(NAME dve_physics_critique_fixes_tests COMMAND dve_physics_critique_fixes_tests)
    add_executable(dve_damage_clip_tests tests/test_damage_clip.cpp)
    target_link_libraries(dve_damage_clip_tests PRIVATE dve::core)
    add_test(NAME dve_damage_clip_tests COMMAND dve_damage_clip_tests)

    add_executable(dve_v234_physics_neutral_hooks_tests
        tests/test_physics_neutral_hooks_v234.cpp)
    target_link_libraries(dve_v234_physics_neutral_hooks_tests PRIVATE dve::core)
    add_test(NAME dve_v234_physics_neutral_hooks_tests
        COMMAND dve_v234_physics_neutral_hooks_tests)

    add_executable(dve_navigation_mesh_tests tests/test_navigation_mesh.cpp)
    target_link_libraries(dve_navigation_mesh_tests PRIVATE dve::core)
    add_test(NAME dve_navigation_mesh_tests COMMAND dve_navigation_mesh_tests)

    add_executable(dve_geometry_graph_tests tests/test_geometry_graph.cpp)
    target_link_libraries(dve_geometry_graph_tests PRIVATE dve::core)
    add_test(NAME dve_geometry_graph_tests COMMAND dve_geometry_graph_tests)

    add_executable(dve_v232_marionette_runtime_tests tests/test_marionette_runtime_v232.cpp)
    target_link_libraries(dve_v232_marionette_runtime_tests PRIVATE dve::core)
    add_test(NAME dve_v232_marionette_runtime_tests COMMAND dve_v232_marionette_runtime_tests)

    if(TARGET dve_asset_pipeline)
        add_executable(dve_heightmap_terrain_tests tests/test_heightmap_terrain.cpp)
        target_link_libraries(dve_heightmap_terrain_tests PRIVATE dve::asset_pipeline)
        add_test(NAME dve_heightmap_terrain_tests COMMAND dve_heightmap_terrain_tests)
    endif()

    add_executable(dve_gabor_volume_tests tests/test_gabor_volume.cpp)
    target_link_libraries(dve_gabor_volume_tests PRIVATE dve::core)
    add_test(NAME dve_gabor_volume_tests COMMAND dve_gabor_volume_tests)

    if(DVE_ENABLE_FLUODDITY)
        add_executable(dve_fluoddity_tests tests/test_fluoddity.cpp)
        target_link_libraries(dve_fluoddity_tests PRIVATE dve::core)
        target_compile_definitions(dve_fluoddity_tests PRIVATE DVE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_fluoddity_tests COMMAND dve_fluoddity_tests)

        add_executable(dve_runtime_fluoddity_tests tests/test_runtime_fluoddity.cpp)
        target_link_libraries(dve_runtime_fluoddity_tests PRIVATE dve::core)
        target_compile_definitions(dve_runtime_fluoddity_tests PRIVATE DVE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_runtime_fluoddity_tests COMMAND dve_runtime_fluoddity_tests)

        add_executable(dve_fluoddity_solver_tests tests/test_fluoddity_solver.cpp)
        target_link_libraries(dve_fluoddity_solver_tests PRIVATE dve::core)
        target_compile_definitions(dve_fluoddity_solver_tests PRIVATE DVE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_fluoddity_solver_tests COMMAND dve_fluoddity_solver_tests)
    endif()

    if(DVE_ENABLE_SOFT_BODIES)
        add_executable(dve_soft_body_tests tests/test_soft_body.cpp)
        target_link_libraries(dve_soft_body_tests PRIVATE dve::core)
        add_test(NAME dve_soft_body_tests COMMAND dve_soft_body_tests)
    endif()
    if(DVE_ENABLE_CPU_HAIR)
        add_executable(dve_cpu_hair_tests tests/test_cpu_hair.cpp)
        target_link_libraries(dve_cpu_hair_tests PRIVATE dve::core)
        add_test(NAME dve_cpu_hair_tests COMMAND dve_cpu_hair_tests)
        if(DVE_BUILD_RHI)
            add_executable(dve_cpu_hair_render_tests tests/test_cpu_hair_render.cpp)
            target_link_libraries(dve_cpu_hair_render_tests PRIVATE dve::render_bridge)
            add_test(NAME dve_cpu_hair_render_tests COMMAND dve_cpu_hair_render_tests)
        endif()
    endif()
    if(DVE_BUILD_EDITOR AND DVE_ENABLE_SOFT_BODIES AND DVE_ENABLE_BSPLINE_CLOTH)
        add_executable(dve_v189_deformable_runtime_tests tests/test_deformable_runtime_v189.cpp)
        target_link_libraries(dve_v189_deformable_runtime_tests PRIVATE dve::editor)
        add_test(NAME dve_v189_deformable_runtime_tests COMMAND dve_v189_deformable_runtime_tests)
    endif()

    if(DVE_ENABLE_VFX_PARTICLES)
        add_executable(dve_vfx_particle_graph_tests tests/test_vfx_particle_graph.cpp)
        target_link_libraries(dve_vfx_particle_graph_tests PRIVATE dve::core)
        add_test(NAME dve_vfx_particle_graph_tests COMMAND dve_vfx_particle_graph_tests)
    endif()

    if(DVE_ENABLE_PBF_LIQUID)
        add_executable(dve_pbf_liquid_tests tests/test_liquid_pbf.cpp)
        target_link_libraries(dve_pbf_liquid_tests PRIVATE dve::core)
        add_test(NAME dve_pbf_liquid_tests COMMAND dve_pbf_liquid_tests)
    endif()

    add_executable(dve_simulation_quality_tests tests/test_simulation_quality.cpp)
    target_link_libraries(dve_simulation_quality_tests PRIVATE dve::core)
    add_test(NAME dve_simulation_quality_tests COMMAND dve_simulation_quality_tests)

    if(DVE_ENABLE_SIMULATION_ENERGY_COMPILER)
        add_executable(dve_simulation_energy_tests tests/test_simulation_energy.cpp)
        target_link_libraries(dve_simulation_energy_tests PRIVATE dve::core)
        add_test(NAME dve_simulation_energy_tests COMMAND dve_simulation_energy_tests)
    endif()

    if(DVE_ENABLE_BSPLINE_CLOTH)
        add_executable(dve_bspline_cloth_tests tests/test_bspline_cloth.cpp)
        target_link_libraries(dve_bspline_cloth_tests PRIVATE dve::core)
        add_test(NAME dve_bspline_cloth_tests COMMAND dve_bspline_cloth_tests)
    endif()
    if(DVE_ENABLE_GRID_FLUIDS)
        add_executable(dve_grid_fluid_tests tests/test_grid_fluid.cpp)
        target_link_libraries(dve_grid_fluid_tests PRIVATE dve::core)
        add_test(NAME dve_grid_fluid_tests COMMAND dve_grid_fluid_tests)
    endif()
    if(DVE_ENABLE_FLIP_LIQUIDS)
        add_executable(dve_flip_liquid_tests tests/test_flip_liquid.cpp)
        target_link_libraries(dve_flip_liquid_tests PRIVATE dve::core)
        add_test(NAME dve_flip_liquid_tests COMMAND dve_flip_liquid_tests)
    endif()

    if(DVE_BUILD_AUDIO_SYNTH AND DVE_BUILD_PLAYER)
        add_executable(dve_clockwork_tests tests/test_clockwork.cpp)
        target_link_libraries(dve_clockwork_tests PRIVATE dve::core dve::player_runtime dve::audio_synth)
        add_test(NAME dve_clockwork_tests COMMAND dve_clockwork_tests)
    endif()
    add_executable(dve_game_world_tests tests/test_game_world.cpp)
    add_executable(dve_ground_fields_tests tests/test_ground_fields.cpp)
    target_link_libraries(dve_ground_fields_tests PRIVATE dve::core)
    add_test(NAME dve_ground_fields_tests COMMAND dve_ground_fields_tests)
    target_link_libraries(dve_game_world_tests PRIVATE dve::core)
    add_test(NAME dve_game_world_tests COMMAND dve_game_world_tests)

    add_executable(dve_bug_hunt_probes tests/test_bug_hunt_probes.cpp)
    target_link_libraries(dve_bug_hunt_probes PRIVATE dve::core)
    add_test(NAME dve_bug_hunt_probes COMMAND dve_bug_hunt_probes)

    add_executable(dve_game_save_tests tests/test_game_save.cpp)
    target_link_libraries(dve_game_save_tests PRIVATE dve::core)
    add_test(NAME dve_game_save_tests COMMAND dve_game_save_tests)

    add_executable(dve_animation_tests tests/test_animation.cpp)
    target_link_libraries(dve_animation_tests PRIVATE dve::core)
    add_test(NAME dve_animation_tests COMMAND dve_animation_tests)

    add_executable(dve_v181_animation_ui_tests tests/test_animation_game_ui_v181.cpp)
    target_link_libraries(dve_v181_animation_ui_tests PRIVATE dve::core)
    add_test(NAME dve_v181_animation_ui_tests COMMAND dve_v181_animation_ui_tests)

    add_executable(dve_v182_control_rig_tests tests/test_control_rig_v182.cpp)
    target_link_libraries(dve_v182_control_rig_tests PRIVATE dve::core)
    add_test(NAME dve_v182_control_rig_tests COMMAND dve_v182_control_rig_tests)

    add_executable(dve_v183_control_rig_authoring_tests tests/test_control_rig_authoring_v183.cpp)
    target_link_libraries(dve_v183_control_rig_authoring_tests PRIVATE dve::core)
    add_test(NAME dve_v183_control_rig_authoring_tests COMMAND dve_v183_control_rig_authoring_tests)

    if(DVE_BUILD_EDITOR)
        add_executable(dve_v184_control_rig_editor_tests tests/test_control_rig_editor_v184.cpp)
        target_link_libraries(dve_v184_control_rig_editor_tests PRIVATE dve::editor)
        target_compile_definitions(dve_v184_control_rig_editor_tests PRIVATE DVE_V184_NATIVE_INTEGRATION_TEST=1)
        add_test(NAME dve_v184_control_rig_editor_tests COMMAND dve_v184_control_rig_editor_tests)

        add_executable(dve_v185_control_rig_asset_workflow_tests tests/test_control_rig_asset_workflow_v185.cpp)
        target_link_libraries(dve_v185_control_rig_asset_workflow_tests PRIVATE dve::editor)
        target_compile_definitions(dve_v185_control_rig_asset_workflow_tests PRIVATE DVE_V185_NATIVE_INTEGRATION_TEST=1)
        add_test(NAME dve_v185_control_rig_asset_workflow_tests COMMAND dve_v185_control_rig_asset_workflow_tests)

        add_executable(dve_v186_control_rig_inspector_tests tests/test_control_rig_inspector_v186.cpp)
        target_link_libraries(dve_v186_control_rig_inspector_tests PRIVATE dve::editor)
        add_test(NAME dve_v186_control_rig_inspector_tests COMMAND dve_v186_control_rig_inspector_tests)
    endif()

    add_executable(dve_v187_ragdoll_runtime_tests tests/test_ragdoll_runtime_v187.cpp)
    target_link_libraries(dve_v187_ragdoll_runtime_tests PRIVATE dve::core)
    target_compile_definitions(dve_v187_ragdoll_runtime_tests PRIVATE DVE_V187_GAMEWORLD_INTEGRATION_TEST=1)
    add_test(NAME dve_v187_ragdoll_runtime_tests COMMAND dve_v187_ragdoll_runtime_tests)

    add_executable(dve_v191_sprite2d_tests tests/test_sprite2d_v191.cpp)
    target_link_libraries(dve_v191_sprite2d_tests PRIVATE dve::core)
    add_test(NAME dve_v191_sprite2d_tests COMMAND dve_v191_sprite2d_tests)

    if(DVE_BUILD_EDITOR)
        add_executable(dve_v188_game_ui_tests tests/test_game_ui_v188.cpp)
        target_link_libraries(dve_v188_game_ui_tests PRIVATE dve::editor)
        add_test(NAME dve_v188_game_ui_tests COMMAND dve_v188_game_ui_tests)
    endif()

    add_executable(dve_gameplay_runtime_tests tests/test_gameplay_runtime.cpp)
    target_link_libraries(dve_gameplay_runtime_tests PRIVATE dve::core)
    add_test(NAME dve_gameplay_runtime_tests COMMAND dve_gameplay_runtime_tests)

    add_executable(dve_replication_contract_tests tests/test_replication_contract.cpp)
    target_link_libraries(dve_replication_contract_tests PRIVATE dve::core)
    add_test(NAME dve_replication_contract_tests COMMAND dve_replication_contract_tests)

    add_executable(dve_network_simulation_tests tests/test_network_simulation.cpp)
    target_link_libraries(dve_network_simulation_tests PRIVATE dve::core)
    add_test(NAME dve_network_simulation_tests COMMAND dve_network_simulation_tests)

    add_executable(dve_network_runtime_tests tests/test_network_runtime.cpp)
    target_link_libraries(dve_network_runtime_tests PRIVATE dve::core)
    add_test(NAME dve_network_runtime_tests COMMAND dve_network_runtime_tests)

    add_executable(dve_network_transport_tests tests/test_network_transport.cpp)
    target_link_libraries(dve_network_transport_tests PRIVATE dve::core)
    add_test(NAME dve_network_transport_tests COMMAND dve_network_transport_tests)

    add_executable(dve_udp_multiprocess_tests tests/test_udp_multiprocess.cpp)
    target_link_libraries(dve_udp_multiprocess_tests PRIVATE dve::core)
    add_test(NAME dve_udp_multiprocess_tests COMMAND dve_udp_multiprocess_tests)

    add_executable(dve_ai_assistant_tests tests/test_ai_assistant.cpp)
    target_link_libraries(dve_ai_assistant_tests PRIVATE dve::core)
    target_compile_definitions(dve_ai_assistant_tests PRIVATE DVE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME dve_ai_assistant_tests COMMAND dve_ai_assistant_tests)

    add_executable(dve_live_editor_mcp_core_tests tests/test_live_editor_mcp_core.cpp)
    target_link_libraries(dve_live_editor_mcp_core_tests PRIVATE dve::core)
    add_test(NAME dve_live_editor_mcp_core_tests COMMAND dve_live_editor_mcp_core_tests)
    # 77: skipped where the live editor's private IPC is not implemented (Windows).
    set_tests_properties(dve_live_editor_mcp_core_tests PROPERTIES SKIP_RETURN_CODE 77)

    if(DVE_BUILD_EDITOR)
        add_executable(dve_live_editor_mcp_tests tests/test_live_editor_mcp.cpp)
        target_link_libraries(dve_live_editor_mcp_tests PRIVATE dve::editor)
        add_test(NAME dve_live_editor_mcp_tests COMMAND dve_live_editor_mcp_tests)
        set_tests_properties(dve_live_editor_mcp_tests PROPERTIES SKIP_RETURN_CODE 77)
    endif()

    if(UNIX AND NOT APPLE)
        find_package(X11 QUIET)
        if(X11_FOUND)
            add_executable(dve_x11_header_compat_tests tests/test_x11_header_compat.cpp)
            target_include_directories(dve_x11_header_compat_tests PRIVATE ${X11_INCLUDE_DIR})
            target_link_libraries(dve_x11_header_compat_tests PRIVATE dve::core)
            add_test(NAME dve_x11_header_compat_tests COMMAND dve_x11_header_compat_tests)
        endif()
    endif()

    if(TARGET dve_asset_pipeline)
        add_executable(dve_asset_cooker_tests tests/test_asset_cooker.cpp)
        target_link_libraries(dve_asset_cooker_tests PRIVATE dve::asset_pipeline)
        target_compile_definitions(dve_asset_cooker_tests PRIVATE DVE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_asset_cooker_tests COMMAND dve_asset_cooker_tests)

        add_executable(dve_rigged_model_tests tests/test_rigged_model.cpp)
        target_link_libraries(dve_rigged_model_tests PRIVATE dve::asset_pipeline)
        add_test(NAME dve_rigged_model_tests COMMAND dve_rigged_model_tests)

        add_executable(dve_mesh_remesh_tests tests/test_mesh_remesh.cpp)
        target_link_libraries(dve_mesh_remesh_tests PRIVATE dve::asset_pipeline)
        add_test(NAME dve_mesh_remesh_tests COMMAND dve_mesh_remesh_tests)
    endif()

    add_executable(dve_text3d_tests tests/test_text3d.cpp)
    target_link_libraries(dve_text3d_tests PRIVATE dve::core)
    add_test(NAME dve_text3d_tests COMMAND dve_text3d_tests)

    if(TARGET dve_render_bridge)
        add_executable(dve_text3d_render_tests tests/test_text3d_render.cpp)
        target_link_libraries(dve_text3d_render_tests PRIVATE dve::render_bridge)
        add_test(NAME dve_text3d_render_tests COMMAND dve_text3d_render_tests)

        add_executable(dve_runtime_text3d_tests tests/test_runtime_text3d.cpp)
        target_link_libraries(dve_runtime_text3d_tests PRIVATE dve::render_bridge)
        add_test(NAME dve_runtime_text3d_tests COMMAND dve_runtime_text3d_tests)

        add_executable(dve_runtime_gabor_volume_tests tests/test_runtime_gabor_volume.cpp)
        target_link_libraries(dve_runtime_gabor_volume_tests PRIVATE dve::render_bridge)
        add_test(NAME dve_runtime_gabor_volume_tests COMMAND dve_runtime_gabor_volume_tests)

        if(DVE_ENABLE_FLUODDITY AND DVE_ENABLE_VFX_PARTICLES AND DVE_ENABLE_PBF_LIQUID AND DVE_ENABLE_FLIP_LIQUIDS)
            add_executable(dve_simulation_gpu_contract_tests tests/test_simulation_gpu_contracts.cpp)
            target_link_libraries(dve_simulation_gpu_contract_tests PRIVATE dve::render_bridge)
            add_test(NAME dve_simulation_gpu_contract_tests COMMAND dve_simulation_gpu_contract_tests)
        endif()
    endif()

    add_executable(dve_runtime_scene_tests tests/test_runtime_scene.cpp)
    target_link_libraries(dve_runtime_scene_tests PRIVATE dve::core)
    target_compile_definitions(dve_runtime_scene_tests PRIVATE DVE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME dve_runtime_scene_tests COMMAND dve_runtime_scene_tests)

    # Phase 1 of the packaging/player plan: ContentSource (loose folder or .dvepak),
    # in-memory loaders, runtime scene loading into GameWorld, and the game.dvegame manifest.
    add_executable(dve_content_source_tests tests/test_content_source.cpp)
    target_link_libraries(dve_content_source_tests PRIVATE dve::core)
    target_compile_definitions(dve_content_source_tests PRIVATE DVE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME dve_content_source_tests COMMAND dve_content_source_tests)
    add_executable(dve_game_manifest_tests tests/test_game_manifest.cpp)
    target_link_libraries(dve_game_manifest_tests PRIVATE dve::core)
    add_test(NAME dve_game_manifest_tests COMMAND dve_game_manifest_tests)
    if(TARGET dve_editor)
        add_executable(dve_editor_scene_export_tests tests/test_editor_scene_export.cpp)
        target_link_libraries(dve_editor_scene_export_tests PRIVATE dve::editor)
        target_compile_definitions(dve_editor_scene_export_tests PRIVATE DVE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_editor_scene_export_tests COMMAND dve_editor_scene_export_tests)
    endif()
    add_executable(dve_game_scene_loader_tests tests/test_game_scene_loader.cpp)
    target_link_libraries(dve_game_scene_loader_tests PRIVATE dve::core)
    target_compile_definitions(dve_game_scene_loader_tests PRIVATE DVE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME dve_game_scene_loader_tests COMMAND dve_game_scene_loader_tests)
    add_executable(dve_snowflake_tests tests/test_snowflake.cpp)
    target_link_libraries(dve_snowflake_tests PRIVATE dve::core)
    if(TARGET dve_cryo_gpu)
        target_link_libraries(dve_snowflake_tests PRIVATE dve::cryo_gpu)
    endif()
    add_test(NAME dve_snowflake_tests COMMAND dve_snowflake_tests)
    add_executable(dve_solid_graph_asset_tests tests/test_solid_graph_asset.cpp)
    target_link_libraries(dve_solid_graph_asset_tests PRIVATE dve::core)
    target_compile_definitions(dve_solid_graph_asset_tests PRIVATE DVE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME dve_solid_graph_asset_tests COMMAND dve_solid_graph_asset_tests)
    # Phase 2: dve_player runtime + CLI tests on the sample game (tests/data/player_sample).
    if(TARGET dve_player_runtime)
        add_executable(dve_player_sample_generator tests/player/make_player_sample.cpp)
        target_link_libraries(dve_player_sample_generator PRIVATE dve::core)
        add_executable(dve_gi_showcase_generator tests/player/make_gi_showcase.cpp)
        target_link_libraries(dve_gi_showcase_generator PRIVATE dve::core)
        add_test(NAME dve_player_sample_assets_up_to_date
            COMMAND ${CMAKE_COMMAND}
                -DGENERATOR=$<TARGET_FILE:dve_player_sample_generator>
                -DSAMPLE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/tests/data/player_sample
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/player_sample_regenerated
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/dve_player_sample_assets.cmake)

        add_executable(dve_split_rc_probe_layout_tests tests/test_split_rc_probe_layout.cpp)
        target_link_libraries(dve_split_rc_probe_layout_tests PRIVATE dve::core)
        add_test(NAME dve_split_rc_probe_layout_tests COMMAND dve_split_rc_probe_layout_tests)
        add_executable(dve_indirect_lighting_ownership_tests tests/test_indirect_lighting_ownership.cpp)
        target_link_libraries(dve_indirect_lighting_ownership_tests PRIVATE dve::core)
        add_test(NAME dve_indirect_lighting_ownership_tests COMMAND dve_indirect_lighting_ownership_tests)
        add_executable(dve_player_runtime_tests tests/test_player_runtime.cpp)
        target_link_libraries(dve_player_runtime_tests PRIVATE dve::player_runtime)
        target_compile_definitions(dve_player_runtime_tests PRIVATE DVE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_player_runtime_tests COMMAND dve_player_runtime_tests)
        if(TARGET dve_rhi_vulkan)
            if(WIN32 AND DVE_XESS_ROOT AND TARGET dve_player)
                option(DVE_TEST_XESS "Run XeSS-SR GPU regressions on a supported Vulkan device" OFF)
                add_executable(dve_xess_resize_tests EXCLUDE_FROM_ALL tests/player/xess_resize.cpp)
                target_link_libraries(dve_xess_resize_tests PRIVATE dve::player_runtime)
                add_dependencies(dve_xess_resize_tests dve_player)
                if(DVE_TEST_XESS)
                    set_property(TARGET dve_xess_resize_tests PROPERTY EXCLUDE_FROM_ALL FALSE)
                    add_test(NAME dve_xess_resize COMMAND dve_xess_resize_tests)
                    set_tests_properties(dve_xess_resize PROPERTIES FAIL_REGULAR_EXPRESSION "VUID-|dve vulkan error")
                    find_program(DVE_PARITY_PWSH NAMES pwsh)
                    if(DVE_ENABLE_LUA AND DVE_PARITY_PWSH)
                        add_test(NAME dve_xess_modes COMMAND "${DVE_PARITY_PWSH}" -NoProfile
                            -File "${CMAKE_CURRENT_SOURCE_DIR}/tests/player/xess_smoke.ps1"
                            -Player "$<TARGET_FILE:dve_player>" -Output "${CMAKE_CURRENT_BINARY_DIR}/xess-modes")
                        set_tests_properties(dve_xess_modes PROPERTIES RUN_SERIAL TRUE)
                        if(TARGET dve_raysynapse_glass_tests AND DVE_CYCLES_RUNTIME AND DVE_TEST_CYCLES_ONEAPI)
                            add_test(NAME dve_renderer_frame_parity COMMAND "${DVE_PARITY_PWSH}" -NoProfile
                                -File "${CMAKE_CURRENT_SOURCE_DIR}/tests/player/renderer_frame_parity.ps1"
                                -Player "$<TARGET_FILE:dve_player>" -Output "${CMAKE_CURRENT_BINARY_DIR}/shared-circuit-test")
                            set_tests_properties(dve_renderer_frame_parity PROPERTIES RUN_SERIAL TRUE)
                            if(DVE_TEST_CYCLES_FILM AND TARGET dve_pack)
                                add_test(NAME dve_world_parity COMMAND "${Python3_EXECUTABLE}" -B
                                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/player/world_parity.py"
                                    --player "$<TARGET_FILE:dve_player>" --pack "$<TARGET_FILE:dve_pack>"
                                    --output "${CMAKE_CURRENT_BINARY_DIR}/world-parity")
                                set_tests_properties(dve_world_parity PROPERTIES RUN_SERIAL TRUE)
                            endif()
                        endif()
                    endif()
                endif()
            endif()
            add_executable(dve_vulkan_player_renderer_tests tests/test_vulkan_player_renderer.cpp)
            target_link_libraries(dve_vulkan_player_renderer_tests PRIVATE dve::player_runtime)
            add_test(NAME dve_vulkan_player_renderer_tests COMMAND dve_vulkan_player_renderer_tests)
            add_test(NAME dve_vulkan_hiz_reveal COMMAND dve_vulkan_player_renderer_tests)
            set_tests_properties(dve_vulkan_hiz_reveal PROPERTIES
                ENVIRONMENT "DVE_TEST_HIZ_REVEAL=1;DVE_GPU_CULL=1;DVE_GPU_CULL_STATS=1;DVE_MESHLETS=1"
                SKIP_RETURN_CODE 77
                FAIL_REGULAR_EXPRESSION "\\[dve vulkan error\\]")
            if(WIN32 AND MSVC)
                add_test(NAME dve_vulkan_meshlet_cones COMMAND dve_vulkan_player_renderer_tests)
                set_tests_properties(dve_vulkan_meshlet_cones PROPERTIES
                    ENVIRONMENT "DVE_TEST_HIZ_REVEAL=1;DVE_GPU_CULL=1;DVE_GPU_CULL_STATS=1;DVE_MESHLETS=dx;DVE_MESHLET_CONES=1;DVE_TEST_CONES=1"
                    SKIP_RETURN_CODE 77
                    FAIL_REGULAR_EXPRESSION "\\[dve vulkan error\\]")
            endif()
            add_executable(dve_player_inverse_lod_tests tests/test_player_inverse_lod.cpp)
            target_link_libraries(dve_player_inverse_lod_tests PRIVATE dve::player_runtime)
            add_test(NAME dve_player_inverse_lod_tests COMMAND dve_player_inverse_lod_tests)
            set_tests_properties(dve_player_inverse_lod_tests PROPERTIES FAIL_REGULAR_EXPRESSION "\\[dve vulkan error\\]")
            add_executable(dve_player_fog_tests tests/test_player_fog.cpp)
            target_link_libraries(dve_player_fog_tests PRIVATE dve::player_runtime)
            add_test(NAME dve_player_fog_tests COMMAND dve_player_fog_tests)
            set_tests_properties(dve_player_fog_tests PROPERTIES FAIL_REGULAR_EXPRESSION "\\[dve vulkan error\\]")
            add_executable(dve_player_surfaces_tests tests/test_player_surfaces.cpp)
            target_link_libraries(dve_player_surfaces_tests PRIVATE dve::player_runtime)
            add_test(NAME dve_player_surfaces_tests COMMAND dve_player_surfaces_tests)
            set_tests_properties(dve_player_surfaces_tests PROPERTIES FAIL_REGULAR_EXPRESSION "\\[dve vulkan error\\]")
            add_executable(dve_player_lighting_tests tests/test_player_lighting.cpp)
            target_link_libraries(dve_player_lighting_tests PRIVATE dve::player_runtime)
            add_test(NAME dve_player_lighting_tests COMMAND dve_player_lighting_tests)
            set_tests_properties(dve_player_lighting_tests PROPERTIES FAIL_REGULAR_EXPRESSION "\\[dve vulkan error\\]")
            add_executable(dve_player_water_tests tests/test_player_water.cpp)
            target_link_libraries(dve_player_water_tests PRIVATE dve::player_runtime)
            add_test(NAME dve_player_water_tests COMMAND dve_player_water_tests)
            set_tests_properties(dve_player_water_tests PROPERTIES FAIL_REGULAR_EXPRESSION "\\[dve vulkan error\\]")
            add_executable(dve_crystal_pass_prepare_tests tests/test_crystal_pass_prepare.cpp)
            target_link_libraries(dve_crystal_pass_prepare_tests PRIVATE dve::player_runtime)
            target_include_directories(dve_crystal_pass_prepare_tests PRIVATE src/player)
            add_test(NAME dve_crystal_pass_prepare_tests COMMAND dve_crystal_pass_prepare_tests)
            add_executable(dve_effects_scene_tests tests/test_effects_scene.cpp)
            target_link_libraries(dve_effects_scene_tests PRIVATE dve::player_runtime)
            add_test(NAME dve_effects_scene_tests COMMAND dve_effects_scene_tests)
            add_executable(dve_gpu_local_light_probes_tests tests/test_gpu_local_light_probes.cpp)
            target_link_libraries(dve_gpu_local_light_probes_tests PRIVATE dve::player_runtime)
            add_test(NAME dve_gpu_local_light_probes_tests COMMAND dve_gpu_local_light_probes_tests)
            set_tests_properties(dve_gpu_local_light_probes_tests PROPERTIES
                FAIL_REGULAR_EXPRESSION "\\[dve vulkan error\\];doesn.t match the VkImageView")
            add_executable(dve_split_rc_player_tests tests/test_split_rc_player.cpp)
            target_link_libraries(dve_split_rc_player_tests PRIVATE dve::player_runtime)
            add_test(NAME dve_split_rc_player_tests COMMAND dve_split_rc_player_tests)
            if(DVE_DXC_EXECUTABLE AND TARGET dve_split_rc_compact_shader AND TARGET dve_split_rc_scatter_shader AND TARGET dve_split_rc_gather_shader AND _dve_player_shader_dir)
                add_executable(dve_gpu_split_rc_prepare_tests tests/test_gpu_split_rc_prepare.cpp)
                target_link_libraries(dve_gpu_split_rc_prepare_tests PRIVATE dve::rhi_vulkan)
                add_dependencies(dve_gpu_split_rc_prepare_tests dve_player_runtime)
                add_test(NAME dve_gpu_split_rc_prepare_tests COMMAND dve_gpu_split_rc_prepare_tests "${_dve_player_shader_dir}/player_split_rc_prepare_cs.spv")
                add_executable(dve_gpu_split_rc_weighted_merge_tests tests/test_gpu_split_rc_weighted_merge.cpp)
                target_link_libraries(dve_gpu_split_rc_weighted_merge_tests PRIVATE dve::rhi_vulkan)
                add_dependencies(dve_gpu_split_rc_weighted_merge_tests dve_player_runtime dve_split_rc_compact_shader dve_split_rc_scatter_shader dve_split_rc_gather_shader)
                add_test(NAME dve_gpu_split_rc_weighted_merge_tests COMMAND dve_gpu_split_rc_weighted_merge_tests "${_dve_player_shader_dir}/player_split_rc_weighted_merge_cs.spv" "${_split_rc_compact_shader}" "${_split_rc_scatter_shader}" "${_split_rc_gather_shader}")
                set_tests_properties(dve_gpu_split_rc_weighted_merge_tests PROPERTIES FAIL_REGULAR_EXPRESSION "\\[dve vulkan error\\]")
                set_tests_properties(dve_gpu_split_rc_prepare_tests PROPERTIES FAIL_REGULAR_EXPRESSION "\\[dve vulkan error\\]")
            endif()
            set_tests_properties(dve_split_rc_player_tests PROPERTIES FAIL_REGULAR_EXPRESSION "\\[dve vulkan error\\];doesn.t match the VkImageView")
            # Validation-layer errors (when DVE_VULKAN_VALIDATION=1) fail the test.
            set_tests_properties(dve_vulkan_player_renderer_tests PROPERTIES
                FAIL_REGULAR_EXPRESSION "\\[dve vulkan error\\]")
        endif()

        set(DVE_PLAYER_SAMPLE_PAK ${CMAKE_CURRENT_BINARY_DIR}/player_tests/player_sample.dvepak)
        add_test(NAME dve_player_sample_pack
            COMMAND dve_pack ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/player_sample ${DVE_PLAYER_SAMPLE_PAK} --all)
        set_tests_properties(dve_player_sample_pack PROPERTIES FIXTURES_SETUP dve_player_sample_pak)

        if(TARGET dve_player)
            # Golden framebuffer hashes are per compiler and Lua on/off (the script animates the
            # sample). Unknown combinations fall back to a tolerance check against the
            # downsampled reference image, and the smoke test prints the new hash to add.
            if(DVE_ENABLE_LUA)
                set(_dve_player_variant lua)
                set(_dve_player_lua ON)
            else()
                set(_dve_player_variant nolua)
                set(_dve_player_lua OFF)
            endif()
            string(REGEX MATCH "^[0-9]+" _dve_compiler_major "${CMAKE_CXX_COMPILER_VERSION}")
            set(_dve_player_hash_key "${CMAKE_CXX_COMPILER_ID}-${_dve_compiler_major}-${_dve_player_variant}")
            file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/player_golden/expected_frame_hashes.txt
                _dve_player_hash_lines REGEX "^${_dve_player_hash_key} ")
            set(_dve_player_hashes "")
            foreach(_dve_line IN LISTS _dve_player_hash_lines)
                string(REGEX REPLACE "^[^ ]+ +([0-9a-f]+).*$" "\\1" _dve_hash "${_dve_line}")
                list(APPEND _dve_player_hashes ${_dve_hash})
            endforeach()
            list(JOIN _dve_player_hashes "," _dve_player_hashes)
            message(STATUS "dve_player golden hash key ${_dve_player_hash_key}: '${_dve_player_hashes}'")
            foreach(_dve_mode smoke loose_matches_pak missing_pak corrupt_pak no_content default_pak no_audio input save_load)
                if(_dve_mode STREQUAL "input" AND NOT DVE_ENABLE_LUA)
                    continue()
                endif()
                add_test(NAME dve_player_${_dve_mode}
                    COMMAND ${CMAKE_COMMAND}
                        -DMODE=${_dve_mode}
                        -DPLAYER=$<TARGET_FILE:dve_player>
                        -DHELPER=$<TARGET_FILE:dve_player_runtime_tests>
                        -DPAK=${DVE_PLAYER_SAMPLE_PAK}
                        -DPROJECT=${CMAKE_CURRENT_SOURCE_DIR}/tests/data/player_sample
                        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/player_tests/${_dve_mode}
                        -DEXPECT=${_dve_player_hashes}
                        -DREFERENCE=${CMAKE_CURRENT_SOURCE_DIR}/tests/data/player_golden/reference_${_dve_player_variant}.ppm
                        -DLUA=${_dve_player_lua}
                        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/dve_player_cli.cmake)
                set_tests_properties(dve_player_${_dve_mode} PROPERTIES FIXTURES_REQUIRED dve_player_sample_pak)
                if(_dve_mode MATCHES "^(smoke|loose_matches_pak|save_load)$")
                    # These render with --threads 4; tell CTest so -jN does not oversubscribe
                    # the cores under the timing-sensitive audio deadline tests.
                    set_tests_properties(dve_player_${_dve_mode} PROPERTIES PROCESSORS 4)
                endif()
            endforeach()
            add_test(NAME dve_player_no_editor_link
                COMMAND ${CMAKE_COMMAND} -DCLOSURE=${CMAKE_BINARY_DIR}/dve_player_link_closure.txt
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/dve_player_no_editor_link.cmake)
            if(DVE_ENABLE_LUA)
                add_test(NAME dve_wave5_showcase_smoke
                    COMMAND ${CMAKE_COMMAND}
                        -DPLAYER=$<TARGET_FILE:dve_player>
                        -DPROJECT=${CMAKE_CURRENT_SOURCE_DIR}/examples/wave5_showcase
                        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/dve_wave5_showcase_smoke.cmake)
            endif()
            # Editor project -> dve_export_scene -> dve_player: .dmesh, baked 3D text and Gabor
            # volume, components and a two-level attachment chain. Physics differs between the
            # Jolt and reference backends, so the golden hashes are keyed by backend as well.
            if(TARGET dve_export_scene)
                add_executable(dve_player_export_sample_generator tests/player/make_player_export_sample.cpp)
                target_link_libraries(dve_player_export_sample_generator PRIVATE dve::editor)
                target_include_directories(dve_player_export_sample_generator PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
                if(DVE_ENABLE_JOLT)
                    set(_dve_export_hash_key "${_dve_player_hash_key}-jolt")
                else()
                    set(_dve_export_hash_key "${_dve_player_hash_key}-reference")
                endif()
                file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/player_golden/expected_export_hashes.txt
                    _dve_export_hash_lines REGEX "^${_dve_export_hash_key} ")
                set(_dve_export_hashes "")
                foreach(_dve_line IN LISTS _dve_export_hash_lines)
                    string(REGEX REPLACE "^[^ ]+ +([0-9a-f]+).*$" "\\1" _dve_hash "${_dve_line}")
                    list(APPEND _dve_export_hashes ${_dve_hash})
                endforeach()
                list(JOIN _dve_export_hashes "," _dve_export_hashes)
                message(STATUS "dve_player export-scene golden hash key ${_dve_export_hash_key}: '${_dve_export_hashes}'")
                add_test(NAME dve_player_export_scene
                    COMMAND ${CMAKE_COMMAND}
                        -DGENERATOR=$<TARGET_FILE:dve_player_export_sample_generator>
                        -DEXPORTER=$<TARGET_FILE:dve_export_scene>
                        -DPLAYER=$<TARGET_FILE:dve_player>
                        -DGAME_FILES=${CMAKE_CURRENT_SOURCE_DIR}/tests/data/player_export_sample
                        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/player_tests/export_scene
                        -DEXPECT=${_dve_export_hashes}
                        -DKEY=${_dve_export_hash_key}
                        -DLUA=${_dve_player_lua}
                        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/dve_player_export_scene.cmake)
                set_tests_properties(dve_player_export_scene PROPERTIES PROCESSORS 4)
            endif()
        endif()
    endif()
    if(TARGET dve_desktop_editor)
        # The editor must keep working on machines without an audio device.
        add_test(NAME dve_desktop_editor_smoke_noaudio COMMAND dve_desktop_editor --smoke)
        set_tests_properties(dve_desktop_editor_smoke_noaudio PROPERTIES
            ENVIRONMENT "SDL_VIDEO_DRIVER=offscreen;SDL_AUDIO_DRIVER=dve_missing_audio_driver"
            PASS_REGULAR_EXPRESSION "dve_desktop_editor: PASS[^\n]*\n(.*\n)*audio=unavailable")
    endif()

    # dve_pack --all must not package the editor's `.autosave/` folder.
    add_test(NAME dve_pack_autosave_exclusion
        COMMAND ${CMAKE_COMMAND}
            -DDVE_PACK=$<TARGET_FILE:dve_pack>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/dve_pack_autosave_exclusion
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/dve_pack_autosave_exclusion.cmake)

    if(DVE_BUILD_EDITOR)
        if(TARGET dve_render_bridge)
            add_executable(dve_material_bake_preparation_tests tests/test_material_bake_preparation.cpp)
            target_link_libraries(dve_material_bake_preparation_tests PRIVATE dve::editor)
            add_test(NAME dve_material_bake_preparation_tests COMMAND dve_material_bake_preparation_tests)
            add_executable(dve_material_bake_workflow_tests tests/test_material_bake_workflow.cpp)
            target_link_libraries(dve_material_bake_workflow_tests PRIVATE dve::editor)
            add_test(NAME dve_material_bake_workflow_tests COMMAND dve_material_bake_workflow_tests)
            add_executable(dve_material_texture_bake_tests tests/test_material_texture_bake.cpp)
            target_link_libraries(dve_material_texture_bake_tests PRIVATE dve::editor)
            add_dependencies(dve_material_texture_bake_tests dve_bake_material)
            add_test(NAME dve_material_texture_bake_tests COMMAND dve_material_texture_bake_tests $<TARGET_FILE:dve_bake_material>)
            add_executable(dve_material_bake_bc5_quality_tests tests/test_material_bake_bc5_quality.cpp)
            target_link_libraries(dve_material_bake_bc5_quality_tests PRIVATE dve::editor dve::render_bridge)
            add_test(NAME dve_material_bake_bc5_quality_tests COMMAND dve_material_bake_bc5_quality_tests)
            add_executable(dve_texture_render_diff_t6_tests tests/test_texture_render_diff_t6.cpp)
            target_link_libraries(dve_texture_render_diff_t6_tests PRIVATE dve::editor dve::render_bridge)
            add_test(NAME dve_texture_render_diff_t6_tests COMMAND dve_texture_render_diff_t6_tests)
            add_executable(dve_layered_surface_tests tests/test_layered_surface.cpp)
            target_link_libraries(dve_layered_surface_tests PRIVATE dve::editor)
            add_test(NAME dve_layered_surface_tests COMMAND dve_layered_surface_tests)
            add_executable(dve_material_surfaces_tests tests/test_material_surfaces.cpp)
            target_link_libraries(dve_material_surfaces_tests PRIVATE dve::editor)
            add_test(NAME dve_material_surfaces_tests COMMAND dve_material_surfaces_tests)
            add_executable(dve_editor_material_presets_tests tests/test_editor_material_presets.cpp)
            target_link_libraries(dve_editor_material_presets_tests PRIVATE dve::editor)
            add_test(NAME dve_editor_material_presets_tests COMMAND dve_editor_material_presets_tests)
        endif()
        add_executable(dve_editor_tests tests/test_editor.cpp)
        target_link_libraries(dve_editor_tests PRIVATE dve::editor)
        target_compile_definitions(dve_editor_tests PRIVATE DVE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_editor_tests COMMAND dve_editor_tests)

        if(TARGET dve_player_runtime)
            add_executable(dve_submarine_game_tests tests/test_submarine_game.cpp)
            target_link_libraries(dve_submarine_game_tests PRIVATE dve::editor dve::player_runtime)
            add_test(NAME dve_submarine_game_tests COMMAND dve_submarine_game_tests)
            add_executable(dve_underwater_optics_tests tests/test_underwater_optics.cpp)
            target_link_libraries(dve_underwater_optics_tests PRIVATE dve::core)
            add_test(NAME dve_underwater_optics_tests COMMAND dve_underwater_optics_tests)
            add_executable(dve_underwater_render_tests tests/test_underwater_render.cpp)
            target_link_libraries(dve_underwater_render_tests PRIVATE dve::editor dve::player_runtime)
            add_test(NAME dve_underwater_render_tests COMMAND dve_underwater_render_tests)
            add_executable(dve_submarine_tests tests/test_submarine.cpp)
            target_link_libraries(dve_submarine_tests PRIVATE dve::core)
            add_test(NAME dve_submarine_tests COMMAND dve_submarine_tests)
            add_executable(dve_water_surf_tests tests/test_water_surf.cpp)
            target_link_libraries(dve_water_surf_tests PRIVATE dve::core)
            add_test(NAME dve_water_surf_tests COMMAND dve_water_surf_tests)
            add_executable(dve_water_wake_tests tests/test_water_wake.cpp)
            target_link_libraries(dve_water_wake_tests PRIVATE dve::core)
            add_test(NAME dve_water_wake_tests COMMAND dve_water_wake_tests)
            add_executable(dve_water_vessel_tests tests/test_water_vessel_dynamics.cpp)
            target_link_libraries(dve_water_vessel_tests PRIVATE dve::core)
            add_test(NAME dve_water_vessel_tests COMMAND dve_water_vessel_tests)
            add_executable(dve_water_ocean_tests tests/test_water_ocean.cpp)
            target_link_libraries(dve_water_ocean_tests PRIVATE dve::core)
            add_test(NAME dve_water_ocean_tests COMMAND dve_water_ocean_tests)
            add_executable(dve_water_game_tests tests/test_water_game.cpp)
            target_link_libraries(dve_water_game_tests PRIVATE dve::editor dve::player_runtime)
            add_test(NAME dve_water_game_tests COMMAND dve_water_game_tests)
            add_executable(dve_flight_physics_tests tests/test_flight_physics.cpp)
            target_link_libraries(dve_flight_physics_tests PRIVATE dve::core)
            add_test(NAME dve_flight_physics_tests COMMAND dve_flight_physics_tests)
            add_executable(dve_mecha_m3_m4_tests tests/test_mecha_m3_m4.cpp)
            target_link_libraries(dve_mecha_m3_m4_tests PRIVATE dve::editor dve::player_runtime)
            add_test(NAME dve_mecha_m3_m4_tests COMMAND dve_mecha_m3_m4_tests)
            add_executable(dve_mecha_m8_tests tests/test_mecha_m8.cpp)
            target_link_libraries(dve_mecha_m8_tests PRIVATE dve::editor dve::player_runtime)
            add_test(NAME dve_mecha_m8_tests COMMAND dve_mecha_m8_tests)
            add_executable(dve_mecha_m7_tests tests/test_mecha_m7.cpp)
            target_link_libraries(dve_mecha_m7_tests PRIVATE dve::editor dve::player_runtime)
            add_test(NAME dve_mecha_m7_tests COMMAND dve_mecha_m7_tests)
            add_executable(dve_mecha_m6_tests tests/test_mecha_m6.cpp)
            target_link_libraries(dve_mecha_m6_tests PRIVATE dve::editor dve::player_runtime)
            add_test(NAME dve_mecha_m6_tests COMMAND dve_mecha_m6_tests)
            add_executable(dve_mecha_m5_tests tests/test_mecha_m5.cpp)
            target_link_libraries(dve_mecha_m5_tests PRIVATE dve::editor dve::player_runtime)
            add_test(NAME dve_mecha_m5_tests COMMAND dve_mecha_m5_tests)
            add_executable(dve_mecha_game_tests tests/test_mecha_game.cpp)
            target_link_libraries(dve_mecha_game_tests PRIVATE dve::editor dve::player_runtime)
            add_test(NAME dve_mecha_game_tests COMMAND dve_mecha_game_tests)
            add_executable(dve_flying_game_tests tests/test_flying_game.cpp)
            target_link_libraries(dve_flying_game_tests PRIVATE dve::editor dve::player_runtime)
            add_test(NAME dve_flying_game_tests COMMAND dve_flying_game_tests)
            add_executable(dve_racing_game_tests tests/test_racing_game.cpp)
            target_link_libraries(dve_racing_game_tests PRIVATE dve::editor dve::player_runtime)
            add_test(NAME dve_racing_game_tests COMMAND dve_racing_game_tests)
            add_executable(dve_prototype_game_tests tests/test_prototype_game.cpp)
            target_link_libraries(dve_prototype_game_tests PRIVATE dve::editor dve::player_runtime)
            add_test(NAME dve_prototype_game_tests COMMAND dve_prototype_game_tests)
        endif()
        add_executable(dve_editor_play_session_tests tests/test_editor_play_session.cpp)
        target_link_libraries(dve_editor_play_session_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_play_session_tests COMMAND dve_editor_play_session_tests)
        add_executable(dve_editor_asset_browser_tests tests/test_editor_asset_browser.cpp)
        target_link_libraries(dve_editor_asset_browser_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_asset_browser_tests COMMAND dve_editor_asset_browser_tests)
        add_executable(dve_editor_picture_glass_tests tests/test_editor_picture_glass.cpp)
        target_link_libraries(dve_editor_picture_glass_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_picture_glass_tests COMMAND dve_editor_picture_glass_tests)
        add_executable(dve_scene_composition_tests tests/test_scene_composition.cpp)
        target_link_libraries(dve_scene_composition_tests PRIVATE dve::editor)
        add_test(NAME dve_scene_composition_tests COMMAND dve_scene_composition_tests)

        add_executable(dve_editor_text3d_tests tests/test_editor_text3d.cpp)
        target_link_libraries(dve_editor_text3d_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_text3d_tests COMMAND dve_editor_text3d_tests)

        add_executable(dve_editor_gabor_volume_tests tests/test_editor_gabor_volume.cpp)
        target_link_libraries(dve_editor_gabor_volume_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_gabor_volume_tests COMMAND dve_editor_gabor_volume_tests)

        add_executable(dve_editor_settings_tests tests/test_editor_settings.cpp)
        target_link_libraries(dve_editor_settings_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_settings_tests COMMAND dve_editor_settings_tests)
        add_executable(dve_settings_runtime_tests tests/test_settings_runtime.cpp)
        target_link_libraries(dve_settings_runtime_tests PRIVATE dve::editor)
        add_test(NAME dve_settings_runtime_tests COMMAND dve_settings_runtime_tests)
        add_executable(dve_settings_audio_navigation_tests tests/test_settings_audio_navigation.cpp)
        target_link_libraries(dve_settings_audio_navigation_tests PRIVATE dve::editor)
        add_test(NAME dve_settings_audio_navigation_tests COMMAND dve_settings_audio_navigation_tests)
        add_executable(dve_settings_viewport_navigation_tests tests/test_settings_viewport_navigation.cpp)
        target_link_libraries(dve_settings_viewport_navigation_tests PRIVATE dve::editor)
        add_test(NAME dve_settings_viewport_navigation_tests COMMAND dve_settings_viewport_navigation_tests)
        add_executable(dve_settings_applied_tests tests/test_settings_applied.cpp)
        add_executable(dve_settings_workspace_restore_tests tests/test_settings_workspace_restore.cpp)
        target_link_libraries(dve_settings_workspace_restore_tests PRIVATE dve::editor)
        add_test(NAME dve_settings_workspace_restore_tests COMMAND dve_settings_workspace_restore_tests)
        if(TARGET dve_player_runtime)
            add_executable(dve_polygon_performance_tests tests/test_polygon_performance.cpp)
            target_link_libraries(dve_polygon_performance_tests PRIVATE dve::editor dve::player_runtime dve::render_bridge)
            add_test(NAME dve_polygon_performance_tests COMMAND dve_polygon_performance_tests)
            add_test(NAME dve_polygon_settings_export_tests COMMAND ${CMAKE_COMMAND}
                -DHELPER=$<TARGET_FILE:dve_polygon_performance_tests>
                -DEXPORTER=$<TARGET_FILE:dve_export_scene>
                -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/polygon-settings-export
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/polygon_settings_export.cmake)
        endif()
        target_link_libraries(dve_settings_applied_tests PRIVATE dve::editor)
        add_test(NAME dve_settings_applied_tests COMMAND dve_settings_applied_tests ${CMAKE_SOURCE_DIR})
        add_executable(dve_settings_render_batch_tests tests/test_settings_render_batch.cpp)
        target_link_libraries(dve_settings_render_batch_tests PRIVATE dve::editor dve::render_bridge)
        add_test(NAME dve_settings_render_batch_tests COMMAND dve_settings_render_batch_tests)
        add_executable(dve_settings_audio_batch_tests tests/test_settings_audio_batch.cpp)
        target_link_libraries(dve_settings_audio_batch_tests PRIVATE dve::editor dve::audio_synth)
        add_test(NAME dve_settings_audio_batch_tests COMMAND dve_settings_audio_batch_tests)
        add_executable(dve_editor_autosave_tests tests/test_editor_autosave.cpp)
        target_link_libraries(dve_editor_autosave_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_autosave_tests COMMAND dve_editor_autosave_tests)
        add_executable(dve_editor_shortcuts_tests tests/test_editor_shortcuts.cpp)
        target_link_libraries(dve_editor_shortcuts_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_shortcuts_tests COMMAND dve_editor_shortcuts_tests)
        add_executable(dve_menu_command_center_v220_tests tests/test_menu_command_center_v220.cpp)
        target_link_libraries(dve_menu_command_center_v220_tests PRIVATE dve::editor)
        add_test(NAME dve_menu_command_center_v220_tests COMMAND dve_menu_command_center_v220_tests)
        add_executable(dve_editor_ui_zoom_tests tests/test_editor_ui_zoom.cpp)
        target_link_libraries(dve_editor_ui_zoom_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_ui_zoom_tests COMMAND dve_editor_ui_zoom_tests)
        add_executable(dve_editor_piano_keyboard_tests tests/test_editor_piano_keyboard.cpp)
        target_link_libraries(dve_editor_piano_keyboard_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_piano_keyboard_tests COMMAND dve_editor_piano_keyboard_tests)
        add_executable(dve_editor_text_encoding_tests tests/test_editor_text_encoding.cpp)
        target_link_libraries(dve_editor_text_encoding_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_text_encoding_tests COMMAND dve_editor_text_encoding_tests)
        add_executable(dve_editor_text_fit_tests tests/test_editor_text_fit.cpp)
        target_link_libraries(dve_editor_text_fit_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_text_fit_tests COMMAND dve_editor_text_fit_tests)
        add_executable(dve_editor_midi_tests tests/test_editor_midi.cpp)
        target_link_libraries(dve_editor_midi_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_midi_tests COMMAND dve_editor_midi_tests)
        add_executable(dve_editor_camera_sequencer_tests tests/test_editor_camera_sequencer.cpp)
        target_link_libraries(dve_editor_camera_sequencer_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_camera_sequencer_tests COMMAND dve_editor_camera_sequencer_tests)
        add_executable(dve_v229_cinematic_camera_ux_tests tests/test_v229_cinematic_camera_ux.cpp)
        target_link_libraries(dve_v229_cinematic_camera_ux_tests PRIVATE dve::editor)
        add_test(NAME dve_v229_cinematic_camera_ux_tests COMMAND dve_v229_cinematic_camera_ux_tests)

        add_executable(dve_editor_synth_tests tests/test_editor_synth.cpp)
        target_link_libraries(dve_editor_synth_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_synth_tests COMMAND dve_editor_synth_tests)
        add_executable(dve_editor_authoring_samples_tests tests/test_editor_authoring_samples.cpp)
        target_link_libraries(dve_editor_authoring_samples_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_authoring_samples_tests COMMAND dve_editor_authoring_samples_tests)
        add_executable(dve_editor_authoring_gaps_tests tests/test_editor_authoring_gaps.cpp)
        target_link_libraries(dve_editor_authoring_gaps_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_authoring_gaps_tests COMMAND dve_editor_authoring_gaps_tests)
        add_executable(dve_editor_slice_interaction_tests tests/test_editor_slice_interaction.cpp)
        target_link_libraries(dve_editor_slice_interaction_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_slice_interaction_tests COMMAND dve_editor_slice_interaction_tests)
        add_executable(dve_editor_selection_filters_tests tests/test_editor_selection_filters.cpp)
        target_link_libraries(dve_editor_selection_filters_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_selection_filters_tests COMMAND dve_editor_selection_filters_tests)
        add_executable(dve_editor_selection_shapes_tests tests/test_editor_selection_shapes.cpp)
        target_link_libraries(dve_editor_selection_shapes_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_selection_shapes_tests COMMAND dve_editor_selection_shapes_tests)
        add_executable(dve_editor_brush_preview_tests tests/test_editor_brush_preview.cpp)
        target_link_libraries(dve_editor_brush_preview_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_brush_preview_tests COMMAND dve_editor_brush_preview_tests)
        add_executable(dve_editor_selection_basics_tests tests/test_editor_selection_basics.cpp)
        target_link_libraries(dve_editor_selection_basics_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_selection_basics_tests COMMAND dve_editor_selection_basics_tests)
        add_executable(dve_editor_select_by_property_tests tests/test_editor_select_by_property.cpp)
        target_link_libraries(dve_editor_select_by_property_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_select_by_property_tests COMMAND dve_editor_select_by_property_tests)
        add_executable(dve_editor_selection_sets_tests tests/test_editor_selection_sets.cpp)
        target_link_libraries(dve_editor_selection_sets_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_selection_sets_tests COMMAND dve_editor_selection_sets_tests)
        add_executable(dve_editor_drag_snap_tests tests/test_editor_drag_snap.cpp)
        target_link_libraries(dve_editor_drag_snap_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_drag_snap_tests COMMAND dve_editor_drag_snap_tests)
        add_executable(dve_editor_real_scale_tests tests/test_editor_real_scale.cpp)
        target_link_libraries(dve_editor_real_scale_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_real_scale_tests COMMAND dve_editor_real_scale_tests)
        add_executable(dve_editor_drag_numeric_tests tests/test_editor_drag_numeric.cpp)
        target_link_libraries(dve_editor_drag_numeric_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_drag_numeric_tests COMMAND dve_editor_drag_numeric_tests)
        add_executable(dve_editor_pivot_edit_tests tests/test_editor_pivot_edit.cpp)
        target_link_libraries(dve_editor_pivot_edit_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_pivot_edit_tests COMMAND dve_editor_pivot_edit_tests)
        add_executable(dve_editor_cad_detail_tests tests/test_editor_cad_detail.cpp)
        target_link_libraries(dve_editor_cad_detail_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_cad_detail_tests COMMAND dve_editor_cad_detail_tests)
        add_executable(dve_editor_cad_edit_guard_tests tests/test_editor_cad_edit_guard.cpp)
        target_link_libraries(dve_editor_cad_edit_guard_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_cad_edit_guard_tests COMMAND dve_editor_cad_edit_guard_tests)
        add_executable(dve_editor_cad_measure_tests tests/test_editor_cad_measure.cpp)
        target_link_libraries(dve_editor_cad_measure_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_cad_measure_tests COMMAND dve_editor_cad_measure_tests)
        add_executable(dve_editor_cad_step_export_tests tests/test_editor_cad_step_export.cpp)
        target_link_libraries(dve_editor_cad_step_export_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_cad_step_export_tests COMMAND dve_editor_cad_step_export_tests)
        add_executable(dve_editor_voxel_selection_tests tests/test_editor_voxel_selection.cpp)
        target_link_libraries(dve_editor_voxel_selection_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_voxel_selection_tests COMMAND dve_editor_voxel_selection_tests)
        add_executable(dve_editor_asset_drag_tests tests/test_editor_asset_drag.cpp)
        target_link_libraries(dve_editor_asset_drag_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_asset_drag_tests COMMAND dve_editor_asset_drag_tests)
        add_executable(dve_editor_hierarchy_navigation_tests tests/test_editor_hierarchy_navigation.cpp)
        target_link_libraries(dve_editor_hierarchy_navigation_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_hierarchy_navigation_tests COMMAND dve_editor_hierarchy_navigation_tests)
        add_executable(dve_editor_honest_commands_tests tests/test_editor_honest_commands.cpp)
        add_executable(dve_editor_closed_groups_tests tests/test_editor_closed_groups.cpp)
        add_executable(dve_editor_selection_undo_tests tests/test_editor_selection_undo.cpp)
        target_link_libraries(dve_editor_selection_undo_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_selection_undo_tests COMMAND dve_editor_selection_undo_tests)
        add_executable(dve_editor_continuous_scale_tests tests/test_editor_continuous_scale.cpp)
        target_link_libraries(dve_editor_continuous_scale_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_continuous_scale_tests COMMAND dve_editor_continuous_scale_tests)
        add_executable(dve_voxel_axis_runtime_tests tests/test_voxel_axis_runtime.cpp)
        target_link_libraries(dve_voxel_axis_runtime_tests PRIVATE dve::editor dve::render_bridge)
        if(TARGET dve_player_runtime)
            target_link_libraries(dve_voxel_axis_runtime_tests PRIVATE dve::player_runtime)
            target_compile_definitions(dve_voxel_axis_runtime_tests PRIVATE DVE_TEST_CPU_PLAYER=1)
        endif()
        add_test(NAME dve_voxel_axis_runtime_tests COMMAND dve_voxel_axis_runtime_tests)
        add_executable(dve_voxel_axis_scale_tests tests/test_voxel_axis_scale.cpp)
        target_link_libraries(dve_voxel_axis_scale_tests PRIVATE dve::editor)
        add_test(NAME dve_voxel_axis_scale_tests COMMAND dve_voxel_axis_scale_tests)
        add_executable(dve_editor_inspector_selection_tests tests/test_editor_inspector_selection.cpp)
        target_link_libraries(dve_editor_inspector_selection_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_inspector_selection_tests COMMAND dve_editor_inspector_selection_tests)
        add_executable(dve_editor_number_fields_tests tests/test_editor_number_fields.cpp)
        target_link_libraries(dve_editor_number_fields_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_number_fields_tests COMMAND dve_editor_number_fields_tests)
        add_executable(dve_editor_duplicate_special_tests tests/test_editor_duplicate_special.cpp)
        target_link_libraries(dve_editor_duplicate_special_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_duplicate_special_tests COMMAND dve_editor_duplicate_special_tests)
        target_link_libraries(dve_editor_honest_commands_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_honest_commands_tests COMMAND dve_editor_honest_commands_tests)
        target_link_libraries(dve_editor_closed_groups_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_closed_groups_tests COMMAND dve_editor_closed_groups_tests)
        add_executable(dve_editor_honest_followups_tests tests/test_editor_honest_followups.cpp)
        target_link_libraries(dve_editor_honest_followups_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_honest_followups_tests COMMAND dve_editor_honest_followups_tests)
        add_executable(dve_editor_voxel_join_tests tests/test_editor_voxel_join.cpp)
        target_link_libraries(dve_editor_voxel_join_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_voxel_join_tests COMMAND dve_editor_voxel_join_tests)
        add_executable(dve_editor_mirror_tests tests/test_editor_mirror.cpp)
        target_link_libraries(dve_editor_mirror_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_mirror_tests COMMAND dve_editor_mirror_tests)
        add_executable(dve_editor_mesh_mirror_tests tests/test_editor_mesh_mirror.cpp)
        target_link_libraries(dve_editor_mesh_mirror_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_mesh_mirror_tests COMMAND dve_editor_mesh_mirror_tests)
        add_executable(dve_editor_voxel_boolean_tests tests/test_editor_voxel_boolean.cpp)
        target_link_libraries(dve_editor_voxel_boolean_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_voxel_boolean_tests COMMAND dve_editor_voxel_boolean_tests)
        add_executable(dve_editor_critique_fixes_tests tests/test_editor_critique_fixes.cpp)
        target_link_libraries(dve_editor_critique_fixes_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_critique_fixes_tests COMMAND dve_editor_critique_fixes_tests)
        add_executable(dve_editor_spatial_tests tests/test_editor_spatial.cpp)
        target_link_libraries(dve_editor_spatial_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_spatial_tests COMMAND dve_editor_spatial_tests)

        add_executable(dve_editor_render_cache_tests tests/test_editor_render_cache.cpp)
        target_link_libraries(dve_editor_render_cache_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_render_cache_tests COMMAND dve_editor_render_cache_tests)
        add_executable(dve_editor_draw_culling_tests tests/test_editor_draw_culling.cpp)
        target_link_libraries(dve_editor_draw_culling_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_draw_culling_tests COMMAND dve_editor_draw_culling_tests)
        add_executable(dve_editor_frame_work_tests tests/test_editor_frame_work.cpp)
        target_link_libraries(dve_editor_frame_work_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_frame_work_tests COMMAND dve_editor_frame_work_tests)
        add_executable(dve_editor_viewport_clipping_tests tests/test_editor_viewport_clipping.cpp)
        target_link_libraries(dve_editor_viewport_clipping_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_viewport_clipping_tests COMMAND dve_editor_viewport_clipping_tests)
        add_executable(dve_editor_isolate_groups_tests tests/test_editor_isolate_groups.cpp)
        target_link_libraries(dve_editor_isolate_groups_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_isolate_groups_tests COMMAND dve_editor_isolate_groups_tests)
        add_executable(dve_editor_snap_scale_tests tests/test_editor_snap_scale.cpp)
        target_link_libraries(dve_editor_snap_scale_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_snap_scale_tests COMMAND dve_editor_snap_scale_tests)
        add_executable(dve_editor_mesh_authoring_tests tests/test_editor_mesh_authoring.cpp)
        target_link_libraries(dve_editor_mesh_authoring_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_mesh_authoring_tests COMMAND dve_editor_mesh_authoring_tests)
        add_executable(dve_mesh_displacement_tests tests/test_mesh_displacement.cpp)
        target_link_libraries(dve_mesh_displacement_tests PRIVATE dve::editor)
        add_test(NAME dve_mesh_displacement_tests COMMAND dve_mesh_displacement_tests)
        add_executable(dve_ies_profile_tests tests/test_ies_profile.cpp)
        target_link_libraries(dve_ies_profile_tests PRIVATE dve::render_bridge)
        add_test(NAME dve_ies_profile_tests COMMAND dve_ies_profile_tests)
        add_executable(dve_soft_material_batch_tests tests/test_soft_material_batch.cpp)
        target_link_libraries(dve_soft_material_batch_tests PRIVATE dve::editor)
        add_test(NAME dve_soft_material_batch_tests COMMAND dve_soft_material_batch_tests)
        add_executable(dve_material_sheen_tests tests/test_material_sheen.cpp)
        target_link_libraries(dve_material_sheen_tests PRIVATE dve::render_bridge)
        add_test(NAME dve_material_sheen_tests COMMAND dve_material_sheen_tests)
        add_executable(dve_material_iridescence_tests tests/test_material_iridescence.cpp)
        target_link_libraries(dve_material_iridescence_tests PRIVATE dve::render_bridge)
        add_test(NAME dve_material_iridescence_tests COMMAND dve_material_iridescence_tests)
        add_executable(dve_polygon_tangents_tests tests/test_polygon_tangents.cpp)
        target_link_libraries(dve_polygon_tangents_tests PRIVATE dve::core)
        add_test(NAME dve_polygon_tangents_tests COMMAND dve_polygon_tangents_tests)
        add_executable(dve_editor_nurbs_reuse_tests tests/test_editor_nurbs_reuse.cpp)
        target_link_libraries(dve_editor_nurbs_reuse_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_reuse_tests COMMAND dve_editor_nurbs_reuse_tests)

        add_executable(dve_editor_nurbs_network_tests tests/test_editor_nurbs_network.cpp)
        target_link_libraries(dve_editor_nurbs_network_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_network_tests COMMAND dve_editor_nurbs_network_tests)

        add_executable(dve_editor_nurbs_seam_tests tests/test_editor_nurbs_seam.cpp)
        target_link_libraries(dve_editor_nurbs_seam_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_seam_tests COMMAND dve_editor_nurbs_seam_tests)
        add_executable(dve_editor_nurbs_attachment_tests tests/test_editor_nurbs_attachment.cpp)
        target_link_libraries(dve_editor_nurbs_attachment_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_attachment_tests COMMAND dve_editor_nurbs_attachment_tests)
        add_executable(dve_editor_nurbs_paired_drag_tests tests/test_editor_nurbs_paired_drag.cpp)
        target_link_libraries(dve_editor_nurbs_paired_drag_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_paired_drag_tests COMMAND dve_editor_nurbs_paired_drag_tests)

        add_executable(dve_editor_nurbs_background_tests tests/test_editor_nurbs_background.cpp)
        target_link_libraries(dve_editor_nurbs_background_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_background_tests COMMAND dve_editor_nurbs_background_tests)
        add_executable(dve_editor_nurbs_adaptive_display_tests tests/test_editor_nurbs_adaptive_display.cpp)
        target_link_libraries(dve_editor_nurbs_adaptive_display_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_adaptive_display_tests COMMAND dve_editor_nurbs_adaptive_display_tests)
        add_executable(dve_editor_nurbs_modeling_tests tests/test_editor_nurbs_modeling.cpp)
        target_link_libraries(dve_editor_nurbs_modeling_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_modeling_tests COMMAND dve_editor_nurbs_modeling_tests)
        add_executable(dve_nurbs_curvature_tests tests/test_nurbs_curvature.cpp)
        target_link_libraries(dve_nurbs_curvature_tests PRIVATE dve::editor)
        add_test(NAME dve_nurbs_curvature_tests COMMAND dve_nurbs_curvature_tests)
        add_executable(dve_editor_nurbs_length_tests tests/test_editor_nurbs_length.cpp)
        target_link_libraries(dve_editor_nurbs_length_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_length_tests COMMAND dve_editor_nurbs_length_tests)
        add_executable(dve_editor_nurbs_degree_tests tests/test_editor_nurbs_degree.cpp)
        target_link_libraries(dve_editor_nurbs_degree_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_degree_tests COMMAND dve_editor_nurbs_degree_tests)
        add_executable(dve_editor_nurbs_boundaries_join_tests tests/test_editor_nurbs_boundaries_join.cpp)
        target_link_libraries(dve_editor_nurbs_boundaries_join_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_boundaries_join_tests COMMAND dve_editor_nurbs_boundaries_join_tests)
        add_executable(dve_editor_nurbs_display_tests tests/test_editor_nurbs_display.cpp)
        target_link_libraries(dve_editor_nurbs_display_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_display_tests COMMAND dve_editor_nurbs_display_tests)
        add_executable(dve_editor_nurbs_topology_tests tests/test_editor_nurbs_topology.cpp)
        target_link_libraries(dve_editor_nurbs_topology_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_topology_tests COMMAND dve_editor_nurbs_topology_tests)
        add_executable(dve_editor_nurbs_construction_tests tests/test_editor_nurbs_construction.cpp)
        target_link_libraries(dve_editor_nurbs_construction_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_construction_tests COMMAND dve_editor_nurbs_construction_tests)
        add_executable(dve_editor_nurbs_tools_tests tests/test_editor_nurbs_tools.cpp)
        target_link_libraries(dve_editor_nurbs_tools_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_tools_tests COMMAND dve_editor_nurbs_tools_tests)
        add_executable(dve_editor_nurbs_surface_batch_tests tests/test_editor_nurbs_surface_batch.cpp)
        target_link_libraries(dve_editor_nurbs_surface_batch_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_surface_batch_tests COMMAND dve_editor_nurbs_surface_batch_tests)
        add_executable(dve_editor_nurbs_tests tests/test_editor_nurbs.cpp)
        target_link_libraries(dve_editor_nurbs_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_nurbs_tests COMMAND dve_editor_nurbs_tests)
        add_executable(dve_editor_subdivision_tests tests/test_editor_subdivision.cpp)
        target_link_libraries(dve_editor_subdivision_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_subdivision_tests COMMAND dve_editor_subdivision_tests)
        add_executable(dve_editor_modeling_topology_tests tests/test_editor_modeling_topology.cpp)
        add_executable(dve_editor_edge_bevel_tests tests/test_editor_edge_bevel.cpp)
        target_link_libraries(dve_editor_edge_bevel_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_edge_bevel_tests COMMAND dve_editor_edge_bevel_tests)
        target_link_libraries(dve_editor_modeling_topology_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_modeling_topology_tests COMMAND dve_editor_modeling_topology_tests)
        add_executable(dve_editor_cage_edge_selection_tests tests/test_editor_cage_edge_selection.cpp)
        target_link_libraries(dve_editor_cage_edge_selection_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_cage_edge_selection_tests COMMAND dve_editor_cage_edge_selection_tests)
        add_executable(dve_editor_exact_cad_tests tests/test_editor_exact_cad.cpp)
        target_link_libraries(dve_editor_exact_cad_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_exact_cad_tests COMMAND dve_editor_exact_cad_tests)
        add_executable(dve_editor_exact_tube_tests tests/test_editor_exact_tube.cpp)
        target_link_libraries(dve_editor_exact_tube_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_exact_tube_tests COMMAND dve_editor_exact_tube_tests)
        add_executable(dve_editor_gui_quirks_tests tests/test_editor_gui_quirks.cpp)
        target_link_libraries(dve_editor_gui_quirks_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_gui_quirks_tests COMMAND dve_editor_gui_quirks_tests)
        add_executable(dve_editor_native_polygon_tests tests/test_editor_native_polygon.cpp)
        target_link_libraries(dve_editor_native_polygon_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_native_polygon_tests COMMAND dve_editor_native_polygon_tests)
        add_executable(dve_editor_material_studio_viewport_tests tests/test_editor_material_studio_viewport.cpp)
        target_link_libraries(dve_editor_material_studio_viewport_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_material_studio_viewport_tests COMMAND dve_editor_material_studio_viewport_tests)
        add_executable(dve_editor_polygon_tests tests/test_editor_polygon.cpp)
        target_link_libraries(dve_editor_polygon_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_polygon_tests COMMAND dve_editor_polygon_tests)
        add_executable(dve_editor_scatter_tests tests/test_editor_scatter.cpp)
        target_link_libraries(dve_editor_scatter_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_scatter_tests COMMAND dve_editor_scatter_tests)
        add_executable(dve_editor_scatter_brush_tests tests/test_editor_scatter_brush.cpp)
        target_link_libraries(dve_editor_scatter_brush_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_scatter_brush_tests COMMAND dve_editor_scatter_brush_tests)
        add_executable(dve_editor_scatter_settings_tests tests/test_editor_scatter_settings.cpp)
        target_link_libraries(dve_editor_scatter_settings_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_scatter_settings_tests COMMAND dve_editor_scatter_settings_tests)
        add_executable(dve_editor_chrome_fit_tests tests/test_editor_chrome_fit.cpp)
        target_link_libraries(dve_editor_chrome_fit_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_chrome_fit_tests COMMAND dve_editor_chrome_fit_tests)
        add_executable(dve_editor_layout_overlap_tests tests/test_editor_layout_overlap.cpp)
        target_link_libraries(dve_editor_layout_overlap_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_layout_overlap_tests COMMAND dve_editor_layout_overlap_tests)
        add_executable(dve_editor_audio_tests tests/test_editor_audio.cpp)
        target_link_libraries(dve_editor_audio_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_audio_tests COMMAND dve_editor_audio_tests)
        add_executable(dve_editor_chiptune_tests tests/test_editor_chiptune_v217.cpp)
        target_link_libraries(dve_editor_chiptune_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_chiptune_tests COMMAND dve_editor_chiptune_tests)
        add_executable(dve_editor_render3d_diagnostics_v223_tests tests/test_editor_render3d_diagnostics_v223.cpp)
        target_link_libraries(dve_editor_render3d_diagnostics_v223_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_render3d_diagnostics_v223_tests COMMAND dve_editor_render3d_diagnostics_v223_tests)
        add_executable(dve_editor_voxel_material_policy_v224_tests tests/test_editor_voxel_material_policy_v224.cpp)
        target_link_libraries(dve_editor_voxel_material_policy_v224_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_voxel_material_policy_v224_tests COMMAND dve_editor_voxel_material_policy_v224_tests)
        add_executable(dve_editor_sprite_pixel_rig_v222_tests tests/test_editor_sprite_pixel_rig_v222.cpp)
        target_link_libraries(dve_editor_sprite_pixel_rig_v222_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_sprite_pixel_rig_v222_tests COMMAND dve_editor_sprite_pixel_rig_v222_tests)
        add_executable(dve_editor_sprite_level_v218_tests tests/test_editor_sprite_level_v218.cpp)
        target_link_libraries(dve_editor_sprite_level_v218_tests PRIVATE dve::editor)
        target_compile_definitions(dve_editor_sprite_level_v218_tests PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_editor_sprite_level_v218_tests COMMAND dve_editor_sprite_level_v218_tests)
        add_executable(dve_editor_sprite_diagnostics_tile_world_v219_tests
            tests/test_editor_sprite_diagnostics_tile_world_v219.cpp)
        target_link_libraries(dve_editor_sprite_diagnostics_tile_world_v219_tests PRIVATE dve::editor)
        target_compile_definitions(dve_editor_sprite_diagnostics_tile_world_v219_tests
            PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_editor_sprite_diagnostics_tile_world_v219_tests
            COMMAND dve_editor_sprite_diagnostics_tile_world_v219_tests)
        add_executable(dve_editor_audio_event_tests tests/test_editor_audio_event.cpp)
        target_link_libraries(dve_editor_audio_event_tests PRIVATE dve::editor)
        add_test(NAME dve_editor_audio_event_tests COMMAND dve_editor_audio_event_tests)
        if(TARGET dve_native_editor_x11)
            find_program(DVE_XVFB_RUN xvfb-run)
            if(DVE_XVFB_RUN)
                add_test(NAME dve_native_editor_smoke
                    COMMAND ${DVE_XVFB_RUN} -a $<TARGET_FILE:dve_native_editor_x11>
                        --smoke --screenshot ${CMAKE_BINARY_DIR}/native_editor_smoke.ppm)
            endif()
        endif()
    endif()
endif()

if(DVE_BUILD_BENCHMARK)
    if(DVE_BUILD_AUDIO_SYNTH)
        add_executable(dve_audio_synth_bench apps/audio_synth_bench.cpp)
        target_link_libraries(dve_audio_synth_bench PRIVATE dve::audio_synth)
        add_executable(dve_audio_synth_typical_bench apps/audio_synth_typical_bench.cpp)
        target_link_libraries(dve_audio_synth_typical_bench PRIVATE dve::audio_synth)
        add_executable(dve_audio_synth_sample_granular_bench apps/audio_synth_sample_granular_bench.cpp)
        target_link_libraries(dve_audio_synth_sample_granular_bench PRIVATE dve::audio_synth)
        add_executable(dve_physical_preset_audit apps/physical_preset_audit.cpp)
        target_link_libraries(dve_physical_preset_audit PRIVATE dve::audio_synth)
        add_executable(dve_physical_preset_showcase apps/physical_preset_showcase.cpp)
        target_link_libraries(dve_physical_preset_showcase PRIVATE dve::audio_synth)
        add_executable(dve_hybrid_synth_demo apps/hybrid_synth_demo.cpp)
        target_link_libraries(dve_hybrid_synth_demo PRIVATE dve::audio_synth)
        add_executable(dve_sample_granular_synth_demo apps/sample_granular_synth_demo.cpp)
        target_link_libraries(dve_sample_granular_synth_demo PRIVATE dve::audio_synth)
        add_executable(dve_spectral_synth_demo apps/spectral_synth_demo.cpp)
        target_link_libraries(dve_spectral_synth_demo PRIVATE dve::audio_synth)
        add_executable(dve_audio_runtime_bench apps/audio_runtime_bench.cpp)
        target_link_libraries(dve_audio_runtime_bench PRIVATE dve::audio_synth)
        add_executable(dve_audio_stream_bench apps/audio_stream_bench.cpp)
        target_link_libraries(dve_audio_stream_bench PRIVATE dve::audio_synth)
    endif()

    add_executable(dve_bench apps/voxel_bench.cpp)
    target_link_libraries(dve_bench PRIVATE dve::core)
    if(DVE_ENABLE_CPU_HAIR)
        add_executable(dve_cpu_hair_bench apps/cpu_hair_bench.cpp)
        target_link_libraries(dve_cpu_hair_bench PRIVATE dve::core)
        if(DVE_BUILD_RHI)
            add_executable(dve_cpu_hair_render_bench apps/cpu_hair_render_bench.cpp)
            target_link_libraries(dve_cpu_hair_render_bench PRIVATE dve::render_bridge)
        endif()
    endif()

    add_executable(dve_incremental_demo apps/incremental_split_demo.cpp)
    add_executable(dve_adversarial_bench apps/adversarial_bench.cpp)
    add_executable(dve_player_query_bench apps/player_query_bench.cpp)
    add_executable(dve_fragment_bench apps/fragment_bench.cpp)
    add_executable(dve_collapse_bench apps/collapse_bench.cpp)
    add_executable(dve_primary_trace_bench apps/primary_trace_bench.cpp)
    add_executable(dve_asset_cooker_bench apps/asset_cooker_bench.cpp)
    add_executable(dve_runtime_scene_bench apps/runtime_scene_bench.cpp)
    add_executable(dve_runtime_scene_scale_bench apps/runtime_scene_scale_bench.cpp)
    add_executable(dve_runtime_scene_authored_bench apps/runtime_scene_authored_bench.cpp)
    add_executable(dve_runtime_brickmap_publication_bench apps/runtime_brickmap_publication_bench.cpp)
    if(DVE_BUILD_EDITOR)
        add_executable(dve_editor_interaction_bench apps/editor_interaction_bench.cpp)
        target_link_libraries(dve_editor_interaction_bench PRIVATE dve::editor)
        add_executable(dve_editor_menu_bench apps/editor_menu_bench.cpp)
        target_link_libraries(dve_editor_menu_bench PRIVATE dve::editor)
        add_executable(dve_editor_spatial_bench apps/editor_spatial_bench.cpp)
        target_link_libraries(dve_editor_spatial_bench PRIVATE dve::editor)
        add_executable(dve_editor_scene_bench apps/editor_scene_bench.cpp)
        target_link_libraries(dve_editor_scene_bench PRIVATE dve::editor)
    endif()
    target_link_libraries(dve_adversarial_bench PRIVATE dve::core)
    target_link_libraries(dve_player_query_bench PRIVATE dve::core)
    target_link_libraries(dve_fragment_bench PRIVATE dve::core)
    target_link_libraries(dve_collapse_bench PRIVATE dve::core)
    target_link_libraries(dve_primary_trace_bench PRIVATE dve::core)
    target_link_libraries(dve_asset_cooker_bench PRIVATE dve::asset_pipeline)
    target_link_libraries(dve_runtime_scene_bench PRIVATE dve::core)
    target_link_libraries(dve_runtime_scene_scale_bench PRIVATE dve::core)
    target_link_libraries(dve_runtime_scene_authored_bench PRIVATE dve::core)
    target_link_libraries(dve_runtime_brickmap_publication_bench PRIVATE dve::core)
    target_compile_definitions(dve_runtime_scene_bench PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_definitions(dve_runtime_scene_scale_bench PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_definitions(dve_runtime_scene_authored_bench PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(dve_incremental_demo PRIVATE dve::core)

    if(DVE_BUILD_TESTS)
        add_test(NAME dve_incremental_demo COMMAND dve_incremental_demo)
    endif()
endif()


if(DVE_BUILD_TESTS AND DVE_BUILD_RHI)
    add_executable(dve_material_authoring_tests tests/test_material_authoring.cpp)
    target_link_libraries(dve_material_authoring_tests PRIVATE dve::core)
    add_test(NAME dve_material_authoring_tests COMMAND dve_material_authoring_tests)

    add_executable(dve_nurbs_trimming_tests tests/test_nurbs_trimming.cpp)
    target_link_libraries(dve_nurbs_trimming_tests PRIVATE dve::core)
    add_test(NAME dve_nurbs_trimming_tests COMMAND dve_nurbs_trimming_tests)

    add_executable(dve_material_mapping_tests tests/test_material_mapping.cpp)
    target_link_libraries(dve_material_mapping_tests PRIVATE dve::core)
    add_test(NAME dve_material_mapping_tests COMMAND dve_material_mapping_tests)

    add_executable(dve_dashr_surface_tests tests/test_dashr_surface.cpp)
    target_link_libraries(dve_dashr_surface_tests PRIVATE dve::core)
    add_test(NAME dve_dashr_surface_tests COMMAND dve_dashr_surface_tests)

    add_executable(dve_dashr_seam_map_tests tests/test_dashr_seam_map.cpp)
    target_link_libraries(dve_dashr_seam_map_tests PRIVATE dve::core)
    add_test(NAME dve_dashr_seam_map_tests COMMAND dve_dashr_seam_map_tests)

    add_executable(dve_material_layers_tests tests/test_material_layers.cpp)
    target_link_libraries(dve_material_layers_tests PRIVATE dve::core)
    add_test(NAME dve_material_layers_tests COMMAND dve_material_layers_tests)

    add_executable(dve_destruction_material_tests tests/test_destruction_material.cpp)
    target_link_libraries(dve_destruction_material_tests PRIVATE dve::core)
    add_test(NAME dve_destruction_material_tests COMMAND dve_destruction_material_tests)

    add_executable(dve_material_decal_tests tests/test_material_decal.cpp)
    target_link_libraries(dve_material_decal_tests PRIVATE dve::core)
    add_test(NAME dve_material_decal_tests COMMAND dve_material_decal_tests)

    add_executable(dve_material_displacement_tests tests/test_material_displacement.cpp)
    target_link_libraries(dve_material_displacement_tests PRIVATE dve::core)
    add_test(NAME dve_material_displacement_tests COMMAND dve_material_displacement_tests)

    add_executable(dve_procedural_noise_tests tests/test_procedural_noise.cpp)
    target_link_libraries(dve_procedural_noise_tests PRIVATE dve::core)
    add_test(NAME dve_procedural_noise_tests COMMAND dve_procedural_noise_tests)

    add_executable(dve_environment_lighting_tests tests/test_environment_lighting.cpp)
    target_link_libraries(dve_environment_lighting_tests PRIVATE dve::core)
    add_test(NAME dve_environment_lighting_tests COMMAND dve_environment_lighting_tests)
    add_executable(dve_spherical_harmonic_exponentials_tests tests/test_spherical_harmonic_exponentials.cpp)
    target_link_libraries(dve_spherical_harmonic_exponentials_tests PRIVATE dve::core)
    add_test(NAME dve_spherical_harmonic_exponentials_tests COMMAND dve_spherical_harmonic_exponentials_tests)
    # Explicit opt-in diagnostic, not a CI performance or visual-fidelity assertion.
    # Emits CSV to stdout and scene-level summaries to stderr.
    add_executable(dve_she_quality_benchmark tools/she_quality_benchmark.cpp)
    target_link_libraries(dve_she_quality_benchmark PRIVATE dve::core)
    add_executable(dve_v2292_lighting_rendering_fixes_tests tests/test_lighting_rendering_fixes_v2292.cpp)
    target_link_libraries(dve_v2292_lighting_rendering_fixes_tests PRIVATE dve::render_bridge)
    target_compile_definitions(dve_v2292_lighting_rendering_fixes_tests PRIVATE
        DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME dve_v2292_lighting_rendering_fixes_tests COMMAND dve_v2292_lighting_rendering_fixes_tests)
    add_executable(dve_v2293_shader_gi_fixes_tests tests/test_shader_gi_fixes_v2293.cpp)
    target_link_libraries(dve_v2293_shader_gi_fixes_tests PRIVATE dve::render_bridge)
    target_compile_definitions(dve_v2293_shader_gi_fixes_tests PRIVATE
        DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME dve_v2293_shader_gi_fixes_tests COMMAND dve_v2293_shader_gi_fixes_tests)
    add_executable(dve_v2294_shadow_ui_fixes_tests tests/test_shadow_ui_fixes_v2294.cpp)
    target_link_libraries(dve_v2294_shadow_ui_fixes_tests PRIVATE dve::render_bridge)
    target_compile_definitions(dve_v2294_shadow_ui_fixes_tests PRIVATE
        DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME dve_v2294_shadow_ui_fixes_tests COMMAND dve_v2294_shadow_ui_fixes_tests)
    add_executable(dve_polygon_geometry_tests tests/test_polygon_geometry.cpp)
    target_link_libraries(dve_polygon_geometry_tests PRIVATE dve::core dve::render_bridge dve::rhi)
    add_test(NAME dve_polygon_geometry_tests COMMAND dve_polygon_geometry_tests)
    add_executable(dve_polygon_rendering_tests tests/test_polygon_rendering.cpp)
    target_link_libraries(dve_polygon_rendering_tests PRIVATE dve::core dve::render_bridge dve::rhi)
    add_test(NAME dve_polygon_rendering_tests COMMAND dve_polygon_rendering_tests)
    add_executable(dve_v192_sprite_rhi_tests tests/test_sprite_rhi_v192.cpp)
    target_link_libraries(dve_v192_sprite_rhi_tests PRIVATE dve::render_bridge)
    target_compile_definitions(dve_v192_sprite_rhi_tests PRIVATE
        DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME dve_v192_sprite_rhi_tests COMMAND dve_v192_sprite_rhi_tests)
    add_executable(dve_v194_sprite_authoring_tests tests/test_sprite_authoring_v194.cpp)
    target_link_libraries(dve_v194_sprite_authoring_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_v194_sprite_authoring_tests COMMAND dve_v194_sprite_authoring_tests)
    add_executable(dve_v204_physics2d_tests tests/test_physics2d_v204.cpp)
    target_link_libraries(dve_v204_physics2d_tests PRIVATE dve::core)
    add_test(NAME dve_v204_physics2d_tests COMMAND dve_v204_physics2d_tests)
    if(TARGET dve_asset_pipeline)
        add_executable(dve_inverse_lod_tests tests/test_inverse_lod.cpp)
        target_link_libraries(dve_inverse_lod_tests PRIVATE dve::asset_pipeline dve::render_bridge)
        add_test(NAME dve_inverse_lod_tests COMMAND dve_inverse_lod_tests)
    endif()
    add_executable(dve_texture_residency_tests tests/test_texture_residency.cpp)
    target_link_libraries(dve_texture_residency_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_texture_residency_tests COMMAND dve_texture_residency_tests)
    add_executable(dve_texture_bc5_tests tests/test_texture_bc5.cpp)
    target_link_libraries(dve_texture_bc5_tests PRIVATE dve::render_bridge dve::rhi)
    add_test(NAME dve_texture_bc5_tests COMMAND dve_texture_bc5_tests)
    add_executable(dve_bc5_shader_mapping_tests tests/test_bc5_shader_mapping.cpp)
    target_link_libraries(dve_bc5_shader_mapping_tests PRIVATE dve::render_bridge dve::rhi)
    add_test(NAME dve_bc5_shader_mapping_tests COMMAND dve_bc5_shader_mapping_tests)
    add_executable(dve_bc5_main_material_binding_tests tests/test_bc5_main_material_binding.cpp)
    target_link_libraries(dve_bc5_main_material_binding_tests PRIVATE dve::render_bridge dve::rhi)
    add_test(NAME dve_bc5_main_material_binding_tests COMMAND dve_bc5_main_material_binding_tests)
    find_program(DVE_BC5_PYTHON_EXECUTABLE NAMES python3 python)
    if(DVE_BC5_PYTHON_EXECUTABLE)
        add_test(NAME dve_bc5_shader_source_contracts
            COMMAND "${DVE_BC5_PYTHON_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_bc5_shader_contract.py")
    endif()

    add_executable(dve_texture_bc5_quality_bench apps/dve_texture_bc5_quality_bench.cpp)
    target_link_libraries(dve_texture_bc5_quality_bench PRIVATE dve::render_bridge)


    add_executable(dve_hybrid_reference_rendering_tests tests/test_hybrid_reference_rendering.cpp)
    target_link_libraries(dve_hybrid_reference_rendering_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_hybrid_reference_rendering_tests COMMAND dve_hybrid_reference_rendering_tests)
    add_executable(dve_shadow_blister_tests tests/test_shadow_blister.cpp)
    target_link_libraries(dve_shadow_blister_tests PRIVATE dve::render_bridge)
    target_compile_definitions(dve_shadow_blister_tests PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME dve_shadow_blister_tests COMMAND dve_shadow_blister_tests)
    add_executable(dve_rc_spwi_tests tests/test_radiance_cascades_spwi.cpp)
    target_link_libraries(dve_rc_spwi_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_rc_spwi_tests COMMAND dve_rc_spwi_tests)
    add_executable(dve_caustic_photons_tests tests/test_caustic_photons.cpp)
    target_link_libraries(dve_caustic_photons_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_caustic_photons_tests COMMAND dve_caustic_photons_tests)
    add_executable(dve_caustic_map_tests tests/test_caustic_map.cpp)
    target_link_libraries(dve_caustic_map_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_caustic_map_tests COMMAND dve_caustic_map_tests)
    add_executable(dve_r3v_tests tests/test_r3v.cpp)
    target_link_libraries(dve_r3v_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_r3v_tests COMMAND dve_r3v_tests)
    add_executable(dve_spectral_thin_film_tests tests/test_spectral_thin_film.cpp)
    target_link_libraries(dve_spectral_thin_film_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_spectral_thin_film_tests COMMAND dve_spectral_thin_film_tests)
    add_executable(dve_caustics_review_tests tests/test_caustics_review.cpp)
    target_link_libraries(dve_caustics_review_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_caustics_review_tests COMMAND dve_caustics_review_tests)
    add_executable(dve_ambient_occlusion_tests tests/test_ambient_occlusion.cpp)
    target_link_libraries(dve_ambient_occlusion_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_ambient_occlusion_tests COMMAND dve_ambient_occlusion_tests)
    add_executable(dve_cornell_material_preview apps/cornell_material_preview.cpp)
    target_link_libraries(dve_cornell_material_preview PRIVATE dve::render_bridge)
    add_test(NAME dve_cornell_material_smoke COMMAND dve_cornell_material_preview
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/data/cornell_glass_lights.scene"
        "${CMAKE_CURRENT_BINARY_DIR}/cornell_glass_material.ppm" 32 2 glass)
    add_executable(dve_material_transport_tests tests/test_material_transport.cpp)
    target_link_libraries(dve_material_transport_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_material_transport_tests COMMAND dve_material_transport_tests)
    add_executable(dve_image_denoiser_tests tests/test_image_denoiser.cpp)
    target_link_libraries(dve_image_denoiser_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_image_denoiser_tests COMMAND dve_image_denoiser_tests)
    if(TARGET dve_rhi_vulkan)
        add_executable(dve_vulkan_oidn_interop_tests tests/test_vulkan_oidn_interop.cpp)
        target_link_libraries(dve_vulkan_oidn_interop_tests PRIVATE dve::render_bridge dve::rhi_vulkan)
        add_test(NAME dve_vulkan_oidn_interop_tests COMMAND dve_vulkan_oidn_interop_tests)
        if(DVE_ENABLE_VFX_PARTICLES)
            add_executable(dve_vfx_gpu_executor_tests tests/test_vfx_gpu_executor.cpp)
            target_link_libraries(dve_vfx_gpu_executor_tests PRIVATE dve::render_bridge dve::rhi_vulkan)
            target_compile_definitions(dve_vfx_gpu_executor_tests PRIVATE
                DVE_VFX_GPU_SPV_PATH="${CMAKE_CURRENT_BINARY_DIR}/vfx_particle_step_cs.spv")
            if(_dve_dxc_spirv)
                add_custom_command(
                    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/vfx_particle_step_cs.spv"
                    COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -T cs_6_0 -E main
                        -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
                        -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vfx_particle_step_cs.hlsl"
                        -Fo "${CMAKE_CURRENT_BINARY_DIR}/vfx_particle_step_cs.spv"
                    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vfx_particle_step_cs.hlsl"
                            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/live_bindings.hlsli"
                    VERBATIM)
                add_custom_target(dve_vfx_gpu_shader DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/vfx_particle_step_cs.spv")
                add_dependencies(dve_vfx_gpu_executor_tests dve_vfx_gpu_shader)
            endif()
            add_test(NAME dve_vfx_gpu_executor_tests COMMAND dve_vfx_gpu_executor_tests)
        endif()
        add_executable(dve_openpbr_restir_gpu_executor_tests tests/test_openpbr_restir_gpu_executor.cpp)
        target_link_libraries(dve_openpbr_restir_gpu_executor_tests PRIVATE dve::render_bridge dve::rhi_vulkan)
        target_compile_definitions(dve_openpbr_restir_gpu_executor_tests PRIVATE
            DVE_OPENPBR_RESTIR_SPV_PATH="${CMAKE_CURRENT_BINARY_DIR}/openpbr_restir_shade_cs.spv")
        add_executable(dve_water_whitewater_gpu_executor_tests tests/test_water_whitewater_gpu_executor.cpp)
        target_link_libraries(dve_water_whitewater_gpu_executor_tests PRIVATE dve::render_bridge dve::rhi_vulkan)
        target_compile_definitions(dve_water_whitewater_gpu_executor_tests PRIVATE
            DVE_WHITEWATER_FX_SPV_PATH="${CMAKE_CURRENT_BINARY_DIR}/water_whitewater_fx_cs.spv")
        add_executable(dve_terrain_erosion_gpu_tests tests/test_terrain_erosion_gpu.cpp)
        target_link_libraries(dve_terrain_erosion_gpu_tests PRIVATE dve::render_bridge dve::rhi_vulkan)
        target_compile_definitions(dve_terrain_erosion_gpu_tests PRIVATE
            DVE_TERRAIN_EROSION_SPV_PATH="${CMAKE_CURRENT_BINARY_DIR}/terrain_erosion_cs.spv")
        add_executable(dve_xpbd_cloth_gpu_tests tests/test_xpbd_cloth_gpu.cpp)
        target_link_libraries(dve_xpbd_cloth_gpu_tests PRIVATE dve::render_bridge dve::rhi_vulkan)
        target_compile_definitions(dve_xpbd_cloth_gpu_tests PRIVATE
            DVE_XPBD_CLOTH_SPV_PATH="${CMAKE_CURRENT_BINARY_DIR}/xpbd_cloth_step_cs.spv")
        add_executable(dve_grid_fluid_gpu_tests tests/test_grid_fluid_gpu.cpp)
        target_link_libraries(dve_grid_fluid_gpu_tests PRIVATE dve::render_bridge dve::rhi_vulkan)
        target_compile_definitions(dve_grid_fluid_gpu_tests PRIVATE
            DVE_GRID_FLUID_SPV_PATH="${CMAKE_CURRENT_BINARY_DIR}/grid_fluid_step_cs.spv")
        add_executable(dve_hair_strand_gpu_tests tests/test_hair_strand_gpu.cpp)
        target_link_libraries(dve_hair_strand_gpu_tests PRIVATE dve::render_bridge dve::rhi_vulkan)
        target_compile_definitions(dve_hair_strand_gpu_tests PRIVATE
            DVE_HAIR_STRAND_SPV_PATH="${CMAKE_CURRENT_BINARY_DIR}/hair_strand_step_cs.spv")
        add_executable(dve_bspline_cloth_gpu_tests tests/test_bspline_cloth_gpu.cpp)
        target_link_libraries(dve_bspline_cloth_gpu_tests PRIVATE dve::render_bridge dve::rhi_vulkan)
        target_compile_definitions(dve_bspline_cloth_gpu_tests PRIVATE
            DVE_BSPLINE_CLOTH_SPV_PATH="${CMAKE_CURRENT_BINARY_DIR}/bspline_cloth_eval_cs.spv")
        add_executable(dve_rigid_debris_gpu_tests tests/test_rigid_debris_gpu.cpp)
        target_link_libraries(dve_rigid_debris_gpu_tests PRIVATE dve::render_bridge dve::rhi_vulkan)
        target_compile_definitions(dve_rigid_debris_gpu_tests PRIVATE
            DVE_RIGID_DEBRIS_SPV_PATH="${CMAKE_CURRENT_BINARY_DIR}/rigid_debris_step_cs.spv")
        add_executable(dve_deformable_ground_gpu_tests tests/test_deformable_ground_gpu.cpp)
        target_link_libraries(dve_deformable_ground_gpu_tests PRIVATE dve::render_bridge dve::rhi_vulkan)
        target_compile_definitions(dve_deformable_ground_gpu_tests PRIVATE
            DVE_DEFORMABLE_GROUND_SPV_PATH="${CMAKE_CURRENT_BINARY_DIR}/deformable_ground_cs.spv")
        if(_dve_dxc_spirv)
            add_custom_command(
                OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/openpbr_restir_shade_cs.spv"
                COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout -T cs_6_0 -E main
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/openpbr_restir_shade_cs.hlsl"
                    -Fo "${CMAKE_CURRENT_BINARY_DIR}/openpbr_restir_shade_cs.spv"
                DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/openpbr_restir_shade_cs.hlsl"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/live_bindings.hlsli"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/openpbr_surface.hlsli"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/restir_path_tracer.hlsli"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/surface_fractal_dither.hlsli"
                VERBATIM)
            add_custom_command(
                OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/water_whitewater_fx_cs.spv"
                COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout -T cs_6_0 -E main
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_whitewater_fx_cs.hlsl"
                    -Fo "${CMAKE_CURRENT_BINARY_DIR}/water_whitewater_fx_cs.spv"
                DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_whitewater_fx_cs.hlsl"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/live_bindings.hlsli"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/water_whitewater.hlsli"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/stylized_fx_recipes.hlsli"
                VERBATIM)
            add_custom_command(
                OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/terrain_erosion_cs.spv"
                COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout -T cs_6_0 -E main
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_erosion_cs.hlsl"
                    -Fo "${CMAKE_CURRENT_BINARY_DIR}/terrain_erosion_cs.spv"
                DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/terrain_erosion_cs.hlsl"
                VERBATIM)
            add_custom_command(
                OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/xpbd_cloth_step_cs.spv"
                COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout -T cs_6_0 -E main
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/xpbd_cloth_step_cs.hlsl"
                    -Fo "${CMAKE_CURRENT_BINARY_DIR}/xpbd_cloth_step_cs.spv"
                DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/xpbd_cloth_step_cs.hlsl"
                VERBATIM)
            add_custom_command(
                OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/grid_fluid_step_cs.spv"
                COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout -T cs_6_0 -E main
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/grid_fluid_step_cs.hlsl"
                    -Fo "${CMAKE_CURRENT_BINARY_DIR}/grid_fluid_step_cs.spv"
                DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/grid_fluid_step_cs.hlsl"
                VERBATIM)
            add_custom_command(
                OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/hair_strand_step_cs.spv"
                COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout -T cs_6_0 -E main
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/hair_strand_step_cs.hlsl"
                    -Fo "${CMAKE_CURRENT_BINARY_DIR}/hair_strand_step_cs.spv"
                DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/hair_strand_step_cs.hlsl"
                VERBATIM)
            add_custom_command(
                OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bspline_cloth_eval_cs.spv"
                COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout -T cs_6_0 -E main
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/bspline_cloth_eval_cs.hlsl"
                    -Fo "${CMAKE_CURRENT_BINARY_DIR}/bspline_cloth_eval_cs.spv"
                DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/bspline_cloth_eval_cs.hlsl"
                VERBATIM)
            add_custom_command(
                OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/rigid_debris_step_cs.spv"
                COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout -T cs_6_0 -E main
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/rigid_debris_step_cs.hlsl"
                    -Fo "${CMAKE_CURRENT_BINARY_DIR}/rigid_debris_step_cs.spv"
                DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/rigid_debris_step_cs.hlsl"
                VERBATIM)
            add_custom_command(
                OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/deformable_ground_cs.spv"
                COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.2 -fvk-use-dx-layout -T cs_6_0 -E main
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/deformable_ground_cs.hlsl"
                    -Fo "${CMAKE_CURRENT_BINARY_DIR}/deformable_ground_cs.spv"
                DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/deformable_ground_cs.hlsl"
                VERBATIM)
            add_custom_target(dve_wave5_gpu_shaders DEPENDS
                "${CMAKE_CURRENT_BINARY_DIR}/openpbr_restir_shade_cs.spv"
                "${CMAKE_CURRENT_BINARY_DIR}/water_whitewater_fx_cs.spv"
                "${CMAKE_CURRENT_BINARY_DIR}/terrain_erosion_cs.spv"
                "${CMAKE_CURRENT_BINARY_DIR}/xpbd_cloth_step_cs.spv"
                "${CMAKE_CURRENT_BINARY_DIR}/grid_fluid_step_cs.spv"
                "${CMAKE_CURRENT_BINARY_DIR}/hair_strand_step_cs.spv"
                "${CMAKE_CURRENT_BINARY_DIR}/bspline_cloth_eval_cs.spv"
                "${CMAKE_CURRENT_BINARY_DIR}/rigid_debris_step_cs.spv"
                "${CMAKE_CURRENT_BINARY_DIR}/deformable_ground_cs.spv")
            add_dependencies(dve_openpbr_restir_gpu_executor_tests dve_wave5_gpu_shaders)
            add_dependencies(dve_water_whitewater_gpu_executor_tests dve_wave5_gpu_shaders)
            add_dependencies(dve_terrain_erosion_gpu_tests dve_wave5_gpu_shaders)
            add_dependencies(dve_xpbd_cloth_gpu_tests dve_wave5_gpu_shaders)
            add_dependencies(dve_grid_fluid_gpu_tests dve_wave5_gpu_shaders)
            add_dependencies(dve_hair_strand_gpu_tests dve_wave5_gpu_shaders)
            add_dependencies(dve_bspline_cloth_gpu_tests dve_wave5_gpu_shaders)
            add_dependencies(dve_rigid_debris_gpu_tests dve_wave5_gpu_shaders)
            add_dependencies(dve_deformable_ground_gpu_tests dve_wave5_gpu_shaders)
        endif()
        add_test(NAME dve_openpbr_restir_gpu_executor_tests COMMAND dve_openpbr_restir_gpu_executor_tests)
        add_test(NAME dve_water_whitewater_gpu_executor_tests COMMAND dve_water_whitewater_gpu_executor_tests)
        add_test(NAME dve_terrain_erosion_gpu_tests COMMAND dve_terrain_erosion_gpu_tests)
        add_test(NAME dve_xpbd_cloth_gpu_tests COMMAND dve_xpbd_cloth_gpu_tests)
        add_test(NAME dve_grid_fluid_gpu_tests COMMAND dve_grid_fluid_gpu_tests)
        add_test(NAME dve_hair_strand_gpu_tests COMMAND dve_hair_strand_gpu_tests)
        add_test(NAME dve_bspline_cloth_gpu_tests COMMAND dve_bspline_cloth_gpu_tests)
        add_test(NAME dve_rigid_debris_gpu_tests COMMAND dve_rigid_debris_gpu_tests)
        add_test(NAME dve_deformable_ground_gpu_tests COMMAND dve_deformable_ground_gpu_tests)
        if(DVE_ENABLE_VFX_PARTICLES)
            add_executable(dve_wave5_soak_validation_tests tests/test_wave5_soak_validation.cpp)
            target_link_libraries(dve_wave5_soak_validation_tests PRIVATE dve::render_bridge dve::rhi_vulkan)
            target_compile_definitions(dve_wave5_soak_validation_tests PRIVATE
                DVE_OPENPBR_RESTIR_SPV_PATH="${CMAKE_CURRENT_BINARY_DIR}/openpbr_restir_shade_cs.spv"
                DVE_WHITEWATER_FX_SPV_PATH="${CMAKE_CURRENT_BINARY_DIR}/water_whitewater_fx_cs.spv"
                DVE_VFX_GPU_SPV_PATH="${CMAKE_CURRENT_BINARY_DIR}/vfx_particle_step_cs.spv")
            if(_dve_dxc_spirv)
                add_dependencies(dve_wave5_soak_validation_tests dve_wave5_gpu_shaders dve_vfx_gpu_shader)
            endif()
            add_test(NAME dve_wave5_soak_validation_tests COMMAND dve_wave5_soak_validation_tests)
        endif()
        add_executable(dve_gpu_parity_suite_tests tests/test_gpu_parity_suite.cpp)
        target_link_libraries(dve_gpu_parity_suite_tests PRIVATE dve::core dve::render_bridge dve::rhi_vulkan)
        target_compile_definitions(dve_gpu_parity_suite_tests PRIVATE
            DVE_NNTC_EVAL_SPV_PATH="${CMAKE_CURRENT_BINARY_DIR}/nntc_decode_eval_cs.spv"
            DVE_IMPOSTOR_EVAL_SPV_PATH="${CMAKE_CURRENT_BINARY_DIR}/octahedral_impostor_eval_cs.spv")
        if(_dve_dxc_spirv)
            add_custom_command(
                OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/nntc_decode_eval_cs.spv"
                COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -T cs_6_0 -E main
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/nntc_decode_eval_cs.hlsl"
                    -Fo "${CMAKE_CURRENT_BINARY_DIR}/nntc_decode_eval_cs.spv"
                DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/nntc_decode_eval_cs.hlsl"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/nntc_decode.hlsli"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/live_bindings.hlsli"
                VERBATIM)
            add_custom_command(
                OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/octahedral_impostor_eval_cs.spv"
                COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -T cs_6_0 -E main
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
                    -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/octahedral_impostor_eval_cs.hlsl"
                    -Fo "${CMAKE_CURRENT_BINARY_DIR}/octahedral_impostor_eval_cs.spv"
                DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/octahedral_impostor_eval_cs.hlsl"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/octahedral_impostor.hlsli"
                        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/live_bindings.hlsli"
                VERBATIM)
            add_custom_target(dve_fork_eval_shaders DEPENDS
                "${CMAKE_CURRENT_BINARY_DIR}/nntc_decode_eval_cs.spv"
                "${CMAKE_CURRENT_BINARY_DIR}/octahedral_impostor_eval_cs.spv")
            add_dependencies(dve_gpu_parity_suite_tests dve_fork_eval_shaders)
        endif()
        add_test(NAME dve_gpu_parity_suite_tests COMMAND dve_gpu_parity_suite_tests)
    endif()
    add_executable(dve_octahedral_impostor_tests tests/test_octahedral_impostor.cpp)
    target_link_libraries(dve_octahedral_impostor_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_octahedral_impostor_tests COMMAND dve_octahedral_impostor_tests)
    add_executable(dve_spatiotemporal_noise_tests tests/test_spatiotemporal_noise.cpp)
    target_link_libraries(dve_spatiotemporal_noise_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_spatiotemporal_noise_tests COMMAND dve_spatiotemporal_noise_tests)
    add_executable(dve_wf1_wavelet_env_tests tests/test_wf1_wavelet_env.cpp)
    target_link_libraries(dve_wf1_wavelet_env_tests PRIVATE dve::core)
    add_test(NAME dve_wf1_wavelet_env_tests COMMAND dve_wf1_wavelet_env_tests)
    add_executable(dve_scene_lighting_tests tests/test_scene_lighting.cpp)
    target_link_libraries(dve_scene_lighting_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_scene_lighting_tests COMMAND dve_scene_lighting_tests)
    add_executable(dve_ux1_lighting_options_tests tests/test_ux1_lighting_options.cpp)
    target_link_libraries(dve_ux1_lighting_options_tests PRIVATE dve::core)
    add_test(NAME dve_ux1_lighting_options_tests COMMAND dve_ux1_lighting_options_tests)
    add_executable(dve_li1_regional_importance_tests tests/test_li1_regional_importance.cpp)
    target_link_libraries(dve_li1_regional_importance_tests PRIVATE dve::core)
    add_test(NAME dve_li1_regional_importance_tests COMMAND dve_li1_regional_importance_tests)
    add_executable(dve_specular_shading_tests tests/test_specular_shading.cpp)
    target_link_libraries(dve_specular_shading_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_specular_shading_tests COMMAND dve_specular_shading_tests)
    add_executable(dve_cpu_fog_quality_tests tests/test_cpu_fog_quality.cpp)
    target_link_libraries(dve_cpu_fog_quality_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_cpu_fog_quality_tests COMMAND dve_cpu_fog_quality_tests)
    add_executable(dve_cpu_surface_detail_tests tests/test_cpu_surface_detail.cpp)
    target_link_libraries(dve_cpu_surface_detail_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_cpu_surface_detail_tests COMMAND dve_cpu_surface_detail_tests)
    add_executable(dve_cpu_fog_tests tests/test_cpu_fog.cpp)
    target_link_libraries(dve_cpu_fog_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_cpu_fog_tests COMMAND dve_cpu_fog_tests)

    add_executable(dve_render_passes_tests tests/test_render_passes.cpp)
    target_link_libraries(dve_render_passes_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_render_passes_tests COMMAND dve_render_passes_tests)
    add_executable(dve_voxel_textures_tests tests/test_voxel_textures.cpp)
    target_link_libraries(dve_voxel_textures_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_voxel_textures_tests COMMAND dve_voxel_textures_tests)
    add_executable(dve_triplanar_displacement_tests tests/test_triplanar_displacement.cpp)
    target_link_libraries(dve_triplanar_displacement_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_triplanar_displacement_tests COMMAND dve_triplanar_displacement_tests)
    add_executable(dve_solid_textures_tests tests/test_solid_textures.cpp)
    target_link_libraries(dve_solid_textures_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_solid_textures_tests COMMAND dve_solid_textures_tests)
    add_executable(dve_layer_rules_tests tests/test_layer_rules.cpp)
    target_link_libraries(dve_layer_rules_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_layer_rules_tests COMMAND dve_layer_rules_tests)
    add_executable(dve_weathering_damage_tests tests/test_weathering_damage.cpp)
    target_link_libraries(dve_weathering_damage_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_weathering_damage_tests COMMAND dve_weathering_damage_tests)
    add_executable(dve_atmosphere_tests tests/test_atmosphere.cpp)
    target_link_libraries(dve_atmosphere_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_atmosphere_tests COMMAND dve_atmosphere_tests)
    add_executable(dve_volumetric_fog_tests tests/test_volumetric_fog.cpp)
    target_link_libraries(dve_volumetric_fog_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_volumetric_fog_tests COMMAND dve_volumetric_fog_tests)
    if(TARGET dve_asset_pipeline)
        add_executable(dve_voxel_normal_maps_tests tests/test_voxel_normal_maps.cpp)
        target_link_libraries(dve_voxel_normal_maps_tests PRIVATE dve::render_bridge dve::asset_pipeline)
        add_test(NAME dve_voxel_normal_maps_tests COMMAND dve_voxel_normal_maps_tests)
    endif()
    add_executable(dve_ambient_occlusion_gpu_tests tests/test_ambient_occlusion_gpu.cpp)
    target_link_libraries(dve_ambient_occlusion_gpu_tests PRIVATE dve::render_bridge)
    target_compile_definitions(dve_ambient_occlusion_gpu_tests PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    if(TARGET dve_rhi_vulkan)
        target_link_libraries(dve_ambient_occlusion_gpu_tests PRIVATE dve::rhi_vulkan)
        target_compile_definitions(dve_ambient_occlusion_gpu_tests PRIVATE DVE_AO_HAS_VULKAN=1)
    endif()
    add_test(NAME dve_ambient_occlusion_gpu_tests COMMAND dve_ambient_occlusion_gpu_tests)
    add_executable(dve_atmosphere_gpu_tests tests/test_atmosphere_gpu.cpp)
    target_link_libraries(dve_atmosphere_gpu_tests PRIVATE dve::render_bridge)
    target_compile_definitions(dve_atmosphere_gpu_tests PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    if(TARGET dve_rhi_vulkan)
        target_link_libraries(dve_atmosphere_gpu_tests PRIVATE dve::rhi_vulkan)
        target_compile_definitions(dve_atmosphere_gpu_tests PRIVATE DVE_ATMOSPHERE_HAS_VULKAN=1)
    endif()
    if(_dve_dxc_spirv)
        add_custom_command(
            OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/atmosphere_sky_irradiance.spv"
            COMMAND "${DVE_DXC_EXECUTABLE}" -spirv -fspv-target-env=vulkan1.1
                -fvk-b-shift 0 0 -fvk-t-shift 16 0 -fvk-u-shift 32 0
                -T cs_6_0 -E main
                -I "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/atmosphere_sky_irradiance.hlsl"
                -Fo "${CMAKE_CURRENT_BINARY_DIR}/atmosphere_sky_irradiance.spv"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/atmosphere_sky_irradiance.hlsl"
                    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common/atmosphere.hlsli"
            VERBATIM)
        add_custom_target(dve_atmosphere_irradiance_shader DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/atmosphere_sky_irradiance.spv")
        add_dependencies(dve_atmosphere_gpu_tests dve_atmosphere_irradiance_shader)
        target_compile_definitions(dve_atmosphere_gpu_tests PRIVATE
            DVE_ATMOSPHERE_IRRADIANCE_SPV_PATH="${CMAKE_CURRENT_BINARY_DIR}/atmosphere_sky_irradiance.spv")
    endif()
    add_test(NAME dve_atmosphere_gpu_tests COMMAND dve_atmosphere_gpu_tests)
    add_executable(dve_subsurface_translucency_tests tests/test_subsurface_translucency.cpp)
    target_link_libraries(dve_subsurface_translucency_tests PRIVATE dve::render_bridge)
    target_compile_definitions(dve_subsurface_translucency_tests PRIVATE
        DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME dve_subsurface_translucency_tests COMMAND dve_subsurface_translucency_tests)
    add_executable(dve_subsurface_random_walk_tests tests/test_subsurface_random_walk.cpp)
    target_link_libraries(dve_subsurface_random_walk_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_subsurface_random_walk_tests COMMAND dve_subsurface_random_walk_tests)
    add_executable(dve_subsurface_diffusion_tests tests/test_subsurface_diffusion.cpp)
    target_link_libraries(dve_subsurface_diffusion_tests PRIVATE dve::render_bridge)
    target_compile_definitions(dve_subsurface_diffusion_tests PRIVATE
        DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME dve_subsurface_diffusion_tests COMMAND dve_subsurface_diffusion_tests)
    add_executable(dve_bake_subsurface_transmission apps/dve_bake_subsurface_transmission.cpp)
    target_link_libraries(dve_bake_subsurface_transmission PRIVATE dve::render_bridge)
    # The tests use two worker threads; reserve them so ctest -jN leaves cores for the
    # timing-sensitive audio acceptance tests.
    set_tests_properties(dve_rc_spwi_tests PROPERTIES PROCESSORS 2)
    add_executable(dve_rc_gpu_probe_tests tests/test_radiance_cascade_gpu_probes.cpp)
    target_link_libraries(dve_rc_gpu_probe_tests PRIVATE dve::render_bridge)
    if(TARGET dve_rhi_vulkan)
        target_link_libraries(dve_rc_gpu_probe_tests PRIVATE dve::rhi_vulkan)
        target_compile_definitions(dve_rc_gpu_probe_tests PRIVATE DVE_RC_HAS_VULKAN=1)
    endif()
    add_test(NAME dve_rc_gpu_probe_tests COMMAND dve_rc_gpu_probe_tests)
    add_executable(dve_voxel_lighting_plan_tests tests/test_voxel_lighting_plan.cpp)
    target_link_libraries(dve_voxel_lighting_plan_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_voxel_lighting_plan_tests COMMAND dve_voxel_lighting_plan_tests)

    add_executable(dve_light_probe_bake_tests tests/test_light_probe_bake.cpp)
    target_link_libraries(dve_light_probe_bake_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_light_probe_bake_tests COMMAND dve_light_probe_bake_tests)
    add_executable(dve_virtual_shadow_map_tests tests/test_virtual_shadow_map.cpp)
    target_link_libraries(dve_virtual_shadow_map_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_virtual_shadow_map_tests COMMAND dve_virtual_shadow_map_tests)
    add_executable(dve_shadow_volumes_tests tests/test_shadow_volumes.cpp)
    target_link_libraries(dve_shadow_volumes_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_shadow_volumes_tests COMMAND dve_shadow_volumes_tests)
    add_executable(dve_baked_shadows_tests tests/test_baked_shadows.cpp)
    target_link_libraries(dve_baked_shadows_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_baked_shadows_tests COMMAND dve_baked_shadows_tests)
    add_executable(dve_distance_field_tests tests/test_distance_field.cpp)
    target_link_libraries(dve_distance_field_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_distance_field_tests COMMAND dve_distance_field_tests)
    add_executable(dve_object_sdf_tests tests/test_object_sdf.cpp)
    target_link_libraries(dve_object_sdf_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_object_sdf_tests COMMAND dve_object_sdf_tests)
    add_executable(dve_cascaded_shadow_map_tests tests/test_cascaded_shadow_map.cpp)
    target_link_libraries(dve_cascaded_shadow_map_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_cascaded_shadow_map_tests COMMAND dve_cascaded_shadow_map_tests)
    add_executable(dve_bitmask_soft_shadow_tests tests/test_bitmask_soft_shadow.cpp)
    target_link_libraries(dve_bitmask_soft_shadow_tests PRIVATE dve::render_bridge)
    target_compile_definitions(dve_bitmask_soft_shadow_tests PRIVATE DVE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME dve_bitmask_soft_shadow_tests COMMAND dve_bitmask_soft_shadow_tests)

    add_executable(dve_production_environment_lighting_tests tests/test_production_environment_lighting.cpp)
    target_link_libraries(dve_production_environment_lighting_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_production_environment_lighting_tests COMMAND dve_production_environment_lighting_tests)

    add_executable(dve_live_environment_renderer_tests tests/test_live_environment_renderer.cpp)
    target_link_libraries(dve_live_environment_renderer_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_live_environment_renderer_tests COMMAND dve_live_environment_renderer_tests)

    add_executable(dve_dashr_atlas_tests tests/test_dashr_atlas.cpp)
    target_link_libraries(dve_dashr_atlas_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_dashr_atlas_tests COMMAND dve_dashr_atlas_tests)

    add_executable(dve_dashr_shell_tests tests/test_dashr_shell.cpp)
    target_link_libraries(dve_dashr_shell_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_dashr_shell_tests COMMAND dve_dashr_shell_tests)

    add_executable(dve_dashr_live_surface_tests tests/test_dashr_live_surface.cpp)
    target_link_libraries(dve_dashr_live_surface_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_dashr_live_surface_tests COMMAND dve_dashr_live_surface_tests)
    add_executable(dve_shadow_material_table_tests tests/test_shadow_material_table.cpp)
    target_link_libraries(dve_shadow_material_table_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_shadow_material_table_tests COMMAND dve_shadow_material_table_tests)
    add_executable(dve_main_material_table_tests tests/test_main_material_table.cpp)
    target_link_libraries(dve_main_material_table_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_main_material_table_tests COMMAND dve_main_material_table_tests)
    add_executable(dve_shared_material_residency_tests tests/test_shared_material_residency.cpp)
    target_link_libraries(dve_shared_material_residency_tests PRIVATE dve::render_bridge)
    add_test(NAME dve_shared_material_residency_tests COMMAND dve_shared_material_residency_tests)
endif()

# Packaging plan, Phase 3: install() rules, the exported dve CMake package, runtime-dependency
# bundling, CPack (TGZ/DEB; ZIP/NSIS stubs for Windows) and the install/consumer/cpack tests.
# Which optional test groups this configuration builds (dve_test_coverage), required groups
# (DVE_REQUIRE_TEST_GROUPS) and SKIP_RETURN_CODE 77 on every test. The work runs deferred, at the end
# of this file, so it sees every target and test whatever the include order.
include(DveTestCoverage)
include(DveInstall)
include(DveCPack)

# Windows: vcpkg's per-target "applocal" DLL copy is off in the Windows presets (parallel MSBuild
# projects copying the same DLLs into one output folder hit sharing violations). CTest finds the
# vcpkg DLLs through PATH instead; installs and game packages copy them (DveInstall.cmake).
if(WIN32 AND DVE_BUILD_TESTS AND DVE_RUNTIME_DLL_SEARCH_DIRS)
    get_property(_dve_all_tests DIRECTORY "${PROJECT_SOURCE_DIR}" PROPERTY TESTS)
    set(_dve_path_modifications "")
    foreach(_dve_dir IN LISTS DVE_RUNTIME_DLL_SEARCH_DIRS)
        file(TO_NATIVE_PATH "${_dve_dir}" _dve_native_dir)
        list(APPEND _dve_path_modifications "PATH=path_list_prepend:${_dve_native_dir}")
    endforeach()
    foreach(_dve_test IN LISTS _dve_all_tests)
        set_property(TEST "${_dve_test}" APPEND PROPERTY ENVIRONMENT_MODIFICATION ${_dve_path_modifications})
    endforeach()
endif()

# R0/R1: optional region metadata catalog experiment (default OFF).
# Does not replace FlatBrickMap, modify runtime scene loading or touch save formats.
option(DVE_EXPERIMENTAL_REGION_INDEX "Build experimental region catalog and baseline probes" OFF)
if(DVE_EXPERIMENTAL_REGION_INDEX)
    add_library(dve_region_catalog STATIC src/region_catalog.cpp)
    target_include_directories(dve_region_catalog PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_compile_features(dve_region_catalog PUBLIC cxx_std_23)
    if(MSVC)
        target_compile_options(dve_region_catalog PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_region_catalog PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()
    if(DVE_BUILD_TESTS)
        add_executable(dve_region_catalog_tests tests/test_region_catalog.cpp)
        target_link_libraries(dve_region_catalog_tests PRIVATE dve_region_catalog)
        add_test(NAME dve_region_catalog_tests COMMAND dve_region_catalog_tests)
    endif()
    if(DVE_BUILD_BENCHMARK)
        add_executable(dve_region_bench apps/dve_region_bench.cpp)
        target_link_libraries(dve_region_bench PRIVATE dve_region_catalog dve::core)
    endif()

    # R2: independent deterministic residency planner and optional bridge to
    # RuntimeSceneWorld. No default engine behavior changes.
    add_library(dve_region_streaming_plan STATIC src/region_streaming.cpp)
    target_include_directories(dve_region_streaming_plan PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_link_libraries(dve_region_streaming_plan PUBLIC dve_region_catalog)
    target_compile_features(dve_region_streaming_plan PUBLIC cxx_std_23)
    add_library(dve_region_streaming_runtime STATIC src/region_streaming_runtime.cpp)
    target_include_directories(dve_region_streaming_runtime PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_link_libraries(dve_region_streaming_runtime PUBLIC dve_region_streaming_plan dve::core)
    target_compile_features(dve_region_streaming_runtime PUBLIC cxx_std_23)
    if(MSVC)
        target_compile_options(dve_region_streaming_plan PRIVATE /W4 /permissive-)
        target_compile_options(dve_region_streaming_runtime PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_region_streaming_plan PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
        target_compile_options(dve_region_streaming_runtime PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()
    if(DVE_BUILD_TESTS)
        add_executable(dve_region_streaming_tests tests/test_region_streaming.cpp)
        target_link_libraries(dve_region_streaming_tests PRIVATE dve_region_streaming_plan)
        add_test(NAME dve_region_streaming_tests COMMAND dve_region_streaming_tests)

        # Compile the same runtime coordinator against a miniature fake scene
        # executor to exercise cancellation, duplicate suppression and budgets.
        # The production target above independently compiles against real DVE.
        add_executable(dve_region_streaming_runtime_contract_tests
            src/region_streaming_runtime.cpp tests/test_region_streaming_runtime.cpp)
        target_include_directories(dve_region_streaming_runtime_contract_tests BEFORE PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/region_streaming_contract_stub)
        target_link_libraries(dve_region_streaming_runtime_contract_tests PRIVATE dve_region_streaming_plan)
        add_test(NAME dve_region_streaming_runtime_contract_tests COMMAND dve_region_streaming_runtime_contract_tests)

        # Actual DVE scene package, staging executor, renderer and physics.
        add_executable(dve_region_streaming_real_tests tests/test_region_streaming_real.cpp)
        target_link_libraries(dve_region_streaming_real_tests PRIVATE dve_region_streaming_runtime)
        target_compile_definitions(dve_region_streaming_real_tests PRIVATE
            DVE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME dve_region_streaming_real_tests COMMAND dve_region_streaming_real_tests)
    endif()
endif()


# R3: generation-keyed, ordered destruction work queue. Keeps R2 residency,
# existing voxel authority, the GPU mirrors and save formats unchanged.
if(DVE_EXPERIMENTAL_REGION_INDEX)
    add_library(dve_region_dirty_index STATIC src/region_dirty_index.cpp)
    target_include_directories(dve_region_dirty_index PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_link_libraries(dve_region_dirty_index PUBLIC dve_region_catalog)
    target_compile_features(dve_region_dirty_index PUBLIC cxx_std_23)
    if(MSVC)
        target_compile_options(dve_region_dirty_index PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_region_dirty_index PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()
    if(DVE_BUILD_TESTS)
        add_executable(dve_region_dirty_tests tests/test_region_dirty_index.cpp)
        target_link_libraries(dve_region_dirty_tests PRIVATE dve_region_dirty_index)
        add_test(NAME dve_region_dirty_tests COMMAND dve_region_dirty_tests)

        # End-to-end reference publication against real VoxelObject and both GPU mirrors.
        add_executable(dve_region_dirty_gpu_tests tests/test_region_dirty_gpu_integration.cpp)
        target_link_libraries(dve_region_dirty_gpu_tests PRIVATE dve_region_dirty_index dve::core)
        add_test(NAME dve_region_dirty_gpu_tests COMMAND dve_region_dirty_gpu_tests)
    endif()
    if(DVE_BUILD_BENCHMARK)
        add_executable(dve_region_dirty_bench apps/dve_region_dirty_bench.cpp)
        target_link_libraries(dve_region_dirty_bench PRIVATE dve_region_dirty_index)
    endif()
endif()


# R3.1: optional damage-ingress and frame-budgeted GPU/navigation dispatcher.
# Collision and persistence remain separate explicit consumers.
if(DVE_EXPERIMENTAL_REGION_INDEX)
    add_library(dve_region_dirty_dispatch STATIC src/region_dirty_dispatch.cpp)
    target_include_directories(dve_region_dirty_dispatch PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_link_libraries(dve_region_dirty_dispatch PUBLIC dve_region_dirty_index dve::core)
    target_compile_features(dve_region_dirty_dispatch PUBLIC cxx_std_23)

    # GameWorld damage events may fragment/rebuild voxel objects. This adapter
    # snapshots post-damage generations without changing GameWorld's callback ABI.
    add_library(dve_region_game_damage STATIC src/region_game_damage.cpp)
    target_include_directories(dve_region_game_damage PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_link_libraries(dve_region_game_damage PUBLIC dve_region_dirty_dispatch dve::core)
    target_compile_features(dve_region_game_damage PUBLIC cxx_std_23)
    if(MSVC)
        target_compile_options(dve_region_dirty_dispatch PRIVATE /W4 /permissive-)
        target_compile_options(dve_region_game_damage PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_region_dirty_dispatch PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
        target_compile_options(dve_region_game_damage PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()

    if(DVE_BUILD_TESTS)
        # Small isolated harness for contract, capacity and stale-ticket tests.
        # The real DVE-linked test below validates the actual GPU/nav paths.
        add_executable(dve_region_dirty_dispatch_tests
            src/region_catalog.cpp src/region_dirty_index.cpp src/region_dirty_dispatch.cpp
            tests/test_region_dirty_dispatch.cpp)
        target_include_directories(dve_region_dirty_dispatch_tests BEFORE PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/region_dirty_dispatch_stub)
        target_include_directories(dve_region_dirty_dispatch_tests PRIVATE ${DVE_PUBLIC_INCLUDE_DIRS})
        target_compile_features(dve_region_dirty_dispatch_tests PRIVATE cxx_std_23)
        if(NOT MSVC)
            target_compile_options(dve_region_dirty_dispatch_tests PRIVATE
                -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
        endif()
        add_test(NAME dve_region_dirty_dispatch_tests COMMAND dve_region_dirty_dispatch_tests)

        add_executable(dve_region_dirty_dispatch_real_tests tests/test_region_dirty_dispatch_real.cpp)
        target_link_libraries(dve_region_dirty_dispatch_real_tests PRIVATE dve_region_dirty_dispatch)
        add_test(NAME dve_region_dirty_dispatch_real_tests COMMAND dve_region_dirty_dispatch_real_tests)

        # Actual player GameWorld damage listener, post-fragment snapshot, GPU convergence.
        add_executable(dve_region_game_damage_real_tests tests/test_region_game_damage_real.cpp)
        target_link_libraries(dve_region_game_damage_real_tests PRIVATE dve_region_game_damage)
        add_test(NAME dve_region_game_damage_real_tests COMMAND dve_region_game_damage_real_tests)

        add_executable(dve_region_dirty_dispatch_budget_tests tests/test_region_dirty_dispatch_budget.cpp)
        target_link_libraries(dve_region_dirty_dispatch_budget_tests PRIVATE dve::core)
        add_test(NAME dve_region_dirty_dispatch_budget_tests COMMAND dve_region_dirty_dispatch_budget_tests)
    endif()
endif()

# R3.2: opt-in GameWorld damage callback host with bounded derived-state ingestion.
if(DVE_EXPERIMENTAL_REGION_INDEX)
    add_library(dve_region_game_damage_host STATIC src/region_game_damage_host.cpp)
    target_include_directories(dve_region_game_damage_host PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
    target_link_libraries(dve_region_game_damage_host PUBLIC dve_region_dirty_dispatch dve_region_game_damage dve::core)
    target_compile_features(dve_region_game_damage_host PUBLIC cxx_std_23)
    if(MSVC)
        target_compile_options(dve_region_game_damage_host PRIVATE /W4 /permissive-)
    else()
        target_compile_options(dve_region_game_damage_host PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()
    if(DVE_BUILD_TESTS)
        add_executable(dve_region_game_damage_host_contract_tests
            src/region_game_damage_host.cpp tests/test_region_game_damage_host_contract.cpp)
        target_include_directories(dve_region_game_damage_host_contract_tests BEFORE PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/region_host_stub)
        target_include_directories(dve_region_game_damage_host_contract_tests PRIVATE ${DVE_PUBLIC_INCLUDE_DIRS})
        target_compile_features(dve_region_game_damage_host_contract_tests PRIVATE cxx_std_23)
        add_test(NAME dve_region_game_damage_host_contract_tests COMMAND dve_region_game_damage_host_contract_tests)
        add_executable(dve_region_game_damage_host_real_tests tests/test_region_game_damage_host_real.cpp)
        target_link_libraries(dve_region_game_damage_host_real_tests PRIVATE dve_region_game_damage_host)
        add_test(NAME dve_region_game_damage_host_real_tests COMMAND dve_region_game_damage_host_real_tests)
    endif()
endif()

# T1/T2: pinned upstream Basis. Both modes are OFF by default.
option(DVE_ENABLE_BC7F_POC "Build standalone experimental Basis bc7f encoder benchmark" OFF)
option(DVE_ENABLE_BC7F_ENCODER "Enable optional BC7 material texture residency encoder" OFF)
if(DVE_ENABLE_BC7F_ENCODER AND NOT TARGET dve_render_bridge)
    message(FATAL_ERROR "DVE_ENABLE_BC7F_ENCODER requires DVE_BUILD_RHI and render bridge")
endif()
if(DVE_ENABLE_BC7F_POC OR DVE_ENABLE_BC7F_ENCODER)
    include(FetchContent)
    # Basis' own CMakeLists changes global compiler options, so it must never be add_subdirectory'd.
    # SOURCE_SUBDIR points MakeAvailable at a directory with no CMakeLists (same pattern as
    # cmake/DveLua.cmake): the pinned source is only downloaded, not configured. This also avoids
    # the CMP0169 deprecation of single-argument FetchContent_Populate on CMake >= 3.30.
    if(NOT DVE_BASISU_SOURCE_DIR)
        FetchContent_Declare(dve_basisu_bc7f
            GIT_REPOSITORY https://github.com/BinomialLLC/basis_universal.git
            GIT_TAG ee771a7f913a3233a252eb6d281b4446f6a3c9f5
            GIT_SHALLOW FALSE
            SOURCE_SUBDIR dve_no_cmake_project)
        FetchContent_MakeAvailable(dve_basisu_bc7f)
        set(_dve_bc7f_root "${dve_basisu_bc7f_SOURCE_DIR}")
    else()
        set(_dve_bc7f_root "${DVE_BASISU_SOURCE_DIR}")
    endif()
    if(NOT EXISTS "${_dve_bc7f_root}/transcoder/basisu_transcoder.cpp")
        message(FATAL_ERROR "DVE_ENABLE_BC7F_POC requires a full Basis Universal transcoder source tree")
    endif()
    add_library(dve_bc7f_transcoder STATIC "${_dve_bc7f_root}/transcoder/basisu_transcoder.cpp")
    target_include_directories(dve_bc7f_transcoder PUBLIC "${_dve_bc7f_root}/transcoder")
    target_compile_features(dve_bc7f_transcoder PUBLIC cxx_std_17)
    target_compile_definitions(dve_bc7f_transcoder PUBLIC
        BASISD_SUPPORT_KTX2=0 BASISD_SUPPORT_KTX2_ZSTD=0)
    if(NOT MSVC)
        target_compile_options(dve_bc7f_transcoder PRIVATE -fno-strict-aliasing)
    endif()
    if(DVE_ENABLE_BC7F_POC)
        add_executable(dve_bc7f_poc apps/dve_bc7f_poc.cpp)
        target_link_libraries(dve_bc7f_poc PRIVATE dve_bc7f_transcoder)
        target_compile_features(dve_bc7f_poc PRIVATE cxx_std_23)
    endif()
    if(DVE_ENABLE_BC7F_ENCODER)
        add_library(dve_texture_bc7f STATIC src/render/bc7f_texture_encoder.cpp)
        target_include_directories(dve_texture_bc7f PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS})
        target_link_libraries(dve_texture_bc7f PUBLIC dve::render_bridge PRIVATE dve_bc7f_transcoder)
        target_compile_features(dve_texture_bc7f PUBLIC cxx_std_23)
        if(TARGET dve_texture_render_diff_t6_tests)
            target_link_libraries(dve_texture_render_diff_t6_tests PRIVATE
                dve_texture_bc7f dve_bc7f_transcoder)
            target_compile_definitions(dve_texture_render_diff_t6_tests PRIVATE DVE_T6_WITH_BC7=1)
        endif()
        if(DVE_BUILD_TESTS)
            add_executable(dve_texture_bc7f_residency_tests tests/test_texture_bc7f_residency.cpp)
            target_link_libraries(dve_texture_bc7f_residency_tests PRIVATE dve_texture_bc7f dve::rhi)
            add_test(NAME dve_texture_bc7f_residency_tests COMMAND dve_texture_bc7f_residency_tests)
        endif()
    endif()
endif()
 

# T3: optional standards-compliant native KTX2 export via Khronos libktx.
# No network fetch / external requirement in default builds.
option(DVE_ENABLE_KTX2_EXPORT "Enable optional native KTX2 texture exporter through libktx" OFF)
if(DVE_ENABLE_KTX2_EXPORT)
    find_path(DVE_KTX_INCLUDE_DIR NAMES ktx.h REQUIRED)
    find_library(DVE_KTX_LIBRARY NAMES ktx REQUIRED)
    add_library(dve_texture_ktx2_export STATIC src/texture_ktx2_export.cpp)
    target_include_directories(dve_texture_ktx2_export PUBLIC ${DVE_PUBLIC_INCLUDE_DIRS}
        PRIVATE ${DVE_KTX_INCLUDE_DIR})
    target_link_libraries(dve_texture_ktx2_export PUBLIC dve::core PRIVATE ${DVE_KTX_LIBRARY})
    target_compile_features(dve_texture_ktx2_export PUBLIC cxx_std_23)
    if(DVE_BUILD_TESTS)
        add_executable(dve_texture_ktx2_export_tests tests/test_texture_ktx2_export.cpp)
        target_link_libraries(dve_texture_ktx2_export_tests PRIVATE
            dve_texture_ktx2_export dve::rhi)
        target_include_directories(dve_texture_ktx2_export_tests PRIVATE ${DVE_KTX_INCLUDE_DIR})
        target_link_libraries(dve_texture_ktx2_export_tests PRIVATE ${DVE_KTX_LIBRARY})
        add_test(NAME dve_texture_ktx2_export_tests COMMAND dve_texture_ktx2_export_tests)
    endif()
endif()

if(DVE_ENABLE_RTP_PLUGIN AND BUILD_TESTING)
    add_executable(dve_rtp_plugin_tests tests/test_rtp_plugin.cpp)
    target_link_libraries(dve_rtp_plugin_tests PRIVATE dve_core)
    add_test(NAME dve_rtp_plugin_tests
             COMMAND dve_rtp_plugin_tests
             WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

    if(TARGET dve_render_bridge)
        add_executable(dve_rtp_composite_tests
            tests/test_rtp_composite.cpp
            src/player/rtp_volume_pass.cpp)
        target_include_directories(dve_rtp_composite_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/player)
        target_link_libraries(dve_rtp_composite_tests PRIVATE dve::core dve::render_bridge)
        add_test(NAME dve_rtp_composite_tests
                 COMMAND dve_rtp_composite_tests
                 WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
endif()

# Light-kind and blackbody tests link only dve_core; keep them out of the RTP block so a
# configure with grid fluids (and therefore RTP) off still runs them.
if(DVE_BUILD_TESTS)
    add_executable(dve_light_kinds_tests tests/test_light_kinds.cpp)
    target_link_libraries(dve_light_kinds_tests PRIVATE dve_core)
    add_test(NAME dve_light_kinds_tests COMMAND dve_light_kinds_tests)
    add_executable(dve_cloud_fields_tests tests/test_cloud_fields.cpp src/player/cloud_shapes.cpp)
    target_include_directories(dve_cloud_fields_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/player)
    target_link_libraries(dve_cloud_fields_tests PRIVATE dve_core)
    add_test(NAME dve_cloud_fields_tests COMMAND dve_cloud_fields_tests)
    add_executable(dve_weather_climate_tests tests/test_weather_climate.cpp)
    target_link_libraries(dve_weather_climate_tests PRIVATE dve_core)
    add_test(NAME dve_weather_climate_tests COMMAND dve_weather_climate_tests)
    add_executable(dve_lightning_tests tests/test_lightning.cpp)
    target_link_libraries(dve_lightning_tests PRIVATE dve_core)
    add_test(NAME dve_lightning_tests COMMAND dve_lightning_tests)
    add_executable(dve_blackbody_tests tests/test_blackbody.cpp)
    target_link_libraries(dve_blackbody_tests PRIVATE dve_core)
    add_test(NAME dve_blackbody_tests COMMAND dve_blackbody_tests)
endif()

# Vegetation tests do not depend on the RTP plugin; keep them out of its block so a
# configure with grid fluids (and therefore RTP) off still runs them.
if(DVE_BUILD_TESTS)
    add_executable(dve_vegetation_tests tests/test_vegetation.cpp)
    target_link_libraries(dve_vegetation_tests PRIVATE dve::vegetation)
    foreach(part store waterfalls forms closed repeats dials lights gem-cuts lapidary facets gems jaspers cliffs columns crystals pockets metals ores ore-dials lodes lode-dials walls wall-dials wall-looks quarries quarry-dials quarry-looks drips caves cave-dials hollows hollow-dials cave-rocks cave-rock-dials slabs slab-dials marbles marble-dials ice ice-dials soil soil-dials roots burls stone-trees stone-guests vessels picture-glass tree-bark presets mistakes scenes)
        add_test(NAME dve_vegetation_${part}_tests COMMAND dve_vegetation_tests ${part})
    endforeach()
    foreach(part RANGE 3)
        add_test(NAME dve_vegetation_every_slab_${part}_tests COMMAND dve_vegetation_tests every-slab ${part} 4)
    endforeach()
    foreach(part RANGE 7)
        add_test(NAME dve_vegetation_kinds_${part}_tests COMMAND dve_vegetation_tests kinds ${part} 8)
    endforeach()
    foreach(part RANGE 3)
        add_test(NAME dve_vegetation_garden_${part}_tests COMMAND dve_vegetation_tests garden ${part} 4)
        add_test(NAME dve_vegetation_garden-dials_${part}_tests COMMAND dve_vegetation_tests garden-dials ${part} 4)
        add_test(NAME dve_vegetation_bends_${part}_tests COMMAND dve_vegetation_tests bends ${part} 4)
        add_test(NAME dve_vegetation_produce_${part}_tests COMMAND dve_vegetation_tests produce ${part} 4)
        add_test(NAME dve_vegetation_produce-dials_${part}_tests COMMAND dve_vegetation_tests produce-dials ${part} 4)
        add_test(NAME dve_vegetation_corks_${part}_tests COMMAND dve_vegetation_tests corks ${part} 4)
        add_test(NAME dve_vegetation_woodland_${part}_tests COMMAND dve_vegetation_tests woodland ${part} 4)
        add_test(NAME dve_vegetation_orchards_${part}_tests COMMAND dve_vegetation_tests orchards ${part} 4)
    endforeach()
    foreach(part RANGE 2) # the slowest ones, in thirds
        add_test(NAME dve_vegetation_banks_${part}_tests COMMAND dve_vegetation_tests banks ${part} 3)
        add_test(NAME dve_vegetation_bank-dials_${part}_tests COMMAND dve_vegetation_tests bank-dials ${part} 3)
    endforeach()
endif()
