# Forge Phase 4 | Optical instruments

Forge now has bench presets for a microscope for resolving small details, a telescope for angular separation, a camera for capturing a focused image and a projector for casting one. The optical path is editable. The [live Vulkan projector](FORGE_PHASE5.md) can use an intensity image from any of these instruments.

## Available in Forge

The slide projector uses a coherent plane wave, an amplitude mask, free space, a finite thin lens and propagation to a flat sensor. The asymmetric F and dot make inversion obvious. At 587.56 nm the default slide distance u is 150 micrometres and nominal focal length f is 100 micrometres. The focus button sets the screen distance to v = fu/(u - f), giving 300 micrometres with signed magnification -v/u = -2. When u <= f there is no finite real image. The button gives the paraxial prediction at the reference wavelength. The wave solver determines the measured intensity, including diffraction.

The field is periodic and 384 micrometres wide by default. A large slide or extreme magnification can wrap light across the edges. This experiment models a small optical system. It does not simulate a room or predict projector lumens.

### Three more bench experiments

- **Microscope.** Pin the Siemens star, then lower the objective numerical aperture from 0.65 to 0.12. The region where spokes blend together grows. The coherent cutoff period is wavelength divided by NA. The scale marks are 1 micrometre apart at the default 25.6 micrometre field width. This is an object-space pupil model without an eyepiece.
- **Camera.** The condenser steers coherent illumination through the imaging pupil. With a 600 micrometre subject distance and 200 micrometre lens, the harbour appears inverted at half size on the sensor 300 micrometres away. Change sensor distance to 230 and use Set focus to recover the sun. For another subject, select Subject and replace the image. Center it within the condenser aperture. This is a transmission experiment, without an incoherent photographic lighting model.
- **Telescope.** A sinusoidal grating generates on-axis and off-axis plane waves for testing an objective at prime focus. At the default wavelength, the first orders lie about 17 pixels either side of centre. Shrink the objective from 72 to 12 micrometres. Compare the first-order angle with the circular aperture Rayleigh estimate (1.22 wavelength / diameter). These are coherent calibration beams, so the estimate is a guide. The preset has no sky catalogue or eyepiece.

### Projection room

Click Room or launch Forge with `--projector --room`. The optional preview needs NumPy. It samples the middle half of the displayed sensor intensity image along each axis. The room uses metres and a fixed projection angle independent of the microscopic bench dimensions. The aim slider moves the beam horizontally. Rotate the panel and switch the blocks off to inspect occlusion. Slide uses projector coordinates. Reveal illuminates artwork stored in each face's coordinates.

The CPU preview casts rays against a fixed set of rectangles with distance and incidence falloff. The boxes illustrate block geometry. It does not load player meshes or voxel chunks, reproduce depth-dependent defocus, or simulate calibrated brightness. Room settings last until the window closes. Run `python -B tests/test_forge_room.py` to check occlusion and registration.

## Live projection

Choose **Holograms + projection**, then **Bench sensor** and **Target**. **Open in Prism Gallery** projects the current image directly. The Vulkan player resolves visibility against polygon and voxel geometry on each frame. The standalone Room preview above remains available for its adjustable walls and Reveal mode.

## Remaining player work

- **Reveal mode.** Keep the same visibility test but read hidden artwork from mesh UVs or voxel-local coordinates. Preserve that frame on fracture so a marking travels with its fragment. A moving beam should uncover different portions of a stationary marking.
- **Focus and cost.** Bake point responses at several screen distances when the optics change. Filter the slide with those responses and interpolate by receiver depth. Share the cache and shadow map between VR eyes. Validate against the bench before relying on this approximation. Update occlusion after terrain edits.
- **First puzzle.** Project an alignment grid across a broken arch. Rotate the fragments until their hidden markings form a single figure, then focus the slide to resolve the final symbol. Check alignment and focus in scene coordinates so the result is independent of headset resolution.

## Source review

Second Light uses [fixed projection axes and light transforms](https://github.com/britonbaker/second-light/blob/ce3550c5f80ff13015ba394117efe121c9810438/game/shaders/table.blood) and [surface-registered coordinates](https://github.com/britonbaker/second-light/blob/ce3550c5f80ff13015ba394117efe121c9810438/game/shaders/reveal.blood). The distinction between moving illumination and stationary artwork informs the scene design. The Forge experiment uses DVE's existing wave solver.
