# Points as Tori attribution

DVE's oriented point-cloud signed distance module (`include/dve/point_cloud_sdf.hpp`,
`src/point_cloud_sdf.cpp`) is inspired by **Points as Tori** (SIGGRAPH 2026, Nicole Feng,
Ioannis Gkioulekas, Keenan Crane; <https://github.com/nzfeng/points-as-tori>, forked at
`HiroSakuraba/points-as-tori`).

- Implemented in pure dependency-free C++23 (no Eigen, libigl, nanobind, or neural weights).
- Uses local oriented surfel/curvature-torus blending over neighborhood points to estimate
  pointwise signed distance and gradient directly from oriented point clouds.
- Upstream license: MIT License (see `third_party/points_as_tori/LICENSE`).
