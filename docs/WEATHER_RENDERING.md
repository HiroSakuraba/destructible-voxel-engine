# Clouds and rain in DVE

DVE has a preset for each of the 15 sky references, plus four general weather presets
and five additions that fill gaps in the library. The captures match cloud silhouette
and palette by eye. Several featured formations use a preferred viewing direction and
art-directed light, so they can drift and evolve while retaining their composition.
The foregrounds from the references are outside the sky presets.

| Reference batch | Presets in photo order |
| --- | --- |
| First five photos | `cirrus`, `dusk`, `highlands`, `coastal`, `cumulus` |
| Lightning and iridescence | `anvil`, `lightning`, `altocumulus`, `iridescent`, `nacreous` |
| Towers, cloud decks and copper waves | `sunset-tower`, `silver-tower`, `cloud-sea`, `golden-cloud-sea`, `asperitas` |

| New preset | Gap it fills |
| --- | --- |
| `mammatus` | A ceiling with rounded pouches hanging beneath it |
| `lenticular` | Smooth, stacked lenses held in place by a standing wave |
| `nimbostratus` | A low, nearly continuous deck with steady rain and poor visibility |
| `cirrostratus` | A high ice veil with a 22° halo centered on the scene sun |
| `virga` | Wind-sheared precipitation beneath a distant cloud, fading before the surface |

## Choosing the weather, and its dials

A scene, a script, the editor or the command line can choose any of the skies above and change it. A dial left alone
keeps the sky as it was drawn. Only the Vulkan player draws weather; the editor's own view and the CPU renderer do not.

| Where | Sky | Dials |
| --- | --- | --- |
| Command line | `--weather cumulus`, `--weather none` | `--weather-dials cover=0.6,rain=0.3` |
| Lua | `world.set_weather("cumulus")`, `world.set_weather("none")` | `world.set_environment_scalar("WeatherCover", 0.6)` |
| Editor | Rendering, Weather, Sky | Rendering, Weather |
| `game_settings.txt` | `weather.sky=cumulus` | `weather.cover=0.6` |
| `.veg` files, on the `light` or a `view` line | `weather=cumulus` | `weather_cover=0.6` |

| Dial | Lua | Range | What it does |
| --- | --- | --- | --- |
| `cover` | WeatherCover | 0 to 2 | how much of the sky is cloud: 0 none, 1 as drawn, 2 much more |
| `density` | WeatherDensity | 0.1 to 4 | how solid the clouds are; below 1 thin and see-through. Decks that close the whole sky (`coastal`, `mammatus`, `nimbostratus`, `asperitas`) get no more solid above 1 |
| `darkness` | WeatherDarkness | 0 to 3 | 0 is twice as bright, 1 as drawn, 2 half as bright |
| `height` | WeatherHeight | 0.25 to 4 | times the height of the clouds; higher ones look smaller. Skies composed as one picture, such as the towers and `lenticular`, rise and stretch instead |
| `wind` | WeatherWind | 0 to 8 | times the wind that moves clouds and slants the rain |
| `haze` | WeatherHaze | 0 to 8 | above 1 the clouds sink into haze towards the horizon |
| `rain` | WeatherRain | 0 to 1 | how hard it rains under any sky; -1, the default, is what the sky was drawn with |
| `ground` | WeatherGround | 0 to 2 | how much the clouds dim the light of sun and sky on everything below: 0 not at all, 1 as the sky asks for, 2 twice over |
| `shadows` | WeatherShadows | 0 to 2 | how dark the shadows of single clouds are: 0 none |
| `shadow_size` | WeatherShadowSize | 0.01 to 4 | 1 is as large as the clouds that cast them, a kilometre or so; smaller shadows show in small scenes |

The later one wins: the project's settings, then the script, then the `.veg` file, then the command line. The editor's
settings go into `game_settings.txt` with `dve_export_scene --project-root DIR --game-settings-output FILE`.
`world.get_environment()` gives back `weather`, `weather_cover` and the others, and saved games keep them.
A change of wind does not make the clouds jump: they go on from where they are. A change of sky is sudden.

## Light on the ground

The weather lights the scene as well as the sky (`dve/weather_light.hpp`, `shaders/common/cloud_shade.hlsli`):

- A closed deck takes most of the sun and greys the light of the sky: soft light and faint shadows under the white deck of
  `coastal`, a dark scene under `storm` and `lightning`. Haze and distance fog darken with it.
- Single clouds draw shadows over the ground. They wander with the wind and fall slanted, away from the sun. Under `calm`,
  `breeze`, `cumulus` and `highlands` they come from the very clouds of the sky: where one covers the sun, there is shade.
  The other skies have patches or streaks of their own that suit them. Under a low sun the shadows fade.
