# cliffgen attribution

DVE's terrain erosion, drainage routing, thermal slumping, and bedded-strata carving module
(`include/dve/terrain_erosion.hpp`, `src/terrain_erosion.cpp`) adapts the core algorithms from
`erode.rs` and `spl.rs` in **cliffgen** (<https://github.com/eridervishi/cliffgen>, forked at
`HiroSakuraba/cliffgen`):

- Priority-flood depression filling and receiver routing with jitter against grid bias
- Implicit Braun & Willett stream-power erosion
- Hydraulic droplet erosion with inertia, sediment capacity, bilinear deposit, and wear brush
- Angle-of-repose thermal talus slumping and stepped sedimentary bedding strata

Upstream license: MIT License (see `third_party/cliffgen/LICENSE`).
