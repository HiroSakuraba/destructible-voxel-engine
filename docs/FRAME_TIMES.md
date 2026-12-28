# Where a frame's time goes (Vulkan player)

`dve_player ... --renderer vulkan --headless --frames 200 --fixed-dt 0.0166667 --frame-times times.csv` writes one line for
every frame:

| Column | What it is |
| --- | --- |
| `frame_ms` | the whole frame, scripts and animation included |
| `render_ms` | the renderer's part, waiting for the graphics card included |
| `gpu_ms` | the graphics card's own time; needs `DVE_GPU_TIMESTAMPS=1`, else 0 |
| `object_draws`, `shadow_draws` | draw calls of polygon and voxel objects in the main picture and in the ordinary shadow maps. Not counted: plants, clear crystals and gems, water, effects, lamps' and virtual shadow maps, stencil volumes, depth passes and full-screen passes |
| `hidden_surfaces` | surfaces left out because neither the camera nor a shadow map sees them |
| `uploaded_bytes`, `submissions` | what was sent to the card, and how often |

Leave out the first 20 frames or so: they load things. Compare medians, a few runs each, and in turns. The card slows its
clock when it has little to do, so the same work can show 2 ms or 13 ms in `gpu_ms`; `render_ms` and `frame_ms` are the
ones to trust. `--hash` prints a number for the last picture: the same number, the same picture.

## Meshes that bend

`CookedPolygonAsset` has two numbers. `contentHash` says which mesh it is: materials, pictures and faces are kept under it.
`deformation` says in which pose: 0 as cooked, else a number of its own for every pose. After moving the corners of a copy,
call `mark_polygon_asset_bent(source, copy)`; do not compute `contentHash` again, that would load all of its pictures again.

Whatever keeps something made from the corners (trees for rays, distance fields, shadow volumes) goes by
`polygon_geometry_key(asset)`, never by `contentHash` alone, or it keeps the first pose for ever.
`MeshRhiMirror::upload_vertices` sends the corners alone.

## What is left out

`LiveEnvironmentFrameDesc::skipHidden` leaves out a draw whose box lies beyond one side of the picture, and out of each
shadow map of the sun those beyond one of its sides. The boxes come from the corners as they were sent. Lamps' maps, copies
in one draw and DASHR surfaces are always drawn. `VulkanPlayerRendererOptions::skipHidden` (`--draw-hidden`) turns it off;
`dve_vulkan_player_renderer_tests` holds both ways against each other under every kind of shadow.

## Measured

Rainbow Run in play, 1280 x 720, Core i7-4790K, Arc B580, medians of 40 to 70 frames, milliseconds for a
whole frame, before and after:

| Shadows | Before | After |
| --- | --- | --- |
| maps | 79.7 | 34.3 |
| virtual maps | 105.1 | 42.5 |
| stencil | 99.4 | 59.4 |
| rays | 113.5 | 46.8 |
| distance fields | 82.2 | 39.3 |
| planar | 73.3 | 32.5 |
| maps and baked | 88.1 | 48.2 |
| maps and screen | 52.3 | 37.0 |

The pictures were the same to the last bit, but for distance fields: those are worked out beside the game and arrive a frame
earlier or later in every run, before as after. The "maps and screen" pair was measured with the card at different clocks.
