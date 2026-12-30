# R3V beams in Vulkan fog

Run the GI showcase from the checkout with the following player arguments.

```
--project tests/data/gi_showcase --renderer vulkan --quality fast --ao off --exposure 0.16 --laser "-1.45,2.8,1.3,1,-0.77,-0.32,60,2,0.4,0.012,6" --laser "1.45,2.6,1,-1,-0.55,-0.6,0.5,14,55,0.012,6" --laser "-1.45,1.5,0,1,-0.04,-0.6,1,45,3,0.009,5"
```

Use `--r3v` alone for one camera-relative cyan beam. Each `--laser` enables R3V and replaces that preview with a world-space source. Supply eleven comma-separated values in order. The first three are the origin in metres, then direction XYZ, RGB radiant power in watts, Gaussian sigma in metres (0.001 to 1), and range in metres (up to 10000). Place the source in air. The CLI adds uniform fog at 0.045 per metre when volumetric fog was off.

Game code can set `PlayerRenderView::lasers` to a span of up to eight LaserEmitter objects valid through the draw. Set positive volumetric fog density, albedo and max distance. An empty span selects the original fog pipeline. The CPU player does not display these beams.

## Implementation and scope

Based on Mykhailo Moroz's Fast real-time volumetric fog caustics (R3V) and the supplied DVE prototype. Each draw rebuilds an OpticalScene in metres from enabled voxel and polygon objects. The deterministic transmission path follows Fresnel attenuation, refraction and total internal reflection. Only air segments scatter. Opaque hits stop the beam and scene depth limits the view integral. Changes to objects and emitters are visible on the next draw. The tracer uses the supplied polygon asset, not a GPU-skinned surface.

The variant appends a count and three float4 records per air segment to the fog upload. It evaluates Gaussian crossings and the near-axis correction analytically. Simpson 3/8 quadrature samples the smooth K halo on demand, with up to eight panels on each side of closest approach. This retains the nonzero 1/h tail beyond the correction radius. Height falloff is sampled at closest approach. Extinction is constant. The halo can leak across thin walls.

Work scales with pixels times air segments. This path targets a few authored lasers. No GPU field caching, automatic crystal ribbons, reflected branch splitting, water prisms, or surface lighting from laser impacts yet. The CPU binning and ribbon functions are references for future work. No VR frame-time claim.

## Verification

Run dve_r3v_tests for the reference integrals, parallel case, glass path, wall and removal. Run dve_caustics_review_tests for existing surface caustics and dve_player_fog_tests with DVE_REQUIRE_VULKAN=1 for fog regression, emitter movement, zero power and pipeline switching. The tests do not establish a quantitative GPU-to-reference radiance tolerance.
