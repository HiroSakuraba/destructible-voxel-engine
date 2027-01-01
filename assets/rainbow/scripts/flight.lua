-- Fixed 840-tick circuit. All distances are metres. The pilot completes two
-- orbits, changing altitude and banking through 16 arches on each lap.
local glider = assert(world.find_by_name("Glider"))
local sin, cos, pi = math.sin, math.cos, math.pi
local radius = 62
local function point(a, offset)
    return radius - (radius-offset)*cos(a), -(radius-offset)*sin(a)
end

local function place(mesh, a, side, y)
    local x, z = point(a, side)
    local id = assert(world.spawn_asset("scenes/"..mesh..".dmesh", x, y, z, {solid=false, structural=false}))
    world.set_rotation(id, 0, -math.deg(a), 0)
end

assert(world.set_look("fair-day"))
for i=0,47 do
    local a = i*pi/24
    place("lane", a, 0, 12)
    if i%3 == 1 then place("gate", a, 0, 12) end
    for _, sign in ipairs({-1, 1}) do
        place("tower", a, sign*(13 + 3*sin(i*4)), 8 + 6*cos(i*7 + sign))
        place("tower", a + pi/48, sign*(26 + 5*cos(i*3)), 15 + 12*sin(i*9))
    end
end
-- Voxel pylons exercise voxel surface generation alongside the cooked meshes.
for i=0,15 do
    local a = i*pi/8
    local x, z = point(a, 0)
    assert(world.spawn_box3("Support", 8, 44, 8, .4, x-1.6, -6.3, z-1.6, false, 1))
end

local frame, phase = 0, 0
local function camera()
    local t = math.max(0, frame-1)/839
    local a = 4*pi*t
    local lane = 1.55*sin(a*4)
    local altitude = 14 + .5*sin(a*7)
    local x, z = point(a, lane)
    local ex, ez = point(a-.092, lane*.8)
    local tx, tz = point(a+.10, lane*.65)
    world.set_position(glider, x, altitude, z)
    world.set_rotation(glider, 0, -math.deg(a), 17*cos(a*4)-11)
    local lift = (t > .50 and t < .78) and 3.2*sin(pi*(t-.50)/.28)^2 or 0
    world.set_global_vector("player_camera_eye", ex, altitude + 1.6 + lift, ez, 0)
    world.set_global_vector("player_camera_target", tx, altitude + .07, tz, 0)
end

camera()
world.on_tick(function()
    frame = frame+1
    local nextPhase = frame>=840 and 4 or frame>=630 and 3 or frame>=420 and 2 or 1
    if nextPhase~=phase then
        phase=nextPhase
        world.set_global("rainbow_phase", phase)
        world.log("CIRCUIT "..phase)
    end
    camera()
end)
