# Wave 5 Showcase (`examples/wave5_showcase`)

Playable demonstration scene combining DVE's Wave 5 graphics and ground systems:
- **Live ReSTIR Path-Traced GI** (`--gi restir` running `OpenPbrRestirGpuExecutor` + `shaders/openpbr_restir_shade_cs.hlsl` on Vulkan)
- **OpenPBR Surface Material Props** (`Steel.dmesh`, `Crystal.dmesh`, `Brick.dmesh`, `Ice.dmesh`, plus destructible voxel plinths & dome)
- **Deformable Snow & Weather Ground** (`world.ground_preset`, `world.ground_transition`, live footprint tracks via `world.ground_step`)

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
