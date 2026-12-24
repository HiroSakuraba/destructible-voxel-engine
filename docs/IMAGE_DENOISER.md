# Image denoiser

Ray-traced pictures with few light paths are grainy, and rasterised frames have jagged edges. DVE has three ways to deal with that:

| Choice | What it does | Needs |
|---|---|---|
| `off` | nothing | |
| `simple` | DVE's own: a small filter for ray-traced crystals, mixing of frames in the Vulkan player | |
| `intel` | Intel Open Image Denoise 3, a trained network | the library below, an Intel GPU with XMX |

```
dve_render_specimens crystal_specimen.spv out 1080 64 aquamarine --noise intel
dve_player PROJECT --renderer vulkan --denoise intel --still --frames 8 --screenshot picture.png
```

In code it is `dve::render::ImageDenoiser` (`dve/render/image_denoiser.hpp`): one picture with its colours and directions, or a
sequence with depth and motion as well, which can also be enlarged up to three times.

## The library

Nothing of it is part of DVE and nothing links to it. DVE looks for it when a denoiser is asked for: in the folder named by the
environment variable `DVE_OIDN_DIR` (or `--oidn FOLDER` of `dve_render_specimens`), then in `oidn` beside the program. It is
Apache-2.0 licensed: <https://github.com/RenderKit/oidn>.

Version 3 is an alpha without downloads; it has to be built from the branch `oidn3` (tried with commit b5a6e467):

1. Clone it with its submodules and Git LFS (the weights of the network are in LFS).
2. Get Intel's open DPC++ compiler, <https://github.com/intel/llvm/releases> (tried with 7.2.0, `sycl_windows.tar.gz`), and put its `bin` first on the PATH.
3. In a Visual Studio x64 prompt: `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DOIDN_INSTALL_DEPENDENCIES=ON -DCMAKE_INSTALL_PREFIX=install`, then `ninja -C build install`.
4. `set DVE_OIDN_DIR=...\install\bin`. The compiler is not needed any more.

## Which one to use

Measured on an Arc B580: the average error (rms, of 255) against a reference picture, lower is better.

Ray-traced crystals, 600 pixels, against 1000 light paths:

| | none | `simple` | `intel` |
|---|---|---|---|
| violet fluorite, 8 paths | 64.6 | 30.9 | **15.9** |
| aquamarine, 8 paths | 67.8 | 29.9 | **16.3** |
| violet fluorite, 64 paths | 30.2 | 13.6 | **12.4** |
| aquamarine, 64 paths | 35.8 | 14.0 | **12.3** |

Stills of the player, against 64 mixed frames (made with `simple`, which favours it a little):

| | one frame, none | `simple`, 4 frames | `intel`, 1 frame | `intel`, 4 frames | `intel`, 8 frames |
|---|---|---|---|---|---|
| shelfstone, 900x600 | 9.8 | **4.3** | 6.2 | 5.0 | 4.9 |
| cave pool (`cave:grapes`), 1200x800 | 6.3 | **3.7** | 7.2 | 4.7 | 4.4 |
| cave (`cave:bottlebrush`), 1200x800 | 6.3 | **3.6** | 6.5 | 4.4 | 4.1 |

- Crystals with few light paths: `intel`. At 8 paths it smears fine detail and leaves false rainbow colours in clear stones, so it is
  for previews; for a final picture use 64 paths or more, where the two are close.
- Caves, water and everything else in the player: `simple`. Those frames have no grain to remove, only jagged edges, and the network
  softens the relief of rock, most of all in its first frame.

## Limits

- The alpha runs on Intel GPUs with XMX only: Arc A and B, Core Ultra 200V and later. On Windows it needs driver 32.0.101.9261 or
  newer. Elsewhere `intel` is refused with a reason; `simple` and `off` always work.
- Its interface may still change, and it has filters for previews and games only, none for final film frames yet. For those, more
  light paths are the better choice.
- The first picture takes some seconds longer, while the driver prepares the network.
- In the player every frame is drawn three times and goes through main memory, so it is for stills and for judging the network, not
  for playing. Things that move by themselves (leaves in the wind) are not followed yet; the camera is.
