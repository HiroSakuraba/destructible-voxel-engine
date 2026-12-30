# Generating Mote terrain in DVE

Build the asset tools and player, then run the generator from the source root. The offline cook uses Node 24 or later and a WebGPU adapter with 32 KiB of compute workgroup storage. The resulting DVE project runs independently of Node and WebGPU.

```powershell
cmake --build build --target dve_cook_mote dve_player
npm ci --prefix tools/mote
node tools/mote/generate.mjs
node tools/mote/generate.mjs build/dve_cook_mote.exe output/granite granite 18 96
node tools/mote/generate.mjs build/dve_cook_mote.exe output/arch arch 14 160 1504,0,-1328
build/dve_player.exe --project output/arch --renderer vulkan --free-camera --sun -45,25
```

Use a fresh destination for each run. Running without arguments lists the available surveys. After the cooker and destination, supply the site, level (12–22), cube side (16–192 voxels), and optional east, up, south displacement in metres. Level 18 samples every metre. Each additional level halves the spacing and the physical extent at fixed side length. The origin is the surveyed ground when available or the survey camera altitude otherwise. Some cameras sit kilometres above the ground. Move down or start with a wider region if a volume misses the surface. For the arch example, set the last line of game.dvegame to `camera=-1504,40,1328 -> 0,0,0` for a view through the opening.

The generator evaluates the bare planet from [Mote](https://github.com/3merillon/mote/tree/c1b024094695a64382b2f29a1a66534f7f07f42d). The MIT source subset lives in third_party/mote with its license. The Node shader loader replaces the browser loader. Each requested region builds the ancestor bricks, runs the original refinement pass and samples the cubic spline at voxel centers. DVE uses local Y-up coordinates and a compact palette from the rock rules with approximate soil, sand and snow cover.

Each scene contains one anchored DVOX with collision enabled. This is a fixed-resolution crop. Planet streaming, the fossil tree, separate loose stone placement and Gaussian splat shading are outside this path. Empty stone lists can also change fine relief near stones. Thin features smaller than a voxel may disappear. The player adjusts its clipping planes for distant targets.

Run `node tools/mote/test.mjs build/dve_cook_mote.exe` to check repeatability on the same device, air gaps below solid material, collision settings and malformed input. The cooker reads each DVOX back and checks every voxel against the sampled volume.
