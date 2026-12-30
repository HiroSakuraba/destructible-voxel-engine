# cutrail attribution

DVE's swept-tool continuous material-removal module (`include/dve/material_carving.hpp`,
`src/material_carving.cpp`) adapts the cutter profile geometry (`FlatEndMill`, `BallEndMill`,
`BullNoseEndMill`) from **cutrail** (<https://github.com/botrail/cutrail>, forked at
`HiroSakuraba/cutrail`).

- Pure C++23 swept-segment heightfield stock removal with removed-volume tracking.
- Upstream license: Apache License 2.0 (see `third_party/cutrail/LICENSE`).
