# Clouds and rain in DVE

DVE has a preset for each of the 15 sky references, plus four general weather presets
and five additions that fill gaps in the library. The captures match cloud silhouette
and palette by eye. Every sky can be looked at from all sides; only the colours of `iridescent`
keep to one side, as they do near the sun. The light is art-directed.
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
| `height` | WeatherHeight | 0.25 to 4 | times the height of the clouds; higher ones look smaller. Skies that are painted as one picture, such as `iridescent`, rise and stretch instead |
| `wind` | WeatherWind | 0 to 8 | times the wind that moves clouds and slants the rain |
| `haze` | WeatherHaze | 0 to 8 | above 1 the clouds sink into haze towards the horizon |
| `rain` | WeatherRain | 0 to 1 | how hard it rains under any sky; -1, the default, is what the sky was drawn with |
| `ground` | WeatherGround | 0 to 2 | how much the clouds dim the light of sun and sky on everything below: 0 not at all, 1 as the sky asks for, 2 twice over |
| `shadows` | WeatherShadows | 0 to 2 | how dark the shadows of single clouds are: 0 none |
| `shadow_size` | WeatherShadowSize | 0.01 to 4 | 1 is as large as the clouds that cast them, a kilometre or so; smaller shadows show in small scenes |
| `high` | WeatherHigh | 0 to 2 | ice clouds high above the others: 0 none, 1 as suits the sky |
| `middle` | WeatherMiddle | 0 to 2 | fields of small cloudlets between the high clouds and the low ones: 0 none |
| `fade` | WeatherFade | 0 to 120 | seconds in which one sky turns into another, 5 by default; 0 at once |
| `wet` | WeatherWet | 0 to 1 | how wet the ground is; -1, the default, follows the rain: soaked in 12 seconds, dry a minute after it |
| `puddles` | WeatherPuddles | 0 to 2 | how much water stands in the hollows of wet, level ground: 0 none |
| `shapes` | WeatherShapes | 0 or 1 | towers, seas, storms, lenses and virga: 1 stand in the world and can be seen from all sides, 0 are painted. With 0 there is nothing above the closed decks either |
| `change` | WeatherChange | 0 to 20 | how fast clouds swell, shrink and boil: 0 they keep their shape, 1 as in nature, 20 as in a time lapse |
| `seed` | WeatherSeed | 0 to 9999 | which clouds of this kind: every whole number is another arrangement, 0 the one that each sky was drawn with. A new seed fades in like a new sky |
| `high_at` | WeatherHighAt | 3 to 18 | kilometres at which the ice clouds above the others stand, 9 by default |
| `middle_at` | WeatherMiddleAt | 2 to 8 | kilometres at which the fields of small cloudlets stand, 5.2 by default |
| `lightning` | WeatherLightning | 0 to 20 | times as many flashes under `lightning`, `anvil` and `storm`: 0 none, 1 one in 4.5, 7 and 11 seconds on average |
| `strikes` | WeatherStrikes | 0 to 1 | share of the flashes that come down to the ground, 0.45 by default |
| `storm_km` | WeatherStormKm | 0.02 to 20 | half of the flashes are nearer than this many kilometres, 3 by default; under `anvil` they stay in its two storms |
| `forks` | WeatherForks | 0 to 3 | times as many branches |
| `flicker` | WeatherFlicker | 0 to 3 | times as many strokes after the first one; 0 is a single one |
| `thunder` | WeatherThunder | 0 to 2 | how loud thunder is: 0 silent |

The later one wins: the project's settings, then the script, then the `.veg` file, then the command line. The editor's
settings go into `game_settings.txt` with `dve_export_scene --project-root DIR --game-settings-output FILE`.
`world.get_environment()` gives back `weather`, `weather_cover` and the others, and saved games keep them.
A change of wind does not make the clouds jump: they go on from where they are.

## Weather that chooses itself

`weather=auto` (`--weather auto`, `world.set_weather("auto")`, Auto in the editor) makes the weather of a place on Earth, or
on a planet like it: one sky after another, as they are likely there, at the heights where such clouds stand, with clouds of
other kinds above them. Say where the place is:

| Dial | Script | Range | |
|---|---|---|---|
| `latitude` | WeatherLatitude | -90 to 90 | degrees, south below 0; 45 by default |
| `altitude` | WeatherAltitude | -430 to 8850 | metres that the ground lies above the sea |
| `day` | WeatherDay | 0 to 366 | of the year: 15 mid January, 196 mid July; 172 by default |
| `sea` | WeatherSea | 0 to 1 | 0 far inland, 1 the open sea |
| `humidity` | WeatherHumidity | 0 to 1 | of the air at the ground; -1, the default, is what is usual there |
| `temperature` | WeatherTemperature | -100 to 60 | Celsius at the ground; -100, the default, is what is usual there |
| `mountains` | WeatherMountains | 0 to 1 | 1 beside a high range, whose wind makes lens clouds |
| `spell` | WeatherSpell | 10 to 36000 | seconds until the next weather, 300 by default |