- `cover`, `density` and `darkness` change both, `height` and `wind` move the shadows. `ground=0,shadows=0` lights the scene
  as if there were no weather.

It holds for polygons, voxels, plants, crystals and stones, for the beams in volumetric fog, for traced light and for light
that bounces. Baked light probes and the flecks that a crystal throws take the dimmer sun, and only the flecks the single
shadows. Shadows of real size are often larger than a small scene, which then lies wholly in the sun or in the shade;
`shadow_size=0.05` shows them there. The strength of the scene's shadows (`ShadowStrength`) holds for clouds too.

## Half-resolution clouds in the Vulkan player

Use `--cloud-resolution half` with a ray-marched preset, such as
`--weather sunset-tower`. The default is `--cloud-resolution full`.
The reduced pass stores the combined sky and clouds in a linear RGBA16F target
at half width and height, rounded up. Presentation samples it only at pixels
where the full-resolution depth buffer shows sky. Rain streaks, thin cloud
layers, and lightning use the normal path. `--still` uses full resolution. The reduced
pass uses bilinear filtering without its own temporal history.

Set `DVE_GPU_TIMESTAMPS=1` and compare the sum of `clouds` and `tonemap` for a
scene without the water and bloom finishing pass or temporal anti-aliasing.
The full-resolution path accounts for clouds inside the tonemap scope. Since the
reduced pass traces the whole sky buffer, measure both an open landscape and
a scene where geometry covers much of the sky before enabling it by default.

## Steps through ray-marched clouds

`--cloud-steps N` sets how many steps each ray takes through the clouds, 4 to 256. Fewer are faster and grainier, more
are finer. `auto`, the default, takes what each sky was drawn for:

| Presets | Steps |
| --- | --- |
| `calm`, `breeze`, `rain`, `storm` | 20 |
| `highlands`, `cumulus` | 48 |
| `sunset-tower`, `silver-tower`, `cloud-sea`, `golden-cloud-sea` | 76 |

Time of the pass that draws the sky, against `auto` (Intel Arc B580, 1280x720, sky over nearly the whole picture):

| Steps | `storm` | `cumulus` | `sunset-tower` |
| --- | --- | --- | --- |
| 8 | 0.6 | 0.3 | 0.2 |
| 16 | 0.9 | 0.4 | 0.3 |
| 32 | 1.4 | 0.7 | 0.5 |
| 64 | 2.6 | 1.3 | 0.8 |
| 128 | 5 | 2.5 | 1.6 |
| 256 | 9.5 | 4.7 | 3 |

At 8 steps the edges of `cumulus` and `sunset-tower` are plainly grainy, at 16 a little; past `auto` they gain little.
`storm` still looks smooth at 8, and loses its faint horizontal lines at 128.

The other presets are painted in flat layers and take no steps, so the dial does nothing there. In the editor it is
Rendering, Weather, Cloud Steps (0 is `auto`), in scripts `world.set_environment_scalar("CloudSteps", 32)`, in `.veg`
files `cloud_steps=32`. The command line goes before all of them. It works together with `--cloud-resolution half`.

## Further improvements

| Change | What it buys | How to test it |
| --- | --- | --- |
| Reproject cloud radiance and transmittance using wind and camera motion | Allows fewer ray samples per frame while keeping distant cloud edges stable. | Track a cloud edge during a steady pan and a fast turn. Invalidate history on cuts, preset changes, lightning, disocclusions and large time jumps. |
| Add rain occlusion before adding more streaks | A destructible roof should stop rain and let it in where it breaks. Surface impacts and wetness make light rain visible in bright scenes. | Stand under a dry roof, punch a hole, and confirm drops, splashes and wetting stay confined to exposed surfaces. Repeat while looking sideways in wind. |
| Couple cloud and rain lighting to the scene | Sunset color, the scene sun, and weather can agree across the sky, ground and reflections. | Sweep sun elevation past the horizon, compare scene and cloud exposure, and check that distant lightning fades with the same timing in the sky and nearby mist. |

## Cloud cost and fidelity

DVE currently evaluates clouds in the present shader. The original volumetric slab
uses up to 20 view steps. The two fair-weather decks use 48 and the newer
cloudscapes use up to 76, with up to four extra density evaluations per occupied
cloudscape step for self-shadowing. Flat or wispy layers are cheaper and can
stay on the current path. These are shader limits, not timing measurements.

