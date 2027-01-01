-- Wave 5 Showcase: OpenPBR material gallery + opt-in ReSTIR GI boost (--gi restir) + Deformable Ground +
-- Weighted Cinema Camera Rig + Fireworks VFX + XPBD Cloth simulation.
-- Controls:
--   Q/E       : Rotate sun azimuth
--   Z/X       : Lower / raise sun elevation
--   R         : Reset sun & lighting
--   T         : Toggle ambient-occlusion diagnostic view
--   1/2/3/4/5 : Switch deformable ground weather (dry / rain / storm / snow / thaw)
--   C         : Cycle weighted cinema camera mount (shoulder / steadicam / dolly / crane / handheld)
--   F         : Launch celebratory fireworks shell
--   K         : Trigger strong wind gust across XPBD cloth banner

local soil = assert(world.spawn_asset("Soil.dmesh", 0.0, 0.003, 0.0, false, false))
assert(world.spawn_asset("Steel.dmesh", -0.95, 0.35, 0.45, false, false))
assert(world.spawn_asset("Crystal.dmesh", 0.00, 0.35, 0.55, false, false))
assert(world.spawn_asset("Brick.dmesh", 0.95, 0.35, 0.45, false, false))
assert(world.spawn_asset("Ice.dmesh", 0.45, 0.35, -0.35, false, false))

-- Configure deformable snow/weather ground patch for footprint tracks.
do
  world.ground_area(0.0, 0.0, 0.0, 2.35, 0.65)
  world.ground_preset("snow")
  world.ground_blend(0.70)
  world.ground_clear()
end

-- Initialize Wave 5 gameplay systems via Lua bindings.
local mounts = {"shoulder", "steadicam", "dolly", "crane", "handheld"}
local mountIndex = 1
assert(world.camera_rig_init(mounts[mountIndex], "35mm", 1337))
local clothVertices = assert(world.cloth_init(8, 8, 1.4, 1.6, -0.7, 2.4, -1.2, "silk"))
world.fireworks_launch(0.0, 0.4, -1.8, 0.0, 7.2, 0.0, 1.0, 0.78, 0.28, 0.25, "peony")

local azimuth, elevation = 0.62, 0.88
local aoView, aoHeld = false, false
local camHeld, fwHeld, gustHeld = false, false, false
local gustTimer = 0.0
local elapsed, stepIndex = 0.0, -3
local weatherModes = {"dry", "rain", "storm", "snow", "thaw"}
local weatherHeld = {}

local function apply_sun()
  local c = math.cos(elevation)
  world.set_environment_vector("SunDirection", math.cos(azimuth) * c, math.sin(elevation), math.sin(azimuth) * c)
end

local function apply_look()
  if aoView then
    world.set_environment_scalar("SunIntensity", 0.0)
    world.set_environment_vector("SkyColor", 1.0, 1.0, 1.0)
    world.set_environment_vector("GroundColor", 1.0, 1.0, 1.0)
  else
    world.set_environment_scalar("SunIntensity", 3.2)
    world.set_environment_vector("SkyColor", 0.52, 0.66, 0.92)
    world.set_environment_vector("GroundColor", 0.34, 0.31, 0.28)
  end
  world.set_environment_scalar("AmbientOcclusionSamples", 16)
  world.set_environment_scalar("AmbientOcclusionMaxDistanceMeters", 1.0)
end

apply_look()
apply_sun()
world.log("Wave 5 Showcase ready: --gi restir + OpenPBR + Snow + CameraRig + Fireworks + XPBD Cloth(" .. tostring(clothVertices) .. "v)")

world.on_save("wave5_showcase", function()
  return {
    azimuth = azimuth, elevation = elevation, aoView = aoView,
    elapsed = elapsed, stepIndex = stepIndex, mountIndex = mountIndex,
  }
end)