`--weather auto --weather-dials latitude=-3,seed=7` is a rain forest, `latitude=25` a desert, `latitude=-58,sea=1` the
stormy south. The other dials change what was chosen: `cover=0.5` halves the clouds of every sky, `rain=0` keeps it dry, and
`seed` gives the same place another history. The same settings always give the same weather at the same time, so that a script
can look ahead: `world.weather_at(seconds)` returns `weather`, `clouds`, `base_meters`, `rain`, `temperature`, `dew_point`,
`humidity`, `cover` and `odds`, the share of each kind of cloud. The player prints each weather as it comes.

How it works (`dve/weather_climate.hpp`, which names its sources):

- Latitude, day and altitude give the temperature: the measured January and July means of each latitude, 6.5 degrees less for
  each kilometre up. Humidity is 75 to 80 % over the sea and inland, 35 % in the dry belts at 25 degrees, less in high places.
- Heaps begin where rising air reaches its dew point: 125 m for each degree between the two. In damp air at the sea that is
  some 600 m, over a dry plain in the afternoon 2500 m. Stratus and stratocumulus begin at the heights that observers
  measured, middle and high clouds stand in the levels of the International Cloud Atlas, which reach higher in the tropics.
- Which cloud rules the sky goes by how much of the sky each kind covers over land and sea in a century of observations,
  shifted by latitude, humidity, warmth, time of day and season. Over the whole Earth the shares come out as they were
  observed, within a third (`dve_weather_climate_tests table` prints them).
- Humidity rises and falls over some spells, as when fronts pass. Humid air brings lower, darker clouds and rain, dry air clear skies.
- The height of the sun counts in three steps: heaps over land come by day, skies painted for the evening only when the sun is low.

What it does not do: snow (in frost it stays dry), fog banks, wind that follows the pressure, tornadoes and hurricanes. `dusk`
is never chosen, for it moves the sun. The skies are painted for day or evening and do not darken at night by themselves.
Clouds that hang on one spot, such as those at a coast or a mountain top, need a script that sets the dials by place.

## One sky turns into another

A new sky is laid over the old one within `fade` seconds; the light on the ground, rain, mist and wind go along. The shadows
of the old clouds are gone before those of the new ones come. It goes by the clock of the weather: where that stands still,
the change does too. In stills, in averaged frames, under water, in heat vision and where a frame is longer than `fade` the new sky
is there at once. While two skies are seen both are drawn, which costs both. A third sky asked for in the first half of a change
takes the place of the second.

## Clouds above the clouds

Real skies are seldom of one kind. Behind the clouds that give a sky its name lie ice clouds, combed into long fibres 9 km up,
and fields of cloudlets 5 km up (`shaders/common/sky_high.hlsli`). Each drifts in its own direction, faster than the clouds
below, and they are lit a little longer after sunset. How much of both a sky has stands in the table `kAbove` in
`dve/weather_light.hpp`; decks that close the sky show them only where they are torn open. `nacreous` has none, for
nothing is higher. `high=0,middle=0` is the sky as it was before, and they go with the other clouds when `cover` nears 0.

## Clouds as fields

Seven skies stand in the world: turn round, walk under them, rise into them or look down on them.

| Formation | Skies |
| --- | --- |
| towers | `sunset-tower`, `silver-tower` |
| sea | `cloud-sea`, `golden-cloud-sea`, and what lies above a closed deck |
| storm | `anvil`: two thunderstorms that spread out under the top of the weather, with shafts of rain and lightning inside and below |
| lenses | `lenticular`: stacks of smooth lenses that stay where they are while the wind blows through them |
| banks | `virga`: flat banks with streaks of rain that fall behind and dry up |

They are kept as three blocks of numbers that `src/player/cloud_shapes.cpp` bakes when such a sky is first
asked for (about a second) and that repeat every 24 km:

| Field | Size | What for |
| --- | --- | --- |
| distance, density, kind of edge | 128 x 64 x 128, and room for a second one while one sky turns into another | the distance to the nearest cloud lets rays leap through empty air; the density says how thick the cloud is, 0 at the rim to 1 in the core |
| noise | 128 x 64 x 128 | wisps and round heads that eat into the density: much where it is thin, nothing in the core. Three sizes of it, the finer ones only near the eye |
| light | 64 x 32 x 64, twice | how much cloud lies towards the sun; baked again when the sun has gone round by 3 degrees |

