# GPU visibility for the Vulkan player

Set `DVE_GPU_CULL=1` before starting the Vulkan player. Leave the variable unset or set it to `0` to use the direct path; any value other than `1` or `auto` does the same. `auto` measures the direct, frustum, Hi-Z and meshlet strategies over short trials and keeps the winner, retesting periodically; the trials fence-wait for their timings, so probing frames are paced by the GPU. The same exact-`1` rule applies to `DVE_GPU_CULL_STATS`, `DVE_MESHLET_CONES` and the other opt-in switches here. The switch is local to the process. The direct path also handles GPUs without Vulkan 1.2 drawIndirectCount, multiDrawIndirect, drawIndirectFirstInstance or 256-thread workgroups.

## How it works

The renderer groups consecutive compatible opaque instances in ranges of up to 64. Each group shares a mesh, object buffer range and material descriptor. A compute workgroup uses a stable prefix sum to compact indexed commands in source order. The base instance selects the original transform and surface data, even if earlier instances were rejected. The RHI reads a GPU-generated count for each range.

1. Test the current bounds against the previous view and depth hierarchy. Draw predicted occluders into a dedicated D32 target. A new or resized target starts with all eligible geometry.
2. Reduce standard depth by maximum in one compute dispatch. Each 64 by 64 tile stores five levels of float cells from 4 to 64 pixels wide. Off-screen padding is clear depth. Bounds crossing the near plane and rectangles exceeding the sample budget stay visible.
3. Test current bounds against the new depth, including the predicted set to reject hidden objects on the first frame. Draw newly exposed objects into the same depth target and rebuild the hierarchy for the next frame.
4. Use the combined visible list for opaque material draws in original order. The visibility depth is separate from screen effects and foliage depth.

Shadows use a separate light-space test for compatible single-submesh batches and up to 12 maps. Static and dynamic layers remain separate. Off-camera casters retain the independent CPU path. Masked, displaced, deforming and transmissive draws bypass camera culling. Glass transport and traced auxiliary pictures use direct rendering.

## Diagnostics

Set `DVE_GPU_CULL_STATS=1` to log candidate, batch, visible, rejected and recovered counts. This waits for readback, so unset it for performance measurements. Existing material and triangle counters describe submitted ranges before indirect rejection.

Run `ctest -R "dve_vulkan_hiz_reveal|dve_vulkan_graphics_tests" -V` in the build directory. The reveal test compares seven frames to direct rendering. With indirect support, check the log for nonzero rejection while the wall stands and nonzero recovery when it disappears. The graphics test checks alignment, usage, range and stride validation.

## Scope

This is an opt-in first phase. The extra depth passes and per-batch bindings cost time, especially in open scenes. The player still prepares draws and does coarse CPU visibility checks. It does not subdivide meshes into smaller bricks or meshlets, replace the existing AO prepass, or build a global mip tail above 64 pixels. No readback is needed in normal operation.

## Sparse voxel lighting

The CPU stores authoritative scene voxels and per-object raster caches as before. For sparse updates it clears only previously written cells, replays the cached objects in order, and records 4×4×4 occupancy while composing the scene. Replaying preserves overlap when an object moves or disappears.

Each 8×8×8 brick has one 32-bit header. In an occupied brick, the high byte identifies nonempty children. The lower 24 bits locate the first child payload. The number of set bits below a child gives its offset into the contiguous array of 64-byte blocks. An empty header stores the largest empty aligned parent extent, up to 256 cells. This is a flat lookup with octree-style subdivision. It avoids pointer traversal and preserves the original material palette.

The default automatically uses the hierarchy for grids of at least 4,096 cells when the number of cached writes is at most one sixteenth of the grid volume and packing saves bytes. Otherwise it keeps the old dense layout. Note that bytes transferred, GPU buffer capacity and total process memory are distinct. Sparse uploads reduce the transfer size. Dense CPU grids, snapshots and previously allocated GPU buffers can still occupy memory.

The setting `DVE_SPARSE_GRID` accepts these values.

- `auto` or unset uses the adaptive policy.
- `0` forces dense storage and the original empty-brick steps.
- `1` requests packed storage with the original 8-cell steps.
- `2` requests packed storage and hierarchical jumps, including empty 4-cell children.

