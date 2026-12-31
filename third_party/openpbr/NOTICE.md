# OpenPBR Surface Notice

DVE's OpenPBR Surface shading model (`shaders/common/openpbr_surface.hlsli`,
`include/dve/openpbr_surface.hpp`, `src/openpbr_surface.cpp`) implements the
Academy Software Foundation (ASWF) **OpenPBR Surface** specification:

- Upstream repository: https://github.com/AcademySoftwareFoundation/OpenPBR
- License: Apache License, Version 2.0 (Apache-2.0)

Formulas for the F82-tint conductor Fresnel, EON/Fujii-Oren-Nayar diffuse,
anisotropic GGX dielectric specular, thin-film Airy interference, clearcoat
internal-reflection darkening, and microfiber fuzz layer follow the public
OpenPBR Surface specification under Apache-2.0.