world.on_load("wave5_showcase", function(saved)
  azimuth = saved.azimuth or 0.62
  elevation = saved.elevation or 0.88
  aoView = saved.aoView or false
  elapsed = saved.elapsed or 0.0
  stepIndex = saved.stepIndex or -3
  mountIndex = saved.mountIndex or 1
  world.camera_rig_set_mount(mounts[mountIndex], 0.5)
  apply_look()
  apply_sun()
end)

world.on_tick(function(dt)
  local turn = 1.15 * dt
  if world.is_action_pressed("sun_left") then azimuth = azimuth - turn end
  if world.is_action_pressed("sun_right") then azimuth = azimuth + turn end
  if world.is_action_pressed("sun_up") then elevation = math.min(1.5, elevation + 0.6 * dt) end
  if world.is_action_pressed("sun_down") then elevation = math.max(0.15, elevation - 0.6 * dt) end
  if world.is_action_pressed("sun_reset") then azimuth, elevation = 0.62, 0.88 end

  local t = world.is_action_pressed("ao_view")
  if t and not aoHeld then aoView = not aoView; apply_look() end
  aoHeld = t

  local c = world.is_action_pressed("camera_mount")
  if c and not camHeld then
    mountIndex = (mountIndex % #mounts) + 1
    world.camera_rig_set_mount(mounts[mountIndex], 0.65)
    world.log("Camera rig mount -> " .. mounts[mountIndex])
  end
  camHeld = c

  local f = world.is_action_pressed("fireworks_burst")
  if f and not fwHeld then
    local styles = {"peony", "willow", "ring", "crackle"}
    local style = styles[(math.floor(elapsed * 3) % #styles) + 1]
    world.fireworks_launch(0.0, 0.4, -1.8, 0.35 * math.sin(elapsed), 8.2, 0.0, 0.95, 0.55, 0.92, 0.6, style)
    world.log("Launched firework -> " .. style)
  end
  fwHeld = f

  local k = world.is_action_pressed("cloth_gust")
  if k and not gustHeld then
    gustTimer = 1.2
    world.log("XPBD cloth wind gust!")
  end
  gustHeld = k

  for _, mode in ipairs(weatherModes) do
    local down = world.is_action_pressed("ground_" .. mode)
    if down and not weatherHeld[mode] then
      world.ground_transition(mode, 4.0)
      world.log("Wave 5 ground weather -> " .. mode)
    end
    weatherHeld[mode] = down
  end

  elapsed = elapsed + dt
  azimuth = azimuth + 0.08 * dt
  apply_sun()

  -- Step weighted cinema camera rig, fireworks, and XPBD cloth each tick.
  local camTargetX = 0.4 + 0.65 * math.sin(elapsed * 0.45)
  local camTargetZ = 5.6 - 0.35 * math.cos(elapsed * 0.45)
  local rigFrame = world.camera_rig_update(dt, camTargetX, 2.1, camTargetZ, 0.0, 0.9, 0.0, 0.0)
  assert(rigFrame and rigFrame.fov > 0.0, "weighted camera rig frame invalid")

  local fw = world.fireworks_step(dt)
  assert(fw and fw.particles >= 0, "fireworks step invalid")

  local windBoost = gustTimer > 0.0 and 6.5 or 1.4
  if gustTimer > 0.0 then gustTimer = math.max(0.0, gustTimer - dt) end
  local clothStats = world.cloth_step(dt, windBoost * math.cos(elapsed), 0.15, 0.9 * math.sin(elapsed), 0.0)
  assert(clothStats and clothStats.active_edges > 0, "cloth step invalid")

  while stepIndex <= 3 and elapsed >= (stepIndex + 3) * 0.35 do
    local z = stepIndex * 0.38
    local x = -0.22 + (stepIndex % 2) * 0.24
    world.ground_step(x, 0.1, z, 0.0, 1.0, 110.0, 1.3, 0.32, 0.14)
    stepIndex = stepIndex + 1
  end
end)