The explicit packing modes also fall back to dense storage if the result is larger. `DVE_GRID_STATS=1` reports the selected layout and bytes on every grid update. Sparse lighting affects voxel-traced AO, GI and grid fog. It does not enable these effects in a scene that has them switched off.

For a repeatable comparison, run the Vulkan player with `--quality fast --ao voxel --gi bounce --mesh-gi on --headless --render-size 960x540 --frames 64 --hold space@1-2 --hold d@4-8 --fixed-dt 0.033333` and set `DVE_GPU_TIMESTAMPS=1`. Use isolated save directories and compare screenshots after the last frame. In the build directory run `ctest -V -R "dve_(scene_voxel_grid|gpu_split_rc_voxel_lighting|live_environment_renderer|vulkan_player_renderer)_tests"` for packing, ray traversal, bounds and rendering checks.

## CPU visibility

The camera and cascade checks project each affine box onto the plane normals using the center and three half-axes. This gives the same interval as testing all eight corners. A rounding margin keeps borderline objects. The test compares 40,000 affine transforms to the original corner method. The GPU visibility pass is independently selectable.

## Full path tracing in the Vulkan player

Use `--quality reference --path-bounces 3 --path-samples 2` to override a project's path settings without editing the scene. A positive depth enables indirect light if the scene turns it off. Fast quality disables path bounces. Balanced caps depth and samples at two. These options are independent of the ReSTIR grid pass.

Set `DVE_PATH_HYBRID=1` before starting the player to select the experimental traversal. Unset it or use `0` for the original BVH shader. The hybrid path uses a separate shader for each of the plain and worn material variants. The CPU renderer and hardware ray queries are unchanged.

The top-level BVH includes off-camera instances. Inside voxel objects the builder compares splits along three axes, groups up to six faces per leaf and adds 4 × 4 × 4 occupancy masks at sparse branches. Each level uses its own tight bounds. Branches below 64 faces, deeper than level 11, flat or more than 24/64 occupied use normal box traversal. Each selected mask costs 16 bytes. Masks cover the exact face bounds including merged rectangles and internal interfaces. Rebuilding an edited object rebuilds its masks. Rigid motion preserves the local hierarchy.

In the GPU ray loop the ray segment clipped to a branch gives a conservative range of cells on each axis. Empty ranges skip the subtree. Possible hits continue to exact intersection and shading, including shadow, indirect, reflection and transmission rays. The shader keeps the existing traversal stack and iteration limits. A different BVH order can change tie breaking at coincident surfaces. This pass never removes objects based on primary-camera visibility.

### Repeat the B580 comparison

Run the following PowerShell from the Release build directory. The benchmark is opt-in and runs the real Vulkan player renderer headlessly. Use an idle GPU, warm both shader pipelines first and alternate modes for repeated trials. The first pipeline creation can take minutes. Negative frame numbers are warmup frames.

```powershell
$env:DVE_GPU_TIMESTAMPS = '1'
foreach ($mode in '0','1') {
    $env:DVE_PATH_HYBRID = $mode
    $env:DVE_PATH_BENCH_DIR = "$PWD\paths-$mode"
    & .\dve_vulkan_player_renderer_tests.exe
    if ($LASTEXITCODE) { throw "Benchmark failed" }
}
Remove-Item Env:DVE_PATH_BENCH_DIR
Remove-Item Env:DVE_PATH_HYBRID
Remove-Item Env:DVE_GPU_TIMESTAMPS
```

Compare the final PPM images by hash and use the median of `effects_ms` for frames 0 to 47 in each scene. The pass includes direct light, shadows, path bounces and camera transport where present. It excludes building the tree, rasterization and readback. The benchmark also records elapsed time including readback. In the player, `DVE_GPU_TIMESTAMPS=1` exposes this pass in the GPU total and `gpu_effects_ms` column of `--frame-times`. Timestamp mode waits for GPU completion and should be disabled during normal play.

## Polygon meshlets in Vulkan

Set `DVE_MESHLETS=1` before starting the player. Unset it or use `0` for the original grouping. Each meshlet fits 64 triangles and 64 source vertices. Both implementations run on ordinary Vulkan graphics and compute pipelines.

