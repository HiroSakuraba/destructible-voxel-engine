# Electronic Arts SEED FastNoise attribution

DVE's filter-adapted spatiotemporal noise generator (`include/dve/render/spatiotemporal_noise.hpp`,
`src/render/spatiotemporal_noise.cpp`) and HLSL sampling helper
(`shaders/common/spatiotemporal_noise.hlsli`) implement the CPU-side optimization principles and
sampling patterns (toroidal spatial/temporal filter energy minimization with simulated annealing,
Separate/Product filter combination, and R2 multi-sample offsets) described in Electronic Arts
SEED's **FastNoise** (<https://github.com/electronicarts/fastnoise>, forked at
`HiroSakuraba/fastnoise`, "Filter-adapted spatiotemporal sampling for real-time rendering", i3D 2024).

- No DirectX 12 binaries or DX12 generator code from upstream are bundled into DVE.
- Upstream license: BSD-3-Clause (see `third_party/fastnoise/LICENSE.txt`).
