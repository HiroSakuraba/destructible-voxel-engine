# Gem cutting

Rough opal goes over a saw, a grinder, a dome wheel and seven polishing wheels until it is a stone worth setting. Most
of it is worthless rock, so the work is to find the colour and to stop before it is ground away.

```
dve_player examples/vegetation_starter --renderer vulkan --lapidary
```

## Keys

| Key | What it does |
|---|---|
| `1` `2` `3` `4` | saw, grinder, dome, polish |
| arrows | saw and grinder: turn and tilt the stone. Dome: length and outline. Polish: next wheel |
| `B` | saw and grinder: turn the stone over; a dome needs a flat back first |
| `[` `]` | take off less or more (dome: shorter or longer) |
| `Enter` | run the machine once; held down, the grinder and the polishing wheels keep going |
| `F` | finished: score the stone, put it away, take the next one |
| `N` | put the stone aside unscored and take another |
| `L` `V` | next kind of light, next way of seeing |
| `Esc` | leave; the progress is kept |

The red frame at the saw shows where the blade will go. The title of the window tells the machine, the score so far,
the hours at the bench and the pro cuts; the same lines go to the console. With `--free-camera` the camera can be flown.

After every cut the stone grows again in the background, first in a quick version (`draft=1`) and in full once nobody
has touched it for a second and a half.

## Rules

`dve::lapidary::Game` (`include/dve/lapidary.hpp`) holds them all and needs no window.

- A stone scores 0 to 100 from the share of its face with play of colour, what is left of the rough, the polish and the
  shape. A tenth of the rough is full marks: more is hardly ever left in real cutting. A crack or a dark speck on the
  face takes up to 30 of 100 away. 85 points make a **pro cut**.
- Without a dome there is no pro cut; boulder opal and wood may also be a slab, with a front and a back that lie flat
  against each other.
- The colour lies in two uneven bars inside the stone, with dull potch between them. Cut beside them and there is
  nothing, cut through them and they are gone. Rock reaches in at odd places, and cracks and inclusions show only when the
  cut meets them. Grind a corner on both sides before you choose the face.
- Some stones have no pro cut in them, and common opal without play of colour never makes one.
- A pro cut of 10 carats or more is a **rare** one and is counted by itself.
- Every rough out of the box differs in its inside and its size (`Rules::sizeMeters`, 0.65 to 1.5 times); only the first
  one is the preset as it stands. The preset files are not changed; a preset with `bars=` or `flawed=` keeps its own.
- The price is a guess with one fixed point: 1,500 US dollars a carat for a face without fault (`Rules::caratPrice`).
- **Opalized wood** stays locked until 20 hours at the bench **or** 25 pro cuts, whichever comes first. Time only counts
  while a stone lies there.
- `Rules{unlockHours, unlockProCuts, proScore, sizeMeters, rareCarats, caratPrice}` are the dials.
- Every rough among the opal presets (`assets/vegetation/presets/opals.presets`) is in the box. A new preset joins by
  itself.

Progress and the stone on the bench are kept as text in `lapidary.txt` in the save folder, every minute, after every
finished stone and on leaving. A damaged file is never written over: the player stops and names it.

## Machines

The parts are in `assets/lapidary`: one `.dmesh` for each piece that moves by itself. The bench, the dop stick and
the red frame are in the repository; the machines are not (22 MB, and soon to be replaced), so make them once as below. The saw, cabbing machine, faceting
machine and dops come from the project owner's rigged Blender models. **These split parts are a stand-in** until the
engine can load the rigged models whole, with their switches, valves and clips; then `LapidaryBench::add_objects()` is
the one place to change. Every vertex of the models follows exactly one bone, so `scripts/lapidary/split_machines.py`
cuts each machine at the bones that move here (saw shaft, wheels, lap). It leaves the clear blade guard and hoses out: the
player draws no see-through materials on ordinary meshes.

```
python scripts/lapidary/split_machines.py GAME_FOLDER OUT_FOLDER
dve_cook_mesh OUT_FOLDER/BenchSaw_Body.glb --output assets/lapidary/BenchSaw_Body.dmesh   # and so on for every file there
```

`--lapidary-machines FOLDER` uses other parts with the same names. Where a stone meets each machine is in the constants
at the top of `src/player/lapidary_bench.cpp`.

## Pictures and tests without a window

```
dve_player examples/vegetation_starter --headless --renderer vulkan --frames 8 --still --screenshot cut.png \
    --lapidary-stone opal-boulder-rough --lapidary-keys "1,],],return,2,return*4"
```

`dve_vegetation_tests lapidary` plays the rules: cutting, scoring, both ways to open the wood, saving and loading.

## Not there yet

- No torch to look inside a rough before the first cut.
- The faceting machine stands on the bench but does nothing.
- No sound of the machines, no water on the wheels, no hand.
- The switches, knobs and valves of the models do not move.
- No Lua functions for the workshop.
