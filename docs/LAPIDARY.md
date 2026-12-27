# Gem cutting

Rough opal goes over a saw, a grinder, a dome wheel and seven polishing wheels until it is a stone worth setting. Most
of it is worthless rock, so the work is to find the colour and to stop before it is ground away. Clear stones go on the
faceting machine instead: angles, an index wheel and ever finer laps, until light comes back out of the top.

```
dve_player examples/vegetation_starter --renderer vulkan --lapidary
```

## Keys

| Key | What it does |
|---|---|
| `1` `2` `3` `4` `5` | saw, grinder, dome, polish, faceting machine |
| `T` | saw and grinder: hold a torch to the side that would be cut and look inside |
| arrows | saw and grinder: turn and tilt the stone. Dome: length and outline. Polish: next wheel |
| `B` | saw and grinder: turn the stone over; a dome needs a flat back first |
| `[` `]` | take off less or more (dome: shorter or longer) |
| `Enter` | run the machine once; held down, the grinder and the polishing wheels keep going |
| `F` | finished: score the stone, put it away, take the next one |
| `V` | step back to see the whole machine, and close again |
| `N` | put the stone aside unscored and take another; at the faceting machine a clear one |
| `L` | next light: work lamp, window, bulb, spot, black light |
| `C` | faceting machine: the [cut challenge](#cut-challenge). Saw, grinder, dome and polish: the [opal trial](#opal-trial). Again: the next one |
| `S` | the [scale](#scale), and back to the bench |
| `D` | the [display case](#display-case), and back to the bench |
| `Esc` | leave; the progress is kept |

At the faceting machine:

| Key | What it does |
|---|---|
| `Enter` | cut the whole round once: the index wheel goes from facet to facet; held down, it goes on |
| `Tab` | next round of the plan |
| `[` `]` | coarser or finer lap: 100, 180, 600, 1200, 3000, polish |
| up, down | arm half a degree steeper or flatter than the plan says |
| left, right | the cheater knob: turn the stone a quarter of a tooth |
| `B` `W` | turn the stone over onto the second stick, with glue or with wax |
| `H` | look at the stone from its other side; from the side of the stick it is taken off |
| `P` | next plan: round brilliant, frosted star, eight-sided step, princess, emerald cut, asscher, cushion, oval, pear, marquise, trillion. Ends a challenge |

The red frame at the saw shows where the blade will go. The title of the window tells the machine, the score so far,
the hours at the bench and the pro cuts; the same lines go to the console. With `--free-camera` the camera can be flown.

After every cut the stone grows again in the background, first in a quick version (`draft=1`) and in full once nobody
has touched it for a second and a half.

## Cut challenge

`C` at the faceting machine hands out a clear rough and asks for one cut, easiest first: round brilliant, princess, emerald cut,
cushion, oval, asscher, pear, marquise, trillion. `C` again goes on to the next, `F` hands the stone in. The judge checks it in this
order and the title names the first thing that is wrong:

| Check | Passes with | Dial in `Rules` |
|---|---|---|
| every facet of the plan is there | all of them | |
| length to width | within 0.03 of the plan | `passRatio` |
| the facets meet | 80% | `passMatch` |
| the rim is as thick on every side | at most 0.7 degrees crooked: glue holds that, wax seldom does | `passTilt` |
| the angles | within 1.5 degrees | `passAngle` |
| polish | 90% | `passPolish` |
| light that comes back | 80% of the same cut without fault | `passLight` |

One star is a pass, two are within seven points of a pro cut, three are a pro cut. The best result of every cut is kept. A cut that
failed may be tried again as often as one likes.

## Opal trial

`C` at one of the opal machines puts one of six fixed roughs on the bench, from an easy seam to an ironstone nut. Everybody gets the
same stones, down to the last crack, so results can be compared. The task is the heaviest **and** best opal: what counts is the price,
which grows with the weight and falls with everything wrong on the face.

- The mark is a share of the best opal the game can find in this stone itself. It tries some thousand ways to cut it (`best_opal()`,
  about a second in the background) and would cut that stone with the same machines, so the mark can be reached. It is a search,
  not a proof: somebody may find a better one, and gets more than 100%.
- 30% earns one star, 55% two, 80% three (`Rules::trialStars`). Cutting without looking inside gets 0 to 27%.
- What the best one would have been is told only after `F`: weight, points and price.
- The stones are the rows of `kTrials` in `src/vegetation/lapidary.cpp`: preset, seed and size. Changing one makes old results worthless.

## Display case

Every stone finished with `F` goes into the case, good or bad, and stays there. `D` opens it.

- Twelve stones to a page, the oldest at the top left. The arrows choose one and turn the page; `Enter` or `V` goes close, where the
  stone sways to show its fire; `L` changes the light.
- The plate shows the points: gold for a pro cut, silver from 60, bronze below. The red stars are those of a challenge or a trial.
- The title tells the cut, weight, price, day and hours at the bench by then, and how the work has changed: what everything is worth,
  the average of the first five stones against the last five, and the heaviest opal.
- Kept is how the stone was cut, not a picture of it, so it grows again exactly as it was.
- A full page takes about 24 ms a frame at 1600 x 900 on an Intel Arc B580, nearly all of it light followed through twelve stones. A single one close up takes about the same as at the machines.

## Scale

`S` lays the stone on a digital scale beside the machines, whatever state it is in. The reading climbs, swings and settles in about half a
second; a dot at the top left says that it stands still.

| Key | What it does |
|---|---|
| `Enter` or `T` | set to zero; a dash at the bottom left says so |
| left, right, `Tab` | carats, grams, grains, troy ounces |
| up, down | lift the stone off the pan, lay it down again |
| `L` `V` | light, step back |
| `S` or any machine | back to work |

Set it to zero with the rough on it, cut, weigh again: the minus is what went down the drain. A new stone clears the zero.

- It counts in steps of 0.01 ct (2 mg) and takes up to 2,000 ct (400 g); above that it shows `EEEE`.
- The weight is the volume of the stone as it is drawn times the density of its kind, the same number the score uses. The stick, wax and glue are left out.
  Rock in an opal counts as heavy as the opal, 2.1 g/cm3; real ironstone is heavier.
- `dve::lapidary::Scale` holds the reading and needs no window; `Game::grams()` is the weight.

## Light

`L` goes through five lights, `--lapidary-light NAME` begins with one of them.

| Name | What it is | Good for |
|---|---|---|
| `lamp` | white LED lamp (5000 K), 0.35 m from the stone, behind it and to the left | working: clear shadows, true colours, light that comes through clear stones falls towards you |
| `window` | large, soft daylight from the side | judging opal the way buyers do |
| `bulb` | 2700 K light bulb | the reds of opal, garnet and rubellite |
| `spot` | one tiny, strong light in a dark room | fire and sparkle of cut stones, star and cat's-eye |
| `uv` | black light | stones that glow: spinel red, white and crystal opal pale blue; amethyst stays dark |

The torch (`T`) puts them out until it is pressed again.

Shadows are kept cheap: a lamp near the stone needs **one** shadow map for the whole bench, where a sun needs several, and its
edges soften with distance. Contact shadows reach 12 mm for grit, wax and wheel edges, the shade in corners 6 cm. Clear stones throw their
coloured light on the lap and the table (`gem_light`). A close-up at 1600 x 900 takes 6 to 10 ms on an Intel Arc B580. Stencil, ray traced, baked and virtual
shadows stay off here: one map is already sharp at this distance, and the stone and the machines never stand still long enough to bake.

The lights are the rows of `kLights` in `src/player/lapidary_bench.cpp`: strength, colour temperature, size, cone and place of the lamp, how dark the room is, how bright the lamps are that stones mirror, exposure.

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
- **Torch**: it reads the same stone the picture shows. Light goes about 1.1 half widths into opal; the title says how far down
  the first colour lies (to half a millimetre), or that there is only potch, a crack or something dark. Rock keeps it out, so
  a boulder needs a small window first.
- **Opalized wood** stays locked until 20 hours at the bench **or** 25 pro cuts, whichever comes first. Time only counts
  while a stone lies there.
- `Rules{unlockHours, unlockProCuts, proScore, sizeMeters, rareCarats, caratPrice, torchReach}` are the dials for opal.
- Every rough among the opal presets (`assets/vegetation/presets/opals.presets`) is in the box. A new preset joins by
  itself.

Progress and the stone on the bench are kept as text in `lapidary.txt` in the save folder, every minute, after every
finished stone and on leaving. A damaged file is never written over: the player stops and names it. Besides the stone at work it holds
`stars CUT N` (challenge), `trial N SHARE` and one line `kept NAME CUT DAY POINTS CARATS DOLLARS HOURS PRO RARE STARS HOW` for each stone in the case.

## Facets

Twelve clear roughs lie in the box, amethyst first. The order is that of real faceting:

1. **Pavilion**, the side below the rim, and the rim itself. A plan (`make_sheet()`, `include/dve/lapidary_facets.hpp`) lists the
   rounds with angle, first tooth and number of facets on a wheel of 96 teeth. The angles follow the stone: quartz bends light
   less than sapphire and needs a steeper pavilion.
2. **Over to the second stick.** Glue takes 12 seconds to set and holds true, wax 2, but the stone may sit up to 3 degrees crooked in it
   (`Rules::waxTilt`), and nothing puts that right: the rim ends up thicker on one side. Either way the stone is turned by a part
   of a tooth, which shows once the first facets of the crown stand beside those below. The cheater knob turns it back.
3. **Crown**, with the table last. A table is cut on a 45 degree adapter.

- The plans follow the usual cuts: a **princess** has sharp corners and fans of facets below, an **emerald cut** three rows of steps and cut corners,
  an **asscher** is the square one, **cushion**, **oval**, **pear**, **marquise** and **trillion** are brilliants on other outlines. In these a round may hold several angles, and
  the machine sets the arm for each facet by itself.
- How deep to cut is not written in the plan. The game looks for the largest gem of this plan that still fits into what is
  left and tells the way to go in millimetres. Cut one round too deep, and the whole gem becomes smaller.
- Each lap only takes out the scratches of the one before. From 180 straight to polish leaves them in, and the facets stay
  grey in the picture: every facet has its own scratches there. Fine laps stop at the plan by themselves.
- Some quartz will not take a polish and needs three times as many passes.
- **Frosted star**: a round near the point is left at 600 to 3000 on purpose. From above it draws a star, which
  a table would cut away and which goes when the stone is tilted.
- The wax on the stick shines through a clear stone until it is off (`H`).
- Points: 30 light (rays followed through the stone, against the same plan without fault), 25 how well the facets meet and stand
  where the plan has them, 25 polish, 10 weight (30% of the rough is full marks), 10 a finished shape. 92 make a pro cut, which
  counts towards the wood; 100 carats make it a rare one.
- Prices per carat are guesses, apart from amethyst: 30 US dollars, after a stone of 133.5 carats sold for about 4,000.
- `Rules{clearMeters, clearYield, proClearScore, rareClearCarats, glueTilt, waxTilt}` are the dials.

## Machines

The saw, the cabbing machine and the faceting machine are the project owner's rigged Blender models, one `.dverig` each
([rigged models](rigged-models.md)). Switches, knobs, water valves, the lamp, the index pin and both displays follow the
work: the arm shows the angle of the facet, the panel the speed of the lap. The bench, the dop stick, the red frame, the
torch, the brass stick with its wax and glue, the display case with its plates, digits and stars, and the scale (`scripts/lapidary/small_parts.py`) are plain `.dmesh` files in the
repository. The machines and the dops are not (23 MB), so cook them once:

```
python scripts/lapidary/cook_machines.py GAME_FOLDER BUILD_FOLDER    # .glb files and controls.json; dve_cook_rig and dve_cook_mesh
```

The files in GAME_FOLDER are only read. The script gives the faceting machine one bone the model lacks, `Mast`, because on
a real machine the whole mast slides towards the lap. A model that has its own `Mast` bone keeps it.

`LapidaryBench::pose_machines()` moves the bones. The clear blade guard and hose are drawn after a step back, or always with
`--quality balanced` or `reference`: following light through glass takes ten times as long as the rest of the picture.

`--lapidary-machines FOLDER` uses other machines and parts with the same names. Where a stone meets each machine is in the constants
at the top of `src/player/lapidary_bench.cpp`.

## Pictures and tests without a window

```
dve_player examples/vegetation_starter --headless --renderer vulkan --frames 8 --still --screenshot cut.png \
    --lapidary-stone opal-rough-black --lapidary-keys "1,],],return,2,return*4"
```

`--lapidary-stone rough-amethyst --lapidary-keys "5,return*6,tab,return*4"` begins an amethyst.

`--lapidary-save lapidary.txt --lapidary-keys "d,left,return"` shows the last stone but one of a saved game close up.

`dve_vegetation_tests lapidary` plays the rules: cutting, scoring, both ways to open the wood, saving and loading. `dve_vegetation_tests facets` cuts
every plan, passes and fails challenges and checks that the best opal of a trial can be cut with the machines.

## Not there yet

- The torch lights the opal, not the thin crust round it.
- While the rim is cut the arm lies level and passes through the wall of the splash pan, which stands higher than the lap.
- The display of the faceting machine does not show the angle; the title does.
- No sound of the machines, no water on the wheels, no hand.
- The switches, knobs and valves of the models do not move.
- No Lua functions for the workshop.
