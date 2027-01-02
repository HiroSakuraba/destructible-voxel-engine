# Destructible Voxel Engine v2.35.3

A C++23 game engine built around worlds you can break. Scenes mix destructible
voxels with ordinary polygon meshes, grown plants, water, weather, and light —
and the same materials, wear, and lighting model run in the live game view, the
CPU renderers, and the ray tracer, on voxels and polygons alike.

Alongside the engine sits a growing set of design tools: a desktop editor, a
node-graph material/geometry system, procedural vegetation and terrain
generators, and **Forge**, a family of optical-design tools (bench, camera
library, inverse designer, manufacturing and gel printing) that turn solved
optics into exportable geometry.

> Maturity, plainly: this is a fast-moving research engine. Much of it is
> tested in CI on Linux and Windows; look-and-feel and frame times on a real
> desktop GPU are verified by hand, not in CI. Features that are opt-in,
> diagnostic, or still synthetic are labeled as such below and in their docs —
> nothing here claims more than the code does.

## Benchmark your GPU

[Rainbow Run](docs/RAINBOW_BENCHMARK.md) ships with Lua-enabled player builds. Open
`rainbow/Benchmark.cmd` on Windows or run `dve_player --benchmark rainbow --list`.
Compare culling, ray shadows, path tracing and GI reuse on a fixed flight, then
inspect the scores, frame-time plots and captures in a local HTML report.

## What it can do

### Worlds and destruction
- Destructible voxel scenes alongside polygon/skinned meshes in one scene,
  with streaming regions, dirty-region tracking, and save games that keep the
  destruction state (`DVESAVE1`, versioned and hashed; quicksave/quickload).
- Terrain cooked from [Mote](docs/MOTE_TERRAIN.md) into editable voxel
  scenes, plus procedural landscapes from Lua scripts.
- Physics through Jolt (primary 3D), Box3D (optional, experimental), Box2D
  (2D), and a deterministic reference world for contract tests. Native
  backends are opt-in and fetched only when requested.

### Rendering and light
- Vulkan player (`dve_player --renderer vulkan`) and CPU renderers sharing
  scene lights, surface effects, and water; sun shadows, weather and
  lightning, sky/atmosphere presets, scene "looks" (sun, sky, weather, air,
  exposure, shadows under one name).
- Global-illumination work in several forms: radiance cascades (CPU
  reference phases landed; GPU executor opt-in), split-GI/probe paths, and a
  probe-based ReSTIR pass. These are research paths with honest limits —
  see [docs/RADIANCE_CASCADES.md](docs/RADIANCE_CASCADES.md) and
  [docs/RENDERING_OPTIONS.md](docs/RENDERING_OPTIONS.md).
- Denoising options for ray-traced and rasterised frames, including an
  OIDN 3 network loaded at runtime and a Vulkan interop path
  ([docs/IMAGE_DENOISER.md](docs/IMAGE_DENOISER.md)).
- Caustics: picture glass that throws an image in sunlight, spectral/thin-film
  iridescence, crystal bowls and gem lighting
  ([docs/CAUSTIC_GLASS.md](docs/CAUSTIC_GLASS.md)).
- Whitewater/foam simulation exists as a **default-off diagnostic**
  (`DVE_WHITEWATER_FX=1`); its output is not composited into the frame yet.

### Materials and surfaces
- A large procedural material library — marble, granite, quartz, cave rocks
  and ores, birch/aspen/cork-oak barks, translucent fruit, opal, metal
  crystals (bismuth, gallium, aura quartz) — all from name, seed, and dials,
  on polygons and voxels, in game and film pictures.
- Wear as dials on every material: scratches, haze, chips, fingerprints,
  tarnish, layered car paint with flakes under clear coat and wax on top.
  Nothing is baked; marks are computed where seen, so they don't repeat.
  94 named worn looks ship as presets ([docs/SURFACE_WEAR.md](docs/SURFACE_WEAR.md)).
- OpenPBR-style material designer/painter, inverse designer (fit material
  dials to a target look), adaptive voxel LOD, texture compression
  (BC5/BC7/Basis paths).

### Nature
- Procedural vegetation: trees, orchards, plants, creek/meadow scenes grown
  from seeds, exported as polygons (`.dmesh`) or voxels (`.dvox`)
  ([docs/VEGETATION.md](docs/VEGETATION.md)).
- Ground Studio (40 ground recipes), deformable ground with footstep data,
  persistent weather with snow accumulation, grown snowflakes from two
  physical growth models with time-lapse ([docs/SNOWFLAKES.md](docs/SNOWFLAKES.md)).
- Water: ocean/rivers/waterfalls, wetness, and ground interaction.

