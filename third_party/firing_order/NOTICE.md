# Firing Order attribution

DVE's multi-cylinder combustion and exhaust-waveguide engine simulator
(`include/dve/audio/firing_order.hpp`, `src/audio/firing_order.cpp`) adapts the headless physics
core and 19 engine presets from Meenic's **Firing Order**
(<https://github.com/Meenic/firing-order>, forked at `HiroSakuraba/firing-order`).

- Terminal UI, WAV recorder, and platform audio-device drivers from upstream are omitted.
- Simulation runs headless at 96 kHz internal rate (2x oversampled for 48 kHz output) with zero
  heap allocations during `render()`.
- Upstream license: MIT License (see `third_party/firing_order/LICENSE`).
