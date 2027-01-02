# Particle Lab caustics

Use a Vulkan player with the RTP plugin and embedded DXC shaders. Start in the directory containing dve_player.exe. Add --free-camera for right mouse and WASD navigation.

| Command | Scene |
|---|---|
| `dve_player --lab-caustics glass` | Glass turntable with a narrow spotlight and volumetric caustics |
| `dve_player --lab-caustics glass --caustic-freeze` | Frozen 80-second reference pose |
| `dve_player --lab-caustics pool` | Tiled ripple tank with a moving submerged sphere |
| `dve_player --lab-caustics water --coolant-closeup` | Foundry spray |
| `dve_player --lab-caustics water --coolant-closeup --liquid gpu --gas-sim gpu --particle-sim gpu` | Foundry with solved coolant |

The lab options are separate from the project-level `--caustics` and `--caustic-fog` switches. The existing Foundry stays unchanged by default. For matched comparisons use the same lab mode, camera, fixed timestep, frame count, particle mask and simulation backend. Set `--caustic-bounces 0` to keep the same materials and remove focused light. Two interfaces normally suffice for one transmission through a closed object. Six are enabled by default, with a limit of twelve. For a dry atmosphere use `--lab-fog 0`. The glass and pool benches support `--caustic-freeze`, `--caustic-angle` and `--particle-overview`. In Foundry, mask bit 8 controls coolant and light bit 2 controls the fixture.

## Recreating the reference

The supplied still at 80 seconds shows Suzanne at (-0.78, 0.64, 0.28), a turn of 125 degrees, RGB transmittance (0.055, 0.835, 0.977), absorption 0.93, index 1.252 and fog 0.42. The lamp is at (-2, 2.15, 0.18) with power 14.5. DVE reconstructs the camera, light cone, dimensions, receiver and exposure by eye. The glass is a closed 4,706-triangle remesh of Blender's built-in Suzanne primitive. Its pivot is intentionally above the receiver. Blender is only needed to regenerate the test mesh. The attached still is never sampled at runtime.

## Rendering and scope

- The Vulkan graphics queue clears a 512 by 512 RGB flux map, a 112 by 72 by 96 beam grid and a 384 by 384 light depth map. It traces 147,456 primary light paths per frame. The three buffers share one allocation, about 6.5 MiB. The GPU reads the results before tonemapping. No flux readback is required.
- Glass uses software ray traversal of a stackless triangle BVH. The emitter samples Fresnel reflection or refraction, total internal reflection and Beer absorption. The eye path uses a separate seven-interface budget and approximate reflection lighting. The grid stores scalar beam energy with a cyan scattering tint. A filtered floor estimate reconstructs highlights. These are bounded approximations and are not a converged path tracing reference.
- Foundry rebuilds the optical BVH from the current spray or liquid spheres, including particles outside the camera. Airborne optical radii follow parcel spacing. Below 8.5 cm the solver parcels contribute to a filtered 64 by 64 heightfield. Photon rays refract through its local slope before reaching the apron. Overlap uses a nesting count. Dense regions can exhaust the interface budget. The camera still uses the RTP particle compositor with higher shallow-water transmission. The blue fixture illuminates the flat apron and the beams feed smoke and mist. Receiver depth clips the composite. Opaque debris does not cast secondary photon shadows.
- The tank uses a procedural moving radial wave field and analytic slopes shared by the eye and light paths. Its single air-to-water interface bends the light and a submerged sphere blocks it. Use Foundry for the pressure-solved liquid. The tank is inspired by [Evan Wallace's WebGL Water](https://madebyevan.com/webgl-water/).
- These modes are confined to the particle lab, a single lamp and horizontal receivers. Arbitrary project meshes, diffuse global illumination, wall caustics, interactive ripple painting and hardware RT acceleration are outside this implementation.

## Regression and timing

Run `tests/player/particle_caustics.ps1 -Player <path-to-dve_player.exe> -Output <directory> -Frames 40` in PowerShell. The script exports PNGs, per-frame CSVs and a summary after four warmup frames. It checks repeatability, two versus six interfaces, fog removal, rotation, pool and both coolant paths. Trace_ms includes the clear and photon dispatch. RTP_ms includes Trace_ms and the HDR volume draw. GPU_ms includes RTP_ms and the other instrumented graphics passes. Frame_ms is wall time including host work and readback in this headless test. The separate gas, particle and liquid simulation submissions are outside GPU_ms. Do not add the three GPU columns together.
