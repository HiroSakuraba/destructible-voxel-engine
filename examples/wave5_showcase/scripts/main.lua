-- Wave 5 Showcase: OpenPBR material gallery + live ReSTIR GI + Deformable Ground footprints.
-- Controls:
--   Q/E       : Rotate sun azimuth
--   Z/X       : Lower / raise sun elevation
--   R         : Reset sun & lighting
--   T         : Toggle ambient-occlusion diagnostic view
--   1/2/3/4/5 : Switch deformable ground weather (dry / rain / storm / snow / thaw)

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

local azimuth, elevation = 0.62, 0.88
local aoView, aoHeld = false, false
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
world.log("Wave 5 Showcase ready: --gi restir + OpenPBR props + Deformable Snow Ground")

world.on_save("wave5_showcase", function()
  return {azimuth = azimuth, elevation = elevation, aoView = aoView, elapsed = elapsed, stepIndex = stepIndex}
end)

world.on_load("wave5_showcase", function(saved)
  azimuth = saved.azimuth or 0.62
  elevation = saved.elevation or 0.88
  aoView = saved.aoView or false
  elapsed = saved.elapsed or 0.0
  stepIndex = saved.stepIndex or -3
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
  if t and not aoHeld then
    aoView = not aoView
    apply_look()
  end
  aoHeld = t

  for _, mode in ipairs(weatherModes) do
    local down = world.is_action_pressed("ground_" .. mode)
    if down and not weatherHeld[mode] then
      world.ground_transition(mode, 4.0)
      world.log("Wave 5 ground weather -> " .. mode)
    end
    weatherHeld[mode] = down
  end

  -- Gently sweep sun and stamp snow footprints along the central gallery path.
  elapsed = elapsed + dt
  azimuth = azimuth + 0.08 * dt
  apply_sun()

  while stepIndex <= 3 and elapsed >= (stepIndex + 3) * 0.35 do
    local z = stepIndex * 0.38
    local x = -0.22 + (stepIndex % 2) * 0.24
    world.ground_step(x, 0.1, z, 0.0, 1.0, 110.0, 1.3, 0.32, 0.14)
    stepIndex = stepIndex + 1
  end
end)
