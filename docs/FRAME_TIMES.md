# Where a frame's time goes (Vulkan player)

`dve_player ... --renderer vulkan --headless --frames 200 --fixed-dt 0.0166667 --frame-times times.csv` writes one line for
every frame:

| Column | What it is |
| --- | --- |
| `frame_ms` | drawing the frame; the game tick before it is `step_ms` |
| `render_ms` | the renderer's part, waiting for the graphics card included |
| `gpu_ms` | the graphics card's own time; needs `DVE_GPU_TIMESTAMPS=1`, else 0 |
| `object_draws`, `shadow_draws` | draw calls of polygon and voxel objects in the main picture and in the ordinary shadow maps. Not counted: plants, clear crystals and gems, water, effects, lamps' and virtual shadow maps, stencil volumes, auxiliary depth passes and full-screen passes. When camera rays replace the main colour pass, `object_draws` counts its depth draws |
| `hidden_surfaces` | surfaces left out because neither the camera nor a shadow map sees them |
| `uploaded_bytes`, `submissions` | what was sent to the card, and how often |

With `DVE_FRAME_TRACE=1` and `DVE_CPU_PROFILE=1`, each `render-stages` line reports six elapsed times in milliseconds. They cover initial preparation, surface records, remaining setup, live scene recording and submission, traced effects, then postprocessing and remaining waits. These intervals include any blocking driver calls. GPU timestamps can overlap them. Fence timing also includes waits when reusing in-flight resources.

Leave out the first 20 frames or so: they load things. Compare medians, a few runs each, and in turns. The card slows its
clock when it has little to do, so the same work can show 2 ms or 13 ms in `gpu_ms`; `render_ms` and `frame_ms` are the
ones to trust. `--hash` prints a number for the last picture: the same number, the same picture.

In a window a frame takes at least as long as the screen shows it, 16.7 ms at 60 Hz. `--no-vsync` does not wait for the screen;
without the mailbox mode, which Intel's driver for Windows does not have, pictures can tear.

## What took the time

Further columns, all in milliseconds unless said: `step_ms` (the game tick or ticks before the frame) and inside it `script_ms`
(timers and tick listeners, Lua included), `physics_ms`, `animation_ms`; `view_ms` (gathering what to draw, the HUD included),
`resolve_ms`, `present_ms`, `picture_ms` (saving `world.take_picture` pictures and writing `--record` frames: leave those
frames out); `gpu_wait_ms` and `idle_wait_ms` (waiting for the card; filled in while `--frame-times` is on, on Vulkan);
`mesh_ms`, `meshes`, `invalidations` (meshes built and caches dropped); `gpu_scene_ms`,
`gpu_cloud_ms`, `gpu_tonemap_ms` (need `DVE_GPU_TIMESTAMPS=1`); `thread_mcycles` (millions of cycles the main thread ran;
Windows only, else 0). A slow frame with the usual cycles waited or was set aside; one with more cycles computed.

`DVE_SCRIPT_SPIKE_MS=10` prints, for every `on_tick` longer than 10 ms, the `world` calls that took the time and Lua's own.

## Two frames at a time

The renderer prepares a frame while the card still draws the last one (`VulkanPlayerRendererOptions::overlapFrames`,
`IDevice::set_overlap`). It is never more than one frame ahead. `--no-overlap` waits after every submission, as before; the
picture is the same. What it asks of code that uses the device:

- `submit` does not wait. `write_buffer` may be called at any time: a submission sees what was written before it and nothing
  that was written after it. `read_buffer`, `read_texture`, `write_texture` and `wait` wait.
- Resources may be destroyed right after the submission that uses them; the device keeps them until the card is done.
- Call `before_reuse()`, not `wait_idle()`, before touching what the last submission may still use. It waits only when frames
  do not overlap. `fence_complete` asks and does not wait.
- `begin_frame()` once per frame keeps the renderer from running ahead.

Reading something back in every frame makes the two take turns again: `DVE_GPU_TIMESTAMPS=1` does, and virtual shadow maps
do, because the card has to say which pages it needs. `readback()` fetches the picture only when it is called.

## Meshes that bend

`CookedPolygonAsset` has two numbers. `contentHash` says which mesh it is: materials, pictures and faces are kept under it.
`deformation` says in which pose: 0 as cooked, else a number of its own for every pose. After moving the corners of a copy,
call `mark_polygon_asset_bent(source, copy)`; do not compute `contentHash` again, that would load all of its pictures again.

Whatever keeps something made from the corners (trees for rays, distance fields, shadow volumes) goes by
`polygon_geometry_key(asset)`, never by `contentHash` alone, or it keeps the first pose for ever.
`MeshRhiMirror::upload_vertices` sends the corners alone.

Trees are not built again for every pose. The one of the last pose keeps its form and only its boxes are worked out anew:
`finish_bending_shape` and `bend_shadow_shape` for ray-traced, planar and baked shadows, `bend_shadow_edges` for shadow
volumes, `EffectsScene` for traced light, where the new pose also takes the place of the last one in the buffer. A character
that ends far from the pose its tree was built for is still drawn right, but its tree is a little slower to search. With
`--quality reference` the lamps are then listed in another order than before, so the noise of the light falls differently.

## Shadow maps that stay

`LiveEnvironmentFrameDesc::keepStillShadows` leaves a shadow map as it is while its light, its place and everything that
casts a shadow into it are the same as when it was drawn. The sun's maps follow the camera, so this helps while the camera
rests, and lamps, whose maps do not follow it. Maps with plants, with holes in their casters or with DASHR surfaces are always drawn. The
player turns it on together with `skipHidden`, so `--draw-hidden` turns off both.

## Loading

A picture that several models bring along is on the card once (`MaterialResourceResidency`, `imagesShared`): it goes by what
is in it, not by whose it is. Its smaller copies come from tables, with the same bytes as the formula gives.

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

Then with two frames at a time, trees that bend and shadow maps that stay, without a window, medians. "Before" is the player of the
last column above, measured again in turn with the new one:

| Mode | Before | After |
| --- | --- | --- |
| maps | 27.8 | 4.1 |
| virtual maps | 33.4 | 24.3 |
| stencil | 52.2 | 10.7 |
| rays | 41.0 | 9.4 |
| planar | 27.8 | 5.4 |
| maps and baked | 31.2 | 6.6 |
| `--quality reference` | 72.6 | 23.1 |

"Before" includes copying every picture back, which only happens without a window. In a window the same game took 27.3 ms
and now 16.5, as long as a 60 Hz screen takes to show one picture.

## The first start

The first time a shader is used on a computer, the graphics driver translates it, and keeps the result: the player in
`vulkan-shaders.bin` in the save folder, some drivers in a place of their own as well, one for each program file. So a first
start is measured with a copy of the player under a new name and an empty save folder. `DVE_PSO_TIMES=1` prints each shader.
The gem workshop, Core i7-4790K, Arc B580, seconds:

| Shader | Alone |
| --- | --- |
| every ordinary surface (`live_ibl_material_ps`) | 44 |
| opals; before, one shader for all crystals and gems | 27; 73 |
| the finished picture | 13 |
| plants, and once more for water drops | 12 + 12 |
| all others together | 6 |
| **whole start, one after the other, before** | **160** |
| **whole start, side by side, now** | **56** |

A driver copies a function to every place it is called from, and needs more than twice as long for twice as much. Calling a big
one from a single place, and a shader for each kind of thing, help; `[noinline]` makes the file smaller and the driver no faster.