1. **Extend the half-resolution cloud pass for temporal reconstruction.** Store
   premultiplied linear HDR radiance, transmittance and representative cloud distance.
   Reproject in cloud space using the wind at that height, then composite with
   scene depth before exposure and tone mapping. DVE's existing history and
   timestamp infrastructure provide examples, but geometry TAA has no cloud
   motion. Keep a full-resolution mode for stills and regression comparisons.
   Horizon's 2015 talk demonstrates sparse updates and history reprojection.
   Its reported timings apply to Decima's hardware and configuration.
   [Schneider and Vos, Horizon Zero Dawn, SIGGRAPH 2015](https://www.guerrilla-games.com/read/the-real-time-volumetric-cloudscapes-of-horizon-zero-dawn)

2. **Skip empty intervals before evaluating detail.** Intersect analytic bounds
   for the current formations and pad them by the maximum displacement from
   erosion. Scale per-step opacity with step length. Coarse stepping followed by
   refinement at cloud entry is a useful second step. A conservative occupancy
   grid or compressed distance field earns its memory cost if DVE starts
   supporting fly-through, editable voxel cloud volumes. Avoid skipping based on
   point samples of the eroded field, which can miss thin cloud fringes.
   [GPU Gems, Volume Rendering Techniques](https://developer.nvidia.com/gpugems/gpugems/part-vi-beyond-triangles/chapter-39-volume-rendering-techniques) · [Schneider, Nubis³, SIGGRAPH 2023](https://advances.realtimerendering.com/s2023/index.html#Nubis3)

3. **Use atmosphere lighting and share coarse cloud shadows.** Feed sun color
   after atmospheric extinction, ambient sky irradiance and aerial perspective
   into the cloud pass. Start with a single approximate multiple-scattering
   term and compare against higher-quality reference images. Cache sun optical
   depth for distant clouds and ground shadows. Keep local light marches for
   close fly-through views where a 2D shadow map loses depth detail.
   [Hillaire, A Scalable and Production Ready Sky and Atmosphere Rendering Technique, EGSR 2020](https://sebh.github.io/publications/egsr2020.pdf) · [Epic, Volumetric Cloud Component](https://dev.epicgames.com/documentation/en-us/unreal-engine/volumetric-cloud-component-in-unreal-engine)

## Rain cost and fidelity

DVE currently draws procedural streaks in three distance bands and fades
them against the scene depth buffer. That handles visible occlusion from the
camera but cannot tell whether a surface is exposed to rain.

1. **Render a local rain-direction depth map.** Use an orthographic volume
   around the player, aligned with gravity and wind. Reuse voxel meshes and
   the depth-only rendering path. Update exposed tiles when destruction
   changes a blocker, including roof openings. Test a streak's world position
   against the map and use the same exposure test for splashes and accumulation,
   without requiring a GPU readback. A single depth layer captures first roof
   impact. Multi-level runoff and dripping need their own logic.
   [Lagarde, Dynamic Rain and Its Effects](https://seblagarde.wordpress.com/2012/12/27/water-drop-2a-dynamic-rain-and-its-effects/)

2. **Split rain by viewing distance.** Use a capped camera-local pool of GPU
   streaks with varied sizes, wind, fall speeds and shutter-scaled lengths.
   Keep far precipitation as low-frequency extinction and lit shafts, so a storm
   on the horizon stays legible without spawning thousands of distant drops.
   Draw splash particles only near exposed surfaces that can be seen. Compare
   particle and full-screen paths at the same apparent rainfall, tracking
   overdraw as well as simulation cost.
   [Lagarde, Observe Rainy World](https://seblagarde.wordpress.com/2012/12/10/observe-rainy-world/) · [Lagarde, Dynamic Rain and Its Effects](https://seblagarde.wordpress.com/2012/12/27/water-drop-2a-dynamic-rain-and-its-effects/)

3. **Make wetness material-dependent.** Let porous materials darken as they
   absorb water. Give smooth exposed surfaces a water film with a stronger
   Fresnel response and lower roughness. Treat standing water and ripple
   normals separately. Persist wetness in world or surface space with a drying
   time and clear invalid samples when voxels are removed. Use a small pooled
   wetness texture or sparse tiles before adding per-voxel state.
   [Lagarde, Physically Based Wet Surfaces](https://seblagarde.wordpress.com/2013/03/19/water-drop-3a-physically-based-wet-surfaces/)

## Acceptance scenes

Use two GPU timestamp scopes for clouds, one for ray marching and one for
reconstruction, plus one each for rain occlusion and precipitation drawing.
Record median and 95th-percentile GPU times on physical hardware with weather
off, with a light sky, and with the cloudscape or storm filling the frame.
Hold resolution, camera path, time step and exposure constant. Include an
above-cloud view, a fast camera turn with lightning, and a voxel roof destroyed
mid-shower. Use full-resolution stills as visual ground truth and keep the
software Vulkan tests for behavioral checks.
