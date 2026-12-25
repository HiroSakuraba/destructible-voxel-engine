# Procedural sound

DVE can synthesize sound effects live, with no recordings: 100 presets on 11 models, each model with
27 to 46 named parameters. Sounds play through `AudioMixer` like samples do (3D position, Doppler,
occlusion, buses, reverb), or can be baked to `.dvesample`/WAV.

The preset list started as the DVE-ProceduralAudio library; presets 0-59 keep its names and ids. The
generators behind them are new. Parts of the engine model follow Firing Order by Meenic (MIT).

## Tune by ear

    dve_sound_lab

Click a preset, drag sliders. Continuous sounds change as you drag; one-shots replay when you let go.
Changed sliders turn blue, right-click undoes one, the wheel nudges (Shift = fine). *Randomize* gives
a sibling of the current sound. *Copy to B* stores it so you can compare or morph. *Save patch* writes
a `.dveproc` file and *Save WAV* a recording (a seamless loop for continuous sounds) to the current
folder or `--out <folder>`; existing files are never overwritten.

The same from a command line:

    dve_sound list
    dve_sound params "Granite Boulder Impact"
    dve_sound render "Granite Boulder Impact" hit.wav size=2.5 shards=80 --take 3
    dve_sound render "Forest Canopy Wind Rustle" wind.dvesample --loop --seconds 12
    dve_sound save "Exotic V10" race.dveproc redline_rpm=11000 --morph "Grand Tourer V12" 0.3

## Footsteps

The Ground presets include Broken Glass Footsteps, Metal Catwalk Footsteps, Deep Mud Footsteps
and Carpet Footsteps (IDs 96–99). Each starts at a walking pace. Set `pace` in steps per minute
for continuous playback, or use `pace=0` and trigger once per foot contact in an animation.

    dve_sound render "Metal Catwalk Footsteps" walk.wav pace=112 --seconds 5
    dve_sound render "Broken Glass Footsteps" step.wav pace=0 --take 2

## Models

| Model | Makes | Drive it with | What it simulates |
|---|---|---|---|
| engine | piston and rotary engines | `throttle`, `speed`, `load` | each cylinder firing into header, collector, muffler and tailpipe waveguides; intake, block, knock, turbo, overrun pops, propeller |
| machine | jets, rotors, motors, steam, vents | `power`, `speed` | uneven rotor pulses chopping flow noise, gear and inverter whine, shock crackle |
| impact | hits, breaks, shatters | `strength` | a contact pulse ringing a bar, plate, block, bell or tube; cracking; separate bouncing pieces; heavy pieces landing one after another; dust |
| friction | scrapes, squeals, creaks | `motion` | stick-slip and grit exciting the same bodies |
| surface | footsteps, avalanches | `weight`, `pace` or `flow` | heel-to-toe force driving grains, stones, squeaks and squelch |
| water | rain, streams, surf, falls | `amount` | individual bubbles and drops, breaking waves, a drummed roof |
| wind | wind, leaves, flags | `wind_speed` | turbulence at three time scales; gaps that sing only in their own wind range |
| fire | torch to firestorm | `heat` | flicker set by fire size; cracks that set off more cracks |
| blast | explosions, guns, thunder | `energy` | pressure wave, ground bounce, echoes, fireball; thunder sums a crooked lightning channel |
| creature | birds, insects, frogs, whales, growls | `effort` | syllables with a pitch curve, rough vocal folds, throat resonances, groups of individuals |
| signal | horns, sirens, counters, pulses | `level` | reed tone, sweeps, on/off patterns, random clicks |

The first ten parameters are the same everywhere: `gain bass treble low_cut high_cut drive distance
space space_size variation`. `variation` sets how much one hit differs from the next (0 = identical).

## In code

```cpp
PlayProceduralDesc wind;
wind.patch = *procedural_preset_patch("Forest Canopy Wind Rustle");
wind.bus = AudioBusId::Ambience;
wind.emitter.position = {4, 2, 0};
const AudioSourceHandle handle = mixer.play_procedural(wind);

const std::size_t speed = find_procedural_parameter(ProceduralModel::Wind, "wind_speed");
mixer.set_procedural_parameter(handle, speed, 0.8F);   // every frame if you like; it is smoothed
mixer.stop(handle, 0.5F);
```

`stop`, `set_source_emitter` and `set_source_gain` take procedural handles too. One-shots free their
voice by themselves. `play_procedural` allocates, so call it from the game thread.

- **Destruction:** `DestructionAudioRuntime::bind_procedural_material({materialId, patch})` replaces a
  material's recorded events. Each event scales the patch from the impulse, volume and mass measured
  by the simulation, so a chip and a wall collapse come from one patch. Unbound materials are unchanged.
- **Vehicles:** `VehicleAudio` runs an engine with gear changes, tyres and collisions from speed,
  throttle and skid. `dve_player` uses it for racing games in place of the previous sine loops.
- **Baking:** `bake_procedural_sound()` returns a `DecodedAudioAsset` for resident samples or `.dvesample`.
  Bake several `variation` values for a RandomNoRepeat event.

## Cost and limits

- The mixer holds 24 procedural voices; the last 4 are reserved for `Important` priority and above.
  A full pool returns an empty handle and counts in `AudioMixerMeters::rejectedProceduralVoices`.
- One voice takes about 0.3-3% of one core of an i7-4790K at 48 kHz; engines, dense water and
  insect choruses take 2-6%. `dve_sound measure` prints the cost of every preset. 24 V8s at
  once would not fit in one audio thread on that CPU: bake the distant ones.
- Continuous sounds beyond their emitter's range cost nothing.
- After editing presets, `dve_sound calibrate` prints the gain that puts each one at -20 dBFS
  (loudest 400 ms).
- `dve_player`'s mecha sounds still use their own short samples.