Every look into cloud takes the light from the third block and two more looks nearby, so that billows shade each other. Light that
was scattered many times is a second, slower fade. Steps grow with the distance, and are smaller at the rim of a cloud.
The method follows Andrew Schneider, "Nubis Cubed" (SIGGRAPH 2023); its clouds are modelled by hand, these are grown from
round heads, and there is no data from it here. `shapes=0` brings back the painted skies.

On an Arc B580 at 1280x720 the sky of `sunset-tower` took 1.7 to 2.2 ms in two runs, against 4.9 ms painted; with `--cloud-reuse off`
7.9 ms against 9.3 to 11.5 ms (medians of 80 frames, looking up at the clouds from the ground).

The sun of the towers, the seas, `anvil` and `virga` stands as high as suits them, wherever the scene's sun is; only its direction
round the horizon counts. The lenses and the seas above decks follow the scene's sun.

A flash in `anvil` lights up its cloud from within; while it does, the whole sky is drawn anew in every frame.

## Rising through the clouds

Every sky has an above. The closed decks (`coastal`, `lightning`, `asperitas`, `mammatus`, `nimbostratus`) are painted from below;
who climbs into one is wrapped in fog and comes out over a sea of clouds in the light of the scene's sun. The thin layers
(`cirrus`, `dusk`, `altocumulus`, `iridescent`, `nacreous`, `cirrostratus`) are seen from above as a veil or a field of cloudlets below. Clouds are
drawn before the scene, too: a hill in the mist, an aircraft in a cloud.

## Clouds change their shape

Real clouds live for minutes. In the fields some heads swell while others shrink, over about ten minutes, and the billows rise
through them; `cumulus` and `highlands` do the same. The dial `change` sets the pace, by the clock of the weather, and 0 stops it.
A cloud never grows by more than 170 m, so the field still tells rays how far they can leap.

## Rain on the ground

- One shadow map more looks down along the rain, 64 m wide around the camera (`common/rain_shelter.hlsli`). Under roofs,
  overhangs and trees no streak falls, no drop bursts and nothing gets wet; a hole that is broken into a roof lets the rain in.
  Further away everything lies open. There is no such map where the scene has no shadow maps.
- What lies open gets wet (`common/wet_ground.hlsli`): porous materials darken, all of them get smoother, and water stands in
  puddles on level ground, with the rings of the drops while it rains. Polygons, voxels, plants and bark take part; crystals and
  the solid stones do not. Undersides stay dry.
- Each place remembers how wet it is, in a map that lies over the ground like the one that finds the roofs (`player_wet_map_ps.hlsl`; half
  as fine, 13 cm to a texel by default). A floor whose roof is broken after the rain is dry; a wet floor over which a
  roof comes stays wet, and dries three times as slowly as open ground. For each spot it knows two surfaces, such as a roof and the floor
  below. It forgets what is more than 32 m away, and everything when the clock of the weather jumps; ground it has not seen is
  as wet as the weather says. With `wet` set to a number, in averaged frames and without shadow maps the wetness is the same everywhere.
- Drops burst on level ground within about 10 m of the camera.

## Lightning and thunder

`lightning`, `anvil` and `storm` have flashes (`dve/lightning.hpp`, `src/player/lightning_pass.cpp`). Each is worked out from the
seed and the clock of the weather, so the same moment always has the same bolt.

- They come at uneven times. Some stay in the cloud, some crawl through the air below it, some come down (`strikes`).
- One flash is several strokes about 60 ms apart, which is what flickers. About half of those with several strokes come down in more than one place.
- A bolt is a crooked channel in pieces of up to 50 m with finer kinks in them, and branches with branches of their own. It is drawn as
  light, before the clouds and behind what is nearer, the same for voxels and polygons. Branches shine in the first stroke only.
- It strikes the highest thing near enough: a sphere of 10 x current^0.65 metres (91 m for 30 kA) rolls over the
  scene and what it touches first is hit: objects of polygons or voxels, plants and trees. Flashes are kilometres away by default;
  `storm_km=0.05,strikes=1` brings them into a small scene. Nothing is damaged or set on fire.
- Each stroke lights the scene from where it is, brighter the nearer. When it outshines the sun it takes the place of
  the sun for that moment, with its shadows (dial `ground`). With the physical sky, baked shadows or light probes only the soft light rises.
- Thunder (`dve/thunder.hpp`) comes three seconds later for every kilometre, from the side of the bolt: a crack near by, a low roll from afar,
  nothing beyond 16 km. It is made from the length, distance, current and number of strokes, not from the very shape of the bolt.
- `world.strike_lightning(x, z)` brings a bolt down there at once, under any sky. It returns `false` and a reason when x or z cannot be used.
- `--still` with `lightning` or `anvil` waits for the next bolt in the picture after `--at`.

