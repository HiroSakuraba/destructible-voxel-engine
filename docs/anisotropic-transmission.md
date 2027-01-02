# Anisotropic transmission

Start with a closed glass object. Set transmission to 1, IOR to 1.5 and roughness
to 0.45. In the material panel set **Transmission anisotropy** to 0.85. A small
bright light behind the glass should spread along one axis. Change **Transmission
angle** from 0 to 90 degrees to swap the wide and narrow axes.

| Material field | Master parameter | Range | Default |
| --- | --- | --- | --- |
| `transmissionAnisotropy` | `TransmissionAnisotropy` | 0–1 | 0 |
| `transmissionRotationDegrees` | `TransmissionRotationDegrees` | 0–180° | 0° |

The Lua material fields are `transmission_anisotropy` and
`transmission_rotation_degrees`. The axes come from the shading normal in world
space. The tangent is perpendicular to world Y and the normal, using world X
instead when the absolute Y component reaches 0.9. A positive angle rotates the
tangent toward the bitangent on the side where the dominant normal component
is positive. The axes stay aligned when the normal reverses. This convention
works without UVs, including on voxel faces. It can produce orientation seams
on curved surfaces where the reference axis changes.

## Rendering

The CPU reference and Vulkan player use the same anisotropic GGX interface.
The aspect ratio factor is `sqrt(1 - 0.9 * strength)`. Divide the base GGX slope
by this factor for the tangent and multiply by it for the bitangent. Both
reflection and transmission at the dielectric boundary sample the same visible
normal distribution and use the corresponding density and Smith masking.
The opaque material fraction is independent. Smooth glass and equal-index
interfaces retain their delta paths.

The live raster preview approximates the wide axis with three refracted
environment taps at the narrow-axis mip. The CPU/Vulkan numerical comparison
covers the traced BSDF. It does not compare this preview or external renderers.

Nonzero settings select DVOX 1.15, DMESH 1.14 and editor material library 15.
Inline game saves use the optional `dve.material_transmission_shape` section.
Use a build supporting these versions to open newly authored anisotropic assets.
With both fields zero, writers retain their prior format selection.

## Regression checks

Build the material transport, optics, game save, effects scene and GPU clear
glass test targets. Run CTest with `DVE_REQUIRE_VULKAN=1` to require GPU execution.
The glass compute probe includes the player's surface loader and BSDF directly.
It compares branch flags, directions, weights, BSDF values and probability
densities with the CPU for identical inputs. Numerical tolerance is 0.001 times
the absolute reference value plus 0.00002.
