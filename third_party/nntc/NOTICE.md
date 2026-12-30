# NNTC (Not Neural Texture Compression) attribution

DVE's runtime NNTC descriptor loader, CPU reference decoder (`include/dve/nntc_material.hpp`,
`src/nntc_material.cpp`), and HLSL sampling helper (`shaders/common/nntc_decode.hlsli`) implement
the `nntc-dds-1` (and legacy `ntc-dds-1`) runtime format specification from Rich Geldreich's
**nntc** (<https://github.com/richgel999/nntc>, forked at `HiroSakuraba/nntc`).

- The encoder (`nntc_encode`) is CUDA-only and is not vendored into DVE.
- The runtime decoder is a small, dependency-free C++23 / HLSL implementation derived from the
  format contract documented in `docs/FORMAT.md` and `viewer/bin/nntc_view.hlsl`.
- Upstream license: Apache License 2.0 (see `third_party/nntc/LICENSE`).