Numbers: strokes, their distance in time and the steps from Rakov and Uman, *Lightning: Physics and Effects*; ground contacts from Poelman et
al. 2021; striking distance from Love; angles between the pieces from Hill. How many flashes come down is an
estimate and differs from storm to storm.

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

## A quarter of the sky in each frame

The player draws ray-marched skies into a picture of their own. In each frame it draws a quarter of it anew, in tiles of 32 x 32
pixels, and finds the rest in the picture before, moved with the wind and the camera. What the scene covers is left out, and
drawn when it comes into view. A change of the sky, a dial, the sun or the time by more than a quarter of a second draws everything anew,
and so do stills. `--cloud-reuse off` always draws everything. On an Arc B580 at 1280x720 the sky
takes about half the time with it.

## Half-resolution clouds in the Vulkan player

Use `--cloud-resolution half` with a ray-marched preset, such as
`--weather sunset-tower`. The default is `--cloud-resolution full`.
The reduced pass stores the combined sky and clouds in a linear RGBA16F target
at half width and height, rounded up. Presentation samples it only at pixels
where the full-resolution depth buffer shows sky. Rain streaks, thin cloud
layers, and lightning use the normal path. `--still` uses full resolution.

Set `DVE_GPU_TIMESTAMPS=1` and compare the sum of `clouds` and `tonemap` for a
scene without the water and bloom finishing pass or temporal anti-aliasing.
With `--cloud-reuse off` and `--cloud-resolution full` the clouds are drawn inside the tonemap scope.

## Steps through ray-marched clouds

`--cloud-steps N` sets how many steps each ray takes through the clouds, 4 to 256. Fewer are faster and grainier, more
are finer. `auto`, the default, takes what each sky was drawn for:

| Presets | Steps |
| --- | --- |
| `calm`, `breeze`, `rain`, `storm` | 20 |
| `highlands`, `cumulus` | 48 |
| `sunset-tower`, `silver-tower`, `cloud-sea`, `golden-cloud-sea` | 96, of which leaps through empty air do not count; 76 with `shapes=0` |

Time of the pass that draws the sky, against `auto` (Intel Arc B580, 1280x720, sky over nearly the whole picture):

| Steps | `storm` | `cumulus` | `sunset-tower`, `shapes=0` |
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
| Water that runs off | Roofs and branches drip after the rain, and walls get streaks. | Stand under an eave while it rains. |
| Decks with depth | Closed decks are painted from below; from close by they show no billows. | Rise slowly to 100 m below `mammatus`. |
| Wetness that lasts | What lies further away than 32 m, and saved games, know only how wet the weather is. | Walk 50 m away and back within a minute after the rain. |

## Cloud cost and fidelity

The original volumetric slab
uses up to 20 view steps. The two fair-weather decks use 48 and the newer
cloudscapes use up to 76, with up to four extra density evaluations per occupied
cloudscape step for self-shadowing. Flat or wispy layers are cheaper and can
stay on the current path. These are shader limits, not timing measurements.

1. **Refine the reuse of frames.** Store
   premultiplied linear HDR radiance, transmittance and representative cloud distance.
   Reproject in cloud space using the wind at that height, then composite with
   scene depth before exposure and tone mapping. DVE takes the height of the clouds'
   base for the distance, which fits layers better than towers.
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

DVE draws procedural streaks in three distance bands, fades them against the
scene depth buffer and tests each against a map of what the rain meets first.

1. **Runoff and dripping.** The map of the rain has a single depth layer, which
   captures the first roof that the rain meets. Water that runs off and drips
   from edges needs its own logic.
   [Lagarde, Dynamic Rain and Its Effects](https://seblagarde.wordpress.com/2012/12/27/water-drop-2a-dynamic-rain-and-its-effects/)

2. **Split rain by viewing distance.** Use a capped camera-local pool of GPU
   streaks with varied sizes, wind, fall speeds and shutter-scaled lengths.
   Keep far precipitation as low-frequency extinction and lit shafts, so a storm
   on the horizon stays legible without spawning thousands of distant drops.
   Draw splash particles only near exposed surfaces that can be seen. Compare
   particle and full-screen paths at the same apparent rainfall, tracking
   overdraw as well as simulation cost.
   [Lagarde, Observe Rainy World](https://seblagarde.wordpress.com/2012/12/10/observe-rainy-world/) · [Lagarde, Dynamic Rain and Its Effects](https://seblagarde.wordpress.com/2012/12/27/water-drop-2a-dynamic-rain-and-its-effects/)

3. **Wetness in the voxels.** The map of the wet ground follows the camera and knows two surfaces above each other. Sparse tiles in world
   space would keep places that the camera leaves, and rooms on several floors.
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
