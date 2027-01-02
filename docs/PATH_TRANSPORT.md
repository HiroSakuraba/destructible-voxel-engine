# Experimental path transport

For the Vulkan player with path bounces on, set `DVE_TRANSPORT` to a decimal feature mask. Leave the variable unset for the original renderer with GI enabled. Values that are not a decimal mask below 8192 are treated as unset. Direct-only paths use the compute renderer automatically. Zero selects a full camera-ray compute path with the original lighting, BSDF, emissive MIS, refraction, absorption and path step code. It traces through the scene even outside camera visibility. Camera visibility tests for raster drawing must never remove secondary-ray geometry.

The compute mode is intended for transport experiments. It replaces the effects pass with camera rays and presents their linear radiance. It does not composite every existing raster-only effect, including the primary G-buffer material adjustments, plants, some environment layers, projected details and worn surfaces. Only geometry in the packed effects scene is intersected. First pipeline creation can take tens of seconds. Use modest internal resolutions for the experiments. The compute pass dispatches a whole image at once.

| Bit value | Effect |
|---:|---|
| 1 | Diagnostic counters written to stderr after each frame. Atomic updates and readback affect performance. |
| 2 | Stop shadow traversal at an opaque blocker, even through transparent layers. Hardware uses an additional filtered query for mixed materials. |
| 4 | Test ray intersections with authored area lamps through a threaded BVH. Preserve the original power CDF for lamp selection. |
| 8 | Vulkan inline ray queries, including primary, shadow and bounce rays. A voxel face becomes two triangles with a shared face ID. Software handles coincident glass exit priority. Requires ray queries on the device. |
| 16 | Temporal GI reservoir reuse at the reprojected world-space receiver. |
| 32 | Spatial GI reuse from four neighbors around the reprojected receiver with visibility and geometric Jacobian checks. |
| 64 | Sparse world-space indirect radiance lookup with 1/12 m cells, surface and normal tests, and periodic refresh. |
| 128 | Compact surviving paths after each step within an 8 by 8 tile. |
| 256 | Use half the sample budget in stable regions, with periodic full refresh. |
| 512 | Start throughput-compensated Russian roulette at the second bounce. |
| 1024 | Sort paths by direction octant within each tile. |
| 2048 | Share the deterministic camera intersection and opaque receiver sun visibility across samples. Disabled when compaction or sorting changes lane ownership. |
| 4096 | Include 2048 and spend one indirect continuation on eligible receivers with trusted temporal GI. |
| 8192 | Reserved for direct paths. Select with `--gi off` and positive path depth. |

Add the values to combine them. For example, 12 enables hardware traversal and the lamp BVH. 60 adds both GI reuse passes. 2046 selects the original stack through sorting and leaves profiling off. `DVE_PATH_HYBRID=1` requests sparse surface grids in software voxel trees.

GI reuse is an approximation for diffuse receivers. One path per pixel carries a reservoir with an indirect contribution, sample count, normalization and secondary geometry. The spatial shift approximates BSDF changes using the receiver cosine. Other samples retain their own direct and indirect lighting. The cache indexes previous receiver records, so its useful lifetime depends on visible samples and refreshes. Neither mode provides persistent lighting across camera cuts. Camera movement reprojects the first diffuse world hit into the preceding view. The shader checks clip bounds, material identity, quantized tint and roughness, viewing angle, surface position, plane distance and normal. When the center fails, the whole neighborhood is rejected. A valid shifted sample still needs an unblocked path to the secondary surface or environment. The camera-only sample age limit is five frames and drops to two under rigid motion or wind. A changing TLAS requires a fresh hit near the stored secondary position with the same surface ID. Moving primary objects have no dedicated motion vectors. Historical samples are rejected when they no longer fit the same world-space patch.

A single-frame camera translation above two metres, turn above 45 degrees, skipped frame, resolution change, lens footprint edit, material table edit, bulk revision, authored lighting change or mask change clears history. Rigid motion requires stable surface ranges, geometry offsets and instance identities. Small cloud drift can retain history. New visibility is checked at the first two vertices. Later bounces and changing emission still use an approximation. Cache reads and adaptive reductions are suspended during motion. A changed environment texture with identical constants may require a manual reset. Approximate modes can introduce bias, stale lighting or variance. The history modes use about 208 bytes per pixel plus 1.5 MiB for hash slots. Hardware shapes survive rigid motion, and the top level updates when instance rows change. A bulk revision rebuilds shapes.

## Reproducing the experiments

Build `dve_vulkan_player_renderer_tests` with the Vulkan SDK, DXC and compiled player shaders. Set `DVE_GPU_TIMESTAMPS=1`, `DVE_RAY_QUERIES=1` and `DVE_PATH_HYBRID=1`. Set `DVE_TRANSPORT_BENCH_DIR` to a new output directory before running the test executable. The test runs native voxels and equivalent meshed polygons separately at 320 by 180. Use these additional environment variables as needed.

