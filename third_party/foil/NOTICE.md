# foil attribution

DVE's automatic UV seam-cost scoring and bitboard multi-rotation island packer
(`include/dve/uv_auto_pack.hpp`, `src/uv_auto_pack.cpp`) adapt the core algorithms from
CodePawl's **foil** (<https://github.com/codepawl/foil>, forked at `HiroSakuraba/foil`):

- Fibonacci-hemisphere sample directions and visibility-weighted crease-angle seam cut costs
  (`crates/foil-core/src/visibility.rs`)
- 64-bit word bitboard raster occupancy packing with hole-filling and multi-rotation search
  (`crates/foil-core/src/pack.rs`)

Upstream license: MIT License (see `third_party/foil/LICENSE`).