### Forge — optical design tools
Python/Tk tools launched from the desktop editor (separate windows; the scene
is untouched), backed by a C++ worker:
- **Optical bench** — 12 presets, lenses/mirrors, live projection.
- **Camera library** — virtual cameras, microscope targets, EUV mirror study.
- **Inverse designer** — solve geometry from a desired image/caustic.
- **Manufacturing** — multilayer color, voxel material fronts, export.
- **Gel printing** — draw a virtual gel part, load-test it, export to DVE.
See [docs/FORGE_OPTICS.md](docs/FORGE_OPTICS.md),
[docs/FORGE_MANUFACTURING.md](docs/FORGE_MANUFACTURING.md),
[docs/FORGE_GEL.md](docs/FORGE_GEL.md).

### Games, scripting, audio
- Lua game scripts: HUD/screen text, sound, levels, voxel shapes,
  landscapes, near-fade, spring bones, `--record`/`--script` replay
  ([docs/GAME_SCRIPT_HUD_SOUND_LEVELS.md](docs/GAME_SCRIPT_HUD_SOUND_LEVELS.md)).
- Procedural audio and footsteps joined to ground type/wetness; MIDI
  keyboards in the editors ([docs/MIDI_SETUP.md](docs/MIDI_SETUP.md)).
- Starter projects: flying, racing, prototype, ground, water, vegetation.

### Editor and tooling
- Desktop editor with node graphs (materials, crystals, snowflakes),
  gizmos, material studio with 3D viewport painter (bakes onto the real
  mesh surface), polished-scratch map baking, MCP integration for AI tools.
- Deterministic `.dvepak` packaging with manifests, hashes, editor-only
  stripping, and generated third-party notices
  ([docs/PACKAGING.md](docs/PACKAGING.md)).
- Foundations: navigation agents, input contexts/remapping, animation
  retargeting/IK, AI blackboard/behavior trees, networking rollback history,
  profiling, asset dependency graph ([docs/V235_FOUNDATIONS.md](docs/V235_FOUNDATIONS.md)).

## Quick validation

The focused suite has no third-party runtime dependency beyond a C++23 compiler:

```sh
./scripts/run_v235_foundation_tests.sh
./scripts/run_v235_foundation_tests.sh --sanitize
```

For a CMake build:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

CMake 3.24 or newer is required (some optional paths, e.g. RaySynapse on
Windows, need newer — see docs). Optional native backends and desktop
integrations are controlled by the `DVE_ENABLE_*` and `DVE_BUILD_*` options
in `CMakeLists.txt`. CI runs Linux and Windows legs; the long vegetation
suite is sharded across parallel jobs.

## Packaging

Build a deterministic package from selected project-relative files:

```sh
dve_pack <project-root> <output.dvepak> <file> [file ...]
```

Or scan the project root while applying the default editor-only exclusions:

```sh
dve_pack <project-root> <output.dvepak> --all
```

## Repository layout

- `include/dve/` — public engine interfaces
- `src/` — engine implementations
- `apps/` — player, desktop editor, command-line tools and demos
- `editor/`, `examples/` — editor assets and starter projects
- `tests/` — deterministic and integration tests
- `assets/`, `shaders/` — source-controlled runtime content
- `tools/` — Forge and Ground Studio (Python), validation and release utilities
- `docs/` — per-feature docs (242 files); start with
  [RENDERING_OPTIONS](docs/RENDERING_OPTIONS.md),
  [VEGETATION](docs/VEGETATION.md), [FORGE_OPTICS](docs/FORGE_OPTICS.md),
  [PACKAGING](docs/PACKAGING.md), [SAVE_GAMES](docs/SAVE_GAMES.md)
- `third_party/` — bundled notices, ABI shims, and reference material

## License

The Destructible Voxel Engine is licensed under the [MIT License](LICENSE),
Copyright (c) 2026 Benjamin Schulz.

Third-party libraries and adapted research code under `third_party/` keep
their own licenses (see the notices in that folder and
`third_party/notices/manifest.json`). Vendored/integrated permissive modules
(MIT/Apache-2.0/BSD-3) carry their LICENSE and NOTICE files. Every package
and packaged game carries the engine's `LICENSE` and a generated
`THIRD_PARTY_NOTICES` file; see
[docs/PACKAGING.md](docs/PACKAGING.md#third-party-licenses-and-what-to-review).

## Release integrity and scope

`SOURCE_MANIFEST.sha256` records the source-release file hashes.
`release-manifest.json` describes the source-only profile and the historical
payload intentionally excluded from this repository.

Honest limits, current as of this writing: asynchronous navigation
baking/publication, cross-platform native physics certification, the complete
network transport/replication driver, and ABI-stable dynamic plugin loading
remain follow-up work. GPU look-and-feel and frame times are desktop-verified
by hand. Whitewater is a default-off diagnostic; ReSTIR GI is probe-based
research; several Forge paths are Python tools, not engine runtime. See
[the changelog](CHANGELOG.md) for what landed when.