* `DVE_TRANSPORT_PAIRED=1` runs a control before each variant. Three different orderings each have six warm-up and sixteen timed frames per variant. Warm-up frames remain in frames.csv. GPU timings cover compute plus presentation into HDR. Wall time includes CPU scene work, acceleration builds, rendering and readback. The original player uses different primary shading.
* `DVE_TRANSPORT_DOUBLE=1` raises resolution to 640 by 360.
* `DVE_TRANSPORT_SMOKE=1` runs four frames per mode. Use with Vulkan validation.
* `DVE_TRANSPORT_PROFILE=1` runs separate instrumented trials and a camera and lighting change test. Use independently of paired mode. Capture stderr for the counters.

Each transport log line gives the mask and history frame index followed by total trace calls, software node visits, software primitive tests, misses, hardware queries, opaque exits, lamp tests, reused candidates, cache hits, roulette terminations, and path-step counts for depths zero through four and five or more. Software counters exclude opaque hardware traversal internals. Path-step counts measure work distribution, not elapsed time per bounce.

## Camera motion benchmark

Add `DVE_TRANSPORT_MOTION=1` to run the slide and orbit sequence for both geometry types. Masks 12, 28, 44 and 60 use identical hardware paths and the lamp BVH. The default run saves 2-path and 64-path frames. Frames 6 through 31 measure movement. Frame 32 cuts to a new camera, 33 holds, 34 changes a lamp, 35 moves again, 36 edits an object and 37 continues. The test compares captured pixels for a moving frame, the cut and the light edit.

Use `DVE_TRANSPORT_MOTION_TIMING=1` with motion mode in a separate run for six rotated repetitions per reuse variant. Each trial has a reuse-off control on either side. This pass omits readback file writes, edits and references. The renderer still reads the final image back. Use `DVE_TRANSPORT_PROFILE=1` separately for work counters. Each reuse line records mask, history epoch frame, state (0 reset, 1 stationary, 2 moving camera, 3 rigid motion or wind), eligible receivers, in-view projections, matching centers, positive temporal candidates, temporal candidates from another pixel, positive spatial candidates, failed center checks, blocked reconnections and matching centers at another pixel. A candidate is counted when it contributes to the reservoir weights, even if the final random draw chooses a different sample.

## Reducing ray count

Use two paths per pixel and compare against mask 60 (temporal and spatial GI). Mask 2108 shares identical work across the two samples and keeps both indirect continuations. Mask 4156 also allows a rough opaque first hit to skip the second continuation. Both samples still evaluate direct lighting. One fresh path supplies the new reservoir sample. The shader blends prior indirect light only after a valid positive temporal reconnection and a luminance check. History weight drops from 60% to 35% during object motion. Cuts, rejected histories, smooth surfaces, glass and metallic receivers retain both paths. This approximation can change individual pixels even if aggregate error improves. Cache, adaptive sampling, tile sorting and compaction disable continuation skipping.

Set `DVE_TRANSPORT_SAVINGS=1` with the motion test above to select masks 60, 2108, 4156 and 4124. The last disables spatial reuse. In timing mode mask 60 brackets every measured run. In profile mode the final field of each `saved` line counts second continuations skipped. Count actual traversal calls separately on `transport` lines. In quality mode mask 12 at 64 paths provides the reference. Camera cuts, lamp edits and object changes must reject obsolete history.

## Direct lighting and raycast shadows

Use `--quality reference --gi off --ray-shadows --path-samples 2`. For Vulkan set `DVE_RAY_QUERIES=1` and `DVE_PATH_HYBRID=1`. The following combinations have been tested on Arc B580.

| Renderer | Path bounces | DVE_TRANSPORT | Lighting |
|---|---:|---:|---|
| vulkan | 3 or 1 | 2060 | Hardware camera rays, direct light visibility, specular and transmission paths |
| vulkan | 3 | 2052 | Software traversal on GPU with the same shading model |
| vulkan | 0 | unset | Raster primary visibility and raycast sun shadows |
| raysynapse | 1 | unset | D3D12 DXR reflections and shadow queries on raster primary hits |
| raysynapse | 0 | unset | D3D12 raster with a separate raycast sun shadow pass |

Vulkan direct paths suppress diffuse continuation, reservoir reuse and the extra raster shadow pass. RaySynapse has its own lighting model with a single reflection bounce. Its direct-only mode disables ambient and environment fill and uses the sky clear color. RaySynapse needs its staged shaders next to the executable. Use `DVE_RENDER_AUDIT=1` to verify the active adapter and ray technique in stderr. Set `DVE_GPU_CULL=1` for Vulkan raster and leave it off for full camera paths. Keep off-screen geometry available to reflections and shadows.
