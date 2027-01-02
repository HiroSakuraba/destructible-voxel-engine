# Vulkan transport residency experiments

These opt-in switches are for the player's Vulkan ray-query path. Set
`DVE_TRANSPORT=8` with path bounces enabled, then set `DVE_VIRTUAL` before
creating the renderer. The default is zero. The ordinary visibility selector,
Detail precision, GI policy, sample counts and cloud resolution are unchanged.

| Value | Work enabled |
| ---: | --- |
| 1 | Pair compatible planar quad meshlets into a hierarchy of larger rectangles. |
| 2 | Retain unmodified BLASes across append-only and in-place geometry edits. |
| 4 | Reuse unchanged 8³ voxel bricks and upload changed mesh ranges. Cache voxel surface records requested by rays. |
| 8 | Cache 16-texel blocks of the packed color, emissive and ORM maps on demand. |
| 16 | Cache the face records consumed by ray hits, including indirect and offscreen hits. |
| 32 | Cache exact lattice faces used by procedural volumetric cloud shadows. |
| 60 | Run all four page caches with equal, fixed partitions. |
| 64 | Enable the same four caches and let them compete for a shared pool. |
| 127 | Combine LOD, incremental BLAS and the shared caches. |
| 128 | Add to a cache mode to count slot fills and hits. Forces a readback. Leave off for timings. |

## Scope and correctness

The meshlet reduction pairs adjacent axis-aligned rectangles of equal size,
orientation and submesh. Polygon pairs must have identical packed attributes
across all six corners. Other triangles remain unchanged. The distance limit
uses the pixel footprint, a quantized local eye and a 16-pixel parent edge
target for polygon pairs. Voxels start with the greedy brick surface and use
at most two merge levels. Set `DVE_VIRTUAL_LOD_LEVELS` to cap the depth.
Existing indexed polygon meshlets, emissive, refractive, blended and deforming
meshes bypass this reduction. The acceleration structure still contains all
offscreen instances. Changes only to LOD preserve the sampling sequence in
stateless transport. Temporal histories still invalidate after a geometry change.

The incremental path keeps the original primitive order. Repacking the bulk
arena or skipping a revision forces a full rebuild. A changed triangle range
invalidates its owner. Rigid motion still requires updating the top level.

The cache shader uses two banks. A dispatch reads the previous generation
and elects one writer per slot for the next generation. Every lookup checks
the generation, address and class. On collision or miss the shader fetches
the original bits or evaluates the original cloud function. A page hit does
not change any sampling weight. The weather key identifies the noise lattice
input. Wind and interpolation are reevaluated with the current coordinates.

`DVE_VIRTUAL_KIB` sets the combined slot budget for both banks (16 to 65536
KiB, default 2048). This is a cache limit only. The source arena stays
addressable via a host-visible Vulkan buffer for streamed surfaces and
textures. Driver memory placement is device dependent. The CPU world,
raster meshes, ray acceleration structures, path history and render targets
are outside this limit. The existing path texture resolution limits still
apply. This first stage does not load assets from disk on demand, page out
entire acceleration structures or cache integrated sky radiance. It targets
Vulkan transport, with no changes to Cycles or RaySynapse.

## Reproduction

Run from the repository root after building the Release test executable.
Use a new output folder for each experiment. The analyzer needs Python 3
and uses only its standard library.

```powershell
./tests/player/virtual_transport.ps1 -TestExe "$build/dve_vulkan_player_renderer_tests.exe" -Output "$qa/virtual" -Trials 5 -CacheKiB 256 -Adapter B580
python -B tests/player/virtual_transport_report.py "$qa/virtual"
```

The adapter check rejects a different GPU. A separate run records slot
activity, then each timing round starts and ends with a control. Mode order
reverses on alternating rounds. Each geometry class has five warm-up frames
and eighteen measured frames including six edits. Times include rendering,
presentation and readback, excluding file writes. The GPU column measures
only the timed transport pass. Compare the median of run medians. The
analyzer checks every measured RGB frame against its matching reference
and exits unsuccessfully if any frame exceeds a mean absolute channel
difference of 0.05 or maximum of one level on an 8-bit scale.

## Intel Arc B580 measurements

384 × 216, two paths per pixel, three bounces, GI, hard shadows and moving
storm weather. Five rounds with a 256 KiB cache limit.

| Mode | Polygon frame ms | Voxel frame ms | Polygon GPU ms | Voxel GPU ms |
| --- | ---: | ---: | ---: | ---: |
| Baseline | 7.24 | 6.36 | 1.59 | 1.63 |
| Planar LOD | 7.62 | 6.48 | 1.64 | 1.63 |
| Incremental BLAS | 7.16 | 6.62 | 1.67 | 1.63 |
| Voxel pages | 7.18 (inactive) | 9.28 | 1.56 | 4.16 |
| Texture pages | 7.22 | 8.31 | 1.83 | 3.33 |
| Ray hit pages | 7.56 | 9.12 | 2.02 | 4.16 |
| Cloud lattice cache | 7.43 | 6.76 | 1.94 | 2.12 |
| Fixed partitions | 7.84 | 9.54 | 2.21 | 4.36 |
| Shared budget | 8.22 | 8.35 | 2.20 | 3.42 |
| All enabled | 6.86 | 7.66 | 2.17 | 3.31 |

The incremental mode reduced polygon edit frames from 9.12 to 8.10 ms.
Voxel edit frames went from 7.69 to 7.61 ms. For the budget comparison,
use fixed partitions as the control. The combined wall-time improvement
on polygons did not extend to GPU time. The scenes fit in memory, so this
test measures overhead and correctness without establishing results under
VRAM pressure. Keep the switches opt-in. All 1,980 measured frames met
the quality limits. Only LOD and combinations including LOD changed RGB values.

### Additional checks

With `DVE_VIRTUAL_CARVE_FIELD=1`, six edits cut separate columns out of an
86-brick field. Mode 4 rebuilt 8, 4, 3, 3, 2 and 4 bricks after the initial
load. Each frame matched its control exactly. Mode 127 stayed within one
8-bit channel level. These checks measure brick reuse and fidelity only.
The same image limits held for the tower sequence with a 16 KiB slot budget.

Compared with the average of each round's two controls, incremental BLAS
improved polygon edit frames in all five rounds. It improved voxel edit
frames in two rounds. Against fixed partitions the shared pool reduced
voxel frame time in all five rounds but remained slower than the ordinary
baseline. The combined configuration was slower on voxels in every round.
