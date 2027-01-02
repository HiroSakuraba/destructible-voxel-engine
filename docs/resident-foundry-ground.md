# Foundry and ground testing

## Direct GPU simulation

Run the Vulkan player with `--lab-caustics water --coolant-closeup --particle-sim gpu --gas-sim gpu --liquid gpu`. The three choices are independent. Unselected solvers keep their existing CPU or disabled defaults. `--sim-audit` explicitly selects the separate transfer path and CPU diagnostics. Custom RTP gas presets currently need CPU gas or the audit path.

The Vulkan player records the gas, particle and position-based liquid dispatches on the graphics device. Storage barriers order the simulation, volume packing, depth ordering, tile bins, water film, optical BVH and photon tracing before composition. Warm-up uses 30 steps at 30 Hz, followed by the current frame. The host provides scene boundaries, emitter parameters and any CPU-selected simulation inputs. The normal GPU path never copies evolving simulation buffers back to the host. Frame capture, GPU timestamp queries and any other non-simulation transfers are separate. The audit log reports the selected code path, not a hardware bus measurement.

The resident implementation uses approximate volume self-shadow sampling and proxy light sources for the scene light list. Water uses a sampled optical surface. Small image differences are expected. Check both sunlit and shadowed regions and inspect moving spray before accepting new presets.

Run `tests/player/resident_foundry.ps1 -Player <dve_player.exe> -Output <folder> -FullMatrix`. The script uses the B580 by default, skips eight startup frames, and saves images, full timing CSVs and a summary. Frame time includes audit costs in the audit runs. The reference simulation runs on a second device context outside the graphics timestamp range. Compare wall time across modes. Resident simulation time includes packing, bins and optical acceleration construction.

## Contacts and surface response

The character controller emits alternating footsteps every 0.67 m relative to the support and emits a landing after a downward speed above 0.9 m/s. Mecha use their planted foot events, including on chassis without visual leg segments. The probe tests the actual supporting object. The material name and metallic fallback resolve to the same StepKind used by audio and the GPU material response.

For scripted Y-up tests, `world.ground_tire(x0,y0,z0,x1,y1,z1,width,load)` stamps a tread. `world.ground_drag` takes the same arguments and draws a continuous groove. Split moves longer than 32 m. The ground field stores sink and raised rims. The Vulkan material shader uses them to tilt the normal, remove snow cover and expose the original finish. These are shading effects. Collision geometry stays unchanged. Polygon fields sample static, unskinned meshes on a 10 cm grid and can distinguish stacked floors. Narrow features and multiple layers within one cell are unresolved.

## Player settings

Export with `dve_export_scene <scene> <output> --project-root <dir> --game-settings-output <game_settings.txt>` and reference the settings file in the game manifest. Explicit resolution profiles and scale settings use the current window size. Older settings files retain the original internal resolution behavior. Explicit player command-line resolution takes precedence.

The player counts shared object data once, includes alternate mesh levels and estimates RGBA8 mip storage. Vulkan also enforces the actual unique material image payload budget including interpretation-specific mip chains. The brick limit counts active voxel bricks. An over-budget frame reports a failure before exceeding the limit. Other render targets, driver overhead and unrelated GPU allocations are outside these budgets.

Use `world.hud_caption("dialogue", {text="Incoming", anchor="bottom"})` for caption text and `world.hud_remove("dialogue")` to retire it. Ordinary HUD text is unaffected by disabling subtitles. Color-vision settings adjust editor accents and are carried into game preferences. They do not recolor the entire scene. Camera output limits apply to the camera runtime's evaluated profiles. Authored presets are preserved.

## Project builds

Use `dve_export_scene --build-profile <project>` to inspect the resolved JSON profile. Run `scripts/build_project_profile.ps1 -Exporter <exe> -Project <project> -BuildDirectory <build> -CheckOnly` for preflight. Remove `-CheckOnly` to configure, build and run the selected checks. Use a separate build directory per toolchain. Pass `-InstallDirectory <destination>` for distribution. Headless builds disable the SDL host, graphical player and editor. Sanitizers require a supported non-MSVC toolchain. Platform targets must match the host.

With dependency verification enabled, supply `-DependencyManifest <file>` or create `.dve/project/dependencies.sha256`. Each noncomment row contains a SHA-256 checksum, two spaces and a project-relative asset path. Missing, malformed, empty and stale manifests fail preflight. Only listed dependencies are checked. Deterministic validation runs the render environment and audio runtime test suites.

## Settings still inactive

These settings remain marked inactive in the editor. This list describes the current build. The source of truth is `kNotYetApplied` in `src/editor_settings.cpp`. The registry test checks reader coverage separately from behavior tests.

- **audio**  hrtf, loudness_normalization
- **camera**  constant_speed_dolly, dof_quality, film_grain_quality, lens_effect_quality, lut_resolution, lut_streaming, missing_lut_fallback, motion_blur_quality, render_target_outputs, sequence_scrub_rate, tone_map_output
- **diagnostics**  capture_repro
- **editor**  telemetry_local
- **input**  gamepad_prompts
- **material**  clear_coat, foliage, global_parameters, layer_limit, validate_gpu_layout
- **plugins**  clap_host, clap_sandbox, ffmpeg_import, reload_on_change
- **polygon**  instancing, mesh_streaming, occlusion_culling
- **render**  backend, dynamic_shared_camera, hdr, local_players, preferred_display, spectator_window, split_screen_layout, translucent_layers
- **scripting**  hot_reload, migration_timeout_ms
- **voxel**  async_connectivity, destruction_quality, ray_step_scale
