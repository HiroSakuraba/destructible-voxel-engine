# Particle lab asset provenance

`suzanne.bin` is a closed 4,706-triangle remesh of Blender's built-in
Suzanne primitive (2,355 vertices), stored as: u32 vertex count, u32
triangle count, then per-vertex float3 position + float3 normal, then
u16 triangle indices (reader: `apps/photon_tree.hpp`). It is used only by
the `--lab-caustics glass` scene. No generator script ships yet; Blender
is needed to regenerate the test mesh, and the remesh parameters were not
recorded with the asset. Record them here when it is next regenerated.
