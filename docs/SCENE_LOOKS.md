# Scene looks

A look is the light of a whole scene under one name: the height of the sun, sky, weather, air, exposure and shadows that go
together. It works on whatever stands in the scene, polygons, voxels and plants.

| Look | What it shows |
| --- | --- |
| `fair-day` | blue sky with heaped clouds, sun at 42 degrees |
| `golden-hour` | a low sun, long warm shadows, towers of cloud lit by the evening |
| `blue-hour` | after sunset: a glowing horizon, soft blue light, no hard shadows |
| `pink-cloud-sea` | above a sea of clouds at dawn, pink and lilac |
| `golden-cloud-sea` | above a sea of clouds with the sun just over it |
| `soft-overcast` | a closed grey sky: light from everywhere, faint shadows |
| `misty-morning` | a pale sun through ground mist |
| `storm-light` | dark clouds, cold light, rain on wet ground |
| `moonlit-night` | moonlight and stars, blue as eyes see it |
| `studio` | soft lamps in front of plain grey, for looking at one thing |

## Choosing one

| Where | How |
| --- | --- |
| Command line | `--look golden-hour`, `--look golden-hour:film` |
| Lua | `world.set_look("golden-hour")`, `world.set_look("golden-hour", "film")` |
| `game_settings.txt` | `render.look=golden-hour` |
| Editor | Rendering, Look, for the exported game |

A look only sets the fields of the render environment, so every dial can be turned after it: `--sun`, `--weather`,
`--weather-dials`, `--exposure` (which multiplies the look's own) and `world.set_environment_scalar`. One look after another
leaves nothing behind. The compass direction of the sun stays the scene's own; the look sets its height. `--look` wins over
what the scripts of a game set; `world.set_look` is one more step of the script.

A weather in `game_settings.txt` replaces the weather of the look there.

## Two makes

The film make has the same light and takes more pains over it: shadows that grow softer with distance (PCSS, 32 samples
instead of 16), fine contact shadows on the screen, more samples for the shade in corners, light in the mist worked out as a
volume. On the command line it also chooses `--quality balanced` and `--aa on`, unless others were asked for. For
stills add `--still` with `--frames 32`.

## Colours

Looks use the tonemap `pbr_neutral`: colours stay as they were painted up to near white and roll off there. The usual film
curve (`aces`) greys bright, colourful scenes; `world.set_environment_tonemap_operator("aces")` after the look brings it
back.

## What they cost

The creek bank of `examples/vegetation_starter` at 1280 x 720 on a Core i7-4790K with an Arc B580: the renderer's part of a
frame, waiting for the graphics card included, in milliseconds (medians of 18 frames).

| Look | Game | Film |
| --- | --- | --- |
| `fair-day` | 13.0 | 16.8 |
| `golden-hour` | 12.9 | 14.0 |
| `blue-hour` | 13.9 | 13.2 |
| `pink-cloud-sea` | 13.7 | 14.7 |
| `golden-cloud-sea` | 13.8 | 14.8 |
| `soft-overcast` | 13.5 | 15.3 |
| `misty-morning` | 11.4 | 16.2 |
| `storm-light` | 12.9 | 14.8 |
| `moonlit-night` | 13.1 | 14.1 |
| `studio` | 13.0 | 13.0 |

The card changes its clock with the load, so differences of a millisecond or so mean little.
