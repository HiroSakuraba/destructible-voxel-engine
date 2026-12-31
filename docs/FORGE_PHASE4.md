# Forge Phase 4 | Optical instruments

The planned instrument set includes a microscope for resolving small details, a telescope for angular separation, a camera for capturing a focused image and a projector for casting one. Each should expose its path in Forge so a player can swap a lens and see the consequence.

## Available in Forge

The slide projector uses a coherent plane wave, an amplitude mask, free space, a finite thin lens and propagation to a flat sensor. The asymmetric F and dot make inversion obvious. At 587.56 nm the default slide distance u is 150 micrometres and nominal focal length f is 100 micrometres. The focus button sets the screen distance to v = fu/(u - f), giving 300 micrometres with signed magnification -v/u = -2. When u <= f there is no finite real image. The button gives the paraxial prediction at the reference wavelength. The wave solver determines the measured intensity, including diffraction.

The field is periodic and 384 micrometres wide by default. A large slide or extreme magnification can wrap light across the edges. This experiment models a small optical system. It does not simulate a room or predict projector lumens.

## Proposed scene component

- **Slide mode.** Transform each receiver position by a perspective projector matrix, reject points behind the lens or outside its frustum, then sample the slide. Use the projector depth map for occlusion, with incidence and distance falloff. Check registration across tilted walls and moving objects.
- **Reveal mode.** Keep the same visibility test but read hidden artwork from mesh UVs or voxel-local coordinates. Preserve that frame on fracture so a marking travels with its fragment. A moving beam should uncover different portions of a stationary marking.
- **Focus and cost.** Bake point responses at several screen distances when the optics change. Filter the slide with those responses and interpolate by receiver depth. Share the cache and shadow map between VR eyes. Validate against the bench before relying on this approximation. Update occlusion after terrain edits.
- **First puzzle.** Project an alignment grid across a broken arch. Rotate the fragments until their hidden markings form a single figure, then focus the slide to resolve the final symbol. Check alignment and focus in scene coordinates so the result is independent of headset resolution.

## Source review

Second Light uses [fixed projection axes and light transforms](https://github.com/britonbaker/second-light/blob/ce3550c5f80ff13015ba394117efe121c9810438/game/shaders/table.blood) and [surface-registered coordinates](https://github.com/britonbaker/second-light/blob/ce3550c5f80ff13015ba394117efe121c9810438/game/shaders/reveal.blood). The distinction between moving illumination and stationary artwork informs the scene design. The Forge experiment uses DVE's existing wave solver.
