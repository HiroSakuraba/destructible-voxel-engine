# Foundry rendering profiles

Start the lab with `--lab-caustics water --coolant-closeup --lab-quality realtime` (or `movie`; see Command line below). Use **F6** to switch while the lab runs. The title bar shows the active mode. The glass (`--lab-caustics glass`) and pool (`--lab-caustics pool`) scenes also support F6. Use the mouse with a button held to look around and WASD to move.

For more headroom run the Realtime profile at `--render-size 960x540`. F6 keeps the selected resolution. For maximum detail start Movie at 1280×720 or set a larger render size on the command line.

The Realtime and Movie profiles use the same 1280×720 resolution, scene, camera, simulated parcel count, 120 Hz liquid substeps and four projection iterations. The movie setting changes the rendering and gas solve budget while retaining the running simulation. Switching never rewinds earlier gas steps. For a reproducible capture, begin in Movie.

| Setting | Realtime | Movie |
|---|---|---|
| Local surface lighting | Forward shading with up to four lights and merged flame clusters | Traced fixtures and flame clusters |
| Gas pressure sweeps per step, medium grid | 64 | 220 |
| Ambient occlusion | Up to four samples | Scene setting |
| Photon samples per frame | 294,912 for water and pool, 147,456 for glass | 589,824 |
| Smoke ray stride | 1 cell | 0.4 cells |
| Fog samples per ray, coolant and tank | 16 | 64 |
| Fog samples per ray, glass | 32 | 128 |

Four movie photons share the power of one original ray. Caustic receiver resolution and bounce limits stay fixed. Realtime retains direct sunlight shadows, smoke, all liquid parcels, and the caustic path. Expect differences in local shadows, gas motion and highlights.

## Command line

Run from the installation directory.

```powershell
.\bin\dve_player.exe --lab-caustics water --coolant-closeup --lab-quality realtime --render-size 1280x720 --free-camera
.\bin\dve_player.exe --lab-caustics water --coolant-closeup --lab-quality movie --render-size 1920x1080 --frames 120 --fixed-dt 0.016666667 --headless --no-audio --screenshot movie.png
```

Both profiles choose GPU gas, particle motion and liquid in the built-in Foundry. Individual solver flags take precedence. Custom RTP presets use CPU gas unless a supported path is selected. Omitting the lab profile preserves the existing command-line defaults. The profile controls are confined to the Vulkan particle lab. They do not change other renderers, start a recording or change output resolution.

## Testing

`tests/player/foundry_quality.ps1` (from the source tree) checks the switch in both directions, then compares the original GPU path, Realtime and Movie. The switch test uses the same switch handler as F6 via `--lab-switch-frame 12`. The test records headless wall time, GPU timestamps and the final frame. It excludes 12 startup frames and calculates FPS from total elapsed render time. Frame-step duration sets simulation time, not the measured rendering speed. Live window presentation, audio and display synchronization can change playback speed.

## Native 720p on Intel Arc B580

The measured configuration is Realtime at a 1280×720 window and internal resolution with VSync off (`--render-size 1280x720 --no-vsync`). Starting in Movie retains the standard material shader and VSync when switching to Realtime. Start in Realtime for the measured configuration. The native throughput test uses a fixed 1/60 s simulation step and VSync off. Press F6 for Movie. The 540p option is separate and is excluded from the 720p test.

Realtime builds 4×4×4 occupancy tables for resident smoke and volumetric photon beams. Each brick includes the high interpolation border. A zero entry skips the trilinear lookup. Occupied samples use the original locations, lighting and stride. The GPU rebuilds occupancy every frame.

For the Foundry floor and ripple tank, Realtime alternates pairs of diagonal emitter samples and combines flux at the same world-space receiver texel. A large change in flux rejects old illumination. The history resets after a gap, time reversal, optical change or profile switch. This does not accumulate screen pixels. Glass keeps its single-owner shadow depths and Movie retains all four samples per frame. Moving water can still differ from the four-sample reference.

The B580 waits at the scene fence before recording the resident passes. The wait transfers no simulation data. The built-in opaque yard has a specialized variant of the same lighting shader, without optional texture and relief features absent from its material palette. It is selected when starting the lab in Realtime.

### Reproducing the measurements

Run from the source tree root using PowerShell 7, pointing `-Player` at an installed or built player. Run one test at a time. The optional lossless picture test writes 150 PNGs. The analysis uses Python, NumPy and Pillow.

```powershell
./tests/player/foundry_realtime.ps1 -Player ./bin/dve_player.exe -Output ./Timing -Frames 600 -Pictures
python ./tests/player/foundry_images.py ./Timing
./tests/player/foundry_realtime.ps1 -Player ./bin/dve_player.exe -Output ./Window -Frames 960 -Window -CombinedOnly
```

Each process discards 30 startup frames. FPS uses total frame time including the separately reported step time. A late frame exceeds 1000/60 ms. The baseline includes pacing and the yard shader. Only the two requested sampling options vary from that baseline. The original row disables all four. Image tests run separately from timing. The reference changes only the light emitter to four samples on the original Realtime scene. Motion error is the RMS difference between successive-frame changes and the corresponding changes in the reference. Each series begins with a fresh history.

For standalone runs, set `DVE_LAB_ADAPTIVE`, `DVE_LAB_TEMPORAL`, `DVE_LAB_SCENE_WAIT` or `DVE_LAB_PALETTE` to 0 or 1 to override defaults. `DVE_LAB_PAIRED=0` tests a single stratum per frame. `DVE_LAB_PHOTON_REFERENCE=1` forces four samples and disables history for the comparison.
