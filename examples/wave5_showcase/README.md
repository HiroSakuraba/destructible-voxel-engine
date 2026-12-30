# Wave 5 Showcase (`examples/wave5_showcase`)

Playable demonstration scene combining DVE's Wave 5 graphics, ground, and Lua gameplay systems:
- **Live ReSTIR Path-Traced GI** (`--gi restir` running `OpenPbrRestirGpuExecutor` + `shaders/openpbr_restir_shade_cs.hlsl` on Vulkan with indirect bounce lighting & stats output)
- **Live Whitewater / Snow Sparkle GPU Pass** (`WaterWhitewaterGpuExecutor` + `shaders/water_whitewater_fx_cs.hlsl` coupled to `view.ground` / `view.ocean`)
- **OpenPBR Surface Material Props** (`Steel.dmesh`, `Crystal.dmesh`, `Brick.dmesh`, `Ice.dmesh`, plus destructible voxel plinths & dome)
- **Deformable Snow & Weather Ground** (`world.ground_preset`, `world.ground_transition`, live footprint tracks via `world.ground_step`)
- **Wave 5 Lua Systems**: Weighted cinema camera rig (`world.camera_rig_*`), procedural fireworks (`world.fireworks_*`), and XPBD tearable cloth (`world.cloth_*`)

## Running Interactive (Vulkan + Live ReSTIR GI)

```powershell
.\out\build\win-player\dve_player.exe --renderer vulkan --gi restir examples\wave5_showcase
```

## Headless Smoke / Validation Run

```powershell
$env:DVE_VULKAN_VALIDATION = "1"
.\out\build\win-player\dve_player.exe --renderer vulkan --headless --no-audio --gi restir --frames 5 --hash examples\wave5_showcase
```

## Controls

| Key | Action |
|---|---|
| `Q` / `E` | Orbit sun azimuth |
| `Z` / `X` | Lower / raise sun elevation |
| `R` | Reset sun lighting |
| `T` | Toggle AO diagnostic view |
| `1`–`5` | Transition deformable ground weather (`dry`, `rain`, `storm`, `snow`, `thaw`) |
| `C` | Cycle weighted cinema camera mount (`shoulder` / `steadicam` / `dolly` / `crane` / `handheld`) |
| `F` | Launch celebratory fireworks shell (`peony` / `willow` / `ring` / `crackle`) |
| `K` | Trigger wind gust across the XPBD cloth banner |