### Traced lighting

Use `--quality reference --path-bounces 3 --path-samples 2`. For polygon meshes with at least 32 input triangles, the builder cuts the spatial BVH into the largest subtrees that fit both budgets. The subtree root serves as the meshlet box. Below it the ray loop follows smaller boxes to exact triangle intersections. Non-emitting meshes use surface-area splits on three axes. Emitting meshes retain the original split order, because light sampling depends on face order.

Each triangle stores the first attribute row of its meshlet and three packed local indices. Sharing by original vertex index preserves UV seams, normals and colors. Positions and edge vectors stay in the original full precision representation. Poses update shared attributes, edges and bounds in place. Triangles that gain or lose area trigger a rebuild. Off-camera meshlets remain available to shadow, reflection and indirect rays. `DVE_PATH_HYBRID` independently controls the voxel hierarchy.

### Raster visibility

Use `DVE_GPU_CULL=1` and `--quality fast` with hidden-surface rejection enabled. Each eligible rigid polygon submesh larger than 64 triangles gets contiguous meshlets in the original index order. Compute tests each box against the camera and hierarchical depth, then compacts visible index ranges into ordered indirect batches. Ranges from one object share its instance record. Light-space masks remain independent of the camera. Instanced groups, changing poses and materials requiring special coverage keep their existing rendering paths. A candidate budget guards the indirect command buffers.

For diagnostics, set `DVE_GPU_CULL_STATS=1` and look for `[meshlets]` in the log. Leave diagnostics off when timing. The regression test `dve_vulkan_hiz_reveal` compares all seven frames against direct drawing, including a 6,144-triangle fence, moving camera, disappearing occluder, resize and near-plane crossing. `dve_effects_scene_tests` decodes all meshlet attributes and checks them against conventional triangles through deformations and changes in degeneracy.

## DirectXMesh clustering on Windows

Set `DVE_MESHLETS=dx` and `DVE_GPU_CULL=1` to use Microsoft DirectXMesh with the existing Vulkan indirect renderer. The optional `DVE_MESHLET_SIZE` accepts `64x64`, `64x124`, `128x128` and `auto`. The two numbers cap the vertices and triangles in a group. The original `DVE_MESHLETS=1` keeps contiguous raster ranges. Unset the size to retain 64x64 tracing. Automatic sizing is a heuristic. Meshes with up to 128 triangles use 64x64. Larger meshes with at least two indices per vertex use 64x124, and the others use 128x128.

The Windows MSVC build uses the official [DirectXMesh may2026 source](https://github.com/microsoft/DirectXMesh/tree/may2026/DirectXMesh), distributed under the MIT license in `third_party/directxmesh_may2026`. The source archive was checked against the local vcpkg port. The generator computes adjacency for each eligible static polygon subset. Its output is expanded into an alternate GPU index buffer, preserving the original for direct and instanced draws. Unsupported platforms and unavailable clusters use the contiguous fallback. Reordering can affect depth ties, especially along hard edges. Animated raster draws keep their original path.

The GPU tests each cluster sphere against the six camera planes before the existing box and depth tests. The optional `DVE_MESHLET_CONES=1` additionally tests the cone of geometric normals against the camera. The builder verifies the decoded axis against every triangle and widens the cone for quantization error. It excludes two-sided materials and invalid or wide cones. DVE can display back faces even on assets marked single-sided. Enable cones only when back faces should be invisible. Light passes never use camera cone rejection. Set `DVE_GPU_CULL_STATS=1` to count sphere and cone rejections separately.

The path tracer uses the size limits to partition its own BVH into indexed palettes, retaining spatial splits, pose refits and the original sampling order of emissive surfaces. It does not use camera cones or reorder triangles through DirectXMesh. Exact off-camera intersections remain available to secondary rays. The sparse voxel hierarchy still has its own `DVE_PATH_HYBRID` switch.

Run `ctest -V -R "dve_(effects_scene_tests|vulkan_hiz_reveal|vulkan_meshlet_cones)"` in the release build directory to check material seams, face coverage, sphere containment, two-sided handling and direct rendering parity across camera cuts.
